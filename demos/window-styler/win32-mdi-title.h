#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <windows.h>

#include <commctrl.h>
#include "native-display-events.h"
#include "caption-light.h"

// C++17, comctl32/user32/gdi32. One session per classic MDI frame, on
// its UI thread. The host reserves menu IDs 0xefe0..0xefe2 and refers to
// popups by handle. The standard document menu changes position in LTR.
namespace styler::win32_mdi {
// A host using the automatic adapter has no Session pointer. Ask the
// frame for the original popup on its UI thread, including in menu callbacks.
inline UINT NativePopupMessage() {
    static const UINT id = RegisterWindowMessageW(L"Macdows.WindowChanger.Win32Mdi.NativePopup.v1");
    return id;
}
inline HMENU NativePopupAt(HWND frame, HMENU bar, int index) {
    if (!bar || index < 0 || GetWindowThreadProcessId(frame, nullptr) != GetCurrentThreadId() || GetMenu(frame) != bar)
        return nullptr;
    auto adapter = GetPropW(frame, L"Macdows.WindowStyler.Adapter.v1");
    if (!adapter)
        return GetSubMenu(bar, index);
    if (reinterpret_cast<UINT_PTR>(adapter) != 295 || !NativePopupMessage())
        return nullptr;
    return reinterpret_cast<HMENU>(SendMessageW(frame, NativePopupMessage(), index, reinterpret_cast<LPARAM>(bar)));
}

// The bitmap has no position in the frame. USER32 measures and lays out all
// menu items. Only the pixels inside an individual item are generated here.
inline int LampWidth(UINT dpi) {
    return MulDiv(20, dpi, 96);
}
inline int LampHeight(UINT dpi) {
    return MulDiv(14, dpi, 96);
}
inline HBITMAP DotInSlot(UINT dpi, DWORD rgb, int width, int side, int inset = 0,
                         const light::Face *face = nullptr) {
    if (!dpi || inset < 0 || width <= inset || side <= 0)
        return nullptr;
    const double radius = 6.0 * dpi / 96;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -side;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *pixels{};
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap)
        return nullptr;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < width; ++x) {
            const auto dx = x + .5 - (width + inset) * .5, dy = y + .5 - side * .5;
            const auto alpha = unsigned(255 * std::clamp(radius + .5 - std::hypot(dx, dy), 0., 1.));
            static_cast<DWORD *>(pixels)[y * width + x] =
                face ? face->pixel(dx, dy, radius) : (alpha << 24) | light::Mix(0, rgb, alpha);
        }
    return bitmap;
}

inline HBITMAP Dot(UINT dpi, DWORD rgb, bool menuSlot = false) {
    const int side = LampHeight(dpi);
    return DotInSlot(dpi, rgb, menuSlot ? LampWidth(dpi) : side, side);
}

// A system palette switch can redraw a menu without WM_THEMECHANGED.
// Ignore unrelated settings broadcasts, e.g. keyboard or mouse preferences.
inline bool TitlePaletteChanged(UINT msg, WPARAM w) {
    return msg == WM_SYSCOLORCHANGE || TitleDisplayChanged(msg) ||
           (msg == WM_SETTINGCHANGE && (w == SPI_SETHIGHCONTRAST || w == SPI_SETNONCLIENTMETRICS));
}

