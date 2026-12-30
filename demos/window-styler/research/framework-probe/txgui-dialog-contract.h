#pragma once
#include "txgui-row-contract.h"

// Detached GF controls. Ordinary Frames model the measured text and divider.
// All geometric observations are test assertions after native arrangement.
namespace txdialogtest {
using namespace txrowtest;

struct DialogOwner : Owner {
    txorder::Api order;
    Node text{}, close{}, divider{};
    bool compatible = true, refuseAppend{};
    Node centered{}, secondary{}, decoration{}, option{}, content{}, afterClose{};

    bool Sequence(Node title, std::initializer_list<Node> expected) const {
        txorder::Snapshot actual;
        if (!order.Capture(title, actual) || !actual.elements.Same(actual.frames)) return false;
        unsigned index{};
        for (auto item : expected) {
            if (!item) continue;
            if (index >= actual.frames.items.size() || actual.frames.items[index++].Get() != item) return false;
        }
        return index == actual.frames.items.size();
    }
    bool Contains(Node parent, Node child) const {
        if (parent == leading) return Owner::Contains(parent, child);
        txorder::Snapshot current;
        if (parent != trailing || !order.Capture(parent, current)) return false;
        for (auto const& item : current.frames.items)
            if (item.Get() == child) return true;
        return false;
    }
    bool Unparented(Node child) const {
        using Parent = HRESULT(STDMETHODCALLTYPE *)(Node, Node*);
        ComPtr<IUnknown> parent;
        return SUCCEEDED(reinterpret_cast<Parent>((*reinterpret_cast<void***>(child))[0x100 / 4])(child, &parent)) &&
               !parent;
    }
    bool Remove(Node parent, Node child) {
        if (parent == leading) return Owner::Remove(parent, child);
        using RemoveFrame = HRESULT(STDMETHODCALLTYPE *)(Node, Node);
        return Contains(parent, child) &&
               SUCCEEDED(reinterpret_cast<RemoveFrame>((*reinterpret_cast<void***>(parent))[53])(parent, child));
    }
    bool Append(Node parent, Node child) {
        using Insert = HRESULT(STDMETHODCALLTYPE *)(Node, Node, Node);
        return parent == trailing && !(child == leading && refuseAppend) && Unparented(child) &&
               SUCCEEDED(reinterpret_cast<Insert>((*reinterpret_cast<void***>(parent))[52])(parent, child, nullptr));
    }
    bool Prepend(Node parent, Node item) {
        if (!Append(parent, item)) return false;
        txorder::Snapshot desired;
        if (!order.Capture(parent, desired) || !desired.elements.Same(desired.frames) ||
            desired.frames.items.empty() || desired.frames.items.back().Get() != item) return false;
        for (auto chain : {&desired.frames, &desired.elements})
            std::rotate(chain->items.begin(), chain->items.end() - 1, chain->items.end());
        return order.Restore(desired);
    }
    Node noticeAction{};
    std::array<Node, 3> pictures{};
    bool DialogOrder(Node title, Node label, Node stack) const {
        if (pictures[0])
            return Sequence(title, {decoration, close, pictures[0], pictures[1], pictures[2],
                                    option, content, noticeAction, stack});
        if (noticeAction) {
            auto body = decoration ? decoration : afterClose;
            return Sequence(title, {afterClose ? close : nullptr, body, option, content, noticeAction,
                                    decoration ? close : nullptr, stack});
        }
        return Sequence(title, {decoration, label, centered, secondary, close, afterClose, divider, option, content, stack});
    }
    bool DialogParts(Node title, Node label, Node button, Node line, Node stack) {
        txstack::Snapshot empty;
        return compatible && edge && title == trailing && label == text && button == close && line == divider &&
               stack == leading && Ready(title) && (!label || Ready(label)) && Ready(stack) && (!line || Ready(line)) &&
               DialogOrder(title, text, nullptr) && stacks.Capture(stack, empty) &&
               empty.typed.items.empty();
    }
    bool RestoreFirst(Node title, Node label) {
        txorder::Snapshot desired;
        if (label != text || !Unparented(label) || !Append(title, label) ||
            !order.Capture(title, desired)) return false;
        for (auto chain : {&desired.frames, &desired.elements}) {
            auto first = chain->items.begin();
            if (decoration && chain->items.size() > 1 && first->Get() == decoration) ++first;
            std::rotate(first, chain->items.end() - 1, chain->items.end());
        }
        return order.Restore(desired);
    }
    bool ReplaceButton(Node next) {
        txorder::Snapshot desired;
        if (!order.Capture(trailing, desired) || !Sequence(trailing, {close, divider, leading}) ||
            !Remove(trailing, close) || !Append(trailing, next)) return false;
        desired.frames.items.front() = desired.elements.items.front() = next;
        close = next;
        return order.Restore(desired);
    }
    bool DialogGroup(Node title, Node stack, Node label, Node button, Node line) const {
        txstack::Snapshot current;
        if (!compatible || !edge || title != trailing || stack != leading || text != label ||
            close != button || divider != line || (label && !Ready(label)) || (line && !Ready(line)) ||
            !DialogOrder(title, nullptr, stack) ||
            !stacks.Capture(stack, current)) return false;
        auto& items = current.typed.items;
        if (!label) return items.size() <= 1;
        return (items.size() == 1 && items[0].Get() == label) ||
               (items.size() == 2 && items[1].Get() == label);
    }
    bool TitleStacks(Node stack, Node title) const {
        return Owner::TitleStacks(stack, title) && DialogGroup(title, stack, text, close, divider);
    }
    bool TakeInput(Node stack, Node title) {
        return TitleStacks(stack, title) && (!text || At(stack, 1, text)) && Owner::TakeInput(stack, title);
    }
};

// Existing native Frames stand in for the container and label. These
// confirmations model host policy, not keyboard events in an installed app.
struct ControlOwner : DialogOwner {
    bool singleCommand{}, correctOwner = true, dragPreserved = true;
    bool tabTransferred = true, shortcutsTransferred = true, loseOwnerOnInput{};
    bool reserved{}, pressed{};
    unsigned cancelled{};
    bool CancelTitlePress(Node light) {
        if (!leased || light != expectedFirst) return false;
        pressed = false;
        ++cancelled;
        return true;
    }
    bool ContentHeader(Node title, Node body, Node button) const {
        return reserved && (decoration == body || afterClose == body) && Ready(body) && ControlHeader(title, nullptr, button, nullptr);
    }
    bool RootHeader(Node title, Node label, Node button, Node toggle, Node body) const {
        return reserved && ControlHeader(title, label, button, nullptr) && option == toggle && content == body;
    }
    bool ControlHeader(Node title, Node label, Node button, Node line) const {
        return singleCommand && correctOwner && dragPreserved && edge && title == trailing &&
               label == text && button == close && line == divider;
    }
    bool TakeInput(Node stack, Node title) {
        if (!DialogOwner::TakeInput(stack, title)) return false;
        if (loseOwnerOnInput) correctOwner = false;
        return true;
    }
    bool ControlInput(Node button, Node light) const {
        return leased && button == close && light == expectedFirst && tabTransferred && shortcutsTransferred;
    }
};

inline void Run(HMODULE gf, Node stack, Set set, Orientation horizontal, bool rootDialog = false) {
    const int windows = WindowCount();
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, text, line, close, light, newClose, newLight;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&text))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&line))) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(close.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(light.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(newClose.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(newLight.GetAddressOf())),
               "owned original GF title, measured content, divider and buttons")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner host{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                     txorder::Api(image), text.Get(), close.Get(), line.Get()};
    host.expectedFirst = light.Get();
    auto& layout = host.layout;
    struct Cleanup {
        DialogOwner& host;
        ~Cleanup() {
            for (auto item : {host.expectedFirst, host.text})
                if (item && host.Contains(host.leading, item)) host.Remove(host.leading, item);
            for (auto item : {host.leading, host.text, host.close, host.divider})
                if (item && host.Contains(host.trailing, item)) host.Remove(host.trailing, item);
        }
    } cleanup{host};
    if (!Check(layout.Size(title.Get(), 440, 53) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(text.Get(), 132, 24) && layout.Anchor(text.Get(), L"LEFTCENTER") &&
               SUCCEEDED(set(text.Get(), L"margin", L"20,0,0,0")) &&
               layout.Size(close.Get(), 47, 45) && layout.Anchor(close.Get(), L"RIGHTCENTER") &&
               layout.Size(line.Get(), -1, 1) && layout.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               SUCCEEDED(horizontal(stack, 1)) && layout.Anchor(stack, L"LEFTCENTER") &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(stack, L"autoHeight", L"true")) &&
               layout.Size(light.Get(), 24, 24) && host.Append(title.Get(), text.Get()) &&
               host.Append(title.Get(), close.Get()) && host.Append(title.Get(), line.Get()) &&
               host.Arrange(title.Get()), "prepare the three anchored original siblings and a detached stack")) return;
    if (rootDialog) {
        // Native Frame stand-ins for the label and body, Button for the option.
        ControlOwner root{host};
        root.divider = nullptr;
        root.option = newClose.Get();
        root.content = line.Get();
        root.singleCommand = true;
        auto node = title.Get();
        if (!Check(root.Remove(node, root.content) && root.Append(node, root.option) &&
                   root.Append(node, root.content) && layout.Size(node, 440, 300) &&
                   layout.Anchor(root.option, L"BOTTOMLEFT") && layout.Size(root.option, 90, 26) &&
                   layout.Anchor(root.content, L"CENTER") && layout.Size(root.content, 360, 150) &&
                   layout.Anchor(stack, L"TOPLEFT") && layout.Anchor(root.text, L"TOPLEFT") &&
                   layout.Anchor(root.close, L"TOPRIGHT") && root.Arrange(node),
                   "original root label, close, option and centered body")) return;
        FrameState option, body;
        if (!Check(ReadFrame(root.option, option) && ReadFrame(root.content, body), "root client baseline")) return;
        auto intact = [&] {
            FrameState a, b;
            return ReadFrame(root.option, a) && ReadFrame(root.content, b) &&
                   Equal(option, a) && Equal(body, b) && root.Ready(root.option);
        };
        using Root = styler::txgui::RootDialogTitle<ControlOwner>;
        Root binding(root);
        Root::Parts p{node, root.text, root.close, nullptr, stack, light.Get(), nullptr, root.option, root.content};
        auto clean = [&] {
            return !root.leased && root.Ready(p.close) && root.Unparented(stack) && root.Unparented(p.light) &&
                   root.Sequence(node, {p.text, p.close, p.option, p.content}) && intact();
        };
        Check(!binding.Mount(p) && clean(), "no reserved title band leaves the whole root alone");
        root.reserved = true;
        root.loseOwnerOnInput = true;
        Check(!binding.Mount(p) && !root.retireCalls && clean(), "lost owner during handoff rolls back before retirement");
        root.loseOwnerOnInput = false;
        root.correctOwner = true;
        FrameState group, red, label;
        if (!Check(binding.Mount(p) && root.Retired(p.close) && !root.premature &&
                   ReadFrame(stack, group) && ReadFrame(p.light, red) && ReadFrame(root.text, label) &&
                   group.rect.top == 0 && group.rect.left == 0 && red.rect.left == 0 &&
                   red.rect.right > 0 && label.rect.left >= red.rect.right &&
                   group.rect.bottom <= body.rect.top && intact(), "native leading row above untouched clients")) return;
        Check(binding.Refresh(true) && binding.Invoke(p.light) && root.invoked[0] == p.close && intact(),
              "skin refresh keeps the original close callback and option");
        root.reserved = false;
        Check(!binding.Invoke(p.light) && !binding.Refresh() && clean(), "withdrawn band rejects old command and restores root");
        root.reserved = true;
        Check(binding.Mount(p) && binding.Detach() && clean(), "remount and restore all four original siblings");
        // Retain the original first Frame as an independent view. It must
        // never be reparented or have its bounds rewritten by the binding.
        ControlOwner view{host};
        view.singleCommand = true;
        view.decoration = view.text;
        view.text = view.divider = nullptr;
        if (!Check(root.Remove(node, root.option) && root.Remove(node, root.content) &&
                   layout.Anchor(view.decoration, L"CENTER") && view.Arrange(node) &&
                   ReadFrame(view.decoration, body), "body and close are the only original children")) return;
        using View = styler::txgui::ContentRootTitle<ControlOwner>;
        View contentTitle(view);
        View::Parts v{node, nullptr, view.close, nullptr, stack, light.Get(), nullptr, nullptr, view.decoration};
        auto sameBody = [&] {
            FrameState now;
            return ReadFrame(v.content, now) && Equal(now, body) && view.Ready(v.content);
        };
        auto released = [&] {
            return sameBody() && view.Sequence(node, {v.content, v.close}) && view.Ready(v.close) &&
                   !view.leased && view.Unparented(stack) && view.Unparented(v.light);
        };
        Check(!contentTitle.Mount(v) && released(), "no space reserved over the view");
        view.reserved = true;
        view.loseOwnerOnInput = true;
        Check(!contentTitle.Mount(v) && !view.retireCalls && released(), "lost view owner rolls back input");
        view.loseOwnerOnInput = false;
        view.correctOwner = true;
        if (!Check(contentTitle.Mount(v) && view.Retired(v.close) && sameBody() &&
                   ReadFrame(stack, group) && ReadFrame(v.light, red) && group.rect.left == 0 &&
                   group.rect.top == 0 && red.rect.left == 0 && red.rect.right > 0 &&
                   group.rect.bottom <= body.rect.top, "red light at leading edge above untouched view")) return;
        Check(contentTitle.Refresh(true) && contentTitle.Invoke(v.light) && view.invoked[0] == v.close &&
              sameBody(), "view skin refresh keeps the original command");
        view.reserved = false;
        Check(!contentTitle.Invoke(v.light) && !contentTitle.Refresh() && released(),
              "view occupying header releases the original button");
        view.reserved = true;
        if (!Check(contentTitle.Mount(v) && contentTitle.Detach() && released(), "view title remount and release")) return;
        v.firstAction = view.option = newClose.Get();
        v.secondAction = view.content = newLight.Get();
        FrameState left, right;
        if (!Check(view.Append(node, v.firstAction) && view.Append(node, v.secondAction) &&
                   layout.Size(v.secondAction, 90, 26) && layout.Anchor(v.secondAction, L"BOTTOMRIGHT") &&
                   view.Arrange(node) && ReadFrame(v.firstAction, left) && ReadFrame(v.secondAction, right),
                   "two original business buttons beside the body")) return;
        auto preserved = [&] {
            FrameState a, b;
            return sameBody() && view.Ready(v.firstAction) && view.Ready(v.secondAction) &&
                   ReadFrame(v.firstAction, a) && Equal(a, left) && ReadFrame(v.secondAction, b) && Equal(b, right);
        };
        for (bool reverse : {false, true}) {
            if (reverse) {
                if (!Check(view.Remove(node, v.close) && view.Prepend(node, v.close),
                           "switch to close-first panel")) return;
                view.afterClose = view.decoration;
                view.decoration = nullptr;
            }
            v.closeFirst = !reverse;
            Check(!contentTitle.Mount(v) && view.Ready(v.close), "reject stale sibling order");
            v.closeFirst = reverse;
            if (!Check(contentTitle.Mount(v) && view.Retired(v.close) && preserved() &&
                       ReadFrame(stack, group) && ReadFrame(v.light, red) && group.rect.left == 0 &&
                       group.rect.top == 0 && red.rect.left == 0 && red.rect.right > 0,
                       "leading close leaves both business buttons intact")) return;
            Check(contentTitle.Refresh(true) && contentTitle.Invoke(v.light) &&
                  view.invoked[0] == v.close && preserved(), "refresh retains both actions and close dispatch");
            view.edge = false;
            Check(!contentTitle.Invoke(v.light) && !contentTitle.Refresh() && view.Ready(v.close) &&
                  view.Unparented(stack) && preserved(), "page inset releases close and keeps actions");
            view.edge = true;
        }
        // Reuse the four native clients as stand-ins for notice content.
        // Button stand-ins also exercise the original input state.
        v.noticeTail = {view.option, view.content, line.Get()};
        v.firstAction = v.secondAction = nullptr;
        view.noticeAction = line.Get();
        if (!Check(view.Append(node, view.noticeAction) && layout.Size(view.noticeAction, 88, 28) &&
                   layout.Anchor(view.noticeAction, L"BOTTOMCENTER") && view.Arrange(node),
                   "prepare four untouched notice clients")) return;
        std::array<FrameState, 4> baseline;
        auto clients = [&](bool capture) {
            unsigned i = 0;
            for (auto item : {v.content, view.option, view.content, view.noticeAction}) {
                FrameState state;
                if (!view.Ready(item) || !ReadFrame(item, state)) return false;
                if (capture) baseline[i] = state;
                else if (!Equal(baseline[i], state)) return false;
                ++i;
            }
            return true;
        };
        if (!Check(clients(true), "capture notice layout")) return;
        for (bool first : {true, false}) {
            if (!first) {
                if (!Check(view.Remove(node, v.close) && view.Append(node, v.close), "move original close to end")) return;
                view.decoration = view.afterClose;
                view.afterClose = nullptr;
            }
            v.closeFirst = first;
            auto stale = v;
            std::swap(stale.noticeTail[0], stale.noticeTail[1]);
            Check(!contentTitle.Mount(stale) && view.Ready(v.close), "notice rejects reordered labels");
            if (!Check(contentTitle.Mount(v) && view.Retired(v.close) && clients(false) &&
                       ReadFrame(stack, group) && ReadFrame(v.light, red) && group.rect.left == 0 &&
                       group.rect.top == 0 && red.rect.left == 0 && red.rect.right > 0,
                       "notice red at physical left with original clients")) return;
            Check(contentTitle.Refresh(true) && contentTitle.Invoke(v.light) &&
                  view.invoked[0] == v.close && clients(false), "notice skin retains clients and close");
            view.reserved = false;
            Check(!contentTitle.Invoke(v.light) && !contentTitle.Refresh() && view.Ready(v.close) &&
                  view.Unparented(stack) && clients(false), "lost notice header releases original control");
            view.reserved = true;
        }
        view.Remove(node, view.option);
        view.Remove(node, view.content);
        view.Remove(node, view.noticeAction);

        // An illustrated notice keeps its primary button before Close.
        // Frames stand in for images and labels, Buttons for the action and switch.
        std::array<ComPtr<IUnknown>, 3> images;
        ControlOwner card{host};
        card.text = card.divider = nullptr;
        card.singleCommand = card.reserved = true;
        card.decoration = newClose.Get();
        card.option = text.Get();
        card.content = line.Get();
        card.noticeAction = newLight.Get();
        if (!Check(card.Remove(node, card.option) && card.Prepend(node, card.decoration),
                   "original notice action before close")) return;
        for (unsigned i = 0; i < images.size(); ++i) {
            if (!Check(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&images[i]))) &&
                       layout.Size(images[i].Get(), 32, 32) && layout.Anchor(images[i].Get(), L"CENTER") &&
                       card.Append(node, images[i].Get()), "original notice image")) return;
            card.pictures[i] = images[i].Get();
        }
        if (!Check(card.Append(node, card.option) && card.Append(node, card.content) &&
                   card.Append(node, card.noticeAction) && card.Arrange(node), "labels and switch")) return;
        View::Parts illustrated{node, nullptr, card.close, nullptr, stack, light.Get(), nullptr, nullptr, card.decoration};
        illustrated.noticeImages = card.pictures;
        illustrated.noticeTail = {card.option, card.content, card.noticeAction};
        View notice(card);
        std::array<FrameState, 7> original{};
        auto unchanged = [&](bool capture) {
            unsigned i = 0;
            for (auto child : {card.decoration, card.pictures[0], card.pictures[1], card.pictures[2],
                               card.option, card.content, card.noticeAction}) {
                FrameState state;
                if (!card.Ready(child) || !ReadFrame(child, state)) return false;
                if (capture) original[i] = state;
                else if (!Equal(original[i], state)) return false;
                ++i;
            }
            return true;
        };
        auto stale = illustrated;
        std::swap(stale.noticeImages[0], stale.noticeImages[1]);
        Check(unchanged(true) && !notice.Mount(stale) && card.Ready(card.close), "reject reordered imagery");
        if (!Check(notice.Mount(illustrated) && card.Retired(card.close) && unchanged(false) &&
                   ReadFrame(stack, group) && ReadFrame(illustrated.light, red) &&
                   group.rect.left == 0 && group.rect.top == 0 && red.rect.left == 0 && red.rect.right > 0,
                   "left red with seven untouched clients")) return;
        Check(!notice.Invoke(card.decoration) && !notice.Invoke(card.noticeAction) && !card.invoked[0] &&
              notice.Refresh(true) && notice.Invoke(illustrated.light) && card.invoked[0] == card.close &&
              unchanged(false), "action and toggle are independent of close after skin refresh");
        card.pressed = true;
        const auto retires = card.retireCalls;
        const auto releases = card.inputReleases;
        Check(card.Remove(node, stack) && !notice.Invoke(illustrated.light) && notice.Refresh(true) &&
              !card.pressed && card.cancelled == 1 && card.Retired(card.close) &&
              card.retireCalls == retires && card.inputReleases == releases && unchanged(false) &&
              ReadFrame(stack, group) && group.rect.left == 0 && group.rect.top == 0,
              "skin removing stack cancels press without releasing the original");
        Check(card.Remove(node, stack) && card.Remove(stack, illustrated.light) && notice.Refresh() &&
              card.cancelled == 2 && card.Retired(card.close) && notice.Invoke(illustrated.light) &&
              unchanged(false), "empty detached stack recovers on layout notification");
        card.pressed = true;
        Check(card.Remove(stack, illustrated.light) && !notice.Invoke(illustrated.light) && notice.Refresh() &&
              !card.pressed && card.cancelled == 3 && card.Retired(card.close) &&
              card.retireCalls == retires && card.inputReleases == releases &&
              notice.Invoke(illustrated.light) && unchanged(false), "cancel press when skin removes only the light");
        card.reserved = false;
        Check(card.Remove(node, stack) && !notice.Invoke(illustrated.light) && !notice.Refresh() && card.Ready(card.close) &&
              card.Unparented(stack) && unchanged(false), "return close on loss of exclusive header");
        for (auto child : {card.decoration, card.pictures[0], card.pictures[1], card.pictures[2], card.noticeAction})
            card.Remove(node, child);
        return;
    }
    using Binding = styler::txgui::DialogTitle<DialogOwner>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), text.Get(), close.Get(), line.Get(), stack, light.Get()};
    FrameState divider, initial, final;
    if (!Check(ReadFrame(line.Get(), divider) && ReadFrame(text.Get(), initial) &&
               divider.rect.right > divider.rect.left && initial.rect.right > initial.rect.left,
               "original divider spans a nonempty title and original content has width")) return;
    auto pristine = [&] {
        return !host.leased && host.Unparented(stack) && host.Unparented(light.Get()) && host.Ready(close.Get()) &&
               host.Sequence(title.Get(), {text.Get(), close.Get(), line.Get()}) &&
               ReadFrame(text.Get(), final) && Equal(initial, final) && ReadFrame(line.Get(), final) && Equal(divider, final);
    };
    auto arranged = [&] {
        FrameState group, red, label, separator;
        if (!ReadFrame(stack, group) || !ReadFrame(light.Get(), red) ||
            !ReadFrame(text.Get(), label) || !ReadFrame(line.Get(), separator)) return false;
        std::wcout << L"group=" << RectText(group.rect) << L" red=" << RectText(red.rect)
                   << L" label=" << RectText(label.rect) << L" divider=" << RectText(separator.rect) << std::endl;
        return group.rect.left == 0 && red.rect.left == 0 && red.rect.right > 0 && label.rect.left >= red.rect.right &&
               group.rect.right >= label.rect.right && group.rect.bottom > group.rect.top &&
               group.rect.top + label.rect.top == initial.rect.top && Equal(divider, separator);
    };
    {
        ControlOwner controls{host};
        using ControlBinding = styler::txgui::ControlDialogTitle<ControlOwner>;
        ControlBinding nested(controls);
        ControlBinding::Parts header{parts.title, parts.text, parts.close, parts.divider, stack, parts.light};
        auto clean = [&] { return !controls.leased && pristine(); };
        const auto initialLayouts = controls.layoutCalls;
        Check(!nested.Mount(header) && clean() && controls.layoutCalls == initialLayouts && !controls.inputTakes,
              "a nested control needs a confirmed sole window command before layout");
        controls.singleCommand = true;
        controls.edge = false;
        Check(!nested.Mount(header) && clean(), "a parent inset cannot establish the physical title edge");
        controls.edge = true;
        controls.tabTransferred = false;
        Check(!nested.Mount(header) && clean() && !controls.retireCalls && controls.inputReleases == 1,
              "refuse suppression if the original keyboard stop remains reachable");
        controls.tabTransferred = true;
        controls.loseOwnerOnInput = true;
        Check(!nested.Mount(header) && clean() && !controls.retireCalls && controls.inputReleases == 2,
              "owner changing during handoff leaves the original command active");
        controls.loseOwnerOnInput = false;
        controls.correctOwner = true;
        if (!Check(nested.Mount(header) && arranged() && controls.Retired(header.close) &&
                   nested.Invoke(header.light) && controls.invoked[0] == header.close,
                   "confirmed control header dispatches only the native close after keyboard transfer")) return;
        controls.shortcutsTransferred = false;
        Check(!nested.Invoke(header.light) && !nested.Refresh() && clean(),
              "a changed shortcut rejects stale input and restores the original tab route");
        controls.shortcutsTransferred = true;
        if (!Check(nested.Mount(header) && controls.Remove(stack, header.light) &&
                   controls.SetRetired(header.close, false) && nested.Refresh(true) &&
                   arranged() && controls.Retired(header.close),
                   "a skin rebuild rechecks the control header and the keyboard route")) return;
        if (!Check(layout.Size(newClose.Get(), 47, 45) && layout.Anchor(newClose.Get(), L"RIGHTCENTER") &&
                   layout.Size(newLight.Get(), 24, 24) && controls.ReplaceButton(newClose.Get()) &&
                   !nested.Invoke(header.light), "a replacement native close invalidates the old sender")) return;
        controls.expectedFirst = newLight.Get();
        if (!Check(nested.ReplaceClose(newClose.Get(), newLight.Get()) && controls.Ready(header.close) &&
                   controls.Retired(newClose.Get()) && !nested.Invoke(header.light) &&
                   nested.Invoke(newLight.Get()) && controls.invoked[0] == newClose.Get(),
                   "transfer the keyboard route to the replacement sender only")) return;
        controls.dragPreserved = false;
        Check(!nested.Invoke(newLight.Get()) && !nested.Refresh() && !controls.leased &&
              controls.Unparented(newLight.Get()) && controls.Ready(newClose.Get()) &&
              controls.Sequence(header.title, {header.text, newClose.Get(), header.divider}) &&
              windows == WindowCount(),
              "revoking the drag region restores the new command and siblings without another window");
        if (!Check(controls.Remove(header.title, newClose.Get()) &&
                   controls.Remove(header.title, header.divider) && controls.Append(header.title, header.close) &&
                   controls.Append(header.title, header.divider) && controls.Arrange(header.title) && clean(),
                   "restore the original template for the independent Frame cases")) return;
    }
    host.edge = false;
    Check(!binding.Mount(parts) && pristine(), "reject offset or nonleading layout before moving text");
    host.edge = true;
    host.refuseAppend = true;
    Check(!binding.Mount(parts) && pristine(), "restore caption order after a failed group insertion");
    host.refuseAppend = false;
    host.accept = false;
    Check(!binding.Mount(parts) && pristine(), "input rejection restores the original caption and active close");
    host.accept = true;
    host.rejectOnce = close.Get();
    Check(!binding.Mount(parts) && pristine(), "partial button suppression rolls back both the stack and command");
    if (!Check(binding.Mount(parts) && arranged() && host.leased && host.Retired(close.Get()) && !host.premature,
               "native layout puts only red at the left edge before suppressing original input")) return;
    Check(!binding.Invoke(close.Get()) && !binding.Invoke(line.Get()) && binding.Invoke(light.Get()) &&
          host.invoked[0] == close.Get() && !host.invoked[1] && !host.invoked[2], "dispatch only the original close action");
    auto layouts = host.layoutCalls, skins = host.skinCalls;
    Check(binding.Refresh() && layouts == host.layoutCalls && skins == host.skinCalls, "no layout or skin writes on unchanged notification");
    Check(host.Remove(stack, light.Get()) && host.SetRetired(close.Get(), false) && binding.Refresh(true) &&
          arranged() && host.Retired(close.Get()) && host.skinCalls == skins + 1, "skin reload restores the sole light and retires the original");
    host.compatible = false;
    Check(!binding.Invoke(light.Get()) && !binding.Refresh() && pristine(), "template change stops stale clicks and restores the original siblings");
    host.compatible = true;
    if (!Check(layout.Size(newClose.Get(), 47, 45) && layout.Anchor(newClose.Get(), L"RIGHTCENTER") &&
               layout.Size(newLight.Get(), 24, 24) && binding.Mount(parts) && host.ReplaceButton(newClose.Get()) &&
               !binding.Invoke(light.Get()), "swapped source rejects stale command even before notification")) return;
    host.expectedFirst = newLight.Get();
    const auto releases = host.inputReleases;
    Check(binding.ReplaceClose(newClose.Get(), newLight.Get()) && host.Ready(close.Get()) &&
          host.inputReleases == releases &&
          host.Retired(newClose.Get()) && host.At(stack, 1, text.Get()) && host.Unparented(light.Get()) &&
          !binding.Invoke(light.Get()) && binding.Invoke(newLight.Get()) && host.invoked[0] == newClose.Get(),
          "only the replacement light dispatches the current close with text still in place");
    Check(binding.Detach() && host.Unparented(newLight.Get()) && host.Ready(newClose.Get()) &&
          host.Sequence(title.Get(), {text.Get(), newClose.Get(), line.Get()}) &&
          !binding.Invoke(newLight.Get()) && !host.leased && windows == WindowCount(),
          "detach restores current siblings and leaves no extra window");
    parts.close = newClose.Get();
    parts.light = newLight.Get();
    if (!Check(binding.Mount(parts) && host.ReplaceButton(close.Get()), "skin replaces the source a second time")) return;
    host.accept = false;
    host.expectedFirst = light.Get();
    Check(!binding.ReplaceClose(close.Get(), light.Get()) && pristine() && host.Ready(newClose.Get()) &&
          !binding.Invoke(newLight.Get()) && !binding.Invoke(light.Get()),
          "input refusal during replacement rolls back to the newest native command");
    host.accept = true;
    parts.close = close.Get();
    parts.light = light.Get();
    if (!Check(host.Remove(title.Get(), line.Get()), "switch to a title without divider")) return;
    host.divider = parts.divider = nullptr;
    for (auto anchor : {L"RIGHTCENTER", L"TOPRIGHT"}) {
        FrameState group, red, label;
        if (!Check(layout.Anchor(close.Get(), anchor) && host.Arrange(title.Get()) &&
                   binding.Mount(parts) && ReadFrame(stack, group) && ReadFrame(light.Get(), red) &&
                   ReadFrame(text.Get(), label) && !group.rect.left && !red.rect.left &&
                   red.rect.right > 0 && label.rect.left >= red.rect.right && host.Retired(close.Get()) &&
                   binding.Invoke(light.Get()) && host.invoked[0] == close.Get() &&
                   binding.Detach() && host.Sequence(title.Get(), {text.Get(), close.Get()}) &&
                   host.Ready(close.Get()) && host.Unparented(stack),
                   anchor[0] == L'R' ? "text and right-center close without divider" :
                                      "text and top-right close without divider")) return;
    }
    // An owner-declared fixed-width first row is valid only while the
    // owner keeps that declaration. The component consumes no rectangles.
    if (!Check(layout.Anchor(title.Get(), L"TOPLEFT") && layout.Size(title.Get(), 335, 40) &&
               layout.Size(close.Get(), 18, 18) && SUCCEEDED(set(close.Get(), L"margin", L"0,5,5,0")) &&
               SUCCEEDED(set(text.Get(), L"margin", L"15,0,0,0")) && host.Arrange(title.Get()) &&
               ReadFrame(text.Get(), initial) && binding.Mount(parts), "fixed first row with declared owner width")) return;
    FrameState fixedGroup, fixedRed, fixedText;
    Check(ReadFrame(stack, fixedGroup) && ReadFrame(light.Get(), fixedRed) && ReadFrame(text.Get(), fixedText) &&
          !fixedGroup.rect.left && !fixedRed.rect.left && fixedRed.rect.right > 0 &&
          fixedText.rect.left >= fixedRed.rect.right && fixedGroup.rect.right <= 335 &&
          fixedGroup.rect.top + fixedText.rect.top == initial.rect.top && host.Retired(close.Get()) &&
          binding.Invoke(light.Get()), "fixed first row keeps text baseline and leftmost red");
    host.edge = false;
    host.invoked[0] = nullptr;
    Check(!binding.Invoke(light.Get()) && !host.invoked[0] && !binding.Refresh() && !host.leased &&
          host.Ready(close.Get()) && host.Unparented(stack) && ReadFrame(text.Get(), final) && Equal(initial, final),
          "owner revokes full-width contract before repaint, original label and Close restored");
    host.edge = true;
    if (!Check(host.Remove(title.Get(), text.Get()) && layout.Anchor(close.Get(), L"RIGHTCENTER"),
               "switch to a close-only title")) return;
    host.text = parts.text = nullptr;
    auto invalid = parts;
    invalid.divider = line.Get();
    Check(!binding.Mount(invalid) && host.Ready(close.Get()) && host.Unparented(stack),
          "a divider without caption is not a supported title");
    FrameState group, red;
    if (!Check(binding.Mount(parts) && ReadFrame(stack, group) && ReadFrame(light.Get(), red) &&
               !group.rect.left && !red.rect.left && red.rect.right > 0 && group.rect.right >= red.rect.right &&
               host.Retired(close.Get()) && binding.Invoke(light.Get()) && host.invoked[0] == close.Get(),
               "close-only frame uses the native left edge and original command")) return;
    const auto beforeSwap = host.inputReleases;
    host.expectedFirst = newLight.Get();
    Check(host.ReplaceButton(newClose.Get()) && binding.ReplaceClose(newClose.Get(), newLight.Get()) &&
          host.inputReleases == beforeSwap && host.Ready(close.Get()) && host.Retired(newClose.Get()) &&
          !binding.Invoke(light.Get()) && binding.Invoke(newLight.Get()) && host.invoked[0] == newClose.Get() &&
          binding.Detach() && host.Sequence(title.Get(), {newClose.Get()}) && host.Ready(newClose.Get()) &&
          !host.leased && !host.premature && WindowCount() == windows,
          "close-only skin swap keeps input, rejects old sender and restores current sole button");
}
} // namespace txdialogtest

