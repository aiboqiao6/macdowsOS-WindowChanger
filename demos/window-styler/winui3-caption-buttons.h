#pragma once
#include "native-composed-frame.h"

// A renderer can opt out of WM_PARENTNOTIFY. Observe just window creation
// on this GUI thread. The callback rechecks the live parent registration,
// so a queued or nested event never holds a pointer to a layout.
class CaptionCreationEvents {
    using Handler = void (*)(HWND, HWND) noexcept;
    inline static thread_local HWINEVENTHOOK hook{};
    inline static thread_local HHOOK afterCreate{};
    inline static thread_local Handler dispatch{};
    inline static thread_local unsigned clients{};
    bool subscribed{};

    static void Notify(HWND child, DWORD thread) noexcept {
        if (!dispatch || !child || !(GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_NOPARENTNOTIFY) ||
            !(GetWindowLongW(child, GWL_STYLE) & WS_CHILD) || GetWindowThreadProcessId(child, nullptr) != thread)
            return;
        auto parent = GetParent(child);
        if (parent && GetWindowThreadProcessId(parent, nullptr) == thread)
            dispatch(parent, child);
    }
    static void CALLBACK Created(HWINEVENTHOOK source, DWORD, HWND child, LONG object, LONG item, DWORD thread,
                                 DWORD) noexcept {
        if (source == hook && thread == GetCurrentThreadId() && object == OBJID_WINDOW && item == CHILDID_SELF)
            Notify(child, thread);
    }
    // Some desktops reject even the current thread's in-context WinEvent
    // module. WM_CREATE returns before USER32 commits the initial show.
    static LRESULT CALLBACK AfterCreate(int code, WPARAM wp, LPARAM lp) noexcept {
        if (code == HC_ACTION && lp) {
            auto const &message = *reinterpret_cast<CWPRETSTRUCT const *>(lp);
            if (message.message == WM_CREATE && message.lResult != -1 && afterCreate) {
                const auto error = GetLastError();
                Notify(message.hwnd, GetCurrentThreadId());
                SetLastError(error);
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }

  public:
    CaptionCreationEvents() = default;
    CaptionCreationEvents(const CaptionCreationEvents &) = delete;
    CaptionCreationEvents &operator=(const CaptionCreationEvents &) = delete;
    ~CaptionCreationEvents() {
        Stop();
    }

#ifdef WINDOWCHANGER_CAPTION_TEST
    static bool UsingCreateReturn() noexcept {
        return afterCreate != nullptr;
    }
#endif
    void Start(Handler handler) {
        if (subscribed)
            return;
        if (!clients) {
            HMODULE module{};
            winrt::check_bool(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                     GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                 reinterpret_cast<LPCWSTR>(&Created), &module));
            SetLastError(ERROR_SUCCESS);
            hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, module, Created, GetCurrentProcessId(),
                                   GetCurrentThreadId(), WINEVENT_INCONTEXT);
            if (!hook) {
                if (GetLastError() != ERROR_MOD_NOT_FOUND)
                    winrt::throw_hresult(E_FAIL);
                afterCreate = SetWindowsHookExW(WH_CALLWNDPROCRET, AfterCreate, nullptr, GetCurrentThreadId());
                if (!afterCreate)
                    winrt::throw_hresult(E_FAIL);
            }
            dispatch = handler;
        }
        ++clients;
        subscribed = true;
    }
    void Stop() noexcept {
        if (!subscribed)
            return;
        subscribed = false;
        if (--clients)
            return;
        auto old = hook;
        auto local = afterCreate;
        hook = nullptr;
        afterCreate = nullptr;
        dispatch = nullptr;
        if (old)
            UnhookWinEvent(old);
        if (local)
            UnhookWindowsHookEx(local);
    }
};

// Collapsed removes the framework's caption input regions. On some WinUI
// runtimes the dedicated renderer still has WS_VISIBLE and accepts input.
// Only touch dedicated direct children. During a template handoff the
// incoming and outgoing renderer can coexist until the old one is destroyed.
struct NativeCaptionButtons {
    static constexpr wchar_t ClassName[] = L"ReunionWindowingCaptionControls";
    HWND parent{}, child{}, retiring{};
    bool active{};
    ComposedCaptionFrame frame;

    void RetireProxy() {
        if (!frame.RetireProxy(parent))
            winrt::throw_hresult(E_FAIL);
    }
    void GuardRefresh(STYLESTRUCT &style) noexcept {
        if (active)
            frame.GuardRefresh(style);
    }
    static constexpr DWORD_PTR CaptureInitialShow = 1; // separate from both saved style bits

    // Both creation paths run before the renderer's initial show. Never
    // take an owned popup or a descendant of an unrelated input window.
    bool IsReplacement(HWND candidate) const {
        if (!active || !candidate || GetParent(candidate) != parent ||
            !(GetWindowLongW(candidate, GWL_STYLE) & WS_CHILD))
            return false;
        wchar_t name[64]{};
        return GetClassNameW(candidate, name, ARRAYSIZE(name)) && !lstrcmpiW(name, ClassName);
    }

