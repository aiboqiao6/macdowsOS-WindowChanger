// Isolated common-control property sheets. All pages and controls are local.
#include "../../adapter-api.h"
#include "../../dwm-presentation.h"
#include "../../win32-frame-role.h"
#include <cstdio>
#include <prsht.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
using namespace styler;
static HWND controller, owner;
static AdapterProbeV1 probe;
static AdapterAttachV1 attach;
static bool veto = true;
static bool early;
static void check(bool ok, const char* what) {
    printf("%s %s\n",ok?"PASS":"FAIL",what); fflush(stdout);
    if (!ok) ExitProcess(4);
}
// Wider panels reserve inactive slots. Only Close may be enabled.
static bool closeOnly(HMENU bar,bool rtl,bool panel) {
    const int last=panel?3:1;
    if (!bar || GetMenuItemCount(bar)!=last+1 || GetMenuItemID(bar,rtl?last:0)!=0xefa0 ||
        GetMenuItemID(bar,rtl?0:last)!=0xefa3 || (GetMenuState(bar,0xefa0,MF_BYCOMMAND)&MFS_DISABLED))
        return false;
    for(int i=1;i<last;++i)
        if (GetMenuItemID(bar,rtl?last-i:i)!=UINT(0xefa0+i) ||
            !(GetMenuState(bar,0xefa0+i,MF_BYCOMMAND)&MFS_DISABLED))
            return false;
    return true;
}
static void mount(HWND h) {
    AdapterContextV1 ctx;
    ctx.window=h; ctx.owner=controller; ctx.adapterId=301;
    SetPropW(h,RequestProperty,controller);
    if (early) SetPropW(h,PendingShowProperty,controller);
    check(!probe(&ctx) && !attach(&ctx),"attach original dialog");
    RemovePropW(h,PendingShowProperty);
    RemovePropW(h,RequestProperty);
}
static LRESULT CALLBACK opening(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) {
    if (msg==WM_SHOWWINDOW && w) {
        RemoveWindowSubclass(h,opening,id);
        check(!IsWindowVisible(h),"before first show");
        mount(h);
    }
    return DefSubclassProc(h,msg,w,l);
}
static int cancels;
static INT_PTR CALLBACK page(HWND h,UINT msg,WPARAM,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        for(auto cls:{L"Static",L"Button",L"ComboBox",L"Edit"})
            CreateWindowExW(0,cls,L"",WS_CHILD|WS_VISIBLE,0,0,60,22,h,nullptr,nullptr,nullptr);
        return TRUE;
    }
    if (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->code==PSN_QUERYCANCEL) {
        ++cancels;
        SetWindowLongPtrW(h,DWLP_MSGRESULT,veto);
        return TRUE;
    }
    return FALSE;
}
static int CALLBACK sheet(HWND h,UINT msg,LPARAM l) {
    if (msg==PSCB_INITIALIZED && early)
        check(!!SetWindowSubclass(h,opening,1,0),"prepare show callback");
    if(msg==PSCB_PRECREATE) {
        auto ptr=reinterpret_cast<WORD*>(l);
        auto flags=ptr[1]==0xffff ? reinterpret_cast<DWORD*>(ptr+6) : reinterpret_cast<DWORD*>(ptr);
        *flags &= ~DS_MODALFRAME;
    }
    return 0;
}
static void test(HWND parent,bool beforeShow) {
    struct alignas(DWORD) Page {
        DLGTEMPLATE data{WS_CHILD|DS_CONTROL,0,0,0,0,200,110};
        WORD menu{},cls{},title{};
    } content;
    PROPSHEETPAGEW pages[2]{};
    for (auto& p:pages) {
        p.dwSize=sizeof(p);
        p.dwFlags=PSP_DLGINDIRECT|PSP_USETITLE;
        p.hInstance=GetModuleHandleW(nullptr);
        p.pResource=&content.data;
        p.pszTitle=(&p==pages)?L"First":L"Second";
        p.pfnDlgProc=page;
    }
    PROPSHEETHEADERW header{sizeof(header)};
    header.dwFlags=PSH_MODELESS|PSH_PROPSHEETPAGE|PSH_USECALLBACK|PSH_NOCONTEXTHELP;
    early=beforeShow;
    header.hwndParent=parent;
    header.pszCaption=L"Settings";
    header.nPages=ARRAYSIZE(pages);
    header.ppsp=pages;
    header.pfnCallback=sheet;
    auto h=HWND(PropertySheetW(&header));
    AdapterContextV1 ctx;
    ctx.window=h; ctx.owner=controller; ctx.adapterId=301;
    check(IsWindow(h) && !(GetWindowLongW(h,GWL_STYLE)&DS_MODALFRAME) &&
          GetWindow(h,GW_OWNER)==parent,"fixed system popup with no modal edge");
    auto tabs=PropSheet_GetTabControl(h);
    auto first=PropSheet_GetCurrentPageHwnd(h);
    check(tabs && first && GetDlgItem(h,0x3020)==tabs,"real tab and active page");
    if (!early) {
        SetWindowLongPtrW(tabs,GWLP_ID,500);
        check(probe(&ctx)==ERROR_NOT_SUPPORTED,"wrong tab role retained");
        SetWindowLongPtrW(tabs,GWLP_ID,0x3020);
        auto menu=CreateMenu();
        AppendMenuW(menu,MF_STRING,101,L"File");
        SetMenu(h,menu);
        check(probe(&ctx)==ERROR_NOT_SUPPORTED && GetMenu(h)==menu,"business menu untouched");
        SetMenu(h,nullptr);
        DestroyMenu(menu);
        mount(h);
    }
    auto bar=GetMenu(h);
    check(closeOnly(bar,false,true) &&
          !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),"one close and original title");
    check(PropSheet_SetCurSel(h,nullptr,1) && PropSheet_GetCurrentPageHwnd(h)!=first &&
          PropSheet_SetCurSel(h,nullptr,0) && PropSheet_GetCurrentPageHwnd(h)==first,"switch pages and return");
    auto edit=FindWindowExW(first,nullptr,L"Edit",nullptr);
    SetWindowTextW(edit,L"Uncommitted");
    SendMessageW(h,WM_THEMECHANGED,0,0);
    SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
    SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    check(GetMenu(h)==bar && GetWindowTextLengthW(edit)==11 &&
          !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),"style refresh retains edits and suppresses originals");
    const int previous=cancels;
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    check(cancels==previous+1 && PropSheet_GetCurrentPageHwnd(h)==first,"original close veto");
    check(SendMessageW(h,DetachMessage(),WPARAM(controller),0)==Acknowledged &&
          !GetMenu(h) && (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION &&
          GetWindowTextLengthW(edit)==11,"handback retains page and edits");
    DestroyWindow(h);
}
// Console-subsystem resources also contain fixed dialogs with a client edge.
// Build the same control tree locally without executing the original entry.
static int closes, shows;
static HWND unmounted;
static INT_PTR CALLBACK edgeProc(HWND h,UINT msg,WPARAM w,LPARAM) {
    if (msg==WM_INITDIALOG) {
        SetWindowTextW(h,L"Configuration");
        for (int i=0;i<5;++i) {
            if (i<4) CreateWindowW(L"Static",L"Label",WS_CHILD|WS_VISIBLE,10,10+i*30,80,22,
                                  h,HMENU(INT_PTR(200+i)),nullptr,nullptr);
            CreateWindowW(L"Edit",L"Original",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
                          95,10+i*30,140,22,h,HMENU(INT_PTR(100+i)),nullptr,nullptr);
        }
        CreateWindowW(L"Button",L"OK",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,
                      95,165,80,24,h,HMENU(IDOK),nullptr,nullptr);
        return TRUE;
    }
    if (msg==WM_SHOWWINDOW && w && h!=unmounted) {
        ++shows;
        check(GetPropW(h,InlineProperty) && !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME),
              "first show already has replacement");
    }
    if (msg==WM_CLOSE) { ++closes; return TRUE; }
    return FALSE;
}
static void clientEdge(HWND parent,bool rtl) {
    printf("client edge owner=%d rtl=%d\n",parent!=nullptr,rtl);
    struct alignas(DWORD) Template {
        DLGTEMPLATE data{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_SETFONT,
                         WS_EX_CLIENTEDGE,0,0,0,240,160};
        WORD menu{},cls{},title{},points{9};
        wchar_t face[13]{L"Segoe UI"};
    } tpl;
    if (rtl) tpl.data.dwExtendedStyle|=WS_EX_LAYOUTRTL;
    shows=closes=0;
    auto h=CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,parent,edgeProc,0);
    auto edit=GetDlgItem(h,104);
    RECT outer{}, body{};
    check(GetWindowRect(h,&outer) && GetWindowRect(edit,&body),"edge baseline");
    DWORD ex=GetWindowLongW(h,GWL_EXSTYLE);
    check(h && !IsWindowVisible(h) && GetWindow(h,GW_OWNER)==parent && (ex&WS_EX_CLIENTEDGE) &&
          !!(ex&WS_EX_LAYOUTRTL)==rtl && edit && GetDlgItem(h,IDOK),"hidden original template");
    SetWindowTextW(edit,L"Uncommitted");
    SendMessageW(edit,EM_SETSEL,2,7);
    early=true;
    mount(h);
    auto bar=GetMenu(h);
    auto intact=[&] {
        DWORD start{},end{};
        SendMessageW(edit,EM_GETSEL,WPARAM(&start),LPARAM(&end));
        wchar_t text[32]{};
        GetWindowTextW(edit,text,ARRAYSIZE(text));
        return GetDlgItem(h,104)==edit && !wcscmp(text,L"Uncommitted") && start==2 && end==7 &&
               GetWindow(h,GW_OWNER)==parent && DWORD(GetWindowLongW(h,GWL_EXSTYLE))==ex;
    };
    auto replaced=[&] {
        return GetMenu(h)==bar && closeOnly(bar,rtl,true) &&
               !(GetWindowLongW(h,GWL_STYLE)&WS_DLGFRAME) &&
               GetPropW(h,InlineProperty)==HANDLE(301);
    };
    check(!IsWindowVisible(h) && replaced() && intact(),"one close before reveal, edge and selection intact");
    ShowWindow(h,SW_SHOWNOACTIVATE);
    check(shows==1 && IsWindowVisible(h) && replaced() && intact(),"single reveal");
    RECT current{}, field{};
    check(GetWindowRect(h,&current) && EqualRect(&current,&outer) &&
          GetWindowRect(edit,&field) && EqualRect(&field,&body),"unchanged window and edit");
    if (!rtl) {
        RECT item{};
        check(GetMenuItemRect(h,bar,0,&item),"menu start");
        const int center=int(SendMessageW(h,DiagnosticMessage(),WPARAM(Metric::ButtonCenterX),0));
        const int expected=MulDiv(18,GetDpiForWindow(h),96);
        RECT visible{};
        const bool measured=SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&visible,sizeof(visible))) &&
                            !IsRectEmpty(&visible);
        printf("frame=%ld cell=%ld visible=%ld red=%d expected=%d\n",current.left,item.left,visible.left,center,expected);
        check(center>item.left && center<item.right,"center in red item");
        if (measured && visible.left>current.left)
            check(abs(center-visible.left-expected)<=1,"edge does not shift lamps");
    }
    for (int i=0;i<2;++i) {
        SetWindowTextW(h,i?L"Updated again":L"Updated");
        SendMessageW(h,WM_THEMECHANGED,0,0);
        SetWindowLongW(h,GWL_STYLE,GetWindowLongW(h,GWL_STYLE)|WS_CAPTION);
        check(replaced(),"style write filtered synchronously");
        SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        check(shows==1 && replaced() && intact(),"frame refresh retains edge and body");
    }
    SendMessageW(h,WM_ENTERMENULOOP,0,0);
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0xefa0,MF_MOUSESELECT),LPARAM(bar));
    SendMessageW(h,WM_MENUSELECT,MAKEWPARAM(0,0xffff),0);
    SendMessageW(h,WM_EXITMENULOOP,0,0);
    SendMessageW(h,WM_COMMAND,0xefa0,0);
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    check(closes==1 && replaced() && intact(),"original close veto retains selection");
    check(SendMessageW(h,DetachMessage(),WPARAM(controller),0)==Acknowledged &&
          !GetMenu(h) && !GetPropW(h,InlineProperty) && intact() &&
          (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION,"handback restores caption and preserves client edge");
    DestroyWindow(h);
}