namespace txdialogtest {
// The nested label stays in its original left-anchored Frame. Ordinary
// Frames stand in for measured glyphs and horizontal decorations only.
inline void CaptionCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, inner, label, plain, top, bottom, close, light;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(close.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(light.GetAddressOf())),
               "create native caption buttons")) return;
    for (auto frame : {std::addressof(title), std::addressof(inner), std::addressof(label), std::addressof(plain), std::addressof(top), std::addressof(bottom)}) {
        if (FAILED(factory->CreateInstance(nullptr, IID_IUnknown, reinterpret_cast<void**>(frame->GetAddressOf())))) {
            Check(false, "create original caption frames");
            return;
        }
    }
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner host{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                     txorder::Api(image), inner.Get(), close.Get(), bottom.Get()};
    DialogOwner nested{{txstack::Api(image), txlayout::Api(image), set, stack, inner.Get()},
                       txorder::Api(image)};
    host.expectedFirst = light.Get();
    auto& layout = host.layout;
    struct Cleanup {
        DialogOwner& host;
        DialogOwner& nested;
        Node inner, label, plain, top;
        ~Cleanup() {
            for (auto item : {host.expectedFirst, inner, plain})
                if (host.Contains(host.leading, item)) host.Remove(host.leading, item);
            for (auto item : {host.leading, inner, plain, host.close, top, host.divider})
                if (host.Contains(host.trailing, item)) host.Remove(host.trailing, item);
            if (nested.Contains(inner, label)) nested.Remove(inner, label);
        }
    } cleanup{host, nested, inner.Get(), label.Get(), plain.Get(), top.Get()};
    if (!Check(layout.Size(title.Get(), 460, 56) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(inner.Get(), 174, 32) && layout.Anchor(inner.Get(), L"LEFTCENTER") &&
               layout.Size(label.Get(), 120, 22) && layout.Anchor(label.Get(), L"LEFTCENTER") &&
               SUCCEEDED(set(label.Get(), L"margin", L"16,0,0,0")) &&
               layout.Size(plain.Get(), 103, 22) && layout.Anchor(plain.Get(), L"LEFTCENTER") &&
               SUCCEEDED(set(plain.Get(), L"margin", L"12,0,0,0")) &&
               layout.Size(top.Get(), -1, 3) && layout.Anchor(top.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(bottom.Get(), -1, 1) && layout.Anchor(bottom.Get(), L"BOTTOMLEFT,RIGHT") &&
               layout.Size(close.Get(), 44, 40) && layout.Anchor(close.Get(), L"RIGHTCENTER") &&
               SUCCEEDED(horizontal(stack, 1)) && layout.Anchor(stack, L"LEFTCENTER") &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(stack, L"autoHeight", L"true")) &&
               layout.Size(light.Get(), 24, 24) && nested.Append(inner.Get(), label.Get()) &&
               host.Append(title.Get(), inner.Get()) && host.Append(title.Get(), close.Get()) &&
               host.Append(title.Get(), bottom.Get()) && host.Arrange(title.Get()) && nested.Arrange(inner.Get()),
               "original nested caption, trailing close and bottom rule")) return;
    using Binding = styler::txgui::DialogTitle<DialogOwner>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), inner.Get(), close.Get(), bottom.Get(), stack, light.Get()};
    FrameState glyph, lower, upper, now;
    auto preserved = [&] {
        return nested.Sequence(inner.Get(), {label.Get()}) && ReadFrame(label.Get(), now) && Equal(glyph, now) &&
               ReadFrame(bottom.Get(), now) && Equal(lower, now) &&
               (!host.decoration || (ReadFrame(top.Get(), now) && Equal(upper, now)));
    };
    auto current = [&] {
        FrameState group, red, first;
        if (!ReadFrame(stack, group) || !ReadFrame(light.Get(), red) || !ReadFrame(host.text, first)) return false;
        std::wcout << L"group=" << RectText(group.rect) << L" red=" << RectText(red.rect)
                   << L" caption=" << RectText(first.rect) << std::endl;
        return !group.rect.left && !red.rect.left && red.rect.right > 0 && first.rect.left >= red.rect.right &&
               group.rect.right >= first.rect.right && host.Retired(close.Get()) && host.leased && !host.premature &&
               host.At(stack, 0, light.Get()) && host.At(stack, 1, host.text) && preserved();
    };
    auto replace = [&](Node next) {
        if (!host.Remove(stack, host.text) || !host.Insert(stack, 1, next)) return false;
        host.text = next;
        return !binding.Invoke(light.Get());
    };
    if (!Check(ReadFrame(label.Get(), glyph) && ReadFrame(bottom.Get(), lower) && binding.Mount(parts) &&
               current() && !binding.Invoke(label.Get()) && !binding.Invoke(inner.Get()),
               "red leads the whole caption frame and keeps the nested label intact")) return;
    auto releases = host.inputReleases;
    if (!Check(!binding.ReplaceFirst(close.Get()) && replace(plain.Get()) && binding.ReplaceFirst(plain.Get()) &&
               current() && host.Unparented(inner.Get()) && host.inputReleases == releases &&
               binding.Invoke(light.Get()) && host.invoked[0] == close.Get(),
               "plain caption replaces nested caption without releasing input or close")) return;
    if (!Check(binding.Detach() && host.Ready(close.Get()) && host.Unparented(stack) &&
               host.Sequence(title.Get(), {plain.Get(), close.Get(), bottom.Get()}) && preserved(),
               "detach keeps the latest plain caption and bottom rule")) return;
    if (!Check(host.Append(title.Get(), top.Get()), "add an independent top rule")) return;
    txorder::Snapshot order;
    if (!host.order.Capture(title.Get(), order)) { Check(false, "capture decorated title"); return; }
    for (auto chain : {&order.frames, &order.elements})
        std::rotate(chain->items.begin(), chain->items.end() - 1, chain->items.end());
    host.decoration = top.Get();
    parts.text = plain.Get();
    if (!Check(host.order.Restore(order) && layout.Anchor(close.Get(), L"TOPRIGHT") && host.Arrange(title.Get()) &&
               ReadFrame(top.Get(), upper) && binding.Mount(parts) && current() && !binding.Invoke(top.Get()),
               "both original rules stay outside the content stack")) return;
    host.accept = false;
    Check(replace(inner.Get()) && !binding.ReplaceFirst(inner.Get()) && !host.leased &&
          host.Sequence(title.Get(), {top.Get(), inner.Get(), close.Get(), bottom.Get()}) &&
          host.Unparented(plain.Get()) && host.Unparented(stack) && host.Unparented(light.Get()) &&
          host.Ready(close.Get()) && !binding.Invoke(light.Get()) && preserved() && windows == WindowCount(),
          "input refusal restores the newest nested frame after the original top rule");
}

