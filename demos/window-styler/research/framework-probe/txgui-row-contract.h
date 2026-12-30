#pragma once
#include "../../txgui-title.h"
#include "txgui-stack-order.h"
#include "txgui-frame-layout.h"

// Detached native GF widgets only. This observes native layout in the test,
// without opening any installed application or modifying its skin resources.
namespace txrowtest {
using styler::txgui::Role;
using Node = IUnknown*;
using Set = HRESULT(__cdecl *)(Node, const wchar_t*, const wchar_t*);
using Orientation = HRESULT(STDMETHODCALLTYPE *)(Node, int);

struct Owner {
    using Node = IUnknown*;
    txstack::Api stacks;
    txlayout::Api layout;
    Set set;
    Node leading, trailing;
    bool edge = true, accept = true, leased{}, premature{};
    Node rejectOnce{}, expectedFirst{};
    std::array<Node, 3> invoked{};
    unsigned layoutCalls{}, skinCalls{}, inputReleases{}, restoredRetained{};
    Node retained{};
    Node loseEdgeOnArrange{}, reviveOnArrange{};
    bool loseEdgeOnInput{};
    unsigned inputTakes{}, retireCalls{};
    std::array<Node, 3> styled{};
    std::array<std::uint32_t, 3> colors{};
    Node disableDuringHandoff{}, hideDuringHandoff{};
    bool dropEdgeOnRetirement{};
    bool leadingFromEnd{};
    bool Leading() const {
        txstack::Snapshot snapshot;
        if (!stacks.Capture(leading, snapshot)) return false;
        auto& items = snapshot.typed.items;
        return !items.empty() && (leadingFromEnd ? items.back() : items.front()).Get() == expectedFirst;
    }
    bool Skin(Node light, Role role, std::uint32_t rgb) {
        const auto i = static_cast<unsigned>(role);
        ++skinCalls;
        styled[i] = light;
        colors[i] = rgb;
        return Ready(light);
    }

    bool TitleStacks(Node first, Node last) const {
        return edge && first == leading && last == trailing && Ready(first) && Ready(last);
    }
    bool Contains(Node panel, Node button) const {
        txstack::Snapshot snapshot;
        if (!stacks.Capture(panel, snapshot)) return false;
        auto& items = snapshot.typed.items;
        return std::any_of(items.begin(), items.end(), [&](auto const& item) { return item.Get() == button; });
    }
    bool Unparented(Node button) const {
        // The only two panels in the fixture. InsertAt independently checks ownership.
        return !Contains(leading,button) && !Contains(trailing,button);
    }
    bool At(Node panel, unsigned index, Node button) const {
        txstack::Snapshot snapshot;
        return stacks.Capture(panel, snapshot) && index < snapshot.typed.items.size() &&
               snapshot.typed.items[index].Get() == button;
    }
    bool Insert(Node panel, unsigned index, Node button) { return stacks.InsertAt(panel, button, index); }
    bool Remove(Node panel, Node button) { return stacks.Remove(panel, button); }
    bool Arrange(Node panel) {
        ++layoutCalls;
        if (panel == loseEdgeOnArrange) edge = false;
        if (panel == trailing && reviveOnArrange && leased) {
            if (!SetRetired(reviveOnArrange, false)) return false;
            reviveOnArrange = nullptr;
        }
        return layout.Layout(panel);
    }
    bool Ready(Node button) const {
        FrameState state;
        return ReadFrame(button, state) && !state.hidden && state.enabled;
    }
    bool Retired(Node button) const {
        FrameState state;
        return ReadFrame(button, state) && state.hidden && !state.enabled;
    }
    bool SetRetired(Node button, bool retire) {
        if (retire) {
            ++retireCalls;
            // Simulate a synchronous template notification from the first
            // setter. The host, not the binding, owns the other command.
            if (dropEdgeOnRetirement) edge = false;
            if (auto next = disableDuringHandoff) {
                disableDuringHandoff = nullptr;
                if (FAILED(set(next, L"enable", L"false"))) return false;
            }
        }
        if (!retire && button == retained) ++restoredRetained;
        if (retire && (!leased || !Leading())) premature = true;
        if (FAILED(set(button, L"enable", retire ? L"false" : L"true"))) return false;
        if (retire && rejectOnce == button) {
            rejectOnce = nullptr;
            return false;
        }
        return SUCCEEDED(set(button, L"hidden", retire ? L"true" : L"false"));
    }
    bool TakeInput(Node, Node) {
        ++inputTakes;
        if (!accept || !Leading()) return false;
        if (loseEdgeOnInput) edge = false;
        if (auto next = hideDuringHandoff) {
            hideDuringHandoff = nullptr;
            if (FAILED(set(next, L"hidden", L"true")) || FAILED(set(next, L"enable", L"false"))) return false;
        }
        leased = true;
        return true;
    }
    void RestoreInput(Node, Node) { ++inputReleases; leased = false; }
    bool Dispatch(Role role, Node button) {
        invoked[static_cast<unsigned>(role)] = button;
        return leased;
    }
};

// The native frame stand-ins supply measured content, not text or image pixels.
struct InlineOwner : Owner {
    Node icon, caption, close;
    bool loseEdgeOnLayout{};
    bool Arrange(Node stack) {
        if (loseEdgeOnLayout) edge = false;
        return Owner::Arrange(stack);
    }

