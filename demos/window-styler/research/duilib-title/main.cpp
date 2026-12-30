#include <UIlib.h>
#include "dui-title.h"
#include <fstream>
#include <functional>
#include <string>
#include <stdexcept>
#include <vector>

using namespace DuiLib;
using namespace WindowChangerDui;

static void Check(bool pass, const char* reason) {
    if (!pass) throw std::runtime_error(reason);
    printf("PASS %s\n", reason);
    fflush(stdout);
}

struct Window final : INotifyUI {
    HWND handle = nullptr;
    CPaintManagerUI manager;
    std::unique_ptr<Title> adapter;
    std::wstring dialogClose, dialogMinimize, alternateClose;
    std::vector<std::wstring> events;
    CControlUI* lastSender = nullptr;
    CDuiString lastVirtual;
    int paints = 0;
    bool loaded = false;
    bool firstValid = false;
    bool ownsTitle = false;

    static bool Confirm(CHorizontalLayoutUI& row, CButtonUI& close) {
        auto h = row.GetManager()->GetPaintWindow();
        auto* host = reinterpret_cast<Window*>(GetWindowLongPtr(h, GWLP_USERDATA));
        return host && host->ownsTitle && &host->manager == row.GetManager() &&
            host->Row() == &row && close.GetParent() == &row && close.GetName() == host->dialogClose.c_str();
    }

    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Window*>(GetWindowLongPtr(h, GWLP_USERDATA));
        if (self && self->loaded) {
            LRESULT result = 0;
            const bool handled = self->manager.MessageHandler(msg, w, l, result);
            if (msg == WM_PAINT && ++self->paints == 1) self->firstValid = self->Valid();
            if (handled) return result;
        }
        return DefWindowProc(h, msg, w, l);
    }

    explicit Window(HWND owner = nullptr, DWORD ex = 0, LPCTSTR close = L"", LPCTSTR minimize = L"",
                    LPCTSTR alternate = L"")
        : dialogClose(close), dialogMinimize(minimize), alternateClose(alternate) {
        handle = CreateWindowEx(ex, L"DuiTest", L"Window layout", WS_POPUP,
            CW_USEDEFAULT, CW_USEDEFAULT, 980, 350, owner, nullptr, GetModuleHandle(nullptr), nullptr);
        if (!handle) throw std::runtime_error("create window");
        SetWindowLongPtr(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        manager.Init(handle);
        manager.AddNotifier(this);
        adapter.reset(new Title(manager, close, minimize, {alternate}));
    }

    ~Window() {
        loaded = false;
        adapter.reset();
        manager.RemoveNotifier(this);
        DestroyWindow(handle);
    }

    void Notify(TNotifyUI& msg) override {
        // Emulate the skin's own bindtab handler in the test host.
        if (loaded && msg.sType == DUI_MSGTYPE_SELECTCHANGED && dynamic_cast<NavigationOption*>(msg.pSender) &&
            msg.pSender->GetName() == L"two" && static_cast<COptionUI*>(msg.pSender)->IsSelected())
            static_cast<CTabLayoutUI*>(Find(L"views"))->SelectItem(1);
        if (msg.sType == DUI_MSGTYPE_CLICK) {
            lastSender = msg.pSender;
            lastVirtual = msg.sVirtualWnd;
            events.emplace_back(msg.pSender->GetName().GetData());
            if (events.back() == L"maxbtn" || events.back() == L"restorebtn") {
                const bool zoomed = events.back() == L"maxbtn";
                Find(L"maxbtn")->SetVisible(!zoomed);
                Find(L"restorebtn")->SetVisible(zoomed);
            }
        }
    }

    void Set(LPCTSTR xml, IDialogBuilderCallback* fragments = nullptr, bool useSkinSize = false,
             const std::function<void()>& onAttached = {}) {
        CDialogBuilder builder;
        auto* root = builder.Create(xml, nullptr, fragments, &manager);
        if (!root) {
            wchar_t message[160]{}, source[120]{};
            builder.GetLastErrorMessage(message, 160);
            builder.GetLastErrorLocation(source, 120);
            fwprintf(stderr, L"XML error %s near %.96s\n", message, source);
            throw std::runtime_error("load XML");
        }
        if (!manager.AttachDialog(root)) throw std::runtime_error("attach");
        if (onAttached) onAttached();
        if (ownsTitle && !manager.GetInitSize().cx)
            manager.SetInitSize(root->GetFixedWidth(), root->GetFixedHeight());
        if (useSkinSize || ownsTitle || dynamic_cast<CTabLayoutUI*>(root) ||
            (dynamic_cast<CHorizontalLayoutUI*>(root) && !dialogClose.empty())) {
            auto size = manager.GetInitSize();
            SetWindowPos(handle, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
        loaded = true;
        if (!IsWindowVisible(handle)) ShowWindow(handle, SW_SHOWNOACTIVATE);
        Paint();
    }

    void Paint() { RedrawWindow(handle, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW); }

    CControlUI* Find(LPCTSTR name) const {
        // Upstream AttachDialog clears the name hash on the second tree.
        // Look up controls in the current tree, without cached pointers.
        auto* control = manager.FindSubControlByName(manager.GetRoot(), name);
        if (!control) throw std::runtime_error("missing original control");
        return control;
    }

    CContainerUI* Row() const {
        if (auto* split = dynamic_cast<CHorizontalLayoutUI*>(manager.GetRoot())) {
            auto* side = dynamic_cast<CVerticalLayoutUI*>(split->GetItemAt(0));
            if (side && dynamic_cast<BannerGap*>(side->GetItemAt(0))) {
                auto* page = static_cast<CVerticalLayoutUI*>(split->GetItemAt(1));
                return static_cast<CContainerUI*>((GetWindowLongPtr(handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
                    ? page->GetItemAt(0) : side->GetItemAt(0));
            }
            if (!dialogClose.empty()) {
                for (int i = 0; i < split->GetCount(); ++i) {
                    auto* page = dynamic_cast<CVerticalLayoutUI*>(split->GetItemAt(i));
                    if (!page || !page->IsVisible() || !page->GetCount()) continue;
                    auto* first = page->GetItemAt(0);
                    if (auto* head = dynamic_cast<CVerticalLayoutUI*>(first))
                        first = head->GetItemAt(0);
                    return dynamic_cast<CHorizontalLayoutUI*>(first);
                }
                return nullptr;
            }
            auto* leading = static_cast<CContainerUI*>(split->GetItemAt(0));
            if (dynamic_cast<CHorizontalLayoutUI*>(leading) && split->GetCount() == 2 &&
                dynamic_cast<InsetPage*>(split->GetItemAt(1))) {
                auto* pane = (GetWindowLongPtr(handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ?
                    split->GetItemAt(1) : leading->GetItemAt(0);
                return dynamic_cast<PaneTitle*>(static_cast<CContainerUI*>(pane)->GetItemAt(0));
            }
            if (leading->GetCount() && dynamic_cast<ComponentTitle*>(leading->GetItemAt(0)))
                return static_cast<ComponentTitle*>(leading->GetItemAt(0));
            if (!(GetWindowLongPtr(handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
                return static_cast<CContainerUI*>(leading->GetItemAt(0));
            auto* trailing = static_cast<CContainerUI*>(split->GetItemAt(1));
            auto* content = static_cast<CContainerUI*>(trailing->GetItemAt(0));
            return static_cast<CContainerUI*>(content->GetItemAt(0));
        }
        if (auto* tabs = dynamic_cast<CTabLayoutUI*>(manager.GetRoot())) {
            auto* skin = dynamic_cast<CContainerUI*>(tabs->GetItemAt(tabs->GetCurSel()));
            auto* page = skin ? dynamic_cast<CContainerUI*>(skin->GetItemAt(0)) : nullptr;
            if (skin && skin->GetCount() > 1) return dynamic_cast<CHorizontalLayoutUI*>(page);
            return page ? dynamic_cast<CContainerUI*>(page->GetItemAt(0)) : nullptr;
        }
        auto* root = static_cast<CContainerUI*>(manager.GetRoot());
        if (!_tcscmp(root->GetClass(), DUI_CTR_CONTAINER) && root->GetCount() > 1 &&
            dynamic_cast<CChildLayoutUI*>(root->GetItemAt(1)))
            root = static_cast<CVerticalLayoutUI*>(root->GetItemAt(0));
        if (!_tcscmp(root->GetClass(), DUI_CTR_CONTAINER) && root->GetCount() >= 3) {
            auto* page = dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(2));
            if (page && page->GetCount()) return dynamic_cast<ComponentTitle*>(page->GetItemAt(0));
        }
        if (root->GetCount()) {
            if (auto* tabs = dynamic_cast<CTabLayoutUI*>(root->GetItemAt(0))) {
                auto* page = dynamic_cast<CContainerUI*>(tabs->GetItemAt(tabs->GetCurSel()));
                if (dynamic_cast<ComponentTitle*>(page)) return page;
                return page ? dynamic_cast<CContainerUI*>(page->GetItemAt(0)) : nullptr;
            }
        }
        for (int i = 0; i < root->GetCount(); ++i) {
            auto* page = dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(i));
            if (!page || !page->IsVisible() || !page->GetCount()) continue;
            auto* title = dynamic_cast<PageCloseRow*>(page->GetItemAt(0));
            if (title && title->GetCount()) return dynamic_cast<CloseSlot*>(title->GetItemAt(0));
            if (!alternateClose.empty()) {
                auto* row = dynamic_cast<CHorizontalLayoutUI*>(page->GetItemAt(0));
                if (row && row->GetCount() == 1) {
                    auto* column = dynamic_cast<CVerticalLayoutUI*>(row->GetItemAt(0));
                    if (column && column->GetCount()) row = dynamic_cast<CHorizontalLayoutUI*>(column->GetItemAt(0));
                }
                return row;
            }
        }
        auto* row = dynamic_cast<CContainerUI*>(root->GetItemAt(0));
        if (ownsTitle && dynamic_cast<CVerticalLayoutUI*>(row) && row->GetCount()) {
            if (dynamic_cast<CVerticalLayoutUI*>(row->GetItemAt(0))) {
                for (int i = 0; i < row->GetCount(); ++i) {
                    auto* column = dynamic_cast<CVerticalLayoutUI*>(row->GetItemAt(i));
                    if (column && column->IsVisible() && column->GetCount())
                        return dynamic_cast<CHorizontalLayoutUI*>(column->GetItemAt(0));
                }
                return nullptr;
            }
        }
        if (row && row->GetCount() >= 3 && dynamic_cast<LayerActions*>(row->GetItemAt(2)))
            return static_cast<LayerActions*>(row->GetItemAt(2));
        if (row && dynamic_cast<ComponentTitle*>(row->GetItemAt(0)))
            return static_cast<ComponentTitle*>(row->GetItemAt(0));
        if (row && row->GetCount() == 1 && dynamic_cast<FragmentTitle*>(row->GetItemAt(0)))
            return static_cast<FragmentTitle*>(row->GetItemAt(0));
        if (row && row->GetCount() && dynamic_cast<CloseSlot*>(row->GetItemAt(0)))
            return static_cast<CloseSlot*>(row->GetItemAt(0));
        if (dynamic_cast<CVerticalLayoutUI*>(row) && row->GetCount() &&
            dynamic_cast<CHorizontalLayoutUI*>(row->GetItemAt(0)))
            return static_cast<CHorizontalLayoutUI*>(row->GetItemAt(0));
        return row;
    }
    Light* Key(Role role) const {
        auto* row = Row();
        for (int i = 0; row && i < row->GetCount(); ++i) {
            auto* key = dynamic_cast<Light*>(row->GetItemAt(i));
            if (key && key->Source() && (CaptionRole(key->Source()->GetName()) == role ||
                (dynamic_cast<PaneTitle*>(row) && ComponentTitle::CommandRole(key->Source()->GetName()) == role) ||
                (dynamic_cast<NavigationTitle*>(row) && NavigationRole(key->Source()->GetName()) == role) ||
                (dynamic_cast<ComponentTitle*>(row) && ComponentTitle::CommandRole(key->Source()->GetName(), true) == role) ||
                (role == Close && !dialogClose.empty() && dialogClose == key->Source()->GetName().GetData()) ||
                (role == Close && !alternateClose.empty() && alternateClose == key->Source()->GetName().GetData()) ||
                (role == Minimize && !dialogMinimize.empty() && dialogMinimize == key->Source()->GetName().GetData())))
                return key;
        }
        return nullptr;
    }
    bool Valid() const {
        auto* red = Key(Close);
        if (!red || !red->IsVisible() || red->GetWidth() <= 0 || red->GetHeight() <= 0) return false;
        if (GetWindowLongPtr(handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) {
            if (Row()->GetItemAt(Row()->GetCount()-1) != red ||
                red->GetPos().right != Row()->GetPos().right - Row()->GetInset().right) return false;
            POINT button{red->GetPos().right-1, 0}, edge{Row()->GetPos().left, 0};
            ClientToScreen(handle, &button);
            ClientToScreen(handle, &edge);
            if (button.x >= edge.x) return false;
        } else if (Row()->GetItemAt(0) != red ||
                   red->GetPos().left != Row()->GetPos().left + Row()->GetInset().left) return false;
        for (Role role : {Close, Minimize, Maximize, Restore}) {
            auto* key = Key(role);
            if (key && (key->Source()->IsEnabled() || key->Source()->IsVisible() ||
                        key->Source()->Activate())) return false;
        }
        return true;
    }
};

static std::wstring Read(const wchar_t* path) {
    std::ifstream file(path, std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(file)), {});
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), int(data.size()), nullptr, 0);
    if (!n) throw std::runtime_error("cannot read fixture");
    std::wstring result(n, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), int(data.size()), &result[0], n);
    return result;
}

struct ExternalBuilder final : IDialogBuilderCallback {
    std::wstring xml;
    CControlUI* CreateControl(LPCTSTR type) override {
        if (wcscmp(type, L"ExternalTitle")) return nullptr;
        CDialogBuilder builder;
        return builder.Create(xml.c_str());
    }
};

static void CheckFragments(const wchar_t* directory) {
    const std::wstring dir = std::wstring(directory) + L"/";
    ExternalBuilder builder;
    builder.xml = Read((dir + L"navigation.xml").c_str());
    Window host;
    host.Set(Read((dir + L"slot.xml").c_str()).c_str(), &builder);
    auto* root = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
    auto* slot = root ? dynamic_cast<CHorizontalLayoutUI*>(root->GetItemAt(0)) : nullptr;
    auto* title = dynamic_cast<FragmentTitle*>(host.Row());
    auto* red = host.Key(Close);
    Check(slot && slot->GetCount() == 1 && title && title == slot->GetItemAt(0) &&
        host.firstValid && red && red->GetParent() == title &&
        red->GetPos().left == root->GetPos().left && title->GetPos().right == root->GetPos().right,
        "first paint inserts inside the full-width fragment, preserving its background");
    auto* editor = host.Find(L"editor");
    editor->SetText(L"keep input");
    const auto body = editor->GetPos();
    auto* menu = host.Find(L"menu");
    auto* source = host.Find(L"closebtn");
    auto* navigation = host.Find(L"top_option_layout");
    host.Find(L"top_connect_name")->SetVisible(false);
    navigation->SetVisible(true);
    host.Paint();
    auto* option = dynamic_cast<COptionUI*>(host.Find(L"myphone"));
    auto hit = [&](CControlUI* control) {
        if (!control) return false;
        auto bounds = control->GetPos();
        POINT center{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
        return host.manager.FindControl(center) == control;
    };
    Check(hit(red) && hit(menu) && hit(option), "hit testing separates the light, menu and original tab");
    option->SetName(L"closebtn");
    navigation->NeedParentUpdate();
    host.Paint();
    Check(host.Valid() && red->Source() == source && option->IsEnabled() && option->IsVisible() &&
        option->Activate() && option->IsSelected() &&
        menu->Activate() && host.lastSender == menu && host.events.size() == 2 &&
        host.Key(Close) == red, "same-named tab selection and menu remain independent");
    option->SetName(L"myphone");
    auto* green = host.Key(Maximize);
    Check(green && green->Activate() && host.lastSender == host.Find(L"maxbtn"),
        "maximize reaches the original button");
    host.Paint();
    auto* restore = host.Key(Restore);
    Check(host.Valid() && !green->IsVisible() && restore && restore->IsVisible() &&
        restore->Activate() && host.lastSender == host.Find(L"restorebtn"),
        "restore replaces maximize without replacing the fragment");
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close) == red && red->GetPos().right == root->GetPos().right &&
        option->IsSelected(), "mirror retains the selected tab and light at the physical left");
    title->SetFixedWidth(400);
    host.Paint();
    Check(!host.Key(Close) && source->IsVisible() && source->IsEnabled() && slot->GetCount() == 1,
        "constrained fragment restores its sources without mounting in the outer slot");
    title->SetFixedWidth(0);
    host.Paint();
    Check(host.Valid() && !source->IsVisible() && !source->IsEnabled(),
        "return to full width mounts on the next paint");
    builder.xml = Read((dir + L"compact.xml").c_str());
    auto* replacement = dynamic_cast<FragmentTitle*>(builder.CreateControl(L"ExternalTitle"));
    Check(replacement && slot->Remove(title, true), "detach the navigation skin for reuse");
    std::unique_ptr<FragmentTitle> previous(title);
    Check(slot->Add(replacement), "attach compact title in the same outer slot");
    host.Paint();
    auto* next = host.Key(Close);
    auto* newSource = host.Find(L"closebtn");
    auto rect = editor->GetPos();
    Check(host.Valid() && next && next->GetParent() == replacement && next->Source() == newSource &&
        next->GetPos().right == root->GetPos().right && slot->GetCount() == 1 &&
        source->IsVisible() && source->IsEnabled() && previous->GetCount() == 2 &&
        editor->GetText() == L"keep input" && EqualRect(&rect, &body),
        "first compact paint rebinds the new controls and restores the detached tree");
    Check(next->Activate() && host.lastSender == newSource && host.events.size() == 5,
        "only the current fragment receives close");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && replacement->GetCount() == 2 && newSource->IsVisible() &&
        newSource->IsEnabled() && newSource->Activate() && host.lastSender == newSource &&
        host.events.size() == 6, "detach restores the current skin's original commands");
}

static void CheckNotice(const wchar_t* path, const wchar_t* firstName, const wchar_t* secondName) {
    const auto xml = Read(path);
    Window owner;
    owner.Set(xml.c_str());
    Window host(owner.handle, 0, firstName, L"", secondName);
    host.Set(xml.c_str());
    auto* root = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
    auto* tabs = root ? dynamic_cast<CTabLayoutUI*>(root->GetItemAt(0)) : nullptr;
    Check(tabs && tabs->GetCount() == 2 && !root->IsVisible() && !host.Key(Close) &&
          GetWindow(host.handle, GW_OWNER) == owner.handle, "initially hidden notification window");
    for (Window* window : {&owner, &host}) {
        auto* container = static_cast<CContainerUI*>(window->manager.GetRoot());
        auto* pages = static_cast<CTabLayoutUI*>(container->GetItemAt(0));
        auto size = window->manager.GetInitSize();
        SetWindowPos(window->handle, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        container->SetVisible(true);
        pages->SelectItem(0, false);
        window->paints = 0;
        window->Paint();
    }
    Check(!owner.Key(Close) && host.firstValid && host.Valid() &&
        host.Key(Close)->GetPos().left == root->GetPos().left, "first visible paint at root edge, undeclared owner untouched");
    auto* first = host.Key(Close)->Source();
    auto* icon = host.Row()->GetItemAt(2);
    auto* label = host.Row()->GetItemAt(4);
    auto* editor = host.Find(L"editor0");
    editor->SetText(L"retained");
    auto oldBody = owner.Find(L"editor0")->GetPos(), body = editor->GetPos();
    auto oldFooter = static_cast<CContainerUI*>(owner.manager.GetRoot())->GetItemAt(1)->GetPos();
    auto footer = root->GetItemAt(1)->GetPos();
    Check(EqualRect(&oldBody, &body) && EqualRect(&oldFooter, &footer) && icon->IsVisible() &&
        icon->GetPos().left >= host.Key(Close)->GetPos().right && label->GetWidth() > 0 &&
        label->GetPos().left >= icon->GetPos().right, "body, footer, icon and elastic title preserved");
    auto* red = host.Key(Close);
    auto hit = [](Window& window, CControlUI* control) {
        auto rect = control->GetPos();
        POINT sample{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
        return window.manager.FindControl(sample);
    };
    auto* old = owner.Find(firstName);
    Check(hit(owner, old) == old && hit(host, red) == red &&
        !dynamic_cast<CButtonUI*>(hit(host, old)), "old close area no longer hits a button, red hit goes to light");
    auto* tip = root->GetItemAt(2);
    auto* option = static_cast<CContainerUI*>(root->GetItemAt(1))->GetItemAt(1);
    tip->SetVisible(true);
    option->SetVisible(true);
    host.Paint();
    Check(hit(host, tip) == tip && hit(host, option) == option, "floating and footer hit targets preserved");
    Check(red == host.Key(Close) && tip->Activate() && host.lastSender == tip && option->Activate() &&
        host.lastSender == option && host.events.size() == 2, "floating action and footer option remain independent");
    Check(red->Activate() && host.lastSender == first && host.events.size() == 3,
        "selected page receives its original close");
    Check(tabs->SelectItem(1, false) && !red->Activate(), "old page inactive before next paint");
    host.Paint();
    Check(host.Valid() && !first->Mounted() && host.Key(Close)->Source()->GetName() == secondName,
        "silent selection takes the second declared close");
    red = host.Key(Close);
    auto* second = red->Source();
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close) == red && red->GetPos().right == root->GetPos().right &&
        hit(host, red) == red && red->Activate() && host.lastSender == second && host.events.size() == 4, "mirror reuses light and routes the second close once");
    second->SetEnabled(false);
    Check(!red->IsEnabled() && !red->Activate(), "disabled source blocks activation immediately");
    second->SetEnabled(true);
    tabs->GetItemAt(1)->SetMaxWidth(180);
    host.Paint();
    Check(!host.Key(Close) && second->IsVisible() && second->IsEnabled(), "partial page releases original action");
    tabs->GetItemAt(1)->SetMaxWidth(CVerticalLayoutUI().GetMaxWidth());
    host.Paint();
    Check(host.Valid(), "stretch page restores mirrored light");
    root->SetVisible(false);
    host.Paint();
    Check(!host.Key(Close) && !second->Mounted(), "hidden notification releases connection");
    tabs->SelectItem(0, false);
    root->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Key(Close)->Source() == first && editor->GetText() == L"retained" &&
        icon->GetParent() == host.Row() && label->GetParent() == host.Row(), "reopen after hidden selection retains editor and title");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && !second->Mounted() && first->IsEnabled() && first->IsVisible() &&
        hit(host, first) == first && first->Activate() && host.lastSender == first && host.events.size() == 5, "detach restores selected close");
}

// Model the expanded component, using upstream width/height attributes.
// The manager routes real pointer input. Coordinates are only sampled here.
static int CheckWrappedNotice() {
    Window owner;
    Window notice(owner.handle, WS_EX_LAYOUTRTL);
    notice.Set(LR"(<Window caption="0,0,-1,48"><HorizontalLayout><VerticalLayout>
       <HorizontalLayout height="40" inset="16,0,12,0" childpadding="8">
        <Control name="ctrl_icon" width="24" height="24" />
        <Label name="lab_titile" /><Control />
        <Button name="sysclosebutton" width="32" />
       </HorizontalLayout><VerticalLayout><Button name="next" height="26" /></VerticalLayout>
       </VerticalLayout></HorizontalLayout></Window>)");
    auto* wrapper = dynamic_cast<CHorizontalLayoutUI*>(notice.manager.GetRoot());
    auto* row = notice.Row();
    auto* close = notice.Find(L"sysclosebutton");
    auto* action = notice.Find(L"next");
    auto* red = notice.Key(Close);
    Check(wrapper && notice.firstValid && notice.Valid() && row->GetCount()==5 &&
          red->GetPos().right==wrapper->GetPos().right && !notice.Key(Minimize) &&
          GetWindow(notice.handle, GW_OWNER)==owner.handle, "wrapped notice first paint at mirrored root edge");
    auto rc = red->GetPos();
    Check(notice.manager.FindControl(POINT{rc.right-2,(rc.top+rc.bottom)/2})==red &&
          red->Activate() && notice.lastSender==close && action->Activate() && notice.lastSender==action,
          "notice red hit and independent body command");
    Check(row->GetChildPadding()==8 && notice.Find(L"ctrl_icon")->GetPos().right + 8 ==
          notice.Find(L"lab_titile")->GetPos().left, "original notice gap remains in native layout");
    row->SetChildPadding(400);
    Check(!red->Activate(), "excessive child spacing invalidates pending click");
    notice.Paint();
    Check(!notice.Key(Close) && close->IsEnabled() && close->IsVisible(), "excessive child spacing restores original");
    row->SetChildPadding(8);
    notice.Paint();
    red = notice.Key(Close);
    Check(red && notice.Valid() && row->GetChildPadding()==8, "restored spacing rebinds at left edge");
    auto* side = new CVerticalLayoutUI;
    side->SetFixedWidth(120);
    Check(wrapper->Add(side) && !red->Activate(), "pending second column invalidates old close");
    UpdateWindow(notice.handle);
    Check(!notice.Key(Close) && close->IsEnabled() && close->IsVisible() && row->GetInset().right==12,
          "sidebar makes notice partial and restores original controls");
    wrapper->Remove(side);
    UpdateWindow(notice.handle);
    Check(notice.Valid() && notice.Key(Close)->GetPos().right==wrapper->GetPos().right,
          "notice returns after sidebar removal");
    auto* icon=notice.Find(L"ctrl_icon");
    icon->SetName(L"other");
    UpdateWindow(notice.handle);
    Check(!notice.Key(Close) && close->IsEnabled(), "renamed notice icon invalidates role");
    icon->SetName(L"ctrl_icon");
    SetWindowLongPtr(notice.handle, GWL_EXSTYLE, GetWindowLongPtr(notice.handle,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
    UpdateWindow(notice.handle);
    Check(notice.Valid() && notice.Key(Close)->GetPos().left==wrapper->GetPos().left,
          "notice returns on the physical left in normal direction");
    notice.adapter.reset();
    UpdateWindow(notice.handle);
    Check(row->GetCount()==4 && row->GetInset().left==16 && close->IsVisible() && close->IsEnabled() &&
          action->Activate() && notice.lastSender==action, "notice restores inset and leaves body active");
    return 0;
}

// Use upstream WindowImplBase's own WM_NCHITTEST and event forwarding.
// All point queries below are observations of already arranged controls.
struct DragBandWindow final : WindowImplBase {
    std::unique_ptr<Title> adapter;
    int clicks = 0, paints = 0;
    CControlUI* sender = nullptr;
    bool firstValid = false;
    bool twoRows = false;
    bool confirmed = false, expanded = false;
    CControlUI* boundClose = nullptr;
    LPCTSTR CloseName() const { return confirmed ? L"btn_close" : twoRows ? L"dismiss" : L"sysclosebutton"; }
    static bool ConfirmCommand(CHorizontalLayoutUI& row, CButtonUI& target) {
        auto hwnd = row.GetManager()->GetPaintWindow();
        auto* host = static_cast<DragBandWindow*>(::GetProp(hwnd, L"DuiTitleCheckHost"));
        return host && host->Row() == &row && host->boundClose == &target;
    }
    bool clientNotice = false, bounded = false, tabDetails = false, stripNotice = false;
    RECT Caption() { return m_PaintManager.GetCaptionRect(); }
    LPCTSTR GetWindowClassName() const override { return L"TitleBandCheck"; }
    CDuiString GetSkinFolder() override { return L""; }
    CDuiString GetSkinFile() override {
        if (expanded) return LR"(<Window size="436,208" caption="0,0,-1,48">
          <VerticalLayout><HorizontalLayout height="48" inset="24,12,12,12" childvalign="vcenter">
          <Control width="24" height="24" /><Label name="sys_title" text="Shared" height="24" /><Control />
          <Button name="btn_sys_menu" width="36" height="24" visible="false" />
          <Button name="btn_sys_min" width="36" height="24" visible="false" />
          <Button name="btn_sys_close" width="36" height="24" />
          </HorizontalLayout><TabLayout><VerticalLayout><Edit name="edit" text="keep input" height="32" />
          <Button name="save" text="Continue" height="32" /></VerticalLayout></TabLayout></VerticalLayout></Window>)";
        if (confirmed) return LR"(<Window size="436,208" caption="0,0,-1,48">
          <VerticalLayout><HorizontalLayout height="48" inset="16,12,12,12">
          <Control width="24" height="24" /><Label name="sys_title" text="Dialog" height="24" /><Control />
          <Button name="btn_close" width="36" height="24" />
          </HorizontalLayout><VerticalLayout><Button name="save" text="Details" height="32" />
          </VerticalLayout></VerticalLayout></Window>)";
        if (twoRows) return LR"(<Window size="336,448" caption="0,0,318,148">
          <VerticalLayout><VerticalLayout name="head" height="104">
          <HorizontalLayout height="40" inset="16,8,12,8">
           <Control width="24" height="24" /><Label name="sys_title" text="Title" height="24" /><Control />
           <Button name="business" width="36" height="24" /><Button name="dismiss" width="36" height="24" />
          </HorizontalLayout>
          <HorizontalLayout name="details" height="64" inset="24,0,24,0">
           <VerticalLayout inset="0,4,0,0"><Label name="description" height="28" text="Description" />
            <Label height="24" text="Second line" /></VerticalLayout>
          </HorizontalLayout></VerticalLayout>
          <VerticalLayout inset="24,0,24,0"><Edit name="edit" text="keep input" height="32" /></VerticalLayout>
          <HorizontalLayout height="40"><Button name="save" text="Save" /></HorizontalLayout>
          </VerticalLayout></Window>)";
        if (stripNotice) return LR"(<Window size="576,336" caption="0,0,-1,56">
          <VerticalLayout childalign="center">
          <Control name="status" height="8" bkcolor="#FF2366AA" />
          <HorizontalLayout height="40" inset="16,0,12,0" childvalign="vcenter">
           <Control name="ctrl_icon" width="24" height="24" /><Label name="lab_titile" text="Notification" />
           <Control /><Button name="sysclosebutton" width="36" height="24" />
          </HorizontalLayout>
          <VerticalLayout inset="24,0,24,0"><TabLayout name="tabs">
           <VerticalLayout><Edit name="edit" text="keep input" height="32" /></VerticalLayout>
           <VerticalLayout><Button name="business" text="Details" height="32" /></VerticalLayout>
          </TabLayout><HorizontalLayout height="56" inset="0,14,0,14">
           <Button name="save" text="Continue" width="106" /></HorizontalLayout>
          </VerticalLayout></VerticalLayout></Window>)";
        if (bounded) {
            CDuiString xml = LR"(<Window size="336,448" caption="0,0,328,116">
              <VerticalLayout><HorizontalLayout height="40" inset="16,0,12,0" childpadding="8" childvalign="vcenter">
              <Control name="ctrl_icon" width="24" height="24" /><Label name="lab_titile" text="Notification" />
              <Control /><Button name="sysclosebutton" width="36" height="24" /></HorizontalLayout>)";
            xml += tabDetails ? LR"(<TabLayout name="secondary" height="64">)" :
                                LR"(<VerticalLayout name="secondary" height="64">)";
            xml += LR"(<HorizontalLayout name="details" inset="24,0,24,0">
                 <Button name="business" text="Details" /></HorizontalLayout>)";
            xml += tabDetails ? LR"(<Button name="next" text="Next" /></TabLayout>)" : L"</VerticalLayout>";
            xml += LR"(<VerticalLayout inset="16,0,16,0"><Edit name="edit" text="keep input" height="32" />
              </VerticalLayout><VerticalLayout height="120" inset="24,16,24,16">
              <Button name="btn_close" text="Close details" height="32" />
              <Button name="save" text="Save" height="32" /></VerticalLayout></VerticalLayout></Window>)";
            return xml;
        }
        if (clientNotice) return LR"(<Window size="416,176" caption="0,0,-1,-1">
          <VerticalLayout><HorizontalLayout height="40" inset="16,0,12,0" childpadding="8" childvalign="vcenter">
          <Control name="ctrl_icon" width="24" height="24" /><Label name="lab_titile" text="Notification" />
          <Control /><Button name="sysclosebutton" width="36" height="24" />
          </HorizontalLayout><VerticalLayout inset="16,0,24,16">
          <Edit name="edit" text="keep input" height="32" />
          <Button name="save" text="Continue" height="32" /></VerticalLayout></VerticalLayout></Window>)";
        return LR"(<Window size="476,256" caption="0,0,-1,40">
          <VerticalLayout><HorizontalLayout height="48" inset="24,0,12,0" childvalign="vcenter">
          <Control width="24" height="24" /><Label name="sys_title" text="Title" height="24" padding="6,0,0,0" />
          <Control /><Button name="btn_sys_menu" width="36" height="24" visible="false" />
          <Button name="btn_sys_min" width="36" height="24" visible="false" />
          <Button name="btn_sys_max" width="36" height="24" visible="false" />
          <Button name="btn_sys_restore" width="36" height="24" visible="false" />
          <Button name="sysclosebutton" width="36" height="24" />
          </HorizontalLayout><VerticalLayout><Edit name="edit" text="keep input" height="32" />
          <Button name="save" text="Save" height="32" /></VerticalLayout></VerticalLayout></Window>)";
    }
    // The stock skin loader displays a modal error on invalid input. Keep
    // fixture creation noninteractive, using its normal builder and manager.
    LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&) override {
        m_PaintManager.Init(m_hWnd);
        CDialogBuilder builder;
        const auto skin = GetSkinFile();
        auto* page = builder.Create(skin.GetData(), nullptr, nullptr, &m_PaintManager);
        if (!page || !m_PaintManager.AttachDialog(page)) {
            wchar_t message[160]{}, source[120]{};
            builder.GetLastErrorMessage(message, 160);
            builder.GetLastErrorLocation(source, 120);
            fwprintf(stderr, L"Failed to load skin: %s near %.96s\n", message, source);
            return -1;
        }
        m_PaintManager.AddNotifier(this);
        InitWindow();
        return 0;
    }
    void InitWindow() override {
        if (!confirmed) {
            adapter.reset(new Title(m_PaintManager, twoRows ? CloseName() : nullptr));
            return;
        }
        ::SetProp(m_hWnd, L"DuiTitleCheckHost", this);
        boundClose = Find(expanded ? L"btn_sys_close" : CloseName());
        if (expanded && boundClose) boundClose->SetName(CloseName());
        adapter.reset(new Title(m_PaintManager, CloseName(), L"", {}, &ConfirmCommand));
    }
    void Notify(TNotifyUI& msg) override {
        if (msg.sType == DUI_MSGTYPE_CLICK) { ++clicks; sender = msg.pSender; }
        WindowImplBase::Notify(msg);
    }
    ComponentTitle* Row() {
        auto* page = dynamic_cast<CVerticalLayoutUI*>(m_PaintManager.GetRoot());
        if (twoRows && page) page = dynamic_cast<CVerticalLayoutUI*>(page->GetItemAt(0));
        return page ? dynamic_cast<ComponentTitle*>(page->GetItemAt(stripNotice ? 1 : 0)) : nullptr;
    }
    CControlUI* Find(LPCTSTR name) {
        if (confirmed) return m_PaintManager.FindSubControlByName(m_PaintManager.GetRoot(), name);
        return m_PaintManager.FindControl(name);
    }
    Light* Red() {
        auto* row = Row();
        if (!row) return nullptr;
        for (int i = 0; i < row->GetCount(); ++i) {
            auto* light = dynamic_cast<Light*>(row->GetItemAt(i));
            if (light && light->Source() == Find(CloseName())) return light;
        }
        return nullptr;
    }
    bool Ready() {
        auto* close = Find(CloseName());
        auto* red = Red();
        if (!red || !red->IsVisible() || !red->IsEnabled() || !close || close->IsVisible() || close->IsEnabled())
            return false;
        auto bounds = m_PaintManager.GetRoot()->GetPos();
        bool rtl = (::GetWindowLongPtr(m_hWnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        return rtl ? red->GetPos().right == bounds.right : red->GetPos().left == bounds.left;
    }
    LRESULT HandleMessage(UINT msg, WPARAM w, LPARAM l) override {
        auto result = WindowImplBase::HandleMessage(msg, w, l);
        if (msg == WM_PAINT && adapter && ++paints == 1) firstValid = Ready();
        return result;
    }
    void Paint() { ::RedrawWindow(m_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW); }
    static POINT Center(CControlUI* item) {
        auto rc = item->GetPos();
        return POINT{(rc.left + rc.right)/2, (rc.top + rc.bottom)/2};
    }
    LRESULT Hit(CControlUI* item) {
        auto pt = Center(item);
        if (m_PaintManager.FindControl(pt) != item || !::ClientToScreen(m_hWnd, &pt)) return HTERROR;
        return ::SendMessage(m_hWnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x,pt.y));
    }
    void Press(CControlUI* item, bool down) {
        auto pt = Center(item);
        ::SendMessage(m_hWnd, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, MAKELPARAM(pt.x,pt.y));
    }
    LRESULT HitDetailEdge() {
        // Check the preserved drag margin in the original details row.
        const auto rc = Find(L"details")->GetPos();
        POINT pt{rc.left + 1, (rc.top + rc.bottom)/2};
        ::ClientToScreen(m_hWnd, &pt);
        return ::SendMessage(m_hWnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y));
    }
    void Declare(LPCTSTR name) {
        adapter.reset();
        if (name) adapter.reset(new Title(m_PaintManager, name));
        Paint();
    }
    void Band(int height, int right = -1) {
        RECT caption{0,0,right,height};
        m_PaintManager.SetCaptionRect(caption);
        Row()->NeedUpdate();
        Paint();
    }
    ~DragBandWindow() override {
        adapter.reset();
        if (confirmed && ::IsWindow(m_hWnd)) ::RemoveProp(m_hWnd, L"DuiTitleCheckHost");
        if (::IsWindow(m_hWnd)) ::DestroyWindow(m_hWnd);
    }
};

