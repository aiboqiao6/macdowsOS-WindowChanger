#include "../../adapter-api.h"
#ifndef STYLER_TEST_WTL
#include "../../win32-frame-role.h"
#endif
#include <commctrl.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <cstdio>
#include <fstream>
#include <string>
#include <windowsx.h>
#ifdef STYLER_TEST_ATL_AX
#include <atlbase.h>
#include <atlwin.h>
#include <atlhost.h>
#endif

#ifdef STYLER_TEST_WTL
#include <atlbase.h>
#include <atlapp.h>
#include <atlwin.h>
#include <atldlgs.h>
WTL::CAppModule _Module;
#endif

using namespace styler;
namespace {
int checks{}, failures{}, closes{}, commands{}, popupIndex{-1};
constexpr UINT ownerAction = 810;
constexpr ULONG_PTR ownerData = 0x1728;
HMENU drawnMenu{}, initializedMenu{}, selectedMenu{};
UINT selectedIndex{};
HMENU tkPositionMenu{};
UINT tkPositionIndex{}, tkPositionCount{};
void Check(bool value, const char *what) {
    ++checks;
    if (!value) {
        printf("FAIL %s\n", what);
        ++failures;
    }
    fflush(stdout);
}
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MENUCOMMAND) {
        tkPositionMenu=HMENU(l);
        tkPositionIndex=UINT(w);
        ++tkPositionCount;
        return 0;
    }
    if (m == WM_INITMENU) initializedMenu = HMENU(w);
    if (m == WM_MENUSELECT && l && (HIWORD(w) & MF_POPUP)) {
        selectedMenu = HMENU(l);
        selectedIndex = LOWORD(w);
    }
    if (m == WM_MEASUREITEM && !w && l) {
        auto& item = *reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if (item.CtlType == ODT_MENU && item.itemID == ownerAction && item.itemData == ownerData) {
            item.itemWidth = 62;
            item.itemHeight = GetSystemMetrics(SM_CYMENU);
            return TRUE;
        }
    }
    if (m == WM_DRAWITEM && !w && l) {
        const auto& item = *reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if (item.CtlType == ODT_MENU && item.itemID == ownerAction && item.itemData == ownerData) {
            drawnMenu = reinterpret_cast<HMENU>(item.hwndItem);
            auto rect = item.rcItem;
            DrawTextW(item.hDC, L"Action", -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            return TRUE;
        }
    }
    if (m == WM_CLOSE) { ++closes; return 0; } // application veto
    if (m == WM_COMMAND) { ++commands; return 0; }
    if (m == WM_INITMENUPOPUP) popupIndex = LOWORD(l);
    if (m == WM_MENUCHAR && LOWORD(w) == 'X') return MAKELRESULT(1, MNC_EXECUTE);
    return DefWindowProcW(h, m, w, l);
}
HMENU MakeMenu() {
    HMENU menu = CreateMenu();
    for (auto name : {L"&File", L"&Edit", L"&Help"}) {
        auto popup = CreatePopupMenu();
        AppendMenuW(popup, MF_STRING, 17, L"&Action");
        AppendMenuW(menu, MF_POPUP, UINT_PTR(popup), name);
    }
    return menu;
}
void Inspect(HWND h, bool mirror) {
    auto bar = GetMenu(h);
    RECT box{}, client{}, red{}, green{}, label{}, file{};
    GetWindowRect(h, &box);
    GetClientRect(h, &client);
    GetMenuItemRect(h, bar, mirror ? 3 : 0, &red);
    GetMenuItemRect(h, bar, mirror ? 1 : 2, &green);
    GetMenuItemRect(h, bar, mirror ? 0 : 3, &label);
    GetMenuItemRect(h, bar, 4, &file);
    printf("mirror=%d client=%ldx%ld edge=%ld row=%ld body=%ld label=%ld..%ld\n",mirror,client.right,
           client.bottom,red.left-box.left,red.top-box.top,file.top-box.top,label.left-box.left,label.right-box.left);
    Check(red.right > red.left && red.left < green.left && red.left >= box.left &&
          red.left - box.left <= GetSystemMetrics(SM_CXSIZEFRAME)+GetSystemMetrics(SM_CXMENUSIZE),
          "physical leading edge");
    Check(red.top == green.top && red.top == label.top && red.bottom == file.top, "two contiguous rows");
    Check(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(label.left+2, label.top+2)) == HTCAPTION, "title drag");
    Check(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(red.left+2, red.top+2)) == HTMENU, "lamp hit");
    Check(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(file.left+2, file.top+2)) == HTMENU, "popup hit");
}
void Pump();
void KeyboardFirst(HWND h) {
    SetActiveWindow(h);
    const auto before = closes;
    popupIndex = -1;
    PostMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
    PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);
    PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0);
    SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
    Pump();
    Check(popupIndex == 0 && closes == before, "F10 Enter opens first business popup");
}
void KeyboardLamp(HWND h, int index) {
    // Run the real USER32 loop, including its state-dependent refresh of
    // SC_RESTORE and SC_MAXIMIZE and the final posted WM_COMMAND.
    SetActiveWindow(h);
    const bool rtl = (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    const auto menu = GetMenu(h);
    int entry = 0;
    while (entry < GetMenuItemCount(menu) && GetMenuItemID(menu,entry) >= 0xefa0 &&
           GetMenuItemID(menu,entry) <= 0xefa4) ++entry;
    if (entry == GetMenuItemCount(menu)) entry = 0;
    for (int i = entry; i > index; --i) PostMessageW(h, WM_KEYDOWN, rtl ? VK_RIGHT : VK_LEFT, 0);
    for (int i = entry; i < index; ++i) PostMessageW(h, WM_KEYDOWN, rtl ? VK_LEFT : VK_RIGHT, 0);
    // Test an accepted Enter on its own. Posting Escape here places a
    // cancellation between WM_EXITMENULOOP and the selected command.
    // The isolated runner bounds a stuck menu.
    PostMessageW(h, WM_KEYDOWN, VK_RETURN, 0);
    SendMessageW(h, WM_SYSCOMMAND, SC_KEYMENU, 0);
    Pump();
}
// Reproduce the sizing pass some frameworks send after WM_GETMINMAXINFO.
// Only an active, maximized system frame should use the monitor work area.
void CheckFrameArea(HWND root, bool managed=true) {
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(root,MONITOR_DEFAULTTONEAREST),&monitor)) {
        Check(false,"query window monitor");
        return;
    }
    auto bounds = [root](RECT r) {
        return WINDOWPOS{root,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE};
    };
    auto request=bounds(monitor.rcMonitor);
    const auto expected=bounds(managed ? monitor.rcWork : monitor.rcMonitor);
    SendMessageW(root,WM_WINDOWPOSCHANGING,0,LPARAM(&request));
    Check(request.x==expected.x && request.y==expected.y && request.cx==expected.cx && request.cy==expected.cy,
          managed ? "maximized system frame respects taskbar" : "preserve fullscreen or normal bounds");
    request=bounds(monitor.rcMonitor);
    const auto custom=--request.cy;
    SendMessageW(root,WM_WINDOWPOSCHANGING,0,LPARAM(&request));
    Check(request.cy==custom,"preserve application maximize size");
}
void SelectLamp(HWND h, UINT id) {
    SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
    SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(id, MF_MOUSESELECT), LPARAM(GetMenu(h)));
    SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
    SendMessageW(h, WM_EXITMENULOOP, 0, 0);
    SendMessageW(h, WM_COMMAND, id, 0);
}
void Pump() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
constexpr COLORREF redDot=RGB(255,95,87), yellowDot=RGB(255,189,46), greenDot=RGB(40,200,64);
// A menu item can be present, enabled and still entirely blank.
bool PaintedLamps(HWND h, std::initializer_list<COLORREF> colors) {
    RECT box{};
    if (!GetWindowRect(h,&box)) return false;
    auto screen=GetDC(h);
    auto dc=CreateCompatibleDC(screen);
    auto bitmap=CreateCompatibleBitmap(screen,box.right-box.left,box.bottom-box.top);
    ReleaseDC(h,screen);
    auto old=SelectObject(dc,bitmap);
    bool ok=old!=nullptr;
    const bool rtl=(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)!=0;
    if (rtl) SetLayout(dc,LAYOUT_RTL);
    if (ok) SendMessageW(h,WM_PRINT,WPARAM(dc),PRF_NONCLIENT);
    if (rtl) SetLayout(dc,0);
    RECT frame{};
    if (FAILED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame)))) ok=false;
    // WM_PRINT and menu coordinates follow the target window context.
    // DWM always reports screen pixels, including for legacy clients.
    POINT origin{frame.left,frame.top};
    if (!PhysicalToLogicalPointForPerMonitorDPI(h,&origin)) ok=false;
    frame.left=origin.x;
    const int dpi=GetDpiForWindow(h), pitch=MulDiv(20,dpi,96);
    int index=0;
    LONG rowTop=0;
    int pos=rtl ? int(colors.size()) : 0;
    const bool focused=GetForegroundWindow()==h;
    for (auto color : colors) {
        if (!focused && (color==redDot || color==yellowDot || color==greenDot))
            color=RGB(181,181,181);
        RECT r{};
        if (!GetMenuItemRect(h,GetMenu(h),pos,&r)) { ok=false; break; }
        printf("lamp width=%ld height=%ld dpi=%u\n", r.right-r.left, r.bottom-r.top, GetDpiForWindow(h));
        // The close command includes the leading inset. Check actual
        // ink against the physical DWM edge independently of slot width.
        if (!index) rowTop=r.top;
        if (rowTop!=r.top) ok=false;
        const int padding=r.right-r.left-pitch;
        if (padding<0 || padding>(index ? 0 : MulDiv(8,dpi,96))) ok=false;
        const int y=(r.top+r.bottom)/2-box.top;
        int left=r.right, right=r.left;
        for (int x=r.left;x<r.right;++x) {
            COLORREF sample=GetPixel(dc,x-box.left,y);
            if (sample==color) {
                if (x<left) left=x;
                right=x+1;
            }
        }
        const int center=(left+right)/2-frame.left;
        const int expected=MulDiv(18+20*index,dpi,96);
        printf("paint center=%d expected=%d solid=%d edge=%ld\n",center,expected,right-left,frame.left);
        if (right-left < MulDiv(8,dpi,96) || abs(center-expected)>1) ok=false;
        auto pixel=GetPixel(dc,frame.left+expected-box.left,y);
        ++index;
        // Expect the requested color even when the adapter incorrectly grays a live action.
        // Tests for intentional restrictions provide the disabled color explicitly.
        printf("slot %d pixel=%06lx expected=%06lx\n",pos,pixel,color);
        if (abs(GetRValue(pixel)-GetRValue(color))>2 || abs(GetGValue(pixel)-GetGValue(color))>2 ||
            abs(GetBValue(pixel)-GetBValue(color))>2) ok=false;
        pos+=rtl ? -1 : 1;
    }
    if (old) SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return ok;
}
// Dialog resources found in companion libraries. Only the layout
// and control types are recreated. No application library is loaded.
namespace modal_body {
enum class Body { Progress, List, Late, Minimize, SizingShell, MinShell, MaxShell, TabTool, ReadOnlyList, Transfer, OwnedEdit, OwnedReport };
int shows;
INT_PTR CALLBACK NativeDialog(HWND,UINT,WPARAM,LPARAM) { return FALSE; }
INT_PTR CALLBACK Proc(HWND h,UINT msg,WPARAM w,LPARAM) {
    if (msg==WM_SHOWWINDOW && w) {
        ++shows;
        Check(GetPropW(h,InlineProperty) && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),
              "modal replacement published before show");
    }
    if (msg==WM_CLOSE) { ++closes; return TRUE; }
    return FALSE;
}
int Run(AdapterProbeV1 probe,AdapterAttachV1 attach,HWND controller) {
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_PROGRESS_CLASS|ICC_TAB_CLASSES|ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&init);
    auto parent=CreateWindowW(L"Static",L"Parent",WS_OVERLAPPEDWINDOW,0,0,680,460,nullptr,nullptr,nullptr,nullptr);
    for (auto kind:{Body::Progress,Body::List,Body::Late,Body::Minimize,
                   Body::SizingShell,Body::MinShell,Body::MaxShell,Body::TabTool,Body::ReadOnlyList,Body::Transfer,
                   Body::OwnedEdit,Body::OwnedReport}) for (bool rtl:{false,true}) {
        const bool shell=kind==Body::SizingShell || kind==Body::MinShell || kind==Body::MaxShell;
        const bool report=kind==Body::OwnedReport;
        const bool ownedForm=report || kind==Body::OwnedEdit;
        const bool mini=kind==Body::Minimize || kind==Body::MinShell || ownedForm;
        const bool maxi=kind==Body::MaxShell;
        const bool pair=mini || maxi;
        const bool late=kind==Body::Late || shell;
        const bool tabTool=kind==Body::TabTool;
        const bool transfer=kind==Body::Transfer;
        const bool status=kind==Body::ReadOnlyList;
        const bool list=kind==Body::List;
        const auto owner=(rtl || ownedForm)?parent:nullptr;
        // Preserve the same command slots when children arrive after show.
        const bool panel=!pair;
        const bool maxSlots=maxi;
        printf("modal body=%d owned-mirror=%d\n",int(kind),rtl);
        struct alignas(DWORD) Template {
            DLGTEMPLATE data{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_SETFONT,
                             0,0,0,0,240,155};
            WORD menu{},cls{},title{},points{9};
            wchar_t face[12]{L"Segoe UI"};
        } tpl;
        tpl.data.style|=mini?WS_MINIMIZEBOX:list?DS_3DLOOK:DS_FIXEDSYS;
        if (kind==Body::SizingShell) tpl.data.style|=WS_THICKFRAME;
        if (mini && shell) tpl.data.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|DS_SETFONT|DS_CENTER;
        if (maxi) tpl.data.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_MAXIMIZEBOX|DS_SETFONT;
        if (rtl) tpl.data.dwExtendedStyle=WS_EX_LAYOUTRTL;
        if (tabTool) tpl.data.dwExtendedStyle|=WS_EX_TOOLWINDOW;
        if (status) tpl.data.style=WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_SETFONT|DS_CENTER;
        if (ownedForm) tpl.data.style=WS_CAPTION|WS_SYSMENU|DS_SETFONT|WS_MINIMIZEBOX|
                                     (report?0:DS_MODALFRAME|DS_SETFOREGROUND);
        if (transfer) tpl.data.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|DS_SETFONT;
        auto addField=[](HWND target) {
            auto field=CreateWindowW(WC_EDITW,L"Selection",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
                                     10,10,90,25,target,HMENU(300),nullptr,nullptr);
            SendMessageW(field,EM_SETSEL,1,4);
            CreateWindowW(WC_BUTTONW,L"",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON|WS_TABSTOP,
                          10,70,90,25,target,HMENU(IDCANCEL),nullptr,nullptr);
            return field;
        };
        LRESULT selection=MAKELRESULT(1,4), activated=selection;
        if (shell && pair) {
            // First activation may select all text in the first tab stop.
            // Compare with the native dialog manager for this exact template.
            auto native=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,owner,NativeDialog,0);
            if (!native) return 3;
            ShowWindow(native,SW_SHOWNOACTIVATE);
            auto field=addField(native);
            Check(field && SendMessageW(field,EM_GETSEL,0,0)==selection,"native selection before activation");
            SendMessageW(native,WM_SYSCOMMAND,mini?SC_MINIMIZE:SC_MAXIMIZE,0);
            Pump();
            Check(mini ? IsIconic(native) : IsZoomed(native),"reference system command");
            if (mini) ShowWindow(native,SW_RESTORE);
            activated=SendMessageW(field,EM_GETSEL,0,0);
            printf("native first activation selection=%08lx\n",static_cast<unsigned long>(activated));
            DestroyWindow(native);
        }
        shows=0;
        auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,owner,Proc,0);
        if (!h) return 3;
        SetWindowTextW(h,L"Modal");
        auto child=[&](LPCWSTR cls,int id,int x,int y,DWORD flags=0) {
            return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|flags,x,y,90,25,h,
                                 HMENU(INT_PTR(id)),nullptr,nullptr);
        };
        auto populate=[&] {
            if (ownedForm) {
                if (report) {
                    auto field=child(WC_LISTVIEWW,300,10,10,WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL);
                    LVITEMW item{};
                    item.mask=LVIF_PARAM;
                    item.lParam=76;
                    Check(ListView_InsertItem(field,&item)==0,"insert report item");
                    ListView_SetItemState(field,0,LVIS_SELECTED,LVIS_SELECTED);
                    child(WC_BUTTONW,301,10,70,WS_TABSTOP);
                } else addField(h);
                return;
            }
            if (status || transfer) {
                for (int i=0;i<(transfer?2:1);++i) {
                    child(WC_STATICW,200+i,10+110*i,10);
                    auto field=child(WC_LISTBOXW,300+i,10+110*i,40,
                                     WS_TABSTOP|LBS_NOTIFY|(transfer?LBS_EXTENDEDSEL:LBS_NOSEL));
                    SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"First"));
                    SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"Second"));
                    if (transfer) SendMessageW(field,LB_SETSEL,TRUE,i);
                }
                child(WC_BUTTONW,IDOK,10,100,WS_TABSTOP|BS_DEFPUSHBUTTON);
                child(WC_BUTTONW,IDCANCEL,110,100,WS_TABSTOP);
                if (transfer) child(WC_BUTTONW,3010,210,100,WS_TABSTOP);
                return;
            }
            if (tabTool) {
                child(WC_TABCONTROLW,300,10,10,WS_TABSTOP);
                return;
            }
            if (shell) {
                addField(h);
                return;
            }
            if (mini || list) for (int i=0;i<3;++i)
                child(L"Button",100+i,10+100*i,120);
            for (int i=0;i<(mini?3:1);++i) child(L"Static",200+i,10,10+30*i);
            if (list) {
                auto field=child(L"ListBox",300,120,10,LBS_NOTIFY);
                SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"First"));
                SendMessageW(field,LB_ADDSTRING,0,LPARAM(L"Second"));
                SendMessageW(field,LB_SETCURSEL,1,0);
            } else if (!mini) SendMessageW(child(PROGRESS_CLASSW,300,120,10),PBM_SETPOS,62,0);
        };
        if (!late) populate();
        AdapterContextV1 ctx;
        ctx.window=h; ctx.owner=controller; ctx.adapterId=301;
        SetPropW(h,RequestProperty,controller);
        SetPropW(h,PendingShowProperty,controller);
        if (mini) {
            TITLEBARINFOEX original{sizeof(original)};
            SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&original));
            Check((original.rgstate[3]&STATE_SYSTEM_UNAVAILABLE) && !IsRectEmpty(&original.rgrect[3]),
                  "native fixed form reserves disabled maximize");
        }
        if (shell || ownedForm) {
            auto panel=child(WC_BUTTONW,901,10,10,BS_OWNERDRAW);
            Check(panel && probe(&ctx)==ERROR_NOT_SUPPORTED,"reject custom action before showing dialog");
            DestroyWindow(panel);
        }
        if (status || transfer) {
            auto field=GetDlgItem(h,300);
            auto flags=GetWindowLongW(field,GWL_STYLE);
            SetWindowLongW(field,GWL_STYLE,flags & ~WS_TABSTOP);
#ifndef STYLER_TEST_WTL
            Check(!native_frame::SelectionSheetBody(h,GetCurrentThreadId(),GetWindowLongW(h,GWL_STYLE)),
                  "reject incomplete selection sheet");
#endif
            // An owned fixed modal dialog also has an independent USER32 caption route.
            Check(probe(&ctx)==((status && owner)?ERROR_SUCCESS:ERROR_NOT_SUPPORTED),
                  "only the ordinary owned modal route remains");
            SetWindowLongW(field,GWL_STYLE,flags);
        }
        if (tabTool) {
            auto extra=child(WC_STATICW,902,10,10);
            Check(extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"reject unrelated tool body");
            DestroyWindow(extra);
            auto tabs=GetDlgItem(h,300);
            auto flags=GetWindowLongW(tabs,GWL_STYLE);
            SetWindowLongW(tabs,GWL_STYLE,flags|TCS_OWNERDRAWFIXED);
            Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"reject custom tab strip");
            SetWindowLongW(tabs,GWL_STYLE,flags);
        }
        auto clientTop=[&] {
            RECT box{};
            POINT pt{};
            return GetWindowRect(h,&box) && ClientToScreen(h,&pt) ? pt.y-box.top : -1L;
        };
        const auto originalInset=clientTop();
        auto result=probe(&ctx);
        if (!result) result=attach(&ctx);
        RemovePropW(h,PendingShowProperty);
        RemovePropW(h,RequestProperty);
        Check(!result && !IsWindowVisible(h),"attach hidden modal");
        if (result) { DestroyWindow(h); continue; }
        auto bar=GetMenu(h);
        if (kind==Body::Late && !owner)
            Check(!GetWindow(h,GW_CHILD) && GetMenuItemCount(bar)==4 &&
                  (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
                  (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MFS_DISABLED) && clientTop()==originalInset,
                  "empty template has inert slots before reveal");
        ShowWindow(h,SW_SHOWNOACTIVATE);
        if (late) populate();
        auto content=GetDlgItem(h,mini && !shell && !ownedForm?102:300);
        if (tabTool) {
            TCITEMW item{};
            item.mask=TCIF_TEXT;
            wchar_t first[]=L"General", second[]=L"Details";
            item.pszText=first;
            Check(TabCtrl_InsertItem(content,0,&item)==0,"populate first tab after reveal");
            item.pszText=second;
            Check(TabCtrl_InsertItem(content,1,&item)==1,"populate second tab after reveal");
            TabCtrl_SetCurSel(content,1);
        }
        auto current=[&] {
            return content && GetParent(content)==h && GetWindow(h,GW_OWNER)==owner &&
                (report ? (ListView_GetItemCount(content)==1 && ListView_GetSelectedCount(content)==1) :
                 ownedForm ? GetWindowTextLengthW(content)==9 :
                 status ? (SendMessageW(content,LB_GETCOUNT,0,0)==2 && (GetWindowLongW(content,GWL_STYLE)&LBS_NOSEL)) :
                 transfer ? (SendMessageW(content,LB_GETSEL,0,0)==1 && SendDlgItemMessageW(h,301,LB_GETSEL,1,0)==1) :
                 tabTool ? (TabCtrl_GetItemCount(content)==2 && TabCtrl_GetCurSel(content)==1) :
                 shell ? (GetWindowTextLengthW(content)==9 && SendMessageW(content,EM_GETSEL,0,0)==selection) :
                    mini || (list ? SendMessageW(content,LB_GETCURSEL,0,0)==1 :
                                    SendMessageW(content,PBM_GETPOS,0,0)==62)) &&
                GetMenu(h)==bar && GetMenuItemCount(bar)==((mini || panel || maxSlots)?4:pair?3:2) &&
                GetMenuItemID(bar,rtl?((mini || panel || maxSlots)?3:pair?2:1):0)==0xefa0 &&
                (!pair || GetMenuItemID(bar,(mini && rtl) || (maxSlots && !rtl)?2:1)==(maxi?0xefa2u:0xefa1u)) &&
                (!maxSlots || (GetMenuItemID(bar,rtl?2:1)==0xefa1 &&
                               (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED))) &&
                (!panel || (GetMenuItemID(bar,rtl?2:1)==0xefa1 &&
                            (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED))) &&
                (!(mini || panel) || (GetMenuItemID(bar,rtl?1:2)==0xefa2 &&
                                (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MFS_DISABLED))) &&
                !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME);
        };
        Check(shows==1 && current(),"stable reveal and body");
        if (tabTool || (shell && kind!=Body::MinShell))
            Check(originalInset>0 && clientTop()==originalInset,"utility or sizing dialog retains original client origin");
        SetWindowTextW(h,L"Update");
        SendMessageW(h,WM_THEMECHANGED,0,0);
        SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
        Check(current(),"synchronous caption suppression");
        SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        if (mini) {
            SelectLamp(h,0xefa2); Pump();
            Check(!IsZoomed(h) && current(),"fixed form ignores disabled maximize");
        }
        if (panel) {
            SelectLamp(h,0xefa1);
            SelectLamp(h,0xefa2);
            Pump();
            Check(!IsZoomed(h) && !IsIconic(h) && current(),"panel placeholders cannot change window state");
        }
        Check(shows==1 && current() && (panel?PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}):
              mini?PaintedLamps(h,{redDot,yellowDot,RGB(150,150,150)}):
              PaintedLamps(h,{redDot,RGB(150,150,150),greenDot})),
              "painted modal lamps after frame refresh");
        if (mini) {
            SelectLamp(h,0xefa1); Pump();
            Check(IsIconic(h),"minimize original dialog");
            ShowWindow(h,SW_RESTORE);
            selection=activated;
            Check(!IsIconic(h) && current(),"restore original dialog");
        }
        if (maxi) {
            SelectLamp(h,0xefa2); Pump();
            selection=activated;
            Check(IsZoomed(h) && current(),"maximize without minimize capability");
            SendMessageW(h,WM_THEMECHANGED,0,0);
            SelectLamp(h,0xefa2); Pump();
            Check(!IsZoomed(h) && current(),"restore after refreshing maximum-only shell");
        }
        if (shell && pair) {
            selection=MAKELRESULT(2,6);
            SendMessageW(content,EM_SETSEL,2,6);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            Check(current(),"preserve selection in active dialog during theme change");
        }
        int before=closes;
        SelectLamp(h,0xefa0); Pump();
        Check(closes==before+1 && current(),"modal close veto");
        Check(SendMessageW(h,DetachMessage(),WPARAM(controller),0)==Acknowledged &&
              !GetMenu(h) && GetParent(content)==h && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
              "modal handback");
        DestroyWindow(h);
    }
    DestroyWindow(parent);
    printf("modal body checks=%d failures=%d\n",checks,failures);
    return failures?1:0;
}
}
#include "PanelOptions.inc"
int helpCommands{};
INT_PTR CALLBACK HelpProc(HWND, UINT msg, WPARAM w, LPARAM) {
    if (msg!=WM_SYSCOMMAND || (w&0xfff0)!=SC_CONTEXTHELP) return FALSE;
    printf("help command=%u\n",unsigned(w));
    ++helpCommands;
    return TRUE;
}
bool HelpRow(HWND h,bool rtl,bool full=false) {
    const auto menu=GetMenu(h);
    const int end=full ? 4 : 2;
    const int red=rtl ? end : 0, help=rtl ? 0 : end, title=rtl ? 1 : end-1;
    if (full) {
        for (int i=1; i<=2; ++i) {
            const int index=rtl ? end-i : i;
            if (GetMenuItemID(menu,index)!=UINT(0xefa0+i) ||
                !(GetMenuState(menu,index,MF_BYPOSITION)&MFS_DISABLED)) return false;
        }
        if (GetMenuState(menu,help,MF_BYPOSITION)&MFS_DISABLED) return false;
    }
    RECT lamp{}, text{}, action{};
    wchar_t label[8]{};
    if (GetMenuItemCount(menu)!=end+1 || GetMenuItemID(menu,red)!=0xefa0 || GetMenuItemID(menu,title)!=0xefa3 ||
        GetMenuItemID(menu,help)!=0xefa4 || GetMenuStringW(menu,help,label,8,MF_BYPOSITION)!=1 ||
        label[0]!=L'?' || !GetMenuItemRect(h,menu,red,&lamp) || !GetMenuItemRect(h,menu,title,&text) ||
        !GetMenuItemRect(h,menu,help,&action)) return false;
    printf("help mirror=%d close=%ld/%ld text=%ld/%ld help=%ld/%ld\n",rtl,lamp.left,lamp.top,
           text.left,text.top,action.left,action.top);
    return lamp.right<=text.left && text.right<=action.left && lamp.top==text.top && text.top==action.top &&
           SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(action.left+2,action.top+2))==HTMENU &&
           (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
}
namespace context_help {
constexpr DWORD topic=4317;
int requests{}, clicks{}, closeRequests{};
HWND target{};
LRESULT CALLBACK TestPoint(int code,WPARAM w,LPARAM l) {
    if (code==HC_ACTION) {
        auto msg=reinterpret_cast<MSG*>(l);
        if (msg->message==WM_LBUTTONDOWN || msg->message==WM_LBUTTONUP) {
            RECT rect{};
            GetWindowRect(target,&rect);
            msg->pt={(rect.left+rect.right)/2,(rect.top+rect.bottom)/2};
            printf("input capture=%d target=%d point=%ld,%ld\n",!!GetCapture(),WindowFromPoint(msg->pt)==target,msg->pt.x,msg->pt.y);
        }
    }
    return CallNextHookEx(nullptr,code,w,l);
}
INT_PTR CALLBACK Dialog(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_SYSCOMMAND && (w&0xfff0)==SC_CONTEXTHELP) {
        // Let USER32 enter its normal help loop. Supply only the target
        // click and a fallback Escape on the isolated desktop.
        PostMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(8,8));
        PostMessageW(h,WM_LBUTTONUP,0,MAKELPARAM(8,8));
        PostMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
        return FALSE;
    }
    if (msg==WM_CLOSE) { ++closeRequests; return TRUE; }
    if (msg==WM_HELP) {
        auto info=reinterpret_cast<const HELPINFO*>(l);
        printf("help type=%d id=%d topic=%llu\n",info->iContextType,info->iCtrlId,
               static_cast<unsigned long long>(info->dwContextId));
        if (info->iContextType==HELPINFO_WINDOW && info->hItemHandle==GetDlgItem(h,101) &&
            info->iCtrlId==101 && info->dwContextId==topic) {
            ++requests;
            SetDlgItemTextW(h,102,L"Preview the current page");
        }
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==101 && HIWORD(w)==BN_CLICKED) { ++clicks; return TRUE; }
    return FALSE;
}
void Verify(HWND h,int count) {
    Pump();
    wchar_t text[64]{};
    GetDlgItemTextW(h,102,text,64);
    printf("stage=%d requests=%d actions=%d capture=%d\n",count,requests,clicks,!!GetCapture());
    Check(requests==count && !wcscmp(text,L"Preview the current page") && !clicks && !GetCapture(),
          "context help resolves the original topic without invoking the target");
    SetDlgItemTextW(h,102,L"");
}
int Run(AdapterAttachV1 attach, HWND owner) {
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME;
    data.dialog.dwExtendedStyle=WS_EX_CONTEXTHELP;
    data.dialog.cx=220;
    data.dialog.cy=90;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&data.dialog,owner,Dialog,0);
    if (!h) return 2;
    auto button=CreateWindowW(L"BUTTON",L"Preview",WS_CHILD|WS_VISIBLE,0,0,160,40,h,HMENU(101),nullptr,nullptr);
    auto label=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,45,250,36,h,HMENU(102),nullptr,nullptr);
    target=button;
    auto hook=SetWindowsHookExW(WH_GETMESSAGE,TestPoint,nullptr,GetCurrentThreadId());
    Check(hook && button && label && SetWindowContextHelpId(button,topic),"local help target");
    ShowWindow(h,SW_SHOWNORMAL);
    SetActiveWindow(h);
    SendMessageW(h,WM_SYSCOMMAND,SC_CONTEXTHELP,0);
    Verify(h,1);
    SetPropW(h,RequestProperty,owner);
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    Check(!attach(&ctx) && HelpRow(h,false,true),"attach help dialog");
    KeyboardLamp(h,4);
    Verify(h,2);
    for (bool queued : {false,true}) {
        const auto select=[&] {
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h)));
        };
        const auto finish=[&] {
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
        };
        SendMessageW(h,WM_ENTERMENULOOP,0,0);
        select();
        if (queued) finish();
        HELPINFO info{sizeof(info),HELPINFO_WINDOW,101,button,topic};
        SendMessageW(button,WM_HELP,0,LPARAM(&info));
        if (!queued) { select(); finish(); }
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        printf("queued=%d old-close=%d\n",queued,closeRequests);
        Check(!closeRequests,"control help cancels pending close");
        Verify(h,queued ? 4 : 3);
        closeRequests=0;
    }
    KeyboardLamp(h,0);
    Check(closeRequests==1,"fresh red still reaches dialog");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h),"restore help dialog");
    SendMessageW(h,WM_SYSCOMMAND,SC_CONTEXTHELP,0);
    Verify(h,5);
    SendMessageW(button,BM_CLICK,0,0);
    Check(clicks==1 && requests==5,"normal command after help");
    UnhookWindowsHookEx(hook);
    DestroyWindow(h);
    printf("context help checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
}
void DialogPaint(AdapterAttachV1 attach, HWND owner) {
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME;
    data.dialog.cx=220;
    data.dialog.cy=90;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&data.dialog,owner,
        HelpProc,0);
    if (!h) { Check(false,"create system dialog"); return; }
    auto button=CreateWindowW(L"BUTTON",L"OK",WS_CHILD|WS_VISIBLE,0,0,60,24,h,HMENU(IDOK),nullptr,nullptr);
    SetPropW(h,RequestProperty,owner);
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    Check(button && !attach(&ctx),"attach system dialog");
    ShowWindow(h,SW_SHOWNORMAL);
    Check(PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"visible dialog close");
    MENUITEMINFOW cleared{sizeof(cleared),MIIM_DATA};
    Check(SetMenuItemInfoW(GetMenu(h),0,TRUE,&cleared) && DrawMenuBar(h) &&
          PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"owner cleared item data");
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
          (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && IsWindowEnabled(button),"restore dialog");
    const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_CONTEXTHELP);
    Check(!attach(&ctx) && HelpRow(h,false,true) && PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"help and visible close");
    KeyboardLamp(h,4);
    Check(helpCommands==1 && IsWindowEnabled(button),"keyboard help reaches dialog");
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa4,MF_MOUSESELECT),LPARAM(GetMenu(h)));
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_CONTEXTHELP);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa4,MF_MOUSESELECT),LPARAM(GetMenu(h)));
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
    SendMessageW(h,WM_COMMAND,0xefa4,0);
    Check(helpCommands==1 && HelpRow(h,false,true),"old help selection cannot survive style round trip");
    SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_CONTEXTHELP|WS_EX_LAYOUTRTL);
    Check(HelpRow(h,true,true),"mirrored context help");
    SelectLamp(h,0xefa4);
    Check(helpCommands==2,"mirrored help");
    SetWindowLongW(h,GWL_EXSTYLE,ex);
    Check(GetMenuItemCount(GetMenu(h))==4 && PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"drop context help only");
    SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_CONTEXTHELP);
    Check(HelpRow(h,false,true),"return help");
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
          (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_CONTEXTHELP) && IsWindowEnabled(button),"restore help caption");
    DestroyWindow(h);
}
int actionCount{}, menuCount{}, closeCount{}, positionCount{};
HMENU positionMenu{}, originalBar{};
UINT positionIndex{};
bool prepareBar{}, replaceOnExit{}, redrawOnExit{};
INT_PTR CALLBACK ModelessProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE) { ++closeCount; return TRUE; }
    if (msg == WM_INITMENU && HMENU(w)==originalBar && prepareBar) {
        prepareBar=false;
        ModifyMenuW(originalBar,0,MF_BYPOSITION|MF_STRING,85,L"Updated");
        DrawMenuBar(h);
    }
    if (msg == WM_EXITMENULOOP && redrawOnExit) {
        redrawOnExit=false;
        DrawMenuBar(h);
    }
    if (msg == WM_EXITMENULOOP && replaceOnExit) {
        replaceOnExit=false;
        ModifyMenuW(originalBar,0,MF_BYPOSITION|MF_STRING,86,L"Replacement");
        DrawMenuBar(h);
    }
    if (msg == WM_MENUCOMMAND) {
        ++positionCount;
        positionMenu=HMENU(l);
        positionIndex=UINT(w);
        printf("position=%u command=%u source=%d\n",positionIndex,GetMenuItemID(positionMenu,positionIndex),
               positionMenu==originalBar);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (l && LOWORD(w) == 73 && HIWORD(w) == BN_CLICKED) ++actionCount;
    else if (!l && w == 17) ++menuCount;
    else return FALSE;
    return TRUE;
}
#ifdef STYLER_TEST_WTL
#include "IndirectDialog.inc"
#endif
// Compare the page's actual screen rectangle and DWM bounds. The
// navigation host may be invisible or positioned on a different monitor.
struct PageBounds {
    RECT frame{}, body{};
    bool valid{};
    explicit PageBounds(HWND h) {
        valid=GetClientRect(h,&body) && !IsRectEmpty(&body) &&
              SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))) &&
              !IsRectEmpty(&frame);
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&body),2);
    }
    bool retained(HWND h) const {
        PageBounds next(h);
        printf("page frame=%ld,%ld,%ld,%ld -> %ld,%ld,%ld,%ld body=%ld,%ld,%ld,%ld -> %ld,%ld,%ld,%ld\n",
               frame.left,frame.top,frame.right,frame.bottom,next.frame.left,next.frame.top,next.frame.right,next.frame.bottom,
               body.left,body.top,body.right,body.bottom,next.body.left,next.body.top,next.body.right,next.body.bottom);
        return valid && next.valid && EqualRect(&frame,&next.frame) && EqualRect(&body,&next.body);
    }
};
static bool PageLights(HWND h) {
    const auto bar=GetMenu(h);
    if (!bar || GetMenuItemCount(bar)!=4 ||
        !PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)})) return false;
    const bool rtl=(GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)!=0;
    for (int i=0;i<3;++i) {
        if (GetMenuItemID(bar,rtl ? 3-i : i)!=UINT(0xefa0+i) ||
            !!(GetMenuState(bar,0xefa0+i,MF_BYCOMMAND)&MFS_DISABLED)!=(i!=0)) return false;
    }
    SelectLamp(h,0xefa1);
    SelectLamp(h,0xefa2);
    return !IsIconic(h) && !IsZoomed(h) && GetMenu(h)==bar;
}
int MfcOwnedPageFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    wc.style=CS_HREDRAW|CS_VREDRAW;
    for (auto cls : {L"Afx:FixtureBackground", L"Afx:FixturePage"}) {
        wc.lpszClassName=cls;
        if (!RegisterClassW(&wc)) return 97;
    }
    auto shell=CreateWindowW(L"Afx:FixtureBackground",L"Background",WS_POPUP|WS_VISIBLE,
        0,0,480,360,nullptr,nullptr,wc.hInstance,nullptr);
    auto root=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT|WS_EX_STATICEDGE,
        wc.lpszClassName,L"Page",WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPSIBLINGS,
        CW_USEDEFAULT,CW_USEDEFAULT,460,300,shell,nullptr,wc.hInstance,nullptr);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    auto add=[&](PCWSTR cls,DWORD style,UINT id) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,100,30,
                             root,reinterpret_cast<HMENU>(UINT_PTR(id)),wc.hInstance,nullptr);
    };
    auto back=add(L"Button",BS_OWNERDRAW|WS_DISABLED,1);
    auto next=add(L"Button",BS_OWNERDRAW,2);
    Check(shell && root && back && next && probe(&ctx)==ERROR_NOT_SUPPORTED,"actions alone do not identify a page");
    auto body=add(L"Edit",ES_READONLY|ES_MULTILINE|WS_VSCROLL,3);
    auto extra=add(L"Button",BS_PUSHBUTTON,4);
    Check(body && extra && probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"unknown action layout untouched");
    DestroyWindow(extra);
    const PageBounds original(root);
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root),"attach owned CWnd before show");
    if (!GetPropW(root,InlineProperty)) { DestroyWindow(shell); return 1; }
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    const auto bar=GetMenu(root);
    Check(original.retained(root),"owned CWnd frame and body");
    Check(PageLights(root) && !GetMenu(shell) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"only page receives lamps");
    const auto before=commands;
    const auto veto=closes;
    SendMessageW(root,WM_ENTERMENULOOP,0,0);
    SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
    SendMessageW(root,WM_EXITMENULOOP,0,0);
    SendMessageW(next,BM_CLICK,0,0);
    DestroyWindow(body);
    body=add(L"Static",0,5);
    SendMessageW(root,WM_COMMAND,0xefa0,0);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(commands==before+1 && closes==veto && IsWindowVisible(body) && GetMenu(root)==bar &&
          !IsWindowEnabled(back) && IsWindowEnabled(next),"navigation cancels old red and preserves actions");
    KeyboardLamp(root,0);
    Check(closes==veto+1 && GetMenu(root)==bar && IsWindowVisible(root),"close veto keeps page");
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    RECT red{},title{};
    Check(GetMenuItemRect(root,bar,3,&red) && GetMenuItemRect(root,bar,0,&title) &&
          red.left<title.left && PageLights(root),"mirrored page lamps on left");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetParent(body)==root &&
          GetWindow(root,GW_OWNER)==shell,"restore current page without disturbing owner");
    DestroyWindow(root);
    DestroyWindow(shell);
    printf("MFC owned page checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

int DirectUIWizardFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool scrolling=false, bool treeForm=false, bool minimize=false, bool sizing=false, bool standalone=false) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    for (auto name : {L"NativeHWNDHost",L"DirectUIHWND",L"CtrlNotifySink"}) {
        wc.lpszClassName=name;
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return 97;
    }
    auto root=CreateWindowExW(WS_EX_WINDOWEDGE,L"NativeHWNDHost",L"Wizard",
        ((treeForm || sizing) ? WS_OVERLAPPEDWINDOW : (minimize ? WS_MINIMIZEBOX : WS_POPUP)|WS_CAPTION|WS_SYSMENU)|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,500,320,standalone ? nullptr : owner,nullptr,wc.hInstance,nullptr);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    auto add=[&](PCWSTR cls, HWND parent) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE,0,0,120,40,parent,nullptr,wc.hInstance,nullptr);
    };
    auto body=add(L"DirectUIHWND",root);
    auto next=add(L"Button",add(L"CtrlNotifySink",body));
    auto cancel=add(L"Button",add(L"CtrlNotifySink",body));
    Check(body && next && cancel && probe(&ctx)==ERROR_NOT_SUPPORTED,"no page, no wizard");
    auto slot=add(L"CtrlNotifySink",body);
    if (treeForm) {
        auto tree=CreateWindowW(WC_TREEVIEWW,L"",WS_VISIBLE|WS_CHILD|TVS_HASBUTTONS,
                                0,0,180,120,slot,nullptr,wc.hInstance,nullptr);
        auto extra=add(L"Button",slot);
        Check(tree && extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"shared tree sink rejected");
        DestroyWindow(extra);
        TVINSERTSTRUCTW node{};
        node.item.mask=TVIF_TEXT;
        node.item.pszText=const_cast<LPWSTR>(L"Selection");
        auto selected=TreeView_InsertItem(tree,&node);
        Check(selected && TreeView_SelectItem(tree,selected) && !probe(&ctx) && !attach(&ctx),
              "tree form before show");
        if (!GetPropW(root,InlineProperty)) { DestroyWindow(root); return 1; }
        RemovePropW(root,PendingShowProperty);
        ShowWindow(root,SW_SHOWNORMAL);
        UpdateWindow(root);
        auto menu=GetMenu(root);
        Check(GetMenuItemCount(menu)==4 && PaintedLamps(root,{redDot,yellowDot,greenDot}) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"tree form left lamps");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        Check(GetMenu(root)==menu && TreeView_GetSelection(tree)==selected && IsWindowEnabled(next) &&
              IsWindowEnabled(cancel),"theme keeps selection and actions");
        const int veto=closes;
        KeyboardLamp(root,0);
        Check(closes==veto+1 && GetMenu(root)==menu,"tree form close veto");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && TreeView_GetSelection(tree)==selected,
              "restore tree form");
        DestroyWindow(root);
        return failures ? 1 : 0;
    }
    struct { DLGTEMPLATE dialog; WORD menu,cls,title; } data{};
    data.dialog.style=WS_VISIBLE|WS_CHILD|DS_CONTROL;
    data.dialog.cx=128;
    data.dialog.cy=72;
    auto page=[&] { return CreateDialogIndirectParamW(wc.hInstance,&data.dialog,slot,ModelessProc,0); };
    if (scrolling) {
        data.dialog.style=WS_VISIBLE|WS_CHILD|WS_VSCROLL;
        auto invalid=page();
        Check(invalid && probe(&ctx)==ERROR_NOT_SUPPORTED,"scroll bar alone is not a wizard page");
        DestroyWindow(invalid);
        data.dialog.dwExtendedStyle=WS_EX_CONTROLPARENT;
    }
    auto first=page();
    if (sizing) {
        Check(first && probe(&ctx)==ERROR_NOT_SUPPORTED,"resizable wizard requires navigation group");
        auto back=add(L"Button",add(L"CtrlNotifySink",body));
        ShowWindow(back,SW_HIDE);
        auto mixed=add(L"CtrlNotifySink",body);
        auto tree=CreateWindowW(WC_TREEVIEWW,L"",WS_VISIBLE|WS_CHILD|TVS_HASBUTTONS,
                                0,0,180,120,mixed,nullptr,wc.hInstance,nullptr);
        Check(tree && probe(&ctx)==ERROR_NOT_SUPPORTED,"mixed tree and page excluded");
        DestroyWindow(mixed);
    }
    auto extra=add(L"Static",root);
    Check(first && extra && probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"mixed host excluded");
    DestroyWindow(extra);
    extra=add(L"Button",slot);
    Check(extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"shared notification sink excluded");
    DestroyWindow(extra);
    TITLEBARINFOEX native{sizeof(native)};
    if (minimize) SendMessageW(root,WM_GETTITLEBARINFOEX,0,LPARAM(&native));
    const bool disabledZoom=minimize && (native.rgstate[3]&STATE_SYSTEM_UNAVAILABLE) &&
                            !(native.rgstate[3]&STATE_SYSTEM_INVISIBLE) && !IsRectEmpty(&native.rgrect[3]);
    RECT initial{};
    GetClientRect(root,&initial);
    const PageBounds original(root);
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root),"attach wizard before show");
    if (!GetPropW(root,InlineProperty)) { DestroyWindow(root); return 1; }
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    const auto menu=GetMenu(root);
    if (minimize) printf("native zoom state=%lu width=%ld menu items=%d\n",native.rgstate[3],
                         native.rgrect[3].right-native.rgrect[3].left,GetMenuItemCount(menu));
    if (disabledZoom) {
        Check(GetMenuItemCount(menu)==4 && PaintedLamps(root,{redDot,yellowDot,RGB(150,150,150)}) &&
              (GetMenuState(menu,0xefa2,MF_BYCOMMAND)&MFS_DISABLED) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"preserve disabled wizard zoom");
    } else if (!minimize && !sizing) {
        Check(original.retained(root),"wizard frame and body");
        RECT current{};
        GetClientRect(root,&current);
        Check(EqualRect(&initial,&current) && PageLights(root),"wizard body and disabled pair");
    } else Check(GetMenuItemCount(menu)==(sizing ? 4 : 3) &&
          (sizing ? PaintedLamps(root,{redDot,yellowDot,greenDot}) : PaintedLamps(root,{redDot,yellowDot})) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"wizard lights, original retired");
    const int before=commands, veto=closes;
    auto press=[&] {
        SendMessageW(root,WM_ENTERMENULOOP,0,0);
        SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu));
    };
    press();
    ShowWindow(slot,SW_HIDE);
    ShowWindow(slot,SW_SHOWNA);
    SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu));
    SendMessageW(root,WM_EXITMENULOOP,0,0);
    SendMessageW(root,WM_COMMAND,0xefa0,0);
    Check(closes==veto && IsWindowVisible(first),"page sink hide and return cancels the old red");
    SendMessageW(next,BM_CLICK,0,0);
    press();
    SendMessageW(root,WM_EXITMENULOOP,0,0);
    DestroyWindow(first);
    auto second=page();
    SendMessageW(root,WM_COMMAND,0xefa0,0);
    Check(closes==veto && IsWindowVisible(second),"queued close does not follow a replacement page");
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(second && commands==before+1 && GetMenu(root)==menu && !GetMenu(second) &&
          GetParent(second)==slot && IsWindowEnabled(cancel),"navigation, page replacement and theme");
    KeyboardLamp(root,0);
    Check(closes==veto+1 && GetMenu(root)==menu && IsWindowVisible(second),"wizard close veto");
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    RECT red{},caption{};
    Check(GetMenuItemRect(root,menu,GetMenuItemCount(menu)-1,&red) && GetMenuItemRect(root,menu,0,&caption) &&
          red.left<caption.left && GetMenuItemID(menu,GetMenuItemCount(menu)-1)==0xefa0 &&
          (sizing || minimize || PageLights(root)),"mirror keeps red on left");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetParent(body)==root &&
          IsWindowVisible(second) && IsWindowEnabled(next),"restore frame without touching current page");
    DestroyWindow(root);
    if (!standalone && !scrolling && !sizing && !minimize && !failures)
        return DirectUIWizardFrame(probe,attach,owner,false,false,false,false,true);
    printf("DirectUI wizard checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

int SliderPanel(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls)) return 98;
    auto instance=GetModuleHandleW(nullptr);
    struct { DLGTEMPLATE dialog; WORD menu,cls,title,points; WCHAR face[16]; } data{};
    data.dialog.style=WS_CAPTION|WS_SYSMENU|WS_POPUP|WS_THICKFRAME|WS_CLIPCHILDREN|WS_CLIPSIBLINGS|DS_3DLOOK|DS_SETFONT;
    data.dialog.dwExtendedStyle=WS_EX_CONTROLPARENT;
    data.points=9;
    wcscpy_s(data.face,L"Segoe UI");
    data.dialog.cx=300;
    data.dialog.cy=190;
    auto root=CreateDialogIndirectParamW(instance,&data.dialog,nullptr,ModelessProc,0);
    if (!root) return 99;
    auto add=[&](PCWSTR cls, HWND parent, int id, DWORD ex=0) {
        return CreateWindowExW(ex,cls,L"",WS_CHILD|WS_VISIBLE,0,0,120,40,parent,HMENU(INT_PTR(id)),instance,nullptr);
    };
    auto master=add(TRACKBAR_CLASSW,root,71);
    auto bar=add(TOOLBARCLASSNAMEW,root,72);
    auto other=add(TOOLBARCLASSNAMEW,root,74);
    auto label=add(L"STATIC",root,75);
    WNDCLASSW view{};
    view.hInstance=instance;
    view.lpfnWndProc=DefWindowProcW;
    view.lpszClassName=L"SampleScrollView";
    if (!RegisterClassW(&view)) return 99;
    auto decoration=add(view.lpszClassName,root,79,WS_EX_CONTROLPARENT);
    auto pages=add(view.lpszClassName,root,76,WS_EX_CONTROLPARENT);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(master && bar && other && label && pages && decoration && probe(&ctx)==ERROR_NOT_SUPPORTED,"reject incomplete panel");
    auto strip=add(view.lpszClassName,pages,77,WS_EX_CONTROLPARENT);
    auto extra=add(TRACKBAR_CLASSW,root,78);
    Check(extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"reject ambiguous master sliders");
    DestroyWindow(extra);
    SendMessageW(master,TBM_SETPOS,TRUE,37);
    TBBUTTON button{};
    button.idCommand=73;
    button.fsState=TBSTATE_ENABLED;
    button.fsStyle=BTNS_CHECK;
    button.iBitmap=I_IMAGENONE;
    SendMessageW(bar,TB_BUTTONSTRUCTSIZE,sizeof(button),0);
    Check(SendMessageW(bar,TB_ADDBUTTONS,1,LPARAM(&button))!=0,"original toolbar");
    const auto status=probe(&ctx);
    printf("panel style=%lx ex=%lx probe=%lu\n",GetWindowLongW(root,GWL_STYLE),GetWindowLongW(root,GWL_EXSTYLE),status);
    Check(strip && !status && !attach(&ctx) && !IsWindowVisible(root),"hidden attach");
    if (!GetPropW(root,InlineProperty)) { DestroyWindow(root); return 1; }
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    auto menu=GetMenu(root);
    Check(GetMenuItemCount(menu)==4 && PaintedLamps(root,{redDot,RGB(150,150,150),RGB(150,150,150)}) &&
          (GetWindowLongW(root,GWL_STYLE)&(WS_CAPTION|WS_THICKFRAME))==(WS_BORDER|WS_THICKFRAME),"single close with sizing border");
    data.dialog.style=WS_CHILD|WS_VISIBLE|DS_CONTROL;
    for (int i=0;i<2;++i) {
        auto page=CreateDialogIndirectParamW(instance,&data.dialog,strip,ModelessProc,0);
        Check(page && add(TRACKBAR_CLASSW,page,80) && !GetMenu(page),"embedded page keeps its own controls");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        DestroyWindow(page);
    }
    const auto before=actionCount, veto=closeCount;
    SendMessageW(bar,TB_CHECKBUTTON,73,TRUE);
    SendMessageW(root,WM_COMMAND,73,LPARAM(bar));
    KeyboardLamp(root,0);
    Check(actionCount==before+1 && closeCount==veto+1 && GetMenu(root)==menu,"toolbar command and close veto");
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    RECT red{},text{};
    Check(GetMenuItemRect(root,menu,1,&red) && GetMenuItemRect(root,menu,0,&text) && red.left<text.left,"mirror left");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && SendMessageW(master,TBM_GETPOS,0,0)==37 &&
          SendMessageW(bar,TB_ISBUTTONCHECKED,73,0) && IsWindowEnabled(other),"restore original caption, slider and toolbars");
    DestroyWindow(root);
    UnregisterClassW(view.lpszClassName,instance);
    printf("slider panel checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int StandaloneDialogForms(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_LISTVIEW_CLASSES|ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls)) return 98;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW view{};
    view.hInstance=instance;
    view.lpfnWndProc=DefWindowProcW;
    view.lpszClassName=L"SamplePaletteView";
    auto rich=LoadLibraryExW(L"msftedit.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rich || !RegisterClassW(&view)) return 99;
    enum class Body { List, Edit, Palette, Choice };
    for (auto body : {Body::List,Body::Edit,Body::Palette,Body::Choice}) {
        const bool list=body==Body::List, palette=body==Body::Palette, minimize=list||palette;
        const bool choice=body==Body::Choice;
        struct { DLGTEMPLATE dialog; WORD menu, cls, title, points; WCHAR face[16]; } data{};
        data.dialog.style=WS_CAPTION|WS_SYSMENU|DS_3DLOOK|WS_CLIPSIBLINGS|
                          (palette ? WS_POPUP|WS_MINIMIZEBOX : list ? WS_MINIMIZEBOX : DS_MODALFRAME);
        if (choice) {
            data.dialog.style=WS_CAPTION|WS_SYSMENU|WS_POPUP|DS_3DLOOK|DS_SETFONT;
            data.points=9;
            wcscpy_s(data.face,L"Segoe UI");
        } else data.dialog.dwExtendedStyle=WS_EX_CONTROLPARENT;
        data.dialog.cx=280;
        data.dialog.cy=142;
        auto root=CreateDialogIndirectParamW(instance,&data.dialog,nullptr,ModelessProc,0);
        if (!root) return 99;
        AdapterContextV1 ctx{};
        ctx.adapterId=301;
        ctx.window=root;
        ctx.owner=owner;
        SetPropW(root,RequestProperty,owner);
        SetPropW(root,PendingShowProperty,owner);
        auto add=[&](PCWSTR cls, DWORD flags, int id, int y) {
            return CreateWindowW(cls,L"Sample",WS_CHILD|WS_VISIBLE|flags,
                                 0,y,210,32,root,HMENU(INT_PTR(id)),instance,nullptr);
        };
        auto action=add(L"BUTTON",BS_DEFPUSHBUTTON,73,60);
        auto cancel=add(L"BUTTON",BS_PUSHBUTTON,IDCANCEL,100);
        Check(action && cancel && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude bare command prompt");
        auto content=add(choice ? L"LISTBOX" : palette ? L"RICHEDIT50W" : list ? WC_LISTVIEWW : L"EDIT",
                         choice ? WS_TABSTOP|WS_BORDER|WS_VSCROLL|LBS_NOTIFY : list ? LVS_REPORT : ES_AUTOHSCROLL,72,0);
        if (choice) {
            Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"choice needs an accept button");
            Check(add(L"BUTTON",BS_PUSHBUTTON,IDOK,180) && add(L"STATIC",SS_LEFT,79,220),"choice commands");
            SendMessageW(content,LB_ADDSTRING,0,LPARAM(L"Selected"));
            SendMessageW(content,LB_SETCURSEL,0,0);
        }
        HWND grid{}, selector{};
        if (palette) {
            Check(content && !probe(&ctx),"ordinary fixed RichEdit form");
            grid=add(view.lpszClassName,WS_TABSTOP,80,145);
            selector=add(L"ComboBox",CBS_DROPDOWNLIST,81,184);
            auto scroll=add(L"ScrollBar",SBS_VERT,82,217);
            Check(grid && selector && scroll && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude unknown view without status");
            auto status=add(STATUSCLASSNAMEW,0,83,250);
            auto other=add(view.lpszClassName,WS_TABSTOP,84,282);
            Check(status && other && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude ambiguous custom views");
            DestroyWindow(other);
            SendMessageW(selector,CB_ADDSTRING,0,LPARAM(L"Choice"));
            SendMessageW(selector,CB_SETCURSEL,0,0);
            EnableWindow(cancel,FALSE);
        }
        auto custom=add(L"BUTTON",BS_OWNERDRAW,78,140);
        Check(content && custom && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude unknown owner-drawn command");
        DestroyWindow(custom);
        if (choice) {
            printf("choice style=%lx ex=%lx probe=%lu\n",GetWindowLongW(root,GWL_STYLE),GetWindowLongW(root,GWL_EXSTYLE),probe(&ctx));
        }
        if (!list && !choice) SendMessageW(content,EM_SETSEL,1,4);
        const PageBounds original(root);
        Check(bool(GetWindowLongW(root,GWL_STYLE)&WS_POPUP)==(palette||choice) && !GetWindow(root,GW_OWNER) &&
              !probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root),"attach before standalone show");
        if (!GetPropW(root,InlineProperty)) { DestroyWindow(root); continue; }
        RemovePropW(root,PendingShowProperty);
        ShowWindow(root,SW_SHOWNORMAL);
        UpdateWindow(root);
        Check(original.retained(root),"standalone body and DWM frame unchanged");
        RECT outer{};
        GetWindowRect(root,&outer);
        for (LONG x : {outer.left+1,outer.right-2}) {
            auto hit=SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(x,(outer.top+outer.bottom)/2));
            Check(hit<HTLEFT || hit>HTBOTTOMRIGHT,"fixed dialog retains non-sizing sides");
        }
        Check(SendMessageW(root,WM_SYSCOMMAND,SC_SIZE|WMSZ_LEFT,0)==0 &&
              original.retained(root),"fixed frame rejects sizing command");
        // Wide dialogs reserve missing commands without authorizing them.
        const int slots=4;
        Check(!(GetWindowLongW(root,GWL_STYLE)&WS_DLGFRAME) && GetMenuItemCount(GetMenu(root))==slots &&
              (minimize ? PaintedLamps(root,{redDot,yellowDot,RGB(150,150,150)}) &&
                      (GetMenuState(GetMenu(root),0xefa2,MF_BYCOMMAND)&MFS_DISABLED)
                    : PaintedLamps(root,{redDot,RGB(150,150,150),RGB(150,150,150)}) &&
                        (GetMenuState(GetMenu(root),0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
                        (GetMenuState(GetMenu(root),0xefa2,MF_BYCOMMAND)&MFS_DISABLED)),
              "stock dialog lamp count, colors and disabled commands");
        if (!minimize) {
            SelectLamp(root,0xefa1);
            SelectLamp(root,0xefa2);
            Pump();
            Check(!IsIconic(root) && !IsZoomed(root) && IsWindowEnabled(root),"fixed edit gray commands inert");
        }
        const auto before=actionCount, veto=closeCount;
        SetActiveWindow(root);
        SendMessageW(action,BM_CLICK,0,0);
        Check(actionCount==before+1 && closeCount==veto,"independent body command");
        KeyboardLamp(root,0);
        printf("list=%d actions=%d veto=%d alive=%d\n",list,actionCount-before,closeCount-veto,IsWindow(root));
        Check(actionCount==before+1 && closeCount==veto+1 && IsWindow(root),"original close veto");
        if (minimize) {
            KeyboardLamp(root,1);
            Check(IsIconic(root),"minimize through original system command");
            ShowWindow(root,SW_RESTORE);
        }
        Check(original.retained(root),"geometry after close veto or restore");
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        RECT red{},label{};
        Check(GetMenuItemRect(root,GetMenu(root),slots-1,&red) && GetMenuItemRect(root,GetMenu(root),0,&label) &&
              red.left<label.left && GetMenuItemCount(GetMenu(root))==slots &&
              GetDlgItem(root,72)==content && GetDlgItem(root,IDCANCEL)==cancel &&
              (choice ? SendMessageW(content,LB_GETCURSEL,0,0)==0 : list || SendMessageW(content,EM_GETSEL,0,0)==MAKELRESULT(1,4)),"mirror preserves client and left edge");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
              (GetWindowLongW(root,GWL_STYLE)&(WS_CAPTION|WS_POPUP|WS_MINIMIZEBOX))==
              DWORD(WS_CAPTION|(minimize ? WS_MINIMIZEBOX : 0)|(palette||choice ? WS_POPUP : 0)) &&
              !(GetWindowLongW(root,GWL_STYLE)&WS_THICKFRAME) && IsWindowEnabled(action),
              "restore standalone frame");
        if (palette) Check(GetDlgItem(root,80)==grid && GetDlgItem(root,81)==selector &&
              SendMessageW(selector,CB_GETCURSEL,0,0)==0 && !IsWindowEnabled(cancel) &&
              SendMessageW(content,EM_GETSEL,0,0)==MAKELRESULT(1,4),"preserve grid, choice, disabled command and selection");
        DestroyWindow(root);
    }
    UnregisterClassW(view.lpszClassName,instance);
    FreeLibrary(rich);
    printf("Standalone dialog checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int TopicFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    wc.lpszClassName=L"HH Parent";
    if (!RegisterClassW(&wc)) return 1;
    auto root=CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"Topic",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,80,80,640,440,nullptr,nullptr,wc.hInstance,nullptr);
    wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"HH Child";
    if (!root || !RegisterClassW(&wc)) return 2;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_BAR_CLASSES};
    InitCommonControlsEx(&cc);
    auto tools=CreateWindowW(TOOLBARCLASSNAMEW,L"",WS_CHILD|WS_VISIBLE|CCS_NORESIZE|CCS_NOPARENTALIGN,
                             0,0,500,38,root,nullptr,wc.hInstance,nullptr);
    auto pane=[&](int left,int width) {
        return CreateWindowW(wc.lpszClassName,L"",WS_CHILD|WS_VISIBLE,left,38,width,270,root,nullptr,wc.hInstance,nullptr);
    };
    auto tree=pane(0,180),topic=pane(185,310);
    if (!tools || !tree || !topic) return 3;
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    auto body=[&] {
        RECT r{};
        GetClientRect(root,&r);
        MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    const auto before=body();
    RECT a{},b{},c{};
    GetWindowRect(tools,&a);
    GetWindowRect(tree,&b);
    GetWindowRect(topic,&c);
    auto stable=[&] {
        auto after=body();
        RECT actual{};
        return EqualRect(&before,&after) && GetWindowRect(tools,&actual) && EqualRect(&a,&actual) &&
               GetWindowRect(tree,&actual) && EqualRect(&b,&actual) &&
               GetWindowRect(topic,&actual) && EqualRect(&c,&actual);
    };
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    if (probe(&ctx) || attach(&ctx)) { DestroyWindow(root); return 4; }
    Check(stable(),"topic toolbar and split panes keep the original client origin");
    Check(GetMenuItemCount(GetMenu(root))==4 && PaintedLamps(root,{redDot,yellowDot,greenDot}),"topic original row");
    ShowWindow(tree,SW_HIDE);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    ShowWindow(tree,SW_SHOWNA);
    Check(stable() && IsWindowVisible(tree) && IsWindowEnabled(topic),"topic navigation visibility and theme");
    const auto prior=closes;
    KeyboardLamp(root,0);
    Check(closes==prior+1 && stable(),"topic close veto and geometry");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && stable(),"topic frame handback");
    DestroyWindow(root);
    printf("topic frame checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

int PairedViewForm(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.lpfnWndProc=Proc;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"TwoViewFixture";
    if (!RegisterClassW(&wc)) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&cc);
    constexpr DWORD clip=WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
    constexpr DWORD frame=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|clip;
    auto root=CreateWindowExW(WS_EX_CONTROLPARENT|WS_EX_APPWINDOW,wc.lpszClassName,L"Workflow",
                              frame,CW_USEDEFAULT,CW_USEDEFAULT,640,390,nullptr,nullptr,wc.hInstance,nullptr);
    if (!root) return 2;
    auto page=[&](DWORD flags) {
        auto view=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"",WS_CHILD|clip|flags,
                                  0,0,500,270,root,nullptr,wc.hInstance,nullptr);
        CreateWindowW(L"Button",L"Action",WS_CHILD|WS_VISIBLE,0,0,70,22,view,nullptr,nullptr,nullptr);
        CreateWindowW(L"Edit",L"Content",WS_CHILD|WS_VISIBLE,0,32,100,22,view,nullptr,nullptr,nullptr);
        return view;
    };
    auto setup=page(WS_VISIBLE);
    auto output=page(0);
    auto tree=CreateWindowW(WC_TREEVIEWW,L"",WS_CHILD|WS_VISIBLE,0,64,160,100,setup,nullptr,nullptr,nullptr);
    auto choice=CreateWindowW(L"ComboBox",L"",WS_CHILD|WS_VISIBLE|CBS_DROPDOWNLIST,
                               0,170,120,24,setup,nullptr,nullptr,nullptr);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(tree && choice && probe(&ctx)==ERROR_NOT_SUPPORTED,"missing progress view");
    auto progress=CreateWindowW(PROGRESS_CLASSW,L"",WS_CHILD|WS_VISIBLE,0,64,120,24,output,nullptr,nullptr,nullptr);
    TITLEBARINFOEX original{sizeof(original)};
    SendMessageW(root,WM_GETTITLEBARINFOEX,0,LPARAM(&original));
    Check((original.rgstate[3]&STATE_SYSTEM_UNAVAILABLE) && !(original.rgstate[3]&STATE_SYSTEM_INVISIBLE) &&
          !IsRectEmpty(&original.rgrect[3]),"paired view has an unavailable system maximize button");
    if (!progress || probe(&ctx) || attach(&ctx)) { DestroyWindow(root); return 3; }
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    auto bar=GetMenu(root);
    Check(GetMenuItemCount(bar)==4 && GetMenuItemID(bar,2)==0xefa2 &&
          (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MF_GRAYED) &&
          !(GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MF_GRAYED) &&
          PaintedLamps(root,{redDot,yellowDot,RGB(150,150,150)}),"paired view retains disabled zoom beside minimize");
    SendMessageW(root,WM_COMMAND,0xefa2,0);
    Check(!IsZoomed(root) && !IsIconic(root) && IsWindowVisible(setup),"paired view rejects disabled zoom");
    for (auto from : {setup,output}) {
        const auto to=from==setup ? output : setup;
        const auto before=closes;
        SendMessageW(root,WM_ENTERMENULOOP,0,0);
        SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
        ShowWindow(from,SW_HIDE);
        ShowWindow(to,SW_SHOWNA);
        SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
        SendMessageW(root,WM_EXITMENULOOP,0,0);
        SendMessageW(root,WM_COMMAND,0xefa0,0);
        Check(closes==before && IsWindowVisible(to),"view switch discards stale close");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        KeyboardLamp(root,0);
        Check(closes==before+1 && GetMenu(root)==bar && IsWindowEnabled(to),"theme, fresh close and veto");
    }
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          IsWindowVisible(tree) && !IsWindowVisible(progress),"original frame and pages restored");
    DestroyWindow(root);
    printf("paired view checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

constexpr COLORREF panelFace=RGB(28,32,35);
INT_PTR CALLBACK SelectorProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_CTLCOLORDLG) {
        SetDCBrushColor(HDC(w),panelFace);
        return INT_PTR(GetStockObject(DC_BRUSH));
    }
    return ModelessProc(h,msg,w,l);
}
void OwnedTabs(AdapterAttachV1 attach, HWND owner) {
    struct { DLGTEMPLATE dlg; WORD menu, cls, title; } data{};
    data.dlg.style=WS_CAPTION|WS_SYSMENU|WS_POPUP|DS_MODALFRAME;
    data.dlg.dwExtendedStyle=WS_EX_CONTROLPARENT;
    data.dlg.cx=300; data.dlg.cy=200;
    auto instance=GetModuleHandleW(nullptr);
    auto h=CreateDialogIndirectParamW(instance,&data.dlg,owner,ModelessProc,0);
    if (!h) { Check(false,"owned property dialog"); return; }
    auto tab=CreateWindowW(WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,10,10,320,200,h,
                           HMENU(UINT_PTR(0x3020)),instance,nullptr);
    TCITEMW item{}; item.mask=TCIF_TEXT; item.pszText=const_cast<PWSTR>(L"Options");
    TabCtrl_InsertItem(tab,0,&item);
    item.pszText=const_cast<PWSTR>(L"Output");
    TabCtrl_InsertItem(tab,1,&item);
    data.dlg.style=WS_CHILD|WS_VISIBLE|DS_CONTROL;
    data.dlg.cx=116; data.dlg.cy=55;
    auto page=CreateDialogIndirectParamW(instance,&data.dlg,h,ModelessProc,0);
    for (int id : {IDOK,IDCANCEL})
        CreateWindowW(WC_BUTTONW,L"Action",WS_CHILD|WS_VISIBLE|WS_TABSTOP,id*90,225,80,28,h,
                      HMENU(UINT_PTR(id)),instance,nullptr);
    ShowWindow(h,SW_SHOWNORMAL);
    auto body=[&](){RECT r{};GetClientRect(h,&r);MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);return r;};
    const auto before=body();
    AdapterContextV1 ctx{};
    ctx.window=h;ctx.owner=owner;ctx.adapterId=301;
    SetPropW(h,RequestProperty,owner);
    const auto status=attach(&ctx);
    Check(page && tab && !status,"owned tabbed form attached");
    if (!status) {
        auto bar=GetMenu(h);
        auto current=body();
        Check(EqualRect(&before,&current) && GetMenuItemCount(bar)==4 &&
              PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}) &&
              (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
              (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MFS_DISABLED),"owned tabbed form geometry and disabled pair");
        TabCtrl_SetCurSel(tab,1);
        DestroyWindow(page);
        page=CreateDialogIndirectParamW(instance,&data.dlg,h,ModelessProc,0);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(page && IsWindowVisible(page) && GetMenu(h)==bar && TabCtrl_GetCurSel(tab)==1 &&
              GetWindow(h,GW_OWNER)==owner,"owned tabbed form preserves page replacement");
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
              TabCtrl_GetCurSel(tab)==1 && IsWindowEnabled(GetDlgItem(h,IDCANCEL)),"owned tabbed form restored");
    }
    DestroyWindow(h);
}
namespace wizard_rim {
int sizeCommands{};
INT_PTR CALLBACK FixedProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_SYSCOMMAND && (w&0xfff0)==SC_SIZE) { ++sizeCommands; return TRUE; }
    return ModelessProc(h,msg,w,l);
}
COLORREF Tone(int id, bool right, int row) {
    return RGB(32+id*70,40+(row%145),right?210:60);
}
INT_PTR CALLBACK PageProc(HWND page, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) SetWindowLongPtrW(page,DWLP_USER,l);
    if (msg!=WM_PAINT && msg!=WM_PRINTCLIENT) return FALSE;
    PAINTSTRUCT ps{};
    auto dc=msg==WM_PAINT?BeginPaint(page,&ps):HDC(w);
    RECT r{};
    GetClientRect(page,&r);
    auto saved=SaveDC(dc);
    for (int y=0;y<r.bottom;++y) {
        for (bool right:{false,true}) {
            RECT line{right?r.right/2:0,y,right?r.right:r.right/2,y+1};
            SetDCBrushColor(dc,Tone(int(GetWindowLongPtrW(page,DWLP_USER)),right,y));
            FillRect(dc,&line,HBRUSH(GetStockObject(DC_BRUSH)));
        }
    }
    RestoreDC(dc,saved);
    if (msg==WM_PAINT) EndPaint(page,&ps);
    return TRUE;
}
int Run(AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_TAB_CLASSES};
    InitCommonControlsEx(&cc);
    struct { DLGTEMPLATE dlg; WORD menu,cls,title; } t{};
    t.dlg.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME;
    t.dlg.dwExtendedStyle=WS_EX_CONTROLPARENT;
    t.dlg.cx=255; t.dlg.cy=160;
    auto instance=GetModuleHandleW(nullptr);
    auto root=CreateDialogIndirectParamW(instance,&t.dlg,nullptr,FixedProc,0);
    if (!root) return 1;
    auto tabs=CreateWindowW(WC_TABCONTROLW,L"",WS_CHILD,0,0,90,20,root,nullptr,instance,nullptr);
    RECT body{};
    GetClientRect(root,&body);
    const int height=body.bottom-65;
    auto next=CreateWindowW(WC_BUTTONW,L"Next",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
                            30,height+10,95,25,root,HMENU(12324),instance,nullptr);
    auto cancel=CreateWindowW(WC_BUTTONW,L"Cancel",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
                              145,height+10,95,25,root,HMENU(IDCANCEL),instance,nullptr);
    t.dlg.style=WS_CHILD|DS_CONTROL;
    HWND pages[2]{};
    for (int i=0;i<2;++i) {
        pages[i]=CreateDialogIndirectParamW(instance,&t.dlg,root,PageProc,i);
        MoveWindow(pages[i],0,0,body.right,height,FALSE);
    }
    Check(tabs && next && cancel && pages[0] && pages[1],"wizard with hidden tab and two child pages");
    ShowWindow(pages[0],SW_SHOWNOACTIVATE);
    ShowWindow(root,SW_SHOWNORMAL);
    RedrawWindow(root,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&body),2);
    RECT outer{};
    GetWindowRect(root,&outer);
    const int rim=body.left-outer.left, y0=body.top-outer.top, width=outer.right-outer.left;
    const LONG originalStyle=GetWindowLongW(root,GWL_STYLE);
    RECT visible{};
    Check(SUCCEEDED(DwmGetWindowAttribute(root,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible))),"native wizard bounds");
    AdapterContextV1 ctx{};
    ctx.window=root; ctx.owner=owner; ctx.adapterId=301;
    SetPropW(root,RequestProperty,owner);
    const auto status=attach(&ctx);
    printf("wizard dpi=%u rim=%d top=%d width=%d status=%lu\n",GetDpiForWindow(root),rim,y0,width,ULONG(status));
    Check(!status && rim>1,"wizard bound");
    if (!status) {
        RECT managed{};
        const auto hr=DwmGetWindowAttribute(root,DWMWA_EXTENDED_FRAME_BOUNDS,&managed,sizeof(managed));
        printf("visible %ld,%ld,%ld,%ld -> %ld,%ld,%ld,%ld\n",visible.left,visible.top,visible.right,visible.bottom,
               managed.left,managed.top,managed.right,managed.bottom);
        Check(SUCCEEDED(hr) && EqualRect(&visible,&managed),"wizard keeps visible bounds");
        Check(PaintedLamps(root,{redDot,RGB(150,150,150),RGB(150,150,150)}),"wizard fixed lamps at visible left");
        for (int x:{outer.left+1,(outer.left+outer.right)/2,outer.right-2})
            for (int y:{outer.top+1,(outer.top+outer.bottom)/2,outer.bottom-2}) {
                const auto hit=SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(x,y));
                Check(hit<HTLEFT || hit>HTBOTTOMRIGHT,"fixed edges never offer resize");
            }
        SendMessageW(root,WM_SYSCOMMAND,SC_SIZE|WMSZ_RIGHT,0);
        Check(!sizeCommands,"reject direct sizing command");
        auto sys=GetSystemMenu(root,FALSE);
        const auto prior=GetMenuState(sys,SC_SIZE,MF_BYCOMMAND);
        SendMessageW(root,WM_INITMENUPOPUP,WPARAM(sys),MAKELPARAM(0,1));
        const auto size=GetMenuState(sys,SC_SIZE,MF_BYCOMMAND);
        Check(size==UINT(-1) || (size&(MF_DISABLED|MF_GRAYED)),"size command unavailable");
        SendMessageW(root,WM_UNINITMENUPOPUP,WPARAM(sys),MAKELPARAM(0,1));
        Check(GetMenuState(sys,SC_SIZE,MF_BYCOMMAND)==prior,"return system menu state");
        SetWindowLongW(root,GWL_STYLE,originalStyle);
        SetWindowPos(root,nullptr,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        Check(!(GetWindowLongW(root,GWL_STYLE)&WS_DLGFRAME) && GetMenu(root) &&
              SUCCEEDED(DwmGetWindowAttribute(root,DWMWA_EXTENDED_FRAME_BOUNDS,&managed,sizeof(managed))) &&
              EqualRect(&visible,&managed),"reasserted fixed style keeps visible bounds");
        RECT label{};
        Check(GetMenuItemRect(root,GetMenu(root),3,&label) &&
              SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM((label.left+label.right)/2,
                           (label.top+label.bottom)/2))==HTCAPTION,"wizard title still draggable");
        for (int i=0;i<2;++i) {
            if (i) {
                ShowWindow(pages[0],SW_HIDE);
                ShowWindow(pages[1],SW_SHOWNOACTIVATE);
                InvalidateRect(pages[1],nullptr,FALSE);
                SendMessageW(root,WM_COMMAND,MAKEWPARAM(12324,BN_CLICKED),LPARAM(next));
                UpdateWindow(pages[1]);
            }
            RECT active{};
            GetClientRect(root,&active);
            MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&active),2);
            Check(EqualRect(&body,&active) && IsWindowVisible(next),"page keeps body and action strip");
            auto dc=GetWindowDC(root);
            int mismatch=0;
            for (int y:{0,17,height/2,height-2})
                for (int x=1;x<rim;++x)
                    for (bool right:{false,true})
                        mismatch+=GetPixel(dc,right?width-1-x:x,y0+y)!=Tone(i,right,y);
            printf("page=%d mismatches=%d\n",i,mismatch);
            Check(!mismatch,"each rim matches its adjacent page column");
            Check(GetPixel(dc,2,y0+height+20)==GetSysColor(COLOR_3DFACE),"action strip remains dialog color");
            ReleaseDC(root,dc);
        }
        MoveWindow(pages[1],4,0,body.right-8,height,TRUE);
        SendMessageW(root,WM_NCPAINT,1,0);
        auto dc=GetWindowDC(root);
        Check(GetPixel(dc,2,y0+20)==GetSysColor(COLOR_3DFACE),"inset fields do not extend");
        ReleaseDC(root,dc);
        MoveWindow(pages[1],0,0,body.right,height,FALSE);
        InvalidateRect(pages[1],nullptr,FALSE);
        SendMessageW(root,WM_NCPAINT,1,0);
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root),"detach before first paint");
        UpdateWindow(pages[1]);
        RECT restored{};
        GetClientRect(root,&restored);
        MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&restored),2);
        Check(EqualRect(&body,&restored) && IsWindowVisible(pages[1]),"restore selected page");
        Check(GetWindowLongW(root,GWL_STYLE)==originalStyle,"return original fixed style");
        Check(SUCCEEDED(DwmGetWindowAttribute(root,DWMWA_EXTENDED_FRAME_BOUNDS,&managed,sizeof(managed))) &&
              EqualRect(&visible,&managed),"return original visible bounds");
    }
    DestroyWindow(root);
    printf("wizard rim checks=%d failures=%d\n",checks,failures);
    return failures?1:0;
}
}

