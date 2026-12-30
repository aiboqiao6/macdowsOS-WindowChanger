// Plain shared-MFC objects, no WindowChanger subclass inside the host.
#include <afxwin.h>
#include <afxcontrolbars.h>
#include "../../adapter-api.h"
#include <cstdio>
#include <cstdlib>
#include <memory>

CWinApp app;
static void check(bool ok, const char* name) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",name);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}
static LRESULT CALLBACK Interrupt(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    if (msg==WM_CAPTURECHANGED) {
        RemoveWindowSubclass(h,Interrupt,id);
        auto target=reinterpret_cast<HWND>(data);
        ::EnableWindow(target,FALSE);
        ::EnableWindow(target,TRUE);
    }
    return DefSubclassProc(h,msg,w,l);
}
static void pump() {
    MSG msg{};
    while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
// Look at the actual tab buffer after the group draws but before it is
// presented. The frame, application button and Ribbon remain stock objects.
struct TabPaint : CMFCVisualManager {
    DECLARE_DYNCREATE(TabPaint)
    static inline bool sample{};
    static inline int red{}, yellow{}, green{};
    CRect tabs;
    COLORREF OnDrawRibbonTabsFrame(CDC* dc, CMFCRibbonBar* bar, CRect area) override {
        tabs=area;
        return CMFCVisualManager::OnDrawRibbonTabsFrame(dc,bar,area);
    }
    void OnDrawRibbonApplicationButton(CDC* dc, CMFCRibbonButton* menu) override {
        CMFCVisualManager::OnDrawRibbonApplicationButton(dc,menu);
        if (!sample) return;
        sample=false;
        auto layout=dc->GetLayout();
        dc->SetLayout(LAYOUT_LTR);
        red=yellow=green=-1;
        for (int x=tabs.left;x<tabs.right && green<0;++x)
            for (int y=tabs.top;y<tabs.bottom;++y) {
                auto pixel=dc->GetPixel(x,y);
                auto r=GetRValue(pixel),g=GetGValue(pixel),b=GetBValue(pixel);
                if (red<0 && r>200 && g<140 && b<140) red=x;
                if (yellow<0 && r>200 && g>150 && g<220 && b<110) yellow=x;
                if (green<0 && g>150 && r<110 && b<140) green=x;
            }
        dc->SetLayout(layout);
        std::printf("document paint red=%d yellow=%d green=%d\n",red,yellow,green);
    }
};
IMPLEMENT_DYNCREATE(TabPaint,CMFCVisualManager)
struct Frame : CFrameWndEx {
    int closes{}, helps{};
    BOOL OnCmdMsg(UINT id,int code,void* extra,AFX_CMDHANDLERINFO* info) override {
        if (id==101 && code==CN_COMMAND && !info) { ++helps; return TRUE; }
        return CFrameWndEx::OnCmdMsg(id,code,extra,info);
    }
    bool cancelPopup{}, opened{};
    void ExerciseMenu() {
        SetActiveWindow();
        SetFocus();
        opened=false;
        cancelPopup=true;
        SendMessage(WM_SYSCOMMAND,SC_KEYMENU,VK_SPACE);
        cancelPopup=false;
        pump();
        check(opened,"original system popup opened and cancelled");
    }
    LRESULT WindowProc(UINT msg,WPARAM w,LPARAM l) override {
        if (cancelPopup && msg==WM_INITMENUPOPUP) {
            opened=reinterpret_cast<HMENU>(w)==::GetSystemMenu(m_hWnd,FALSE);
            PostMessage(WM_CANCELMODE);
        }
        if (msg==WM_CLOSE) { ++closes; return 0; }
        return CFrameWndEx::WindowProc(msg,w,l);
    }
};
template<class Base> struct CountClose : Base {
    int closes{};
    LRESULT WindowProc(UINT msg,WPARAM w,LPARAM l) override {
        if (msg==WM_CLOSE) { ++closes; return 0; }
        return Base::WindowProc(msg,w,l);
    }
};
struct Multi : CountClose<CMDIFrameWndEx> {
    int tools{};
    BOOL OnCmdMsg(UINT id,int code,void* extra,AFX_CMDHANDLERINFO* info) override {
        if (id==102 && code==CN_COMMAND && !info) { ++tools; return TRUE; }
        return CMDIFrameWndEx::OnCmdMsg(id,code,extra,info);
    }
    CMenu menu;
    BOOL OnCreateClient(LPCREATESTRUCT cs, CCreateContext* context) override {
        // A resource-free MDI frame needs a window menu during client creation.
        menu.CreateMenu();
        menu.AppendMenu(MF_POPUP,UINT_PTR(::CreatePopupMenu()),L"Window");
        menu.AppendMenu(MF_POPUP,UINT_PTR(::CreatePopupMenu()),L"Help");
        SetMenu(&menu);
        auto ok=CMDIFrameWndEx::OnCreateClient(cs,context);
        SetMenu(nullptr);
        return ok;
    }
};
struct Original {
    CMFCRibbonApplicationButton menu;
    CMFCRibbonBar bar;
    explicit Original(CFrameWnd& parent) {
        check(bar.Create(&parent),"stock Ribbon created");
        bar.SetApplicationButton(&menu,CSize(45,45));
        bar.AddMainCategory(L"Menu",0,0);
        auto* category=bar.AddCategory(L"Lab",0,0);
        category->AddPanel(L"Actions")->Add(new CMFCRibbonButton(101,L"Help"));
        CList<UINT,UINT> commands;
        commands.AddTail(101);
        bar.SetQuickAccessCommands(commands);
        parent.RecalcLayout();
        bar.RecalcLayout();
    }
    ~Original() {
        if (bar.GetSafeHwnd()) bar.DestroyWindow();
    }
};
int wmain(int argc,wchar_t** argv) {
#ifdef _WIN64
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
    using namespace styler;
    check(argc==2 && AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),SW_SHOWNORMAL),"MFC initialized");
    auto dll=LoadLibraryW(argv[1]);
    auto probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"MacdowsTitleLayoutProbeV1"));
    auto attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"MacdowsTitleLayoutAttachV1"));
