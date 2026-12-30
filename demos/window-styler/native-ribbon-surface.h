#pragma once
#include <windows.h>
#include <initializer_list>

namespace styler::windows_ribbon {
// Shell style changes can leave a complete Ribbon behind a live XAML
// title. Never put a second set of commands over the tab strip.
inline bool ShellBridge(HWND root) {
    return FindWindowExW(root, nullptr, L"ShellTabWindowClass", nullptr) &&
           (FindWindowExW(root, nullptr, L"ReunionWindowingCaptionControls", nullptr) ||
            FindWindowExW(root, nullptr, L"Microsoft.UI.Content.DesktopChildSiteBridge", nullptr));
}
// The extended NetUI surface is the caption owner. Ignore empty side docks.
inline HWND TitleSurface(HWND root, bool beforeShow = false, HWND *owner = nullptr) {
    HWND hidden{};
    auto thread = GetWindowThreadProcessId(root, nullptr);
    for (HWND dock{}; (dock = FindWindowExW(root, dock, L"UIRibbonCommandBarDock", nullptr));) {
        if (!beforeShow && !IsWindowVisible(dock))
            continue;
        if (!thread || GetWindowThreadProcessId(dock, nullptr) != thread)
            continue;
        HWND child = dock;
        for (auto cls : {L"UIRibbonCommandBar", L"UIRibbonWorkPane", L"NUIPane", L"NetUIHWND"}) {
            child = FindWindowExW(child, nullptr, cls, nullptr);
            if (!child || GetWindowThreadProcessId(child, nullptr) != thread) {
                child = nullptr;
                break;
            }
        }
        if (child && IsWindowVisible(child)) {
            if (owner)
                *owner = dock;
            return child;
        }
        // A nested palette can show its dock after the parent finished
        // WM_PAINT. Bind its actual NetUI child before that first paint.
        if (beforeShow && child) {
            if (owner)
                *owner = dock;
            hidden = child;
        }
    }
    return hidden;
}
// Only a complete top dock extending into a system caption qualifies.
// Four empty border docks are normal on SDK Ribbon windows.
inline HWND ExtendedSurface(HWND root, HWND &dock) {
    dock = nullptr;
    if (ShellBridge(root))
        return nullptr;
    auto surface = TitleSurface(root, !IsWindowVisible(root), &dock);
    RECT band{}, pane{};
    if (!surface || !(GetWindowLongW(dock, GWL_STYLE) & WS_VISIBLE) || !GetWindowRect(dock, &band) ||
        IsRectEmpty(&band) || !GetWindowRect(surface, &pane) || pane.right <= band.left || pane.left >= band.right ||
        pane.top >= band.top || pane.bottom < band.top)
        return nullptr;
    return surface;
}
inline bool SystemSlot(HWND root) {
    const auto style = GetWindowLongW(root, GWL_STYLE);
    if ((style & (WS_CHILD | WS_POPUP | WS_OVERLAPPEDWINDOW)) != WS_OVERLAPPEDWINDOW ||
        (GetWindowLongW(root, GWL_EXSTYLE) &
         (WS_EX_LAYOUTRTL | WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP | WS_EX_LAYERED |
          WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) ||
        IsIconic(root) || GetMenu(root) || !FindWindowExW(root, nullptr, L"UIRibbonCommandBarDock", nullptr))
        return false;
    HWND dock{};
    return ExtendedSurface(root, dock) != nullptr;
}
// Replay only the portion of the NetUI surface above the dock. The DC
// also clips sibling controls, including a real toolbar in the system slot.
struct ToolbarOffset {
    int first{}, last{}, advance{};
};
template <class Valid> void PaintSurface(HWND root, HWND source, Valid valid, ToolbarOffset offset = {}) {
    const auto dc = GetDCEx(root, nullptr, DCX_CACHE | DCX_CLIPCHILDREN);
    if (!dc)
        return;
    POINT origin{};
    MapWindowPoints(source, root, &origin, 1);
    // NetUI's title pixels are transparent. Compose a fresh surface
    // before presenting so removing a command cannot leave a ghost.
    RECT area{};
    if (!GetClientRect(source, &area) || !SetViewportOrgEx(dc, origin.x, origin.y, nullptr) ||
        IntersectClipRect(dc, 0, 0, area.right, area.bottom) <= NULLREGION || GetClipBox(dc, &area) <= NULLREGION) {
        ReleaseDC(root, dc);
        return;
    }
    const auto buffer = CreateCompatibleDC(dc);
    const auto pixels = buffer ? CreateCompatibleBitmap(dc, area.right, area.bottom) : nullptr;
    const auto old = pixels ? SelectObject(buffer, pixels) : nullptr;
    if (old) {
        const auto background = HBRUSH(GetClassLongPtrW(root, GCLP_HBRBACKGROUND));
        RECT paint = area;
        if (offset.advance)
            paint.left = 0;
        FillRect(buffer, &paint, background ? background : GetSysColorBrush(COLOR_WINDOW));
        SendMessageW(source, WM_PRINTCLIENT, WPARAM(buffer), PRF_CLIENT);
        if (valid()) {
            // The SDK paints all commands into one buffer. Move only the
            // prefix above the dock, stopping inside a verified drag gap.
            // The toolbar child clips the old icon and the vacated strip.
            if (offset.advance > 0 && offset.first >= 0 && offset.last > offset.first &&
                offset.last + offset.advance <= area.right)
                BitBlt(buffer, offset.first + offset.advance, area.top, offset.last - offset.first,
                       area.bottom - area.top, buffer, offset.first, area.top, SRCCOPY);
            BitBlt(dc, 0, 0, area.right, area.bottom, buffer, 0, 0, SRCCOPY);
        }
        SelectObject(buffer, old);
    }
    if (pixels)
        DeleteObject(pixels);
    if (buffer)
        DeleteDC(buffer);
    ReleaseDC(root, dc);
}
} // namespace styler::windows_ribbon