int PairedPageBody(AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&cc);
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"Test.TwoPage.Frame";
    if (!RegisterClassW(&wc)) return 1;
    constexpr DWORD clip=WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
    auto h=CreateWindowExW(WS_EX_CONTROLPARENT|WS_EX_APPWINDOW,wc.lpszClassName,L"Pages",
                           clip|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,80,80,620,340,nullptr,nullptr,wc.hInstance,nullptr);
    if (!h) return 1;
    RECT area{};
    GetClientRect(h,&area);
    HWND page[2]{},action[2]{};
    for (int i=0;i<2;++i) {
        page[i]=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"",WS_CHILD|clip|(i?0:WS_VISIBLE),
                              0,0,area.right,area.bottom,h,nullptr,wc.hInstance,nullptr);
        auto item=[&](PCWSTR cls,int y,DWORD extra=0) {
            return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|extra,20,y,220,26,page[i],nullptr,wc.hInstance,nullptr);
        };
        action[i]=item(WC_BUTTONW,150,WS_TABSTOP);
        Check(page[i] && action[i] && item(WC_EDITW,110) &&
              (i ? !!item(PROGRESS_CLASSW,32) : item(WC_TREEVIEWW,32) && item(WC_COMBOBOXW,70,CBS_DROPDOWNLIST)),
              "create fixed workflow controls");
    }
    ShowWindow(h,SW_SHOWNORMAL);
    auto body=[&](){
        RECT r{}; GetClientRect(h,&r); MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    const auto original=body();
    const auto style=GetWindowLongW(h,GWL_STYLE);
    AdapterContextV1 ctx{};
    ctx.window=h; ctx.owner=owner; ctx.adapterId=301;
    SetPropW(h,RequestProperty,owner);
    const auto status=attach(&ctx);
    Check(!status,"paired pages attached");
    if (!status) {
        auto menu=GetMenu(h);
        for (int i=0;i<2;++i) {
            ShowWindow(page[1-i],SW_HIDE);
            ShowWindow(page[i],SW_SHOWNOACTIVATE);
            SendMessageW(h,WM_THEMECHANGED,0,0);
            RECT panel{}; GetWindowRect(page[i],&panel);
            auto active=body();
            printf("page=%d dpi=%u client=%ld,%ld..%ld,%ld original=%ld,%ld..%ld,%ld slots=%d\n",
                   i,GetDpiForWindow(h),active.left,active.top,active.right,active.bottom,
                   original.left,original.top,original.right,original.bottom,GetMenuItemCount(menu));
            Check(EqualRect(&active,&original) && EqualRect(&panel,&original) && IsWindowVisible(action[i]),
                  "page remains in original client");
            Check(menu && GetMenu(h)==menu && GetMenuItemCount(menu)==4 && GetMenuItemID(menu,2)==0xefa2 &&
                  (GetMenuState(menu,2,MF_BYPOSITION)&MFS_DISABLED) &&
                  PaintedLamps(h,{redDot,yellowDot,RGB(150,150,150)}),"left red yellow and inactive zoom");
            SendMessageW(h,WM_COMMAND,0xefa2,0);
            Check(!IsZoomed(h) && !IsIconic(h) && IsWindowEnabled(action[i]),"inactive command ignored");
        }
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
              GetWindowLongW(h,GWL_STYLE)==style,"fixed workflow restored");
        auto after=body();
        Check(EqualRect(&original,&after) && IsWindowVisible(action[1]),"active page retained");
    }
    DestroyWindow(h);
    printf("paired pages checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

void FixedPanel(AdapterAttachV1 attach, HWND owner, PCWSTR field=nullptr, HWND parent=nullptr) {
    const bool selector=field!=nullptr;
    const bool combo=field && !wcscmp(field,WC_COMBOBOXW);
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&common);
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_CAPTION|WS_POPUP|WS_SYSMENU|DS_MODALFRAME;
    data.dialog.dwExtendedStyle=WS_EX_CONTROLPARENT;
    data.dialog.cx=275;
    data.dialog.cy=180;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&data.dialog,parent,selector ? SelectorProc : ModelessProc,0);
    if (!h) { Check(false,"create private panel"); return; }
    auto list=CreateWindowW(selector ? field : WC_LISTVIEWW,L"",
                            WS_CHILD|WS_VISIBLE|(selector ? WS_TABSTOP|(combo ? CBS_DROPDOWNLIST : 0) : LVS_REPORT),
                            8,8,220,100,h,HMENU(UINT_PTR(301)),nullptr,nullptr);
    auto button=CreateWindowW(WC_BUTTONW,L"OK",WS_CHILD|WS_TABSTOP|WS_VISIBLE|BS_DEFPUSHBUTTON,
                              8,124,80,26,h,HMENU(IDOK),nullptr,nullptr);
    if (selector) {
        CreateWindowW(WC_BUTTONW,L"Cancel",WS_CHILD|WS_TABSTOP|WS_VISIBLE,96,124,80,26,h,
                      HMENU(IDCANCEL),nullptr,nullptr);
    }
    if (combo) {
        SendMessageW(list,CB_ADDSTRING,0,LPARAM(L"First"));
        SendMessageW(list,CB_ADDSTRING,0,LPARAM(L"Second"));
        SendMessageW(list,CB_SETCURSEL,1,0);
    }
    ShowWindow(h,SW_SHOWNORMAL);
    auto body=[&]() {
        RECT r{};
        GetClientRect(h,&r);
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    const auto original=body();
    Check(GetWindow(h,GW_OWNER)==parent,"original selection panel owner");
    RECT originalFrame{};
    Check(SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&originalFrame,sizeof(originalFrame))),
          "fixed dialog visible bounds");
    const auto style=GetWindowLongW(h,GWL_STYLE);
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(h,RequestProperty,owner);
    const auto status=attach(&ctx);
    Check(list && button && !status,selector ? "selection panel attached" : "standalone list panel attached");
    if (!status) {
        auto menu=GetMenu(h);
        auto managed=body();
        printf("panel body %ld,%ld..%ld,%ld managed %ld,%ld..%ld,%ld items=%d\n",
               original.left,original.top,original.right,original.bottom,managed.left,managed.top,
               managed.right,managed.bottom,GetMenuItemCount(menu));
        RECT activeFrame{};
        Check(EqualRect(&original,&managed) &&
              SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&activeFrame,sizeof(activeFrame))) &&
              EqualRect(&originalFrame,&activeFrame),"fixed dialog preserves visible bounds and client");
        for (int x:{activeFrame.left+1,activeFrame.right-2}) {
            const auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(x,(activeFrame.top+activeFrame.bottom)/2));
            Check(hit<HTLEFT || hit>HTBOTTOMRIGHT,"fixed dialog edges cannot resize");
        }
        Check(GetMenuItemCount(menu)==4 && GetMenuItemID(menu,3)==0xefa3 &&
              PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"fixed panel left lights");
        if (selector) {
            RECT bounds{};
            GetWindowRect(h,&bounds);
            auto screen=GetDC(h);
            auto dc=CreateCompatibleDC(screen);
            auto image=CreateCompatibleBitmap(screen,bounds.right-bounds.left,bounds.bottom-bounds.top);
            ReleaseDC(h,screen);
            auto old=SelectObject(dc,image);
            const auto mark=RGB(105,23,97);
            SetDCBrushColor(dc,mark);
            SendMessageW(h,WM_PRINT,WPARAM(dc),PRF_NONCLIENT);
            Check(GetDCBrushColor(dc)==mark,"printed dialog preserves caller brush");
            auto x=(original.left-bounds.left)/2, y=(original.top+original.bottom)/2-bounds.top;
            Check(x>0 && GetPixel(dc,x,y)==panelFace && GetPixel(dc,bounds.right-bounds.left-1-x,y)==panelFace &&
                  GetPixel(dc,(original.right+original.left)/2-bounds.left,bounds.bottom-bounds.top-1-x)==panelFace,
                  "dialog brush continues across both rims and bottom");
            SelectObject(dc,old);
            DeleteObject(image);
            DeleteDC(dc);
        }
        for (UINT id : {0xefa1u,0xefa2u}) {
            Check((GetMenuState(menu,id,MF_BYCOMMAND)&MFS_DISABLED)!=0,"fixed panel disabled command");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(id,MF_MOUSESELECT),LPARAM(menu));
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,id,0);
        }
        SendMessageW(h,WM_THEMECHANGED,0,0);
        managed=body();
        Check(GetMenu(h)==menu && EqualRect(&managed,&original) && IsWindowEnabled(button) &&
              !IsIconic(h) && !IsZoomed(h) && GetParent(list)==h && GetWindow(h,GW_OWNER)==parent,
              "fixed panel refresh and commands");
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
              GetWindowLongW(h,GWL_STYLE)==style,"fixed panel restore");
        managed=body();
        RECT restoredFrame{};
        Check(EqualRect(&managed,&original) && GetWindow(h,GW_OWNER)==parent &&
              SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&restoredFrame,sizeof(restoredFrame))) &&
              EqualRect(&restoredFrame,&originalFrame),"fixed panel restored client and frame");
        if (combo) Check(SendMessageW(list,CB_GETCURSEL,0,0)==1,"selection restored");
    }
    DestroyWindow(h);
}
int TabbedReport(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&cc);
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_CAPTION|WS_POPUP|WS_SYSMENU|WS_MINIMIZEBOX|DS_MODALFRAME;
    data.dialog.dwExtendedStyle=WS_EX_CONTROLPARENT|WS_EX_DLGMODALFRAME;
    data.dialog.cx=320;
    data.dialog.cy=150;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&data.dialog,nullptr,ModelessProc,0);
    if (!h) return 1;
    SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|DS_SETFONT);
    auto menu=MakeMenu();
    SetMenu(h,menu);
    auto add=[&](LPCWSTR cls,DWORD style) {
        return CreateWindowW(cls,L"",WS_CHILD|style,0,0,120,32,h,nullptr,nullptr,nullptr);
    };
    auto tabs=add(WC_TABCONTROLW,0);
    auto report=add(WC_LISTVIEWW,WS_VISIBLE|LVS_REPORT);
    auto action=add(L"Button",WS_VISIBLE|BS_PUSHBUTTON);
    auto tree=add(WC_TREEVIEWW,WS_VISIBLE);
    TCITEMW item{};
    item.mask=TCIF_PARAM;
    Check(action && report && tree && TabCtrl_InsertItem(tabs,0,&item)==0 &&
          TabCtrl_InsertItem(tabs,1,&item)==1,"report controls ready");
    SetPropW(h,RequestProperty,owner);
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    ShowWindow(h,SW_SHOWNORMAL);
    auto second=add(WC_TABCONTROLW,0);
    Check(second && probe(&ctx)==ERROR_NOT_SUPPORTED,"two strips are ambiguous");
    DestroyWindow(second);
    auto client = [&] {
        RECT area{};
        GetClientRect(h,&area);
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT *>(&area),2);
        return area;
    };
    RECT visible{}, managed{};
    auto bounds = [&](RECT &r) {
        return SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r)));
    };
    const auto savedStyle=GetWindowLongW(h,GWL_STYLE);
    Check(bounds(visible),"original report DWM bounds");
    auto original = client();
    if (probe(&ctx) || attach(&ctx)) { DestroyWindow(h); return 2; }
    auto bar=GetMenu(h);
    auto current = client();
    Check(bounds(managed) && EqualRect(&visible,&managed),"report DWM bounds preserved");
    POINT origin{visible.left,visible.top};
    Check(PhysicalToLogicalPointForPerMonitorDPI(h,&origin)!=FALSE,"report logical bounds");
    Check(EqualRect(&original,&current),"report keeps original client rectangle");
    Check(bar!=menu && GetSubMenu(bar,4)==GetSubMenu(menu,0),"original submenu retained");
    Check(GetMenuItemID(bar,2)==0xefa2 && (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MF_GRAYED) &&
          !(GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MF_GRAYED),"disabled zoom slot beside minimize");
    const int dpi=GetDpiForWindow(h);
    RECT outer{};
    GetWindowRect(h,&outer);
    for (int i=0;i<3;++i) {
        auto x=SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::ButtonCenterX),i);
        auto y=SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::ButtonCenterY),i);
        RECT itemRect{};
        Check(GetMenuItemRect(h,bar,i,&itemRect) &&
              x==origin.x+MulDiv(8,dpi,96)+i*MulDiv(20,dpi,96)+MulDiv(20,dpi,96)/2 &&
              PtInRect(&itemRect,POINT{LONG(x),LONG(y)}),"three report lights on leading edge");
    }
    for (int x:{outer.left+1,outer.right-2}) {
        auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(x,(outer.top+outer.bottom)/2));
        Check(hit<HTLEFT || hit>HTBOTTOMRIGHT,"report sizing stays unavailable");
    }
    SetWindowLongW(h,GWL_STYLE,savedStyle);
    SetWindowPos(h,nullptr,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    Check(bounds(managed) && EqualRect(&visible,&managed),"report keeps bounds on style refresh");
    auto before=closeCount;
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
    TabCtrl_SetCurSel(tabs,1);
    TabCtrl_SetCurSel(tabs,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    Check(closeCount==before && TabCtrl_GetCurSel(tabs)==0,"tab roundtrip cancels stale red");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    KeyboardLamp(h,0);
    Check(closeCount==before+1 && IsWindowEnabled(action),"fresh close and original veto");
    current = client();
    Check(EqualRect(&original,&current),"report theme preserves original client");
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(h)==menu &&
          (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore native report and menu");
    Check(GetWindowLongW(h,GWL_STYLE)==savedStyle && bounds(managed) && EqualRect(&visible,&managed),
          "return report style and visible bounds");
    DestroyWindow(h);
    printf("tabbed report checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

void ClassicMenu(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
    data.dialog.cx=300;
    data.dialog.cy=140;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&data.dialog,nullptr,ModelessProc,0);
    if (!h) { Check(false,"create modeless frame"); return; }
    auto menu=MakeMenu();
    auto popup=GetSubMenu(menu,0);
    SetMenu(h,menu);
    auto edit=CreateWindowW(L"EDIT",L"sample",WS_VISIBLE|WS_CHILD,0,0,240,32,h,HMENU(72),nullptr,nullptr);
    auto action=CreateWindowW(L"BUTTON",L"Action",WS_VISIBLE|WS_CHILD,0,32,76,30,h,HMENU(73),nullptr,nullptr);
    auto custom=CreateWindowW(L"BUTTON",L"",WS_CHILD|BS_OWNERDRAW,0,0,20,20,h,HMENU(74),nullptr,nullptr);
    ShowWindow(h,SW_SHOWNORMAL);
    SetPropW(h,RequestProperty,owner);
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    Check(custom && probe(&ctx)==ERROR_NOT_SUPPORTED,"custom dialog controls excluded");
    DestroyWindow(custom);
    SendMessageW(edit,EM_SETSEL,1,4);
    auto originalTop=[&] {
        RECT r{}; POINT p{};
        return GetWindowRect(h,&r) && ClientToScreen(h,&p) ? p.y-r.top : -1L;
    };
    const auto before=originalTop();
    auto result=attach(&ctx);
    Check(edit && action && !result,"attach modeless resource dialog");
    if (result) { DestroyWindow(h); return; }
    Inspect(h,false);
    Check(before>0 && before==originalTop(),"resizable menu retains original body top");
    Check(PaintedLamps(h,{redDot,yellowDot,greenDot}) && GetMenu(h)!=menu && GetSubMenu(menu,0)==popup &&
          GetSubMenu(GetMenu(h),4)==popup,"modeless caption and original menu");
    SendMessageW(action,BM_CLICK,0,0);
    SendMessageW(h,WM_COMMAND,17,0);
    KeyboardLamp(h,0);
    Check(closeCount==1 && actionCount==1 && menuCount==1,"modeless close veto, original button and command");
    auto passiveResize=[&](bool byPosition) {
        for (bool during : {true,false}) {
            const auto bar=GetMenu(h);
            RECT bounds{};
            GetWindowRect(h,&bounds);
            const int width=bounds.right-bounds.left, height=bounds.bottom-bounds.top;
            auto resize=[&] {
                constexpr UINT flags=SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE;
                Check(SetWindowPos(h,nullptr,0,0,width+48,height,flags) &&
                      SetWindowPos(h,nullptr,0,0,width,height,flags),"passive resize cycle");
            };
            auto select=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar)); };
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            select();
            if (during) { resize(); select(); }
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            if (!during) resize();
            if (byPosition) SendMessageW(h,WM_MENUCOMMAND,2,LPARAM(bar));
            else SendMessageW(h,WM_COMMAND,0xefa2,0);
            printf("passive ordinal=%d tracking=%d zoomed=%d sameBar=%d\n",byPosition,during,IsZoomed(h),GetMenu(h)==bar);
            Check(!IsZoomed(h) && GetMenu(h)==bar,"passive resize cancels stale selection");
            if (IsZoomed(h)) ShowWindow(h,SW_RESTORE);
            Pump();
        }
    };
    auto staleGreen=[&](bool byPosition) {
        auto bar=GetMenu(h);
        SendMessageW(h,WM_ENTERMENULOOP,0,0);
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar));
        SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
        SendMessageW(h,WM_EXITMENULOOP,0,0);
        ShowWindow(h,SW_MAXIMIZE);
        ShowWindow(h,SW_RESTORE);
        if (byPosition) SendMessageW(h,WM_MENUCOMMAND,2,LPARAM(bar));
        else SendMessageW(h,WM_COMMAND,0xefa2,0);
        Check(!IsZoomed(h),byPosition ? "stale green ordinal after zoom cycle" : "stale green ID after zoom cycle");
        if (IsZoomed(h)) ShowWindow(h,SW_RESTORE);
        Pump();
    };
    auto interruptSelection=[&](bool byPosition, UINT message=WM_THEMECHANGED) {
        for (bool during : {true,false}) {
            auto bar=GetMenu(h);
            auto select=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar)); };
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            select();
            auto interrupt=[&] {
                SendMessageW(h,message,(message==WM_KEYDOWN || message==WM_SYSKEYDOWN) ? VK_ESCAPE : 0,0);
                if (message==WM_ENTERSIZEMOVE) SendMessageW(h,WM_EXITSIZEMOVE,0,0);
            };
            if (during) {
                interrupt();
                select(); // USER32 can repeat the current selection after redraw.
            }
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            if (!during) interrupt();
            if (byPosition) SendMessageW(h,WM_MENUCOMMAND,2,LPARAM(bar));
            else SendMessageW(h,WM_COMMAND,0xefa2,0);
            printf("selection interruption message=%u ordinal=%d tracking=%d zoomed=%d sameBar=%d\n",
                   message,byPosition,during,IsZoomed(h),GetMenu(h)==bar);
            Check(!IsZoomed(h) && GetMenu(h)==bar,"interruption retires the old selection without replacing the bar");
            if (IsZoomed(h)) ShowWindow(h,SW_RESTORE);
            Pump();
        }
    };
    auto withdrawnLamp=[&](bool byPosition) {
        const auto bar=GetMenu(h);
        // A host may gray a displayed slot without changing the system menu.
        for (bool temporary : {false,true}) {
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar));
            if (temporary) {
                EnableMenuItem(bar,2,MF_BYPOSITION|MF_GRAYED);
                SendMessageW(h,WM_INITMENU,WPARAM(bar),0);
                Check((GetMenuState(bar,2,MF_BYPOSITION)&MFS_DISABLED)!=0,"host owns grayed slot");
                EnableMenuItem(bar,2,MF_BYPOSITION|MF_ENABLED);
                SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(bar));
            }
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            if (!temporary) EnableMenuItem(bar,2,MF_BYPOSITION|MF_GRAYED);
            if (byPosition) SendMessageW(h,WM_MENUCOMMAND,2,LPARAM(bar));
            else SendMessageW(h,WM_COMMAND,0xefa2,0);
            printf("withdrawn slot ordinal=%d temporary=%d zoomed=%d\n",byPosition,temporary,IsZoomed(h));
            Check(!IsZoomed(h) && GetMenu(h)==bar,"withdrawn slot rejects queued zoom");
            EnableMenuItem(bar,2,MF_BYPOSITION|MF_ENABLED);
            if (IsZoomed(h)) ShowWindow(h,SW_RESTORE);
            Pump();
        }
    };
    withdrawnLamp(false);
    {
        auto bar=GetMenu(h);
        auto sys=GetSystemMenu(h,FALSE);
        EnableMenuItem(bar,0,MF_BYPOSITION|MF_GRAYED);
        EnableMenuItem(sys,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
        SendMessageW(h,WM_INITMENU,WPARAM(bar),0);
        EnableMenuItem(sys,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
        SendMessageW(h,WM_INITMENU,WPARAM(bar),0);
        Check((GetMenuState(bar,0,MF_BYPOSITION)&MFS_DISABLED)!=0,"host slot survives system permission cycle");
        const auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        Check(GetMenu(h)==bar && GetMenuItemID(bar,3)==0xefa0 && (GetMenuState(bar,3,MF_BYPOSITION)&MFS_DISABLED),
              "host restriction follows red to mirrored slot");
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        EnableMenuItem(bar,0,MF_BYPOSITION|MF_ENABLED);
        SendMessageW(h,WM_INITMENU,WPARAM(bar),0);
        Check(!(GetMenuState(bar,0,MF_BYPOSITION)&MFS_DISABLED),"host can reenable its own slot");
    }
    interruptSelection(false);
    interruptSelection(false,WM_ENTERSIZEMOVE);
    interruptSelection(false,WM_KEYDOWN);
    interruptSelection(false,WM_SYSKEYDOWN);
    interruptSelection(false,WM_DISPLAYCHANGE);
    interruptSelection(false,WM_DWMCOLORIZATIONCOLORCHANGED);
    interruptSelection(false,WM_DWMCOMPOSITIONCHANGED);
    staleGreen(false);
    passiveResize(false);
    const auto style=GetWindowLongW(h,GWL_STYLE);
    SetWindowLongW(h,GWL_STYLE,(style|WS_CAPTION)&~WS_MAXIMIZEBOX);
    Check(GetMenuItemCount(GetMenu(h))==6 && GetSubMenu(GetMenu(h),3)==popup &&
          GetSubMenu(menu,0)==popup && GetMenuItemID(GetMenu(h),2)==0xefa3 && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),"drop green only");
    SetWindowLongW(h,GWL_STYLE,style|WS_CAPTION);
    SendMessageW(h,WM_THEMECHANGED,0,0);
    SetWindowLongW(h,GWL_EXSTYLE,GetWindowLongW(h,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    Inspect(h,true);
    Check(SetMenu(h,nullptr) && GetMenuItemCount(menu)==3 && GetMenuItemCount(GetMenu(h))==4 &&
          GetMenuItemID(GetMenu(h),3)==0xefa0,"keep caption between application menus");
    auto next=MakeMenu();
    Check(SetMenu(h,next) && GetMenuItemCount(GetMenu(h))==7 && GetMenuItemCount(next)==3 &&
          GetSubMenu(menu,0)==popup,"install replacement business row");
    DestroyMenu(menu);
    SetWindowLongW(h,GWL_EXSTYLE,GetWindowLongW(h,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
    originalBar=next;
    auto firstPopup=GetSubMenu(next,0);
    MENUINFO info{sizeof(info),MIM_STYLE|MIM_MENUDATA,MNS_NOTIFYBYPOS};
    info.dwMenuData=0x1234;
    Check(SetMenuInfo(next,&info) && InsertMenuW(next,0,MF_BYPOSITION|MF_STRING,0,L"Original") &&
          DrawMenuBar(h),"insert at saved source position zero");
    auto display=GetMenu(h);
    info.dwStyle=0;
    info.dwMenuData=0;
    Check(display!=next && GetMenuInfo(display,&info) && (info.dwStyle&MNS_NOTIFYBYPOS) &&
          info.dwMenuData==0x1234 && GetMenuItemID(display,4)==0 && GetSubMenu(display,5)==firstPopup,
          "position notifications and menu data preserved");
    withdrawnLamp(true);
    interruptSelection(true);
    interruptSelection(true,WM_ENTERSIZEMOVE);
    interruptSelection(true,WM_KEYDOWN);
    interruptSelection(true,WM_SYSKEYDOWN);
    interruptSelection(true,WM_DISPLAYCHANGE);
    interruptSelection(true,WM_DWMCOLORIZATIONCOLORCHANGED);
    interruptSelection(true,WM_DWMCOMPOSITIONCHANGED);
    interruptSelection(true,WM_SYSCOLORCHANGE);
    staleGreen(true);
    passiveResize(true);
    KeyboardLamp(h,4);
    Check(positionCount==1 && positionMenu==next && positionIndex==0 && closeCount==1,
          "keyboard direct command at original index zero");
    prepareBar=true;
    KeyboardLamp(h,4);
    Check(!prepareBar && positionCount==2 && positionMenu==next && positionIndex==0 &&
          GetMenuItemID(display,4)==85,"prepare original menu before selection");
    KeyboardLamp(h,0);
    Check(closeCount==2 && positionCount==2,"positional red only delivers system close");
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,0xefa0,LPARAM(display));
    SendMessageW(h,WM_EXITMENULOOP,0,0);
    ShowWindow(h,SW_HIDE);
    ShowWindow(h,SW_SHOWNORMAL);
    SendMessageW(h,WM_MENUCOMMAND,0,LPARAM(display));
    Check(closeCount==2 && positionCount==2 && GetMenu(h)==display,"hidden form retires positional close");
    SendMessageW(h,WM_MENUCOMMAND,0,LPARAM(firstPopup));
    Check(positionCount==3 && positionMenu==firstPopup && positionIndex==0,"nested command untouched");
    replaceOnExit=true;
    KeyboardLamp(h,4);
    Check(!replaceOnExit && GetMenuItemID(display,4)==86 && positionCount==3,
          "old positional selection cannot activate a replacement");
    EnableMenuItem(next,0,MF_BYPOSITION|MF_GRAYED);
    DrawMenuBar(h);
    SendMessageW(h,WM_MENUCOMMAND,4,LPARAM(display));
    Check(positionCount==3 && (GetMenuState(display,4,MF_BYPOSITION)&MFS_DISABLED),"disabled position ignored");
    EnableMenuItem(next,0,MF_BYPOSITION|MF_ENABLED);
    DrawMenuBar(h);
    redrawOnExit=true;
    KeyboardLamp(h,4);
    Check(!redrawOnExit && positionCount==4 && positionIndex==0 && positionMenu==next,"fresh positional action reaches replacement once");
    Check(RemoveMenu(next,0,MF_BYPOSITION) && DrawMenuBar(h) && GetSubMenu(next,0)==firstPopup &&
          GetSubMenu(GetMenu(h),4)==firstPopup,"delete by original index");
    originalBar=nullptr;
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(h)==next &&
          GetMenuItemCount(next)==3 && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4) && IsWindowEnabled(action),"return latest menu and preserve selection");
    Check(!attach(&ctx) && GetMenu(h)!=next,"reattach by position");
    DestroyWindow(h);
    Check(!IsMenu(next) && !IsMenu(firstPopup),"original menu destroyed with its owner");
}
int DirectUINavigationFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool transfer=false, bool styles=false) {
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpfnWndProc=DefWindowProcW;
    for(auto name : {L"ShellTabWindowClass",L"DUIViewWndClassName",L"DirectUIHWND",L"CtrlNotifySink",
                     L"SHELLDLL_DefView",L"UIRibbonCommandBarDock",L"WorkerW"}) {
        wc.lpszClassName=name;
        if (!RegisterClassW(&wc)) return 87;
    }
    wc.lpszClassName=L"NavigationTest";
    wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
        if (msg==WM_NCCALCSIZE && GetPropW(h,L"OwnFrame")) {
            if (GetPropW(h,L"RetiredRim") && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME))
                return DefWindowProcW(h,msg,w,l);
            return 0;
        }
        if (msg==WM_NCHITTEST && GetPropW(h,L"Occupied")) return HTCLIENT;
        if (msg==WM_NCCALCSIZE && l && GetPropW(h,L"Compact") && !IsZoomed(h) &&
            (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION) {
            auto result=DefWindowProcW(h,msg,w,l);
            auto dpi=GetDpiForWindow(h);
            reinterpret_cast<RECT*>(l)->top+=GetSystemMetricsForDpi(SM_CYMENU,dpi)-
                GetSystemMetricsForDpi(SM_CYCAPTION,dpi)-int(GetPropW(h,L"TooShort")!=nullptr)+
                int(UINT_PTR(GetPropW(h,L"Extra")));
            return result;
        }
        return Proc(h,msg,w,l);
    };
    if (!RegisterClassW(&wc)) return 88;
    auto root=CreateWindowExW(WS_EX_WINDOWEDGE,wc.lpszClassName,L"Folders",WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS,
                            CW_USEDEFAULT,CW_USEDEFAULT,760,460,nullptr,nullptr,instance,nullptr);
    if (!root) return 89;
    auto add=[&](HWND parent,PCWSTR cls) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,0,0,240,130,parent,nullptr,instance,nullptr);
    };
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    auto page=add(root,L"ShellTabWindowClass");
    auto sink=add(add(add(page,L"DUIViewWndClassName"),L"DirectUIHWND"),L"CtrlNotifySink");
    auto edit=add(add(root,L"WorkerW"),L"Edit");
    SetWindowTextW(edit,L"search");
    SendMessageW(edit,EM_SETSEL,1,4);
    if (!transfer) Check(sink && edit && probe(&ctx)==ERROR_NOT_SUPPORTED,"navigation alone is not a Shell page");
    auto view=add(sink,L"SHELLDLL_DefView");
    auto ribbon=add(root,L"UIRibbonCommandBarDock");
    if (styles) {
        wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
            return msg==WM_NCHITTEST ? HTCAPTION : DefWindowProcW(h,msg,w,l);
        };
        for (auto name : {L"UIRibbonCommandBar",L"UIRibbonWorkPane",L"NUIPane",L"NetUIHWND",
                          L"ReunionWindowingCaptionControls",L"Microsoft.UI.Content.DesktopChildSiteBridge"}) {
            wc.lpszClassName=name;
            if (!RegisterClassW(&wc)) return 92;
        }
        auto node=ribbon;
        for (auto name : {L"UIRibbonCommandBar",L"UIRibbonWorkPane",L"NUIPane",L"NetUIHWND"})
            node=add(node,name);
        auto caption=[&](bool extended) {
            if (extended) SetPropW(root,L"OwnFrame",root);
            else RemovePropW(root,L"OwnFrame");
            SetWindowPos(root,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
            if (extended) {
                RECT r{};
                GetClientRect(root,&r);
                const int top=MulDiv(30,GetDpiForWindow(root),96);
                MoveWindow(page,0,top+110,r.right,130,FALSE);
                MoveWindow(GetParent(edit),0,top+110,r.right,130,FALSE);
                MoveWindow(ribbon,0,top,r.right,110,FALSE);
                MoveWindow(node,0,-top-2,r.right,112+top,FALSE);
            }
        };
        caption(true);
        ShowWindow(root,SW_SHOWNOACTIVATE);
        Pump();
        if (!node || !view || !edit || attach(&ctx)!=ERROR_SUCCESS) return 93;
        RemovePropW(root,PendingShowProperty);
        RemovePropW(root,RequestProperty);
        auto lease=GetPropW(root,OwnerLeaseProperty);
        auto intact=[&] {
            return lease && GetPropW(root,OwnerLeaseProperty)==lease && GetPropW(root,OwnerProperty)==owner &&
                   GetParent(view)==sink && SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4);
        };
        auto tools=[&] { return FindWindowExW(root,nullptr,TOOLBARCLASSNAMEW,nullptr); };
        auto extended=[&] {
            Pump();
            auto bar=tools();
            return intact() && bar && IsWindowVisible(bar) && !GetMenu(root) &&
                   SendMessageW(bar,TB_BUTTONCOUNT,0,0)==3 && !FindWindowExW(root,bar,TOOLBARCLASSNAMEW,nullptr) &&
                   UINT_PTR(GetPropW(root,InlineProperty))==301 && !IsOriginalTitlePending(root);
        };
        auto classic=[&] {
            Pump();
            return intact() && !tools() && GetMenuItemCount(GetMenu(root))==4 &&
                   UINT_PTR(GetPropW(root,InlineProperty))==301 && !IsOriginalTitlePending(root);
        };
        auto released=[&] {
            Pump();
            return intact() && !tools() && !GetMenu(root) && !GetPropW(root,InlineProperty) &&
                   IsOriginalTitlePending(root) && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
        };
        Check(extended(),"initial Shell Ribbon owns one toolbar");
        auto inset=[&] {
            RECT bounds{};
            POINT start{};
            GetWindowRect(root,&bounds);
            ClientToScreen(root,&start);
            return start.y-bounds.top;
        };
        SetPropW(root,L"RetiredRim",root);
        caption(true);
        Check(extended() && !inset(),"extended client stays flush after frame change");
        RemovePropW(root,L"RetiredRim");
        RECT client{};
        GetClientRect(root,&client);
        const int shortBand=GetSystemMetricsForDpi(SM_CXSMICON,GetDpiForWindow(root))-1;
        MoveWindow(ribbon,1,shortBand,client.right-2,110,FALSE);
        MoveWindow(node,1,-shortBand,client.right-4,110+shortBand,FALSE);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        Check(extended(),"inset dock with a compact title still fits its actual toolbar");
        caption(true);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        auto bridge=add(root,L"ReunionWindowingCaptionControls");
        Check(bridge && released(),"XAML caption takes priority over a complete Ribbon");
        DestroyWindow(bridge);
        Check(extended(),"Ribbon returns after XAML caption destruction");
        RemovePropW(root,L"OwnFrame");
        ShowWindow(ribbon,SW_HIDE);
        caption(false);
        Check(classic(),"Ribbon to system navigation");
        bridge=add(root,L"Microsoft.UI.Content.DesktopChildSiteBridge");
        Check(bridge && released(),"tab bridge takes priority over classic navigation");
        DestroyWindow(bridge);
        Check(classic(),"navigation returns after bridge destruction");
        ShowWindow(ribbon,SW_SHOWNA);
        caption(true);
        Check(extended(),"classic navigation to Ribbon");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !tools() &&
              !GetMenu(root) && !GetPropW(root,OwnerProperty) && !GetPropW(root,InlineProperty) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4),"release current Shell style intact");
        ShowWindow(ribbon,SW_HIDE);
        SetPropW(root,L"Compact",root);
        SetPropW(root,L"TooShort",root);
        caption(false);
        SetPropW(root,RequestProperty,owner);
        Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"reject row shorter than native menu");
        RemovePropW(root,L"TooShort");
        caption(false);
        auto body=[&] {
            RECT r{};
            GetClientRect(root,&r);
            MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&r),2);
            return r;
        };
        ShowWindow(root,SW_MAXIMIZE);
        Pump();
        const auto zoomedInset=inset();
        ShowWindow(root,SW_RESTORE);
        Pump();
        const auto before=body();
        SetPropW(root,RequestProperty,owner);
        Check(!attach(&ctx) && GetMenuItemCount(GetMenu(root))==4,"compact navigation accepts a menu-height caption");
        RemovePropW(root,RequestProperty);
        const auto during=body();
        Check(EqualRect(&before,&during) && PaintedLamps(root,{redDot,yellowDot,greenDot}),
              "compact lamps leave the entire client intact");
        for(int pass=0;pass<2;++pass) {
            ShowWindow(root,SW_MAXIMIZE);
            Pump();
            Check(IsZoomed(root) && inset()==zoomedInset && GetMenuItemCount(GetMenu(root))==4,
                  "maximize retains native Shell origin");
            ShowWindow(root,SW_RESTORE);
            Pump();
            const auto normal=body();
            Check(EqualRect(&normal,&before) && GetMenuItemCount(GetMenu(root))==4,
                  "restore returns to compact layout");
        }
        const auto menuBeforePark=GetMenu(root);
        ShowWindow(root,SW_MINIMIZE);
        Pump();
        ShowWindow(root,SW_RESTORE);
        Pump();
        Check(GetMenu(root)==menuBeforePark,"parked Shell does not replace its command row");
        const auto resumed=body();
        Check(EqualRect(&resumed,&before) && GetMenuItemCount(GetMenu(root))==4 &&
              PaintedLamps(root,{redDot,yellowDot,greenDot}),"restored tab keeps its commands");
        const auto detached=SendMessageW(root,DetachMessage(),WPARAM(owner),0);
        const auto after=body();
        Check(detached==Acknowledged && EqualRect(&before,&after) && !GetMenu(root) &&
              SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4),"compact frame restored");
        for (auto extra : {1,GetSystemMetricsForDpi(SM_CYCAPTION,GetDpiForWindow(root))}) {
            SetPropW(root,L"Extra",HANDLE(UINT_PTR(extra)));
            caption(false);
            const auto initial=body();
            SetPropW(root,RequestProperty,owner);
            Check(!attach(&ctx) && GetMenuItemCount(GetMenu(root))==4,"custom inset has a native title");
            RemovePropW(root,RequestProperty);
            const auto live=body();
            Check(EqualRect(&initial,&live) && PaintedLamps(root,{redDot,yellowDot,greenDot}),
                  "measured row preserves client");
            const auto done=SendMessageW(root,DetachMessage(),WPARAM(owner),0);
            const auto restored=body();
            Check(done==Acknowledged && EqualRect(&initial,&restored) && !GetMenu(root),"custom inset restored");
        }
        SetPropW(root,L"Occupied",root);
        SetPropW(root,RequestProperty,owner);
        Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"client-owned strip remains untouched");
        DestroyWindow(root);
        printf("Shell styles checks=%d failures=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    if (transfer) {
        ShowWindow(ribbon,SW_HIDE);
        if (!view || !ribbon || !edit || attach(&ctx)!=ERROR_SUCCESS) return 91;
        RemovePropW(root,PendingShowProperty);
        RemovePropW(root,RequestProperty);
        ShowWindow(root,SW_SHOWNOACTIVATE);
        const auto lease=GetPropW(root,OwnerLeaseProperty);
        auto intact=[&] {
            return lease && GetPropW(root,OwnerLeaseProperty)==lease && GetPropW(root,OwnerProperty)==owner &&
                   GetParent(view)==sink && SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4);
        };
        auto original=[&] {
            return intact() && !GetMenu(root) && !GetPropW(root,InlineProperty) && IsOriginalTitlePending(root) &&
                   (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;
        };
        auto managed=[&] {
            return intact() && GetMenuItemCount(GetMenu(root))==4 && !IsOriginalTitlePending(root) &&
                   UINT_PTR(GetPropW(root,InlineProperty))==301 &&
                   (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)!=WS_CAPTION;
        };
        Check(managed(),"existing invisible dock leaves native navigation managed");
        ShowWindow(ribbon,SW_SHOWNA);
        Check(original(),"Ribbon claims the caption on show");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        SendMessageW(root,WM_SETTINGCHANGE,0,0);
        Check(original(),"theme and mirror refresh leave Ribbon in charge");
        auto second=add(root,L"UIRibbonCommandBarDock");
        ShowWindow(ribbon,SW_HIDE);
        Check(second && original(),"another visible dock retains title");
        DestroyWindow(second);
        Check(managed() && PaintedLamps(root,{redDot,yellowDot,greenDot}),"last dock destruction restores mirrored lamps");
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        const auto menu=GetMenu(root);
        SendMessageW(root,WM_ENTERMENULOOP,0,0);
        SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu));
        ShowWindow(ribbon,SW_SHOWNA);
        SendMessageW(root,WM_EXITMENULOOP,0,0);
        SendMessageW(root,WM_COMMAND,0xefa0,0);
        Pump();
        Check(!closes && original(),"transfer during close tracking revokes the old command");
        constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOSENDCHANGING;
        SetWindowPos(ribbon,nullptr,0,0,0,0,flags|SWP_HIDEWINDOW);
        Check(managed(),"silent hide returns title");
        SetWindowPos(ribbon,nullptr,0,0,0,0,flags|SWP_SHOWWINDOW);
        Check(original(),"silent show gives title back");
        ShowWindow(page,SW_HIDE);
        ShowWindow(ribbon,SW_HIDE);
        Check(original(),"hidden content cannot reclaim the caption");
        ShowWindow(page,SW_SHOWNA);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        Check(managed(),"returning page commits on theme refresh");
        ShowWindow(ribbon,SW_SHOWNA);
        auto business=CreateMenu();
        AppendMenuW(business,MF_STRING,812,L"Archive");
        SetMenu(root,business);
        ShowWindow(ribbon,SW_HIDE);
        Check(GetMenu(root)==business && GetMenuItemCount(business)==1 && GetMenuItemID(business,0)==812 &&
              !GetPropW(root,InlineProperty),"new business menu stays untouched on Ribbon hide");
        SetMenu(root,nullptr);
        DestroyMenu(business);
        SendMessageW(root,WM_SETTINGCHANGE,0,0);
        Check(managed(),"navigation returns after host releases menu");
        ShowWindow(ribbon,SW_SHOWNA);
        SetPropW(root,L"OwnFrame",root);
        ShowWindow(ribbon,SW_HIDE);
        Check(original(),"custom client keeps the frame when the dock hides");
        RemovePropW(root,L"OwnFrame");
        SetWindowPos(root,nullptr,0,0,0,0,flags|SWP_FRAMECHANGED);
        Check(managed(),"native frame refresh restores only the eligible caption");
        if (managed()) KeyboardLamp(root,0);
        Check(closes==1,"new close reaches the host veto");
        DestroyWindow(ribbon);
        auto rebuilt=add(root,L"UIRibbonCommandBarDock");
        Check(rebuilt && original(),"new visible dock claims title at creation");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
              !GetPropW(root,OwnerProperty) && !IsOriginalTitlePending(root),"detach during transfer");
        ShowWindow(rebuilt,SW_HIDE);
        Check(!GetMenu(root) && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              GetParent(view)==sink,"dock callback retired on detach");
        DestroyWindow(root);
        printf("DirectUI caption transfer checks=%d failures=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    Check(view && ribbon && probe(&ctx)==ERROR_NOT_SUPPORTED,"visible Ribbon keeps its own chrome");
    ShowWindow(ribbon,SW_HIDE);
    auto frameStyle=GetWindowLongW(root,GWL_STYLE);
    SetWindowLongW(root,GWL_STYLE,frameStyle & ~WS_THICKFRAME);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"sibling clipping alone does not admit a partial frame");
    SetWindowLongW(root,GWL_STYLE,frameStyle);
    SetPropW(root,L"OwnFrame",root);
    Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"custom client excluded");
    RemovePropW(root,L"OwnFrame");
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root) && GetMenuItemCount(GetMenu(root))==4,
          "nested Shell view bound before first show");
    if (!GetPropW(root,InlineProperty)) return 90;
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}),"native first paint");
    auto menu=GetMenu(root);
    auto start=[&]{
        SendMessageW(root,WM_ENTERMENULOOP,0,0);
        SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(menu));
    };
    auto end=[&]{
        SendMessageW(root,WM_EXITMENULOOP,0,0);
        SendMessageW(root,WM_COMMAND,0xefa0,0);
        Pump();
        return !closes && GetMenu(root)==menu && IsWindow(root);
    };
    auto second=add(root,L"ShellTabWindowClass");
    auto secondBody=add(add(second,L"DUIViewWndClassName"),L"DirectUIHWND");
    auto direct=add(second,L"SHELLDLL_DefView");
    ShowWindow(second,SW_HIDE);
    start();
    ShowWindow(page,SW_HIDE);
    ShowWindow(second,SW_SHOWNA);
    Check(secondBody && direct && end(),"tab transfer cancels stale close");
    start();
    DestroyWindow(direct);
    direct=add(second,L"SHELLDLL_DefView");
    Check(direct && end(),"view rebuild cancels stale close");
    SendMessageW(root,WM_THEMECHANGED,0,0);
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && GetParent(direct)==second &&
          SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4),"mirror and theme retain navigation");
    KeyboardLamp(root,3);
    Check(closes==1,"fresh close reaches veto");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"original chrome restored");
    SetPropW(root,RequestProperty,owner);
    Check((GetWindowLongW(root,GWL_STYLE)&(WS_CLIPSIBLINGS|WS_CLIPCHILDREN))==WS_CLIPSIBLINGS,
          "sibling clipping retained after release");
    Check(!probe(&ctx) && !attach(&ctx) && IsWindowVisible(direct),"direct Shell view accepted independently");
    DestroyWindow(root);
    printf("DirectUI navigation checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int DirectUIReportFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_TAB_CLASSES|ICC_LISTVIEW_CLASSES};
    if (!InitCommonControlsEx(&common)) return 86;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpfnWndProc=DefWindowProcW;
    for (auto name : {L"NativeHWNDHost",L"DirectUIHWND",L"CtrlNotifySink",L"GraphPane"}) {
        wc.lpszClassName=name;
        if (!RegisterClassW(&wc)) return 87;
    }
    wc.lpszClassName=L"PagedReport";
    wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
        if (msg==WM_NCCALCSIZE && GetPropW(h,L"OwnFrame")) return 0;
        return Proc(h,msg,w,l);
    };
    if (!RegisterClassW(&wc)) return 88;
    auto menu=MakeMenu();
    auto help=GetSubMenu(menu,2);
    auto root=CreateWindowW(wc.lpszClassName,L"Report",WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS,
                            CW_USEDEFAULT,CW_USEDEFAULT,760,460,nullptr,menu,instance,nullptr);
    if (!root) return 89;
    auto add=[&](HWND parent,PCWSTR cls,DWORD style=0) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,0,0,240,140,parent,nullptr,instance,nullptr);
    };
    auto host=add(root,L"NativeHWNDHost");
    auto body=add(host,L"DirectUIHWND");
    auto sink=[&] { return add(body,L"CtrlNotifySink"); };
    auto tabs=add(sink(),WC_TABCONTROLW);
    auto graph=add(sink(),L"GraphPane");
    auto filter=add(sink(),L"Edit",ES_AUTOHSCROLL);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(tabs && graph && filter && probe(&ctx)==ERROR_NOT_SUPPORTED,"tabs alone excluded");
    auto slot=sink();
    auto list=add(slot,WC_LISTVIEWW,LVS_REPORT);
    auto header=ListView_GetHeader(list);
    auto extra=add(slot,L"Button");
    Check(header && extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"shared notification sink excluded");
    DestroyWindow(extra);
    extra=add(root,L"Button");
    Check(extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"sibling outside DirectUI host excluded");
    DestroyWindow(extra);
    auto duplicate=sink();
    Check(add(duplicate,WC_TABCONTROLW) && probe(&ctx)==ERROR_NOT_SUPPORTED,"ambiguous tabs excluded");
    DestroyWindow(duplicate);
    TCITEMW tab{};
    tab.mask=TCIF_PARAM;
    tab.lParam=37;
    Check(TabCtrl_InsertItem(tabs,0,&tab)==0 && TabCtrl_InsertItem(tabs,1,&tab)==1,"create original pages");
    SetWindowTextW(filter,L"sample");
    SendMessageW(filter,EM_SETSEL,1,4);
    auto intact=[&](int selected) {
        return TabCtrl_GetCurSel(tabs)==selected && SendMessageW(filter,EM_GETSEL,0,0)==MAKELONG(1,4) &&
               ListView_GetHeader(list)==header && GetParent(list)==slot && GetParent(GetParent(graph))==body;
    };
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root) &&
          GetSubMenu(GetMenu(root),6)==help,"pre-show report with original popup");
    if (!GetPropW(root,InlineProperty)) return 90;
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Inspect(root,false);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && intact(0),"first paint keeps page and filter");
    TabCtrl_SetCurSel(tabs,1);
    ShowWindow(slot,SW_HIDE);
    auto second=sink();
    auto other=add(second,WC_LISTVIEWW,LVS_REPORT);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(intact(1) && ListView_GetHeader(other) && GetSubMenu(GetMenu(root),6)==help,
          "report page change and theme preserve menu");
    auto refresh=[&] {
        SetWindowPos(root,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    };
    SetPropW(root,L"OwnFrame",root);
    refresh();
    Check(GetMenu(root)==menu && !GetPropW(root,InlineProperty) && intact(1),"custom frame returns menu");
    RemovePropW(root,L"OwnFrame");
    refresh();
    Check(GetSubMenu(GetMenu(root),6)==help && GetPropW(root,InlineProperty) && intact(1),"system frame reclaimed");
    auto before=commands;
    KeyboardLamp(root,0);
    Check(closes==1 && commands==before && IsWindow(root),"application may veto close");
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Inspect(root,true);
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==menu &&
          GetSubMenu(menu,2)==help && intact(1) && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
          "restore original title and menu on current page");
    DestroyWindow(root);
    printf("DirectUI report checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int TreeReportFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_TREEVIEW_CLASSES|ICC_LISTVIEW_CLASSES|ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&common)) return 86;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance=instance;
    wc.lpszClassName=L"TreeReport";
    wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
        if (msg==WM_NCCALCSIZE && GetPropW(h,L"OwnFrame")) return 0;
        return Proc(h,msg,w,l);
    };
    if (!RegisterClassW(&wc)) return 87;
    auto menu=MakeMenu();
    auto help=GetSubMenu(menu,2);
    auto root=CreateWindowW(wc.lpszClassName,L"Details",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                            CW_USEDEFAULT,CW_USEDEFAULT,760,460,nullptr,menu,instance,nullptr);
    if (!root) return 88;
    auto child=[&](PCWSTR cls,DWORD style=0) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,0,0,240,140,root,nullptr,instance,nullptr);
    };
    auto tree=child(WC_TREEVIEWW);
    auto icons=child(WC_LISTVIEWW,LVS_ICON);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(tree && icons && probe(&ctx)==ERROR_NOT_SUPPORTED,"icon view excluded");
    DestroyWindow(icons);
    auto list=child(WC_LISTVIEWW,LVS_REPORT);
    auto header=ListView_GetHeader(list);
    auto other=child(L"Button");
    Check(other && probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==menu,"extra action excluded");
    DestroyWindow(other);
    Check(!probe(&ctx),"plain report accepted");
    auto editor=child(L"Edit",ES_MULTILINE);
    Check(editor && probe(&ctx)==ERROR_NOT_SUPPORTED,"multiline body is not an address");
    DestroyWindow(editor);
    auto address=child(L"Edit",ES_AUTOHSCROLL);
    auto status=child(STATUSCLASSNAMEW);
    Check(address && status && SetWindowTextW(address,L"Local folder"),"address and status controls");
    SendMessageW(address,EM_SETSEL,1,5);
    auto duplicate=child(L"Edit");
    Check(duplicate && probe(&ctx)==ERROR_NOT_SUPPORTED,"ambiguous address excluded");
    DestroyWindow(duplicate);
    TVINSERTSTRUCTW node{};
    node.item.mask=TVIF_PARAM;
    node.item.lParam=37;
    auto sel=TreeView_InsertItem(tree,&node);
    LVITEMW item{};
    item.mask=LVIF_STATE;
    item.state=item.stateMask=LVIS_SELECTED;
    Check(sel && TreeView_SelectItem(tree,sel) && header && ListView_InsertItem(list,&item)==0,
          "tree and report selections");
    auto intact=[&] {
        return GetParent(address)==root && GetParent(status)==root &&
               GetWindowTextLengthW(address)==12 && SendMessageW(address,EM_GETSEL,0,0)==MAKELONG(1,5) &&
               TreeView_GetSelection(tree)==sel && ListView_GetSelectedCount(list)==1 &&
               ListView_GetHeader(list)==header && GetParent(tree)==root && GetParent(list)==root;
    };
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root) &&
          GetSubMenu(GetMenu(root),6)==help,"pre-show report with original popup");
    if (!GetPropW(root,InlineProperty)) return 89;
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Inspect(root,false);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && intact(),"first paint keeps both selections");
    auto refresh=[&] {
        SetWindowPos(root,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    };
    SetPropW(root,L"OwnFrame",root);
    refresh();
    Check(GetMenu(root)==menu && !GetPropW(root,InlineProperty) && intact(),"custom title returns menu");
    RemovePropW(root,L"OwnFrame");
    refresh();
    Check(GetSubMenu(GetMenu(root),6)==help && GetPropW(root,InlineProperty) && intact(),
          "system title reclaims original menu");
    const auto beforeClose=commands; // Editing the address already sent WM_COMMAND notifications.
    KeyboardLamp(root,0);
    Check(closes==1 && commands==beforeClose && IsWindow(root),"application may veto close");
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Inspect(root,true);
    Check(intact() && GetSubMenu(GetMenu(root),6)==help,"mirroring and theme keep both controls and help");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==menu &&
          intact() && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore tree report frame");
    DestroyWindow(root);
    printf("Tree report checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
#ifdef STYLER_TEST_ATL_AX
class AxModule : public ATL::CAtlModuleT<AxModule> {};
class AxFrame : public ATL::CWindowImpl<AxFrame> {
public:
    DECLARE_WND_CLASS(nullptr)
    bool custom{};
    BEGIN_MSG_MAP(AxFrame)
        MESSAGE_HANDLER(WM_NCCALCSIZE, OnLayout)
        MESSAGE_HANDLER(WM_CLOSE, Forward)
        MESSAGE_HANDLER(WM_COMMAND, Forward)
        MESSAGE_HANDLER(WM_INITMENUPOPUP, Forward)
    END_MSG_MAP()
    LRESULT OnLayout(UINT, WPARAM, LPARAM, BOOL &handled) {
        handled=custom;
        return 0;
    }
    LRESULT Forward(UINT msg, WPARAM w, LPARAM l, BOOL &) { return Proc(m_hWnd,msg,w,l); }
};

int AtlAxFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    AxModule module;
    if (FAILED(OleInitialize(nullptr)) || !ATL::AtlAxWinInit()) return 95;
    for (bool plain : {false,true}) {
        auto menu=plain ? nullptr : MakeMenu();
        auto popup=menu ? GetSubMenu(menu,1) : nullptr;
        AxFrame frame;
        RECT initial{0,0,740,460};
        auto root=frame.Create(nullptr,initial,L"Container",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,menu);
        if (!root) return 96;
        AdapterContextV1 ctx{};
        ctx.adapterId=301;
        ctx.window=root;
        ctx.owner=owner;
        SetPropW(root,RequestProperty,owner);
        SetPropW(root,PendingShowProperty,owner);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"registration alone is insufficient");
        auto makeView=[&]() {
            auto cls=plain ? ATL::CAxWindow2::GetWndClassName() : ATL::CAxWindow::GetWndClassName();
            return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
                                 0,0,400,240,root,nullptr,GetModuleHandleW(nullptr),nullptr);
        };
        auto view=makeView();
        auto other=CreateWindowW(L"BUTTON",L"Action",WS_CHILD|WS_VISIBLE,
                                 0,0,80,26,root,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!view || !other) return 97;
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==menu,"exclude sibling control");
        DestroyWindow(other);
        frame.custom=true;
        Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetPropW(root,OwnerProperty) && GetMenu(root)==menu,
              "exclude extended client area");
        frame.custom=false;
        auto edit=CreateWindowW(L"EDIT",L"Embedded",WS_CHILD|WS_VISIBLE,
                                0,0,180,26,view,nullptr,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(edit,EM_SETSEL,1,5);
        ATL::CComPtr<IUnknown> host;
        Check(edit && SUCCEEDED(ATL::AtlAxGetHost(view,&host)) && host,"real ATL container");
        Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root),"attach before show");
        if (!GetPropW(root,InlineProperty)) { DestroyWindow(root); break; }
        RemovePropW(root,PendingShowProperty);
        ShowWindow(root,SW_SHOWNORMAL);
        UpdateWindow(root);
        Check(!(GetWindowLongW(root,GWL_STYLE)&WS_DLGFRAME) &&
              GetMenuItemCount(GetMenu(root))==(plain ? 4 : 7) && PaintedLamps(root,{redDot,yellowDot,greenDot}),
              "only the leading row owns the caption");
        if (menu) {
            Inspect(root,false);
            SetActiveWindow(root);
            PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
            PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
            SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
            Pump();
            Check(commands==1 && popupIndex==1 && GetSubMenu(GetMenu(root),5)==popup,"original menu routing");
        }
        int before=closes;
        KeyboardLamp(root,0);
        Check(closes==before+1 && IsWindow(root),"application retains close veto");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        if (menu) Inspect(root,true);
        ATL::CComPtr<IUnknown> current;
        Check(SUCCEEDED(ATL::AtlAxGetHost(view,&current)) && current==host && GetParent(edit)==view &&
              SendMessageW(edit,EM_GETSEL,0,0)==MAKELRESULT(1,5),"host and selection survive refresh");
        current.Release();
        host.Release();
        DestroyWindow(view);
        view=makeView();
        Check(view && GetMenuItemCount(GetMenu(root))==(plain ? 4 : 7) && GetPropW(root,InlineProperty),
              "view replacement leaves frame intact");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetMenu(root)==menu &&
              (!menu || GetSubMenu(menu,1)==popup) && IsWindow(view),"restore original caption and menu");
        DestroyWindow(root);
    }
    OleUninitialize();
    printf("ATL ActiveX checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
#endif
int AtlWorkspace(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance=instance;
    for (auto cls : {L"ATL:Frame",L"ATL:Pane",L"VertSplitter",L"HorzSplitter"}) {
        wc.lpszClassName=cls;
        wc.lpfnWndProc=!wcscmp(cls,L"ATL:Frame") ? Proc : DefWindowProcW;
        if (!RegisterClassW(&wc)) return 90;
    }
    auto menu=MakeMenu();
    auto edit=GetSubMenu(menu,1);
    auto root=CreateWindowW(L"ATL:Frame",L"Workspace",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                            CW_USEDEFAULT,CW_USEDEFAULT,760,460,nullptr,menu,instance,nullptr);
    if (!root) return 91;
    auto child=[&](HWND parent, PCWSTR cls, DWORD style=WS_VISIBLE) {
        return CreateWindowW(cls,L"",WS_CHILD|style,0,0,240,140,parent,nullptr,instance,nullptr);
    };
    auto actions=child(root,L"ATL:Pane");
    auto button=child(actions,L"BUTTON",WS_VISIBLE|BS_AUTOCHECKBOX);
    auto split=child(root,L"ATL:Pane",WS_VISIBLE|WS_CLIPCHILDREN);
    auto pane=child(split,L"ATL:Pane",WS_VISIBLE|WS_BORDER);
    auto view=child(split,L"EDIT");
    auto vert=child(split,L"VertSplitter");
    if (!actions || !button || !split || !pane || !view || !vert) return 92;
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==menu,"missing divider excluded");
    auto horz=child(split,L"HorzSplitter",0);
    auto other=child(root,L"BUTTON");
    Check(horz && other && probe(&ctx)==ERROR_NOT_SUPPORTED,"extra top-level action excluded");
    DestroyWindow(other);
    SetWindowTextW(view,L"Properties");
    SendMessageW(view,EM_SETSEL,2,6);
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root),"attach before show");
    if (!GetPropW(root,InlineProperty)) return 93;
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Inspect(root,false);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && GetSubMenu(GetMenu(root),5)==edit &&
          GetSubMenu(menu,1)==edit,"original menu and first paint");
    SendMessageW(button,BM_CLICK,0,0);
    SetActiveWindow(root);
    PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
    PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
    Pump();
    Check(commands==1 && popupIndex==1 && !closes,"business menu retains source position");
    KeyboardLamp(root,0);
    Check(closes==1 && IsWindow(root),"host may veto close");
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } info{};
    info.dialog.style=WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|DS_MODALFRAME|DS_3DLOOK;
    info.dialog.cx=210;
    info.dialog.cy=90;
    auto makeDialog=[&](HWND parent) {
        auto h=CreateDialogIndirectParamW(instance,&info.dialog,parent,ModelessProc,0);
        if (h) CreateWindowW(L"BUTTON",L"Confirm",WS_CHILD|WS_VISIBLE|BS_DEFPUSHBUTTON,
                              0,0,90,26,h,HMENU(73),instance,nullptr);
        ctx.window=h;
        SetPropW(h,RequestProperty,owner);
        SetPropW(h,PendingShowProperty,owner);
        return h;
    };
    auto standalone=makeDialog(nullptr);
    Check(standalone && probe(&ctx)==ERROR_NOT_SUPPORTED,"overlapped standalone dialog excluded");
    DestroyWindow(standalone);
    auto popup=makeDialog(root);
    if (!popup || !GetDlgItem(popup,73)) return 94;
    const PageBounds popupBounds(popup);
    Check(!(GetWindowLongW(popup,GWL_STYLE)&WS_POPUP) && !probe(&ctx) && !attach(&ctx) &&
          !IsWindowVisible(popup),"owned modal frame without popup style");
    RemovePropW(popup,PendingShowProperty);
    ShowWindow(popup,SW_SHOWNORMAL);
    UpdateWindow(popup);
    Check(PageLights(popup),"only close enabled in owned title");
    Check(popupBounds.retained(popup),"owned overlapped frame retained");
    SendMessageW(popup,WM_THEMECHANGED,0,0);
    SendMessageW(GetDlgItem(popup,73),BM_CLICK,0,0);
    KeyboardLamp(popup,0);
    Check(actionCount==1 && closeCount==1 && closes==1 && GetSubMenu(GetMenu(root),5)==edit,
          "owned button and close veto independent of parent");
    Check(SendMessageW(popup,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(popup) &&
          (GetWindowLongW(popup,GWL_STYLE)&(WS_CAPTION|WS_POPUP))==WS_CAPTION,
          "restore owned title without changing window type");
    DestroyWindow(popup);
    ShowWindow(vert,SW_HIDE);
    ShowWindow(horz,SW_SHOWNA);
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Inspect(root,true);
    Check(IsWindowVisible(horz) && !IsWindowVisible(vert) && IsWindowEnabled(button) &&
          GetParent(button)==actions && SendMessageW(button,BM_GETCHECK,0,0)==BST_CHECKED &&
          SendMessageW(view,EM_GETSEL,0,0)==MAKELRESULT(2,6),
          "switch divider and mirror without touching actions or selection");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==menu &&
          GetSubMenu(menu,1)==edit && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
          "restore menu and system caption");
    DestroyWindow(root);
    printf("ATL workspace checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int AtlListFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES};
    if (!InitCommonControlsEx(&common)) return 80;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc=Proc;
    wc.hInstance=instance;
    wc.lpszClassName=L"ATL:Workspace";
    if (!RegisterClassW(&wc)) return 81;
    wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"ATL:Split";
    if (!RegisterClassW(&wc)) return 82;
    auto menu=MakeMenu();
    auto edit=GetSubMenu(menu,1);
    for (UINT id=18; id<25; ++id) AppendMenuW(edit,MF_STRING,id,L"More");
    Check(AppendMenuW(menu,MF_SEPARATOR,0,nullptr),"add trailing separator");
    auto root=CreateWindowW(L"ATL:Workspace",L"Reports",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
                            CW_USEDEFAULT,CW_USEDEFAULT,760,460,nullptr,menu,instance,nullptr);
    if (!root) return 83;
    auto child=[&](HWND parent,PCWSTR cls,DWORD style=0) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,0,0,320,140,parent,nullptr,instance,nullptr);
    };
    auto splitter=child(root,L"ATL:Split");
    auto status=child(root,STATUSCLASSNAMEW);
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_CHILD|WS_VISIBLE|DS_CONTROL;
    data.dialog.cx=210;
    data.dialog.cy=90;
    auto page=[&] { return CreateDialogIndirectParamW(instance,&data.dialog,splitter,ModelessProc,0); };
    auto one=page();
    if (!splitter || !status || !one) return 84;
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==menu,"incomplete embedded page excluded");
    auto list=child(one,WC_LISTVIEWW,LVS_REPORT);
    LVITEMW item{};
    item.mask=LVIF_PARAM|LVIF_STATE;
    item.lParam=72;
    item.state=item.stateMask=LVIS_SELECTED;
    Check(list && SendMessageW(list,LVM_INSERTITEMW,0,LPARAM(&item))==0 && !probe(&ctx),"single report page");
    auto foreign=child(root,L"BUTTON");
    Check(foreign && probe(&ctx)==ERROR_NOT_SUPPORTED,"extra row action excluded");
    DestroyWindow(foreign);
    auto two=page();
    auto second=child(two,WC_LISTVIEWW,LVS_REPORT);
    auto other=child(two,L"BUTTON");
    Check(other && probe(&ctx)==ERROR_NOT_SUPPORTED,"page with additional actions excluded");
    DestroyWindow(other);
    if (!two || !second || attach(&ctx)) return 85;
    RemovePropW(root,PendingShowProperty);
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Inspect(root,false);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && GetSubMenu(GetMenu(root),5)==edit &&
          GetSubMenu(menu,1)==edit,"two pages retain original menu and draw all lights");
    SetActiveWindow(root);
    PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
    PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
    Pump();
    Check(commands==1 && popupIndex==1 && !closes,"business command routed by source ordinal");
    Check(GetMenuItemCount(edit)==8 &&
          SendMessageW(root,WM_MENUCHAR,L'X',LPARAM(GetMenu(root)))==MAKELRESULT(5,MNC_EXECUTE),
          "eight-entry popup is a valid mnemonic target");
    Check(GetMenuItemCount(GetMenu(root))==8 && (GetMenuState(GetMenu(root),7,MF_BYPOSITION)&MF_SEPARATOR) &&
          GetMenuItemID(menu,3)==0,"preserve native trailing separator");
    MENUINFO routing{sizeof(routing),MIM_STYLE};
    routing.dwStyle=MNS_NOTIFYBYPOS;
    Check(SetMenuInfo(menu,&routing) && RemoveMenu(menu,3,MF_BYPOSITION) &&
          InsertMenuW(menu,1,MF_BYPOSITION|MF_SEPARATOR,0,nullptr) && DrawMenuBar(root) &&
          GetSubMenu(GetMenu(root),6)==edit,"move separator between menus and preserve popup identity");
    SendMessageW(root,WM_MENUCOMMAND,5,LPARAM(GetMenu(root)));
    auto reply=SendMessageW(root,WM_MENUCHAR,L'X',LPARAM(GetMenu(root)));
    Check(!tkPositionCount && HIWORD(reply)==MNC_IGNORE && commands==1 && !closes,
          "separator is neither command nor mnemonic target");
    KeyboardLamp(root,2);
    Check(IsZoomed(root),"maximize");
    KeyboardLamp(root,2);
    KeyboardLamp(root,0);
    Check(!IsZoomed(root) && closes==1 && IsWindow(root),"restore and application close veto");
    DestroyWindow(two);
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Inspect(root,true);
    Check(GetParent(list)==one && ListView_GetSelectedCount(list)==1 && IsWindowEnabled(status),
          "page removal, direction and theme preserve list selection and status");
    auto replacement=MakeMenu();
    auto help=GetSubMenu(replacement,2);
    SetMenu(root,replacement);
    DrawMenuBar(root);
    Check(GetSubMenu(GetMenu(root),6)==help && GetSubMenu(menu,2)==edit,"replace menu without moving original commands");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==replacement &&
          GetSubMenu(replacement,2)==help && ListView_GetSelectedCount(list)==1 &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"restore latest bar and intact child page");
    DestroyWindow(root);
    DestroyMenu(menu);
    printf("ATL list checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int ListFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_BAR_CLASSES|ICC_COOL_CLASSES|
                                              ICC_USEREX_CLASSES|ICC_LISTVIEW_CLASSES};
    if (!InitCommonControlsEx(&common)) return 70;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc=Proc;
    wc.hInstance=instance;
    wc.lpszClassName=L"ListWorkspace";
    if (!RegisterClassW(&wc)) return 71;
    auto menu=MakeMenu();
    auto popup=GetSubMenu(menu,1);
    auto root=CreateWindowW(wc.lpszClassName,L"Workspace",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                            CW_USEDEFAULT,CW_USEDEFAULT,860,520,nullptr,menu,instance,nullptr);
    if (!root) return 72;
    auto child=[&](HWND parent,PCWSTR cls,DWORD style=0,UINT id=0) {
        return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|style,0,0,146,32,parent,
                             HMENU(UINT_PTR(id)),instance,nullptr);
    };
    auto tools=child(root,TOOLBARCLASSNAMEW);
    auto pane=[&]() {
        auto panel=child(root,L"STATIC");
        auto band=child(panel,REBARCLASSNAMEW);
        auto editor=child(band,WC_COMBOBOXEXW,CBS_DROPDOWN);
        auto nav=child(band,TOOLBARCLASSNAMEW);
        auto list=child(panel,WC_LISTVIEWW,LVS_REPORT);
        Check(panel && band && editor && nav && list,"create native navigation pane");
        return panel;
    };
    auto one=pane();
    ShowWindow(root,SW_SHOWNORMAL);
    AdapterContextV1 ctx{};
    ctx.adapterId=301;
    ctx.window=root;
    ctx.owner=owner;
    SetPropW(root,RequestProperty,owner);
    // The generic system-caption fallback is independent of list-pane
    // recognition. Check both routes and that probing never edits the menu.
    auto fallbackOnly=[&] {
#ifndef STYLER_TEST_WTL
        if (native_frame::ClassicMenuBody(root,false) || !native_frame::ReservedFrameCandidate(root))
            return false;
#endif
        return !probe(&ctx) && GetMenu(root)==menu && !GetPropW(root,InlineProperty);
    };
    Check(tools && fallbackOnly(),"incomplete pane excluded from list route, native caption retained");
    auto status=child(one,STATUSCLASSNAMEW);
    Check(status && !probe(&ctx),"one pane ready");
    auto two=pane();
    auto status2=child(two,STATUSCLASSNAMEW);
    auto other=child(root,L"BUTTON");
    Check(other && fallbackOnly(),"foreign child excluded from list route, native caption retained");
    DestroyWindow(other);
