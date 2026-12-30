#pragma once
#include "protocol.h"
#include "dwm-presentation.h"

namespace styler::native_frame {
// Only an attached frame can offer its own thread's newly activated
// USER32 dialog. The controller still probes the actual caption and body.
class DialogPresentation {
    HWND pending_{};
    static UINT Message() noexcept {
        static const auto id = RegisterWindowMessageW(L"WindowChanger.NativeDialog.Layout.v1");
        return id;
    }
    static HWND Destination(HWND root, HWND owner, HWND child, HANDLE lease) noexcept {
        if (!child || child == root || !lease || !owner ||
            GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() ||
            GetClassLongW(child, GCW_ATOM) != 32770 || GetWindow(child, GW_OWNER) != root ||
            (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
            (GetWindowLongW(child, GWL_EXSTYLE) & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED)) ||
            GetPropW(root, OwnerProperty) != owner || GetPropW(root, OwnerLeaseProperty) != lease ||
            GetPropW(child, OwnerProperty) || GetPropW(child, OwnerLeaseProperty) ||
            GetPropW(child, RequestProperty) || GetPropW(child, PendingShowProperty))
            return nullptr;
        auto target = static_cast<HWND>(GetPropW(owner, HostParentProperty));
        if (!target)
            target = owner;
        return GetPropW(target, presentation::readyKey) == target && GetPropW(child, presentation::sentKey) != target
                   ? target : nullptr;
    }
public:
    // Do not change activation handling. Defer exactly once so the dialog
    // manager can finish SHOW and set the active window before measuring.
    bool Handle(HWND root, HWND owner, UINT msg, WPARAM w, LPARAM l, bool ready) noexcept {
        if (msg == WM_ACTIVATE) {
            pending_ = nullptr;
            if (!ready || LOWORD(w) != WA_INACTIVE || !l)
                return false;
            const auto child = reinterpret_cast<HWND>(l);
            const auto lease = GetPropW(root, OwnerLeaseProperty);
            if (Destination(root, owner, child, lease) && Message() &&
                PostMessageW(root, Message(), reinterpret_cast<WPARAM>(lease), l))
                pending_ = child;
            return false;
        }
        if (msg < 0xc000 || msg != Message())
            return false;
        const auto child = reinterpret_cast<HWND>(l);
        const auto lease = reinterpret_cast<HANDLE>(w);
        if (!child || pending_ != child || !lease || GetPropW(root, OwnerLeaseProperty) != lease)
            return true;
        pending_ = nullptr;
        if (!ready || GetActiveWindow() != child || !IsWindowEnabled(child) ||
            !IsWindowVisible(child) || IsIconic(child))
            return true;
        const auto target = Destination(root, owner, child, lease);
        RECT frame{};
        DWORD cloak{};
        if (target && SUCCEEDED(DwmGetWindowAttribute(child, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && !cloak &&
            SUCCEEDED(DwmGetWindowAttribute(child, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
            !IsRectEmpty(&frame))
            presentation::Publish(child, false, target);
        return true;
    }
};
} // namespace styler::native_frame
