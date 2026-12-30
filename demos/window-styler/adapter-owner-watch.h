#pragma once
#include "protocol.h"

namespace styler {
// The wait callback only posts a notification. Release and restoration stay on
// the window thread. Stop waits for the callback before the process handle closes.
class AdapterOwnerWatch {
    HANDLE wait_{};
    HWND window_{}, owner_{};
    HWINEVENTHOOK ownerHook_{};
    AdapterOwnerWatch *nextOwnerWatch_{};
    UINT_PTR token_{};
    bool deferred_{}, ownerDestroyed_{}, detachRequested_{};
    // A window can switch adapter DLLs or be rebound to the same owner.
    // Use a system-wide ID rather than a DLL-local counter or object address.
    static UINT_PTR NewToken() {
        LUID id{};
        UINT_PTR token{};
        do {
            if (!AllocateLocallyUniqueId(&id))
                return 0;
            ULARGE_INTEGER value{};
            value.LowPart = id.LowPart;
            value.HighPart = static_cast<DWORD>(id.HighPart);
            token = static_cast<UINT_PTR>(value.QuadPart);
        } while (!token);
        return token;
    }
    HANDLE Lease() const {
        return reinterpret_cast<HANDLE>(token_);
    }
    // Out-of-context WinEvents are delivered on the installing GUI thread,
    // which also owns the lifetime of each watch.
    inline static thread_local AdapterOwnerWatch *ownerWatches_{};

    static UINT Message() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.AdapterOwnerExited.v1");
        return message;
    }
    static void CALLBACK Exited(void *context, BOOLEAN) {
        const auto &watch = *static_cast<AdapterOwnerWatch *>(context);
        PostMessageW(watch.window_, Message(), watch.token_, 0);
    }

    static void CALLBACK OwnerDestroyed(HWINEVENTHOOK hook, DWORD, HWND owner, LONG object, LONG child, DWORD, DWORD) {
        if (object != OBJID_WINDOW || child != CHILDID_SELF)
            return;
        for (auto *watch = ownerWatches_; watch; watch = watch->nextOwnerWatch_)
            if (watch->ownerHook_ == hook && watch->owner_ == owner) {
                watch->ownerDestroyed_ = true;
                PostMessageW(watch->window_, Message(), watch->token_, 0);
                return;
            }
    }

  public:
    AdapterOwnerWatch() = default;
    AdapterOwnerWatch(const AdapterOwnerWatch &) = delete;
    AdapterOwnerWatch &operator=(const AdapterOwnerWatch &) = delete;
    ~AdapterOwnerWatch() {
        Stop();
    }

    bool Start(HWND window, HANDLE process, HWND owner = nullptr, bool watchOwnerWindow = true,
               DWORD timeout = INFINITE) {
        if (wait_ || !Message() || !QueuedDetachMessage() || !(token_ = NewToken()))
            return false;
        window_ = window;
        detachRequested_ = ownerDestroyed_ = false;
        if (!RegisterWaitForSingleObject(&wait_, process, Exited, this, timeout, WT_EXECUTEONLYONCE))
            return false;
        if (!owner)
            return true;
        DWORD pid{};
        const auto thread = GetWindowThreadProcessId(owner, &pid);
        if (!thread || !pid ||
            (watchOwnerWindow && !(ownerHook_ = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY, nullptr, OwnerDestroyed, pid,
                                           thread, WINEVENT_OUTOFCONTEXT)))) {
            Stop();
            return false;
        }
        owner_ = owner;
        nextOwnerWatch_ = ownerWatches_;
        ownerWatches_ = this;
        if (GetPropW(window_, OwnerLeaseProperty) || !SetPropW(window_, OwnerLeaseProperty, Lease())) {
            Stop();
            return false;
        }
        return true;
    }

    bool ReleaseRequested() const {
        return ownerDestroyed_ || detachRequested_;
    }
    // Direct adapter callers can still issue an immediate, untagged detach.
    // A posted request always needs the exact nonzero registration.
    bool Matches(LPARAM identity) const {
        return !identity ||
               (wait_ && static_cast<UINT_PTR>(identity) == token_ && GetPropW(window_, OwnerLeaseProperty) == Lease());
    }

    void Stop() {
        if (owner_) {
            if (GetPropW(window_, OwnerLeaseProperty) == Lease())
                RemovePropW(window_, OwnerLeaseProperty);
            auto **link = &ownerWatches_;
            while (*link && *link != this)
                link = &(*link)->nextOwnerWatch_;
            if (*link)
                *link = nextOwnerWatch_;
            if (ownerHook_)
                UnhookWinEvent(ownerHook_);
            ownerHook_ = nullptr;
            nextOwnerWatch_ = nullptr;
        }
        if (wait_) {
            UnregisterWaitEx(wait_, INVALID_HANDLE_VALUE);
            wait_ = nullptr;
        }
        owner_ = nullptr;
        deferred_ = detachRequested_ = false;
    }
    bool Take(UINT message, WPARAM sender, LPARAM identity) {
        if (!wait_)
            return false;
        if (message == Message())
            return sender == token_;
        if (message != QueuedDetachMessage() || !identity || reinterpret_cast<HWND>(sender) != owner_ ||
            !Matches(identity) || GetPropW(window_, OwnerProperty) != owner_)
            return false;
        detachRequested_ = true;
        return true;
    }
    // A modal loop can outlive the controller. Remember its exit until the
    // outermost transaction completes. Do not keep waking the nested loop.
    void Defer() {
        deferred_ = true;
    }
    void Resume() {
        if (deferred_ && wait_ && PostMessageW(window_, Message(), token_, 0))
            deferred_ = false;
    }
};
} // namespace styler