#ifndef STYLER_TEST_WTL
    Check(native_frame::ClassicMenuBody(root,false),"complete panes recognized by list route");
#endif
    if (!status2 || attach(&ctx)) return 73;
    Inspect(root,false);
    auto bar=GetMenu(root);
    auto list=FindWindowExW(one,nullptr,WC_LISTVIEWW,nullptr);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) && GetSubMenu(bar,5)==popup &&
          GetSubMenu(menu,1)==popup,"two panes retain application menu");
    SetActiveWindow(root);
    PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
    PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
    Pump();
    Check(commands==1 && popupIndex==1 && !closes,"original Edit menu once at index one");
    DestroyWindow(two);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(GetMenu(root)==bar && IsWindowEnabled(tools) && IsWindowEnabled(status) &&
          IsWindowEnabled(list),"pane removal and theme keep toolbar, status, list and title");
    struct { DLGTEMPLATE dialog; WORD menu, cls, title; } data{};
    data.dialog.style=WS_POPUP|WS_OVERLAPPEDWINDOW|DS_CENTER;
    data.dialog.cx=270;
    data.dialog.cy=142;
    auto dialog=CreateDialogIndirectParamW(instance,&data.dialog,root,ModelessProc,0);
    if (!dialog) return 74;
    ctx.window=dialog;
    SetPropW(dialog,RequestProperty,owner);
    SetPropW(dialog,PendingShowProperty,owner);
    auto edit=child(dialog,L"COMBOBOX",CBS_DROPDOWN);
    auto progress=child(dialog,PROGRESS_CLASSW);
    if (!LoadLibraryExW(L"Msftedit.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) return 76;
    auto report=child(dialog,L"RICHEDIT50W",ES_READONLY|ES_MULTILINE|WS_VSCROLL);
    Check(report && SetWindowTextW(report,L"Read-only report"),"rich report in sizing dialog");
    SendMessageW(report,EM_SETSEL,2,9);
    auto custom=child(dialog,L"BUTTON",BS_OWNERDRAW,73);
    Check(custom && probe(&ctx)==ERROR_NOT_SUPPORTED,"owner-drawn popup button excluded");
    DestroyWindow(custom);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(dialog),"popup needs its own action");
    auto action=child(dialog,L"BUTTON",BS_DEFPUSHBUTTON,73);
    SendMessageW(edit,CB_ADDSTRING,0,LPARAM(L"One"));
    SendMessageW(edit,CB_SETCURSEL,0,0);
    SendMessageW(progress,PBM_SETPOS,35,0);
    if (!action || !edit || !progress || attach(&ctx)) return 75;
    RemovePropW(dialog,PendingShowProperty);
    ShowWindow(dialog,SW_SHOWNORMAL);
    Check(GetMenuItemCount(GetMenu(dialog))==4 && PaintedLamps(dialog,{redDot,yellowDot,greenDot}) &&
          GetWindow(dialog,GW_OWNER)==root,"resizable owned dialog with three commands");
    KeyboardLamp(dialog,2);
    Check(IsZoomed(dialog) && !IsZoomed(root),"maximize only the dialog");
    KeyboardLamp(dialog,2);
    KeyboardLamp(dialog,0);
    SendMessageW(action,BM_CLICK,0,0);
    Check(!IsZoomed(dialog) && closeCount==1 && !closes && actionCount==1,"dialog restore, veto and action");
    auto highlight=[&] {
        SendMessageW(dialog,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(dialog)));
    };
    for (bool queued : {false,true}) {
        SendMessageW(dialog,WM_ENTERMENULOOP,0,0);
        highlight();
        if (queued) SendMessageW(dialog,WM_EXITMENULOOP,0,0);
        SendMessageW(edit,CB_SHOWDROPDOWN,TRUE,0);
        Check(SendMessageW(edit,CB_GETDROPPEDSTATE,0,0)!=0,"combo opened during caption selection");
        SendMessageW(edit,CB_SHOWDROPDOWN,FALSE,0);
        if (!queued) {
            highlight();
            SendMessageW(dialog,WM_EXITMENULOOP,0,0);
        }
        SendMessageW(dialog,WM_COMMAND,0xefa0,0);
        Check(closeCount==1 && SendMessageW(edit,CB_GETCURSEL,0,0)==0,
              "dropdown invalidates held and queued close without changing selection");
    }
    static_assert(BN_KILLFOCUS==CBN_DROPDOWN);
    SendMessageW(dialog,WM_ENTERMENULOOP,0,0);
    highlight();
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(73,BN_KILLFOCUS),LPARAM(action));
    SendMessageW(dialog,WM_EXITMENULOOP,0,0);
    SendMessageW(dialog,WM_COMMAND,0xefa0,0);
    Check(closeCount==2,"button focus notification does not impersonate dropdown");
    SetWindowLongW(dialog,GWL_EXSTYLE,GetWindowLongW(dialog,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    SetWindowLongW(dialog,GWL_STYLE,(GetWindowLongW(dialog,GWL_STYLE)|WS_CAPTION)&~WS_MINIMIZEBOX);
    SendMessageW(dialog,WM_THEMECHANGED,0,0);
    const auto dumpControls=[&] {
        auto menu=GetMenu(dialog);
        printf("style=%08lx ex=%08lx count=%d ids=%x,%x,%x,%x yellow=%x\n",
               GetWindowLongW(dialog,GWL_STYLE),GetWindowLongW(dialog,GWL_EXSTYLE),GetMenuItemCount(menu),
               GetMenuItemID(menu,0),GetMenuItemID(menu,1),GetMenuItemID(menu,2),GetMenuItemID(menu,3),
               GetMenuState(menu,0xefa1,MF_BYCOMMAND));
    };
    dumpControls();
    Check(GetMenuItemCount(GetMenu(dialog))==4 && GetMenuItemID(GetMenu(dialog),3)==0xefa0 &&
          GetMenuItemID(GetMenu(dialog),1)==0xefa2 && (GetMenuState(GetMenu(dialog),0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
          PaintedLamps(dialog,{redDot,RGB(150,150,150),greenDot}),"mirrored dialog disables yellow only");
    const auto mirrored=GetMenu(dialog);
    const auto yellow=GetMenuState(mirrored,0xefa1,MF_BYCOMMAND);
    Check(yellow!=UINT(-1) && (yellow&MFS_DISABLED),"yellow disabled before input");
    SetWindowLongW(dialog,GWL_STYLE,GetWindowLongW(dialog,GWL_STYLE)|WS_MINIMIZEBOX);
    Check(GetMenu(dialog)==mirrored && !(GetMenuState(mirrored,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
          PaintedLamps(dialog,{redDot,yellowDot,greenDot}),"restore yellow without theme notification");
    SetWindowLongW(dialog,GWL_STYLE,GetWindowLongW(dialog,GWL_STYLE)&~WS_MINIMIZEBOX);
    dumpControls();
    Check(GetMenu(dialog)==mirrored && (GetMenuState(mirrored,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
          PaintedLamps(dialog,{redDot,RGB(150,150,150),greenDot}),"disable yellow on the same menu");
    Check(SendMessageW(dialog,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(dialog) &&
          (GetWindowLongW(dialog,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          !(GetWindowLongW(dialog,GWL_STYLE)&WS_MINIMIZEBOX) && SendMessageW(edit,CB_GETCURSEL,0,0)==0 &&
          SendMessageW(progress,PBM_GETPOS,0,0)==35 && GetMenu(root)==bar,"restore latest dialog and retain content");
    Check(GetParent(report)==dialog && SendMessageW(report,EM_GETSEL,0,0)==MAKELONG(2,9),
          "rich report retains selection after maximize, mirror and detach");
    DestroyWindow(dialog);
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==menu &&
          GetSubMenu(menu,1)==popup && GetParent(list)==one && GetParent(tools)==root,"restore pane owner");
    DestroyWindow(root);
    printf("native list checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
void NetDialog(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    wc.lpszClassName=L"NetUIHWND";
    if (!RegisterClassW(&wc)) { Check(false,"register NetUI content"); return; }
    constexpr auto style=WS_POPUP|WS_CAPTION|WS_SYSMENU;
    constexpr auto ex=WS_EX_DLGMODALFRAME|WS_EX_CONTEXTHELP;
    for (bool sdm : {false,true}) {
        wc.lpfnWndProc=[](HWND h, UINT msg, WPARAM w, LPARAM l)->LRESULT {
            if (HelpProc(h,msg,w,l)) return 0;
            return Proc(h,msg,w,l);
        };
        wc.lpszClassName=sdm ? L"bosa_sdm_fixture" : L"NUIDialog";
        if (!RegisterClassW(&wc)) { Check(false,"register dialog frame"); return; }
        auto h=CreateWindowExW(ex,wc.lpszClassName,L"Options",style|(sdm ? 0 : WS_THICKFRAME),
                               CW_USEDEFAULT,CW_USEDEFAULT,460,275,sdm ? owner : nullptr,nullptr,wc.hInstance,nullptr);
        AdapterContextV1 ctx{};
        ctx.window=h;
        ctx.owner=owner;
        ctx.adapterId=301;
        SetPropW(h,RequestProperty,owner);
        if (!sdm) Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"wait for NetUI content");
        auto content=CreateWindowW(L"NetUIHWND",L"",WS_CHILD|WS_VISIBLE,0,0,200,90,h,nullptr,wc.hInstance,nullptr);
        auto action=CreateWindowW(L"BUTTON",L"Action",WS_CHILD|WS_VISIBLE,0,0,70,24,h,
                                  HMENU(UINT_PTR(0xefa4)),wc.hInstance,nullptr);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"mixed dialog tree excluded");
        DestroyWindow(sdm ? content : action);
        auto keep=sdm ? action : content;
        const PageBounds original(h);
        Check(!attach(&ctx),"dialog role attach");
        ShowWindow(h,SW_SHOWNORMAL);
        Check(original.retained(h),"modal help frame and body");
        Check(HelpRow(h,false,true) && PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"modal help row");
        if (sdm) {
            const auto old=commands;
            SendMessageW(action,BM_CLICK,0,0);
            Check(commands==old+1,"business command sharing help ID");
            auto library=LoadLibraryW(L"riched20.dll");
            auto field=[&](DWORD visible) {
                return CreateWindowW(L"RichEdit20W",L"",WS_CHILD|visible,0,0,80,24,h,nullptr,wc.hInstance,nullptr);
            };
            auto a=field(WS_VISIBLE), b=field(0), hidden=field(0);
            Check(a && b && hidden,"SDM visible and cached editors");
            auto red=[&] { SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(h))); };
            const auto prior=closes;
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            red();
            ShowWindow(b,SW_SHOWNA);
            red();
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(closes==prior && IsWindowVisible(b),"SDM second field cancels repeated selection");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            red();
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            ShowWindow(b,SW_HIDE);
            ShowWindow(b,SW_SHOWNA);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(closes==prior && IsWindowVisible(a),"SDM editor round trip retires queued close");
            // Some SDM pages are entirely virtual. Switching them changes
            // neither child HWND visibility nor the title menu.
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            red();
            NotifyWinEvent(EVENT_OBJECT_REORDER,h,OBJID_CLIENT,CHILDID_SELF);
            Pump();
            red();
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(closes==prior,"SDM virtual page change cancels repeated selection");
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            red();
            NotifyWinEvent(EVENT_OBJECT_REORDER,action,OBJID_CLIENT,CHILDID_SELF);
            NotifyWinEvent(EVENT_OBJECT_REORDER,h,OBJID_MENU,CHILDID_SELF);
            Pump();
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa0,0);
            Check(closes==prior+1 && HelpRow(h,false,true),"SDM ignores child and menu reorder");
            SelectLamp(h,0xefa0);
            Check(closes==prior+2 && HelpRow(h,false,true),"SDM fresh close veto and help");
            const auto previousHelp=helpCommands;
            SendMessageW(h,WM_ENTERMENULOOP,0,0);
            red();
            SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa4,MF_MOUSESELECT),LPARAM(GetMenu(h)));
            ShowWindow(b,SW_HIDE);
            SendMessageW(h,WM_EXITMENULOOP,0,0);
            SendMessageW(h,WM_COMMAND,0xefa4,0);
            Check(helpCommands==previousHelp+1 && closes==prior+2,"SDM leaving red preserves context help");
            DestroyWindow(hidden);
            DestroyWindow(b);
            DestroyWindow(a);
            if (library) FreeLibrary(library);
        } else {
            SetWindowPos(h,nullptr,0,0,320,260,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            Check(HelpRow(h,false,true),"resized dialog help");
        }
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
              GetParent(keep)==h && IsWindowEnabled(keep) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,
              "return native dialog");
        DestroyWindow(h);
    }
    auto zoom=CreateWindowExW(ex,L"bosa_sdm_fixture",L"Color pages",style|WS_THICKFRAME|WS_MAXIMIZEBOX,
                              CW_USEDEFAULT,CW_USEDEFAULT,460,275,owner,nullptr,wc.hInstance,nullptr);
    AdapterContextV1 ctx{};
    ctx.window=zoom;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(zoom,RequestProperty,owner);
    Check(!attach(&ctx),"zoomable SDM attach");
    ShowWindow(zoom,SW_SHOWNORMAL);
    auto menu=GetMenu(zoom);
    Check(menu && GetMenuItemID(menu,2)==0xefa2 && GetMenuItemID(menu,1)==0xefa1 &&
          (GetMenuState(menu,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
          PaintedLamps(zoom,{redDot,RGB(150,150,150),greenDot}),"SDM retains disabled minimize");
    SelectLamp(zoom,0xefa1);
    Check(!IsIconic(zoom),"SDM gray command inert");
    for (bool wasZoomed : {false,true}) {
        auto green=[&] { SendMessageW(zoom,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(menu)); };
        SendMessageW(zoom,WM_ENTERMENULOOP,0,0);
        green();
        NotifyWinEvent(EVENT_OBJECT_REORDER,zoom,OBJID_CLIENT,CHILDID_SELF);
        Pump();
        green();
        SendMessageW(zoom,WM_EXITMENULOOP,0,0);
        SendMessageW(zoom,WM_COMMAND,0xefa2,0);
        Check(bool(IsZoomed(zoom))==wasZoomed,"SDM virtual page retires stale green");
        SelectLamp(zoom,0xefa2);
        Check(bool(IsZoomed(zoom))!=wasZoomed && GetMenu(zoom)==menu,"fresh SDM green toggles zoom");
    }
    Check(SendMessageW(zoom,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(zoom),
          "return zoomable SDM");
    DestroyWindow(zoom);
}
// Plain surfaces and a table with its own application-managed bar.
int StaticQtDialogFamily(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, LPCWSTR name) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=name;
    wc.lpfnWndProc=[](HWND h,UINT m,WPARAM w,LPARAM l)->LRESULT {
        if (m==WM_GETMINMAXINFO && l) {
            auto result=Proc(h,m,w,l);
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize.x=MulDiv(76,GetDpiForWindow(h),96);
            return result;
        }
        if (m==WM_NCCALCSIZE && GetPropW(h,L"OwnFrame")) return 0;
        return Proc(h,m,w,l);
    };
    if (!RegisterClassW(&wc)) return 62;
    HWND main{};
    for (bool owned : {false,true}) {
        const DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|WS_CLIPSIBLINGS|
            (owned ? 0 : WS_THICKFRAME);
        auto h=CreateWindowW(wc.lpszClassName,L"Wizard",style,20,20,550,350,main,nullptr,wc.hInstance,nullptr);
        if (!h) return 63;
        if (!owned) main=h;
        AdapterContextV1 ctx{};
        ctx.window=h;
        ctx.owner=owner;
        ctx.adapterId=301;
        SetPropW(h,RequestProperty,owner);
        SetPropW(h,PendingShowProperty,owner);
        SetWindowLongW(h,GWL_STYLE,style|WS_MINIMIZEBOX);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"different controls excluded");
        SetWindowLongW(h,GWL_STYLE,style);
        auto child=CreateWindowW(L"STATIC",nullptr,WS_CHILD,0,0,2,2,h,nullptr,wc.hInstance,nullptr);
        Check(child && probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"embedded renderer excluded");
        if (child) DestroyWindow(child);
        SetPropW(h,L"OwnFrame",h);
        Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"client caption excluded");
        RemovePropW(h,L"OwnFrame");
        Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(h),"static dialog pre-show");
        ShowWindow(h,SW_SHOW);
        auto ready=[&](int red) {
            auto menu=GetMenu(h);
            RECT lamp{},label{};
            return GetMenuItemCount(menu)==4 && GetMenuItemID(menu,red)==0xefa0 &&
                (GetMenuState(menu,0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
                (GetMenuState(menu,0xefa2,MF_BYCOMMAND)&MFS_DISABLED) &&
                GetMenuItemRect(h,menu,red,&lamp) && GetMenuItemRect(h,menu,3-red,&label) &&
                lamp.right<=label.left && lamp.top==label.top &&
                (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
        };
        Check(ready(0) && PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"wizard slots at physical left");
        SelectLamp(h,0xefa1);
        SelectLamp(h,0xefa2);
        Check(!IsIconic(h) && !IsZoomed(h),"wizard placeholders are inert");
        auto originalBody=[&]() {
            RECT bounds{},trim{},lamp{};
            POINT body{};
            if (!GetWindowRect(h,&bounds) || !ClientToScreen(h,&body) ||
                !AdjustWindowRectExForDpi(&trim,style,FALSE,GetWindowLongW(h,GWL_EXSTYLE),GetDpiForWindow(h)) ||
                !GetMenuItemRect(h,GetMenu(h),0,&lamp) || body.y!=bounds.top-trim.top) return false;
            return body.y>lamp.bottom && SendMessageW(h,WM_NCHITTEST,0,
                MAKELPARAM((bounds.left+bounds.right)/2,body.y-1))==HTCAPTION;
        };
        Check(originalBody(),"original client top and drag below Qt row");
        RECT initial{};
        GetWindowRect(h,&initial);
        constexpr UINT flags=SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER;
        const int narrow=MulDiv(88,GetDpiForWindow(h),96);
        RECT compact{};
        Check(SetWindowPos(h,nullptr,0,0,narrow,350,flags) && GetClientRect(h,&compact) &&
              compact.right>0 && compact.right<MulDiv(100,GetDpiForWindow(h),96),"wizard actually shrank");
        printf("wizard owned=%d client=%ld items=%d\n",owned,compact.right,GetMenuItemCount(GetMenu(h)));
        Check(GetMenuItemCount(GetMenu(h))==2 && GetMenuItemID(GetMenu(h),0)==0xefa0 &&
              PaintedLamps(h,{redDot}) && originalBody(),"compact wizard row");
        SetWindowPos(h,nullptr,0,0,initial.right-initial.left,initial.bottom-initial.top,flags);
        Check(ready(0) && originalBody(),"restore wizard slots without moving body");
        auto row=GetMenu(h);
        SetWindowTextW(h,L"Next page");
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(ready(0) && row==GetMenu(h),"same title after page and theme change");
        auto ex=GetWindowLongW(h,GWL_EXSTYLE);
        SetWindowLongW(h,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        Check(ready(3) && PaintedLamps(h,{redDot,RGB(150,150,150),RGB(150,150,150)}),"mirrored wizard slots");
        SetWindowLongW(h,GWL_EXSTYLE,ex);
        auto saved=GetWindowLongW(h,GWL_STYLE);
        SetWindowLongW(h,GWL_STYLE,saved&~(WS_CAPTION|WS_THICKFRAME));
        Check(!GetMenu(h),"fullscreen");
        SetWindowLongW(h,GWL_STYLE,saved);
        Check(ready(0) && originalBody(),"restore from cached style");
        auto old=closes;
        KeyboardLamp(h,0);
        Check(closes==old+1 && IsWindow(h),"original close veto");
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
            (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"original caption restored");
        if (owned) DestroyWindow(h);
    }
    DestroyWindow(main);

    // Adopt a real three-command caption without changing the Qt client.
    const DWORD style=WS_POPUP|WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
    auto h=CreateWindowW(name,L"Qt main",style,30,30,710,420,nullptr,nullptr,wc.hInstance,nullptr);
    if (!h) return 64;
    AdapterContextV1 ctx{};
    ctx.window=h;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(h,RequestProperty,owner);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"wait for Qt main show");
    ShowWindow(h,SW_SHOW);
    Pump();
    auto child=CreateWindowW(L"STATIC",nullptr,WS_CHILD,0,0,2,2,h,nullptr,wc.hInstance,nullptr);
    Check(child && probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"Qt main embedded surface excluded");
    if (child) DestroyWindow(child);
    auto source=CreateMenu();
    Check(source && AppendMenuW(source,MF_STRING,123,L"File") && SetMenu(h,source) &&
          probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(h)==source,"Qt main application menu excluded");
    SetMenu(h,nullptr);
    DestroyMenu(source);
    SetPropW(h,L"OwnFrame",h);
    Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"Qt main client-drawn caption excluded");
    RemovePropW(h,L"OwnFrame");
    auto client=[](HWND w) {
        RECT r{};
        GetClientRect(w,&r);
        MapWindowPoints(w,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    const auto before=client(h);
    const auto original=GetWindowLongW(h,GWL_STYLE);
    Check(!probe(&ctx) && !attach(&ctx),"Qt main stock caption");
    Pump();
    auto ready=[&]() {
        auto menu=GetMenu(h);
        RECT lamp{},bounds{},label{};
        const auto area=client(h);
        return EqualRect(&area,&before) && GetWindowRect(h,&bounds) &&
            GetMenuItemCount(menu)==4 && GetMenuItemID(menu,0)==0xefa0 &&
            GetMenuItemRect(h,menu,0,&lamp) && GetMenuItemRect(h,menu,3,&label) &&
            lamp.left>=bounds.left && lamp.left-bounds.left<MulDiv(32,GetDpiForWindow(h),96) &&
            lamp.top==label.top && lamp.right<=label.left && lamp.bottom<=area.top &&
            (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER &&
            PaintedLamps(h,{redDot,yellowDot,greenDot});
    };
    Check(ready(),"Qt main left lights and original client area");
    SelectLamp(h,0xefa2);
    Pump();
    Check(IsZoomed(h) && GetMenu(h),"Qt main maximize");
    SelectLamp(h,0xefa2);
    Pump();
    Check(!IsZoomed(h) && ready(),"Qt main restore");
    const auto old=closes;
    KeyboardLamp(h,0);
    Check(closes==old+1 && IsWindow(h),"Qt main close veto");
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
          !GetMenu(h) && GetWindowLongW(h,GWL_STYLE)==original,"Qt main original caption restored");
    const auto after=client(h);
    Check(EqualRect(&before,&after),"Qt main client area restored");
    DestroyWindow(h);
    UnregisterClassW(name,wc.hInstance);
    return 0;
}

int StaticQtDialogs(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    for (auto name : {L"Qt51514QWindowIcon",L"Qt693QWindowIcon"})
        if (int error=StaticQtDialogFamily(probe,attach,owner,name)) return error;
    printf("static Qt dialog checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

int EditorFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool logViews=false) {
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_BAR_CLASSES};
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    wc.lpszClassName=L"MultilineFixture";
    if (!InitCommonControlsEx(&common) || !RegisterClassW(&wc)) return 70;
    auto menu=MakeMenu(), popup=GetSubMenu(menu,1);
    const DWORD extended=logViews ? WS_EX_APPWINDOW | WS_EX_TOPMOST : WS_EX_ACCEPTFILES;
    auto root=CreateWindowExW(extended,wc.lpszClassName,L"Text",
        WS_OVERLAPPEDWINDOW|(logViews ? WS_CLIPSIBLINGS : WS_CLIPCHILDREN),
        CW_USEDEFAULT,CW_USEDEFAULT,560,360,nullptr,menu,wc.hInstance,nullptr);
    if (!root) return 71;
    auto status=CreateWindowW(STATUSCLASSNAMEW,L"",WS_CHILD|WS_VISIBLE,0,0,0,0,root,HMENU(61),wc.hInstance,nullptr);
    auto makeEdit=[&](DWORD flags) {
        return CreateWindowW(L"Edit",L"sample",WS_CHILD|WS_VISIBLE|WS_VSCROLL|flags,
                             0,0,250,120,root,HMENU(62),wc.hInstance,nullptr);
    };
    AdapterContextV1 ctx{};
    ctx.window=root;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    auto edit=makeEdit(0);
    Check(edit && status && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude single line edit");
    DestroyWindow(edit);
    edit=makeEdit(ES_MULTILINE|WS_HSCROLL);
    auto extra=CreateWindowW(L"Button",L"",WS_CHILD,0,0,80,30,root,nullptr,wc.hInstance,nullptr);
    Check(extra && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude extra panes");
    DestroyWindow(extra);
    HWND list=nullptr;
    if (logViews) {
        auto makeList=[&](DWORD flags) {
            return CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTBOXW, L"",
                WS_CHILD|WS_VISIBLE|WS_HSCROLL|WS_VSCROLL|LBS_NOTIFY|LBS_HASSTRINGS|flags,
                0,0,250,120,root,HMENU(63),wc.hInstance,nullptr);
        };
        list=makeList(LBS_OWNERDRAWFIXED|LBS_EXTENDEDSEL);
        Check(list && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude owner-drawn list");
        DestroyWindow(list);
        list=makeList(LBS_EXTENDEDSEL|LBS_USETABSTOPS|LBS_NOINTEGRALHEIGHT|LBS_DISABLENOSCROLL);
        if(!list) return 73;
        for(auto line : {L"First",L"Second",L"Third"})
            SendMessageW(list,LB_ADDSTRING,0,LPARAM(line));
        SendMessageW(list,LB_SETSEL,TRUE,1);
        ShowWindow(edit,SW_HIDE);
    }
    SendMessageW(edit,EM_SETSEL,1,4);
    if (!edit || probe(&ctx) || attach(&ctx)) return 72;
    RemovePropW(root,PendingShowProperty);
    RemovePropW(root,RequestProperty);
    auto bar=GetMenu(root);
    Check(!IsWindowVisible(root) && GetMenuItemCount(bar)==7 && GetSubMenu(bar,5)==popup &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"editor ready before show");
    ShowWindow(root,SW_SHOWNORMAL);
    Inspect(root,false);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}) &&
          SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4),"paint and preserve selection");
    if(logViews) {
        Check(IsWindowVisible(list) && !IsWindowVisible(edit) && SendMessageW(list,LB_GETSEL,1,0)==1,
              "list and selection retained at first show");
        ShowWindow(list,SW_HIDE);
        ShowWindow(edit,SW_SHOWNOACTIVATE);
        SendMessageW(root,WM_THEMECHANGED,0,0);
        Check(GetMenu(root)==bar && GetSubMenu(bar,5)==popup && !IsWindowVisible(list) &&
              IsWindowVisible(edit) && SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(1,4),
              "switch to multiline view and retain original menu");
    }
    ShowWindow(status,SW_HIDE);
    DestroyWindow(edit);
    edit=makeEdit(ES_MULTILINE|(logViews ? WS_HSCROLL|ES_WANTRETURN : 0));
    SendMessageW(edit,EM_SETSEL,2,5);
    SetWindowTextW(root,L"Wrapped");
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(edit && GetMenu(root)==bar && !IsWindowVisible(status) && GetDlgItem(root,62)==edit,
          "wrap replaces edit without replacing lamps");
    ShowWindow(status,SW_SHOWNOACTIVATE);
    if(logViews) {
        ShowWindow(edit,SW_HIDE);
        ShowWindow(list,SW_SHOWNOACTIVATE);
        Check(GetMenu(root)==bar && SendMessageW(list,LB_GETSEL,1,0)==1 && IsWindowVisible(list),
              "return to the original selected list");
    }
    const auto ex=GetWindowLongW(root,GWL_EXSTYLE);
    SetWindowLongW(root,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    Inspect(root,true);
    SetWindowLongW(root,GWL_EXSTYLE,ex);
    KeyboardFirst(root);
    int before=commands;
    PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
    PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
    Pump();
    Check(commands==before+1 && popupIndex==1 && initializedMenu==menu,"edit popup action");
    before=closes;
    KeyboardLamp(root,0);
    Check(closes==before+1 && IsWindow(root),"unsaved changes can veto close");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==menu &&
          GetSubMenu(menu,1)==popup && IsWindowVisible(status) && (GetWindowLongW(root,GWL_EXSTYLE)&extended)==extended &&
          SendMessageW(edit,EM_GETSEL,0,0)==MAKELONG(2,5) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"return editor and current selection");
    DestroyWindow(root);
    if (!logViews) for (bool withMenu : {false, true}) {
        menu = withMenu ? MakeMenu() : nullptr;
        root = CreateWindowW(wc.lpszClassName, L"Compact editor",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | (withMenu ? WS_HSCROLL | WS_VSCROLL : 0),
                             CW_USEDEFAULT, CW_USEDEFAULT, 560, 360, nullptr, menu, wc.hInstance, nullptr);
        if (!root) return 74;
        ctx.window = root;
        SetPropW(root, RequestProperty, owner);
        SetPropW(root, PendingShowProperty, owner);
        edit = makeEdit(0);
        Check(edit && probe(&ctx) == ERROR_NOT_SUPPORTED, "single input is not a compact editor");
        DestroyWindow(edit);
        edit = makeEdit(ES_MULTILINE | ES_AUTOVSCROLL);
        ShowWindow(edit, SW_HIDE);
        Check(edit && probe(&ctx) == ERROR_NOT_SUPPORTED, "hidden edit cannot claim the frame");
        ShowWindow(edit, SW_SHOWNOACTIVATE);
        SendMessageW(edit, EM_SETSEL, 1, 4);
        if (!edit || probe(&ctx) || attach(&ctx)) return 75;
        RemovePropW(root, PendingShowProperty);
        RemovePropW(root, RequestProperty);
        auto metric = [&](Metric key) { return SendMessageW(root, DiagnosticMessage(), WPARAM(key), 0); };
        Check(!IsWindowVisible(root) && metric(Metric::Refreshes) == 1 && !metric(Metric::CaptionPaints),
              "one hidden frame commit without drawing");
        ShowWindow(root, SW_SHOWNORMAL);
        UpdateWindow(root);
        Check(metric(Metric::CaptionPaints) > 0 && !metric(Metric::InlineOriginalButtonsVisible) &&
              !metric(Metric::InlineOriginalButtonsEnabled), "first show paints the replacement caption");
        Check(PaintedLamps(root, {redDot, yellowDot, greenDot}), "compact editor lamp colors");
        if (withMenu) Inspect(root, false);
        else Check(GetMenuItemCount(GetMenu(root)) == 4, "no second row without a business menu");
        Check(SendMessageW(root, DetachMessage(), WPARAM(owner), 0) == Acknowledged && GetMenu(root) == menu &&
              GetDlgItem(root, 62) == edit && SendMessageW(edit, EM_GETSEL, 0, 0) == MAKELONG(1, 4) &&
              (GetWindowLongW(root, GWL_STYLE) & WS_CAPTION) == WS_CAPTION, "compact editor restores in place");
        DestroyWindow(root);
    }
    printf("editor checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

static LONG NativeBodyTop(HWND h) {
    RECT r{};
    POINT p{};
    return GetWindowRect(h,&r) && ClientToScreen(h,&p) ? p.y-r.top : -1;
}
int DialogPageFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool keypad=false) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=Proc;
    wc.lpszClassName=keypad ? L"CommandPaletteFixture" : L"PageContainerFixture";
    if (keypad) {
        wc.cbWndExtra=DLGWINDOWEXTRA;
        wc.lpfnWndProc=DefDlgProcW;
    }
    if (!RegisterClassW(&wc)) return 67;
    auto business=MakeMenu(), edit=GetSubMenu(business,1);
    auto root=CreateWindowExW(keypad ? WS_EX_CONTROLPARENT : 0,wc.lpszClassName,L"Pages",
        WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|(keypad ? DS_SETFONT|DS_3DLOOK : 0),
        CW_USEDEFAULT,CW_USEDEFAULT,480,330,nullptr,business,wc.hInstance,nullptr);
    auto child=[&](HWND parent,LPCWSTR name,int y) {
        return CreateWindowW(name,L"",WS_CHILD|WS_VISIBLE,0,y,160,60,parent,nullptr,wc.hInstance,nullptr);
    };
    if (!root) return 68;
    HWND body{}, actions{}, button{}, field{};
    if (keypad) {
        static const DLGPROC handler=[](HWND, UINT m, WPARAM w, LPARAM l) -> INT_PTR {
            if (m==WM_CLOSE) { ++closes; return TRUE; }
            if (m==WM_COMMAND && l && HIWORD(w)==BN_CLICKED) { ++commands; return TRUE; }
            if (m==WM_INITMENUPOPUP) popupIndex=LOWORD(l);
            return FALSE;
        };
        SetWindowLongPtrW(root,DWLP_DLGPROC,LONG_PTR(handler));
        field=CreateWindowW(L"ComboBox",L"",WS_VISIBLE|WS_CHILD|CBS_DROPDOWN,0,0,180,120,
                            root,HMENU(21),wc.hInstance,nullptr);
        button=child(root,L"Button",45);
        if (!field || !button || !child(root,L"Static",110)) return 68;
    } else {
        body=child(root,wc.lpszClassName,0);
        auto display=child(body,L"#32770",0);
        actions=child(body,L"#32770",30);
        if (!body || !display || !actions || !child(display,L"Static",0)) return 68;
    }
    AdapterContextV1 ctx{};
    ctx.window=root;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==business,"unfinished pages untouched");
    if (keypad) {
        auto key=CreateWindowW(L"Button",L"Key",WS_CHILD|WS_VISIBLE|BS_MULTILINE,190,45,90,60,
                               root,HMENU(22),wc.hInstance,nullptr);
        if (!key) return 68;
        auto unknown=child(root,L"Edit",160);
        Check(unknown && probe(&ctx)==ERROR_NOT_SUPPORTED,"unrelated editor excluded");
        DestroyWindow(unknown);
    } else if (!child(actions,L"Button",0)) return 69;
    const auto top=NativeBodyTop(root);
    TITLEBARINFOEX oldRoles{sizeof(oldRoles)};
    SendMessageW(root,WM_GETTITLEBARINFOEX,0,LPARAM(&oldRoles));
    const bool placeholder=(oldRoles.rgstate[3]&STATE_SYSTEM_UNAVAILABLE) &&
        !(oldRoles.rgstate[3]&STATE_SYSTEM_INVISIBLE) && !IsRectEmpty(&oldRoles.rgrect[3]);
    if (probe(&ctx) || attach(&ctx)) return 69;
    RemovePropW(root,PendingShowProperty);
    RemovePropW(root,RequestProperty);
    auto bar=GetMenu(root);
    Check(!IsWindowVisible(root) && GetMenuItemCount(bar)==6+int(placeholder) &&
          GetSubMenu(bar,4+int(placeholder))==edit &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"two enabled commands before show");
    ShowWindow(root,SW_SHOWNORMAL);
    auto left=[&](int index) {
        RECT red{},yellow{},frame{};
        const int second=index ? index-1 : 1;
        return GetMenu(root)==bar && GetMenuItemID(bar,index)==0xefa0 && GetMenuItemID(bar,second)==0xefa1 &&
            GetWindowRect(root,&frame) && GetMenuItemRect(root,bar,index,&red) &&
            GetMenuItemRect(root,bar,second,&yellow) &&
            red.right<=yellow.left && red.left>=frame.left &&
            red.left-frame.left<=GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(root));
    };
    printf("fixed page top %ld -> %ld, old zoom placeholder=%d\n",top,NativeBodyTop(root),placeholder);
    Check(top>0 && top==NativeBodyTop(root),"fixed page keeps original body origin");
    Check(left(0) && (placeholder ? PaintedLamps(root,{redDot,yellowDot,RGB(150,150,150)}) :
                                   PaintedLamps(root,{redDot,yellowDot})),"fixed frame left edge");
    if (placeholder) {
        Check(GetMenuItemID(bar,2)==0xefa2 && (GetMenuState(bar,2,MF_BYPOSITION)&MFS_DISABLED),
              "measured zoom remains disabled");
        KeyboardLamp(root,2);
        Check(!IsZoomed(root) && !IsIconic(root),"placeholder has no action");
    }
    KeyboardFirst(root);
    if (keypad) {
        SetWindowTextW(field,L"sample");
        const auto clicks=commands;
        SendMessageW(button,BM_CLICK,0,0);
        SendMessageW(GetDlgItem(root,22),BM_CLICK,0,0);
        Check(commands==clicks+2,"both button styles retain command callbacks");
        EnableWindow(root,FALSE);
        EnableWindow(root,TRUE);
        Check(GetMenu(root)==bar && IsWindowEnabled(button),"owner resumes after modal dialog");
    } else {
        DestroyWindow(actions);
        actions=child(body,L"#32770",30);
        button=child(actions,L"Button",0);
    }
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(left(0) && IsWindowVisible(button) && GetParent(button)==(keypad ? root : actions),"page replacement and theme");
    const auto ex=GetWindowLongW(root,GWL_EXSTYLE);
    SetWindowLongW(root,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    Check(left(2+int(placeholder)),"mirrored fixed frame");
    SetWindowLongW(root,GWL_EXSTYLE,ex);
    KeyboardLamp(root,1);
    Check(IsIconic(root),"minimize fixed frame");
    ShowWindow(root,SW_RESTORE);
    int before=closes;
    KeyboardLamp(root,0);
    Check(!IsIconic(root) && closes==before+1 && left(0),"restore and veto close");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==business &&
          GetSubMenu(business,1)==edit && IsWindowVisible(button) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"return current pages and original menu");
    if (keypad) Check(GetWindowTextLengthW(field)==6,"typed content retained");
    DestroyWindow(root);
    printf("%s checks=%d failures=%d\n",keypad ? "keypad" : "dialog pages",checks,failures);
    return failures ? 1 : 0;
}

// Composition-only native caption. The client deliberately ignores
// frame-only changes so an incorrect title inset cannot hide behind relayout.
// The optional WTL 9.1 fixture uses C++17. Keep the C++20
// native_frame probes in the normal Win32MenuFrameTests target.
#ifndef STYLER_TEST_WTL
int CompositionSite(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool island = false) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    const auto bridge = island ? L"Windows.UI.Composition.DesktopWindowContentBridge" :
                                 L"Microsoft.UI.Content.DesktopChildSiteBridge";
    const auto source = island ? L"Windows.UI.Core.CoreWindow" : L"InputNonClientPointerSource";
    for (auto kind : {bridge, source}) {
        wc.lpszClassName = kind;
        if (!RegisterClassW(&wc))
            return 92;
    }
    wc.lpszClassName = L"NativeSiteTestFrame";
    wc.lpfnWndProc = Proc;
    if (!RegisterClassW(&wc))
        return 93;
    auto h = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, wc.lpszClassName, L"Site",
                             WS_OVERLAPPEDWINDOW | (island ? WS_CLIPCHILDREN : WS_CLIPSIBLINGS | 0xc000), 40, 40, 660, 420,
                             nullptr, nullptr, wc.hInstance, nullptr);
    RECT body{};
    if (!h || !GetClientRect(h, &body))
        return 94;
    auto site = CreateWindowW(bridge, L"", WS_CHILD | WS_VISIBLE, 0, 0, body.right, body.bottom - 8,
                              h, nullptr, wc.hInstance, nullptr);
    auto input = CreateWindowW(source, L"", WS_CHILD, 0, 0, 1, 1, h, nullptr, wc.hInstance, nullptr);
    if (!site || !input)
        return 95;
    ShowWindow(h, SW_SHOWNORMAL);
    Pump();
    Check(!native_frame::ReservedFrameCandidate(h), "reject partial composition area");
    SetWindowPos(site, nullptr, 0, 0, body.right, body.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(input, SW_SHOWNA);
    Check(!native_frame::ReservedFrameCandidate(h), "reject a visible nonclient input owner");
    ShowWindow(input, SW_HIDE);
    if (island) {
        auto overlay = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, body.right, 40,
                                     h, nullptr, wc.hInstance, nullptr);
        Check(overlay && !native_frame::ReservedFrameCandidate(h), "reject a separate caption surface");
        DestroyWindow(overlay);
    }
    auto matches = [&] {
        RECT r{}, b{};
        POINT o{};
        return ClientToScreen(h, &o) && GetClientRect(h, &r) && GetWindowRect(site, &b) &&
               o.x == b.left && o.y == b.top && o.x + r.right == b.right && o.y + r.bottom == b.bottom;
    };
    auto mirror = [&]() -> HWND {
        for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"STATIC", nullptr));) {
            constexpr DWORD mask = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
            if (GetWindow(w, GW_OWNER) == h && (GetWindowLongW(w, GWL_EXSTYLE) & mask) == mask)
                return w;
        }
        return nullptr;
    };
    AdapterContextV1 ctx{};
    ctx.window = h;
    ctx.owner = owner;
    ctx.adapterId = 301;
    SetPropW(h, RequestProperty, owner);
    Check(native_frame::ReservedFrameCandidate(h) && matches(), "single site matches original client");
    Check(!probe(&ctx) && !attach(&ctx), "composition-only attach");
    RemovePropW(h, RequestProperty);
    Pump();
    auto image = mirror();
    auto ready = [&] {
        RECT row{}, item{};
        POINT pt{};
        auto menu = GetMenu(h);
        if (!image || !IsWindowVisible(image) || !GetWindowRect(image, &row) || !ClientToScreen(h, &pt) ||
            row.bottom != pt.y || row.left != pt.x || GetMenuItemCount(menu) != 4)
            return false;
        RECT visible{};
        if (FAILED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible)))) return false;
        // The red item also owns the leading inset. Its ink belongs at
        // 18 DIP from the visible edge, not at the center of that item.
        const int dpi=GetDpiForWindow(h);
        for (int i = 0; i < 3; ++i) {
            if (!GetMenuItemRect(h, menu, i, &item) || item.top != row.top) return false;
            const auto x=SendMessageW(h, DiagnosticMessage(), WPARAM(Metric::ButtonCenterX), i);
            const auto y=SendMessageW(h, DiagnosticMessage(), WPARAM(Metric::ButtonCenterY), i);
            const auto expected=visible.left + MulDiv(8,dpi,96) + i*MulDiv(20,dpi,96) + MulDiv(20,dpi,96)/2;
            printf("site lamp %d: center=%ld expected=%ld slot=%ld..%ld\n",i,LONG(x),expected,item.left,item.right);
            if (x!=expected || !PtInRect(&item,POINT{LONG(x),LONG(y)}) ||
                SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(x,y))!=HTMENU) return false;
        }
        return true;
    };
    Check(ready() && matches(), "mirror uses existing menu and original client inset");
    if (image) {
        SelectLamp(h, 0xefa2);
        Pump();
        Check(IsZoomed(h) && ready(), "maximized native layout probe is independent of mirror inset");
        SelectLamp(h, 0xefa2);
        Pump();
        Check(!IsZoomed(h) && ready() && matches(), "restore original frame with site");
        SelectLamp(h, 0xefa1);
        Pump();
        Check(IsIconic(h) && !IsWindowVisible(image), "minimize hides the image");
        ShowWindow(h, SW_RESTORE);
        Pump();
        Check(ready() && matches(), "restored image and original client");
        Check(SendMessageW(h, DetachMessage(), WPARAM(owner), 0) == Acknowledged &&
              !GetMenu(h) && !mirror() && matches() && !GetPropW(h, OwnerLeaseProperty), "complete site rollback");
    }
    DestroyWindow(h);
    printf("composition-site checks=%d failures=%d\n", checks, failures);
    return failures ? 96 : 0;
}
int ReservedFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"IndependentDocumentFixture";
    wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        if (m == WM_NCCALCSIZE && GetPropW(h,L"CustomBody")) return 0;
        if (m == WM_NCHITTEST && GetPropW(h,L"CustomHit")) return HTCLIENT;
        return Proc(h,m,w,l);
    };
    if (!RegisterClassW(&wc)) return 93;
    auto h=CreateWindowW(wc.lpszClassName,L"Document",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        40,40,680,390,nullptr,nullptr,wc.hInstance,nullptr);
    auto action=CreateWindowW(L"BUTTON",L"Export",WS_VISIBLE|WS_CHILD,0,0,95,28,h,HMENU(52),wc.hInstance,nullptr);
    if (!h || !action) return 94;
    AdapterContextV1 ctx{};
    ctx.window=h; ctx.owner=owner; ctx.adapterId=301;
    SetPropW(h,RequestProperty,owner);
    ShowWindow(h,SW_SHOWNORMAL);
    Pump();
    auto style=GetWindowLongW(h,GWL_STYLE);
    TITLEBARINFOEX before{sizeof(before)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&before));
    SetPropW(h,L"CustomHit",h);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(h),"custom input declined");
    RemovePropW(h,L"CustomHit");
    SetPropW(h,L"CustomBody",h);
    Check(attach(&ctx)==ERROR_NOT_SUPPORTED && !GetPropW(h,OwnerLeaseProperty) && !GetMenu(h) &&
          style==GetWindowLongW(h,GWL_STYLE),"custom layout rollback");
    RemovePropW(h,L"CustomBody");
    auto result=probe(&ctx);
    if (!result) result=attach(&ctx);
    if (result) {
        printf("declined %lu, prefilter %d, title %ld..%ld\n",result,native_frame::ReservedFrameCandidate(h),
               before.rcTitleBar.top,before.rcTitleBar.bottom);
        for (int i : {2,3,5}) {
            auto r=before.rgrect[i];
            printf("button %d state %lx rect %ld %ld %ld %ld hit %lld\n",i,before.rgstate[i],r.left,r.top,r.right,r.bottom,
                   (long long)SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2)));
        }
        DestroyWindow(h);
        return 95;
    }
    RemovePropW(h,RequestProperty);
    auto ready=[&] {
        auto bar=GetMenu(h);
        RECT red{},green{},outer{},label{};
        return GetMenuItemCount(bar)==4 && GetMenuItemID(bar,0)==0xefa0 &&
            GetWindowRect(h,&outer) && GetMenuItemRect(h,bar,0,&red) && GetMenuItemRect(h,bar,2,&green) &&
            GetMenuItemRect(h,bar,3,&label) && red.left>=outer.left && red.right<=green.left &&
            red.left-outer.left<=GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(h)) &&
            red.top==green.top && green.right<=label.left &&
            SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(label.left+4,label.top+4))==HTCAPTION;
    };
    Check(ready() && PaintedLamps(h,{redDot,yellowDot,greenDot}),"three leading lights and drag region");
    TITLEBARINFOEX retired{sizeof(retired)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&retired));
    for(int i : {2,3,5}) {
        auto r=before.rgrect[i];
        auto hit=SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2));
        Check(IsRectEmpty(&retired.rgrect[i]) && (retired.rgstate[i]&0x8001)==0x8001 &&
              hit!=HTMINBUTTON && hit!=HTMAXBUTTON && hit!=HTCLOSE,"old button unavailable");
    }
    SetWindowPos(h,nullptr,0,0,820,460,SWP_NOMOVE|SWP_NOZORDER);
    Check(ready() && IsWindowEnabled(action) && IsWindowVisible(action) && GetParent(action)==h,"resize keeps business child");
    SelectLamp(h,0xefa2); Pump();
    Check(IsZoomed(h) && ready(),"maximize");
    SelectLamp(h,0xefa2); Pump();
    Check(!IsZoomed(h) && ready(),"restore");
    SelectLamp(h,0xefa1); Pump();
    Check(IsIconic(h),"minimize");
    ShowWindow(h,SW_RESTORE); Pump();
    auto old=closes;
    SelectLamp(h,0xefa0); Pump();
    Check(closes==old+1 && IsWindow(h),"close veto");
    Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(h) &&
          style==GetWindowLongW(h,GWL_STYLE) && !GetPropW(h,OwnerLeaseProperty),"restore original frame");
    HMENU source = CreateMenu(), file = CreatePopupMenu();
    // Some toolkits attach an empty menu before constructing any actions.
    // Its handle belongs to the application but occupies no vertical space.
    SetMenu(h, source);
    Pump();
    const auto bareBody = NativeBodyTop(h);
    SetPropW(h, RequestProperty, owner);
    Check(!probe(&ctx) && !attach(&ctx), "attach with empty native menu");
    RemovePropW(h, RequestProperty);
    Pump();
    Check(bareBody > 0 && NativeBodyTop(h) == bareBody && GetMenu(h) != source &&
          GetMenuItemCount(source) == 0, "empty menu does not shift content");
    Check(SendMessageW(h, DetachMessage(), WPARAM(owner), 0) == Acknowledged &&
          GetMenu(h) == source && NativeBodyTop(h) == bareBody, "restore empty menu");
    AppendMenuW(file, MF_STRING, 42, L"&Export");
    AppendMenuW(source, MF_POPUP, UINT_PTR(file), L"&File");
    AppendMenuW(source, MF_STRING, 0xefa1, L"Collision");
    SetMenu(h, source);
    SetPropW(h, RequestProperty, owner);
    Check(probe(&ctx) == ERROR_NOT_SUPPORTED && GetMenu(h) == source, "reserved ID leaves business row alone");
    RemoveMenu(source, 1, MF_BYPOSITION);
    DrawMenuBar(h);
    Pump();
    const auto menuBody=NativeBodyTop(h);
    Check(!probe(&ctx) && !attach(&ctx), "system caption with native menu");
    Check(menuBody>0 && menuBody==NativeBodyTop(h),"fallback native menu keeps original body top");
    RemovePropW(h, RequestProperty);
    auto combined = GetMenu(h);
    RECT business{}, lamp{};
    Check(combined != source && GetMenuItemCount(combined) == 5 && GetSubMenu(combined, 4) == file &&
          GetMenuItemID(file, 0) == 42 && GetMenuItemRect(h, combined, 0, &lamp) &&
          GetMenuItemRect(h, combined, 4, &business) && business.top >= lamp.bottom &&
          GetMenuItemCount(source) == 1 && GetSubMenu(source, 0) == file, "popup and original ordinal preserved");
    Check(SendMessageW(h, DetachMessage(), WPARAM(owner), 0) == Acknowledged && GetMenu(h) == source &&
          GetSubMenu(source, 0) == file && IsMenu(file) && style == GetWindowLongW(h, GWL_STYLE),
          "restore original menu ownership");
    DestroyWindow(h);
    // An unaware peer seen by a per-monitor controller, and a decorated
    // popup with an independent child layout, share the same stock row.
    auto canvas=wc;
    canvas.lpszClassName=L"IndependentRenderFixture";
    canvas.style=CS_HREDRAW|CS_VREDRAW|CS_OWNDC;
    if (!RegisterClassW(&canvas)) return 98;
    auto aligned=canvas;
    aligned.lpszClassName=L"AlignedRenderFixture";
    aligned.style=CS_BYTEALIGNCLIENT|CS_OWNDC;
    if (!RegisterClassW(&aligned)) return 98;
    for (int shape : {0,1,2,3}) {
        const bool shell=shape==1 || shape==2;
        const auto caller=GetThreadDpiAwarenessContext();
        if (shape==0) SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
        const DWORD flags=WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | (shell ? WS_POPUP : 0);
        auto sample=CreateWindowExW(shape==2 ? 0 : shell ? WS_EX_NOINHERITLAYOUT : WS_EX_ACCEPTFILES,
            shape==2 ? canvas.lpszClassName : shape==3 ? aligned.lpszClassName : wc.lpszClassName,
            L"Surface",flags,150,180,620,400,
            nullptr,nullptr,wc.hInstance,nullptr);
        if (!sample) return 98;
        if (shape==1) CreateWindowW(L"BUTTON",L"Document",WS_VISIBLE|WS_CHILD,52,42,115,32,
                                  sample,HMENU(54),wc.hInstance,nullptr);
        ShowWindow(sample,SW_SHOWNORMAL);
        Pump();
        SetThreadDpiAwarenessContext(caller);
        Check(native_frame::ReservedFrameCandidate(sample) &&
              AreDpiAwarenessContextsEqual(caller,GetThreadDpiAwarenessContext()),"cross-DPI discovery restores caller");
        const auto saved=SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(sample));
        if (shape==2) {
            auto overlay=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE,0,0,80,20,sample,nullptr,wc.hInstance,nullptr);
            Check(overlay && !native_frame::ReservedFrameCandidate(sample),"decline canvas with child overlay");
            DestroyWindow(overlay);
        }
        const auto inset=NativeBodyTop(sample);
        ctx.window=sample;
        SetPropW(sample,RequestProperty,owner);
        SetPropW(sample,L"CustomHit",sample);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"decline toolkit custom input");
        RemovePropW(sample,L"CustomHit");
        Check(!probe(&ctx) && !attach(&ctx) && GetMenu(sample) && inset==NativeBodyTop(sample),"toolkit native row and inset");
        RemovePropW(sample,RequestProperty);
        if (shape==0 || shape==3) {
            RECT trim{}, body{}, outer{};
            const auto style=GetWindowLongW(sample,GWL_STYLE);
            const auto ex=GetWindowLongW(sample,GWL_EXSTYLE);
            Check(AdjustWindowRectExForDpi(&trim,style,TRUE,ex,GetDpiForWindow(sample)),"menu trim");
            const auto dx=trim.right-trim.left, dy=trim.bottom-trim.top;
            constexpr UINT place=SWP_NOACTIVATE|SWP_NOCOPYBITS;
            constexpr UINT keep=place|SWP_NOZORDER|SWP_NOOWNERZORDER;
            auto move=[&] {
                return SetWindowPos(sample,nullptr,210+trim.left,180+trim.top,620+dx,380+dy,place) &&
                       GetWindowRect(sample,&outer) && GetClientRect(sample,&body);
            };
            if (shape==3) {
                POINT p{};
                Check(move() && ClientToScreen(sample,&p) && p.x==210 && p.y==180 &&
                      body.right==620 && body.bottom==380,"combined client move and size");
                p={};
                Check(SetWindowPos(sample,nullptr,260+trim.left,205+trim.top,dx,dy,keep|SWP_NOSIZE) &&
                      ClientToScreen(sample,&p) && p.x==260 && p.y==205,"origin-only client move");
                Check(SetWindowPos(sample,nullptr,0,0,702+dx,418+dy,keep|SWP_NOMOVE) &&
                      GetClientRect(sample,&body) && body.right==702 && body.bottom==418,"size-only client request");
                SendMessageW(sample,WM_ENTERSIZEMOVE,0,0);
            }
            Check(move() && outer.top==180+trim.top && outer.bottom-outer.top==380+dy,
                  "leave interactive and unrelated outer requests unchanged");
            if (shape==3) SendMessageW(sample,WM_EXITSIZEMOVE,0,0);
        }
        if (shape==2) {
            RECT base{}, adjusted{}, actual{};
            GetWindowRect(sample,&base);
            GetClientRect(sample,&adjusted);
            const auto ex=GetWindowLongW(sample,GWL_EXSTYLE);
            POINT origin{};
            ClientToScreen(sample,&origin);
            OffsetRect(&adjusted,origin.x,origin.y);
            AdjustWindowRectEx(&adjusted,GetWindowLongW(sample,GWL_STYLE),FALSE,ex);
            constexpr UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED|SWP_NOSENDCHANGING|SWP_SHOWWINDOW;
            SetWindowPos(sample,nullptr,adjusted.left,adjusted.top,adjusted.right-adjusted.left,
                         adjusted.bottom-adjusted.top,flags);
            Check(adjusted.top>base.top && GetWindowRect(sample,&actual) && EqualRect(&actual,&base),
                  "preserve private surface on client frame refresh");
            SetWindowPos(sample,nullptr,base.left+10,base.top+15,base.right-base.left+35,base.bottom-base.top+12,flags);
            Check(GetWindowRect(sample,&actual) && actual.left==base.left+10 && actual.top==base.top+15 &&
                  actual.right==base.right+45 && actual.bottom==base.bottom+27,"allow explicit canvas resize");
        }
        Check(SendMessageW(sample,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(sample) &&
              inset==NativeBodyTop(sample),"toolkit native row rollback");
        DestroyWindow(sample);
        SetThreadDpiAwarenessContext(saved);
    }
    // A single-surface document window with USER32 menus has no child
    // hierarchy to identify it. It still has its complete system title.
    auto popup=CreatePopupMenu();
    AppendMenuW(popup,MF_STRING,42,L"Export");
    auto businessMenu=CreateMenu();
    AppendMenuW(businessMenu,MF_POPUP,UINT_PTR(popup),L"File");
    for (unsigned i=0;i<3;++i) AppendMenuW(businessMenu,MF_STRING,60+i,L"Action");
    auto doc=CreateWindowW(wc.lpszClassName,L"Preview",WS_OVERLAPPEDWINDOW|WS_CLIPSIBLINGS,
        110,100,900,600,nullptr,businessMenu,wc.hInstance,nullptr);
    if (!doc) return 97;
    ctx.window=doc;
    SetPropW(doc,RequestProperty,owner);
    const auto originalBody=NativeBodyTop(doc);
    const auto originalStyle=GetWindowLongW(doc,GWL_STYLE);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !native_frame::ReservedFrameCandidate(doc),"ordinary hidden frame stays untouched");
    SetPropW(doc,PendingShowProperty,doc);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"foreign show marker declined");
    SetPropW(doc,PendingShowProperty,owner);
    SetPropW(doc,L"CustomHit",doc);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"hidden custom hit declined");
    RemovePropW(doc,L"CustomHit");
    AppendMenuW(businessMenu,MF_STRING,0xefa1,L"Conflict");
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(doc)==businessMenu,"hidden menu collision declined");
    RemoveMenu(businessMenu,4,MF_BYPOSITION);
    auto supported=probe(&ctx);
    auto bound=supported ? supported : attach(&ctx);
    printf("hidden stock menu probe=%lu bind=%lu top=%ld -> %ld\n",supported,bound,originalBody,NativeBodyTop(doc));
    Check(!bound && !IsWindowVisible(doc) && GetMenu(doc)!=businessMenu && GetPropW(doc,OwnerProperty)==owner,
          "prepared before visibility");
    RemovePropW(doc,PendingShowProperty);
    RemovePropW(doc,RequestProperty);
    ShowWindow(doc,SW_SHOWNORMAL);Pump();
    auto published=GetMenu(doc);
    Check(!bound && GetMenuItemCount(published)==8 && GetSubMenu(published,4)==popup &&
          GetMenuItemID(published,7)==62 && originalBody==NativeBodyTop(doc),"original commands and body on show");
    if (!bound) {
        Inspect(doc,false);
        auto oldCloses=closes;
        SelectLamp(doc,0xefa0);Pump();
        Check(closes==oldCloses+1 && IsWindow(doc),"first show close veto");
        Check(SendMessageW(doc,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(doc)==businessMenu &&
              GetSubMenu(businessMenu,0)==popup && GetMenuItemCount(businessMenu)==4 &&
              (GetWindowLongW(doc,GWL_STYLE)&~WS_VISIBLE)==originalStyle && NativeBodyTop(doc)==originalBody,
              "first show restores original menu and body");
    }
    DestroyWindow(doc);
    printf("reserved-frame checks=%d failures=%d\n",checks,failures);
    return failures ? 96 : 0;
}

