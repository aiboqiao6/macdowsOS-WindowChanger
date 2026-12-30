#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <type_traits>
#include <utility>

// Source integration for TXGui. The owner holds strong references through
// Detach, provides the original command callbacks, and calls Refresh from
// its template/skin notifications before presenting. Host methods run on
// the UI thread and report errors as false, without throwing. TakeInput
// must be idempotent and scoped to this title, including during a refresh.
namespace styler::txgui {
enum class Role : unsigned {
    Close,
    Minimize,
    MaximizeOrRestore
};
inline constexpr std::array<std::uint32_t, 3> LightRgb{0xff5f57, 0xffbd2e, 0x28c840};

inline constexpr int LightSlot = 20, LightDiameter = 12;
inline constexpr std::uint32_t LightDisabledRgb = 0x969696;
// Only for painting inside a slot already arranged by GF.
inline constexpr int LightInset(int extent) {
    return (extent * (LightSlot - LightDiameter) + LightSlot) / (2 * LightSlot);
}

enum class InlineSizing {
    Fixed,
    Content,
    Column
};
template <class Host, InlineSizing Sizing = InlineSizing::Content> class ToolTitle;
template <class Host> class SplitPaneTitle;
template <class Host> class NoticeStackTitle;
template <class Host, bool ExistingStack = false> class PopupIconTitle;
template <class Host> using SplitIconTitle = PopupIconTitle<Host, true>;

template <class Host, bool InlineClose = false, bool SiblingClose = false, class Guard = void, bool VerifyInput = false,
          InlineSizing Sizing = InlineSizing::Fixed>
class TitleRow {
    static_assert(!InlineClose || !SiblingClose);
    static constexpr bool tools = Sizing != InlineSizing::Fixed;
    static_assert(!tools || (InlineClose && std::is_void_v<Guard> && !VerifyInput));

  public:
    using Node = typename Host::Node;
    struct Pair {
        Node original{}, light{};
    };
    struct Row {
        Node leading{}, commands{};
        std::array<Pair, 3> buttons{}; // Role order. Leave absent roles empty.
    };

  private:
    template <class, InlineSizing> friend class ToolTitle;
    friend class SplitPaneTitle<Host>;
    Host &host;
    Guard *guard;
    Row row{};
    bool active{}, changing{}, leased{};
    std::array<bool, 3> touched{};

    static bool Distinct(Row const &r) {
        if (!r.leading || !r.commands || !r.buttons[0].original)
            return false;
        if ((r.leading == r.commands) != InlineClose)
            return false;
        if constexpr (InlineClose || SiblingClose)
            if (r.buttons[1].original || r.buttons[2].original)
                return false;
        std::array<Node, 8> used{r.leading, r.commands};
        std::size_t count = 2;
        for (auto const &pair : r.buttons) {
            if (bool(pair.original) != bool(pair.light))
                return false;
            if (!pair.original)
                continue;
            for (auto item : {pair.original, pair.light}) {
                for (std::size_t i = 0; i < count; ++i)
                    if (used[i] == item)
                        return false;
                used[count++] = item;
            }
        }
        return true;
    }
    bool TitleMatches(Row const &r) const {
        if constexpr (!std::is_void_v<Guard>) {
            return guard && guard->Matches(r);
        } else if constexpr (Sizing == InlineSizing::Column) {
            return host.ToolColumnCaption(r.leading, r.buttons[0].original, row.buttons[0].light);
        } else if constexpr (tools) {
            return host.ToolCaption(r.leading, r.buttons[0].original, row.buttons[0].light);
        } else if constexpr (InlineClose) {
            // During a rebind the old light can still precede the new content.
            return host.InlineCaption(r.leading, r.buttons[0].original, row.buttons[0].light);
        } else if constexpr (SiblingClose) {
            // The empty title Frame and the close button share an owner.
            // Validate the actual command identity even before refresh.
            return host.SiblingCaption(r.commands, r.leading, r.buttons[0].original, row.buttons[0].light);
        } else {
            return host.TitleStacks(r.leading, r.commands);
        }
    }
    bool Eligible(Row const &r, bool fresh) const {
        if (!Distinct(r) || !TitleMatches(r))
            return false;
        for (auto pair : r.buttons) {
            if (!pair.original)
                continue;
            if (!host.Contains(r.commands, pair.original) || !host.Ready(pair.light))
                return false;
            if (fresh && (!host.Ready(pair.original) || !host.Unparented(pair.light)))
                return false;
        }
        return true;
    }
    // Older tool hosts certify only forward rows in ToolCaption. New hosts
    // report the original count including the hidden close, never the lamp.
    template <class T>
    static auto ToolOrder(T &owner, Node stack, bool &fromEnd, unsigned &count, int)
        -> decltype(owner.ToolOrder(stack, fromEnd, count)) {
        return owner.ToolOrder(stack, fromEnd, count) && count != 0;
    }
    static bool ToolOrder(Host &, Node, bool &, unsigned &, long) {
        return true;
    }