inline void NavigationCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    const int windows = WindowCount();
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, center, line, back, help, close, light;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&center))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&line))),
               "original title with measured caption and separator frames")) return;
    for (auto button : {back.GetAddressOf(), help.GetAddressOf(), close.GetAddressOf(), light.GetAddressOf()})
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(button))) {
            Check(false, "create native buttons");
            return;
        }
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner host{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                     txorder::Api(image), back.Get(), close.Get(), line.Get()};
    host.expectedFirst = light.Get();
    host.centered = center.Get();
    host.secondary = help.Get();
    auto& layout = host.layout;
    struct Cleanup {
        DialogOwner& host;
        ~Cleanup() {
            for (auto item : {host.expectedFirst, host.text})
                if (host.Contains(host.leading, item)) host.Remove(host.leading, item);
            for (auto item : {host.leading, host.text, host.centered, host.secondary, host.close, host.divider})
                if (item && host.Contains(host.trailing, item)) host.Remove(host.trailing, item);
        }
    } cleanup{host};
    if (!Check(layout.Size(title.Get(), 440, 53) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(center.Get(), 120, 25) && layout.Anchor(center.Get(), L"TOPCENTER") &&
               layout.Size(line.Get(), -1, 1) && layout.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               layout.Size(back.Get(), 42, 25) && layout.Anchor(back.Get(), L"LEFTCENTER") &&
               layout.Margin(back.Get(), {20,0,0,0}) &&
               layout.Size(help.Get(), 36, 28) && layout.Anchor(help.Get(), L"RIGHTCENTER") &&
               layout.Margin(help.Get(), {0,0,52,0}) &&
               layout.Size(close.Get(), 47, 45) && layout.Anchor(close.Get(), L"RIGHTCENTER") &&
               layout.Size(light.Get(), 24, 24) && SUCCEEDED(horizontal(stack, 1)) &&
               layout.Anchor(stack, L"LEFTCENTER") && SUCCEEDED(set(stack, L"autoWidth", L"true")) &&
               SUCCEEDED(set(stack, L"autoHeight", L"true")) && host.Append(title.Get(), back.Get()) &&
               host.Append(title.Get(), center.Get()) && host.Append(title.Get(), help.Get()) &&
               host.Append(title.Get(), close.Get()) && host.Append(title.Get(), line.Get()) &&
               host.Arrange(title.Get()), "original navigation and secondary action on opposite edges")) return;
    using Binding = styler::txgui::DialogTitle<DialogOwner>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), back.Get(), close.Get(), line.Get(), stack, light.Get()};
    FrameState before, label, secondary, separator, now;
    auto capture = [&] {
        return ReadFrame(back.Get(), before) && ReadFrame(center.Get(), label) && ReadFrame(line.Get(), separator) &&
               (!host.secondary || ReadFrame(help.Get(), secondary));
    };
    auto current = [&] {
        FrameState group, red, nav;
        if (!ReadFrame(stack, group) || !ReadFrame(light.Get(), red) || !ReadFrame(back.Get(), nav)) return false;
        std::wcout << L"group=" << RectText(group.rect) << L" red=" << RectText(red.rect)
                   << L" navigation=" << RectText(nav.rect) << L" center=" << RectText(label.rect) << std::endl;
        return !group.rect.left && !red.rect.left && red.rect.right > 0 && nav.rect.left >= red.rect.right &&
               group.rect.right >= nav.rect.right && group.rect.right <= label.rect.left &&
               group.rect.top + nav.rect.top == before.rect.top && EqualRect(&nav.margin, &before.margin) &&
               ReadFrame(center.Get(), now) && Equal(label, now) && ReadFrame(line.Get(), now) && Equal(separator, now) &&
               (!host.secondary || (ReadFrame(help.Get(), now) && Equal(secondary, now) && host.Ready(help.Get()))) &&
               host.Ready(back.Get()) && host.Retired(close.Get()) && host.leased && !host.premature;
    };
    auto restored = [&] {
        return host.Sequence(title.Get(), {back.Get(), center.Get(), host.secondary, close.Get(), line.Get()}) &&
               ReadFrame(back.Get(), now) && Equal(before, now) && host.Ready(close.Get()) && !host.leased &&
               host.Unparented(stack) && host.Unparented(light.Get());
    };
    if (!Check(capture() && binding.Mount(parts) && current(),
               "native red leads navigation while centered content and help remain fixed")) return;
    Check(!binding.Invoke(back.Get()) && !binding.Invoke(help.Get()) && !binding.Invoke(center.Get()) &&
          binding.Invoke(light.Get()) && host.invoked[0] == close.Get(), "navigation and help never dispatch close");
    const auto calls = host.layoutCalls;
    Check(binding.Refresh() && calls == host.layoutCalls, "stable event does not rearrange the title");
    host.accept = false;
    if (!Check(!binding.Refresh(true) && restored(), "loss of input reservation restores the original navigation")) return;
    host.accept = true;
    if (!Check(host.Remove(title.Get(), help.Get()) && layout.Anchor(center.Get(), L"CENTER") &&
               host.Arrange(title.Get()), "skin removes independent help and centers original label")) return;
    host.secondary = nullptr;
    Check(capture() && binding.Mount(parts) && current() && binding.Detach() && restored() &&
          WindowCount() == windows, "navigation without help restores the updated skin in place");
}

struct OppositeOwner : Owner {
    DialogOwner& frame;
    Node close{}, maximize{};
    bool room = true;
    bool WindowCommands(Node title, Node left, Node right, Node c, Node m) const {
        return edge && title == frame.trailing && left == leading && right == trailing && c == close && m == maximize;
    }
    bool Sequence(Node title, std::initializer_list<Node> items) const { return frame.Sequence(title, items); }
    bool StackSequence(Node stack, std::initializer_list<Node> items) const {
        txstack::Snapshot s;
        if (!stacks.Capture(stack, s) || s.typed.items.size() != items.size()) return false;
        unsigned i{};
        for (auto item : items) if (s.typed.items[i++].Get() != item) return false;
        return true;
    }
    bool Unparented(Node item) const { return frame.Unparented(item); }
    bool LeadingSpace(Node n, int& value) const {
        FrameState s;
        if (!ReadFrame(n, s)) return false;
        value = s.margin.left;
        return true;
    }
    bool SetLeadingSpace(Node n, int value) {
        FrameState s;
        if (!ReadFrame(n, s)) return false;
        s.margin.left = value;
        return layout.Margin(n, s.margin);
    }
    int Footprint(Node item) const { return item == frame.text ? actionWidth : lightWidth; }
    bool FitsActions(Node, Node, Node, Node, int) const { return room; }
    int lightWidth = 24, actionWidth = 30;
};

