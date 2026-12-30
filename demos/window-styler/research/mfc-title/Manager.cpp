#include <afxwin.h>
#include <afxcontrolbars.h>
#include <afxwindowsmanagerdialog.h>
#include <afxcolordialog.h>
#include <afxcolorpropertysheet.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>

using namespace styler;
CWinApp app;
static void check(bool ok, const char* what) {
    printf("%s %s\n",ok?"PASS":"FAIL",what);
    fflush(stdout);
    if (!ok) std::_Exit(1);
}
static bool row(HWND h, bool mirror=false) {
    const auto bar=GetMenu(h);
    RECT lamp{}, title{};
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h,WM_GETTITLEBARINFOEX,0,LPARAM(&info));
    constexpr DWORD hidden=STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE;
    return bar && GetMenuItemCount(bar)==2 && GetMenuItemID(bar,mirror?1:0)==0xefa0 &&
        GetMenuItemRect(h,bar,mirror?1:0,&lamp) && GetMenuItemRect(h,bar,mirror?0:1,&title) &&
        lamp.left<lamp.right && lamp.right<=title.left && (info.rgstate[5]&hidden)==hidden &&
        (GetWindowLongW(h,GWL_STYLE)&WS_CAPTION)==WS_BORDER;
}
struct Child : CMDIChildWndEx {
    int closes{};
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        if (msg==WM_CLOSE) { ++closes; return 0; }
        return CMDIChildWndEx::WindowProc(msg,w,l);
    }
};
template<class Base> struct Dialog : Base {
    using Base::Base;
    int cancels{};
    bool painted{};
    AdapterAttachV1 beforeShow{};
    AdapterContextV1* request{};
    void OnCancel() override { ++cancels; }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        if (beforeShow && msg==WM_WINDOWPOSCHANGING && (reinterpret_cast<WINDOWPOS*>(l)->flags&SWP_SHOWWINDOW)) {
            auto apply=beforeShow;
            beforeShow=nullptr;
            auto h=request->window=this->m_hWnd;
            SetPropW(h,RequestProperty,request->owner);
            SetPropW(h,PendingShowProperty,request->owner);
            auto result=apply(request);
            RemovePropW(h,PendingShowProperty);
            RemovePropW(h,RequestProperty);
            check(!result,"attach on first show position");
        }
        if (msg==WM_PAINT && this->IsWindowVisible() && !painted) {
            painted=true;
            SetPropW(this->m_hWnd,L"Macdows.WindowStyler.Sample.FirstVisiblePaint",HANDLE(UINT_PTR(row(this->m_hWnd)?2:3)));
            check(row(this->m_hWnd),"first visible paint has left red only");
        }
        return Base::WindowProc(msg,w,l);
    }
};
static void pump() {
    MSG msg{};
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}
int wmain(int argc,wchar_t** argv) {
    check((argc==2 || argc==3) && AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),SW_SHOWNORMAL),"initialize");
    const bool controller=argc==3 && !wcscmp(argv[1],L"--controller");
    auto dll=controller ? nullptr : LoadLibraryW(argv[1]);
    auto attach=controller ? nullptr : reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