// Exercise actual activation and the posted delivery, without routing any
// DWM functions in the fixture. The second dialog is never mounted here.
static void ownedPresentation() {
    struct alignas(DWORD) Template {
        DLGTEMPLATE data{WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_SETFONT,
                         WS_EX_CLIENTEDGE,0,0,0,240,160};
        WORD menu{},cls{},title{},points{9};
        wchar_t face[13]{L"Segoe UI"};
    } tpl;
    auto make=[&](HWND parent) {
        return CreateDialogIndirectParamW(GetModuleHandleW(nullptr),&tpl.data,parent,edgeProc,0);
    };
    auto parent=make(nullptr);
    early=true;
    mount(parent);
    ShowWindow(parent,SW_SHOW);
    SetActiveWindow(parent);
    check(GetActiveWindow()==parent && GetPropW(parent,OwnerLeaseProperty),"active original owner");
    check(SetPropW(controller,presentation::readyKey,controller),"controller ready");
    auto child=unmounted=make(parent);
    check(child && GetWindow(child,GW_OWNER)==parent,"direct dialog");
    // The unmounted dialog has its own unmodified dialog procedure on SHOW.
    ShowWindow(child,SW_SHOWNOACTIVATE);
    auto count=[&]() {
        int delivered=0;
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.hwnd==controller && msg.message==presentation::Message()) {
                check(msg.wParam==GetCurrentProcessId() && HWND(msg.lParam)==child,"dialog identity");
                ++delivered;
            } else DispatchMessageW(&msg);
        }
        return delivered;
    };
    auto activate=[&]() {
        SetActiveWindow(parent);
        SetActiveWindow(child);
        check(GetActiveWindow()==child,"active child");
    };
    activate();
    SetActiveWindow(parent);
    check(!count() && !GetPropW(child,presentation::sentKey),"focus return cancels");
    activate();
    SetPropW(child,RequestProperty,controller);
    check(!count() && !GetPropW(child,presentation::sentKey),"competing request cancels");
    RemovePropW(child,RequestProperty);
    activate();
    check(count()==1 && GetPropW(child,presentation::sentKey)==controller,"one native dialog presentation");
    activate();
    check(!count(),"duplicate suppressed");
    presentation::Rearm(child);
    activate();
    check(SendMessageW(parent,DetachMessage(),WPARAM(controller),0)==Acknowledged,"release parent");
    check(!count() && !GetPropW(child,presentation::sentKey),"detach cancels");
    RemovePropW(controller,presentation::readyKey);
    DestroyWindow(child);
    DestroyWindow(parent);
}

