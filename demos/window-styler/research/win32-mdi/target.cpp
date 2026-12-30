#ifdef STYLER_MDI_ANSI
#undef UNICODE
#undef _UNICODE
#endif
#include "../../win32-mdi-title.h"
#include <cstdio>
namespace mdi = styler::win32_mdi;

namespace {
HWND client, frame;
FILE *logFile;
mdi::Session session;
HMENU popup{}, highlighted{};
int popupIndex = -1;
WORD businessKey{};
UINT dynamicId{}, dynamicReceived{}, dynamicCalls{};
HMENU dynamicPopup{};
bool dynamicOpened{}, dynamicRemoved{};
HMENU restrictCloseOnFile{};
HMENU emptyBar{}, emptyWindow{};
UINT businessCommand{};
HMENU businessPopup{};
WPARAM businessIndex{};
int mergedPaints{}, nativePaints{}, checks{}, failures{}, chosen{}, commands{};
bool mounted{}, blockTestClose{};
// A client subclass may run application code synchronously after querying
// the active child. Return the real result, including in the reentrant cases.
enum class Interruption { None, Theme, Modal, Permission };
Interruption interrupt{};
LRESULT CALLBACK ActiveQuery(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    auto result = DefSubclassProc(hwnd, msg, w, l);
    if (msg == WM_MDIGETACTIVE && interrupt != Interruption::None) {
        auto action = interrupt;
        interrupt = Interruption::None;
        if (action == Interruption::Theme)
            SendMessage(frame, WM_THEMECHANGED, 0, 0);
        else if (action == Interruption::Permission) {
            HMENU system = GetSystemMenu(reinterpret_cast<HWND>(result), FALSE);
            EnableMenuItem(system, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
            DrawMenuBar(frame);
            EnableMenuItem(system, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
            DrawMenuBar(frame);
        } else {
            EnableWindow(frame, FALSE);
            EnableWindow(frame, TRUE);
        }
    }
    return result;
}
void Check(bool ok, const char *label) {
    ++checks;
    if (!ok)
        ++failures;
    fprintf(logFile, "%s %s\n", ok ? "PASS" : "FAIL", label);
    fflush(logFile);
}
void Drain() {
    MSG msg{};
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}
void Open(HWND hwnd, WORD key) {
    popup = nullptr;
    popupIndex = -1;
    SendMessage(hwnd, WM_SYSCOMMAND, SC_KEYMENU, key);
    Drain();
}
void QueueRed(bool rtl) {
    chosen = rtl ? 5 : 0;
    SendMessage(frame, WM_SYSCOMMAND, SC_KEYMENU, '~');
    MSG pending{};
    Check(PeekMessage(&pending, frame, WM_COMMAND, WM_COMMAND, PM_NOREMOVE) && pending.wParam == mdi::Layout::first,
          "native menu queued a real red command");
}
void Run(int index) {
    chosen = index;
    Open(frame, '~');
}

LRESULT CALLBACK Frame(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (mounted && msg == WM_NCPAINT && GetMenuItemCount(GetMenu(hwnd)) == 6) {
        ++mergedPaints;
        auto trailing = mdi::Item();
        if (!session.Active() || !GetMenuItemInfoW(GetMenu(hwnd), 5, TRUE, &trailing) ||
            trailing.hbmpItem == HBMMENU_MBAR_CLOSE)
            ++nativePaints;
    }
    if (msg == WM_MENUSELECT && l && reinterpret_cast<HMENU>(l) == GetMenu(hwnd))
        highlighted = HIWORD(w) & MF_POPUP ? GetSubMenu(GetMenu(hwnd), LOWORD(w)) : nullptr;
    if (msg == WM_APP + 12) {
        EndMenu();
        return 0;
    }
    if (msg == WM_MENUCHAR && LOWORD(w) == '~')
        return MAKELRESULT(chosen, MNC_EXECUTE);
    if (dynamicId && (msg == WM_MENUSELECT || msg == WM_INITMENUPOPUP || msg == WM_UNINITMENUPOPUP ||
                      msg == WM_EXITMENULOOP || msg == WM_COMMAND))
        fprintf(logFile, "dynamic msg=%04x w=%zx l=%zx popup=%p\n", msg, w, static_cast<UINT_PTR>(l), dynamicPopup);
    if (msg == WM_UNINITMENUPOPUP && dynamicId && reinterpret_cast<HMENU>(w) == dynamicPopup) {
        dynamicRemoved = RemoveMenu(dynamicPopup, dynamicId, MF_BYCOMMAND) != FALSE;
    }
    if (msg == WM_MENUCOMMAND) {
        businessPopup = reinterpret_cast<HMENU>(l);
        businessIndex = w;
        fprintf(logFile, "position=%zu popup=%p\n", w, businessPopup);
        return 0;
    }
    if (msg == WM_COMMAND) {
        if (dynamicId && w == dynamicId && !l) {
            ++dynamicCalls;
            dynamicReceived = static_cast<UINT>(w);
            return 0;
        }
        ++commands;
        if (w == 101 || w == 102)
            businessCommand = static_cast<UINT>(w);
        fprintf(logFile, "command=%zx\n", w);
        if (blockTestClose && w == SC_CLOSE)
            return 0;
    }
    if (msg == WM_INITMENUPOPUP) {
        popup = reinterpret_cast<HMENU>(w);
        popupIndex = session.NativePopupIndex(GetMenu(hwnd), LOWORD(l), popup);
        if (dynamicId && popup == dynamicPopup)
            dynamicOpened = AppendMenu(popup, MF_STRING, dynamicId, TEXT("E&xport")) != FALSE;
        if (restrictCloseOnFile && popupIndex == 1)
            EnableMenuItem(restrictCloseOnFile, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
        if (businessKey)
            PostMessage(hwnd, WM_CHAR, businessKey, 1);
        PostMessage(hwnd, WM_APP + 12, 0, 0);
    }
    return DefFrameProc(hwnd, client, msg, w, l);
}
LRESULT CALLBACK Document(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE && emptyBar) {
        // A host can switch to its no-document menu before DefMDIChildProc
        // asks the client to destroy the final maximized child.
        auto replacement = emptyBar;
        emptyBar = nullptr;
        SendMessage(client, WM_MDISETMENU, reinterpret_cast<WPARAM>(replacement),
                    reinterpret_cast<LPARAM>(emptyWindow));
        DrawMenuBar(frame);
    }
    if (msg == WM_SYSCOMMAND)
        fprintf(logFile, "child=%p system=%zx\n", hwnd, w);
    return DefMDIChildProc(hwnd, msg, w, l);
}
HMENU Menu(HMENU &window) {
    HMENU bar = CreateMenu(), file = CreatePopupMenu();
    window = CreatePopupMenu();
    AppendMenu(file, MF_STRING, 101, TEXT("&New"));
    AppendMenu(window, MF_STRING, 102, TEXT("&Tile"));
    AppendMenu(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(file), TEXT("&File"));
    AppendMenu(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(window), TEXT("&Window"));
    return bar;
}
HWND Add(const TCHAR *title) {
    MDICREATESTRUCT info{TEXT("SampleDocument"), title,         GetModuleHandleW(nullptr),
                         CW_USEDEFAULT,          CW_USEDEFAULT, CW_USEDEFAULT,
                         CW_USEDEFAULT,          WS_VISIBLE};
    return reinterpret_cast<HWND>(SendMessage(client, WM_MDICREATE, 0, reinterpret_cast<LPARAM>(&info)));
}
void Inspect(const char *stage, HMENU menu = nullptr) {
    BOOL zoomed{};
    HWND active = reinterpret_cast<HWND>(SendMessage(client, WM_MDIGETACTIVE, 0, reinterpret_cast<LPARAM>(&zoomed)));
    if (!menu)
        menu = GetMenu(frame);
    int count = GetMenuItemCount(menu);
    fprintf(logFile, "%s frame=%p menu=%p count=%d active=%p sys=%p zoom=%d\n", stage, frame, menu, count, active,
            active ? GetSystemMenu(active, FALSE) : nullptr, zoomed);
    for (int i = 0; i < count; ++i) {
        wchar_t name[128]{};
        MENUITEMINFOW item{sizeof(item),
                           MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_BITMAP | MIIM_SUBMENU | MIIM_DATA | MIIM_STRING};
        item.dwTypeData = name;
        item.cch = ARRAYSIZE(name);
        if (!GetMenuItemInfoW(menu, i, TRUE, &item))
            ExitProcess(4);
        fprintf(logFile, "  %d id=%x type=%x state=%x bmp=%p sub=%p data=%zx %ls\n", i, item.wID, item.fType,
                item.fState, item.hbmpItem, item.hSubMenu, item.dwItemData, name);
        RECT r{};
        if (GetMenuItemRect(frame, menu, i, &r))
            fprintf(logFile, "    %ld..%ld\n", r.left, r.right);
    }
    fflush(logFile);
}
void Pixels() {
    RECT r{};
    GetWindowRect(frame, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    void *bits{};
    auto map = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dc || !bits || !map)
        ExitProcess(5);
    auto prev = SelectObject(dc, map);
    BOOL printed = PrintWindow(frame, dc, 0);
    GdiFlush();
    int red = 0, yellow = 0, green = 0;
    for (int i = 0; i < w * h; ++i) {
        auto rgb = static_cast<DWORD *>(bits)[i] & 0xffffff;
        if (rgb == 0xff5f57)
            ++red;
        if (rgb == 0xffbd2e)
            ++yellow;
        if (rgb == 0x28c840)
            ++green;
    }
    fprintf(logFile, "print=%d red=%d yellow=%d green=%d\n", printed, red, yellow, green);
    Check(printed && red && yellow && green, "PrintWindow draws all three colors");
    SelectObject(dc, prev);
    DeleteObject(map);
    DeleteDC(dc);
}
bool LightsAtLeft(HWND active, HMENU file, HMENU window, bool rtl, int disabledColor = -1) {
    HMENU bar = GetMenu(frame);
    if (session.Active() != active || GetMenuItemCount(bar) != 6 ||
        GetSubMenu(bar, rtl ? 0 : 3) != GetSystemMenu(active, FALSE) || GetSubMenu(bar, rtl ? 1 : 4) != file ||
        GetSubMenu(bar, rtl ? 2 : 5) != window)
        return false;
    // Geometry is read only by this test, after USER32 has laid out the row.
    MENUBARINFO info{sizeof(info)};
    if (!GetMenuBarInfo(frame, OBJID_MENU, 0, &info))
        return false;
    LONG edge = info.rcBar.left;
    for (int color = 0; color < 3; ++color) {
        int pos = rtl ? 5 - color : color;
        auto item = mdi::Item();
        RECT rect{};
        if (!GetMenuItemInfoW(bar, pos, TRUE, &item) || item.wID != mdi::Layout::first + color || !item.dwItemData ||
            GetObjectType(item.hbmpItem) != OBJ_BITMAP || item.fState != (color == disabledColor ? MFS_DISABLED : 0u) ||
            !GetMenuItemRect(frame, bar, pos, &rect) ||
            rect.left != edge || rect.right <= edge || rect.top != info.rcBar.top)
            return false;
        edge = rect.right;
    }
    return true;
}
bool Native(HWND doc, HMENU file, HMENU window) {
    HMENU bar = GetMenu(frame);
    if (session.Active() || GetMenuItemCount(bar) != 6 || GetSubMenu(bar, 0) != GetSystemMenu(doc, FALSE) ||
        GetSubMenu(bar, 1) != file || GetSubMenu(bar, 2) != window)
        return false;
    HBITMAP expected[]{HBMMENU_MBAR_MINIMIZE, HBMMENU_MBAR_RESTORE, HBMMENU_MBAR_CLOSE};
    for (int i = 0; i < 3; ++i) {
        auto item = mdi::Item();
        if (!GetMenuItemInfoW(bar, 3 + i, TRUE, &item) || item.wID != mdi::Row::commands[i] ||
            item.hbmpItem != expected[i] || item.fType != (MFT_OWNERDRAW | MFT_RIGHTJUSTIFY) || item.dwItemData ||
            item.fState)
            return false;
    }
    return true;
}
// Emulate a host updating its existing HMENU, including the interval
// between changing the items and asking USER32 for a new layout.
void RefreshInPlace(HWND doc, HMENU file, HMENU window, bool rtl, const mdi::Row &native) {
    HMENU menu = GetMenu(frame);
    int before = commands;
    blockTestClose = true;
    QueueRed(rtl);
    Check(RemoveMenu(menu, mdi::Layout::first + 1, MF_BYCOMMAND), "host removed one light");
    Drain();
    Check(commands == before && IsWindow(doc), "changed row cancels red before redraw");
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl), "same menu repairs missing light before repaint");
    if (!LightsAtLeft(doc, file, window, rtl))
        return;

    QueueRed(rtl);
    Check(mdi::Bitmap(menu, rtl ? 4 : 1, nullptr), "host reset one bitmap during refresh");
    Check(!session.NativePopupAt(menu, 1) && session.NativePopupIndex(menu, rtl ? 1 : 4, file) == -1,
          "do not translate popup positions across incomplete menu refresh");
    DrawMenuBar(frame);
    Drain();
    Check(commands == before && LightsAtLeft(doc, file, window, rtl), "bitmap refresh invalidates old red");

    QueueRed(rtl);
    bool rebuilt = true;
    for (int i = 0; i < 3; ++i)
        rebuilt = RemoveMenu(menu, mdi::Layout::first + i, MF_BYCOMMAND) && rebuilt;
    for (const auto &item : native.original)
        rebuilt = InsertMenuItemW(menu, UINT(-1), TRUE, &item) && rebuilt;
    Check(rebuilt && GetMenu(frame) == menu, "host rebuilt native controls on existing menu");
    DrawMenuBar(frame);
    Drain();
    blockTestClose = false;
    Check(commands == before && LightsAtLeft(doc, file, window, rtl), "remerge retires old red and native triplet");
    // The window can republish its own system controls before removing
    // the prior strip. No second tail may be added during the handoff.
    for (const auto &item : native.original)
        rebuilt = InsertMenuItemW(menu, UINT(-1), TRUE, &item) && rebuilt;
    DrawMenuBar(frame);
    Check(rebuilt && LightsAtLeft(doc, file, window, rtl), "native controls alongside lights do not duplicate");

    // A skin can publish the system buttons in separate passes, with a
    // menu redraw before the original tail has been fully reconstructed.
    blockTestClose = true;
    QueueRed(rtl);
    Check(InsertMenuItemW(menu, UINT(-1), TRUE, &native.original[1]) != FALSE,
          "publish only Restore during partial native rebuild");
    DrawMenuBar(frame);
    Drain();
    Check(commands == before && LightsAtLeft(doc, file, window, rtl),
          "partial native rebuild retains all actions and cancels old red");
    blockTestClose = false;
    if (!session.Active())
        return;

    auto disabled = native.original[2];
    disabled.fState = MFS_DISABLED;
    Check(InsertMenuItemW(menu, UINT(-1), TRUE, &native.original[0]) &&
              InsertMenuItemW(menu, UINT(-1), TRUE, &disabled),
          "publish partial native tail with Close disabled");
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl, 0), "partial native refresh keeps only red disabled");
    SendMessage(frame, WM_THEMECHANGED, 0, 0);
    Check(LightsAtLeft(doc, file, window, rtl, 0), "disabled native Close survives theme refresh");
    mounted = false;
    Check(session.Stop(), "detach with a disabled merged command");
    auto close = mdi::Item();
    Check(!session.Active() && GetMenuItemCount(menu) == 6 &&
              GetMenuItemInfoW(menu, 5, TRUE, &close) && (close.fState & MFS_DISABLED) &&
              close.wID == SC_CLOSE && close.hbmpItem == HBMMENU_MBAR_CLOSE &&
              GetMenuItemID(menu, 3) == SC_MINIMIZE && GetMenuItemID(menu, 4) == SC_RESTORE &&
              GetSubMenu(menu, 1) == file && GetSubMenu(menu, 2) == window,
          "disabled native Close and both business menus survive handback");
    mounted = true;
    Check(session.Start(frame) && LightsAtLeft(doc, file, window, rtl, 0),
          "attach to disabled native Close without changing other actions");
    EnableMenuItem(menu, mdi::Layout::first, MF_BYCOMMAND | MF_ENABLED);
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl), "merged row resumes after host restores permission");
    blockTestClose = true;
    QueueRed(rtl);
    EnableMenuItem(menu, mdi::Layout::first, MF_BYCOMMAND | MF_GRAYED);
    DrawMenuBar(frame);
    EnableMenuItem(menu, mdi::Layout::first, MF_BYCOMMAND | MF_ENABLED);
    DrawMenuBar(frame);
    Drain();
    blockTestClose = false;
    Check(commands == before && LightsAtLeft(doc, file, window, rtl),
          "merged bar permission round trip expires queued red");

    auto icon = mdi::Item();
    bool dropped = GetMenuItemInfoW(menu, rtl ? 0 : 3, TRUE, &icon) &&
                   RemoveMenu(menu, rtl ? 0 : 3, MF_BYPOSITION);
    DrawMenuBar(frame);
    Check(dropped && !session.Active() && GetMenuItemCount(menu) == 2 && GetSubMenu(menu, 0) == file &&
              GetSubMenu(menu, 1) == window,
          "removed document icon leaves only original business menus");
    rebuilt = InsertMenuItemW(menu, 0, TRUE, &icon) != FALSE;
    for (const auto &item : native.original)
        rebuilt = InsertMenuItemW(menu, UINT(-1), TRUE, &item) && rebuilt;
    SendMessage(client, WM_MDIREFRESHMENU, 0, 0);
    Check(rebuilt && session.Active() == doc && GetMenuItemCount(menu) == 6 &&
              GetMenuItemID(menu, rtl ? 5 : 0) == mdi::Layout::first &&
              GetSubMenu(menu, rtl ? 0 : 3) == GetSystemMenu(doc, FALSE),
          "WM_MDIREFRESHMENU rechecks restored row before redraw");
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl), "host redraw lays out restored row at physical left");

    MENUINFO mode{sizeof(mode), MIM_STYLE};
    GetMenuInfo(menu, &mode);
    auto saved = mode.dwStyle;
    mode.dwStyle |= MNS_NOTIFYBYPOS;
    SetMenuInfo(menu, &mode);
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl), "live positional notifications keep the merged lights");
    const int red = rtl ? 5 : 0;
    blockTestClose = true;
    before = commands;
    businessPopup = nullptr;
    Run(red);
    Check(commands == before + 1 && !businessPopup && IsZoomed(doc),
          "positional red reaches the existing close veto once");
    businessKey = L'N';
    Open(frame, L'F');
    businessKey = 0;
    Check(businessPopup == file && businessIndex == 0 && popupIndex == 1 && commands == before + 1,
          "File New retains original popup and position");
    businessPopup = nullptr;
    chosen = red;
    SendMessage(frame, WM_SYSCOMMAND, SC_KEYMENU, '~');
    MSG pending{};
    Check(PeekMessage(&pending, frame, WM_MENUCOMMAND, WM_MENUCOMMAND, PM_NOREMOVE) &&
              pending.wParam == WPARAM(red) && reinterpret_cast<HMENU>(pending.lParam) == menu,
          "native loop queued the actual lamp position");
    SendMessage(frame, WM_THEMECHANGED, 0, 0);
    Drain();
    Check(commands == before + 1 && !businessPopup && LightsAtLeft(doc, file, window, rtl),
          "theme rebuild retires the queued position");
    blockTestClose = false;
    mode.dwStyle = saved;
    SetMenuInfo(menu, &mode);
    mounted = true;
    DrawMenuBar(frame);
    Check(LightsAtLeft(doc, file, window, rtl), "return to command notifications remounts lights");
    Open(frame, L'F');
    Check(popup == file && GetMenuItemID(file, 0) == 101, "business popup survives in-place refresh");
    Check(popupIndex == 1 && session.NativePopupAt(menu, 1) == file, "File popup position after in-place refresh");
    for (int i = 1; i <= 2; ++i) {
        before = commands;
        businessCommand = 0;
        businessKey = i == 1 ? L'N' : L'T';
        Open(frame, i == 1 ? L'F' : L'W');
        businessKey = 0;
        Check(popupIndex == i && session.NativePopupAt(menu, i) == popup && commands == before + 1 &&
                  businessCommand == UINT(100 + i) && session.Active() == doc,
              i == 1 ? "File New reaches original business command" : "Window Tile reaches original business command");
    }
    Open(frame, L'-');
    Check(popup == GetSystemMenu(doc, FALSE), "document system popup survives in-place refresh");
}
// Use the real document menu and USER32's queued menu command. The host
// refreshes the same bar after every permission change without replacing it.
void Permissions(HWND doc, HMENU file, HMENU window, bool rtl) {
    HMENU system = GetSystemMenu(doc, FALSE), bar = GetMenu(frame);
    auto item = [&](int color) {
        auto value = mdi::Item();
        if (!GetMenuItemInfoW(bar, rtl ? 5 - color : color, TRUE, &value) ||
            value.wID != mdi::Layout::first + color)
            ExitProcess(7);
        return value;
    };
    const auto red = item(0);
    auto matches = [&](int blocked) {
        for (int i = 0; i < 3; ++i)
            if (bool(item(i).fState & MFS_DISABLED) != (blocked == i))
                return false;
        return item(0).hbmpItem == red.hbmpItem && session.Active() == doc &&
               session.NativePopupAt(bar, 1) == file && session.NativePopupAt(bar, 2) == window;
    };
    auto change = [&](UINT command, bool off) {
        EnableMenuItem(system, command, MF_BYCOMMAND | (off ? MF_GRAYED : MF_ENABLED));
        DrawMenuBar(frame);
        return bool(GetMenuState(system, command, MF_BYCOMMAND) & MFS_DISABLED) == off;
    };
    blockTestClose = true;
    int before = commands;
    QueueRed(rtl);
    Check(change(SC_CLOSE, true) && matches(0), "disabled document command affects only red after menu refresh");
    Check(change(SC_CLOSE, false) && matches(-1), "original red recovers in the same row");
    Drain();
    Check(commands == before && IsWindow(doc), "queued red expires across a close permission round trip");
    for (int color : {1, 2}) {
        auto command = mdi::Layout::Command(mdi::Layout::first + color);
        Check(change(command, true) && matches(color),
              color == 1 ? "only minimize denied" : "only restore denied");
        Check(change(command, false) && matches(-1), "document permission and popup mapping recover");
    }
    EnableMenuItem(bar, mdi::Layout::first + 2, MF_BYCOMMAND | MF_GRAYED);
    Check(change(SC_RESTORE, true) && change(SC_RESTORE, false) && matches(2),
          "host-disabled green remains disabled when document restores permission");
    EnableMenuItem(bar, mdi::Layout::first + 2, MF_BYCOMMAND | MF_ENABLED);
    before = commands;
    restrictCloseOnFile = system;
    businessCommand = 0;
    businessKey = L'N';
    Open(frame, L'F');
    businessKey = 0;
    restrictCloseOnFile = nullptr;
    Check(commands == before + 1 && businessCommand == 101 && popup == file && popupIndex == 1 && matches(0),
          "File New executes while its popup withdraws document close permission");
    EnableMenuItem(system, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
    businessKey = L'T';
    Open(frame, L'W');
    businessKey = 0;
    Check(commands == before + 2 && businessCommand == 102 && popup == window && popupIndex == 2 && matches(-1),
          "Window Tile retains popup identity while a silent close update recovers");
    // A change to another command must not cancel an unrelated selection.
    before = commands;
    QueueRed(rtl);
    change(SC_MINIMIZE, true);
    change(SC_MINIMIZE, false);
    Drain();
    Check(commands == before + 1 && LightsAtLeft(doc, file, window, rtl),
          "renewed red survives unrelated minimize restrictions exactly once");
    blockTestClose = false;
}
bool Exercise(bool rtl) {
    mergedPaints = nativePaints = 0;
    HMENU window, bar = Menu(window), file = GetSubMenu(bar, 0);
    auto instance = GetModuleHandleW(nullptr);
    frame = CreateWindowEx(rtl ? WS_EX_LAYOUTRTL : 0, TEXT("SampleFrame"), TEXT("Test"), WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT, CW_USEDEFAULT, 800, 480, nullptr, bar, instance, nullptr);
    CLIENTCREATESTRUCT cfg{window, 5000};
    client = CreateWindowEx(0, TEXT("MDICLIENT"), nullptr, WS_VISIBLE | WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, frame,
                            nullptr, instance, &cfg);
    if (!frame || !client)
        return false;
    const BOOL originalUnicode = IsWindowUnicode(frame);
#ifdef STYLER_MDI_ANSI
    Check(!originalUnicode, "ANSI DefFrameProcA host before binding");
#else
    Check(originalUnicode, "Unicode DefFrameProcW host before binding");
#endif
    if (!session.Start(frame))
        return false;
    mdi::Session duplicate;
    Check(!duplicate.Start(frame), "second binding refused");
    mounted = true;
    ShowWindow(frame, SW_SHOW);
    HWND a = Add(TEXT("A")), b = Add(TEXT("B"));
    if (!a || !b)
        return false;
    fprintf(logFile, "unicode frame=%d child=%d\n", IsWindowUnicode(frame), IsWindowUnicode(a));
    TCHAR text[32]{};
    Check(GetWindowText(a, text, 32) == 1 && text[0] == 'A' && GetWindowText(b, text, 32) == 1 && text[0] == 'B',
          "document text survived native WM_MDICREATE");
    Check(!session.Active() && GetMenuItemCount(bar) == 2, "unmaximized documents leave the frame alone");
    auto frameStyle = GetWindowLongPtrW(frame, GWL_STYLE);
    Inspect(rtl ? "normal-rtl" : "normal");
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(b), 0);
    Inspect("maximize");
    Check(LightsAtLeft(b, file, window, rtl), "first maximized document at physical left");
    PostMessage(frame, WM_APP + 12, 0, 0);
    Open(frame, 0);
    Check(highlighted == GetSystemMenu(b, FALSE), "F10 selects document menu, never Close");
    Open(frame, L'-');
    Check(popup == GetSystemMenu(b, FALSE), "Alt+Minus frame opens document menu");
    Open(b, L'-');
    Check(popup == GetSystemMenu(b, FALSE), "Alt+Minus child opens document menu");
    Open(frame, L'F');
    Check(popup == file, "Alt+F opens File");
    Check(popupIndex == 1 && session.NativePopupAt(bar, 1) == file, "File popup position in native merged order");
    Open(frame, L'W');
    Check(popup == window, "Alt+W opens Window");
    Check(popupIndex == 2 && session.NativePopupAt(bar, 2) == window, "Window popup position in native merged order");
    Check(session.NativePopupAt(bar, 0) == GetSystemMenu(b, FALSE) && !session.NativePopupAt(bar, 3) &&
              session.NativePopupIndex(bar, rtl ? 1 : 4, window) == -1,
          "native popup positions distinguish document icon, lights and mismatched handles");
    // File builds a transient business item while opening the popup. It
    // is gone by the time USER32 delivers the original menu command.
    dynamicPopup = file;
    for (UINT i = 0; i < 3; ++i) {
        dynamicId = mdi::Layout::first + i;
        dynamicCalls = dynamicReceived = 0;
        dynamicOpened = dynamicRemoved = false;
        businessKey = L'X';
        Open(frame, L'F');
        businessKey = 0;
        Check(dynamicOpened && dynamicRemoved && GetMenuItemCount(file) == 1 && GetMenuItemID(file, 0) == 101,
              "transient File command is created and retired by its host");
        Check(dynamicCalls == 1 && dynamicReceived == dynamicId && LightsAtLeft(b, file, window, rtl) && IsWindow(a),
              "transient File command matching a light reaches only its business handler");
        dynamicId = 0;
    }
    // Open an independent native context menu at the OS-provided File
    // menu anchor. No position is used by the component.
    RECT anchor{};
    dynamicPopup = CreatePopupMenu();
    dynamicId = mdi::Layout::first;
    dynamicCalls = dynamicReceived = 0;
    dynamicOpened = dynamicRemoved = false;
    businessKey = L'X';
    bool shown = dynamicPopup && AppendMenu(dynamicPopup, MF_STRING, 101, TEXT("&New")) &&
                 GetMenuItemRect(frame, bar, rtl ? 1 : 4, &anchor) &&
                 TrackPopupMenuEx(dynamicPopup, TPM_LEFTALIGN, anchor.left, anchor.bottom, frame, nullptr);
    Drain();
    businessKey = 0;
    Check(shown && dynamicOpened && dynamicRemoved && dynamicCalls == 1 && dynamicReceived == dynamicId &&
              LightsAtLeft(b, file, window, rtl),
          "independent context popup retains its transient business command");
    SendMessage(frame, WM_COMMAND, dynamicId, 0);
    Check(dynamicCalls == 1 && LightsAtLeft(b, file, window, rtl), "a second unselected command cannot reuse popup origin");
    DestroyMenu(dynamicPopup);
    dynamicPopup = nullptr;
    dynamicId = 0;
    int before = commands;
    QueueRed(rtl);
    SendMessage(client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(a), 0);
    Drain();
    Check(IsWindow(a) && IsWindow(b) && commands == before, "queued red cannot close a different document");
    Check(LightsAtLeft(a, file, window, rtl), "active document switch replaces menu");
    SetWindowPos(frame, nullptr, 0, 0, 670, 410, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Check(LightsAtLeft(a, file, window, rtl), "resizing frame retains active document lights");
    Inspect("switch");
    HMENU other, next = Menu(other), nextFile = GetSubMenu(next, 0);
    SendMessage(client, WM_MDISETMENU, reinterpret_cast<WPARAM>(next), reinterpret_cast<LPARAM>(other));
    DrawMenuBar(frame);
    Inspect("new-menu");
    Check(GetMenuItemCount(bar) == 2 && GetSubMenu(bar, 0) == file && GetSubMenu(bar, 1) == window &&
              LightsAtLeft(a, nextFile, other, rtl),
          "menu replacement returns original popups");
    Check(!session.NativePopupAt(bar, 1) && session.NativePopupIndex(bar, 0, file) == -1 &&
              session.NativePopupAt(next, 1) == nextFile && session.NativePopupAt(next, 2) == other,
          "menu replacement rejects old popup positions");
    Inspect("old-menu", bar);
    SendMessage(frame, WM_THEMECHANGED, 0, 0);
    Check(LightsAtLeft(a, nextFile, other, rtl), "theme reapplied at left");
    Inspect("after-theme");
    Pixels();
    SetWindowLongPtrW(frame, GWL_EXSTYLE, GetWindowLongPtrW(frame, GWL_EXSTYLE) ^ WS_EX_LAYOUTRTL);
    DrawMenuBar(frame);
    Check(LightsAtLeft(a, nextFile, other, !rtl), "live direction change");
    SetWindowLongPtrW(frame, GWL_EXSTYLE, GetWindowLongPtrW(frame, GWL_EXSTYLE) ^ WS_EX_LAYOUTRTL);
    DrawMenuBar(frame);
    Check(LightsAtLeft(a, nextFile, other, rtl), "direction restored");
    before = commands;
    QueueRed(rtl);
    EnableMenuItem(GetSystemMenu(a, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
    Drain();
    Check(IsWindow(a) && commands == before, "disabled document Close cancels pending red");
    EnableMenuItem(GetSystemMenu(a, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_ENABLED);
    Permissions(a, nextFile, other, rtl);
    Check(SetWindowSubclass(client, ActiveQuery, 17, 0) != FALSE, "observe active document query");
    blockTestClose = true;
    for (auto change : {Interruption::Theme, Interruption::Modal, Interruption::Permission}) {
        before = commands;
        QueueRed(rtl);
        interrupt = change;
        Drain();
        Check(interrupt == Interruption::None && commands == before && IsWindowEnabled(frame) &&
                  LightsAtLeft(a, nextFile, other, rtl),
              change == Interruption::Theme ? "theme during active query retires red"
              : change == Interruption::Modal ? "modal round trip during active query retires red"
                                              : "permission round trip during active query retires red");
        interrupt = Interruption::None;
    }
    blockTestClose = false;
    RemoveWindowSubclass(client, ActiveQuery, 17);
    mounted = false;
    HBITMAP handles[3]{};
    for (int i = 0; i < 3; ++i) {
        auto item = mdi::Item();
        if (!GetMenuItemInfoW(next, rtl ? 5 - i : i, TRUE, &item) || item.wID != mdi::Layout::first + i ||
            GetObjectType(item.hbmpItem) != OBJ_BITMAP)
            ExitProcess(6);
        handles[i] = item.hbmpItem;
    }
    Check(session.Stop() && Native(a, nextFile, other), "explicit detach restores exact system tail");
    GdiFlush();
    bool gone = true;
    for (auto handle : handles) {
        DIBSECTION dib{};
        auto bytes = GetObjectW(handle, sizeof(dib), &dib);
        fprintf(logFile, "detached handle=%p type=%lu bytes=%d\n", handle, GetObjectType(handle), bytes);
        gone = gone && !bytes;
    }
    Check(gone, "all three GDI bitmaps released on Stop");
    Check(IsWindowUnicode(frame) == originalUnicode && IsWindowUnicode(a) == originalUnicode,
          "frame and child encoding restored");
    Inspect("unmounted");
    PostMessage(frame, WM_APP + 12, 0, 0);
    Open(frame, 0);
    MENUINFO policy{sizeof(policy), MIM_STYLE};
    GetMenuInfo(next, &policy);
    auto initial = policy.dwStyle;
    MENUITEMINFOW align{sizeof(align), MIIM_FTYPE};
    align.fType = MFT_RIGHTJUSTIFY;
    Check(SetMenuItemInfoW(next, 2, TRUE, &align) != FALSE, "right-align the existing Window popup");
    policy.dwStyle |= MNS_NOTIFYBYPOS;
    SetMenuInfo(next, &policy);
    Check(session.Start(frame) && LightsAtLeft(a, nextFile, other, rtl), "attach to an existing positional bar");
    session.Stop();
    policy.dwStyle = initial;
    SetMenuInfo(next, &policy);
    AppendMenu(nextFile, MF_STRING, mdi::Layout::first, TEXT("Conflicting item"));
    Check(session.Start(frame) && Native(a, nextFile, other), "reserved command collision leaves native row");
    session.Stop();
    RemoveMenu(nextFile, mdi::Layout::first, MF_BYCOMMAND);
    mdi::Row native;
    Check(native.Match(frame, client), "read native controls before host refresh");
    Check(session.Start(frame) && LightsAtLeft(a, nextFile, other, rtl), "attach to already maximized document");
    mounted = true;
    RefreshInPlace(a, nextFile, other, rtl, native);
    HWND c = Add(TEXT("C"));
    Check(c && !IsZoomed(c) && !session.Active() && GetMenuItemCount(next) == 2,
          "new normal child removes old controls");
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(c), 0);
    Inspect("C");
    Check(c && LightsAtLeft(c, nextFile, other, rtl), "new maximized child");
    SendMessage(client, WM_MDIDESTROY, reinterpret_cast<WPARAM>(c), 0);
    SendMessage(client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(a), 0);
    Inspect("after-C");
    Check(!IsWindow(c) && LightsAtLeft(a, nextFile, other, rtl), "destruction hands menu back to A");
    if (rtl) {
        policy.dwStyle |= MNS_NOTIFYBYPOS;
        SetMenuInfo(next, &policy);
        DrawMenuBar(frame);
        Check(LightsAtLeft(a, nextFile, other, rtl), "positional mode before document actions");
    }
    before = commands;
    Run(rtl ? 3 : 2);
    Check(session.NativePopupAt(next, 0) == nextFile && session.NativePopupAt(next, 1) == other &&
              session.NativePopupIndex(next, 1, other) == 1, "ordinary child keeps unmerged popup positions");
    Check(commands == before + 1 && IsWindow(a) && !IsZoomed(a) && !IsIconic(a) && !session.Active(),
          "green restores A");
    Inspect("restore");
    bool ok = GetMenu(frame) == next && GetMenuItemCount(bar) == 2 && GetMenuItemCount(next) == 2;
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(b), 0);
    Run(rtl ? 4 : 1);
    Check(commands == before + 2 && IsWindow(b) && IsIconic(b) && IsWindow(a) && !IsIconic(a), "yellow minimizes B");
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(a), 0);
    Run(rtl ? 5 : 0);
    Check(commands == before + 3 && !IsWindow(a) && IsWindow(b) && IsWindow(frame), "red closes A only");
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(b), 0);
    Check(LightsAtLeft(b, nextFile, other, rtl), "last document merged before close");
    emptyBar = Menu(emptyWindow);
    auto idle = emptyBar, idleFile = GetSubMenu(idle, 0);
    Run(rtl ? 5 : 0);
    Inspect("last-closed");
    Check(!IsWindow(b) && IsWindow(frame) && !session.Active() && GetMenu(frame) == idle &&
              GetMenuItemCount(idle) == 2 && GetSubMenu(idle, 0) == idleFile && GetSubMenu(idle, 1) == emptyWindow,
          "destroying last child removes icon and all three controls from replacement menu");
    Check(GetMenuItemCount(next) == 2 && GetSubMenu(next, 0) == nextFile && GetSubMenu(next, 1) == other,
          "retired document menu retains only its business popups");
    HWND reopened = Add(TEXT("D"));
    Check(reopened && GetMenuItemCount(idle) == 2 && !session.Active(), "reopened ordinary document has no stale controls");
    SendMessage(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(reopened), 0);
    Check(LightsAtLeft(reopened, idleFile, emptyWindow, rtl), "reopened document gets its own lights");
    Check(GetWindowLongPtrW(frame, GWL_STYLE) == frameStyle, "frame style unchanged");
    Check(mergedPaints > 0 && !nativePaints, "merged WM_NCPAINT never enters host with native Close");
    mounted = false;
    fprintf(logFile, "merged paints=%d native paints=%d\n", mergedPaints, nativePaints);
    DestroyWindow(frame);
    if (IsMenu(next))
        DestroyMenu(next);
    Check(!session.Active() && session.Stop(), "frame destruction releases binding");
    client = nullptr;
    DestroyMenu(bar);
    return ok;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    wchar_t desktop[256]{};
    DWORD bytes{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop),
                                   &bytes) ||
        wcsstr(desktop, L"WindowChanger-StartupTest-Capture-") != desktop)
        return 2;
    if (argc != 2 || _wfopen_s(&logFile, argv[1], L"w"))
        return 2;
    WNDCLASS cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = TEXT("SampleFrame");
    cls.lpfnWndProc = Frame;
    if (!RegisterClass(&cls))
        return 3;
    cls.lpszClassName = TEXT("SampleDocument");
    cls.lpfnWndProc = Document;
    if (!RegisterClass(&cls))
        return 3;
    bool ok = Exercise(false);
    ok = Exercise(true) && ok;
    fprintf(logFile, "checks=%d failures=%d\n", checks, failures);
    fclose(logFile);
    return ok && !failures ? 0 : 1;
}