inline void OppositeCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Binding = styler::txgui::OppositeTitle<OppositeOwner>;
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, right;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               FixtureFactory(StackPanelId, StackPanelId, reinterpret_cast<void**>(right.GetAddressOf())),
               "native title and second stack")) return;
    ComPtr<IUnknown> buttons[9];
    for (auto& b : buttons)
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(b.GetAddressOf())) || !b) {
            Check(false, "native buttons");
            return;
        }
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner frame{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()}, txorder::Api(image)};
    OppositeOwner h{{txstack::Api(image), txlayout::Api(image), set, stack, right.Get()}, frame};
    auto& l = h.layout;
    auto windows = WindowCount();
    Binding::Parts p{title.Get(), stack, buttons[0].Get(), right.Get(), buttons[1].Get(), buttons[2].Get(),
                     buttons[3].Get(), buttons[4].Get(), buttons[5].Get(), buttons[6].Get(), buttons[7].Get(), buttons[8].Get()};
    h.expectedFirst = p.red;
    frame.text = p.direct;
    struct Cleanup {
        OppositeOwner& h;
        ~Cleanup() {
            for (auto stack : {h.leading, h.trailing}) {
                txstack::Snapshot group;
                if (h.stacks.Capture(stack, group))
                    for (auto& item : group.typed.items) h.Remove(stack, item.Get());
            }
            txorder::Snapshot snapshot;
            if (h.frame.order.Capture(h.frame.trailing, snapshot))
                for (auto& item : snapshot.frames.items) h.frame.Remove(h.frame.trailing, item.Get());
        }
    } cleanup{h};
    if (!Check(SUCCEEDED(horizontal(stack, 1)) && SUCCEEDED(horizontal(p.commands, 1)) &&
               l.Size(p.title, 800, 60) && l.Size(stack, 0, 32) && l.Size(p.commands, 0, 56) &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(p.commands, L"autoWidth", L"true")) &&
               l.Anchor(stack, L"TOPLEFT") && l.Anchor(p.commands, L"TOPRIGHT") && l.Anchor(p.direct, L"TOPLEFT") &&
               l.Margin(stack, {60,22,0,0}) && l.Margin(p.direct, {20,22,0,0}) &&
               l.Size(p.direct, h.actionWidth, 30) && l.Size(p.first, 128,32) && l.Margin(p.first, {0,0,15,0}) &&
               l.Size(p.second, 113,32) && l.Size(p.full, 42,56) && l.Size(p.mode,42,56) &&
               l.Margin(p.mode, {0,0,-3,0}) && l.Size(p.maximize,42,56) && l.Size(p.close,64,56) &&
               l.Size(p.red,h.lightWidth,24) && l.Size(p.green,h.lightWidth,24) &&
               h.Insert(stack,0,p.first) && h.Insert(stack,1,p.second) && h.Insert(p.commands,0,p.full) &&
               h.Insert(p.commands,1,p.mode) && h.Insert(p.commands,2,p.maximize) && h.Insert(p.commands,3,p.close) &&
               frame.Append(p.title,stack) && frame.Append(p.title,p.direct) && frame.Append(p.title,p.commands) &&
               h.Arrange(stack) && h.Arrange(p.commands) && h.Arrange(p.title), "original two stacks and direct action")) return;
    Binding binding(h);
    auto pristine = [&](int gap) {
        int a{}, b{}, c{};
        return !h.leased && h.Ready(p.close) && h.Ready(p.maximize) && h.Unparented(p.red) && h.Unparented(p.green) &&
               h.StackSequence(stack,{p.first,p.second}) && h.LeadingSpace(stack,a) && a == gap &&
               h.LeadingSpace(p.direct,b) && b == 20 && h.LeadingSpace(p.first,c) && !c;
    };
    auto mounted = [&] {
        FrameState s, r, g, d, a, b, t;
        if (!ReadFrame(stack,s) || !ReadFrame(p.red,r) || !ReadFrame(p.green,g) || !ReadFrame(p.direct,d) ||
            !ReadFrame(p.first,a) || !ReadFrame(p.second,b) || !ReadFrame(p.commands,t)) return false;
        for (auto v : {s,r,g,d,a,b,t}) printf("[%ld,%ld] ",v.rect.left,v.rect.right);
        puts("");
        return h.leased && h.Retired(p.close) && h.Retired(p.maximize) &&
            h.Ready(p.full) && h.Ready(p.mode) && h.Ready(p.direct) && h.Ready(p.first) && h.Ready(p.second) &&
            h.Sequence(p.title,{stack,p.direct,p.commands}) && h.StackSequence(stack,{p.red,p.green,p.first,p.second}) &&
            !s.rect.left && !r.rect.left && r.rect.right > 0 && g.rect.left >= r.rect.right &&
            d.rect.left >= g.rect.right && a.rect.left >= d.rect.right && a.rect.right <= b.rect.left &&
            b.rect.right <= t.rect.left && d.margin.top == 22 && s.margin.top == 22 && a.margin.right == 15;
    };
    Check(!binding.Mount(p) && pristine(60), "no implicit command from close-like actions");
    h.close = p.close;
    h.maximize = p.maximize;
    h.loseEdgeOnInput = true;
    Check(!binding.Mount(p) && pristine(60) && !h.retireCalls, "loss during input handshake restores margins before retirement");
    h.loseEdgeOnInput = false;
    h.edge = true;
    if (!Check(binding.Mount(p) && mounted(), "physical left, no overlaps and five unrelated actions retained")) return;
    Check(binding.Invoke(p.red) && binding.Invoke(p.green) && h.invoked[0] == p.close && !h.invoked[1] &&
          h.invoked[2] == p.maximize && !binding.Invoke(p.mode), "only explicit window commands");
    const auto writes = h.layoutCalls;
    Check(binding.Refresh() && h.layoutCalls == writes && binding.Refresh(true) && mounted(), "idle refresh and reskin");
    h.close = p.first;
    Check(!binding.Invoke(p.red) && !binding.Refresh() && pristine(60), "losing role blocks stale click and restores originals");
    h.close = p.close;
    Check(h.SetLeadingSpace(stack, 32) && !binding.Mount(p) && pristine(32), "insufficient native leading space");
    Check(h.SetLeadingSpace(stack, 60) && binding.Mount(p) && h.SetLeadingSpace(stack, 72) &&
          !binding.Invoke(p.green) && !binding.Refresh() && pristine(72), "new skin margin survives withdrawal");
    Check(binding.Mount(p) && mounted(), "reacquire changed skin");
    const auto releases = h.inputReleases, retires = h.retireCalls;
    Check(h.SetLeadingSpace(stack, 64) && h.SetLeadingSpace(p.direct, 20) && h.SetLeadingSpace(p.first, 0) &&
          !binding.Invoke(p.green) && binding.Refresh(true, true) && mounted() && h.inputReleases == releases &&
          h.retireCalls == retires, "full margin rewrite keeps input and original suppression");
    h.room = false;
    Check(!binding.Invoke(p.red) && !binding.Refresh() && pristine(64), "narrow title rolls back before dispatch");
    h.room = true;
    h.actionWidth = 54;
    Check(!binding.Mount(p) && pristine(64), "direct action too wide for reserved space");
    h.actionWidth = 30;
    Check(binding.Mount(p) && binding.Detach() && pristine(64) && !h.premature && windows == WindowCount(),
          "detach without new window or premature suppression");
}

struct SplitIconOwner : DialogOwner {
    styler::txgui::SplitIconCaption<Node> parts;
    bool fits = true;
    bool WindowTitleEdge(Node title, Node stack, Node button) const {
        return edge && compatible && fits && title == trailing && stack == leading && button == close;
    }
    bool StackSequence(Node stack, std::initializer_list<Node> expected) const {
        txstack::Snapshot snapshot;
        if (!stacks.Capture(stack, snapshot) || snapshot.typed.items.size() != expected.size()) return false;
        unsigned index{};
        for (auto item : expected)
            if (snapshot.typed.items[index++].Get() != item) return false;
        return true;
    }
    bool SiblingCaption(Node title, Node stack, Node button, Node light) const {
        return parts.Matches(*this, title, stack, button, light);
    }
    bool TakeInput(Node stack, Node title) {
        return SiblingCaption(title, stack, close, expectedFirst) && Owner::TakeInput(stack, title);
    }
};

struct PopupIconOwner : SplitIconOwner {
    bool NoticeLeadingFromEnd(Node) const { return leadingFromEnd; }
    bool TakeInput(Node stack, Node title) {
        if (leadingFromEnd)
            return parts.Matches(*this, title, stack, close, expectedFirst, true) && Owner::TakeInput(stack, title);
        return SplitIconOwner::TakeInput(stack, title);
    }
    bool originalRoute = true, transferred = true, failLabel{};
    bool PopupHeader(Node title, Node icon, Node label, Node command) const {
        return originalRoute && title == trailing && icon == parts.icon && label == parts.label &&
               command == close;
    }
    bool PopupInput(Node button, Node light) const {
        return leased && transferred && button == close && light == expectedFirst;
    }
    bool Insert(Node parent, unsigned index, Node child) {
        if (failLabel && child == parts.label) return false;
        return Owner::Insert(parent, index, child);
    }
};

inline void PopupIconCheck(PopupIconOwner& h, Node nextClose, Node nextRed, Orientation horizontal) {
    using Binding = styler::txgui::PopupIconTitle<PopupIconOwner>;
    const auto windows = WindowCount();
    auto& p = h.parts;
    auto& l = h.layout;
    auto stack = p.stack, red = h.expectedFirst, close = p.close;
    if (!Check(SUCCEEDED(horizontal(stack, 1)) && l.Size(p.title, 300, 28) &&
               l.Anchor(stack, L"LEFTCENTER") && SUCCEEDED(h.set(stack, L"autoWidth", L"true")) &&
               SUCCEEDED(h.set(stack, L"autoHeight", L"true")) &&
               l.Size(p.icon, 18, 18) && l.Size(p.label, 112, 20) &&
               l.Anchor(p.icon, L"LEFTCENTER") && l.Anchor(p.label, L"LEFTCENTER") &&
               l.Margin(p.icon, {9, 0, 0, 0}) && l.Margin(p.label, {34, 0, 0, 0}) &&
               l.Size(red, 24, 24) && l.Size(nextRed, 24, 24) &&
               l.Size(close, 28, 28) && l.Size(nextClose, 28, 28) &&
               l.Anchor(close, L"TOPRIGHT") && l.Anchor(nextClose, L"TOPRIGHT") &&
               h.Append(p.title, p.icon) && h.Append(p.title, p.label) && h.Append(p.title, close) &&
               h.Arrange(p.title), "independent left icon, text and top-right close")) return;
    Binding binding(h);
    auto restored = [&] {
        return !h.leased && h.Ready(p.close) && h.Unparented(stack) && h.Unparented(h.expectedFirst) &&
               h.StackSequence(stack, {}) && h.Sequence(p.title, {p.icon, p.label, p.close});
    };
    auto mounted = [&] {
        FrameState group, lamp, icon, label;
        return h.leased && !h.premature && h.Retired(p.close) && h.Sequence(p.title, {stack, p.close}) &&
               h.StackSequence(stack, {h.expectedFirst, p.icon, p.label}) &&
               ReadFrame(stack, group) && ReadFrame(h.expectedFirst, lamp) && ReadFrame(p.icon, icon) &&
               ReadFrame(p.label, label) && !group.rect.left && !lamp.rect.left && lamp.rect.right > 0 &&
               icon.rect.left >= lamp.rect.right && label.rect.left >= icon.rect.right &&
               icon.margin.left == 9 && label.margin.left == 34;
    };
    h.edge = false;
    Check(!binding.Mount(p, red) && restored() && !h.skinCalls, "no inferred edge for centered owner");
    h.edge = true;
    h.failLabel = true;
    Check(!binding.Mount(p, red) && restored() && !h.retireCalls, "partial move restores both child orders");
    h.failLabel = false;
    h.transferred = false;
    Check(!binding.Mount(p, red) && restored() && !h.retireCalls, "input failed before original retirement");
    h.transferred = true;
    if (!Check(binding.Mount(p, red) && mounted(), "red first, both original margins and content retained")) return;
    const auto calls = h.layoutCalls;
    Check(binding.Refresh() && calls == h.layoutCalls && !binding.Invoke(p.label) && !binding.Invoke(p.icon) &&
          binding.Invoke(red) && h.invoked[0] == close, "no idle write or content dispatch");
    Check(h.SetRetired(close, false) && !binding.Invoke(red) && binding.Refresh(true) && mounted(),
          "original revival blocks input until skin refresh");
    h.leadingFromEnd = true;
    Check(!binding.Invoke(red) && binding.Refresh() && h.Retired(close) &&
          h.StackSequence(stack, {p.icon, p.label, red}), "popup changes leading end");
    if (!Check(h.Remove(p.title, close) && h.Append(p.title, nextClose) && !binding.Invoke(red),
               "old pending click rejected after command swap")) return;
    h.close = p.close = nextClose;
    h.expectedFirst = nextRed;
    if (!Check(binding.ReplaceClose(nextClose, nextRed) && h.Retired(nextClose) &&
               h.StackSequence(stack, {p.icon, p.label, nextRed}) && h.Ready(close) &&
               !binding.Invoke(red) && binding.Invoke(nextRed) && h.invoked[0] == nextClose,
               "new close gets its own sender")) return;
    h.leadingFromEnd = false;
    Check(!binding.Invoke(nextRed) && binding.Refresh() && mounted(), "popup restores leading slot");
    h.transferred = false;
    Check(!binding.Invoke(nextRed) && !binding.Refresh() && restored(), "lost input restores original siblings");
    h.transferred = true;
    Check(binding.Mount(p, nextRed) && mounted(), "remount after input recovery");
    h.fits = false;
    Check(!binding.Invoke(nextRed) && !binding.Refresh() && restored(), "width withdrawn before refresh");
    h.fits = true;
    Check(binding.Mount(p, nextRed) && binding.Detach() && restored() && WindowCount() == windows,
          "detach without an extra window");
}

inline void SplitIconCheck(HMODULE gf, Node stack, Set set, Orientation horizontal, bool popup = false) {
    using Binding = styler::txgui::SplitIconTitle<PopupIconOwner>;
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    const auto windows = WindowCount();
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, icon, label, close, red, nextClose, nextRed;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory, "native frame factory")) return;
    for (auto p : {title.GetAddressOf(), icon.GetAddressOf(), label.GetAddressOf()})
        if (!Check(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(p))), "native measured frame")) return;
    for (auto p : {close.GetAddressOf(), red.GetAddressOf(), nextClose.GetAddressOf(), nextRed.GetAddressOf()})
        if (!Check(FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(p)) && *p, "native button")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    PopupIconOwner h{{{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                      txorder::Api(image), label.Get(), close.Get()},
                     {title.Get(), stack, icon.Get(), label.Get(), close.Get()}}};
    auto& l = h.layout;
    h.expectedFirst = red.Get();
    struct Cleanup {
        SplitIconOwner& h;
        ~Cleanup() {
            txstack::Snapshot group;
            if (h.stacks.Capture(h.leading, group))
                for (auto& item : group.typed.items) h.Remove(h.leading, item.Get());
            txorder::Snapshot frame;
            if (h.order.Capture(h.trailing, frame))
                for (auto& item : frame.frames.items) h.Remove(h.trailing, item.Get());
        }
    } cleanup{h};
    if (popup) return PopupIconCheck(h, nextClose.Get(), nextRed.Get(), horizontal);
    if (!Check(SUCCEEDED(horizontal(stack, 1)) && l.Size(title.Get(), 300, 28) &&
               l.Anchor(stack, L"LEFTCENTER") && SUCCEEDED(set(stack, L"autoWidth", L"true")) &&
               SUCCEEDED(set(stack, L"autoHeight", L"true")) &&
               l.Size(icon.Get(), 18, 18) && l.Size(label.Get(), 112, 20) &&
               l.Margin(icon.Get(), {6, 0, 0, 0}) && l.Margin(label.Get(), {5, 0, 0, 0}) &&
               l.Size(red.Get(), 24, 24) && l.Size(nextRed.Get(), 24, 24) &&
               l.Size(close.Get(), 28, 28) && l.Size(nextClose.Get(), 28, 28) &&
               l.Anchor(close.Get(), L"TOPRIGHT") && l.Anchor(nextClose.Get(), L"TOPRIGHT") &&
               h.Insert(stack, 0, icon.Get()) && h.Insert(stack, 1, label.Get()) &&
               h.Append(title.Get(), stack) && h.Append(title.Get(), close.Get()) &&
               h.Arrange(stack) && h.Arrange(title.Get()), "original icon/text stack and adjacent close")) return;
    Binding binding(h);
    auto restored = [&] {
        return !h.leased && h.Ready(h.close) && h.Unparented(h.expectedFirst) &&
               h.Sequence(title.Get(), {stack, h.close}) && h.StackSequence(stack, {icon.Get(), label.Get()});
    };
    auto mounted = [&] {
        FrameState first, light, glyph, text;
        return h.leased && h.Retired(h.close) && h.StackSequence(stack, {h.expectedFirst, icon.Get(), label.Get()}) &&
               ReadFrame(stack, first) && ReadFrame(h.expectedFirst, light) && ReadFrame(icon.Get(), glyph) &&
               ReadFrame(label.Get(), text) && !first.rect.left && !light.rect.left && light.rect.right > 0 &&
               glyph.rect.left >= light.rect.right && text.rect.left >= glyph.rect.right &&
               glyph.margin.left == 6 && text.margin.left == 5;
    };
    h.edge = false;
    Check(!binding.Mount(h.parts, h.expectedFirst) && restored() && !h.skinCalls, "centered owner without a full window edge is rejected");
    h.edge = true;
    h.loseEdgeOnInput = true;
    Check(!binding.Mount(h.parts, h.expectedFirst) && restored() && !h.retireCalls, "edge change during input handoff never retires close");
    h.edge = true;
    h.loseEdgeOnInput = false;
    if (!Check(binding.Mount(h.parts, h.expectedFirst) && mounted() && !h.premature, "red first, original margins and sibling command retained")) return;
    Check(binding.Invoke(red.Get()) && h.invoked[0] == close.Get() && !binding.Invoke(icon.Get()),
          "only red invokes the bound window command");
    Check(binding.Refresh(true) && mounted(), "skin refresh reuses the original stack");
    h.leadingFromEnd = true;
    Check(!binding.Invoke(red.Get()) && binding.Refresh() && h.Retired(h.close) &&
          h.StackSequence(stack, {icon.Get(), label.Get(), red.Get()}), "existing stack changes leading end");
    if (!Check(h.Remove(title.Get(), close.Get()) && h.Append(title.Get(), nextClose.Get()) &&
               !binding.Invoke(red.Get()), "replaced sibling cannot receive a pending click")) return;
    h.parts.close = h.close = nextClose.Get();
    h.expectedFirst = nextRed.Get();
    if (!Check(binding.ReplaceClose(h.close, h.expectedFirst) && h.Retired(h.close) &&
               h.StackSequence(stack, {icon.Get(), label.Get(), nextRed.Get()}) && h.Ready(close.Get()) && !binding.Invoke(red.Get()) &&
               binding.Invoke(nextRed.Get()) && h.invoked[0] == nextClose.Get(), "new sender and original command swap together")) return;
    h.leadingFromEnd = false;
    Check(!binding.Invoke(nextRed.Get()) && binding.Refresh() && mounted(), "restore leading slot");
    h.transferred = false;
    Check(!binding.Invoke(nextRed.Get()) && !binding.Refresh() && restored(), "input loss restores existing stack");
    h.transferred = true;
    Check(binding.Mount(h.parts, h.expectedFirst) && mounted(), "recover existing stack");
    h.fits = false;
    Check(!binding.Invoke(nextRed.Get()) && !binding.Refresh() && restored(), "insufficient title space restores original input and order");
    h.fits = true;
    Check(binding.Mount(h.parts, h.expectedFirst) && mounted() && binding.Detach() && restored() && WindowCount() == windows,
          "return to full width and detach without a new window");
    // The second member of the original horizontal stack now contains
    // a centered text Frame. A skin can replace just that nested element.
    ComPtr<IUnknown> inner;
    DialogOwner body{h};
    body.trailing = label.Get();
    if (!Check(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&inner))) &&
               l.Size(title.Get(), 360, 80) && l.Size(label.Get(), 280, 80) &&
               l.Size(inner.Get(), 240, 20) && l.Anchor(inner.Get(), L"CENTER") &&
               SUCCEEDED(set(stack, L"autoWidth", L"false")) &&
               SUCCEEDED(set(stack, L"autoHeight", L"false")) &&
               l.Size(stack, 360, 80) && l.Anchor(stack, L"TOPLEFT") &&
               body.Append(label.Get(), inner.Get()) && h.Arrange(stack) && h.Arrange(title.Get()) &&
               body.Arrange(label.Get()), "full notice stack with original nested text")) return;
    styler::txgui::NoticeStackTitle<PopupIconOwner> notice(h, h.parts, inner.Get(), nextRed.Get());
    FrameState before, after;
    if (!Check(ReadFrame(inner.Get(), before) && notice.Mount() && mounted() && ReadFrame(inner.Get(), after) &&
               Equal(before, after), "notice red first and nested text unchanged")) return;
    const auto writes = h.layoutCalls;
    Check(notice.Refresh() && h.layoutCalls == writes && notice.Refresh(true) &&
          notice.Invoke(nextRed.Get()) && h.invoked[0] == h.close, "notice idle refresh and reskin");
    const auto releases = h.inputReleases, retired = h.retireCalls;
    h.leadingFromEnd = true;
    Check(!notice.Invoke(nextRed.Get()) && notice.Refresh() &&
          h.StackSequence(stack, {icon.Get(), label.Get(), nextRed.Get()}) && notice.Invoke(nextRed.Get()),
          "reversed flow refuses stale sender until red reaches physical leading slot");
    h.leadingFromEnd = false;
    Check(!notice.Invoke(nextRed.Get()) && notice.Refresh() && mounted() &&
          releases == h.inputReleases && retired == h.retireCalls,
          "direction round trip keeps command suppression and input");
    h.transferred = false;
    Check(!notice.Invoke(nextRed.Get()) && !notice.Refresh() && restored(), "lost notice input restores close");
    h.transferred = true;
    if (!Check(notice.Mount() && body.Remove(label.Get(), inner.Get()) &&
               !notice.Invoke(nextRed.Get()) && !notice.Refresh() && restored(),
               "removing only the inner text invalidates pending notice clicks")) return;
    Check(body.Append(label.Get(), inner.Get()) && notice.Mount() && notice.Detach() &&
          restored() && body.Remove(label.Get(), inner.Get()) && WindowCount() == windows,
          "notice remount and return original stack");
}