static int CheckConfirmedComponent() {
    Window owner;
    DragBandWindow direct;
    direct.confirmed = true;
    auto hwnd = direct.Create(owner.handle, L"Owned title", WS_POPUP, 0);
    Check(hwnd && GetWindow(hwnd, GW_OWNER) == owner.handle && direct.Row(), "original named header in owned window");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    direct.Paint();
    auto* close = direct.boundClose;
    auto* next = direct.Find(L"save");
    Check(direct.Ready() && direct.firstValid && direct.Hit(direct.Red()) == HTCLIENT &&
          direct.Hit(direct.Find(L"sys_title")) == HTCAPTION && direct.Hit(next) == HTCLIENT,
          "first paint at left with original drag and body hit");
    direct.Press(next, true); direct.Press(next, false);
    Check(direct.clicks == 1 && direct.sender == next && !close->Activate(), "body operates and original is inactive");
    direct.Press(direct.Red(), true);
    direct.boundClose = next;
    direct.Press(direct.Red(), false);
    Check(direct.clicks == 1 && !direct.Red()->Activate(), "binding revocation blocks held and direct input before paint");
    direct.Row()->NeedUpdate();
    direct.Paint();
    Check(!direct.Red() && close->IsVisible() && close->IsEnabled(), "rejected binding restores original");
    direct.boundClose = close;
    direct.Declare(direct.CloseName());
    Check(!direct.Red() && close->IsEnabled(), "name alone cannot authorize the custom command");
    direct.Declare(L"");
    Check(!direct.Red() && close->IsEnabled(), "default title discovery leaves custom command alone");

    DragBandWindow shared;
    shared.confirmed = shared.expanded = true;
    hwnd = shared.Create(owner.handle, L"Shared title", WS_POPUP, 0);
    Check(hwnd && shared.Row() && shared.boundClose, "shared title expanded before attachment");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    shared.Paint();
    auto* red = shared.Red();
    auto* menu = shared.Find(L"btn_sys_menu");
    auto* minimize = shared.Find(L"btn_sys_min");
    auto* label = shared.Find(L"sys_title");
    close = shared.boundClose;
    Check(shared.Ready() && shared.firstValid && !menu->IsVisible() && !minimize->IsVisible() &&
          shared.Hit(label) == HTCAPTION && shared.Hit(red) == HTCLIENT, "renamed close and hidden peers on first paint");
    menu->SetVisible(true);
    minimize->SetVisible(true);
    shared.Paint();
    Light* yellow = nullptr;
    for (int i = 0; i < shared.Row()->GetCount(); ++i) {
        auto* light = dynamic_cast<Light*>(shared.Row()->GetItemAt(i));
        if (light && light->Source() == minimize) yellow = light;
    }
    Check(shared.Ready() && shared.Red() == red && yellow && shared.Hit(yellow) == HTCLIENT &&
          shared.Hit(menu) == HTCLIENT && !minimize->IsEnabled() && !minimize->IsVisible(),
          "menu and minimize return independently without exposing the old button");
    shared.Press(menu, true); shared.Press(menu, false);
    Check(shared.clicks == 1 && shared.sender == menu, "unchanged menu sender");
    shared.Press(yellow, true); shared.Press(yellow, false);
    Check(shared.clicks == 2 && shared.sender == minimize, "original minimize once");
    shared.Press(red, true); shared.Press(red, false);
    Check(shared.clicks == 3 && shared.sender == close, "original close once");
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, GetWindowLongPtr(hwnd,GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    shared.Row()->SetInset({20,12,16,12});
    shared.Paint();
    Check(shared.Ready() && shared.Red() == red && shared.Hit(menu) == HTCLIENT &&
          shared.Hit(label) == HTCAPTION && shared.Find(L"edit")->GetText() == L"keep input",
          "mirrored skin keeps left edge, drag, menu and input");
    close->SetName(L"btn_continue");
    shared.Paint();
    Check(!shared.Red() && close->IsVisible() && close->IsEnabled() && minimize->IsVisible() &&
          minimize->IsEnabled() && shared.Row()->GetCount() == 6, "business rename restores whole original command group");
    close->SetName(shared.CloseName());
    shared.Paint();
    Check(shared.Ready() && shared.Hit(shared.Red()) == HTCLIENT, "recovered skin rebinds");
    shared.Declare(nullptr);
    Check(close->IsVisible() && close->IsEnabled() && shared.Hit(close) == HTCLIENT &&
          shared.Row()->GetInset().right == 16 && menu->Activate() && shared.sender == menu,
          "release restores current skin and independent menu");
    return 0;
}

static int CheckTwoRowHeading() {
    Window owner;
    DragBandWindow host;
    host.twoRows = true;
    HWND hwnd = host.Create(owner.handle, L"Details heading", WS_POPUP, 0);
    Check(hwnd && host.Row() && GetWindow(hwnd, GW_OWNER) == owner.handle, "two original header rows created");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    host.Paint();
    Check(host.Ready() && host.firstValid, "first paint at left in first row, only original close suppressed");
    auto* close = host.Find(host.CloseName());
    auto* action = host.Find(L"business");
    auto* details = host.Find(L"details");
    auto* edit = host.Find(L"edit");
    auto* save = host.Find(L"save");
    auto* red = host.Red();
    auto* row = host.Row();
    const auto originalDetails = details->GetPos();
    Check(host.Hit(red) == HTCLIENT && host.Hit(action) == HTCLIENT && host.HitDetailEdge() == HTCAPTION &&
          host.Hit(save) == HTCLIENT, "light, business action, details drag margin and footer hit independently");
    host.Press(action,true); host.Press(action,false);
    Check(host.clicks == 1 && host.sender == action && !close->Activate(), "business command unaffected, old close inactive");
    host.Press(red,true);
    close->SetName(L"accept");
    close->SetName(host.CloseName());
    host.Press(red,false);
    Check(host.clicks == 1 && host.Ready(), "transient command replacement cancels old press");
    host.Press(red,true); host.Press(red,false);
    Check(host.clicks == 2 && host.sender == close, "one close reaches the original command");
    auto style = GetWindowLongPtr(hwnd,GWL_EXSTYLE);
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,style | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Ready() && host.Red() == red && host.Hit(red) == HTCLIENT &&
          host.Hit(action) == HTCLIENT, "mirror keeps same light at physical left");
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,style);
    row->SetInset({20,8,16,8});
    action->SetVisible(false);
    host.Paint();
    auto updated = details->GetPos();
    Check(host.Ready() && host.Red() == red && EqualRect(&originalDetails,&updated) &&
          host.HitDetailEdge() == HTCAPTION && edit->GetText()==L"keep input",
          "new skin and hidden action preserve details layout, drag and input");
    action->SetVisible(true);
    details->SetFixedHeight(65);
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled() && row->GetInset().left==20,
          "inconsistent block height returns controls and latest inset");
    details->SetFixedHeight(64);
    host.Paint();
    Check(host.Ready() && host.Hit(action)==HTCLIENT, "original structure recovers");
    host.Declare(L"business");
    Check(!host.Red() && close->IsEnabled() && action->IsEnabled(), "leading action cannot become the close button");
    host.Declare(L"");
    Check(!host.Red() && close->IsEnabled() && close->IsVisible(), "host must declare the trailing close command");
    host.Declare(host.CloseName());
    Check(host.Ready() && host.HitDetailEdge()==HTCAPTION, "rebind without changing drag area");
    host.Declare(nullptr);
    Check(row->GetCount()==5 && row->GetInset().left==20 && close->IsEnabled() && host.Hit(close)==HTCLIENT &&
          host.HitDetailEdge()==HTCAPTION && save->Activate() && host.sender==save, "release restores original row and footer command");
    return 0;
}

static int CheckStripNotice() {
    Window owner;
    DragBandWindow host;
    host.stripNotice = true;
    HWND hwnd = host.Create(owner.handle, L"Status notice", WS_POPUP, 0);
    Check(hwnd && GetWindow(hwnd,GW_OWNER)==owner.handle && host.Row(), "original notification row in owned window");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    host.Paint();
    auto* row = host.Row();
    auto* red = host.Red();
    auto* close = host.Find(host.CloseName());
    auto* strip = host.Find(L"status");
    auto* tabs = dynamic_cast<CTabLayoutUI*>(host.Find(L"tabs"));
    auto* save = host.Find(L"save");
    auto caption = host.Caption();
    Check(host.firstValid && host.Ready() && strip && tabs && save && !close->Activate(),
          "first paint at physical left and old close disabled");
    auto initial = strip->GetPos();
    Check(initial.bottom == row->GetPos().top && host.Hit(red)==HTCLIENT &&
          host.Hit(strip)==HTCAPTION && host.Hit(save)==HTCLIENT, "strip drag, original title and footer input");
    host.Press(save,true); host.Press(save,false);
    Check(host.clicks==1 && host.sender==save, "footer keeps its original command");
    tabs->SelectItem(1);
    host.Paint();
    auto* detail = host.Find(L"business");
    Check(host.Red()==red && host.Hit(detail)==HTCLIENT, "page switch keeps title and detail input");
    host.Press(detail,true); host.Press(detail,false);
    Check(host.clicks==2 && host.sender==detail, "detail command is independent");
    host.Press(red,true); host.Press(red,false);
    Check(host.clicks==3 && host.sender==close, "red forwards once to the title close");
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,GetWindowLongPtr(hwnd,GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    row->SetInset({18,0,20,0});
    tabs->SelectItem(0);
    host.Paint();
    auto current = strip->GetPos();
    Check(host.Ready() && host.Red()==red && host.Hit(red)==HTCLIENT && host.Hit(strip)==HTCAPTION &&
          EqualRect(&initial,&current) && host.Find(L"edit")->GetText()==L"keep input",
          "mirrored restyle preserves decoration, selection and input");
    strip->SetVisible(false);
    host.Paint();
    Check(host.Red()==red && host.Ready() && row->GetPos().top==initial.top, "hidden decoration needs no offset");
    strip->SetVisible(true);
    host.Paint();
    host.Press(red,true);
    strip->SetFixedHeight(24);
    host.Press(red,false);
    Check(host.clicks==3 && !red->Activate(), "outgrown band blocks an old press before paint");
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled(), "restore original close if row leaves the caption");
    strip->SetFixedHeight(8);
    host.Paint();
    Check(host.Ready(), "restore full header after changing skin");
    row->SetFixedWidth(280);
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled(), "do not center lights in a partial row");
    row->SetFixedWidth(0);
    host.Paint();
    Check(host.Ready(), "full-width notice recovers");
    host.Declare(nullptr);
    auto after = host.Caption();
    Check(!host.Red() && row->GetCount()==4 && row->GetInset().right==20 && host.Hit(close)==HTCLIENT &&
          host.Hit(strip)==HTCAPTION && EqualRect(&after,&caption) && save->Activate() && host.sender==save,
          "release retains current inset, original drag and footer");
    return 0;
}

static int CheckBoundedNotice() {
    Window owner;
    DragBandWindow host;
    host.bounded = true;
    HWND hwnd = host.Create(owner.handle, L"Owned notice", WS_POPUP, 0);
    Check(hwnd && host.Row() && GetWindow(hwnd, GW_OWNER) == owner.handle, "owned notification with bounded drag");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    host.Paint();
    auto* red = host.Red();
    auto* close = host.Find(host.CloseName());
    auto* action = host.Find(L"business");
    auto* other = host.Find(L"btn_close");
    auto* label = host.Find(L"lab_titile");
    auto* info = host.Find(L"secondary");
    auto* row = host.Row();
    const auto before = host.Caption(), details = info->GetPos();
    Check(host.Ready() && host.firstValid && !close->Activate() && host.Hit(red) == HTCLIENT &&
          before.right == 328 && before.bottom == 116, "first paint left with original caption and old input disabled");
    Check(host.HitDetailEdge() == HTCAPTION && host.Hit(action) == HTCLIENT && host.Hit(label) == HTCLIENT &&
          host.Hit(other) == HTCLIENT && host.Hit(host.Find(L"save")) == HTCLIENT,
          "original detail drag margin, title text and independent actions");
    host.Press(action,true); host.Press(action,false);
    Check(host.clicks == 1 && host.sender == action, "secondary action inside caption range");
    host.Press(other,true); host.Press(other,false);
    Check(host.clicks == 2 && host.sender == other && other->IsEnabled(), "footer close lookalike retains sender");
    host.Press(red,true); host.Press(red,false);
    Check(host.clicks == 3 && host.sender == close, "red invokes original caption command once");
    host.Band(before.bottom);
    Check(host.Red() == red && host.Hit(label) == HTCAPTION && host.Hit(action) == HTCLIENT,
          "full drag band reuses original light and command");
    host.Band(before.bottom, before.right);
    auto style = GetWindowLongPtr(hwnd,GWL_EXSTYLE);
    SetWindowLongPtr(hwnd,GWL_EXSTYLE,style | WS_EX_LAYOUTRTL);
    row->SetInset({18,0,20,0});
    host.Paint();
    auto after = host.Caption(), current = info->GetPos();
    Check(host.Ready() && host.Red() == red && host.Hit(red) == HTCLIENT && host.HitDetailEdge() == HTCAPTION &&
          EqualRect(&before,&after) && EqualRect(&details,&current) && host.Find(L"edit")->GetText() == L"keep input",
          "mirror and skin preserve detail layout, drag and input");
    host.Press(red,true);
    info->SetFixedWidth(180);
    host.Press(red,false);
    Check(host.clicks == 3 && !red->Activate(), "invalidated detail width blocks pending input before paint");
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled(), "partial detail section restores original close");
    info->SetFixedWidth(0);
    host.Paint();
    Check(host.Ready(), "full section recovers");
    host.Band(40,before.right);
    Check(!host.Red() && close->IsVisible() && close->IsEnabled(), "truncated detail band rejected");
    host.Band(before.bottom,before.right);
    Check(host.Ready() && host.Hit(label) == HTCLIENT, "limited native range recovers");
    host.Declare(nullptr);
    after = host.Caption();
    Check(!host.Red() && row->GetCount()==4 && row->GetInset().right==20 && close->IsEnabled() &&
          host.Hit(close)==HTCLIENT && host.Hit(label)==HTCLIENT && host.HitDetailEdge()==HTCAPTION &&
          EqualRect(&before,&after) && other->Activate() && host.sender == other,
          "release preserves native range and independent footer action");

    DragBandWindow paged;
    paged.bounded = paged.tabDetails = true;
    hwnd = paged.Create(owner.handle, L"Tabbed notice", WS_POPUP, WS_EX_LAYOUTRTL);
    Check(hwnd && paged.Row(), "tabbed detail variant created");
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    paged.Paint();
    auto* tabs = dynamic_cast<CTabLayoutUI*>(paged.Find(L"secondary"));
    red = paged.Red();
    Check(tabs && paged.firstValid && paged.Ready() && paged.Hit(red)==HTCLIENT &&
          paged.HitDetailEdge()==HTCAPTION, "mirrored first paint with active detail page");
    tabs->SelectItem(1);
    paged.Paint();
    auto* next = paged.Find(L"next");
    Check(paged.Ready() && paged.Red()==red && paged.Hit(next)==HTCLIENT,
          "new detail page does not replace the title");
    paged.Press(next,true); paged.Press(next,false);
    Check(paged.clicks==1 && paged.sender==next, "active page command remains independent");
    return 0;
}

static int CheckClientNotice() {
    Window owner;
    DragBandWindow host;
    host.clientNotice = true;
    HWND hwnd = host.Create(owner.handle, L"Owned client notice", WS_POPUP, 0);
    Check(hwnd && GetWindow(hwnd, GW_OWNER) == owner.handle && host.Row(), "owned notification created");
    ::ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    host.Paint();
    Check(host.firstValid && host.Ready(), "client notice first paint at physical left");
    auto* red = host.Red();
    auto* close = host.Find(L"sysclosebutton");
    auto* icon = host.Find(L"ctrl_icon");
    auto* label = host.Find(L"lab_titile");
    auto* edit = host.Find(L"edit");
    auto* action = host.Find(L"save");
    Check(icon && label && edit && action && host.Hit(red) == HTCLIENT && host.Hit(label) == HTCLIENT &&
          host.Hit(action) == HTCLIENT && host.Row()->GetChildPadding() == 8, "original client input and spacing");
    host.Press(action,true);
    host.Press(action,false);
    Check(host.clicks == 1 && host.sender == action, "body command retains its original sender");
    host.Press(red,true);
    close->SetName(L"continue");
    close->SetName(L"sysclosebutton");
    host.Press(red,false);
    Check(host.clicks == 1 && host.Ready(), "held press invalidated on command transition");
    host.Press(red,true);
    host.Press(red,false);
    Check(host.clicks == 2 && host.sender == close && !close->Activate(), "one original close, no direct activation");
    host.Band(48);
    Check(host.Red() == red && host.Hit(label) == HTCAPTION && host.Hit(red) == HTCLIENT,
          "skin enables native drag without replacing the light");
    host.Band(-1);
    Check(host.Red() == red && host.Hit(label) == HTCLIENT, "skin restores client-only title");
    auto style = ::GetWindowLongPtr(hwnd,GWL_EXSTYLE);
    ::SetWindowLongPtr(hwnd,GWL_EXSTYLE,style | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Red() == red && host.Ready() && host.Hit(red) == HTCLIENT && host.Hit(label) == HTCLIENT,
          "mirrored physical left and original input");
    icon->SetName(L"other");
    host.Paint();
    Check(!host.Red() && close->IsEnabled() && close->IsVisible(), "non-notice row restores original");
    icon->SetName(L"ctrl_icon");
    host.Paint();
    Check(host.Ready(), "notice recovers after skin restores icon");
    host.Band(0);
    Check(!host.Red() && close->IsEnabled() && close->IsVisible(), "undeclared caption keeps original");
    host.Band(-1);
    Check(host.Ready() && edit->GetText() == L"keep input", "client title and editor recover");
    host.adapter.reset();
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled() && host.Row()->GetInset().left == 16 &&
          host.Hit(close) == HTCLIENT && host.Hit(label) == HTCLIENT && action->Activate() &&
          host.sender == action && host.clicks == 3, "detach preserves hit testing, inset and action");
    return 0;
}

static int CheckDragBand() {
    DragBandWindow host;
    HWND hwnd = host.Create(nullptr, L"WindowImplBase title", WS_POPUP, 0);
    Check(hwnd && host.Row() && host.adapter, "upstream WindowImplBase created the original title");
    ::ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    host.Paint();
    Check(host.firstValid && host.Ready(), "short drag band: first paint at physical left");
    auto* row = host.Row();
    auto* red = host.Red();
    auto* close = host.Find(L"sysclosebutton");
    auto* menu = host.Find(L"btn_sys_menu");
    auto* label = host.Find(L"sys_title");
    auto* edit = host.Find(L"edit");
    auto* save = host.Find(L"save");
    Check(menu && label && edit && save && host.Hit(red) == HTCLIENT && host.Hit(label) == HTCAPTION &&
          host.Hit(save) == HTCLIENT, "framework hit testing separates light, drag text and body");
    menu->SetVisible(true);
    host.Paint();
    Check(host.Red() == red && host.Hit(menu) == HTCLIENT && host.Hit(label) == HTCAPTION,
          "menu refresh preserves original draggable title");
    host.Press(menu,true);
    host.Press(menu,false);
    Check(host.clicks == 1 && host.sender == menu, "original menu sender once");
    host.Press(red,true);
    close->SetName(L"continue");
    close->SetName(L"sysclosebutton");
    host.Press(red,false);
    Check(host.clicks == 1 && host.Ready(), "temporary action invalidates old click");
    host.Press(red,true);
    host.Press(red,false);
    Check(host.clicks == 2 && host.sender == close && !close->Activate(), "old close disabled, light forwards once");
    auto style = ::GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    ::SetWindowLongPtr(hwnd, GWL_EXSTYLE, style | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Ready() && host.Red() == red && host.Hit(red) == HTCLIENT && host.Hit(label) == HTCAPTION &&
          host.Hit(menu) == HTCLIENT, "mirror retains client targets and caption");
    ::SetWindowLongPtr(hwnd, GWL_EXSTYLE, style);
    row->SetFixedHeight(50);
    host.Band(48);
    Check(host.Ready() && host.Red() == red && host.Hit(red) == HTCLIENT && host.Hit(label) == HTCAPTION &&
          edit->GetText() == L"keep input", "resized header keeps drag and input");
    host.Band(12);
    Check(!host.Red() && close->IsVisible() && close->IsEnabled() && host.Hit(close) == HTCLIENT,
          "insufficient drag height returns the original");
    host.Band(48);
    Check(host.Ready() && host.Hit(label) == HTCAPTION, "matching drag height recovers");
    row->SetChildVAlign(DT_BOTTOM);
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled(), "unsupported alignment returns original");
    row->SetChildVAlign(DT_VCENTER);
    host.Paint();
    Check(host.Ready() && save->Activate() && host.clicks == 3 && host.sender == save,
          "restored alignment and original body handler");
    host.adapter.reset();
    host.Paint();
    Check(!host.Red() && close->IsVisible() && close->IsEnabled() && host.Hit(close) == HTCLIENT &&
          host.Hit(label) == HTCAPTION && edit->GetText() == L"keep input" && row->GetInset().left == 24,
          "detach restores controls and original inset, preserves input and drag");
    return 0;
}

