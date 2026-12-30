#pragma once
#include "protocol.h"
#include "startup-window-role.h"
#include <algorithm>

namespace styler {
// Geometry must use the target HWND's logical coordinate system. A helper can
// be DPI-unaware while the target is per-monitor aware (and vice versa).
class WindowGeometryScope {
    DPI_AWARENESS_CONTEXT previous_{};

  public:
    explicit WindowGeometryScope(HWND window) {
        const auto target = GetWindowDpiAwarenessContext(window);
        if (target && !AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), target))
            previous_ = SetThreadDpiAwarenessContext(target);
    }
    ~WindowGeometryScope() {
        if (previous_)
            SetThreadDpiAwarenessContext(previous_);
    }
    WindowGeometryScope(const WindowGeometryScope &) = delete;
    WindowGeometryScope &operator=(const WindowGeometryScope &) = delete;
};

inline bool MapRectCoordinates(HWND from, HWND to, RECT &bounds) {
    const auto previousError = GetLastError();
    SetLastError(ERROR_SUCCESS);
    // Mapping the RECT as a pair also normalizes the edges of mirrored clients.
    const bool mapped =
        MapWindowPoints(from, to, reinterpret_cast<POINT *>(&bounds), 2) || GetLastError() == ERROR_SUCCESS;
    SetLastError(previousError);
    return mapped;
}

inline bool GetScreenClientRect(HWND window, RECT &bounds) {
    return GetClientRect(window, &bounds) && MapRectCoordinates(window, nullptr, bounds);
}

struct CaptionHorizontalInsets {
    LONG left{};
    LONG right{};
};

inline CaptionHorizontalInsets MeasureCaptionInsets(HWND window, const RECT &outer, const RECT &client, UINT dpi,
                                                    bool native) {
    CaptionHorizontalInsets insets{std::max(0L, client.left - outer.left), std::max(0L, outer.right - client.right)};
    if (!native || insets.left == insets.right || !(GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL))
        return insets;

    // A native scrollbar occupies space below the title, so its width does
    // not contribute to the caption inset. Confirm both the side and the width
    // against the actual client geometry before treating the difference as a bar.
    const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    const bool scrollOnLeft = bool(style & WS_EX_LEFTSCROLLBAR) != bool(style & WS_EX_LAYOUTRTL);
    const LONG width = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi ? dpi : 96);
    if (scrollOnLeft && insets.left - insets.right == width)
        insets.left = insets.right;
    else if (!scrollOnLeft && insets.right - insets.left == width)
        insets.right = insets.left;
    return insets;
}

inline int CaptionHeight(LONG_PTR exStyle, UINT dpi) {
    return GetSystemMetricsForDpi(exStyle & WS_EX_TOOLWINDOW ? SM_CYSMCAPTION : SM_CYCAPTION, dpi ? dpi : 96);
}
// A menu resource can coexist with a completely client-drawn title. Its
// presence is not proof that NCCALCSIZE retained any native caption area.
inline bool HasNativeCaption(LONG_PTR style, LONG_PTR exStyle, UINT dpi, LONG clientTop, bool iconic, bool /*menu*/) {
    return (style & WS_CAPTION) == WS_CAPTION && (iconic || clientTop >= CaptionHeight(exStyle, dpi));
}
inline bool HasUntitledWindowIdentity(HWND window, LONG_PTR style, LONG_PTR exStyle) {
    if (DeclaresApplicationWindow(exStyle))
        return true;
    // A floating Qt dock can display only tools in its titleBarWidget.
    // The owned tool role admits inspection before the first show. Only
    // the Qt adapter can confirm the dock, its slot and the close action.
    if (IsQtOwnedTitleTool(window, style, exStyle))
        return true;
    // Native commands identify a usable caption even when it contains no text.
    constexpr auto captionCommands = WS_CAPTION | WS_SYSMENU;
    if ((style & (WS_CHILD | captionCommands)) != captionCommands)
        return false;
    const WindowGeometryScope geometry(window);
    RECT bounds{};
    POINT origin{};
    return GetWindowRect(window, &bounds) && !IsRectEmpty(&bounds) && ClientToScreen(window, &origin) &&
           HasNativeCaption(style, exStyle, GetDpiForWindow(window), origin.y - bounds.top, false, false);
}
inline bool HasStartupWindowIdentity(HWND window, LONG_PTR style, LONG_PTR exStyle) {
    return DeclaresApplicationWindow(exStyle) || GetWindowTextLengthW(window) > 0 ||
           HasUntitledWindowIdentity(window, style, exStyle);
}
inline bool IsShellWindow(HWND window, const wchar_t *windowClass, LONG_PTR exStyle) {
    return window == GetShellWindow() || !wcscmp(windowClass, L"Shell_TrayWnd") || !wcscmp(windowClass, L"WorkerW") ||
           !wcscmp(windowClass, L"Progman") || !wcscmp(windowClass, L"Shell_SecondaryTrayWnd") ||
           (!wcscmp(windowClass, L"Button") && (exStyle & WS_EX_TOOLWINDOW));
}
inline bool HasManagedStartupWindowStyle(LONG_PTR style, LONG_PTR exStyle) {
    return DeclaresApplicationWindow(exStyle) || (style & (WS_SYSMENU | WS_THICKFRAME)) ||
           (style & WS_CAPTION) == WS_CAPTION;
}
inline bool IsStandaloneStartupPopupStyle(LONG_PTR style, LONG_PTR exStyle) {
    // A nonactivating window still qualifies when its style declares window management.
    return (style & WS_POPUP) && !(exStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE));
}
inline bool CanPrepareHiddenWindow(HWND window, LONG_PTR style, LONG_PTR exStyle) {
    return HasManagedStartupWindowStyle(style, exStyle) ||
           (IsStandaloneStartupPopupStyle(style, exStyle) && !GetWindow(window, GW_OWNER)) ||
           IsQtTitleTool(window, style, exStyle);
}
} // namespace styler