struct ActionOwner : DialogOwner {
    bool rejectMargin{};
    bool StackParts(Node title, Node stack, Node action, Node command, Node light) const {
        if (!compatible || !edge || title != trailing || stack != leading || action != text ||
            command != close || light != expectedFirst || !Sequence(title, {divider, stack, close})) return false;
        txstack::Snapshot items;
        if (!stacks.Capture(stack, items)) return false;
        return (items.typed.items.size() == 1 && At(stack, 0, action)) ||
               (items.typed.items.size() == 2 && At(stack, 0, light) && At(stack, 1, action));
    }
    bool LeadingSpace(Node node, int& value) const {
        FrameState state;
        if (!ReadFrame(node, state)) return false;
        value = state.margin.left;
        return true;
    }
    bool SetLeadingSpace(Node node, int value) {
        if (rejectMargin && node == text && value) return false;
        FrameState state;
        if (!ReadFrame(node, state)) return false;
        state.margin.left = value;
        return layout.Margin(node, state.margin);
    }
    bool TitleStacks(Node stack, Node title) const {
        int space{};
        return StackParts(title, stack, text, close, expectedFirst) && LeadingSpace(stack, space) && !space;
    }
    bool TakeInput(Node stack, Node title) {
        return TitleStacks(stack, title) && At(stack, 1, text) && Owner::TakeInput(stack, title);
    }
};

struct NavigationEditorOwner : ActionOwner {
    std::array<Node, 4> actions;
    Node editor, indicator;
    int slot{};
    bool fits = true;
    bool StackParts(Node title, Node stack, Node action, Node command, Node light) const {
        if (!compatible || !edge || title != trailing || stack != leading || action != actions[0] ||
            command != close || light != expectedFirst ||
            !Sequence(title, {stack, editor, indicator, command, divider}) || !Ready(editor)) return false;
        txstack::Snapshot items;
        if (!stacks.Capture(stack, items)) return false;
        auto& actual = items.typed.items;
        const unsigned start = actual.size() == actions.size() + 1 ? 1 : 0;
        if (actual.size() != actions.size() + start || (start && actual[0].Get() != light)) return false;
        for (unsigned i = 0; i < actions.size(); ++i)
            if (actual[start + i].Get() != actions[i]) return false;
        return true;
    }
    bool SizeForSlot(Node light, int width) {
        if (!fits || light != expectedFirst || width < 20 || !layout.Size(light, width, 24)) return false;
        slot = width;
        return true;
    }
    bool FitsSlot(Node light, int width) const {
        return fits && light == expectedFirst && slot == width;
    }
    bool TitleStacks(Node stack, Node title) const {
        int space{};
        return StackParts(title, stack, text, close, expectedFirst) && LeadingSpace(stack, space) && !space &&
               FitsSlot(expectedFirst, slot);
    }
    bool TakeInput(Node stack, Node title) {
        return TitleStacks(stack, title) && At(stack, 1, text) && Owner::TakeInput(stack, title);
    }
};

inline void NavigationEditorCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, line, editor, indicator, close, light;
    std::array<ComPtr<IUnknown>, 4> actions;
    const auto windows = WindowCount();
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&editor))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&indicator))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&line))) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(close.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(light.GetAddressOf())),
               "native title, close, lamp and measured content")) return;
    for (auto& item : actions)
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(item.GetAddressOf()))) {
            Check(false, "native action"); return;
        }
    auto image = reinterpret_cast<BYTE*>(gf);
    ActionOwner base{{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                      txorder::Api(image), actions[0].Get(), close.Get(), line.Get()}};
    NavigationEditorOwner h{base, {actions[0].Get(), actions[1].Get(), actions[2].Get(), actions[3].Get()},
                            editor.Get(), indicator.Get()};
    h.expectedFirst = light.Get();
    auto& l = h.layout;
    struct Cleanup {
        NavigationEditorOwner& h;
        ~Cleanup() {
            if (h.Contains(h.leading, h.expectedFirst)) h.Remove(h.leading, h.expectedFirst);
            for (auto item : h.actions) if (h.Contains(h.leading, item)) h.Remove(h.leading, item);
            for (auto item : {h.leading, h.editor, h.indicator, h.close, h.divider})
                if (h.Contains(h.trailing, item)) h.Remove(h.trailing, item);
        }
    } cleanup{h};
    if (!Check(l.Size(title.Get(), 960, 53) && l.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               l.Size(line.Get(), -1, 1) && l.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               l.Size(close.Get(), 32, 32) && l.Anchor(close.Get(), L"TOPRIGHT") &&
               l.Size(h.editor, 524, 25) && l.Anchor(h.editor, L"TOPLEFT") &&
               SUCCEEDED(set(h.editor, L"margin", L"180,19,300,8")) &&
               l.Size(h.indicator, 22, 22) && l.Anchor(h.indicator, L"TOPLEFT") &&
               SUCCEEDED(set(h.indicator, L"margin", L"682,20,0,0")) &&
               SUCCEEDED(horizontal(stack, 1)) && l.Size(stack, 0, 27) && l.Anchor(stack, L"LEFTCENTER") &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(stack, L"margin", L"30,10,0,0")),
               "original horizontal navigation, editor, indicator and divider")) return;
    for (unsigned i = 0; i < h.actions.size(); ++i) {
        auto a = h.actions[i];
        if (!Check(l.Size(a, 27, 27) && l.Anchor(a, L"RIGHTCENTER") &&
                   SUCCEEDED(set(a, L"margin", i ? L"0,0,8,0" : L"0,0,10,0")) &&
                   h.Insert(stack, i, a), "original navigation button")) return;
    }
    for (auto item : {stack, h.editor, h.indicator, h.close, h.divider})
        if (!h.Append(h.trailing, item)) { Check(false, "add content"); return; }
    using Binding = styler::txgui::NavigationTitle<NavigationEditorOwner>;
    Binding binding(h);
    Binding::Parts parts{h.trailing, stack, h.text, h.close, h.expectedFirst};
    std::array<FrameState, 4> before{};
    FrameState original, edit, icon, rule;
    auto capture = [&] {
        if (!h.Arrange(stack) || !h.Arrange(h.trailing) || !h.Arrange(stack) || !ReadFrame(stack, original) ||
            !ReadFrame(h.editor, edit) || !ReadFrame(h.indicator, icon) || !ReadFrame(h.divider, rule)) return false;
        for (unsigned i = 0; i < before.size(); ++i)
            if (!ReadFrame(h.actions[i], before[i])) return false;
        return true;
    };
    auto mounted = [&] {
        FrameState group, red, now;
        if (!h.leased || h.premature || !h.Retired(h.close) || !ReadFrame(stack, group) ||
            !ReadFrame(h.expectedFirst, red) || !ReadFrame(h.editor, now) || !Equal(edit, now) ||
            !ReadFrame(h.indicator, now) || !Equal(icon, now) || !ReadFrame(h.divider, now) || !Equal(rule, now)) return false;
        std::wcout << L"original=" << RectText(original.rect) << L" stack=" << RectText(group.rect)
                   << L" red=" << RectText(red.rect) << L" editor=" << RectText(edit.rect) << std::endl;
        if (group.rect.left || red.rect.left || red.rect.right != original.margin.left ||
            group.rect.top != original.rect.top || group.rect.right > edit.rect.left) return false;
        for (unsigned i = 0; i < before.size(); ++i) {
            if (!h.At(stack, i + 1, h.actions[i]) || !ReadFrame(h.actions[i], now)) return false;
            OffsetRect(&now.rect, group.rect.left - original.rect.left, group.rect.top - original.rect.top);
            if (!Equal(now, before[i])) return false;
        }
        return true;
    };
    auto restored = [&](int gap) {
        int value{};
        return !h.leased && h.Unparented(h.expectedFirst) && h.Ready(h.close) && h.At(stack, 0, h.text) &&
               h.LeadingSpace(stack, value) && value == gap;
    };
    if (!Check(capture() && binding.Mount(parts) && mounted(), "red occupies original inset, navigation and editor unchanged")) return;
    const auto calls = h.layoutCalls;
    Check(binding.Refresh() && h.layoutCalls == calls, "clean refresh without layout writes");
    Check(!binding.Invoke(h.editor) && !binding.Invoke(h.actions[2]) && binding.Invoke(h.expectedFirst) &&
          h.invoked[0] == h.close, "only red dispatches original close");
    Check(h.SetLeadingSpace(stack, 26) && !binding.Invoke(h.expectedFirst) &&
          binding.Refresh(true) && binding.Detach() && restored(26), "margin update blocks stale click and survives detach");
    Check(capture() && binding.Mount(parts) && mounted(), "new skin preserves action positions");
    h.fits = false;
    Check(!binding.Invoke(h.expectedFirst) && !binding.Refresh() && restored(26), "editor conflict releases input");
    h.fits = true;
    Check(h.SetLeadingSpace(stack, 8) && !binding.Mount(parts) && restored(8), "no room for red");
    Check(h.SetLeadingSpace(stack, 30) && binding.Mount(parts) && !binding.Refresh(true, true) &&
          restored(0) && WindowCount() == windows, "explicit cleared slot restores current skin and original command");
}

struct FramedOwner : ActionOwner {
    Node frame{}, second{};
    bool refuseFrameOnce{};
    bool Arrange(Node node) {
        if (node == frame && refuseFrameOnce) { refuseFrameOnce = false; return false; }
        return Owner::Arrange(node);
    }
    bool FramedStackParts(Node title, Node wrapper, Node stack, Node action, Node command, Node light) const {
        if (!compatible || !edge || title != trailing || wrapper != frame || stack != leading || action != text ||
            command != close || light != expectedFirst || !Ready(frame) || !Ready(action) || !Ready(second) ||
            !Sequence(title, {frame, close, divider}) || !Sequence(frame, {stack})) return false;
        txstack::Snapshot items;
        if (!stacks.Capture(stack, items)) return false;
        const auto count = items.typed.items.size();
        return (count == 2 && At(stack, 0, action) && At(stack, 1, second)) ||
               (count == 3 && At(stack, 0, light) && At(stack, 1, action) && At(stack, 2, second));
    }
    bool TrailingSpace(Node node, int& value) const {
        FrameState state;
        if (!ReadFrame(node, state)) return false;
        value = state.margin.right;
        return true;
    }
    bool SetTrailingSpace(Node node, int value) {
        FrameState state;
        if (node != expectedFirst || !ReadFrame(node, state)) return false;
        state.margin.right = value;
        return layout.Margin(node, state.margin);
    }
    bool TitleStacks(Node stack, Node title) const {
        int space{};
        return FramedStackParts(title, frame, stack, text, close, expectedFirst) && LeadingSpace(frame, space) &&
               !space && LeadingSpace(stack, space) && !space;
    }
    bool TakeInput(Node stack, Node title) {
        return TitleStacks(stack, title) && At(stack, 1, text) && Owner::TakeInput(stack, title);
    }
};