static int CheckComponent() {
    const auto full = LR"(<Window caption="0,0,-1,48"><VerticalLayout>
        <HorizontalLayout height="48" inset="24,12,12,12" childvalign="vcenter">
          <Control width="24" height="24"/><Label name="sys_title" height="24" padding="8,0,0,0"/>
          <Control /><Button name="btn_sys_menu" width="36" height="24"/>
          <Button name="btn_sys_shortcut" width="36" height="24" visible="false"/>
          <Button name="btn_sys_min" width="36" height="24"/>
          <Button name="btn_sys_max" width="36" height="24"/>
          <Button name="btn_sys_restore" width="36" height="24" visible="false"/>
          <Button name="btn_sys_close" width="36" height="24"/>
        </HorizontalLayout>
        <Edit name="editor" text="untouched"/><Button name="sysclosebutton" height="32"/>
        </VerticalLayout></Window>)";
    const auto one = LR"(<Window caption="0,0,-1,58"><VerticalLayout>
        <HorizontalLayout height="48" inset="16,0,12,0" childvalign="vcenter">
          <Control width="24" height="24"/><Label name="sys_title" height="24" padding="8,0,0,0"/>
          <Control /><Button name="btn_sys_link" width="36" visible="false"/>
          <Button name="btn_sys_min" width="36" visible="false"/>
          <Button name="sysclosebutton" width="36"/>
        </HorizontalLayout><Control /></VerticalLayout></Window>)";
    Window host;
    host.Set(full);
    auto* row = host.Row();
    auto* original = host.Find(L"btn_sys_close");
    auto* menu = host.Find(L"btn_sys_menu");
    auto* shortcut = host.Find(L"btn_sys_shortcut");
    auto* zoom = host.Find(L"btn_sys_max");
    auto* restore = host.Find(L"btn_sys_restore");
    auto* red = host.Key(Close);
    auto at = [](CControlUI* c) {
        const auto bounds = c->GetPos();
        return POINT{(bounds.left+bounds.right)/2, (bounds.top+bounds.bottom)/2};
    };
    Check(host.firstValid && host.Valid() && !row->GetInset().left &&
          red->GetPos().left == host.manager.GetRoot()->GetPos().left &&
          host.manager.FindControl(at(red)) == red && host.manager.FindControl(at(menu)) == menu,
          "component first paint, leading control and menu hit targets");
    Check(host.Key(Minimize) && host.Key(Maximize) && host.Key(Restore) &&
          !host.Key(Restore)->IsVisible() && host.Key(Maximize)->IsVisible() &&
          menu->Activate() && host.lastSender == menu && host.Find(L"sysclosebutton")->Activate() &&
          host.lastSender == host.Find(L"sysclosebutton"), "original menu and same-name body action");
    auto click = [&](CControlUI* c, bool down) {
        auto pt = at(c);
        SendMessage(host.handle, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, MAKELPARAM(pt.x, pt.y));
    };
    host.events.clear();
    click(red, true);
    click(red, false);
    Check(host.lastSender == original && host.events.size() == 1 && !original->Activate(),
          "pointer reaches original close sender once");
    auto* green = host.Key(Maximize);
    click(green, true);
    zoom->SetVisible(false);
    restore->SetVisible(true);
    host.Paint();
    click(host.Key(Restore), false);
    Check(host.events.size()==1 && host.Valid() && host.Key(Restore)->IsVisible() &&
          !green->IsVisible() && host.Key(Restore)->Activate() && host.lastSender == restore,
          "role change cancels held input, restore uses original sender");
    shortcut->SetVisible(true);
    row->SetInset(RECT{18,5,19,5});
    host.Paint();
    Check(host.Key(Close)==red && !row->GetInset().left && row->GetInset().right==19 &&
          shortcut->Activate() && host.lastSender==shortcut && host.manager.FindControl(at(shortcut))==shortcut,
          "skin refresh reuses lights, preserves independent shortcut");
    const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && row->GetInset().left==18 && !row->GetInset().right &&
          host.manager.FindControl(at(red))==red && red->GetPos().right==host.manager.GetRoot()->GetPos().right &&
          host.Key(Minimize)->GetPos().right==red->GetPos().left, "mirrored component at physical left");
    auto* label = host.Find(L"sys_title");
    label->SetName(L"toolbar");
    Check(!red->Activate() && host.manager.IsUpdateNeeded(), "label rename schedules layout and blocks stale close");
    UpdateWindow(host.handle);
    Check(!host.Key(Close) && original->IsVisible() && original->IsEnabled() && row->GetInset().right==19,
          "repurposed title restores native controls and spacing");
    label->SetName(L"sys_title");
    UpdateWindow(host.handle);
    Check(host.Valid(), "title returns on rename alone");
    original->SetShortcut(L'W');
    UpdateWindow(host.handle);
    Check(!host.Key(Close) && original->IsEnabled() && original->GetShortcut()==L'W',
          "new keyboard shortcut retains the original command");
    original->SetShortcut(0);
    UpdateWindow(host.handle);
    Check(host.Valid(), "cleared shortcut resumes on native invalidation");
    SetWindowPos(host.handle,nullptr,0,0,150,260,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    host.Paint();
    Check(!host.Key(Close) && original->IsVisible() && original->IsEnabled(), "narrow title keeps original commands");
    SetWindowPos(host.handle,nullptr,0,0,540,260,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    host.Paint();
    Check(host.Valid() && host.Find(L"editor")->GetText()==L"untouched", "width restored, editor retained");
    Window child(host.handle);
    child.Set(one);
    auto* link = child.Find(L"btn_sys_link");
    Check(child.firstValid && child.Valid() && GetWindow(child.handle,GW_OWNER)==host.handle &&
          !child.Key(Maximize) && child.Key(Minimize) && !child.Key(Minimize)->IsVisible() &&
          child.Key(Close)->Activate() && child.lastSender==child.Find(L"sysclosebutton"),
          "owned component honors close alias and hidden minimize");
    link->SetVisible(true);
    child.Paint();
    Check(link->Activate() && child.lastSender==link && child.Valid(), "revealed link still belongs to host");
    host.adapter.reset();
    host.Paint();
    Check(row->GetInset().left==18 && row->GetInset().right==19 && original->IsVisible() &&
          original->IsEnabled() && restore->IsVisible() && !zoom->IsVisible() && child.Valid(),
          "detach restores latest inset, role state and independent child");
    child.Set(full);
    Check(child.Valid() && child.Key(Maximize)->IsVisible() && child.Key(Minimize)->IsVisible(),
          "whole skin replacement binds to new commands");
    return 0;
}

// Exercise the manager's real down/up dispatch while a skin mutates and
// restores the same objects before the next paint.
static int CheckTransientPress() {
    Window parent;
    Window host(parent.handle);
    host.Set(LR"(<Window caption="0,0,-1,48"><VerticalLayout>
      <HorizontalLayout height="48" childvalign="vcenter">
       <Control width="24" height="24" /><Label name="sys_title" height="24" /><Control />
       <Button name="btn_sys_menu" width="36" /><Button name="btn_sys_close" width="36" />
      </HorizontalLayout><VerticalLayout><Edit name="query" text="kept" /></VerticalLayout>
    </VerticalLayout></Window>)");
    auto* close = host.Find(L"btn_sys_close");
    auto* label = host.Find(L"sys_title");
    auto* menu = host.Find(L"btn_sys_menu");
    auto* red = host.Key(Close);
    Check(red && host.Valid() && host.firstValid, "owned title first paint");
    auto pointer = [&](UINT message) {
        const auto rc = red->GetPos();
        SendMessage(host.handle, message, message == WM_LBUTTONDOWN ? MK_LBUTTON : 0,
                    MAKELPARAM((rc.left+rc.right)/2,(rc.top+rc.bottom)/2));
    };
    auto gesture = [&](const char* name, auto change) {
        const auto before = host.events.size();
        pointer(WM_LBUTTONDOWN);
        change();
        pointer(WM_LBUTTONUP);
        host.Paint();
        const auto count = host.events.size()-before;
        printf("%s clicks=%zu\n", name, count);
        Check(host.Key(Close)==red && host.Valid() && host.Find(L"query")->GetText()==L"kept",
              "retained lights, original suppression and input");
        return count;
    };
    const auto names = gesture("role round trip", [&] {
        close->SetName(L"temporary_action");
        close->SetName(L"btn_sys_close");
    });
    const auto keys = gesture("shortcut round trip", [&] {
        close->SetShortcut(L'W');
        close->SetShortcut(0);
    });
    const auto titles = gesture("title round trip", [&] {
        label->SetName(L"toolbar");
        label->SetName(L"sys_title");
    });
    const auto cancelled = gesture("cancel mode", [&] { SendMessage(host.handle, WM_CANCELMODE, 0, 0); });
    const auto escape = gesture("escape", [&] {
        SendMessage(host.handle, WM_KEYDOWN, VK_ESCAPE, 1);
        SendMessage(host.handle, WM_KEYUP, VK_ESCAPE, 0xc0000001);
    });
    Check(!escape, "escape cancels a pending title click");
    const auto menuLoop = gesture("menu loop", [&] {
        SendMessage(host.handle, WM_ENTERMENULOOP, TRUE, 0);
        SendMessage(host.handle, WM_EXITMENULOOP, TRUE, 0);
    });
    const auto moveLoop = gesture("move loop", [&] {
        SendMessage(host.handle, WM_ENTERSIZEMOVE, 0, 0);
        SendMessage(host.handle, WM_EXITSIZEMOVE, 0, 0);
    });
    const auto appSwitch = gesture("application round trip", [&] {
        SendMessage(host.handle, WM_ACTIVATEAPP, FALSE, 0);
        SendMessage(host.handle, WM_ACTIVATEAPP, TRUE, 0);
    });
    const auto windowSwitch = gesture("window round trip", [&] {
        SendMessage(host.handle, WM_ACTIVATE, WA_INACTIVE, 0);
        SendMessage(host.handle, WM_ACTIVATE, WA_ACTIVE, 0);
    });
    const auto moved = gesture("programmatic move round trip", [&] {
        RECT rc{};
        Check(GetWindowRect(host.handle, &rc), "owned frame position");
        for (int delta : {64, 0})
            Check(SetWindowPos(host.handle, nullptr, rc.left+delta, rc.top, 0, 0,
                               SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER), "move owned frame");
    });
    const auto resized = gesture("resize round trip", [&] {
        RECT rc{};
        Check(GetWindowRect(host.handle, &rc), "owned frame size");
        for (int delta : {64, 0})
            Check(SetWindowPos(host.handle, nullptr, 0, 0, rc.right-rc.left+delta, rc.bottom-rc.top,
                               SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER), "resize owned frame");
    });
    const auto palette = gesture("palette", [&] { SendMessage(host.handle, WM_SYSCOLORCHANGE, 0, 0); });
    const auto contrast = gesture("contrast", [&] {
        SendMessage(host.handle, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0);
    });
    Check(!palette && !contrast, "system colors invalidate held input");
    Check(!gesture("display", [&] { SendMessage(host.handle, WM_DISPLAYCHANGE, 32, 0); }),
          "display invalidates held input");
    Check(!gesture("composition", [&] { SendMessage(host.handle, WM_DWMCOMPOSITIONCHANGED, 0, 0); }),
          "composition invalidates held input");
    Check(!gesture("accent", [&] { SendMessage(host.handle, WM_DWMCOLORIZATIONCOLORCHANGED, 0, 0); }),
          "accent invalidates held input");
    const auto themed = gesture("theme refresh", [&] {
        SendMessage(host.handle, WM_THEMECHANGED, 0, 0);
    });
    const auto reacquired = gesture("release and reacquire", [&] {
        Check(GetCapture()==host.handle && ReleaseCapture(), "release to no successor");
        SetCapture(host.handle);
    });
    const auto refocused = gesture("focus round trip", [&] {
        SetFocus(parent.handle);
        Check(GetFocus()==parent.handle, "owner received focus");
        SetFocus(host.handle);
    });
    const auto transferred = gesture("capture transfer", [&] {
        SetCapture(parent.handle);
        Check(GetCapture()==parent.handle, "capture moved to owner");
        ReleaseCapture();
    });
    const auto disabled = gesture("window disabled", [&] {
        EnableWindow(host.handle, FALSE);
        const bool clicked = red->Activate();
        printf("disabled programmatic=%d\n", clicked);
        EnableWindow(host.handle, TRUE);
    });
    const auto hidden = gesture("window hidden", [&] {
        ShowWindow(host.handle, SW_HIDE);
        const bool clicked = red->Activate();
        printf("hidden programmatic=%d\n", clicked);
        ShowWindow(host.handle, SW_SHOWNOACTIVATE);
    });
    const auto toggled = gesture("position visibility", [&] {
        constexpr UINT flags = SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER;
        SetWindowPos(host.handle, nullptr, 0, 0, 0, 0, flags | SWP_HIDEWINDOW);
        Check(!IsWindowVisible(host.handle), "window hidden by flags");
        SetWindowPos(host.handle, nullptr, 0, 0, 0, 0, flags | SWP_SHOWWINDOW);
    });
    const auto minimized = gesture("window minimized", [&] {
        ShowWindow(host.handle, SW_SHOWMINNOACTIVE);
        Check(IsIconic(host.handle) && !red->Activate(), "minimized cached action blocked");
        ShowWindow(host.handle, SW_RESTORE);
    });
    const auto stale = gesture("caption disabled", [&] {
        close->SetEnabled(false);
        close->SetEnabled(true);
    });
    const auto fresh = gesture("stable role", [&] {
        close->SetName(L"btn_sys_close");
        label->SetName(L"sys_title");
        close->SetToolTip(L"Updated");
    });
    Check(fresh==1 && host.lastSender==close && menu->Activate() && host.lastSender==menu,
          "same role and tooltip refresh preserve click and separate menu");
    Check(!disabled && !hidden && !toggled && !minimized && !stale, "disabled or hidden windows reject cached and held input");
    Check(!menuLoop && !moveLoop && !appSwitch && !windowSwitch, "menu, move and activation changes cancel held input");
    Check(!moved && !resized && !themed, "programmatic move, resize and theme refresh invalidate held input");
    Check(!names && !keys && !titles && !cancelled && !transferred && !reacquired && !refocused, "transient or cancelled presses never close the window");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && close->GetToolTip()==L"Updated",
          "release restores latest command");

    Window layered(parent.handle);
    layered.Set(LR"(<Window caption="0,0,0,46"><VerticalLayout>
      <Container name="title_layout" height="38">
       <Label text="Original title" width="100" /><Control />
       <HorizontalLayout inset="8,7,8,7"><Control />
        <Button name="minbtn" width="24" height="24" /><Button name="closebtn" width="24" height="24" />
       </HorizontalLayout>
      </Container><VerticalLayout /></VerticalLayout></Window>)");
    auto* header = layered.Find(L"title_layout");
    auto* actions = dynamic_cast<LayerActions*>(layered.Row());
    auto* button = layered.Key(Close);
    Check(actions && actions->Caption() && button && layered.Valid(), "layer shares caption row");
    auto held = [&](auto change) {
        auto rc = button->GetPos();
        const auto pt = MAKELPARAM((rc.left+rc.right)/2,(rc.top+rc.bottom)/2);
        SendMessage(layered.handle, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        change();
        SendMessage(layered.handle, WM_LBUTTONUP, 0, pt);
    };
    held([&] { header->SetName(L"toolbar"); header->SetName(L"title_layout"); });
    held([&] { actions->Caption()->SetShortcut(L'S'); actions->Caption()->SetShortcut(0); });
    Check(layered.events.empty(), "layer and visible label round trips cancel presses");
    auto* text = actions->Caption();
    text->SetVisible(false);
    layered.Paint();
    Check(layered.Key(Close)==button && !actions->Caption(), "hidden caption returned to original box");
    held([&] { header->SetName(L"toolbar"); header->SetName(L"title_layout"); });
    held([&] { text->SetShortcut(L'S'); text->SetShortcut(0); });
    Check(layered.events.empty(), "hidden label and layer round trips cancel presses");
    held([] {});
    Check(layered.events.size()==1 && layered.lastSender==layered.Find(L"closebtn"),
          "fresh layer click reaches original sender");
    return 0;
}

static int CheckForeground() {
    const auto* xml = LR"(<Window caption="0,0,-1,48"><Container>
      <VerticalLayout inset="1,1,1,0"><Control name="art" width="310" height="246" /></VerticalLayout>
      <VerticalLayout childalign="center"><Control height="110" />
        <Container width="110" height="110"><Control name="animation" /></Container>
      </VerticalLayout>
      <VerticalLayout name="front" childalign="center">
        <HorizontalLayout height="48" inset="10,8,10,0">
          <Control width="24" height="24" />
          <Label name="sys_title" height="24" padding="6,0,0,0" text="Status" />
          <Control />
          <Button name="sysminbutton" width="36" height="24" />
          <Button name="sysclosebutton" width="36" height="24" />
        </HorizontalLayout>
        <TabLayout name="status" height="48"><Label text="Ready" /><Label text="Done" /></TabLayout>
        <Edit name="details" width="262" height="94" text="kept" />
        <TabLayout name="footer" height="72">
          <HorizontalLayout><Button name="later" width="80" height="28" /></HorizontalLayout>
        </TabLayout>
      </VerticalLayout>
    </Container></Window>)";
    Window reference;
    reference.adapter.reset();
    reference.Set(xml);
    Window host(reference.handle);
    host.Set(xml);
    auto unchanged = [&] {
        for (auto* name : {L"art", L"animation", L"status", L"details", L"footer", L"later"}) {
            auto a = host.Find(name)->GetPos(), b = reference.Find(name)->GetPos();
            if (!EqualRect(&a, &b)) return false;
        }
        return true;
    };
    auto hit = [&](CControlUI* item) {
        auto b = item->GetPos();
        return host.manager.FindControl(POINT{(b.left+b.right)/2,(b.top+b.bottom)/2}) == item;
    };
    auto* red = host.Key(Close);
    auto* close = host.Find(L"sysclosebutton");
    auto* minimize = host.Find(L"sysminbutton");
    auto* row = static_cast<ComponentTitle*>(host.Row());
    auto* front = static_cast<CVerticalLayoutUI*>(host.Find(L"front"));
    auto* root = static_cast<CContainerUI*>(host.manager.GetRoot());
    auto* tabs = static_cast<CTabLayoutUI*>(host.Find(L"status"));
    Check(host.firstValid && host.Valid() && red->GetPos().left == root->GetPos().left &&
          !host.Key(Maximize) && !host.Key(Restore) && unchanged(), "front title first paint, original centered body and effects");
    Check(hit(red) && hit(host.Key(Minimize)) && host.Key(Minimize)->Activate() && host.lastSender == minimize &&
          red->Activate() && host.lastSender == close && host.events.size() == 2, "both hits use original command senders");
    Check(tabs->SelectItem(1) && host.Find(L"later")->Activate() && host.lastSender == host.Find(L"later"),
          "status tab and footer command independent");
    for (auto* w : {&reference,&host}) {
        SetWindowLongPtr(w->handle, GWL_EXSTYLE, WS_EX_LAYOUTRTL);
        w->Find(L"animation")->SetVisible(false);
        w->Paint();
    }
    row->SetInset(RECT{18,8,16,0});
    host.Paint();
    Check(host.Valid() && host.Key(Close) == red && hit(red) && red->GetPos().right == root->GetPos().right &&
          unchanged() && tabs->GetCurSel() == 1 && host.Find(L"details")->GetText() == L"kept",
          "mirrored foreground after changing skin and background");
    auto* cover = new CVerticalLayoutUI;
    Check(root->Add(cover) && !red->Activate(), "new front layer blocks stale click before paint");
    host.Paint();
    Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible() && minimize->IsEnabled() &&
          minimize->IsVisible() && row->GetInset().right == 16, "ambiguous layers restore both original buttons");
    root->Remove(cover);
    host.Paint();
    Check(host.Valid() && hit(host.Key(Close)) && unchanged(), "removing overlay resumes original row");
    front->SetFixedWidth(300);
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && minimize->IsVisible(), "constrained front column cannot claim title");
    front->SetFixedWidth(0);
    host.Paint();
    Check(host.Valid() && unchanged(), "full width resumes without changing input");
    minimize->SetName(L"later_action");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && minimize->IsEnabled() && minimize->Activate() &&
          host.lastSender == minimize, "reassigned business action stays with the host");
    minimize->SetName(L"sysminbutton");
    host.Paint();
    Check(host.Valid() && hit(host.Key(Minimize)), "original command pair resumes");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible() && minimize->IsEnabled() &&
          minimize->IsVisible() && row->GetInset().right == 16 && unchanged(), "release restores current skin and both commands");
    return 0;
}

static int CheckPanes() {
    const wchar_t* xml = LR"(<Window caption="0,0,-1,48"><HorizontalLayout>
      <HorizontalLayout name="splitter" width="240" sepwidth="5" sepimm="true" minwidth="144" maxwidth="264">
        <VerticalLayout>
          <HorizontalLayout name="text" height="50" inset="24,0,10,0" childvalign="vcenter">
            <Control width="24" height="24" />
            <Label name="sys_title" height="24" padding="6,0,0,0" text="Settings" />
          </HorizontalLayout>
          <VerticalLayout name="navigation" inset="22,0,8,0"><Option name="option" height="40" /></VerticalLayout>
        </VerticalLayout>
        <Control width="2" mouse="false" />
        <VerticalLayout width="1" mouse="false"><Control width="1" mouse="false" /></VerticalLayout>
      </HorizontalLayout>
      <VerticalLayout name="page" inset="0,0,1,0">
        <HorizontalLayout name="commands" height="48" inset="24,0,10,0" childvalign="vcenter">
          <Control />
          <Button name="btn_sys_menu" width="36" height="24" />
          <Button name="btn_sys_min" width="36" height="24" />
          <Button name="btn_sys_max" width="36" height="24" />
          <Button name="btn_sys_restore" width="36" height="24" visible="false" />
          <Button name="btn_sys_close" width="36" height="24" />
        </HorizontalLayout>
        <TabLayout name="body" inset="32,0,0,20">
          <VerticalLayout><Edit name="query" text="kept" /></VerticalLayout>
          <VerticalLayout><Button name="inspect" height="40" /></VerticalLayout>
        </TabLayout>
      </VerticalLayout>
    </HorizontalLayout></Window>)";
    Window reference;
    reference.adapter.reset();
    reference.Set(xml);
    Window host(reference.handle);
    host.Set(xml);
    auto unchanged = [&] {
        for (auto* name : {L"splitter", L"navigation", L"option", L"body", L"query"}) {
            auto a = host.Find(name)->GetPos(), b = reference.Find(name)->GetPos();
            if (!EqualRect(&a, &b)) return false;
        }
        return true;
    };
    auto edge = [&] {
        if (!host.Valid()) return false;
        auto bounds = host.manager.GetRoot()->GetPos(), red = host.Key(Close)->GetPos();
        return GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL ?
            red.right == bounds.right : red.left == bounds.left;
    };
    auto hit = [&](CControlUI* item) {
        auto b = item->GetPos();
        return host.manager.FindControl(POINT{(b.left+b.right)/2,(b.top+b.bottom)/2}) == item;
    };
    auto* red = host.Key(Close);
    auto* menu = host.Find(L"btn_sys_menu");
    auto* close = host.Find(L"btn_sys_close");
    Check(host.firstValid && edge() && unchanged(), "owned two-pane first paint, physical left and original body");
    Check(hit(red) && hit(menu) && menu->Activate() && host.lastSender == menu &&
          red->Activate() && host.lastSender == close && host.events.size() == 2, "separate menu and close hits and senders");
    Check(host.Key(Minimize)->Activate() && host.lastSender == host.Find(L"btn_sys_min") &&
          host.Key(Maximize)->Activate() && host.lastSender == host.Find(L"btn_sys_max"), "minimize and maximize commands");
    host.Find(L"btn_sys_max")->SetVisible(false);
    host.Find(L"btn_sys_restore")->SetVisible(true);
    host.Paint();
    Check(edge() && host.Key(Close) == red && !host.Key(Maximize)->IsVisible() &&
          host.Key(Restore)->Activate() && host.lastSender == host.Find(L"btn_sys_restore"), "restore in the green slot");
    for (auto* window : {&reference, &host}) {
        auto* split = static_cast<CHorizontalLayoutUI*>(window->Find(L"splitter"));
        TEventUI ev{};
        ev.ptMouse = {split->GetPos().right-1,split->GetPos().bottom/2};
        ev.Type = UIEVENT_BUTTONDOWN; split->DoEvent(ev);
        ev.ptMouse.x -= 110;
        ev.Type = UIEVENT_MOUSEMOVE; split->DoEvent(ev);
        ev.Type = UIEVENT_BUTTONUP; split->DoEvent(ev);
        window->Paint();
    }
    Check(edge() && unchanged() && host.Find(L"splitter")->GetWidth() == 144 && hit(red) &&
          host.Key(Close) == red, "original divider drag reaches its minimum without moving body controls");
    auto* text = static_cast<PaneTitle*>(host.Find(L"text"));
    text->SetInset(RECT{16,0,80,0});
    Check(!red->Activate(), "insufficient sidebar space blocks stale click before paint");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && unchanged(), "narrow sidebar restores native group");
    text->SetInset(RECT{16,0,12,0});
    host.Paint();
    red = host.Key(Close);
    Check(edge() && unchanged(), "compatible skin resumes in the sidebar");
    for (auto* window : {&reference,&host}) {
        static_cast<CVerticalLayoutUI*>(window->Find(L"page"))->SetInset(RECT{0,0,7,0});
        SetWindowLongPtr(window->handle,GWL_EXSTYLE,WS_EX_LAYOUTRTL);
        window->Paint();
    }
    Check(edge() && host.Key(Close) == red && unchanged() && hit(menu) && hit(red) && text->GetInset().left == 16 &&
          host.Find(L"query")->GetText() == L"kept", "mirror selects command pane and preserves body inset and edit");
    auto* tabs = static_cast<CTabLayoutUI*>(host.Find(L"body"));
    Check(tabs->SelectItem(1) && host.Find(L"inspect")->Activate() && host.lastSender == host.Find(L"inspect") &&
          host.Find(L"option")->Activate() && host.lastSender == host.Find(L"option"), "tab page and sidebar actions stay independent");
    auto* label = host.Find(L"sys_title");
    auto before = host.events.size();
    auto bounds = red->GetPos();
    const auto mouse = MAKELPARAM((bounds.left+bounds.right)/2,(bounds.top+bounds.bottom)/2);
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, mouse);
    label->SetName(L"other");
    label->SetName(L"sys_title");
    SendMessage(host.handle, WM_LBUTTONUP, 0, mouse);
    host.Paint();
    Check(host.events.size() == before && edge() && host.Key(Close) == red, "transient rename in opposite pane cancels press");
    label->SetName(L"other");
    Check(!host.Key(Close)->Activate(), "changed sidebar role blocks action in opposite pane");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && tabs->GetCurSel() == 1,
          "ambiguous pane restores commands without switching tabs");
    label->SetName(L"sys_title");
    host.Paint();
    Check(edge() && host.Key(Close)->Activate() && host.lastSender == close, "same title restored after role change");
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,0);
    host.Paint();
    auto* moved = host.Key(Close);
    Check(edge() && hit(moved) && static_cast<InsetPage*>(host.Find(L"page"))->GetInset().right == 7 &&
          host.Find(L"btn_sys_restore") == host.Key(Restore)->Source(), "return to text pane restores current page inset");
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,WS_EX_LAYOUTRTL);
    host.Paint();
    Check(edge() && moved == host.Key(Close) && moved->Activate() && host.lastSender == close,
          "repeated mirror keeps the same controls and sender");
    host.Set(xml);
    Check(edge() && host.Key(Close)->Activate() && host.lastSender == host.Find(L"btn_sys_close"),
          "complete mirrored skin replacement uses the new sender");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && host.Find(L"btn_sys_close")->IsVisible() && host.Find(L"btn_sys_close")->IsEnabled() &&
          static_cast<CVerticalLayoutUI*>(host.Find(L"page"))->GetInset().right == 1 &&
          static_cast<CHorizontalLayoutUI*>(host.Find(L"commands"))->GetInset().right == 10, "detach restores both insets and controls");
    return 0;
}

static int CheckNavigation() {
    const wchar_t* xml = LR"(<Window caption="0,0,-1,48"><VerticalLayout>
      <VerticalLayout name="page" inset="16,0,16,0">
        <HorizontalLayout height="48" childvalign="vcenter">
          <Option name="one" width="144" height="40" group="view" bindtab="views" selected="true" />
          <Option name="two" width="144" height="40" group="view" bindtab="views" />
          <Option name="three" width="144" height="40" group="view" bindtab="views" />
          <HorizontalLayout childvalign="vcenter">
            <Control />
            <Button name="include" width="64" height="28" />
            <Button name="btn_win_min" width="36" height="24" />
            <Button name="btn_win_max" width="36" height="24" />
            <Button name="btn_win_restore" width="36" height="24" visible="false" />
            <Button name="btn_win_close" width="36" height="24" />
          </HorizontalLayout>
        </HorizontalLayout>
        <TabLayout name="views">
          <VerticalLayout><Edit name="query" text="kept" /></VerticalLayout>
          <VerticalLayout><Button name="inspect" height="30" /></VerticalLayout>
          <VerticalLayout><Control /></VerticalLayout>
        </TabLayout>
      </VerticalLayout>
    </VerticalLayout></Window>)";
    Window reference;
    reference.adapter.reset();
    reference.Set(xml);
    Window host(reference.handle);
    host.Set(xml);
    auto* page = dynamic_cast<InsetPage*>(host.Find(L"page"));
    auto* tabs = dynamic_cast<CTabLayoutUI*>(host.Find(L"views"));
    auto* option = dynamic_cast<COptionUI*>(host.Find(L"two"));
    auto* action = host.Find(L"include");
    auto* close = host.Find(L"btn_win_close");
    auto* red = host.Key(Close);
    auto same = [&](LPCTSTR name) {
        auto a = host.Find(name)->GetPos(), b = reference.Find(name)->GetPos();
        return EqualRect(&a, &b) != FALSE;
    };
    Check(page && tabs && host.firstValid && host.Valid() && red && red->GetPos().left == page->GetPos().left &&
          same(L"views") && same(L"query"), "owned navigation first paint and unchanged page");
    auto hit = [&](CControlUI* control) {
        const auto bounds = control->GetPos();
        return host.manager.FindControl(POINT{(bounds.left + bounds.right)/2, (bounds.top + bounds.bottom)/2});
    };
    Check(hit(red) == red && hit(action) == action && hit(option) == option,
          "native hit targets for lamp, action and navigation");
    Check(host.Key(Minimize) && host.Key(Minimize)->Activate() && host.lastSender == host.Find(L"btn_win_min") &&
          host.Key(Maximize) && host.Key(Maximize)->Activate() && host.lastSender == host.Find(L"btn_win_max"),
          "original minimize and maximize senders");
    host.Find(L"btn_win_max")->SetVisible(false);
    host.Find(L"btn_win_restore")->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Key(Close) == red && !host.Key(Maximize)->IsVisible() &&
          host.Key(Restore)->Activate() && host.lastSender == host.Find(L"btn_win_restore"),
          "restore replaces maximize in original group");
    Check(option && option->Activate() && option->IsSelected() && host.lastSender == option &&
          action->Activate() && host.lastSender == action && host.events.size() == 5, "option and action stay independent");
    Check(tabs->GetCurSel() == 1 && reference.Find(L"two")->Activate() &&
          static_cast<CTabLayoutUI*>(reference.Find(L"views"))->GetCurSel() == 1, "original selection handler changes page");
    for (auto* h : {&host,&reference}) {
        static_cast<CVerticalLayoutUI*>(h->Find(L"page"))->SetInset(RECT{24,0,12,0});
        SetWindowLongPtr(h->handle, GWL_EXSTYLE, GetWindowLongPtr(h->handle,GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
        h->Paint();
    }
    Check(host.Valid() && host.Key(Close) == red && red->GetPos().right == page->GetPos().right &&
          same(L"views") && same(L"inspect") && option->IsSelected() && tabs->GetCurSel() == 1 &&
          host.Find(L"inspect")->Activate() && host.lastSender == host.Find(L"inspect") &&
          red->Activate() && host.lastSender == close, "mirror, new skin and selected page preserve actions");
    const auto before = host.events.size();
    const auto rect = red->GetPos();
    const auto mouse = MAKELPARAM((rect.left + rect.right)/2, (rect.top + rect.bottom)/2);
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, mouse);
    option->SetGroup(L"other");
    option->SetGroup(L"view");
    SendMessage(host.handle, WM_LBUTTONUP, 0, mouse);
    host.Paint();
    Check(host.events.size() == before && host.Key(Close) == red && host.Valid(),
          "group changed back during press cancels close");
    option->SetGroup(L"other");
    Check(!red->Activate(), "pending option group conflict blocks old close");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && same(L"views"),
          "different option group restores commands");
    option->SetGroup(L"view");
    host.Paint();
    Check(host.Valid() && same(L"views"), "same group resumes title");
    option->SetAttribute(L"bindtab", L"unrelated");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && same(L"views"), "different page binding restores commands");
    option->SetAttribute(L"bindtab", L"views");
    host.Paint();
    Check(host.Valid() && same(L"views"), "same tab binding resumes title");
    tabs->SetName(L"renamed");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && tabs->GetCurSel() == 1, "body rename restores commands");
    tabs->SetName(L"views");
    host.Paint();
    Check(host.Valid() && same(L"views") && host.Find(L"query")->GetText() == L"kept",
          "restored body name keeps original edit");
    tabs->SetPadding(RECT{0,0,8,0});
    Check(!host.Key(Close)->Activate(), "pending tab layout conflict blocks old close");
    host.Paint();
    Check(!host.Key(Close) && close->IsEnabled() && page->GetInset().right == 12 &&
          tabs->GetPadding().right == 8, "local tab column restores latest skin");
    tabs->SetPadding(RECT{});
    host.Paint();
    Check(host.Valid() && same(L"views"), "restored full width title");
    SetWindowPos(host.handle, nullptr, 0,0,520,350,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled(), "narrow window leaves original layout");
    SetWindowPos(host.handle, nullptr, 0,0,980,350,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    host.Paint();
    Check(host.Valid() && same(L"views") && same(L"inspect"), "wide window recovers and preserves page");
    host.Set(xml);
    Check(host.Valid() && host.Key(Close)->Activate() && host.lastSender == host.Find(L"btn_win_close") &&
          host.Find(L"query")->GetText() == L"kept", "whole skin replacement binds current sources");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && host.Find(L"btn_win_close")->Activate() &&
          host.lastSender == host.Find(L"btn_win_close") && host.Find(L"views")->GetPadding().right == 0 &&
          static_cast<CVerticalLayoutUI*>(host.Find(L"page"))->GetInset().right == 16, "release restores page and commands");
    return 0;
}

static int CheckInsetComponent() {
    constexpr auto xml = LR"(<Window caption="0,0,-1,48"><VerticalLayout inset="24,0,12,0">
      <HorizontalLayout height="48" childvalign="vcenter">
       <Label name="sys_title" height="24" padding="6,0,0,0" text="Search" /><Control />
       <Button name="btn_sys_max" width="36" height="24" />
       <Button name="btn_sys_restore" width="36" height="24" visible="false" />
       <Button name="btn_sys_close" width="36" height="24" />
      </HorizontalLayout>
      <VerticalLayout name="body" inset="12,16,20,0" childpadding="16">
       <HorizontalLayout height="32"><Edit name="query" text="kept" /><Button name="search" width="64" /></HorizontalLayout>
       <Control />
      </VerticalLayout>
    </VerticalLayout></Window>)";
    Window reference;
    reference.adapter.reset();
    reference.Set(xml);
    Window host(reference.handle);
    host.Set(xml);
    auto* page = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
    auto* baseline = dynamic_cast<CVerticalLayoutUI*>(reference.manager.GetRoot());
    auto* close = host.Find(L"btn_sys_close");
    auto* zoom = host.Find(L"btn_sys_max");
    auto* restore = host.Find(L"btn_sys_restore");
    auto* search = host.Find(L"search");
    auto* red = host.Key(Close);
    auto sameBody = [&]() {
        for (auto name : {L"body", L"query", L"search"}) {
            auto a = host.Find(name)->GetPos(), b = reference.Find(name)->GetPos();
            if (!EqualRect(&a, &b)) return false;
        }
        return host.Find(L"query")->GetText() == L"kept";
    };
    Check(host.firstValid && host.Valid() && red->GetPos().left == page->GetPos().left &&
          !host.Key(Minimize) && sameBody(), "owned first paint at edge, unchanged body and input");
    Check(host.Key(Maximize) && host.Key(Maximize)->Activate() && host.lastSender == zoom,
          "original maximize sender");
    zoom->SetVisible(false);
    restore->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && !host.Key(Maximize)->IsVisible() &&
          host.Key(Restore)->Activate() && host.lastSender==restore && sameBody(), "restore replaces maximize in place");
    for (auto* p : {page,baseline}) p->SetInset(RECT{32,0,18,4});
    host.Paint();
    reference.Paint();
    Check(host.Valid() && host.Key(Close)==red && sameBody() &&
          search->Activate() && host.lastSender==search, "live skin spacing and independent search action");
    for (auto* h : {&host,&reference}) {
        SetWindowLongPtr(h->handle, GWL_EXSTYLE, GetWindowLongPtr(h->handle,GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
        h->Paint();
    }
    Check(host.Valid() && host.Key(Close)==red && red->GetPos().right==page->GetPos().right &&
          sameBody() && red->Activate() && host.lastSender==close, "mirror keeps physical left and body geometry");
    auto* title = host.Row();
    Check(page->RemoveAt(0,true) && page->GetInset().right==18 && !red->Activate() &&
          page->AddAt(title,0) && !red->Activate(), "detached and pending title cannot fire");
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && sameBody() && red->GetPos().right==page->GetPos().right &&
          red->Activate() && host.lastSender==close, "same title reinserted before repaint retains lights");
    auto* body = host.Find(L"body");
    body->SetPadding(RECT{4,0,8,0});
    Check(!red->Activate(), "pending body change blocks stale command");
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && page->GetInset().right==18 &&
          body->GetPadding().right==8, "conflicting padding restores latest skin");
    body->SetPadding(RECT{});
    host.Paint();
    Check(host.Valid() && sameBody(), "resume after clearing conflicting padding");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() && !zoom->IsVisible() &&
          restore->IsVisible() && sameBody() && !body->GetPadding().right && page->GetInset().right==18,
          "detach restores latest command state and original margins");
    return 0;
}