    static LRESULT CALLBACK Watch(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
        // Do not hold a pointer into the adapter across child destruction.
        if (m == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Watch, id);
        } else if (lp && (m == WM_WINDOWPOSCHANGING || (m == WM_STYLECHANGING && wp == WPARAM(GWL_STYLE)))) {
            // The renderer can add SHOWWINDOW or WS_VISIBLE in its own
            // handler. Filter only the final request, before USER32 commits.
            auto result = DefSubclassProc(h, m, wp, lp);
            DWORD_PTR saved{};
            // A nested first show can change the saved style. The parent
            // identifies this guard, not the mutable style snapshot.
            if (!GetWindowSubclass(h, Watch, id, &saved) || GetParent(h) != HWND(id))
                return result;
            if (m == WM_WINDOWPOSCHANGING) {
                auto &flags = reinterpret_cast<WINDOWPOS *>(lp)->flags;
                // Creation precedes the initial visible style.
                if ((flags & SWP_SHOWWINDOW) && (saved & CaptureInitialShow))
                    SetWindowSubclass(h, Watch, id, (saved & ~CaptureInitialShow) | WS_VISIBLE);
                flags &= ~SWP_SHOWWINDOW;
            } else {
                auto &style = reinterpret_cast<STYLESTRUCT *>(lp)->styleNew;
                style = (style & ~WS_VISIBLE) | WS_DISABLED;
            }
            return result;
        } else if (m == WM_ENABLE && wp) {
            if (IsWindowEnabled(h))
                EnableWindow(h, FALSE);
            return 0;
        }
        return DefSubclassProc(h, m, wp, lp);
    }
    bool Owned(HWND h, DWORD_PTR &original) const {
        return h && GetWindowSubclass(h, Watch, UINT_PTR(parent), &original);
    }
    bool Hidden() const {
        // A missing renderer counts as suppressed only after the parent
        // has been armed to handle subsequent child creation.
        if (!active || !parent)
            return false;
        DWORD_PTR original{};
        for (HWND h = FindWindowExW(parent, nullptr, ClassName, nullptr); h;
             h = FindWindowExW(parent, h, ClassName, nullptr)) {
            if ((h != child && h != retiring) || !Owned(h, original) ||
                (GetWindowLongPtrW(h, GWL_STYLE) & (WS_VISIBLE | WS_DISABLED)) != WS_DISABLED)
                return false;
        }
        return true;
    }
    void Suppress(HWND creating = nullptr) {
        if (!parent)
            winrt::throw_hresult(E_UNEXPECTED);
        auto h = creating ? creating : FindWindowExW(parent, nullptr, ClassName, nullptr);
        if (creating && !IsReplacement(creating))
            winrt::throw_hresult(E_NOTIMPL);
        if (h && (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() ||
                  (!creating && FindWindowExW(parent, h, ClassName, nullptr))))
            winrt::throw_hresult(E_NOTIMPL);
        DWORD_PTR original{};
        // Only a create notification identifies which of two siblings is
        // the new one. Never claim an ambiguous pair on initial discovery.
        if (!Owned(retiring, original))
            retiring = nullptr;
        if (!Owned(child, original))
            child = nullptr;
        if (child && child != h) {
            if (!creating || retiring)
                winrt::throw_hresult(E_NOTIMPL);
            retiring = child;
        }
        if (h == retiring)
            retiring = nullptr;
        child = h;
        if (!child) {
            active = true;
            return;
        }
        if (!Owned(child, original)) {
            original = GetWindowLongPtrW(child, GWL_STYLE) & (WS_DISABLED | WS_VISIBLE);
            if (creating)
                original |= CaptureInitialShow;
            if (!SetWindowSubclass(child, Watch, UINT_PTR(parent), original))
                winrt::throw_hresult(E_FAIL);
        }
        if (IsWindowEnabled(child))
            EnableWindow(child, FALSE);
        if (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)
            ShowWindow(child, SW_HIDE);
        active = true;
        if (!Hidden())
            winrt::throw_hresult(E_FAIL);
    }
    void RestoreOne(HWND h) noexcept {
        DWORD_PTR original{};
        if (Owned(h, original)) {
            RemoveWindowSubclass(h, Watch, UINT_PTR(parent));
            if (GetParent(h) == parent) {
                if (!(original & WS_DISABLED))
                    EnableWindow(h, TRUE);
                if (original & WS_VISIBLE)
                    ShowWindow(h, SW_SHOWNA);
            }
        }
    }
    void Restore() noexcept {
        active = false;
        frame.Restore(parent);
        RestoreOne(retiring);
        RestoreOne(child);
        child = retiring = nullptr;
    }
};