// A pair of independent commands in an inset Frame. The new button must
// use the existing horizontal stack without moving either native action.
inline void NestedActions(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, inner, first, second, line, close, light;
    auto make = [](REFGUID type, ComPtr<IUnknown>& node) {
        return FixtureFactory(type, type, reinterpret_cast<void**>(node.GetAddressOf())) && node;
    };
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&inner))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&line))) &&
               make(ButtonId, first) && make(ButtonId, second) &&
               make(ButtonId, close) && make(ButtonId, light), "native framed action pair and close")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    FramedOwner host{{{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                        txorder::Api(image), first.Get(), close.Get(), line.Get()}}, inner.Get(), second.Get()};
    DialogOwner nested{{txstack::Api(image), txlayout::Api(image), set, stack, inner.Get()},
                       txorder::Api(image)};
    host.expectedFirst = light.Get();
    host.retained = close.Get();
    auto& layout = host.layout;
    struct Cleanup {
        FramedOwner& host;
        DialogOwner& nested;
        ~Cleanup() {
            for (auto item : {host.expectedFirst, host.text, host.second})
                if (host.Contains(host.leading, item)) host.Remove(host.leading, item);
            if (nested.Contains(nested.trailing, nested.leading)) nested.Remove(nested.trailing, nested.leading);
            for (auto item : {host.frame, host.close, host.divider})
                if (host.Contains(host.trailing, item)) host.Remove(host.trailing, item);
        }
    } cleanup{host, nested};
    if (!Check(layout.Size(title.Get(), 490, 58) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(inner.Get(), 240, 38) && layout.Anchor(inner.Get(), L"TOPLEFT,RIGHT") &&
               SUCCEEDED(set(inner.Get(), L"margin", L"12,5,0,0")) && SUCCEEDED(set(inner.Get(), L"autoWidth", L"true")) &&
               SUCCEEDED(horizontal(stack, 1)) && layout.Anchor(stack, L"TOPLEFT,RIGHT") &&
               SUCCEEDED(set(stack, L"sizeAsParent", L"true")) && SUCCEEDED(set(stack, L"autoWidth", L"true")) &&
               SUCCEEDED(set(stack, L"margin", L"10,0,0,0")) &&
               layout.Size(first.Get(), 85, 27) && layout.Anchor(first.Get(), L"RIGHTCENTER") &&
               layout.Size(second.Get(), 93, 27) && layout.Anchor(second.Get(), L"RIGHTCENTER") &&
               SUCCEEDED(set(second.Get(), L"margin", L"16,0,0,0")) &&
               layout.Size(line.Get(), -1, 1) && layout.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               layout.Size(close.Get(), 44, 40) && layout.Anchor(close.Get(), L"RIGHTCENTER") &&
               layout.Size(light.Get(), 24, 24) && nested.Insert(stack, 0, first.Get()) &&
               nested.Insert(stack, 1, second.Get()) && nested.Append(inner.Get(), stack) &&
               host.Append(title.Get(), inner.Get()) && host.Append(title.Get(), close.Get()) &&
               host.Append(title.Get(), line.Get()) && host.Arrange(title.Get()) && nested.Arrange(inner.Get()) &&
               nested.Arrange(stack), "nested two-button title with independent insets")) return;
    using Binding = styler::txgui::ActionTitle<FramedOwner, true>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), stack, first.Get(), close.Get(), light.Get(), inner.Get()};
    FrameState before, lower, a, b, now, bounds;
    if (!Check(ReadFrame(inner.Get(), before) && ReadFrame(line.Get(), lower) && ReadFrame(title.Get(), bounds) &&
               ReadFrame(first.Get(), a) && ReadFrame(second.Get(), b) &&
               a.rect.right > a.rect.left && b.rect.left >= a.rect.right && b.rect.right > b.rect.left,
               "native action sizes and gap")) return;
    auto mounted = [&](int outer, int inset) {
        FrameState group, red, content, one, two;
        if (!ReadFrame(stack, group) || !ReadFrame(light.Get(), red) || !ReadFrame(inner.Get(), content) ||
            !ReadFrame(first.Get(), one) || !ReadFrame(second.Get(), two)) return false;
        std::wcout << L"group=" << RectText(group.rect) << L" red=" << RectText(red.rect)
                   << L" content=" << RectText(content.rect) << L" first=" << RectText(one.rect)
                   << L" second=" << RectText(two.rect) << std::endl;
        return !content.rect.left && !group.rect.left && !red.rect.left && red.rect.right > 0 &&
               content.rect.right <= bounds.rect.right && group.rect.right <= content.rect.right &&
               two.rect.right <= group.rect.right && one.rect.left >= red.rect.right &&
               two.rect.left - one.rect.right == b.rect.left - a.rect.right &&
               one.rect.right - one.rect.left == a.rect.right - a.rect.left &&
               two.rect.right - two.rect.left == b.rect.right - b.rect.left &&
               red.margin.right == outer && one.margin.left == inset && content.margin.top == before.margin.top &&
               host.Retired(close.Get()) && host.leased && !host.premature &&
               host.TitleStacks(stack, title.Get()) && ReadFrame(line.Get(), now) && Equal(lower, now);
    };
    auto restored = [&](int outer, int inset) {
        int value{};
        return host.FramedStackParts(title.Get(), inner.Get(), stack, first.Get(), close.Get(), light.Get()) &&
               host.At(stack, 0, first.Get()) && !host.leased && host.Ready(close.Get()) && host.Unparented(light.Get()) &&
               host.LeadingSpace(inner.Get(), value) && value == outer && host.LeadingSpace(stack, value) && value == inset &&
               host.TrailingSpace(light.Get(), value) && !value && ReadFrame(first.Get(), now) && Equal(a, now) &&
               ReadFrame(second.Get(), now) && Equal(b, now) && ReadFrame(line.Get(), now) && Equal(lower, now);
    };
    if (!Check(binding.Mount(parts) && mounted(12, 10), "red at physical left in original nested stack, no overflow")) return;
    Check(!binding.Invoke(first.Get()) && !binding.Invoke(second.Get()) && binding.Invoke(light.Get()) &&
          host.invoked[0] == close.Get(), "tab actions cannot dispatch the close command");
    auto calls = host.layoutCalls;
    Check(binding.Refresh() && host.layoutCalls == calls, "stable event has no layout writes");
    Check(host.SetLeadingSpace(inner.Get(), 18) && host.SetLeadingSpace(stack, 7) &&
          binding.Refresh(true) && mounted(18, 7) && !host.restoredRetained, "skin refresh moves both margins independently");
    host.accept = false;
    Check(!binding.Refresh(true) && restored(18, 7) && !binding.Invoke(light.Get()), "input loss restores both insets");
    host.accept = true;
    host.rejectMargin = true;
    Check(!binding.Mount(parts) && restored(18, 7), "failure of second transfer rolls back the first");
    host.rejectMargin = false;
    if (!Check(binding.Mount(parts) && host.SetLeadingSpace(inner.Get(), 0) &&
               binding.Refresh(true, false, true) && mounted(0, 7), "explicit zero affects only the frame inset")) return;
    host.refuseFrameOnce = true;
    Check(!binding.Detach() && !host.refuseFrameOnce && !binding.Invoke(light.Get()),
          "failed final arrangement keeps commands inactive until rollback completes");
    calls = host.layoutCalls;
    Check(binding.Detach() && host.layoutCalls > calls && restored(0, 7) && WindowCount() == windows,
          "retry arranges the original frame and stack with the newest margins");
}

inline void ActionCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, line, action, close, light;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&line))) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(action.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(close.GetAddressOf())) &&
               FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(light.GetAddressOf())),
               "native stack and buttons, ordinary Frame standing in for divider image")) return;
    auto image = reinterpret_cast<BYTE*>(gf);
    ActionOwner host{{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                      txorder::Api(image), action.Get(), close.Get(), line.Get()}};
    host.expectedFirst = light.Get();
    auto& layout = host.layout;
    struct Cleanup {
        ActionOwner& host;
        ~Cleanup() {
            for (auto item : {host.expectedFirst, host.text})
                if (host.Contains(host.leading, item)) host.Remove(host.leading, item);
            for (auto item : {host.leading, host.close, host.divider})
                if (host.Contains(host.trailing, item)) host.Remove(host.trailing, item);
        }
    } cleanup{host};
    if (!Check(layout.Size(title.Get(), 440, 53) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               layout.Size(line.Get(), -1, 1) && layout.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               layout.Size(close.Get(), 47, 45) && layout.Anchor(close.Get(), L"RIGHTCENTER") &&
               layout.Size(action.Get(), 130, 25) && layout.Anchor(action.Get(), L"RIGHTCENTER") &&
               layout.Size(light.Get(), 24, 24) && SUCCEEDED(horizontal(stack, 1)) &&
               layout.Anchor(stack, L"TOPLEFT,RIGHT") && SUCCEEDED(set(stack, L"sizeAsParent", L"true")) &&
               host.SetLeadingSpace(stack, 20) && host.Insert(stack, 0, action.Get()) &&
               host.Append(title.Get(), line.Get()) && host.Append(title.Get(), stack) &&
               host.Append(title.Get(), close.Get()) && host.Arrange(title.Get()) && host.Arrange(stack),
               "original full stack, divider and trailing close")) return;
    using Binding = styler::txgui::ActionTitle<ActionOwner>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), stack, action.Get(), close.Get(), light.Get()};
    FrameState before;
    if (!Check(ReadFrame(line.Get(), before), "capture original divider")) return;
    auto original = [&](int inset) {
        int outer{}, inner{};
        return !host.leased && host.Ready(close.Get()) && host.Ready(action.Get()) &&
               host.LeadingSpace(stack, outer) && outer == inset && host.LeadingSpace(action.Get(), inner) && !inner &&
               host.At(stack, 0, action.Get()) && host.Unparented(light.Get());
    };
    auto mounted = [&](int inset) {
        FrameState outer, red, button, separator;
        if (!ReadFrame(stack, outer) || !ReadFrame(light.Get(), red) ||
            !ReadFrame(action.Get(), button) || !ReadFrame(line.Get(), separator)) return false;
        std::wcout << L"stack=" << RectText(outer.rect) << L" red=" << RectText(red.rect)
                   << L" action=" << RectText(button.rect) << L" action margin=" << button.margin.left << std::endl;
        return outer.rect.left == 0 && !outer.margin.left && !red.rect.left && red.rect.right > 0 &&
               button.margin.left == inset && button.rect.left >= red.rect.right && Equal(before, separator) &&
               host.leased && host.Retired(close.Get()) && host.Ready(action.Get()) && !host.premature;
    };
    host.accept = false;
    Check(!binding.Mount(parts) && original(20), "input refusal restores original spacing and command");
    host.accept = true;
    if (!Check(binding.Mount(parts) && mounted(20) && !binding.Invoke(action.Get()) &&
               binding.Invoke(light.Get()) && host.invoked[0] == close.Get(),
               "red at physical edge with independent action in original stack")) return;
    const auto calls = host.layoutCalls;
    Check(binding.Refresh() && calls == host.layoutCalls, "unchanged layout performs no writes");
    Check(host.SetLeadingSpace(stack, 34) && binding.Refresh(true) && mounted(34),
          "new skin spacing moves to existing action");
    host.edge = false;
    Check(!binding.Invoke(light.Get()) && !binding.Refresh() && original(34),
          "loss of leading role restores latest native margin");
    host.edge = true;
    Check(layout.Anchor(close.Get(), L"TOPRIGHT") && binding.Mount(parts) && mounted(34) &&
          binding.Detach() && original(34), "top-right close and detach");
    if (!Check(binding.Mount(parts) && host.SetLeadingSpace(stack, 12), "stage new skin margin")) return;
    host.rejectMargin = true;
    Check(!binding.Refresh(true) && original(12), "failed margin transfer removes old inset and restores new skin");
    host.rejectMargin = false;
    Check(binding.Mount(parts) && host.SetLeadingSpace(stack, 0) && binding.Refresh(true, true) &&
          mounted(0) && binding.Detach() && original(0), "explicit zero spacing survives detach");
}
} // namespace txdialogtest

namespace txdialogtest {
// The first Frame holds a logo and an independently anchored switch.
// Its siblings in the title (status, editor action, Close, rule) stay put.
struct LeadingOwner : DialogOwner {
    DialogOwner& inner;
    Node toggle{}, status{}, editor{};
    bool fits = true;

    bool At(Node parent, unsigned index, Node item) const {
        if (parent == trailing)
            return !index && item == inner.trailing &&
                   Sequence(trailing, {inner.trailing, status, editor, close, divider});
        return Owner::At(parent, index, item);
    }
    bool Contains(Node parent, Node item) const {
        return parent == inner.trailing ? inner.Contains(parent, item) : DialogOwner::Contains(parent, item);
    }
    bool Remove(Node parent, Node item) {
        return parent == inner.trailing ? inner.Remove(parent, item) : DialogOwner::Remove(parent, item);
    }
    bool Append(Node parent, Node item) {
        return parent == inner.trailing ? inner.Append(parent, item) : DialogOwner::Append(parent, item);
    }
    bool RestoreFirst(Node parent, Node item) {
        return parent == inner.trailing && inner.RestoreFirst(parent, item);
    }
    bool Parts(Node title, Node logo, Node button, Node line, Node stack) const {
        return edge && fits && title == trailing && logo == text && button == close && line == divider &&
               stack == leading && At(title, 0, inner.trailing) && Ready(inner.trailing) && Ready(logo) &&
               Ready(toggle) && Ready(status) && Ready(line);
    }
    bool DialogParts(Node title, Node logo, Node button, Node line, Node stack) const {
        txstack::Snapshot empty;
        return Parts(title, logo, button, line, stack) && inner.Sequence(inner.trailing, {logo, toggle}) &&
               stacks.Capture(stack, empty) && empty.typed.items.empty();
    }
    bool DialogGroup(Node title, Node stack, Node logo, Node button, Node line) const {
        txstack::Snapshot group;
        return Parts(title, logo, button, line, stack) && inner.Sequence(inner.trailing, {toggle, stack}) &&
               stacks.Capture(stack, group) && ((group.typed.items.size() == 1 && At(stack, 0, logo)) ||
               (group.typed.items.size() == 2 && At(stack, 0, expectedFirst) && At(stack, 1, logo)));
    }
    bool TitleStacks(Node stack, Node title) const {
        return Owner::TitleStacks(stack, title) && DialogGroup(title, stack, text, close, divider);
    }
    bool TakeInput(Node stack, Node title) {
        return TitleStacks(stack, title) && At(stack, 1, text) && Owner::TakeInput(stack, title);
    }
};

inline void LeadingFrameCheck(HMODULE gf, Node stack, Set set, Orientation horizontal) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, frame, logo, status, line, toggle, editor, close, red;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory, "original frame factory")) return;
    for (auto item : {title.GetAddressOf(), frame.GetAddressOf(), logo.GetAddressOf(), status.GetAddressOf(), line.GetAddressOf()}) {
        if (FAILED(factory->CreateInstance(nullptr, IID_IUnknown, reinterpret_cast<void**>(item)))) {
            Check(false, "create native frames");
            return;
        }
    }
    for (auto item : {toggle.GetAddressOf(), editor.GetAddressOf(), close.GetAddressOf(), red.GetAddressOf()}) {
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(item))) {
            Check(false, "create native buttons");
            return;
        }
    }
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner inner{{txstack::Api(image), txlayout::Api(image), set, stack, frame.Get()},
                      txorder::Api(image), logo.Get()};
    LeadingOwner host{{{txstack::Api(image), txlayout::Api(image), set, stack, title.Get()},
                       txorder::Api(image), logo.Get(), close.Get(), line.Get()},
                       inner, toggle.Get(), status.Get(), editor.Get()};
    host.expectedFirst = red.Get();
    auto& layout = host.layout;
    struct Cleanup {
        LeadingOwner& h;
        ~Cleanup() {
            for (auto c : {h.expectedFirst, h.text})
                if (h.Contains(h.leading, c)) h.Remove(h.leading, c);
            for (auto c : {h.text, h.toggle, h.leading})
                if (h.Contains(h.inner.trailing, c)) h.Remove(h.inner.trailing, c);
            for (auto c : {h.inner.trailing, h.status, h.editor, h.close, h.divider})
                if (h.Contains(h.trailing, c)) h.Remove(h.trailing, c);
        }
    } cleanup{host};
    auto part = [&](Node c, int width, int height, const wchar_t* anchor, const wchar_t* margin) {
        return layout.Size(c, width, height) && layout.Anchor(c, anchor) && SUCCEEDED(set(c, L"margin", margin));
    };
    if (!Check(layout.Size(title.Get(), 750, 52) && layout.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               part(frame.Get(), 200, 52, L"LEFTCENTER", L"0,0,0,0") &&
               part(logo.Get(), 88, 20, L"LEFTCENTER", L"25,0,0,0") &&
               part(toggle.Get(), 42, 26, L"LEFTCENTER", L"150,0,0,0") &&
               part(status.Get(), 330, 20, L"LEFTCENTER", L"200,0,0,0") &&
               part(editor.Get(), 110, 32, L"RIGHTCENTER", L"0,0,45,0") &&
               SUCCEEDED(set(editor.Get(), L"hidden", L"true")) &&
               part(close.Get(), 15, 22, L"RIGHTCENTER", L"0,0,30,0") &&
               layout.Size(line.Get(), -1, 1) && layout.Anchor(line.Get(), L"BOTTOMLEFT,RIGHT") &&
               SUCCEEDED(horizontal(stack, 1)) && layout.Anchor(stack, L"LEFTCENTER") &&
               SUCCEEDED(set(stack, L"autoWidth", L"true")) && SUCCEEDED(set(stack, L"autoHeight", L"true")) &&
               layout.Size(red.Get(), 24, 24) && inner.Append(frame.Get(), logo.Get()) &&
               inner.Append(frame.Get(), toggle.Get()), "build physical leading frame with independent toggle")) return;
    for (auto child : {frame.Get(), status.Get(), editor.Get(), close.Get(), line.Get()})
        if (!Check(host.Append(title.Get(), child), "original outer sibling")) return;
    std::array<Node, 4> untouched{frame.Get(), toggle.Get(), status.Get(), line.Get()};
    std::array<FrameState, 4> baseline;
    FrameState original, now;
    if (!Check(host.Arrange(title.Get()) && host.Arrange(frame.Get()) && ReadFrame(logo.Get(), original),
               "original frame layout")) return;
    for (unsigned i = 0; i < untouched.size(); ++i)
        if (!ReadFrame(untouched[i], baseline[i])) { Check(false, "initial sibling state"); return; }
    auto stable = [&] {
        for (unsigned i = 0; i < untouched.size(); ++i)
            if (!ReadFrame(untouched[i], now) || !Equal(baseline[i], now)) return false;
        return host.At(title.Get(), 0, frame.Get());
    };
    auto restored = [&] {
        return stable() && !host.leased && host.Ready(close.Get()) && host.Unparented(stack) &&
               host.Unparented(red.Get()) && inner.Sequence(frame.Get(), {logo.Get(), toggle.Get()}) &&
               ReadFrame(logo.Get(), now) && Equal(original, now);
    };
    auto mounted = [&] {
        FrameState group, light, icon;
        if (!ReadFrame(stack, group) || !ReadFrame(red.Get(), light) || !ReadFrame(logo.Get(), icon)) return false;
        std::wcout << L"inner=" << RectText(baseline[0].rect) << L" group=" << RectText(group.rect)
                   << L" red=" << RectText(light.rect) << L" icon=" << RectText(icon.rect)
                   << L" toggle=" << RectText(baseline[1].rect) << std::endl;
        return stable() && !baseline[0].rect.left && !group.rect.left && !light.rect.left &&
               light.rect.right > 0 && light.rect.right <= icon.rect.left && icon.rect.right <= group.rect.right &&
               group.rect.right <= baseline[1].rect.left && host.leased && !host.premature &&
               host.Retired(close.Get()) && host.TitleStacks(stack, title.Get());
    };
    using Binding = styler::txgui::DialogTitle<LeadingOwner>;
    Binding binding(host);
    Binding::Parts parts{title.Get(), logo.Get(), close.Get(), line.Get(), stack, red.Get(), frame.Get()};
    auto wrong = parts;
    wrong.frame = status.Get();
    Check(!binding.Mount(wrong) && restored(), "nonleading frame rejected before reparenting");
    inner.refuseAppend = true;
    Check(!binding.Mount(parts) && restored(), "failed inner insertion restores original icon before toggle");
    inner.refuseAppend = false;
    if (!Check(binding.Mount(parts) && mounted() && ReadFrame(editor.Get(), now) && now.hidden,
               "red at physical left, hidden editor unchanged and no switch overlap")) return;
    Check(!binding.Invoke(toggle.Get()) && !binding.Invoke(editor.Get()) && !binding.Invoke(logo.Get()) &&
          binding.Invoke(red.Get()) && host.invoked[0] == close.Get(), "only the red sender routes close");
    const auto calls = host.layoutCalls;
    Check(binding.Refresh() && calls == host.layoutCalls, "unchanged event performs no layout writes");
    Check(SUCCEEDED(set(editor.Get(), L"hidden", L"false")) && host.Arrange(title.Get()) &&
          binding.Refresh(true) && mounted() && host.Ready(editor.Get()), "editor revealed by skin keeps its owner");
    host.fits = false;
    Check(!binding.Invoke(red.Get()) && !binding.Refresh() && restored() && host.Ready(editor.Get()),
          "loss of available space blocks stale close and restores both levels");
    host.fits = true;
    host.loseEdgeOnInput = true;
    Check(!binding.Mount(parts) && !host.edge && restored(), "input callback invalidation restores the original order");
    host.edge = true;
    host.loseEdgeOnInput = false;
    Check(binding.Mount(parts) && binding.Detach() && restored() && !binding.Invoke(red.Get()) &&
          WindowCount() == windows, "detach restores icon, command and current skin without adding a window");
}

