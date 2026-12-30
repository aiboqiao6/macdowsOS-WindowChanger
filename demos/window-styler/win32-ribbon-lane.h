#pragma once
#include "native-ribbon-surface.h"
#include "native-toolbar-lights.h"
#include "native-dwm-caption.h"
#include "native-caption-frame.h"
#include <memory>

namespace styler::windows_ribbon {
// For an SDK Ribbon that owns the title band but did not declare extra
// commands in its BML. Always replace the system icon. Never edit the
// Quick Access collection, the Ribbon settings, or the application's menu.
inline UINT ReconcileMessage() {
    static const auto message = RegisterWindowMessageW(L"Macdows.WindowStyler.RibbonLayout.v1");
    return message;
}
class SystemToolbar final : public std::enable_shared_from_this<SystemToolbar> {
    HWND root{}, dock{}, source{}, bar{};
    NativeToolbarLights lights;
    ToolbarOffset offset{};
    bool Translate(POINT &pt) const {
        RECT pane{}, band{};
        if (!offset.advance || !GetWindowRect(source, &pane) || !GetWindowRect(dock, &band) || pt.y < pane.top ||
            pt.y >= band.top || pt.x < pane.left + offset.first + offset.advance ||
            pt.x >= pane.left + offset.last + offset.advance)
            return false;
        pt.x -= offset.advance;
        return true;
    }
    UINT first{};
    bool painting{}, layingOut{}, probing{};
    // The SDK paints the old icon through its parent. Its adjacent drag
    // gap contains the current theme's uninterrupted vertical background.
    // Only the common control chooses the individual item rectangles.
    void Draw(HDC dc) {
        RECT area{};
        if (!dc || !Child() || !GetClientRect(bar, &area) || IsRectEmpty(&area))
            return;
        const auto buffer = CreateCompatibleDC(dc);
        const auto bitmap = buffer ? CreateCompatibleBitmap(dc, area.right, area.bottom) : nullptr;
        const auto prev = bitmap ? SelectObject(buffer, bitmap) : nullptr;
        if (prev) {
            POINT edge{area.right, 0};
            MapWindowPoints(bar, root, &edge, 1);
            const auto parent = GetDCEx(root, nullptr, DCX_CACHE);
            if (!parent ||
                !StretchBlt(buffer, 0, 0, area.right, area.bottom, parent, edge.x, edge.y, 1, area.bottom, SRCCOPY))
                FillRect(buffer, &area, GetSysColorBrush(COLOR_WINDOW));
            if (parent)
                ReleaseDC(root, parent);
            // The custom background bypasses the toolbar renderer. Use its
            // live hot index and button state with the shared caption faces.
            const auto hot = SendMessageW(bar, TB_GETHOTITEM, 0, 0);
            for (UINT i = 0; i < 3; ++i) {
                RECT item{};
                if (!SendMessageW(bar, TB_GETITEMRECT, i, LPARAM(&item)))
                    continue;
                const auto state = SendMessageW(bar, TB_GETSTATE, first + i, 0);
                const auto image = !(state & TBSTATE_ENABLED) ? TB_GETDISABLEDIMAGELIST
                                   : state & TBSTATE_PRESSED  ? TB_GETPRESSEDIMAGELIST
                                   : hot == LRESULT(i)        ? TB_GETHOTIMAGELIST
                                                              : TB_GETIMAGELIST;
                const auto list = HIMAGELIST(SendMessageW(bar, image, 0, 0));
                int side{}, height{};
                if (list && ImageList_GetIconSize(list, &side, &height))
                    ImageList_Draw(list, i, buffer, (item.left + item.right - side) / 2,
                                   (item.top + item.bottom - height) / 2,
                                   ILD_NORMAL);
            }
            BitBlt(dc, 0, 0, area.right, area.bottom, buffer, 0, 0, SRCCOPY);
            SelectObject(buffer, prev);
        }
        if (bitmap)
            DeleteObject(bitmap);
        if (buffer)
            DeleteDC(buffer);
    }
    static LRESULT CALLBACK BarProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<SystemToolbar *>(data)->weak_from_this().lock();
        if (self && msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, BarProc, id);
            self->bar = nullptr;
            if (self->root && ReconcileMessage())
                PostMessageW(self->root, ReconcileMessage(), WPARAM(h), 0);
        } else if (self && msg == WM_WINDOWPOSCHANGED && l &&
                   (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW) && self->root && ReconcileMessage()) {
            PostMessageW(self->root, ReconcileMessage(), WPARAM(h), 0);
        } else if (self && msg == WM_PAINT) {
            PAINTSTRUCT ps{};
            const auto dc = BeginPaint(h, &ps);
            self->Draw(dc);
            EndPaint(h, &ps);
            return 0;
        } else if (self && msg == WM_PRINTCLIENT) {
            self->Draw(HDC(w));
            return 0;
        } else if (self && msg == WM_ERASEBKGND)
            return 1;
        return DefSubclassProc(h, msg, w, l);
    }
    static LRESULT CALLBACK SurfaceProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto self = reinterpret_cast<SystemToolbar *>(data)->weak_from_this().lock();
        if (!self)
            return DefSubclassProc(h, msg, w, l);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, SurfaceProc, id);
            self->source = nullptr;
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        if (msg == WM_PAINT && self->source == h)
            self->Paint();
        return result;
    }
    bool Child() const {
        return bar && GetParent(bar) == root && GetWindowThreadProcessId(bar, nullptr) == GetCurrentThreadId();
    }
    // NetUI owns both the icon and Quick Access hit map. Find the first
    // draggable seam after the icon, then the free span for moving any
    // intervening commands. Keep offsets in source coordinates for replay.
    bool PlacePrefix(const RECT &row, LONG sourceLeft, int end, int guard, ToolbarOffset &next) {
        POINT origin{row.left, row.top + (row.bottom - row.top) / 2};
        if (!ClientToScreen(root, &origin))
            return false;
        const int width = row.right - row.left;
        int seam = -1, last = -1, shift = 0;
        for (int x = 0; x < width; ++x) {
            probing = true;
            const auto hit = SendMessageW(source, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y));
            probing = false;
            if (!source || !Child())
                return false;
            if (hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE || hit == HTHELP)
                return false;
            if (hit == HTCAPTION) {
                if (seam < 0)
                    seam = x;
                if (last < 0 && x >= end)
                    return true;
                if (last >= 0 && x - last >= shift + 2 * guard) {
                    next.last = row.left - sourceLeft + last + guard;
                    next.advance = shift;
                    return true;
                }
            } else if (seam >= 0) {
                if (last < 0) {
                    const int cut = (std::max)(seam, x - guard);
                    next.first = row.left - sourceLeft + cut;
                    shift = end - cut;
                    if (shift <= 0)
                        return true;
                }
                last = x + 1;
            }
        }
        return false;
    }
    bool Arrange() {
        HWND current{};
        if (!Child() || !source || ExtendedSurface(root, current) != source || current != dock || GetMenu(root))
            return false;
        RECT band{}, surface{}, client{};
        if (!GetWindowRect(dock, &band) || !GetWindowRect(source, &surface) || !GetClientRect(root, &client))
            return false;
        MapWindowPoints(nullptr, root, reinterpret_cast<POINT *>(&band), 2);
        MapWindowPoints(nullptr, root, reinterpret_cast<POINT *>(&surface), 2);
        const auto dpi = GetDpiForWindow(root);
        RECT row{(std::max)(surface.left, client.left), (std::max)(client.top, surface.top),
                 (std::min)(surface.right, client.right), (std::min)(band.top, client.bottom)};
        if (!dpi || IsRectEmpty(&row))
            return false;
        const int slot = win32_mdi::LampWidth(dpi);
        // The Ribbon starts at the client edge, inside the visible DWM rim.
        // Keep the toolbar flush with its dock and adjust only its padding.
        // Convert DWM physical bounds into the toolbar thread's DPI space.
        int indent = MulDiv(8, dpi, 96);
        RECT frame{};
        if (SUCCEEDED(DwmGetWindowAttribute(root, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) &&
            !IsRectEmpty(&frame)) {
            POINT edge{frame.left, frame.top}, start{row.left, row.top};
            if (PhysicalToLogicalPointForPerMonitorDPI(root, &edge) && ClientToScreen(root, &start)) {
                const auto rim = start.x - edge.x;
                if (rim >= 0 && rim <= indent)
                    indent -= rim;
            }
        }
        const int total = 3 * slot;
        ToolbarOffset next{};
        if (slot <= 0 || total + indent >= row.right - row.left ||
            !PlacePrefix(row, surface.left, total + indent, MulDiv(4, dpi, 96), next))
            return false;
        // Never cover an independent child of the title host.
        const LONG movedEnd = next.advance ? surface.left + next.last + next.advance : row.left;
        RECT footprint{row.left, row.top, (std::max)(row.left + total + indent, movedEnd), row.bottom};
        for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            RECT box{}, overlap{};
            if (child == bar || child == dock || !IsWindowVisible(child) || !GetWindowRect(child, &box))
                continue;
            MapWindowPoints(nullptr, root, reinterpret_cast<POINT *>(&box), 2);
            if (IntersectRect(&overlap, &footprint, &box))
                return false;
        }
        SendMessageW(bar, TB_SETINDENT, indent, 0);
        if (!lights.Install(bar, dpi, row.bottom - row.top))
            return false;
        lights.Layout(bar, first, row.bottom - row.top, slot);
        RECT last{};
        if (!SendMessageW(bar, TB_GETITEMRECT, 2, LPARAM(&last)) || last.top != 0 || last.right != total + indent ||
            last.bottom > row.bottom - row.top || last.right > row.right - row.left)
            return false;
        row.right = row.left + last.right;
        offset = next;
        return SetWindowPos(bar, HWND_TOP, row.left, row.top, last.right, row.bottom - row.top,
                            SWP_NOACTIVATE | SWP_NOOWNERZORDER) != FALSE;
    }

  public:
    bool Ready() const {
        return root && source && Child() && (GetWindowLongW(bar, GWL_STYLE) & WS_VISIBLE);
    }
    bool Layout() {
        if (layingOut || IsIconic(root))
            return true;
        layingOut = true;
        const bool ok = Arrange();
        layingOut = false;
        return ok;
    }
    bool Create(HWND h, UINT command) {
        first = command;
        root = h;
        source = ExtendedSurface(h, dock);
        if (!source || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() ||
            !SetWindowSubclass(source, SurfaceProc, UINT_PTR(this), DWORD_PTR(this)))
            return false;
        bar = CreateWindowExW(WS_EX_NOPARENTNOTIFY, TOOLBARCLASSNAMEW, nullptr,
                              WS_CHILD | CCS_NOPARENTALIGN | CCS_NODIVIDER | CCS_NORESIZE | TBSTYLE_FLAT |
                                  TBSTYLE_TOOLTIPS,
                              0, 0, 0, 0, h, nullptr, nullptr, nullptr);
        if (!bar || !SetWindowSubclass(bar, BarProc, UINT_PTR(this), DWORD_PTR(this)))
            return false;
        SendMessageW(bar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SendMessageW(bar, TB_SETEXTENDEDSTYLE, TBSTYLE_EX_MIXEDBUTTONS, TBSTYLE_EX_MIXEDBUTTONS);
        SendMessageW(bar, TB_SETMAXTEXTROWS, 0, 0);
        const auto names = SendMessageW(bar, TB_ADDSTRINGW, 0, LPARAM(L"关闭\0最小化\0最大化或还原\0"));
        TBBUTTON buttons[3]{};
        for (UINT i = 0; i < 3; ++i) {
            buttons[i].iBitmap = i;
            buttons[i].idCommand = first + i;
            buttons[i].fsState = TBSTATE_ENABLED;
            buttons[i].iString = names < 0 ? -1 : names + i;
        }
        return SendMessageW(bar, TB_ADDBUTTONSW, 3, LPARAM(buttons)) && Layout();
    }
    void Show() {
        if (Child()) {
            ShowWindow(bar, SW_SHOWNOACTIVATE);
            RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        }
    }
    void Stop(bool destroy) {
        const auto old = source;
        source = nullptr;
        if (old)
            RemoveWindowSubclass(old, SurfaceProc, UINT_PTR(this));
        if (Child()) {
            RemoveWindowSubclass(bar, BarProc, UINT_PTR(this));
            if (!destroy)
                DestroyWindow(bar);
        }
        bar = dock = root = nullptr;
        lights.Clear();
    }
    ~SystemToolbar() {
        Stop(false);
    }
    void Paint() {
        if (painting || layingOut || !Ready() || IsIconic(root) || !IsWindowVisible(source))
            return;
        painting = true;
        PaintSurface(root, source, [this] { return Ready(); }, offset);
        // Ribbon can paint the old icon through the frame DC after the
        // child was painted. Finish this pass with the toolbar on top.
        if (Ready()) {
            const auto dc = GetDC(bar);
            if (dc) {
                Draw(dc);
                ReleaseDC(bar, dc);
            }
        }
        painting = false;
    }
    HWND Toolbar() const {
        return bar;
    }
    LRESULT Center(int index, bool horizontal) const {
        RECT rect{};
        if (!Ready() || index < 0 || index > 2 || !SendMessageW(bar, TB_GETITEMRECT, index, LPARAM(&rect)))
            return 0;
        MapWindowPoints(bar, nullptr, reinterpret_cast<POINT *>(&rect), 2);
        return horizontal ? rect.left + (rect.right - rect.left) / 2 : rect.top + (rect.bottom - rect.top) / 2;
    }
    LRESULT Size(bool horizontal) const {
        RECT box{};
        return Ready() && GetClientRect(bar, &box) ? (horizontal ? box.right : box.bottom) : 0;
    }
    template <class Allowed> void Sync(Allowed allowed) {
        if (!Ready())
            return;
        for (UINT id = first; id < first + 3 && Ready(); ++id) {
            const bool enable = allowed(id);
            if (Ready() && bool(SendMessageW(bar, TB_ISBUTTONENABLED, id, 0)) != enable)
                SendMessageW(bar, TB_ENABLEBUTTON, id, enable);
        }
    }
    LRESULT Hit(WPARAM w, LPARAM l, LRESULT host) {
        if (probing || !Ready())
            return host;
        if (host >= HTLEFT && host <= HTBOTTOMRIGHT)
            return host;
        POINT cursor{short(LOWORD(l)), short(HIWORD(l))};
        RECT box{};
        if (GetWindowRect(bar, &box) && PtInRect(&box, cursor))
            return HTCLIENT;
        if (DwmCaption::RetiredHit(root, w, l, host))
            return HTCAPTION;
        if (Translate(cursor)) {
            probing = true;
            const auto role = SendMessageW(source, WM_NCHITTEST, w, MAKELPARAM(cursor.x, cursor.y));
            probing = false;
            return role == HTCLIENT ? HTCLIENT : HTCAPTION;
        }
        if (host != HTCLIENT)
            return host;
        probing = true;
        const auto hit = SendMessageW(source, WM_NCHITTEST, w, l);
        probing = false;
        return hit == HTCAPTION && Ready() ? HTCAPTION : host;
    }
    bool Forward(UINT msg, WPARAM w, LPARAM l) {
        if (msg < WM_MOUSEMOVE || msg > WM_MBUTTONDBLCLK || probing || !Ready())
            return false;
        const auto capture = GetCapture();
        if (capture && capture != source)
            return false;
        POINT p{short(LOWORD(l)), short(HIWORD(l))};
        RECT band{};
        if (!ClientToScreen(root, &p) || !GetWindowRect(dock, &band) || (!capture && p.y >= band.top))
            return false;
        Translate(p);
        probing = true;
        const auto hit = SendMessageW(source, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y));
        probing = false;
        if ((hit != HTCLIENT && !capture) || !Ready() || !ScreenToClient(source, &p))
            return false;
        SendMessageW(source, msg, w, MAKELPARAM(p.x, p.y));
        return true;
    }
};
} // namespace styler::windows_ribbon
