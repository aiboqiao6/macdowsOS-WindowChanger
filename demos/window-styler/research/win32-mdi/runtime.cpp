// Exercise the shipped adapter using only windows created on this UI thread.
#include "../../adapter-api.h"
#include "../../win32-mdi-title.h"
#include <cstdio>

namespace {
using namespace styler;
namespace mdi = styler::win32_mdi;
HWND owner;
FILE *logFile;
unsigned errors{}, checks{}, direct{}, closeRequests{}, frameCloses{};
HMENU opened{};
ULONG_PTR callbackData = 0xcafe0123;
unsigned measures{}, draws{};
bool drawPopup{};
HWND watched{};
UINT watchMessage{};
unsigned observed{}, nativeRows{};
// Inspect what the host sees while handling its own refresh, including
// before it gets a chance to measure or redraw the menu synchronously.
void ObserveRefresh(HWND hwnd, UINT msg, WPARAM w) {
    if (hwnd != watched || msg != watchMessage || (msg == WM_SIZE && w != SIZE_MAXIMIZED)) return;
    ++observed;
    const auto root = GetAncestor(hwnd, GA_ROOT);
    const auto bar = GetMenu(root);
    const bool rtl = (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    bool ready = GetMenuItemCount(bar) == 10;
    for (int i = 0; i < 3; ++i)
        ready &= GetMenuItemID(bar, rtl ? 9 - i : 4 + i) == mdi::Layout::first + i;
    if (!ready) ++nativeRows;
    fprintf(logFile, "refresh msg=%x rtl=%d ready=%d count=%d\n", msg, rtl, ready, GetMenuItemCount(bar));
}
bool insideShortcut{}, startup{}, ordinaryStartup{}, sawPaint{}, firstReady{}, firstFitsWorkArea{};
AdapterProbeV1 probe;
AdapterAttachV1 attach;

void Check(bool ok, const char *name) {
    ++checks;
    fprintf(logFile, "%s %s\n", ok ? "PASS" : "FAIL", name);
    fflush(logFile);
    if (!ok) ++errors;
}

LRESULT CALLBACK Frame(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    ObserveRefresh(hwnd, msg, w);
    if (msg == WM_MEASUREITEM && !w && l) {
        auto &item = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        if (item.CtlType == ODT_MENU && item.itemData == callbackData) {
            ++measures;
            item.itemWidth = drawPopup ? 58 : 12;
            item.itemHeight = drawPopup ? GetSystemMetrics(SM_CYMENU) : 12;
            return TRUE;
        }
    }
    if (msg == WM_DRAWITEM && !w && l) {
        auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (item.CtlType == ODT_MENU && item.itemData == callbackData &&
            reinterpret_cast<HMENU>(item.hwndItem) == GetMenu(hwnd)) {
            if (drawPopup) {
                auto rect = item.rcItem;
                if (DrawTextW(item.hDC, L"File", -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER)) ++draws;
            } else if (FillRect(item.hDC, &item.rcItem, GetSysColorBrush(COLOR_HIGHLIGHT))) ++draws;
            return TRUE;
        }
    }
    if (msg == WM_CLOSE) { ++frameCloses; return 0; }
    if (startup && msg == WM_NCPAINT && IsWindowVisible(hwnd) && !sawPaint) {
        sawPaint = true;
        MONITORINFO monitor{sizeof(monitor)};
        RECT client{};
        firstFitsWorkArea = GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) &&
                            GetClientRect(hwnd, &client);
        MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT *>(&client), 2);
        const auto &work = monitor.rcWork;
        firstFitsWorkArea = firstFitsWorkArea && IsZoomed(hwnd) && !IsRectEmpty(&client) &&
            client.left >= work.left && client.right <= work.right && client.top >= work.top && client.bottom <= work.bottom;
        auto menu = GetMenu(hwnd);
        const bool rtl = (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        if (ordinaryStartup) {
            firstReady = GetPropW(hwnd, OwnerProperty) &&
                reinterpret_cast<UINT_PTR>(GetPropW(hwnd, AdapterProperty)) == 295 &&
                (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_BORDER && GetMenuItemCount(menu) == 6;
            for (int i = 0; i < 3; ++i)
                firstReady &= GetMenuItemID(menu, rtl ? 3 - i : i) == 0xefa0u + i;
            fprintf(logFile, "ordinary first paint rtl=%d owner=%p count=%d\n", rtl,
                    GetPropW(hwnd, OwnerProperty), GetMenuItemCount(menu));
        } else {
            firstReady = GetPropW(hwnd, OwnerProperty) && GetMenuItemCount(menu) == 10;
            for (int i = 0; i < 3; ++i)
                firstReady &= GetMenuItemID(menu, rtl ? 9 - i : 4 + i) == mdi::Layout::first + i;
            fprintf(logFile, "first paint rtl=%d owner=%p count=%d first=%u\n", rtl, GetPropW(hwnd, OwnerProperty),
                    GetMenuItemCount(menu), GetMenuItemID(menu, rtl ? 9 : 4));
        }
    }
    if (insideShortcut && (msg == WM_MENUCHAR || msg == WM_INITMENUPOPUP || msg == WM_MENUSELECT ||
        msg == WM_EXITMENULOOP || msg == WM_COMMAND || msg == WM_SYSCOMMAND))
        fprintf(logFile, "menu msg=%x w=%zx l=%zx bar=%p\n", msg, w, static_cast<UINT_PTR>(l), GetMenu(hwnd));
    if (msg == WM_MENUCHAR) {
        // A legacy frame can supply a menu mnemonic by returning a fixed
        // native position. The adapter's three bitmap items have no mnemonic.
        switch (LOWORD(w)) {
        case L'~': return MAKELRESULT(1, MNC_EXECUTE);
        case L'^': return MAKELRESULT(2, MNC_SELECT);
        case L'!': return MAKELRESULT(0, MNC_SELECT);
        case L'#': return MAKELRESULT(8, MNC_SELECT);
        case L'?':
            SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
            return MAKELRESULT(1, MNC_EXECUTE);
        }
    }
    if (msg == WM_INITMENUPOPUP && insideShortcut) {
        opened = reinterpret_cast<HMENU>(w);
        PostMessageW(hwnd, WM_CANCELMODE, 0, 0);
    }
    if (msg == WM_COMMAND && w == SC_CLOSE && !l) {
        ++closeRequests;
        return 0;
    }
    if (msg == WM_COMMAND && w == mdi::Layout::first && !l) {
        ++direct;
        return 0;
    }
    return DefFrameProcW(hwnd, FindWindowExW(hwnd, nullptr, L"MDIClient", nullptr), msg, w, l);
}
LRESULT CALLBACK Document(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    ObserveRefresh(hwnd, msg, w);
    if (msg == WM_APP + 13) {
        auto frame = GetAncestor(hwnd, GA_ROOT);
        const auto token = reinterpret_cast<LPARAM>(GetPropW(frame, OwnerLeaseProperty));
        const auto sender = reinterpret_cast<WPARAM>(owner);
        Check(SendMessageW(frame, DetachMessage(), sender, token) == TransitionBusy,
              "nested document callback delays detach");
        SendMessageW(frame, QueuedDetachMessage(), sender, token);
        Check(GetPropW(frame, OwnerProperty) == owner, "queued restore waits for child return");
        return 0;
    }
    if (msg == WM_APP + 14) {
        DestroyWindow(GetAncestor(hwnd, GA_ROOT));
        return 0;
    }
    return DefMDIChildProcW(hwnd, msg, w, l);
}
void Drain() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}

struct Sample {
    HWND frame{}, client{}, doc{};
    HMENU menu = CreateMenu(), file = CreatePopupMenu(), window = CreatePopupMenu();
    bool mirrored;
    AdapterContextV1 context;

