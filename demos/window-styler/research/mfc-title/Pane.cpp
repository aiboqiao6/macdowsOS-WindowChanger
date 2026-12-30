#include <afxwin.h>
#include <afxext.h>
#include "../../mfc-pane-title.h"
#include <cstdio>
#include <initializer_list>
#include <cstdlib>

CWinApp app;

static void check(bool ok, const char* name) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}

class Host final : public CFrameWndEx {
public:
    int dockClose = 0, floatClose = 0;
    bool allowGroupClose = true;
    CMFCTabCtrl* tabs = nullptr;
    CDockablePane* rejoinDuringApproval = nullptr;
    CWnd* notified = nullptr;
    int notices = 0;
    bool vetoContainer = false;
    bool veto = false, changeAtApproval = false, changeAtNotice = false;
    BOOL OnCloseDockingPane(CDockablePane*) override {
        ++dockClose;
        if (changeAtApproval) tabs->SetActiveTab(1 - tabs->GetActiveTab());
        return TRUE;
    }
    LRESULT WindowProc(UINT message, WPARAM w, LPARAM l) override {
        if (tabs && message == AFX_WM_ON_PRESS_CLOSE_BUTTON) {
            ++notices;
            notified = reinterpret_cast<CWnd*>(l);
            if (changeAtNotice) tabs->SetActiveTab(1 - tabs->GetActiveTab());
            return veto || (vetoContainer && notified == tabs->GetParent());
        }
        return CFrameWndEx::WindowProc(message, w, l);
    }
    BOOL OnCloseMiniFrame(CPaneFrameWnd*) override {
        ++floatClose;
        if (changeAtApproval && tabs) tabs->SetActiveTab(1 - tabs->GetActiveTab());
        if (rejoinDuringApproval) {
            rejoinDuringApproval->ShowPane(FALSE, FALSE, FALSE);
            rejoinDuringApproval->ShowPane(TRUE, FALSE, FALSE);
        }
        return allowGroupClose;
    }
};

class Panel final : public styler::mfc::DockablePane<> {
public:
    CMFCCaptionButton* button(UINT id) { return FindButtonByHit(id); }
    void refresh() {
        SetWindowPos(nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE |
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        SendMessage(WM_NCPAINT, 1);
    }
    void rebuild() { SetCaptionButtons(); refresh(); }
    void enableClose(BOOL enable) { EnableButton(AFX_HTCLOSE, enable); }
    bool standard() {
        return m_arrButtons.GetSize() == 3 && m_arrButtons[0] == button(AFX_HTCLOSE)
            && m_arrButtons[1] == button(HTMAXBUTTON) && m_arrButtons[2] == button(HTMINBUTTON)
            && !m_arrButtons[1]->m_bLeftAlign && !m_arrButtons[2]->m_bLeftAlign;
    }
};

class ToolFrame final : public styler::mfc::FloatingFrame<> {
    DECLARE_DYNCREATE(ToolFrame)
public:
    CMFCCaptionButton* button(UINT id) { return FindButton(id); }
    bool singleClose() {
        return m_lstCaptionButtons.GetCount() == 1 &&
            m_lstCaptionButtons.GetTail() == button(HTCLOSE);
    }
};
IMPLEMENT_DYNCREATE(ToolFrame, CPaneFrameWnd)

// Only the input fixture reads MFC's final rectangles to send a mouse sequence.
static CPoint press(CWnd& window, CMFCCaptionButton* button) {
    CRect bounds;
    window.GetWindowRect(bounds);
    CPoint screen = bounds.TopLeft() + button->GetRect().CenterPoint();
    if (window.GetExStyle() & WS_EX_LAYOUTRTL)
        screen.x = bounds.right - 1 - button->GetRect().CenterPoint().x;
    const LPARAM pt = MAKELPARAM(screen.x, screen.y);
    auto hit = window.SendMessage(WM_NCHITTEST, 0, pt);
    check(hit == button->GetHit(), "MFC non-client hit");
    window.SendMessage(WM_NCMOUSEMOVE, hit, pt);
    window.ScreenToClient(&screen);
    window.SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(screen.x, screen.y));
    return screen;
}

