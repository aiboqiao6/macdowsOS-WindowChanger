#pragma once
#include "../../txgui-window.h"
#include "txgui-gf-api.h"
#include "txgui-paint-observer.h"
#include "txgui-stack-order.h"
#include "txgui-frame-layout.h"

// Shared native operations for the installed GF split header. Each window
// pins the original parents and their members through teardown.
namespace txsplit {
using Node = IUnknown*;
using Ptr = ComPtr<IUnknown>;
using Role = styler::txgui::Role;

inline bool Screen(Node n, RECT& box) {
    using Get = HRESULT(STDMETHODCALLTYPE*)(Node, RECT*);
    auto get = Slot<Get>(n, 0x254 / 4);
    if (!get || FAILED(get(n, &box))) return false;
    // GF maps the two corners separately. Their horizontal order is
    // reversed in a mirrored HWND. Only inspect the physical extent here.
    if (box.left > box.right) std::swap(box.left, box.right);
    return !IsRectEmpty(&box);
}
inline bool State(Node n, bool hidden, bool enabledState) {
    using Get = HRESULT(STDMETHODCALLTYPE*)(Node, BOOL*);
    auto hide = Slot<Get>(n, 0x158 / 4), enabled = Slot<Get>(n, 0x168 / 4);
    BOOL h{}, e{};
    return hide && enabled && SUCCEEDED(hide(n, &h)) && SUCCEEDED(enabled(n, &e)) &&
           bool(h) == hidden && bool(e) == enabledState;
}
inline bool State(Node n, bool hidden) {
    return State(n, hidden, !hidden);
}
inline bool Parent(Node child, Node expected) {
    Ptr actual;
    auto get = Slot<txorder::Get>(child, 0x100 / 4);
    return get && SUCCEEDED(get(child, &actual)) && actual.Get() == expected;
}
inline bool Stack(Node n, int orientation) {
    using Get = HRESULT(STDMETHODCALLTYPE*)(Node, int*);
    if (!n || *reinterpret_cast<void***>(n) != reinterpret_cast<void**>(gfImage + 0x220f58)) return false;
    auto get = Slot<Get>(n, 0x30c / 4);
    int result{};
    return get == reinterpret_cast<Get>(gfImage + 0x93b00) && SUCCEEDED(get(n, &result)) && result == orientation;
}

// The GF filter chain holds one reference until the subscription ends.
class FrameFilter : public txobserve::Filter {
    LONG refs{1};
    Ptr filters;
    txobserve::FilterChange remove{};
protected:
    Node source;
    DWORD thread{GetCurrentThreadId()};
    bool listening{};
    virtual ~FrameFilter() = default;
public:
    explicit FrameFilter(Node n) : Filter(n, gfImage), source(n) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        auto left = InterlockedDecrement(&refs);
        if (!left) delete this;
        return left;
    }
    bool Connect(bool plainFrame = false) {
        constexpr GUID id{0x85675a56,0xf6f5,0x4d26,{0x83,0x34,0x88,0x8f,0xf3,0x1d,0xde,0x43}};
        if (FAILED(source->QueryInterface(id, &filters)) || !filters) return false;
        auto table = *reinterpret_cast<void***>(filters.Get());
        // IGFFrame and IGFButton expose the same filter interface but
        // have distinct implementations in this GF build.
        if (table != reinterpret_cast<void**>(gfImage + (plainFrame ? 0x1f3598 : 0x1f50fc)) ||
            table[7] != gfImage + (plainFrame ? 0x81000 : 0x937d0) ||
            table[8] != gfImage + (plainFrame ? 0x81020 : 0x937f0)) return false;
        if (FAILED(reinterpret_cast<txobserve::FilterChange>(table[7])(filters.Get(), this))) return false;
        remove = reinterpret_cast<txobserve::FilterChange>(table[8]);
        listening = true;
        return true;
    }
    bool Disconnect() {
        listening = false;
        if (remove && FAILED(remove(filters.Get(), this))) return false;
        remove = nullptr;
        filters.Reset();
        return true;
    }
    HRESULT STDMETHODCALLTYPE Stage8(Node, txobserve::Arg*, BOOL*, LRESULT*, BOOL*, BOOL*) override {
        return S_OK;
    }
};