// A queued lamp selection belongs to the uninterrupted presentation that
// received the press. Activation can return before USER32 sends WM_COMMAND.
// Escape can end a sizing loop without a single position change. Programmatic
// moves can instead change the bounds without entering the system loop.
inline bool TitleMoveOrResize(UINT msg, LPARAM l) {
    if (msg == WM_ENTERSIZEMOVE)
        return true;
    constexpr UINT unchanged = SWP_NOMOVE | SWP_NOSIZE;
    return msg == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & unchanged) != unchanged;
}
// Repeated WINDOWPOS notifications are common during activation. Compare
// with the rectangle at selection, so a real move (even a round trip)
// cancels the command but a redundant frame pass does not.
struct TitleSelectionBounds {
    RECT frame{}, client{};
    bool valid{};
    void Capture(HWND root) {
        valid = GetWindowRect(root, &frame) && GetClientRect(root, &client);
    }
    bool Changed(HWND root, UINT msg, LPARAM l) const {
        if (!TitleMoveOrResize(msg, l)) return false;
        RECT now{}, body{};
        return msg == WM_ENTERSIZEMOVE || !valid || !GetWindowRect(root, &now) || !EqualRect(&frame, &now) ||
               !GetClientRect(root, &body) || !EqualRect(&client, &body);
    }
};
inline bool TitleEscape(UINT msg, WPARAM w) {
    return (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w == VK_ESCAPE;
}
inline bool TitleDismissed(UINT msg, WPARAM w, LPARAM l) {
    // CancelMode can arrive after the menu loop ends and before its
    // queued command. Retain its source so a matching host ID stays separate.
    return TitleEscape(msg, w) || msg == WM_CANCELMODE || (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
           ((msg == WM_ACTIVATEAPP || msg == WM_SHOWWINDOW) && !w) ||
           (msg == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW));
}
// A zoom round trip can finish before USER32 delivers a queued green
// command. Observe the transition itself, even if the final state matches.
inline bool ZoomChanged(HWND root, UINT msg, UINT action) {
    return (msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE) &&
           (IsIconic(root) || (IsZoomed(root) != FALSE) != (action == SC_RESTORE));
}
inline MENUITEMINFOW Item() {
    MENUITEMINFOW item{sizeof(item)};
    item.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_BITMAP | MIIM_ID | MIIM_DATA | MIIM_SUBMENU;
    return item;
}
inline bool Bitmap(HMENU menu, UINT pos, HBITMAP bitmap) {
    MENUITEMINFOW value{sizeof(value), MIIM_BITMAP};
    value.hbmpItem = bitmap;
    return SetMenuItemInfoW(menu, pos, TRUE, &value) != FALSE;
}

struct Row {
    HMENU menu{};
    HWND document{};
    HMENU system{};
    int count{};
    bool rtl{}, positional{};
    // The merged bar may restrict actions independently of the document
    // system menu. Retain the flags for native unmerge and rollback.
    MENUITEMINFOW original[3]{};
    static constexpr UINT commands[]{SC_MINIMIZE, SC_RESTORE, SC_CLOSE};
    static bool ReadMode(HMENU menu, bool &byPosition) {
        MENUINFO info{sizeof(info), MIM_STYLE};
        if (!GetMenuInfo(menu, &info))
            return false;
        byPosition = (info.dwStyle & MNS_NOTIFYBYPOS) != 0;
        return true;
    }
    static bool ByCommand(HMENU menu) {
        bool byPosition{};
        return ReadMode(menu, byPosition) && !byPosition;
    }
    // USER32 keeps the host's popup, its drawing context and its callbacks.
    // Only accept owner drawing on a real popup, never on a command or
    // the three reserved system bitmaps at the end of a merged menu.
    static bool BusinessPopup(const MENUITEMINFOW &item) {
        constexpr UINT allowed = MFT_RIGHTJUSTIFY | MFT_RIGHTORDER | MFT_RADIOCHECK | MFT_OWNERDRAW;
        if (!item.hSubMenu || (item.fType & ~allowed))
            return false;
        if (item.fType & MFT_OWNERDRAW)
            return !item.hbmpItem && item.dwItemData;
        return !item.hbmpItem || item.hbmpItem == HBMMENU_CALLBACK || GetObjectType(item.hbmpItem) == OBJ_BITMAP;
    }
    bool Match(HWND frame, HWND client, bool forms = false, HMENU rebarMenu = nullptr) {
        HMENU candidate = GetMenu(frame);
        int n = GetMenuItemCount(candidate);
        // Without business popups a maximized document still contributes
        // the complete four-item USER32 row (system icon and three commands).
        if (n < 4 || !ReadMode(candidate, positional))
            return false;
        auto icon = Item();
        if (!GetMenuItemInfoW(candidate, 0, TRUE, &icon) || icon.hbmpItem != HBMMENU_SYSTEM || !icon.hSubMenu ||
            icon.wID || !icon.dwItemData || icon.fType || icon.fState)
            return false;
        HWND doc = reinterpret_cast<HWND>(icon.dwItemData);
        if (GetParent(doc) != client || !(GetWindowLongPtrW(doc, GWL_EXSTYLE) & WS_EX_MDICHILD) || !IsZoomed(doc) ||
            GetWindowThreadProcessId(doc, nullptr) != GetCurrentThreadId() ||
            GetSystemMenu(doc, FALSE) != icon.hSubMenu)
            return false;
        for (int i = 1; i < n - 3; ++i) {
            auto item = Item();
            if (!GetMenuItemInfoW(candidate, i, TRUE, &item) || !BusinessPopup(item) || item.hSubMenu == icon.hSubMenu)
                return false;
        }
        HBITMAP expected[]{HBMMENU_MBAR_MINIMIZE, HBMMENU_MBAR_RESTORE, HBMMENU_MBAR_CLOSE};
        for (int i = 0; i < 3; ++i) {
            auto &item = original[i];
            item = Item();
            if (!GetMenuItemInfoW(candidate, n - 3 + i, TRUE, &item) || item.wID != commands[i] ||
                (item.hbmpItem != expected[i] &&
                 !(candidate == rebarMenu && n == 4 && i == 2 && item.hbmpItem == HBMMENU_MBAR_CLOSE_D)) ||
                item.hSubMenu ||
                (item.fType != (MFT_RIGHTJUSTIFY | MFT_OWNERDRAW) &&
                 !((n == 4 || forms) && item.fType == (i ? 0u : MFT_RIGHTJUSTIFY))) ||
                item.dwItemData || (item.fState & ~MFS_DISABLED))
                return false;
        }
        menu = candidate;
        document = doc;
        system = icon.hSubMenu;
        count = n;
        rtl = (GetWindowLongPtrW(frame, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        return true;
    }
};

struct Lights {
    static constexpr auto &palette = light::Palette;
    static constexpr DWORD disabledColor = 0x969696;
    HBITMAP dots[3]{};
    HBITMAP disabledDot{};
    int firstInset{};
    UINT dpi{};
    Lights() = default;
    Lights(const Lights &) = delete;
    Lights &operator=(const Lights &) = delete;
    void Clear() {
        if (disabledDot)
            DeleteObject(disabledDot);
        disabledDot = nullptr;
        for (auto &b : dots) {
            if (b)
                DeleteObject(b);
            b = nullptr;
        }
        dpi = 0;
        firstInset = 0;
    }
    ~Lights() {
        Clear();
    }
    bool Prepare(UINT next, int inset = 0) {
        if (inset < 0 || inset > LampWidth(next))
            return false;
        if (next == dpi && dpi && inset == firstInset)
            return true;
        Lights fresh;
        int i = 0;
        for (DWORD rgb : palette) {
            // USER32 can use hbmpItem instead of WM_MEASUREITEM. Encode
            // the same inset in both representations of the first item.
            const int pad = i == 0 ? inset : 0;
            if (!(fresh.dots[i++] = DotInSlot(next, rgb, LampWidth(next) + pad, LampHeight(next), pad)))
                return false;
        }
        if (!(fresh.disabledDot = Dot(next, disabledColor, true)))
            return false;
        std::swap(disabledDot, fresh.disabledDot);
        std::swap(dots, fresh.dots);
        firstInset = inset;
        dpi = next;
        return true;
    }
};

class Layout {
    Lights lights;
    Row row;
    bool managedMenu{};
    HMENU rebarMenu{};
    HWND rebarCloseDocument{};
    UINT prefix{};
    unsigned generation{};
    struct Permission {
        unsigned revision{};
        bool denied{}, marked{};
    };
    std::array<Permission, 3> permissions{};
    static constexpr int nativeIndex[]{2, 0, 1};
    // Exclude temporary window and document restrictions from handback.
    void RememberHostState(int color, UINT state) {
        auto &permission = permissions[color];
        if (!(state & MFS_DISABLED))
            permission.marked = false;
        if (!permission.marked)
            row.original[nativeIndex[color]].fState = state & MFS_DISABLED;
    }
    bool Owns(const MENUITEMINFOW &item) const {
        // A theme can reset a bitmap without changing the item. Neither
        // a matching command number nor a bitmap alone proves ownership.
        // Forms clears the application data of non-owner-draw items at
        // first show. Its implicit menu uses the exact command/bitmap pair.
        if (managedMenu)
            return !item.hSubMenu && !item.dwItemData && Command(item.wID) && item.hbmpItem &&
                   item.hbmpItem == lights.dots[item.wID - first];
        return !item.hSubMenu && item.dwItemData == reinterpret_cast<ULONG_PTR>(this) &&
               (Command(item.wID) || item.hbmpItem == lights.dots[0] || item.hbmpItem == lights.dots[1] ||
                item.hbmpItem == lights.dots[2]);
    }
    bool Icon(const MENUITEMINFOW &item) const {
        return item.hbmpItem == HBMMENU_SYSTEM && item.hSubMenu == row.system &&
               item.dwItemData == reinterpret_cast<ULONG_PTR>(row.document) && !item.wID;
    }

  public:
    static constexpr UINT first = 0xefe0;
    static UINT Command(UINT id) {
        return id >= first && id < first + 3 ? Row::commands[nativeIndex[id - first]] : 0;
    }
    void RebarMenu(HMENU bar) {
        rebarMenu = bar;
    }
    HMENU RebarMenu() const {
        return rebarMenu;
    }
    void RebarClose(HWND frame, bool allowed) {
        const auto next = allowed && row.menu == rebarMenu ? row.document : nullptr;
        if (rebarCloseDocument == next)
            return;
        rebarCloseDocument = next;
        if (row.menu && row.original[2].hbmpItem == HBMMENU_MBAR_CLOSE_D)
            RefreshPermissions(frame);
    }
    void ManagedMenu(bool managed) {
        managedMenu = managed;
    }
    unsigned Generation() const {
        return generation;
    }
    void CancelSelection() {
        ++generation;
    }
    HWND Document() const {
        return row.document;
    }
    HMENU Bar() const {
        return row.menu;
    }
    bool Mirrored() const {
        return row.rtl;
    }
    bool Positional() const {
        return row.positional;
    }
    // The optional frame caption occupies its own first line of this same
    // menu. Keep the document's native count independent of that line.
    UINT Prefix() const {
        return prefix;
    }
    void Prefix(UINT count) {
        prefix = count;
    }
    UINT Slot(UINT id) const {
        return prefix + (row.rtl ? row.count - 1 - (id - first) : id - first);
    }
    // An HMENU can survive a template rebuild. Check the four owned
    // positions only, without traversing any application popup.
    bool Current(HWND frame, std::array<UINT, 3> *states = nullptr) const {
        bool positional{};
        if (!row.menu || row.menu != GetMenu(frame) ||
            row.rtl != !!(GetWindowLongPtrW(frame, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ||
            GetMenuItemCount(row.menu) != row.count + int(prefix) || !Row::ReadMode(row.menu, positional) ||
            positional != row.positional)
            return false;
        auto icon = Item();
        if (!GetMenuItemInfoW(row.menu, prefix + (row.rtl ? 0 : 3), TRUE, &icon) || !Icon(icon))
            return false;
        for (int color = 0; color < 3; ++color) {
            auto item = Item();
            if (!GetMenuItemInfoW(row.menu, Slot(first + color), TRUE, &item) || !Owns(item) ||
                item.wID != first + color || item.hbmpItem != lights.dots[color] ||
                item.fType != (row.rtl ? MFT_RIGHTJUSTIFY : (prefix && !color ? MFT_MENUBREAK : 0u)))
                return false;
            if (states)
                (*states)[color] = item.fState;
        }
        return true;
    }
    // Only the bitmap density changes on a monitor switch. Keep the real
    // menu items, their selection state and the document popup in place.
    void RefreshDpi(HWND frame, UINT dpi) {
        if (!dpi || dpi == lights.dpi || !Current(frame))
            return;
        Lights next;
        if (!next.Prepare(dpi))
            return;
        for (UINT color = 0; color < 3; ++color) {
            if (!Bitmap(row.menu, Slot(first + color), next.dots[color])) {
                while (color) {
                    --color;
                    Bitmap(row.menu, Slot(first + color), lights.dots[color]);
                }
                return;
            }
        }
        std::swap(lights.disabledDot, next.disabledDot);
        std::swap(lights.dots, next.dots);
        lights.dpi = dpi;
    }
    bool Selectable(HWND frame, UINT id) const {
        std::array<UINT, 3> states{};
        return Command(id) && Current(frame, &states) && !(states[id - first] & MFS_DISABLED);
    }
    unsigned PermissionRevision(UINT id) const {
        return Command(id) ? permissions[id - first].revision : 0;
    }
    // A merged bar and the document system menu are separate HMENUs.
    // Only touch our three verified positions. Never enable a light which
    // was already disabled by the host when the document denied the command.
    bool RefreshPermissions(HWND frame, bool redraw = false) {
        bool changed = false;
        std::array<UINT, 3> states{};
        if (!Current(frame, &states))
            return false;
        const bool blocked =
            !IsWindowEnabled(frame) || !IsWindowEnabled(GetParent(row.document)) || !IsWindowEnabled(row.document);
        for (int color = 0; color < 3; ++color) {
            auto &permission = permissions[color];
            const UINT command = Row::commands[nativeIndex[color]];
            // A new private menu can get the dimmed glyph when the host
            // already moved Close into its rebar. Only the verified enabled
            // original may substitute for that glyph, never a disabled menu.
            const bool dimmed = command == SC_CLOSE && row.original[2].hbmpItem == HBMMENU_MBAR_CLOSE_D;
            const bool restricted = dimmed && (rebarCloseDocument != row.document || row.original[2].fState ||
                                               (GetClassLongW(row.document, GCL_STYLE) & CS_NOCLOSE));
            const bool denied =
                blocked || restricted || (GetMenuState(row.system, command, MF_BYCOMMAND) & MFS_DISABLED) != 0;
            RememberHostState(color, states[color]);
            const bool unavailable = denied || row.original[nativeIndex[color]].fState;
            if (unavailable && !permission.denied)
                ++permission.revision;
            permission.denied = unavailable;
            const bool disabled = (states[color] & MFS_DISABLED) != 0;
            if (disabled == denied || (!denied && !permission.marked))
                continue;
            MENUITEMINFOW item{sizeof(item), MIIM_STATE};
            item.fState = denied ? states[color] | MFS_DISABLED : states[color] & ~MFS_DISABLED;
            if (SetMenuItemInfoW(row.menu, Slot(first + color), TRUE, &item)) {
                permission.marked = denied;
                changed = true;
            }
        }
        // A state edit invalidates USER32's bar metrics. WM_ENABLE, unlike
        // NC paint or a menu loop, need not be followed by a layout pass.
        if (changed && redraw)
            DrawMenuBar(frame);
        return true;
    }
    bool Apply(HWND frame, HWND client) {
        if (row.menu)
            return true;
        Row next;
        if (!next.Match(frame, client, managedMenu, rebarMenu) || !lights.Prepare(GetDpiForWindow(frame)))
            return false;
        auto menu = next.menu;
        const int count = next.count;
        for (UINT id = first; id < first + 3; ++id)
            if (GetMenuState(menu, id, MF_BYCOMMAND) != UINT(-1))
                return false;
        // USER32 reserves index zero while HBMMENU_SYSTEM is present.
        // Keep the original popup attached. No message is dispatched between
        // the temporary bitmap change and restoring the same icon.
        if (!next.rtl && !Bitmap(menu, 0, HBMMENU_CALLBACK))
            return false;
        int added = 0;
        for (; added < 3; ++added) {
            int color = next.rtl ? 2 - added : added;
            auto item = Item();
            item.fType = next.rtl ? MFT_RIGHTJUSTIFY : 0;
            item.fState = next.original[nativeIndex[color]].fState;
            item.hbmpItem = lights.dots[color];
            item.wID = first + color;
            if (!managedMenu)
                item.dwItemData = reinterpret_cast<ULONG_PTR>(this);
            if (!InsertMenuItemW(menu, next.rtl ? count - 3 + added : added, TRUE, &item))
                break;
        }
        bool iconReady = next.rtl || Bitmap(menu, added, HBMMENU_SYSTEM);
        int removed = 0;
        if (added == 3 && iconReady) {
            for (; removed < 3; ++removed)
                if (!RemoveMenu(menu, count + 2 - removed, MF_BYPOSITION))
                    break;
            if (removed == 3) {
                row = next;
                permissions = {};
                ++generation;
                return true;
            }
        }
        while (added)
            RemoveMenu(menu, (next.rtl ? count - 3 : 0) + (--added), MF_BYPOSITION);
        if (!iconReady)
            Bitmap(menu, 0, HBMMENU_SYSTEM);
        for (int i = 3 - removed; i < 3; ++i)
            InsertMenuItemW(menu, UINT(-1), TRUE, &next.original[i]);
        return false;
    }
    void ReleaseBitmaps() {
        if (!row.menu)
            lights.Clear();
    }
    bool Restore() {
        HMENU menu = row.menu;
        if (!menu)
            return true;
        if (IsMenu(menu)) {
            std::array<int, 3> positions{};
            int found = 0;
            bool icon = false, canComplete = true;
            std::array<bool, 3> present{};
            int last = -1, tail = 0;
            const int n = GetMenuItemCount(menu);
            for (int i = 0; i < n; ++i) {
                auto item = Item();
                if (!GetMenuItemInfoW(menu, i, TRUE, &item))
                    return false;
                const int previousTail = tail;
                if (Owns(item) && found < 3) {
                    if (Command(item.wID) && item.hbmpItem == lights.dots[item.wID - first])
                        RememberHostState(item.wID - first, item.fState);
                    positions[found++] = i;
                } else if (Icon(item))
                    icon = true;
                else if (!item.hSubMenu) {
                    for (int j = 0; j < 3; ++j) {
                        const auto &original = row.original[j];
                        if (item.wID != original.wID)
                            continue;
                        // Only complete an ordered suffix of native bitmaps.
                        // A command number alone can belong to the host.
                        if (item.hbmpItem != original.hbmpItem || item.fType != original.fType || item.dwItemData ||
                            j <= last)
                            canComplete = false;
                        present[j] = true;
                        last = j;
                        ++tail;
                        break;
                    }
                }
                if (previousTail && tail == previousTail)
                    canComplete = false;
            }
            // The host may republish just one or two controls before a
            // redraw. Keep their live state, including disabled commands.
            // Insert only missing entries, after all surviving light items,
            // so their recorded positions are still valid during rollback.
            if (found && icon && canComplete && tail < 3) {
                const int start = n - tail;
                for (int i = 0; i < 3; ++i) {
                    if (present[i])
                        continue;
                    if (!InsertMenuItemW(menu, start + i, TRUE, &row.original[i])) {
                        while (i > 0) {
                            --i;
                            if (!present[i])
                                RemoveMenu(menu, start + i, MF_BYPOSITION);
                        }
                        return false;
                    }
                }
            }
            while (found)
                if (!RemoveMenu(menu, positions[--found], MF_BYPOSITION))
                    return false;
        }
        row = {};
        return true;
    }
};

// A runtime binding may also own the frame's caption. Standalone
// document hosts retain their original menu and caption semantics.
struct FrameTitle {
    virtual bool Current() const = 0;
    virtual UINT Insert(bool merged) = 0;
    virtual void Remove() = 0;
    virtual bool Publish(bool active) = 0;
};

// A single frame with a standard MDICLIENT. The owning object outlives
// callbacks, including nested WM_SIZE/WM_NCCALCSIZE and menu tracking.
class Session {
  protected:
    // A controller binding may be destroyed by the frame or client from
    // inside a nested document callback. Release only after the outer call.
    using Activity = void (*)(Session &, bool);
    Activity activity{};
    bool Running() const {
        return frame != nullptr;
    }
    using DocumentHook = void(WINAPI *)(HWND, BOOL);
    DocumentHook documentHook{};
    bool externalHost{};
    FrameTitle *caption{};
    void RebarMenu(HMENU bar) {
        layout.RebarMenu(bar);
    }
    void RebarClose(bool allowed) {
        layout.RebarClose(frame, allowed);
    }
    void RefreshTitle() {
        Sync();
    }

  private:
    Layout layout;
    HWND frame{}, client{};
    bool routingMenuKey{}, selectingFirst{}, tracking{}, popupLoop{}, popupSelection{};
    unsigned ticket{};
    static UINT PagesReady() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.Win32Mdi.PagesReady.v1");
        return message;
    }
    static UINT Expire() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowChanger.Win32Mdi.EndSelection.v1");
        return message;
    }
    unsigned selectedGeneration{}, selectedPermission{};
    UINT selected{}, selectedSlot{};
    HMENU selectedBar{};
    static constexpr WORD menuToken = 0xe001;
    static LRESULT CALLBACK Handle(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR value) {
        if (msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE || msg == WM_SETCURSOR || msg == WM_NCHITTEST ||
            msg == WM_PAINT || msg == WM_ERASEBKGND || msg == WM_TIMER)
            return DefSubclassProc(hwnd, msg, w, l);
        // Look up the binding on the root before dereferencing child data.
        // Reparented documents cannot keep a dead session alive.
        DWORD_PTR owner{};
        if (!GetWindowSubclass(GetAncestor(hwnd, GA_ROOT), Handle, 1, &owner) || owner != value) {
            RemoveWindowSubclass(hwnd, Handle, 1);
            return DefSubclassProc(hwnd, msg, w, l);
        }
        auto &self = *reinterpret_cast<Session *>(value);
        const auto notify = self.activity;
        if (notify)
            notify(self, true);
        const auto result = self.OnMessage(hwnd, msg, w, l);
        if (notify)
            notify(self, false); // may release self
        return result;
    }
    bool Bind(HWND hwnd) {
        DWORD_PTR value{};
        if (GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId())
            return false;
        if (GetWindowSubclass(hwnd, Handle, 1, &value))
            return value == reinterpret_cast<DWORD_PTR>(this);
        if (!SetWindowSubclass(hwnd, Handle, 1, reinterpret_cast<DWORD_PTR>(this)))
            return false;
        if (documentHook && Document(hwnd))
            documentHook(hwnd, TRUE);
        return true;
    }
    void Unbind(HWND hwnd) {
        DWORD_PTR value{};
        if (hwnd && GetWindowSubclass(hwnd, Handle, 1, &value) && value == reinterpret_cast<DWORD_PTR>(this)) {
            if (documentHook && hwnd != frame && hwnd != client)
                documentHook(hwnd, FALSE);
            RemoveWindowSubclass(hwnd, Handle, 1);
        }
    }
    bool Document(HWND hwnd) const {
        return GetParent(hwnd) == client && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_MDICHILD);
    }
    bool syncing{};
    void DropPrefix() {
        if (!layout.Prefix())
            return;
        caption->Remove();
        layout.Prefix(0);
        layout.CancelSelection();
    }
    bool NativeOrder() {
        DropPrefix();
        return layout.Restore();
    }
    void Sync() {
        if (!frame || !client || syncing)
            return;
        if (layout.Prefix()) {
            if (caption->Current() && (!layout.Bar() || layout.RefreshPermissions(frame)))
                return;
            DropPrefix();
        }
        if (layout.Bar() && !layout.RefreshPermissions(frame) && !layout.Restore())
            return;
        if (!layout.Bar() && layout.Apply(frame, client)) {
            if (!Bind(layout.Document()))
                layout.Restore();
            else
                layout.RefreshPermissions(frame);
        }
        if (caption) {
            syncing = true;
            // Command-bar hosts may clear the frame menu as the last
            // document closes. Keep the retired caption throughout this
            // transition. Never replace a menu supplied by the host.
            auto owned = layout.RebarMenu();
            if (owned && !GetMenu(frame) && GetMenuItemCount(owned) == 0) {
                SetMenu(frame, owned);
                if (!frame || !client) {
                    syncing = false;
                    return;
                }
            }
            layout.Prefix(caption->Insert(layout.Bar() != nullptr));
            if (!caption->Publish(layout.Prefix() != 0))
                DropPrefix();
            syncing = false;
        }
    }
    LRESULT OnMessage(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        // A child may refresh independently without notifying the frame.
        // Its merged controls belong to the old theme until the next selection.
        const bool refresh = TitlePaletteChanged(msg, w) || (msg == WM_THEMECHANGED && hwnd != frame);
        if (layout.Bar() && (refresh || TitleDismissed(msg, w, l) || (hwnd == frame && TitleMoveOrResize(msg, l))) &&
            (hwnd == frame || hwnd == client || hwnd == layout.Document())) {
            // Keep the original command identity until delivery, including
            // for an interruption inside the active-document query.
            layout.CancelSelection();
        }
        if (msg == WM_ENABLE && layout.Bar() && (hwnd == frame || hwnd == client || hwnd == layout.Document())) {
            // Retire the selection by revision. Keep its origin until dispatch
            // so an expired lamp cannot be treated as a direct host command.
            layout.RefreshPermissions(frame, !tracking);
        }
        if (msg == WM_NCDESTROY) {
            if (hwnd == frame || hwnd == client)
                Stop(false);
            else {
                if (hwnd == layout.Document())
                    NativeOrder();
                Unbind(hwnd);
            }
            return DefSubclassProc(hwnd, msg, w, l);
        }
        if (hwnd == frame) {
            if (msg == WM_ENTERMENULOOP) {
                ++ticket;
                selected = 0;
                tracking = true;
                popupLoop = w != 0;
                selectedGeneration = layout.Generation();
            }
            if (msg == WM_EXITMENULOOP) {
                tracking = false;
                // USER32 posts WM_COMMAND or WM_MENUCOMMAND after WM_EXITMENULOOP.
                // Expire a cancelled selection after that dispatch opportunity.
                if (selected && !PostMessageW(frame, Expire(), ticket, 0))
                    selected = 0;
            }
            if (msg == Expire()) {
                if (selected && w == ticket && (l || !PostMessageW(frame, Expire(), ticket, 1)))
                    selected = 0;
                return 0;
            }
            if (msg == WM_MENUSELECT && tracking && l) {
                selected = 0;
                popupSelection = false;
                selectedBar = nullptr;
                if (layout.Bar() && !(HIWORD(w) & MF_POPUP) && Layout::Command(LOWORD(w))) {
                    auto menu = reinterpret_cast<HMENU>(l);
                    if (menu == layout.Bar()) {
                        // A disabled item can be highlighted. It cannot queue a
                        // lamp, even if the host re-enables it on menu exit.
                        if (!popupLoop && !(HIWORD(w) & MFS_DISABLED) && layout.Selectable(hwnd, LOWORD(w))) {
                            selected = LOWORD(w);
                            selectedPermission = layout.PermissionRevision(selected);
                            if (layout.Positional()) {
                                selectedBar = menu;
                                selectedSlot = layout.Slot(selected);
                            }
                        }
                    } else {
                        // A dynamic popup may remove its items at WM_UNINITMENUPOPUP,
                        // before USER32 posts WM_COMMAND. Remember the origin while
                        // the actual enabled command can still be inspected.
                        auto item = Item();
                        if (GetMenuItemInfoW(menu, LOWORD(w), FALSE, &item) && !item.hSubMenu &&
                            item.wID == LOWORD(w) && !(item.fType & MFT_SEPARATOR) && !(item.fState & MFS_DISABLED)) {
                            selected = LOWORD(w);
                            popupSelection = true;
                        }
                    }
                }
            }
            if (msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_UNINITMENUPOPUP || msg == WM_EXITMENULOOP) {
                // The host may change permissions while handling this event.
                // Do not remove or insert menu items during menu tracking.
                auto result = DefSubclassProc(hwnd, msg, w, l);
                if (frame == hwnd && layout.Bar())
                    layout.RefreshPermissions(frame);
                return result;
            }
            // A positional selection belongs to one slot on the exact merged
            // bar. Never translate a popup's independent ordinal or a direct
            // application command that happens to share the lamp's ID.
            const bool position = msg == WM_MENUCOMMAND && selected && selectedBar &&
                                  reinterpret_cast<HMENU>(l) == selectedBar && w == selectedSlot;
            if (position || (msg == WM_COMMAND && !l && !HIWORD(w) && Layout::Command(LOWORD(w)) &&
                             (layout.Document() || selected))) {
                // An independent application can issue a business command
                // directly. Never redirect one without a real lamp selection.
                if (tracking && position)
                    return 0;
                if (tracking || (!position && (selectedBar || w != selected)))
                    return externalHost ? DefSubclassProc(hwnd, msg, w, l) : 0;
                const UINT id = selected;
                selected = 0;
                if (popupSelection)
                    return DefSubclassProc(hwnd, msg, w, l);
                UINT cmd = Layout::Command(id);
                HWND doc = layout.Document();
                // A client subclass can enter a modal loop or rebuild the
                // merged menu before returning the active document. Never
                // transfer an earlier selection to the replacement row.
                const auto selection = ticket;
                const auto generation = selectedGeneration;
                const auto permission = selectedPermission;
                auto current = [&] {
                    return doc && frame == hwnd && selection == ticket && generation == layout.Generation() &&
                           permission == layout.PermissionRevision(id) && layout.Document() == doc &&
                           position == layout.Positional() && (!position || layout.Bar() == selectedBar) &&
                           IsZoomed(doc) && GetParent(doc) == client && IsWindowEnabled(frame) &&
                           IsWindowEnabled(client) && IsWindowEnabled(doc) && layout.Selectable(frame, id) &&
                           !(GetMenuState(GetSystemMenu(doc, FALSE), cmd, MF_BYCOMMAND) & MFS_DISABLED);
                };
                if (!current() || reinterpret_cast<HWND>(SendMessageW(client, WM_MDIGETACTIVE, 0, 0)) != doc ||
                    !current())
                    return 0;
                return DefSubclassProc(hwnd, WM_COMMAND, cmd, 0);
            }
            if (msg == WM_NCCALCSIZE || msg == WM_NCPAINT ||
                (caption && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && l &&
                 ((reinterpret_cast<STYLESTRUCT *>(l)->styleOld ^ reinterpret_cast<STYLESTRUCT *>(l)->styleNew) &
                  (WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU))))
                Sync();
            const UINT shift = layout.Prefix() + (layout.Document() && !layout.Mirrored() ? 3u : 0u);
            if (msg == WM_MENUCHAR && routingMenuKey && LOWORD(w) == menuToken) {
                const auto bar = reinterpret_cast<HMENU>(l);
                if (bar && bar == GetMenu(frame) && !(HIWORD(w) & (MF_POPUP | MF_SYSMENU))) {
                    const auto popup = GetSubMenu(bar, shift);
                    if (layout.Document() && bar == layout.Bar() && popup &&
                        popup == GetSystemMenu(layout.Document(), FALSE))
                        return MAKELRESULT(shift, selectingFirst ? MNC_SELECT : MNC_EXECUTE);
                    if (selectingFirst && !layout.Document() && popup)
                        return MAKELRESULT(shift, MNC_SELECT);
                }
                return MAKELRESULT(0, MNC_IGNORE);
            }
            if (msg == WM_MENUCHAR && externalHost && shift && reinterpret_cast<HMENU>(l) == GetMenu(frame) &&
                !(HIWORD(w) & (MF_POPUP | MF_SYSMENU))) {
                // Only translate a native reply that points into one of the
                // two command groups. A live popup reply is already correct.
                const auto bar = GetMenu(frame);
                const auto generation = layout.Generation();
                const auto selection = ticket;
                std::array<HMENU, 7> popups{};
                for (UINT i = 0; i < shift && i < popups.size(); ++i)
                    popups[i] = NativePopupAt(bar, i);
                const auto reply = DefSubclassProc(hwnd, msg, w, l);
                const auto action = HIWORD(reply);
                const auto index = LOWORD(reply);
                if ((action != MNC_EXECUTE && action != MNC_SELECT) || index >= shift || index >= popups.size())
                    return reply;
                if (frame != hwnd || generation != layout.Generation() || selection != ticket || !popups[index] ||
                    NativePopupAt(bar, index) != popups[index] ||
                    (GetMenuState(bar, index + shift, MF_BYPOSITION) & MFS_DISABLED))
                    return MAKELRESULT(0, MNC_IGNORE);
                return MAKELRESULT(index + shift, action);
            }
            if (msg == WM_DPICHANGED || msg == WM_THEMECHANGED ||
                (msg == WM_STYLECHANGED && static_cast<int>(w) == GWL_EXSTYLE)) {
                // A host may measure or paint the menu inside its handler.
                // Invalidate the selection without exposing the native tail.
                // Sync also moves the group before a new RTL layout is drawn.
                layout.CancelSelection();
                Sync();
                if (msg == WM_DPICHANGED && layout.Bar())
                    layout.RefreshDpi(hwnd, GetDpiForWindow(hwnd));
                auto r = DefSubclassProc(hwnd, msg, w, l);
                Sync();
                if (frame && layout.Bar())
                    DrawMenuBar(frame);
                return r;
            }
        }
        if (hwnd == client) {
            if (msg == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE && Document(reinterpret_cast<HWND>(l)))
                Bind(reinterpret_cast<HWND>(l));
            if (msg == WM_MDISETMENU || msg == WM_MDIDESTROY || msg == WM_MDICREATE || msg == WM_MDIACTIVATE ||
                msg == WM_MDINEXT || msg == WM_MDIMAXIMIZE || msg == WM_MDIRESTORE || msg == WM_MDITILE ||
                msg == WM_MDICASCADE || msg == WM_MDIREFRESHMENU) {
                // The client unmerges the current child's icon and system
                // commands before WM_DESTROY, including on a bar just
                // installed by the host in WM_CLOSE. Return that native
                // order before USER32 looks for its controls.
                if (msg == WM_MDISETMENU || msg == WM_MDICREATE ||
                    (msg == WM_MDIDESTROY && reinterpret_cast<HWND>(w) == layout.Document()))
                    NativeOrder();
                auto r = DefSubclassProc(hwnd, msg, w, l);
                if (msg == WM_MDICREATE && r && Document(reinterpret_cast<HWND>(r)))
                    Bind(reinterpret_cast<HWND>(r));
                Sync();
                return r;
            }
        }
        if (hwnd != frame && hwnd != client) {
            // A document may populate its pane after WM_PARENTNOTIFY.
            // Nested editors can be created after their parent returns;
            // only the direct child notifies the document of its creation.
            if (documentHook && msg == WM_PARENTNOTIFY && w == WM_CREATE && l && PagesReady() &&
                GetParent(HWND(l)) == hwnd && !GetDlgItem(hwnd, 0xe818)) {
                PostMessageW(hwnd, PagesReady(), WPARAM(this), l);
            }
            if (documentHook && msg >= 0xc000 && msg == PagesReady()) {
                if (w == WPARAM(this) && GetParent(HWND(l)) == hwnd && !GetDlgItem(hwnd, 0xe818))
                    documentHook(hwnd, TRUE);
                return 0;
            }
            if (documentHook &&
                ((msg == WM_SHOWWINDOW && w) ||
                 (msg == WM_WINDOWPOSCHANGING && l && (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW))))
                documentHook(hwnd, TRUE);
            if (msg == WM_DESTROY && hwnd == layout.Document())
                NativeOrder();
            // A frame resize sends SIZE_MAXIMIZED again to the same child.
            // Only an actual merge or unmerge needs USER32's original tail.
            if (msg == WM_SIZE && (w == SIZE_MAXIMIZED || hwnd == layout.Document())) {
                if (w == SIZE_MAXIMIZED && hwnd == layout.Document() && IsZoomed(hwnd)) {
                    layout.CancelSelection();
                    Sync();
                } else {
                    NativeOrder();
                }
                auto r = DefSubclassProc(hwnd, msg, w, l);
                Sync();
                return r;
            }
        }
        // Alt+Minus normally opens item zero. Resolve the same system popup
        // by its logical menu index through the native keyboard menu loop.
        // With no merge, bare Alt/F10 must still select the first business
        // popup. Otherwise Enter immediately closes the frame.
        if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_KEYMENU && !routingMenuKey &&
            ((!l && hwnd == frame && layout.Prefix()) ||
             ((l == L'-' || !l) && layout.Document() && (layout.Prefix() || !layout.Mirrored()) &&
              (hwnd == frame || hwnd == layout.Document())))) {
            selectingFirst = !l;
            routingMenuKey = true;
            auto r = hwnd == frame ? DefSubclassProc(hwnd, msg, w, menuToken) : SendMessageW(frame, msg, w, menuToken);
            routingMenuKey = false;
            return r;
        }
        return DefSubclassProc(hwnd, msg, w, l);
    }

  public:
    // Start registers for future MDI merges. Only Active() indicates
    // ownership of a maximized document's controls.
    bool Start(HWND root, HWND managedClient = nullptr) {
        DWORD_PTR previous{};
        if (frame || !root || GetAncestor(root, GA_ROOT) != root || !GetMenu(root) || !Expire() ||
            GetWindowThreadProcessId(root, nullptr) != GetCurrentThreadId() ||
            GetWindowSubclass(root, Handle, 1, &previous))
            return false;
        // Forms registers its own window class for the managed MdiClient.
        // Its adapter supplies the actual control after checking its parent.
        auto mdi = managedClient ? managedClient : FindWindowExW(root, nullptr, L"MDICLIENT", nullptr);
        if (!mdi || GetParent(mdi) != root || (!managedClient && FindWindowExW(root, mdi, L"MDICLIENT", nullptr)))
            return false;
        layout.ManagedMenu(managedClient != nullptr);
        frame = root;
        client = mdi;
        bool ok = Bind(frame) && Bind(client);
        for (HWND doc = GetWindow(client, GW_CHILD); doc && ok; doc = GetWindow(doc, GW_HWNDNEXT))
            if (Document(doc))
                ok = Bind(doc);
        if (!ok) {
            Stop(false);
            return false;
        }
        Sync();
        if (layout.Bar())
            DrawMenuBar(frame);
        return true;
    }
    bool Stop() {
        return Stop(true);
    }

  private:
    bool Stop(bool redraw) {
        if (!frame)
            return true;
        if (GetWindowThreadProcessId(frame, nullptr) != GetCurrentThreadId())
            return false;
        bool changed = layout.Bar() != nullptr || layout.Prefix();
        selected = 0;
        tracking = false;
        if (!NativeOrder() && redraw)
            return false;
        syncing = true;
        if (caption)
            caption->Publish(false);
        syncing = false;
        layout.ReleaseBitmaps();
        for (HWND doc = GetWindow(client, GW_CHILD); doc; doc = GetWindow(doc, GW_HWNDNEXT))
            Unbind(doc);
        Unbind(client);
        Unbind(frame);
        HWND old = frame;
        frame = client = nullptr;
        if (changed && redraw)
            DrawMenuBar(old);
        return true;
    }

  public:
    HWND Active() const {
        return layout.Document();
    }

    // Ordinals refer to the native bar *in the current document state*:
    // a maximized document still has its system popup at native index 0.
    // Do not rewrite USER32 notifications: DefFrameProc and the rest of
    // the menu loop need the real, current indices.
    HMENU NativePopupAt(HMENU bar, int index) const {
        if (!frame || !bar || bar != GetMenu(frame) || index < 0 || index >= GetMenuItemCount(bar))
            return nullptr;
        if (syncing || (layout.Prefix() && !caption->Current()))
            return nullptr;
        if (layout.Bar()) {
            if (!layout.Current(frame) || index >= GetMenuItemCount(bar) - int(layout.Prefix()) - 3)
                return nullptr;
            if (!layout.Mirrored())
                index += 3;
        }
        return GetSubMenu(bar, index + layout.Prefix());
    }
    int NativePopupIndex(HMENU bar, int position, HMENU popup) const {
        if (!popup || !frame || !bar || bar != GetMenu(frame) || position < 0 || GetSubMenu(bar, position) != popup)
            return -1;
        int index = position - int(layout.Prefix()) - (layout.Bar() && !layout.Mirrored() ? 3 : 0);
        return NativePopupAt(bar, index) == popup ? index : -1;
    }
    ~Session() {
        if (!Stop())
            Stop(false);
    }
};
} // namespace styler::win32_mdi
