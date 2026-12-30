#pragma once
#include <windows.h>
#include <dwmapi.h>

namespace styler::presentation {
inline constexpr wchar_t readyKey[] = L"WindowChanger.DwmPresentation.Ready.v1";
inline constexpr wchar_t sentKey[] = L"WindowChanger.DwmPresentation.Sent.v1";
inline constexpr wchar_t measuredKey[] = L"WindowChanger.DwmPresentation.Measured.v1";
inline UINT Message() noexcept {
    static const UINT message = RegisterWindowMessageW(L"WindowChanger.DwmPresentation.v1");
    return message;
}

// A separate presentation hint for ordinary desktop hosts. Only this
// advisory notification may be registered by an elevated controller.
inline constexpr wchar_t desktopKey[] = L"WindowChanger.DwmPresentation.Desktop.v1";
inline UINT DesktopMessage() noexcept {
    static const UINT message = RegisterWindowMessageW(L"WindowChanger.DwmPresentation.Desktop.v1");
    return message;
}
inline bool Notify(HWND controller, HWND frame) noexcept {
    const auto pid = GetCurrentProcessId();
    const auto handle = reinterpret_cast<LPARAM>(frame);
    if (PostMessageW(controller, Message(), pid, handle))
        return true;
    return GetLastError() == ERROR_ACCESS_DENIED && GetPropW(controller, desktopKey) == controller &&
           DesktopMessage() && PostMessageW(controller, DesktopMessage(), pid, handle);
}

// Only the host that links our DWM route participates. No handles to
// application memory or function addresses cross the process boundary.
inline void Rearm(HWND frame) noexcept {
    const auto error = GetLastError();
    if (frame && GetWindowThreadProcessId(frame, nullptr) == GetCurrentThreadId()) {
        RemovePropW(frame, measuredKey);
        RemovePropW(frame, sentKey);
    }
    SetLastError(error);
}

// SHOW can precede construction of the title controls. A later successful
// bounds query may advance the same visible lifetime once, across all DLLs.
inline void Publish(HWND frame, bool measured = false, HWND destination = nullptr) noexcept {
    const auto error = GetLastError();
    if (frame && GetWindowThreadProcessId(frame, nullptr) == GetCurrentThreadId() &&
        !(GetWindowLongW(frame, GWL_STYLE) & WS_CHILD) && IsWindowVisible(frame) && !IsIconic(frame)) {
        const auto previous = static_cast<HWND>(GetPropW(frame, sentKey));
        const bool current = previous && GetPropW(previous, readyKey) == previous;
        if (current && ((destination && destination != previous) || !measured ||
                        GetPropW(frame, measuredKey) == previous)) {
            SetLastError(error);
            return;
        }
        // A cloaked top-level window can still receive SIZE and activation
        // and query valid button bounds. Do not spend either notification
        // until DWM presents it. The normal duplicate path above stays cheap.
        // Some toolkits show an empty proxy and size it after creating
        // the content surface. Only a real layout can be acted on.
        RECT outer{};
        DWORD cloak{};
        if (!GetWindowRect(frame, &outer) || IsRectEmpty(&outer) ||
            (SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_CLOAKED, &cloak, sizeof(cloak))) && cloak)) {
            SetLastError(error);
            return;
        }
        const auto controller = current ? previous : destination ? destination :
            FindWindowW(L"Macdows.WindowStyler.Controller.v1", nullptr);
        if (!current)
            RemovePropW(frame, measuredKey);
        if (controller && (current || GetPropW(controller, readyKey) == controller) && Message() &&
            (current || SetPropW(frame, sentKey, controller))) {
            // Keep a successful SHOW publication intact if the upgrade fails.
            const bool marked = measured && SetPropW(frame, measuredKey, controller);
            if ((!marked && current) || !Notify(controller, frame)) {
                if (marked)
                    RemovePropW(frame, measuredKey);
                if (!current)
                    RemovePropW(frame, sentKey);
            }
        }
    }
    SetLastError(error);
}
inline void OnMessage(HWND frame, UINT msg, WPARAM w, LPARAM l) noexcept {
    // A successful PostMessage only identifies one visible lifetime. The
    // controller may have seen the window hidden or still building its row.
    // Rearm on a real boundary, never on ordinary focus or resize traffic.
    const UINT flags = msg == WM_WINDOWPOSCHANGED && l ? reinterpret_cast<const WINDOWPOS *>(l)->flags : 0;
    if ((flags & SWP_HIDEWINDOW) || (msg == WM_SHOWWINDOW && !w) || (msg == WM_SIZE && w == SIZE_MINIMIZED) ||
        msg == WM_NCDESTROY) {
        Rearm(frame);
        return;
    }
    if ((flags & SWP_SHOWWINDOW) || (msg == WM_NCACTIVATE && w) || (msg == WM_SHOWWINDOW && w) ||
        msg == WM_DWMCOMPOSITIONCHANGED || (msg == WM_SIZE && (w == SIZE_RESTORED || w == SIZE_MAXIMIZED)))
        Publish(frame);
}
} // namespace styler::presentation