    explicit Sample(bool rtl, bool lateMenu = false, bool startMaximized = false) : mirrored(rtl) {
        const auto instance = GetModuleHandleW(nullptr);
        AppendMenuW(file, MF_STRING, 117, L"&New");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"&File");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(window), L"&Window");
        frame = CreateWindowExW(rtl ? WS_EX_LAYOUTRTL : 0, ordinaryStartup ? L"MdiRedrawFrame" : L"MdiBindingFrame",
                                L"Frame", WS_OVERLAPPEDWINDOW | (ordinaryStartup ? WS_CLIPCHILDREN : 0u),
                                CW_USEDEFAULT, CW_USEDEFAULT, 800, 480, nullptr, lateMenu ? nullptr : menu, instance, nullptr);
        if (ordinaryStartup)
            fprintf(logFile, "empty frame pending=%p owner=%p\n", GetPropW(frame, PendingShowProperty),
                    GetPropW(frame, OwnerProperty));
        CLIENTCREATESTRUCT cfg{window, 5000};
        client = CreateWindowExW(0, L"MDICLIENT", nullptr, WS_VISIBLE | WS_CHILD | WS_CLIPCHILDREN,
                                 0, 0, 0, 0, frame, nullptr, instance, &cfg);
        if (lateMenu) Check(SetMenu(frame, menu) != FALSE, "assign menu after client creation");
        if (!startup) ShowWindow(frame, SW_SHOW);
        MDICREATESTRUCTW info{L"MdiBindingDoc", L"Document", instance, CW_USEDEFAULT, CW_USEDEFAULT,
                              CW_USEDEFAULT, CW_USEDEFAULT, WS_VISIBLE | (startup && !ordinaryStartup ? WS_MAXIMIZE : 0u)};
        doc = reinterpret_cast<HWND>(SendMessageW(client, WM_MDICREATE, 0, reinterpret_cast<LPARAM>(&info)));
        if (startup) {
            ShowWindow(frame, startMaximized ? SW_SHOWMAXIMIZED : SW_SHOW);
            UpdateWindow(frame);
        }
        context.window = frame;
        context.owner = owner;
        context.adapterId = 295;
    }
    bool Start() {
        if (probe(&context) || GetPropW(frame, OwnerProperty)) return false;
        SetPropW(frame, RequestProperty, owner);
        SetPropW(frame, AdapterProperty, reinterpret_cast<HANDLE>(context.adapterId));
        auto code = attach(&context);
        RemovePropW(frame, RequestProperty);
        return code == ERROR_SUCCESS && GetPropW(frame, OwnerProperty) == owner &&
               GetPropW(frame, OwnerLeaseProperty) && SendMessageW(frame, QueryMessage(), 0, 0) == Acknowledged;
    }
    void Merge() { SendMessageW(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(doc), 0); }
    bool FrameLeft() const {
        if ((GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) != WS_BORDER) return false;
        MENUBARINFO info{sizeof(info)};
        RECT previous{}, text{};
        if (!GetMenuItemRect(frame, menu, mirrored ? 0 : 3, &text) ||
            !GetMenuBarInfo(frame, OBJID_MENU, 0, &info)) return false;
        // A mirrored first row can retain a native text margin. The
        // first command must be red, with no intervening item or full cell.
        auto edge = info.rcBar.left;
        for (int i = 0; i < 3; ++i) {
            const int index = mirrored ? 3 - i : i;
            if (GetMenuItemID(menu, index) != 0xefa0u + i ||
                !GetMenuItemRect(frame, menu, index, &previous) || (previous.left != edge && (i || !mirrored ||
                    previous.left < edge || previous.left - edge >= previous.right - previous.left)) ||
                previous.right <= edge || previous.top != text.top) return false;
            const int slot = mdi::LampWidth(GetDpiForWindow(frame));
            const int pad = previous.right - previous.left - slot;
            if ((i ? pad != 0 : pad <= 0 || pad > MulDiv(8, GetDpiForWindow(frame), 96)) ||
                SendMessageW(frame, DiagnosticMessage(), WPARAM(Metric::ButtonCenterX), i) !=
                    (previous.left + pad + previous.right) / 2 ||
                SendMessageW(frame, DiagnosticMessage(), WPARAM(Metric::ButtonCenterY), i) !=
                    (previous.top + previous.bottom) / 2) return false;
            edge = previous.right;
        }
        return GetMenuItemID(menu, mirrored ? 0 : 3) == 0xefa3 && text.left == edge &&
               SendMessageW(frame, WM_NCHITTEST, 0, MAKELPARAM((text.left + text.right) / 2,
                   (text.top + text.bottom) / 2)) == HTCAPTION;
    }
    bool Left(bool managed = true) const {
        const int prefix = managed ? 4 : 0;
        if (managed && !FrameLeft()) return false;
        // USER32 can leave rcBar empty until item metrics are requested
        // on a frame created with the maximized child already present.
        RECT first{};
        if (!GetMenuItemRect(frame, menu, prefix + (mirrored ? 5 : 0), &first)) return false;
        MENUBARINFO bar{sizeof(bar)};
        if (!GetMenuBarInfo(frame, OBJID_MENU, 0, &bar) || GetMenuItemCount(menu) != 6 + prefix ||
            GetSubMenu(menu, prefix + (mirrored ? 1 : 4)) != file) return false;
        auto edge = bar.rcBar.left;
        for (int i = 0; i < 3; ++i) {
            RECT bounds = first;
            int index = prefix + (mirrored ? 5 - i : i);
            if (GetMenuItemID(menu, index) != mdi::Layout::first + i ||
                (i && !GetMenuItemRect(frame, menu, index, &bounds)) || bounds.left != edge || bounds.right <= edge)
                return false;
            edge = bounds.right;
        }
        return true;
    }
    bool Restored() const {
        mdi::Row native;
        return (GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
               !GetPropW(frame, OwnerProperty) && !GetPropW(frame, OwnerLeaseProperty) &&
               !GetPropW(frame, AdapterProperty) && native.Match(frame, client) && GetSubMenu(menu, 1) == file;
    }
    ~Sample() { if (IsWindow(frame)) DestroyWindow(frame); }
};
}

static void CancelMove(HWND hwnd) {
    SendMessageW(hwnd, WM_ENTERSIZEMOVE, 0, 0);
    SendMessageW(hwnd, WM_EXITSIZEMOVE, 0, 0);
}
static void MoveRoundTrip(HWND hwnd) {
    RECT r{}, moved{};
    constexpr UINT flags = SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER;
    Check(GetWindowRect(hwnd,&r) && SetWindowPos(hwnd,nullptr,r.left+32,r.top,0,0,flags) &&
          GetWindowRect(hwnd,&moved) && moved.left!=r.left &&
          SetWindowPos(hwnd,nullptr,r.left,r.top,0,0,flags), "move frame and return");
}

static void ResizeRoundTrip(HWND hwnd) {
    RECT r{}, changed{};
    GetWindowRect(hwnd,&r);
    const int width=r.right-r.left, height=r.bottom-r.top;
    constexpr UINT flags=SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE;
    const bool resized=SetWindowPos(hwnd,nullptr,0,0,width+48,height,flags) &&
        GetWindowRect(hwnd,&changed) && changed.right-changed.left!=width;
    Check(SetWindowPos(hwnd,nullptr,0,0,width,height,flags) && resized,"resize and restore original width");
}