static void release(CWnd& window, CPoint client) {
    window.SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(client.x, client.y));
}

static bool isLight(CMFCCaptionButton* btn) {
    return dynamic_cast<styler::mfc::detail::CloseLight*>(btn) && btn->m_bLeftAlign &&
           !btn->m_bHidden && btn->m_bEnabled && !btn->GetRect().IsRectEmpty();
}

class GroupFrame final : public styler::mfc::MultiPaneFrame {
    DECLARE_DYNCREATE(GroupFrame)
public:
    CMFCCaptionButton* button(UINT id) { return FindButton(id); }
    bool join(Panel& panel, Panel& first) {
        // Same insertion as CMultiPaneFrameWnd::DockPane after MFC has picked
        // the target slot, without steering the user's mouse.
        panel.UndockPane(FALSE);
        panel.SetParent(this);
        if (!GetPaneContainerManager().InsertPane(&panel, &first, CBRS_ALIGN_RIGHT)) return false;
        AddRemovePaneFromGlobalList(&panel, TRUE);
        CheckGripperVisibility();
        OnPaneRecalcLayout();
        SendMessage(WM_NCPAINT);
        return true;
    }
};
IMPLEMENT_DYNCREATE(GroupFrame, CMultiPaneFrameWnd)

static void groupCheck(Host* host) {
    Panel first, second;
    UINT id = 2100;
    for (auto* panel : { &first, &second }) {
        check(panel->Create(L"Group member", host, CSize(230, 200), TRUE, id++,
              WS_CHILD | WS_VISIBLE | CBRS_LEFT | CBRS_GRIPPER | CBRS_FLOAT_MULTI), "create member");
        panel->SetMiniFrameRTC(RUNTIME_CLASS(GroupFrame));
        panel->EnableDocking(CBRS_ALIGN_ANY);
        host->DockPane(panel);
    }
    host->ShowWindow(SW_SHOWNORMAL);
    host->RecalcLayout();
    host->UpdateWindow();
    check(first.FloatPane(CRect(120, 140, 760, 480)), "float group owner");
    auto* frame = DYNAMIC_DOWNCAST(GroupFrame, first.GetParentMiniFrame());
    check(frame && frame->GetPaneCount() == 1 && isLight(frame->button(HTCLOSE)), "single group owner");
    auto stale = press(*frame, frame->button(HTCLOSE));
    check(frame->join(second, first) && frame->GetPaneCount() == 2 &&
          frame->GetVisiblePaneCount() == 2, "merge two panes");
    release(*frame, stale);
    check(!host->floatClose && frame->IsWindowVisible(), "joining cancels previous close");
    check(isLight(first.button(AFX_HTCLOSE)) && isLight(second.button(AFX_HTCLOSE)) &&
          isLight(frame->button(HTCLOSE)), "outer and both inner title slots");
    const DWORD mask = AFX_CAPTION_BTN_CLOSE | AFX_CAPTION_BTN_PIN | AFX_CAPTION_BTN_MENU;
    frame->SetCaptionButtons(mask);
    auto policy = first.GetControlBarStyle();
    first.SetControlBarStyle(policy & ~AFX_CBRS_CLOSE);
    check(!frame->button(HTCLOSE) && frame->button(HTMAXBUTTON) && frame->button(HTMINBUTTON),
          "embedded close permission propagated, pin and menu retained");
    first.SetControlBarStyle(policy);
    check(isLight(frame->button(HTCLOSE)), "group close permission restored");
    second.SetTitleLights(false);
    check(isLight(frame->button(HTCLOSE)) && !second.button(AFX_HTCLOSE)->m_bLeftAlign,
          "local undo leaves shared frame alone");
    second.SetTitleLights(true);
    auto* pin = frame->button(HTMAXBUTTON);
    frame->SetTitleLights(false);
    check(!frame->button(HTCLOSE)->m_bLeftAlign && frame->button(HTMAXBUTTON) == pin &&
          isLight(first.button(AFX_HTCLOSE)), "group undo leaves child and pin alone");
    frame->SetTitleLights(true);
    stale = press(*frame, frame->button(HTCLOSE));
    second.ShowPane(FALSE, FALSE, FALSE);
    second.ShowPane(TRUE, FALSE, FALSE);
    release(*frame, stale);
    check(host->floatClose == 0 && frame->GetVisiblePaneCount() == 2,
          "hide and rejoin cancel group press");
    stale = press(*frame, frame->button(HTCLOSE));
    frame->EnableWindow(FALSE);
    frame->EnableWindow(TRUE);
    release(*frame, stale);
    check(!host->floatClose && frame->IsWindowVisible(), "modal disable cancels group press");
    auto* inner = second.button(AFX_HTCLOSE);
    release(second, press(second, inner));
    check(host->dockClose == 1 && !host->floatClose && !second.IsWindowVisible() &&
          first.IsWindowVisible() && isLight(frame->button(HTCLOSE)), "one child close preserves frame");
    second.ShowPane(TRUE, FALSE, FALSE);
    check(frame->GetVisiblePaneCount() == 2 && isLight(second.button(AFX_HTCLOSE)), "reopen group member");
    host->allowGroupClose = false;
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    check(host->floatClose == 1 && first.IsWindowVisible() && second.IsWindowVisible(), "host veto");
    host->allowGroupClose = true;
    host->rejoinDuringApproval = &second;
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    host->rejoinDuringApproval = nullptr;
    check(host->floatClose == 2 && frame->IsWindowVisible() && frame->GetVisiblePaneCount() == 2,
          "visible member changes during approval cancel group close");
    frame->ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
    check(!frame->button(HTCLOSE)->m_bLeftAlign, "mirrored group");
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    check(host->floatClose == 3 && !frame->IsWindowVisible() && !first.IsWindowVisible() &&
          !second.IsWindowVisible(), "group close once hides both");
    host->DestroyWindow();
    app.m_pMainWnd = nullptr;
}

