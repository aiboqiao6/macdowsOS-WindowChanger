#pragma once
#include <windows.h>
#include <QPointer>

namespace styler {
// A modal loop can end inside released(), leaving the original HWND,
// title and command intact by the time clicked() is emitted.
inline bool QtTitleInputInterrupted(UINT message, WPARAM w, LPARAM l) {
    // Programmatic moves can bypass the native move loop and return to
    // the same spot before Qt dispatches the release. Ignore Z-order alone.
    if (message == WM_WINDOWPOSCHANGED && l) {
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        const auto flags = reinterpret_cast<const WINDOWPOS *>(l)->flags;
        return (flags & stationary) != stationary || (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW));
    }
    return message == WM_DISPLAYCHANGE || message == WM_DWMCOMPOSITIONCHANGED ||
           message == WM_DWMCOLORIZATIONCOLORCHANGED || message == WM_THEMECHANGED || message == WM_SYSCOLORCHANGE ||
           message == WM_DPICHANGED ||
           (message == WM_SETTINGCHANGE && (w == SPI_SETHIGHCONTRAST || w == SPI_SETNONCLIENTMETRICS)) ||
           message == WM_CANCELMODE || message == WM_ENTERMENULOOP || message == WM_ENTERSIZEMOVE ||
           (message == WM_ACTIVATEAPP && !w) || (message == WM_ENABLE && !w) ||
           (message == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || (message == WM_SHOWWINDOW && !w);
}

// A host callback may destroy its own window or enter a modal loop. Restore
// the previous nesting state only while the same QObject is still alive.
template <class T> class QtTitleTransaction {
    QPointer<T> state_;
    bool previous_;

  public:
    explicit QtTitleTransaction(T *state) : state_(state), previous_(state->changing) {
        state->changing = true;
    }
    QtTitleTransaction(const QtTitleTransaction &) = delete;
    QtTitleTransaction &operator=(const QtTitleTransaction &) = delete;
    ~QtTitleTransaction() {
        if (!state_)
            return;
        state_->changing = previous_;
        if (!previous_)
            state_->ResumeOwner();
    }
};

// All title callbacks run on the owning Qt GUI thread. Keep references local
// to the adapter instead of requiring a named GetWindowSubclass import, which
// is absent in some common-controls activation contexts.
template <class T> class QtTitleLease {
    inline static thread_local QtTitleLease *head_{};
    QtTitleLease *next_{};
    HWND handle_{};
    T *value_{};

  public:
    QtTitleLease() = default;
    QtTitleLease(const QtTitleLease &) = delete;
    QtTitleLease &operator=(const QtTitleLease &) = delete;
    ~QtTitleLease() {
        Clear();
    }

    static T *Find(HWND handle) {
        for (auto *current = head_; current; current = current->next_)
            if (current->handle_ == handle)
                return current->value_;
        return nullptr;
    }

    void Link(HWND handle, T *value) {
        handle_ = handle;
        value_ = value;
        next_ = head_;
        head_ = this;
    }

    void Clear() {
        if (!value_)
            return;
        auto **link = &head_;
        while (*link && *link != this)
            link = &(*link)->next_;
        if (*link)
            *link = next_;
        value_ = nullptr;
    }
};
} // namespace styler