// A Frame owns the header and the close button. No intermediate panel.
// Independent LEFTCENTER labels leave a shared leading inset. The native
// anchor positions the lamp. Rectangles below only verify the result.
struct AnchoredOwner : ActionOwner {
    styler::txgui::AnchoredCaption<Node> parts{};
    int naturalWidth{};
    bool FitsLeadingSpace(Node light, int space) const {
        FrameState state;
        return naturalWidth > 0 && naturalWidth <= space && ReadFrame(light, state) &&
               state.margin.left == 0 && state.margin.right == 0;
    }
    bool InlineCaption(Node title, Node button, Node light) const {
        return edge && compatible && title == trailing && parts.Matches(*this, title, button, light);
    }
    bool At(Node parent, unsigned index, Node item) const {
        txorder::Snapshot actual;
        return parent == trailing && index == 0 && order.Capture(parent, actual) &&
               actual.elements.Same(actual.frames) && !actual.frames.items.empty() &&
               actual.frames.items.front().Get() == item;
    }
    bool Insert(Node parent, unsigned index, Node item) {
        return !index && item == expectedFirst && InlineCaption(parent, parts.close, nullptr) &&
               Prepend(parent, item);
    }
    bool TakeInput(Node title, Node commands) {
        ++inputTakes;
        if (!accept || title != commands || !At(title, 0, expectedFirst) ||
            !InlineCaption(title, parts.close, expectedFirst)) return false;
        leased = true;
        if (loseEdgeOnInput) edge = false;
        return true;
    }
    bool SetRetired(Node button, bool retire) {
        if (retire) {
            ++retireCalls;
            if (!leased || !At(trailing, 0, expectedFirst)) premature = true;
        }
        return SUCCEEDED(set(button, L"enable", retire ? L"false" : L"true")) &&
               SUCCEEDED(set(button, L"hidden", retire ? L"true" : L"false"));
    }
};

inline void AnchoredCheck(HMODULE gf, Set set) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> title, strip, label, detail, line, first, second, close, a, b, red, replacement, fresh;
    ComPtr<IUnknown> innerA, innerB, iconA, iconB;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory, "native frame factory")) return;
    for (auto p : {title.GetAddressOf(), strip.GetAddressOf(), label.GetAddressOf(), detail.GetAddressOf(),
                   line.GetAddressOf(), innerA.GetAddressOf(), innerB.GetAddressOf()})
        if (FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(p)))) { Check(false, "measured frame"); return; }
    for (auto p : {first.GetAddressOf(), second.GetAddressOf(), close.GetAddressOf(), a.GetAddressOf(),
                   b.GetAddressOf(), red.GetAddressOf(), replacement.GetAddressOf(), fresh.GetAddressOf(),
                   iconA.GetAddressOf(), iconB.GetAddressOf()})
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(p))) { Check(false, "button"); return; }
    auto image = reinterpret_cast<BYTE*>(gf);
    AnchoredOwner h{{{{txstack::Api(image), txlayout::Api(image), set, nullptr, title.Get()}, txorder::Api(image)}}};
    auto& p = h.parts;
    p = {title.Get(), strip.Get(), label.Get(), detail.Get(), first.Get(), second.Get(),
         close.Get(), a.Get(), b.Get(), line.Get()};
    auto& l = h.layout;
    h.expectedFirst = red.Get();
    h.naturalWidth = 18;
    struct Cleanup {
        DialogOwner& owner;
        ~Cleanup() {
            txorder::Snapshot snapshot;
            if (owner.order.Capture(owner.trailing, snapshot))
                for (auto const& item : snapshot.frames.items) owner.Remove(owner.trailing, item.Get());
        }
    };
    auto container = [&](Node parent) {
        return DialogOwner{{txstack::Api(image), txlayout::Api(image), set, nullptr, parent}, txorder::Api(image)};
    };
    auto left = container(p.firstAction), right = container(p.secondAction);
    auto innerLeft = container(innerA.Get()), innerRight = container(innerB.Get());
    Cleanup outer{h}, leftCleanup{left}, rightCleanup{right}, innerACleanup{innerLeft}, innerBCleanup{innerRight};
    auto prepare = [&](Node item, int w, int height, const wchar_t* anchor, RECT margin = {}) {
        return l.Size(item, w, height) && l.Anchor(item, anchor) && l.Margin(item, margin);
    };
    if (!Check(l.Size(p.title, 840, 53) && l.Anchor(p.title, L"TOPLEFT,RIGHT") &&
               prepare(p.strip, -1, 6, L"TOPLEFT,RIGHT") && prepare(p.line, -1, 1, L"BOTTOMLEFT,RIGHT") &&
               prepare(p.label, 132, 16, L"LEFTCENTER", {20,0,0,0}) &&
               prepare(p.detail, 214, 14, L"LEFTCENTER", {20,25,0,0}) &&
               prepare(p.firstSwitch, 56, 18, L"RIGHTCENTER", {0,0,200,0}) &&
               prepare(p.secondSwitch, 56, 18, L"RIGHTCENTER", {0,0,100,0}) &&
               prepare(p.firstAction, 30, 30, L"RIGHTCENTER", {0,0,320,0}) &&
               prepare(p.secondAction, 30, 30, L"RIGHTCENTER", {0,0,350,0}) &&
               prepare(p.close, 38, 36, L"TOPRIGHT") && prepare(replacement.Get(), 38, 36, L"TOPRIGHT") &&
               prepare(red.Get(), h.naturalWidth, 22, L"LEFTCENTER") &&
               prepare(fresh.Get(), h.naturalWidth, 22, L"LEFTCENTER") &&
               left.Append(p.firstAction, innerA.Get()) && right.Append(p.secondAction, innerB.Get()) &&
               innerLeft.Append(innerA.Get(), iconA.Get()) && innerRight.Append(innerB.Get(), iconB.Get()),
               "two independent lines and nested action controls")) return;
    for (auto item : {p.strip, p.label, p.detail, p.firstSwitch, p.secondSwitch, p.close,
                      p.firstAction, p.secondAction, p.line})
        if (!h.Append(p.title, item)) { Check(false, "original child"); return; }
    if (!Check(h.Arrange(p.title), "native anchored layout")) return;
    const std::array<Node, 8> retained{p.strip, p.label, p.detail, p.firstSwitch, p.secondSwitch,
                                       p.firstAction, p.secondAction, p.line};
    std::array<FrameState, 8> baseline{};
    for (unsigned i = 0; i < retained.size(); ++i)
        if (!ReadFrame(retained[i], baseline[i])) { Check(false, "read original"); return; }
    auto preserved = [&] {
        FrameState now;
        for (unsigned i = 0; i < retained.size(); ++i)
            if (!ReadFrame(retained[i], now) || !Equal(baseline[i], now)) return false;
        return left.Sequence(p.firstAction, {innerA.Get()}) && right.Sequence(p.secondAction, {innerB.Get()}) &&
               innerLeft.Sequence(innerA.Get(), {iconA.Get()}) && innerRight.Sequence(innerB.Get(), {iconB.Get()}) &&
               h.Ready(iconA.Get()) && h.Ready(iconB.Get());
    };
    auto mounted = [&] {
        FrameState lamp;
        return h.leased && !h.premature && h.Retired(p.close) && h.At(p.title, 0, h.expectedFirst) &&
               h.Ready(h.expectedFirst) && ReadFrame(h.expectedFirst, lamp) && !lamp.rect.left &&
               lamp.rect.right > 0 && lamp.rect.right <= baseline[1].rect.left &&
               lamp.rect.right <= baseline[2].rect.left && lamp.rect.top >= baseline[0].rect.bottom &&
               lamp.rect.bottom <= baseline.back().rect.top && preserved();
    };
    auto restored = [&] {
        return h.Ready(p.close) && !h.leased && h.Unparented(h.expectedFirst) &&
               h.Sequence(p.title, {p.strip, p.label, p.detail, p.firstSwitch, p.secondSwitch, p.close,
                                    p.firstAction, p.secondAction, p.line});
    };
    using Binding = styler::txgui::TitleRow<AnchoredOwner, true>;
    Binding binding(h);
    Binding::Row row{p.title, p.title};
    row.buttons[0] = {p.close, h.expectedFirst};
    h.loseEdgeOnInput = true;
    Check(!binding.Mount(row) && restored() && !h.retireCalls && preserved(), "handoff failure leaves originals intact");
    h.edge = true;
    h.loseEdgeOnInput = false;
    if (!Check(binding.Mount(row) && mounted(), "native red at left, two labels and all actions untouched")) return;
    const auto layouts = h.layoutCalls, skins = h.skinCalls;
    Check(binding.Refresh() && h.layoutCalls == layouts && h.skinCalls == skins, "stable notification has no layout writes");
    Check(!binding.Invoke(p.firstSwitch) && !binding.Invoke(p.secondSwitch) && !binding.Invoke(p.firstAction) &&
          !binding.Invoke(p.secondAction) && !binding.Invoke(iconA.Get()) && !binding.Invoke(iconB.Get()) &&
          !h.invoked[0] && binding.Invoke(red.Get()) && h.invoked[0] == p.close, "only red routes the window command");
    Check(h.SetLeadingSpace(p.detail, 12) && !binding.Invoke(red.Get()) && !binding.Refresh(true) && restored(),
          "a smaller second inset rejects stale input and restores close");
    Check(!binding.Mount(row) && restored() && h.SetLeadingSpace(p.detail, 20) && binding.Mount(row) && mounted(),
          "reacquire only after both labels fit");
    Check(h.SetLeadingSpace(p.label, 0) && !binding.Invoke(red.Get()) && !binding.Refresh() && restored() &&
          h.SetLeadingSpace(p.label, 20) && binding.Mount(row) && mounted(), "first inset removed then restored");
    txorder::Snapshot order;
    if (!Check(h.order.Capture(p.title, order) && h.Remove(p.title, p.close) && h.Append(p.title, replacement.Get()),
               "skin replaces original close")) return;
    for (auto chain : {&order.frames, &order.elements})
        for (auto& item : chain->items) if (item.Get() == p.close) item = replacement;
    p.close = replacement.Get();
    h.expectedFirst = fresh.Get();
    row.buttons[0] = {p.close, h.expectedFirst};
    Check(h.order.Restore(order) && !binding.Invoke(red.Get()) && binding.Rebind(row) && mounted() &&
          h.Ready(close.Get()) && h.Unparented(red.Get()) && !binding.Invoke(red.Get()) &&
          binding.Invoke(fresh.Get()) && h.invoked[0] == p.close, "new command invalidates old red without moving siblings");
    h.compatible = false;
    Check(!binding.Invoke(fresh.Get()) && !binding.Refresh() && restored() && preserved(), "title role withdrawn");
    h.compatible = true;
    Check(binding.Mount(row) && binding.Detach() && restored() && preserved() && windows == WindowCount(),
          "detach restores both native orders and creates no extra window");
}

// Measured Frames stand in for the host-owned centered image and body.
// The fixture owns the semantic title/overlay flags and the anchor writes.
struct AlertOwner : DialogOwner {
    styler::txgui::AlertCaption<Node> parts{};
    bool reserved{}, covered{}, coverOnAnchor{}, sharedInput{};
    bool SharedAlertInput(Node owner, Node title, Node body, Node button, Node light) const {
        return sharedInput && !centered && AlertHeader(owner, title, body, nullptr, button) &&
               Ready(body) && (!light || light == expectedFirst);
    }
    Node anchored{};
    bool AlertHeader(Node owner, Node title, Node body, Node icon, Node button) const {
        return compatible && edge && reserved && !covered && title == trailing && icon == centered &&
               button == close && Sequence(owner, {title, body});
    }
    bool Anchor(Node light, const wchar_t* value) {
        if (!layout.Anchor(light, value)) return false;
        anchored = !wcscmp(value, L"TOPLEFT") ? light : nullptr;
        if (coverOnAnchor) covered = true;
        return true;
    }
    bool TopLeft(Node light) const { return light && light == anchored; }
    bool InlineCaption(Node title, Node button, Node light) const {
        return parts.Matches(*this, title, button, light);
    }
    bool At(Node parent, unsigned index, Node item) const {
        return parent == trailing && !index && Sequence(parent, {item, centered, close});
    }
    bool Skin(Node light, Role role, std::uint32_t rgb) {
        return role == Role::Close && light == expectedFirst && Owner::Skin(light, role, rgb);
    }
    bool Insert(Node parent, unsigned index, Node item) {
        return item == expectedFirst && parts.Insert(*this, parent, index, item);
    }
    bool TakeInput(Node title, Node commands) {
        ++inputTakes;
        if (!accept || title != commands || !At(title, 0, expectedFirst) ||
            !InlineCaption(title, close, expectedFirst)) return false;
        leased = true;
        if (loseEdgeOnInput) covered = true;
        return true;
    }
    bool SetRetired(Node button, bool retire) {
        if (retire) {
            ++retireCalls;
            if (!leased || !At(trailing, 0, expectedFirst)) premature = true;
        }
        return SUCCEEDED(set(button, L"enable", retire ? L"false" : L"true")) &&
               SUCCEEDED(set(button, L"hidden", retire ? L"true" : L"false"));
    }
};

