#include <afxwin.h>
#include <afxext.h>
#include "../../mfc-ribbon-title.h"
#include <cstdio>
#include <cstdlib>

CWinApp app;
static void check(bool ok, const char* name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}
struct Host : CFrameWndEx {
    int closes{}, helps{};
    bool testingPopup{}, opened{};
    void Popup() {
        SetActiveWindow();
        SetFocus();
        testingPopup=true;
        opened=false;
        SendMessage(WM_SYSCOMMAND,SC_KEYMENU,VK_SPACE);
        testingPopup=false;
        check(opened,"native system popup opened and cancelled");
    }
    BOOL OnCmdMsg(UINT id,int code,void* extra,AFX_CMDHANDLERINFO* info) override {
        if (id==101 && code==CN_COMMAND && !info) { ++helps; return TRUE; }
        return CFrameWndEx::OnCmdMsg(id,code,extra,info);
    }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        if (testingPopup && msg==WM_INITMENUPOPUP) {
            opened=reinterpret_cast<HMENU>(w)==::GetSystemMenu(m_hWnd,FALSE);
            PostMessage(WM_CANCELMODE);
        }
        if (msg == WM_CLOSE) { ++closes; return 0; }
        return CFrameWndEx::WindowProc(msg,w,l);
    }
};
struct Ribbon : styler::mfc::RibbonTitle {
    CRect Caption() const { return m_rectCaption; }
    bool Captured() const { return m_pPressed != nullptr; }
};
struct Menu : styler::mfc::RibbonMenuButton {
    int calls{};
    bool sample{};
    int red{-1}, yellow{-1}, green{-1};
    void OnDraw(CDC* dc) override {
        RibbonMenuButton::OnDraw(dc);
        if (!sample) return;
        sample=false;
        auto layout=dc->GetLayout();
        dc->SetLayout(LAYOUT_LTR);
        // Test the rendered buffer, independently of the Ribbon hit test.
        const auto rect=static_cast<Ribbon*>(GetParentRibbonBar())->Caption();
        for (int x=rect.left; x<rect.right && (red<0 || yellow<0 || green<0); ++x) {
            for (int y=rect.top; y<rect.bottom; ++y) {
                auto pixel=dc->GetPixel(x,y);
                auto r=GetRValue(pixel),g=GetGValue(pixel),b=GetBValue(pixel);
                if (red<0 && r>200 && g<140 && b<140) red=x;
                if (yellow<0 && r>200 && g>150 && g<220 && b<110) yellow=x;
                if (green<0 && g>150 && r<110 && b<140) green=x;
            }
        }
        dc->SetLayout(layout);
        printf("paint layout=%lu red=%d yellow=%d green=%d\n",layout,red,yellow,green);
    }
    void OnLButtonDown(CPoint) override { ++calls; }
};
void pump() {
    MSG m{};
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

int wmain(int argc, wchar_t** argv) {
    const bool mirror=argc==2 && !wcscmp(argv[1],L"--mirror");
    check(AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),SW_SHOWNORMAL),"MFC initialized");
    auto* host = new Host;
    app.m_pMainWnd = host;
    check(host->Create(nullptr,L"MFC Ribbon",WS_CAPTION|WS_SYSMENU|WS_THICKFRAME,
        CRect(100,100,950,600)), "single-close frame");
    Menu menu;
    Ribbon ribbon;
    check(ribbon.Create(host), "created original MFC Ribbon");
    ribbon.SetApplicationButton(&menu,CSize(45,45));
    ribbon.AddMainCategory(L"Menu",0,0);
    auto* category=ribbon.AddCategory(L"LayoutLab",0,0);
    category->AddPanel(L"Actions")->Add(new CMFCRibbonButton(101,L"Help"));
    CList<UINT,UINT> commands;
    commands.AddTail(101);
    ribbon.SetQuickAccessCommands(commands);
    host->RecalcLayout();
    host->ShowWindow(SW_SHOWNOACTIVATE);
    host->UpdateWindow();
    pump();
    if (mirror) {
        host->ModifyStyle(0,WS_MINIMIZEBOX|WS_MAXIMIZEBOX);
        host->ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        ribbon.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        ribbon.RecalcLayout();
        pump();
    }
    auto old=menu.GetRect();
    auto qat=ribbon.GetQuickAccessToolbarLocation();
    auto inspect=[&](const char* label) {
        const auto cap=ribbon.Caption(), a=menu.GetRect(), q=ribbon.GetQuickAccessToolbarLocation();
        TITLEBARINFO info{sizeof(info)};
        GetTitleBarInfo(host->m_hWnd,&info);
        printf("%s style=%08lX title=%ld..%ld menu=%ld..%ld qat=%ld..%ld glass=%d nativeClose=%lX active=%d\n",
            label,host->GetStyle(),cap.left,cap.right,a.left,a.right,q.left,q.right,
            ribbon.IsTransparentCaption(),info.rgstate[5],ribbon.HasTitleLight());
        fflush(stdout);
    };
    inspect("original");
    check(!old.IsRectEmpty() && !qat.IsRectEmpty() && ribbon.IsReplaceFrameCaption(),"native menu and Quick Access");
    auto title=[&]{
        TITLEBARINFOEX t{sizeof(t)};
        host->SendMessage(WM_GETTITLEBARINFOEX,0,reinterpret_cast<LPARAM>(&t));
        return t;
    };
    auto original=title();
    auto sysClose=CRect(original.rgrect[5]).CenterPoint();
    auto sysHit=[&]{ return host->SendMessage(WM_NCHITTEST,0,MAKELPARAM(sysClose.x,sysClose.y)); };
    printf("before hit=%lld oldclose=%ld,%ld\n",sysHit(),sysClose.x,sysClose.y);
    if (mirror) {
        // The system popup can predate attachment to an existing frame.
        const auto sys = ::GetSystemMenu(host->m_hWnd, FALSE);
        check(sys && ::EnableMenuItem(sys, SC_RESTORE, MF_BYCOMMAND | MFS_DISABLED) != UINT(-1)
              && (::GetMenuState(sys, SC_RESTORE, MF_BYCOMMAND) & MFS_DISABLED) == MFS_DISABLED,
              "redundant restore grayed before attach");
    }
    ribbon.SetTitleLights(menu,true);
    pump();
    inspect("attached");
    const int inset=MulDiv(8,GetDpiForWindow(ribbon.GetSafeHwnd()),96);
    auto click=[&](CRect r){
        auto p=r.CenterPoint();
        ribbon.SendMessage(WM_MOUSEMOVE,0,MAKELPARAM(p.x,p.y));
        ribbon.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        ribbon.SendMessage(WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
        pump();
    };
    if (mirror) {
        check(ribbon.HasTitleLight() && menu.GetRect()==old && ribbon.GetQuickAccessToolbarLocation()==qat,
            "mirrored commands preserve both original slots");
        menu.sample=true;
        ribbon.RedrawWindow(nullptr,nullptr,RDW_INVALIDATE | RDW_UPDATENOW);
        auto mirroredHit=[&](int x) {
            CRect r;
            ribbon.GetWindowRect(r);
            auto p=ribbon.Caption().CenterPoint();
            p.x=x;
            p+=r.TopLeft();
            ribbon.ScreenToClient(&p);
            auto* hit=ribbon.HitTest(p);
            printf("physical %d input %ld hit %x\n",x,p.x,hit?hit->GetID():0);
            return hit;
        };
        check(menu.red>=0 && menu.red<menu.yellow && menu.yellow<menu.green,"painted in physical order");
        auto* red=mirroredHit(menu.red);
        check(red && red->GetID()==SC_CLOSE && red->GetRect().left==ribbon.Caption().left+inset,
            "painted red matches first caption slot");
        auto* minimize=mirroredHit(menu.yellow);
        auto* maximize=mirroredHit(menu.green);
        check(minimize && minimize->GetID()==SC_MINIMIZE && maximize && maximize->GetID()==SC_MAXIMIZE,
            "yellow and green input match painted order");
        auto press=[&](int x) {
            CRect r;
            ribbon.GetWindowRect(r);
            CPoint p(r.left+x,r.top+ribbon.Caption().CenterPoint().y);
            auto screen=MAKELPARAM(p.x,p.y);
            check(host->SendMessage(WM_NCHITTEST,0,screen)==HTCLIENT &&
                ribbon.SendMessage(WM_NCHITTEST,0,screen)==HTCLIENT,
                "frame and DWM route the painted command to the Ribbon client");
            ribbon.ScreenToClient(&p);
            auto param=MAKELPARAM(p.x,p.y);
            ribbon.SendMessage(WM_MOUSEMOVE,0,param);
            ribbon.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,param);
            ribbon.SendMessage(WM_LBUTTONUP,0,param);
            pump();
        };
        press(menu.red);
        click(menu.GetRect());
        click(ribbon.GetQuickAccessToolbar()->GetButton(0)->GetRect());
        check(host->closes==1 && host->helps==1 && menu.calls==1,"separate mirror actions delivered once");
        press(menu.green);
        check(host->IsZoomed() && ribbon.HasTitleLight(),"mirrored maximize");
        press(menu.green);
        check(!host->IsZoomed() && ribbon.HasTitleLight(),"mirrored restore");
        ribbon.ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
        host->ModifyStyleEx(WS_EX_LAYOUTRTL,0,SWP_FRAMECHANGED);
        pump();
        check(ribbon.HasTitleLight() && menu.GetRect().left>old.left &&
            ribbon.HitTest(CPoint(inset,ribbon.Caption().CenterPoint().y))==red,"live return to ordinary layout");
        ribbon.ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        host->ModifyStyleEx(0,WS_EX_LAYOUTRTL,SWP_FRAMECHANGED);
        pump();
        check(ribbon.HasTitleLight() && menu.GetRect()==old && mirroredHit(menu.red)==red,
            "live mirror reuses original command");
        host->ModifyStyle(WS_MINIMIZEBOX|WS_MAXIMIZEBOX,0);
        pump();
        check(ribbon.HasTitleLight() && minimize->GetRect().IsRectEmpty() &&
            maximize->GetRect().IsRectEmpty() && mirroredHit(menu.red)==red && sysHit()!=HTCLOSE,
            "owned-style single close keeps the physical first slot");
        auto* system=host->GetSystemMenu(FALSE);
        system->EnableMenuItem(SC_CLOSE, MF_BYCOMMAND|MF_GRAYED);
        press(menu.red);
        check(host->closes==1,"disabled native close blocks mirror activation");
        system->EnableMenuItem(SC_CLOSE, MF_BYCOMMAND|MF_ENABLED);
        press(menu.red);
        check(host->closes==2,"re-enabled close delivered once");
        ribbon.SetTitleLights(menu,false);
        check((host->GetStyle()&WS_CAPTION)==WS_CAPTION && !ribbon.HasTitleLight() &&
            menu.GetRect()==old && ribbon.GetQuickAccessToolbarLocation()==qat,"mirror detached");
        host->DestroyWindow();
        app.m_pMainWnd=nullptr;
        return 0;
    }
    TITLEBARINFO t{sizeof(t)};
    GetTitleBarInfo(host->m_hWnd,&t);
    printf("after hit=%lld oldtitle=%lX oldclose=%lX\n",sysHit(),t.rgstate[0],title().rgstate[5]);
    check((t.rgstate[0]&STATE_SYSTEM_INVISIBLE) && sysHit()!=HTCLOSE &&
        title().rgstate[5]==(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_UNAVAILABLE),"retired native title hit and accessibility");
    const auto cap=ribbon.Caption();
    auto* light=ribbon.HitTest(CPoint(cap.left+inset,cap.CenterPoint().y));
    check(light && light->GetRect().left==cap.left+inset &&
          ribbon.HitTest(CPoint(cap.left+inset-1,cap.CenterPoint().y))!=light,
          "leading space outside red hit");
    check(ribbon.HasTitleLight() && light && light->GetID()==SC_CLOSE, "red is the first hit in the caption");
    check(light->GetRect().Width()==MulDiv(20,GetDpiForWindow(ribbon.GetSafeHwnd()),96),
        "standard 20 DIP caption slot");
    check(light->GetRect().right<=menu.GetRect().left && menu.GetRect().Size()==old.Size() &&
        menu.GetRect().right<=ribbon.GetQuickAccessToolbarLocation().left,"main menu kept between red and QAT");
    click(light->GetRect());
    check(host->closes==1,"red delivered one cancellable system close");
    click(menu.GetRect());
    check(menu.calls==1 && host->closes==1,"original menu handler retained");
    auto pressed=light->GetRect().CenterPoint();
    auto param=MAKELPARAM(pressed.x,pressed.y);
    ribbon.SendMessage(WM_MOUSEMOVE,0,param);
    ribbon.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,param);
    check(ribbon.Captured(),"red press captured");
    host->EnableWindow(FALSE);
    host->EnableWindow(TRUE);
    ribbon.SendMessage(WM_LBUTTONUP,0,param);
    pump();
    check(host->closes==1 && ribbon.HasTitleLight(),"old press canceled across parent disable");
    for (HWND target : {host->GetSafeHwnd(),ribbon.GetSafeHwnd()}) {
        ribbon.SendMessage(WM_MOUSEMOVE,0,param);
        ribbon.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,param);
        check(ribbon.Captured(),"press before hide");
        constexpr UINT keep=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE;
        check(::SetWindowPos(target,nullptr,0,0,0,0,keep|SWP_HIDEWINDOW) && !::IsWindowVisible(target) &&
              ::SetWindowPos(target,nullptr,0,0,0,0,keep|SWP_SHOWWINDOW) && ::IsWindowVisible(target) &&
              !ribbon.Captured() && ::GetCapture()!=ribbon.GetSafeHwnd(),"visibility cancels only the lamp");
        ribbon.SendMessage(WM_LBUTTONUP,0,param);
        pump();
        check(host->closes==1 && ribbon.HasTitleLight(),"no stale close after reshow");
    }
    host->ModifyStyle(0,WS_DLGFRAME);
    host->SendMessage(WM_THEMECHANGED);
    pump();
    check(ribbon.HasTitleLight() && !(host->GetStyle()&WS_DLGFRAME) && menu.GetRect().Size()==old.Size(),
        "host caption refresh and theme preserve layout");
    host->ModifyStyle(0,WS_MINIMIZEBOX);
    pump();
    auto next=[&](CMFCRibbonBaseElement* previous, UINT command) {
        auto rect=previous->GetRect();
        auto* hit=ribbon.HitTest(CPoint(rect.right,rect.CenterPoint().y));
        check(hit && hit->GetID()==command && !hit->GetRect().IsRectEmpty(),"next slot matches current system command");
        return hit;
    };
    auto* yellow=next(light,SC_MINIMIZE);
    check(ribbon.HasTitleLight() && yellow->GetRect().right==menu.GetRect().left,
        "two commands use exactly two slots");
    host->ModifyStyle(0,WS_MAXIMIZEBOX);
    pump();
    auto* green=next(yellow,SC_MAXIMIZE);
    check(green->GetRect().right==menu.GetRect().left && menu.GetRect().Size()==old.Size() &&
          menu.GetRect().right<=ribbon.GetQuickAccessToolbarLocation().left && sysHit()!=HTCLOSE,
          "all three precede original application menu and QAT");
    inspect("three");
    auto* tool=ribbon.GetQuickAccessToolbar()->GetButton(0);
    check(tool && tool->GetID()==101 && !tool->GetRect().IsRectEmpty() &&
        ribbon.HitTest(tool->GetRect().CenterPoint())==tool,"QAT command still owns its slot");
    click(tool->GetRect());
    check(host->helps==1 && host->closes==1,"original QAT command delivered once");
    host->Popup();
    pump();
    click(green->GetRect());
    inspect("maximized");
    check(host->IsZoomed() && green->GetID()==SC_RESTORE && ribbon.HasTitleLight(),
        "maximize switches green to restore");
    click(green->GetRect());
    check(!host->IsZoomed() && green->GetID()==SC_MAXIMIZE && ribbon.HasTitleLight(),
        "restore switches green back");
    click(green->GetRect());
    check(host->IsZoomed(),"maximize for second system popup");
    host->Popup();
    pump();
    click(green->GetRect());
    check(!host->IsZoomed(),"green restores after maximized system popup");
    click(green->GetRect());
    check(host->IsZoomed(),"green maximizes again after maximized system popup");
    click(green->GetRect());
    auto sys=::GetSystemMenu(host->m_hWnd,FALSE);
    ::EnableMenuItem(sys,SC_MAXIMIZE,MF_BYCOMMAND|MF_GRAYED);
    click(green->GetRect());
    check(!host->IsZoomed(),"host-disabled maximize stays disabled");
    ::EnableMenuItem(sys,SC_MAXIMIZE,MF_BYCOMMAND|MF_ENABLED);
    click(yellow->GetRect());
    check(host->IsIconic(),"yellow minimizes host");
    host->ShowWindow(SW_RESTORE);
    pump();
    auto stale=green->GetRect().CenterPoint();
    auto down=MAKELPARAM(stale.x,stale.y);
    ribbon.SendMessage(WM_MOUSEMOVE,0,down);
    ribbon.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,down);
    host->ModifyStyle(WS_MINIMIZEBOX|WS_MAXIMIZEBOX,0);
    ribbon.SendMessage(WM_LBUTTONUP,0,down);
    pump();
    check(!host->IsZoomed() && host->helps==1 && menu.calls==1 && host->closes==1 &&
        green->GetRect().IsRectEmpty() && yellow->GetRect().IsRectEmpty() &&
        ribbon.HasTitleLight() && sysHit()!=HTCLOSE,"single close resumes without stale command");
    ribbon.SetQuickAccessToolbarOnTop(FALSE);
    ribbon.RecalcLayout();
    pump();
    check(ribbon.HasTitleLight() && !(host->GetStyle()&WS_DLGFRAME) && sysHit()!=HTCLOSE &&
        light->GetRect().left==ribbon.Caption().left+inset && light->GetRect().right<=menu.GetRect().left,
        "bottom toolbar keeps the single close before the menu");
    click(ribbon.GetQuickAccessToolbar()->GetButton(0)->GetRect());
    click(menu.GetRect());
    check(host->helps==2 && menu.calls==2 && host->closes==1,"lower toolbar and menu remain independent");
    ribbon.SetQuickAccessToolbarOnTop(TRUE);
    ribbon.RecalcLayout();
    pump();
    check(ribbon.HasTitleLight() && sysHit()!=HTCLOSE,"top row reattaches");
    ribbon.SetTitleLights(menu,false);
    pump();
    inspect("release");
    check(menu.GetRect()==old && ribbon.GetQuickAccessToolbarLocation()==qat &&
        (host->GetStyle()&WS_CAPTION)==WS_CAPTION,"released original slots and system caption");
    host->DestroyWindow();
    app.m_pMainWnd=nullptr;
}