static int CheckCompactComponent() {
    Window owner;
    owner.Set(LR"(<Window caption="0,0,-1,48"><VerticalLayout>
        <HorizontalLayout height="48" inset="24,12,12,12">
         <Control width="24" height="24" /><Label height="24" text="Title" /><Control />
         <Button name="btn_sys_close" width="36" height="24" />
        </HorizontalLayout><VerticalLayout><Button name="accept" height="28" /></VerticalLayout>
        </VerticalLayout></Window>)");
    auto* row = owner.Row();
    auto* close = owner.Find(L"btn_sys_close");
    auto* action = owner.Find(L"accept");
    Check(owner.firstValid && owner.Valid() && row->GetCount()==5 && !row->GetInset().left &&
          owner.Key(Close)->Activate() && owner.lastSender==close &&
          action->Activate() && owner.lastSender==action, "anonymous title first paint and separate body command");
    auto* label = row->GetItemAt(2);
    label->SetName(L"other");
    UpdateWindow(owner.handle);
    Check(!owner.Key(Close) && close->IsVisible() && close->IsEnabled() && row->GetInset().left==24,
          "unrecognized label restores original controls");
    label->SetName(L"");
    UpdateWindow(owner.handle);
    Check(owner.Valid(), "anonymous label restored");
    Window child(owner.handle, WS_EX_LAYOUTRTL);
    child.Set(LR"(<Window caption="0,0,-1,48"><VerticalLayout>
        <HorizontalLayout height="48" inset="24,0,12,0">
         <Label name="sys_title" height="24" padding="6,0,0,0" /><Control />
         <Button name="btn_sys_close" width="36" height="24" />
        </HorizontalLayout><VerticalLayout /></VerticalLayout></Window>)");
    Check(child.firstValid && child.Valid() && child.Row()->GetCount()==4 &&
          child.Key(Close)->GetPos().right==child.manager.GetRoot()->GetPos().right &&
          child.Key(Close)->Activate() && child.lastSender==child.Find(L"btn_sys_close") &&
          owner.Valid(), "mirrored text-only child keeps independent close");
    child.Set(LR"(<Window caption="0,0,-1,48"><Container><VerticalLayout>
        <HorizontalLayout height="48" inset="16,12,12,12">
         <Control width="24" height="24" /><Label name="sys_title" height="24" /><Control />
         <Button name="sysclosebutton" width="36" visible="false" />
        </HorizontalLayout><VerticalLayout /></VerticalLayout></Container></Window>)");
    auto* wrap = dynamic_cast<CContainerUI*>(child.manager.GetRoot());
    auto* source = child.Find(L"sysclosebutton");
    Check(!child.Key(Close) && !source->IsVisible(), "hidden close in replacement skin remains hidden");
    source->SetVisible(true);
    UpdateWindow(child.handle);
    Check(child.Valid() && child.Key(Close)->GetPos().right==wrap->GetPos().right &&
          child.Key(Close)->Activate() && child.lastSender==source, "container fills mirrored edge when close appears");
    auto* overlay = new CControlUI;
    auto* old = child.Key(Close);
    Check(wrap->Add(overlay) && !old->Activate(), "pending overlap cancels old button");
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && source->IsVisible() && source->IsEnabled(), "second layer restores system controls");
    wrap->Remove(overlay);
    UpdateWindow(child.handle);
    Check(child.Valid(), "single layer restored");
    child.adapter.reset();
    UpdateWindow(child.handle);
    Check(source->IsVisible() && source->IsEnabled() && child.Row()->GetInset().right==12 &&
          owner.Valid(), "detach restores skin and leaves owner active");
    return 0;
}

static int CheckShadedTitle() {
    // Expand the skin dialect's abbreviated padding to four sides for
    // upstream DuiLib. All positions here belong to original fixture data.
    const auto skin = LR"(<Window size="718,538" bktrans="true"><VerticalLayout>
      <VerticalLayout name="page" padding="39,27,39,51">
        <HorizontalLayout name="titlebar" height="40">
          <HorizontalLayout padding="0,18,0,0" />
          <HorizontalLayout name="actions" padding="0,18,0,0" width="63">
            <Button name="minbtn" padding="18,0,0,0" width="8" height="8" />
            <Button name="closebtn" padding="12,0,0,0" width="8" height="8" />
          </HorizontalLayout>
        </HorizontalLayout>
        <VerticalLayout name="start"><Button name="path" height="32" /></VerticalLayout>
        <VerticalLayout name="progress" visible="false"><Button name="cancel" height="32" /></VerticalLayout>
        <HorizontalLayout float="true" name="cover" pos="0,0,640,400" width="640" height="400" visible="false" />
      </VerticalLayout></VerticalLayout></Window>)";
    Window owner;
    owner.Set(skin,nullptr,true);
    Window host(owner.handle,0,L"closebtn",L"minbtn");
    host.Set(skin,nullptr,true);
    auto* page=host.Find(L"page");
    auto* close=host.Find(L"closebtn");
    auto* minimize=host.Find(L"minbtn");
    auto* red=host.Key(Close);
    auto* yellow=host.Key(Minimize);
    auto* shade=host.Find(L"cover");
    Check(!owner.Key(Close) && owner.Find(L"closebtn")->IsVisible() && owner.Find(L"minbtn")->IsEnabled(),
          "captionless shadow needs both host declarations");
    Check(host.firstValid && host.Valid() && yellow && red->GetPos().left==page->GetPos().left &&
          red->GetPos().right==yellow->GetPos().left && host.Find(L"actions")->GetWidth()==0 &&
          page->GetPadding().left==39, "lights start at content edge inside original shadow on first paint");
    const auto original=owner.Find(L"closebtn")->GetPos();
    POINT oldPoint{(original.left+original.right)/2,(original.top+original.bottom)/2};
    Check(host.manager.FindControl(oldPoint)!=close && yellow->Activate() && host.lastSender==minimize &&
          host.Find(L"path")->Activate() && host.lastSender==host.Find(L"path"), "old hit gone, minimize and path retain senders");
    auto rc=red->GetPos();
    auto pt=MAKELPARAM((rc.left+rc.right)/2,(rc.top+rc.bottom)/2);
    SendMessage(host.handle,WM_LBUTTONDOWN,MK_LBUTTON,pt);
    Check(GetCapture()==host.handle, "red pressed before modal change");
    shade->SetVisible(true);
    Check(!red->IsEnabled() && !yellow->IsEnabled() && !red->Activate() && !yellow->Activate(),
          "modal blocks cached commands before paint");
    shade->SetVisible(false);
    SendMessage(host.handle,WM_LBUTTONUP,0,pt);
    Check(GetCapture()!=host.handle && host.events.size()==2 && red->IsEnabled(),
          "temporary shade cancels press without a paint");
    shade->SetVisible(true);
    minimize->SetEnabled(false);
    host.Find(L"start")->SetVisible(false);
    host.Find(L"progress")->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && !close->IsVisible() && !minimize->IsVisible() &&
          !red->IsEnabled() && !yellow->IsEnabled(), "modal and page refresh never reveal original buttons");
    shade->SetVisible(false);
    host.Paint();
    Check(red->IsEnabled() && !yellow->IsEnabled() && !yellow->Activate() &&
          host.Find(L"cancel")->Activate() && host.lastSender==host.Find(L"cancel"),
          "uncover respects latest permissions and body cancel");
    minimize->SetEnabled(true);
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && red->GetPos().right==page->GetPos().right &&
          yellow->GetPos().right==red->GetPos().left && red->Activate() && host.lastSender==close,
          "mirror retains same two commands at physical left");
    page->SetFixedWidth(400);
    host.Paint();
    Check(!host.Key(Close) && close->IsVisible() && minimize->IsEnabled(), "partial panel returns original controls");
    page->SetFixedWidth(0);
    host.Paint();
    Check(host.Valid() && host.Key(Minimize)->Activate() && host.lastSender==minimize, "stretching page recovers");
    host.adapter.reset();
    host.Paint();
    Check(close->IsVisible() && close->IsEnabled() && minimize->IsVisible() && host.Find(L"actions")->GetWidth()==63 &&
          host.Find(L"progress")->IsVisible() && !host.Find(L"start")->IsVisible() && host.Find(L"cancel")->Activate(),
          "detach restores command group and retains selected page");
    return 0;
}

static int CheckVirtualTitle() {
    const auto skin = LR"(<Window size="900,600" caption="0,0,0,50">
      <VerticalLayout virtualwnd="primary"><VerticalLayout name="page"><HorizontalLayout height="41">
        <HorizontalLayout inset="10,3,0,0" width="250"><Button name="logo" width="26" height="26" />
          <Label width="107" height="14" padding="8,5,0,0" />
          <Button name="more" visible="false" width="32" height="21" padding="5,2,0,0" />
        </HorizontalLayout><Label name="title" visible="false" /><HorizontalLayout />
        <Button name="dismiss" width="14" height="14" padding="0,9,0,9" /><HorizontalLayout width="12" />
      </HorizontalLayout><Button name="help" height="32" /><Edit name="editor" text="kept" />
      </VerticalLayout></VerticalLayout></Window>)";
    Window owner;
    owner.Set(skin,nullptr,true);
    Window host(owner.handle,0,L"dismiss");
    host.Set(skin,nullptr,true);
    auto* source = host.Find(L"dismiss");
    auto* red = host.Key(Close);
    Check(!owner.Key(Close) && owner.Find(L"dismiss")->IsVisible(), "custom close requires declaration");
    Check(host.firstValid && host.Valid() && red->GetPos().left==host.manager.GetRoot()->GetPos().left &&
          host.Find(L"logo")->GetPos().left>=red->GetPos().right, "first red before business group");
    Check(red->Activate() && host.lastSender==source && host.lastVirtual==L"primary",
          "original sender and virtual window receive close");
    auto* more = host.Find(L"more");
    more->SetVisible(true);
    host.Find(L"title")->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Find(L"logo")->Activate() && more->Activate() && host.lastSender==more &&
          host.Find(L"help")->Activate() && host.events.size()==4, "both title actions and body survive refresh");
    source->SetVirtualWnd(L"secondary");
    Check(!red->Activate() && host.events.size()==4, "stale click cannot cross virtual windows");
    host.Paint();
    Check(!host.Key(Close) && source->IsVisible() && source->IsEnabled(), "different owner gets native button");
    source->SetVirtualWnd(L"");
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close)->GetPos().right==host.manager.GetRoot()->GetPos().right,
          "mirrored virtual title uses physical left");
    auto rect = host.Key(Close)->GetPos();
    auto pt = MAKELPARAM((rect.left+rect.right)/2, (rect.top+rect.bottom)/2);
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, pt);
    Check(GetCapture()==host.handle, "pressed before virtual owner change");
    host.manager.GetRoot()->SetVirtualWnd(L"switched");
    host.Paint();
    SendMessage(host.handle, WM_LBUTTONUP, 0, pt);
    Check(host.events.size()==4 && host.Key(Close)->Activate() && host.lastVirtual==L"switched",
          "route change cancels press but permits fresh click");
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, pt);
    source->SetVirtualWnd(L"temporary");
    source->SetVirtualWnd(L"");
    SendMessage(host.handle, WM_LBUTTONUP, 0, pt);
    Check(host.events.size()==5 && GetCapture()!=host.handle, "transient route change cancels release before paint");
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, pt);
    host.Find(L"help")->SetVirtualWnd(L"other");
    SendMessage(host.handle, WM_LBUTTONUP, 0, pt);
    Check(host.events.size()==6 && host.lastSender==source, "unrelated body route leaves title press intact");
    auto* page = host.Find(L"page");
    page->SetFixedWidth(480);
    host.Paint();
    Check(!host.Key(Close) && source->IsVisible(), "partial column returns command");
    page->SetFixedWidth(0);
    host.manager.GetRoot()->SetVirtualWnd(L"replacement");
    host.Paint();
    Check(host.Valid() && host.Key(Close)->Activate() && host.lastVirtual==L"replacement",
          "full page routes new close to current virtual window");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && source->IsVisible() && source->Activate() && host.lastSender==source &&
          more->IsVisible() && host.Find(L"editor")->GetText()==L"kept", "detach preserves business state");
    return 0;
}

static int CheckFloatingTitle() {
    // Only the original skin declares float geometry. The light is a normal row member.
    const auto skin = LR"(<Window size="750,500" caption="0,0,0,40"><VerticalLayout>
      <HorizontalLayout height="40">
       <Label name="title" text="Title" float="true" pos="10,10,250,30" />
       <HorizontalLayout />
       <Button name="close_btn" width="20" height="20" float="true" pos="722,8,742,28" userdata="3048" />
      </HorizontalLayout><TabLayout name="pages"><VerticalLayout><Button name="next" height="30" /></VerticalLayout>
       <VerticalLayout><Button name="finished_close" height="30" /></VerticalLayout>
      </TabLayout></VerticalLayout></Window>)";
    Window owner;
    owner.Set(skin, nullptr, true);
    Window host(owner.handle, 0, L"close_btn");
    host.Set(skin, nullptr, true);
    auto* red = host.Key(Close);
    auto* label = host.Find(L"title");
    auto* source = host.Find(L"close_btn");
    auto* tabs = static_cast<CTabLayoutUI*>(host.Find(L"pages"));
    Check(!owner.Key(Close) && owner.Find(L"title")->IsFloat() && owner.Find(L"close_btn")->IsVisible(),
          "no host declaration leaves floating controls alone");
    Check(host.firstValid && host.Valid() && !red->IsFloat() && !label->IsFloat() &&
          label->GetPos().left==red->GetPos().right && label->GetWidth()==240 &&
          label->GetHeight()==host.Row()->GetHeight(), "layout places floating caption after first red");
    const auto original = owner.Find(L"close_btn")->GetPos();
    POINT point{(original.left+original.right)/2,(original.top+original.bottom)/2};
    Check(host.manager.FindControl(point)!=source && red->Activate() && host.lastSender==source &&
          source->GetUserData()==L"3048", "old hit removed and original command metadata retained");
    Check(host.Find(L"next")->Activate() && tabs->SelectItem(1), "first page action and switch");
    host.Paint();
    auto* finish = host.Find(L"finished_close");
    Check(host.Valid() && host.Key(Close)==red && finish->Activate() && host.lastSender==finish,
          "page-local close remains independent");
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close)==red && !label->IsFloat() && red->Activate() && host.lastSender==source,
          "mirror moves the same red to physical left");
    label->SetFixedWidth(320);
    label->SetFixedHeight(24);
    source->SetVisible(false);
    host.Paint();
    Check(!host.Key(Close) && label->IsFloat() && label->GetFixedWidth()==320 && label->GetFixedHeight()==24 &&
          !source->IsVisible(), "hide hands back updated floating caption");
    source->SetVisible(true);
    host.Paint();
    Check(host.Valid() && !label->IsFloat(), "show rejoins flow");
    label->SetFloat(false);
    label->SetFixedWidth(350);
    source->SetEnabled(false);
    host.adapter.reset();
    host.Paint();
    Check(!label->IsFloat() && label->GetFixedWidth()==350 && label->GetFixedHeight()==24 &&
          source->IsVisible() && !source->IsEnabled() && source->IsFloat() &&
          tabs->GetCurSel()==1 && finish->Activate(), "detach preserves latest label mode, permissions and selected page");
    return 0;
}

static int CheckBannerTitle() {
    const auto skin = LR"(<Window size="560,360" caption="0,0,0,32"><HorizontalLayout inset="18,8,8,8" bordersize="1">
      <VerticalLayout width="182"><Control /><Container name="banner" width="182" height="318">
        <Button name="promo" /><Control mouse="false" /></Container><Control /></VerticalLayout>
      <VerticalLayout><HorizontalLayout height="32"><Control /><Button name="close_btn" width="32" height="32" />
      </HorizontalLayout><VerticalLayout inset="0,0,10,0"><Button name="next" height="30" /></VerticalLayout>
      </VerticalLayout></HorizontalLayout></Window>)";
    Window owner;
    owner.Set(skin, nullptr, true);
    Check(!owner.Key(Close) && owner.Find(L"close_btn")->IsVisible(), "undeclared custom command stays native");
    Window host(owner.handle, 0, L"close_btn");
    host.Set(skin, nullptr, true);
    auto* root = static_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
    auto* banner = host.Find(L"banner");
    auto* promo = host.Find(L"promo");
    auto* source = host.Find(L"close_btn");
    auto* gap = host.Row();
    Check(host.firstValid && host.Valid() && gap->GetParent()==root->GetItemAt(0) &&
          host.Key(Close)->GetPos().left==root->GetPos().left+root->GetInset().left,
          "first paint uses existing leading cell, not the middle column");
    auto fits = [&]() {
        auto* red = host.Key(Close);
        return red && red->GetHeight()==Light::ButtonWidth && red->GetPos().bottom<=banner->GetPos().top &&
            banner->GetHeight()==318 && banner->GetPos().bottom<=root->GetPos().bottom-root->GetInset().bottom;
    };
    Check(fits() && promo->Activate() && host.lastSender==promo && host.Find(L"next")->Activate(),
          "compact banner and body actions retained");
    auto pointer = [&](bool down) {
        const auto rc = host.Key(Close)->GetPos();
        SendMessage(host.handle, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0,
                    MAKELPARAM((rc.left+rc.right)/2,(rc.top+rc.bottom)/2));
    };
    const auto count = host.events.size();
    pointer(true); pointer(false);
    Check(host.events.size()==count+1 && host.lastSender==source, "cross-column original sender");
    source->SetVisible(false);
    host.Paint();
    Check(!host.Key(Close) && !gap->GetMinHeight() && !source->IsVisible() &&
          banner->GetPos().top==owner.Find(L"banner")->GetPos().top, "hidden command restores original banner space");
    source->SetVisible(true);
    host.Paint();
    Check(host.Valid() && fits(), "visible command reclaims gap");
    source->SetEnabled(false);
    host.Paint();
    Check(host.Valid() && !host.Key(Close)->Activate(), "disabled close respected");
    source->SetEnabled(true);
    auto* red = host.Key(Close);
    gap->SetName(L"action");
    Check(!red->Activate(), "repurposed gap blocks stale close before paint");
    host.Paint();
    Check(!host.Key(Close) && source->IsEnabled() && source->IsVisible(), "nonempty gap releases title");
    gap->SetName(L"");
    host.Paint();
    Check(host.Valid() && fits(), "gap restoration reacquires");
    pointer(true);
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid(), "mirror has live light after pressed handoff");
    pointer(false);
    Check(host.events.size()==count+1 && GetCapture()!=host.handle, "mirror cancels previous press and capture");
    Check(host.Valid() && host.Row()==source->GetParent() && !gap->GetCount() &&
          host.Key(Close)->GetPos().right==root->GetPos().right-root->GetInset().right &&
          host.Key(Close)->Activate() && host.lastSender==source, "mirror uses command row at physical left");
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && fits(), "return to leading slot");
    banner->SetFixedHeight(340);
    host.Paint();
    Check(!host.Key(Close) && source->IsVisible() && source->IsEnabled(), "short space never clips banner");
    banner->SetFixedHeight(318);
    host.Paint();
    Check(host.Valid() && fits(), "recover after size change");
    auto standard = std::wstring(skin);
    standard.replace(standard.find(L"560,360"),7,L"660,460");
    standard.replace(standard.find(L"close_btn"),9,L"closebtn");
    Window large;
    large.Set(standard.c_str(), nullptr, true);
    Check(large.firstValid && large.Valid() && large.Key(Close)->GetHeight()==Light::ButtonWidth &&
          large.Key(Close)->GetPos().top==large.Row()->GetPos().top &&
          large.Key(Close)->Activate() && large.lastSender==large.Find(L"closebtn"),
          "tall skin keeps standard red at top of stretch cell");
    large.Set(skin, nullptr, true);
    Check(!large.Key(Close) && large.Find(L"close_btn")->IsEnabled(), "new skin cannot inherit an undeclared command");
    large.Set(standard.c_str(), nullptr, true);
    Check(large.Valid() && large.Key(Close)->Activate() && large.lastSender==large.Find(L"closebtn"),
          "rebuilt skin forwards to its own close");
    host.adapter.reset();
    host.Paint();
    Check(!gap->GetCount() && !gap->GetMinHeight() && source->IsEnabled() && source->IsVisible() &&
          promo->Activate() && host.lastSender==promo && large.Valid(), "detach restores spacer and leaves peer alone");
    return 0;
}

static int CheckHeaderPages() {
    Window host;
    host.Set(LR"(<Window size="980,660" caption="0,0,0,50"><Container>
      <VerticalLayout><HorizontalLayout height="32" inset="0,5,0,0">
        <Label /><Button name="contact" visible="false" /><Button name="chat" visible="false" />
        <Button name="options" width="22" height="22" padding="6,0,0,0" />
        <Button name="minbtn" width="22" height="22" padding="6,0,0,0" />
        <Button name="maxbtn" width="22" height="22" visible="false" />
        <Button name="restorebtn" width="22" height="22" visible="false" />
        <Button name="closebtn" width="22" height="22" padding="6,0,0,0" /><Control width="7" />
      </HorizontalLayout><VerticalLayout /></VerticalLayout>
      <ChildLayout visible="false" /><ChildLayout visible="false" name="sheet" />
      </Container></Window>)", nullptr, true);
    auto* options = host.Find(L"options");
    auto* page = host.Find(L"sheet");
    Check(host.firstValid && host.Valid() && host.Key(Minimize) && !host.Key(Maximize)->IsVisible() &&
          options->Activate() && host.lastSender==options, "base title keeps options and declared capabilities");
    auto* red = host.Key(Close);
    const auto rc = red->GetPos();
    const auto hit = MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
    const auto before = host.events.size();
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, hit);
    page->SetVisible(true);
    page->SetVisible(false);
    SendMessage(host.handle, WM_LBUTTONUP, 0, hit);
    Check(host.events.size()==before, "transient page cancels press without intermediate paint");
    SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, hit);
    SendMessage(host.handle, WM_LBUTTONUP, 0, hit);
    Check(host.events.size()==before+1 && host.lastSender==red->Source(), "fresh click reaches base close once");
    page->SetVisible(true);
    Check(!red->Activate(), "visible child blocks base command before repaint");
    host.Paint();
    Check(!host.Key(Close) && host.Find(L"closebtn")->IsEnabled(), "child page releases covered title");
    page->SetVisible(false);
    host.Find(L"maxbtn")->SetVisible(true);
    host.Paint();
    Check(host.Valid() && host.Key(Maximize)->Activate(), "uncover adopts updated zoom command");
    host.Paint();
    Check(host.Key(Restore)->IsVisible() && host.Key(Restore)->Activate(), "restore uses original sender");

    Window guide(host.handle, WS_EX_LAYOUTRTL);
    guide.Set(LR"(<Window size="596,500" caption="0,0,30,30"><VerticalLayout width="596" height="500">
      <HorizontalLayout width="596" height="30">
        <Label name="icon" width="22" height="22" padding="15,5,0,0" />
        <Label name="version" width="400" padding="5,5,0,0" />
        <HorizontalLayout width="154"><Control /><Button name="CloseBtn" width="30" height="30" /></HorizontalLayout>
      </HorizontalLayout><VerticalLayout /></VerticalLayout></Window>)", nullptr, true);
    Check(guide.firstValid && guide.Valid() && guide.Key(Close)->Activate() &&
          guide.lastSender==guide.Find(L"CloseBtn"), "mirror fixed header routes original nested close");
    auto* tail = static_cast<CContainerUI*>(guide.Find(L"CloseBtn")->GetParent());
    auto* version = guide.Find(L"version");
    Check(!tail->GetFixedWidth() && version->GetFixedWidth()==400 && guide.Find(L"icon")->GetFixedWidth()==22,
          "only trailing spacer group flexes");
    version->SetFixedWidth(560);
    guide.Paint();
    Check(!guide.Key(Close) && tail->GetFixedWidth()==154 && guide.Find(L"CloseBtn")->IsVisible(),
          "no space restores fixed group");
    version->SetFixedWidth(400);
    SetWindowLongPtr(guide.handle,GWL_EXSTYLE,GetWindowLongPtr(guide.handle,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
    guide.Paint();
    Check(guide.Valid() && guide.Row()->GetItemAt(1)==guide.Find(L"icon"), "normal order retains both labels");
    tail->SetFixedWidth(145);
    guide.adapter.reset();
    guide.Paint();
    Check(tail->GetFixedWidth()==145 && guide.Find(L"CloseBtn")->IsEnabled(), "detach keeps current group width");
    return 0;
}

static int CheckLayer() {
    Window host;
    host.Set(LR"(<Window caption="0,0,0,46"><VerticalLayout>
      <Container name="title_layout" height="32">
       <Label text="Title" width="100" visible="false" /><Control />
       <HorizontalLayout inset="8,0,0,0"><Control />
        <Button name="minbtn" width="46" height="32" />
        <Button name="closebtn" width="46" height="32" />
       </HorizontalLayout>
      </Container><VerticalLayout><Button name="continue" height="22" /></VerticalLayout>
      </VerticalLayout></Window>)");
    auto* header = static_cast<CContainerUI*>(host.Find(L"title_layout"));
    auto* label = header->GetItemAt(0);
    auto* red = host.Key(Close);
    auto* yellow = host.Key(Minimize);
    auto* close = host.Find(L"closebtn");
    auto* minimize = host.Find(L"minbtn");
    auto* action = host.Find(L"continue");
    auto* row = host.Row();
    Check(host.firstValid && host.Valid() && row->GetCount()==5 && red && yellow &&
          red->GetPos().left==header->GetPos().left && yellow->GetPos().left==red->GetPos().right,
          "container command row first paint at physical left");
    auto rc=red->GetPos();
    Check(host.manager.FindControl(POINT{rc.left+1,(rc.top+rc.bottom)/2})==red &&
          red->Activate() && host.lastSender==close && yellow->Activate() && host.lastSender==minimize &&
          action->Activate() && host.lastSender==action, "hits use original senders and body remains active");
    label->SetVisible(true);
    Check(!red->Activate(), "visible sibling label blocks old click before paint");
    UpdateWindow(host.handle);
    Check(host.Valid() && host.Key(Close)==red && host.Key(Minimize)==yellow &&
          label->IsVisible() && label->GetParent()==row && label->GetPos().left==yellow->GetPos().right &&
          label->GetPos().right==header->GetPos().right && !row->GetInset().left,
          "original label fills the row after both existing lights");
    label->SetVisible(false);
    UpdateWindow(host.handle);
    Check(host.Valid() && host.Key(Close)==red && header->GetItemAt(0)==label &&
          label->GetParent()==header && label->GetFixedWidth()==100, "hide returns the label to its layer");
    row->SetInset(RECT{10,0,12,0});
    SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    UpdateWindow(host.handle);
    Check(host.Valid() && host.Key(Close)->GetPos().right==header->GetPos().right &&
          row->GetInset().left==10, "mirror retains new skin and leftmost hit target");
    auto* gap = row->GetItemAt(0);
    gap->SetName(L"operation");
    UpdateWindow(host.handle);
    Check(!host.Key(Close) && close->IsVisible(), "repurposed spacer restores row");
    gap->SetName(L"");
    UpdateWindow(host.handle);
    Check(host.Valid(), "plain spacer restores layout");
    host.adapter.reset();
    UpdateWindow(host.handle);
    Check(row->GetCount()==3 && row->GetInset().right==12 && close->IsEnabled() && minimize->IsEnabled() &&
          action->Activate() && host.lastSender==action, "detach restores latest skin and actions");
    Window child(host.handle, 0, L"close_btn", L"min_btn");
    child.Set(LR"(<Window caption="0,0,0,46"><VerticalLayout>
      <HorizontalLayout height="32"><Control /><Button name="min_btn" width="46" />
       <Button name="close_btn" width="46" /></HorizontalLayout><VerticalLayout />
      </VerticalLayout></Window>)");
    Check(child.firstValid && child.Valid() && child.Key(Minimize) &&
          child.Key(Minimize)->Activate() && child.lastSender==child.Find(L"min_btn") &&
          child.Key(Close)->Activate() && child.lastSender==child.Find(L"close_btn"),
          "direct row reuses host-confirmed command pair");
    const auto fixed = LR"(<Window size="290,210" caption="0,0,0,50"><VerticalLayout width="290" height="210" bordersize="1">
      <HorizontalLayout height="39" width="288" padding="1,1,0,0">
       <Label width="80" padding="20,0,0,0" text="Report" />
       <Button name="close_btn" padding="160,0,0,0" width="28" height="24" />
      </HorizontalLayout><VerticalLayout><Button name="close_btn" height="24" /></VerticalLayout>
      </VerticalLayout></Window>)";
    Window report(host.handle, 0, L"close_btn");
    report.Set(fixed, nullptr, true);
    Check(report.firstValid && report.Valid(), "fixed padded title owns first paint");
    auto* title = report.Row();
    auto* caption = title->GetItemAt(1);
    auto* source = report.Key(Close)->Source();
    auto* body = static_cast<CContainerUI*>(title->GetParent())->GetItemAt(1);
    auto* other = static_cast<CContainerUI*>(body)->GetItemAt(0);
    Check(!title->GetPadding().left && !title->GetFixedWidth() && !caption->GetFixedWidth() &&
          other->Activate() && report.lastSender==other, "stretch label and preserve same-name body action");
    source->SetEnabled(false);
    report.Paint();
    Check(report.Valid() && !report.Key(Close)->Activate(), "disabled close remains unavailable");
    source->SetEnabled(true);
    caption->SetFixedWidth(95);
    SetWindowLongPtr(report.handle,GWL_EXSTYLE,GetWindowLongPtr(report.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    report.Paint();
    Check(report.Valid() && report.Key(Close)->Activate() && report.lastSender==source, "mirror forwards original close");
    title->SetFixedWidth(200);
    report.Paint();
    Check(!report.Key(Close) && source->IsEnabled() && source->IsVisible() &&
          caption->GetFixedWidth()==95 && title->GetPadding().left==1, "partial row releases latest skin");
    title->SetFixedWidth(288);
    report.Paint();
    Check(report.Valid(), "full title reacquires");
    report.adapter.reset();
    report.Paint();
    Check(title->GetCount()==2 && title->GetFixedWidth()==288 && caption->GetFixedWidth()==95 &&
          source->IsVisible() && source->IsEnabled(), "padded title detach");
    Window undeclared(host.handle);
    undeclared.Set(fixed, nullptr, true);
    Check(!undeclared.Key(Close) && undeclared.Find(L"close_btn")->IsVisible(), "custom close requires declaration");
    return 0;
}

static int CheckVisibleLayer() {
    Window owner;
    Window child(owner.handle, WS_EX_LAYOUTRTL);
    const auto skin = LR"(<Window caption="0,0,0,46"><VerticalLayout>
      <Container name="title_layout" height="38">
       <Label text="Original title" width="100" textpadding="12,0,0,0" /><Control />
       <HorizontalLayout inset="8,7,8,7"><Control />
        <Button name="minbtn" width="24" height="24" />
        <Button name="closebtn" width="24" height="24" />
       </HorizontalLayout>
      </Container><VerticalLayout><Button name="next" height="24" /></VerticalLayout>
      </VerticalLayout></Window>)";
    child.Set(skin);
    auto* header = static_cast<CContainerUI*>(child.Find(L"title_layout"));
    auto* row = dynamic_cast<LayerActions*>(child.Row());
    auto* label = row ? row->Caption() : nullptr;
    auto* red = child.Key(Close);
    auto* yellow = child.Key(Minimize);
    Check(child.firstValid && child.Valid() && row && label && yellow &&
          label->GetParent()==row && row->GetItemAt(0)==label &&
          red->GetPos().right==header->GetPos().right && label->GetPos().right==yellow->GetPos().left &&
          label->GetWidth()>100 && label->GetTextPadding().left==12,
          "owned visible title fills original row on mirrored first paint");
    auto* spacer = header->GetItemAt(0);
    auto* action = child.Find(L"next");
    auto* close = child.Find(L"closebtn");
    auto* minimize = child.Find(L"minbtn");
    auto rc=red->GetPos();
    Check(child.manager.FindControl(POINT{rc.right-1,(rc.top+rc.bottom)/2})==red &&
          red->Activate() && child.lastSender==close && action->Activate() && child.lastSender==action,
          "original close sender and body hit survive visible label");
    label->SetText(L"Updated title");
    label->SetFixedWidth(124);
    row->SetInset(RECT{16,0,12,0});
    SetWindowLongPtr(child.handle,GWL_EXSTYLE,GetWindowLongPtr(child.handle,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
    UpdateWindow(child.handle);
    Check(child.Valid() && child.Key(Close)==red && row->Caption()==label &&
          red->GetPos().left==header->GetPos().left && label->GetPos().left==yellow->GetPos().right &&
          label->GetText()==L"Updated title", "direction and skin change keep live caption and lights");
    label->SetShortcut(L'X');
    Check(!red->Activate(), "pending access key invalidates old click");
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && close->IsEnabled() && close->IsVisible() && minimize->IsEnabled() &&
          label->GetParent()==header && header->GetItemAt(0)==label && row->GetItemAt(0)==spacer &&
          label->GetFixedWidth()==124 && row->GetInset().left==16, "interactive label restores both slots");
    label->SetShortcut(0);
    UpdateWindow(child.handle);
    Check(child.Valid() && row->Caption()==label, "plain label resumes without rebuilding the host");
    SetWindowPos(child.handle,nullptr,0,0,130,210,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && close->IsVisible() && header->GetItemAt(0)==label,
          "insufficient room releases label and controls");
    SetWindowPos(child.handle,nullptr,0,0,720,320,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
    UpdateWindow(child.handle);
    Check(child.Valid() && row->Caption()==label && label->GetWidth()>124, "width recovery uses current caption");
    Check(header->RemoveAt(2,true) && header->GetItemAt(0)==label && label->GetParent()==header &&
          spacer->GetParent()==row && !row->Caption(), "removing row returns original siblings synchronously");
    UpdateWindow(child.handle);
    Check(close->IsEnabled() && close->IsVisible() && row->GetCount()==3 && row->GetItemAt(0)==spacer,
          "detached row is independently usable");
    Check(header->Add(row), "reinsert original row");
    UpdateWindow(child.handle);
    Check(child.Valid() && row->Caption()==label, "reinserted row binds once");
    Check(header->Remove(label,true) && row->GetItemIndex(spacer)>=0 && spacer->GetParent()==row && !row->Caption() &&
          label->GetFixedWidth()==124, "skin can remove label through its original parent");
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && close->IsEnabled() && header->AddAt(label,0),
          "label absence restores commands and accepts reinsertion");
    UpdateWindow(child.handle);
    Check(child.Valid() && row->Caption()==label && row->Remove(spacer,true) &&
          header->GetItemAt(0)==label && !row->Caption(), "removing original spacer restores text");
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && close->IsVisible() && row->AddAt(spacer,0),
          "missing spacer leaves original controls alone");
    UpdateWindow(child.handle);
    Check(child.Valid() && row->Caption()==label, "returning spacer restores the same label");
    row->SetDelayedDestroy(false);
    row->RemoveAll();
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && header->GetItemAt(0)==label && label->GetParent()==header &&
          label->GetFixedWidth()==124 && row->GetCount()==0 && action->Activate(),
          "immediate deletion of command children preserves sibling label and body");
    child.Set(skin);
    auto* next = dynamic_cast<LayerActions*>(child.Row());
    Check(child.Valid() && next && next->Caption() && next->Caption()->GetText()==L"Original title" &&
          child.Key(Close)->Activate() && child.lastSender==child.Find(L"closebtn"),
          "whole tree refresh binds replacement commands");
    auto* newHeader = static_cast<CContainerUI*>(child.Find(L"title_layout"));
    auto* preserved = next->Caption();
    newHeader->SetDelayedDestroy(false);
    Check(newHeader->Remove(next) && preserved->GetParent()==newHeader &&
          newHeader->GetItemAt(0)==preserved, "immediate row destruction returns its borrowed label");
    UpdateWindow(child.handle);
    child.Set(skin);
    next = dynamic_cast<LayerActions*>(child.Row());
    Check(child.Valid() && next && next->Caption(), "rebuild after deleting row");
    auto* text = next->Caption();
    auto* originalSpace = next->Spacer();
    child.adapter.reset();
    UpdateWindow(child.handle);
    Check(child.Find(L"title_layout")==text->GetParent() && next->GetItemAt(0)==originalSpace &&
          next->GetCount()==3 && next->GetInset().left==8 && child.Find(L"closebtn")->IsVisible() &&
          child.Find(L"minbtn")->IsEnabled(), "detach returns skin and original child identities");
    return 0;
}