class Tabs final : public styler::mfc::TabbedPane {
    DECLARE_DYNCREATE(Tabs)
public:
    using CBaseTabbedPane::FloatPane;
    CMFCCaptionButton* button(UINT id) { return FindButtonByHit(id); }
};
IMPLEMENT_DYNCREATE(Tabs, CTabbedPane)

static void floatingTabCheck(Host* host, Tabs* pane) {
    auto* tabs = pane->GetTabWnd();
    pane->SetMiniFrameRTC(RUNTIME_CLASS(GroupFrame));
    check(pane->FloatPane(CRect(170, 180, 680, 465)), "float both tabs as one pane");
    auto* frame = DYNAMIC_DOWNCAST(GroupFrame, pane->GetParentMiniFrame());
    check(frame && frame->GetPane() == pane && frame->GetPaneCount() == 1 &&
          pane->button(AFX_HTCLOSE)->m_bHidden && isLight(frame->button(HTCLOSE)),
          "one shared title for floating tabs");
    auto click = [&] { release(*frame, press(*frame, frame->button(HTCLOSE))); };
    auto change = [&] { return tabs->SetActiveTab(1 - tabs->GetActiveTab()); };
    auto held = press(*frame, frame->button(HTCLOSE));
    check(change() && change(), "floating tabs round trip");
    release(*frame, held);
    check(!host->floatClose && frame->IsWindowVisible(), "tab change cancels whole-frame press");
    host->changeAtApproval = true;
    click();
    host->changeAtApproval = false;
    check(host->floatClose == 1 && frame->IsWindowVisible() && tabs->GetVisibleTabsNum()==2,
          "approval changing active page cannot hide the new selection");
    host->allowGroupClose = false;
    click();
    host->allowGroupClose = true;
    check(host->floatClose == 2 && frame->IsWindowVisible(), "floating title honors host veto");
    pane->SetTitleLights(false);
    check(!frame->button(HTCLOSE)->m_bLeftAlign && tabs->GetVisibleTabsNum()==2,
          "floating tabs undo restores native slot");
    pane->SetTitleLights(true);
    frame->ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
    check(!frame->button(HTCLOSE)->m_bLeftAlign && change(), "mirrored tabs selection retained");
    click();
    check(host->floatClose == 3 && !host->dockClose && !host->notices && !frame->IsWindowVisible(),
          "native frame close once without closing a page");
}

