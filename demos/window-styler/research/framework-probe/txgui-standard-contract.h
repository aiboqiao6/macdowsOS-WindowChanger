#pragma once
#include "txgui-dialog-contract.h"

// Owned controls from the local GF runtime. The owner supplies its own test
// command table and input callbacks. No installed window or skin is changed.
namespace txstandardtest {
using namespace txrowtest;
using txdialogtest::DialogOwner;
using GetMask = HRESULT(STDMETHODCALLTYPE *)(Node, unsigned*);
using PutMask = HRESULT(STDMETHODCALLTYPE *)(Node, unsigned);

struct StandardOwner : DialogOwner {
    Node system{}, icon{};
    std::array<Node, 3> sources{};
    std::array<FrameState, 2> original{};
    GetMask getMask{};
    PutMask putMask{};
    bool failCaption{};
    HWND target{};

    bool Dispatch(Role role, Node originalButton) {
        if (!target) return Owner::Dispatch(role, originalButton);
        if (!leased || SystemCommand(system, role) != originalButton || !IsWindowEnabled(target)) return false;
        const UINT command = role == Role::Close ? SC_CLOSE : role == Role::Minimize ? SC_MINIMIZE :
                             IsZoomed(target) ? SC_RESTORE : SC_MAXIMIZE;
        invoked[static_cast<unsigned>(role)] = originalButton;
        SendMessageW(target, WM_SYSCOMMAND, command, 0);
        return true;
    }