static int CheckWholePages() {
    const std::wstring page = LR"(<VerticalLayout>
        <HorizontalLayout height="48" inset="24,0,12,0" childvalign="vcenter">
          <Control width="24" height="24"/><Label name="sys_title" height="24" padding="6,0,0,0"/>
          <Control /><Button name="btn_sys_menu" width="36" visible="false"/>
          <Button name="btn_sys_min" width="36" visible="false"/>
          <Button name="btn_sys_max" width="36" visible="false"/>
          <Button name="btn_sys_restore" width="36" visible="false"/>
          <Button name="btn_sys_close" width="36" />
        </HorizontalLayout>
        <VerticalLayout inset="32,0,32,32"><TabLayout><VerticalLayout>
          <HorizontalLayout height="40"><Edit name="search"/><Button name="add" width="80"/></HorizontalLayout>
        </VerticalLayout></TabLayout></VerticalLayout>
    </VerticalLayout>)";
    const auto xml = LR"(<Window caption="0,0,-1,48"><VerticalLayout><TabLayout name="pages">)" +
        page + page + page + LR"(</TabLayout></VerticalLayout></Window>)";
    Window owner;
    Window host(owner.handle);
    host.Set(xml.c_str());
    auto* tabs = dynamic_cast<CTabLayoutUI*>(host.Find(L"pages"));
    auto item = [&](int i, LPCTSTR name) {
        return host.manager.FindSubControlByName(tabs->GetItemAt(i), name);
    };
    auto* red = host.Key(Close);
    Check(tabs && tabs->GetCount() == 3 && host.firstValid && host.Valid() && red &&
          red->GetPos().left == host.manager.GetRoot()->GetPos().left &&
          !host.Key(Minimize)->IsVisible() && !host.Key(Maximize)->IsVisible() &&
          red->Activate() && host.lastSender == item(0,L"btn_sys_close"),
          "sole tab host takes only the active page on first paint");
    item(0,L"search")->SetText(L"keep first page");
    Check(tabs->SelectItem(1) && !red->Activate() && tabs->SelectItem(2) && !red->Activate(),
          "two page changes before paint invalidate old close");
    host.Paint();
    Check(host.Valid() && host.Key(Close)->Activate() && host.lastSender == item(2,L"btn_sys_close") &&
          item(0,L"btn_sys_close")->IsEnabled() && item(1,L"btn_sys_close")->IsEnabled() &&
          item(2,L"add")->Activate() && host.lastSender == item(2,L"add"),
          "third page receives its own command and body action");
    auto* root = static_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
    root->SetInset(RECT{14,0,0,0});
    Check(!host.Key(Close)->Activate(), "new outer inset blocks command before paint");
    host.Paint();
    Check(!host.Key(Close) && item(2,L"btn_sys_close")->IsVisible() && item(2,L"btn_sys_close")->IsEnabled(),
          "outer partial width restores current command");
    root->SetInset(RECT{});
    tabs->SelectItem(0);
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    host.Paint();
    Check(host.Valid() && host.Key(Close)->GetPos().right == root->GetPos().right &&
          item(0,L"search")->GetText() == L"keep first page" && host.Key(Close)->Activate() &&
          host.lastSender == item(0,L"btn_sys_close"), "mirror and switch back keep page input and sender");
    auto* row = host.Row();
    row->SetChildPadding(200);
    host.Paint();
    Check(host.Valid() && row->GetChildPadding() == 200,
          "hidden commands do not consume extra row gaps");
    item(0,L"btn_sys_menu")->SetVisible(true);
    item(0,L"btn_sys_min")->SetVisible(true);
    host.Paint();
    Check(!host.Key(Close) && item(0,L"btn_sys_close")->IsEnabled() && item(0,L"btn_sys_menu")->Activate(),
          "visible menu and minimize consume native gaps and restore title if crowded");
    row->SetChildPadding(8);
    host.Paint();
    Check(host.Valid() && host.Key(Minimize)->Activate() && host.lastSender == item(0,L"btn_sys_min") &&
          item(0,L"btn_sys_menu")->Activate() && host.lastSender == item(0,L"btn_sys_menu"),
          "spacing change restores active title and keeps independent menu");
    host.adapter.reset();
    host.Paint();
    Check(row->GetChildPadding() == 8 && row->GetInset().right == 12 &&
          item(0,L"btn_sys_close")->Activate() && host.lastSender == item(0,L"btn_sys_close"),
          "release keeps latest skin and returns current sender");
    return 0;
}

static int CheckSelectedComponent() {
    Window owner;
    const std::wstring row = LR"(<HorizontalLayout height="40" inset="16,0,12,0">
        <Control width="24" height="24" /><Label name="sys_title" height="24" /><Control />
        <Button name="sysclosebutton" width="36" height="24" /></HorizontalLayout>)";
    const auto titles = LR"(<Window caption="0,0,-1,48"><VerticalLayout>
        <TabLayout name="titles" height="40">)" + row + row + row +
        LR"(</TabLayout><VerticalLayout /><HorizontalLayout height="40">
        <Button name="next" width="72" /></HorizontalLayout></VerticalLayout></Window>)";
    owner.Set(titles.c_str());
    auto* tabs = static_cast<CTabLayoutUI*>(owner.Find(L"titles"));
    auto* first = static_cast<ComponentTitle*>(tabs->GetItemAt(0));
    auto* second = static_cast<ComponentTitle*>(tabs->GetItemAt(1));
    auto* third = static_cast<ComponentTitle*>(tabs->GetItemAt(2));
    auto* firstClose = first->GetItemAt(first->GetCount()-1);
    auto* nextClose = second->GetItemAt(3);
    auto* old = owner.Key(Close);
    Check(owner.firstValid && owner.Valid() && first->GetCount()==5 && second->GetCount()==4 &&
          third->GetCount()==4 && old->GetPos().left==tabs->GetPos().left &&
          old->Activate() && owner.lastSender==firstClose, "only selected title row owns first paint and click");
    old->SetFocus();
    Check(tabs->SelectItem(1) && !old->Activate(), "switch before repaint invalidates previous title");
    UpdateWindow(owner.handle);
    Check(owner.Valid() && first->GetCount()==4 && first->GetInset().left==16 && firstClose->IsEnabled() &&
          owner.Key(Close)->Activate() && owner.lastSender==nextClose, "duplicate name resolves to selected sender");
    third->SetVisible(true);
    Check(!owner.Key(Close)->Activate(), "ambiguous page visibility blocks command synchronously");
    UpdateWindow(owner.handle);
    Check(!owner.Key(Close) && nextClose->IsVisible() && nextClose->IsEnabled(),
          "two visible title pages release controls");
    third->SetVisible(false);
    UpdateWindow(owner.handle);
    auto* footer = owner.Find(L"next");
    Check(owner.Valid() && footer->Activate() && owner.lastSender==footer, "selection recovers and footer remains active");
    SetWindowLongPtr(owner.handle,GWL_EXSTYLE,GetWindowLongPtr(owner.handle,GWL_EXSTYLE)|WS_EX_LAYOUTRTL);
    tabs->SelectItem(2);
    UpdateWindow(owner.handle);
    Check(owner.Valid() && owner.Row()==third && owner.Key(Close)->GetPos().right==tabs->GetPos().right &&
          second->GetCount()==4, "mirrored third title fills physical edge");
    tabs->SetFixedWidth(200);
    UpdateWindow(owner.handle);
    Check(!owner.Key(Close) && third->GetCount()==4, "partial tab host restores original title");
    tabs->SetFixedWidth(0);
    UpdateWindow(owner.handle);
    Check(owner.Valid(), "tab host returns to full width");

    Window child(owner.handle);
    const std::wstring page = LR"(<VerticalLayout><HorizontalLayout height="48" inset="16,0,12,0">
        <Control width="24" /><Label name="sys_title" /><Control />
        <Button name="btn_sys_menu" width="36" /><Button name="btn_sys_min" width="36" visible="false" />
        <Button name="btn_sys_max" width="36" visible="false" />
        <Button name="btn_sys_restore" width="36" visible="false" />
        <Button name="btn_sys_close" width="36" /></HorizontalLayout><VerticalLayout /></VerticalLayout>)";
    const auto pages = LR"(<Window caption="0,0,-1,58"><VerticalLayout><TabLayout name="pages">)" +
        page + page + LR"(</TabLayout><HorizontalLayout height="56"><Button name="apply" width="60" />
        </HorizontalLayout></VerticalLayout></Window>)";
    child.Set(pages.c_str());
    auto* pagesHost = static_cast<CTabLayoutUI*>(child.Find(L"pages"));
    auto* original = child.Row();
    auto* originalRed = child.Key(Close);
    Check(child.firstValid && child.Valid() && child.Key(Minimize) && !child.Key(Minimize)->IsVisible() &&
          originalRed->GetPos().left==pagesHost->GetPos().left, "page with body and initially hidden roles");
    Check(pagesHost->SelectItem(1) && !originalRed->Activate(), "retired page cannot dispatch close");
    UpdateWindow(child.handle);
    auto* selected = child.Row();
    auto* menu = child.manager.FindSubControlByName(selected,L"btn_sys_menu");
    auto* close = child.manager.FindSubControlByName(selected,L"btn_sys_close");
    auto* minimize = child.manager.FindSubControlByName(selected,L"btn_sys_min");
    Check(child.Valid() && selected!=original && original->GetCount()==8 &&
          child.Key(Close)->Activate() && child.lastSender==close && menu->Activate() &&
          child.lastSender==menu && owner.Valid(), "current page menu and command are independent of owner");
    minimize->SetVisible(true);
    UpdateWindow(child.handle);
    Check(child.Valid() && child.Key(Minimize)->IsVisible() && child.Key(Minimize)->Activate() &&
          child.lastSender==minimize, "active page exposes the original minimize command");
    auto* pageRoot = static_cast<CVerticalLayoutUI*>(pagesHost->GetItemAt(1));
    pageRoot->SetInset(RECT{8,0,8,0});
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && close->IsVisible() && close->IsEnabled(),
          "inset page cannot capture only part of the window");
    pageRoot->SetInset(RECT{});
    UpdateWindow(child.handle);
    Check(child.Valid() && child.Find(L"apply")->Activate(), "full page and external action recover");
    const auto wrapped = LR"(<Window caption="0,0,-1,48"><VerticalLayout><HorizontalLayout height="40">)" +
        row + LR"(</HorizontalLayout><VerticalLayout /></VerticalLayout></Window>)";
    child.Set(wrapped.c_str());
    auto* slot = static_cast<CContainerUI*>(child.Row()->GetParent());
    Check(child.Valid() && child.Key(Close)->GetPos().left==slot->GetPos().left,
          "single component consumes original outer slot");
    auto* peer = new CButtonUI;
    peer->SetFixedWidth(30);
    Check(slot->Add(peer) && !child.Key(Close)->Activate(), "adding peer invalidates partial title");
    UpdateWindow(child.handle);
    Check(!child.Key(Close) && peer->IsEnabled() && peer->IsVisible(), "partial slot leaves peer active");
    slot->Remove(peer);
    UpdateWindow(child.handle);
    Check(child.Valid(), "removing peer restores slot");
    child.adapter.reset();
    owner.adapter.reset();
    UpdateWindow(child.handle);
    UpdateWindow(owner.handle);
    Check(child.Row()->GetCount()==4 && third->GetCount()==4 && third->GetInset().right==12 &&
          footer->IsEnabled(), "both windows detach independently");
    return 0;
}

// Observe what the framework is about to paint, not just the settled tree.
struct PaintEvidence {
    Window& window;
    int frames = 0, wrong = 0, sourcePaints = 0, lightPaints = 0, labelPaints = 0;
    bool BeforeFrame(void*) {
        ++frames;
        auto* row = window.Row();
        auto* red = window.Key(Close);
        const bool rtl = GetWindowLongPtr(window.handle,GWL_EXSTYLE) & WS_EX_LAYOUTRTL;
        auto edge = window.manager.GetRoot()->GetPos();
        bool ok = red && red->Source() && !red->Source()->IsVisible() && !red->Source()->IsEnabled() &&
            red->GetWidth()>0 && red->GetHeight()>0 &&
            (rtl ? red->GetPos().right==edge.right : red->GetPos().left==edge.left);
        if (ok && dynamic_cast<LayerActions*>(row)) {
            auto* layer = static_cast<LayerActions*>(row);
            auto* label = layer->Caption();
            auto* yellow = window.Key(Minimize);
            ok = layer->LabelReady() && yellow && yellow->IsVisible() &&
                (!label || (label->GetWidth()>0 && (rtl ? label->GetPos().right==yellow->GetPos().left
                                                        : label->GetPos().left==yellow->GetPos().right)));
        }
        if (!ok) ++wrong;
        if (red) red->OnPaint += MakeDelegate(this,&PaintEvidence::LightPaint);
        return true;
    }
    bool SourcePaint(void*) { ++sourcePaints; return true; }
    bool LightPaint(void*) { ++lightPaints; return true; }
    bool LabelPaint(void*) { ++labelPaints; return true; }
    void Report(const char* mode) const {
        printf("%s frames=%d invalid=%d original=%d red=%d label=%d\n",
               mode,frames,wrong,sourcePaints,lightPaints,labelPaints);
    }
};

static void CheckLightArt(Light& light, COLORREF expected) {
    const auto r = light.GetPos();
    Check(r.right - r.left == 20 && r.bottom - r.top >= 12, "20 unit native slot");
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    auto bitmap = CreateCompatibleBitmap(screen, 20, r.bottom - r.top);
    auto previous = SelectObject(dc, bitmap);
    ReleaseDC(nullptr, screen);
    SetViewportOrgEx(dc, -r.left, -r.top, nullptr);
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    light.PaintText(dc);
    const int y = (r.top + r.bottom) / 2;
    const bool valid = GetPixel(dc,r.left+10,y)==expected &&
        GetPixel(dc,r.left+3,y)==RGB(0,0,0) && GetPixel(dc,r.left+16,y)==RGB(0,0,0) &&
        GetPixel(dc,r.left+4,y)!=RGB(0,0,0) && GetPixel(dc,r.left+15,y)!=RGB(0,0,0) &&
        GetPixel(dc,r.left+4,y-6)==RGB(0,0,0);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    Check(valid, "native painted 12 unit circle, correct fill and clean edges");
}

