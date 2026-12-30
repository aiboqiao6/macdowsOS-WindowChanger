#pragma once
#include "txgui-split-host.h"
#include "txgui-events.h"

namespace txsplit {
// A GF-only skin update can complete during mouse capture, including
// inside ReleaseCapture. Dispatch checks this revision after capture ends.
struct Route : styler::txgui::SplitPaneWindow<Owner> {
    using Base = styler::txgui::SplitPaneWindow<Owner>;
    Owner& owner;
    explicit Route(Owner& host) : Base(host), owner(host) {}
    bool Down(Node light) {
        const auto revision = owner.InputRevision();
        if (!owner.CanPress(light) || !Base::Down(light)) return false;
        owner.pressedAt = revision;
        return true;
    }
    void CancelStalePress() {
        if (owner.pressedAt != owner.InputRevision()) Cancel();
    }
    bool Invoke(Node light) {
        const auto previous = std::exchange(owner.pressedAt, owner.InputRevision());
        const bool invoked = Base::Invoke(light);
        owner.pressedAt = previous;
        return invoked;
    }
};
using Parts = Route::Parts;
using Row = Route::Buttons;

inline Node Hit(Node root, POINT screen) {
    auto hit = VerifiedHit();
    Ptr found, id;
    if (!hit || FAILED(hit(root, &screen, &found)) || !found || FAILED(found.As(&id))) return nullptr;
    // For identity comparison only. The title members are held by Owner.
    return id.Get();
}

// Only follow the StandardWin shell, content wrapper and direct split panes.
// Never collect the page tree, text, graphics or page event subscriptions.
class Selector {
    using Count = HRESULT(__cdecl*)(Node, unsigned*);
    using Get = HRESULT(__cdecl*)(Node, int, Node*);
    HMODULE module = reinterpret_cast<HMODULE>(gfImage);
    Count count = reinterpret_cast<Count>(GetProcAddress(module, "?GetFrameCount@GFSpyFuncHelper@@YAJPAUIGFFrame@@PAI@Z"));
    Get get = reinterpret_cast<Get>(GetProcAddress(module, "?GetFrameByIndex@GFSpyFuncHelper@@YAJPAUIGFFrame@@HPAPAU2@@Z"));
    unsigned budget = 96;
    bool valid = true;
    using Items = std::vector<Ptr>;
    Items Children(Node parent) {
        unsigned size{};
        if (!valid || !parent || FAILED(count(parent, &size)) || size > budget) {
            valid = false;
            return {};
        }
        budget -= size;
        Items children(size);
        for (unsigned i = 0; i < size; ++i) {
            Ptr item;
            if (FAILED(get(parent, i, &item)) || !item || FAILED(item.As(&children[i])) || !children[i]) {
                valid = false;
                return {};
            }
        }
        return children;
    }
    static bool Type(Node n, const wchar_t* expected) {
        auto type = reinterpret_cast<const wchar_t*(__cdecl*)(Node)>(gfImage + 0x1b0600)(n);
        return type && !wcscmp(type, expected);
    }
    static bool Frame(Node n) { return Type(n, L"IGFFrame") && State(n, false); }
    static bool Commands(Owner& host, Node group, std::array<Node, 3>& sources, txstack::Snapshot& slots) {
        if (!host.stacks.Capture(group, slots) || slots.typed.items.size() != 4) return false;
        const auto extra = slots.typed.items.front().Get();
        if (!VerifiedHint(extra) || ReadIntent(extra) != txcaption::Intent::Unknown || !host.Ready(extra)) return false;
        uintptr_t sink{};
        for (unsigned i = 1; i < 4; ++i) {
            auto button = slots.typed.items[i].Get();
            auto role = ReadIntent(button);
            if (role == txcaption::Intent::Unknown || sources[unsigned(role)] || !host.Ready(button)) return false;
            const auto e = txevents::Inspect(button, gfImage);
            if (!e.profile || !e.complete || e.numeric.size() != 1 || !e.listeners.empty() || !e.named.empty() ||
                e.numeric[0].id != 0x1003 || !e.numeric[0].sink || (sink && e.numeric[0].sink != sink)) return false;
            sources[unsigned(role)] = button;
            sink = e.numeric[0].sink;
        }
        return true;
    }
    bool Pane(Owner& h, Parts& p, Node body) {
        auto panes = Children(body);
        if (panes.size() < 2) return true;
        for (auto& bar : panes) {
            txlayout::State title;
            if (!Frame(bar.Get()) || !h.layout.Read(bar.Get(), title) || title.margin.left <= 0 ||
                title.rect.top != 0 || title.margin.left != title.rect.left) continue;
            auto groups = Children(bar.Get());
            if (groups.size() != 2 || !Stack(groups[0].Get(), 1) || !Stack(groups[1].Get(), 1)) continue;
            for (unsigned k : {0u, 1u}) {
                txstack::Snapshot slots;
                std::array<Node, 3> sources{};
                if (!Commands(h, groups[k].Get(), sources, slots)) continue;
                for (auto& side : panes) {
                    txlayout::State panel;
                    if (side == bar || !Frame(side.Get()) || !h.layout.Read(side.Get(), panel) ||
                        panel.rect.left || panel.rect.top != title.rect.top || panel.rect.right != title.rect.left)
                        continue;
                    auto children = Children(side.Get());
                    for (size_t i = 0; i + 1 < children.size(); ++i) {
                        auto header = children[i].Get();
                        txlayout::State cap;
                        if (!Stack(header, 0) || !h.Ready(header) || !h.layout.Read(header, cap) ||
                            cap.rect.top < title.rect.top || cap.rect.top >= title.rect.bottom) continue;
                        // An auto-height sidebar header can transiently have
                        // two visible rows at startup. Only its upper item
                        // belongs to the title, even when row two is hidden.
                        auto panelOwner = side.Get(), next = children[i+1].Get();
                        txstack::Snapshot rows;
                        if (!h.stacks.Capture(header, rows)) continue;
                        if (rows.typed.items.size() == 2) {
                            auto upper = rows.typed.items[0].Get(), lower = rows.typed.items[1].Get();
                            txlayout::State item;
                            const RECT empty{};
                            if (!Frame(upper) || !Type(lower, L"IGFFrame") || !h.layout.Read(upper, item) ||
                                !EqualRect(&item.margin, &empty) || item.rect.top || item.rect.left ||
                                item.rect.bottom <= 0 || cap.rect.top + item.rect.bottom > title.rect.bottom)
                                continue;
                            h.originalRows = std::move(rows);
                            h.headerPanel = cap;
                            h.firstRow = item;
                            h.column = side.Get();
                            panelOwner = header;
                            header = upper;
                            next = lower;
                        } else if (cap.rect.bottom > title.rect.bottom) continue;
                        if (p.root || !h.order.Capture(side.Get(), h.originalSide) ||
                            !h.order.Capture(bar.Get(), h.originalTitle)) return false;
                        h.bodyRoot = body;
                        h.root = body;
                        h.title = bar.Get();
                        h.sidebar = panelOwner;
                        h.header = header;
                        h.commands = groups[k].Get();
                        h.content = groups[1-k].Get();
                        h.originals = sources;
                        h.actions = std::move(slots);
                        h.extra = h.actions.typed.items.front().Get();
                        p = {body, h.sidebar, header, next, h.title, h.content};
                    }
                }
            }
        }
        return true;
    }
public:
    bool Select(Owner& h, Parts& p) {
        if (!count || !get || !VerifiedHit() || !h.popup || !h.set || !Type(h.popup, L"IGFStandardWin")) return false;
        h.windowRoot = h.popup;
        for (auto& shell : Children(h.popup)) {
            if (!Frame(shell.Get())) continue;
            auto layers = Children(shell.Get());
            for (auto layer = layers.begin(); layer != layers.end(); ++layer) {
                if (!Frame(layer->Get())) continue;
                for (auto& body : Children(layer->Get())) {
                    if (!Frame(body.Get())) continue;
                    const auto previous = p.root;
                    if (!Pane(h, p, body.Get())) return false;
                    if (previous || !p.root) continue;
                    // Only compare sibling bounds already assigned by GF.
                    // Hidden covers are absent from normal input hit tests.
                    txlayout::State surface;
                    if (!h.layout.Read(layer->Get(), surface) || IsRectEmpty(&surface.rect)) continue;
                    for (auto above = layer + 1; above != layers.end(); ++above) {
                        txlayout::State overlay;
                        if (Type(above->Get(), L"IGFFrame") && h.layout.Read(above->Get(), overlay) &&
                            EqualRect(&surface.rect, &overlay.rect))
                            h.layers.push_back({*above, {}});
                    }
                }
            }
        }
        return valid && p.root && h.Ready(h.content) && h.Ready(h.commands);
    }
};
} // namespace txsplit