// A full-size sibling of the application surface may intercept all input
// without disabling the HWND. Never change its visibility or routing flags.
// Retain the transition even if it disappears inside ReleaseCapture.
class LayerFilter final : public FrameFilter {
    HWND window;
public:
    unsigned changes{};
    LayerFilter(Node n, HWND h) : FrameFilter(n), window(h) {}
    static UINT Changed() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.GF.LayerChanged.v1");
        return message;
    }
    HRESULT STDMETHODCALLTYPE Stage7(Node sender, txobserve::Arg* arg, BOOL*, LRESULT*, BOOL*, BOOL*) override {
        if (!listening || sender != source || thread != GetCurrentThreadId() || !arg ||
            (arg->code != 0x454 && arg->code != 0x458)) return S_OK;
        ++changes;
        // Let the window's own guarded dispatch release a title capture.
        // A business control can own capture on the same HWND.
        if (GetCapture() == window && Changed()) {
            ComPtr<LayerFilter> keepAlive(this);
            SendMessageW(window, Changed(), 0, 0);
        }
        return S_OK;
    }
};

// GF commits an attribute before its notification. Correct just the changed
// attribute in that notification, before the framework can paint or hit it.
// No window callback, layout traversal or periodic check is needed.
using SetAttribute = HRESULT(__cdecl*)(Node, const wchar_t*, const wchar_t*);
class OriginalButton final : public FrameFilter {
    Node group;
    SetAttribute set;
    bool repairing{};
public:
    unsigned changes{};
    OriginalButton(Node n, Node parent, SetAttribute apply) : FrameFilter(n), group(parent), set(apply) {}
    HRESULT STDMETHODCALLTYPE Stage7(Node sender, txobserve::Arg* arg, BOOL*, LRESULT*, BOOL*, BOOL*) override {
        constexpr unsigned hiddenChanged = 0x454, enabledChanged = 0x458;
        if (!listening || repairing || sender != source || thread != GetCurrentThreadId() || !arg ||
            (arg->code != hiddenChanged && arg->code != enabledChanged) ||
            State(source, true) || !Parent(source, group)) return S_OK;
        ComPtr<OriginalButton> keepAlive(this);
        ++changes;
        repairing = true;
        if (arg->code == hiddenChanged) set(source, L"hidden", L"true");
        else set(source, L"enable", L"false");
        repairing = false;
        return S_OK;
    }
};

// GF already translated the drawing context to the new button. Only fill
// that control's own area. Never draw over an original control.
class Glyph final : public FrameFilter {
    HWND window;
    unsigned role;
public:
    bool enabled{true}, hot{}, down{};
    unsigned paints{}, rejected{};
    Glyph(Node n, HWND w, unsigned i) : FrameFilter(n), window(w), role(i) {}
    HRESULT STDMETHODCALLTYPE Stage7(Node sender, txobserve::Arg* arg, BOOL* handled, LRESULT*, BOOL* route,
                                     BOOL* observers) override {
        if (!arg || arg->code != 0x385) return S_OK;
        if (sender != source || thread != GetCurrentThreadId() || !handled || !route || !observers ||
            arg->size < sizeof(*arg) || !arg->graphics) {
            ++rejected;
            return S_OK;
        }
        auto table = *reinterpret_cast<void***>(arg->graphics);
        RECT area{};
        if (table != reinterpret_cast<void**>(gfImage + 0x1eaf9c) || table[0x58 / 4] != gfImage + 0x19870 ||
            !Screen(source, area)) {
            ++rejected;
            return S_OK;
        }
        RECT local{0, 0, area.right - area.left, area.bottom - area.top};
        using Fill = void(__thiscall*)(void*, DWORD, const RECT*, const SIZE*);
        auto fill = reinterpret_cast<Fill>(table[0x58 / 4]);
        styler::txgui::PaintLight(local, {role, enabled, GetForegroundWindow() == window, hot, down},
            [&](DWORD color, const RECT& box, const SIZE& round) { fill(arg->graphics, color, &box, &round); });
        *handled = TRUE;
        *route = *observers = FALSE;
        ++paints;
        return S_OK;
    }
};