static int CheckTitlePaints() {
    Window host;
    PaintEvidence evidence{host};
    host.Set(LR"(<Window caption="0,0,0,46"><VerticalLayout>
      <Container name="title_layout" height="38">
       <Label text="Live caption" width="100" /><Control />
       <HorizontalLayout inset="8,7,8,7"><Control />
        <Button name="minbtn" width="24" height="24" />
        <Button name="closebtn" width="24" height="24" />
       </HorizontalLayout>
      </Container><VerticalLayout /></VerticalLayout></Window>)");
    auto* row = dynamic_cast<LayerActions*>(host.Row());
    Check(row && row->Caption() && host.firstValid,"paint observer starts with a visible original label");
    auto* label = row->Caption();
    auto* red = host.Key(Close);
    const bool active = GetForegroundWindow()==GetAncestor(host.manager.GetPaintWindow(),GA_ROOT);
    CheckLightArt(*red, active ? RGB(255,95,87) : RGB(181,181,181));
    CheckLightArt(*host.Key(Minimize), active ? RGB(255,189,46) : RGB(181,181,181));
    host.Find(L"minbtn")->SetEnabled(false);
    CheckLightArt(*host.Key(Minimize), RGB(150,150,150));
    host.Find(L"minbtn")->SetEnabled(true);
    host.manager.GetRoot()->OnPaint += MakeDelegate(&evidence,&PaintEvidence::BeforeFrame);
    host.Find(L"closebtn")->OnPaint += MakeDelegate(&evidence,&PaintEvidence::SourcePaint);
    host.Find(L"minbtn")->OnPaint += MakeDelegate(&evidence,&PaintEvidence::SourcePaint);
    label->OnPaint += MakeDelegate(&evidence,&PaintEvidence::LabelPaint);
    // Each transition below must reach the native paint path without a forced redraw.
    const auto change = [&](bool visible, bool mirror, int inset) {
        int prior = evidence.frames;
        label->SetVisible(visible);
        row->SetInset(RECT{inset,0,inset,0});
        auto styles = GetWindowLongPtr(host.handle,GWL_EXSTYLE);
        SetWindowLongPtr(host.handle,GWL_EXSTYLE,mirror ? styles|WS_EX_LAYOUTRTL : styles&~WS_EX_LAYOUTRTL);
        UpdateWindow(host.handle);
        return evidence.frames>prior && host.Key(Close)==red && (row->Caption()!=nullptr)==visible;
    };
    bool delivered = change(false,false,6) && change(true,true,10) && change(false,true,12) &&
                     change(true,false,16);
    evidence.Report("layer");
    Check(delivered && !evidence.wrong && !evidence.sourcePaints && evidence.lightPaints>=4 &&
          evidence.labelPaints>=2, "skin and direction changes paint only replacement commands");
    Window popup(host.handle);
    PaintEvidence selected{popup};
    const std::wstring title = LR"(<HorizontalLayout height="40" inset="16,0,12,0">
        <Control width="24" /><Label name="sys_title" /><Control />
        <Button name="sysclosebutton" width="36" /></HorizontalLayout>)";
    const auto pages = LR"(<Window caption="0,0,-1,48"><VerticalLayout>
        <TabLayout name="titles" height="40">)" + title + title + title +
        LR"(</TabLayout><VerticalLayout /></VerticalLayout></Window>)";
    popup.Set(pages.c_str());
    auto* tabs = static_cast<CTabLayoutUI*>(popup.Find(L"titles"));
    popup.manager.GetRoot()->OnPaint += MakeDelegate(&selected,&PaintEvidence::BeforeFrame);
    for (int i = 0; i < tabs->GetCount(); ++i) {
        auto* page = static_cast<ComponentTitle*>(tabs->GetItemAt(i));
        page->GetItemAt(page->GetCount()-1)->OnPaint += MakeDelegate(&selected,&PaintEvidence::SourcePaint);
    }
    tabs->SelectItem(1);
    tabs->SelectItem(2);
    UpdateWindow(popup.handle);
    const bool skippedIntermediate = popup.Row()==tabs->GetItemAt(2) && selected.frames==1;
    tabs->SelectItem(0);
    UpdateWindow(popup.handle);
    selected.Report("tabs");
    Check(skippedIntermediate && !selected.wrong && !selected.sourcePaints && selected.lightPaints>=2,
          "two pending page changes paint only the final selected title");
    // Dispatch the normal queue until a single deadline. No adapter timer.
    auto pump = [](DWORD duration) {
        auto end = GetTickCount64()+duration;
        for (;;) {
            const auto now = GetTickCount64();
            if (now>=end) return;
            auto result=MsgWaitForMultipleObjectsEx(0,nullptr,static_cast<DWORD>(end-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (result==WAIT_TIMEOUT) return;
            if (result==WAIT_FAILED) throw std::runtime_error("message wait");
            MSG msg{};
            if (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    };
    pump(150);
    const int paints = host.paints + popup.paints;
    const auto start=GetTickCount64();
    pump(1000);
    printf("idle ms=%llu WM_PAINT=%d->%d\n",GetTickCount64()-start,paints,host.paints+popup.paints);
    Check(paints==host.paints+popup.paints && !selected.wrong && !evidence.wrong &&
          !selected.sourcePaints && !evidence.sourcePaints, "both hosts settle without repeat paint");
    return 0;
}

// Resolve the original includes and image references through DuiLib itself.
// No settings implementation, application callback or launch is involved.
static int CheckSplitFiles(LPCTSTR resources, LPCTSTR skin) {
    CPaintManagerUI::SetResourcePath(resources);
    Window stock;
    stock.adapter.reset();
    stock.Set(skin, nullptr, true);
    auto* native = stock.Find(L"btnClose");
    Check(native->IsEnabled() && native->IsVisible() && !stock.Key(Close), "stock included page with original close");
    Window host(stock.handle);
    PaintEvidence evidence{host};
    auto observe = [&] {
        host.manager.GetRoot()->OnPaint += MakeDelegate(&evidence, &PaintEvidence::BeforeFrame);
        host.Find(L"btnClose")->OnPaint += MakeDelegate(&evidence, &PaintEvidence::SourcePaint);
        host.Find(L"edit_info_nickname")->OnPaint += MakeDelegate(&evidence, &PaintEvidence::LabelPaint);
    };
    host.Set(skin, nullptr, true, observe);
    auto* root = dynamic_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
    auto* close = host.Find(L"btnClose");
    // FindSubControlByName is case-insensitive. The navigation container
    // and the included tab body differ only by case in this skin.
    auto body = [](Window& window) {
        return dynamic_cast<CTabLayoutUI*>(window.Find(L"tabGeneral")->GetParent());
    };
    auto* pages = body(host);
    auto* baseline = body(stock);
    auto* icon = host.Find(L"hms_core_icon");
    auto* caption = host.Find(L"edit_info_nickname");
    auto* about = dynamic_cast<COptionUI*>(host.Find(L"about"));
    auto* toggle = dynamic_cast<CCheckBoxUI*>(host.Find(L"upgradeOnOff"));
    auto* secondary = dynamic_cast<CCheckBoxUI*>(host.Find(L"haOnOff"));
    Check(root && pages && baseline && pages->GetCount() == 2 && about && toggle && secondary &&
          pages->GetItemAt(0) == host.Find(L"tabGeneral") && pages->GetItemAt(1) == host.Find(L"tabAbout"),
          "nested XML, two pages, original navigation and both checkboxes");
    auto edge = [&] {
        auto* red = host.Key(Close);
        if (!host.Valid() || !red || red->Source() != close || host.Key(Minimize) || host.Key(Maximize)) return false;
        const RECT at = red->GetPos();
        const RECT boundary = root->GetPos();
        const bool rtl = (GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        POINT inside{(at.left + at.right) / 2, (at.top + at.bottom) / 2};
        return (rtl ? at.right == boundary.right : at.left == boundary.left) &&
               host.manager.FindControl(inside) == red && GetWindow(host.handle, GW_OWNER) == stock.handle;
    };
    auto same = [&](LPCTSTR name) {
        const RECT a = host.Find(name)->GetPos(), b = stock.Find(name)->GetPos();
        const bool match = EqualRect(&a, &b) && host.Find(name)->IsVisible() == stock.Find(name)->IsVisible() &&
                           host.Find(name)->IsEnabled() == stock.Find(name)->IsEnabled();
        if (!match) printf("different %ls active=%ld,%ld,%ld,%ld stock=%ld,%ld,%ld,%ld\n", name,
                          a.left, a.top, a.right, a.bottom, b.left, b.top, b.right, b.bottom);
        return match;
    };
    auto preserved = [&] {
        for (auto name : {L"general", L"about", L"iconGeneral", L"iconAbout", L"TabList"})
            if (!same(name)) return false;
        const auto a = pages->GetPos(), b = baseline->GetPos();
        if (pages == host.Find(L"TabList") || !EqualRect(&a, &b)) return false;
        if (!host.Key(Close) || (GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
            return same(L"hms_core_icon") && same(L"edit_info_nickname");
        // The red button occupies the former leading padding. Record any
        // movement of the two noninteractive labels; require full content.
        auto* originalIcon = stock.Find(L"hms_core_icon");
        auto* originalText = stock.Find(L"edit_info_nickname");
        printf("title in flow: icon delta=%ld, text delta=%ld, original width=%d, current=%d, row=%d\n",
               icon->GetPos().left-originalIcon->GetPos().left, caption->GetPos().left-originalText->GetPos().left,
               originalText->GetWidth(), caption->GetWidth(), host.Row()->GetWidth());
        return icon->GetWidth() == originalIcon->GetWidth() && icon->GetHeight() == originalIcon->GetHeight() &&
               caption->GetWidth() >= originalText->GetWidth() && caption->GetHeight() == originalText->GetHeight() &&
               caption->GetText() == originalText->GetText() && host.Key(Close)->GetPos().right <= icon->GetPos().left &&
               icon->GetPos().right <= caption->GetPos().left && caption->GetPos().right <= host.Row()->GetPos().right;
    };
    Check(host.firstValid && edge() && icon->GetParent() == host.Row() && caption->GetParent() == host.Row() &&
          close->GetParent() != host.Row(), "owned window first paint, red at physical edge, original command suppressed");
    Check(host.manager.GetFont(9) != host.manager.GetDefaultFontInfo()->hFont &&
          host.manager.GetImage(L"drawable/HWFrameworkUI/hms_core_icon.png") &&
          stock.manager.GetImage(L"drawable/HWFrameworkUI/hms_core_icon.png"),
          "original font include and logo decoded in both hosts");
    Check(preserved() && same(L"upgradeOnOff") && same(L"haOnOff"), "native title, four navigation items and settings bounds preserved");
    const bool before = toggle->IsSelected(), other = secondary->IsSelected();
    Check(toggle->Activate() && toggle->IsSelected() != before && secondary->IsSelected() == other &&
          toggle->Activate() && toggle->IsSelected() == before, "independent checkboxes and original state");
    Check(about->Activate() && about->IsSelected() && host.lastSender == about, "original navigation notification");
    Check(pages->SelectItem(1) && baseline->SelectItem(1), "select second included page in both hosts");
    host.Paint(); stock.Paint();
    auto* privacy = host.Find(L"btnPrivacy");
    Check(edge() && preserved() && same(L"btnPrivacy") && same(L"btnOpenSource") && same(L"btnPersonalList") &&
          !host.Find(L"btnPersonalList")->IsVisible() && privacy->Activate() && host.lastSender == privacy,
          "second page dimensions, hidden operation and active business command");
    auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex | WS_EX_LAYOUTRTL);
    host.Paint();
    Check(edge() && preserved() && same(L"btnPrivacy") && pages->GetCurSel() == 1 && about->IsSelected(),
          "mirrored edge keeps original title, page, navigation and body");
    host.events.clear();
    Check(host.Key(Close)->Activate() && host.lastSender == close && host.events == std::vector<std::wstring>{L"btnClose"},
          "one original close notification only");
    SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex);
    host.Paint();
    Check(edge() && preserved() && pages->GetCurSel() == 1 && same(L"btnPrivacy") && host.Find(L"btnClose") == close,
          "return to normal direction without rebuilding the original objects");
    auto readReplacement = [&] {
        close = host.Find(L"btnClose");
        pages = body(host);
        root = dynamic_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
        icon = host.Find(L"hms_core_icon");
        caption = host.Find(L"edit_info_nickname");
    };
    auto press = [&] {
        const auto bounds = host.Key(Close)->GetPos();
        const LPARAM at = MAKELPARAM((bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2);
        SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
        return at;
    };
    auto sharedTitle = host.Key(Close);
    const auto priorEvents = host.events;
    const auto held = press();
    Check(host.manager.IsCaptured() && pages->SelectItem(0, false) && pages->SelectItem(1, false),
          "silent body page switch and return");
    SendMessage(host.handle, WM_LBUTTONUP, 0, held);
    host.Paint();
    Check(host.Key(Close) == sharedTitle && host.events == priorEvents && edge() &&
          !host.manager.IsCaptured() && pages->GetCurSel() == 1, "body page switch cancels stale shared close");
    const LPARAM at = press();
    Check(GetCapture() == host.handle && host.manager.IsCaptured(), "pressed old lamp before root replacement");
    auto* previous = close;
    const int frames = evidence.frames;
    host.Set(skin, nullptr, true, observe);
    SendMessage(host.handle, WM_LBUTTONUP, 0, at);
    readReplacement();
    printf("after reload: replaced=%d edge=%d newPaints=%d events=%zu capture=%d managerCapture=%d\n",
           previous != close, root && edge(), evidence.frames-frames, host.events.size(),
           GetCapture() == host.handle, host.manager.IsCaptured());
    fflush(stdout);
    Check(pages && root && previous != close && edge() && frames < evidence.frames && host.events.size() == 1 &&
          GetCapture() != host.handle && !host.manager.IsCaptured(), "reloaded actual include before release, no stale close or retained capture");
    Check(pages->GetCurSel() == 0 && baseline->SelectItem(0), "fresh XML restores the declared page");
    stock.Paint();
    Check(preserved() && same(L"upgradeOnOff") && host.Key(Close)->Activate() && host.lastSender == close &&
          host.events.size() == 2, "replacement routes only to the new close command");
    press();
    Check(GetCapture() == host.handle && host.manager.IsCaptured(), "replacement light takes its own capture");
    stock.manager.SetCapture();
    Check(GetCapture() == stock.handle, "capture transferred to original owner window");
    host.Set(skin, nullptr, true, observe);
    Check(!host.manager.IsCaptured() && stock.manager.IsCaptured() && GetCapture() == stock.handle &&
          host.events.size() == 2, "reloading a retired press never releases another window's capture");
    stock.manager.ReleaseCapture();
    readReplacement();
    Check(root && pages && edge() && preserved(), "full skin still usable after capture handoff");
    // A control in the replacement tree may claim the same HWND while
    // InitControls is running. Native handle equality alone cannot tell.
    struct NewInput {
        int calls = 0;
        bool Begin(void* sender) {
            ++calls;
            static_cast<CControlUI*>(sender)->GetManager()->SetCapture();
            return true;
        }
    } receiver;
    CDialogBuilder builder;
    auto* incoming = builder.Create(skin, nullptr, nullptr, &host.manager);
    auto* receiverControl = incoming ? host.manager.FindSubControlByName(incoming, L"upgradeOnOff") : nullptr;
    Check(receiverControl != nullptr, "new body control ready for initialization");
    receiverControl->OnInit += MakeDelegate(&receiver, &NewInput::Begin);
    press();
    Check(host.manager.IsCaptured() && GetCapture() == host.handle && host.manager.AttachDialog(incoming),
          "replace while another lamp press is held");
    observe();
    Check(receiver.calls == 1 && host.manager.IsCaptured() && GetCapture() == host.handle,
          "body retains capture acquired on the same window during initialization");
    receiverControl->OnInit -= MakeDelegate(&receiver, &NewInput::Begin);
    host.manager.ReleaseCapture();
    host.Paint();
    readReplacement();
    Check(root && pages && edge() && host.events.size() == 2 && host.Find(L"upgradeOnOff") == receiverControl,
          "new body owns its original object, no transferred close");
    evidence.Report("split-files");
    Check(evidence.frames >= 7 && !evidence.wrong && !evidence.sourcePaints &&
          evidence.lightPaints >= 7 && evidence.labelPaints >= 7, "no original close or misplaced lamp in observed paints");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && same(L"btnClose") && preserved() && same(L"upgradeOnOff") &&
          close->Activate() && host.lastSender == close && host.events.size() == 3 &&
          native->IsEnabled() && native->IsVisible(), "restore original controls and stock layout");
    return 0;
}

// Replace just the title, leaving the host, its root and body alive.
static int CheckRowCapture() {
    const std::wstring row = LR"(<HorizontalLayout height="42"><Label text="Document" />
        <Button name="menu" width="70" text="Menu" />
        <Button name="minbtn" width="36" /><Button name="closebtn" width="36" />
        </HorizontalLayout>)";
    const auto xml = L"<Window><VerticalLayout>" + row +
        LR"(<Button name="apply" height="48" text="Apply" />
        <Edit name="editor" text="keep input" /></VerticalLayout></Window>)";
    Window owner;
    owner.Set(xml.c_str());
    Window host(owner.handle);
    host.Set(xml.c_str());
    auto* root = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
    auto* edit = host.Find(L"editor");
    auto* apply = host.Find(L"apply");
    Check(root && host.firstValid && host.Valid() && host.Key(Minimize) && owner.Valid(),
          "owned window uses the original row, actions and two supported lights");
    struct CaptureObserver final : IMessageFilterUI {
        CPaintManagerUI& manager;
        CControlUI* pressed = nullptr;
        int releases = 0, staleFocus = 0;
        explicit CaptureObserver(CPaintManagerUI& m) : manager(m) { manager.AddMessageFilter(this); }
        ~CaptureObserver() { manager.RemoveMessageFilter(this); }
        LRESULT MessageHandler(UINT msg, WPARAM, LPARAM, bool&) override {
            if (msg == WM_CAPTURECHANGED && pressed) {
                ++releases;
                if (manager.GetFocus() == pressed) ++staleFocus;
            }
            return 0;
        }
    } capture(host.manager);
    PaintEvidence paints{host};
    root->OnPaint += MakeDelegate(&paints, &PaintEvidence::BeforeFrame);
    auto bind = [&] {
        host.Find(L"closebtn")->OnPaint += MakeDelegate(&paints, &PaintEvidence::SourcePaint);
        host.Find(L"minbtn")->OnPaint += MakeDelegate(&paints, &PaintEvidence::SourcePaint);
    };
    bind();
    auto press = [&](CControlUI* target) {
        const RECT r = target->GetPos();
        const POINT pt{(r.left+r.right)/2,(r.top+r.bottom)/2};
        if (host.manager.FindControl(pt) != target) throw std::runtime_error("wrong press target");
        const auto at = MAKELPARAM(pt.x,pt.y);
        SendMessage(host.handle,WM_LBUTTONDOWN,MK_LBUTTON,at);
        if (GetCapture()!=host.handle || !host.manager.IsCaptured()) throw std::runtime_error("no capture on down");
        return at;
    };
    auto replace = [&](bool delayed) {
        CDialogBuilder builder;
        const auto skin = L"<Window>" + row + L"</Window>";
        auto* next = builder.Create(skin.c_str(),nullptr,nullptr,&host.manager);
        root->SetDelayedDestroy(delayed);
        if (!next || !root->RemoveAt(0) || !root->AddAt(next,0)) throw std::runtime_error("replace title");
        bind();
        host.Paint();
        // Drain only this manager's posted cleanup before releasing the button.
        MSG msg{};
        while (PeekMessage(&msg,host.handle,WM_APP+1,WM_APP+1,PM_REMOVE)) DispatchMessage(&msg);
        return host.manager.GetRoot()==root && host.Row()==next && host.Valid() && host.Find(L"editor")==edit &&
               edit->GetText()==L"keep input" && host.Find(L"apply")==apply && owner.Valid();
    };
    for (bool delayed : {true,false}) {
        host.events.clear();
        capture.pressed = host.Key(delayed ? Close : Minimize);
        const auto at = press(capture.pressed);
        const int releases = capture.releases;
        Check(replace(delayed),"replace original title only, preserve editor and sibling");
        SendMessage(host.handle,WM_LBUTTONUP,0,at);
        printf("delayed=%d events=%zu hwndCapture=%d managerCapture=%d\n",delayed,host.events.size(),
               GetCapture()==host.handle,host.manager.IsCaptured());
        fflush(stdout);
        Check(host.events.empty() && GetCapture()!=host.handle && !host.manager.IsCaptured(),
              "deleted light cannot dispatch or keep the mouse");
        capture.pressed = nullptr;
        printf("capture callbacks=%d staleFocus=%d\n",capture.releases-releases,capture.staleFocus);
        Check(capture.releases == releases+1 && !capture.staleFocus,
              "synchronous release callback cannot see a destroyed control as focus");
        auto* menu = host.Find(L"menu");
        const auto click = press(menu);
        SendMessage(host.handle,WM_LBUTTONUP,0,click);
        Check(host.events==std::vector<std::wstring>{L"menu"} && host.lastSender==menu,
              "replacement title menu still receives its click once");
    }
    host.events.clear();
    const auto bodyAt = press(apply);
    Check(replace(false) && GetCapture()==host.handle && host.manager.IsCaptured(), "body press survives replacement");
    SendMessage(host.handle,WM_LBUTTONUP,0,bodyAt);
    Check(host.events==std::vector<std::wstring>{L"apply"} && host.lastSender==apply && GetCapture()!=host.handle,
          "same business control receives release once");
    host.events.clear();
    press(host.Key(Close));
    owner.manager.SetCapture();
    Check(replace(true) && !host.manager.IsCaptured() && owner.manager.IsCaptured() && GetCapture()==owner.handle &&
          host.events.empty(), "retiring title leaves owner window capture alone");
    owner.manager.ReleaseCapture();
    const auto finalAt = press(host.Key(Close));
    SendMessage(host.handle,WM_LBUTTONUP,0,finalAt);
    Check(host.events==std::vector<std::wstring>{L"closebtn"} && host.lastSender==host.Find(L"closebtn"),
          "fresh lamp dispatches to the current window command once");
    paints.Report("row-capture");
    Check(!paints.wrong && !paints.sourcePaints && paints.frames>=4 && paints.lightPaints>=4,
          "no wrong edge or original button in replacement paints");
    host.adapter.reset();
    host.Paint();
    Check(!host.Key(Close) && host.Find(L"closebtn")->IsEnabled() && host.Find(L"closebtn")->IsVisible() &&
          host.Find(L"minbtn")->IsEnabled() && host.Find(L"minbtn")->IsVisible() &&
          owner.Valid() && host.Find(L"editor")==edit,"detach restores current row without affecting owner or body");
    return 0;
}

#include "resource-dialog.h"

int wmain(int argc, wchar_t** argv) {
    const bool dialogFiles = argc == 5 && !wcscmp(argv[1], L"--dialog-files");
    const bool rowCapture = argc == 2 && !wcscmp(argv[1], L"--row-capture");
    const bool splitFiles = argc == 4 && !wcscmp(argv[1], L"--split-files");
    const bool notice = argc == 5 && !wcscmp(argv[1], L"--notice") && *argv[3] && *argv[4];
    const bool wizard = argc == 6 && !wcscmp(argv[1], L"--wizard");
    const bool tabTitle = argc == 4 && !wcscmp(argv[1], L"--tab-title") && *argv[3];
    const bool named = argc == 4 && !wcscmp(argv[1], L"--named-dialog") && *argv[3];
    const bool group = (argc == 4 || argc == 5) && !wcscmp(argv[1], L"--group-dialog") && *argv[3];
    const bool nested = argc == 4 && !wcscmp(argv[1], L"--nested-dialog") && *argv[3];
    const bool pages = argc == 4 && !wcscmp(argv[1], L"--page-dialog") && *argv[3];
    const bool actions = argc == 6 && !wcscmp(argv[1], L"--page-actions") && *argv[3] && *argv[4] && *argv[5];
    const bool stack = argc == 4 && !wcscmp(argv[1], L"--confirmed-stack") && *argv[3];
    const bool stripNotice = argc == 2 && !wcscmp(argv[1], L"--strip-notice");
    const bool bounded = argc == 2 && !wcscmp(argv[1], L"--bounded-notice");
    const bool confirmedComponent = argc == 2 && !wcscmp(argv[1], L"--confirmed-component");
    const bool twoRows = argc == 2 && !wcscmp(argv[1], L"--two-row-heading");
    const bool clientNotice = argc == 2 && !wcscmp(argv[1], L"--client-notice");
    const bool dragBand = argc == 2 && !wcscmp(argv[1], L"--drag-band");
    const bool component = argc == 2 && !wcscmp(argv[1], L"--component");
    const bool wrapped = argc == 2 && !wcscmp(argv[1], L"--wrapped-notice");
    const bool compact = argc == 2 && !wcscmp(argv[1], L"--compact-component");
    const bool layer = argc == 2 && !wcscmp(argv[1], L"--layer-actions");
    const bool visibleLayer = argc == 2 && !wcscmp(argv[1], L"--visible-layer");
    const bool selectedComponent = argc == 2 && !wcscmp(argv[1], L"--selected-component");
    const bool titlePaints = argc == 2 && !wcscmp(argv[1], L"--title-paints");
    const bool insetComponent = argc == 2 && !wcscmp(argv[1], L"--inset-component");
    const bool transient = argc == 2 && !wcscmp(argv[1], L"--transient-press");
    const bool foreground = argc == 2 && !wcscmp(argv[1], L"--foreground-title");
    const bool shadedTitle = argc == 2 && !wcscmp(argv[1], L"--shaded-title");
    const bool virtualTitle = argc == 2 && !wcscmp(argv[1], L"--virtual-title");
    const bool floatingTitle = argc == 2 && !wcscmp(argv[1], L"--floating-title");
    const bool bannerTitle = argc == 2 && !wcscmp(argv[1], L"--banner-title");
    const bool panes = argc == 2 && !wcscmp(argv[1], L"--pane-title");
    const bool navigation = argc == 2 && !wcscmp(argv[1], L"--navigation-title");
    const bool wholePages = argc == 2 && !wcscmp(argv[1], L"--whole-pages");
    if (!dialogFiles && !rowCapture && !splitFiles && !stripNotice && !bounded && !confirmedComponent && !twoRows && !clientNotice && !dragBand && !foreground && !shadedTitle && !virtualTitle && !floatingTitle && !bannerTitle && !panes && !wholePages && !navigation && !transient && !insetComponent && !titlePaints && !selectedComponent && !visibleLayer && !layer && !compact && !wrapped && !component && !stack && !notice && !wizard && !tabTitle && !named && !group && !nested && !pages && !actions && argc != 3) return 2;
    CPaintManagerUI::SetInstance(GetModuleHandle(nullptr));
    WNDCLASS wc{};
    wc.hInstance = GetModuleHandle(nullptr);
    wc.lpszClassName = L"DuiTest";
    wc.lpfnWndProc = Window::Proc;
    RegisterClass(&wc);
    try {
        if (dialogFiles) return CheckDialogFiles(argv[2],argv[3],argv[4]);
        if (rowCapture) return CheckRowCapture();
        if (splitFiles) return CheckSplitFiles(argv[2], argv[3]);
        if (stripNotice) return CheckStripNotice();
        if (bounded) return CheckBoundedNotice();
        if (confirmedComponent) return CheckConfirmedComponent();
        if (twoRows) return CheckTwoRowHeading();
        if (clientNotice) return CheckClientNotice();
        if (dragBand) return CheckDragBand();
        if (wholePages) return CheckWholePages();
        if (foreground) return CheckForeground();
        if (shadedTitle) return CheckShadedTitle();
        if (virtualTitle) return CheckVirtualTitle();
        if (floatingTitle) return CheckFloatingTitle();
        if (bannerTitle) return CheckBannerTitle();
        if (panes) return CheckPanes();
        if (navigation) return CheckNavigation();
        if (transient) return CheckTransientPress();
        if (insetComponent) return CheckInsetComponent();
        if (titlePaints) return CheckTitlePaints();
        if (selectedComponent) return CheckSelectedComponent();
        if (visibleLayer) return CheckVisibleLayer();
        if (layer) return CheckLayer();
        if (argc == 3 && !wcscmp(argv[1], L"--header") && !wcscmp(argv[2], L"pages")) return CheckHeaderPages();
        if (compact) return CheckCompactComponent();
        if (wrapped) return CheckWrappedNotice();
        if (component) return CheckComponent();
        if (argc == 3 && !wcscmp(argv[1], L"--confirmed-input")) {
            auto xml = Read(argv[2]);
            Window host(nullptr, 0, L"account_close_button");
            host.ownsTitle = true;
            host.adapter.reset();
            host.Set(xml.c_str());
            auto* original = host.Find(host.dialogClose.c_str());
            auto* action = host.Row()->GetItemAt(0);
            auto* editor = host.Find(L"editor");
            editor->SetText(L"editing");
            const auto body = editor->GetPos();
            auto center = [](CControlUI* item) {
                const auto box = item->GetPos();
                return POINT{(box.left + box.right) / 2, (box.top + box.bottom) / 2};
            };
            auto click = [&](POINT pt) {
                auto at = MAKELPARAM(pt.x, pt.y);
                SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
                SendMessage(host.handle, WM_LBUTTONUP, 0, at);
            };
            auto old = center(original);
            Check(host.manager.FindControl(old) == original, "reference close has its original target");
            host.adapter.reset(new Title(host.manager, host.dialogClose.c_str(), L"", {}, &Window::Confirm));
            host.Paint();
            auto* red = host.Key(Close);
            Check(red && host.manager.FindControl(center(red)) == red &&
                host.manager.FindControl(center(action)) == action &&
                !dynamic_cast<CButtonUI*>(host.manager.FindControl(old)), "separate action and red hits, old hit removed");
            click(old);
            Check(host.events.empty(), "old area sends nothing");
            click(center(action));
            Check(host.events.size() == 1 && host.lastSender == action, "mode button pointer input preserved");
            click(center(red));
            Check(host.events.size() == 2 && host.lastSender == original, "close pointer input routed once");
            const auto pos = center(red);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pos.x, pos.y));
            host.ownsTitle = false;
            SendMessage(host.handle, WM_LBUTTONUP, 0, MAKELPARAM(pos.x, pos.y));
            Check(host.events.size() == 2, "ownership revoked during press cancels close");
            host.adapter->Refresh();
            host.Paint();
            auto now = editor->GetPos();
            Check(EqualRect(&body, &now) && host.Find(L"editor") == editor && editor->GetText() == L"editing",
                "editor identity, value and layout preserved");
            Check(host.manager.FindControl(old) == original && original->IsEnabled(), "original hit restored");
            click(old);
            Check(host.events.size() == 3 && host.lastSender == original, "one original close after release");
            return 0;
        }
        if (stack) {
            auto xml = Read(argv[2]);
            Window owner(nullptr, 0, argv[3]);
            owner.ownsTitle = true;
            owner.Set(xml.c_str());
            auto* reference = owner.Find(argv[3]);
            Check(!owner.Key(Close) && reference->IsEnabled() && reference->IsVisible(),
                "unconfirmed stack leaves original close");
            Window host(owner.handle, 0, argv[3]);
            host.ownsTitle = true;
            host.adapter.reset(new Title(host.manager, argv[3], L"", {}, &Window::Confirm));
            host.Set(xml.c_str());
            Check(host.firstValid && host.Valid() && GetWindow(host.handle, GW_OWNER) == owner.handle,
                "owned stack first paint at row start");
            auto* row = host.Row();
            auto* red = host.Key(Close);
            auto* fixed = row->GetItemAt(1);
            auto* fill = row->GetItemAt(2);
            auto* original = host.Find(argv[3]);
            auto* editor = host.Find(L"editor");
            editor->SetText(L"editing");
            const auto base = owner.Find(L"editor")->GetPos(), now = editor->GetPos();
            const auto width = fixed->GetFixedWidth();
            Check(width > 0 && width == owner.Row()->GetItemAt(0)->GetFixedWidth() && !fill->GetFixedWidth() &&
                fixed->GetWidth() == width && EqualRect(&base, &now), "both original spacers and body layout retained");
            auto center = [](CControlUI* item) {
                auto b = item->GetPos();
                return POINT{(b.left+b.right)/2, (b.top+b.bottom)/2};
            };
            Check(host.manager.FindControl(center(red)) == red &&
                !dynamic_cast<CButtonUI*>(host.manager.FindControl(center(reference))) &&
                red->Activate() && host.events.size() == 1 && host.lastSender == original,
                "replacement hit only, original command once");
            original->SetEnabled(false);
            Check(!red->IsEnabled() && !red->Activate(), "disabled close reflected");
            original->SetEnabled(true);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && host.Key(Close) == red && row->GetItemAt(0) == fixed &&
                row->GetItemAt(1) == fill, "mirror keeps both spacers and same light at physical left");
            auto* root = static_cast<CContainerUI*>(host.manager.GetRoot());
            auto* page = static_cast<CContainerUI*>(root->GetItemAt(0));
            for (auto* group : {page, root}) {
                group->GetItemAt(1)->SetVisible(true);
                Check(!red->Activate() && host.events.size() == 1, "visible sibling blocks stale command before paint");
                host.Paint();
                Check(!host.Key(Close) && original->IsVisible() && original->IsEnabled(), "ambiguous stack restores close");
                group->GetItemAt(1)->SetVisible(false);
                host.Paint();
                red = host.Key(Close);
                Check(host.Valid() && editor->GetText() == L"editing", "single visible column resumes without replacing input");
            }
            auto* primary = page->GetItemAt(0);
            auto* other = static_cast<CVerticalLayoutUI*>(page->GetItemAt(page->GetCount()-1));
            auto* otherRow = static_cast<CHorizontalLayoutUI*>(other->GetItemAt(0));
            auto* caption = otherRow->GetItemAt(0);
            auto* second = otherRow->GetItemAt(1);
            const int textWidth = caption->GetFixedWidth();
            primary->SetVisible(false);
            other->SetVisible(true);
            Check(!red->Activate() && second != original && second->GetName() == original->GetName(),
                "same name cannot redirect pending close");
            host.Paint();
            Check(host.Valid() && host.Row() == otherRow && host.Key(Close)->Source() == second &&
                caption->GetWidth() >= textWidth && caption->GetText() == L"Title" &&
                host.Key(Close)->Activate() && host.events.size() == 2 && host.lastSender == second,
                "alternate text title expands and uses only current sender");
            other->SetVisible(false);
            host.Paint();
            Check(!host.Key(Close) && caption->GetFixedWidth() == textWidth && otherRow->GetCount() == 2,
                "no active state restores caption width and removes light");
            primary->SetVisible(true);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->Source() == original && editor->GetText() == L"editing",
                "return to original state preserves input and sender");
            fixed->SetFixedWidth(root->GetFixedWidth());
            host.Paint();
            Check(!host.Key(Close) && original->IsVisible(), "reject insufficient space");
            fixed->SetFixedWidth(width);
            host.Paint();
            Check(host.Valid(), "width recovery");
            host.paints = 0;
            host.Set(xml.c_str());
            Check(host.firstValid && host.Valid() && host.Key(Close)->Activate() &&
                host.events.size() == 3 && host.lastSender == host.Find(argv[3]), "replacement skin first paint and sender");
            host.adapter.reset();
            host.Paint();
            Check(host.Row()->GetCount() == 3 && host.Find(argv[3])->IsVisible() &&
                host.Find(argv[3])->IsEnabled() && owner.Find(argv[3]) == reference, "owned window rollback only");
            return 0;
        }
        if (argc == 3 && !wcscmp(argv[1], L"--confirmed-row")) {
            const auto base = std::wstring(argv[2]) + L"/";
            auto mode = Read((base + L"mode.xml").c_str());
            auto next = Read((base + L"mode-next.xml").c_str());
            auto spacer = Read((base + L"spacer.xml").c_str());
            Window owner(nullptr, 0, L"account_close_button");
            owner.Set(mode.c_str());
            Check(!owner.Key(Close) && owner.Find(L"account_close_button")->IsEnabled(),
                "no caption metadata or host confirmation leaves original row");
            Window host(owner.handle, 0, L"account_close_button");
            host.ownsTitle = true;
            host.adapter.reset(new Title(host.manager, host.dialogClose.c_str(), L"", {}, &Window::Confirm));
            host.Set(mode.c_str());
            Check(host.firstValid && host.Valid() && GetWindow(host.handle, GW_OWNER) == owner.handle &&
                !host.manager.GetCaptionRect().bottom, "confirmed owned title first paint without caption rectangle");
            auto* red = host.Key(Close);
            auto* row = host.Row();
            auto* action = dynamic_cast<CButtonUI*>(row->GetItemAt(1));
            auto* original = host.Find(host.dialogClose.c_str());
            auto* editor = host.Find(L"editor");
            auto* gap = row->GetItemAt(2);
            Check(action && action->IsVisible() && action->IsEnabled() &&
                action->GetPos().left >= red->GetPos().right && action->Activate() &&
                host.lastSender == action, "leading mode switch has separate space and sender");
            Check(red->Activate() && host.lastSender == original && host.events.size() == 2,
                "one original close and one unrelated action");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && host.Key(Close) == red && row->GetItemAt(0) == action &&
                !original->IsVisible() && !original->IsEnabled(), "mirror moves the same light beside live switch");
            host.ownsTitle = false;
            Check(!red->Activate() && host.events.size() == 2, "revoked host role before refresh");
            Check(!host.adapter->Refresh() && original->IsVisible() && original->IsEnabled() &&
                row->GetCount() == 3 && row->GetItemAt(0) == action && action->Activate(),
                "withdrawal restores the exact row, preserves mode switch");
            host.ownsTitle = true;
            host.adapter->Refresh();
            host.Paint();
            Check(host.Valid(), "title ownership restored");
            gap->SetFixedWidth(60);
            Check(!host.Key(Close)->Activate(), "no activation with a constrained spacer before paint");
            host.Paint();
            Check(!host.Key(Close) && original->IsVisible() && original->IsEnabled() &&
                host.Find(L"editor") == editor && editor->GetText() == L"preserve", "invalid layout restores input and command");
            gap->SetFixedWidth(0);
            host.Paint();
            Check(host.Valid(), "original spacer becomes flexible again");
            host.paints = 0;
            host.Set(next.c_str());
            auto* current = host.Find(host.dialogClose.c_str());
            Check(host.firstValid && host.Valid() && host.Key(Close)->Source() == current &&
                host.Key(Close)->Activate() && host.lastSender == current, "second skin and original close on first paint");
            Check(host.Row()->GetItemAt(0)->Activate() && host.lastSender == host.Row()->GetItemAt(0) &&
                host.Find(L"editor")->GetText() == L"preserve", "new leading action and input still work");
            host.adapter.reset();
            host.Paint();
            Check(current->IsVisible() && current->IsEnabled() && host.Row()->GetCount() == 3 &&
                !owner.Key(Close), "independent child rollback");

            Window single(owner.handle, WS_EX_LAYOUTRTL, L"oobe_dlg_close");
            single.ownsTitle = true;
            single.adapter.reset(new Title(single.manager, single.dialogClose.c_str(), L"", {}, &Window::Confirm));
            single.Set(spacer.c_str());
            Check(single.firstValid && single.Valid() && single.Key(Close)->Activate() &&
                single.lastSender == single.Find(single.dialogClose.c_str()), "sole column in horizontal skin and spacer");
            auto* skin = dynamic_cast<CContainerUI*>(single.manager.GetRoot());
            skin->SetFixedWidth(skin->GetFixedWidth() - 1);
            Check(!single.Key(Close)->Activate() && !single.adapter->Refresh() &&
                single.Find(single.dialogClose.c_str())->IsEnabled(), "partial-width skin rejected before command");
            return 0;
        }
        if (argc == 3 && !wcscmp(argv[1], L"--horizontal-pages")) {
            auto xml = Read(argv[2]);
            Window owner;
            Window host(owner.handle, WS_EX_LAYOUTRTL, L"closebtn");
            host.Set(xml.c_str());
            auto* root = dynamic_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
            auto* page = dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(0));
            auto* header = dynamic_cast<CVerticalLayoutUI*>(page->GetItemAt(0));
            auto* detail = root->GetItemAt(1);
            auto* close = dynamic_cast<Command*>(host.Find(L"closebtn"));
            auto* back = host.Find(L"lastpage");
            auto* editor = host.Find(L"editor0");
            auto* red = host.Key(Close);
            auto edge = [&] {
                if (!host.Valid()) return false;
                auto bounds = host.Key(Close)->GetPos();
                return (GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
                    ? bounds.right == root->GetPos().right : bounds.left == root->GetPos().left;
            };
            Check(host.firstValid && edge() && red && red->Source() == close && !host.Key(Minimize) &&
                  GetWindow(host.handle, GW_OWNER) == owner.handle, "first paint: nested caption alone at mirrored root edge");
            auto originalBody = editor->GetPos();
            editor->SetText(L"kept");
            Check(red->Activate() && host.lastSender == close && host.events.size() == 1, "original close notified once");
            detail->SetVisible(true);
            Check(!red->Activate() && host.events.size() == 1, "overlapping pages block stale close before paint");
            host.Paint();
            Check(!host.Key(Close) && !close->Mounted(), "two visible panes restore original control");
            page->SetVisible(false);
            host.Paint();
            Check(!host.Key(Close) && !host.Key(Minimize) && back->IsVisible() && back->IsEnabled() &&
                  back->Activate() && host.lastSender == back && host.events.size() == 2,
                  "detail action remains a page command");
            detail->SetVisible(false);
            page->SetVisible(true);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(edge() && editor->GetText() == L"kept", "return to ordinary direction and preserve editor");
            auto size = host.manager.GetInitSize();
            auto resize = [&](int width) {
                SetWindowPos(host.handle, nullptr, 0, 0, width, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                host.Paint();
            };
            resize(size.cx + 120);
            Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible(), "resize withdraws partial header");
            resize(size.cx);
            Check(edge(), "resize restores full header");
            int full = header->GetFixedWidth();
            header->SetFixedWidth(full / 2);
            host.Paint();
            Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled(), "local header rejected");
            header->SetFixedWidth(full);
            host.Paint();
            Check(edge() && host.Key(Close)->Activate() && host.lastSender == close && host.events.size() == 3,
                  "full-width header recovers");
            host.adapter.reset();
            host.Paint();
            auto finalBody = editor->GetPos();
            Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() &&
                  EqualRect(&originalBody, &finalBody) && editor->GetText() == L"kept", "detach restores header and body");
            return 0;
        }
        if (argc == 3 && !wcscmp(argv[1], L"--pending-command")) {
            Window host;
            host.Set(Read(argv[2]).c_str());
            auto* close = dynamic_cast<Command*>(host.Find(L"closebtn"));
            auto* mini = dynamic_cast<Command*>(host.Find(L"minbtn"));
            auto* red = host.Key(Close);
            auto* yellow = host.Key(Minimize);
            auto* header = host.Row();
            Check(host.firstValid && red && yellow && close && mini && red->Source() == close &&
                  yellow->Source() == mini, "initial role identities and left edge");
            // Keep both controls alive and visible to the app. The manager
            // has not yet delivered the paint that reconciles the new skin.
            close->SetName(L"minbtn");
            mini->SetName(L"closebtn");
            const bool wrongRed = red->Activate(), wrongYellow = yellow->Activate();
            printf("pending role swap red=%d yellow=%d notifications=%zu\n",
                   wrongRed, wrongYellow, host.events.size());
            fflush(stdout);
            Check(!wrongRed && !wrongYellow && host.events.empty(), "pending swap rejects both stale commands");
            host.Paint();
            Check(host.Valid() && host.Key(Close)->Source() == mini && host.Key(Minimize)->Source() == close &&
                  host.Key(Close)->Activate() && host.lastSender == mini && host.events.size() == 1,
                  "new close source alone receives the command");
            header->SetFixedWidth(230);
            Check(!host.Key(Close)->Activate() && host.events.size() == 1,
                  "partial title rejects a click before the next layout");
            host.Paint();
            Check(!host.Key(Close) && close->IsEnabled() && mini->IsEnabled(),
                  "ineligible row restores native commands");
            header->SetFixedWidth(0);
            host.Paint();
            Check(host.Valid() && host.Key(Minimize)->Activate() && host.lastSender == close &&
                  host.Find(L"menu")->Activate() && host.Find(L"editor")->GetText() == L"preserve" &&
                  host.events == std::vector<std::wstring>{L"closebtn", L"minbtn", L"menu"},
                  "full row restores latest minimize, original menu and editor");
            host.adapter.reset();
            Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible() &&
                  mini->IsEnabled() && mini->IsVisible(), "detach retains replacement roles");
            return 0;
        }
        if (argc == 3 && !wcscmp(argv[1], L"--fragments")) {
            CheckFragments(argv[2]);
            return 0;
        }
        if (notice) {
            CheckNotice(argv[2], argv[3], argv[4]);
            return 0;
        }
        if (wizard) {
            const auto xml = Read(argv[2]);
            Window owner;
            owner.Set(xml.c_str());
            Window host(owner.handle, 0, argv[3], L"", argv[4]);
            host.adapter.reset(new Title(host.manager, argv[3], L"", {argv[4], argv[5]}));
            host.Set(xml.c_str());
            auto* tabs = dynamic_cast<CTabLayoutUI*>(host.manager.GetRoot());
            Check(tabs && tabs->GetCount() == 4 && host.firstValid && !owner.Key(Close),
                  "owned wizard first paint, undeclared owner unchanged");
            auto* red = host.Key(Close);
            auto* first = red->Source();
            auto bounds = red->GetPos();
            POINT pt{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
            Check(host.manager.FindControl(pt) == red, "welcome hits red in original row");
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pt.x, pt.y));
            SendMessage(host.handle, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
            Check(host.lastSender == first && host.events.size() == 1,
                  "welcome close forwarded once");
            Check(tabs->SelectItem(1, false) && !red->Activate(), "silent switch cancels previous close");
            host.Paint();
            Check(host.Valid() && !first->Mounted() && host.Key(Close)->Activate() &&
                host.lastSender == host.Key(Close)->Source() && host.lastSender->GetName() == argv[4] &&
                host.lastSender->GetVirtualWnd() == tabs->GetItemAt(1)->GetVirtualWnd() &&
                host.events.size() == 2, "custom page keeps original virtual sender");
            auto* edit = host.Find(L"Edit_InstallDir");
            edit->SetText(L"retained");
            Check(host.Find(L"Btn_Return")->Activate() && host.events.size() == 3,
                  "return command intact");
            red = host.Key(Close);
            auto* second = red->Source();
            Check(tabs->SelectItem(2) && !red->Activate(), "no stale close during progress");
            host.Paint();
            Check(!host.Key(Close) && !second->Mounted() && host.Find(L"Progress_Install")->IsVisible(),
                  "progress page has no title controls");
            host.alternateClose = argv[5];
            tabs->SelectItem(3);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->Activate() && host.lastSender->GetName() == argv[5] &&
                  host.events.size() == 4, "mirrored completion page routes its own close");
            host.alternateClose = argv[4];
            tabs->SelectItem(1);
            host.Paint();
            Check(host.Valid() && edit->GetText() == L"retained", "custom entry preserved on return");
            host.adapter.reset();
            host.Paint();
            Check(!host.Key(Close) && second->IsVisible() && second->IsEnabled() && second->Activate() &&
                  host.events.size() == 5, "original close restored");
            return 0;
        }
        if (tabTitle) {
            const auto xml = Read(argv[2]);
            Window owner;
            owner.Set(xml.c_str());
            Window host(owner.handle, 0, argv[3]);
            host.Set(xml.c_str());
            auto* tabs = dynamic_cast<CTabLayoutUI*>(host.manager.GetRoot());
            Check(tabs && tabs->GetCurSel() == 0 && !owner.Key(Close) && host.firstValid &&
                GetWindow(host.handle, GW_OWNER) == owner.handle, "selected page only on owned first paint");
            auto* first = host.Key(Close)->Source();
            auto* action = host.Row()->GetItemAt(1);
            auto* editor = host.Find(L"editor0");
            auto baseline = owner.Find(L"editor0")->GetPos(), body = editor->GetPos();
            editor->SetText(L"retained");
            Check(EqualRect(&baseline, &body) && action->GetPos().left >= host.Key(Close)->GetPos().right &&
                action->Activate() && host.lastSender == action && host.events.size() == 1,
                "body preserved and independent leading command works");
            Check(host.Key(Close)->Activate() && host.lastSender == first && host.events.size() == 2,
                "first close routed once");
            auto* oldLight = host.Key(Close);
            Check(tabs->SelectItem(1) && !oldLight->Activate(), "inactive command inert before next paint");
            host.Paint();
            Check(host.Valid() && !first->Mounted() && host.Key(Close)->Source() != first &&
                host.Key(Close)->Source()->GetName() == first->GetName(), "duplicate name belongs to selected page");
            auto* second = host.Key(Close)->Source();
            auto* red = host.Key(Close);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && red == host.Key(Close) && red->Activate() && host.lastSender == second &&
                host.events.size() == 3, "mirror reuses light and second close routed once");
            tabs->GetItemAt(0)->SetVisible(true);
            host.Paint();
            Check(!host.Key(Close) && !first->Mounted() && !second->Mounted(), "ambiguous pages withdrawn");
            tabs->GetItemAt(0)->SetVisible(false);
            tabs->SelectItem(0, false);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->Source() == first && editor->GetText() == L"retained",
                "silent selection restores original page and input on next paint");
            auto* skin = tabs->GetItemAt(0);
            int width = skin->GetFixedWidth();
            skin->SetFixedWidth(width/2);
            host.Paint();
            Check(!host.Key(Close) && first->IsVisible() && first->IsEnabled(), "partial page not claimed");
            skin->SetFixedWidth(0);
            host.Paint();
            Check(host.Valid(), "stretch page recovers");
            host.adapter.reset();
            host.Paint();
            Check(!host.Key(Close) && first->IsVisible() && first->IsEnabled() && !second->Mounted() &&
                action->IsEnabled() && first->Activate() && host.lastSender == first && host.events.size() == 4,
                "detach restores the native buttons and command");
            return 0;
        }
        if (actions) {
            const auto xml = Read(argv[2]);
            Window owner;
            owner.Set(xml.c_str());
            Window host(owner.handle, WS_EX_LAYOUTRTL, argv[3], argv[4], argv[5]);
            host.Set(xml.c_str());
            auto* root = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
            auto page = [&](int i) { return dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(i)); };
            auto currentGroup = [&]() -> DialogActions* {
                auto* row = host.Row();
                for (int i = 0; row && i < row->GetCount(); ++i)
                    if (auto* group = dynamic_cast<DialogActions*>(row->GetItemAt(i))) return group;
                return nullptr;
            };
            auto atEdge = [&]() {
                if (!host.Valid() || !host.Key(Minimize) || !host.Key(Minimize)->IsVisible() ||
                    !currentGroup() || currentGroup()->GetWidth() != 0) return false;
                auto red = host.Key(Close)->GetPos();
                return (GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
                    ? red.right == root->GetPos().right : red.left == root->GetPos().left;
            };
            auto invoke = [&](DialogActions* group, Role role, size_t count) {
                auto* expected = group->GetItemAt(role == Minimize ? 0 : 1);
                auto* key = host.Key(role);
                return key && key->Source() == expected && key->Activate() &&
                    host.lastSender == expected && host.events.size() == count;
            };
            auto* editor = host.Find(L"editor0");
            auto baseline = owner.Find(L"editor0")->GetPos(), body = editor->GetPos();
            Check(root && root->GetCount()==2 && page(0) && page(1) && host.firstValid && atEdge() &&
                EqualRect(&baseline, &body) && GetWindow(host.handle, GW_OWNER)==owner.handle,
                "mirrored direct header at window edge on first paint, editor unchanged");
            auto* first = currentGroup();
            Check(invoke(first, Minimize, 1) && invoke(first, Close, 2) && host.events[1]==argv[3],
                "direct header sends both commands once");
            editor->SetText(L"kept");
            page(0)->SetVisible(false);
            page(1)->SetVisible(true);
            host.Paint();
            auto* second = currentGroup();
            Check(atEdge() && first!=second && !first->Replaced() && second->Replaced() &&
                first->GetItemAt(0)->GetName() == second->GetItemAt(0)->GetName() &&
                invoke(second, Minimize, 3) && invoke(second, Close, 4) && host.events[3]==argv[5],
                "nested header uses its own same-name minimize and alternate close on page change");
            auto* close = second->GetItemAt(1);
            close->SetEnabled(false);
            Check(!host.Key(Close)->IsEnabled() && !host.Key(Close)->Activate() && invoke(second, Minimize, 5),
                "nested close state independent of minimize");
            close->SetName(L"undeclared");
            host.Paint();
            Check(!host.Key(Minimize) && !second->Replaced() && close->IsVisible() && !close->IsEnabled() &&
                second->GetItemAt(0)->IsEnabled(), "undeclared action restores the group with its latest state");
            close->SetName(argv[5]);
            close->SetEnabled(true);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle,GWL_EXSTYLE) & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(atEdge() && invoke(second, Close, 6), "ordinary left edge after restoration and direction change");
            auto* header = page(1)->GetItemAt(0);
            header->SetFixedWidth(320);
            host.Paint();
            Check(!second->Replaced() && close->IsVisible() && !host.Key(Close),
                "partial detail panel cannot claim the window title");
            header->SetFixedWidth(0);
            page(1)->SetVisible(false);
            page(0)->SetVisible(true);
            host.Paint();
            Check(atEdge() && invoke(first, Minimize, 7) && editor->GetText()==L"kept",
                "return to original page preserves input and sender");
            host.adapter.reset();
            host.Paint();
            Check(!first->Replaced() && !second->Replaced() && first->GetItemAt(1)->IsVisible() &&
                first->GetItemAt(1)->IsEnabled() && first->GetWidth()==first->GetFixedWidth(),
                "detach restores the original group and declared width");
            return 0;
        }
        if (pages) {
            const auto xml = Read(argv[2]);
            auto* name = argv[3];
            Window owner;
            owner.Set(xml.c_str());
            Window host(owner.handle, WS_EX_LAYOUTRTL, name);
            host.Set(xml.c_str());
            auto* root = dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
            auto page = [&root](int i) { return dynamic_cast<CVerticalLayoutUI*>(root->GetItemAt(i)); };
            auto header = [&](int i) { return dynamic_cast<PageCloseRow*>(page(i)->GetItemAt(0)); };
            auto slot = [&](int i) { return dynamic_cast<CloseSlot*>(header(i)->GetItemAt(0)); };
            auto source = [&](int i) -> Command* {
                for (int j = 0; j < slot(i)->GetCount(); ++j)
                    if (auto* b = dynamic_cast<Command*>(slot(i)->GetItemAt(j))) return b;
                return nullptr;
            };
            Check(root && root->GetCount()==2 && page(0) && page(1) && header(0) && header(1) &&
                slot(0) && slot(1) && source(0) && source(1) && source(0)!=source(1) &&
                source(0)->GetName()==name && source(1)->GetName()==name, "two page-local commands with the same name");
            auto atEdge = [&](int i) {
                if (!host.Valid() || host.Key(Close)->Source()!=source(i) || slot(1-i)->GetCount()!=1 ||
                    source(1-i)->Mounted() || header(i)->GetWidth()!=root->GetWidth()) return false;
                auto red = host.Key(Close)->GetPos();
                return (GetWindowLongPtr(host.handle, GWL_EXSTYLE)&WS_EX_LAYOUTRTL)
                     ? red.right == root->GetPos().right : red.left == root->GetPos().left;
            };
            auto* editor = host.Find(L"editor1");
            auto baseline = owner.Find(L"editor1")->GetPos(), body = editor->GetPos();
            Check(!owner.Key(Close) && host.firstValid && atEdge(1) && EqualRect(&baseline,&body) &&
                GetWindow(host.handle,GW_OWNER)==owner.handle,"only visible page mounted on first mirrored paint, body unchanged");
            auto* second = source(1);
            auto* first = source(0);
            Check(host.Key(Close)->Activate() && host.events.size()==1 && host.lastSender==second, "second page receives its own command once");
            editor->SetText(L"kept");
            page(1)->SetVisible(false);
            page(0)->SetVisible(true);
            host.Paint();
            Check(atEdge(0) && host.Key(Close)->Activate() && host.lastSender==first && host.events.size()==2,
                "switch on first paint routes to first page, old slot restored");
            first->SetEnabled(false);
            Check(!host.Key(Close)->IsEnabled() && !host.Key(Close)->Activate(), "disabled active action stays disabled");
            first->SetEnabled(true);
            auto* pending = host.Key(Close);
            page(1)->SetVisible(true);
            Check(pending && pending->IsEnabled() && !pending->Activate() && host.events.size()==2,
                "both pages visible before paint reject the otherwise enabled close");
            first->SetEnabled(false);
            host.Paint();
            Check(!first->Mounted() && !second->Mounted() && first->IsVisible() && !first->IsEnabled() &&
                second->IsVisible() && second->IsEnabled(), "ambiguous visible pages restore both original commands");
            page(0)->SetVisible(false);
            host.Paint();
            Check(atEdge(1) && editor->GetText()==L"kept" && host.Key(Close)->IsEnabled(),
                "return keeps editor and independent command state");
            const auto width = header(1)->CHorizontalLayoutUI::GetFixedWidth();
            header(1)->SetFixedWidth(width/2);
            host.Paint();
            Check(!second->Mounted() && second->IsVisible() && !host.Key(Close), "partial header rejected");
            header(1)->SetFixedWidth(width);
            host.Paint();
            Check(atEdge(1), "full-width header reattached");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle,GWL_EXSTYLE) & ~WS_EX_LAYOUTRTL);
            SetWindowPos(host.handle,nullptr,0,0,width+160,500,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            slot(1)->SetPadding({220,0,12,0});
            host.Paint();
            Check(atEdge(1) && host.Key(Close)->Activate() && host.lastSender==second && host.events.size()==3,
                "ordinary left edge after direction, size and skin changes");
            host.adapter.reset();
            host.Paint();
            Check(!first->Mounted() && !second->Mounted() && second->IsVisible() && second->IsEnabled() &&
                slot(1)->GetPadding().left==220 && header(1)->GetFixedWidth()==width &&
                header(1)->GetWidth()==width && editor->GetText()==L"kept", "release restores latest padding, original width and input");
            host.adapter.reset(new Title(host.manager,name));
            host.Set(xml.c_str());
            root=dynamic_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
            Check(atEdge(1) && host.Key(Close)->Activate() && host.lastSender==source(1) && host.events.size()==4,
                "skin replacement uses only the new page's sender");
            return 0;
        }
        if (nested) {
            auto xml = Read(argv[2]);
            auto* name = argv[3];
            Window owner;
            owner.adapter.reset();
            owner.Set(xml.c_str());
            Window host(owner.handle, WS_EX_LAYOUTRTL, name);
            host.Set(xml.c_str());
            auto atEdge = [&] {
                auto* root = static_cast<CContainerUI*>(host.manager.GetRoot());
                if (!host.Valid()) return false;
                const auto pos = host.Key(Close)->GetPos();
                return GetWindowLongPtr(host.handle, GWL_EXSTYLE) & WS_EX_LAYOUTRTL
                    ? pos.right == root->GetPos().right - root->GetInset().right
                    : pos.left == root->GetPos().left + root->GetInset().left;
            };
            auto* source = host.Find(name);
            auto* editor = host.Find(L"editor");
            auto* row = host.Row();
            auto* slot = dynamic_cast<CloseSlot*>(row);
            auto* column = dynamic_cast<CloseColumn*>(source->GetParent());
            auto* red = host.Key(Close);
            auto body = editor->GetPos(), baseline = owner.Find(L"editor")->GetPos();
            Check(host.firstValid && atEdge() && GetWindow(host.handle, GW_OWNER) == owner.handle &&
                  EqualRect(&body, &baseline) && red->Source() == source, "owned mirror first paint at root edge, same body");
            Check(slot ? slot->GetWidth() == slot->GetParent()->GetWidth() :
                  (column && !column->GetWidth() && row->GetItemAt(0)->GetWidth() > 0),
                  "original slot fills title or vacant command column collapsed");
            Check(red->Activate() && host.events == std::vector<std::wstring>{name}, "one original close sender");
            source->SetVisible(false);
            host.Paint();
            Check(!red->IsVisible() && !red->Activate() && !source->IsVisible(), "hidden command cannot fire");
            source->SetVisible(true);
            source->SetEnabled(false);
            host.Paint();
            Check(atEdge() && red == host.Key(Close) && !red->IsEnabled() && !red->Activate(), "disabled command survives refresh");
            source->SetEnabled(true);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) & ~WS_EX_LAYOUTRTL);
            const auto size = host.manager.GetInitSize();
            SetWindowPos(host.handle, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (slot) slot->SetPadding({180,0,0,0});
            else row->SetInset({80,0,5,0});
            host.Paint();
            Check(atEdge() && host.Find(L"editor") == editor && editor->GetText() == L"preserve",
                  "normal direction after resize and skin spacing change, input retained");
            if (column) {
                auto* help = new CButtonUI;
                help->SetName(L"help");
                help->SetFixedHeight(16);
                Check(column->Add(help), "insert help into original column");
                host.Paint();
                Check(atEdge() && column->GetWidth() == column->GetFixedWidth() && help->GetWidth() > 0 &&
                    help->Activate() && host.events.back() == L"help", "mixed column keeps working help");
                column->Remove(help);
                host.Paint();
                Check(atEdge() && !column->GetWidth(), "empty column collapses after help removal");
            }
            host.adapter.reset();
            host.Paint();
            Check(source->IsVisible() && source->IsEnabled() && (slot ? slot->GetPadding().left == 180 :
                  row->GetInset().left == 80 && row->GetInset().right == 5 && column->GetWidth() == column->GetFixedWidth()),
                  "detach restores latest skin and command");
            host.adapter.reset(new Title(host.manager, name));
            host.Set(xml.c_str());
            Check(atEdge() && host.Key(Close)->Source() == host.Find(name), "first paint after tree replacement");
            return 0;
        }
        if (group) {
            auto xml = Read(argv[2]);
            auto* name = argv[3];
            auto* minimize = argc == 5 ? argv[4] : L"";
            Window owner(nullptr, WS_EX_LAYOUTRTL);
            const bool standard = CaptionRole(name) == Close;
            if (standard) owner.adapter.reset();
            owner.Set(xml.c_str());
            Check(!owner.Key(Close) && owner.Find(name)->IsEnabled(), "native reference retains its close command");
            Window host(owner.handle, WS_EX_LAYOUTRTL, standard ? L"" : name, standard ? L"" : minimize);
            host.Set(xml.c_str());
            auto* close = host.Find(name);
            auto* row = host.Row();
            auto* actions = dynamic_cast<DialogActions*>(close->GetParent());
            auto* caption = dynamic_cast<DialogLabel*>(row->GetItemAt(1));
            const RECT before = owner.Find(L"editor")->GetPos(), after = host.Find(L"editor")->GetPos();
            Check(host.firstValid && host.Valid() && host.Key(Close)->Source() == close &&
                GetWindow(host.handle, GW_OWNER) == owner.handle && EqualRect(&before, &after),
                "owned first paint, original body unchanged");
            if (standard && !caption) caption = dynamic_cast<DialogLabel*>(row->GetItemAt(0));
            if (standard) Check(actions && host.Key(Close)->GetPos().right == row->GetPos().right,
                "standard group reaches mirrored edge without a name override");
            if (actions) Check(actions->GetWidth() == 0 && actions->Replaced(), "only replaced group releases its width");
            if (actions && actions->GetCount()==3) {
                if (auto* gap = dynamic_cast<ActionGap*>(actions->GetItemAt(1))) {
                    gap->SetToolTip(L"Info");
                    host.Paint();
                    Check(!actions->Replaced() && actions->GetWidth()==actions->GetFixedWidth() &&
                        gap->GetWidth()>0 && gap->GetToolTip()==L"Info" && host.Valid(),
                        "repurposed inter-button spacer keeps its width and tooltip");
                    gap->SetToolTip(L"");
                    host.Paint();
                    Check(actions->Replaced() && !actions->GetWidth() && host.Valid(), "empty spacer releases the group again");
                }
            }
            if (auto* gap = dynamic_cast<DialogGap*>(row->GetItemAt(0))) {
                const int original = owner.Row()->GetItemAt(0)->GetFixedWidth();
                Check(!gap->GetFixedWidth() && original > 0 && row->GetItemAt(2)->GetFixedWidth() ==
                    owner.Row()->GetItemAt(2)->GetFixedWidth(), "only leading gap yields to native layout");
                const auto size = host.manager.GetInitSize();
                for (int width : {int(size.cx) + 150, int(size.cx) - 86, int(size.cx)}) {
                    SetWindowPos(host.handle, nullptr, 0, 0, width, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    host.Paint();
                    Check(host.Valid() && gap->GetWidth() > 0, "gap follows original row resize");
                }
                gap->SetMinWidth(12);
                host.Paint();
                Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() &&
                    gap->GetFixedWidth() == original, "constrained gap restores command");
                gap->SetMinWidth(0);
                host.Paint();
                Check(host.Valid() && !gap->GetFixedWidth(), "plain gap recovers");
                gap->SetToolTip(L"Help");
                host.adapter->Refresh();
                host.Paint();
                Check(!host.Key(Close) && close->IsEnabled() && gap->GetFixedWidth() == original &&
                    gap->GetToolTip() == L"Help", "repurposed gap retains tooltip and original width");
                gap->SetToolTip(L"");
                host.adapter->Refresh();
                host.Paint();
                Check(host.Valid(), "empty gap can host the layout again");
            }
            if (auto* space = dynamic_cast<CaptionSpace*>(row->GetItemAt(0))) {
                auto* blank = dynamic_cast<DialogLabel*>(row->GetItemAt(2));
                auto* red = host.Key(Close);
                auto* yellow = host.Key(Minimize);
                auto* editor = host.Find(L"editor");
                const int gap = owner.Row()->GetItemAt(0)->GetFixedWidth();
                Check(caption && blank && !blank->IsVisible() && blank->GetText().IsEmpty() &&
                    caption->IsVisible() && red && yellow && gap > 0, "two alternative caption labels");
                editor->SetText(L"keep input");
                caption->SetVisible(false);
                host.Paint();
                Check(host.Valid() && host.Key(Close)==red && host.Key(Minimize)==yellow &&
                    !space->GetFixedWidth() && space->GetWidth()>gap && !blank->IsVisible() &&
                    !close->IsEnabled(), "gap holds mirrored edge during empty caption frame");
                blank->SetVisible(true);
                host.Paint();
                Check(host.Valid() && host.Key(Close)==red && space->GetFixedWidth()==gap &&
                    blank->GetWidth()>gap && blank->GetText().IsEmpty() && !caption->IsVisible(),
                    "placeholder receives remainder without changing source text");
                blank->SetVisible(false);
                caption->SetText(L"New title");
                caption->SetVisible(true);
                host.Paint();
                Check(host.Valid() && host.Key(Close)==red && caption->GetText()==L"New title" &&
                    space->GetWidth()==gap && editor->GetText()==L"keep input", "caption returns and editor survives");
                caption->SetVisible(false);
                space->SetToolTip(L"Help");
                host.Paint();
                Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible() &&
                    space->GetFixedWidth()==gap, "repurposed leading layout restores commands");
                space->SetToolTip(L"");
                host.Paint();
                Check(host.Valid() && !space->GetFixedWidth(), "empty pair can reattach while both labels are hidden");
                caption->SetVisible(true);
                host.Paint();
            }
            if (caption) {
                const auto style = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
                const auto size = host.manager.GetInitSize();
                for (int width : {int(size.cx) + 132, int(size.cx) - 106}) {
                    SetWindowPos(host.handle, nullptr, 0, 0, width, size.cy, style);
                    host.Paint();
                    Check(host.Valid() && caption->GetWidth() > 0 &&
                        caption->GetPos().right <= host.Key(Close)->GetPos().left,
                        "label fills remainder on resize, no caption overlap");
                }
                SetWindowPos(host.handle, nullptr, 0, 0, size.cx, size.cy, style);
                host.Paint();
            }
            if (*minimize) {
                auto* source = host.Find(minimize);
                auto* key = host.Key(Minimize);
                Check(key && key->Source() == source && key->IsVisible() == owner.Find(minimize)->IsVisible(),
                    "minimize follows skin capability");
                source->SetVisible(!key->IsVisible());
                host.Paint();
                Check(host.Valid() && key == host.Key(Minimize) &&
                    key->IsVisible() != owner.Find(minimize)->IsVisible(), "live visibility without rebuilding buttons");
                source->SetVisible(true);
                host.Paint();
                Check(key->GetPos().right <= host.Key(Close)->GetPos().left && key->Activate() &&
                    host.events == std::vector<std::wstring>{minimize}, "yellow follows red and sends original minimize once");
            }
            const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->Activate() && host.events.back() == name &&
                host.events.size() == (*minimize ? 2u : 1u), "normal direction and close sender");
            if (standard) Check(host.Key(Close)->GetPos().left == row->GetPos().left,
                "ordinary title starts at the root content edge");
            if (actions) {
                auto* extra = new CButtonUI;
                extra->SetName(L"help");
                extra->SetFixedWidth(14);
                if (!actions->Add(extra)) throw std::runtime_error("add help");
                host.Paint();
                printf("mixed actions width=%d declared=%d help=%d\n", actions->GetWidth(), actions->GetFixedWidth(), extra->GetWidth());
                Check(!actions->Replaced() && actions->GetWidth() == actions->GetFixedWidth() &&
                    extra->GetPos().right <= row->GetPos().right && extra->GetWidth() > 0 &&
                    extra->IsVisible() && extra->IsEnabled() && extra->Activate() && host.events.back() == L"help",
                    "mixed group keeps native width and working help action");
                actions->Remove(extra);
                host.Paint();
                Check(actions->Replaced(), "pure group recovers after child removal");
            }
            host.Set(xml.c_str());
            Check(host.Valid() && host.Key(Close)->Source() == host.Find(name), "replaced title tree rebound");
            auto latestInset = owner.Row()->GetInset();
            if (dynamic_cast<ColumnTitle*>(host.Row())) {
                latestInset.left += 9;
                host.Row()->SetInset(latestInset);
                host.Paint();
                Check(host.Valid() && host.Key(Close)->GetPos().left == host.Row()->GetPos().left,
                    "skin inset update keeps the light at the left edge");
            }
            host.adapter.reset();
            host.Paint();
            Check(host.Row()->GetInset().left == latestInset.left &&
                host.Find(name)->IsEnabled() && host.Find(name)->IsVisible() &&
                (!*minimize || host.Find(minimize)->IsVisible() == owner.Find(minimize)->IsVisible()) &&
                host.Row()->GetCount() == owner.Row()->GetCount() &&
                host.Find(name)->GetParent()->GetWidth() == owner.Find(name)->GetParent()->GetWidth(),
                "detach restores group and visibility");
            return 0;
        }
        if (named) {
            const auto xml = Read(argv[2]);
            const auto* name = argv[3];
            Window owner(nullptr, WS_EX_LAYOUTRTL);
            owner.Set(xml.c_str(), nullptr, true);
            if (dynamic_cast<SoloTitle*>(owner.Row())) {
                Window host(owner.handle, WS_EX_LAYOUTRTL, name);
                host.Set(xml.c_str());
                auto* row = dynamic_cast<SoloTitle*>(host.Row());
                auto* source = dynamic_cast<Command*>(host.Find(name));
                auto* root = host.manager.GetRoot();
                auto* editor = host.Find(L"editor");
                const int width = row->GetFixedWidth();
                const auto original = row->GetPadding();
                auto atEdge = [&] {
                    if (!host.Valid() || !source->Mounted() || row->GetWidth()!=root->GetWidth()) return false;
                    auto red = host.Key(Close)->GetPos();
                    return GetWindowLongPtr(host.handle,GWL_EXSTYLE) & WS_EX_LAYOUTRTL ?
                        red.right==root->GetPos().right : red.left==root->GetPos().left;
                };
                Check(source && !source->IsVisible() && !source->Mounted() && !host.Key(Close) &&
                    row->GetCount()==1 && GetWindow(host.handle,GW_OWNER)==owner.handle,
                    "optional close initially hidden, no replacement or spacer");
                source->SetVisible(true);
                owner.Find(name)->SetVisible(true);
                host.Paint();
                owner.Paint();
                auto baseline = owner.Find(L"editor")->GetPos(), after = editor->GetPos();
                auto* space = dynamic_cast<MirrorSpace*>(row->GetItemAt(0));
                Check(!owner.Key(Close) && owner.Find(name)->IsVisible() && atEdge() &&
                    EqualRect(&baseline,&after) && space && !space->IsMouseEnabled() &&
                    !space->IsKeyboardEnabled() && !space->IsEnabled(), "first visible paint at mirrored edge, body unchanged");
                Check(host.Key(Close)->Activate() && host.events.size()==1 && host.lastSender==source,
                    "optional command uses original sender once");
                editor->SetText(L"kept");
                source->SetVisible(false);
                host.Paint();
                Check(!host.Key(Close) && !source->Mounted() && !source->IsVisible() && row->GetCount()==1 &&
                    row->GetFixedWidth()==width && row->GetPadding().right==original.right,
                    "skin hides command and restores fixed row without a spacer");
                source->SetEnabled(false);
                source->SetVisible(true);
                SetWindowPos(host.handle,nullptr,0,0,width+120,420,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
                host.Paint();
                Check(atEdge() && !host.Key(Close)->IsEnabled() && !host.Key(Close)->Activate(),
                    "visible disabled command follows resize");
                source->SetEnabled(true);
                SetWindowLongPtr(host.handle,GWL_EXSTYLE,GetWindowLongPtr(host.handle,GWL_EXSTYLE)&~WS_EX_LAYOUTRTL);
                host.Paint();
                Check(atEdge() && row->GetCount()==2 && host.Key(Close)->Activate() && host.events.size()==2,
                    "normal direction removes spacer and preserves command");
                row->SetFixedWidth(width/2);
                host.Paint();
                Check(!source->Mounted() && source->IsVisible() && row->GetCount()==1,
                    "partial panel restores original command");
                row->SetFixedWidth(width);
                row->SetPadding({0,0,16,0});
                host.Paint();
                Check(atEdge() && editor->GetText()==L"kept", "full title recovers without touching input");
                host.adapter.reset();
                host.Paint();
                Check(row->GetCount()==1 && row->GetFixedWidth()==width && row->GetPadding().right==16 &&
                    source->IsEnabled() && source->IsVisible(), "detach keeps latest skin and current visibility");
                return 0;
            }
            Check(!owner.Key(Close) && owner.Find(name)->IsEnabled() && owner.Find(name)->IsVisible(),
                "same skin without declared close remains native");
            Window host(owner.handle, WS_EX_LAYOUTRTL, name);
            host.Set(xml.c_str(), nullptr, true);
            auto* row = host.Row();
            auto* source = host.Find(name);
            auto* red = host.Key(Close);
            auto* editor = host.Find(L"editor");
            auto* page = row->GetParent();
            auto* slot = dynamic_cast<CloseSlot*>(row);
            auto* label = slot ? nullptr : row->GetItemAt(0);
            const auto count = owner.Row()->GetCount();
            const RECT expectedBody = owner.Find(L"editor")->GetPos(), currentBody = editor->GetPos();
            Check(host.firstValid && host.Valid() && red->Source() == source &&
                row->GetPos().right == page->GetPos().right && GetWindow(host.handle, GW_OWNER) == owner.handle &&
                EqualRect(&currentBody, &expectedBody),
                "mirrored owned first paint at page edge and same body bounds");
            auto* shell = static_cast<CContainerUI*>(host.manager.GetRoot());
            if (shell->GetCount() == 2) {
                auto* hint = shell->GetItemAt(1);
                Check(hint->IsFloat() && !hint->IsVisible(),"original floating hint initially hidden");
                hint->SetText(L"help");
                hint->SetVisible(true);
                host.Paint();
                const auto shown = editor->GetPos();
                Check(host.Valid() && red == host.Key(Close) && hint->IsVisible() &&
                    hint->GetText() == L"help" && EqualRect(&shown, &expectedBody), "hint visibility preserves title and content");
                hint->SetVisible(false);
                hint->SetFloat(false);
                shell->NeedUpdate();
                host.Paint();
                Check(!host.Key(Close) && source->IsVisible() && source->IsEnabled(), "in-flow sibling restores original command");
                hint->SetFloat(true);
                shell->NeedUpdate();
                host.Paint();
                red = host.Key(Close);
                Check(host.Valid() && red->Source() == source && shell->GetItemAt(1)==hint &&
                      hint->GetText()==L"help", "same floating hint and page recover without replacement");
            }
            auto* spaced = dynamic_cast<SpacedDialogRow*>(row);
            const bool direct = label && (count == 2 || spaced);
            if (dynamic_cast<FullDialogRow*>(row)) {
                Check(red->GetHeight() == source->GetFixedHeight() &&
                      red->GetPos().bottom <= host.manager.GetCaptionRect().bottom,
                      "lamp stays within the declared caption band");
                Check(!label->IsFloat() && !row->GetFixedWidth() && row->GetWidth() == page->GetWidth(),
                      "caption participates in full-width title flow");
                SetWindowPos(host.handle,nullptr,0,0,host.manager.GetInitSize().cx+90,
                    host.manager.GetInitSize().cy,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
                host.Paint();
                Check(host.Valid() && row->GetWidth()==page->GetWidth() && host.Key(Close)==red,
                      "mirrored row follows window resize");
            }
            if (spaced) {
                auto* gap = row->GetItemAt(1);
                Check(gap->GetFixedWidth() > 0 && gap->GetWidth() == owner.Row()->GetItemAt(1)->GetWidth() &&
                    !row->GetPadding().left && !row->GetFixedWidth(), "preserve fixed spacer and use entire original column");
                auto original = gap->GetFixedWidth();
                gap->SetFixedWidth(original * 2);
                host.Paint();
                Check(host.Valid() && gap->GetWidth() == original * 2 && row->GetItemAt(1) == gap,
                    "fixed spacer keeps its own sizing and identity");
            }
            if (label) Check(label->GetText() == L"Title" && label->GetWidth() >= owner.Row()->GetItemAt(0)->GetWidth() &&
                label->GetPos().right <= red->GetPos().left, direct ? "caption takes the remaining width" :
                "title retained before flexible spacer");
            if (direct) {
                Check(!label->GetFixedWidth() && owner.Row()->GetItemAt(0)->GetFixedWidth() > 0,
                    "caption width changed only in the adapted row");
                label->SetFixedWidth(180);
                host.Paint();
                Check(host.Valid() && !label->GetFixedWidth() && red == host.Key(Close),
                    "live caption width keeps the same edge light");
            }
            const auto rect = red->GetPos();
            const auto at = MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessage(host.handle, WM_LBUTTONUP, 0, at);
            Check(host.events == std::vector<std::wstring>{name}, "one click with original sender");
            editor->SetText(L"edited");
            source->SetEnabled(false);
            Check(!red->IsEnabled() && !red->Activate(), "disabled command cannot fire");
            source->SetEnabled(true);
            const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->IsEnabled() && row->GetPos().left == page->GetPos().left &&
                  (!label || row->GetItemAt(1) == label), "direction switch keeps title and left edge");
            const auto width = dynamic_cast<FullDialogRow*>(row) ? owner.Row()->GetFixedWidth() :
                spaced ? spaced->CHorizontalLayoutUI::GetFixedWidth() : row->GetFixedWidth();
            row->SetFixedWidth(Light::ButtonWidth);
            host.Paint();
            Check(!host.Key(Close) && source->IsVisible() && source->IsEnabled(), "reject partial title column");
            if (spaced) Check(row->GetPadding().left == owner.Row()->GetPadding().left &&
                row->GetFixedWidth() == Light::ButtonWidth, "restore original row padding and preserve new width");
            if (direct) Check(label->GetFixedWidth() == 180, "restore most recent caption width");
            if (dynamic_cast<FlowLabel*>(label)) Check(label->IsFloat(), "restore native floating caption");
            row->SetFixedWidth(width);
            host.Paint();
            Check(host.Valid() && editor->GetText() == L"edited", "same editor and input after layout recovery");
            host.Set(xml.c_str());
            Check(host.Valid() && host.Key(Close)->Source() == host.Find(name), "rebind to rebuilt skin");
            if (dynamic_cast<FullDialogRow*>(host.Row())) {
                auto* body = dynamic_cast<CVerticalLayoutUI*>(host.Row()->GetParent());
                auto* footer = dynamic_cast<CHorizontalLayoutUI*>(body->GetItemAt(body->GetCount()-1));
                if (footer && footer != host.Row()) {
                    for (int i = 0; i < footer->GetCount(); ++i) {
                        auto* action = dynamic_cast<CButtonUI*>(footer->GetItemAt(i));
                        if (!action) continue;
                        const auto before = host.events.size();
                        Check(action->IsVisible() && action->IsEnabled() && action->Activate() &&
                              host.events.size()==before+1 && host.lastSender==action && host.Valid(),
                              "footer command retains original sender after rebuild");
                    }
                }
            }
            auto* floating = dynamic_cast<FlowLabel*>(host.Row()->GetItemAt(1));
            if (floating) floating->SetFloat(false);
            host.adapter.reset();
            host.Paint();
            Check(host.Find(name)->IsVisible() && host.Find(name)->IsEnabled() &&
                (!direct || host.Row()->GetItemAt(0)->GetFixedWidth() == owner.Row()->GetItemAt(0)->GetFixedWidth()) &&
                host.Row()->GetPadding().left == owner.Row()->GetPadding().left &&
                host.Row()->GetFixedWidth() == owner.Row()->GetFixedWidth() &&
                host.Row()->GetCount() == count && host.Find(L"editor")->GetText() == L"preserve",
                "restore original title and command");
            if (floating) Check(!floating->IsFloat(), "keep latest skin flow on handback");
            return 0;
        }
        if (!wcscmp(argv[1], L"--dialog-row")) {
            auto xml = Read(argv[2]);
            Window owner;
            owner.Set(xml.c_str());
            Check(!owner.Key(Close) && owner.Find(L"account_close_button")->IsEnabled(), "unconfirmed command unchanged");
            Window host(owner.handle, 0, L"account_close_button");
            host.Set(xml.c_str());
            Check(host.Valid() && host.firstValid && !host.Key(Minimize) && !host.Key(Maximize) &&
                GetWindow(host.handle, GW_OWNER) == owner.handle, "owned dialog first paint");
            auto* original = host.Find(L"account_close_button");
            Check(host.Key(Close)->Source() == original && host.Key(Close)->Activate() &&
                host.events == std::vector<std::wstring>{L"account_close_button"}, "exact original command");
            auto* row = host.Row();
            auto* spacer = row->GetItemAt(1);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, GetWindowLongPtr(host.handle, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && row->GetItemAt(0) == spacer, "mirrored physical left");
            spacer->SetFixedWidth(80);
            host.Paint();
            Check(!host.Key(Close) && original->IsVisible() && original->IsEnabled(), "reject constrained spacer");
            spacer->SetFixedWidth(0);
            host.Paint();
            Check(host.Valid(), "stretch restored");
            host.Set(xml.c_str());
            Check(host.Valid() && host.Key(Close)->Source() == host.Find(L"account_close_button"), "new skin source");
            host.adapter.reset();
            host.Paint();
            Check(host.Find(L"account_close_button")->IsEnabled() && host.Find(L"account_close_button")->IsVisible() &&
                host.Row()->GetCount() == 2 && host.Find(L"editor")->GetText() == L"preserve", "restore input and row");
            return 0;
        }
        if (!wcscmp(argv[1], L"--split-flow")) {
            // Exercise normal-flow tabs in the split skin with an unmodified
            // instance of the same layout as the reference for body sizing.
            auto xml = Read(argv[2]);
            const auto tabs = xml.find(L"<TabLayout ");
            const auto end = xml.find(L'>', tabs);
            if (tabs == xml.npos || end == xml.npos) throw std::runtime_error("missing tab");
            xml.replace(tabs, end - tabs, L"<TabLayout name=\"tabList\"");
            Window original(nullptr, WS_EX_LAYOUTRTL);
            original.adapter.reset();
            original.Set(xml.c_str());
            Window host(original.handle, WS_EX_LAYOUTRTL);
            host.Set(xml.c_str());
            auto equalBody = [&]() {
                for (const auto* name : {L"tabList", L"editor", L"navigation"}) {
                    const auto before = original.Find(name)->GetPos();
                    const auto after = host.Find(name)->GetPos();
                    if (!EqualRect(&before, &after) || IsRectEmpty(&before)) return false;
                }
                return true;
            };
            auto atEdge = [&]() {
                return host.Valid() && host.Row()->GetPos().right == host.manager.GetRoot()->GetPos().right;
            };
            Check(host.firstValid && atEdge() && equalBody() && !original.Key(Close) &&
                GetWindow(host.handle, GW_OWNER) == original.handle,
                "mirrored owned flow title at first paint, original body and navigation bounds");
            auto* body = host.Find(L"tabList");
            auto* editor = host.Find(L"editor");
            editor->SetText(L"edited");
            auto change = [&](int width, int outer, int inner) {
                for (auto* window : {&original, &host}) {
                    auto* page = window->Find(L"tabList")->GetParent();
                    page->GetParent()->SetFixedWidth(outer);
                    page->SetFixedWidth(inner);
                    SetWindowPos(window->handle, nullptr, 0, 0, width, window->manager.GetRoot()->GetHeight(),
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    window->Paint();
                }
                return atEdge() && equalBody() && host.Find(L"editor") == editor && editor->GetText() == L"edited";
            };
            Check(change(1300, 850, 830) && change(965, 835, 850),
                "wide and narrow windows retain both original column constraints");
            Check(change(1210, 0, 800) && change(935, 0, 800) && change(1180, 820, 0),
                "flexible outer or inner column follows skin without changing body");
            Check(host.Find(L"navigation")->Activate() && host.Key(Close)->Activate() &&
                host.events == std::vector<std::wstring>{L"navigation", L"btnClose"},
                "navigation and close preserve their own original senders");
            auto constraints = [&](RECT pad, int minimum, int maximum) {
                for (auto* window : {&original, &host}) {
                    auto* tabs = window->Find(L"tabList");
                    tabs->SetPadding(pad);
                    tabs->SetMinWidth(minimum);
                    tabs->SetMaxWidth(maximum);
                    window->Paint();
                }
                return atEdge() && equalBody();
            };
            Check(constraints({6, 0, 6, 0}, 0, 1100) && constraints({15, 0, 7, 0}, 200, 1100),
                "symmetric and asymmetric tab padding preserve original body and navigation");
            Check(change(965, 835, 850) && change(1100, 890, 815) && change(930, 0, 800),
                "padded body follows narrow, nested and flexible panes");
            Check(constraints({7, 0, 12, 0}, 210, 620) && change(1180, 820, 0),
                "body width limits remain independent of the full title");
            constraints({7, 0, 12, 0}, 812, 1100);
            Check(!host.Key(Close) && host.Find(L"btnClose")->IsVisible() && host.Find(L"btnClose")->IsEnabled(),
                "conflicting minimum restores original caption");
            Check(constraints({9, 0, 3, 0}, 160, 1100), "valid padding and minimum recover without replacing input");
            host.adapter.reset();
            host.Paint();
            Check(!host.Key(Close) && equalBody() && body->GetMinWidth() == original.Find(L"tabList")->GetMinWidth() &&
                body->GetMaxWidth() == original.Find(L"tabList")->GetMaxWidth() &&
                host.Find(L"btnClose")->IsVisible() && host.Find(L"btnClose")->IsEnabled() && editor->GetText() == L"edited",
                "detach restores latest constraints, input and original controls");
            return 0;
        }
        if (!wcscmp(argv[1], L"--split-mirrored")) {
            const auto xml = Read(argv[2]);
            Window owner;
            Window host(owner.handle, WS_EX_LAYOUTRTL);
            host.Set(xml.c_str());
            Check(host.firstValid && host.Valid() && GetWindow(host.handle, GW_OWNER) == owner.handle &&
                  host.Row()->GetPos().right == host.manager.GetRoot()->GetPos().right,
                  "fixed split owned mirror at physical edge on first paint");
            host.Set(xml.c_str());
            auto* root = static_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
            auto* pane = static_cast<CVerticalLayoutUI*>(root->GetItemAt(1));
            auto* page = static_cast<CVerticalLayoutUI*>(pane->GetItemAt(0));
            auto* body = page->GetItemAt(1);
            auto* source = host.Find(L"btnClose");
            Check(host.Valid() && host.Key(Close)->Source() == source &&
                  host.Key(Close)->Activate() && host.events == std::vector<std::wstring>{L"btnClose"},
                  "new mirrored skin and original close sender");
            auto percent = body->GetFloatPercent();
            percent.right = 0.25f;
            body->SetFloatPercent(percent);
            host.Paint();
            Check(!host.Key(Close) && source->IsEnabled() && source->IsVisible(),
                  "body with proportional width left intact");
            percent.right = 0;
            body->SetFloatPercent(percent);
            pane->SetFixedWidth(pane->CVerticalLayoutUI::GetFixedWidth() + 4);
            page->SetFixedWidth(page->CVerticalLayoutUI::GetFixedWidth() + 4);
            host.Paint();
            const int skinPane = pane->CVerticalLayoutUI::GetFixedWidth();
            const int skinPage = page->CVerticalLayoutUI::GetFixedWidth();
            Check(host.Valid() && !pane->GetFixedWidth() && !page->GetFixedWidth() && skinPane && skinPage,
                  "independent tab restores mirrored layout after skin update");
            host.adapter.reset();
            host.Paint();
            Check(!host.Key(Close) && source->IsEnabled() && source->IsVisible() &&
                  pane->GetFixedWidth() == skinPane && page->GetFixedWidth() == skinPage &&
                  host.Find(L"editor")->GetText() == L"preserve", "detach restores new skin widths and input");
            return 0;
        }
        if (!wcscmp(argv[1], L"--split")) {
            Window host;
            host.Set(Read(argv[2]).c_str());
            auto* root = static_cast<CHorizontalLayoutUI*>(host.manager.GetRoot());
            auto* pane = static_cast<CVerticalLayoutUI*>(root->GetItemAt(1));
            auto* page = static_cast<CVerticalLayoutUI*>(pane->GetItemAt(0));
            auto* close = host.Find(L"btnClose");
            auto* icon = dynamic_cast<TitleIcon*>(host.Find(L"icon"));
            auto* text = host.Find(L"caption");
            Check(host.firstValid && host.Valid() && icon && host.Row()->GetPos().left == root->GetPos().left &&
                  close->GetParent() != host.Row(), "split first paint, left row and original sender in other pane");
            Check(!icon->GetPadding().left && host.Key(Close)->GetPos().right <= icon->GetPos().left &&
                  icon->GetPos().right <= text->GetPos().left && text->GetPos().right <= host.Row()->GetPos().right,
                  "icon and caption fit original leading row");
            auto rect = host.Key(Close)->GetPos();
            const auto at = MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessage(host.handle, WM_LBUTTONUP, 0, at);
            Check(host.Find(L"navigation")->Activate() && host.events == std::vector<std::wstring>{L"btnClose",L"navigation"},
                  "one close dispatch and original navigation");
            auto padding = icon->CLabelUI::GetPadding();
            const auto original = padding.left;
            padding.left = 0;
            icon->SetPadding(padding);
            host.Paint();
            Check(!host.Key(Close) && close->IsEnabled() && close->IsVisible(), "no logo space preserves original dialog");
            padding.left = original + 3;
            icon->SetPadding(padding);
            host.Paint();
            Check(host.Valid() && icon->GetPadding().left == 0, "skin restores leading slot");
            const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex | WS_EX_LAYOUTRTL);
            host.Paint();
            auto* body = page->GetItemAt(1);
            const auto paneWidth = pane->CVerticalLayoutUI::GetFixedWidth();
            const auto pageWidth = page->CVerticalLayoutUI::GetFixedWidth();
            Check(paneWidth && pageWidth && host.Valid() && host.Row()->GetPos().right == root->GetPos().right &&
                  icon->GetPadding().left == padding.left, "fixed split mirror reaches left and restores latest icon padding");
            const auto bodyBounds = body->GetPos();
            const auto width = root->GetWidth();
            SetWindowPos(host.handle, nullptr, 0, 0, width + 180, root->GetHeight(),
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            host.Paint();
            const auto updatedBody = body->GetPos();
            Check(host.Valid() && root->GetWidth() > width && host.Row()->GetPos().right == root->GetPos().right &&
                  EqualRect(&bodyBounds, &updatedBody), "wider mirrored title follows edge, tab bounds unchanged");
            rect = host.Key(Close)->GetPos();
            const auto leftAt = MAKELPARAM((rect.left + rect.right)/2, (rect.top + rect.bottom)/2);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, leftAt);
            SendMessage(host.handle, WM_LBUTTONUP, 0, leftAt);
            Check(host.events == std::vector<std::wstring>{L"btnClose",L"navigation",L"btnClose"},
                  "mirrored split pointer routes once");
            pane->SetFixedWidth(paneWidth + 9);
            page->SetFixedWidth(pageWidth + 9);
            host.Paint();
            Check(host.Valid() && host.Row()->GetPos().right == root->GetPos().right, "mirror survives skin width change");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex);
            host.Paint();
            Check(host.Valid() && pane->GetFixedWidth() == paneWidth + 9 && page->GetFixedWidth() == pageWidth + 9,
                  "normal direction restores latest skin widths");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex | WS_EX_LAYOUTRTL);
            body->SetFloat(false);
            host.Paint();
            Check(host.Valid() && !close->IsEnabled() && !close->IsVisible() &&
                  body->GetWidth() == body->GetFixedWidth(),
                  "in-flow fixed tab retains its own size and split title");
            body->SetFloat(true);
            pane->SetFixedWidth(0);
            page->SetFixedWidth(0);
            host.Paint();
            Check(host.Valid() && host.Row()->GetPos().right == root->GetPos().right,
                  "stretch mirror uses original physical left slot");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex);
            host.Paint();
            Check(host.Valid() && host.Row()->GetCount() == 3, "light follows original leading row after direction switch");
            host.adapter.reset();
            Check(close->IsVisible() && close->IsEnabled() && host.Row()->GetCount()==2 &&
                  icon->GetPadding().left==padding.left && host.Find(L"editor")->GetText()==L"preserve",
                  "split detach restores source, input and latest skin");
            return 0;
        }
        if (!wcscmp(argv[1], L"--skin-edges")) {
            Window owner;
            owner.adapter.reset();
            const auto xml = Read(argv[2]);
            owner.Set(xml.c_str());
            Window host(owner.handle, WS_EX_LAYOUTRTL);
            host.Set(xml.c_str());
            auto* root = static_cast<CVerticalLayoutUI*>(host.manager.GetRoot());
            auto* row = dynamic_cast<ColumnTitle*>(host.Row());
            auto* red = host.Key(Close);
            auto* yellow = host.Key(Minimize);
            auto* green = host.Key(Maximize);
            auto* menu = host.Find(L"menu");
            auto* close = host.Find(L"closebtn");
            auto* editor = host.Find(L"editor");
            Check(row && red && yellow && green && host.firstValid && host.Valid() &&
                GetWindow(host.handle,GW_OWNER) == owner.handle, "owned root title at first paint");
            editor->SetText(L"keep input");
            const auto body = editor->GetPos();
            auto retained = [&] {
                auto rect = editor->GetPos();
                return host.Valid() && host.Key(Close)==red && host.Key(Minimize)==yellow &&
                    host.Key(Maximize)==green && !close->IsEnabled() && !close->IsVisible() &&
                    host.Find(L"menu")==menu && editor->GetText()==L"keep input" && EqualRect(&rect,&body);
            };
            row->SetInset({11,0,136,0});
            host.Paint();
            Check(retained() && row->GetInset().left==11 && !row->GetInset().right &&
                red->GetPos().right==root->GetPos().right && yellow->GetPos().right<=red->GetPos().left,
                "mirrored skin preserves opposite inset and same buttons at physical left");
            const auto ex = GetWindowLongPtr(host.handle,GWL_EXSTYLE);
            SetWindowLongPtr(host.handle,GWL_EXSTYLE,ex & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(retained() && !row->GetInset().left && row->GetInset().right==136 &&
                red->GetPos().left==root->GetPos().left && yellow->GetPos().left>=red->GetPos().right,
                "live direction change reorders original light objects without a second set");
            row->SetInset({86,0,13,0});
            host.Paint();
            Check(retained() && !row->GetInset().left && row->GetInset().right==13 &&
                menu->Activate() && host.lastSender==menu && host.events.size()==1,
                "reloaded skin leaves body and menu command intact");
            SetWindowLongPtr(host.handle,GWL_EXSTYLE,ex);
            host.Paint();
            Check(retained() && row->GetInset().left==86 && !row->GetInset().right &&
                red->Activate() && host.lastSender==close && host.events.size()==2,
                "mirror round trip keeps bindings and routes close once");
            root->SetInset({110,0,0,0});
            host.Paint();
            Check(!host.Key(Close) && close->IsVisible() && close->IsEnabled() &&
                row->GetInset().right==13 && menu->IsEnabled(), "offset root restores native commands");
            root->SetInset({});
            host.Paint();
            Check(host.Valid() && host.Key(Close)->GetPos().right==root->GetPos().right,
                "full-width root recovers at first paint");
            row->SetVisible(false);
            host.Paint();
            Check(!host.Key(Close) && !close->IsVisible() && row->GetInset().right==13,
                "hidden row has no replacement and retains its latest skin");
            row->SetVisible(true);
            host.Paint();
            Check(host.Valid() && host.Key(Close)->GetPos().right==root->GetPos().right &&
                editor->GetText()==L"keep input", "shown row resumes at the edge with input retained");
            host.adapter.reset();
            host.Paint();
            Check(close->IsVisible() && close->IsEnabled() && row->GetInset().left==86 &&
                row->GetInset().right==13 && row->GetCount()==owner.Row()->GetCount(),
                "detach restores latest skin and original count");
            return 0;
        }
        if (!wcscmp(argv[1], L"--mirror")) {
            Window host(nullptr, WS_EX_LAYOUTRTL);
            host.Set(Read(argv[2]).c_str());
            Check(host.firstValid && host.Valid(), "mirrored first paint physical left");
            auto* red = host.Key(Close);
            auto* yellow = host.Key(Minimize);
            Check(yellow && yellow->GetPos().right <= red->GetPos().left, "physical red then yellow");
            auto rect = red->GetPos();
            const auto at = MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessage(host.handle, WM_LBUTTONUP, 0, at);
            Check(host.events == std::vector<std::wstring>{L"closebtn"}, "mirrored pointer routes once");
            const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid(), "direction change returns to leading logical slot");
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex);
            host.Paint();
            Check(host.Valid(), "mirror restored without duplicate commands");
            host.Set(LR"(<Window><VerticalLayout><HorizontalLayout height="36"><Label width="90" />
                           <Button name="btnClose" width="25" /></HorizontalLayout></VerticalLayout></Window>)");
            Check(!host.Key(Close) && host.Find(L"btnClose")->IsEnabled(), "no flexible remainder rejected");
            host.Set(LR"(<Window><VerticalLayout><HorizontalLayout height="36"><Control />
                           <Control maxwidth="50" /><Button name="btnClose" width="25" />
                           </HorizontalLayout></VerticalLayout></Window>)");
            Check(!host.Key(Close) && host.Find(L"btnClose")->IsVisible(), "capped final stretch rejected");
            return 0;
        }
        if (!wcscmp(argv[1], L"--mirror-slot")) {
            Window host(nullptr, WS_EX_LAYOUTRTL);
            host.Set(Read(argv[2]).c_str());
            auto* slot = dynamic_cast<CloseSlot*>(host.Row());
            Check(slot && host.firstValid && host.Valid() && slot->GetChildAlign()==DT_RIGHT &&
                  slot->GetPos().right==slot->GetParent()->GetPos().right, "mirrored vertical slot first paint");
            auto rect = host.Key(Close)->GetPos();
            const auto at = MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
            SendMessage(host.handle, WM_LBUTTONDOWN, MK_LBUTTON, at);
            SendMessage(host.handle, WM_LBUTTONUP, 0, at);
            Check(host.events == std::vector<std::wstring>{L"btnClose"}, "slot routes original close once");
            const auto ex = GetWindowLongPtr(host.handle, GWL_EXSTYLE);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex & ~WS_EX_LAYOUTRTL);
            host.Paint();
            Check(host.Valid() && slot->GetChildAlign()==DT_LEFT, "slot follows normal direction");
            auto padding=slot->CVerticalLayoutUI::GetPadding();
            padding.left+=3; padding.right+=2;
            slot->SetPadding(padding);
            SetWindowLongPtr(host.handle, GWL_EXSTYLE, ex);
            host.Paint();
            Check(host.Valid() && !slot->GetPadding().right && slot->GetCount()==2,
                  "slot follows new skin and mirror without duplicate lights");
            slot->SetChildAlign(DT_CENTER);
            host.Paint();
            Check(!host.Key(Close) && host.Find(L"btnClose")->IsVisible() && slot->GetChildAlign()==DT_CENTER,
                  "incompatible alignment releases slot");
            slot->SetChildAlign(DT_LEFT); host.Paint();
            Check(host.Valid(), "slot recovers on alignment update");
            host.adapter.reset();
            Check(slot->GetChildAlign()==DT_LEFT && slot->GetPadding().left==padding.left &&
                  slot->GetPadding().right==padding.right && host.Find(L"btnClose")->IsEnabled() &&
                  host.Find(L"editor")->GetText()==L"preserve", "slot restores latest skin and input");
            return 0;
        }
        Window main;
        if (!wcscmp(argv[1], L"--close-slot")) {
            main.Set(Read(argv[2]).c_str());
            auto* slot = dynamic_cast<CloseSlot*>(main.Row());
            Check(slot && main.firstValid && main.Valid() && !main.Key(Minimize) && !main.Key(Maximize),
                "native vertical close slot first paint");
            auto inset = slot->CVerticalLayoutUI::GetPadding();
            Check(inset.left > 0 && slot->GetPadding().left == 0 &&
                slot->GetPos().left == slot->GetParent()->GetPos().left, "left edge of existing title");
            Check(main.Key(Close)->Activate() && main.events == std::vector<std::wstring>{L"btnClose"},
                "single original close notification");
            inset.left += 5;
            slot->SetPadding(inset);
            main.Paint();
            Check(main.Valid() && !slot->GetPadding().left, "skin refresh preserves left edge");
            slot->SetFixedWidth(90);
            main.Paint();
            Check(!main.Key(Close) && main.Find(L"btnClose")->IsVisible() &&
                slot->GetPadding().left == inset.left, "narrow slot restores latest skin");
            slot->SetFixedWidth(0);
            main.Paint();
            Check(main.Valid(), "full slot rebind");
            main.adapter.reset();
            Check(slot->GetPadding().left == inset.left && main.Find(L"btnClose")->IsEnabled() &&
                main.Find(L"editor")->GetText() == L"preserve", "release preserves skin and input");
            return 0;
        }
        main.Set(Read(argv[1]).c_str());
        Check(main.firstValid, "main first manager paint, leftmost in original row, original actions blocked");
        auto* menu = main.Find(L"menu");
        Check(menu && menu->Activate(), "original menu still active");
        Check(main.Key(Minimize) && main.Key(Minimize)->Activate(), "minimize");
        Check(main.Key(Maximize) && main.Key(Maximize)->Activate(), "maximize");
        main.Paint();
        Check(main.Valid() && !main.Key(Maximize)->IsVisible() && main.Key(Restore)->IsVisible() &&
            main.Key(Restore)->Activate(), "switch to original restore action");
        main.Paint();
        Check(main.events == std::vector<std::wstring>{L"menu", L"minbtn", L"maxbtn", L"restorebtn"},
            "original sender and exact command counts");
        auto* close = main.Find(L"closebtn");
        close->SetEnabled(false);
        Check(!main.Key(Close)->IsEnabled() && !main.Key(Close)->Activate(), "disable follows source");
        close->SetEnabled(true);
        close->SetVisible(true);
        Check(main.Key(Close)->IsEnabled() && main.Valid(), "refresh cannot re-enable original");
        close->SetMouseEnabled(false);
        Check(!main.Key(Close)->IsMouseEnabled(), "source mouse capability");
        close->SetMouseEnabled(true);
        main.Row()->SetVisible(false);
        main.Paint();
        main.Row()->SetVisible(true);
        main.Paint();
        Check(main.Valid(), "title hide and show");
        auto* input = main.Find(L"editor");
        Check(input && input->GetText() == L"preserve", "untouched input");
        {
            Window owned(main.handle);
            owned.Set(Read(argv[2]).c_str());
            Check(owned.firstValid && GetWindow(owned.handle, GW_OWNER) == main.handle, "owned first paint");
            Check(!owned.Key(Minimize)->IsVisible() && owned.Key(Close)->Activate() &&
                owned.events == std::vector<std::wstring>{L"closebtn"}, "owned close only");
            owned.adapter.reset();
            Check(!owned.Key(Close) && owned.Find(L"closebtn")->IsEnabled() &&
                !owned.Find(L"minbtn")->IsVisible() && main.Valid(), "independent detach");
        }
        main.Set(Read(argv[2]).c_str());
        Check(main.Valid(), "template replacement");
        main.Row()->SetFixedWidth(230);
        main.Paint();
        Check(!main.Key(Close) && main.Find(L"closebtn")->IsVisible(), "partial row rejected");
        main.Row()->SetFixedWidth(0);
        main.Paint();
        Check(main.Valid(), "full row recovers");
        main.Find(L"closebtn")->SetEnabled(false);
        main.adapter.reset();
        Check(!main.Key(Close) && main.Find(L"closebtn")->IsVisible() &&
            !main.Find(L"closebtn")->IsEnabled(), "release preserves latest capability");
        main.adapter.reset(new Title(main.manager));
        main.Set(L"<Window><VerticalLayout><HorizontalLayout height=\"36\"><Button name=\"closebtn\"/>"
                 L"<Button name=\"btnClose\"/></HorizontalLayout></VerticalLayout></Window>");
        Check(!main.Key(Close) && main.Find(L"btnClose")->IsVisible(), "ambiguous commands rejected");
        main.Set(L"<Window><VerticalLayout><HorizontalLayout height=\"36\"><VerticalLayout />"
                 L"<HorizontalLayout><Button name=\"btnClose\" float=\"true\"/></HorizontalLayout>"
                 L"</HorizontalLayout></VerticalLayout></Window>");
        Check(!main.Key(Close), "floating control rejected");
        main.Set(LR"(<Window><VerticalLayout><HorizontalLayout height="36"><VerticalLayout>
                     <Label text="first line" /><Button name="btnClose" /></VerticalLayout>
                     </HorizontalLayout></VerticalLayout></Window>)");
        Check(!main.Key(Close), "second-line action rejected");
        main.Set(L"<Window><VerticalLayout><HorizontalLayout height=\"36\"><Label />"
                 L"<Button name=\"btnClose\"/></HorizontalLayout></VerticalLayout></Window>");
        Check(main.Valid(), "alternate naming and close-only row");
        printf("PASS DuiLib title lifecycle\n");
    } catch (const std::exception& e) {
        fprintf(stderr, "FAIL %s\n", e.what());
        return 1;
    }
}
