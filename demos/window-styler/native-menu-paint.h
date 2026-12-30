#pragma once
#include "win32-mdi-title.h"
#include <dwmapi.h>

// USER32 lays out the menu row. This painter sizes the caption label and
// renders each glyph strictly inside its assigned owner-draw item.
namespace styler {
// Keep the original body below the same nonclient rows. Measure in the
// owning thread's coordinate space, including DPI-virtualized applications.
// A replaced caption has one USER32 menu height, plus a possible business
// row sharing its separator. Reject wrapping, fullscreen and custom replies.
struct NativeMenuOrigin {
    UINT dpi{};
    LONG captionInset{};
    bool thick{}, tool{};
    LONG bodyRim{};
    COLORREF bodyColor{CLR_INVALID};
    HWND pageBody{};
    bool wizard{};
    // Classic fixed frames can lose their small invisible DWM margin
    // when USER32 retires WS_DLGFRAME. Measure the original three sides.
    // Never enlarge the HWND or reshape the client to compensate.
    LONG classicStroke{-1};
    bool modalEdge{}, renderingPolicy{};
    void CaptureClassic(HWND h) {
        RECT outer{}, visible{}, trim{};
        BOOL enabled{};
        if (!dpi || !bodyRim || thick || bodyRim != GetSystemMetricsForDpi(SM_CXDLGFRAME, dpi) ||
            !GetWindowRect(h, &outer) ||
            FAILED(DwmGetWindowAttribute(h, DWMWA_NCRENDERING_ENABLED, &enabled, sizeof(enabled))) || !enabled ||
            FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))))
            return;
        POINT first{visible.left, visible.top}, last{visible.right, visible.bottom};
        if (!PhysicalToLogicalPointForPerMonitorDPI(h, &first) || !PhysicalToLogicalPointForPerMonitorDPI(h, &last))
            return;
        const LONG hidden = first.x - outer.left;
        // A virtualized bottom or right edge can round to an adjacent
        // logical pixel. In that case verify the unrounded physical rim
        // before using the left inset for the first menu item.
        if (outer.right - last.x != hidden || outer.bottom - last.y != hidden) {
            const auto previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            if (!previous)
                return;
            RECT physical{};
            const bool measured = GetWindowRect(h, &physical) != FALSE;
            SetThreadDpiAwarenessContext(previous);
            const LONG margin = visible.left - physical.left;
            if (!measured || margin <= 0 || physical.top != visible.top ||
                physical.right - visible.right != margin || physical.bottom - visible.bottom != margin)
                return;
        }
        const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE) | WS_EX_DLGMODALFRAME;
        const DWORD style = GetWindowLongW(h, GWL_STYLE) & ~WS_DLGFRAME;
        if (hidden <= 0 || hidden >= bodyRim || first.y != outer.top ||
            !AdjustWindowRectExForDpi(&trim, style, TRUE, ex, dpi) ||
            -trim.left != bodyRim || trim.right != bodyRim || trim.bottom != bodyRim || -trim.top > captionInset)
            return;
        classicStroke = bodyRim - hidden;
    }
    bool MountClassic(HWND h) {
        if (classicStroke < 0 || renderingPolicy || modalEdge)
            return true;
        const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
        if (!(ex & WS_EX_DLGMODALFRAME)) {
            modalEdge = true;
            SetWindowLongW(h, GWL_EXSTYLE, LONG(ex | WS_EX_DLGMODALFRAME));
            if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME))
                return false;
        }
        // Only the transition from on to off proves the previous policy
        // followed the window style. Leave an explicit enabled policy alone.
        BOOL enabled{};
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_NCRENDERING_ENABLED, &enabled, sizeof(enabled))))
            return false;
        if (!enabled) {
            const DWMNCRENDERINGPOLICY policy = DWMNCRP_ENABLED;
            renderingPolicy = true;
            if (FAILED(DwmSetWindowAttribute(h, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy)))) {
                renderingPolicy = false;
                return false;
            }
        }
        return true;
    }
    void ForgetClassic() {
        renderingPolicy = modalEdge = false;
    }
    void RestoreClassic(HWND h) {
        if (renderingPolicy) {
            renderingPolicy = false;
            BOOL enabled{};
            const DWMNCRENDERINGPOLICY policy = DWMNCRP_USEWINDOWSTYLE;
            if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_NCRENDERING_ENABLED, &enabled, sizeof(enabled))) && enabled)
                DwmSetWindowAttribute(h, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
        }
        if (modalEdge) {
            modalEdge = false;
            const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
            if (ex & WS_EX_DLGMODALFRAME)
                SetWindowLongW(h, GWL_EXSTYLE, LONG(ex & ~WS_EX_DLGMODALFRAME));
        }
    }
    // DWM reports physical pixels. Measure the actual visible stroke in the
    // owner context before retiring the caption, even in a virtualized dialog.
    LONG FixedStroke(HWND h) const {
        RECT page{}, visible{}, outer{}, trim{};
        if (!bodyRim || (wizard && !WizardPage(h, page)) || !GetWindowRect(h, &outer) ||
            FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))))
            return -1;
        POINT origin{visible.left, visible.top};
        if (!PhysicalToLogicalPointForPerMonitorDPI(h, &origin) || origin.x <= outer.left ||
            origin.y != outer.top || origin.x > outer.left + bodyRim)
            return -1;
        const DWORD style = (GetWindowLongW(h, GWL_STYLE) & ~WS_DLGFRAME) | WS_THICKFRAME;
        if (!AdjustWindowRectExForDpi(&trim, style, TRUE, GetWindowLongW(h, GWL_EXSTYLE), dpi) ||
            -trim.left != bodyRim || trim.bottom != bodyRim || -trim.top > captionInset)
            return -1;
        return bodyRim - (origin.x - outer.left);
    }
    // A system wizard can keep previous DS_CONTROL pages hidden. Only
    // extend an unframed, full-width page flush with the top of the body.
    HWND WizardPage(HWND h, RECT &page) const {
        if (!wizard || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
            return nullptr;
        RECT body{};
        if (!GetClientRect(h, &body))
            return nullptr;
        MapWindowPoints(h, nullptr, reinterpret_cast<POINT *>(&body), 2);
        for (HWND p = nullptr; (p = FindWindowExW(h, p, L"#32770", nullptr));) {
            constexpr DWORD mask = WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_VSCROLL | WS_HSCROLL | DS_CONTROL;
            if ((GetWindowLongW(p, GWL_STYLE) & mask) != (WS_VISIBLE | WS_CHILD | DS_CONTROL) ||
                GetWindowThreadProcessId(p, nullptr) != GetCurrentThreadId() ||
                (GetWindowLongW(p, GWL_EXSTYLE) & (WS_EX_LAYOUTRTL | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)))
                continue;
            RECT view{};
            if (!GetWindowRect(p, &page) || !GetClientRect(p, &view))
                continue;
            MapWindowPoints(p, nullptr, reinterpret_cast<POINT *>(&view), 2);
            if (EqualRect(&view, &page) && page.left == body.left && page.right == body.right &&
                page.top == body.top && page.bottom > body.top && page.bottom < body.bottom)
                return p;
        }
        return nullptr;
    }
    // A dialog can return a stock DC brush or replace a custom one on
    // every paint. Keep the color only and never own a borrowed brush.
    bool DialogColor(HDC dc, HBRUSH brush) {
        LOGBRUSH info{};
        if (!bodyRim || !dc || !brush || GetObjectW(brush, sizeof(info), &info) != sizeof(info) ||
            info.lbStyle != BS_SOLID)
            return false;
        const auto color = brush == GetStockObject(DC_BRUSH) ? GetDCBrushColor(dc) : info.lbColor;
        if (color > 0xffffff || color == bodyColor)
            return false;
        bodyColor = color;
        return true;
    }
    static bool HasBusinessRow(HMENU menu) {
        return menu && GetMenuItemCount(menu) != 0;
    }
    void Capture(HWND h, bool preserveBody = false, bool smallCaption = false) {
        const DWORD style = GetWindowLongW(h, GWL_STYLE);
        const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
        const UINT scale = GetDpiForWindow(h);
        RECT bounds{}, trim{};
        POINT start{};
        if (!scale || IsIconic(h) || (style & WS_CAPTION) != WS_CAPTION ||
            smallCaption != !!(ex & WS_EX_TOOLWINDOW) ||
            !GetWindowRect(h, &bounds) || !ClientToScreen(h, &start) ||
            !AdjustWindowRectExForDpi(&trim, style, FALSE, ex, scale))
            return;
        // A borrowed but empty HMENU does not occupy a business row.
        const int inset = start.y - bounds.top -
                          (HasBusinessRow(GetMenu(h)) ? GetSystemMetricsForDpi(SM_CYMENU, scale) : 0);
        // Record the live inset. A host can reserve a taller or more
        // compact caption than the current theme would have supplied.
        if (inset <= 0 || start.y >= bounds.bottom)
            return;
        dpi = scale;
        captionInset = inset;
        tool = smallCaption;
        thick = (style & WS_THICKFRAME) != 0;
        if (preserveBody && !thick && !(style & (WS_VSCROLL | WS_HSCROLL))) {
            RECT body{};
            if (!GetClientRect(h, &body) || IsRectEmpty(&body))
                return;
            MapWindowPoints(h, nullptr, reinterpret_cast<POINT *>(&body), 2);
            const LONG rim = body.left - bounds.left;
            if (rim > 0 && rim <= -trim.left && rim == bounds.right - body.right &&
                rim == bounds.bottom - body.bottom && body.top == start.y)
                bodyRim = rim;
        }
    }
    bool Preserve(HWND h, RECT &area, LONG top, bool business, bool fixedPadding = false) const {
        if (!dpi || IsIconic(h))
            return false;
        const DWORD style = GetWindowLongW(h, GWL_STYLE), ex = GetWindowLongW(h, GWL_EXSTYLE);
        const UINT scale = GetDpiForWindow(h);
        RECT trim{};
        if (!scale || (style & WS_CAPTION) != WS_BORDER || tool != !!(ex & WS_EX_TOOLWINDOW) ||
            (thick || fixedPadding) != !!(style & WS_THICKFRAME) || !AdjustWindowRectExForDpi(&trim, style, TRUE, ex, scale))
            return false;
        const int menu = business ? GetSystemMetricsForDpi(SM_CYMENU, scale) : 0;
        const LONG expected = top - trim.top + menu - int(business);
        const LONG original = top + MulDiv(captionInset, scale, dpi) + menu;
        if ((business && area.top != expected) || area.top <= top || area.top >= original || original >= area.bottom)
            return false;
        // USER32 drops the padded border when the caption disappears.
        // Keep the measured client rectangle without introducing WS_THICKFRAME.
        if (bodyRim && !thick && !(style & (WS_VSCROLL | WS_HSCROLL)) &&
            -trim.left == trim.right && trim.bottom == trim.right) {
            const LONG delta = MulDiv(bodyRim, scale, dpi) - trim.right;
            if (delta > 0 && 2 * delta < area.right - area.left && delta < area.bottom - original) {
                area.left += delta;
                area.right -= delta;
                area.bottom -= delta;
            }
        }
        area.top = original;
        return true;
    }
    // A nonclient scrollbar is outside GetClientRect. Include its actual
    // horizontal span, also for left scrollbars and mirrored windows.
    static void IncludeScroll(HWND h, RECT &body) {
        if (!(GetWindowLongW(h, GWL_STYLE) & WS_VSCROLL))
            return;
        SCROLLBARINFO info{sizeof(info)};
        if (!GetScrollBarInfo(h, OBJID_VSCROLL, &info) || (info.rgstate[0] & STATE_SYSTEM_INVISIBLE))
            return;
        const RECT &r = info.rcScrollBar;
        if (r.top != body.top || r.bottom <= r.top || r.left >= r.right)
            return;
        if (r.left == body.right)
            body.right = r.right;
        else if (r.right == body.left)
            body.left = r.left;
    }
    // Restrict the fill to the actual gap after the last menu item.
    void Fill(HWND h, HMENU menu, HBRUSH brush, HDC print = nullptr, bool printedBody = false,
              HBRUSH header = nullptr) const {
        if (!dpi || !menu || GetMenu(h) != menu || !IsWindowVisible(h) || IsIconic(h))
            return;
        RECT item{}, bounds{}, client{};
        const int last = GetMenuItemCount(menu) - 1;
        if (last < 0 || !GetMenuItemRect(h, menu, last, &item) || !GetWindowRect(h, &bounds) ||
            !GetClientRect(h, &client))
            return;
        MapWindowPoints(h, nullptr, reinterpret_cast<POINT *>(&client), 2);
        const auto gap = client.top - item.bottom;
        if (gap < 1 || item.bottom <= bounds.top || client.top >= bounds.bottom)
            return;
        IncludeScroll(h, client);
        if (client.left < bounds.left || client.right > bounds.right)
            return;
        RECT band{client.left - bounds.left, item.bottom - bounds.top, client.right - bounds.left,
                  client.top - bounds.top};
        if (auto dc = print ? print : GetWindowDC(h)) {
            FillRect(dc, &band, brush ? brush : GetSysColorBrush(COLOR_MENUBAR));
            // A sizing tool keeps its native resize border. The old small
            // caption leaves a separate lighter band above USER32's menu.
            // Paint only that measured inset, without taking resize hits.
            if (tool && thick && brush && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
                const LONG top = item.top - bounds.top;
                if (top > 1 && top == band.left && top == bounds.right - client.right &&
                    top == bounds.bottom - client.bottom) {
                    RECT headerGap{1, 1, bounds.right - bounds.left - 1, top};
                    FillRect(dc, &headerGap, brush);
                }
            }
            const bool bevel = brush && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
            if ((bodyRim || bevel) && !thick && !(GetWindowLongW(h, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL))) {
                const LONG width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
                // A borrowed application menu can be on the next row.
                // Its last item's bottom and the first item's top bound both rows.
                RECT first{};
                const LONG rim = band.left;
                const LONG top = (GetMenuItemRect(h, menu, 0, &first) ? first.top : item.top) - bounds.top;
                const bool measured = bodyRim && rim == MulDiv(bodyRim, GetDpiForWindow(h), dpi);
                const bool modal = bevel && top == rim && rim <= GetSystemMetricsForDpi(SM_CXDLGFRAME, dpi);
                if ((measured || modal) && rim > 1 && top > 0 && top <= rim && rim == width - band.right &&
                    rim == bounds.bottom - client.bottom) {
                    // Use the menu's real extent above the client and the
                    // dialog face below. Never fill across a client pixel.
                    auto titleBrush = brush ? brush : GetSysColorBrush(COLOR_MENUBAR);
                    auto face = GetSysColorBrush(COLOR_3DFACE);
                    COLORREF previous = CLR_INVALID;
                    if (measured && bodyColor != CLR_INVALID) {
                        previous = SetDCBrushColor(dc, bodyColor);
                        if (previous != CLR_INVALID)
                            face = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                    }
                    RECT outer{0, 0, width, height};
                    FrameRect(dc, &outer, GetSysColorBrush(COLOR_WINDOWFRAME));
                    RECT upper{1, 1, width - 1, top}, lower{1, height - rim, width - 1, height - 1};
                    RECT gapRow{1, band.top, width - 1, band.bottom};
                    // A borrowed menu keeps its application background. Only the
                    // first row and the upper DWM margin use the caption brush.
                    FillRect(dc, &upper, header ? header : titleBrush);
                    FillRect(dc, &gapRow, titleBrush);
                    FillRect(dc, &lower, face);
                    for (bool right : {false, true}) {
                        RECT side{right ? width - top : 1, top, right ? width - 1 : top, band.top};
                        FillRect(dc, &side, titleBrush);
                        if (header && first.bottom > first.top) {
                            side.bottom = std::min(side.bottom, first.bottom - bounds.top);
                            FillRect(dc, &side, header);
                        }
                        side = {right ? width - rim : 1, band.bottom, right ? width - 1 : rim, height - rim};
                        FillRect(dc, &side, face);
                    }
                    if (previous != CLR_INVALID)
                        SetDCBrushColor(dc, previous);
                    if (measured && (pageBody || wizard) && (!print || printedBody)) {
                        RECT page{};
                        HWND sourceWindow = pageBody;
                        if (wizard)
                            sourceWindow = WizardPage(h, page);
                        else if (GetParent(pageBody) != h || !GetWindowRect(pageBody, &page) ||
                                 !EqualRect(&page, &client))
                            sourceWindow = nullptr;
                        if (sourceWindow && IsWindowVisible(sourceWindow)) {
                            // Copy only the adjacent column at each edge. A wizard
                            // stops above the action strip, whose dialog face must stay intact.
                            if (auto source = print ? print : GetDC(sourceWindow)) {
                                const auto mode = SetStretchBltMode(dc, COLORONCOLOR);
                                const LONG x = print ? rim : 0, y = print ? band.bottom : 0;
                                const LONG w = page.right - page.left, rows = page.bottom - page.top;
                                for (bool right : {false, true})
                                    StretchBlt(dc, right ? width - rim : 1, band.bottom, rim - 1, rows,
                                               source, right ? x + w - 1 : x, y, 1, rows, SRCCOPY);
                                if (page.bottom == client.bottom)
                                    StretchBlt(dc, rim, height - rim, w, rim - 1, source, x, y + rows - 1, w, 1, SRCCOPY);
                                if (mode)
                                    SetStretchBltMode(dc, mode);
                                if (!print)
                                    ReleaseDC(sourceWindow, source);
                            }
                        }
                    }
                }
            }
            if (!print)
                ReleaseDC(h, dc);
        }
    }
};