int wmain(int argc, wchar_t **argv) {
    wchar_t desktop[256]{};
    DWORD bytes{};
    const bool gridOnly = argc == 4 && !wcscmp(argv[3], L"--grid");
    const bool rebarOnly = argc == 4 && !wcscmp(argv[3], L"--rebar");
    const bool lookupOnly = argc == 4 && !wcscmp(argv[3], L"--lookup");
    if ((!lookupOnly && !rebarOnly && !gridOnly && argc != 3) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
        desktop, sizeof(desktop), &bytes) || wcsstr(desktop, L"WindowChanger-StartupTest-Capture-") != desktop ||
        _wfopen_s(&logFile, argv[2], L"w")) return 2;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"MdiBindingFrame";
    cls.lpfnWndProc = Frame;
    if (!RegisterClassW(&cls)) return 5;
    cls.lpszClassName = L"MdiBindingDoc";
    cls.lpfnWndProc = Document;
    if (!RegisterClassW(&cls)) return 5;
    startup = wcscmp(argv[1], L"--initial-merge") == 0;
    if (startup) {
        for (bool rtl : {false, true}) {
            sawPaint = firstReady = false;
            Sample s(rtl);
            Check(sawPaint && firstReady, "initial merged row owned before first visible nonclient paint");
            Check(IsZoomed(s.doc) && s.Left(), "initial layout starts at physical left");
            SetWindowTextW(s.doc, L"Renamed");
            SetWindowTextW(s.frame, L"Workspace");
            wchar_t title[256]{};
            GetWindowTextW(s.frame, title, 256);
            Check(wcsstr(title, L"Workspace") && wcsstr(title, L"Renamed") && s.Left(),
                  "frame and document rename preserve the merged title");
            MDICREATESTRUCTW next{L"MdiBindingDoc", L"Second", cls.hInstance, CW_USEDEFAULT, CW_USEDEFAULT,
                                  CW_USEDEFAULT, CW_USEDEFAULT, WS_VISIBLE | WS_MAXIMIZE};
            HWND other = reinterpret_cast<HWND>(SendMessageW(s.client, WM_MDICREATE, 0, reinterpret_cast<LPARAM>(&next)));
            for (auto doc : {other, s.doc}) {
                SendMessageW(s.client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(doc), 0);
                GetWindowTextW(s.frame, title, 256);
                Check(doc && IsZoomed(doc) && s.Left() && GetSubMenu(s.menu, rtl ? 4 : 7) == GetSystemMenu(doc, FALSE)
                      && wcsstr(title, doc == other ? L"Second" : L"Renamed"), "merged title follows active document");
            }
        }
        {
            sawPaint = firstReady = false;
            Sample s(false, true);
            Check(sawPaint && firstReady && s.Left(), "late native menu resolved before first paint");
        }
        // The initially empty frame can qualify as a pending preview. The
        // client and native menu arrive before show, without a title change.
        cls.lpszClassName = L"MdiRedrawFrame";
        cls.lpfnWndProc = Frame;
        cls.style = CS_HREDRAW | CS_VREDRAW;
        if (!RegisterClassW(&cls)) return 5;
        for (bool rtl : {false, true}) {
            sawPaint = firstReady = firstFitsWorkArea = false;
            Sample s(rtl, false, true);
            Check(sawPaint && firstReady && firstFitsWorkArea && IsZoomed(s.doc) && s.Left(),
                  "first maximized merged frame keeps its client inside the work area");
            ShowWindow(s.frame, SW_RESTORE);
            Check(!IsZoomed(s.frame) && IsZoomed(s.doc) && s.Left(), "frame restore keeps document merged");
        }
        ordinaryStartup = true;
        for (bool rtl : {false, true}) {
            sawPaint = firstReady = false;
            Sample s(rtl, true);
            Check(sawPaint && firstReady && s.FrameLeft() && !IsZoomed(s.doc) &&
                  GetSubMenu(s.menu, 4) == s.file && GetSubMenu(s.menu, 5) == s.window,
                  "late menu and normal child select MDI before first paint");
            s.Merge();
            Check(IsZoomed(s.doc) && s.Left(), "ordinary startup hands off to merged document");
        }
        ordinaryStartup = false;
        HWND plain = CreateWindowW(L"MdiBindingFrame", L"Tree", WS_OVERLAPPEDWINDOW,
                                   CW_USEDEFAULT, CW_USEDEFAULT, 800, 480, nullptr, CreateMenu(), cls.hInstance, nullptr);
        const auto popup = CreatePopupMenu();
        AppendMenuW(GetMenu(plain), MF_POPUP, reinterpret_cast<UINT_PTR>(popup), L"&File");
        HWND tree = CreateWindowW(WC_TREEVIEWW, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                                  plain, nullptr, cls.hInstance, nullptr);
        ShowWindow(plain, SW_SHOW);
        Check(tree && GetPropW(plain, OwnerProperty) && reinterpret_cast<UINT_PTR>(GetPropW(plain, AdapterProperty)) == 301 &&
              GetParent(tree) == plain, "classic tree menu stays with the system title adapter");
        DestroyWindow(plain);
        fprintf(logFile, "checks=%u failures=%u\n", checks, errors);
        fclose(logFile);
        return errors ? 1 : 0;
    }
    HMODULE plugin = LoadLibraryW(argv[1]);
    if (!plugin) return 3;
#ifdef _WIN64
    probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "MacdowsTitleLayoutProbeV1"));
    attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "MacdowsTitleLayoutAttachV1"));
#else
    probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(plugin, "_MacdowsTitleLayoutProbeV1@4"));
    attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(plugin, "_MacdowsTitleLayoutAttachV1@4"));
