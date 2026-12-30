#pragma once
#include "txgui-dialog-contract.h"

namespace txtooltest {
using namespace txrowtest;
using GetOrientation = HRESULT(STDMETHODCALLTYPE *)(Node, int*);

struct ToolOwner : Owner {
    GetOrientation orientation;
    std::array<ComPtr<IUnknown>, 17> items{};
    Node close{};
    FrameState baseline{};
    unsigned resized{};
    bool watching{};

    bool inputValid = true, held{}, failResume{}, loseInputOnResume{}, denyHold{};
    unsigned holds{}, resumes{};
    bool HoldToolWidth(Node stack) { return Hold(stack, L"autoWidth"); }
    bool HoldToolHeight(Node stack) { return Hold(stack, L"autoHeight"); }
    bool Hold(Node stack, const wchar_t* axis) {
        if (stack != leading || held || denyHold || FAILED(set(stack, axis, L"false"))) return false;
        held = true;
        ++holds;
        ObserveSize();
        return true;
    }
    bool ResumeToolWidth(Node stack) { return Resume(stack, L"autoWidth"); }
    bool ResumeToolHeight(Node stack) { return Resume(stack, L"autoHeight"); }
    bool Resume(Node stack, const wchar_t* axis) {
        if (failResume) { failResume = false; return false; }
        if (stack != leading || !held || FAILED(set(stack, axis, L"true"))) return false;
        held = false;
        ++resumes;
        if (loseInputOnResume) inputValid = false;
        ObserveSize();
        return true;
    }
    bool ToolOrder(Node stack, bool& fromEnd, unsigned& originals) const {
        fromEnd = leadingFromEnd;
        originals = static_cast<unsigned>(items.size()) + 1; // includes the retained close
        return stack == leading;
    }
    bool ToolInput(Node source, Node light) const {
        return inputValid && leased && source == close && light == expectedFirst;
    }
    bool SameToolSlot(Node source, Node light) const {
        // Test observations only. The host can compare its native size policies.
        FrameState a{}, b{};
        return ReadFrame(source, a) && ReadFrame(light, b) &&
               a.rect.right - a.rect.left == b.rect.right - b.rect.left &&
               a.rect.bottom - a.rect.top == b.rect.bottom - b.rect.top &&
               !a.margin.right && (leadingFromEnd ? !b.margin.right && a.margin.left == b.margin.left
                                                 : !b.margin.left && a.margin.left == b.margin.right) &&
               a.margin.top == b.margin.top && a.margin.bottom == b.margin.bottom;
    }
    bool SameToolColumnSlot(Node source, Node light) const {
        FrameState a{}, b{};
        return ReadFrame(source, a) && ReadFrame(light, b) &&
               a.rect.right - a.rect.left == b.rect.right - b.rect.left &&
               a.rect.bottom - a.rect.top == b.rect.bottom - b.rect.top &&
               !a.margin.left && !a.margin.right && !a.margin.bottom &&
               !b.margin.left && !b.margin.right && !b.margin.top && a.margin.top == b.margin.bottom;
    }
    bool ToolCaption(Node panel, Node source, Node light) const {
        return Strip(panel, source, light, 1);
    }
    bool ToolColumnCaption(Node panel, Node source, Node light) const {
        return Strip(panel, source, light, 0);
    }
    bool Strip(Node panel, Node source, Node light, int expected) const {
        txstack::Snapshot snapshot;
        int direction{};
        if (!edge || panel != leading || source != close || !Ready(panel) ||
            FAILED(orientation(panel, &direction)) || direction != expected ||
            !stacks.Capture(panel, snapshot)) return false;
        auto& children = snapshot.typed.items;
        // During a direction change the old light may be at either end.
        const size_t offset = light && !children.empty() && children.front().Get() == light;
        const size_t tail = light && !children.empty() && children.back().Get() == light;
        if (children.size() != items.size() + 1 + offset + tail ||
            children[offset + items.size()].Get() != source) return false;
        for (size_t i = 0; i < items.size(); ++i)
            if (children[i + offset].Get() != items[i].Get()) return false;
        // The typed list drives layout. Both other orders must also preserve
        // the original controls, including the native play/pause group.
        for (auto chain : {&snapshot.links.elements, &snapshot.links.frames}) {
            size_t i{};
            for (auto& node : chain->items) {
                if (node.Get() == light) continue;
                if (i > items.size() || node.Get() != (i == items.size() ? source : items[i].Get())) return false;
                ++i;
            }
            if (i != items.size() + 1) return false;
        }
        return true;
    }
    // Observe the native row after mutations too, in case a setter already
    // measured the new child before the host requested layout.
    bool ObserveSize() {
        if (!watching) return true;
        FrameState current{};
        if (!ReadFrame(leading, current)) { ++resized; return false; }
        if (!EqualRect(&current.rect, &baseline.rect)) ++resized;
        return true;
    }
    bool Insert(Node panel, unsigned index, Node child) {
        return Owner::Insert(panel, index, child) && ObserveSize();
    }
    bool Remove(Node panel, Node child) {
        return Owner::Remove(panel, child) && ObserveSize();
    }
    bool SetRetired(Node source, bool retire) {
        return Owner::SetRetired(source, retire) && ObserveSize();
    }
    bool Arrange(Node stack) {
        FrameState current{};
        if (!Owner::Arrange(stack) || !ReadFrame(stack, current)) return false;
        if (watching && !EqualRect(&current.rect, &baseline.rect)) ++resized;
        std::wcout << L"arrange=" << RectText(current.rect) << L" closeRetired=" << Retired(close) << std::endl;
        return true;
    }
};

// The original mixed strip remains centered inside its native Frame.
// Only the dedicated close moves into the outer layout.
struct CenterOwner : txdialogtest::DialogOwner {
    ToolOwner& original;
    bool reverse{}, anchoredRight{}, locked{}, room = true, input = true, autoBox{};
    bool failWidthRestore{};
    bool ToolAutoWidth(Node n) const { return autoBox && n == centered; }
    bool SetToolAutoWidth(Node n, bool value) {
        if (value && failWidthRestore) { failWidthRestore = false; return false; }
        if (n != centered || FAILED(set(n, L"autoWidth", value ? L"true" : L"false"))) return false;
        autoBox = value;
        return true;
    }
    bool CenteredToolLane(Node frame, Node center, Node tools, Node source, Node red) const {
        return frame == trailing && center == centered && tools == leading && source == close &&
               red == expectedFirst && !locked && room &&
               (Sequence(frame, {center}) || Sequence(frame, {red, center})) &&
               original.ToolCaption(tools, source, nullptr);
    }
    bool ToolFromEnd(Node) const { return reverse; }
    bool Anchor(Node lamp, const wchar_t* anchor) {
        anchoredRight = !wcscmp(anchor, L"TOPRIGHT");
        return (anchoredRight || !wcscmp(anchor, L"TOPLEFT")) && layout.Anchor(lamp, anchor);
    }
    bool AtToolEdge(Node frame, Node lamp) const {
        return reverse == anchoredRight && Sequence(frame, {lamp, centered});
    }
    bool TakeInput(Node frame, Node tools) {
        ++inputTakes;
        if (!accept || !AtToolEdge(frame, expectedFirst) || tools != leading) return false;
        return leased = true;
    }
    bool ToolInput(Node source, Node lamp) const {
        return leased && input && source == close && lamp == expectedFirst;
    }
    bool SetRetired(Node source, bool retire) {
        if (retire && (!leased || !AtToolEdge(trailing, expectedFirst))) premature = true;
        return SUCCEEDED(set(source, L"enable", retire ? L"false" : L"true")) &&
               SUCCEEDED(set(source, L"hidden", retire ? L"true" : L"false"));
    }
};

inline bool Centered(ToolOwner& owner, IClassFactory* factory, BYTE* image,
                     txdialogtest::DialogOwner& nested, Node play, Node pause) {
    using Title = styler::txgui::CenteredToolTitle<CenterOwner>;
    ComPtr<IUnknown> root, center, light;
    auto stack = owner.leading;
    auto set = owner.set;
    if (!Check(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&root))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&center))) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(light.GetAddressOf())),
               "centered tool window containers")) return false;
    auto frame = root.Get(), box = center.Get(), red = light.Get();
    CenterOwner host{{{txstack::Api(image), txlayout::Api(image), set, stack, frame}, txorder::Api(image)}, owner};
    host.close = owner.close;
    host.centered = box;
    host.expectedFirst = red;
    txdialogtest::DialogOwner inner{{txstack::Api(image), txlayout::Api(image), set, nullptr, box}, txorder::Api(image)};
    struct Cleanup {
        CenterOwner& host;
        txdialogtest::DialogOwner& inner;
        ~Cleanup() {
            // Resolve the original leading anchor while the parent still
            // participates in GF layout, before returning the stack.
            host.layout.Anchor(host.leading, L"TOPLEFT");
            inner.Arrange(host.centered);
            inner.Remove(host.centered, host.leading);
            host.Remove(host.trailing, host.centered);
        }
    } cleanup{host, inner};
    auto& l = host.layout;
    if (!Check(l.Size(frame, 800, 120) && l.Size(box, 520, 32) && l.Anchor(box, L"TOPCENTER") &&
               l.Anchor(stack, L"TOPCENTER") && l.Size(red, 20, 20) && inner.Append(box, stack) &&
               host.Append(frame, box) && host.Arrange(stack) && host.Arrange(box) && host.Arrange(frame),
               "nested command stack under original centered container")) return false;
    Title title(host, {frame, box, stack, host.close, red});
    auto stable = [&] {
        FrameState lamp{}, container{}, strip{}, parent{};
        if (!ReadFrame(red, lamp) || !ReadFrame(box, container) || !ReadFrame(stack, strip) ||
            !ReadFrame(frame, parent)) return false;
        std::wcout << L"center=" << RectText(container.rect) << L" tools=" << RectText(strip.rect)
                   << L" edge=" << RectText(lamp.rect) << std::endl;
        return (host.reverse ? lamp.rect.right == parent.rect.right : lamp.rect.left == 0) &&
               (host.reverse ? lamp.rect.left >= container.rect.right : lamp.rect.right <= container.rect.left) &&
               abs(container.rect.left + container.rect.right - parent.rect.right) <= 1 &&
               abs(strip.rect.left + strip.rect.right - (container.rect.right - container.rect.left)) <= 1 &&
               nested.Sequence(owner.items[2].Get(), {play, pause}) && host.Ready(play) && !host.Ready(pause) &&
               owner.ToolCaption(stack, owner.close, nullptr) && host.Retired(host.close) && !host.premature;
    };
    auto original = [&] {
        return !host.leased && host.Ready(host.close) && host.Unparented(red) &&
               host.Sequence(frame, {box}) && host.Sequence(box, {stack});
    };
    host.room = false;
    if (!Check(!title.Mount() && !host.inputTakes && original(), "no room leaves native close intact")) return false;
    host.room = true;
    host.accept = false;
    if (!Check(!title.Mount() && original(), "rejected input returns original centered tools")) return false;
    host.accept = true;
    if (!Check(title.Mount() && stable() && title.Invoke(red) && host.invoked[0] == host.close,
               "window edge outside centered tools, native close dispatch and play group preserved")) return false;
    for (bool rtl : {true, false}) {
        host.reverse = rtl;
        if (!Check(!title.Invoke(red) && title.Refresh() && stable() && title.Invoke(red),
                   "logical edge change rejects stale input and keeps centered actions")) return false;
    }
    if (!Check(host.Remove(frame, red) && host.SetRetired(host.close, false) && !title.Invoke(red) &&
               title.Refresh(true) && stable(), "skin refresh repairs removed light and revived source")) return false;
    host.locked = true;
    if (!Check(!title.Invoke(red) && !title.Refresh() && original(), "lock view gets no stray close")) return false;
    host.locked = false;
    if (!Check(title.Mount() && stable(), "unlock reuses native title")) return false;
    host.input = false;
    if (!Check(!title.Invoke(red) && !title.Refresh() && original(), "lost input returns centered command")) return false;
    host.input = true;
    // A second template sizes both the center container and its strip to content.
    if (!Check(l.Anchor(stack, L"TOPLEFT") && SUCCEEDED(set(box, L"autoWidth", L"true")) &&
               SUCCEEDED(set(box, L"autoHeight", L"true")) && host.Arrange(box) && host.Arrange(frame),
               "prepare content-sized center")) return false;
    host.autoBox = true;
    host.failWidthRestore = true;
    if (!Check(!title.Mount() && original() && host.autoBox, "failed center resize restores width and input"))
        return false;
    if (!Check(title.Mount() && stable(), "auto-sized center keeps light at window edge")) return false;
    auto layouts = host.layoutCalls;
    if (!Check(title.Refresh() && host.layoutCalls == layouts, "unchanged centered title skips layout")) return false;
    host.room = false;
    return Check(!title.Invoke(red) && !title.Refresh() && original(), "narrowed title releases close");
}

