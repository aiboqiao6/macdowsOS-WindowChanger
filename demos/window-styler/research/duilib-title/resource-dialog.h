#pragma once

// Exercise real XML resources with the upstream hit-test path. The host owns
// no installer, settings, download or network callback.
struct ResourceDialog final : WindowImplBase {
    LPCTSTR file;
    bool adapt, expectClose;
    std::unique_ptr<Title> title;
    std::vector<std::wstring> events;
    CControlUI* sender = nullptr;
    int frames = 0, invalid = 0, sourcePaints = 0, redPaints = 0;
    bool explicitLayer = false;
    LPCTSTR GetWindowClassName() const override { return L"TitleResourceDialog"; }
    CDuiString GetSkinFolder() override { return L""; }
    CDuiString GetSkinFile() override { return file; }
    ResourceDialog(LPCTSTR name, bool attach, bool close)
        : file(name), adapt(attach), expectClose(close) {}
    ~ResourceDialog() override {
        title.reset();
        if (::IsWindow(m_hWnd)) ::DestroyWindow(m_hWnd);
    }
    CControlUI* Find(LPCTSTR name) {
        auto* item = m_PaintManager.FindSubControlByName(m_PaintManager.GetRoot(),name);
        if (!item) throw std::runtime_error("missing included dialog control");
        return item;
    }
    static Light* FirstLight(CControlUI* item) {
        if (auto* light = dynamic_cast<Light*>(item)) return light;
        if (auto* container = dynamic_cast<CContainerUI*>(item))
            for (int i=0; i<container->GetCount(); ++i)
                if (auto* light = FirstLight(container->GetItemAt(i))) return light;
        return nullptr;
    }
    Light* Red() { return FirstLight(m_PaintManager.GetRoot()); }
    bool AtEdge() {
        auto* key = Red();
        if (!key || !key->IsVisible() || !key->IsEnabled() || key->GetWidth()<=0 || key->GetHeight()<=0) return false;
        auto* source = Find(L"btnClose");
        auto* column = Find(L"accountcenter_view");
        const auto area = column->GetPos(), lamp = key->GetPos();
        const bool rtl = (::GetWindowLongPtr(m_hWnd,GWL_EXSTYLE) & WS_EX_LAYOUTRTL)!=0;
        return key->Source()==source && !source->IsVisible() && !source->IsEnabled() &&
               key->GetParent()==source->GetParent() && key->GetParent()->GetParent()==column &&
               (rtl ? lamp.right==area.right : lamp.left==area.left);
    }
    bool BeforePaint(void*) {
        ++frames;
        if (!title) return true;
        if (!expectClose) {
            if (Red()) ++invalid;
            return true;
        }
        if (!AtEdge()) ++invalid;
        if (auto* red = Red()) red->OnPaint += MakeDelegate(this,&ResourceDialog::PaintRed);
        return true;
    }
    bool PaintRed(void*) { ++redPaints; return true; }
    bool PaintSource(void*) { ++sourcePaints; return true; }
    LRESULT OnCreate(UINT msg, WPARAM w, LPARAM l, BOOL& handled) override {
        if (expectClose) return WindowImplBase::OnCreate(msg,w,l,handled);
        // On a bad skin the default implementation opens a modal error.
        // Report the parser location instead, without changing the resource.
        m_PaintManager.Init(m_hWnd);
        CDialogBuilder builder;
        auto* root = builder.Create(file,nullptr,this,&m_PaintManager);
        if (!root) {
            // This upstream parser consumes the slash as the separator
            // after an attribute-free tag name. Preserve the whole tree.
            const std::wstring compact=L"<HorizontalLayout/>";
            auto xml = Read((std::wstring(m_PaintManager.GetResourcePath().GetData())+file).c_str());
            int separators=0;
            for (size_t pos=0; (pos=xml.find(compact,pos))!=std::wstring::npos; ) {
                xml.insert(pos+compact.size()-2,L" ");
                pos+=compact.size()+1;
                ++separators;
            }
            printf("body XML empty element separators added in memory=%d\n",separators);
            CDialogBuilder compatible;
            if (!separators || !(root=compatible.Create(xml.c_str(),nullptr,this,&m_PaintManager))) return -1;
        }
        if (!m_PaintManager.AttachDialog(root)) return -1;
        m_PaintManager.AddNotifier(this);
        InitWindow();
        return 0;
    }
    void InitWindow() override {
        // Some upstream versions only accept "layeredopacity" in XML.
        // Enable the original layered presentation for both sides equally.
        explicitLayer = !m_PaintManager.IsLayered();
        if (explicitLayer) m_PaintManager.SetLayered(true);
        auto* root = m_PaintManager.GetRoot();
        root->OnPaint += MakeDelegate(this,&ResourceDialog::BeforePaint);
        if (expectClose) Find(L"btnClose")->OnPaint += MakeDelegate(this,&ResourceDialog::PaintSource);
        if (adapt) title.reset(new Title(m_PaintManager));
    }
    void Notify(TNotifyUI& msg) override {
        if (msg.sType == DUI_MSGTYPE_CLICK) {
            sender = msg.pSender;
            events.emplace_back(sender->GetName().GetData());
        }
        WindowImplBase::Notify(msg);
    }
    void Paint() {
        m_PaintManager.Invalidate();
        ::RedrawWindow(m_hWnd,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
    }
    HWND Show(HWND owner) {
        auto hwnd = Create(owner,L"Layered notice",WS_POPUP,0);
        if (!hwnd || !m_PaintManager.GetRoot()) throw std::runtime_error("create layered XML dialog");
        ::ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        Paint();
        if (!m_PaintManager.IsLayered() || !(::GetWindowLongPtr(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED) ||
            !frames || ::GetWindow(hwnd,GW_OWNER)!=owner) throw std::runtime_error("layered owner or paint");
        return hwnd;
    }
    LRESULT Hit(POINT pt) {
        if (!::ClientToScreen(m_hWnd,&pt)) return HTERROR;
        return ::SendMessage(m_hWnd,WM_NCHITTEST,0,MAKELPARAM(pt.x,pt.y));
    }
    bool MousePoint(CControlUI* item, POINT& pt, bool record=false) {
        // Observe clipping against the original ancestor viewports, without
        // changing a control or searching for a point that passes the test.
        RECT visible = item->GetPos();
        auto* parent = item->GetParent();
        for (auto* p = parent; p; p = p->GetParent()) {
            RECT bounds = p->GetPos();
            if (!::IntersectRect(&visible,&visible,&bounds)) break;
        }
        pt=POINT{(visible.left+visible.right)/2,(visible.top+visible.bottom)/2};
        auto center = DragBandWindow::Center(item);
        const RECT raw = item->GetPos(), outer = parent->GetPos();
        auto* match = m_PaintManager.FindControl(center);
        if (record && (!::EqualRect(&visible,&raw) || match!=item)) {
            printf("%ls active=%d item=%ld,%ld,%ld,%ld parent=%ld,%ld,%ld,%ld visible=%ld,%ld,%ld,%ld centerHit=%d visibleHit=%d\n",
                item->GetName().GetData(),title!=nullptr,raw.left,raw.top,raw.right,raw.bottom,outer.left,outer.top,outer.right,outer.bottom,
                visible.left,visible.top,visible.right,visible.bottom,match==item,m_PaintManager.FindControl(pt)==item);
        }
        return !::IsRectEmpty(&visible) && m_PaintManager.FindControl(pt)==item && Hit(pt)==HTCLIENT;
    }
    bool Click(CControlUI* item) {
        POINT pt{};
        if (!MousePoint(item,pt)) return false;
        if (!item->IsEnabled() || !item->IsVisible()) return false;
        const auto at = MAKELPARAM(pt.x,pt.y);
        ::SendMessage(m_hWnd,WM_LBUTTONDOWN,MK_LBUTTON,at);
        ::SendMessage(m_hWnd,WM_LBUTTONUP,0,at);
        return ::GetCapture()!=m_hWnd;
    }
    bool DragCenter() {
        const RECT c = m_PaintManager.GetCaptionRect();
        const RECT box = m_PaintManager.GetRoot()->GetPos();
        return Hit(POINT{(box.left+box.right)/2,(c.top+c.bottom)/2})==HTCAPTION;
    }
    void Report(const char* label) {
        printf("%s explicitLayer=%d frames=%d invalid=%d original=%d red=%d clicks=%zu\n",
               label,explicitLayer,frames,invalid,sourcePaints,redPaints,events.size());
        fflush(stdout);
    }
};

static int CheckDialogFiles(LPCTSTR resources, LPCTSTR file, LPCTSTR bodyOnly) {
    CPaintManagerUI::SetResourcePath(resources);
    ResourceDialog stock(file,false,true), host(file,true,true);
    auto owner = stock.Show(nullptr);
    auto hwnd = host.Show(owner);
    stock.Report("stock"); host.Report("owned");
    auto* close = host.Find(L"btnClose");
    auto* native = stock.Find(L"btnClose");
    const auto oldAt = DragBandWindow::Center(native);
    Check(!stock.Red() && stock.sourcePaints>0 && native->IsEnabled() && native->IsVisible() &&
          stock.Hit(oldAt)==HTCLIENT && stock.DragCenter(), "stock layered title keeps native close and drag");
    Check(host.AtEdge() && !host.invalid && !host.sourcePaints && host.redPaints && !close->Activate(),
          "single close at the original content edge from first layered paint");
    Check(host.DragCenter() && host.Hit(oldAt)==HTCAPTION,
          "middle and original close area use the stock window drag handler");
    auto same = [&](LPCTSTR name) {
        auto* a=host.Find(name); auto* b=stock.Find(name);
        const auto before=b->GetPos(), after=a->GetPos();
        return EqualRect(&before,&after) && a->IsEnabled()==b->IsEnabled() && a->IsVisible()==b->IsVisible();
    };
    auto body = [&] {return same(L"btnIcon") && same(L"upgradeOnOff") && same(L"haOnOff") && same(L"btnOk");};
    Check(body(),"original icon, settings and confirmation geometry");
    auto* a = dynamic_cast<CCheckBoxUI*>(host.Find(L"upgradeOnOff"));
    auto* b = dynamic_cast<CCheckBoxUI*>(host.Find(L"haOnOff"));
    if (!a || !b) throw std::runtime_error("missing checkbox");
    const bool initial = a->IsSelected(), other = b->IsSelected();
    Check(host.Click(a) && a->IsSelected()!=initial && b->IsSelected()==other &&
          host.Click(a) && a->IsSelected()==initial, "first switch receives both clicks independently");
    POINT stockPoint{}, activePoint{};
    const bool nativeHit=stock.MousePoint(stock.Find(L"haOnOff"),stockPoint,true);
    const bool activeHit=host.MousePoint(b,activePoint,true);
    Check(nativeHit==activeHit && stockPoint.x==activePoint.x && stockPoint.y==activePoint.y,
          "same visible hit result for second switch with and without the adapter");
    auto* stockB = dynamic_cast<CCheckBoxUI*>(stock.Find(L"haOnOff"));
    Check(stockB && stockB->IsSelected()==other && stock.Click(stockB) && stockB->IsSelected()!=other &&
          stock.Click(stockB) && stockB->IsSelected()==other, "stock switch toggles from the same visible area");
    Check(host.Click(b) && b->IsSelected()!=other && a->IsSelected()==initial &&
          host.Click(b) && b->IsSelected()==other, "second switch remains independent");
    auto* ok = host.Find(L"btnOk");
    host.events.clear();
    Check(host.Click(ok) && host.sender==ok && host.Click(host.Red()) && host.sender==close &&
          host.events==std::vector<std::wstring>{L"btnOk",L"btnClose"}, "confirm and close notify their own senders once");
    const auto ex = GetWindowLongPtr(hwnd,GWL_EXSTYLE);
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,ex|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.AtEdge() && host.DragCenter() && body() && host.Click(host.Red()) && host.sender==close,
          "mirrored window keeps physical leading edge and hit routing");
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,ex);
    host.Paint();
    host.Report("active");
    Check(host.AtEdge() && body() && !host.invalid && !host.sourcePaints && host.redPaints>=3 &&
          host.events.size()==3,"return keeps one active close and no old-button paint");
    host.title.reset(); host.Paint();
    Check(!host.Red() && same(L"btnClose") && body() && host.sourcePaints && host.Click(close) &&
          host.sender==close && host.events.size()==4, "restore the original layered close and commands");

    ResourceDialog dialog(bodyOnly,true,false);
    dialog.Show(owner);
    dialog.Report("body");
    auto* cancel = dialog.Find(L"apilevel_btn_cancel");
    auto* download = dialog.Find(L"download_cancel");
    Check(!dialog.Red() && !download->IsVisible() && dialog.Click(cancel) && dialog.sender==cancel,
          "dialog cancellation is not a title command");
    dialog.Find(L"dialogbox_layout")->SetVisible(false);
    dialog.Find(L"progress_layout")->SetVisible(true);
    dialog.Paint();
    dialog.Report("progress");
    Check(!dialog.Red() && !dialog.invalid && !cancel->IsVisible() &&
          dialog.Click(download) && dialog.sender==download && dialog.events.size()==2,
          "download cancellation remains in its page after switching views");
    return 0;
}
