#pragma once
#include "adapter-api.h"
#include "native-caption-frame.h"

namespace styler {
// A toolkit can own the session and its client titles while USER32 owns
// the main caption. No C++ objects, allocation or Qt ABI cross this link.
// Both sides run on the window thread. The native side clears binding
// before teardown, including nested destruction during a window command.
struct NativeFrameLinkV1 {
    void *host{};
    void(WINAPI *resume)(void *){};
    void *binding{};
    BOOL(WINAPI *busy)(void *) {};
    void(WINAPI *release)(void *){};
};
// A toolkit retaining ownership passes a session link. A verified
// already-loaded WPF frame instead delegates the whole lease with nullptr.
using OpenNativeFrameV1 = DWORD(WINAPI *)(const AdapterContextV1 *, NativeFrameLinkV1 *);
// Passing a null factory performs the read-only probe.
using WithNativeFrameV1 = DWORD(WINAPI *)(const AdapterContextV1 *, OpenNativeFrameV1);

// A toolkit can submit a maximize already sized to the whole monitor
// before the caption subclass sees WM_GETMINMAXINFO. Keep the incoming
// resize margins. This affects window sizing only, never title layout.
inline void LimitNativeMaximize(HWND window, WINDOWPOS &pos, bool repeatedShow = false) {
    constexpr DWORD mask = WS_MAXIMIZE | WS_CAPTION | WS_CHILD | WS_MAXIMIZEBOX;
    if ((pos.flags & (SWP_NOSIZE | SWP_NOMOVE)) ||
        (GetWindowLongW(window, GWL_STYLE) & mask) != (WS_MAXIMIZE | WS_BORDER | WS_MAXIMIZEBOX))
        return;
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    const auto &display = monitor.rcMonitor;
    // When leaving fullscreen a workbench can replay its monitor-sized
    // show request after USER32 has already restored the maximized frame.
    // Keep the live resize borders outside the work area. A second resize
    // to rcWork would inset the client on all sides.
    if (repeatedShow && pos.x == display.left && pos.y == display.top && pos.cx == display.right - display.left &&
        pos.cy == display.bottom - display.top) {
        WINDOWINFO info{sizeof(info)};
        const auto &work = monitor.rcWork;
        if (GetWindowInfo(window, &info) && (info.dwStyle & WS_THICKFRAME) && info.rcClient.left == work.left &&
            info.rcClient.right == work.right && info.rcClient.bottom == work.bottom && info.rcClient.top >= work.top &&
            info.rcWindow.left < work.left && info.rcWindow.right > work.right && info.rcWindow.top < work.top &&
            info.rcWindow.bottom > work.bottom) {
            pos.flags |= SWP_NOMOVE | SWP_NOSIZE;
            return;
        }
    }
    MINMAXINFO limits{};
    limits.ptMaxPosition = {pos.x - display.left, pos.y - display.top};
    limits.ptMaxSize = {pos.cx, pos.cy};
    // Accept only the default extended monitor bounds. Do not clamp
    // application-defined maximize dimensions or a borderless fullscreen.
    if (display.right - (pos.x + pos.cx) != limits.ptMaxPosition.x ||
        display.bottom - (pos.y + pos.cy) != limits.ptMaxPosition.y || !NativeCaptionFrame::WorkArea(limits, monitor))
        return;
    pos.x = display.left + limits.ptMaxPosition.x;
    pos.y = display.top + limits.ptMaxPosition.y;
    pos.cx = limits.ptMaxSize.x;
    pos.cy = limits.ptMaxSize.y;
}
} // namespace styler