struct PanelOwner : CenterOwner {
    txdialogtest::DialogOwner& panel;
    bool Contains(Node parent, Node child) const {
        return parent == leading ? panel.Contains(parent, child) : CenterOwner::Contains(parent, child);
    }
    bool PanelLane(Node frame, Node center, Node tools, Node source, Node red) const {
        return frame == trailing && center == centered && tools == leading && source == close &&
               red == expectedFirst && room && !locked &&
               (Sequence(frame, {center}) || Sequence(frame, {red, center}));
    }
};

inline bool Layered(ToolOwner& owner, IClassFactory* factory, BYTE* image, Node red) {
    using Title = styler::txgui::LayeredPanelTitle<PanelOwner>;
    ComPtr<IUnknown> frames[6], actions[4];
    for (auto& f : frames)
        if (FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&f)))) return false;
    const auto frame = frames[0].Get(), box = frames[1].Get(), panel = frames[2].Get(),
               info = frames[3].Get(), normal = frames[4].Get(), hover = frames[5].Get();
    auto stack = owner.leading, close = owner.close;
    auto set = owner.set;
    auto make = [&](Node parent) {
        return txdialogtest::DialogOwner{{txstack::Api(image), txlayout::Api(image), set, nullptr, parent},
                                          txorder::Api(image)};
    };
    auto inner = make(panel), layers = make(box);
    PanelOwner host{{{{txstack::Api(image), txlayout::Api(image), set, panel, frame}, txorder::Api(image)}, owner}, inner};
    host.close = close;
    host.centered = box;
    host.expectedFirst = red;
    struct Cleanup {
        PanelOwner& host;
        txdialogtest::DialogOwner& layers;
        Node stack, normal, hover, info;
        ComPtr<IUnknown>* actions;
        ~Cleanup() {
            for (unsigned i=0; i<4; ++i)
                if (actions[i]) host.original.Remove(stack, actions[i].Get());
            host.layout.Anchor(stack, L"TOPLEFT");
            host.panel.Remove(host.leading, stack);
            host.panel.Remove(host.leading, info);
            host.panel.Remove(host.leading, host.close);
            layers.Remove(host.centered, host.leading);
            layers.Remove(host.centered, normal);
            layers.Remove(host.centered, hover);
            host.Remove(host.trailing, host.centered);
        }
    } cleanup{host, layers, stack, normal, hover, info, actions};
    auto& l = host.layout;
    for (unsigned i=0; i<4; ++i)
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(actions[i].GetAddressOf())) ||
            !l.Size(actions[i].Get(), 20, 20) || !owner.Insert(stack, i, actions[i].Get())) return false;
    if (!Check(l.Size(frame, 800, 90) && l.Size(box, 520, 64) && l.Anchor(box, L"TOPCENTER") &&
               l.Size(panel, 500, 60) && l.Anchor(panel, L"TOPLEFT") &&
               SUCCEEDED(set(panel, L"margin", L"10,2,10,2")) &&
               SUCCEEDED(set(panel, L"sizeAsParent", L"true")) &&
               l.Anchor(stack, L"LEFTCENTER") && l.Size(info, 180, 30) && l.Anchor(info, L"CENTER") &&
               l.Size(close, 20, 20) && l.Anchor(close, L"TOPRIGHT") && l.Size(red, 20, 20) &&
               SUCCEEDED(set(hover, L"hidden", L"true")) &&
               inner.Append(panel, info) && inner.Append(panel, stack) && inner.Append(panel, close) &&
               layers.Append(box, panel) && layers.Append(box, normal) && layers.Append(box, hover) &&
               host.Append(frame, box) && host.Arrange(stack) && host.Arrange(panel) &&
               host.Arrange(box) && host.Arrange(frame), "layered panel with inset close and four actions")) return false;
    Title title(host, {frame, box, panel, close, red, info, stack, normal, hover});
    FrameState originalInfo{}, originalActions{};
    if (!ReadFrame(info, originalInfo) || !ReadFrame(stack, originalActions)) return false;
    auto stable = [&] {
        FrameState lamp{}, parent{}, center{}, text{}, row{};
        return ReadFrame(frame,parent) && ReadFrame(box,center) && ReadFrame(red,lamp) &&
               ReadFrame(info,text) && ReadFrame(stack,row) && EqualRect(&text.rect,&originalInfo.rect) &&
               EqualRect(&row.rect,&originalActions.rect) &&
               (host.reverse ? lamp.rect.right == parent.rect.right && lamp.rect.left >= center.rect.right :
                               lamp.rect.left == 0 && lamp.rect.right <= center.rect.left) &&
               host.Sequence(box,{panel,normal,hover}) && host.Sequence(panel,{info,stack,close}) &&
               host.Retired(close) && !host.premature && host.leased &&
               owner.At(stack,0,actions[0].Get()) && owner.At(stack,1,actions[1].Get()) &&
               owner.At(stack,2,actions[2].Get()) && owner.At(stack,3,actions[3].Get());
    };
    auto returned = [&] { return host.Ready(close) && !host.leased && host.Unparented(red); };
    host.room = false;
    if (!Check(!title.Mount() && returned(), "layered panel requires free outer lane")) return false;
    host.room = true;
    if (!Check(title.Mount() && stable() && title.Invoke(red) && host.invoked[0] == close &&
               !title.Invoke(actions[0].Get()), "layered title keeps original action group and close route")) return false;
    const auto layouts = host.layoutCalls;
    if (!Check(SUCCEEDED(set(normal,L"hidden",L"true")) && SUCCEEDED(set(hover,L"hidden",L"false")) &&
               title.Refresh() && stable() && host.layoutCalls==layouts && host.Ready(hover) && !host.Ready(normal),
               "hover transition preserves status layers without extra layout")) return false;
    host.reverse = true;
    if (!Check(!title.Invoke(red) && title.Refresh() && stable(), "layered mirror changes only the outer edge")) return false;
    if (!Check(host.Remove(frame,red) && host.SetRetired(close,false) && !title.Invoke(red) &&
               title.Refresh(true) && stable(), "layered skin repair on same command")) return false;
    if (!Check(layers.Remove(box,hover) && !title.Invoke(red) && !title.Refresh() && returned(),
               "missing status layer revokes close before refresh")) return false;
    if (!Check(layers.Append(box,hover) && title.Mount() && stable(), "layered title returns with status layer")) return false;
    host.input = false;
    return Check(!title.Invoke(red) && !title.Refresh() && returned() && host.Sequence(panel,{info,stack,close}),
                 "covered panel releases input and restores original close");
}

