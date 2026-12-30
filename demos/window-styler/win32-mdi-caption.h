#pragma once
#include "native-caption-access.h"
#include "native-composed-frame.h"
#include "native-frame-link.h"
#include "native-menu-paint.h"
#include "native-zoom-menu.h"
#include <windowsx.h>

namespace styler::win32_mdi {
// A classic MDI frame and the active document share one USER32 menu. Never
// substitute a private HMENU: DefFrameProc merges into the application's bar.
class Caption final : public FrameTitle {
    static constexpr UINT first = 0xefa0, label = first + 3;
    HWND root;
    const bool allowEmpty;
    HMENU menu{};
    MENUITEMINFOW leading{};
    ComposedCaptionFrame frame;
    Lights lights;
    NativeMenuOrigin bodyOrigin;
    winrt::com_ptr<IAccessible> hidden;
    int width{}, glyph{}, count{};
    UINT controls{}, slots{}, disabledByFrame{}, disabledByHost{};
    HMENU permissionMenu{};
    mutable InitialZoomMenu zoomState;
    SystemZoomMenu zoomLoop;
    bool rtl{}, positional{}, tracking{}, popup{}, interrupted{}, writing{};
    UINT pending{}, slot{}, action{};
    TitleSelectionBounds selectionBounds;
    unsigned revision{}, selected{}, ticket{};
    HMENU origin{};
    static UINT Expire() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.MdiFrame.EndSelection.v1");
        return message;
    }
    bool Has(UINT id) const {
        return id == label || (controls & (1u << (id - first)));
    }
    UINT At(UINT id) const {
        UINT position = 0;
        for (UINT i = first; i < id; ++i)
            if (Has(i))
                ++position;
        return rtl ? slots - 1 - position : position;
    }
    UINT Command(UINT id) const {
        return id == first ? SC_CLOSE : id == first + 1 ? SC_MINIMIZE : IsZoomed(root) ? SC_RESTORE : SC_MAXIMIZE;
    }
    UINT Mask() const {
        const auto style = DWORD(GetWindowLongW(root, GWL_STYLE));
        const auto ex = GetWindowLongW(root, GWL_EXSTYLE);
        if ((style & (WS_CAPTION | WS_CHILD | WS_SYSMENU)) !=
                DWORD(WS_SYSMENU | (frame.retiredDialogFrame ? WS_BORDER : WS_CAPTION)) ||
            (ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)))
            return 0;
        return 1u | ((style & WS_MINIMIZEBOX) ? 2u : 0u) | ((style & WS_MAXIMIZEBOX) ? 4u : 0u);
    }
    bool Allowed(UINT id) const {
        if (id == first + 2)
            return IsWindowEnabled(root) && zoomState.Enabled(root, Command(id));
        return IsWindowEnabled(root) && !(id == first && (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE)) &&
               !(GetMenuState(GetSystemMenu(root, FALSE), Command(id), MF_BYCOMMAND) & MFS_DISABLED);
    }
    bool Own(UINT id, ULONG_PTR data) const {
        return data == reinterpret_cast<ULONG_PTR>(this) && id >= first && id <= label;
    }
    bool Head(const MENUITEMINFOW &item) const {
        // A popup's drawing context is host-owned and can change with the
        // skin. Only the system icon uses dwItemData as the document HWND.
        return item.hSubMenu == leading.hSubMenu && item.wID == leading.wID && (item.fType & MFT_MENUBREAK) &&
               (leading.hbmpItem != HBMMENU_SYSTEM || item.dwItemData == leading.dwItemData);
    }
    bool OwnBreak(const MENUITEMINFOW &item, UINT index) const {
        if (Head(item))
            return true;
        if (leading.hbmpItem == HBMMENU_SYSTEM || !(item.fType & MFT_MENUBREAK) || !item.hSubMenu)
            return false;
        // A host may renumber a popup or replace its submenu in place.
        // Keep Current() strict so the revised bar is checked for collisions.
        if (item.hSubMenu == leading.hSubMenu)
            return true;
        if (index != slots || !leading.wID || leading.wID == UINT(-1) || item.wID != leading.wID)
            return false;
        // An ordinal alone cannot establish ownership. Reject a moved
        // original and ambiguous IDs before clearing a replacement's break.
        const int n = GetMenuItemCount(menu);
        for (int i = 0; i < n; ++i) {
            if (UINT(i) == index)
                continue;
            auto peer = Item();
            if (!GetMenuItemInfoW(menu, i, TRUE, &peer) || peer.hSubMenu == leading.hSubMenu || peer.wID == leading.wID)
                return false;
        }
        return true;
    }
    void Permissions() {
        if (!menu || GetMenu(root) != menu)
            return;
        for (UINT id = first; id < label; ++id) {
            if (!Has(id))
                continue;
            auto item = Item();
            if (!GetMenuItemInfoW(menu, At(id), TRUE, &item) || !Own(item.wID, item.dwItemData) || item.wID != id)
                continue;
            const bool enable = Allowed(id);
            const UINT bit = 1u << (id - first);
            const bool disabled = (item.fState & MFS_DISABLED) != 0;
            // The host can gray an individual slot while the menu is open.
            // Cancel the queued action even if the host restores the slot
            // before WM_COMMAND arrives. Undo only our own temporary bans.
            if ((!enable || disabled) && pending == id && selected == revision)
                ++revision;
            if (!disabled)
                disabledByFrame &= ~bit;
            if (disabled) {
                if (enable && (disabledByFrame & bit) &&
                    EnableMenuItem(menu, At(id), MF_BYPOSITION | MF_ENABLED) != UINT(-1))
                    disabledByFrame &= ~bit;
            } else if (!enable && EnableMenuItem(menu, At(id), MF_BYPOSITION | MF_GRAYED) != UINT(-1)) {
                disabledByFrame |= bit;
            }
        }
    }
    NativeMenuPaint Paint() const {
        return {root, lights, first, label, slots - 1, width, glyph, rtl, false, nullptr, CLR_INVALID,
                lights.firstInset};
    }
    void MeasureWidth(const RECT &bounds) {
        RECT trim{};
        if (IsIconic(root) || !AdjustWindowRectExForDpi(&trim, GetWindowLongW(root, GWL_STYLE), FALSE,
                                                        GetWindowLongW(root, GWL_EXSTYLE), lights.dpi))
            return;
        const int available = bounds.right - bounds.left - (trim.right - trim.left);
        if (available <= 0 || available == width)
            return;
        width = available;
        // USER32 caches owner-draw measurements. Recreate only the label
        // when the available width changes; leave the selected command alone.
        const UINT pos = At(label);
        auto text = Item();
        if (!GetMenuItemInfoW(menu, pos, TRUE, &text) || !Own(text.wID, text.dwItemData) || text.wID != label)
            return;
        text.fMask = MIIM_ID | MIIM_DATA | MIIM_FTYPE | MIIM_STATE;
        if (RemoveMenu(menu, pos, MF_BYPOSITION) && !InsertMenuItemW(menu, pos, TRUE, &text))
            ++revision;
    }

  public:
    explicit Caption(HWND window, bool empty = false) : root(window), allowEmpty(empty) {
        zoomState.Capture(window);
        bodyOrigin.Capture(window);
    }
    bool Current() const override {
        bool mode{};
        if (!menu || GetMenu(root) != menu || Mask() != controls || GetMenuItemCount(menu) != count ||
            GetDpiForWindow(root) != lights.dpi || rtl != !!(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ||
            !Row::ReadMode(menu, mode) || mode != positional)
            return false;
        auto head = Item();
        if (count > int(slots) && (!GetMenuItemInfoW(menu, slots, TRUE, &head) || !Head(head)))
            return false;
        for (UINT id = first; id <= label; ++id) {
            if (!Has(id))
                continue;
            auto item = Item();
            if (!GetMenuItemInfoW(menu, At(id), TRUE, &item) || !Own(item.wID, item.dwItemData) || item.wID != id ||
                item.hSubMenu || item.fType != MFT_OWNERDRAW ||
                (id != label && item.hbmpItem != lights.dots[id - first]))
                return false;
        }
        return true;
    }
    UINT Insert(bool merged) override {
        const auto bar = GetMenu(root);
        const int n = GetMenuItemCount(bar);
        controls = Mask();
        slots = 2 + !!(controls & 2) + !!(controls & 4);
        if (!controls || n < (allowEmpty ? 0 : 1) || !Expire() || !Row::ReadMode(bar, positional))
            return 0;
        for (UINT id = first; id <= label; ++id)
            if (GetMenuState(bar, id, MF_BYCOMMAND) != UINT(-1))
                return 0;
        if (!merged) {
            for (int i = 0; i < n; ++i) {
                auto business = Item();
                if (!GetMenuItemInfoW(bar, i, TRUE, &business) || !Row::BusinessPopup(business))
                    return 0;
            }
        }
        leading = Item();
        const UINT dpi = GetDpiForWindow(root);
        // The caption and the document each own their own row. Only the
        // frame's close slot reserves space, inside its physical left edge.
        RECT client{};
        int inset = GetClientRect(root, &client) && client.right >= 5 * LampWidth(dpi) ? MulDiv(8, dpi, 96) : 0;
        UINT edge{};
        if (inset && !IsZoomed(root) &&
            SUCCEEDED(DwmGetWindowAttribute(root, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS, &edge, sizeof(edge))) &&
            edge <= UINT(inset))
            inset -= int(edge);
        if ((n && (!GetMenuItemInfoW(bar, 0, TRUE, &leading) || (leading.fType & MFT_MENUBREAK))) ||
            !lights.Prepare(dpi, inset))
            return 0;
        rtl = (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        glyph = LampWidth(dpi);
        menu = bar;
        count = n + slots;
        MENUITEMINFOW split{sizeof(split), MIIM_FTYPE};
        split.fType = leading.fType | MFT_MENUBREAK;
        const bool icon = leading.hbmpItem == HBMMENU_SYSTEM;
        if (n && (!SetMenuItemInfoW(menu, 0, TRUE, &split) || (icon && !Bitmap(menu, 0, HBMMENU_CALLBACK)))) {
            Remove();
            return 0;
        }
        if (permissionMenu != bar)
            disabledByHost = 0;
        permissionMenu = bar;
        disabledByFrame = 0;
        UINT inserted = 0;
        for (; inserted < slots; ++inserted) {
            auto item = Item();
            item.wID = first;
            while (item.wID < label && (!Has(item.wID) || At(item.wID) != inserted))
                ++item.wID;
            item.dwItemData = reinterpret_cast<ULONG_PTR>(this);
            item.fType = MFT_OWNERDRAW;
            item.fState = MFS_GRAYED;
            if (item.wID != label) {
                const UINT bit = 1u << (item.wID - first);
                item.hbmpItem = lights.dots[item.wID - first];
                if (!(disabledByHost & bit)) {
                    if (Allowed(item.wID))
                        item.fState = MFS_ENABLED;
                    else
                        disabledByFrame |= bit;
                }
            }
            if (!InsertMenuItemW(menu, inserted, TRUE, &item))
                break;
        }
        const bool ready = !icon || Bitmap(menu, inserted, HBMMENU_SYSTEM);
        if (!ready || inserted != slots || !Current()) {
            Remove();
            return 0;
        }
        ++revision;
        return slots;
    }
    void Remove() override {
        ++revision;
        for (int i = GetMenuItemCount(menu) - 1; i >= 0; --i) {
            auto item = Item();
            if (!GetMenuItemInfoW(menu, i, TRUE, &item))
                continue;
            if (Own(item.wID, item.dwItemData) && !item.hSubMenu) {
                // Rebuilding this bar can move the same command to a new
                // ordinal. Carry only explicit host restrictions across it.
                if (item.wID != label) {
                    const UINT bit = 1u << (item.wID - first);
                    if ((item.fState & MFS_DISABLED) && !(disabledByFrame & bit))
                        disabledByHost |= bit;
                    else
                        disabledByHost &= ~bit;
                }
                RemoveMenu(menu, i, MF_BYPOSITION);
            } else if (count > int(slots) && OwnBreak(item, i)) {
                item.fMask = MIIM_FTYPE;
                item.fType &= ~MFT_MENUBREAK;
                SetMenuItemInfoW(menu, i, TRUE, &item);
                if (leading.hbmpItem == HBMMENU_SYSTEM && item.hbmpItem == HBMMENU_CALLBACK)
                    Bitmap(menu, i, HBMMENU_SYSTEM);
            }
        }
        menu = nullptr;
    }
    bool Publish(bool active) override {
        writing = true;
        bool ready = active && (frame.retiredDialogFrame || frame.RetireProxy(root)) && frame.retiredDialogFrame;
        if (!ready)
            frame.Restore(root);
        writing = false;
        return ready;
    }
    bool Active() const {
        return menu && frame.retiredDialogFrame;
    }
    // Controller diagnostics only, after USER32 has arranged the menu.
    int LampCenter(LPARAM index, bool horizontal) const {
        if (index < 0 || index > 2 || !Active() || !Current())
            return 0;
        const UINT id = first + UINT(index);
        RECT item{};
        if (!Has(id) || !GetMenuItemRect(root, menu, At(id), &item))
            return 0;
        return horizontal ? (item.left + Paint().Inset(id, item.right - item.left) + item.right) / 2
                          : (item.top + item.bottom) / 2;
    }
    int LampExtent(bool horizontal) const {
        if (!Active() || !Current())
            return 0;
        int extent = 0;
        for (UINT id = first; id < label; ++id) {
            if (!Has(id))
                continue;
            RECT item{};
            if (!GetMenuItemRect(root, menu, At(id), &item))
                return 0;
            if (!horizontal)
                return item.bottom - item.top;
            extent += item.right - item.left;
        }
        return extent;
    }
    LRESULT Dispatch(UINT msg, WPARAM w, LPARAM l) {
        auto area = msg == WM_NCCALCSIZE && l && bodyOrigin.dpi ? reinterpret_cast<RECT *>(l) : nullptr;
        const LONG top = area ? area->top : 0;
        const auto result = frame.Route(root, msg, w, l, [&] { return MenuMessage(msg, w, l); },
                                        [&] { return IsWindow(root); });
        if ((area || msg == WM_NCPAINT || msg == WM_NCACTIVATE || msg == WM_PRINT) &&
            Active() && bodyOrigin.dpi && GetMenu(root) == menu) {
            if (area && bodyOrigin.Preserve(root, *area, top, count > int(slots)))
                return 0;
            if (msg == WM_NCPAINT || msg == WM_NCACTIVATE)
                bodyOrigin.Fill(root, menu, nullptr);
            if (msg == WM_PRINT && w && (l & PRF_NONCLIENT))
                bodyOrigin.Fill(root, menu, nullptr, reinterpret_cast<HDC>(w));
        }
        return result;
    }
    LRESULT MenuMessage(UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_EXITMENULOOP)
            zoomLoop.Observe(root, msg, w, &zoomState);
        if (msg == WM_MEASUREITEM && !w && l) {
            auto &item = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
            if (item.CtlType == ODT_MENU && Own(item.itemID, item.itemData)) {
                Paint().Measure(item);
                return TRUE;
            }
        }
        if (msg == WM_DRAWITEM && !w && l) {
            auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
            if (item.CtlType == ODT_MENU && Own(item.itemID, item.itemData) &&
                reinterpret_cast<HMENU>(item.hwndItem) == menu)
                return Paint().Draw(item);
        }
        if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l && !writing)
            return NativeCaptionFrame::AfterStyle(
                root, w, l, [&] { return IsWindow(root) && Active(); },
                [&](STYLESTRUCT &style) { frame.GuardRefresh(style); });
        if (msg == WM_GETMINMAXINFO && l && Active())
            return frame.AfterLimits(root, w, l, [&] { return Active(); });
        if (msg == WM_WINDOWPOSCHANGING && l && Active()) {
            const auto result = DefSubclassProc(root, msg, w, l);
            if (Active())
                LimitNativeMaximize(root, *reinterpret_cast<WINDOWPOS *>(l));
            return result;
        }
        if (msg == WM_ENTERMENULOOP) {
            ++ticket;
            pending = 0;
            tracking = true;
            interrupted = false;
            popup = w != 0;
        }
        // USER32 can repeat the highlight after a move or resize. Keep the
        // origin so a late lamp cannot reach a business item with the same ID.
        if (pending && (selectionBounds.Changed(root, msg, l) || TitleEscape(msg, w)))
            interrupted = true;
        if (msg == WM_MENUSELECT && tracking && l) {
            pending = 0;
            const auto id = LOWORD(w);
            if (!popup && id >= first && id < label && Has(id) && !(HIWORD(w) & (MF_POPUP | MFS_DISABLED)) &&
                reinterpret_cast<HMENU>(l) == menu && Current() && Allowed(id) &&
                !(GetMenuState(menu, At(id), MF_BYPOSITION) & MFS_DISABLED)) {
                pending = id;
                selectionBounds.Capture(root);
                selected = revision;
                action = Command(id);
                origin = positional ? menu : nullptr;
                slot = At(id);
            }
        }
        if (msg == WM_EXITMENULOOP) {
            tracking = false;
            if (pending && !PostMessageW(root, Expire(), ticket, 0))
                pending = 0;
        }
        if (msg == Expire()) {
            if (pending && w == ticket && (l || !PostMessageW(root, Expire(), ticket, 1)))
                pending = 0;
            return 0;
        }
        if (pending && !tracking &&
            (origin ? (msg == WM_MENUCOMMAND && w == slot && reinterpret_cast<HMENU>(l) == origin)
                    : (msg == WM_COMMAND && w == pending && !l))) {
            const UINT id = pending;
            pending = 0;
            if (!interrupted && selected == revision && Current() && Allowed(id) && action == Command(id) &&
                !(GetMenuState(menu, At(id), MF_BYPOSITION) & MFS_DISABLED))
                SendMessageW(root, WM_SYSCOMMAND, action, 0);
            return 0;
        }
        if ((pending == first + 2 && ZoomChanged(root, msg, action)) || TitleDismissed(msg, w, l) ||
            TitlePaletteChanged(msg, w) || msg == WM_THEMECHANGED || msg == WM_DPICHANGED || msg == WM_STYLECHANGED ||
            (msg == WM_ENABLE && !w))
            ++revision;
        if (!Active())
            return DefSubclassProc(root, msg, w, l);
        if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR) {
            if (const auto result = styler::HiddenCaption::Reply(w, hidden))
                return result;
        }
        if (msg == WM_NCHITTEST) {
            const auto result = DefSubclassProc(root, msg, w, l);
            if (result != HTMENU || !Active())
                return result;
            const POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            RECT text{};
            if (GetMenuItemRect(root, menu, At(label), &text) && point.y >= text.top && point.y < text.bottom) {
                const int index = MenuItemFromPoint(root, menu, point);
                if (index < 0 || index == int(At(label)))
                    return HTCAPTION;
            }
            return result;
        }
        if (msg == WM_NCCALCSIZE && l && !tracking)
            MeasureWidth(*reinterpret_cast<const RECT *>(l));
        if (msg == WM_NCPAINT || msg == WM_ENABLE)
            Permissions();
        const auto result = DefSubclassProc(root, msg, w, l);
        if (Active() &&
            (msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_UNINITMENUPOPUP || msg == WM_EXITMENULOOP))
            Permissions();
        if (Active() && msg == WM_SETTEXT && IsWindowVisible(root))
            RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_NOCHILDREN);
        return result;
    }
};
} // namespace styler::win32_mdi