static void tabCheck(Host* host, bool floating) {
    Panel a, b;
    UINT id = 2200;
    for (auto* panel : { &a, &b }) {
        check(panel->Create(panel == &a ? L"First" : L"Second", host, CSize(300, 245),
              TRUE, id++, WS_CHILD | WS_VISIBLE | CBRS_LEFT | CBRS_GRIPPER), "create tab member");
        panel->SetTabbedPaneRTC(RUNTIME_CLASS(Tabs));
        panel->EnableDocking(CBRS_ALIGN_ANY);
        host->DockPane(panel);
    }
    CDockablePane* created = nullptr;
    b.AttachToTabWnd(&a, DM_SHOW, TRUE, &created);
    auto* pane = DYNAMIC_DOWNCAST(Tabs, created);
    check(pane && pane->GetVisibleTabsNum() == 2, "MFC created shared tab title");
    auto* tabs = host->tabs = pane->GetTabWnd();
    host->ShowWindow(SW_SHOWNORMAL);
    host->RecalcLayout();
    host->UpdateWindow();
    if (floating) {
        floatingTabCheck(host,pane);
        host->tabs = nullptr;
        host->DestroyWindow();
        app.m_pMainWnd = nullptr;
        return;
    }
    auto close = [&] { return pane->button(AFX_HTCLOSE); };
    auto click = [&] { release(*pane, press(*pane, close())); };
    auto* pin = pane->button(HTMAXBUTTON);
    auto* menu = pane->button(HTMINBUTTON);
    check(isLight(close()) && pin && menu && close()->GetRect().right < pin->GetRect().left,
          "shared light precedes native controls");
    check(tabs->SetActiveTab(0) && tabs->GetActiveWnd() == &a, "activate first");
    auto held = press(*pane, close());
    check(tabs->SetActiveTab(1) && tabs->SetActiveTab(0), "round trip while pressed");
    release(*pane, held);
    check(!host->dockClose && !host->notices && tabs->GetVisibleTabsNum() == 2,
          "round trip cancels old close");
    host->changeAtApproval = true;
    click();
    host->changeAtApproval = false;
    std::printf("approval calls=%d notices=%d active=%d visible=%d\n", host->dockClose,
        host->notices, tabs->GetActiveTab(), tabs->GetVisibleTabsNum());
    check(host->dockClose == 1 && !host->notices && tabs->GetActiveWnd() == &b &&
          tabs->GetVisibleTabsNum() == 2, "frame approval switches page without closing successor");
    host->changeAtNotice = true;
    click();
    host->changeAtNotice = false;
    check(host->notices == 1 && host->notified == &b && tabs->GetActiveWnd() == &a &&
          tabs->GetVisibleTabsNum() == 2, "recipient switch during notification keeps both tabs");
    host->veto = true;
    click();
    host->veto = false;
    check(host->notices == 2 && host->notified == &a && tabs->GetVisibleTabsNum() == 2,
          "original page veto");
    pane->SetTitleLights(false);
    check(!close()->m_bLeftAlign && pane->button(HTMAXBUTTON) == pin &&
          pane->button(HTMINBUTTON) == menu && tabs->GetActiveWnd() == &a,
          "undo retains active page, pin and menu");
    pane->SetTitleLights(true);
    pane->ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
    check(!close()->m_bLeftAlign && close()->GetRect().left > pin->GetRect().right,
          "mirrored shared title uses physical left");
    click();
    check(host->notices == 3 && host->notified == &a && !tabs->IsTabVisible(0) &&
          tabs->IsTabVisible(1) && tabs->GetActiveWnd() == &b, "close only original active tab");
    host->vetoContainer = true;
    click();
    host->vetoContainer = false;
    check(host->notices == 5 && host->notified == pane && pane->IsWindowVisible() &&
          tabs->IsTabVisible(1), "container veto keeps last page");
    click();
    check(host->notices == 7 && host->notified == pane && !pane->IsWindowVisible() &&
          tabs->GetVisibleTabsNum() == 0, "last page and container both hidden");
    b.ShowPane(TRUE, FALSE, TRUE);
    check(pane->IsWindowVisible() && tabs->GetActiveWnd() == &b && tabs->IsTabVisible(1) &&
          !tabs->IsTabVisible(0), "reopen only requested tab");
    host->tabs = nullptr;
    host->DestroyWindow();
    app.m_pMainWnd = nullptr;
}