struct NativeMenuPaint {
    HWND root;
    const win32_mdi::Lights &lights;
    UINT first, title, count;
    int width, lampWidth;
    bool rtl, help;
    HBRUSH captionBrush{};
    COLORREF captionText{CLR_INVALID};
    int leadingSpace{};
    // Physical shift of the face only. Keep the USER32 command cell intact.
    int faceShift{};
    // The first command owns the inset. No dummy item or new menu row.
    int Inset(UINT id, int available) const {
        return id == first ? std::clamp(available - lampWidth, 0, leadingSpace) : 0;
    }
    void Measure(MEASUREITEMSTRUCT &item) const {
        const int padding =
            GetSystemMetricsForDpi(SM_CXMENUSIZE, lights.dpi) + 2 * GetSystemMetricsForDpi(SM_CXEDGE, lights.dpi);
        if (help && item.itemID == title + 1) {
            // USER32 adds its own bearings around string items. Measure
            // just the glyph to avoid extending Help over the old Close center.
            SIZE text{};
            NONCLIENTMETRICSW metrics{sizeof(metrics)};
            if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, lights.dpi)) {
                if (auto dc = GetDC(root)) {
                    if (auto font = CreateFontIndirectW(&metrics.lfMenuFont)) {
                        if (auto old = SelectObject(dc, font)) {
                            GetTextExtentPoint32W(dc, L"?", 1, &text);
                            SelectObject(dc, old);
                        }
                        DeleteObject(font);
                    }
                    ReleaseDC(root, dc);
                }
            }
            item.itemWidth = text.cx > 0 ? text.cx : lampWidth / 3;
            item.itemHeight = GetSystemMetricsForDpi(SM_CYCAPTION, lights.dpi);
            return;
        }
        item.itemWidth = item.itemID == title
                             ? std::max(1, width - int(count) * lampWidth - leadingSpace - padding -
                                               (help ? GetSystemMetricsForDpi(SM_CXSIZE, lights.dpi) : 0))
                             : lampWidth + (item.itemID == first ? leadingSpace : 0);
        item.itemHeight = GetSystemMetricsForDpi(SM_CYCAPTION, lights.dpi);
    }
    bool Draw(DRAWITEMSTRUCT &item) const {
        const bool question = help && item.itemID == title + 1;
        if (item.itemID != title && !question) {
            if (item.itemID < first || item.itemID >= title)
                return false;
            const auto &r = item.rcItem;
            auto src = CreateCompatibleDC(item.hDC);
            if (!src)
                return false;
            // The DIB always stores its padding on the physical left.
            // A compatible DC can inherit a mirrored coordinate system.
            if (GetLayout(src) & LAYOUT_RTL)
                SetLayout(src, 0);
            const bool disabled = item.itemState & (ODS_DISABLED | ODS_GRAYED);
            const auto role = item.itemID - first;
            const bool hot = !disabled && (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT));
            const light::Face face{role, !disabled, GetForegroundWindow() == root, hot,
                                   hot && !!(item.itemState & ODS_SELECTED) && GetKeyState(VK_LBUTTON) < 0};
            const int inset = role ? 0 : lights.firstInset;
            auto transient = !disabled && (hot || !face.focused)
                ? win32_mdi::DotInSlot(lights.dpi, face.fill(), lampWidth + inset,
                                       win32_mdi::LampHeight(lights.dpi), inset, &face) : nullptr;
            auto old = SelectObject(src, transient ? transient : disabled ? lights.disabledDot : lights.dots[role]);
            FillRect(item.hDC, &r,
                     captionBrush && !hot ? captionBrush : GetSysColorBrush(hot ? COLOR_MENUHILIGHT : COLOR_MENUBAR));
            const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            // Only center the glyph in the item USER32 supplied.
            const int height = win32_mdi::LampHeight(lights.dpi);
            const int offset = Inset(item.itemID, r.right - r.left);
            const bool mirroredDC = (GetLayout(item.hDC) & LAYOUT_RTL) != 0;
            const int shift = mirroredDC ? -offset : offset;
            const int dx = mirroredDC ? -faceShift : faceShift;
            // Trim only the transparent margin. Even if USER32 supplies no
            // clip region, a one-pixel correction cannot touch another cell.
            // The source DC is always physical LTR, even on a mirrored destination.
            const int source = (!disabled && item.itemID == first ? lights.firstInset : 0) + std::max(0, -faceShift);
            const int x = (r.left + shift + r.right - lampWidth) / 2 + std::max(0, dx);
            const int span = lampWidth - std::abs(dx);
            const bool drawn = old && GdiAlphaBlend(item.hDC, x, (r.top + r.bottom - height) / 2,
                                                    span, height, src, source, 0, span, height, blend);
            if (old)
                SelectObject(src, old);
            DeleteDC(src);
            if (transient)
                DeleteObject(transient);
            return drawn;
        }
        wchar_t label[1024]{};
        if (question)
            label[0] = L'?';
        else
            GetWindowTextW(root, label, ARRAYSIZE(label));
        auto dc = item.hDC;
        const auto saved = SaveDC(dc);
        if (!saved)
            return false;
        const bool disabled = question && (item.itemState & (ODS_DISABLED | ODS_GRAYED));
        const bool hot = question && !disabled && (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT));
        FillRect(dc, &item.rcItem, hot ? GetSysColorBrush(COLOR_HIGHLIGHT)
                                       : captionBrush ? captionBrush : GetSysColorBrush(COLOR_MENUBAR));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, hot ? GetSysColor(COLOR_HIGHLIGHTTEXT) : disabled ? GetSysColor(COLOR_GRAYTEXT)
                         : captionText == CLR_INVALID ? GetSysColor(COLOR_MENUTEXT) : captionText);
        // VCL can request RTL text without mirroring the menu layout.
        const bool readRtl = rtl || (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_RTLREADING);
        DrawTextW(dc, label, -1, &item.rcItem,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX |
                      (readRtl ? DT_RTLREADING : 0));
        RestoreDC(dc, saved);
        return true;
    }
};
} // namespace styler