#ifdef _M_IX86
    if (!probe) probe=reinterpret_cast<AdapterProbeV1>(GetProcAddress(dll,"_MacdowsTitleLayoutProbeV1@4"));
    if (!attach) attach=reinterpret_cast<AdapterAttachV1>(GetProcAddress(dll,"_MacdowsTitleLayoutAttachV1@4"));
#endif
    check(dll && probe && attach,"release adapter contract");
    auto* single=new Frame;
    CFrameWnd* frame=single;
    app.m_pMainWnd=frame;
    check(frame->Create(nullptr,L"Standard Ribbon",WS_OVERLAPPEDWINDOW,CRect(100,100,950,600)),"plain frame");
    AdapterContextV1 context;
    context.window=frame->GetSafeHwnd();
    context.owner=CreateWindowExW(0,L"Static",L"Test Owner",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    context.adapterId=298;
    check(context.owner && probe(&context)==ERROR_NOT_SUPPORTED,"plain system frame left alone");
    CMFCRibbonApplicationButton skin;
    auto row=std::make_unique<Original>(*frame);
    frame->ShowWindow(SW_SHOWNOACTIVATE);
    frame->UpdateWindow();
    pump();
    // Measure the stock skin in this DPI and visual manager before mounting.
    row->bar.SetApplicationButton(&skin,CSize(53,46));
    row->bar.RecalcLayout();
    const auto skinSize=skin.GetRect().Size();
    check(skinSize.cx>0 && skinSize.cy>0,"stock skin measured");
    row->bar.SetApplicationButton(&row->menu,CSize(45,45));
    row->bar.RecalcLayout();
    pump();
    auto diag=[&](Metric m,int index=0) { return frame->SendMessage(DiagnosticMessage(),WPARAM(m),index); };
    auto slot=[&](int index) {
        CPoint p(int(diag(Metric::ButtonCenterX,index)),int(diag(Metric::ButtonCenterY,index)));
        row->bar.ScreenToClient(&p);
        return MAKELPARAM(p.x,p.y);
    };
    auto down=[&](LPARAM p) {
        row->bar.SendMessage(WM_MOUSEMOVE,0,p);
        row->bar.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,p);
    };
    auto up=[&](LPARAM p) {
        row->bar.SendMessage(WM_LBUTTONUP,0,p);
        pump();
    };
    auto click=[&](LPARAM p) { down(p); up(p); };
    auto interrupt=[&](LPARAM p,HWND target) {
        auto bar=row->bar.GetSafeHwnd();
        down(p);
        check(::GetCapture()==bar && SetWindowSubclass(bar,Interrupt,1,DWORD_PTR(target)),
              "interrupt the next capture release");
        up(p);
        DWORD_PTR data{};
        check(!::GetCapture() && !GetWindowSubclass(bar,Interrupt,1,&data) && ::IsWindowEnabled(target),
              "host recovered synchronously inside release");
    };
    auto root=context.window;
    auto bind=[&] {
        const auto before=row->bar.GetApplicationButton()->GetRect();
        check(probe(&context)==ERROR_SUCCESS && row->bar.GetApplicationButton()->GetRect()==before &&
            (frame->GetStyle()&WS_DLGFRAME),"read-only probe");
        SetPropW(root,RequestProperty,context.owner);
        auto result=attach(&context);
        RemovePropW(root,RequestProperty);
        check(result==ERROR_SUCCESS && GetPropW(root,OwnerProperty)==context.owner &&
            GetPropW(root,OwnerLeaseProperty),"single session acquired");
        pump();
    };
    bind();
    auto lease=GetPropW(root,OwnerLeaseProperty);
    auto attached=[&] { return diag(Metric::InlineWidth)>0 && !(frame->GetStyle()&WS_DLGFRAME); };
    auto order=[&] {
        auto x=[&](int i){ return diag(Metric::ButtonCenterX,i); };
        const auto dpi=GetDpiForWindow(row->bar.GetSafeHwnd());
        const auto inset=MulDiv(8,dpi,96), width=MulDiv(20,dpi,96);
        CRect bounds;
        row->bar.GetWindowRect(bounds);
        std::printf("Ribbon dpi=%u x=%ld,%ld,%ld inset=%ld width=%ld\n",dpi,
            long(x(0)-bounds.left),long(x(1)-bounds.left),long(x(2)-bounds.left),
            long(diag(Metric::InlineLeft)),long(diag(Metric::InlineWidth)));
        return attached() && diag(Metric::InlineLeft)==inset && x(0)-bounds.left==inset+width/2 &&
               x(1)-x(0)==width && x(2)-x(1)==width;
    };
    check(order() && row->menu.GetRect().left==diag(Metric::InlineWidth),"three real slots before stock menu");
    interrupt(slot(0),root);
    check(!single->closes && order(),"frame close cancelled across synchronous modal transition");
    auto interrupted=[&](LPARAM point,UINT enter,UINT leave,WPARAM setting=0,HWND target=nullptr) {
        down(point);
        check(::GetCapture()==row->bar.GetSafeHwnd(),"press before frame interruption");
        ::SendMessageW(target ? target : root,enter,setting,0);
        if (leave) ::SendMessageW(root,leave,leave==WM_ACTIVATEAPP,0);
        const bool released=!::GetCapture();
        up(point);
        return released && order();
    };
    auto moved=[&](LPARAM point) {
        const auto window=frame->GetSafeHwnd();
        RECT before{};
        if (!::GetWindowRect(window,&before)) return false;
        down(point);
        const bool held=::GetCapture()==row->bar.GetSafeHwnd();
        const auto flags=SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER;
        ::SetWindowPos(window,nullptr,before.left+25,before.top,0,0,flags);
        const bool released=!::GetCapture();
        ::SetWindowPos(window,nullptr,before.left,before.top,0,0,flags);
        up(point);
        return held && released && order();
    };
    check(moved(slot(0)) && !single->closes,"programmatic move cancels ribbon red");
    check(interrupted(slot(0),WM_KEYDOWN,0,VK_ESCAPE) && !single->closes,"Escape in frame cancels ribbon red");
    check(interrupted(slot(0),WM_SYSKEYDOWN,0,VK_ESCAPE,row->bar.GetSafeHwnd()) && !single->closes,
          "Escape in ribbon cancels frame red");
    check(interrupted(slot(0),WM_ENTERSIZEMOVE,WM_EXITSIZEMOVE) && !single->closes,
          "frame move cancels ribbon red");
    check(interrupted(slot(0),WM_ACTIVATEAPP,WM_ACTIVATEAPP) && !single->closes,
          "app switch cancels ribbon red");
    check(interrupted(slot(0),WM_SETTINGCHANGE,0,SPI_SETHIGHCONTRAST) && !single->closes,
          "contrast change cancels frame red");
    check(interrupted(slot(0),WM_SYSCOLORCHANGE,0,0,row->bar.GetSafeHwnd()) && !single->closes,
          "ribbon palette change cancels frame red");
    for (UINT event : {WM_DISPLAYCHANGE, WM_DWMCOLORIZATIONCOLORCHANGED, WM_DWMCOMPOSITIONCHANGED})
        check(interrupted(slot(0),event,0) && !single->closes,"display switch cancels frame red");
    auto visibility=[&](HWND target,LPARAM point) {
        down(point);
        check(::GetCapture()==row->bar.GetSafeHwnd(),"press before visibility change");
        constexpr UINT keep=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
        check(::SetWindowPos(target,nullptr,0,0,0,0,keep|SWP_HIDEWINDOW) && !::IsWindowVisible(target) &&
              ::SetWindowPos(target,nullptr,0,0,0,0,keep|SWP_SHOWWINDOW) && ::IsWindowVisible(target),
              "hide and reshow without activation");
        const bool free=!::GetCapture();
        up(point);
        return free && order();
    };
    check(visibility(root,slot(0)) && !single->closes,"frame visibility cancels red and releases capture");
    check(visibility(row->bar.GetSafeHwnd(),slot(0)) && !single->closes,"ribbon visibility cancels red");
    auto* tool=row->bar.GetQuickAccessToolbar()->GetButton(0);
    auto toolCenter=tool->GetRect().CenterPoint();
    click(MAKELPARAM(toolCenter.x,toolCenter.y));
    check(single->helps==1 && !single->closes,"stock toolbar still routes its own command");
    auto systemMenu=::GetSystemMenu(root,FALSE);
    ::EnableMenuItem(systemMenu,SC_RESTORE,MF_BYCOMMAND|MF_GRAYED);
    single->ExerciseMenu();
    check((::GetMenuState(systemMenu,SC_RESTORE,MF_BYCOMMAND)&MFS_DISABLED)==MFS_DISABLED,
          "host-disabled restore survives popup cancellation");
    ::EnableMenuItem(systemMenu,SC_RESTORE,MF_BYCOMMAND|MF_ENABLED);
    single->ExerciseMenu();
    click(slot(2));
    check(frame->IsZoomed() && order(),"green maximizes");
    click(slot(2));
    check(!frame->IsZoomed() && order(),"green restores");
    click(slot(1));
    check(frame->IsIconic(),"yellow minimizes");
    frame->ShowWindow(SW_RESTORE);
    pump();
    auto old=slot(2);
    down(old);
    frame->ModifyStyle(WS_MINIMIZEBOX|WS_MAXIMIZEBOX,0);
    up(old);
    check(attached() && !frame->IsZoomed() && !diag(Metric::ButtonCenterX,1) &&
        !diag(Metric::ButtonCenterX,2) && !single->closes,"withdrawn command cancels old press");
    const auto stale=slot(0);
    down(stale);
    row->bar.SetApplicationButton(&skin,CSize(53,46));
    row->bar.RecalcLayout();
    row->bar.RedrawWindow();
    up(stale);
    std::printf("native skin=%ldx%ld mounted=%ldx%ld left=%ld reserved=%ld\n",
        skinSize.cx,skinSize.cy,skin.GetRect().Width(),skin.GetRect().Height(),skin.GetRect().left,long(diag(Metric::InlineWidth)));
    check(attached() && !single->closes && row->bar.GetApplicationButton()==&skin &&
        skin.GetRect().Size()==skinSize && skin.GetRect().left==diag(Metric::InlineWidth),
        "new skin retains new menu and cancels old press");
    frame->ModifyStyle(0,WS_MINIMIZEBOX|WS_MAXIMIZEBOX);
    frame->ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
    row->bar.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
    pump();
    check(order() && skin.GetRect().left==0,"mirrored order preserves menu slot");
    click(slot(0));
    check(single->closes==1,"mirrored close delivered once and vetoed");
    row->bar.ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
    frame->ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
    frame->ModifyStyle(0,WS_DLGFRAME);
    frame->SendMessage(WM_THEMECHANGED);
    pump();
    check(order() && skin.GetRect().left==diag(Metric::InlineWidth),"direction and native frame refresh");
    const auto priorRed=slot(0);
    down(priorRed);
    row->bar.SetQuickAccessToolbarOnTop(FALSE);
    row->bar.RecalcLayout();
    row->bar.RedrawWindow();
    up(priorRed);
    check(order() && !::GetCapture() && single->closes==1 && skin.GetRect().left==diag(Metric::InlineWidth) &&
          !row->bar.IsQuickAccessToolbarOnTop(),"bottom toolbar keeps lights and cancels old red");
    auto lower=row->bar.GetQuickAccessToolbar()->GetButton(0)->GetRect();
    check(!lower.IsRectEmpty() && lower.top>=skin.GetRect().bottom,"separate lower command row");
    click(MAKELPARAM(lower.CenterPoint().x,lower.CenterPoint().y));
    check(single->helps==2 && single->closes==1,"bottom toolbar command delivered once");
    frame->SendMessage(WM_THEMECHANGED);
    pump();
    check(order() && !row->bar.IsQuickAccessToolbarOnTop() && row->bar.GetApplicationButton()==&skin,
          "bottom toolbar and current menu survive theme");
    row->bar.SetQuickAccessToolbarOnTop(TRUE);
    row->bar.RecalcLayout();
    row->bar.RedrawWindow();
    check(order(),"top placement resumes");
    const auto press=slot(0);
    down(press);
    // MFC retains the frame's pointer until AddPane registers the successor.
    auto retired=std::move(row);
    single->RemovePaneFromDockManager(&retired->bar,FALSE,FALSE,FALSE,nullptr);
    retired->bar.DestroyWindow();
    pump();
    check((frame->GetStyle()&WS_DLGFRAME) && !diag(Metric::InlineWidth),"child destruction hands back original caption");
    row=std::make_unique<Original>(*frame);
    retired.reset();
    pump();
    up(press);
    check(order() && GetPropW(root,OwnerLeaseProperty)==lease && single->closes==1,
        "replacement Ribbon rebound, stale click inert");
    click(slot(0));
    check(single->closes==2,"replacement close delivered once");
    auto detach=[&](HANDLE id) { return frame->SendMessage(DetachMessage(),WPARAM(context.owner),LPARAM(id)); };
    check(detach(lease)==Acknowledged && !GetPropW(root,OwnerProperty) && !GetPropW(root,OwnerLeaseProperty) &&
        (frame->GetStyle()&WS_DLGFRAME) && row->menu.GetRect().left==0,"release restores latest Ribbon");
    bind();
    check(!detach(lease) && order(),"retired lease cannot remove replacement");
    DestroyWindow(context.owner);
    const auto until=GetTickCount64()+1500;
    while (GetPropW(root,OwnerProperty) && GetTickCount64()<until) {
        MsgWaitForMultipleObjects(0,nullptr,FALSE,150,QS_ALLINPUT);
        pump();
    }
    check(!GetPropW(root,OwnerProperty) && !GetPropW(root,OwnerLeaseProperty) &&
        (frame->GetStyle()&WS_DLGFRAME) && row->menu.GetRect().left==0,"owner loss automatically restores controls");
    frame->DestroyWindow();
    row.reset();
    CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(TabPaint));
    auto* multi=new Multi;
    app.m_pMainWnd=frame=multi;
    check(multi->Create(nullptr,L"MDI Ribbon",WS_OVERLAPPEDWINDOW,CRect(100,100,950,600)),"MDI frame");
    context.window=root=multi->GetSafeHwnd();
    context.owner=CreateWindowExW(0,L"Static",L"MDI Owner",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
    row=std::make_unique<Original>(*multi);
    auto* action=new CMFCRibbonButton(102,L"Options");
    row->bar.AddToTabs(action);
    row->bar.SetQuickAccessToolbarOnTop(FALSE);
    row->bar.RecalcLayout();
    multi->ShowWindow(SW_SHOWNOACTIVATE);
    pump();
    auto* doc=new CountClose<CMDIChildWndEx>;
    check(doc->Create(nullptr,L"Document",WS_VISIBLE|WS_CHILD|WS_OVERLAPPEDWINDOW,CFrameWnd::rectDefault,multi),"MDI document");
    multi->MDIMaximize(doc);
    pump();
    auto documentKey=[&](UINT id) -> CMFCRibbonCaptionButton* {
        CArray<CMFCRibbonBaseElement*,CMFCRibbonBaseElement*> elements;
        row->bar.GetElementsByID(id,elements);
        for (int i=0;i<elements.GetSize();++i) {
            auto* button=DYNAMIC_DOWNCAST(CMFCRibbonCaptionButton,elements[i]);
            if (button && button->IsMDIChildButton()) return button;
        }
        return nullptr;
    };
    auto* stock=documentKey(SC_CLOSE);
    check(stock && stock->GetRect().left>row->menu.GetRect().right,"stock MDI close at trailing edge");
    auto original=stock->GetRect();
    bind();
    auto documentOrder=[&](bool mirror=false) {
        auto* red=documentKey(SC_CLOSE);
        auto* yellow=documentKey(SC_MINIMIZE);
        auto* green=documentKey(SC_RESTORE);
        if (!red || !yellow || !green) return false;
        const auto r=red->GetRect(),y=yellow->GetRect(),g=green->GetRect();
        CRect client;
        row->bar.GetClientRect(client);
        std::printf("document cells %d..%d %d..%d %d..%d disabled=%d menu=%d client=%d\n",
            r.left,r.right,y.left,y.right,g.left,g.right,red->IsDisabled(),row->menu.GetRect().left,client.right);
        const auto inset=MulDiv(8,GetDpiForWindow(row->bar.GetSafeHwnd()),96);
        return !r.IsRectEmpty() && !y.IsRectEmpty() && !g.IsRectEmpty() && !red->IsDisabled() &&
            (mirror ? r.right==client.right-inset && g.right<=y.left && y.right<=r.left :
                r.left==client.left+inset && r.right<=y.left && y.right<=g.left && g.right<=row->menu.GetRect().left);
    };
    auto checkPaint=[&] {
        TabPaint::sample=true;
        row->bar.RedrawWindow();
        check(!TabPaint::sample && TabPaint::red>=0 && TabPaint::red<TabPaint::yellow &&
            TabPaint::yellow<TabPaint::green && TabPaint::green<diag(Metric::InlineWidth),
            "document paint starts at physical left in red yellow green order");
    };
    check(!row->bar.IsQuickAccessToolbarOnTop() && doc->IsZoomed() && multi->MDIGetActive()==doc && order(),"lower toolbar at initial MDI attach preserves main lights");
    check(documentOrder() && stock!=documentKey(SC_CLOSE) && stock->GetRect().IsRectEmpty() &&
        !stock->IsVisible() && stock->IsDisabled() && stock->GetID()==0,"document group replaces old keys at physical left");
    auto at=[](CMFCRibbonBaseElement* key) {
        check(key && !key->GetRect().IsRectEmpty(),"live command cell");
        auto center=key->GetRect().CenterPoint();
        return MAKELPARAM(center.x,center.y);
    };
    checkPaint();
    click(at(action));
    check(multi->tools==1 && !multi->closes && !doc->closes,"independent document tab action preserved");
    click(MAKELPARAM(original.CenterPoint().x,original.CenterPoint().y));
    check(!doc->closes && !multi->closes,"retired document hit inactive");
    click(at(documentKey(SC_CLOSE)));
    check(doc->closes==1 && !multi->closes,"document close routes only to document");
    click(slot(0));
    check(doc->closes==1 && multi->closes==1,"main red routes only to main frame");
    check(detach(GetPropW(root,OwnerLeaseProperty))==Acknowledged && (multi->GetStyle()&WS_DLGFRAME) &&
        row->menu.GetRect().left==0 && doc->IsZoomed() && documentKey(SC_CLOSE)==stock &&
        stock->IsVisible() && !stock->IsDisabled() && stock->GetRect()==original,"MDI release preserves document and original keys");
    bind();
    frame->ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
    row->bar.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
    row->bar.RecalcLayout();
    row->bar.RedrawWindow();
    pump();
    check(order() && documentOrder(true),"mirrored document controls at physical left");
    checkPaint();
    click(at(documentKey(SC_CLOSE)));
    check(doc->closes==2 && multi->closes==1,"mirrored document close");
    row->bar.ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
    frame->ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
    row->bar.RecalcLayout();
    row->bar.RedrawWindow();
    pump();
    check(order() && documentOrder(),"document layout after direction change");
    auto held=at(documentKey(SC_CLOSE));
    down(held);
    auto* next=new CountClose<CMDIChildWndEx>;
    check(next->Create(nullptr,L"Second",WS_VISIBLE|WS_CHILD|WS_OVERLAPPEDWINDOW,CFrameWnd::rectDefault,multi),"second document");
    multi->MDIMaximize(next);
    pump();
    up(held);
    check(!::GetCapture() && !next->closes && doc->closes==2 && documentOrder(),"switch cancels former press");
    click(at(documentKey(SC_CLOSE)));
    check(next->closes==1 && doc->closes==2,"new document owns fresh close");
    interrupt(at(documentKey(SC_CLOSE)),next->GetSafeHwnd());
    check(next->closes==1 && doc->closes==2 && multi->closes==1 && documentOrder(),
          "document close cancelled across synchronous modal transition");
    check(visibility(next->GetSafeHwnd(),at(documentKey(SC_CLOSE))) &&
          next->closes==1 && multi->closes==1 && documentOrder(),"document visibility cancels its own red");
    check(interrupted(at(documentKey(SC_CLOSE)),WM_KEYDOWN,0,VK_ESCAPE,next->GetSafeHwnd()) &&
          next->closes==1 && multi->closes==1 && documentOrder(),"Escape in active document cancels merged red");
    check(moved(at(documentKey(SC_CLOSE))) && next->closes==1 && multi->closes==1 && documentOrder(),
          "programmatic move cancels merged document red");
    check(interrupted(at(documentKey(SC_CLOSE)),WM_ENTERSIZEMOVE,WM_EXITSIZEMOVE) &&
          next->closes==1 && multi->closes==1 && documentOrder(),"frame move cancels document red");
    check(interrupted(at(documentKey(SC_CLOSE)),WM_ACTIVATEAPP,WM_ACTIVATEAPP) &&
          next->closes==1 && multi->closes==1 && documentOrder(),"app switch cancels document red");
    check(interrupted(at(documentKey(SC_CLOSE)),WM_SETTINGCHANGE,0,SPI_SETNONCLIENTMETRICS,next->GetSafeHwnd()) &&
          next->closes==1 && multi->closes==1 && documentOrder(),"document metrics cancel merged red");
    auto pendingClose=at(documentKey(SC_CLOSE));
    down(pendingClose);
    check(::GetCapture()==row->bar.GetSafeHwnd(),"document press acquired");
    next->EnableWindow(FALSE);
    next->EnableWindow(TRUE);
    up(pendingClose);
    check(!::GetCapture() && next->closes==1,"disabled document cancels press and releases capture");
    click(at(documentKey(SC_RESTORE)));
    check(!next->IsZoomed() && !documentKey(SC_CLOSE) && order(),"green restores document without changing frame");
    multi->MDIMaximize(next);
    pump();
    check(documentOrder(),"document remaximized");
    click(at(documentKey(SC_MINIMIZE)));
    check(next->IsIconic() && !multi->IsIconic(),"yellow minimizes only document");
    multi->MDIMaximize(doc);
    pump();
    check(documentOrder(),"document regained tab commands");
    click(at(action));
    check(multi->tools==2,"tab action retained through document changes");
    auto oldDocumentPress=at(documentKey(SC_CLOSE));
    down(oldDocumentPress);
    check(detach(GetPropW(root,OwnerLeaseProperty))==Acknowledged && !::GetCapture(),"release during active document press");
    up(oldDocumentPress);
    check(doc->closes==2 && next->closes==1 && multi->closes==1,"old press inert after release");
    click(at(documentKey(SC_CLOSE)));
    check(doc->closes==3 && next->closes==1 && multi->closes==1,"original command returned to active document");
    DestroyWindow(context.owner);
    multi->DestroyWindow();
    app.m_pMainWnd=nullptr;
}