class TaskFrame final : public styler::mfc::FloatingFrame<CMFCTasksPaneFrameWnd> {
    DECLARE_DYNCREATE(TaskFrame)
public:
    CMFCCaptionButton* button(UINT id) { return FindButton(id); }
};
IMPLEMENT_DYNCREATE(TaskFrame, CMFCTasksPaneFrameWnd)

class Tasks final : public styler::mfc::TasksPane {
public:
    CMFCCaptionButton* button(UINT id) { return FindButtonByHit(id); }
    int menus = 0;
    CWnd* menuOwner = nullptr;
    CMFCCaptionMenuButton* menuButton = nullptr;
    void OnPressOtherButton(CMFCCaptionMenuButton* button, CWnd* owner) override {
        ++menus;
        menuOwner = owner;
        menuButton = button;
    }
};

static void taskCheck(Host* host) {
    Tasks pane;
    check(pane.Create(L"Tasks", host, CSize(350, 250), TRUE, 2300,
        WS_CHILD | WS_VISIBLE | CBRS_LEFT | CBRS_GRIPPER), "create native tasks pane");
    pane.SetMiniFrameRTC(RUNTIME_CLASS(TaskFrame));
    pane.EnableDocking(CBRS_ALIGN_ANY);
    host->DockPane(&pane);
    host->ShowWindow(SW_SHOWNORMAL);
    host->RecalcLayout();
    host->UpdateWindow();
    check(pane.AddPage(L"Details") == 1, "second page");
    pane.SetActivePage(1);
    auto navigate = [&](auto& window, UINT closeId) {
        window.SendMessage(WM_NCPAINT, 1);
        auto* close = window.button(closeId);
        auto* back = window.button(AFX_HTLEFTBUTTON);
        auto* forward = window.button(AFX_HTRIGHTBUTTON);
        auto* menu = window.button(AFX_HTMENU);
        check(isLight(close) && back && forward && menu && !back->m_bHidden &&
            close->GetRect().right <= back->GetRect().left &&
            back->GetRect().right <= forward->GetRect().left,
            "light before both navigation commands");
        check(back->m_bEnabled && !forward->m_bEnabled, "native history state");
        release(window, press(window, back));
        window.SendMessage(WM_NCPAINT, 1);
        check(pane.GetActivePage() == 0 && !back->m_bEnabled && forward->m_bEnabled, "native back");
        release(window, press(window, forward));
        check(pane.GetActivePage() == 1, "native forward");
        int before = pane.menus;
        release(window, press(window, menu));
        check(pane.menus == before + 1 && pane.menuOwner == &window && pane.menuButton == menu,
            "native page menu callback and owner");
        pane.EnableNavigationToolbar(TRUE);
        window.SendMessage(WM_NCPAINT, 1);
        check(isLight(close) && back->m_bHidden && forward->m_bHidden && menu->m_bHidden,
            "toolbar owns navigation");
        pane.EnableNavigationToolbar(FALSE);
        window.SendMessage(WM_NCPAINT, 1);
        check(!back->m_bHidden && !forward->m_bHidden && !menu->m_bHidden &&
            close->GetRect().right <= back->GetRect().left, "caption navigation restored");
        pane.SetTitleLights(false);
        check(!window.button(closeId)->m_bLeftAlign && back == window.button(AFX_HTLEFTBUTTON) &&
            forward == window.button(AFX_HTRIGHTBUTTON) && menu == window.button(AFX_HTMENU),
            "undo preserves native navigation objects");
        pane.SetTitleLights(true);
        window.ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
        check(!window.button(closeId)->m_bLeftAlign &&
            window.button(closeId)->GetRect().left >= menu->GetRect().right, "mirrored outer slot");
        release(window, press(window, back));
        check(pane.GetActivePage() == 0, "mirrored back");
        window.ModifyStyleEx(WS_EX_LAYOUTRTL, 0, SWP_FRAMECHANGED);
        pane.SetActivePage(1);
    };
    navigate(pane, AFX_HTCLOSE);
    check(pane.FloatPane(CRect(230,170,670,460)), "float tasks");
    auto* frame = DYNAMIC_DOWNCAST(TaskFrame, pane.GetParentMiniFrame());
    check(frame && pane.button(AFX_HTCLOSE)->m_bHidden, "floating task frame owns title");
    navigate(*frame, HTCLOSE);
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    check(host->floatClose == 1 && !host->dockClose && !frame->IsWindowVisible(), "native tasks close");
    host->DestroyWindow();
    app.m_pMainWnd = nullptr;
}