inline void AlertCheck(HMODULE gf, Set set) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> owner, title, body, icon, close, red, next, other, action;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory, "alert frame factory")) return;
    for (auto p : {owner.GetAddressOf(), title.GetAddressOf(), body.GetAddressOf(), icon.GetAddressOf()})
        if (FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(p)))) { Check(false, "alert frame"); return; }
    for (auto p : {close.GetAddressOf(), red.GetAddressOf(), next.GetAddressOf(), other.GetAddressOf(), action.GetAddressOf()})
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(p))) { Check(false, "alert button"); return; }
    auto image = reinterpret_cast<BYTE*>(gf);
    auto container = [&](Node item) {
        return DialogOwner{{txstack::Api(image), txlayout::Api(image), set, nullptr, item}, txorder::Api(image)};
    };
    auto root = container(owner.Get()), content = container(body.Get());
    AlertOwner h{container(title.Get())};
    auto& p = h.parts;
    p = {owner.Get(), title.Get(), body.Get(), icon.Get(), close.Get()};
    h.centered = p.image;
    h.close = p.close;
    h.expectedFirst = red.Get();
    struct Cleanup {
        DialogOwner& owner;
        ~Cleanup() {
            txorder::Snapshot snapshot;
            if (owner.order.Capture(owner.trailing, snapshot))
                for (auto const& child : snapshot.frames.items) owner.Remove(owner.trailing, child.Get());
        }
    };
    Cleanup outer{root}, inner{content}, header{h};
    auto& l = h.layout;
    if (!Check(l.Size(p.owner, 420, 300) && l.Size(p.title, 420, 160) && l.Size(p.body, 420, 160) &&
               l.Anchor(p.body, L"BOTTOMLEFT") && l.Size(p.image, 88, 76) && l.Anchor(p.image, L"TOPCENTER") &&
               l.Margin(p.image, {0,41,0,0}) && l.Size(p.close, 47, 45) && l.Anchor(p.close, L"TOPRIGHT") &&
               l.Size(next.Get(), 47, 45) && l.Anchor(next.Get(), L"TOPRIGHT") &&
               l.Size(red.Get(), 24, 24) && l.Size(other.Get(), 24, 24) && l.Size(action.Get(), 70, 26) &&
               l.Anchor(action.Get(), L"BOTTOMCENTER") && root.Append(p.owner, p.title) && root.Append(p.owner, p.body) &&
               h.Append(p.title, p.image) && h.Append(p.title, p.close) && content.Append(p.body, action.Get()) &&
               root.Arrange(p.owner) && h.Arrange(p.title) && content.Arrange(p.body), "original alert with overlapping body")) return;
    FrameState center, panel, key, frame;
    if (!Check(ReadFrame(p.image, center) && ReadFrame(p.body, panel) && ReadFrame(action.Get(), key) &&
               ReadFrame(p.title, frame) && panel.rect.top > frame.rect.top && panel.rect.top < frame.rect.bottom &&
               center.rect.left > 0, "body begins inside the first frame, picture stays centered")) return;
    auto preserved = [&] {
        FrameState state;
        return root.Sequence(p.owner, {p.title, p.body}) && content.Sequence(p.body, {action.Get()}) &&
               ReadFrame(p.image, state) && Equal(center, state) && ReadFrame(p.body, state) && Equal(panel, state) &&
               ReadFrame(action.Get(), state) && Equal(key, state);
    };
    auto released = [&] {
        return preserved() && !h.leased && h.Ready(p.close) && h.Unparented(h.expectedFirst) &&
               h.Sequence(p.title, {p.image, p.close});
    };
    auto mounted = [&] {
        FrameState lamp;
        return preserved() && h.leased && !h.premature && h.Retired(p.close) &&
               h.At(p.title, 0, h.expectedFirst) && ReadFrame(h.expectedFirst, lamp) &&
               !lamp.rect.left && !lamp.rect.top && lamp.rect.right > 0 && lamp.rect.bottom > 0 &&
               lamp.rect.right <= center.rect.left && lamp.rect.bottom <= panel.rect.top;
    };
    using Binding = styler::txgui::TitleRow<AlertOwner, true>;
    Binding binding(h);
    Binding::Row row{p.title, p.title};
    row.buttons[0] = {p.close, h.expectedFirst};
    Check(!binding.Mount(row) && released() && !h.skinCalls, "no title inferred from first frame or width");
    h.reserved = true;
    h.coverOnAnchor = true;
    Check(!binding.Mount(row) && !h.inputTakes && !h.retireCalls && released(),
          "overlay during anchor assignment prevents insertion");
    h.coverOnAnchor = h.covered = false;
    h.loseEdgeOnInput = true;
    Check(!binding.Mount(row) && !h.retireCalls && released(), "overlay during handoff keeps original close");
    h.loseEdgeOnInput = h.covered = false;
    if (!Check(binding.Mount(row) && mounted(), "native top left corner without moving picture or body")) return;
    const auto layouts = h.layoutCalls, skins = h.skinCalls;
    Check(binding.Refresh() && h.layoutCalls == layouts && h.skinCalls == skins, "unchanged title has no layout writes");
    Check(!binding.Invoke(action.Get()) && !binding.Invoke(p.image) && !h.invoked[0] &&
          binding.Invoke(red.Get()) && h.invoked[0] == p.close, "body action never routes to close");
    h.invoked[0] = nullptr;
    h.covered = true;
    Check(!binding.Invoke(red.Get()) && !h.invoked[0] && !binding.Refresh() && released(),
          "overlay revokes stale click before refresh");
    h.covered = false;
    Check(binding.Mount(row) && h.Remove(p.title, red.Get()) && binding.Refresh(true) && mounted(),
          "restore the same red after skin removes it");
    Check(h.Anchor(red.Get(), L"TOPCENTER") && h.Arrange(p.title) && !binding.Invoke(red.Get()) &&
          !binding.Refresh() && released(), "a centered red is never actionable");
    if (!Check(binding.Mount(row) && mounted() && h.Remove(p.title, p.close) && h.Append(p.title, next.Get()) &&
               !binding.Invoke(red.Get()), "skin replaces close and invalidates old sender")) return;
    p.close = h.close = next.Get();
    h.expectedFirst = other.Get();
    row.buttons[0] = {p.close, h.expectedFirst};
    Check(binding.Rebind(row) && mounted() && h.Ready(close.Get()) && h.Unparented(red.Get()) &&
          !binding.Invoke(red.Get()) && binding.Invoke(other.Get()) && h.invoked[0] == p.close,
          "only current red invokes replacement close");
    Check(binding.Detach() && released() && !binding.Invoke(other.Get()) && windows == WindowCount(),
          "restore native alert and input without an extra window");

    if (!Check(h.Remove(p.title, p.image) && l.Anchor(p.body, L"TOPLEFT") &&
               root.Arrange(p.owner) && content.Arrange(p.body) && ReadFrame(p.body, panel) &&
               ReadFrame(action.Get(), key) && panel.rect.top == frame.rect.top &&
               panel.rect.left == frame.rect.left, "image-free alert and body share origin")) return;
    p.image = h.centered = nullptr;
    auto bodyIntact = [&] {
        FrameState state;
        return root.Sequence(p.owner, {p.title, p.body}) && content.Sequence(p.body, {action.Get()}) &&
               ReadFrame(p.body, state) && Equal(panel, state) && ReadFrame(action.Get(), state) &&
               Equal(key, state) && content.Ready(action.Get());
    };
    auto restored = [&] {
        return bodyIntact() && !h.leased && h.Ready(p.close) && h.Unparented(h.expectedFirst) &&
               h.Sequence(p.title, {p.close});
    };
    Check(!binding.Mount(row) && restored(), "shared origin requires explicit input clearance");
    h.sharedInput = true;
    h.loseEdgeOnInput = true;
    const auto retiredBefore = h.retireCalls;
    Check(!binding.Mount(row) && h.retireCalls == retiredBefore && restored(),
          "body takes input before retirement, close stays enabled");
    h.loseEdgeOnInput = h.covered = false;
    FrameState lamp;
    if (!Check(binding.Mount(row) && h.Retired(p.close) && h.Sequence(p.title, {other.Get(), p.close}) &&
               ReadFrame(other.Get(), lamp) && !lamp.rect.left && !lamp.rect.top && lamp.rect.right > 0 &&
               bodyIntact(), "single red first in original shared header")) return;
    h.invoked[0] = nullptr;
    Check(binding.Refresh(true) && !binding.Invoke(action.Get()) && !h.invoked[0] &&
          binding.Invoke(other.Get()) && h.invoked[0] == p.close && bodyIntact(), "shared header command isolation");
    h.sharedInput = false;
    Check(!binding.Invoke(other.Get()) && !binding.Refresh() && restored(),
          "shared body revokes stale click and restores close");
    h.sharedInput = true;
    if (!Check(binding.Mount(row) && root.Remove(p.owner, p.body) && root.Prepend(p.owner, p.body) &&
               !binding.Invoke(other.Get()) && !binding.Refresh() && h.Ready(p.close) && !h.leased,
               "body order change releases original close")) return;
    Check(root.Remove(p.owner, p.body) && root.Append(p.owner, p.body) && binding.Mount(row) &&
          binding.Detach() && restored() && windows == WindowCount(), "shared header remount and detach");
}

struct SiblingOwner : Owner {
    DialogOwner& outer;
    DialogOwner& header;
    Node close, content;
    bool SiblingCaption(Node root, Node title, Node button, Node current) const {
        return edge && root == trailing && title == leading && button == close &&
               Ready(root) && Ready(title) && outer.Sequence(root, {button, title, content}) &&
               (header.Sequence(title, {}) || (current && header.Sequence(title, {current})));
    }
    bool Contains(Node parent, Node item) const {
        return (parent == leading ? header : outer).Contains(parent, item);
    }
    bool Unparented(Node item) const { return outer.Unparented(item); }
    bool At(Node parent, unsigned index, Node item) const {
        return parent == leading && !index && header.Sequence(parent, {item});
    }
    bool Insert(Node parent, unsigned index, Node item) {
        return !index && parent == leading && header.Sequence(parent, {}) && header.Append(parent, item);
    }
    bool Remove(Node parent, Node item) {
        return parent == leading && header.Remove(parent, item);
    }
    bool TakeInput(Node title, Node root) {
        ++inputTakes;
        if (!accept || !SiblingCaption(root, title, close, expectedFirst) || !At(title, 0, expectedFirst)) return false;
        leased = true;
        if (loseEdgeOnInput) edge = false;
        return true;
    }
    bool SetRetired(Node item, bool retire) {
        if (retire) {
            ++retireCalls;
            if (!leased || !At(leading, 0, expectedFirst)) premature = true;
        }
        return SUCCEEDED(set(item, L"enable", retire ? L"false" : L"true")) &&
               SUCCEEDED(set(item, L"hidden", retire ? L"true" : L"false"));
    }
};

inline void SiblingCheck(HMODULE gf, Set set) {
    using Factory = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, void**);
    auto get = reinterpret_cast<Factory>(GetProcAddress(gf, "DllGetClassObject"));
    constexpr GUID frameId{0xdda0ed51, 0xb482, 0x4a5b, {0xa2, 0xb4, 0x31, 0xa3, 0x17, 0x68, 0xcd, 0x1d}};
    const auto windows = WindowCount();
    ComPtr<IClassFactory> factory;
    ComPtr<IUnknown> root, title, content, close, red, nextClose, nextRed, other;
    if (!Check(get && SUCCEEDED(get(frameId, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&root))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&title))) &&
               SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&content))), "native owner and title frames")) return;
    for (auto item : {close.GetAddressOf(), red.GetAddressOf(), nextClose.GetAddressOf(), nextRed.GetAddressOf(), other.GetAddressOf()})
        if (!FixtureFactory(ButtonId, ButtonId, reinterpret_cast<void**>(item))) { Check(false, "native button"); return; }
    auto image = reinterpret_cast<BYTE*>(gf);
    DialogOwner outer{{txstack::Api(image), txlayout::Api(image), set, nullptr, root.Get()}, txorder::Api(image)};
    DialogOwner header{{txstack::Api(image), txlayout::Api(image), set, nullptr, title.Get()}, txorder::Api(image)};
    SiblingOwner h{{txstack::Api(image), txlayout::Api(image), set, title.Get(), root.Get()},
                   outer, header, close.Get(), content.Get()};
    h.expectedFirst = red.Get();
    auto& l = h.layout;
    struct Cleanup {
        DialogOwner& parent;
        ~Cleanup() {
            txorder::Snapshot snapshot;
            if (parent.order.Capture(parent.trailing, snapshot))
                for (auto const& item : snapshot.frames.items) parent.Remove(parent.trailing, item.Get());
        }
    } outerCleanup{outer}, headerCleanup{header};
    for (auto button : {red.Get(), nextRed.Get(), close.Get(), nextClose.Get()}) {
        bool light = button == red.Get() || button == nextRed.Get();
        if (!Check(l.Size(button, 24, 24) && l.Anchor(button, light ? L"LEFTCENTER" : L"TOPRIGHT"),
                   "native button alignment")) return;
    }
    if (!Check(l.Size(root.Get(), 496, 550) && l.Size(title.Get(), -1, 40) && l.Anchor(title.Get(), L"TOPLEFT,RIGHT") &&
               l.Size(content.Get(), -1, 440) && l.Anchor(content.Get(), L"BOTTOMLEFT,RIGHT") &&
               outer.Append(root.Get(), close.Get()) && outer.Append(root.Get(), title.Get()) &&
               outer.Append(root.Get(), content.Get()) && h.Arrange(root.Get()), "original sibling layout")) return;
    FrameState base, now;
    if (!Check(ReadFrame(content.Get(), base), "record original content")) return;
    auto stable = [&] {
        return outer.Sequence(root.Get(), {h.close, title.Get(), content.Get()}) &&
               ReadFrame(content.Get(), now) && Equal(base, now);
    };
    auto mounted = [&] {
        FrameState frame, light;
        return stable() && h.leased && !h.premature && h.Retired(h.close) && h.Ready(h.expectedFirst) &&
               h.At(title.Get(), 0, h.expectedFirst) && ReadFrame(title.Get(), frame) &&
               ReadFrame(h.expectedFirst, light) && !frame.rect.left && !light.rect.left &&
               light.rect.right > 0 && light.rect.bottom <= frame.rect.bottom;
    };
    auto restored = [&] {
        return stable() && !h.leased && h.Ready(h.close) && header.Sequence(title.Get(), {}) &&
               h.Unparented(h.expectedFirst);
    };
    using Binding = styler::txgui::SiblingTitle<SiblingOwner>;
    Binding binding(h);
    Binding::Row row{title.Get(), root.Get()};
    row.buttons[0] = {close.Get(), red.Get()};
    auto extra = row;
    extra.buttons[1] = {content.Get(), nextRed.Get()};
    Check(!binding.Mount(extra) && restored(), "no additional window roles");
    Check(header.Append(title.Get(), other.Get()) && !binding.Mount(row) && h.Ready(other.Get()) &&
          header.Remove(title.Get(), other.Get()) && restored(), "occupied header stays intact");
    h.loseEdgeOnInput = true;
    Check(!binding.Mount(row) && !h.retireCalls && restored(), "lost edge during handoff never retires close");
    h.edge = true;
    h.loseEdgeOnInput = false;
    if (!Check(binding.Mount(row) && mounted(), "original frame left edge, retired sibling, unchanged body")) return;
    const auto layouts = h.layoutCalls, skins = h.skinCalls;
    Check(binding.Refresh() && h.layoutCalls == layouts && h.skinCalls == skins, "clean refresh has no layout or skin writes");
    Check(h.Remove(title.Get(), red.Get()) && !binding.Invoke(red.Get()) && binding.Refresh(true) && mounted(),
          "skin removal blocks stale click and restores original frame");
    txorder::Snapshot order;
    if (!Check(outer.order.Capture(root.Get(), order) && outer.Remove(root.Get(), close.Get()) &&
               outer.Append(root.Get(), nextClose.Get()), "skin replaces close")) return;
    order.frames.items.front() = order.elements.items.front() = nextClose.Get();
    h.close = nextClose.Get();
    h.expectedFirst = nextRed.Get();
    row.buttons[0] = {h.close, h.expectedFirst};
    Check(outer.order.Restore(order) && !binding.Invoke(red.Get()) && binding.Rebind(row) && mounted() &&
          h.Ready(close.Get()) && h.Unparented(red.Get()), "same title new command, old sender invalidated");
    Check(!binding.Invoke(red.Get()) && !binding.Invoke(other.Get()) && binding.Invoke(nextRed.Get()) &&
          h.invoked[0] == nextClose.Get(), "only current close dispatches");
    Check(header.Append(title.Get(), other.Get()) && !binding.Invoke(nextRed.Get()) && !binding.Refresh() &&
          h.Ready(nextClose.Get()) && !h.leased && header.Sequence(title.Get(), {other.Get()}) &&
          header.Remove(title.Get(), other.Get()) && restored(), "new header content survives rollback");
    h.accept = false;
    Check(!binding.Mount(row) && restored(), "refused input leaves original usable");
    h.accept = true;
    Check(binding.Mount(row) && mounted() && binding.Detach() && restored() && !binding.Invoke(nextRed.Get()) &&
          windows == WindowCount(), "detach restores current command without an extra window");
}
} // namespace txdialogtest