    bool InlineCaption(Node stack, Node button, Node light) const {
        txstack::Snapshot snapshot;
        if (!edge || stack != leading || button != close || !Ready(stack) || !Ready(icon) ||
            !Ready(caption) || !stacks.Capture(stack, snapshot)) return false;
        const auto& items = snapshot.typed.items;
        const unsigned first = items.size() == 4 ? 1 : 0;
        return items.size() == first + 3 && (!first || items[0].Get() == light) &&
               items[first].Get() == icon && items[first + 1].Get() == caption &&
               items[first + 2].Get() == close;
    }
    bool TakeInput(Node first, Node last) {
        return first == last && InlineCaption(first, close, expectedFirst) && Owner::TakeInput(first, last);
    }
};

inline void InlineCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Binding = styler::txgui::TitleRow<InlineOwner, true>;
    const int windows = WindowCount();
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> icon, caption, close, red, nextClose, nextRed;
    auto button = [](ComPtr<IUnknown>& item) {
        return FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(item.GetAddressOf())) && item;
    };
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&icon))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&caption))) &&
               button(close) && button(red) && button(nextClose) && button(nextRed),
               "owned caption content and close controls")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    InlineOwner owner{{txstack::Api(image), txlayout::Api(image), set, stack, stack},
                      icon.Get(), caption.Get(), close.Get()};
    auto& layout = owner.layout;
    struct Cleanup {
        InlineOwner& owner;
        ~Cleanup() {
            txstack::Snapshot snapshot;
            if (owner.stacks.Capture(owner.leading, snapshot))
                for (auto const& item : snapshot.typed.items) owner.Remove(owner.leading, item.Get());
        }
    } cleanup{owner};
    if (!Check(SUCCEEDED(horizontal(stack, 1)) && layout.Size(stack, 360, 32) &&
               layout.Size(icon.Get(), 20, 24) && layout.Size(caption.Get(), 180, 24) &&
               layout.Size(close.Get(), 30, 24) && layout.Size(red.Get(), 24, 24) &&
               layout.Size(nextClose.Get(), 30, 24) && layout.Size(nextRed.Get(), 24, 24) &&
               owner.Insert(stack, 0, icon.Get()) && owner.Insert(stack, 1, caption.Get()) &&
               owner.Insert(stack, 2, close.Get()) && owner.Arrange(stack),
               "native horizontal icon caption close sequence")) return;
    Binding binding(owner);
    Binding::Row row{stack, stack};
    row.buttons[0] = {close.Get(), red.Get()};
    owner.expectedFirst = red.Get();
    auto original = [&] {
        return !owner.leased && owner.InlineCaption(stack, owner.close, nullptr) && owner.Ready(owner.close);
    };
    auto leading = [&] {
        FrameState light, first, label;
        return owner.leased && owner.Retired(owner.close) && owner.At(stack, 0, owner.expectedFirst) &&
               owner.InlineCaption(stack, owner.close, owner.expectedFirst) &&
               ReadFrame(owner.expectedFirst, light) && ReadFrame(icon.Get(), first) && ReadFrame(caption.Get(), label) &&
               !light.rect.left && light.rect.right > 0 && first.rect.left >= light.rect.right &&
               label.rect.left >= first.rect.right;
    };
    owner.edge = false;
    Check(!binding.Mount(row) && owner.Ready(close.Get()) && owner.Unparented(red.Get()), "reject nonleading stack");
    owner.edge = true;
    auto extra = row;
    extra.buttons[1] = {caption.Get(), nextRed.Get()};
    Check(!binding.Mount(extra) && original(), "caption cannot qualify as another command");
    owner.loseEdgeOnLayout = true;
    Check(!binding.Mount(row) && owner.Ready(close.Get()) && !owner.inputReleases &&
          owner.Unparented(red.Get()), "layout invalidation before handoff leaves original input live");
    owner.loseEdgeOnLayout = false;
    owner.edge = true;
    owner.accept = false;
    Check(!binding.Mount(row) && original(), "input refusal preserves existing children");
    owner.accept = true;
    if (!Check(binding.Mount(row) && leading() && binding.Invoke(red.Get()) && owner.invoked[0] == close.Get(),
               "red before icon and caption, original close retired and routed")) return;
    auto calls = owner.layoutCalls;
    Check(binding.Refresh() && owner.layoutCalls == calls, "clean notification leaves layout untouched");
    Check(owner.Remove(stack, red.Get()) && owner.SetRetired(close.Get(), false) &&
          binding.Refresh(true) && leading(), "skin restores removed light and re-exposed close");
    owner.expectedFirst = nextRed.Get();
    owner.close = nextClose.Get();
    row.buttons[0] = {nextClose.Get(), nextRed.Get()};
    if (!Check(owner.Remove(stack, close.Get()) && owner.Insert(stack, 3, nextClose.Get()) &&
               !binding.Invoke(red.Get()) && binding.Rebind(row) && leading() && owner.Ready(close.Get()) &&
               !binding.Invoke(red.Get()) && binding.Invoke(nextRed.Get()) && owner.invoked[0] == nextClose.Get(),
               "same stack close replacement isolates old and new input")) return;
    owner.edge = false;
    Check(!binding.Invoke(nextRed.Get()) && !binding.Refresh() && owner.Ready(nextClose.Get()) &&
          owner.Unparented(nextRed.Get()), "loss of title ownership cancels pending click and rolls back");
    owner.edge = true;
    Check(binding.Mount(row) && leading() && binding.Detach() && original() && !owner.premature &&
          WindowCount() == windows, "reattach and undo without extra windows or premature suppression");
}