    // Keep role order independent of GF's logical stack order.
    template <class Visit> bool LightSlots(Visit visit) const {
        bool reverse = false;
        if constexpr (std::is_same_v<Guard, SplitPaneTitle<Host>> || std::is_same_v<Guard, NoticeStackTitle<Host>> ||
                      std::is_same_v<Guard, PopupIconTitle<Host>> || std::is_same_v<Guard, SplitIconTitle<Host>>)
            reverse = guard->Mirrored();
        // These mirrored title stacks retain two native members.
        unsigned originals = 2;
        // Horizontal mirroring never reverses the top-to-bottom sequence.
        if constexpr (Sizing == InlineSizing::Content) {
            originals = 0;
            if (!ToolOrder(host, row.leading, reverse, originals, 0))
                return false;
        }
        unsigned slot = reverse ? originals : 0;
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            auto light = row.buttons[reverse ? row.buttons.size() - 1 - i : i].light;
            if (light && !visit(slot++, light))
                return false;
        }
        return true;
    }
    bool AtStart() const {
        return LightSlots([&](unsigned slot, Node light) { return host.At(row.leading, slot, light); });
    }
    // Skin, layout and input callbacks may synchronously replace the title.
    // Never transfer input or route a command through an obsolete row.
    bool Current(bool requireRetired, bool afterInput = true) const {
        if (!TitleMatches(row) || !AtStart())
            return false;
        if constexpr (tools) {
            auto pair = row.buttons[0];
            if constexpr (Sizing == InlineSizing::Column) {
                if (!host.SameToolColumnSlot(pair.original, pair.light))
                    return false;
            } else if (!host.SameToolSlot(pair.original, pair.light))
                return false;
            if (afterInput && !host.ToolInput(pair.original, pair.light))
                return false;
        }
        if constexpr (VerifyInput) {
            static_assert(!std::is_void_v<Guard>);
            if (afterInput && !guard->InputMatches())
                return false;
        }
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            auto pair = row.buttons[i];
            if (!pair.original)
                continue;
            if (!host.Ready(pair.light) || !host.Contains(row.commands, pair.original))
                return false;
            // A skin callback can withdraw a command synchronously. A hidden
            // source we did not retire is not a command we can expose or undo.
            if (!touched[i] && (requireRetired || !host.Ready(pair.original)))
                return false;
            if (requireRetired && !host.Retired(pair.original))
                return false;
        }
        return true;
    }
    bool RemoveLights() {
        bool ok = true;
        for (auto pair : row.buttons)
            if (pair.light && host.Contains(row.leading, pair.light))
                ok = host.Remove(row.leading, pair.light) && ok;
        return ok;
    }
    bool Apply(bool skinChanged, bool commandsChanged = false) {
        if (skinChanged) {
            for (unsigned i = 0; i < row.buttons.size(); ++i) {
                auto light = row.buttons[i].light;
                if (light && !host.Skin(light, static_cast<Role>(i), LightRgb[i]))
                    return false;
            }
        }
        if (!AtStart()) {
            if (!RemoveLights() ||
                !LightSlots([&](unsigned slot, Node light) { return host.Insert(row.leading, slot, light); }))
                return false;
            skinChanged = true;
        }
        // A content-sized strip would grow by one button if measured here.
        // Its host transfers input by identity inside the native update batch.
        // Commit layout once, only when the old close no longer takes space.
        if constexpr (tools) {
            commandsChanged |= skinChanged;
        } else if (skinChanged && !host.Arrange(row.leading))
            return false;
        if (!Current(false, false) || !host.TakeInput(row.leading, row.commands))
            return false;
        leased = true;
        if (!Current(false))
            return false;
        bool dirty = commandsChanged, recheck = false;
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            auto source = row.buttons[i].original;
            if (!source)
                continue;
            // Only cross a setter callback after checking ownership again.
            // A clean refresh has no such callbacks or extra layout passes.
            if (recheck && !Current(false))
                return false;
            recheck = false;
            if (touched[i] && host.Retired(source))
                continue;
            touched[i] = dirty = recheck = true;
            if (!host.SetRetired(source, true) || !host.Retired(source))
                return false;
        }
        return (!dirty || host.Arrange(row.commands)) && Current(true);
    }
    bool Undo() {
        active = false;
        bool ok = true;
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            if (!touched[i])
                continue;
            auto source = row.buttons[i].original;
            if (host.SetRetired(source, false) && host.Ready(source))
                touched[i] = false;
            else
                ok = false;
        }
        if (leased) {
            host.RestoreInput(row.leading, row.commands);
            leased = false;
        }
        ok = RemoveLights() && ok;
        ok = host.Arrange(row.leading) && ok;
        if constexpr (!InlineClose)
            ok = host.Arrange(row.commands) && ok;
        if (ok)
            row = {};
        return ok;
    }
    bool CanRebind(Row const &next) const {
        if (row.leading != next.leading || row.commands != next.commands || !Eligible(next, false))
            return false;
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            const auto old = row.buttons[i], replacement = next.buttons[i];
            if (old.original == replacement.original && old.light == replacement.light)
                continue;
            // A new source needs a new sender. Queued clicks on a discarded
            // light must never cross a template or role boundary.
            if (old.original && !host.Unparented(old.original))
                return false;
            if (!replacement.original)
                continue;
            if (!host.Ready(replacement.original) || !host.Unparented(replacement.light))
                return false;
            for (auto prior : row.buttons)
                if (replacement.light == prior.light || replacement.light == prior.original ||
                    replacement.original == prior.light || replacement.original == prior.original)
                    return false;
        }
        return true;
    }
    bool Transfer(Row const &next) {
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            const auto old = row.buttons[i];
            if (!old.original || old.original == next.buttons[i].original)
                continue;
            if (host.Contains(row.leading, old.light) && !host.Remove(row.leading, old.light))
                return false;
            if (touched[i] && (!host.SetRetired(old.original, false) || !host.Ready(old.original)))
                return false;
            touched[i] = false;
        }
        row = next;
        if constexpr (tools)
            return Apply(true, true); // Skin before inserting the new sender.
        if (!LightSlots([&](unsigned slot, Node light) {
                return host.Contains(row.leading, light) || host.Insert(row.leading, slot, light);
            }))
            return false;
        // Removing the last optional role still changes the trailing layout
        // even when none of the retained originals needs to be hidden again.
        return Apply(true, true);
    }
    bool Update(bool skinChanged) {
        changing = true;
        active = Apply(skinChanged);
        if (!active)
            Undo();
        changing = false;
        return active;
    }

  public:
    explicit TitleRow(Host &owner, Guard *check = nullptr) : host(owner), guard(check) {}
    TitleRow(TitleRow const &) = delete;
    TitleRow &operator=(TitleRow const &) = delete;
    ~TitleRow() {
        Detach();
    }

    bool Mount(Row const &next) {
        if (changing || row.leading || !Eligible(next, true))
            return false;
        row = next;
        return Update(true);
    }
    bool Refresh(bool skinChanged = false) {
        if (changing || !active)
            return false;
        if (Eligible(row, false))
            return Update(skinChanged);
        Detach();
        return false;
    }
    // Called once at the end of a skin transaction. Removed sources are
    // detached but pinned. Retained pairs keep their input and hidden state.
    bool Rebind(Row const &next) {
        if (changing || !active)
            return false;
        changing = true;
        active = CanRebind(next) && Transfer(next);
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    bool Invoke(Node light) {
        if (!active || changing || !light)
            return false;
        for (unsigned i = 0; i < row.buttons.size(); ++i) {
            auto pair = row.buttons[i];
            if (pair.light == light && Current(true))
                return host.Dispatch(static_cast<Role>(i), pair.original);
        }
        return false;
    }
    bool Detach() {
        if (changing)
            return false;
        if (!row.leading)
            return true;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

// Suspend only the content-sized stacking axis while swapping slots. A
// vertical tool must be a single full-width column with no other title.
// It needs independent host confirmation, never a rotated row fallback.
template <class Host, InlineSizing Sizing> class ToolTitle {
    static_assert(Sizing == InlineSizing::Content || Sizing == InlineSizing::Column);
    using Binding = TitleRow<Host, true, false, void, false, Sizing>;

  public:
    using Node = typename Host::Node;
    using Row = typename Binding::Row;

  private:
    Host &host;
    Binding binding;
    Node held{};
    bool editing{};

    bool Hold(Node stack) {
        if constexpr (Sizing == InlineSizing::Column)
            return host.HoldToolHeight(stack);
        else
            return host.HoldToolWidth(stack);
    }
    bool Resume() {
        if (!held)
            return true;
        if constexpr (Sizing == InlineSizing::Column) {
            if (!host.ResumeToolHeight(held))
                return false;
        } else if (!host.ResumeToolWidth(held))
            return false;
        held = {};
        return true;
    }
    template <class Change> bool Edit(Node stack, Change change) {
        if (editing || !stack || (held && held != stack))
            return false;
        editing = true;
        if (!held && !Hold(stack)) {
            // A skin can withdraw the layout policy after mounting. Do not
            // leave the original command disabled when an edit is refused.
            binding.Detach();
            editing = false;
            return false;
        }
        held = stack;
        bool ok = change();
        if (!Resume()) {
            // Never leave the command leased after a failed size restore.
            binding.Detach();
            Resume();
            ok = false;
        } else if (ok && binding.active && !binding.Current(true)) {
            // Restoring auto-sizing can itself deliver a template notification.
            if (Hold(stack))
                held = stack;
            binding.Detach();
            Resume();
            ok = false;
        }
        editing = false;
        return ok;
    }

  public:
    explicit ToolTitle(Host &owner) : host(owner), binding(owner) {}
    ~ToolTitle() {
        Detach();
    }

    bool Mount(Row const &next) {
        if (editing || held || binding.row.leading || !binding.Eligible(next, true))
            return false;
        return Edit(next.leading, [&] { return binding.Mount(next); });
    }
    bool Refresh(bool skinChanged = false) {
        if (editing || held || !binding.active)
            return false;
        if (!skinChanged && binding.Current(true))
            return true;
        return Edit(binding.row.leading, [&] { return binding.Refresh(skinChanged); });
    }
    // Run host skin edits inside this callback, including replacement of
    // the trailing close. Return its current pair in next before presenting.
    template <class Change> bool ChangeSkin(Change change) {
        if (editing || held || !binding.active)
            return false;
        return Edit(binding.row.leading, [&] {
            auto next = binding.row;
            if (!change(next)) {
                binding.Detach();
                return false;
            }
            return binding.Rebind(next);
        });
    }
    bool Invoke(Node sender) {
        return !editing && !held && binding.Invoke(sender);
    }
    bool Detach() {
        if (editing)
            return false;
        auto stack = held ? held : binding.row.leading;
        return !stack || Edit(stack, [&] { return binding.Detach(); });
    }
};

template <class Host> using ToolColumnTitle = ToolTitle<Host, InlineSizing::Column>;

// A centered command strip is not the left edge. Put the single window
// action in its full-width ancestor, as a normal GF sibling of the center
// container. The host certifies a free leading slot, the vertical policy of
// the dedicated light and the command's owner before any layout change.
template <class Host, bool Layered = false> class CenteredToolTitle {
  public:
    using Node = typename Host::Node;
    struct Strip {
        Node frame{}, center{}, tools{}, close{}, light{};
    };
    struct Panel {
        Node frame{}, center{}, tools{}, close{}, light{};
        Node info{}, actions{}, normal{}, hover{};
    };
    using Parts = std::conditional_t<Layered, Panel, Strip>;

  private:
    using Binding = TitleRow<CenteredToolTitle, false, true, CenteredToolTitle, true>;
    friend Binding;
    Host &host;
    const Parts p;
    bool widthHeld{};
    Binding binding;

    bool Structure() const {
        if constexpr (Layered) {
            // These siblings can cover the control panel. The host verifies
            // hit routing and the outer lane on each event and invocation.
            return p.info && p.actions && p.normal && p.hover &&
                   host.Sequence(p.center, {p.tools, p.normal, p.hover}) &&
                   host.Sequence(p.tools, {p.info, p.actions, p.close}) &&
                   host.PanelLane(p.frame, p.center, p.tools, p.close, p.light);
        } else {
            return host.Sequence(p.center, {p.tools}) &&
                   host.CenteredToolLane(p.frame, p.center, p.tools, p.close, p.light);
        }
    }
    bool Matches(typename Binding::Row const &row) const {
        return !widthHeld && row.leading == p.frame && row.commands == p.tools && row.buttons[0].original == p.close &&
               row.buttons[0].light == p.light && p.center && p.center != p.frame && p.center != p.tools &&
               host.Ready(p.frame) && host.Ready(p.center) && host.Ready(p.tools) && Structure();
    }
    bool InputMatches() const {
        return host.ToolInput(p.close, p.light);
    }
    bool Ready(Node n) const {
        return host.Ready(n);
    }
    bool Retired(Node n) const {
        return host.Retired(n);
    }
    bool SetRetired(Node n, bool value) {
        return host.SetRetired(n, value);
    }
    bool Contains(Node parent, Node n) const {
        return host.Contains(parent, n);
    }
    bool Unparented(Node n) const {
        return host.Unparented(n);
    }
    bool At(Node frame, unsigned slot, Node light) const {
        return !slot && host.Contains(frame, light) && host.AtToolEdge(frame, light);
    }
    bool Insert(Node frame, unsigned slot, Node light) {
        return !slot && host.Anchor(light, host.ToolFromEnd(frame) ? L"TOPRIGHT" : L"TOPLEFT") &&
               host.Prepend(frame, light) && At(frame, 0, light);
    }
    bool Remove(Node frame, Node light) {
        return host.Remove(frame, light);
    }
    bool Arrange(Node n) {
        if (!host.Arrange(n))
            return false;
        if (n != p.tools)
            return true;
        // GF can cache the old width of an auto-sized Frame after the inner
        // stack shrinks. Renew only that policy, within the same UI update.
        if constexpr (!Layered) {
            if (widthHeld || host.ToolAutoWidth(p.center)) {
                if (!widthHeld && !host.SetToolAutoWidth(p.center, false))
                    return false;
                widthHeld = true;
                if (!host.SetToolAutoWidth(p.center, true))
                    return false; // Undo retries the restore.
                widthHeld = false;
            }
        }
        return host.Arrange(p.center) && host.Arrange(p.frame);
    }
    bool Skin(Node light, Role role, std::uint32_t color) {
        return host.Skin(light, role, color);
    }
    bool TakeInput(Node frame, Node tools) {
        return host.TakeInput(frame, tools);
    }
    void RestoreInput(Node frame, Node tools) {
        host.RestoreInput(frame, tools);
    }
    bool Dispatch(Role role, Node original) {
        return host.Dispatch(role, original);
    }

  public:
    CenteredToolTitle(Host &owner, Parts parts) : host(owner), p(parts), binding(*this, this) {}
    bool Mount() {
        typename Binding::Row row{p.frame, p.tools};
        row.buttons[0] = {p.close, p.light};
        return binding.Mount(row);
    }
    bool Refresh(bool skinChanged = false) {
        return binding.Refresh(skinChanged);
    }
    bool Invoke(Node sender) {
        return binding.Invoke(sender);
    }
    bool Detach() {
        return binding.Detach();
    }
};

template <class Host> using LayeredPanelTitle = CenteredToolTitle<Host, true>;

// A full title with two horizontal stacks and a separate leading action.
// Reuse the skin's leading inset for the direct action and first stack action.
// All original parents, vertical margins and action callbacks stay intact.
template <class Host> class OppositeTitle {
  public:
    using Node = typename Host::Node;
    struct Parts {
        Node title{}, leading{}, direct{}, commands{}, first{}, second{}, full{}, mode{};
        Node maximize{}, close{}, red{}, green{};
    };

  private:
    using Binding = TitleRow<Host, false, false, OppositeTitle>;
    friend Binding;
    Host &host;
    Binding binding;
    Parts p{};
    int inset{}, directSpace{};
    bool shifted{}, changing{}, active{};

    bool Structure() const {
        return host.WindowCommands(p.title, p.leading, p.commands, p.close, p.maximize) &&
               host.Sequence(p.title, {p.leading, p.direct, p.commands}) &&
               host.StackSequence(p.commands, {p.full, p.mode, p.maximize, p.close}) && host.Ready(p.title) &&
               host.Ready(p.leading) && host.Ready(p.commands) && host.Ready(p.direct) && host.Ready(p.first) &&
               host.Ready(p.second) && host.Ready(p.full) && host.Ready(p.mode);
    }
    bool Fits(int available) const {
        // Compare natural layout footprints only. The direct sibling must
        // fit in the gap before the first original action in the stack.
        const int red = host.Footprint(p.red), green = host.Footprint(p.green);
        const int direct = host.Footprint(p.direct);
        const auto pair = static_cast<long long>(red) + green;
        return red > 0 && green > 0 && direct > 0 && direct <= pair && pair <= available &&
               host.FitsActions(p.title, p.direct, p.red, p.green, available);
    }
    bool Matches(typename Binding::Row const &row) const {
        int left{}, action{}, original{};
        return shifted && row.leading == p.leading && row.commands == p.commands &&
               row.buttons[0].original == p.close && row.buttons[2].original == p.maximize && Structure() &&
               host.LeadingSpace(p.leading, left) && !left && host.LeadingSpace(p.direct, action) && action == inset &&
               host.LeadingSpace(p.first, original) && original == inset && Fits(inset) &&
               (host.StackSequence(p.leading, {p.first, p.second}) ||
                host.StackSequence(p.leading, {p.red, p.green, p.first, p.second}));
    }
    bool ApplyInsets() {
        int first{};
        if (!host.LeadingSpace(p.leading, inset) || inset <= 0 || !host.LeadingSpace(p.direct, directSpace) ||
            directSpace < 0 || directSpace >= inset || !host.LeadingSpace(p.first, first) || first || !Fits(inset))
            return false;
        shifted = true;
        return host.SetLeadingSpace(p.first, inset) && host.SetLeadingSpace(p.direct, inset) &&
               host.SetLeadingSpace(p.leading, 0) && host.Arrange(p.title);
    }
    bool Restore(Node node, int applied, int saved) {
        int current{};
        return host.LeadingSpace(node, current) && (current != applied || host.SetLeadingSpace(node, saved));
    }
    bool Undo() {
        active = false;
        if (!binding.Detach())
            return false;
        if (shifted) {
            bool ok = Restore(p.first, inset, 0);
            ok = Restore(p.direct, inset, directSpace) && ok;
            ok = Restore(p.leading, 0, inset) && ok;
            if (!ok || !host.Arrange(p.leading) || !host.Arrange(p.title))
                return false;
            shifted = false;
        }
        p = {};
        return true;
    }

  public:
    explicit OppositeTitle(Host &h) : host(h), binding(h, this) {}
    ~OppositeTitle() {
        Detach();
    }
    bool Mount(Parts const &parts) {
        if (changing || p.title)
            return false;
        const Node nodes[]{parts.title, parts.leading, parts.direct,   parts.commands, parts.first, parts.second,
                           parts.full,  parts.mode,    parts.maximize, parts.close,    parts.red,   parts.green};
        for (unsigned i = 0; i < sizeof(nodes) / sizeof(*nodes); ++i) {
            if (!nodes[i])
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (nodes[i] == nodes[j])
                    return false;
        }
        changing = true;
        p = parts;
        if (Structure() && host.StackSequence(p.leading, {p.first, p.second}) && host.Ready(p.close) &&
            host.Ready(p.maximize) && host.Unparented(p.red) && host.Unparented(p.green) && ApplyInsets()) {
            typename Binding::Row row{p.leading, p.commands};
            row.buttons[0] = {p.close, p.red};
            row.buttons[2] = {p.maximize, p.green};
            active = binding.Mount(row);
        }
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    // Report a full rewrite only when the skin reset all three margins.
    // Never release the input lease between two compatible skin generations.
    bool Refresh(bool skinChanged = false, bool marginsReapplied = false) {
        if (changing || !active)
            return false;
        changing = true;
        if (marginsReapplied) {
            shifted = false;
            active = Structure() && ApplyInsets();
        }
        if (active)
            active = binding.Refresh(skinChanged || marginsReapplied);
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    bool Invoke(Node light) {
        return active && !changing && binding.Invoke(light);
    }
    bool Detach() {
        if (changing)
            return false;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

// Two independently anchored labels share the leading space in a native
// Frame. Pin the original nodes, including both pairs of unrelated actions.
// The host confirms window ownership, anchors and input before Matches.
// Sequence compares all children in order. FitsLeadingSpace checks the
// natural button footprint against one native margin, never a position.
template <class Node> struct AnchoredCaption {
    Node title{}, strip{}, label{}, detail{}, firstSwitch{}, secondSwitch{};
    Node close{}, firstAction{}, secondAction{}, line{};

    template <class Host> bool Matches(Host const &host, Node frame, Node button, Node light) const {
        if (!title || title != frame || !close || close != button || !strip || !label || !detail || !firstSwitch ||
            !secondSwitch || !firstAction || !secondAction || !line || !host.Ready(title) || !host.Ready(label) ||
            !host.Ready(detail))
            return false;
        int first{}, second{};
        if (!host.LeadingSpace(label, first) || !host.LeadingSpace(detail, second) || first <= 0 || second <= 0)
            return false;
        if (host.Sequence(title,
                          {strip, label, detail, firstSwitch, secondSwitch, close, firstAction, secondAction, line}))
            return true;
        return light &&
               host.Sequence(title, {light, strip, label, detail, firstSwitch, secondSwitch, close, firstAction,
                                     secondAction, line}) &&
               host.FitsLeadingSpace(light, first) && host.FitsLeadingSpace(light, second);
    }
};

// A dialog can share the trailing part of its first Frame with the body.
// Only the owner knows when that Frame is the active title and the leading
// corner is reserved for a window command. Do not infer this from dimensions.
// Use TitleRow<Host, true>. Keep the centered image and the body in place.
template <class Node> struct AlertCaption {
    Node owner{}, title{}, body{}, image{}, close{};

    // Image-free alerts can share their origin with an overlaid body.
    // Existing hosts do not opt into this input contract implicitly.
    template <class Host>
    auto SharedInput(Host const &host, Node light, int) const
        -> decltype(host.SharedAlertInput(owner, title, body, close, light)) {
        return host.SharedAlertInput(owner, title, body, close, light);
    }
    template <class Host> bool SharedInput(Host const &, Node, long) const {
        return false;
    }

    template <class Host> bool Matches(Host const &host, Node frame, Node button, Node light) const {
        if (!owner || !title || !body || !close || frame != title || button != close || title == body ||
            image == close || !host.Ready(owner) || !host.Ready(title))
            return false;
        if (!image) {
            if (!SharedInput(host, light, 0))
                return false;
            return host.Sequence(title, {close}) ||
                   (light && host.TopLeft(light) && host.Sequence(title, {light, close}));
        }
        if (!host.Ready(image) || !host.AlertHeader(owner, title, body, image, close))
            return false;
        // A skin can temporarily remove the light. Permit re-insertion only
        // in the exact original order. A mounted light has to remain TOPLEFT.
        return host.Sequence(title, {image, close}) ||
               (light && host.TopLeft(light) && host.Sequence(title, {light, image, close}));
    }

    // Rebind may insert the replacement before its first skin callback.
    // Apply the native anchor while detached and recheck after the setter.
    template <class Host> bool Insert(Host &host, Node frame, unsigned index, Node light) const {
        return !index && light && host.Unparented(light) && Matches(host, frame, close, nullptr) &&
               host.Anchor(light, L"TOPLEFT") && host.TopLeft(light) && host.Unparented(light) &&
               Matches(host, frame, close, nullptr) && host.Prepend(frame, light);
    }
};

// A full native title owns a left-aligned icon/text StackPanel and an
// independent close button. Equal widths inside a centered content panel
// are insufficient. WindowTitleEdge must verify the window role, physical
// edge, horizontal flow, available space and original command each time.
template <class Node> struct SplitIconCaption {
    Node title{}, stack{}, icon{}, label{}, close{};

    template <class Host>
    bool Matches(Host const &host, Node frame, Node leading, Node button, Node light,
                 bool allowTrailing = false) const {
        if (!title || !stack || !icon || !label || !close || frame != title || leading != stack || button != close ||
            icon == label || !host.WindowTitleEdge(title, stack, close) || !host.Ready(title) || !host.Ready(stack) ||
            !host.Ready(icon) || !host.Ready(label) || !host.Sequence(title, {stack, close}))
            return false;
        return host.StackSequence(stack, {icon, label}) ||
               (light && (host.StackSequence(stack, {light, icon, label}) ||
                          (allowTrailing && host.StackSequence(stack, {icon, label, light}))));
    }
};

// A full-width notice stack already owns an icon and a text container.
// Keep the inner label in its original Frame. The owner verifies the row
// has room and owns the window command, including during a skin change.
template <class Host> class NoticeStackTitle {
    using Node = typename Host::Node;
    using Binding = TitleRow<Host, false, true, NoticeStackTitle, true>;
    friend Binding;
    Host &host;
    const SplitIconCaption<Node> parts;
    const Node text, red;
    Binding binding;

    // WindowTitleEdge certifies that the indicated logical end is flush
    // with the physical left. AtStart rejects the old slot until Refresh.
    bool Mirrored() const {
        return host.NoticeLeadingFromEnd(parts.stack);
    }

    bool Matches(typename Binding::Row const &row) const {
        return text && red && row.buttons[0].light == red &&
               parts.Matches(host, row.commands, row.leading, row.buttons[0].original, red, true) &&
               host.Sequence(parts.label, {text}) && host.Ready(text);
    }
    bool InputMatches() const {
        return host.PopupInput(parts.close, red);
    }

  public:
    NoticeStackTitle(Host &owner, SplitIconCaption<Node> caption, Node innerText, Node light)
        : host(owner), parts(caption), text(innerText), red(light), binding(owner, this) {}
    bool Mount() {
        typename Binding::Row row{parts.stack, parts.title};
        row.buttons[0] = {parts.close, red};
        return binding.Mount(row);
    }
    bool Refresh(bool skinChanged = false) {
        return binding.Refresh(skinChanged);
    }
    bool Invoke(Node light) {
        return binding.Invoke(light);
    }
    bool Detach() {
        return binding.Detach();
    }
};

// SiblingTitle also accepts SplitIconCaption through SiblingCaption.
// For that variant insert the light at the start of the original stack.
// One native LEFTCENTER button in the existing full-width title Frame.
// Row.leading is the Frame, Row.commands is its direct parent. Insert must
// refuse a nonempty Frame. Only the close role is legal in this template.
template <class Host> using SiblingTitle = TitleRow<Host, false, true>;

// A sidebar header and the title contents are separate, independently
// measured stacks. Let GF place both after the lights in one horizontal
// panel. The original trailing group (including non-window actions) stays put.
template <class Host> class SplitPaneTitle {
    using Binding = TitleRow<Host, false, false, SplitPaneTitle, true>;
    friend Binding;

  public:
    using Node = typename Host::Node;
    using Row = typename Binding::Row;
    using Buttons = Row;
    struct Parts {
        Node root{}, sidebar{}, header{}, afterHeader{}, title{}, content{};
        // Optional for LTR. Reflect both stack anchors as a single edit.
        bool (*anchors)(Host &, Node leading, Node commands, bool reverse){};
    };

  private:
    Host &host;
    Binding binding;
    Parts parts{};
    Row row{};
    bool changing{}, active{}, movedHeader{}, movedContent{}, insetHeld{}, widthHeld{}, contentFirst{};
    bool mirrored{}, restoreAnchors{};
    int inset{};

    bool Anchor(bool reverse) {
        if (!parts.anchors)
            return !reverse;
        restoreAnchors = true;
        if (!parts.anchors(host, row.leading, row.commands, reverse))
            return false;
        restoreAnchors = reverse;
        return true;
    }

    bool Distinct(Parts const &p, Row const &r) const {
        std::array<Node, 8> nodes{p.root,  p.sidebar, p.header,  p.afterHeader,
                                  p.title, p.content, r.leading, r.commands};
        for (unsigned i = 0; i < nodes.size(); ++i) {
            if (!nodes[i])
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (nodes[i] == nodes[j])
                    return false;
            for (auto pair : r.buttons)
                if (pair.original == nodes[i] || pair.light == nodes[i])
                    return false;
        }
        return true;
    }
    bool ClearInset() {
        int value{};
        if (!host.TitleInset(parts.title, value) || value < 0)
            return false;
        if (!value)
            return true;
        // A later skin may have supplied a new inset while we were active.
        inset = value;
        insetHeld = true;
        return host.SetTitleInset(parts.title, 0);
    }
    bool Matches(Row const &r) const {
        int value{};
        if (!host.SplitHeader(parts, r) || !host.TitleInset(parts.title, value) || value)
            return false;
        if (contentFirst ? !host.Sequence(parts.title, {r.leading, r.commands})
                         : !host.Sequence(parts.title, {r.commands, r.leading}))
            return false;
        // Rebind validates the new command sources before removing the
        // previous lamps. Verify the actual row at both ends of the edit.
        auto const &installed = binding.row.leading ? binding.row : r;
        std::array<Node, 3> lamps{};
        for (unsigned i = 0; i < installed.buttons.size(); ++i) {
            auto light = installed.buttons[i].light;
            if (light && host.Contains(r.leading, light))
                lamps[i] = light;
        }
        if (mirrored)
            return host.StackSequence(r.leading, {parts.content, parts.header, lamps[2], lamps[1], lamps[0]});
        return host.StackSequence(r.leading, {lamps[0], lamps[1], lamps[2], parts.header, parts.content});
    }
    bool InputMatches() const {
        return host.SplitInput(parts, binding.row);
    }
    bool Return(Node item, Node parent, Node before, bool &moved) {
        if (!moved)
            return true;
        if (host.Contains(row.leading, item) && !host.Remove(row.leading, item))
            return false;
        if (host.Unparented(item) && !host.RestoreMember(parent, item, before))
            return false;
        moved = false;
        return true;
    }
    bool Undo() {
        active = false;
        if (!binding.Detach())
            return false;
        // Restore auto sizing only after every original command is back.
        if (widthHeld && !host.ResumeCaptionWidth(row.commands))
            return false;
        widthHeld = false;
        if (restoreAnchors && !Anchor(false))
            return false;
        mirrored = false;
        if (host.Contains(parts.title, row.leading) && !host.Remove(parts.title, row.leading))
            return false;
        if (!Return(parts.content, parts.title, contentFirst ? row.commands : Node{}, movedContent) ||
            !Return(parts.header, parts.sidebar, parts.afterHeader, movedHeader))
            return false;
        if (insetHeld) {
            int value{};
            if (!host.TitleInset(parts.title, value) || (!value && !host.SetTitleInset(parts.title, inset)))
                return false;
            insetHeld = false;
        }
        if (!host.Arrange(parts.root) || !host.Arrange(parts.sidebar) || !host.Arrange(parts.title))
            return false;
        parts = {};
        row = {};
        return true;
    }
    bool Finish(bool ok) {
        active = ok;
        if (!ok)
            Undo();
        changing = false;
        return active;
    }

  public:
    explicit SplitPaneTitle(Host &owner) : host(owner), binding(owner, this) {}
    SplitPaneTitle(SplitPaneTitle const &) = delete;
    SplitPaneTitle &operator=(SplitPaneTitle const &) = delete;
    ~SplitPaneTitle() {
        Detach();
    }

    bool Mirrored() const {
        return mirrored;
    }
    bool Mount(Parts const &p, Row const &next, bool reverse = false) {
        if (reverse && !p.anchors)
            return false;
        if (changing || parts.root || !Distinct(p, next) || !host.SplitHeader(p, next) ||
            !host.Unparented(next.leading) || !host.StackSequence(next.leading, {}) ||
            !host.Contains(p.sidebar, p.header) || !host.Contains(p.sidebar, p.afterHeader))
            return false;
        contentFirst = host.Sequence(p.title, {p.content, next.commands});
        if (!contentFirst && !host.Sequence(p.title, {next.commands, p.content}))
            return false;
        changing = true;
        parts = p;
        row = next;
        mirrored = reverse;
        movedHeader = host.Remove(p.sidebar, p.header);
        if (!movedHeader || !host.Insert(row.leading, 0, p.header))
            return Finish(false);
        movedContent = host.Remove(p.title, p.content);
        if (!movedContent || !host.Insert(row.leading, mirrored ? 0 : 1, p.content) || (mirrored && !Anchor(true)) ||
            !host.RestoreMember(p.title, row.leading, contentFirst ? row.commands : Node{}) || !ClearInset() ||
            !host.Arrange(p.root) || !host.Arrange(p.title))
            return Finish(false);
        // Keep an unrelated leading action in the original trailing stack
        // from jumping when GF collapses the retired window buttons.
        widthHeld = host.HoldCaptionWidth(row.commands);
        return Finish(widthHeld && binding.Mount(row));
    }
    bool Refresh(bool skinChanged = false) {
        return Refresh(skinChanged, mirrored);
    }
    bool Refresh(bool skinChanged, bool reverse) {
        if (changing || !active)
            return false;
        changing = true;
        const bool turning = reverse != mirrored;
        if (!turning && !skinChanged && binding.Current(true))
            return Finish(true);
        if (!host.SplitHeader(parts, row))
            return Finish(false);
        if (turning) {
            // Keep input and retired commands while changing stack order.
            if (!parts.anchors || !binding.RemoveLights() || !host.Remove(row.leading, parts.header) ||
                !host.Insert(row.leading, reverse ? 1 : 0, parts.header))
                return Finish(false);
            mirrored = reverse;
        }
        if ((turning || skinChanged) && !Anchor(mirrored))
            return Finish(false);
        int value{};
        if (!host.TitleInset(parts.title, value))
            return Finish(false);
        if (value || skinChanged || turning) {
            if (!ClearInset() || !host.Arrange(parts.root) || !host.Arrange(parts.title) ||
                !host.HoldCaptionWidth(row.commands))
                return Finish(false);
            skinChanged = true;
        }
        return Finish(binding.Refresh(skinChanged));
    }
    bool UpdateCommands(Row const &next) {
        return Rebind(next);
    }
    bool Rebind(Row const &next) {
        if (changing || !active)
            return false;
        changing = true;
        if (next.leading != row.leading || next.commands != row.commands || !Distinct(parts, next) ||
            !binding.Rebind(next))
            return Finish(false);
        row = next;
        return Finish(true);
    }
    bool Accepts(Node light) const {
        if (!active || changing || !light)
            return false;
        for (auto const &pair : row.buttons)
            if (pair.light == light)
                return binding.Current(true);
        return false;
    }
    bool Invoke(Node light) {
        return active && !changing && binding.Invoke(light);
    }
    bool Detach() {
        if (changing)
            return false;
        if (!parts.root)
            return true;
        changing = true;
        bool ok = Undo();
        changing = false;
        return ok;
    }
};

// GF.Window has no dedicated title container. Its script keeps references
// to Icon and Caption, and SetTitleVisible may hide both independently of
// the native SysButton policy. Keep these objects together in the original root.
// The host pins the original members and their template bindings until Undo.
// Entire changes, including rollback, run inside one native update batch.
template <class Host> class StandardTitle {
  public:
    using Node = typename Host::Node;
    struct Parts {
        Node window{}, client{}, status{}, icon{}, caption{}, system{}, stack{};
        // Set the dedicated stack's native anchor (TOPRIGHT in a mirrored
        // canvas, TOPLEFT otherwise). Existing LTR-only hosts may omit it.
        bool (*anchor)(Host &, Node, bool){};
    };

    using Buttons = std::array<typename TitleRow<Host>::Pair, 3>;

  private:
    Host &host;
    Parts parts{};
    Buttons buttons{};
    bool changing{}, active{}, movedIcon{}, movedCaption{}, leased{}, systemTouched{};
    bool mirrored{}, restoreAnchor{};

    bool Valid(Parts const &p, Buttons const &next, bool initial) const {
        if (!next[0].original)
            return false;
        std::array<Node, 13> members{p.window, p.client, p.status, p.icon, p.caption, p.system, p.stack};
        unsigned count = 7;
        for (unsigned i = 0; i < next.size(); ++i) {
            auto pair = next[i];
            if (bool(pair.original) != bool(pair.light))
                return false;
            if (!pair.original)
                continue;
            // A live SysButton is deliberately hidden. Its command table
            // remains authoritative while the native mask is zero.
            if (initial && !host.Ready(pair.original))
                return false;
            if (!host.Ready(pair.light))
                return false;
            if (!initial && buttons[i].light == pair.light) {
                if (buttons[i].original != pair.original)
                    return false;
            } else {
                if (!host.Unparented(pair.light))
                    return false;
                if (!initial)
                    for (auto old : buttons)
                        if (old.light == pair.light)
                            return false;
            }
            members[count++] = pair.original;
            members[count++] = pair.light;
        }
        for (unsigned i = 0; i < count; ++i) {
            if (!members[i])
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (members[i] == members[j])
                    return false;
        }
        return true;
    }

    bool Header() const {
        auto const &p = parts;
        if (!host.StandardHeader(p.window, p.stack, p.icon, p.caption, p.system) || !host.Ready(p.stack) ||
            !host.Ready(p.window))
            return false;
        for (unsigned i = 0; i < buttons.size(); ++i)
            if (host.SystemCommand(p.system, static_cast<Role>(i)) != buttons[i].original)
                return false;
        return true;
    }
    bool Matches(bool complete) const {
        auto const &p = parts;
        if (!Header() || !host.Sequence(p.window, {p.client, p.status, p.system, p.stack}))
            return false;
        std::array<Node, 3> lamps{};
        for (unsigned i = 0; i < lamps.size(); ++i) {
            auto light = buttons[i].light;
            if (!light)
                continue;
            if (!host.Ready(light))
                return false;
            if (host.Contains(p.stack, light))
                lamps[i] = light;
            else if (complete || !host.Unparented(light))
                return false;
        }
        if (mirrored)
            return host.StackSequence(p.stack, {p.caption, p.icon, lamps[2], lamps[1], lamps[0]});
        return host.StackSequence(p.stack, {lamps[0], lamps[1], lamps[2], p.icon, p.caption});
    }
    bool Current() const {
        return leased && host.SystemRetired(parts.system) && Matches(true) && host.StandardInput(parts.window, buttons);
    }
    // A skin reset can clear the dedicated row, including the two members
    // borrowed from the window. Only reclaim detached objects, and only
    // while every surviving sibling still belongs to this exact layout.
    bool RepairMembers() {
        auto const &p = parts;
        if (!active || !movedIcon || !movedCaption || !Header())
            return false;
        const bool detached = host.Unparented(p.stack);
        if (detached ? !host.Sequence(p.window, {p.client, p.status, p.system})
                     : !host.Sequence(p.window, {p.client, p.status, p.system, p.stack}))
            return false;
        std::array<Node, 5> order{buttons[0].light, buttons[1].light, buttons[2].light, p.icon, p.caption};
        if (mirrored) {
            std::swap(order[0], order[4]);
            std::swap(order[1], order[3]);
        }
        auto keep = order;
        for (auto &n : keep) {
            if (!n || host.Contains(p.stack, n))
                continue;
            if (!host.Unparented(n))
                return false;
            n = {};
        }
        if (!host.StackSequence(p.stack, {keep[0], keep[1], keep[2], keep[3], keep[4]}))
            return false;
        unsigned slot = 0;
        for (unsigned i = 0; i < order.size(); ++i) {
            if (keep[i])
                ++slot;
            else if (order[i] == p.icon || order[i] == p.caption) {
                if (!host.Unparented(order[i]) || !host.Insert(p.stack, slot, order[i]))
                    return false;
                ++slot;
            }
        }
        return (!detached || host.Append(p.window, p.stack)) && Matches(false);
    }
    bool Apply(bool skinChanged, bool reverse, bool commandsChanged = false) {
        if (reverse && !parts.anchor)
            return false;
        if (!Matches(false)) {
            if (!RepairMembers())
                return false;
            skinChanged = true;
        }
        const bool turning = reverse != mirrored;
        if (turning) {
            // GF lays out the panel's children in logical order. Only move
            // members of our own stack, never release the system mask here.
            for (auto pair : buttons)
                if (pair.light && host.Contains(parts.stack, pair.light) && !host.Remove(parts.stack, pair.light))
                    return false;
            if (!host.Remove(parts.stack, parts.icon) || !host.Insert(parts.stack, reverse ? 1 : 0, parts.icon))
                return false;
            mirrored = reverse;
        }
        if (parts.anchor && (turning || skinChanged)) {
            restoreAnchor = true;
            if (!parts.anchor(host, parts.stack, mirrored))
                return false;
            restoreAnchor = mirrored;
        }
        bool dirty = skinChanged || turning || commandsChanged;
        unsigned slot = mirrored ? 2 : 0;
        for (unsigned item = 0; item < buttons.size(); ++item) {
            const unsigned i = mirrored ? unsigned(buttons.size()) - 1 - item : item;
            auto light = buttons[i].light;
            if (!light)
                continue;
            const bool present = host.Contains(parts.stack, light);
            if ((skinChanged || (commandsChanged && !present)) && !host.Skin(light, static_cast<Role>(i), LightRgb[i]))
                return false;
            if (!present) {
                if (!host.Insert(parts.stack, slot, light))
                    return false;
                dirty = true;
            }
            ++slot;
        }
        if (dirty && (!host.Arrange(parts.stack) || !host.Arrange(parts.window)))
            return false;
        if (!Matches(true) || !host.TakeInput(parts.stack, parts.system))
            return false;
        leased = true;
        if (!Matches(true) || !host.StandardInput(parts.window, buttons))
            return false;
        // SysButton owns the enabled/visible policy for its inner controls.
        // Never write a child directly: use the native group mask and disable
        // the entire original input path after successful handoff.
        if (!host.SystemRetired(parts.system)) {
            systemTouched = true;
            if (!host.SetSystemMask(parts.system, 0) || !Matches(true) || !host.StandardInput(parts.window, buttons) ||
                !host.SetRetired(parts.system, true))
                return false;
        }
        return Current();
    }
    bool Restore(Node item, Node before, bool &moved) {
        if (!moved)
            return true;
        if (host.Contains(parts.stack, item) && !host.Remove(parts.stack, item))
            return false;
        if (host.Unparented(item) && !host.RestoreMember(parts.window, item, before))
            return false;
        moved = false;
        return true;
    }
    bool Undo() {
        active = false;
        auto const &p = parts;
        if (systemTouched && !host.RestoreSystem(p.system))
            return false;
        systemTouched = false;
        if (leased) {
            host.RestoreInput(p.stack, p.system);
            leased = false;
        }
        for (auto pair : buttons)
            if (pair.light && host.Contains(p.stack, pair.light) && !host.Remove(p.stack, pair.light))
                return false;
        if (host.Contains(p.window, p.stack) && !host.Remove(p.window, p.stack))
            return false;
        if (!Restore(p.caption, p.system, movedCaption) || !Restore(p.icon, p.caption, movedIcon) ||
            !host.Arrange(p.window))
            return false;
        if (restoreAnchor && !p.anchor(host, p.stack, false))
            return false;
        mirrored = restoreAnchor = false;
        parts = {};
        buttons = {};
        return true;
    }
    bool Finish(bool ok) {
        active = ok;
        if (!active)
            Undo();
        changing = false;
        return active;
    }

  public:
    explicit StandardTitle(Host &owner) : host(owner) {}
    StandardTitle(StandardTitle const &) = delete;
    StandardTitle &operator=(StandardTitle const &) = delete;
    ~StandardTitle() {
        Detach();
    }

    bool Mount(Parts const &p, Buttons const &next, bool reverse = false) {
        if (changing || parts.window || (reverse && !p.anchor))
            return false;
        if (!Valid(p, next, true))
            return false;
        changing = true;
        parts = p;
        buttons = next;
        if (!Header() || !host.Ready(p.system) || !host.Unparented(p.stack) || !host.StackSequence(p.stack, {}) ||
            !host.Sequence(p.window, {p.client, p.status, p.icon, p.caption, p.system})) {
            parts = {};
            buttons = {};
            changing = false;
            return false;
        }
        movedIcon = host.Remove(p.window, p.icon);
        if (!movedIcon || !host.Insert(p.stack, 0, p.icon))
            return Finish(false);
        movedCaption = host.Remove(p.window, p.caption);
        mirrored = reverse;
        return Finish(movedCaption && host.Insert(p.stack, reverse ? 0 : 1, p.caption) &&
                      host.Append(p.window, p.stack) && Apply(true, reverse));
    }
    // Replace only the affected roles inside the host's policy update.
    // Keep the stack, original members and retired system group in place.
    bool UpdateCommands(Buttons const &next) {
        if (!active || changing)
            return false;
        changing = true;
        if (!Valid(parts, next, false))
            return Finish(false);
        bool changed = false;
        for (unsigned i = 0; i < buttons.size(); ++i) {
            auto light = buttons[i].light;
            if (light == next[i].light)
                continue;
            if (light && host.Contains(parts.stack, light) && !host.Remove(parts.stack, light))
                return Finish(false);
            changed = true;
        }
        buttons = next;
        return Finish((!changed && Current()) || Apply(false, mirrored, changed));
    }
    bool Mirrored() const {
        return mirrored;
    }
    bool Refresh(bool skinChanged = false) {
        return Refresh(skinChanged, mirrored);
    }
    bool Refresh(bool skinChanged, bool reverse) {
        if (!active || changing)
            return false;
        changing = true;
        return Finish((!skinChanged && reverse == mirrored && Current()) || Apply(skinChanged, reverse));
    }
    bool Accepts(Node light) const {
        if (!active || changing || !light)
            return false;
        for (auto const &pair : buttons)
            if (pair.light == light)
                return Current();
        return false;
    }
    bool Invoke(Node light) {
        if (!Accepts(light))
            return false;
        for (unsigned i = 0; i < buttons.size(); ++i)
            if (buttons[i].light == light)
                return host.Dispatch(static_cast<Role>(i), buttons[i].original);
        return false;
    }
    bool Detach() {
        if (changing)
            return false;
        if (!parts.window)
            return true;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

// A popup may anchor the icon and label separately to the same left edge.
// Reuse the split-caption transaction after moving both into a detached
// native horizontal stack. Never derive insertion offsets from their margins.
// The owner pins all controls, reserves this stack exclusively for the title,
// and calls Detach before replacing the whole title or its content.
template <class Host, bool ExistingStack> class PopupIconTitle {
  public:
    using Node = typename Host::Node;
    using Parts = SplitIconCaption<Node>;

  private:
    using Binding = TitleRow<Host, false, true, PopupIconTitle, true>;
    friend Binding;
    Host &host;
    Binding binding;
    Parts parts{};
    Node red{}, previous{};

    template <class T> static auto FromEnd(T &owner, Node stack, int) -> decltype(owner.NoticeLeadingFromEnd(stack)) {
        return owner.NoticeLeadingFromEnd(stack);
    }
    static bool FromEnd(Host &, Node, long) {
        return false;
    }
    bool Mirrored() const {
        return FromEnd(host, parts.stack, 0);
    }
    bool changing{}, active{}, movedIcon{}, movedLabel{};

    typename Binding::Row Group() const {
        typename Binding::Row row{parts.stack, parts.title};
        row.buttons[0] = {parts.close, red};
        return row;
    }
    bool Matches(typename Binding::Row const &row) const {
        return host.PopupHeader(parts.title, parts.icon, parts.label, parts.close) &&
               parts.Matches(host, row.commands, row.leading, row.buttons[0].original,
                             previous && host.Contains(parts.stack, previous) ? previous : red, true);
    }
    bool InputMatches() const {
        return host.PopupInput(parts.close, red);
    }
    bool RestoreContent(Node item, bool &moved) {
        if (!moved)
            return true;
        if (host.Contains(parts.stack, item) && !host.Remove(parts.stack, item))
            return false;
        // The skin may already have adopted this control elsewhere.
        if (host.Unparented(item) && !host.Prepend(parts.title, item))
            return false;
        moved = false;
        return true;
    }
    bool Undo() {
        active = false;
        if (!binding.Detach())
            return false;
        if constexpr (!ExistingStack) {
            if (host.Contains(parts.title, parts.stack) && !host.Remove(parts.title, parts.stack))
                return false;
            if (!RestoreContent(parts.label, movedLabel) || !RestoreContent(parts.icon, movedIcon) ||
                !host.Arrange(parts.title))
                return false;
        }
        parts = {};
        red = {};
        return true;
    }
    bool Finish(bool ok) {
        active = ok;
        if (!ok)
            Undo();
        changing = false;
        return active;
    }

  public:
    explicit PopupIconTitle(Host &owner) : host(owner), binding(owner, this) {}
    PopupIconTitle(PopupIconTitle const &) = delete;
    PopupIconTitle &operator=(PopupIconTitle const &) = delete;
    ~PopupIconTitle() {
        Detach();
    }

    bool Mount(Parts const &p, Node light) {
        if (changing || parts.title)
            return false;
        const std::array<Node, 6> nodes{p.title, p.stack, p.icon, p.label, p.close, light};
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (!nodes[i] || !host.Ready(nodes[i]))
                return false;
            for (std::size_t j = 0; j < i; ++j)
                if (nodes[i] == nodes[j])
                    return false;
        }
        if (!host.Unparented(light) || !host.PopupHeader(p.title, p.icon, p.label, p.close) ||
            !host.WindowTitleEdge(p.title, p.stack, p.close))
            return false;
        if constexpr (!ExistingStack) {
            if (!host.Unparented(p.stack) || !host.Sequence(p.title, {p.icon, p.label, p.close}) ||
                !host.StackSequence(p.stack, {}))
                return false;
        }
        changing = true;
        parts = p;
        red = light;
        if constexpr (!ExistingStack) {
            movedIcon = host.Remove(p.title, p.icon);
            if (!movedIcon || !host.Insert(p.stack, 0, p.icon))
                return Finish(false);
            movedLabel = host.Remove(p.title, p.label);
            if (!movedLabel || !host.Insert(p.stack, 1, p.label) || !host.Prepend(p.title, p.stack) ||
                !host.Arrange(p.stack) || !host.Arrange(p.title))
                return Finish(false);
        }
        return Finish(binding.Mount(Group()));
    }
    bool Refresh(bool skinChanged = false) {
        if (!active || changing)
            return false;
        changing = true;
        return Finish(binding.Refresh(skinChanged));
    }
    bool ReplaceClose(Node button, Node light) {
        if (!active || changing || !button || !light || button == parts.close || light == red)
            return false;
        changing = true;
        parts.close = button;
        previous = red; // The old light is still present during CanRebind.
        red = light;
        const bool ok = binding.Rebind(Group());
        previous = {};
        return Finish(ok);
    }
    bool Invoke(Node light) {
        return active && !changing && binding.Invoke(light);
    }
    bool Detach() {
        if (changing)
            return false;
        if (!parts.title)
            return true;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

// A leading action stack can be a direct child of the title or the sole
// content of an inset Frame. Transfer each native margin separately. The
// original actions, their parent and their spacing relative to one another stay.
template <class Host, bool Framed = false, bool Reserved = false> class ActionTitle {
    static_assert(!Framed || !Reserved);

  public:
    using Node = typename Host::Node;
    struct Parts {
        Node title{}, stack{}, action{}, close{}, light{}, frame{};
    };

  private:
    Host &host;
    TitleRow<Host> row;
    Parts parts{};
    bool changing{}, active{}, restoreLayout{};

    template <bool Trailing> struct Inset {
        int saved{}, applied{};
        bool shifted{};
        static bool Read(Host &h, Node target, int &value) {
            if constexpr (Trailing)
                return h.TrailingSpace(target, value);
            else
                return h.LeadingSpace(target, value);
        }
        static bool Write(Host &h, Node target, int value) {
            if constexpr (Trailing)
                return h.SetTrailingSpace(target, value);
            else
                return h.SetLeadingSpace(target, value);
        }
        bool Move(Host &h, Node source, Node target, bool reapplied, bool &dirty) {
            int outer{}, inner{};
            if (!h.LeadingSpace(source, outer) || !Read(h, target, inner) || outer < 0 ||
                (inner && (!shifted || inner != applied)))
                return false;
            if (reapplied || outer || !shifted)
                saved = outer;
            shifted = true;
            if (outer && !h.SetLeadingSpace(source, 0))
                return false;
            if (inner != saved && !Write(h, target, saved))
                return false;
            applied = saved;
            if (outer || inner != saved)
                dirty = true;
            return true;
        }
        bool Restore(Host &h, Node source, Node target) {
            if (!shifted)
                return true;
            int inner{}, outer{};
            if (!Read(h, target, inner) || !h.LeadingSpace(source, outer))
                return false;
            if (inner && (inner == saved || inner == applied) && !Write(h, target, 0))
                return false;
            if (!outer && saved && !h.SetLeadingSpace(source, saved))
                return false;
            *this = {};
            return true;
        }
    };
    // A navigation stack may abut an independent editor. In this case
    // consume only the native blank slot, never shift the original actions.
    struct ReservedInset {
        int saved{};
        bool shifted{};
        bool Move(Host &h, Node stack, Node light, bool reapplied, bool &dirty) {
            int outer{};
            if (!h.LeadingSpace(stack, outer) || outer < 0)
                return false;
            if (!shifted || outer || reapplied) {
                saved = outer;
                if (!saved || !h.SizeForSlot(light, saved))
                    return false;
                shifted = true;
                if (!h.SetLeadingSpace(stack, 0))
                    return false;
                dirty = true;
            }
            return h.FitsSlot(light, saved);
        }
        bool Restore(Host &h, Node stack, Node) {
            if (!shifted)
                return true;
            int outer{};
            if (!h.LeadingSpace(stack, outer) || (!outer && saved && !h.SetLeadingSpace(stack, saved)))
                return false;
            *this = {};
            return true;
        }
    };
    std::conditional_t<Reserved, ReservedInset, Inset<false>> stackSpace;
    Inset<true> frameSpace;

    bool Matches() const {
        auto const &p = parts;
        if constexpr (Framed)
            return p.frame && p.frame != p.title && p.frame != p.stack && p.frame != p.action && p.frame != p.light &&
                   p.frame != p.close && host.FramedStackParts(p.title, p.frame, p.stack, p.action, p.close, p.light);
        else
            return !p.frame && host.StackParts(p.title, p.stack, p.action, p.close, p.light);
    }
    bool ArrangeParents() {
        if (!host.Arrange(parts.title))
            return false;
        if constexpr (Framed)
            return host.Arrange(parts.frame);
        return true;
    }
    bool MoveSpace(bool &changed, bool stackReapplied = false, bool frameReapplied = false) {
        bool dirty{};
        if constexpr (Framed) {
            if (!frameSpace.Move(host, parts.frame, parts.light, frameReapplied, dirty))
                return false;
        }
        if (!stackSpace.Move(host, parts.stack, Reserved ? parts.light : parts.action, stackReapplied, dirty))
            return false;
        if (!dirty)
            return true;
        changed = true;
        return ArrangeParents();
    }
    bool Undo() {
        active = false;
        if (!row.Detach())
            return false;
        if (restoreLayout || stackSpace.shifted || frameSpace.shifted) {
            // Keep the final layout pending even if both property writes
            // succeeded and only the parent arrangement needs a retry.
            restoreLayout = true;
            bool ok = stackSpace.Restore(host, parts.stack, parts.action);
            if constexpr (Framed)
                ok = frameSpace.Restore(host, parts.frame, parts.light) && ok;
            if (!ok || !ArrangeParents() || !host.Arrange(parts.stack))
                return false;
            restoreLayout = false;
        }
        parts = {};
        return true;
    }

  public:
    explicit ActionTitle(Host &owner) : host(owner), row(owner) {}
    ~ActionTitle() {
        Detach();
    }

    bool Mount(Parts const &p) {
        if (changing || parts.title || !p.title || !p.stack || !p.action || !p.close || !p.light ||
            p.action == p.close || p.action == p.light || !host.Unparented(p.light) || !host.Ready(p.close) ||
            !host.Ready(p.light))
            return false;
        changing = true;
        parts = p;
        typename TitleRow<Host>::Row group{p.stack, p.title};
        group.buttons[0] = {p.close, p.light};
        bool changed{};
        active = Matches() && MoveSpace(changed) && row.Mount(group) && host.At(p.stack, 1, p.action);
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    // Explicitly reapplying a zero margin looks identical to our own zero.
    bool Refresh(bool skinChanged = false, bool marginReapplied = false, bool frameReapplied = false) {
        if (changing || !active)
            return false;
        changing = true;
        active = Matches() && MoveSpace(skinChanged, marginReapplied, frameReapplied) && row.Refresh(skinChanged) &&
                 host.At(parts.stack, 1, parts.action);
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    bool Invoke(Node light) {
        if (changing || !active || light != parts.light || !Matches())
            return false;
        if constexpr (Reserved) {
            int space{};
            if (!host.LeadingSpace(parts.stack, space) || space || !host.FitsSlot(light, stackSpace.saved))
                return false;
        }
        return row.Invoke(light);
    }
    bool Detach() {
        if (changing)
            return false;
        if (!parts.title)
            return true;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

template <class Host> using NavigationTitle = ActionTitle<Host, false, true>;

// A full-width Frame with a trailing Close. The first content (text or frame)
// may also be the original navigation button if the host verifies that its
// routing survives a move into the group. Keep any centered caption and
// secondary action on the Frame and validate them in DialogParts/DialogGroup.
// Pin all nodes through replacement or Detach. RestoreFirst preserves siblings.
// Nested IGFControl is opt-in. Buttons also implement IGFControl, so neither
// an IID nor a skin's ownerDrawTitle flag establishes a writable title.
template <class Host, bool NestedControl = false, bool Root = false, bool ContentOnly = false> class DialogTitle {
  public:
    using Node = typename Host::Node;
    // An optional first Frame can own the leading image and an independent
    // switch. Only the image moves into the horizontal group in that Frame.
    static_assert(!Root || !NestedControl);
    static_assert(!ContentOnly || Root);
    struct Parts {
        Node title{}, text{}, close{}, divider{}, stack{}, light{}, frame{};
        Node option{}, content{}; // Root only. Both remain children of the window.
        Node firstAction{}, secondAction{};
        bool closeFirst{};
        // Four notice clients in native order: content, two labels, action.
        // None of these controls moves into the title stack.
        std::array<Node, 3> noticeTail{};
        // Illustrated tool notice: business action, Close, three images,
        // two labels and a switch. The last three are noticeTail.
        std::array<Node, 3> noticeImages{};
    };

  private:
    using Guard = std::conditional_t<NestedControl || Root, DialogTitle, void>;
    using Binding = TitleRow<Host, false, false, Guard, NestedControl || Root>;
    friend Binding;
    Host &host;
    Binding row;
    Parts parts{};
    bool changing{}, active{}, moved{};

    // A skin may clear the whole injected stack. Only the host can cancel
    // an outstanding gesture, so older hosts keep the normal release path.
    template <class T> static auto CancelPress(T &owner, Node light, int) -> decltype(owner.CancelTitlePress(light)) {
        return owner.CancelTitlePress(light);
    }
    static bool CancelPress(Host &, Node, long) {
        return false;
    }

    bool RecoverStack(Parts const &p) {
        if constexpr (ContentOnly) {
            if (!host.Unparented(p.stack) || !ContentOrder(p, false) || !CancelPress(host, p.light, 0) ||
                !host.Unparented(p.stack) || !ContentOrder(p, false) || !host.Ready(p.stack) || !host.Ready(p.light) ||
                (!host.At(p.stack, 0, p.light) && !host.Unparented(p.light)))
                return false;
            // Keep the old input lease and the retired Close throughout.
            return host.Append(p.title, p.stack) && Arrange() &&
                   host.DialogGroup(p.title, p.stack, p.text, p.close, p.divider);
        }
        return false;
    }
    bool ContentOrder(Parts const &p, bool mounted) const {
        if (!host.ContentHeader(p.title, p.content, p.close))
            return false;
        if (p.noticeTail[0]) {
            const auto &[label, detail, action] = p.noticeTail;
            if (p.noticeImages[0]) {
                const auto &[a, b, c] = p.noticeImages;
                return mounted ? host.Sequence(p.title, {p.content, p.close, a, b, c, label, detail, action, p.stack})
                               : host.Sequence(p.title, {p.content, p.close, a, b, c, label, detail, action});
            }
            if (p.closeFirst)
                return mounted ? host.Sequence(p.title, {p.close, p.content, label, detail, action, p.stack})
                               : host.Sequence(p.title, {p.close, p.content, label, detail, action});
            return mounted ? host.Sequence(p.title, {p.content, label, detail, action, p.close, p.stack})
                           : host.Sequence(p.title, {p.content, label, detail, action, p.close});
        }
        if (!p.firstAction)
            return mounted ? host.Sequence(p.title, {p.content, p.close, p.stack})
                           : host.Sequence(p.title, {p.content, p.close});
        // Keep both business commands in their original traversal order.
        auto first = p.closeFirst ? p.close : p.content;
        auto second = p.closeFirst ? p.content : p.close;
        return mounted ? host.Sequence(p.title, {first, second, p.firstAction, p.secondAction, p.stack})
                       : host.Sequence(p.title, {first, second, p.firstAction, p.secondAction});
    }
    bool Original(Parts const &p) const {
        if constexpr (ContentOnly) {
            return ContentOrder(p, false);
        } else if constexpr (Root) {
            return host.RootHeader(p.title, p.text, p.close, p.option, p.content) &&
                   host.Sequence(p.title, {p.text, p.close, p.option, p.content});
        }
        if constexpr (NestedControl) {
            return !p.frame && p.text && p.divider && host.ControlHeader(p.title, p.text, p.close, p.divider) &&
                   host.Sequence(p.title, {p.text, p.close, p.divider});
        }
        return true;
    }
    // Called inside the row transaction, including after TakeInput but
    // before any original command is retired, and again on every dispatch.
    bool Matches(typename Binding::Row const &r) const {
        auto const &p = parts;
        return r.leading == p.stack && r.commands == p.title && r.buttons[0].original == p.close &&
               r.buttons[0].light == p.light && HeaderCurrent(p) && host.TitleStacks(p.stack, p.title);
    }
    bool HeaderCurrent(Parts const &p) const {
        if constexpr (ContentOnly)
            return ContentOrder(p, true);
        else if constexpr (Root)
            return host.RootHeader(p.title, p.text, p.close, p.option, p.content) &&
                   host.Sequence(p.title, {p.close, p.option, p.content, p.stack});
        else
            return host.ControlHeader(p.title, p.text, p.close, p.divider) &&
                   host.Sequence(p.title, {p.close, p.divider, p.stack});
    }
    bool InputMatches() const {
        return host.ControlInput(parts.close, parts.light);
    }

    static bool Distinct(Parts const &p) {
        if (!p.title || !p.close || !p.stack || !p.light || (p.divider && !p.text))
            return false;
        if (p.frame && !p.text)
            return false;
        const auto &[label, detail, action] = p.noticeTail;
        if ((label || detail || action) && (!ContentOnly || !label || !detail || !action || p.firstAction))
            return false;
        if (!ContentOnly && (p.firstAction || p.secondAction || p.closeFirst))
            return false;
        if constexpr (ContentOnly) {
            if (!!p.firstAction != !!p.secondAction || (p.closeFirst && !p.firstAction && !label))
                return false;
            if (p.text || p.frame || p.divider || p.option || !p.content)
                return false;
        } else if constexpr (Root) {
            if (!p.text || p.frame || p.divider || !p.option || !p.content)
                return false;
        } else if (p.option || p.content)
            return false;
        const auto &[a, b, c] = p.noticeImages;
        if ((a || b || c) && (!a || !b || !c || !label || p.closeFirst))
            return false;
        const std::array<Node, 17> nodes{
            p.title,       p.text,         p.close, p.divider, p.stack, p.light, p.frame, p.option, p.content,
            p.firstAction, p.secondAction, label,   detail,    action,  a,       b,       c};
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (!nodes[i])
                continue;
            for (std::size_t j = 0; j < i; ++j)
                if (nodes[i] == nodes[j])
                    return false;
        }
        return true;
    }
    Node Parent() const {
        return parts.frame ? parts.frame : parts.title;
    }
    bool Leading(Parts const &p) const {
        return !p.frame || (host.At(p.title, 0, p.frame) && host.Ready(p.frame));
    }
    bool Arrange() {
        return host.Arrange(parts.title) && (!parts.frame || host.Arrange(parts.frame));
    }
    bool Current() const {
        auto const &p = parts;
        return Leading(p) && host.DialogGroup(p.title, p.stack, p.text, p.close, p.divider) &&
               host.At(p.stack, 0, p.light) && (!p.text || host.At(p.stack, 1, p.text));
    }
    bool Undo() {
        active = false;
        if (!row.Detach())
            return false;
        auto const &p = parts;
        // A new skin may already own the text. Never take it out of another
        // parent, or overwrite a replacement installed by the host.
        if (moved && host.Contains(p.stack, p.text) && !host.Remove(p.stack, p.text))
            return false;
        if (host.Contains(Parent(), p.stack) && !host.Remove(Parent(), p.stack))
            return false;
        if (moved && host.Unparented(p.text) && !host.RestoreFirst(Parent(), p.text))
            return false;
        moved = false;
        if (!Arrange())
            return false;
        parts = {};
        return true;
    }

  public:
    explicit DialogTitle(Host &owner) : host(owner), row(owner, this) {}
    DialogTitle(DialogTitle const &) = delete;
    DialogTitle &operator=(DialogTitle const &) = delete;
    ~DialogTitle() {
        Detach();
    }

    bool Mount(Parts const &p) {
        if (changing || parts.title || !Distinct(p) || !Leading(p) || !host.Unparented(p.stack) ||
            !host.Unparented(p.light) || !host.Ready(p.light) || !host.Ready(p.close) || !Original(p) ||
            !host.DialogParts(p.title, p.text, p.close, p.divider, p.stack))
            return false;
        changing = true;
        parts = p;
        typename Binding::Row group{p.stack, p.title};
        group.buttons[0] = {p.close, p.light};
        moved = p.text && host.Remove(Parent(), p.text);
        const bool prepared = !p.text || (moved && host.Insert(p.stack, 0, p.text));
        active = prepared && Leading(p) && host.Append(Parent(), p.stack) && Arrange() && Leading(p) &&
                 row.Mount(group) && Current();
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    bool Refresh(bool skinChanged = false) {
        if (changing || !active)
            return false;
        changing = true;
        auto const &p = parts;
        const bool present = Leading(p) && host.DialogGroup(p.title, p.stack, p.text, p.close, p.divider);
        bool ready = present;
        if constexpr (ContentOnly) {
            // Clearing just the lamp must also invalidate the previous press.
            if (present && !host.At(p.stack, 0, p.light))
                ready = host.Unparented(p.light) && CancelPress(host, p.light, 0) && host.Unparented(p.light) &&
                        ContentOrder(p, true);
        }
        active = (present ? ready : RecoverStack(p)) && row.Refresh(skinChanged || !present) && Current();
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    // After a skin replaces the leading caption in the existing stack,
    // retain the new child for rollback as well as normal detach. The host
    // keeps both identities alive until this call returns.
    bool ReplaceFirst(Node first) {
        if (changing || !active || !parts.text || !first || first == parts.text)
            return false;
        auto next = parts;
        next.text = first;
        if (!Distinct(next) || !Leading(next) || !host.At(parts.stack, 1, first) ||
            host.Contains(parts.stack, parts.text) || host.Contains(Parent(), parts.text))
            return false;
        changing = true;
        parts = next;
        active = Current() && Arrange() && row.Refresh(true) && Current();
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    // Called in the skin transaction, after the new Close replaces the old
    // one. Keep the text in its existing stack. A new light also ensures
    // queued clicks from the previous skin cannot reach the new command.
    bool ReplaceClose(Node close, Node light) {
        if (changing || !active || close == parts.close)
            return false;
        changing = true;
        auto next = parts;
        next.close = close;
        next.light = light;
        const bool valid = Distinct(next) && Leading(next) && light != parts.light && light != parts.close &&
                           !host.Contains(parts.title, parts.close) && host.Ready(close) && host.Ready(light) &&
                           host.Unparented(light) &&
                           host.DialogGroup(parts.title, parts.stack, parts.text, close, parts.divider);
        active = false;
        if (valid) {
            parts = next;
            typename Binding::Row group{parts.stack, parts.title};
            group.buttons[0] = {close, light};
            active = row.Rebind(group) && Current();
        }
        if (!active)
            Undo();
        changing = false;
        return active;
    }
    bool Invoke(Node light) {
        return active && !changing && light == parts.light && Current() && row.Invoke(light);
    }
    bool Detach() {
        if (changing)
            return false;
        if (!parts.title)
            return true;
        changing = true;
        const bool ok = Undo();
        changing = false;
        return ok;
    }
};

template <class Host> using ControlDialogTitle = DialogTitle<Host, true>;

// A root with no caption subframe must explicitly reserve its top leading
// band. Do not infer that band from the positions of its client controls.
template <class Host> using RootDialogTitle = DialogTitle<Host, false, true>;

// A view or picture is a client, never a movable caption. The host must
// confirm a free leading band even when the client has its own anchor.
template <class Host> using ContentRootTitle = DialogTitle<Host, false, true, true>;
} // namespace styler::txgui