int wmain(int argc, wchar_t** argv) {
    check(AfxWinInit(GetModuleHandle(nullptr), nullptr, GetCommandLine(), SW_SHOWNORMAL), "AfxWinInit");
    auto* host = new Host;
    app.m_pMainWnd = host;
    check(host->Create(nullptr, L"WindowChanger MFC", WS_OVERLAPPEDWINDOW, CRect(100,100,900,630)), "SDI frame");
    host->EnableDocking(CBRS_ALIGN_ANY);
    host->EnableAutoHidePanes(CBRS_ALIGN_ANY);
    if (argc == 2 && !wcscmp(argv[1], L"--tasks")) {
        taskCheck(host);
        return 0;
    }
    if (argc == 2 && (!wcscmp(argv[1], L"--tabs") || !wcscmp(argv[1], L"--floating-tabs"))) {
        tabCheck(host, !wcscmp(argv[1], L"--floating-tabs"));
        return 0;
    }
    if (argc == 2 && !wcscmp(argv[1], L"--group")) {
        groupCheck(host);
        return 0;
    }
    Panel panel;
    check(panel.Create(L"Native panel", host, CSize(300, 245), TRUE, 1234,
        WS_CHILD | WS_VISIBLE | CBRS_LEFT | CBRS_GRIPPER), "Create dockable pane");
    panel.SetMiniFrameRTC(RUNTIME_CLASS(ToolFrame));
    panel.EnableDocking(CBRS_ALIGN_ANY);
    host->DockPane(&panel);
    host->ShowWindow(SW_SHOWNORMAL);
    host->RecalcLayout();
    host->UpdateWindow();
    auto close = [&] { return panel.button(AFX_HTCLOSE); };
    auto* pin = panel.button(HTMAXBUTTON);
    auto* menu = panel.button(HTMINBUTTON);
    check(panel.standard() && isLight(close()) && !pin->m_bHidden &&
        close()->GetRect().right < pin->GetRect().left, "docked native left light and original right pin/menu slots");
    auto point = press(panel, close());
    check(close()->m_bPushed, "docked close armed");
    panel.SendMessage(WM_THEMECHANGED);
    panel.refresh();
    release(panel, point);
    check(host->dockClose == 0 && isLight(close()) && panel.button(HTMAXBUTTON) == pin &&
        panel.button(HTMINBUTTON) == menu, "theme cancels stale click, keeps original controls");
    DWORD policy = panel.GetControlBarStyle();
    panel.SetControlBarStyle(policy & ~AFX_CBRS_CLOSE);
    check(close()->m_bHidden && close()->GetRect().IsRectEmpty(), "no close permission, no hit region");
    panel.SetControlBarStyle(policy);
    panel.enableClose(FALSE);
    release(panel, press(panel, close()));
    check(host->dockClose == 0 && !close()->m_bEnabled, "disabled close ignored");
    panel.SetTitleLights(false);
    check(!close()->m_bLeftAlign && !close()->m_bEnabled && panel.button(HTMAXBUTTON) == pin,
        "undo keeps disabled state and original pin");
    panel.enableClose(TRUE);
    panel.SetTitleLights(true);
    check(isLight(close()), "resume docked");
    panel.rebuild();
    check(panel.standard() && isLight(close()), "caption rebuild, one close");
    panel.ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
    check(!close()->m_bLeftAlign && close()->GetRect().left > panel.button(HTMAXBUTTON)->GetRect().right,
        "mirrored docked outside slot");
    point = press(panel, close());
    check(close()->m_bPushed, "mirrored docked physical left tracked");
    panel.ModifyStyleEx(WS_EX_LAYOUTRTL, 0, SWP_FRAMECHANGED);
    release(panel, point);
    check(isLight(close()) && !host->dockClose, "direction change cancels old press");
    release(panel, press(panel, close()));
    check(host->dockClose == 1 && !panel.IsWindowVisible(), "original host close and pane hide");
    panel.ShowPane(TRUE, FALSE, FALSE);
    check(panel.FloatPane(CRect(230,170,610,460)), "float pane");
    auto* frame = DYNAMIC_DOWNCAST(ToolFrame, panel.GetParentMiniFrame());
    check(frame && frame->singleClose() && isLight(frame->button(HTCLOSE)) && close()->m_bHidden,
        "floating frame alone owns close");
    point = press(*frame, frame->button(HTCLOSE));
    check(frame->button(HTCLOSE)->m_bPushed, "floating close armed");
    const DWORD buttons = AFX_CAPTION_BTN_CLOSE | AFX_CAPTION_BTN_PIN | AFX_CAPTION_BTN_MENU;
    frame->SetCaptionButtons(buttons);
    release(*frame, point);
    check(host->floatClose == 0 && isLight(frame->button(HTCLOSE)) &&
        !frame->button(HTMAXBUTTON)->m_bLeftAlign && !frame->button(HTMINBUTTON)->m_bLeftAlign,
        "floating rebuild cancels stale click, keeps pin and menu");
    const auto before = frame->GetPinState();
    release(*frame, press(*frame, frame->button(HTMAXBUTTON)));
    check(frame->GetPinState() != before, "MFC pin toggle");
    panel.SetControlBarStyle(policy & ~AFX_CBRS_CLOSE);
    check(!frame->button(HTCLOSE) && frame->button(HTMAXBUTTON) && frame->button(HTMINBUTTON),
        "floating close permission removed, pin and menu retained");
    panel.SetControlBarStyle(policy);
    check(isLight(frame->button(HTCLOSE)), "floating close permission restored");
    panel.SetTitleLights(false);
    check(!frame->button(HTCLOSE)->m_bLeftAlign && !frame->button(HTCLOSE)->GetRect().IsRectEmpty(),
        "floating undo returns native close");
    panel.SetTitleLights(true);
    check(isLight(frame->button(HTCLOSE)), "resume floating");
    frame->SetCaptionButtons(0);
    panel.SetControlBarStyle(policy & ~AFX_CBRS_CLOSE);
    panel.SetControlBarStyle(policy);
    check(!frame->button(HTCLOSE), "explicit empty floating mask remains empty");
    frame->SetCaptionButtons(AFX_CAPTION_BTN_MENU);
    check(!frame->button(HTCLOSE) && frame->button(HTMINBUTTON), "menu only, no invented close");
    frame->SetCaptionButtons(AFX_CAPTION_BTN_CLOSE);
    frame->ModifyStyleEx(0, WS_EX_LAYOUTRTL, SWP_FRAMECHANGED);
    check(!frame->button(HTCLOSE)->m_bLeftAlign, "mirrored floating outside slot");
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    check(host->floatClose == 1 && !frame->IsWindowVisible(), "original floating close and hide");
    CMFCToolBar toolbar;
    check(toolbar.Create(host), "create MFC toolbar");
    toolbar.SetWindowText(L"Tools");
    toolbar.SetMiniFrameRTC(RUNTIME_CLASS(ToolFrame));
    toolbar.EnableDocking(CBRS_ALIGN_ANY);
    toolbar.EnableCustomizeButton(TRUE, 10020, CString(L"Customize"), TRUE);
    host->DockPane(&toolbar);
    check(toolbar.FloatPane(CRect(210,210,560,305)), "float toolbar");
    frame = DYNAMIC_DOWNCAST(ToolFrame, toolbar.GetParentMiniFrame());
    check(frame && isLight(frame->button(HTCLOSE)) && frame->button(AFX_HTMENU) &&
        !frame->button(AFX_HTMENU)->m_bLeftAlign, "toolbar retains MFC quick customize");
    release(*frame, press(*frame, frame->button(HTCLOSE)));
    check(host->floatClose == 2 && !frame->IsWindowVisible(), "floating toolbar close");
    host->DestroyWindow();
    app.m_pMainWnd = nullptr;
    return 0;
}