inline void Run(HMODULE gf, Node leading, Set set, Orientation horizontal) {
    using Binding = styler::txgui::TitleRow<Owner>;
    const int before = WindowCount();
    auto create = [](REFGUID type, ComPtr<IUnknown>& frame) {
        return FixtureFactory(type, type, reinterpret_cast<void**>(frame.GetAddressOf())) && frame;
    };
    ComPtr<IUnknown> trailing, nav, mini, help;
    std::array<ComPtr<IUnknown>, 3> sources, lights;
    if (!Check(create(StackPanelId, trailing) && create(ButtonId, nav) &&
               create(ButtonId, mini) && create(ButtonId, help), "native title stacks and independent actions")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    Owner owner{txstack::Api(image), txlayout::Api(image), set, leading, trailing.Get()};
    auto& layout = owner.layout;
    if (!Check(SUCCEEDED(horizontal(leading, 1)) && SUCCEEDED(horizontal(trailing.Get(), 1)) &&
               layout.Size(leading, 480, 36) && layout.Size(trailing.Get(), 200, 36) &&
               layout.Anchor(leading, L"TOPLEFT,BOTTOM") && layout.Anchor(trailing.Get(), L"RIGHTCENTER"),
               "original horizontal stacks use opposite anchors")) return;
    struct Cleanup {
        Owner& owner;
        ~Cleanup() {
            for (Node panel : {owner.leading, owner.trailing}) {
                txstack::Snapshot snapshot;
                if (owner.stacks.Capture(panel, snapshot))
                    for (auto const& item : snapshot.typed.items) owner.Remove(panel, item.Get());
            }
        }
    } cleanup{owner};
    if (!Check(layout.Size(nav.Get(), 72, 30) && layout.Size(help.Get(), 36, 30) &&
               layout.Size(mini.Get(), 36, 30) && owner.Insert(leading, 0, nav.Get()) &&
               owner.Insert(leading, 1, help.Get()) && owner.Insert(trailing.Get(), 0, mini.Get()),
               "populate the original navigation, help and mode controls")) return;
    Binding::Row row{leading, trailing.Get()};
    for (unsigned i = 0; i < 3; ++i) {
        if (!Check(create(ButtonId, sources[i]) && create(ButtonId, lights[i]) &&
                   layout.Size(sources[i].Get(), 32, 30) && layout.Size(lights[i].Get(), 24, 30),
                   "create native source and replacement buttons")) return;
        row.buttons[i] = {sources[i].Get(), lights[i].Get()};
    }
    owner.expectedFirst = lights[0].Get();
    if (!Check(owner.Insert(trailing.Get(), 1, sources[1].Get()) &&
               owner.Insert(trailing.Get(), 2, sources[2].Get()) &&
               owner.Insert(trailing.Get(), 3, sources[0].Get()) &&
               owner.Arrange(leading) && owner.Arrange(trailing.Get()), "original order is mode, minimize, maximize, close"))
        return;
    Binding binding(owner);
    auto pristine = [&] {
        return !owner.leased && owner.At(leading, 0, nav.Get()) && owner.At(leading, 1, help.Get()) &&
               owner.Ready(mini.Get()) && owner.Ready(sources[0].Get()) &&
               owner.Ready(sources[1].Get()) && owner.Ready(sources[2].Get());
    };
    auto atEdge = [&](bool minimize) {
        FrameState first, last, navigation;
        return ReadFrame(lights[0].Get(), first) && ReadFrame(lights[2].Get(), last) && ReadFrame(nav.Get(), navigation) &&
               first.rect.left == 0 && first.rect.right > first.rect.left && last.rect.left >= first.rect.right &&
               navigation.rect.left >= last.rect.right && owner.At(leading, minimize ? 3 : 2, nav.Get()) &&
               owner.At(leading, minimize ? 4 : 3, help.Get()) && owner.Ready(nav.Get()) && owner.Ready(help.Get());
    };
    owner.edge = false;
    Check(!binding.Mount(row) && pristine(), "offset or non-leading title rejected without mutation");
    owner.edge = true;
    const auto takes = owner.inputTakes, retired = owner.retireCalls;
    auto rejectChange = [&](bool expected, const char* reason) {
        Check(expected && pristine() && owner.Unparented(lights[0].Get()) &&
              owner.Unparented(lights[1].Get()) && owner.Unparented(lights[2].Get()), reason);
        binding.Detach();
        owner.edge = true;
    };
    owner.loseEdgeOnArrange = leading;
    rejectChange(!binding.Mount(row) && takes == owner.inputTakes, "edge loss on leading layout prevents input handoff");
    owner.loseEdgeOnArrange = nullptr;
    owner.loseEdgeOnInput = true;
    rejectChange(!binding.Mount(row) && retired == owner.retireCalls, "input reentry losing the edge prevents retirement");
    owner.loseEdgeOnInput = false;
    owner.dropEdgeOnRetirement = true;
    rejectChange(!binding.Mount(row) && owner.retireCalls == retired + 1,
                 "edge lost during first retirement leaves remaining commands untouched");
    owner.dropEdgeOnRetirement = false;

    auto interrupted = [&](bool hidden) {
        const auto before = owner.retireCalls;
        auto source = sources[1].Get();
        if (hidden) owner.hideDuringHandoff = source;
        else owner.disableDuringHandoff = source;
        const bool mounted = binding.Mount(row);
        const bool forwarded = binding.Invoke(lights[1].Get());
        FrameState state;
        const bool preserved = !mounted && !forwarded && !owner.leased &&
            owner.retireCalls == before + (hidden ? 0u : 1u) &&
            ReadFrame(source, state) && !state.enabled && bool(state.hidden) == hidden &&
            owner.Ready(sources[0].Get()) && owner.Ready(sources[2].Get()) &&
            owner.Ready(mini.Get()) && owner.Ready(help.Get()) && owner.Ready(nav.Get()) &&
            owner.Unparented(lights[0].Get()) && owner.Unparented(lights[1].Get()) &&
            owner.Unparented(lights[2].Get());
        binding.Detach();
        owner.invoked = {};
        Check(owner.SetRetired(source, false) && pristine() && preserved,
              hidden ? "permission withdrawn on input stays hidden without a replacement command"
                     : "permission withdrawn during retirement keeps the source disabled and visible");
    };
    interrupted(true);
    interrupted(false);
    owner.loseEdgeOnArrange = owner.trailing;
    rejectChange(!binding.Mount(row), "edge loss on command layout rolls back both stacks");
    owner.loseEdgeOnArrange = nullptr;
    owner.reviveOnArrange = sources[1].Get();
    rejectChange(!binding.Mount(row) && !owner.reviveOnArrange, "a source that reappears on layout rolls back the row");
    owner.accept = false;
    Check(!binding.Mount(row) && pristine(), "input refusal removes only the new controls");
    owner.accept = true;
    owner.rejectOnce = sources[1].Get();
    Check(!binding.Mount(row) && pristine() && !owner.rejectOnce, "partial disable rolls back before return");
    if (!Check(binding.Mount(row), "mount native buttons in the original leading stack")) return;
    owner.edge = false;
    Check(!binding.Invoke(lights[0].Get()) && !owner.invoked[0],
          "loss of title ownership blocks pending close before refresh");
    owner.edge = true;
    Check(atEdge(true) && owner.leased && !owner.premature, "native layout assigns left edge before suppression");
    Check(owner.Retired(sources[0].Get()) && owner.Retired(sources[1].Get()) &&
          owner.Retired(sources[2].Get()) && owner.Ready(mini.Get()) && !binding.Invoke(mini.Get()) &&
          !binding.Invoke(help.Get()), "separate mode and help controls stay live");
    for (unsigned i = 0; i < 3; ++i)
        Check(binding.Invoke(lights[i].Get()) && owner.invoked[i] == sources[i].Get(), "correct original command identity");
    Check(owner.colors == std::array<std::uint32_t,3>{0xff5f57,0xffbd2e,0x28c840} &&
          owner.styled[0] == lights[0].Get() && owner.styled[1] == lights[1].Get() &&
          owner.styled[2] == lights[2].Get(), "host skin receives ordered RGB values on the replacement buttons");
    unsigned calls = owner.layoutCalls, skins = owner.skinCalls;
    Check(binding.Refresh() && owner.layoutCalls == calls && owner.skinCalls == skins,
          "unchanged refresh does not request layout or restyling");
    Check(owner.SetRetired(sources[0].Get(), false) && owner.Remove(leading, lights[1].Get()) &&
          binding.Refresh(true) && owner.skinCalls == skins + 3 && atEdge(true) && owner.Retired(sources[0].Get()), "skin reload repairs the row and source state");
    ComPtr<IUnknown> newClose, newRed;
    if (!Check(create(ButtonId, newClose) && create(ButtonId, newRed) &&
               layout.Size(newClose.Get(), 32, 30) && layout.Size(newRed.Get(), 24, 30),
               "create independent skin controls")) return;
    const unsigned releases = owner.inputReleases;
    owner.retained = sources[2].Get();
    auto next = row;
    next.buttons[0] = {newClose.Get(), newRed.Get()};
    next.buttons[1] = {};
    owner.expectedFirst = newRed.Get();
    if (!Check(owner.Remove(trailing.Get(), sources[0].Get()) && owner.Remove(trailing.Get(), sources[1].Get()) &&
               owner.Insert(trailing.Get(), 2, newClose.Get()) && binding.Rebind(next),
               "rebind close and remove minimize in a single skin event")) return;
    FrameState red;
    Check(ReadFrame(newRed.Get(), red) && !red.rect.left && red.rect.right > 0 &&
          owner.At(leading, 1, lights[2].Get()) && owner.At(leading, 2, nav.Get()) && owner.At(leading, 3, help.Get()) &&
          owner.Retired(newClose.Get()) && owner.Retired(sources[2].Get()) && owner.Ready(mini.Get()) &&
          owner.Ready(sources[0].Get()) && owner.Ready(sources[1].Get()) &&
          !binding.Invoke(lights[0].Get()) && !binding.Invoke(lights[1].Get()) &&
          binding.Invoke(newRed.Get()) && owner.invoked[0] == newClose.Get(),
          "new edge, retained neighbors, detached originals restored and stale clicks rejected");
    owner.expectedFirst = lights[0].Get();
    if (!Check(owner.Remove(trailing.Get(), newClose.Get()) && owner.Insert(trailing.Get(), 1, sources[1].Get()) &&
               owner.Insert(trailing.Get(), 3, sources[0].Get()) && binding.Rebind(row) && atEdge(true) &&
               !binding.Invoke(newRed.Get()) && binding.Invoke(lights[1].Get()) && owner.Ready(newClose.Get()) &&
               owner.inputReleases == releases && !owner.restoredRetained && owner.leased,
               "three buttons restored without releasing input or re-enabling retained maximize")) return;
    auto fewer = row;
    fewer.buttons[1] = {};
    calls = owner.layoutCalls;
    if (!Check(owner.Remove(trailing.Get(), sources[1].Get()) && binding.Rebind(fewer) &&
               owner.layoutCalls == calls + 2 && atEdge(false) && !binding.Invoke(lights[1].Get()) &&
               owner.Ready(sources[1].Get()) && owner.Ready(mini.Get()) && !owner.restoredRetained &&
               owner.Insert(trailing.Get(), 1, sources[1].Get()) && binding.Rebind(row) && atEdge(true) &&
               owner.inputReleases == releases, "removal alone arranges both stacks once and keeps other roles")) return;
    owner.retained = nullptr;
    owner.accept = false;
    if (!Check(owner.Remove(trailing.Get(), sources[1].Get()) && !binding.Rebind(fewer) && pristine() &&
               !binding.Invoke(lights[0].Get()), "refused handoff restores all sources and removes lights")) return;
    owner.accept = true;
    if (!Check(owner.Insert(trailing.Get(), 1, sources[1].Get()) && binding.Mount(row),
               "remount after input refusal")) return;
    Check(binding.Detach() && pristine() && !binding.Invoke(lights[0].Get()), "detach restores original controls and rejects stale clicks");
    Check(owner.Remove(trailing.Get(), sources[1].Get()) && owner.Remove(trailing.Get(), mini.Get()),
          "switch to the two-command template");
    row.buttons[1] = {};
    owner.styled = {};
    Check(binding.Mount(row) && !owner.styled[1] && atEdge(false) && owner.Unparented(lights[1].Get()) &&
          owner.Retired(sources[0].Get()) && owner.Retired(sources[2].Get()) &&
          !binding.Invoke(lights[1].Get()), "two-command row has no invented minimize action");
    Check(binding.Detach() && pristine() && !owner.premature && before == WindowCount(),
          "original state restored without extra windows");
}
} // namespace txrowtest