#endif
    if (!probe || !attach) return 4;
    owner = CreateWindowW(L"STATIC", L"Controller", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    if (gridOnly) {
        InitCommonControls();
        for (bool rtl : {false,true}) {
            Sample s(rtl);
            Check(s.Start(),"attach before document pages exist");
            auto child=[&](HWND parent,LPCWSTR name,bool show=true) {
                return CreateWindowW(name,nullptr,WS_CHILD|(show?WS_VISIBLE:0),
                                     0,0,0,0,parent,nullptr,cls.hInstance,nullptr);
            };
            auto design=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN|WS_BORDER,
                                      0,0,0,0,s.doc,nullptr,cls.hInstance,nullptr);
            // Make the fixture's grid accept host sizing without rounding to whole rows.
            auto grid=CreateWindowW(L"ListBox",nullptr,WS_CHILD|LBS_NOINTEGRALHEIGHT,
                                    0,0,0,0,s.doc,nullptr,cls.hInstance,nullptr);
            child(grid,L"Edit");
            auto result=child(s.doc,L"Static");
            auto inner=child(result,L"ListBox");
            child(inner,L"Edit");
            Check(!GetDlgItem(s.doc,0xe818),"incomplete content stays native");
            child(result,L"Static");
            auto inspect=[&](HWND page) {
                auto bar=GetDlgItem(s.doc,0xe818);
                RECT title{},body{},red{},green{};
                return bar && IsWindowVisible(bar) && GetWindowRect(bar,&title) && GetWindowRect(page,&body) &&
                    title.left==body.left && title.right==body.right && title.bottom==body.top &&
                    body.bottom>body.top && !(GetWindowLongW(bar,GWL_EXSTYLE)&WS_EX_LAYOUTRTL) &&
                    SendMessageW(bar,TB_GETRECT,0xefa0,LPARAM(&red)) && red.left==0 &&
                    SendMessageW(bar,TB_GETRECT,0xefa2,LPARAM(&green)) && green.left>=red.right &&
                    (GetWindowLongW(s.doc,GWL_STYLE)&WS_CAPTION)==WS_BORDER && GetDlgCtrlID(page)==0;
            };
            Drain();
            Check(inspect(result),"late result grid below physical left lights");
            const auto bar=GetDlgItem(s.doc,0xe818);
            auto green=[&] { SendMessageW(s.doc,WM_COMMAND,0xefa2,LPARAM(bar)); };
            auto interrupted=[&](HWND target,UINT begin,WPARAM w,UINT end,WPARAM back,const char* label) {
                green();
                SendMessageW(target,begin,w,0);
                SendMessageW(target,end,back,0);
                Drain();
                Check(!IsZoomed(s.doc) && inspect(result),label);
                if (IsZoomed(s.doc)) SendMessageW(s.client,WM_MDIRESTORE,WPARAM(s.doc),0);
            };
            for (auto target : {s.frame,s.doc}) {
                green();
                ResizeRoundTrip(target);
                Drain();
                Check(!IsZoomed(s.doc) && inspect(result),target==s.frame ?
                    "passive frame resize retires ordinary green" : "passive document resize retires ordinary green");
                if (IsZoomed(s.doc)) SendMessageW(s.client,WM_MDIRESTORE,WPARAM(s.doc),0);
            }
            interrupted(s.frame,WM_ENTERMENULOOP,1,WM_EXITMENULOOP,1,"menu entry retires queued child command");
            interrupted(s.frame,WM_ENTERSIZEMOVE,0,WM_EXITSIZEMOVE,0,"moving frame retires queued child command");
            interrupted(s.frame,WM_ACTIVATEAPP,0,WM_ACTIVATEAPP,1,"application switch retires queued child command");
            interrupted(s.client,WM_ENABLE,0,WM_ENABLE,1,"client disable retires queued child command");
            green();
            Drain();
            Check(IsZoomed(s.doc),"new green after interruptions");
            SendMessageW(s.client,WM_MDIRESTORE,WPARAM(s.doc),0);
            Drain();
            ShowWindow(result,SW_HIDE);
            Check((GetWindowLongW(s.doc,GWL_STYLE)&WS_CAPTION)==WS_BORDER,
                  "page handoff keeps the system controls retired");
            ShowWindow(grid,SW_SHOWNA);
            Check(inspect(grid),"alternate standalone grid");
            ShowWindow(design,SW_SHOWNA);
            Check((GetWindowLongW(s.doc,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
                  !IsWindowVisible(GetDlgItem(s.doc,0xe818)),"yield when design shares the row");
            ShowWindow(design,SW_HIDE);
            Check(inspect(grid),"resume on return to one grid");
            auto card=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_VISIBLE|WS_CAPTION|WS_THICKFRAME,
                                    4,4,100,64,design,nullptr,cls.hInstance,nullptr);
            auto fields=child(card,L"ListBox");
            SendMessageW(fields,LB_ADDSTRING,0,LPARAM(L"field"));
            SendMessageW(fields,LB_SETCURSEL,0,0);
            ShowWindow(grid,SW_HIDE);
            ShowWindow(result,SW_SHOWNA);
            RECT client{};
            GetClientRect(s.doc,&client);
            auto place=[&](HWND h,int top,int bottom) {
                SetWindowPos(h,nullptr,0,top,client.right,bottom-top,SWP_NOZORDER|SWP_NOACTIVATE);
            };
            // The host reserves the result area before the designer appears.
            place(result,120,client.bottom);
            place(design,0,115);
            ShowWindow(design,SW_SHOWNA);
            RECT lower{},upper{},middle{};
            GetWindowRect(result,&lower);
            GetWindowRect(design,&upper);
            Check(inspect(design) && upper.bottom+5==lower.top && GetDlgItem(s.doc,0xe818)==bar,
                  "design and result retain host divider");
            ShowWindow(result,SW_HIDE);
            RECT parked{};
            GetWindowRect(design,&parked);
            Check(inspect(design) && GetDlgItem(s.doc,0xe818)==bar && EqualRect(&parked,&upper) &&
                  IsWindowVisible(fields) && SendMessageW(fields,LB_GETCURSEL,0,0)==0,
                  "designer alone retains title, field selection and reserved boundary");
            ShowWindow(result,SW_SHOWNA);
            place(result,180,client.bottom);
            place(grid,120,175);
            ShowWindow(grid,SW_SHOWNA);
            SendMessageW(s.doc,WM_THEMECHANGED,0,0);
            GetWindowRect(grid,&middle);
            GetWindowRect(result,&lower);
            Check(inspect(design) && upper.bottom+5==middle.top && middle.bottom+5==lower.top &&
                  IsWindowVisible(fields) && SendMessageW(fields,LB_GETCURSEL,0,0)==0,
                  "three panes retain field selection and dividers after theme change");
            green();
            ShowWindow(result,SW_HIDE);
            Drain();
            SendMessageW(s.doc,WM_THEMECHANGED,0,0);
            RECT criteria{};
            GetWindowRect(design,&parked);
            GetWindowRect(grid,&criteria);
            Check(!IsZoomed(s.doc) && inspect(design) && GetDlgItem(s.doc,0xe818)==bar &&
                  EqualRect(&parked,&upper) && EqualRect(&criteria,&middle) &&
                  IsWindowVisible(fields) && SendMessageW(fields,LB_GETCURSEL,0,0)==0,
                  "designer and criteria survive result hide, cancel queued zoom and retain divider");
            DestroyWindow(card);
            green();
            ShowWindow(grid,SW_HIDE);
            Drain();
            GetWindowRect(design,&parked);
            Check(!IsZoomed(s.doc) && !GetWindow(design,GW_CHILD) && inspect(design) &&
                  GetDlgItem(s.doc,0xe818)==bar && EqualRect(&parked,&upper),
                  "empty designer retains title and divider after last card removal");
            ShowWindow(grid,SW_SHOWNA);
            SendMessageW(s.doc,WM_THEMECHANGED,0,0);
            GetWindowRect(grid,&criteria);
            Check(inspect(design) && GetDlgItem(s.doc,0xe818)==bar && EqualRect(&criteria,&middle),
                  "empty designer and criteria survive refresh");
            card=CreateWindowW(L"Static",nullptr,WS_CHILD|WS_VISIBLE|WS_CAPTION|WS_THICKFRAME,
                               4,4,100,64,design,nullptr,cls.hInstance,nullptr);
            fields=child(card,L"ListBox");
            SendMessageW(fields,LB_ADDSTRING,0,LPARAM(L"replacement"));
            SendMessageW(fields,LB_SETCURSEL,0,0);
            ShowWindow(result,SW_SHOWNA);
            ShowWindow(result,SW_HIDE);
            Check(inspect(design) && GetDlgItem(s.doc,0xe818)==bar && IsWindowVisible(fields) &&
                  SendMessageW(fields,LB_GETCURSEL,0,0)==0,"replacement field list keeps input");
            ShowWindow(result,SW_SHOWNA);
            GetWindowRect(result,&parked);
            Check(inspect(design) && GetDlgItem(s.doc,0xe818)==bar && EqualRect(&parked,&lower),
                  "restored result returns to its original row");
            ShowWindow(design,SW_HIDE);
            ShowWindow(result,SW_HIDE);
            place(grid,0,client.bottom);
            DestroyWindow(result);
            Check(!GetDlgItem(s.doc,0xe818),"destroying peer releases old layout");
            result=child(s.doc,L"Static",false);
            inner=child(result,L"ListBox");
            child(inner,L"Edit");
            child(result,L"Static");
            Drain();
            Check(inspect(grid),"rebuilt peer recognized");
            auto lease=LPARAM(GetPropW(s.frame,OwnerLeaseProperty));
            Check(SendMessageW(s.frame,DetachMessage(),WPARAM(owner),lease)==Acknowledged &&
                  !GetDlgItem(s.doc,0xe818) && GetDlgCtrlID(grid)==0 &&
                  (GetWindowLongW(s.doc,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"release keeps page IDs");
        }
        return errors ? 1 : 0;
    }
    if (lookupOnly) {
        for (bool rtl : {false, true}) {
            Sample s(rtl);
            auto at = [&](int index) { return mdi::NativePopupAt(s.frame, s.menu, index); };
            Check(at(0) == s.file && at(1) == s.window, "unbound native popups");
            Check(s.Start() && at(0) == s.file && at(1) == s.window && !at(2), "automatic ordinary popups");
            s.Merge();
            SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
            Check(at(0) == GetSystemMenu(s.doc, FALSE) && at(1) == s.file && at(2) == s.window &&
                  !at(3) && !at(-1) && !mdi::NativePopupAt(s.frame, s.file, 0), "merged system and business popups");
            SendMessageW(s.client, WM_MDIRESTORE, WPARAM(s.doc), 0);
            Check(at(0) == s.file && at(1) == s.window && !at(2), "document restored");
            auto lease = reinterpret_cast<LPARAM>(GetPropW(s.frame, OwnerLeaseProperty));
            Check(SendMessageW(s.frame, DetachMessage(), WPARAM(owner), lease) == Acknowledged &&
                  at(0) == s.file && at(1) == s.window, "unbound after release");
        }
        fprintf(logFile, "checks=%u failures=%u\n", checks, errors);
        fclose(logFile);
        return errors ? 1 : 0;
    }
    if (rebarOnly) {
        INITCOMMONCONTROLSEX cc{sizeof(cc), ICC_COOL_CLASSES | ICC_BAR_CLASSES};
        if (!InitCommonControlsEx(&cc)) return 5;
        for (bool rtl : {false, true}) {
            Sample s(rtl);
            auto old = s.menu;
            Check(SetMenu(s.frame, nullptr) && !GetMenu(s.frame), "start with no application menu");
            auto band = [&](HWND parent, const wchar_t *kind) {
                return CreateWindowW(kind, nullptr, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                                     parent, nullptr, cls.hInstance, nullptr);
            };
            auto container = band(s.frame, L"Static");
            auto bar = band(container, REBARCLASSNAMEW);
            auto tools = band(bar, TOOLBARCLASSNAMEW);
            Check(tools && probe(&s.context) == ERROR_NOT_SUPPORTED, "a lone toolbar is not an MDI command bar");
            auto commands = band(bar, TOOLBARCLASSNAMEW);
            if (rtl) s.Merge();
            Check(commands && s.Start(), "attach frame with sibling rebar");
            s.menu = GetMenu(s.frame);
            Check(s.menu && s.FrameLeft() && GetMenuItemCount(s.menu)==4, "frame lights at physical left");
            if (!s.menu) continue;
            TITLEBARINFOEX info{sizeof(info)};
            SendMessageW(s.frame, WM_GETTITLEBARINFOEX, 0, LPARAM(&info));
            constexpr DWORD hidden = STATE_SYSTEM_UNAVAILABLE | STATE_SYSTEM_INVISIBLE;
            Check((info.rgstate[2]&hidden)==hidden && (info.rgstate[3]&hidden)==hidden &&
                  (info.rgstate[5]&hidden)==hidden, "old frame buttons unavailable");
            SendMessageW(s.client, WM_MDIRESTORE, WPARAM(s.doc), 0);
            s.Merge();
            SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
            fprintf(logFile, "merged items=%d rtl=%d\n", GetMenuItemCount(s.menu), rtl);
            Check(IsZoomed(s.doc) && s.FrameLeft() && GetParent(tools)==bar && GetParent(commands)==bar,
                  "document maximize and theme preserve frame and toolbars");
            if (!rtl) {
                SendMessageW(s.client, WM_MDIRESTORE, WPARAM(s.doc), 0);
                Check(!IsZoomed(s.doc) && s.FrameLeft() && GetMenuItemCount(s.menu)==4, "document restore");
            }
            auto popup = GetSystemMenu(s.doc, FALSE);
            const auto lease = LPARAM(GetPropW(s.frame, OwnerLeaseProperty));
            Check(SendMessageW(s.frame, DetachMessage(), WPARAM(owner), lease)==Acknowledged &&
                  !GetMenu(s.frame) && !IsMenu(s.menu) && IsMenu(popup) && GetSystemMenu(s.doc,FALSE)==popup &&
                  (GetWindowLongW(s.frame,GWL_STYLE)&WS_CAPTION)==WS_CAPTION, "detach keeps document system menu");
            DestroyWindow(s.frame);
            DestroyMenu(old);
        }
        return errors ? 1 : 0;
    }
    {
        Sample p(true);
        MENUINFO mode{sizeof(mode), MIM_STYLE};
        GetMenuInfo(p.menu, &mode);
        mode.dwStyle |= MNS_NOTIFYBYPOS;
        Check(SetMenuInfo(p.menu, &mode) && p.Start(), "subscribe to positional bar before first merge");
        p.Merge();
        Check(p.Left(), "positional merge has mirrored physical left group");
        const auto bar = reinterpret_cast<LPARAM>(p.menu);
        auto red = [&] {
            SendMessageW(p.frame, WM_ENTERMENULOOP, 0, 0);
            SendMessageW(p.frame, WM_MENUSELECT, mdi::Layout::first, bar);
            SendMessageW(p.frame, WM_EXITMENULOOP, 0, 0);
        };
        red();
        SendMessageW(p.frame, WM_COMMAND, mdi::Layout::first, 0);
        Check(direct == 1 && !closeRequests, "direct same-ID command cannot consume positional red");
        SendMessageW(p.frame, WM_MENUCOMMAND, 9, bar);
        Check(closeRequests == 1 && IsZoomed(p.doc), "positional close reaches application veto");
        red();
        MDICREATESTRUCTW next{L"MdiBindingDoc", L"Second", cls.hInstance, CW_USEDEFAULT, CW_USEDEFAULT,
                              CW_USEDEFAULT, CW_USEDEFAULT, WS_VISIBLE | WS_MAXIMIZE};
        HWND other = reinterpret_cast<HWND>(SendMessageW(p.client, WM_MDICREATE, 0, reinterpret_cast<LPARAM>(&next)));
        SendMessageW(p.frame, WM_MENUCOMMAND, 9, bar);
        Check(other && IsZoomed(other) && IsWindow(p.doc) && closeRequests == 1 && p.Left(),
              "old position cannot close a replacement document");
        auto lease = reinterpret_cast<LPARAM>(GetPropW(p.frame, OwnerLeaseProperty));
        Check(SendMessageW(p.frame, DetachMessage(), reinterpret_cast<WPARAM>(owner), lease) == Acknowledged &&
              p.Restored() && GetMenuInfo(p.menu, &mode) && (mode.dwStyle & MNS_NOTIFYBYPOS),
              "positional menu and native document buttons restored");
        closeRequests = direct = 0;
    }
    {
        Sample s(false);
        auto item = mdi::Item();
        item.fType = MFT_OWNERDRAW;
        item.dwItemData = callbackData;
        Check(!mdi::Row::BusinessPopup(item), "owner-drawn command is not a popup");
        item.hSubMenu = s.file;
        item.dwItemData = 0;
        Check(!mdi::Row::BusinessPopup(item), "unidentified owner-drawn popup stays native");
        item.dwItemData = callbackData;
        item.hbmpItem = HBMMENU_MBAR_CLOSE;
        Check(!mdi::Row::BusinessPopup(item), "reserved close image does not qualify as owner drawing");
        item.fType = MFT_MENUBREAK;
        item.hbmpItem = HBMMENU_CALLBACK;
        Check(!mdi::Row::BusinessPopup(item), "callback image cannot override a host row break");
    }
    for (bool rtl : {false, true}) {
        Sample s(rtl);
        Check(s.Start() && s.FrameLeft(), "start before popup metadata refresh");
        SetActiveWindow(s.frame);
        opened = nullptr;
        const auto before = frameCloses;
        insideShortcut = true;
        PostMessageW(s.frame, WM_KEYDOWN, VK_RETURN, 0);
        PostMessageW(s.frame, WM_KEYDOWN, VK_ESCAPE, 0);
        PostMessageW(s.frame, WM_KEYDOWN, VK_ESCAPE, 0);
        SendMessageW(s.frame, WM_SYSCOMMAND, SC_KEYMENU, 0);
        Drain();
        insideShortcut = false;
        Check(opened == s.file && frameCloses == before, "F10 Enter opens File before merge");
        MENUITEMINFOW change{sizeof(change), MIIM_ID};
        change.wID = 912;
        const bool renamed = SetMenuItemInfoW(s.menu, 4, TRUE, &change) != FALSE;
        SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
        auto currentFile = [&](UINT index, bool split) {
            auto item = mdi::Item();
            return GetMenuItemInfoW(s.menu, index, TRUE, &item) && item.hSubMenu == s.file &&
                   item.wID == 912 && !!(item.fType & MFT_MENUBREAK) == split;
        };
        Check(renamed && s.FrameLeft() && currentFile(4, true), "renumbered File retains frame title");
        auto replacement = CreatePopupMenu();
        AppendMenuW(replacement, MF_STRING, 117, L"&New");
        change.fMask = MIIM_SUBMENU;
        change.hSubMenu = replacement;
        const bool switched = GetSubMenu(s.menu, 4) == s.file && SetMenuItemInfoW(s.menu, 4, TRUE, &change);
        if (switched) {
            DestroyMenu(s.file);
            s.file = replacement;
        } else DestroyMenu(replacement);
        SendMessageW(s.client, WM_MDIREFRESHMENU, 0, 0);
        Check(switched && s.FrameLeft() && currentFile(4, true), "rebuilt File retains frame title");
        s.Merge();
        Check(s.Left() && currentFile(rtl ? 5 : 8, false), "merged document uses rebuilt File");
        auto lease = reinterpret_cast<LPARAM>(GetPropW(s.frame, OwnerLeaseProperty));
        Check(SendMessageW(s.frame, DetachMessage(), reinterpret_cast<WPARAM>(owner), lease) == Acknowledged &&
              s.Restored() && currentFile(1, false), "return latest File without adapter row break");
    }
    {
        Sample s(false);
        MENUITEMINFOW extra{sizeof(extra), MIIM_ID};
        extra.wID = 914;
        Check(SetMenuItemInfoW(s.menu, 0, TRUE, &extra) && s.Start() && s.FrameLeft(),
              "start before host inserts another popup");
        extra.fMask |= MIIM_SUBMENU | MIIM_FTYPE | MIIM_STRING;
        extra.hSubMenu = CreatePopupMenu();
        extra.fType = MFT_MENUBREAK;
        wchar_t name[] = L"&Tools";
        extra.dwTypeData = name;
        const bool inserted = InsertMenuItemW(s.menu, 4, TRUE, &extra) != FALSE;
        auto lease = reinterpret_cast<LPARAM>(GetPropW(s.frame, OwnerLeaseProperty));
        auto tools = mdi::Item(), file = mdi::Item();
        Check(inserted && SendMessageW(s.frame, DetachMessage(), reinterpret_cast<WPARAM>(owner), lease) == Acknowledged &&
              GetMenuItemInfoW(s.menu, 0, TRUE, &tools) && tools.hSubMenu == extra.hSubMenu &&
              (tools.fType & MFT_MENUBREAK) && GetMenuItemInfoW(s.menu, 1, TRUE, &file) &&
              file.hSubMenu == s.file && !(file.fType & MFT_MENUBREAK),
              "preserve host break on inserted namesake and release moved File");
    }
    auto exercisePopup = [](bool ownerDraw, bool rtl) {
        Sample s(rtl);
        drawPopup = ownerDraw;
        MENUITEMINFOW icon{sizeof(icon), MIIM_FTYPE | MIIM_BITMAP | MIIM_DATA};
        icon.hbmpItem = ownerDraw ? nullptr : HBMMENU_CALLBACK;
        icon.fType = ownerDraw ? MFT_OWNERDRAW : MFT_STRING;
        icon.dwItemData = callbackData;
        auto business = [&](UINT slot) {
            auto item = mdi::Item();
            return GetMenuItemInfoW(s.menu, slot, TRUE, &item) && item.hSubMenu == s.file &&
                   item.hbmpItem == icon.hbmpItem && item.dwItemData == callbackData &&
                   !!(item.fType & MFT_OWNERDRAW) == ownerDraw;
        };
        // USER32 caches the first measurement across merges.
        measures = 0;
        Check(SetMenuItemInfoW(s.menu, 0, TRUE, &icon) && business(0),
              ownerDraw ? "host draws popup" : "host installs callback bitmap");
        if (rtl) s.Merge();
        const bool bound = s.Start();
        draws = 0;
        if (!rtl) s.Merge();
        SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
        DrawMenuBar(s.frame);
        RedrawWindow(s.frame, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
        fprintf(logFile, "callback rtl=%d bound=%d left=%d popup=%d measure=%u draw=%u\n", rtl, bound, s.Left(),
                business(rtl ? 5 : 8), measures, draws);
        Check(bound && s.Left() && business(rtl ? 5 : 8) && measures && draws,
              "popup measured and painted by host beside merged lights");
        const UINT slot = rtl ? 5 : 8;
        if (!ownerDraw) {
            Check(mdi::Bitmap(s.menu, slot, nullptr) && DrawMenuBar(s.frame) && s.Left(),
                  "removing business icon keeps both rows");
            measures = draws = 0;
            Check(mdi::Bitmap(s.menu, slot, HBMMENU_CALLBACK) && DrawMenuBar(s.frame) && s.Left() &&
                  business(slot) && measures && draws, "host redraws replacement callback bitmap");
        }
        SetActiveWindow(s.frame);
        opened = nullptr;
        insideShortcut = true;
        SendMessageW(s.frame, WM_SYSCOMMAND, SC_KEYMENU, ownerDraw ? L'~' : L'f');
        Drain();
        insideShortcut = false;
        Check(opened == s.file && IsZoomed(s.doc) && s.Left(), "custom popup preserves File mnemonic");
        SendMessageW(s.client, WM_MDIRESTORE, reinterpret_cast<WPARAM>(s.doc), 0);
        Check(!IsZoomed(s.doc) && s.FrameLeft() && business(4), "custom popup survives document restore");
        // A skin change can replace the drawing context without changing the popup.
        icon.fMask = MIIM_DATA;
        icon.dwItemData = ++callbackData;
        const bool replaced = SetMenuItemInfoW(s.menu, 4, TRUE, &icon) != FALSE;
        draws = 0;
        SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
        Check(replaced && DrawMenuBar(s.frame) && draws && s.FrameLeft() && business(4),
              "new callback data keeps frame lights during theme change");
        s.Merge();
        Check(s.Left() && business(rtl ? 5 : 8), "merge after changing callback data");
        auto lease = reinterpret_cast<LPARAM>(GetPropW(s.frame, OwnerLeaseProperty));
        Check(SendMessageW(s.frame, DetachMessage(), reinterpret_cast<WPARAM>(owner), lease) == Acknowledged &&
              s.Restored() && business(1), "latest drawing data returned with original popup");
    };
    for (bool rtl : {false, true}) {
        exercisePopup(false, rtl);
        exercisePopup(true, rtl);
    }
    drawPopup = false;
    for (bool rtl : {false, true}) {
        Sample s(rtl);
        HBITMAP glyph = CreateBitmap(12, 12, 1, 1, nullptr);
        MENUITEMINFOW align{sizeof(align), MIIM_FTYPE};
        align.fType = MFT_RIGHTJUSTIFY;
        Check(glyph && mdi::Bitmap(s.menu, 0, glyph) && SetMenuItemInfoW(s.menu, 1, TRUE, &align),
              "host supplies a bitmap popup and a trailing aligned popup");
        if (rtl) s.Merge();
        const bool bound = s.Start();
        if (!rtl) s.Merge();
        auto preserved = [&](int index) {
            auto file = mdi::Item(), window = mdi::Item();
            return GetMenuItemInfoW(s.menu, index, TRUE, &file) && file.hSubMenu == s.file &&
                   file.hbmpItem == glyph && GetMenuItemInfoW(s.menu, index + 1, TRUE, &window) &&
                   window.hSubMenu == s.window && window.fType == MFT_RIGHTJUSTIFY;
        };
        Check(bound && s.Left() && preserved(rtl ? 5 : 8),
              rtl ? "mirrored aligned popup stays beside left lights" : "decorated popups allow first merge");
        if (bound) {
            auto refresh = [&](UINT message, auto change, const char *name) {
                const auto oldClose = closeRequests, oldDirect = direct;
                SendMessageW(s.frame, WM_ENTERMENULOOP, 0, 0);
                SendMessageW(s.frame, WM_MENUSELECT, mdi::Layout::first, reinterpret_cast<LPARAM>(s.menu));
                SendMessageW(s.frame, WM_EXITMENULOOP, 0, 0);
                watched = message == WM_SIZE ? s.doc : s.frame;
                watchMessage = message;
                observed = nativeRows = 0;
                change();
                watched = nullptr;
                Check(observed && !nativeRows && s.Left() && preserved(rtl ? 5 : 8) &&
                      GetSubMenu(s.menu, rtl ? 4 : 7) == GetSystemMenu(s.doc, FALSE), name);
                SendMessageW(s.frame, WM_COMMAND, mdi::Layout::first, 0);
                Check(oldClose == closeRequests && oldDirect == direct, "refresh retires stale red without a host command");
            };
            refresh(WM_THEMECHANGED, [&] {
                SendMessageW(s.frame, WM_THEMECHANGED, 0, 0);
            }, "preserve decorated popups and lights during theme callback");
            refresh(WM_DPICHANGED, [&] {
                RECT suggested{};
                GetWindowRect(s.frame, &suggested);
                const auto dpi = GetDpiForWindow(s.frame);
                SendMessageW(s.frame, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
            }, "retain current lights during DPI callback");
            refresh(WM_STYLECHANGED, [&] {
                SetWindowLongW(s.frame, GWL_EXSTYLE, GetWindowLongW(s.frame, GWL_EXSTYLE) ^ WS_EX_ACCEPTFILES);
            }, "preserve title during style callback");
            refresh(WM_SIZE, [&] {
                SetWindowPos(s.frame, nullptr, 0, 0, 890, 530, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
            }, "same maximized child keeps lights during real frame resize");
            auto lease = reinterpret_cast<LPARAM>(GetPropW(s.frame, OwnerLeaseProperty));
            Check(SendMessageW(s.frame, DetachMessage(), reinterpret_cast<WPARAM>(owner), lease) == Acknowledged &&
                  s.Restored() && preserved(1), "detach leaves decorated popups in their native slots");

            // Drive a different density directly through the shared source
            // component. A test desktop need not span two physical monitors.
            mdi::Layout row;
            const auto target = GetDpiForWindow(s.frame) == 192 ? 96u : 192u;
            const auto red = rtl ? 5u : 0u;
            bool changed = row.Apply(s.frame, s.client) &&
                EnableMenuItem(s.menu, red, MF_BYPOSITION | MF_GRAYED) != UINT(-1);
            std::array<MENUITEMINFOW, 3> old{};
            for (UINT i = 0; i < 3; ++i) {
                old[i] = mdi::Item();
                changed &= GetMenuItemInfoW(s.menu, row.Slot(mdi::Layout::first + i), TRUE, &old[i]) != FALSE;
            }
            row.RefreshDpi(s.frame, target);
            DrawMenuBar(s.frame);
            for (UINT i = 0; i < 3; ++i) {
                auto item = mdi::Item();
                BITMAP bitmap{};
                changed &= GetMenuItemInfoW(s.menu, row.Slot(mdi::Layout::first + i), TRUE, &item) &&
                    item.wID == old[i].wID && item.dwItemData == old[i].dwItemData && item.fState == old[i].fState &&
                    item.hbmpItem != old[i].hbmpItem &&
                    GetObjectW(item.hbmpItem, sizeof(bitmap), &bitmap) == sizeof(bitmap) &&
                    bitmap.bmWidth == MulDiv(20, target, 96) && bitmap.bmHeight == MulDiv(14, target, 96);
            }
            Check(changed && row.Current(s.frame) && !row.Selectable(s.frame, mdi::Layout::first) &&
                  s.Left(false) && preserved(rtl ? 1 : 4), "new DPI replaces only the three owned bitmaps");
            Check(row.Restore() && s.Restored() && preserved(1) &&
                  (GetMenuState(s.menu, 5, MF_BYPOSITION) & MFS_DISABLED),
                  "DPI handback retains host restriction and business menus");
            // USER32 can retain a disabled bitmap until it redraws the bar.
            // Query the old objects only after it has released the row.
            DrawMenuBar(s.frame);
            GdiFlush();
            BITMAP prior{};
            bool released = true;
            for (auto &item : old)
                released &= !GetObjectW(item.hbmpItem, sizeof(prior), &prior);
            Check(released, "previous density bitmaps released after native handback");
        }
        DestroyWindow(s.frame);
        Check(GetObjectType(glyph) == OBJ_BITMAP && DeleteObject(glyph), "host retains bitmap ownership");
    }
    Sample a(false), b(true);
    if (!a.doc || !b.doc || !owner) return 6;
    b.Merge();
    AppendMenuW(a.file, MF_STRING, mdi::Layout::first, L"Busy ID");
    Check(probe(&a.context) == ERROR_NOT_SUPPORTED && GetMenuItemCount(a.menu) == 2,
          "conflicting menu command does not claim normal frame");
    RemoveMenu(a.file, mdi::Layout::first, MF_BYCOMMAND);
    // USER32 can leave Restore disabled on a normal frame before attachment.
    const auto frameMenu = GetSystemMenu(a.frame,FALSE);
    Check(EnableMenuItem(frameMenu,SC_RESTORE,MF_BYCOMMAND|MFS_DISABLED) != UINT(-1),
          "preexisting redundant restore on MDI frame");
    Check(a.Start() && GetMenuItemCount(a.menu) == 6 && a.FrameLeft() &&
          GetSubMenu(a.menu, 4) == a.file && GetSubMenu(a.menu, 5) == a.window, "ordinary frame and original popups");
    Check(b.Start() && b.Left(), "independent already merged mirrored frame");
    a.Merge();
    Check(a.Left() && b.Left(), "both native menus have their own physical left group");
    auto frameLight = [&](UINT color, UINT refresh = 0, bool cycle = false) {
        SendMessageW(a.frame, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(a.frame, WM_MENUSELECT, 0xefa0 + color, reinterpret_cast<LPARAM>(a.menu));
        SendMessageW(a.frame, WM_EXITMENULOOP, 0, 0);
        if (refresh) SendMessageW(a.frame, refresh, refresh == WM_KEYDOWN ? VK_ESCAPE : 0, 0);
        if (cycle) {
            ShowWindow(a.frame, SW_MAXIMIZE);
            ShowWindow(a.frame, SW_RESTORE);
        }
        SendMessageW(a.frame, WM_COMMAND, 0xefa0 + color, 0);
    };
    for (auto change : {ResizeRoundTrip, MoveRoundTrip, CancelMove}) for (bool tracking : {false,true}) {
        SendMessageW(a.frame,WM_ENTERMENULOOP,0,0);
        auto select=[&] { SendMessageW(a.frame,WM_MENUSELECT,0xefa2,LPARAM(a.menu)); };
        select();
        if (tracking) { change(a.frame); select(); }
        SendMessageW(a.frame,WM_EXITMENULOOP,0,0);
        if (!tracking) change(a.frame);
        SendMessageW(a.frame,WM_COMMAND,0xefa2,0);
        Check(!IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left() && b.Left(),
              change==CancelMove ? "cancelled move retires frame green" :
              change==MoveRoundTrip ? "passive move cancels frame green" : "passive resize cancels frame green");
        if (IsZoomed(a.frame)) ShowWindow(a.frame,SW_RESTORE);
    }
    frameLight(2, 0, true);
    Check(!IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left(), "frame zoom cycle expires pending green only");
    frameLight(0, WM_THEMECHANGED);
    Check(!frameCloses && !closeRequests && a.Left(), "theme expires the old frame red");
    frameLight(0, WM_KEYDOWN);
    Check(!frameCloses && !closeRequests && a.Left(), "Escape retires pending frame close");
    frameLight(0, WM_SYSCOLORCHANGE);
    Check(!frameCloses && !closeRequests && a.Left(), "system colors expire the old frame red");
    frameLight(0);
    Check(frameCloses == 1 && !closeRequests && a.Left(), "frame close veto never reaches the document");
    frameLight(2);
    Check(IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left(), "frame green maximizes only the outer frame");
    frameLight(2);
    Check(!IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left(), "frame green restores without unmerging");
    auto setRestore = [&](UINT flags) {
        EnableMenuItem(frameMenu, SC_RESTORE, MF_BYCOMMAND | flags);
        SendMessageW(a.frame, WM_INITMENU, WPARAM(a.menu), 0);
    };
    setRestore(MF_ENABLED);
    frameLight(2);
    setRestore(MFS_DISABLED);
    frameLight(2);
    Check(IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left() &&
          (GetMenuState(a.menu,0xefa2,MF_BYCOMMAND) & MFS_DISABLED) &&
          !(GetMenuState(a.menu,0xefa1,MF_BYCOMMAND) & MFS_DISABLED) &&
          !(GetMenuState(a.menu,0xefa0,MF_BYCOMMAND) & MFS_DISABLED),
          "live restore ban affects only frame green");
    setRestore(MF_ENABLED);
    frameLight(2);
    Check(!IsZoomed(a.frame) && IsZoomed(a.doc) && a.Left(),"frame restore re-enabled without unmerging");
    SetWindowLongW(a.frame, GWL_STYLE, GetWindowLongW(a.frame, GWL_STYLE) | WS_CAPTION);
    Check(a.Left(), "host caption rewrite cannot expose native controls");
    const auto originalStyle = GetWindowLongW(a.frame, GWL_STYLE);
    SetWindowLongW(a.frame, GWL_STYLE, originalStyle & ~WS_MINIMIZEBOX);
    DrawMenuBar(a.frame);
    Check(GetMenuItemCount(a.menu) == 9 && GetMenuItemID(a.menu, 0) == 0xefa0 &&
          GetMenuItemID(a.menu, 1) == 0xefa2 && GetMenuItemID(a.menu, 2) == 0xefa3 &&
          GetMenuItemID(a.menu, 3) == mdi::Layout::first && GetSubMenu(a.menu, 7) == a.file,
          "frame capability change preserves document commands and File");
    SetWindowLongW(a.frame, GWL_STYLE, originalStyle);
    DrawMenuBar(a.frame);
    Check(a.Left(), "frame command set restored without duplicating the caption");
    frameLight(1);
    Check(IsIconic(a.frame) && IsZoomed(a.doc), "frame yellow minimizes only its own frame");
    ShowWindow(a.frame, SW_RESTORE);
    Check(a.Left() && IsZoomed(a.doc), "both rows return after taskbar restore");
    Check(probe(&a.context) == ERROR_NOT_SUPPORTED, "duplicate binding rejected");
    SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
    Check(direct == 1 && IsWindow(a.doc), "direct business command is not a lamp selection");
    auto chooseRed = [&] {
        SendMessageW(a.frame, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(a.frame, WM_MENUSELECT, mdi::Layout::first, reinterpret_cast<LPARAM>(a.menu));
        SendMessageW(a.frame, WM_EXITMENULOOP, 0, 0);
    };
    auto lightsEnabled = [&](bool enabled) {
        for (UINT i = 0; i < 3; ++i) {
            const auto state = GetMenuState(a.menu, i + 4, MF_BYPOSITION);
            if (state == UINT(-1) || bool(state & MFS_DISABLED) == enabled) return false;
        }
        return true;
    };
    SetActiveWindow(a.frame);
    for (WORD flags : {WORD(MF_GRAYED), WORD(0)}) {
        EnableMenuItem(a.menu, 4, MF_BYPOSITION | MF_GRAYED);
        DrawMenuBar(a.frame);
        SendMessageW(a.frame, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(a.frame, WM_MENUSELECT, MAKEWPARAM(mdi::Layout::first, flags), reinterpret_cast<LPARAM>(a.menu));
        EnableMenuItem(a.menu, 4, MF_BYPOSITION | MF_ENABLED);
        SendMessageW(a.frame, WM_EXITMENULOOP, 0, 0);
        const auto previous = direct;
        SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
        Check(direct == previous + 1 && !closeRequests && a.Left(),
              flags ? "disabled highlight never turns a business command into Close" :
                      "live disabled slot protects hosts that omit the highlight flags");
    }
    const auto businessCalls = direct;
    chooseRed();
    SetActiveWindow(b.frame);
    bool switched = GetActiveWindow() == b.frame;
    SetActiveWindow(a.frame);
    SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
    Check(switched && GetActiveWindow() == a.frame && !closeRequests && direct == businessCalls && a.Left() && b.Left(),
          "returning from another frame cannot revive a document close");
    chooseRed();
    ShowWindow(a.client, SW_HIDE);
    ShowWindow(a.client, SW_SHOWNA);
    SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
    Check(!closeRequests && direct == businessCalls && a.Left(), "hidden client retires the old document selection");
    chooseRed();
    SendMessageW(a.frame, WM_CANCELMODE, 0, 0);
    SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
    Check(!closeRequests && direct == businessCalls && a.Left(), "cancel mode retires queued document red");
    for (HWND target : {a.client, a.doc, a.frame}) {
        chooseRed();
        EnableWindow(target, FALSE);
        Check(lightsEnabled(false) && b.Left() && GetSubMenu(a.menu, 8) == a.file,
              "disable only the affected document controls");
        EnableWindow(target, TRUE);
        SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
        Check(lightsEnabled(true) && !closeRequests && direct == businessCalls,
              "expired red is neither a close nor a business command");
    }
    chooseRed();
    SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
    Check(closeRequests == 1 && direct == businessCalls, "new selection after re-enable reaches original Close once");
    auto staleRed = [&](HWND target, UINT message, WPARAM setting, const char *label) {
        const auto before = closeRequests;
        chooseRed();
        SendMessageW(target, message, setting, 0);
        SendMessageW(a.frame, WM_COMMAND, mdi::Layout::first, 0);
        Check(closeRequests == before && direct == businessCalls && a.Left() && b.Left(), label);
    };
    chooseRed();
    CancelMove(a.frame);
    SendMessageW(a.frame,WM_COMMAND,mdi::Layout::first,0);
    Check(closeRequests==1 && direct==businessCalls && a.Left() && b.Left(),
          "cancelled move retires merged red without forwarding the business ID");
    chooseRed();
    MoveRoundTrip(a.frame);
    SendMessageW(a.frame,WM_COMMAND,mdi::Layout::first,0);
    Check(closeRequests==1 && direct==businessCalls && a.Left() && b.Left(),
          "moving frame cancels merged document close without forwarding its ID");
    chooseRed();
    ResizeRoundTrip(a.frame);
    SendMessageW(a.frame,WM_COMMAND,mdi::Layout::first,0);
    Check(closeRequests==1 && direct==businessCalls && a.Left() && b.Left(),
          "passive frame resize retires merged red without dispatching same ID");
    staleRed(a.doc, WM_KEYDOWN, VK_ESCAPE, "Escape in document retires merged red");
    staleRed(a.client, WM_SYSKEYDOWN, VK_ESCAPE, "Escape in workspace retires merged red");
    staleRed(a.doc, WM_THEMECHANGED, 0, "document theme retires old selection");
    staleRed(a.client, WM_THEMECHANGED, 0, "client theme retires old selection");
    staleRed(a.client, WM_SYSCOLORCHANGE, 0, "client palette retires old selection");
    staleRed(a.doc, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, "document contrast retires old selection");
    staleRed(a.frame, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS, "frame metrics retire old document selection");
    auto shortcut = [](const Sample &sample, wchar_t key, HMENU bar = nullptr) {
        return SendMessageW(sample.frame, WM_MENUCHAR, MAKEWPARAM(key, bar ? MF_POPUP : 0),
                            reinterpret_cast<LPARAM>(bar ? bar : sample.menu));
    };
    const auto fileChoice = shortcut(a, L'~');
    const auto windowChoice = shortcut(a, L'^');
    const auto systemChoice = shortcut(a, L'!');
    fprintf(logFile, "fixed mnemonic positions: system=%u file=%u window=%u\n",
            LOWORD(systemChoice), LOWORD(fileChoice), LOWORD(windowChoice));
    Check(HIWORD(fileChoice) == MNC_EXECUTE && GetSubMenu(a.menu, LOWORD(fileChoice)) == a.file,
          "fixed File ordinal executes the original popup, not Minimize");
    Check(HIWORD(windowChoice) == MNC_SELECT && GetSubMenu(a.menu, LOWORD(windowChoice)) == a.window,
          "fixed Window ordinal selects its original popup");
    Check(HIWORD(systemChoice) == MNC_SELECT && GetSubMenu(a.menu, LOWORD(systemChoice)) == GetSystemMenu(a.doc, FALSE),
          "fixed system ordinal cannot select Close");
    Check(shortcut(a, L'#') == MAKELRESULT(8, MNC_SELECT) && shortcut(a, L'~', a.file) == MAKELRESULT(1, MNC_EXECUTE),
          "current ordinals and nested popup replies unchanged");
    Check(shortcut(b, L'~') == MAKELRESULT(5, MNC_EXECUTE) && shortcut(b, L'^') == MAKELRESULT(6, MNC_SELECT),
          "mirrored popup replies skip the frame caption");
    if (LOWORD(fileChoice) == 8) {
        // SC_KEYMENU goes to the active frame, even if a different
        // top-level window receives the test message.
        SetActiveWindow(a.frame);
        Check(GetActiveWindow() == a.frame, "keyboard targets the normal frame");
        insideShortcut = true;
        SendMessageW(a.frame, WM_SYSCOMMAND, SC_KEYMENU, L'~');
        Drain();
        insideShortcut = false;
        fprintf(logFile, "opened=%p file=%p zoom=%d left=%d\n", opened, a.file, IsZoomed(a.doc), a.Left());
        Check(opened == a.file && IsZoomed(a.doc) && a.Left(), "native menu loop opens File without changing document");
    }
    Check(HIWORD(shortcut(a, L'?')) == MNC_IGNORE && a.Left(), "cancel stale mnemonic after reentrant theme change");
    // The host can revoke the highlighted frame command in the menu loop.
    // Document, frame and system menus have independent permission state.
    for (Sample *sample : {&a, &b}) {
        const auto root = sample->frame;
        const auto menu = sample->menu;
        const UINT pos = sample->mirrored ? 3 : 0;
        const auto before = frameCloses;
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(root, WM_MENUSELECT, 0xefa0, reinterpret_cast<LPARAM>(menu));
        EnableMenuItem(menu, pos, MF_BYPOSITION | MF_GRAYED);
        SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        Check(GetMenuItemID(menu, pos) == 0xefa0 && (GetMenuState(menu, pos, MF_BYPOSITION) & MFS_DISABLED),
              "host denial survives menu exit");
        EnableMenuItem(menu, pos, MF_BYPOSITION | MF_ENABLED);
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(frameCloses == before, "frame permission round trip expires queued Close");
        EnableMenuItem(menu, pos, MF_BYPOSITION | MF_GRAYED);
        EnableWindow(root, FALSE);
        EnableWindow(root, TRUE);
        Check((GetMenuState(menu, pos, MF_BYPOSITION) & MFS_DISABLED) && sample->Left(),
              "host ban survives modal disable and enable");
        SendMessageW(root, WM_THEMECHANGED, 0, 0);
        Check((GetMenuState(menu, pos, MF_BYPOSITION) & MFS_DISABLED) &&
              !(GetMenuState(menu, 1, MF_BYPOSITION) & MFS_DISABLED),
              "host ban does not suppress an unrelated frame command");
        const auto style = GetWindowLongW(root, GWL_STYLE);
        SetWindowLongW(root, GWL_STYLE, style & ~WS_MINIMIZEBOX);
        DrawMenuBar(root);
        const UINT reduced = sample->mirrored ? 2 : 0;
        Check(GetMenuItemID(menu, reduced) == 0xefa0 &&
              (GetMenuState(menu, reduced, MF_BYPOSITION) & MFS_DISABLED),
              "host denial follows Close across a capability change");
        SetWindowLongW(root, GWL_STYLE, style);
        DrawMenuBar(root);
        Check(sample->Left() && (GetMenuState(menu, pos, MF_BYPOSITION) & MFS_DISABLED),
              "host denial follows Close back to the full row");
        EnableMenuItem(menu, pos, MF_BYPOSITION | MF_ENABLED);
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(root, WM_MENUSELECT, 0xefa0, reinterpret_cast<LPARAM>(menu));
        SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(frameCloses == before + 1 && sample->Left(), "fresh frame selection reaches veto once");
    }
    auto first = reinterpret_cast<LPARAM>(GetPropW(a.frame, OwnerLeaseProperty));
    SendMessageW(a.doc, WM_APP + 13, 0, 0);
    Drain();
    Check(a.Restored() && b.Left(), "deferred release affects only the requesting frame");
    Check(a.Start() && a.Left(), "rebind already merged frame");
    SendMessageW(a.frame, QueuedDetachMessage(), reinterpret_cast<WPARAM>(owner), first);
    Drain();
    Check(a.Left() && GetPropW(a.frame, OwnerProperty) == owner, "old lease cannot release new group");
    SendMessageW(b.doc, WM_APP + 14, 0, 0);
    Check(!IsWindow(b.frame) && a.Left(), "frame destruction inside child callback preserves other window");
    DestroyWindow(owner);
    // Out-of-context WinEvents are asynchronous. Wait on queue activity
    // only until the one pending owner-destroy notification arrives.
    const auto deadline = GetTickCount64() + 1500;
    Drain();
    while (GetPropW(a.frame, OwnerProperty)) {
        const auto now = GetTickCount64();
        if (now >= deadline ||
            MsgWaitForMultipleObjectsEx(0, nullptr, DWORD(deadline - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
            break;
        Drain();
    }
    fprintf(logFile, "after owner destroy: owner=%p lease=%p id=%u count=%d\n",
            GetPropW(a.frame, OwnerProperty), GetPropW(a.frame, OwnerLeaseProperty),
            GetMenuItemID(a.menu, 0), GetMenuItemCount(a.menu));
    Check(a.Restored(), "owner destruction restores native merged menu");
    fprintf(logFile, "checks=%u failures=%u\n", checks, errors);
    fclose(logFile);
    return errors ? 1 : 0;
}