int wmain(int argc,wchar_t** argv) {
    wchar_t desk[260]{}; DWORD n{};
    const bool edge=argc==3 && !wcscmp(argv[2],L"--client-edge");
    if ((!edge && argc!=2) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,desk,sizeof desk,&n) ||
        wcsstr(desk,L"WindowChanger-StartupTest-Capture-")!=desk) return 2;
    // DWM extended bounds are physical, unlike USER32's virtualized menu rectangles.
    if (edge)
        check(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)!=nullptr,
              "physical menu coordinates");
    auto dll=LoadLibraryW(argv[1]);
    probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
#ifndef _WIN64
    if (!probe) probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"_MacdowsTitleLayoutProbeV1@4"));
    if (!attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
#endif
    if (!probe || !attach) return 3;
    INITCOMMONCONTROLSEX spec{sizeof(spec),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&spec);
    controller=CreateWindowW(L"Static",L"",WS_POPUP,0,0,100,80,nullptr,nullptr,nullptr,nullptr);
    owner=CreateWindowW(L"Static",L"",WS_OVERLAPPEDWINDOW,0,0,800,500,nullptr,nullptr,nullptr,nullptr);
    if (edge) {
        for (bool rtl:{false,true}) {
            clientEdge(nullptr,rtl);
            clientEdge(owner,rtl);
        }
        ownedPresentation();
    } else {
        test(nullptr,false);
        test(owner,true);
    }
    DestroyWindow(owner);
    DestroyWindow(controller);
}
