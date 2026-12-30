#pragma once
#include "txgui-standard-contract.h"
#include "../../txgui-window.h"

// Reproduce the two original branches with owned GF objects. The dimensions
// below describe the fixture. The integration never sees these rectangles.
namespace txsplittest {
using namespace txrowtest;
using txdialogtest::DialogOwner;
using txstandardtest::StandardOwner;

struct SplitOwner : StandardOwner {
    Node root{}, sidebar{}, header{}, title{}, content{}, extra{};
    bool rejectContent{}, fit = true;
    DialogOwner Frame(Node parent) const {
        return {{stacks, layout, set, leading, parent}, order};
    }
    bool Contains(Node parent, Node child) const {
        if (parent == leading || parent == trailing) return Owner::Contains(parent, child);
        return Frame(parent).Contains(parent, child);
    }
    bool Append(Node parent, Node item) { return Frame(parent).Append(parent, item); }
    bool Remove(Node parent, Node item) {
        if (parent == leading) return Owner::Remove(parent, item);
        return Frame(parent).Remove(parent, item);
    }
    bool Insert(Node stack, unsigned slot, Node child) {
        return !(rejectContent && child == content) && Owner::Insert(stack, slot, child);
    }
    bool RestoreMember(Node parent, Node item, Node before) {
        if (!Append(parent, item)) return false;
        if (!before) return true;
        txorder::Snapshot state;
        if (!order.Capture(parent, state)) return false;
        for (auto chain : {&state.elements, &state.frames}) {
            auto& items = chain->items;
            auto where = std::find_if(items.begin(), items.end(), [&](auto& n) { return n.Get() == before; });
            if (where == items.end() || items.back().Get() != item) return false;
            std::rotate(where, items.end() - 1, items.end());
        }
        return order.Restore(state);
    }
    bool held{};
    bool HoldCaptionWidth(Node item) {
        if (item != trailing || FAILED(set(item,L"autoWidth",L"false"))) return false;
        held = true;
        return true;
    }
    bool ResumeCaptionWidth(Node item) {
        if (!held || item != trailing || FAILED(set(item,L"autoWidth",L"true"))) return false;
        held = false;
        return true;
    }
    bool TitleInset(Node item, int& inset) const {
        FrameState f{};
        if (!ReadFrame(item, f)) return false;
        inset = f.margin.left;
        return true;
    }
    bool SetTitleInset(Node item, int value) {
        FrameState f{};
        if (!ReadFrame(item, f)) return false;
        f.margin.left = value;
        return layout.Margin(item, f.margin);
    }
    template<class P, class R>
    bool SplitHeader(P const& p, R const& r) const {
        if (!edge || p.root != root || p.title != title || p.sidebar != sidebar ||
            p.header != header || p.content != content || r.leading != leading || r.commands != trailing ||
            !Contains(root, sidebar) || !Contains(root, title) || !Contains(trailing, extra)) return false;
        for (auto node : {root, title, header, sidebar, content, leading, trailing})
            if (!Ready(node)) return false;
        for (unsigned i = 0; i < sources.size(); ++i)
            if (sources[i] != r.buttons[i].original) return false;
        return true;
    }
    bool Fits() const {
        FrameState strip{}, outer{}, group{}, a{}, b{}, lamp{};
        return fit && ReadFrame(leading, strip) && ReadFrame(title, outer) && ReadFrame(trailing, group) &&
               ReadFrame(header, a) && ReadFrame(content, b) && ReadFrame(expectedFirst, lamp) &&
               outer.rect.left == 0 && lamp.rect.right > lamp.rect.left &&
               (leadingFromEnd ?
                    (strip.rect.right == outer.rect.right && lamp.rect.right == strip.rect.right - strip.rect.left &&
                     a.rect.right <= lamp.rect.left && b.rect.right <= a.rect.left &&
                     b.rect.left >= 0 && strip.rect.left >= group.rect.right && group.rect.left == 0) :
                    (!strip.rect.left && !lamp.rect.left &&
                     a.rect.left >= lamp.rect.right && b.rect.left >= a.rect.right &&
                     b.rect.right <= strip.rect.right && strip.rect.right <= group.rect.left)) &&
               a.rect.bottom <= outer.rect.bottom && b.rect.bottom <= outer.rect.bottom;
    }
    bool TakeInput(Node a, Node b) {
        return a == leading && b == trailing && Fits() && Owner::TakeInput(a, b);
    }
    template<class P, class R>
    bool SplitInput(P const&, R const&) const { return leased && Fits(); }
};

inline void Run(HMODULE gf, Node row) {
    using Binding = styler::txgui::SplitPaneTitle<SplitOwner>;
    auto image = reinterpret_cast<BYTE*>(gf);
    auto set = reinterpret_cast<Set>(GetProcAddress(gf, "?SetFrameAttribute@GFSpyFuncHelper@@YAJPAUIGFFrame@@PB_W1@Z"));
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto factory = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID fid{0xdda0ed51,0xb482,0x4a5b,{0xa2,0xb4,0x31,0xa3,0x17,0x68,0xcd,0x1d}};
    ComPtr<IClassFactory> frames;
    if (!Check(factory && set && SUCCEEDED(factory(fid, IID_PPV_ARGS(&frames))) && frames,
               "GF pane frame factory")) return;
    ComPtr<IUnknown> root, side, title, list, footer, label, search, tools, header, commands, content;
    ComPtr<IUnknown> extra, nav, close, minimize, zoom, red, yellow, green, newClose, newRed;
    for (auto item : {root.GetAddressOf(), side.GetAddressOf(), title.GetAddressOf(), list.GetAddressOf(),
                      footer.GetAddressOf(), label.GetAddressOf(), search.GetAddressOf(), tools.GetAddressOf()})
        if (FAILED(frames->CreateInstance(nullptr, IID_PPV_ARGS(item)))) { Check(false, "create panes"); return; }
    auto create = [](auto& n, auto const& id) {
        return FixtureFactory(id, id, reinterpret_cast<void**>(n.GetAddressOf())) && n;
    };
    if (!Check(create(header, StackPanelId) && create(commands, StackPanelId) && create(content, StackPanelId) &&
               create(newClose, ButtonId) && create(newRed, ButtonId) &&
               create(extra, ButtonId) && create(nav, ButtonId) && create(close, ButtonId) &&
               create(minimize, ButtonId) && create(zoom, ButtonId) && create(red, ButtonId) &&
               create(yellow, ButtonId) && create(green, ButtonId), "native stacks and independent buttons")) return;
    SplitOwner h{{{{txstack::Api(image), txlayout::Api(image), set, row, commands.Get()}, txorder::Api(image)}}};
    Binding::Parts p{root.Get(), side.Get(), header.Get(), footer.Get(), title.Get(), content.Get()};
    Binding::Row r{row, commands.Get()};
    r.buttons = {{{close.Get(), red.Get()}, {minimize.Get(), yellow.Get()}, {zoom.Get(), green.Get()}}};
    h.root = p.root; h.sidebar = p.sidebar; h.header = p.header; h.title = p.title; h.content = p.content;
    h.extra = extra.Get(); h.expectedFirst = red.Get();
    h.sources = {close.Get(), minimize.Get(), zoom.Get()};
    struct ReleaseTree {
        SplitOwner& h;
        ~ReleaseTree() {
            for (Node n : {h.leading, h.trailing, h.content, h.header}) {
                txstack::Snapshot stack;
                if (h.stacks.Capture(n, stack))
                    for (auto& item : stack.typed.items) h.stacks.Remove(n, item.Get());
            }
            for (Node n : {h.title, h.sidebar, h.root}) {
                txorder::Snapshot branch;
                if (h.order.Capture(n, branch))
                    for (auto& item : branch.frames.items) h.Remove(n, item.Get());
            }
        }
    } release{h};
    auto& l = h.layout;
    auto horizontal = [&](Node n) {
        auto table = *reinterpret_cast<void***>(n);
        return table[0x310/4] == image + 0x17ca90 &&
               SUCCEEDED(reinterpret_cast<Orientation>(table[0x310/4])(n, 1));
    };
    auto at = [&](Node n, int w, int ht, const wchar_t* anchor) {
        return l.Size(n,w,ht) && l.Anchor(n,anchor);
    };
    auto add = [&](Node n, Node child, unsigned i) { return h.stacks.InsertAt(n, child, i); };
    if (!Check(l.Size(p.root,1226,800) && at(p.sidebar,232,800,L"TOPLEFT") &&
        at(p.title,994,76,L"TOPLEFT,RIGHT") && h.SetTitleInset(p.title,232) &&
        at(p.header,200,32,L"TOPLEFT") && l.Margin(p.header,{18,23,0,0}) &&
        l.Size(label.Get(),200,32) && add(p.header,label.Get(),0) &&
        at(list.Get(),220,610,L"TOPLEFT") && l.Margin(list.Get(),{0,68,0,0}) &&
        at(footer.Get(),165,30,L"BOTTOMLEFT") &&
        horizontal(p.content) && at(p.content,1,76,L"TOPLEFT,BOTTOM") &&
        SUCCEEDED(set(p.content,L"autoWidth",L"true")) &&
        l.Size(search.Get(),263,33) && l.Size(nav.Get(),34,27) && l.Size(tools.Get(),185,30) &&
        l.Margin(nav.Get(),{33,0,0,0}) && l.Margin(search.Get(),{54,0,0,0}) &&
        add(p.content,nav.Get(),0) && add(p.content,search.Get(),1) && add(p.content,tools.Get(),2) &&
        horizontal(r.commands) && at(r.commands,0,76,L"RIGHTCENTER") &&
        SUCCEEDED(set(r.commands,L"autoWidth",L"true")) && l.Margin(extra.Get(),{5,0,6,0}) &&
        l.Size(newClose.Get(),62,56) && l.Size(newRed.Get(),20,20) &&
        l.Size(extra.Get(),30,30) && l.Size(minimize.Get(),40,56) && l.Size(zoom.Get(),40,56) &&
        l.Size(close.Get(),62,56) && add(r.commands,extra.Get(),0) && add(r.commands,minimize.Get(),1) &&
        add(r.commands,zoom.Get(),2) && add(r.commands,close.Get(),3) &&
        horizontal(row) && at(row,1,76,L"TOPLEFT") && SUCCEEDED(set(row,L"autoWidth",L"true")) &&
        l.Size(red.Get(),20,20) && l.Size(yellow.Get(),20,20) && l.Size(green.Get(),20,20) &&
        h.Append(p.root,p.sidebar) && h.Append(p.root,p.title) && h.Append(p.sidebar,list.Get()) &&
        h.Append(p.sidebar,p.header) && h.Append(p.sidebar,p.afterHeader) &&
        h.Append(p.title,r.commands) && h.Append(p.title,p.content) &&
        h.Arrange(p.root) && h.Arrange(p.sidebar) && h.Arrange(p.title) && h.Arrange(r.commands) &&
        h.Arrange(p.content), "prepare separate sidebar header, application content and mixed command group")) return;
    auto unchanged = [&] {
        return h.StackSequence(p.content,{nav.Get(),search.Get(),tools.Get()}) &&
               h.StackSequence(r.commands,{extra.Get(),minimize.Get(),zoom.Get(),close.Get()}) &&
               h.Ready(extra.Get()) && h.Ready(nav.Get()) && h.Ready(search.Get());
    };
    auto original = [&](int value) {
        int actual{};
        return h.Sequence(p.sidebar,{list.Get(),p.header,p.afterHeader}) &&
            h.Sequence(p.title,{r.commands,p.content}) && h.Unparented(row) && h.StackSequence(row,{}) &&
            h.TitleInset(p.title,actual) && actual == value && !h.leased && !h.held && unchanged() &&
            h.Ready(close.Get()) && h.Ready(minimize.Get()) && h.Ready(zoom.Get());
    };
    auto placement = [&](const wchar_t* phase) {
        std::wcout << phase;
        for (auto n : {p.root, p.title, r.leading, red.Get(), p.header, p.content, r.commands, extra.Get()}) {
            FrameState state{};
            if (!ReadFrame(n,state)) return false;
            std::wcout << L" [" << RectText(state.rect) << L"]";
        }
        std::wcout << std::endl;
        FrameState canvas{}, titleFrame{};
        return ReadFrame(p.root,canvas) && ReadFrame(p.title,titleFrame) &&
               titleFrame.rect.right == canvas.rect.right && titleFrame.rect.top == 0 &&
               titleFrame.rect.bottom == 76;
    };
    Binding binding(h);
    auto actionPosition = [&] {
        FrameState group{}, frame{}, button{};
        if (!ReadFrame(p.title,frame) || !ReadFrame(r.commands,group) || !ReadFrame(extra.Get(),button)) return LONG(-1);
        return frame.rect.left + group.rect.left + button.rect.left;
    };
    const auto baseline = actionPosition();
    if (!Check(placement(L"original") && original(232), "original native order and application actions")) return;
    h.rejectContent = true;
    Check(!binding.Mount(p,r) && original(232), "rollback if content migration fails");
    h.rejectContent = false;
    if (!Check(binding.Mount(p,r) && placement(L"attached") && h.Fits() && !h.premature && h.Retired(close.Get()) &&
               h.Retired(minimize.Get()) && h.Retired(zoom.Get()) &&
               h.StackSequence(row,{red.Get(),yellow.Get(),green.Get(),p.header,p.content}) &&
               unchanged(), "native leading lights then intact header and content, only original window keys retired")) return;
    Check(h.held && actionPosition() == baseline, "unrelated action in automatic trailing strip keeps original position");
    Check(binding.Invoke(red.Get()) && binding.Invoke(yellow.Get()) && binding.Invoke(green.Get()) &&
          h.invoked == h.sources && !binding.Invoke(extra.Get()) && !binding.Invoke(nav.Get()),
          "original window dispatch isolated from adjacent and navigation actions");
    auto writes = [&] { return h.skinCalls + h.layoutCalls + h.inputTakes + h.retireCalls; };
    auto before = writes();
    Check(binding.Refresh() && writes() == before, "stable refresh leaves native layout and input alone");
    Check(h.SetTitleInset(p.title,256) && !binding.Invoke(red.Get()) &&
          h.SetRetired(zoom.Get(),false) && binding.Refresh(true) && h.Retired(zoom.Get()) &&
          h.Fits() && actionPosition() == baseline && unchanged(), "new sidebar inset and revived window key reconciled before paint");
    Check(l.Size(search.Get(),310,33) && h.Arrange(p.content) && h.Arrange(row) &&
          binding.Refresh() && h.Fits() && actionPosition() == baseline && unchanged(),
          "native content width expands without repositioning the trailing action");
    Check(binding.Detach() && placement(L"restored") && original(256), "latest title inset and both original branches restored");
    h.fit = false;
    Check(!binding.Mount(p,r) && original(256), "refused input returns both branches and current commands");
    h.fit = true;
    Check(binding.Mount(p,r) && l.Size(p.root,900,800) && h.Arrange(p.root) && h.Arrange(p.title) &&
          !binding.Invoke(green.Get()) && !binding.Refresh() && original(256),
          "narrow layout never routes through an overlapping title");
    // The compiled template declares the content before the commands.
    // The saved live tree enumerates them in the opposite order.
    if (!Check(l.Size(p.root,1226,800) && h.Arrange(p.root) && h.Arrange(p.title) &&
               h.Remove(p.title,r.commands) && h.Append(p.title,r.commands) &&
               binding.Mount(p,r) && h.Sequence(p.title,{row,r.commands}) && h.Fits(),
               "reopen with content-first template and preserve sibling order")) return;
    auto next = r;
    next.buttons[0] = {newClose.Get(),newRed.Get()};
    h.expectedFirst = newRed.Get();
    h.sources[0] = newClose.Get();
    if (!Check(h.stacks.Remove(r.commands,close.Get()) && add(r.commands,newClose.Get(),3) &&
               !binding.Invoke(red.Get()) && binding.Rebind(next) && h.Ready(close.Get()) &&
               h.Retired(newClose.Get()) && !binding.Invoke(red.Get()) && binding.Invoke(newRed.Get()) &&
               h.invoked[0] == newClose.Get() && h.Ready(extra.Get()) && actionPosition() == baseline,
               "replace only close, reject stale red and keep the right action")) return;
    Check(binding.Detach() && h.Sequence(p.title,{p.content,r.commands}) && h.Ready(newClose.Get()) &&
          h.Sequence(p.sidebar,{list.Get(),p.header,p.afterHeader}) && !h.held && !h.leased,
          "content-first teardown restores current native members and auto width");

    Check(!binding.Mount(p,next,true) && h.Ready(newClose.Get()) && !h.held,
          "mirrored template without native anchors stays untouched");
    p.anchors = [](SplitOwner& host, Node first, Node last, bool rtl) {
        host.leadingFromEnd = rtl;
        return host.layout.Anchor(first, rtl ? L"TOPRIGHT" : L"TOPLEFT") &&
               host.layout.Anchor(last, rtl ? L"LEFTCENTER" : L"RIGHTCENTER");
    };
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"GF split title", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!Check(!!window, "create split title window")) return;
    styler::txgui::SplitPaneWindow<SplitOwner> route(h);
    h.invoked = {};
    route.SetCovered(true);
    bool mounted = route.Mount(window, p, next);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    Check(mounted && !route.Down(newRed.Get()) && !route.Invoke(yellow.Get()) &&
          !GetCapture() && h.Retired(newClose.Get()) && h.Ready(extra.Get()) && h.Fits(),
          "covered first show blocks pointer and keyboard while keeping the title");
    route.SetCovered(false);
    Check(route.Down(newRed.Get()) && route.Held(newRed.Get()) && !route.Held(yellow.Get()) &&
          !route.Held(nullptr) && !route.Up(yellow.Get()) && !route.Held(newRed.Get()) && !GetCapture() &&
          !h.invoked[0] && !h.invoked[1], "dragging across lights never transfers press feedback or command");
    bool down = route.Down(newRed.Get()) && GetCapture() == window;
    route.SetCovered(true);
    h.SetRetired(zoom.Get(),false);
    SendMessageW(window, WM_THEMECHANGED, 0, 0);
    Check(down && !GetCapture() && h.Retired(zoom.Get()) && !route.Invoke(green.Get()) &&
          actionPosition() == baseline && h.Ready(extra.Get()), "covered theme refresh preserves retired keys and unrelated action");
    before = writes();
    route.SetCovered(false);
    down = route.Down(newRed.Get());
    route.SetCovered(true);
    route.SetCovered(false);
    Check(down && !GetCapture() && !route.Up(newRed.Get()) && !h.invoked[0] && !h.invoked[1] &&
          !h.invoked[2] && before == writes(), "cover transition cancels held action without layout writes");
    down = route.Down(newRed.Get());
    h.SetRetired(zoom.Get(), false);
    SendMessageW(window, WM_SETTINGCHANGE, SPI_SETHIGHCONTRAST, 0);
    Check(down && !GetCapture() && !route.Up(newRed.Get()) && !h.invoked[0] &&
          h.Retired(zoom.Get()) && h.Ready(extra.Get()) && actionPosition() == baseline,
          "contrast refresh restores split controls and cancels close");
    RECT suggested{};
    down = route.Down(newRed.Get());
    h.SetRetired(zoom.Get(), false);
    GetWindowRect(window, &suggested);
    SendMessageW(window, WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&suggested));
    Check(down && !GetCapture() && !route.Up(newRed.Get()) && !h.invoked[0] &&
          h.Retired(zoom.Get()) && h.Ready(extra.Get()) && actionPosition() == baseline,
          "DPI refresh restores split controls without moving the business action");
    before = writes();
    constexpr UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    Check(route.Down(newRed.Get()) && GetCapture() == window &&
          SetWindowPos(window, nullptr, 0,0,0,0, keep | SWP_HIDEWINDOW) && !IsWindowVisible(window) &&
          SetWindowPos(window, nullptr, 0,0,0,0, keep | SWP_SHOWWINDOW) && IsWindowVisible(window) &&
          !GetCapture() && !route.Up(newRed.Get()) && !h.invoked[0] && before == writes() &&
          h.Retired(newClose.Get()) && h.Ready(extra.Get()) && actionPosition() == baseline,
          "split visibility cancels press without touching actions or layout");
    Check(!route.Down(extra.Get()) && !route.Down(red.Get()) && route.Down(newRed.Get()) &&
          route.Up(newRed.Get()) && h.invoked[0] == newClose.Get(), "fresh activation uses replacement command");
    const auto retires = h.retireCalls, releases = h.inputReleases;
    auto direction = [&](bool rtl) {
        auto style = GetWindowLongW(window, GWL_EXSTYLE);
        SetWindowLongW(window, GWL_EXSTYLE, rtl ? style | WS_EX_LAYOUTRTL : style & ~WS_EX_LAYOUTRTL);
        return h.leadingFromEnd == rtl && h.Fits() && !GetCapture() && !route.Up(green.Get()) &&
               !h.invoked[2] && h.retireCalls == retires && h.inputReleases == releases &&
               h.Retired(newClose.Get()) && h.Retired(zoom.Get()) && h.Ready(extra.Get()) && h.Ready(nav.Get());
    };
    Check(route.Down(green.Get()) && direction(true) &&
          h.StackSequence(row,{p.content,p.header,green.Get(),yellow.Get(),newRed.Get()}),
          "mirror keeps red at physical left and cancels the press without command handback");
    Check(route.Down(green.Get()) && direction(false) && actionPosition() == baseline,
          "return to original direction preserves header and trailing action");
    Check(route.Detach() && !h.leased && h.Ready(newClose.Get()), "detach before mirrored reopen");
    SetWindowLongW(window,GWL_EXSTYLE,GetWindowLongW(window,GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
    Check(route.Mount(window,p,next) && h.Fits() && h.leadingFromEnd &&
          route.Invoke(yellow.Get()) && h.invoked[1] == minimize.Get(), "mirrored mount with correct command identity");
    l.Anchor(row,L"TOPLEFT");
    l.Anchor(next.commands,L"RIGHTCENTER");
    SendMessageW(window, WM_THEMECHANGED, 0, 0);
    Check(h.Fits() && h.Ready(extra.Get()) && h.Retired(newClose.Get()), "mirrored theme restores both anchors");
    down = route.Down(green.Get());
    DestroyWindow(window);
    Check(down && !GetCapture() && !route.Up(green.Get()) && !h.invoked[2] && !h.leadingFromEnd &&
          h.Sequence(p.title,{p.content,r.commands}) && h.Sequence(p.sidebar,{list.Get(),p.header,p.afterHeader}) &&
          h.Ready(newClose.Get()) && h.Ready(minimize.Get()) && h.Ready(zoom.Get()) && !h.held && !h.leased,
          "destroy during press restores both branches and releases input");
}
} // namespace txsplittest