inline void Run(HMODULE gf, Node stack, Set set, Orientation horizontal, GetOrientation orientation) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    const auto windows = WindowCount();
    ComPtr<IUnknown> close, red, nextClose, nextRed, play, pause;
    auto button = [](ComPtr<IUnknown>& item) {
        return FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(item.GetAddressOf())) && item;
    };
    auto image = reinterpret_cast<BYTE*>(gf);
    ToolOwner owner{{txstack::Api(image), txlayout::Api(image), set, stack, stack}, orientation};
    struct Cleanup {
        ToolOwner& owner;
        ~Cleanup() {
            txstack::Snapshot snapshot;
            if (owner.stacks.Capture(owner.leading, snapshot))
                for (auto const& item : snapshot.typed.items) owner.Remove(owner.leading, item.Get());
        }
    } cleanup{owner};
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               button(close) && button(red) && SUCCEEDED(horizontal(stack, 1)) &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(stack, L"autoHeight", L"true")),
               "original horizontal tools use the native content size")) return;
    owner.close = close.Get();
    owner.expectedFirst = red.Get();
    if (!Check(Layered(owner, factory.Get(), image, red.Get()) && owner.layout.Anchor(close.Get(), L"TOPLEFT"),
               "return original controls from layered title")) return;
    for (unsigned i = 0; i < owner.items.size(); ++i) {
        auto& item = owner.items[i];
        bool created = i == 2 || i == 4 ? SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&item))) : button(item);
        if (!created || !owner.layout.Size(item.Get(), 20, 20) ||
            (i && i != 4 && i != 5 && i != 12 && FAILED(set(item.Get(), L"margin", L"5,0,0,0"))) ||
            !owner.Insert(stack, i, item.Get())) { Check(false, "populate tools"); return; }
    }
    auto group = owner.items[2].Get();
    txdialogtest::DialogOwner nested{{txstack::Api(image), txlayout::Api(image), set, stack, group}, txorder::Api(image)};
    struct NestedCleanup {
        txdialogtest::DialogOwner& owner;
        Node group, play, pause;
        ~NestedCleanup() {
            owner.Remove(group, play);
            owner.Remove(group, pause);
        }
    };
    if (!Check(button(play) && button(pause) && button(nextClose) && button(nextRed),
               "independent nested actions and replacement controls")) return;
    NestedCleanup actions{nested, group, play.Get(), pause.Get()};
    if (!Check(nested.Append(group, play.Get()) && nested.Append(group, pause.Get()) &&
               SUCCEEDED(set(pause.Get(), L"hidden", L"true")) &&
               owner.layout.Size(close.Get(), 20, 20) && SUCCEEDED(set(close.Get(), L"margin", L"5,0,0,0")) &&
               owner.layout.Size(red.Get(), 20, 20) && SUCCEEDED(set(red.Get(), L"margin", L"0,0,5,0")) &&
               owner.Insert(stack, static_cast<unsigned>(owner.items.size()), close.Get()) &&
               owner.Arrange(stack) && ReadFrame(stack, owner.baseline), "original tools with trailing close")) return;
    if (!Centered(owner, factory.Get(), image, nested, play.Get(), pause.Get()) ||
        !owner.Arrange(stack) || !ReadFrame(stack, owner.baseline)) {
        Check(false, "restore standalone tools after centered host");
        return;
    }
    owner.watching = true;
    using Binding = styler::txgui::ToolTitle<ToolOwner>;
    Binding binding(owner);
    Binding::Row row{stack, stack};
    row.buttons[0] = {close.Get(), red.Get()};
    std::array<FrameState, 17> baseline;
    for (size_t i = 0; i < baseline.size(); ++i)
        if (!ReadFrame(owner.items[i].Get(), baseline[i])) { Check(false, "read tools"); return; }
    auto stable = [&](bool mounted) {
        FrameState current{}, last{};
        if (owner.held || owner.holds != owner.resumes || !ReadFrame(stack, current) || !Equal(current, owner.baseline) ||
            !nested.Sequence(group, {play.Get(), pause.Get()}) || !owner.Ready(play.Get()) ||
            !ReadFrame(pause.Get(), current) || !current.hidden ||
            !owner.ToolCaption(stack, owner.close, mounted ? owner.expectedFirst : nullptr)) return false;
        if (mounted) {
            if (!owner.Retired(owner.close) || !owner.At(stack, 0, owner.expectedFirst) ||
                !ReadFrame(owner.expectedFirst, last) || last.rect.left || last.rect.right <= 0) return false;
        } else if (owner.leased || !owner.Ready(owner.close) || !owner.Unparented(owner.expectedFirst)) return false;
        for (size_t i = 0; i < baseline.size(); ++i) {
            if (!ReadFrame(owner.items[i].Get(), current) || current.rect.left < last.rect.right) return false;
            FrameState saved = baseline[i];
            if (current.rect.right - current.rect.left != saved.rect.right - saved.rect.left ||
                current.rect.top != saved.rect.top || current.rect.bottom != saved.rect.bottom) return false;
            if (mounted) saved.rect = current.rect;
            if (!Equal(current, saved)) return false;
            last = current;
        }
        return last.rect.right <= owner.baseline.rect.right;
    };
    owner.edge = false;
    Check(!binding.Mount(row) && !owner.inputTakes, "partial or centered panel rejected");
    owner.edge = true;
    owner.denyHold = true;
    Check(!binding.Mount(row) && !owner.inputTakes && stable(false), "no edits without an auto-width hold");
    owner.denyHold = false;
    owner.accept = false;
    Check(!binding.Mount(row) && !owner.retireCalls && stable(false), "input refusal leaves tools and close intact");
    owner.accept = true;
    owner.inputValid = false;
    Check(!binding.Mount(row) && !owner.retireCalls && stable(false), "lost input before retirement rolls back");
    owner.inputValid = true;
    owner.failResume = true;
    Check(!binding.Mount(row) && stable(false), "failed auto-width restore releases input before retry");
    owner.loseInputOnResume = true;
    Check(!binding.Mount(row) && stable(false), "auto-width callback invalidating input rolls back");
    owner.loseInputOnResume = false;
    owner.inputValid = true;
    const auto calls = owner.layoutCalls;
    if (!Check(binding.Mount(row) && stable(true) && owner.layoutCalls == calls + 1 && !owner.resized,
               "red first, 17 uncompressed siblings, no intermediate or final width change")) return;
    Check(!binding.Invoke(play.Get()) && !binding.Invoke(group) && !binding.Invoke(owner.items[1].Get()) &&
          binding.Invoke(red.Get()) && owner.invoked[0] == close.Get(), "only the owned red sender routes close");
    const auto holds = owner.holds;
    Check(binding.Refresh() && owner.holds == holds && owner.layoutCalls == calls + 1 && binding.Refresh(true) &&
          owner.layoutCalls == calls + 2 && stable(true), "clean event skips layout, skin-only edit arranges once");
    const auto retired = owner.retireCalls;
    for (bool mirror : {true, false}) {
        owner.leadingFromEnd = mirror;
        if (!Check(!binding.Invoke(red.Get()), "direction change rejects stale close before refresh")) return;
        if (!Check(binding.ChangeSkin([&](Binding::Row&) {
                return SUCCEEDED(set(red.Get(), L"margin", mirror ? L"5,0,0,0" : L"0,0,5,0"));
            }) && owner.Leading() && owner.retireCalls == retired && owner.Retired(owner.close) &&
            owner.ToolCaption(stack, owner.close, red.Get()) && binding.Invoke(red.Get()) && !owner.resized,
            "direction change keeps tools, width and original suppression")) return;
        FrameState lamp{};
        if (!Check(ReadFrame(red.Get(), lamp) && (mirror ? lamp.rect.right == owner.baseline.rect.right
                                                         : lamp.rect.left == 0),
                   "lamp flush with physical leading end of mirrored or normal row")) return;
    }
    if (!Check(stable(true), "direction round trip preserves play group and sibling sizes")) return;
    Check(binding.ChangeSkin([&](Binding::Row&) {
              return owner.Remove(stack, red.Get()) && owner.SetRetired(close.Get(), false) &&
                     !binding.Invoke(red.Get()) && !binding.Detach();
          }) && stable(true) && !owner.resized,
          "skin removing red and revealing close repaired in a single stable layout");
    if (!Check(owner.layout.Size(nextClose.Get(), 20, 20) && SUCCEEDED(set(nextClose.Get(), L"margin", L"5,0,0,0")) &&
               owner.layout.Size(nextRed.Get(), 20, 20) && SUCCEEDED(set(nextRed.Get(), L"margin", L"0,0,5,0")),
               "new close and red use matching native margins")) return;
    if (!Check(binding.ChangeSkin([&](Binding::Row& next) {
                   if (!owner.Remove(stack, close.Get()) ||
                       !owner.Insert(stack, static_cast<unsigned>(owner.items.size() + 1), nextClose.Get())) return false;
                   owner.close = nextClose.Get();
                   owner.expectedFirst = nextRed.Get();
                   next.buttons[0] = row.buttons[0] = {owner.close, owner.expectedFirst};
                   return !binding.Invoke(red.Get());
               }) && stable(true) && owner.Ready(close.Get()) &&
               !binding.Invoke(red.Get()) && binding.Invoke(nextRed.Get()) && owner.invoked[0] == nextClose.Get() &&
               !owner.resized, "rebind preserves the row and rejects queued clicks from the old light")) return;
    owner.inputValid = false;
    Check(!binding.Invoke(nextRed.Get()) && !binding.Refresh() && stable(false), "input loss cancels stale click");
    owner.inputValid = true;
    if (!Check(binding.Mount(row) && owner.Remove(stack, nextRed.Get()), "skin withdraws its leading item")) return;
    owner.denyHold = true;
    Check(!binding.Refresh() && stable(false) && !binding.Invoke(nextRed.Get()),
          "revoked layout policy releases a mounted close");
    owner.denyHold = false;
    Check(SUCCEEDED(set(nextRed.Get(), L"margin", L"0,0,0,0")) && !binding.Mount(row) && stable(false) &&
          SUCCEEDED(set(nextRed.Get(), L"margin", L"0,0,5,0")), "different native footprint fails before arrangement");
    Check(binding.Mount(row) && stable(true) && binding.Detach() && stable(false) && !owner.resized &&
          !owner.premature && WindowCount() == windows, "restore exact geometry without adding windows");
    txstack::Snapshot original;
    if (!Check(owner.stacks.Capture(stack, original), "save all three native orders for host template switch")) return;
    Check(binding.Mount(row) && !binding.ChangeSkin([&](Binding::Row&) {
              return owner.Remove(stack, owner.items[1].Get()) && owner.Insert(stack, 3, owner.items[1].Get());
          }) && !binding.Invoke(nextRed.Get()) && owner.Ready(nextClose.Get()) && owner.Unparented(nextRed.Get()) &&
          owner.At(stack, 1, group) && owner.At(stack, 2, owner.items[1].Get()) && !owner.resized,
          "changed tool order cancels close without undoing the host edit");
    if (!Check(owner.stacks.Restore(original) && owner.Arrange(stack) && stable(false) && !owner.resized,
               "host reinstates horizontal template")) return;
    std::wcout << L"holds=" << owner.holds << L" resumes=" << owner.resumes
               << L" widthChanges=" << owner.resized << std::endl;
    owner.watching = false; // The host intentionally changes layout on rotation.
    if (!Check(binding.Mount(row) && SUCCEEDED(horizontal(stack, 0)) && !binding.Invoke(nextRed.Get()) &&
          !binding.Refresh() && owner.Ready(nextClose.Get()) && owner.Unparented(nextRed.Get()) &&
          !binding.Mount(row), "vertical template change cancels the old sender and restores the close")) return;

    // The detached column is the entire tool window, not a side panel.
    using Column = styler::txgui::ToolColumnTitle<ToolOwner>;
    Column column(owner);
    Column::Row vertical{stack,stack};
    vertical.buttons[0] = {nextClose.Get(), nextRed.Get()};
    for (unsigned i=0; i<owner.items.size(); ++i) {
        const bool gap = (i>=1 && i<=3) || i==6 || i>=13;
        if (FAILED(set(owner.items[i].Get(), L"margin", gap ? L"0,5,0,0" : L"0,0,0,0"))) {
            Check(false, "prepare tool spacing"); return;
        }
    }
    if (!Check(SUCCEEDED(set(nextClose.Get(), L"margin", L"0,5,0,0")) &&
               SUCCEEDED(set(nextRed.Get(), L"margin", L"0,0,0,5")) &&
               owner.Arrange(stack) && ReadFrame(stack, owner.baseline), "original automatic tool column")) return;
    owner.watching = true;
    for (size_t i=0; i<baseline.size(); ++i)
        if (!ReadFrame(owner.items[i].Get(), baseline[i])) { Check(false, "read column"); return; }
    auto intact = [&](bool mounted) {
        FrameState panel{}, lamp{}, current{};
        if (!ReadFrame(stack,panel) || !Equal(panel,owner.baseline) || owner.held || owner.holds!=owner.resumes ||
            !owner.ToolColumnCaption(stack,owner.close,mounted ? owner.expectedFirst : nullptr) ||
            !nested.Sequence(group,{play.Get(),pause.Get()}) || !owner.Ready(play.Get()) ||
            !ReadFrame(pause.Get(),current) || !current.hidden) return false;
        if (mounted) {
            if (!owner.Retired(owner.close) || !owner.At(stack,0,nextRed.Get()) ||
                !ReadFrame(nextRed.Get(),lamp) || lamp.rect.top || lamp.rect.left ||
                lamp.rect.right != panel.rect.right || lamp.rect.bottom<=0) return false;
        } else if (!owner.Ready(owner.close) || !owner.Unparented(nextRed.Get()) || owner.leased) return false;
        auto last = lamp.rect.bottom;
        for (size_t i=0; i<baseline.size(); ++i) {
            auto expected=baseline[i];
            if (!ReadFrame(owner.items[i].Get(),current) || current.rect.top<last ||
                expected.rect.left!=current.rect.left || expected.rect.right!=current.rect.right ||
                expected.rect.bottom-expected.rect.top!=current.rect.bottom-current.rect.top) return false;
            if (mounted) expected.rect=current.rect;
            if (!Equal(expected,current)) return false;
            last=current.rect.bottom;
        }
        return last<=panel.rect.bottom;
    };
    const auto initialHolds=owner.holds;
    owner.edge=false;
    const bool refused=!column.Mount(vertical);
    owner.edge=true;
    Check(refused && owner.holds==initialHolds && intact(false), "reject partial tool column");
    owner.accept=false;
    Check(!column.Mount(vertical) && intact(false), "refused vertical input leaves original close usable");
    owner.accept=true;
    if (!Check(column.Mount(vertical) && intact(true) && !owner.resized && !owner.premature,
               "top left lamp keeps all seventeen tools and native column size")) return;
    const auto layouts=owner.layoutCalls;
    Check(column.Refresh() && owner.layoutCalls==layouts && column.Invoke(nextRed.Get()) &&
          owner.invoked[0]==nextClose.Get(), "unchanged column dispatches without layout");
    Check(column.ChangeSkin([&](Column::Row&) {
              return owner.Remove(stack,nextRed.Get()) && owner.SetRetired(nextClose.Get(),false) &&
                     !column.Invoke(nextRed.Get());
          }) && intact(true) && !owner.resized, "column skin refresh restores lamp without changing height");
    owner.inputValid=false;
    Check(!column.Invoke(nextRed.Get()) && !column.Refresh() && intact(false), "column revokes stale command on input loss");
    owner.inputValid=true;
    Check(column.Mount(vertical) && column.Detach() && intact(false) && !owner.resized &&
          WindowCount()==windows,"column returns all controls without an extra window");
    owner.watching=false;
    Check(column.Mount(vertical) && SUCCEEDED(horizontal(stack,1)) && !column.Invoke(nextRed.Get()) &&
          !column.Refresh() && owner.Ready(owner.close) && owner.Unparented(nextRed.Get()) && !column.Mount(vertical),
          "switching back to horizontal cancels vertical input and releases close");
}
} // namespace txtooltest