#ifdef _M_IX86
    if (!controller && !attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
#endif
    check(controller || attach!=nullptr,"native layout adapter");
    struct Frame : CMDIFrameWndEx {};
    auto frame=new Frame;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"Workspace",WS_OVERLAPPEDWINDOW,CFrameWnd::rectDefault,nullptr,MAKEINTRESOURCE(101)),"MDI frame");
    auto menu=GetMenu(frame->m_hWnd);
    if (!controller) frame->ShowWindow(SW_SHOWNORMAL);
    AdapterContextV1 ctx{};
    ctx.owner=CreateWindowW(L"Static",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    ctx.adapterId=301;
    if (argc==3 && !wcscmp(argv[2],L"--color")) {
        struct Color : Dialog<CMFCColorDialog> {
            using Dialog::Dialog;
            CPropertySheet* sheet() { return m_pPropSheet; }
        };
        Color dlg(RGB(30,60,90),0,frame);
        dlg.beforeShow=attach;
        dlg.request=&ctx;
        check(dlg.Create(CMFCColorDialog::IDD,frame),"original MFC color dialog");
        auto h=ctx.window=dlg.m_hWnd;
        auto sheet=dlg.sheet();
        check(sheet && sheet->GetPageCount()==2 && !GetMenu(sheet->m_hWnd),"two original embedded color pages");
        dlg.ShowWindow(SW_SHOW);
        dlg.UpdateWindow();
        pump();
        if (controller) {
            MSG msg{};
            while (!dlg.cancels && GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            check(!GetMenu(h) && (dlg.GetStyle()&WS_CAPTION)==WS_CAPTION,"controller restore");
            dlg.DestroyWindow();
            frame->DestroyWindow();
            DestroyWindow(ctx.owner);
            return 0;
        }
        check(dlg.painted && row(h) && sheet->SetActivePage(1),"show custom color page");
        auto page=sheet->GetActivePage();
        page->SetDlgItemInt(IDC_AFXBARRES_R,123);
        pump();
        auto chosen=dlg.GetColor();
        check(GetRValue(chosen)==123 && GetGValue(chosen)==60 && GetBValue(chosen)==90,"RGB change through original editor");
        dlg.SendMessage(WM_THEMECHANGED);
        dlg.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        pump();
        check(row(h,true) && sheet->GetActivePage()==page && dlg.GetColor()==chosen,"mirror and theme retain custom color");
        check(sheet->SetActivePage(0) && sheet->SetActivePage(1) && dlg.GetColor()==chosen &&
              !GetMenu(sheet->m_hWnd) && !GetMenu(page->m_hWnd),"round trip without extra child title");
        dlg.SendMessage(WM_ENTERMENULOOP);
        dlg.SendMessage(WM_MENUSELECT,0xefa0,LPARAM(GetMenu(h)));
        dlg.SendMessage(WM_EXITMENULOOP);
        dlg.SendMessage(WM_COMMAND,0xefa0);
        pump();
        check(dlg.cancels==1 && dlg.GetColor()==chosen && row(h,true),"red invokes original cancel veto");
        check(dlg.SendMessage(DetachMessage(),WPARAM(ctx.owner))==Acknowledged && !GetMenu(h) &&
              (dlg.GetStyle()&WS_CAPTION)==WS_CAPTION && dlg.GetColor()==chosen && GetMenu(frame->m_hWnd)==menu,"restore color dialog");
        dlg.DestroyWindow();
        frame->DestroyWindow();
        DestroyWindow(ctx.owner);
        return 0;
    }
    auto add=[&](const wchar_t* name) {
        auto child=new Child;
        check(child->Create(nullptr,name,WS_CHILD|WS_VISIBLE|WS_OVERLAPPEDWINDOW,
            CFrameWnd::rectDefault,frame),"empty document");
        return child;
    };
    auto first=add(L"First");
    auto second=add(L"Second");
    pump();
    Dialog<CMFCWindowsManagerDialog> dlg(frame,TRUE);
    check(dlg.Create(CMFCWindowsManagerDialog::IDD,frame),"original MFC windows manager");
    auto h=ctx.window=dlg.m_hWnd;
    auto& list=dlg.m_wndList;
    printf("style=%lx ex=%lx entries=%d selected=%d\n",dlg.GetStyle(),dlg.GetExStyle(),list.GetCount(),list.GetSelCount());
    check(list.GetCount()==2,"document list populated");
    SetPropW(h,RequestProperty,ctx.owner);
    SetPropW(h,PendingShowProperty,ctx.owner);
    auto result=attach(&ctx);
    printf("attach=%lu\n",result);
    check(!result,"attach before show");
    RemovePropW(h,PendingShowProperty);
    RemovePropW(h,RequestProperty);
    dlg.ShowWindow(SW_SHOW);
    dlg.UpdateWindow();
    pump();
    check(dlg.painted && row(h),"initial frame");
    int index=list.GetItemData(0)==DWORD_PTR(first->m_hWnd)?0:1;
    check(list.GetItemData(index)==DWORD_PTR(first->m_hWnd),"item still references first document");
    list.SetSel(-1,FALSE);
    list.SetSel(index,TRUE);
    dlg.SendMessage(WM_COMMAND,MAKEWPARAM(IDC_AFXBARRES_LIST,LBN_SELCHANGE),LPARAM(list.m_hWnd));
    dlg.SendMessage(WM_THEMECHANGED);
    dlg.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
    pump();
    check(row(h,true) && list.GetSel(index)>0 && list.GetSelCount()==1,"mirror and theme keep selection");
    dlg.SendDlgItemMessage(IDC_AFXBARRES_MINIMIZE,BM_CLICK);
    pump();
    check(first->IsIconic() && !second->IsIconic() && !dlg.cancels,"body minimizes selected document only");
    // MFC selects the active document again after minimizing. Read its
    // current selection by HWND, since the list can also be reordered.
    int selected=-1;
    check(list.GetSelItems(1,&selected)==1 && list.GetSelCount()==1 &&
          dlg.GetDlgItem(IDC_AFXBARRES_CLOSE)->IsWindowEnabled(),"close available for new selection");
    auto target=HWND(list.GetItemData(selected));
    check(target==first->m_hWnd || target==second->m_hWnd,"selection still belongs to the workspace");
    dlg.SendDlgItemMessage(IDC_AFXBARRES_CLOSE,BM_CLICK);
    pump();
    printf("close counts=%d,%d dialog=%d\n",first->closes,second->closes,dlg.cancels);
    check(first->closes==(target==first->m_hWnd) && second->closes==(target==second->m_hWnd) && !dlg.cancels,"body close reaches selected document veto only");
    dlg.SendMessage(WM_ENTERMENULOOP);
    dlg.SendMessage(WM_MENUSELECT,0xefa0,LPARAM(GetMenu(h)));
    dlg.SendMessage(WM_EXITMENULOOP);
    dlg.SendMessage(WM_COMMAND,0xefa0);
    pump();
    check(dlg.cancels==1 && first->closes+second->closes==1 && row(h,true),"red targets dialog veto only");
    check(dlg.SendMessage(DetachMessage(),WPARAM(ctx.owner))==Acknowledged && !GetMenu(h) &&
        (dlg.GetStyle()&WS_CAPTION)==WS_CAPTION && list.GetCount()==2 && GetMenu(frame->m_hWnd)==menu,"restore title and retain owner menu and documents");
    dlg.DestroyWindow();
    frame->DestroyWindow();
    DestroyWindow(ctx.owner);
}