#endif
int SurfaceFrames(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner, bool preview=false, bool canvas=false) {
    const auto instance = GetModuleHandleW(nullptr);
    enum class Body { Buffered, Clipped, Renderer, Table, Menu, Preview, Canvas };
    for (auto body : {Body::Buffered,Body::Clipped,Body::Renderer,Body::Table,Body::Menu,Body::Preview,Body::Canvas}) {
        if ((body==Body::Preview)!=preview || (body==Body::Canvas)!=canvas) continue;
        const bool withMenu=body==Body::Menu;
        const bool renderer=body==Body::Renderer, table=body==Body::Table;
        WNDCLASSW wc{};
        wc.hInstance=instance;
        wc.lpszClassName=body==Body::Clipped ? L"ClippedRedrawFixture" : preview ? L"PrintSampleFixture" : withMenu ? L"MenuDrawingFixture" : table ? L"TableFrameFixture" : renderer ? L"RendererFixture" : L"BufferedFixture";
        wc.style=table || canvas ? 0 : CS_HREDRAW|CS_VREDRAW|(renderer ? CS_DBLCLKS : 0);
        wc.cbWndExtra=renderer ? sizeof(void*) : 0;
        if (renderer) wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
        else if (!table) {
            wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);
            wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        }
        wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
            if (msg==WM_NCCALCSIZE && GetPropW(h,L"OwnFrame")) return 0;
            return Proc(h,msg,w,l);
        };
        if (!RegisterClassW(&wc)) return 62;
        auto business=withMenu ? MakeMenu() : nullptr;
        auto edit=business ? GetSubMenu(business,1) : nullptr;
        auto root=CreateWindowW(wc.lpszClassName,L"Draw",WS_OVERLAPPEDWINDOW|(canvas ? WS_CLIPCHILDREN|WS_CLIPSIBLINGS : (preview || body==Body::Clipped) ? WS_CLIPCHILDREN : 0),
            CW_USEDEFAULT,CW_USEDEFAULT,680,390,nullptr,business,instance,nullptr);
        if (!root) return 63;
        AdapterContextV1 ctx{};
        ctx.window=root;
        ctx.owner=owner;
        ctx.adapterId=301;
        SetPropW(root,RequestProperty,owner);
        SetPropW(root,PendingShowProperty,owner);
        auto child=CreateWindowW(L"EDIT",L"",WS_CHILD,0,0,70,20,root,nullptr,instance,nullptr);
        Check(child && probe(&ctx)==ERROR_NOT_SUPPORTED,"surface excludes control host");
        DestroyWindow(child);
        HWND view{}, tools{}, navigation{}, actionButton{};
        if (canvas) {
            WNDCLASSW part{};
            part.hInstance=instance;
            part.style=CS_PARENTDC;
            part.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
                if (msg==BM_CLICK) { ++commands; return 0; }
                return DefWindowProcW(h,msg,w,l);
            };
            for (auto name : {L"PageBand", L"ImageSurface", L"ToolAction", L"AlternateAction"}) {
                part.lpszClassName=name;
                Check(RegisterClassW(&part)!=0,"register independent canvas fixture");
            }
            auto pane=[&](HWND parent,bool leaf) {
                return CreateWindowExW(leaf?0:WS_EX_CONTROLPARENT,leaf?L"ImageSurface":L"PageBand",L"",
                    WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,0,0,320,40,parent,nullptr,instance,nullptr);
            };
            auto action=[&](HWND parent,LPCWSTR cls) {
                return CreateWindowW(cls,L"",WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,0,0,40,25,parent,nullptr,instance,nullptr);
            };
            tools=pane(root,false);
            actionButton=action(tools,L"ToolAction");
            auto peer=action(tools,L"ToolAction");
            view=pane(root,true);
            Check(tools && actionButton && peer && view && probe(&ctx)==ERROR_NOT_SUPPORTED,
                  "incomplete command panes excluded");
            navigation=pane(pane(root,false),false);
            auto previous=action(navigation,L"ToolAction");
            auto different=action(navigation,L"AlternateAction");
            Check(navigation && previous && different && probe(&ctx)==ERROR_NOT_SUPPORTED,
                  "inconsistent command pane classes excluded");
            DestroyWindow(different);
            Check(action(navigation,L"ToolAction") && probe(&ctx)==ERROR_SUCCESS,"command canvas recognized");
            auto second=pane(root,true);
            Check(second && probe(&ctx)==ERROR_NOT_SUPPORTED,"second canvas excluded");
            DestroyWindow(second);
        }
        auto makeView=[&] {
            return CreateWindowW(preview ? L"SampleCanvas" : L"GTableClass",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL,
                0,32,320,180,root,HMENU(73),instance,nullptr);
        };
        if (preview) {
            WNDCLASSW client=wc;
            client.lpszClassName=L"SampleCanvas";
            client.lpfnWndProc=DefWindowProcW;
            if (!RegisterClassW(&client)) return 67;
            view=makeView();
            tools=CreateWindowW(L"Button",L"Options",WS_CHILD|WS_VISIBLE,0,0,80,30,root,HMENU(82),instance,nullptr);
            Check(view && tools && probe(&ctx)==ERROR_NOT_SUPPORTED,"incomplete preview excluded");
            auto action=CreateWindowW(L"Button",L"Run",WS_CHILD|WS_VISIBLE,90,0,80,30,root,HMENU(83),instance,nullptr);
            auto other=CreateWindowW(L"EDIT",L"",WS_CHILD,0,0,70,20,root,nullptr,instance,nullptr);
            Check(action && other && probe(&ctx)==ERROR_NOT_SUPPORTED,"extra preview pane excluded");
            DestroyWindow(other);
        }
        if (table) {
            WNDCLASSW client{};
            client.lpfnWndProc=DefWindowProcW;
            client.hInstance=instance;
            client.lpszClassName=L"GTableClass";
            client.style=CS_GLOBALCLASS|CS_DBLCLKS;
            if (!RegisterClassW(&client)) return 65;
            client.lpszClassName=L"TestDocumentBar";
            client.style=CS_HREDRAW|CS_VREDRAW;
            if (!RegisterClassW(&client)) return 66;
            view=makeView();
            Check(view && probe(&ctx)==ERROR_NOT_SUPPORTED,"a table alone does not establish the frame");
            tools=CreateWindowW(client.lpszClassName,L"",WS_CHILD,0,0,320,32,root,HMENU(82),instance,nullptr);
            auto other=CreateWindowW(L"EDIT",L"",WS_CHILD,0,0,70,20,root,nullptr,instance,nullptr);
            Check(tools && other && probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude additional client panes");
            DestroyWindow(other);
        }
        if (business) {
            AppendMenuW(business,MF_STRING,0xefa0,L"Private");
            Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==business,"exclude command collision");
            DeleteMenu(business,3,MF_BYPOSITION);
        }
        SetPropW(root,L"OwnFrame",root);
        Check(attach(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(root)==business && !GetPropW(root,OwnerProperty) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"client caption not claimed");
        RemovePropW(root,L"OwnFrame");
        const auto sys=GetSystemMenu(root,FALSE);
        const auto clientBounds=[&]() {
            RECT box{},area{};
            GetWindowRect(root,&box);
            GetClientRect(root,&area);
            MapWindowPoints(root,nullptr,reinterpret_cast<POINT*>(&area),2);
            OffsetRect(&area,-box.left,-box.top);
            return area;
        };
        auto originalClient=clientBounds();
        const auto sameClient=[&](const char* phase) {
            const auto actual=clientBounds();
            printf("surface %d %s top=%ld/%ld bottom=%ld/%ld\n",int(body),phase,actual.top,originalClient.top,
                   actual.bottom,originalClient.bottom);
            Check(EqualRect(&actual,&originalClient),"drawing client geometry");
        };
        AppendMenuW(sys,MF_STRING,0x10a0,L"Render settings");
        if (probe(&ctx) || attach(&ctx)) return 64;
        RemovePropW(root,PendingShowProperty);
        RemovePropW(root,RequestProperty);
        const auto ready=[&](bool rtl) {
            auto bar=GetMenu(root);
            RECT frame{},red{},green{};
            return GetMenuItemCount(bar)==(business ? 7 : 4) &&
                (!business || (GetMenuItemCount(business)==3 && GetSubMenu(bar,5)==edit)) && GetMenuItemID(bar,rtl?3:0)==0xefa0 &&
                GetWindowRect(root,&frame) && GetMenuItemRect(root,bar,rtl?3:0,&red) &&
                GetMenuItemRect(root,bar,rtl?1:2,&green) && red.right<=green.left && red.top==green.top &&
                red.left>=frame.left && red.left-frame.left<=GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(root)) &&
                (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
        };
        Check(!IsWindowVisible(root) && GetMenuItemCount(GetMenu(root))==(business ? 7 : 4),"pre-show drawing host");
        ShowWindow(root,SW_SHOWNORMAL);
        Check(ready(false) && PaintedLamps(root,{redDot,yellowDot,greenDot}),"drawing host left edge");
        if (!business) sameClient("show");
        const auto first=GetMenu(root);
        if (business) {
            int before=commands;
            SetActiveWindow(root);
            PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
            PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
            SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'e');
            Pump();
            Check(commands==before+1 && popupIndex==1 && initializedMenu==business,"original mnemonic and popup index");
            EnableMenuItem(edit,17,MF_BYCOMMAND|MF_GRAYED);
            DrawMenuBar(root);
            Check(ready(false) && (GetMenuState(GetSubMenu(GetMenu(root),5),17,MF_BYCOMMAND)&MF_GRAYED),
                  "popup state follows host");
        }
        if (table) {
            Check(!IsWindowVisible(tools) && IsWindowVisible(view),"hidden application bar retained");
            ShowWindow(tools,SW_SHOWNOACTIVATE);
            DestroyWindow(view);
            view=makeView();
            Check(view && IsWindowVisible(tools) && GetParent(view)==root && GetMenu(root)==first &&
                  ready(false),"client bar and table rebuild preserve the title");
        }
        if (canvas) {
            const int before=commands;
            SendMessageW(actionButton,BM_CLICK,0,0);
            SendMessageW(GetWindow(navigation,GW_CHILD),BM_CLICK,0,0);
            EnableWindow(actionButton,FALSE);
            ShowWindow(tools,SW_HIDE);
            ShowWindow(tools,SW_SHOWNOACTIVATE);
            Check(commands==before+2 && !IsWindowEnabled(actionButton) && GetMenu(root)==first &&
                  ready(false),"both command panes retain actions and policy");
        }
        if (preview) {
            const int before=commands;
            SendMessageW(tools,BM_CLICK,0,0);
            SendDlgItemMessageW(root,83,BM_CLICK,0,0);
            Check(commands==before+2,"both preview actions retained");
            EnableWindow(tools,FALSE);
            DestroyWindow(view);
            view=makeView();
            Check(view && IsWindowVisible(view) && !IsWindowEnabled(tools) && GetMenu(root)==first &&
                  ready(false),"preview rebuild and action policy preserve the title");
        }
        SetWindowTextW(root,L"Updated");
        SendMessageW(root,WM_THEMECHANGED,0,0);
        Check(ready(false) && GetMenu(root)==first,"same lamps on title and theme change");
        const auto ex=GetWindowLongW(root,GWL_EXSTYLE);
        SetWindowLongW(root,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
        Check(ready(true),"mirrored drawing host");
        SetWindowLongW(root,GWL_EXSTYLE,ex);
        auto refresh=[&] {
            SetWindowPos(root,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        };
        auto chooseDuringRefresh=[&](bool transient) {
            int old=closes;
            SendMessageW(root,WM_ENTERMENULOOP,0,0);
            SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(GetMenu(root)));
            if (transient) SetPropW(root,L"OwnFrame",root);
            refresh();
            if (transient) {
                RemovePropW(root,L"OwnFrame");
                refresh();
            }
            SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(root,WM_EXITMENULOOP,0,0);
            SendMessageW(root,WM_COMMAND,0xefa0,0);
            Check(ready(false) && closes==old+(transient ? 0 : 1),
                  transient ? "temporary custom frame cancels queued close" : "unchanged frame retains queued close");
        };
        chooseDuringRefresh(false);
        chooseDuringRefresh(true);
        if (business) {
            const auto before=closes;
            SendMessageW(root,WM_ENTERMENULOOP,0,0);
            SendMessageW(root,WM_MENUSELECT,0xefa0,LPARAM(GetMenu(root)));
            MENUITEMINFOW text{sizeof(text),MIIM_STRING};
            wchar_t updated[]=L"&View";
            text.dwTypeData=updated;
            Check(SetMenuItemInfoW(business,1,TRUE,&text)!=FALSE,"change menu text during selection");
            refresh();
            SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
            SendMessageW(root,WM_EXITMENULOOP,0,0);
            SendMessageW(root,WM_COMMAND,0xefa0,0);
            wchar_t label[16]{};
            Check(closes==before && ready(false) && GetMenuStringW(GetMenu(root),5,label,16,MF_BYPOSITION) &&
                  !wcscmp(updated,label),"changed business row cancels old close and updates label");
        }
        SetPropW(root,L"OwnFrame",root);
        refresh();
        Check(GetMenu(root)==business && !GetPropW(root,InlineProperty),"custom nonclient pass releases lights");
        RemovePropW(root,L"OwnFrame");
        refresh();
        Check(ready(false),"system nonclient pass restores lights");
        if (!business) sameClient("resume");
        const auto style=GetWindowLongW(root,GWL_STYLE)|WS_CAPTION;
        SetWindowLongW(root,GWL_STYLE,style & ~WS_OVERLAPPEDWINDOW);
        refresh();
        Check(GetMenu(root)==business && !(GetWindowLongW(root,GWL_STYLE)&WS_CAPTION),"drawing host fullscreen");
        SetWindowLongW(root,GWL_STYLE,style);
        refresh();
        Check(ready(false) && GetSystemMenu(root,FALSE)==sys,"drawing host normal");
        KeyboardLamp(root,2);
        Check(IsZoomed(root) && ready(false),"drawing host maximize");
        CheckFrameArea(root);
        KeyboardLamp(root,2);
        Check(!IsZoomed(root) && ready(false),"drawing host restore");
        if (!business) sameClient("unzoom");
        int old=closes;
        KeyboardLamp(root,0);
        Check(closes==old+1 && IsWindow(root),"drawing host close veto");
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==business &&
              (!business || (GetMenuItemCount(business)==3 && GetSubMenu(business,1)==edit)) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              GetMenuState(sys,0x10a0,MF_BYCOMMAND)!=UINT(-1),"restore custom system command");
        if (!business) sameClient("detach");
        if (table) Check(GetDlgItem(root,73)==view && GetDlgItem(root,82)==tools &&
                         IsWindowVisible(tools) && IsWindowVisible(view),"hand back the current table and bar");
        if (canvas) Check(GetParent(view)==root && GetParent(actionButton)==tools && !IsWindowEnabled(actionButton) &&
                          IsWindowVisible(navigation),"restore canvas and navigation");
        if (preview) Check(GetDlgItem(root,73)==view && GetDlgItem(root,82)==tools &&
                           !IsWindowEnabled(tools) && IsWindowEnabled(GetDlgItem(root,83)),"restore current preview");
        DestroyWindow(root);
    }
    printf("surface checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}

// The adapter receives an explicit request here. Automatic selection also
// requires a loaded PTY runtime and is covered by the installed terminal.
int ScrollTextFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    static int input{}, scroll{}, extra{};
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"SingleTextSurface";
    wc.hCursor=LoadCursorW(nullptr,IDC_IBEAM);
    wc.lpfnWndProc=[](HWND h,UINT msg,WPARAM w,LPARAM l)->LRESULT {
        if (msg==WM_CHAR && w=='X') { ++input; return 0; }
        if (msg==WM_VSCROLL && LOWORD(w)==SB_LINEDOWN) { ++scroll; return 0; }
        if (msg==WM_SYSCOMMAND && w==0x10a0) { ++extra; return 0; }
        return Proc(h,msg,w,l);
    };
    if (!RegisterClassW(&wc)) return 41;
    auto root=CreateWindowW(wc.lpszClassName,L"Session",WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT,CW_USEDEFAULT,620,360,nullptr,nullptr,wc.hInstance,nullptr);
    if (!root) return 42;
    AdapterContextV1 ctx{};
    ctx.window=root;
    ctx.owner=owner;
    ctx.adapterId=301;
    SetPropW(root,RequestProperty,owner);
    SetPropW(root,PendingShowProperty,owner);
    Check(!probe(&ctx) && !GetMenu(root),"hidden scroll bar at startup");
    ShowScrollBar(root,SB_HORZ,TRUE);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"exclude horizontal scroll frames");
    ShowScrollBar(root,SB_HORZ,FALSE);
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,500,40,72};
    SetScrollInfo(root,SB_VERT,&info,TRUE);
    auto child=CreateWindowW(L"EDIT",L"",WS_CHILD,0,0,120,30,root,nullptr,wc.hInstance,nullptr);
    Check(child && probe(&ctx)==ERROR_NOT_SUPPORTED,"mixed content rejected");
    DestroyWindow(child);
    auto sys=GetSystemMenu(root,FALSE);
    AppendMenuW(sys,MF_STRING,0x10a0,L"Session settings");
    const auto originalBody=NativeBodyTop(root);
    if (probe(&ctx) || attach(&ctx)) return 43;
    RemovePropW(root,PendingShowProperty);
    RemovePropW(root,RequestProperty);
    auto row=[&](bool rtl) {
        auto bar=GetMenu(root);
        if (GetMenuItemCount(bar)!=4 || (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)!=WS_BORDER) return false;
        RECT frame{}, prev{};
        GetWindowRect(root,&frame);
        for (int i=0;i<4;++i) {
            RECT item{};
            int pos=rtl ? 3-i : i;
            if (GetMenuItemID(bar,pos)!=UINT(0xefa0+i) || !GetMenuItemRect(root,bar,pos,&item) ||
                IsRectEmpty(&item) || (i && (prev.right>item.left || prev.top!=item.top))) return false;
            if (!i && (item.left<frame.left || item.left-frame.left>GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(root)))) return false;
            prev=item;
        }
        return true;
    };
    Check(!IsWindowVisible(root) && GetMenuItemCount(GetMenu(root))==4,"attached before show");
    ShowWindow(root,SW_SHOWNORMAL);
    Check(row(false) && PaintedLamps(root,{redDot,yellowDot,greenDot}),"left aligned three lamps");
    printf("scroll top %ld -> %ld\n",originalBody,NativeBodyTop(root));
    Check(originalBody>0 && originalBody==NativeBodyTop(root),"text origin retained");
    auto scrollEdge=[&] {
        RECT outer{}, item{};
        SCROLLBARINFO scrollInfo{sizeof(scrollInfo)};
        if (!GetScrollBarInfo(root,OBJID_VSCROLL,&scrollInfo) || !GetWindowRect(root,&outer) ||
            !GetMenuItemRect(root,GetMenu(root),0,&item)) return false;
        const auto &r=scrollInfo.rcScrollBar;
        if (r.top<=item.bottom) return false;
        auto screen=GetDC(root);
        auto dc=CreateCompatibleDC(screen);
        auto bitmap=CreateCompatibleBitmap(screen,outer.right-outer.left,outer.bottom-outer.top);
        ReleaseDC(root,screen);
        auto old=SelectObject(dc,bitmap);
        if (GetWindowLongW(root,GWL_EXSTYLE)&WS_EX_LAYOUTRTL) SetLayout(dc,LAYOUT_RTL);
        SendMessageW(root,WM_PRINT,WPARAM(dc),PRF_NONCLIENT);
        SetLayout(dc,0);
        const int x=(r.left+r.right)/2-outer.left, y=r.top-1-outer.top;
        auto left=GetPixel(dc,(outer.right-outer.left)/2,y), right=GetPixel(dc,x,y);
        SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
        printf("scroll edge %lx vs %lx at %d %d\n",left,right,x,y);
        return left!=CLR_INVALID && left==right;
    };
    Check(scrollEdge(),"no white seam above measured scrollbar");
    Check(GetScrollPos(root,SB_VERT)==72 && GetSystemMenu(root,FALSE)==sys,"system controls preserved");
    SendMessageW(root,WM_CHAR,'X',0);
    SendMessageW(root,WM_VSCROLL,SB_LINEDOWN,0);
    SendMessageW(root,WM_SYSCOMMAND,0x10a0,0);
    Check(input==1 && scroll==1 && extra==1,"text, scroll and extended system command");
    ShowScrollBar(root,SB_VERT,FALSE);
    SetWindowTextW(root,L"New title");
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(row(false) && !(GetWindowLongW(root,GWL_STYLE)&WS_VSCROLL),"hidden scroll bar and title refresh");
    ShowScrollBar(root,SB_VERT,TRUE);
    const auto ex=GetWindowLongW(root,GWL_EXSTYLE);
    SetWindowLongW(root,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    Check(row(true) && scrollEdge(),"mirrored with scroll bar");
    SetWindowLongW(root,GWL_EXSTYLE,ex);
    auto style=GetWindowLongW(root,GWL_STYLE)|WS_CAPTION;
    auto setFrame=[&](LONG next) {
        SetWindowLongW(root,GWL_STYLE,next);
        SetWindowPos(root,nullptr,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE|SWP_NOZORDER|SWP_FRAMECHANGED);
    };
    setFrame(style|WS_MAXIMIZE);
    Check(IsZoomed(root) && row(false),"maximized session has one title");
    CheckFrameArea(root);
    setFrame((style|WS_MAXIMIZE)&~(WS_CAPTION|WS_THICKFRAME));
    Check(!GetMenu(root) && !(GetWindowLongW(root,GWL_STYLE)&WS_CAPTION),"borderless session");
    CheckFrameArea(root,false);
    setFrame(style);
    Check(!IsZoomed(root) && row(false),"normal session restored");
    CheckFrameArea(root,false);
    SelectLamp(root,0xefa0);
    Check(closes==1 && IsWindow(root),"session close veto");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION && GetScrollPos(root,SB_VERT)==72 &&
          GetMenuState(sys,0x10a0,MF_BYCOMMAND)!=UINT(-1),"return original system controls");
    DestroyWindow(root);
    printf("scroll-text checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
// Model the VCL HWND contract, independent of the application's class
// names. The mock property values are markers, never Delphi pointers.
int VclFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = L"TExampleWindow";
    if (!RegisterClassW(&wc)) return 24;
    wchar_t key[16]{};
    swprintf_s(key,L"Delphi%08lX",GetCurrentProcessId());
    auto window = [&](HWND parent, DWORD style) {
        return CreateWindowW(wc.lpszClassName,L"Sample",style,CW_USEDEFAULT,CW_USEDEFAULT,600,340,
                             parent,nullptr,instance,nullptr);
    };
    auto root = window(nullptr,WS_OVERLAPPEDWINDOW);
    auto action = CreateWindowW(L"BUTTON",L"Action",WS_VISIBLE|WS_CHILD,0,0,90,32,
                                root,HMENU(UINT_PTR(0xefa2)),instance,nullptr);
    if (!root || !action) return 25;
    auto claim = [&](HWND h, HMENU initial = nullptr) {
        AdapterContextV1 ctx{};
        ctx.window=h;
        ctx.owner=owner;
        ctx.adapterId=301;
        SetPropW(h,RequestProperty,owner);
        SetPropW(h,PendingShowProperty,owner);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"class name does not identify VCL");
        SetPropW(h,key,h);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"require the control atom");
        SetPropW(h,L"ControlOfs0040000000000D54",h);
        auto menu=MakeMenu();
        AppendMenuW(menu,MF_STRING,0xefa0,L"Reserved");
        SetMenu(h,menu);
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(h)==menu,"leave conflicting menus intact");
        SetMenu(h,initial);
        DestroyMenu(menu);
        Check(!probe(&ctx) && GetMenu(h)==initial,"read-only VCL probe");
        const bool ok = !attach(&ctx);
        RemovePropW(h,PendingShowProperty);
        RemovePropW(h,RequestProperty);
        return ok;
    };
    auto ready = [](HWND h, std::initializer_list<UINT> ids) {
        auto menu=GetMenu(h);
        if ((GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)!=WS_BORDER ||
            GetMenuItemCount(menu)!=int(ids.size())+1) return false;
        const bool rtl = (GetWindowLongW(h,GWL_EXSTYLE)&WS_EX_LAYOUTRTL)!=0;
        int index = rtl ? int(ids.size()) : 0;
        RECT prev{};
        // Mapping a RECT normalizes the physical left edge for RTL.
        RECT client{};
        if (!GetClientRect(h,&client)) return false;
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&client),2);
        for (auto id : ids) {
            RECT r{};
            if (GetMenuItemID(menu,index)!=id || !GetMenuItemRect(h,menu,index,&r) || IsRectEmpty(&r) ||
                (id!=0xefa0 && (prev.right>r.left || prev.top!=r.top))) return false;
            if (id==0xefa0) {
                printf("mirror=%d lamps=%zu leading=%ld\n",rtl,ids.size(),r.left-client.left);
                if (r.left<client.left || r.left-client.left>GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(h)))
                    return false;
            }
            prev=r;
            index+=rtl ? -1 : 1;
        }
        RECT title{};
        return GetMenuItemID(menu,index)==0xefa3 && GetMenuItemRect(h,menu,index,&title) &&
               title.top==prev.top && prev.right<=title.left;
    };
    auto initial=MakeMenu();
    const auto edit=GetSubMenu(initial,1);
    if (!claim(root,initial)) return 26;
    Check(!IsWindowVisible(root) && GetMenuItemCount(GetMenu(root))==7 &&
          GetSubMenu(GetMenu(root),5)==edit && GetSubMenu(initial,1)==edit,"three commands and menu before show");
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Inspect(root,false);
    const auto shown=GetMenu(root);
    KeyboardFirst(root);
    SendMessageW(root,WM_INITMENU,WPARAM(shown),0);
    SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(5,MF_POPUP),LPARAM(shown));
    SendMessageW(root,WM_INITMENUPOPUP,WPARAM(edit),MAKELPARAM(5,0));
    Check(initializedMenu==initial && selectedMenu==initial && selectedIndex==1 && popupIndex==1 &&
          SendMessageW(root,WM_MENUCHAR,'X',LPARAM(shown))==MAKELRESULT(5,MNC_EXECUTE),"original menu ordinals");
    MENUITEMINFOW label{sizeof(label),MIIM_STRING};
    wchar_t text[]=L"&Change";
    label.dwTypeData=text;
    SetMenuItemInfoW(initial,1,TRUE,&label);
    SendMessageW(root,WM_INITMENU,WPARAM(shown),0);
    wchar_t current[32]{};
    Check(GetMenu(root)==shown && GetMenuStringW(shown,5,current,32,MF_BYPOSITION) &&
          !wcscmp(current,text) && GetSubMenu(shown,5)==edit,"refresh label without replacing title");
    SetActiveWindow(root);
    PostMessageW(root,WM_KEYDOWN,VK_RETURN,0);
    PostMessageW(root,WM_KEYDOWN,VK_ESCAPE,0);
    SendMessageW(root,WM_SYSCOMMAND,SC_KEYMENU,L'c');
    Pump();
    Check(commands==1 && !closes && popupIndex==1,"refreshed mnemonic dispatches one business command");
    commands=0;
    SetMenu(root,nullptr);
    Check(GetSubMenu(initial,1)==edit && IsMenu(edit),"removed menu still belongs to host");
    DestroyMenu(initial);
    Check(ready(root,{0xefa0,0xefa1,0xefa2}),"three lights on left");
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}),"visible three-light row");
    SendMessageW(action,BM_CLICK,0,0);
    Check(commands==1 && !IsZoomed(root),"business button with same ID as green");
    auto permissions = [&](DWORD mask) {
        auto style=GetWindowLongW(root,GWL_STYLE);
        SetWindowLongW(root,GWL_STYLE,(style & ~(WS_MAXIMIZEBOX|WS_MINIMIZEBOX)) | mask | WS_CAPTION);
        UpdateWindow(root);
    };
    permissions(WS_MINIMIZEBOX);
    Check(ready(root,{0xefa0,0xefa1}),"close and minimize");
    permissions(WS_MAXIMIZEBOX);
    Check(ready(root,{0xefa0,0xefa2}),"same count, different command");
    SelectLamp(root,0xefa1);
    Check(!IsIconic(root) && !IsZoomed(root),"no stale minimize");
    KeyboardLamp(root,1);
    Check(IsZoomed(root) && ready(root,{0xefa0,0xefa2}),"maximize without minimize");
    CheckFrameArea(root);
    KeyboardLamp(root,1);
    Check(!IsZoomed(root),"restore without minimize");
    SendMessageW(root,WM_THEMECHANGED,0,0);
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    Check(ready(root,{0xefa0,0xefa2}),"mirrored title after theme");
    Check(PaintedLamps(root,{redDot,greenDot}),"visible mirrored pair");
    const auto frameMenu = GetSystemMenu(root,FALSE);
    const auto greenAvailable = [&] {
        return !(GetMenuState(GetMenu(root),0xefa2,MF_BYCOMMAND) & MFS_DISABLED);
    };
    Check(greenAvailable(),"green enabled after real menu restore and mirror");
    SelectLamp(root,0xefa2);
    Check(IsZoomed(root) && greenAvailable(),"green acts after mirror without another menu refresh");
    if (IsZoomed(root)) SelectLamp(root,0xefa2);
    Check(!IsZoomed(root) && greenAvailable(),"green restores after mirror");
    if (IsZoomed(root)) ShowWindow(root,SW_RESTORE);
    EnableMenuItem(frameMenu,SC_MAXIMIZE,MF_BYCOMMAND|MF_ENABLED);
    SendMessageW(root,WM_INITMENU,WPARAM(GetMenu(root)),0);
    EnableMenuItem(frameMenu,SC_MAXIMIZE,MF_BYCOMMAND|MFS_DISABLED);
    SendMessageW(root,WM_INITMENU,WPARAM(GetMenu(root)),0);
    Check(!greenAvailable() && !(GetMenuState(GetMenu(root),0xefa0,MF_BYCOMMAND) & MFS_DISABLED),
          "live maximize ban leaves close enabled");
    Check(PaintedLamps(root,{redDot,RGB(150,150,150)}),"only the restricted green is painted gray");
    SelectLamp(root,0xefa2);
    Check(!IsZoomed(root),"disabled green blocked after mirror");
    EnableMenuItem(frameMenu,SC_MAXIMIZE,MF_BYCOMMAND|MF_ENABLED);
    SendMessageW(root,WM_INITMENU,WPARAM(GetMenu(root)),0);
    Check(greenAvailable(),"green recovers after host enables it");
    auto sub=window(root,WS_POPUP|WS_CAPTION|WS_SYSMENU);
    if (!sub || !claim(sub)) return 27;
    ShowWindow(sub,SW_SHOWNORMAL);
    UpdateWindow(sub);
    Check(ready(sub,{0xefa0}) && GetWindow(sub,GW_OWNER)==root,"owned single close");
    KeyboardLamp(sub,0);
    Check(closes==1 && IsWindow(sub) && IsWindow(root),"owned close veto");
    Check(SendMessageW(sub,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(sub) &&
          (GetWindowLongW(sub,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"owned restore");
    DestroyWindow(sub);
    for (bool sizing : {false,true}) {
        auto tool=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"Palette",
                                  WS_POPUP|WS_CAPTION|WS_SYSMENU|(sizing?WS_THICKFRAME:0),
                                  50,50,320,220,root,nullptr,instance,nullptr);
        auto field=CreateWindowW(L"EDIT",L"Value",WS_CHILD|WS_VISIBLE,8,6,106,24,tool,nullptr,instance,nullptr);
        auto bounds = [](HWND h) {
            RECT r{};
            if (GetClientRect(h,&r)) MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
            return r;
        };
        const auto body=bounds(tool), control=bounds(field);
        if (!tool || !field || !claim(tool)) return 28;
        ShowWindow(tool,SW_SHOWNORMAL);
        auto stable=[&] {
            const auto now=bounds(tool), child=bounds(field);
            printf("tool sizing=%d before=%ld,%ld,%ld,%ld after=%ld,%ld,%ld,%ld\n",sizing,
                   body.left,body.top,body.right,body.bottom,now.left,now.top,now.right,now.bottom);
            return EqualRect(&body,&now) && EqualRect(&control,&child);
        };
        auto toolRow=[&] {
            return ready(tool,{0xefa0,0xefa1,0xefa2}) &&
                   (GetMenuState(GetMenu(tool),0xefa1,MF_BYCOMMAND)&MFS_DISABLED) &&
                   (GetMenuState(GetMenu(tool),0xefa2,MF_BYCOMMAND)&MFS_DISABLED) &&
                   PaintedLamps(tool,{redDot,RGB(150,150,150),RGB(150,150,150)});
        };
        Check(stable() && toolRow(),"tool preserves client and disabled slots");
        const auto edge=SendMessageW(tool,WM_NCHITTEST,0,MAKELPARAM(body.left-1,body.top+8));
        Check(sizing ? edge==HTLEFT : edge!=HTLEFT,"tool respects original sizing permission");
        if (sizing) {
            const int narrow=MulDiv(75,GetDpiForWindow(tool),96)+2*(body.left-50);
            SetWindowPos(tool,nullptr,0,0,narrow,220,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            Check(ready(tool,{0xefa0}) && PaintedLamps(tool,{redDot}),"narrow tool keeps leading close");
            SetWindowPos(tool,nullptr,0,0,320,220,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            Check(stable() && toolRow(),"widening restores both placeholders");
        }
        SetWindowLongW(tool,GWL_STYLE,GetWindowLongW(tool,GWL_STYLE)|WS_CAPTION|WS_MINIMIZEBOX);
        SendMessageW(tool,WM_THEMECHANGED,0,0);
        SelectLamp(tool,0xefa1);
        SelectLamp(tool,0xefa2);
        Pump();
        Check(!IsIconic(tool) && !IsZoomed(tool) && stable() && toolRow(),"inherited style grants no tool commands");
        SetWindowLongW(tool,GWL_EXSTYLE,GetWindowLongW(tool,GWL_EXSTYLE)&~WS_EX_TOOLWINDOW);
        Check(ready(tool,{0xefa0,0xefa1}),"tool to normal form");
        SetWindowLongW(tool,GWL_EXSTYLE,GetWindowLongW(tool,GWL_EXSTYLE)|WS_EX_TOOLWINDOW);
        Check(stable() && toolRow(),"normal form to tool");
        Check(SendMessageW(tool,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(tool) &&
              (GetWindowLongW(tool,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              !!(GetWindowLongW(tool,GWL_STYLE)&WS_THICKFRAME)==sizing &&
              (GetWindowLongW(tool,GWL_EXSTYLE)&WS_EX_TOOLWINDOW) && stable(),"restore tool");
        DestroyWindow(tool);
    }
    auto menu=MakeMenu();
    SetMenu(root,menu);
    Check(GetMenuItemCount(GetMenu(root))==6 && GetMenuItemID(GetMenu(root),2)==0xefa0 &&
          GetSubMenu(GetMenu(root),3)==GetSubMenu(menu,0) && PaintedLamps(root,{redDot,greenDot}),
          "mirrored two-light form with business menu");
    auto next=MakeMenu();
    const auto help=GetSubMenu(next,2);
    SetMenu(root,next);
    Check(GetMenuItemCount(menu)==3 && IsMenu(GetSubMenu(menu,1)) && GetSubMenu(GetMenu(root),5)==help,
          "direct replacement preserves both business menus");
    DestroyMenu(menu);
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && GetMenu(root)==next &&
          GetMenuItemCount(next)==3 && GetSubMenu(next,2)==help &&
          (GetWindowLongW(root,GWL_STYLE)&(WS_CAPTION|WS_MINIMIZEBOX|WS_MAXIMIZEBOX))==
          (WS_CAPTION|WS_MAXIMIZEBOX) && IsWindowEnabled(action),"restore latest commands");
    DestroyWindow(root);
    // A resizable, menu-free form with Close and Maximize alone.
    // USER32 can use different heights for the caption and the menu.
    auto sizingForm=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"Resize",
        WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_MAXIMIZEBOX|WS_CLIPCHILDREN,
        240,220,490,270,nullptr,nullptr,instance,nullptr);
    auto panel=CreateWindowW(L"BUTTON",L"Panel",WS_CHILD|WS_VISIBLE|BS_GROUPBOX,
                             5,6,160,100,sizingForm,nullptr,instance,nullptr);
    auto clientBox=[](HWND h) {
        RECT r{};
        GetClientRect(h,&r);
        MapWindowPoints(h,nullptr,reinterpret_cast<POINT*>(&r),2);
        return r;
    };
    if (!sizingForm || !panel) return 42;
    const auto clientBefore=clientBox(sizingForm), panelBefore=clientBox(panel);
    auto stableBody=[&] {
        const auto body=clientBox(sizingForm), child=clientBox(panel);
        return EqualRect(&clientBefore,&body) && EqualRect(&panelBefore,&child);
    };
    if (!claim(sizingForm)) return 43;
    ShowWindow(sizingForm,SW_SHOWNOACTIVATE);
    UpdateWindow(sizingForm);
    Check(ready(sizingForm,{0xefa0,0xefa2}) && stableBody(),"sizing VCL preserves body and green slot");
    Check(SendMessageW(sizingForm,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
          !GetMenu(sizingForm) && stableBody(),"sizing VCL handback");
    DestroyWindow(sizingForm);
    auto modalOwner=window(nullptr,WS_OVERLAPPEDWINDOW);
    Check(modalOwner!=nullptr,"options owner");
    for (int variant : {0,1,2,3,4,5,6,7,8}) {
        const bool business=variant==1 || variant==7 || variant==8;
        const bool minimize=variant==1 || variant==3 || variant==4 || variant==8;
        const auto parent=(variant==2 || variant==4 || variant==5 || variant==8) ? modalOwner : nullptr;
        // A single-border wizard or settings form can be owned without a dialog rim.
        const DWORD edge=variant<3 ? WS_EX_DLGMODALFRAME : 0;
        // A taskbar hint is optional. The form can own a native menu even with Close only.
        auto form=CreateWindowExW((parent || variant>=6 ? 0 : WS_EX_APPWINDOW)|WS_EX_CONTROLPARENT|edge,
            wc.lpszClassName,L"Options",WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|(minimize ? WS_MINIMIZEBOX : 0),
            CW_USEDEFAULT,CW_USEDEFAULT,640,380,parent,nullptr,instance,nullptr);
        auto group=CreateWindowW(WC_BUTTONW,L"Options",WS_CHILD|WS_VISIBLE|BS_GROUPBOX,6,6,200,120,
                                 form,nullptr,instance,nullptr);
        auto original=business ? MakeMenu() : nullptr;
        if (original) SetMenu(form,original);
        auto body=[&]() {
            RECT area{};
            GetClientRect(form,&area);
            MapWindowPoints(form,nullptr,reinterpret_cast<POINT*>(&area),2);
            return area;
        };
        ShowWindow(form,SW_SHOWNORMAL);
        UpdateWindow(form);
        RECT frameBefore{},frameActive{},frameAfter{};
        auto bounds=[&](RECT &r) {
            return SUCCEEDED(DwmGetWindowAttribute(form,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))) &&
                   !IsRectEmpty(&r);
        };
        Check(bounds(frameBefore),"fixed VCL original visible bounds");
        const auto before=body();
        Check(form && group && claim(form,original),"fixed VCL application panel");
        ShowWindow(form,SW_SHOWNORMAL);
        UpdateWindow(form);
        auto active=body();
        auto bar=GetMenu(form);
        printf("VCL fixed variant=%d menu=%d body=%ld,%ld..%ld,%ld active=%ld,%ld..%ld,%ld items=%d\n",
               variant,business,before.left,before.top,before.right,before.bottom,active.left,active.top,active.right,
               active.bottom,GetMenuItemCount(bar));
        const bool measured=bounds(frameActive);
        printf("VCL bounds variant=%d original=%ld,%ld..%ld,%ld managed=%ld,%ld..%ld,%ld\n",variant,
               frameBefore.left,frameBefore.top,frameBefore.right,frameBefore.bottom,
               frameActive.left,frameActive.top,frameActive.right,frameActive.bottom);
        Check(measured && EqualRect(&frameBefore,&frameActive),"fixed VCL visible frame intact");
        for (LONG x : {active.left-1,active.right}) {
            const auto hit=SendMessageW(form,WM_NCHITTEST,0,MAKELPARAM(x,(active.top+active.bottom)/2));
            Check(hit<HTLEFT || hit>HTBOTTOMRIGHT,"fixed VCL edge cannot resize");
        }
        Check(EqualRect(&before,&active) && GetParent(group)==form && IsWindowVisible(group),"fixed VCL client intact");
        Check(bar && GetMenuItemCount(bar)==(business ? 7 : 4) &&
              (GetMenuState(bar,0xefa2,MF_BYCOMMAND)&MFS_DISABLED) &&
              PaintedLamps(form,{redDot,minimize ? yellowDot : RGB(150,150,150),RGB(150,150,150)}),
              "fixed VCL command slots");
        if (variant>=3) {
            // A preserved client rim can start to the right of the first menu item.
            // PaintedLamps checks the centers against the visible DWM frame.
            RECT titleCell{};
            Check(GetWindow(form,GW_OWNER)==parent && GetMenuItemID(bar,3)==0xefa3 &&
                  GetMenuItemRect(form,bar,3,&titleCell) && titleCell.bottom<=active.top,
                  "single border keeps the original owner and title above the body");
            SelectLamp(form,0xefa2);
            Check(!IsZoomed(form),"single border cannot maximize");
            if (minimize) {
                SelectLamp(form,0xefa1);
                Check(IsIconic(form),"wizard minimizes");
                ShowWindow(form,SW_RESTORE);
                active=body();
                Check(!IsIconic(form) && EqualRect(&before,&active),"wizard restores in place");
            }
        }
        if (parent && !minimize) {
            Check(GetWindow(form,GW_OWNER)==parent && (GetMenuState(bar,0xefa1,MF_BYCOMMAND)&MFS_DISABLED),
                  "owned options unchanged");
            SelectLamp(form,0xefa1);
            SelectLamp(form,0xefa2);
            Check(!IsIconic(form) && !IsZoomed(form),"owned options gray commands inert");
        }
        if (business) Check(GetSubMenu(bar,4)==GetSubMenu(original,0),"fixed VCL application submenu intact");
        Check(SendMessageW(form,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
              GetMenu(form)==original,"fixed VCL menu restored");
        auto after=body();
        Check(bounds(frameAfter) && EqualRect(&frameBefore,&frameAfter),"fixed VCL visible frame restored");
        Check(EqualRect(&before,&after),"fixed VCL body restored");
        DestroyWindow(form);
    }
    DestroyWindow(modalOwner);
    printf("vcl checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
int CommandBarFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = Proc;
    for (auto cls : {L"EditorFrame", L"DockBand", L"MsoCommandBar", L"MsoWorkPane", L"Desk", L"Sheet"}) {
        wc.lpszClassName = cls;
        if (!RegisterClassW(&wc)) return 21;
    }
    auto root = CreateWindowW(L"EditorFrame", L"Editor", WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS,
                              CW_USEDEFAULT, CW_USEDEFAULT, 800, 480, nullptr, nullptr, instance, nullptr);
    if (!root) return 22;
    auto pane = [&](HWND parent, PCWSTR cls) {
        return CreateWindowW(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                             0, 0, 240, 120, parent, nullptr, instance, nullptr);
    };
    auto dock = pane(root, L"DockBand");
    auto bar = pane(dock, L"MsoCommandBar");
    auto action = CreateWindowW(L"BUTTON", L"Help", WS_CHILD | WS_VISIBLE, 0, 0, 65, 25,
                                bar, HMENU(0xefa0), instance, nullptr);
    auto tools = pane(dock, L"MsoCommandBar");
    auto desk = pane(root, L"Desk");
    AdapterContextV1 ctx{};
    ctx.adapterId = 301;
    ctx.window = root;
    ctx.owner = owner;
    SetPropW(root, RequestProperty, owner);
    SetPropW(root, PendingShowProperty, owner);
    Check(dock && bar && tools && action && desk && probe(&ctx) == ERROR_NOT_SUPPORTED,
          "toolbars alone cannot claim a caption");
    auto document = CreateWindowExW(WS_EX_CLIENTEDGE, L"Sheet", L"Sheet",
                                  WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU,
                                  0, 0, 210, 96, desk, nullptr, instance, nullptr);
    auto nested = pane(bar, L"MsoWorkPane");
    Check(document && nested && probe(&ctx) == ERROR_NOT_SUPPORTED, "leave work pane to NetUI");
    DestroyWindow(nested);
    Check(!probe(&ctx) && !attach(&ctx) && !IsWindowVisible(root), "system heading before first show");
    RemovePropW(root, PendingShowProperty);
    RemovePropW(root, RequestProperty);
    auto ready = [&](bool mirror) {
        auto menu = GetMenu(root);
        RECT red{}, text{};
        MENUBARINFO info{sizeof(info)};
        TITLEBARINFOEX stock{sizeof(stock)};
        SendMessageW(root, WM_GETTITLEBARINFOEX, 0, LPARAM(&stock));
        return GetMenuItemCount(menu) == 4 && GetMenuItemID(menu, mirror ? 3 : 0) == 0xefa0 &&
               GetMenuItemRect(root, menu, mirror ? 3 : 0, &red) && GetMenuBarInfo(root, OBJID_MENU, 0, &info) &&
               red.left >= info.rcBar.left && red.left - info.rcBar.left < red.right - red.left &&
               GetMenuItemRect(root, menu, mirror ? 0 : 3, &text) && red.right < text.left &&
               (stock.rgstate[2] & 0x8001) == 0x8001 && (stock.rgstate[3] & 0x8001) == 0x8001 &&
               (stock.rgstate[5] & 0x8001) == 0x8001 && GetParent(document) == desk && GetParent(action) == bar;
    };
    if (!GetMenu(root)) return 23;
    ShowWindow(root, SW_SHOWNORMAL);
    UpdateWindow(root);
    Check(ready(false) && PaintedLamps(root, {redDot,yellowDot,greenDot}), "left row and retired system controls");
    SendMessageW(action, BM_CLICK, 0, 0);
    Check(commands == 1 && !closes, "business command with same id as close");
    DestroyWindow(tools);
    tools = pane(dock, L"MsoCommandBar");
    SendMessageW(root, WM_THEMECHANGED, 0, 0);
    Check(ready(false) && IsWindowVisible(tools), "toolbar reconstruction and theme");
    KeyboardLamp(root, 2);
    Check(IsZoomed(root) && ready(false), "maximize frame with document");
    KeyboardLamp(root, 2);
    Check(!IsZoomed(root) && ready(false), "restore frame with document");
    auto peer = CreateWindowExW(WS_EX_CLIENTEDGE, L"Sheet", L"Peer",
                                WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_THICKFRAME,
                                0, 0, 180, 100, desk, nullptr, instance, nullptr);
    const auto active = GetWindowLongW(document, GWL_STYLE);
    const auto inactive = GetWindowLongW(peer, GWL_STYLE);
    auto select = [&] { SendMessageW(root, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(GetMenu(root))); };
    for (bool queued : {false, true}) {
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        select();
        if (queued) SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        SetWindowLongW(document, GWL_STYLE, active & ~WS_SYSMENU);
        SetWindowLongW(peer, GWL_STYLE, inactive | WS_SYSMENU | WS_MAXIMIZEBOX);
        SetWindowLongW(peer, GWL_STYLE, inactive);
        SetWindowLongW(document, GWL_STYLE, active);
        if (!queued) {
            select();
            SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        }
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(!closes && IsWindowVisible(peer) && IsWindowVisible(document) && ready(false),
              queued ? "handoff cancels queued close" : "handoff cancels reselected close");
    }
    auto resize = [](HWND h, int width, int height) {
        return SetWindowPos(h, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    for (bool queued : {false, true}) {
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        select();
        if (queued) SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        bool changed = resize(document, 360, 150) && resize(document, 210, 96);
        if (!queued) {
            select();
            SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        }
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(changed && !closes && !IsZoomed(document) && ready(false),
              queued ? "resized child cancels queued close" : "document zoom cancels reselected close");
    }
    SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
    select();
    resize(peer, 185, 100);
    SetWindowPos(document, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowLongW(peer, GWL_STYLE, inactive ^ WS_CLIPCHILDREN);
    SetWindowLongW(peer, GWL_STYLE, inactive);
    ShowWindow(tools, SW_HIDE);
    ShowWindow(tools, SW_SHOWNA);
    SendMessageW(root, WM_EXITMENULOOP, 0, 0);
    SendMessageW(root, WM_COMMAND, 0xefa0, 0);
    Check(closes == 1 && commands == 1, "inactive resize, stacking and toolbar changes keep fresh close");
    closes = 0;
    KeyboardLamp(root, 0);
    Check(closes == 1 && commands == 1, "host may veto close");
    SetWindowLongW(root, GWL_EXSTYLE, GetWindowLongW(root, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    SendMessageW(root, WM_THEMECHANGED, 0, 0);
    Check(ready(true), "physical left in mirrored frame");
    Check(SendMessageW(root, DetachMessage(), WPARAM(owner), 0) == Acknowledged &&
          !GetMenu(root) && (GetWindowLongW(root, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
          GetParent(tools) == dock && GetParent(document) == desk && IsWindowEnabled(action), "restore frame only");
    DestroyWindow(root);
    printf("command bars checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
int XuiFrame(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = Proc;
    for (auto name : {L"OuterFrame", L"CommandBand", L"PageView", L"vmware.TabStrip", L"PagePane", L"wui.unibar.Bar", L"wui.unibar.Toolbar", L"xui::TForm"}) {
        wc.lpszClassName = name;
        if (!RegisterClassW(&wc)) return 21;
    }
    auto child = [=](HWND parent, PCWSTR name, UINT id = 0) {
        return CreateWindowW(name,L"",WS_VISIBLE|WS_CHILD,0,0,210,36,parent,HMENU(UINT_PTR(id)),instance,nullptr);
    };
    auto root = CreateWindowW(L"OuterFrame",L"Workbench", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,CW_USEDEFAULT,
                              820,480,nullptr,nullptr,instance,nullptr);
    if (!root) return 22;
    AdapterContextV1 ctx{};
    ctx.window = root;
    ctx.owner = owner;
    ctx.adapterId = 301;
    auto band = child(root,L"CommandBand");
    auto bar = child(band,L"wui.unibar.Bar");
    auto form = child(bar,L"xui::TForm");
    auto action = child(form,L"BUTTON",0xefa0);
    auto detached = child(band,L"wui.unibar.Toolbar");
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"unrelated form and toolbar");
    // During a skin change the previous bar can outlive its form.
    auto retiring = child(band,L"wui.unibar.Bar");
    auto oldTools = child(retiring,L"wui.unibar.Toolbar");
    SetWindowPos(retiring,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    Check(oldTools && GetWindow(band,GW_CHILD)==retiring && probe(&ctx)==ERROR_NOT_SUPPORTED,
          "never pair toolbar and form across sibling bars");
    auto tools = child(bar,L"wui.unibar.Toolbar");
    Check(!probe(&ctx) && !GetMenu(root),"complete second bar while previous bar retires");
    const auto fixedStyle = GetWindowLongW(root,GWL_STYLE) & ~(WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX);
    SetWindowLongW(root,GWL_STYLE,fixedStyle & ~WS_SYSMENU);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && !GetMenu(root),"no synthetic close on a control-free frame");
    SetWindowLongW(root,GWL_STYLE,fixedStyle);
    Check(!probe(&ctx) && !GetMenu(root),"recognize a fixed command bar frame before show");
    SetWindowLongW(root,GWL_STYLE,fixedStyle|WS_OVERLAPPEDWINDOW);

    auto menu = MakeMenu();
    SetMenu(root,menu);
    Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenuItemCount(menu)==3,"existing menu not ours");
    SetMenu(root,nullptr);
    SetPropW(root,RequestProperty,owner);
    if (attach(&ctx)) return 23;
    RemovePropW(root,RequestProperty);
    auto ready = [root](bool rtl) {
        auto row = GetMenu(root);
        RECT red{}, green{}, text{};
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(root,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
        return (GetWindowLongW(root,GWL_STYLE) & WS_CAPTION)==WS_BORDER && GetMenuItemCount(row)==4 &&
            GetMenuItemID(row,rtl?3:0)==0xefa0 && GetMenuItemID(row,rtl?2:1)==0xefa1 &&
            GetMenuItemID(row,rtl?1:2)==0xefa2 && GetMenuItemID(row,rtl?0:3)==0xefa3 &&
            GetMenuItemRect(root,row,rtl?3:0,&red) && GetMenuItemRect(root,row,rtl?1:2,&green) &&
            GetMenuItemRect(root,row,rtl?0:3,&text) && red.left < red.right && red.right <= green.left &&
            green.right <= text.left && red.top==text.top && (info.rgstate[5]&0x8001)==0x8001 &&
            (info.rgstate[2]&0x8001)==0x8001 && (info.rgstate[3]&0x8001)==0x8001;
    };
    Check(ready(false) && !IsWindowVisible(root),"row prior to first show");
    auto initialMenu = GetMenu(root);
    DestroyWindow(retiring);
    Check(ready(false) && GetMenu(root)==initialMenu && GetParent(tools)==bar,
          "retiring bar removal keeps original caption and live toolbar");
    ShowWindow(root,SW_SHOWNORMAL);
    UpdateWindow(root);
    Check(PaintedLamps(root,{redDot,yellowDot,greenDot}),"visible XUI lights");
    Check(ready(false) && GetParent(tools)==bar && GetParent(form)==bar,"title outside command bar");
    SendMessageW(action,BM_CLICK,0,0);
    Check(commands==1 && closes==0 && IsWindowEnabled(action),"form button with overlapping ID");
    auto view = child(root,L"PageView");
    auto strip = child(view,L"vmware.TabStrip");
    auto pane = child(view,L"PagePane");
    auto page = child(pane,L"#32770");
    auto sidebar = child(band,L"#32770");
    Check(strip && page && sidebar && IsWindowVisible(page),"XUI active page beside tab strip");
    for (bool replace : {false, true}) {
        auto select = [&] { SendMessageW(root, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(initialMenu)); };
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        select();
        if (replace) {
            SendMessageW(root, WM_EXITMENULOOP, 0, 0);
            DestroyWindow(page);
            page = child(pane,L"#32770");
        } else {
            ShowWindow(page, SW_HIDE);
            ShowWindow(page, SW_SHOWNA);
            select();
            SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        }
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(!closes && IsWindowVisible(page) && GetMenu(root)==initialMenu && ready(false),
              replace ? "replaced page cancels queued close" : "page round trip cancels repeated close");
        closes = 0;
    }
    SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
    SendMessageW(root, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(initialMenu));
    ShowWindow(sidebar,SW_HIDE);
    SendMessageW(root, WM_EXITMENULOOP, 0, 0);
    SendMessageW(root, WM_COMMAND, 0xefa0, 0);
    Check(closes==1 && commands==1 && IsWindowEnabled(action),"unrelated sidebar leaves fresh close intact");
    closes = 0;
    for (bool tracking : {false, true}) {
        auto select = [&] { SendMessageW(root, WM_MENUSELECT, MAKEWPARAM(0xefa0, MF_MOUSESELECT), LPARAM(initialMenu)); };
        SendMessageW(root, WM_ENTERMENULOOP, 0, 0);
        select();
        if (!tracking) SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        RECT r{}, moved{};
        constexpr UINT flags = SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER;
        Check(GetWindowRect(root, &r) && SetWindowPos(root, nullptr, r.left+32, r.top, 0, 0, flags) &&
              GetWindowRect(root, &moved) && moved.left != r.left &&
              SetWindowPos(root, nullptr, r.left, r.top, 0, 0, flags), "move workbench and return");
        if (tracking) {
            select();
            SendMessageW(root, WM_EXITMENULOOP, 0, 0);
        }
        SendMessageW(root, WM_COMMAND, 0xefa0, 0);
        Check(!closes && commands==1 && GetMenu(root)==initialMenu, tracking ?
              "move cancels repeated red" : "move cancels queued red without a form action");
        closes=0;
    }
    KeyboardLamp(root,0);
    Check(closes==1 && IsWindow(root),"close veto");
    KeyboardLamp(root,2);
    Check(IsZoomed(root) && ready(false),"maximize");
    CheckFrameArea(root);
    // WUI repeats the fullscreen show after the maximized nonclient
    // layout has already been restored by the style transition.
    MONITORINFO monitor{sizeof(monitor)};
    WINDOWINFO before{sizeof(before)}, after{sizeof(after)};
    const auto &screen = monitor.rcMonitor;
    Check(GetMonitorInfoW(MonitorFromWindow(root, MONITOR_DEFAULTTONEAREST), &monitor) &&
          GetWindowInfo(root, &before) &&
          SetWindowPos(root, nullptr, screen.left, screen.top, screen.right-screen.left, screen.bottom-screen.top,
                       SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW) &&
          GetWindowInfo(root, &after) && EqualRect(&before.rcWindow, &after.rcWindow) &&
          EqualRect(&before.rcClient, &after.rcClient) && ready(false), "repeated show retains maximized client");
    KeyboardLamp(root,2);
    Check(!IsZoomed(root) && ready(false),"restore");
    KeyboardLamp(root,1);
    Check(IsIconic(root),"minimize");
    ShowWindow(root,SW_RESTORE);
    auto row = GetMenu(root);
    DestroyWindow(bar);
    bar = child(band,L"wui.unibar.Bar");
    tools = child(bar,L"wui.unibar.Toolbar");
    form = child(bar,L"xui::TForm");
    action = child(form,L"BUTTON",0xefa0);
    SendMessageW(root, WM_THEMECHANGED,0,0);
    SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)|WS_CAPTION);
    Check(ready(false) && GetMenu(root)==row && IsWindowVisible(tools),"bar rebuild and style refresh");
    SendMessageW(action,BM_CLICK,0,0);
    Check(commands==2 && closes==1,"replacement action");
    SetWindowLongW(root,GWL_STYLE,(GetWindowLongW(root,GWL_STYLE)&~WS_OVERLAPPEDWINDOW)|WS_POPUP);
    Check(!GetMenu(root) && !(GetWindowLongW(root,GWL_STYLE)&WS_CAPTION),"borderless mode");
    SetWindowLongW(root,GWL_STYLE,(GetWindowLongW(root,GWL_STYLE)&~WS_POPUP)|WS_OVERLAPPEDWINDOW);
    Check(ready(false),"leave borderless mode");
    SetMenu(root,menu);
    Check(GetMenu(root)==menu && GetMenuItemCount(menu)==3 &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"yield to application menu");
    SetMenu(root,nullptr);
    Check(ready(false),"menu released by host");
    DestroyMenu(menu);
    SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    Check(ready(true),"RTL order");
    const auto managed=GetWindowLongW(root,GWL_STYLE);
    const auto limited=managed & ~(WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX);
    auto restricted=[&](UINT second) {
        const auto menu=GetMenu(root);
        const int red=second ? 2 : 1;
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(root,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
        return GetMenuItemCount(menu)==red+1 && GetMenuItemID(menu,red)==0xefa0 &&
               (!second || GetMenuItemID(menu,1)==second) && GetMenuItemID(menu,0)==0xefa3 &&
               (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER &&
               (info.rgstate[5]&0x8001)==0x8001 && GetParent(action)==form && IsWindowEnabled(action);
    };
    SetWindowLongW(root,GWL_STYLE,limited|WS_MINIMIZEBOX);
    Check(restricted(0xefa1),"fixed mirrored frame retains minimize only");
    SetWindowLongW(root,GWL_STYLE,limited);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    Check(restricted(0),"close-only after theme change");
    SendMessageW(action,BM_CLICK,0,0);
    Check(commands==3 && closes==1,"business action remains independent on fixed frame");
    SetWindowLongW(root,GWL_STYLE,limited|WS_MAXIMIZEBOX);
    Check(restricted(0xefa2),"maximize without minimize or sizing border");
    SendMessageW(root,WM_ENTERMENULOOP,0,0);
    SendMessageW(root,WM_MENUSELECT,MAKEWPARAM(0xefa2,MF_MOUSESELECT),LPARAM(GetMenu(root)));
    SetWindowLongW(root,GWL_STYLE,limited);
    SetWindowLongW(root,GWL_STYLE,managed);
    SendMessageW(root,WM_EXITMENULOOP,0,0);
    SendMessageW(root,WM_COMMAND,0xefa2,0);
    Check(!IsZoomed(root) && ready(true),"restoring permissions rejects the old zoom request");
    Check(IsWindow(detached) && IsWindowEnabled(tools) && GetParent(action)==form,"untouched siblings");
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
          (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          (GetWindowLongW(root,GWL_EXSTYLE)&WS_EX_LAYOUTRTL) && IsWindowVisible(form),"restore latest style");
    // Frameworks can save the currently managed style verbatim instead
    // of reconstructing WS_OVERLAPPEDWINDOW when exiting full screen.
    SetPropW(root,RequestProperty,owner);
    Check(!attach(&ctx),"reattach mirrored workbench");
    RemovePropW(root,RequestProperty);
    const auto saved=GetWindowLongW(root,GWL_STYLE);
    const auto fullscreen=(saved&~WS_OVERLAPPEDWINDOW)|WS_POPUP;
    SetWindowLongW(root,GWL_STYLE,fullscreen);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    SetWindowLongW(root,GWL_STYLE,saved);
    Check(ready(true) && IsWindowEnabled(action),"saved style restores title row");
    const auto fixed=saved & ~(WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX);
    SetWindowLongW(root,GWL_STYLE,fullscreen);
    SetWindowLongW(root,GWL_STYLE,fixed|WS_MINIMIZEBOX);
    Check(restricted(0xefa1),"return from fullscreen with a fixed minimize-only frame");
    SetWindowLongW(root,GWL_STYLE,fullscreen);
    SendMessageW(root,WM_THEMECHANGED,0,0);
    SetWindowLongW(root,GWL_STYLE,fixed|WS_MAXIMIZEBOX);
    Check(restricted(0xefa2),"same count, different command on fullscreen return");
    SetWindowLongW(root,GWL_STYLE,saved|WS_CAPTION);
    Check(ready(true) && GetParent(action)==form,"all controls return on explicit caption refresh");
    SetWindowLongW(root,GWL_STYLE,fullscreen);
    Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
          !GetMenu(root) && !(GetWindowLongW(root,GWL_STYLE)&WS_CAPTION),"detach in fullscreen");
    SetWindowLongW(root,GWL_STYLE,fixed);
    constexpr DWORD restoredMask=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_THICKFRAME;
    Check(!GetMenu(root) && (GetWindowLongW(root,GWL_STYLE)&restoredMask)==(WS_CAPTION|WS_SYSMENU) &&
          IsWindowVisible(tools),"detached fullscreen returns to native close-only caption");
    SetWindowLongW(root,GWL_STYLE,saved);
    Check((GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER,"one-shot restore only");
    DestroyWindow(root);
    printf("xui checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
// Optional replay of the actual component hierarchy. Only the USER32
// boundary is reproduced. No VCL code, scripts or installer actions run.
struct FormEvents {
    int close{}, minimize{}, about{}, button{}, mixedPaint{}, leaked{};
    HWND page{}, cancel{};
};
LRESULT CALLBACK FormProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto state = reinterpret_cast<FormEvents*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (state) {
        if (msg == WM_NCPAINT && GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION)
            ++state->mixedPaint;
        if (msg == WM_CLOSE) { ++state->close; return 0; }
        if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_MINIMIZE) { ++state->minimize; return 0; }
        if (msg == WM_SYSCOMMAND && w == 9999) { ++state->about; return 0; }
        if (msg == WM_COMMAND && !l && w == 0xefa0) { ++state->leaked; return 0; }
        if (msg == WM_COMMAND && l && HIWORD(w) == BN_CLICKED) {
            ++state->button;
            if (reinterpret_cast<HWND>(l) == state->page) {
                // TWizardForm.UpdateCurPageButtonVisibility sets SC_CLOSE last.
                const bool allow = !IsWindowEnabled(state->cancel);
                EnableWindow(state->cancel, allow);
                EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND | (allow ? MF_ENABLED : MF_GRAYED));
            }
            return 0;
        }
    }
    return DefWindowProcW(h,msg,w,l);
}
LRESULT CALLBACK StackProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_COMMAND && l)
        // VCL can consume the notification in the parent stack and
        // invoke the form's event directly, without a top-level WM_COMMAND.
        return FormProc(GetAncestor(h,GA_ROOT),msg,w,l);
    return DefWindowProcW(h,msg,w,l);
}
int FixedForms(PCWSTR file, AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    std::wifstream input(file);
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW button{};
    if (!GetClassInfoW(nullptr, L"BUTTON", &button)) return 10;
    button.lpszClassName = L"TNewButton";
    button.hInstance = instance;
    if (!RegisterClassW(&button)) return 11;
    int total{}, count{};
    bool taskSeen{}, sharedSeen{}, progressSeen{}, legacySharedSeen{};
    // '+' selects a single wizard with WizardResizable in its header.
    const bool sizeable = input.peek() == L'+';
    if (sizeable) input.get();
    while (input >> count) {
        if (count < 1 || count > 512) return 12;
        ++total;
        std::vector<HWND> tree(count);
        std::wstring name;
        int parent{};
        if (!(input >> name >> parent) || parent != -1) return 13;
        const bool wizard = name == L"TWizardForm";
        if (sizeable && !wizard) return 21;
        const bool background = name == L"TMainForm";
        const bool task = name == L"TTaskDialogForm";
        const bool shared = name == L"TUninstallSharedFileForm";
        const bool progress = name == L"TUninstallProgressForm";
        const bool legacyShared = name == L"TUninstSharedFileForm";
        const bool noClose = progress || shared || legacyShared;
        legacySharedSeen |= legacyShared;
        progressSeen |= progress;
        taskSeen |= task;
        sharedSeen |= shared;
        WNDCLASSW form{};
        form.hInstance = instance;
        form.lpszClassName = name.c_str();
        form.lpfnWndProc = FormProc;
        // The uninstall forms add this in CreateParams, outside the DFM.
        if (noClose) form.style |= CS_NOCLOSE;
        if (!RegisterClassW(&form)) return 14;
        FormEvents state;
        const auto flags = (sizeable ? WS_THICKFRAME : WS_POPUP) | WS_CAPTION | WS_SYSMENU |
                           (wizard ? WS_MINIMIZEBOX : 0);
        // TSetupForm flips its controls separately from the window layout.
        constexpr DWORD reading = WS_EX_RTLREADING | WS_EX_RIGHT | WS_EX_LEFTSCROLLBAR;
        HWND root = tree[0] = CreateWindowExW(reading | (wizard ? 0 : WS_EX_DLGMODALFRAME), name.c_str(), L"\u05d4\u05ea\u05e7\u05e0\u05d4 5.5",
            flags, CW_USEDEFAULT, CW_USEDEFAULT, 640, 420, owner, nullptr, instance, &state);
        if (!root) return 15;
        AdapterContextV1 ctx{};
        ctx.window = root;
        ctx.owner = owner;
        ctx.adapterId = 301;
        Check(probe(&ctx) == ERROR_NOT_SUPPORTED && !GetMenu(root), "no early form claim");
        HWND action{};
        for (int i=1; i<count; ++i) {
            std::wstring kind;
            if (!(input >> kind >> parent) || parent < 0 || parent >= i || !tree[parent]) return 16;
            if (kind == L"TBevel" || kind == L"TBitmapImage") continue; // no HWND
            // Recreate the toolkit class hierarchy. Only the button needs
            // interactive control behavior for the application-command check.
            WNDCLASSW control{};
            if (!GetClassInfoW(instance,kind.c_str(),&control)) {
                control.hInstance = instance;
                control.lpszClassName = kind.c_str();
                control.lpfnWndProc = kind == L"TStackPanel" ? StackProc : DefWindowProcW;
                if (!RegisterClassW(&control)) return 17;
            }
            tree[i] = CreateWindowW(kind.c_str(),L"",WS_VISIBLE | WS_CHILD,0,0,60,20,
                                    tree[parent],HMENU(INT_PTR(i)),instance,nullptr);
            if (!tree[i]) return 18;
            if (task && kind == L"TNewButton") {
                if (!state.page) {
                    Check(probe(&ctx)==ERROR_NOT_SUPPORTED,"command stack alone is not a task dialog");
                    state.page=tree[i];
                }
                action=tree[i];
            }
            if (!parent && kind == L"TNewButton") {
                if (wizard && !state.page) state.page = tree[i];
                action = tree[i];
            }
        }
        if (background) {
            Check(!IsWindowVisible(root) && probe(&ctx)==ERROR_NOT_SUPPORTED, "hidden application form");
            DestroyWindow(root);
            continue;
        }
        if (progress && action) EnableWindow(action,FALSE);
        if (!action || !SetPropW(root,RequestProperty,owner) || probe(&ctx) || attach(&ctx)) return 19;
        RemovePropW(root,RequestProperty);
        ShowWindow(root,SW_SHOWNORMAL);
        UpdateWindow(root);
        auto ready = [&](bool mirrored, bool min) {
            const auto menu = GetMenu(root);
            const int last = min ? 2 : 1;
            RECT red{}, text{}, bounds{};
            const auto ex = GetWindowLongW(root,GWL_EXSTYLE);
            return (ex & reading)==reading && !!(ex & WS_EX_LAYOUTRTL)==mirrored &&
                GetWindowRect(root,&bounds) && GetMenuItemCount(menu)==last+1 && GetMenuItemID(menu,mirrored ? last : 0)==0xefa0 &&
                (!min || GetMenuItemID(menu,1)==0xefa1) && GetMenuItemID(menu,mirrored ? 0 : last)==0xefa3 &&
                GetMenuItemRect(root,menu,mirrored ? last : 0,&red) &&
                GetMenuItemRect(root,menu,mirrored ? 0 : last,&text) && red.left < red.right &&
                red.left >= bounds.left && red.left - bounds.left <= GetSystemMetrics(SM_CXSIZEFRAME)+GetSystemMetrics(SM_CXMENUSIZE) &&
                red.right <= text.left && red.top == text.top && (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
        };
        Check(ready(false,wizard),"form command count");
        if (noClose) {
            const auto closeDisabled = [&] {
                const UINT flags = GetMenuState(GetMenu(root),0xefa0,MF_BYCOMMAND);
                return flags != UINT(-1) && (flags & MFS_DISABLED);
            };
            Check(closeDisabled(),"uninstall form starts with close disabled");
            SelectLamp(root,0xefa0);
            if (progress) {
                Check(!IsWindowEnabled(action),"progress cancel remains disabled");
            } else {
                for (const auto child : tree)
                    if (child && GetParent(child)==root && GetClassWord(child,GCW_ATOM)==GetClassWord(action,GCW_ATOM))
                        SendMessageW(child,BM_CLICK,0,0);
                Check(state.button==4,"all shared file choices still reach the form");
            }
            Check(!state.close && !state.leaked,"disabled close stays local");
            SendMessageW(root,WM_THEMECHANGED,0,0);
            SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)|WS_CAPTION);
            SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
            Check(ready(true,false) && closeDisabled() && !state.mixedPaint,"uninstall refresh keeps close disabled");
            Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
                  (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
                  (GetClassLongW(root,GCL_STYLE)&CS_NOCLOSE) && bool(IsWindowEnabled(action))==!progress,
                  "restore uninstall frame");
            printf("form=%ls buttons=%d close=%d mixedPaint=%d\n",name.c_str(),state.button,state.close,state.mixedPaint);
            DestroyWindow(root);
            continue;
        }
        if (sizeable) {
            const auto row = GetMenu(root);
            RECT bounds{};
            GetWindowRect(root,&bounds);
            Check(SendMessageW(root,WM_NCHITTEST,0,MAKELPARAM(bounds.right-2,(bounds.top+bounds.bottom)/2))==HTRIGHT,
                  "wizard sizing edge");
            SetWindowPos(root,nullptr,0,0,780,480,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            GetWindowRect(root,&bounds);
            Check(bounds.right-bounds.left==780 && bounds.bottom-bounds.top==480 &&
                  ready(false,true) && GetMenu(root)==row,"resize preserves two commands");
            SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)&~WS_THICKFRAME);
            Check(ready(false,true) && GetMenu(root)==row,"fixed wizard keeps row");
            SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)|WS_THICKFRAME);
            Check(ready(false,true) && GetMenu(root)==row,"sizeable wizard keeps row");
        }
        SendMessageW(action,BM_CLICK,0,0);
        Check(state.button==1,"body button");
        KeyboardLamp(root,0);
        Check(state.close==1 && IsWindow(root),"application veto");
        auto sys = GetSystemMenu(root,FALSE);
        EnableWindow(action,FALSE);
        EnableMenuItem(sys,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
        SendMessageW(root,WM_INITMENU,WPARAM(GetMenu(root)),0);
        Check((GetMenuState(GetMenu(root),0,MF_BYPOSITION)&MFS_DISABLED)!=0,"cancel disabled");
        SelectLamp(root,0xefa0);
        Check(state.close==1 && !IsWindowEnabled(action),"denied close");
        EnableWindow(action,TRUE);
        EnableMenuItem(sys,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
        SendMessageW(root,WM_INITMENU,WPARAM(GetMenu(root)),0);
        if (wizard || task) {
            if (!state.page || state.page == action) return 20;
            state.cancel = action;
            const auto menu = GetMenu(root);
            SendMessageW(root,WM_ENTERMENULOOP,0,0);
            SendMessageW(root,WM_MENUSELECT,0xefa0,LPARAM(menu));
            SendMessageW(root,WM_EXITMENULOOP,0,0);
            SendMessageW(state.page,BM_CLICK,0,0);
            const bool locked = !IsWindowEnabled(action) && (GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED);
            SendMessageW(state.page,BM_CLICK,0,0);
            const bool unlocked = IsWindowEnabled(action) && !(GetMenuState(menu,0,MF_BYPOSITION)&MFS_DISABLED);
            SendMessageW(root,WM_COMMAND,0xefa0,0);
            Check(locked && unlocked && state.button==3 && GetMenu(root)==menu,"page permissions without menu initialization");
            Check(state.close==1 && !state.leaked,"expired page command");
            printf("page locked=%d unlocked=%d buttons=%d staleClose=%d leaked=%d\n",
                   locked,unlocked,state.button,state.close-1,state.leaked);
        }
        if (wizard) {
            AppendMenuW(sys,MF_STRING,9999,L"About");
            SendMessageW(root,WM_SYSCOMMAND,9999,0);
            KeyboardLamp(root,1);
            Check(state.about==1 && state.minimize==1 && !IsIconic(root),"application commands");
            SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)&~WS_MINIMIZEBOX);
            Check(ready(false,false),"remove minimize");
            SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)|WS_MINIMIZEBOX);
        }
        SendMessageW(root,WM_THEMECHANGED,0,0);
        SetWindowLongW(root,GWL_STYLE,GetWindowLongW(root,GWL_STYLE)|WS_CAPTION);
        SetWindowLongW(root,GWL_EXSTYLE,GetWindowLongW(root,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
        Check(ready(true,wizard) && state.mixedPaint==0,"mirror and caption refresh");
        if (task) {
            // A page can replace its controls without changing the theme.
            const auto current=GetMenu(root);
            SendMessageW(root,WM_ENTERMENULOOP,0,0);
            SendMessageW(root,WM_MENUSELECT,0xefa0,LPARAM(current));
            SendMessageW(root,WM_EXITMENULOOP,0,0);
            const auto previous=GetParent(state.page);
            const auto panel=GetParent(previous);
            auto stack=CreateWindowW(L"TStackPanel",L"",WS_CHILD|WS_VISIBLE,0,0,80,32,
                                     panel,nullptr,instance,nullptr);
            state.page=CreateWindowW(L"TNewButton",L"",WS_CHILD|WS_VISIBLE,0,0,60,20,
                                     stack,HMENU(INT_PTR(100)),instance,nullptr);
            Check(stack && state.page && DestroyWindow(previous),"replace task commands");
            SendMessageW(state.page,BM_CLICK,0,0);
            Check(!IsWindowEnabled(action) && (GetMenuState(GetMenu(root),1,MF_BYPOSITION)&MFS_DISABLED),
                  "replacement stack revokes close");
            SendMessageW(state.page,BM_CLICK,0,0);
            Check(IsWindowEnabled(action) && state.button==5 && ready(true,false) &&
                  !(GetMenuState(GetMenu(root),1,MF_BYPOSITION)&MFS_DISABLED),"replacement stack enables close");
            SendMessageW(root,WM_COMMAND,0xefa0,0);
            Check(state.close==1 && !state.leaked && GetMenu(root)==current,"discard pre-rebuild close");
            Check(DestroyWindow(stack),"retire stack before recreation");
            Pump();
            SendMessageW(root,WM_THEMECHANGED,0,0);
            Pump();
            Check(GetMenu(root)==current && ready(true,false),"retain caption between asynchronous pages");
            stack=CreateWindowExW(WS_EX_NOPARENTNOTIFY,L"TStackPanel",L"",WS_CHILD|WS_VISIBLE,0,0,80,32,
                                panel,nullptr,instance,nullptr);
            Pump();
            state.page=CreateWindowExW(WS_EX_NOPARENTNOTIFY,L"TNewButton",L"",WS_CHILD|WS_VISIBLE,0,0,60,20,
                                     stack,HMENU(INT_PTR(101)),instance,nullptr);
            Pump();
            SendMessageW(state.page,BM_CLICK,0,0);
            Check(!IsWindowEnabled(action) && (GetMenuState(current,1,MF_BYPOSITION)&MFS_DISABLED),
                  "late replacement revokes close");
            SendMessageW(state.page,BM_CLICK,0,0);
            Check(IsWindowEnabled(action) && state.button==7 && GetMenu(root)==current &&
                  !(GetMenuState(current,1,MF_BYPOSITION)&MFS_DISABLED),"late replacement enables close");
        }
        SelectLamp(root,0xefa0);
        Check(state.close==2,"new close after refresh");
        if (task) {
            Check(DestroyWindow(GetParent(state.page)),"detach while awaiting next page");
            Pump();
        }
        Check(SendMessageW(root,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(root) &&
              (GetWindowLongW(root,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              (GetWindowLongW(root,GWL_EXSTYLE)&(reading|WS_EX_LAYOUTRTL))==(reading|WS_EX_LAYOUTRTL) &&
              IsWindowEnabled(action),"restore latest frame");
        if (sizeable)
            Check((GetWindowLongW(root,GWL_STYLE)&WS_OVERLAPPEDWINDOW)==(WS_OVERLAPPEDWINDOW&~WS_MAXIMIZEBOX),
                  "restore sizing without maximize");
        if (task) {
            const auto child=CreateWindowW(L"TPanel",L"",WS_CHILD,0,0,80,32,root,nullptr,instance,nullptr);
            Pump();
            Check(child && !GetMenu(root) && state.mixedPaint==0,"no late attachment or mixed caption");
            SendMessageW(action,BM_CLICK,0,0);
            Check(state.button==8 && !GetMenu(root),"detached body command");
        }
        printf("form=%ls components=%d lights=%d applicationMinimize=%d veto=%d mixedPaint=%d\n",
               name.c_str(),count,wizard?2:1,state.minimize,state.close,state.mixedPaint);
        DestroyWindow(root);
    }
    Check(sizeable ? total==1 : (total==3 && progressSeen && sharedSeen && legacySharedSeen) ||
          total==7 || (total==9 && taskSeen && sharedSeen),"all form resources");
    printf("forms=%d checks=%d failures=%d\n",total,checks,failures);
    return failures ? 1 : 0;
}
}
#ifndef STYLER_TEST_WTL
// Read only the frame structure and integrity levels. The system launcher
// hands off to a separate process, which may run above the test controller.
static DWORD IntegrityLevel(HANDLE process) {
    HANDLE token{};
    if (!OpenProcessToken(process,TOKEN_QUERY,&token)) return 0;
    alignas(TOKEN_MANDATORY_LABEL) BYTE data[sizeof(TOKEN_MANDATORY_LABEL)+SECURITY_MAX_SID_SIZE]{};
    DWORD size{},level{};
    if (GetTokenInformation(token,TokenIntegrityLevel,data,sizeof(data),&size)) {
        auto sid=reinterpret_cast<TOKEN_MANDATORY_LABEL*>(data)->Label.Sid;
        level=*GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
    }
    CloseHandle(token);
    return level;
}
static int ObserveDirectUIReport() {
    wchar_t desktop[128]{},system[MAX_PATH]{};
    DWORD size{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desktop,sizeof(desktop),&size) ||
        !std::wstring_view(desktop).starts_with(L"WindowChanger-StartupTest-Capture-") ||
        FindWindowW(L"WdcWindow",nullptr) || !GetSystemDirectoryW(system,MAX_PATH)) return 2;
    auto path=std::wstring(system)+L"\\resmon.exe";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)) return 3;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    HWND root{};
    for (int i=0;i<100;++i) {
        root=FindWindowW(L"WdcWindow",nullptr);
        if (root && IsWindowVisible(root)) break;
        Sleep(50);
    }
    if (!root || !IsWindowVisible(root)) return 4;
    DWORD pid{};
    GetWindowThreadProcessId(root,&pid);
    auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    auto level=process ? IntegrityLevel(process) : 0;
    if (process) CloseHandle(process);
    auto local=IntegrityLevel(GetCurrentProcess());
    bool report=styler::native_frame::ReportFrame(root,L"WdcWindow",false);
    printf("controller-level=%lu window-level=%lu menu=%d report=%d\n",
           local,level,GetMenuItemCount(GetMenu(root)),report);
    if (local && level && level<=local) PostMessageW(root,WM_CLOSE,0,0);
    return report ? 0 : 5;
}

#endif
namespace native_fields {
bool customHit{};
LRESULT CALLBACK FieldProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (customHit && m == WM_NCHITTEST) return HTCLIENT;
    return Proc(h,m,w,l);
}
int Run(AdapterProbeV1 probe, AdapterAttachV1 attach, HWND owner) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=FieldProc;
    wc.lpszClassName=L"WTWindow";
    if (!RegisterClassW(&wc)) return 20;
    wc.lpfnWndProc=DefWindowProcW;
    for (auto name : {L"_EL_Label",L"_EL_PicBox",L"CPageControl"}) {
        wc.lpszClassName=name;
        if (!RegisterClassW(&wc)) return 21;
    }
    for (int mode : {0,1,2,3}) {
        const int variant=mode==3 ? 1 : mode;
        DWORD style=WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN;
        if (variant) style|=WS_MINIMIZEBOX;
        if (variant==2) style|=WS_MAXIMIZEBOX|WS_THICKFRAME;
        HWND form=CreateWindowW(L"WTWindow",L"Fields",style,100,90,530,315,nullptr,nullptr,wc.hInstance,nullptr);
        if (!form) return 22;
        HMENU originalMenu=mode==3 ? CreateMenu() : nullptr;
        if (mode==3 && (!originalMenu || !SetMenu(form,originalMenu))) return 24;
        auto control=[&](LPCWSTR cls, int y) {
            return CreateWindowW(cls,L"Test",WS_VISIBLE|WS_CHILD,14,y,148,28,form,nullptr,wc.hInstance,nullptr);
        };
        AdapterContextV1 ctx{};
        ctx.window=form;
        ctx.adapterId=301;
        ctx.owner=owner;
        SetPropW(form,RequestProperty,owner);
        ShowWindow(form,SW_SHOWNORMAL);
        auto label=control(L"_EL_Label",6);
        auto action=control(L"Button",80);
        Check(label && action && probe(&ctx)==ERROR_NOT_SUPPORTED,"label and button alone are insufficient");
        auto field=control(L"Edit",42);
        if (!field) return 23;
        for (auto cls : {L"_EL_PicBox",L"CPageControl"}) {
            auto picture=control(cls,116);
            Check(picture && probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(form)==originalMenu,"leave graphic layouts alone");
            DestroyWindow(picture);
        }
        customHit=true;
        Check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(form)==originalMenu,"custom caption hit rejected");
        customHit=false;
        const PageBounds original(form);
        RECT before{},after{};
        GetWindowRect(field,&before);
        TITLEBARINFOEX native{sizeof(native)};
        SendMessageW(form,WM_GETTITLEBARINFOEX,0,LPARAM(&native));
        const auto r=native.rgrect[5];
        auto hit=[&] {return SendMessageW(form,WM_NCHITTEST,0,MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2));};
        Check(!IsRectEmpty(&r) && hit()==HTCLOSE,"system close present");
        const auto result=probe(&ctx);
        Check(!result && GetMenu(form)==originalMenu,"read-only native form probe");
        if (result || attach(&ctx)) { DestroyWindow(form); continue; }
        UpdateWindow(form);
        const auto gray=RGB(150,150,150);
        Check(PaintedLamps(form,{redDot,variant?yellowDot:gray,variant==2?greenDot:gray}),"field command colors");
        Check(original.retained(form) && GetWindowRect(field,&after) && EqualRect(&before,&after),"field body retained");
        Check(hit()==HTCAPTION,"retired close becomes drag");
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(form,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
        for (int part : {2,3,5})
            Check(IsRectEmpty(&info.rgrect[part]) && (info.rgstate[part]&0x8001)==0x8001,"old roles retired");
        const int count=closes;
        SelectLamp(form,0xefa0);
        Check(closes==count+1 && IsWindow(form),"close veto");
        Check(SendMessageW(form,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
              GetMenu(form)==originalMenu && original.retained(form) && hit()==HTCLOSE,"restore original field form");
        DestroyWindow(form);
    }
    printf("native field checks=%d failures=%d\n",checks,failures);
    return failures || checks!=56 ? 1 : 0;
}
} // namespace native_fields

int wmain(int argc, wchar_t **argv) {
#ifndef STYLER_TEST_WTL
    if (argc==2 && !wcscmp(argv[1],L"--inspect-directui-report")) return ObserveDirectUIReport();
#endif
    if (argc != 2 && argc != 3) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#ifdef STYLER_TEST_WTL
    if (argc==2 && !wcscmp(argv[1],L"--wtl-startup")) return IndirectStartup();
#endif
    const bool unaware=argc==3 && (!wcscmp(argv[2],L"--vcl-unaware") || !wcscmp(argv[2],L"--wizard-rim-unaware"));
    if (unaware) SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    auto dll = LoadLibraryW(argv[1]);
    auto probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll, "MacdowsTitleLayoutProbeV1"));
    auto attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll, "MacdowsTitleLayoutAttachV1"));
    if (!probe) probe = reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll, "_MacdowsTitleLayoutProbeV1@4"));
    if (!attach) attach = reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll, "_MacdowsTitleLayoutAttachV1@4"));
    if (!probe || !attach) return 3;
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TkTopLevel";
    wc.lpfnWndProc = Proc;
    RegisterClassW(&wc);
    auto owner = CreateWindowW(L"STATIC", L"", 0,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    if (argc == 3 && !wcscmp(argv[2],L"--net-dialog")) {
        NetDialog(probe,attach,owner);
        DestroyWindow(owner);
        printf("NetUI and SDM checks=%d failures=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    if (argc == 3 && !wcscmp(argv[2],L"--classic-state")) {
        ClassicMenu(probe,attach,owner);
        DestroyWindow(owner);
        printf("classic menu checks=%d failures=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    if (argc == 3) {
        int result = !wcscmp(argv[2],L"--native-fields") ? native_fields::Run(probe,attach,owner) :
                     (!wcscmp(argv[2],L"--wizard-rim") || !wcscmp(argv[2],L"--wizard-rim-unaware")) ? wizard_rim::Run(attach,owner) :
                     !wcscmp(argv[2],L"--paired-page-body") ? PairedPageBody(attach,owner) :
                     !wcscmp(argv[2],L"--context-help") ? context_help::Run(attach,owner) :
                     !wcscmp(argv[2],L"--panel-options") ? panel_options::Run(probe,attach,owner) :
                     !wcscmp(argv[2],L"--modal-body") ? modal_body::Run(probe,attach,owner) :
                     !wcscmp(argv[2],L"--topic-frame") ? TopicFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--paired-view") ? PairedViewForm(probe,attach,owner) :
                     !wcscmp(argv[2],L"--tabbed-report") ? TabbedReport(probe,attach,owner) :
                     !wcscmp(argv[2],L"--command-bars") ? CommandBarFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--xui") ? XuiFrame(probe,attach,owner) :
#ifdef STYLER_TEST_WTL
                     !wcscmp(argv[2],L"--wtl-dialog") ? IndirectForms(probe,attach,owner) :
#endif
                     !wcscmp(argv[2],L"--mfc-owned-page") ? MfcOwnedPageFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--directui-wizard") ? DirectUIWizardFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--directui-sizing-wizard") ? DirectUIWizardFrame(probe,attach,owner,false,false,false,true) :
                     !wcscmp(argv[2],L"--directui-min-wizard") ? DirectUIWizardFrame(probe,attach,owner,false,false,true) :
        !wcscmp(argv[2],L"--directui-tree-form") ? DirectUIWizardFrame(probe,attach,owner,false,true) :
                     !wcscmp(argv[2],L"--directui-scroll-wizard") ? DirectUIWizardFrame(probe,attach,owner,true) :
                     !wcscmp(argv[2],L"--slider-panel") ? SliderPanel(probe,attach,owner) :
                     !wcscmp(argv[2],L"--dialog-form") ? StandaloneDialogForms(probe,attach,owner) :
                     !wcscmp(argv[2],L"--shell-styles") ? DirectUINavigationFrame(probe,attach,owner,true,true) :
                     !wcscmp(argv[2],L"--directui-transfer") ? DirectUINavigationFrame(probe,attach,owner,true) :
                     !wcscmp(argv[2],L"--directui-navigation") ? DirectUINavigationFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--directui-report") ? DirectUIReportFrame(probe,attach,owner) :
                     !wcscmp(argv[2],L"--tree-report") ? TreeReportFrame(probe,attach,owner) :
#ifdef STYLER_TEST_ATL_AX
                     !wcscmp(argv[2],L"--atl-ax") ? AtlAxFrames(probe,attach,owner) :
#endif
                     !wcscmp(argv[2],L"--atl-workspace") ? AtlWorkspace(probe,attach,owner) :
                     !wcscmp(argv[2],L"--atl-list") ? AtlListFrames(probe,attach,owner) :
                     !wcscmp(argv[2],L"--list-panes") ? ListFrames(probe,attach,owner) :
                     !wcscmp(argv[2],L"--static-qt") ? StaticQtDialogs(probe,attach,owner) :
                     !wcscmp(argv[2],L"--log-views") ? EditorFrames(probe,attach,owner,true) :
                     !wcscmp(argv[2],L"--editor") ? EditorFrames(probe,attach,owner) :
                     !wcscmp(argv[2],L"--keypad") ? DialogPageFrames(probe,attach,owner,true) :
                     !wcscmp(argv[2],L"--dialog-pages") ? DialogPageFrames(probe,attach,owner) :
                     !wcscmp(argv[2],L"--command-canvas") ? SurfaceFrames(probe,attach,owner,false,true) :
                     !wcscmp(argv[2],L"--preview") ? SurfaceFrames(probe,attach,owner,true) :
#ifndef STYLER_TEST_WTL
                     !wcscmp(argv[2],L"--composition-island") ? CompositionSite(probe,attach,owner,true) :
                     !wcscmp(argv[2],L"--composition-site") ? CompositionSite(probe,attach,owner) :
                     !wcscmp(argv[2],L"--reserved-frame") ? ReservedFrame(probe,attach,owner) :
#endif
                     !wcscmp(argv[2],L"--surface") ? SurfaceFrames(probe,attach,owner) :
                     !wcscmp(argv[2],L"--scroll-text") ? ScrollTextFrame(probe,attach,owner) :
                     (unaware || !wcscmp(argv[2],L"--vcl")) ? VclFrame(probe,attach,owner) :
                     FixedForms(argv[2],probe,attach,owner);
        DestroyWindow(owner);
        return result;
    }
    ClassicMenu(probe,attach,owner);
    DialogPaint(attach,owner);
    OwnedTabs(attach,owner);
    FixedPanel(attach,owner);
    for (auto cls : {WC_COMBOBOXW,WC_EDITW,WC_LISTBOXW})
        FixedPanel(attach,owner,cls);
    auto panelOwner=CreateWindowW(WC_STATICW,L"Parent",WS_OVERLAPPEDWINDOW,0,0,600,400,nullptr,nullptr,
                                  wc.hInstance,nullptr);
    Check(panelOwner!=nullptr,"selection owner created");
    EnableWindow(panelOwner,FALSE);
    FixedPanel(attach,owner,WC_COMBOBOXW,panelOwner);
    Check(!IsWindowEnabled(panelOwner),"modal selection leaves its owner disabled");
    DestroyWindow(panelOwner);
    NetDialog(probe,attach,owner);
    for (bool mirror : {false,true}) {
        auto menu = MakeMenu();
        auto popup = GetSubMenu(menu, 0);
        auto h = CreateWindowExW(mirror ? WS_EX_LAYOUTRTL : 0, wc.lpszClassName, L"Menu frame", WS_OVERLAPPEDWINDOW,
                                 CW_USEDEFAULT, CW_USEDEFAULT, 650, 350, nullptr, menu, wc.hInstance, nullptr);
        if (!h || !owner) return 4;
        SetPropW(h, RequestProperty, owner);
        AdapterContextV1 ctx{};
        ctx.window = h;
        ctx.owner = owner;
        ctx.adapterId = 301;
        Check(!probe(&ctx) && GetMenuItemCount(menu)==3, "read-only probe");
        auto result = attach(&ctx);
        Check(!result, "attach hidden");
        if (result) return 5;
#ifdef WINDOWCHANGER_ROUTE_DWM
        if (!mirror && GetPropW(h, DwmCaption::borderKey)) {
            for (COLORREF request : {COLORREF(0), COLORREF(0xffffff), COLORREF(DWMWA_COLOR_NONE),
                                     COLORREF(DWMWA_COLOR_DEFAULT), RGB(45, 27, 98)}) {
                COLORREF response{};
                Check(SUCCEEDED(DwmSetWindowAttribute(h,DWMWA_BORDER_COLOR,&request,sizeof(request))) &&
                      SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_BORDER_COLOR,&response,sizeof(response))) &&
                      response==request,"adapter 301 intercepts DWM border calls across modules");
            }
            LRESULT reply=99;
            Check(DwmDefWindowProc(h, WM_NCLBUTTONDOWN, HTCLOSE, 0, &reply) && !reply,
                  "DWM cannot press the retired close control");
            puts("DWM callbacks exercised on live menu adapter");
        }
#endif
        ShowWindow(h, SW_SHOWNORMAL);
        UpdateWindow(h);
        Pump();
        Check((GetWindowLongW(h, GWL_STYLE) & WS_CAPTION) == WS_BORDER, "old frame hidden");
        Check(GetSubMenu(menu, 4)==popup && GetMenuItemCount(menu)==7, "preserve application menu");
        Inspect(h,mirror);
        Check(PaintedLamps(h,{redDot,yellowDot,greenDot}),"visible lights above menu");
        KeyboardFirst(h);
        SetWindowTextW(h, std::wstring(700,L'W').c_str());
        SetWindowPos(h,nullptr,0,0,384,350,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        UpdateWindow(h);
        Inspect(h,mirror);
        SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
        SendMessageW(h,WM_THEMECHANGED,0,0);
        Check(!(GetWindowLongW(h,GWL_STYLE) & WS_DLGFRAME), "caption refresh suppressed");
        SendMessageW(h,WM_INITMENUPOPUP,WPARAM(popup),4);
        Check(popupIndex == 0,"popup index");
        Check(SendMessageW(h,WM_MENUCHAR,'X',LPARAM(menu)) == MAKELRESULT(5,MNC_EXECUTE),
              "original popup mnemonic");
        Check(SendMessageW(h,WM_MENUCHAR,MAKEWPARAM('X',MF_POPUP),LPARAM(popup)) == MAKELRESULT(1,MNC_EXECUTE),
              "nested mnemonic unchanged");
        commands = closes = 0;
        SendMessageW(h,WM_COMMAND,0xefa0,0);
        SendMessageW(h,WM_COMMAND,17,0);
        Check(commands==2 && !closes,"business commands");
        if (!mirror) {
            KeyboardLamp(h,0);
            Check(closes==1 && commands==2,"native keyboard selection");
            closes=0;
        }
        RECT same{};
        Check(GetWindowRect(h, &same), "current frame before selection");
        WINDOWPOS repeated{h, nullptr, same.left, same.top, same.right-same.left, same.bottom-same.top,
                           SWP_NOACTIVATE | SWP_NOZORDER};
        SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(menu));
        SendMessageW(h, WM_WINDOWPOSCHANGED, 0, LPARAM(&repeated));
        SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
        SendMessageW(h, WM_EXITMENULOOP, 0, 0);
        SendMessageW(h, WM_COMMAND, 0xefa0, 0);
        Check(closes==1 && IsWindow(h) && commands==2,"repeated geometry preserves one vetoable close");
        closes=0;
        SelectLamp(h,0xefa0);
        Check(closes==1 && IsWindow(h),"close veto");
        const auto before = commands;
        // A modal child can finish before the parent menu receives
        // another selection notification for the original press.
        SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(menu));
        EnableWindow(h, FALSE);
        EnableWindow(h, TRUE);
        SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(menu));
        SendMessageW(h, WM_EXITMENULOOP, 0, 0);
        SendMessageW(h, WM_COMMAND, 0xefa0, 0);
        Check(commands==before && closes==1,"modal interruption cancels repeated lamp selection");
        SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(menu));
        SendMessageW(h, WM_EXITMENULOOP, 0, 0);
        SendMessageW(h, WM_CANCELMODE, 0, 0);
        SendMessageW(h, WM_COMMAND, 0xefa0, 0);
        Check(commands==before && closes==1,"cancel mode retires queued red without business fallback");
        for (int change : {0, 1, 2}) {
            SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
            SendMessageW(h, WM_MENUSELECT, 0xefa0, LPARAM(menu));
            SendMessageW(h, WM_EXITMENULOOP, 0, 0);
            if (change == 2) {
                SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,LPARAM(owner));
                SendMessageW(h,WM_ACTIVATE,WA_ACTIVE,LPARAM(owner));
            } else if (change == 1) {
                auto system = GetSystemMenu(h,FALSE);
                EnableMenuItem(system,SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
                SendMessageW(h,WM_INITMENU,WPARAM(menu),0);
                EnableMenuItem(system,SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
                SendMessageW(h,WM_INITMENU,WPARAM(menu),0);
            } else {
                EnableWindow(h,FALSE);
                EnableWindow(h,TRUE);
            }
            SendMessageW(h, WM_COMMAND, 0xefa0, 0);
            Check(commands==before && closes==1,"expired lamp not forwarded to matching business ID");
        }
        SendMessageW(h, WM_COMMAND, 0xefa0, 0);
        Check(commands==before+1 && closes==1,"next independent business command preserved");
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
        SelectLamp(h,0xefa0);
        Check(closes==1,"disabled close");
        EnableMenuItem(GetSystemMenu(h,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_ENABLED);
        KeyboardLamp(h,mirror ? 1 : 2);
        Check(IsZoomed(h),"maximize");
        KeyboardLamp(h,mirror ? 1 : 2);
        Check(!IsZoomed(h),"restore");
        SelectLamp(h,0xefa1);
        Check(IsIconic(h),"minimize");
        ShowWindow(h, SW_RESTORE);
        auto next = MakeMenu();
        Check(SetMenu(h,next) && GetMenuItemCount(menu)==3 && GetSubMenu(menu,0)==popup &&
            !(GetMenuState(menu,0,MF_BYPOSITION)&MF_MENUBREAK) && GetMenuItemCount(next)==7, "menu rebind");
        Inspect(h,mirror);
        DestroyMenu(menu);
        SetMenu(h,nullptr);
        Check(GetMenuItemCount(next)==3 && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"no menu fallback");
#ifdef WINDOWCHANGER_ROUTE_DWM
        Check(!GetPropW(h, DwmCaption::borderKey), "DWM border hook released with menu");
#endif
        SetMenu(h,next);
        Check(GetMenuItemCount(next)==7, "menu return");
        Check(SendMessageW(h,DetachMessage(),WPARAM(owner),0)==Acknowledged &&
              !GetPropW(h,OwnerProperty) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
              GetMenuItemCount(next)==3 && !(GetMenuState(next,0,MF_BYPOSITION)&MF_MENUBREAK),"detach");
        DestroyWindow(h);
    }
    auto wrapper = CreateWindowW(wc.lpszClassName, L"Deferred", WS_OVERLAPPEDWINDOW,
                                 CW_USEDEFAULT,CW_USEDEFAULT,680,360,nullptr,nullptr,wc.hInstance,nullptr);
    wc.lpszClassName = L"TkChild";
    RegisterClassW(&wc);
    CreateWindowW(wc.lpszClassName,L"",WS_CHILD,0,0,0,0,wrapper,nullptr,wc.hInstance,nullptr);
    AdapterContextV1 ctx{};
    ctx.window = wrapper;
    ctx.owner = owner;
    ctx.adapterId = 301;
    SetPropW(wrapper,RequestProperty,owner);
    Check(!attach(&ctx) && GetMenuItemCount(GetMenu(wrapper))==4, "pre-show Tk wrapper");
    auto stage = GetMenu(wrapper);
    ShowWindow(wrapper,SW_SHOWNORMAL);
    auto actual = MakeMenu();
    const auto file = GetSubMenu(actual,0);
    Check(SetMenu(wrapper,actual) && !IsMenu(stage) && GetMenuItemCount(actual)==3 &&
          GetMenu(wrapper)!=actual && GetSubMenu(GetMenu(wrapper),4)==file &&
          !(GetWindowLongW(wrapper,GWL_STYLE)&WS_DLGFRAME), "real menu after show");
    auto displayed = GetMenu(wrapper);
    Check(InsertMenuW(actual,0,MF_BYPOSITION|MF_OWNERDRAW,ownerAction,
                      reinterpret_cast<LPCWSTR>(ownerData)) && DrawMenuBar(wrapper) &&
          GetMenu(wrapper)==displayed && GetMenuItemID(actual,0)==ownerAction &&
          GetMenuItemID(displayed,4)==ownerAction && GetSubMenu(displayed,5)==file,
          "owner-draw command at original position zero");
    Check(PaintedLamps(wrapper,{redDot,yellowDot,greenDot}) && drawnMenu==actual,
          "business draw receives original menu handle");
    SendMessageW(wrapper, WM_ENTERMENULOOP, 0, 0);
    SendMessageW(wrapper, WM_INITMENU, WPARAM(displayed), 0);
    SendMessageW(wrapper, WM_MENUSELECT, MAKEWPARAM(5,MF_POPUP), LPARAM(displayed));
    SendMessageW(wrapper, WM_INITMENUPOPUP, WPARAM(file), 5);
    SendMessageW(wrapper, WM_MENUSELECT, MAKEWPARAM(0,0xffff), 0);
    SendMessageW(wrapper, WM_EXITMENULOOP, 0, 0);
    Check(initializedMenu==actual && selectedMenu==actual && selectedIndex==1 && popupIndex==1,
          "original popup index after direct command");
    MENUINFO notifyStyle{sizeof(notifyStyle),MIM_STYLE,MNS_NOTIFYBYPOS};
    Check(SetMenuInfo(actual,&notifyStyle) && DrawMenuBar(wrapper) &&
          GetMenu(wrapper)==displayed,"Tk enables position notifications without swapping bars");
    const int oldCommands=commands;
    KeyboardLamp(wrapper,4);
    Check(tkPositionCount==1 && tkPositionIndex==0 && tkPositionMenu==actual && commands==oldCommands,
          "Tk owner-drawn action keeps original position");
    notifyStyle.dwStyle=0;
    Check(SetMenuInfo(actual,&notifyStyle) && DrawMenuBar(wrapper),"Tk restores command notification mode");
    KeyboardLamp(wrapper,4);
    Check(tkPositionCount==1 && commands==oldCommands+1,"Tk command mode restored without duplicate dispatch");
    Check(RemoveMenu(actual,0,MF_BYPOSITION) && DrawMenuBar(wrapper) && GetSubMenu(actual,0)==file &&
          GetSubMenu(displayed,4)==file && GetMenuItemCount(displayed)==7,
          "delete by source index leaves lamp row intact");
    // Native extensions may change a bitmap without replacing the popup.
    auto icon=CreateBitmap(12,12,1,1,nullptr);
    auto nextIcon=CreateBitmap(16,16,1,1,nullptr);
    auto checkIcon=[&](HBITMAP image) {
        MENUITEMINFOW imageInfo{sizeof(imageInfo), MIIM_BITMAP};
        imageInfo.hbmpItem=image;
        if (!SetMenuItemInfoW(actual,0,TRUE,&imageInfo) || !DrawMenuBar(wrapper)) return false;
        imageInfo.hbmpItem=nullptr;
        return GetMenu(wrapper)==displayed && GetSubMenu(displayed,4)==file &&
               GetMenuItemInfoW(displayed,4,TRUE,&imageInfo) && imageInfo.hbmpItem==image &&
               PaintedLamps(wrapper,{redDot,yellowDot,greenDot});
    };
    Check(icon && nextIcon && checkIcon(icon) && checkIcon(nextIcon) && checkIcon(nullptr),
          "change popup bitmap without replacing the title");
    Check(DeleteObject(icon) && DeleteObject(nextIcon),"bitmap ownership stays with the client");
    MENUITEMINFOW callback{sizeof(callback), MIIM_BITMAP|MIIM_STRING|MIIM_ID|MIIM_DATA};
    wchar_t label[]=L"&Action";
    callback.dwTypeData=label;
    callback.hbmpItem=HBMMENU_CALLBACK;
    callback.wID=ownerAction;
    callback.dwItemData=ownerData;
    drawnMenu=nullptr;
    Check(InsertMenuItemW(actual,0,TRUE,&callback) && DrawMenuBar(wrapper) &&
          PaintedLamps(wrapper,{redDot,yellowDot,greenDot}) && drawnMenu==actual,
          "callback image uses the original menu");
    KeyboardLamp(wrapper,4);
    Check(commands==oldCommands+2 && RemoveMenu(actual,0,MF_BYPOSITION) && DrawMenuBar(wrapper),
          "bitmap command dispatches once and can be removed");
    SetWindowLongW(wrapper,GWL_STYLE, GetWindowLongW(wrapper,GWL_STYLE) & ~WS_CAPTION);
    Check(GetMenu(wrapper)==actual && GetMenuItemCount(actual)==3 &&
          !(GetWindowLongW(wrapper,GWL_STYLE)&WS_CAPTION), "borderless release");
    SetWindowLongW(wrapper,GWL_STYLE, GetWindowLongW(wrapper,GWL_STYLE) | WS_CAPTION);
    Check(GetMenuItemCount(GetMenu(wrapper))==7 && GetSubMenu(actual,0)==file &&
          !(GetWindowLongW(wrapper,GWL_STYLE)&WS_DLGFRAME), "framed return");
    SetWindowLongW(wrapper,GWL_STYLE,GetWindowLongW(wrapper,GWL_STYLE)&~(WS_THICKFRAME|WS_MAXIMIZEBOX));
    Check(GetMenuItemCount(GetMenu(wrapper))==6 && GetMenuItemID(GetMenu(wrapper),1)==0xefa1 &&
          GetSubMenu(GetMenu(wrapper),3)==file && GetMenuItemCount(actual)==3,
          "fixed editor retains business popups");
    SetMenu(wrapper,nullptr);
    Check(GetMenuItemCount(actual)==3 && GetMenuItemCount(GetMenu(wrapper))==3 &&
          PaintedLamps(wrapper,{redDot,yellowDot}),"Tk removes the entire menu");
    DestroyMenu(actual);
    auto dialog=CreateWindowW(L"TkTopLevel",L"Query",WS_POPUP|WS_CAPTION|WS_SYSMENU,
                              CW_USEDEFAULT,CW_USEDEFAULT,420,260,wrapper,nullptr,wc.hInstance,nullptr);
    CreateWindowW(L"TkChild",L"",WS_CHILD|WS_VISIBLE,0,0,240,150,dialog,nullptr,wc.hInstance,nullptr);
    ShowWindow(dialog,SW_SHOWNORMAL);
    ctx.window=dialog;
    SetPropW(dialog,RequestProperty,owner);
    const PageBounds originalDialog(dialog);
    Check(!attach(&ctx) && PageLights(dialog),"existing menu-free Tk dialog");
    Check(originalDialog.retained(dialog),"Tk dialog frame and body");
    closes=0;
    KeyboardLamp(dialog,0);
    Check(closes==1 && IsWindow(dialog),"Tk close veto");
    Check(SendMessageW(dialog,DetachMessage(),WPARAM(owner),0)==Acknowledged && !GetMenu(dialog) &&
          (GetWindowLongW(dialog,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"Tk dialog handback");
    DestroyWindow(dialog);
    DestroyWindow(wrapper);
    DestroyWindow(owner);
    printf("checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