    bool StandardHeader(Node root, Node stack, Node image, Node label, Node group) const {
        return compatible && edge && root == trailing && stack == leading &&
               image == icon && label == text && group == system;
    }
    unsigned policy = 7;
    Node SystemCommand(Node group, Role role) const {
        unsigned index = static_cast<unsigned>(role);
        // The fixture explicitly assigns its own role table. In a live host
        // the window policy, not the temporary hidden mask, owns these roles.
        return group == system && (policy & (1u << index)) ? sources[index] : nullptr;
    }
    bool StackSequence(Node stack, std::initializer_list<Node> expected) const {
        txstack::Snapshot snapshot;
        if (!stacks.Capture(stack, snapshot)) return false;
        auto& items = snapshot.typed.items;
        unsigned index = 0;
        for (auto item : expected)
            if (item && (index == items.size() || items[index++].Get() != item)) return false;
        return index == items.size();
    }
    bool Insert(Node parent, unsigned index, Node child) {
        return !(failCaption && child == text) && Owner::Insert(parent, index, child);
    }
    bool TakeInput(Node stack, Node group) {
        return group == system && Owner::TakeInput(stack, group);
    }
    template<class Row>
    bool StandardInput(Node root, Row const& row) const {
        return root == trailing && leased && row[0].light == expectedFirst;
    }
    bool RestoreMember(Node root, Node item, Node before) {
        txorder::Snapshot desired;
        if (!Append(root, item) || !order.Capture(root, desired)) return false;
        for (auto chain : {&desired.elements, &desired.frames}) {
            auto& items = chain->items;
            auto where = std::find_if(items.begin(), items.end(), [before](auto& n) { return n.Get() == before; });
            if (where == items.end() || items.back().Get() != item) return false;
            std::rotate(where, items.end() - 1, items.end());
        }
        // Roll back the saved frame value without computing any placement.
        return order.Restore(desired) && layout.Rect(item, original[item == text].rect);
    }
    bool SystemRetired(Node group) const {
        unsigned mask = 0;
        if (group != system || !Retired(group) || FAILED(getMask(group, &mask)) || mask) return false;
        for (auto child : sources) {
            FrameState state;
            if (!ReadFrame(child, state) || !state.hidden) return false;
        }
        return true;
    }
    bool SetSystemMask(Node group, unsigned mask) {
        return group == system && SUCCEEDED(putMask(group, mask));
    }
    bool RestoreSystem(Node group) {
        return group == system && SUCCEEDED(putMask(group, policy)) && SetRetired(group, false);
    }
};

using StandardLayout = styler::txgui::StandardTitle<StandardOwner>;
inline void RunWindow(HMODULE gf, StandardOwner& host, StandardLayout::Parts const& parts,
                      StandardLayout::Buttons buttons, Node business, HWND parent, Node spareYellow, Node spareGreen);

inline void Run(HMODULE gf, Node stack, bool windowHost = false, HWND parent = nullptr) {
    using Binding = styler::txgui::StandardTitle<StandardOwner>;
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto image = reinterpret_cast<BYTE*>(gf);
    auto table = *reinterpret_cast<void***>(stack);
    auto set = reinterpret_cast<Set>(GetProcAddress(gf, "?SetFrameAttribute@GFSpyFuncHelper@@YAJPAUIGFFrame@@PB_W1@Z"));
    auto factory = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> frames;
    ComPtr<IUnknown> window, client, status, icon, caption, system, red, yellow, green, other, newRed, otherLight, singleRed;
    if (!Check(table == reinterpret_cast<void**>(image + 0x220f58) && table[0x310 / 4] == image + 0x17ca90 &&
               set && factory && SUCCEEDED(factory(frameId, IID_PPV_ARGS(&frames))) && frames,
               "verified detached GF native horizontal panel and frame factory")) return;
    for (auto p : {window.GetAddressOf(), client.GetAddressOf(), status.GetAddressOf(),
                   icon.GetAddressOf(), caption.GetAddressOf()})
        if (!Check(SUCCEEDED(frames->CreateInstance(nullptr, IID_PPV_ARGS(p))), "owned native frame")) return;
    for (auto p : {red.GetAddressOf(), yellow.GetAddressOf(), green.GetAddressOf(), other.GetAddressOf(), newRed.GetAddressOf(),
                   otherLight.GetAddressOf(), singleRed.GetAddressOf()})
        if (!Check(FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(p)) && *p,
                   "owned native button")) return;
    if (!Check(FixtureFactory(SysButtonId, SysButtonId, reinterpret_cast<void**>(system.GetAddressOf())) && system,
               "native system button component")) return;
    auto group = system.Get();
    auto methods = *reinterpret_cast<void***>(group);
    if (!Check(Readable(methods, 229 * sizeof(void*)) && methods[227] == image + 0xe6360 &&
               methods[228] == image + 0xe6390, "native system command mask API")) return;
    StandardOwner h{{{txstack::Api(image), txlayout::Api(image), set, stack, window.Get()},
                    txorder::Api(image), caption.Get()}, group, icon.Get()};
    h.getMask = reinterpret_cast<GetMask>(methods[228]);
    h.putMask = reinterpret_cast<PutMask>(methods[227]);
    for (unsigned i = 0; i < h.sources.size(); ++i) {
        h.sources[i] = *reinterpret_cast<Node*>(reinterpret_cast<BYTE*>(group) + 0x17c + 4 * i);
        if (!Check(h.sources[i] != nullptr, "pinned group has an original child")) return;
    }
    h.expectedFirst = red.Get();
    const auto windows = WindowCount();
    Binding::Parts p{window.Get(), client.Get(), status.Get(), icon.Get(), caption.Get(), group, stack};
    Binding::Buttons commands{{{h.sources[0], red.Get()}, {h.sources[1], yellow.Get()}, {h.sources[2], green.Get()}}};
    DialogOwner body{{txstack::Api(image), txlayout::Api(image), set, stack, p.client}, txorder::Api(image)};
    struct Cleanup {
        StandardOwner& h;
        DialogOwner& body;
        Node other;
        ~Cleanup() {
            body.Remove(body.trailing, other);
            txstack::Snapshot row;
            if (h.stacks.Capture(h.leading, row))
                for (auto& item : row.typed.items) h.Remove(h.leading, item.Get());
            txorder::Snapshot root;
            if (h.order.Capture(h.trailing, root))
                for (auto& item : root.frames.items) h.Remove(h.trailing, item.Get());
        }
    } cleanup{h, body, other.Get()};
    auto& l = h.layout;
    if (!Check(SUCCEEDED(reinterpret_cast<Orientation>(table[0x310 / 4])(stack, 1)) &&
               l.Anchor(stack, L"TOPLEFT") && SUCCEEDED(set(stack, L"autoWidth", L"true")) &&
               SUCCEEDED(set(stack, L"autoHeight", L"true")) && l.Size(p.window, 444, 369) &&
               l.Size(p.icon, 16, 16) && l.Size(p.caption, 120, 20) &&
               SUCCEEDED(set(p.icon, L"location", L"10,10")) && SUCCEEDED(set(p.caption, L"location", L"29,4")) &&
               l.Size(red.Get(), 20, 20) && l.Size(yellow.Get(), 20, 20) && l.Size(green.Get(), 20, 20) &&
               l.Size(newRed.Get(), 20, 20) && l.Size(otherLight.Get(), 20, 20) &&
               l.Size(singleRed.Get(), 20, 20) && SUCCEEDED(set(group, L"anchor", L"TOPRIGHT")) &&
               SUCCEEDED(h.putMask(group, 7)) && body.Append(p.client, other.Get()) &&
               h.Append(p.window, p.client) && h.Append(p.window, p.status) && h.Append(p.window, p.icon) &&
               h.Append(p.window, p.caption) && h.Append(p.window, group) && h.Arrange(p.window) &&
               ReadFrame(p.icon, h.original[0]) && ReadFrame(p.caption, h.original[1]),
               "standard template siblings with measured icon and label and independent client button")) return;
    if (windowHost) return RunWindow(gf, h, p, commands, other.Get(), parent, otherLight.Get(), newRed.Get());
    Binding binding(h);
    auto restored = [&] {
        FrameState a{}, b{};
        return !h.leased && h.Ready(group) && h.StackSequence(stack, {}) && h.Unparented(stack) &&
               h.Sequence(p.window, {p.client, p.status, p.icon, p.caption, group}) &&
               ReadFrame(p.icon, a) && ReadFrame(p.caption, b) && Equal(a, h.original[0]) && Equal(b, h.original[1]);
    };
    auto atLeft = [&](Node first) {
        FrameState panel{}, lamp{};
        return ReadFrame(stack, panel) && ReadFrame(first, lamp) && !panel.rect.left && !lamp.rect.left &&
               lamp.rect.right > 0 && h.At(stack, 0, first);
    };
    auto invalid = commands;
    invalid[0].original = other.Get();
    Check(!binding.Mount(p, invalid) && restored(), "client button cannot become a system command");
    h.failCaption = true;
    Check(!binding.Mount(p, commands) && restored(), "failure moving the caption rolls back original siblings");
    h.failCaption = false;
    h.accept = false;
    Check(!binding.Mount(p, commands) && restored() && h.Ready(h.sources[0]), "input refusal keeps original controls");
    h.accept = true;
    h.rejectOnce = group;
    Check(!binding.Mount(p, commands) && restored() && h.Ready(h.sources[0]) && h.Ready(h.sources[1]) &&
          h.Ready(h.sources[2]), "failed group setter restores native mask and input");
    if (!Check(binding.Mount(p, commands), "bind original system sources to native lamp row")) return;
    FrameState r{}, y{}, g{}, i{}, c{};
    Check(atLeft(red.Get()) && h.SystemRetired(group) && !h.premature && ReadFrame(red.Get(), r) && ReadFrame(yellow.Get(), y) &&
          ReadFrame(green.Get(), g) && ReadFrame(p.icon, i) && ReadFrame(p.caption, c) &&
          y.rect.left >= r.rect.right && g.rect.left >= y.rect.right && i.rect.left >= g.rect.right &&
          c.rect.left >= i.rect.right && h.colors == styler::txgui::LightRgb,
          "physical leading edge and native order, disabled group and all original buttons hidden");
    Check(binding.Invoke(red.Get()) && binding.Invoke(yellow.Get()) && binding.Invoke(green.Get()) &&
          h.invoked == h.sources && !binding.Invoke(other.Get()) && body.Sequence(p.client, {other.Get()}) &&
          h.Ready(other.Get()), "three test routes preserve the independent client control");
    if (!Check(h.Remove(stack,p.icon) && h.Remove(stack,yellow.Get()) && !binding.Invoke(red.Get()) &&
               binding.Refresh() && h.SystemRetired(group) && atLeft(red.Get()) &&
               h.StackSequence(stack,{red.Get(),yellow.Get(),green.Get(),p.icon,p.caption}) &&
               binding.Invoke(yellow.Get()) && body.Sequence(p.client,{other.Get()}),
               "partial reset returns icon and middle lamp around retained members")) return;
    auto actions = h.inputTakes + h.layoutCalls + h.skinCalls + h.retireCalls;
    Check(binding.Refresh() && actions == h.inputTakes + h.layoutCalls + h.skinCalls + h.retireCalls,
          "unchanged notification causes no input, layout, style or control writes");
    Check(SUCCEEDED(set(p.icon, L"hidden", L"true")) && SUCCEEDED(set(p.caption, L"hidden", L"true")) &&
          binding.Refresh() && binding.Invoke(red.Get()) && SUCCEEDED(set(p.icon, L"hidden", L"false")) &&
          SUCCEEDED(set(p.caption, L"hidden", L"false")) && binding.Refresh(true),
          "script title visibility is independent of window commands");
    Check(h.SetRetired(group, false) && SUCCEEDED(h.putMask(group, h.policy)) && !binding.Invoke(yellow.Get()) &&
          binding.Refresh(true) && h.SystemRetired(group) && atLeft(red.Get()),
          "skin reviving a group and inner key blocks stale input then recovers");
    h.policy = 3;
    Check(SUCCEEDED(h.putMask(group, h.policy)) && !binding.Invoke(yellow.Get()) && !binding.Refresh() && restored(),
          "role withdrawal releases the title in the same update batch");
    FrameState hidden{};
    Check(h.Ready(h.sources[1]) && ReadFrame(h.sources[2], hidden) && hidden.hidden,
          "restore honors the new native mask instead of exposing removed actions");
    Binding::Buttons two{{{h.sources[0], newRed.Get()}, {h.sources[1], otherLight.Get()}}};
    h.expectedFirst = newRed.Get();
    Check(binding.Mount(p, two) && atLeft(newRed.Get()) && h.SystemRetired(group) &&
          binding.Invoke(otherLight.Get()) && !binding.Invoke(green.Get()) &&
          h.StackSequence(stack, {newRed.Get(), otherLight.Get(), p.icon, p.caption}),
          "two-command template preserves close and minimize only");
    h.policy = 1;
    Check(!binding.Invoke(otherLight.Get()) && !binding.Refresh() && restored() &&
          ReadFrame(h.sources[1], hidden) && hidden.hidden, "pending close-only policy wins while original mask is zero");
    Binding::Buttons single{{{h.sources[0], singleRed.Get()}}};
    h.expectedFirst = singleRed.Get();
    Check(binding.Mount(p, single) && atLeft(singleRed.Get()) && !binding.Invoke(newRed.Get()) &&
          binding.Invoke(singleRed.Get()) && h.StackSequence(stack, {singleRed.Get(), p.icon, p.caption}),
          "single close policy uses only a fresh leftmost sender");
    h.policy = 3;
    auto badChange = single;
    badChange[1] = {other.Get(), otherLight.Get()};
    Check(!binding.UpdateCommands(badChange) && restored() && h.Ready(h.sources[1]) &&
          !binding.Invoke(otherLight.Get()) && h.Ready(other.Get()) && body.Sequence(p.client, {other.Get()}),
          "invalid policy cannot redirect a client command and restores latest system mask");
    h.policy = 1;
    if (!Check(h.SetSystemMask(group, 1) && binding.Mount(p, single), "reattach after rejected command table")) return;
    h.edge = false;
    Check(!binding.Invoke(singleRed.Get()) && !binding.Refresh() && restored() && WindowCount() == windows,
          "loss of title edge releases original layout without another HWND");
}
} // namespace txstandardtest