struct Owner {
    using Node = txsplit::Node;
    using Set = SetAttribute;
    HWND window{};
    Node popup{}, root{}, title{}, sidebar{}, header{}, content{}, commands{}, extra{};
    std::array<Node, 3> originals{};
    txlayout::Api layout{gfImage};
    txorder::Api order{gfImage};
    txstack::Api stacks{gfImage};
    Set set = reinterpret_cast<Set>(GetProcAddress(reinterpret_cast<HMODULE>(gfImage),
        "?SetFrameAttribute@GFSpyFuncHelper@@YAJPAUIGFFrame@@PB_W1@Z"));
    Ptr leading, windowRoot, bodyRoot, reservedRow;
    Node column{};
    txstack::Snapshot originalRows;
    txlayout::State firstRow, headerPanel;
    std::array<Ptr, 3> lights;
    std::array<ComPtr<Glyph>, 3> glyphs;
    std::array<ComPtr<OriginalButton>, 3> observers;
    struct Layer {
        Ptr frame;
        ComPtr<LayerFilter> filter;
    };
    std::vector<Layer> layers;
    unsigned pressedAt{};
    unsigned InputRevision() const {
        unsigned revision{};
        for (auto& layer : layers) if (layer.filter) revision += layer.filter->changes;
        for (auto& observer : observers) if (observer) revision += observer->changes;
        return revision;
    }
    txstack::Snapshot actions;
    txorder::Snapshot originalSide, originalTitle;
    std::vector<Ptr> navigation;
    bool ReadItems(Node panel, std::vector<Ptr>& items) const {
        using Get = HRESULT(STDMETHODCALLTYPE*)(Node, int, Node*);
        auto get = Slot<Get>(panel, 0x32c / 4);
        if (get != reinterpret_cast<Get>(gfImage + 0x17cc30)) return false;
        for (unsigned i = 0; i < 128; ++i) {
            Ptr item;
            if (FAILED(get(panel, i, &item)) || !item) return !items.empty();
            items.push_back(item);
        }
        return false;
    }
    bool input{}, held{}, reflected{};
    LONG leftCenter{}, rightCenter{};
    static bool Align(Owner& h, Node row, Node actions, bool reverse) {
        if (row != h.leading.Get() || actions != h.commands) return false;
        if (!reverse && !h.reflected) return true;
        txlayout::State group;
        if (!h.layout.Read(actions, group)) return false;
        // Only mirror a native trailing group we can restore exactly.
        // A replacement skin may have already reset its own anchor.
        const auto anchor = group.policy[8];
        if (reverse && anchor != h.rightCenter && !(h.reflected && anchor == h.leftCenter)) return false;
        if (reverse) h.reflected = true;
        if ((reverse || anchor == h.leftCenter) &&
            !h.layout.Anchor(actions, reverse ? L"LEFTCENTER" : L"RIGHTCENTER")) return false;
        if (!h.layout.Anchor(row, reverse ? L"TOPRIGHT,BOTTOM" : L"TOPLEFT,BOTTOM")) return false;
        h.reflected = reverse;
        return true;
    }
    using Listener = bool(*)(Owner&, bool);
    Listener listen{};
    void* receiver{};
    unsigned dispatches{};
    const char* stage{"candidate"};
    bool IsLight(Node item) const {
        return item && (item == lights[0].Get() || item == lights[1].Get() || item == lights[2].Get());
    }
    static bool Allowed(unsigned i, DWORD style) {
        const DWORD flag = i == 1 ? WS_MINIMIZEBOX : i == 2 ? WS_MAXIMIZEBOX : WS_SYSMENU;
        return (style & flag) != 0;
    }
    bool CanPress(Node light) const {
        for (unsigned i = 0; i < lights.size(); ++i)
            if (light == lights[i].Get())
                return glyphs[i] && glyphs[i]->enabled && Allowed(i, GetWindowLongW(window, GWL_STYLE));
        return false;
    }
    // A role can be temporarily unavailable without a template change.
    // Keep its slot and native button, including while the other lights work.
    bool SyncCapability(unsigned i, DWORD style) {
        const bool enabled = Allowed(i, style);
        if (!glyphs[i]) return false;
        if (glyphs[i]->enabled == enabled) return true;
        glyphs[i]->enabled = enabled;
        return SUCCEEDED(set(lights[i].Get(), L"enable", enabled ? L"true" : L"false"));
    }
    bool SyncCapabilities() {
        const auto style = GetWindowLongW(window, GWL_STYLE);
        return SyncCapability(1, style) && SyncCapability(2, style);
    }
    bool Ready(Node n) const {
        for (unsigned i : {1u, 2u})
            if (n == lights[i].Get() && glyphs[i]) return State(n, false, glyphs[i]->enabled);
        return State(n, false);
    }
    bool Retired(Node n) const { return State(n, true); }
    bool Contains(Node parent, Node item) const { return Parent(item, parent); }
    bool Unparented(Node n) const { return Parent(n, nullptr); }
    bool Sequence(Node parent, std::initializer_list<Node> expected) const {
        txorder::Snapshot tree;
        if (!order.Capture(parent, tree) || tree.frames.items.size() != expected.size()) return false;
        unsigned i{};
        for (auto item : expected) if (tree.frames.items[i++].Get() != item) return false;
        return true;
    }
    bool StackSequence(Node parent, std::initializer_list<Node> expected) const {
        txstack::Snapshot group;
        if (!stacks.Capture(parent, group)) return false;
        unsigned i{};
        for (auto item : expected)
            if (item && (i == group.typed.items.size() || group.typed.items[i++].Get() != item)) return false;
        return i == group.typed.items.size();
    }
    bool At(Node stack, unsigned index, Node button) const {
        Ptr item;
        using Get = HRESULT(STDMETHODCALLTYPE*)(Node, int, Node*);
        auto get = Slot<Get>(stack, 0x32c / 4);
        return get == reinterpret_cast<Get>(gfImage + 0x17cc30) &&
               SUCCEEDED(get(stack, index, &item)) && item.Get() == button;
    }
    bool Insert(Node parent, unsigned index, Node child) {
        if (parent != leading.Get()) return false;
        if (column && child == header && !layout.Margin(child, headerPanel.margin)) return false;
        return stacks.InsertAt(parent, child, index);
    }
    bool Remove(Node parent, Node item) {
        if (parent == leading.Get()) return stacks.Remove(parent, item);
        if (column && parent == sidebar) {
            // The second row belongs to the sidebar. Exchange only the
            // first item, preserving its measured size in the original stack.
            if (item != header || !At(sidebar, 0, item) ||
                !stacks.InsertAt(sidebar, reservedRow.Get(), 0)) return false;
            if (!stacks.Remove(sidebar, item)) {
                stacks.Remove(sidebar, reservedRow.Get());
                return false;
            }
            return true;
        }
        using Erase = HRESULT(STDMETHODCALLTYPE*)(Node, Node);
        auto erase = Slot<Erase>(parent, 53);
        return (parent == title || parent == sidebar) && Contains(parent, item) &&
               erase == reinterpret_cast<Erase>(gfImage + 0x40d0) && SUCCEEDED(erase(parent, item));
    }
    bool RestoreMember(Node parent, Node item, Node) {
        if (column && parent == sidebar) {
            if (item != header || !layout.Margin(item, firstRow.margin) ||
                !stacks.InsertAt(sidebar, item, 0)) return false;
            if (Parent(reservedRow.Get(), sidebar) && !stacks.Remove(sidebar, reservedRow.Get())) return false;
            return stacks.Restore(originalRows);
        }
        using Add = HRESULT(STDMETHODCALLTYPE*)(Node, Node, Node);
        auto add = Slot<Add>(parent, 52);
        if ((parent != title && parent != sidebar) || !Unparented(item) ||
            add != reinterpret_cast<Add>(gfImage + 0x4090) || FAILED(add(parent, item, nullptr))) return false;
        // The Element and Frame chains can have distinct orders. Replace
        // content in each of its original slots, without sorting siblings.
        auto tree = parent == sidebar ? originalSide : originalTitle;
        if (item == leading.Get()) {
            for (auto chain : {&tree.frames, &tree.elements}) {
                auto& items = chain->items;
                auto it = std::find_if(items.begin(), items.end(), [&](auto& v) { return v.Get() == content; });
                if (it == items.end()) return false;
                *it = item;
            }
        }
        return order.Restore(tree);
    }
    bool Arrange(Node parent) { return layout.Layout(parent); }
    bool TitleInset(Node n, int& inset) const {
        txlayout::State s;
        if (n != title || !layout.Read(n, s)) return false;
        inset = s.margin.left;
        return true;
    }
    bool SetTitleInset(Node n, int value) {
        txlayout::State s;
        if (n != title || !layout.Read(n, s)) return false;
        s.margin.left = value;
        return layout.Margin(n, s.margin);
    }
    bool HoldCaptionWidth(Node n) {
        if (n != commands || FAILED(set(n, L"autoWidth", L"false"))) return false;
        return held = true;
    }
    bool ResumeCaptionWidth(Node n) {
        if (!held || n != commands || FAILED(set(n, L"autoWidth", L"true"))) return false;
        held = false;
        return true;
    }
    bool Skin(Node light, Role role, std::uint32_t) {
        const auto i = static_cast<unsigned>(role);
        if (light != lights[i].Get()) return false;
        if (glyphs[i]) return true;
        glyphs[i].Attach(new Glyph(light, window, i));
        return glyphs[i]->Connect() && SyncCapability(i, GetWindowLongW(window, GWL_STYLE));
    }
    bool SetRetired(Node source, bool value) {
        const auto found = std::find(originals.begin(), originals.end(), source);
        if (found == originals.end()) return false;
        auto& observer = observers[found - originals.begin()];
        // Unsubscribe before restoring either property, including rollback.
        if (!value && observer) {
            if (!observer->Disconnect()) return false;
            observer.Reset();
        }
        if (FAILED(set(source, L"enable", value ? L"false" : L"true")) ||
            FAILED(set(source, L"hidden", value ? L"true" : L"false"))) return false;
        if (!value || observer) return true;
        observer.Attach(new OriginalButton(source, commands, set));
        return observer->Connect();
    }
    template<class P, class R> bool SplitHeader(const P& p, const R& row) const {
        if (p.root != root || p.title != title || p.sidebar != sidebar || p.header != header ||
            p.content != content || row.commands != commands || row.leading != leading.Get() ||
            !Parent(title, root) || !Parent(sidebar, column ? column : root) ||
            (column && !Parent(column, root)) || !Parent(commands, title) ||
            !Parent(extra, commands) || !Ready(extra)) return false;
        for (Node n : {root, title, sidebar, header, content, commands, leading.Get()})
            if (!Ready(n)) return false;
        for (unsigned i = 0; i < 3; ++i)
            if (row.buttons[i].original != originals[i] || row.buttons[i].light != lights[i].Get()) return false;
        return true;
    }
    bool Fits() const {
        RECT body{}, strip{}, first{}, last{}, panel{}, main{}, end{};
        return Screen(root, body) && Screen(title, strip) && Screen(lights[0].Get(), first) &&
               Screen(lights[2].Get(), last) && Screen(header, panel) && Screen(content, main) &&
               Screen(commands, end) && strip.left == body.left &&
               std::abs(first.left - body.left - MulDiv(first.right - first.left, 8, styler::txgui::LightSlot)) <= 1 &&
               first.top >= strip.top && first.bottom <= strip.bottom && last.right <= panel.left &&
               panel.right <= main.left && main.right <= end.left;
    }
    bool TakeInput(Node row, Node last) {
        stage = "native edge and input";
        return row == leading.Get() && last == commands && Fits() && (input || (input = listen(*this, true)));
    }
    void RestoreInput(Node, Node) {
        if (input && listen(*this, false)) input = false;
    }
    template<class P, class R> bool SplitInput(const P&, const R&) const { return input && Fits(); }
    bool Dispatch(Role role, Node original) {
        if (!input || pressedAt != InputRevision() || !CanPress(lights[unsigned(role)].Get()) ||
            !Retired(original) || originals[unsigned(role)] != original ||
            !IsWindowEnabled(window) || !Parent(original, commands) ||
            ReadIntent(original) != static_cast<txcaption::Intent>(role)) return false;
        // Keep the original window in charge of close vetoes and state changes.
        ++dispatches;
        SendMessageW(window, WM_SYSCOMMAND, role == Role::Close ? SC_CLOSE :
                     role == Role::Minimize ? SC_MINIMIZE : IsZoomed(window) ? SC_RESTORE : SC_MAXIMIZE, 0);
        return true;
    }
    bool Prepare() {
        stage = "GF input layers";
        for (auto& layer : layers) {
            layer.filter.Attach(new LayerFilter(layer.frame.Get(), window));
            if (!layer.filter->Connect(true)) return false;
        }
        stage = "GF object factory";
        using Create = HRESULT(__cdecl*)(REFCLSID, REFIID, void**);
        auto make = reinterpret_cast<Create>(GetProcAddress(reinterpret_cast<HMODULE>(gfImage),
                    "?CreateObject@GF@Util@@YAJABU_GUID@@0PAPAX@Z"));
        constexpr GUID rowId{0xfcaa4ce1,0x0cce,0x4d72,{0xbc,0x81,0xe9,0x5f,0x3c,0xcb,0x86,0xd9}};
        constexpr GUID buttonId{0x70551436,0x19c4,0x4f25,{0xbf,0xc8,0x32,0x2d,0x86,0xae,0x1a,0x9c}};
        auto create = [&](REFCLSID id, Ptr& p) {
            return make && SUCCEEDED(make(id, id, reinterpret_cast<void**>(p.GetAddressOf()))) && p;
        };
        if (!set || !create(rowId, leading)) return false;
        if (column) {
            // Use a plain, empty native frame with exactly the original
            // size policy. It has no action, image, filter or pointer input.
            constexpr GUID frameId{0xdda0ed51,0xb482,0x4a5b,{0xa2,0xb4,0x31,0xa3,0x17,0x68,0xcd,0x1d}};
            using Factory = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
            auto factory = reinterpret_cast<Factory>(GetProcAddress(reinterpret_cast<HMODULE>(gfImage),
                                                                  "DllGetClassObject"));
            ComPtr<IClassFactory> frames;
            if (firstRow.policy[4] <= 0 || firstRow.policy[5] <= 0 || !factory ||
                FAILED(factory(frameId, IID_PPV_ARGS(&frames))) || !frames ||
                FAILED(frames->CreateInstance(nullptr, IID_PPV_ARGS(&reservedRow))) || !reservedRow ||
                !layout.PhysicalSize(reservedRow.Get(), firstRow.policy[4], firstRow.policy[5]) ||
                FAILED(set(reservedRow.Get(), L"enable", L"false"))) return false;
        }
        auto row = leading.Get();
        using Direction = HRESULT(STDMETHODCALLTYPE*)(Node, int);
        auto direction = Slot<Direction>(row, 0x310 / 4);
        // Read the framework's alignment tags on the unattached panel.
        // Do not change the original command group to discover its policy.
        txlayout::State sample;
        if (!layout.Anchor(row, L"RIGHTCENTER") || !layout.Read(row, sample)) return false;
        rightCenter = sample.policy[8];
        if (!layout.Anchor(row, L"LEFTCENTER") || !layout.Read(row, sample)) return false;
        leftCenter = sample.policy[8];
        if (leftCenter == rightCenter) return false;
        // The title provides the entire cross axis. GF measures the main
        // axis from the original content, the header and the three lights.
        if (direction != reinterpret_cast<Direction>(gfImage + 0x17ca90) || FAILED(direction(row, 1)) ||
            !layout.Anchor(row, L"TOPLEFT,BOTTOM") || FAILED(set(row, L"autoWidth", L"true"))) return false;
        stage = "native button factory";
        for (auto& light : lights)
            if (!create(buttonId, light) || !layout.Size(light.Get(), styler::txgui::LightSlot, styler::txgui::LightSlot) ||
                !layout.Anchor(light.Get(), L"LEFTCENTER") ||
                // The public skin property uses the same scale as Size. The
                // window DPI and the framework's internal zoom can differ.
                FAILED(set(light.Get(), L"margin", light.Get() == lights[0].Get() ?
                           L"8,0,0,0" : L"0,0,0,0"))) return false;
        return true;
    }
    bool Clean() {
        bool ok = true;
        for (auto& layer : layers) if (layer.filter) ok = layer.filter->Disconnect() && ok;
        for (auto& observer : observers) if (observer) ok = observer->Disconnect() && ok;
        for (auto& glyph : glyphs) if (glyph) ok = glyph->Disconnect() && ok;
        return ok && !input && !held;
    }
    ~Owner() { Clean(); }
};
} // namespace txsplit
