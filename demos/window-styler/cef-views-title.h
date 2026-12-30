#pragma once
#include "native-display-events.h"
#include "caption-light.h"

#include "include/capi/views/cef_window_capi.h"
#include "include/capi/views/cef_label_button_capi.h"
#include "include/capi/views/cef_box_layout_capi.h"
#include "include/capi/views/cef_layout_capi.h"
#if defined(_WIN32)
#include <commctrl.h>
#endif
#include <array>
#include <cstddef>

// CEF Views C API, UI thread only. Build with the host's own CEF SDK. The
// application pins its window, panels, buttons and delegates until Detach.
// Callback arguments are borrowed here. A View passed as a CEF method
// argument (other than self) transfers one reference to the framework.
namespace styler::cefviews {
inline cef_view_t *Pass(cef_view_t *view) {
    view->base.add_ref(&view->base);
    return view;
}
template <class T> inline void Release(T *obj) {
    if (obj) {
        auto *base = reinterpret_cast<decltype(cef_view_t::base) *>(obj);
        base->release(base);
    }
}
inline bool Same(cef_view_t *a, cef_view_t *b) {
    return a && b && (a == b || a->is_same(a, Pass(b)));
}
inline bool Parent(cef_view_t *view, cef_panel_t *expected) {
    auto *parent = view->get_parent_view(view);
    bool match = expected ? Same(parent, &expected->base) : !parent;
    Release(parent);
    return match;
}
inline bool Box(cef_panel_t *panel) {
    auto *layout = panel->get_layout(panel);
    auto *box = layout && layout->is_valid(layout) ? layout->as_box_layout(layout) : nullptr;
    const bool ok = box != nullptr;
    Release(box);
    Release(layout);
    return ok;
}
enum class Command : unsigned {
    Close,
    Minimize,
    Maximize,
    Restore
};
struct State {
    bool visible{}, enabled{};
};
struct Title {
    cef_panel_t *row{};                           // Original full-width horizontal BoxLayout.
    cef_panel_t *controls{};                      // May be the same as row.
    std::array<cef_button_t *, 4> originals{};    // Both toggle buttons, even the hidden one.
    std::array<cef_label_button_t *, 3> lights{}; // New per-template, detached.
    // Optional direct subgroups of controls. Several roles may share a
    // panel, including mutually exclusive Maximize and Restore.
    std::array<cef_panel_t *, 4> groups{};
};
struct Policy {
    std::array<State, 4> original{}; // Latest native state, independent of our hiding.
    bool mirrored{};                 // The native BoxLayout reverses physical order.
};

// The owner verifies command identities, available space, horizontal axis,
// zero outer inset and physical start. The C API has no layout-settings getter.
// Do all work synchronously inside a single host update before presentation.
template <class Host> class Binding {
    Host &host;
    Title title{};
    Policy policy{};
    bool focused{true};
    bool active{}, changing{}, leased{}, touched{}, stalePress{}, insetApplied{};
    // The host owns BoxLayout settings and flex weights. Never replace an
    // unknown layout blindly. Older hosts retain their original row contract.
    bool Inset(int dip) {
        if constexpr (requires { host.SetTitleInset(title, dip); }) {
            if (!dip && !insetApplied)
                return true;
            if (!host.SetTitleInset(title, dip))
                return false;
            insetApplied = dip != 0;
        }
        return true;
    }
    static cef_view_t *View(cef_label_button_t *light) {
        return &light->base.base;
    }
    static bool Valid(cef_view_t *v) {
        return v && v->is_valid(v);
    }
    static void Set(cef_view_t *v, State s) {
        if (!!v->is_enabled(v) != s.enabled)
            v->set_enabled(v, s.enabled);
        if (!!v->is_visible(v) != s.visible)
            v->set_visible(v, s.visible);
    }
    bool Roles() const {
        const auto &keys = title.originals;
        const auto &lamps = title.lights;
        const auto &state = policy.original;
        // A palette can expose Minimize alone. Never invent a missing
        // command or acquire the input of a row with no window controls.
        if ((!keys[0] && !keys[1] && !keys[2] && !keys[3]) || bool(keys[0]) != bool(lamps[0]) ||
            bool(keys[1]) != bool(lamps[1]) || bool(keys[2] || keys[3]) != bool(lamps[2]) ||
            (state[2].visible && state[3].visible))
            return false;
        for (unsigned i = 0; i < keys.size(); ++i) {
            if (!keys[i] && (title.groups[i] || state[i].visible || state[i].enabled))
                return false;
        }
        return true;
    }
    unsigned Target(unsigned i) const {
        return i == 2 && policy.original[3].visible ? 3 : i;
    }
    // A hidden role stays in the host snapshot for restoration, but never
    // occupies layout space or accepts input through its replacement.
    // The lamps are siblings of the original command panel, so they do
    // not inherit its state. Keep the host policy intact while it is hidden.
    State PanelState() const {
        auto *row = &title.row->base;
        auto *group = &title.controls->base;
        if (!row->is_visible(row) || (group != row && !group->is_visible(group)))
            return {};
        return {true, row->is_enabled(row) && (group == row || group->is_enabled(group))};
    }
    State LampState(unsigned i, State panel) const {
        const unsigned role = Target(i);
        const auto s = policy.original[role];
        if (!panel.visible || !s.visible)
            return {};
        if (auto *group = title.groups[role]) {
            auto *v = &group->base;
            if (!v->is_visible(v))
                return {};
            panel.enabled = panel.enabled && v->is_enabled(v);
        }
        return {true, panel.enabled && s.enabled};
    }
    cef_panel_t *CommandParent(unsigned role) const {
        return title.groups[role] ? title.groups[role] : title.controls;
    }
    void LayoutGroups() const {
        for (unsigned i = 0; i < title.groups.size(); ++i) {
            auto *group = title.groups[i];
            if (!group || !Valid(&group->base) || !Parent(&group->base, title.controls))
                continue;
            bool first = true;
            for (unsigned j = 0; j < i; ++j)
                if (title.groups[j] == group)
                    first = false;
            if (first)
                group->layout(group);
        }
    }
    bool Owned() const {
        if (!Valid(&title.row->base) || !Valid(&title.controls->base) || !Box(title.row) ||
            !host.OwnsTitle(title, policy))
            return false;
        for (unsigned i = 0; i < title.originals.size(); ++i) {
            auto *key = title.originals[i];
            auto *group = title.groups[i];
            if (group && (!Valid(&group->base) || !Parent(&group->base, title.controls)))
                return false;
            if (key && (!Valid(&key->base) || !Parent(&key->base, CommandParent(i))))
                return false;
        }
        return true;
    }
    bool Leading(bool checkState = true) const {
        auto *row = title.row;
        const auto panel = checkState ? PanelState() : State{};
        const auto size = row->get_child_view_count(row);
        size_t index = 0;
        for (unsigned i = 0; i < title.lights.size(); ++i) {
            if (!title.lights[i])
                continue;
            auto *view = View(title.lights[i]);
            if (index >= size || !Valid(view))
                return false;
            if (checkState) {
                const auto expected = LampState(i, panel);
                if (!!view->is_visible(view) != expected.visible || !!view->is_enabled(view) != expected.enabled)
                    return false;
            }
            auto *child = row->get_child_view_at(row, int(policy.mirrored ? size - 1 - index : index));
            const bool matches = Same(child, view);
            Release(child);
            if (!matches)
                return false;
            ++index;
        }
        return true;
    }
    bool Current() const {
        if (!leased || !Owned() || !Leading() || !host.InputMatches(title))
            return false;
        for (auto *key : title.originals) {
            if (!key)
                continue;
            auto *v = &key->base;
            if (v->is_enabled(v) || v->is_visible(v))
                return false;
        }
        return true;
    }
    bool Fresh() const {
        if (!title.row || !title.controls || !Roles() || !Owned())
            return false;
        std::array<cef_view_t *, 7> seen{};
        unsigned n = 0;
        for (unsigned i = 0; i < title.originals.size(); ++i) {
            auto *key = title.originals[i];
            if (!key)
                continue;
            auto *v = &key->base;
            auto s = policy.original[i];
            if (!!v->is_enabled(v) != s.enabled || !!v->is_visible(v) != s.visible)
                return false;
            seen[n++] = v;
        }
        for (auto *lamp : title.lights) {
            if (!lamp)
                continue;
            auto *v = View(lamp);
            if (!Valid(v) || !Parent(v, nullptr))
                return false;
            seen[n++] = v;
        }
        for (unsigned i = 0; i < n; ++i)
            for (unsigned j = 0; j < i; ++j)
                if (Same(seen[i], seen[j]))
                    return false;
        return true;
    }
    // Fixed 12 DIP alpha asset. BoxLayout and the native button own all
    // placement. No font metrics, client coordinates or screen-space offsets.
    bool Image(cef_label_button_t *lamp, cef_button_state_t state, unsigned role) {
        const light::Face face{role, state != CEF_BUTTON_STATE_DISABLED, focused,
                               state == CEF_BUTTON_STATE_HOVERED, state == CEF_BUTTON_STATE_PRESSED};
        std::array<unsigned, 12 * 12> pixels{};
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 12; ++x)
                pixels[y * 12 + x] = face.pixel(x - 5.5, y - 5.5, 6);
        cef_image_t *image;
        if constexpr (requires { host.CreateImage(); })
            image = host.CreateImage();
        else
            image = cef_image_create();
        if (!image)
            return false;
        if (!image->add_bitmap(image, 1.f, 12, 12, CEF_COLOR_TYPE_BGRA_8888, CEF_ALPHA_TYPE_PREMULTIPLIED,
                               pixels.data(), sizeof(pixels))) {
            Release(image);
            return false;
        }
        // The C API consumes the transferred reference.
        lamp->set_image(lamp, state, image);
        return true;
    }
    bool Images(cef_label_button_t *lamp, unsigned i) {
        return Image(lamp, CEF_BUTTON_STATE_NORMAL, i) && Image(lamp, CEF_BUTTON_STATE_HOVERED, i) &&
               Image(lamp, CEF_BUTTON_STATE_PRESSED, i) && Image(lamp, CEF_BUTTON_STATE_DISABLED, i);
    }
    bool Style(cef_label_button_t *lamp, unsigned i) {
        const cef_string_t empty{};
        const cef_size_t cell{20, 20};
        const auto label = host.CommandLabel(static_cast<Command>(Target(i)));
        lamp->set_text(lamp, &empty);
        lamp->set_minimum_size(lamp, &cell);
        lamp->set_maximum_size(lamp, &cell);
        lamp->set_horizontal_alignment(lamp, CEF_HORIZONTAL_ALIGNMENT_CENTER);
        if (!Images(lamp, i)) return false;
        lamp->base.set_accessible_name(&lamp->base, &label);
        lamp->base.set_tooltip_text(&lamp->base, &label);
        return true;
    }
    bool Apply(bool style) {
        if (!Roles() || !Owned())
            return false;
        if (!style && Current())
            return true;
        if (leased)
            CancelHeld();
        auto *row = title.row;
        for (unsigned i = 0; i < title.lights.size(); ++i) {
            auto *lamp = title.lights[i];
            if (!lamp)
                continue;
            auto *v = View(lamp);
            if (!Valid(v) || (!Parent(v, nullptr) && !Parent(v, row)))
                return false;
        }
        if (!Leading(false)) {
            // Reparenting can reset the glyph and colors even when neither
            // the window theme nor the command policy changed.
            style = true;
            // Build outward from the last command. Insert only at a native
            // list boundary. Preserve every non-window child's relative order.
            for (auto it = title.lights.rbegin(); it != title.lights.rend(); ++it) {
                if (!*it)
                    continue;
                auto *v = View(*it);
                if (Parent(v, row))
                    row->reorder_child_view(row, Pass(v), policy.mirrored ? -1 : 0);
                else if (!Parent(v, nullptr))
                    return false;
                else if (policy.mirrored)
                    row->add_child_view(row, Pass(v));
                else
                    row->add_child_view_at(row, Pass(v), 0);
            }
        }
        // Entering a Views hierarchy can apply the parent's theme. Apply
        // the lamp appearance after insertion, before the first layout.
        const auto panel = PanelState();
        for (unsigned i = 0; i < title.lights.size(); ++i) {
            auto *lamp = title.lights[i];
            if (!lamp)
                continue;
            auto *v = View(lamp);
            if (!Valid(v) || !Parent(v, row))
                return false;
            if (style && !Style(lamp, i))
                return false;
            Set(v, LampState(i, panel));
        }
        const bool visible = LampState(0, panel).visible || LampState(1, panel).visible || LampState(2, panel).visible;
        if (!Inset(visible ? 8 : 0))
            return false;
        row->layout(row);
        if (!Owned() || !Leading() || !host.TakeInput(title))
            return false;
        leased = true;
        if (!Owned() || !Leading() || !host.InputMatches(title))
            return false;
        touched = true;
        for (auto *key : title.originals)
            if (key)
                Set(&key->base, {});
        LayoutGroups();
        if (title.controls != row)
            title.controls->layout(title.controls);
        row->layout(row);
        return Current();
    }
    void Undo() {
        active = false;
        if (leased)
            host.RestoreInput(title);
        leased = false;
        if (touched) {
            for (unsigned i = 0; i < title.originals.size(); ++i) {
                auto *key = title.originals[i];
                if (key && Valid(&key->base) && Parent(&key->base, CommandParent(i)))
                    Set(&key->base, policy.original[i]);
            }
        }
        touched = false;
        auto *row = title.row;
        if (Valid(&row->base)) {
            for (auto *lamp : title.lights) {
                if (!lamp)
                    continue;
                auto *v = View(lamp);
                if (Valid(v) && Parent(v, row)) {
                    Set(v, {});
                    row->remove_child_view(row, Pass(v));
                }
            }
            if (Valid(&title.controls->base)) {
                LayoutGroups();
                if (title.controls != row)
                    title.controls->layout(title.controls);
            }
            Inset(0);
            row->layout(row);
        }
        insetApplied = false;
        title = {};
    }
    bool Finish(bool ok) {
        active = ok;
        if (!ok)
            Undo();
        changing = false;
        return ok;
    }

  public:
    void Focus(bool value) {
        if (focused == value) return;
        focused = value;
        if (!active || changing) return;
        changing = true;
        for (unsigned i = 0; i < title.lights.size(); ++i)
            if (auto *lamp = title.lights[i]; lamp && Valid(View(lamp))) Images(lamp, i);
        changing = false;
    }
    explicit Binding(Host &owner) : host(owner) {}
    Binding(const Binding &) = delete;
    Binding &operator=(const Binding &) = delete;
    ~Binding() {
        Detach();
    }
    // Call on the UI thread before the first show and at the end of each
    // synchronous template commit, while both old and new nodes are pinned.
    // A new tree may reuse the old row, controls, or button delegate.
    bool Commit(Title t, Policy next, bool restyle = false) {
        if (changing)
            return false;
        if (active && title.row == t.row && title.controls == t.controls && title.groups == t.groups &&
            title.originals == t.originals && title.lights == t.lights)
            return Refresh(next, restyle);
        if (active) {
            CancelHeld();
            // A replacement template may keep original buttons but change
            // permissions. Restore those shared controls to their new policy.
            for (unsigned i = 0; i < title.originals.size(); ++i)
                if (title.originals[i] && title.originals[i] == t.originals[i])
                    policy.original[i] = next.original[i];
            Detach();
        }
        return Mount(t, next);
    }
    bool Show(cef_window_t *window, Title t, Policy next) {
        if (!window || !t.row || !Valid(&t.row->base))
            return false;
        auto *owner = t.row->base.get_window(&t.row->base);
        const bool same = owner && Same(&owner->base.base, &window->base.base);
        Release(owner);
        if (!same || !Commit(t, next))
            return false;
        window->show(window);
        return true;
    }
    bool Mount(Title t, Policy next) {
        if (title.row || changing)
            return false;
        changing = true;
        title = t;
        policy = next;
        if (!Fresh()) {
            title = {};
            changing = false;
            return false;
        }
        return Finish(Apply(true));
    }
    bool Refresh(Policy next, bool style = false) {
        if (!active || changing)
            return false;
        changing = true;
        bool changed = next.mirrored != policy.mirrored;
        for (unsigned i = 0; i < next.original.size(); ++i)
            changed |= next.original[i].visible != policy.original[i].visible ||
                       next.original[i].enabled != policy.original[i].enabled;
        policy = next;
        return Finish(Apply(style || changed));
    }
    // Aura may keep tracking the button without HWND capture. Never swallow
    // the native release. Suppress only the command for the old gesture.
    bool Held() const {
        if (leased)
            for (auto *lamp : title.lights)
                if (lamp && Valid(View(lamp)) && lamp->base.get_state(&lamp->base) == CEF_BUTTON_STATE_PRESSED)
                    return true;
        return false;
    }
    void CancelHeld() {
        if (Held())
            stalePress = true;
    }
    void EndGesture() {
        stalePress = false;
    }
    bool Invoke(cef_button_t *sender) {
        if (!sender || !active || changing || stalePress || !Current())
            return false;
        for (unsigned i = 0; i < title.lights.size(); ++i) {
            if (!title.lights[i] || !Same(View(title.lights[i]), &sender->base))
                continue;
            const unsigned target = Target(i);
            if (!LampState(i, PanelState()).enabled)
                return false;
            return host.Dispatch(static_cast<Command>(target), title.originals[target]);
        }
        return false;
    }
    void Detach() {
        if (changing || !title.row)
            return;
        changing = true;
        Undo();
        changing = false;
    }
};

#if defined(_WIN32)
// Optional Win32 notification bridge. Observe the HWND of the row's own
// CefWindow. The application keeps its policy authoritative for commands,
// rebuilds and RTL. No desktop hook, timers or idle work.
template <class Host> class WindowEvents {
    Host &host;
    HWND window{};
    Binding<Host> &binding;
    // Only the matching release can finish a tracked press. In particular,
    // typing while holding the mouse does not start a new lamp gesture.
    UINT gesture{};
    static UINT Source(UINT msg, WPARAM wp) {
        switch (msg) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONUP:
            return 1;
        case WM_POINTERDOWN:
        case WM_POINTERUP:
            return 0x10000u | LOWORD(wp);
        case WM_KEYDOWN:
        case WM_KEYUP:
            if (wp == VK_SPACE || wp == VK_RETURN)
                return 0x20000u | UINT(wp);
        }
        return 0;
    }
    static LRESULT CALLBACK Event(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto *self = reinterpret_cast<WindowEvents *>(data);
        if (msg == WM_NCDESTROY) {
            self->Stop();
            return DefSubclassProc(hwnd, msg, wp, lp);
        }
        const bool size = msg == WM_SIZE && (wp == SIZE_RESTORED || wp == SIZE_MAXIMIZED);
        const bool style = TitleDisplayChanged(msg) || msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
                           msg == WM_SYSCOLORCHANGE || msg == WM_SETTINGCHANGE;
        const UINT source = Source(msg, wp);
        const bool released = msg == WM_LBUTTONUP || msg == WM_POINTERUP || msg == WM_KEYUP;
        if (source && !released && !(msg == WM_KEYDOWN && (lp & (1L << 30))) &&
            (!self->gesture || self->gesture == source || !self->binding.Held())) {
            self->gesture = source;
            self->binding.EndGesture();
        }
        if (style || msg == WM_SIZE || msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED || msg == WM_ENTERMENULOOP ||
            msg == WM_ENTERSIZEMOVE || (msg == WM_ACTIVATEAPP && !wp) || (msg == WM_ENABLE && !wp) ||
            (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) || (msg == WM_SHOWWINDOW && !wp))
            self->binding.CancelHeld();
        const auto result = DefSubclassProc(hwnd, msg, wp, lp);
        // The original handler may have destroyed the window or rebound it.
        DWORD_PTR current{};
        if ((msg == WM_ACTIVATE || size || style || (source && released)) && GetWindowSubclass(hwnd, Event, id, &current) &&
            current == data) {
            if (msg == WM_ACTIVATE) self->binding.Focus(LOWORD(wp) != WA_INACTIVE);
            if (released && self->gesture == source) {
                self->gesture = 0;
                self->binding.EndGesture();
            }
            if (size || style)
                self->host.TitleChanged(IsZoomed(hwnd) != FALSE, style);
        }
        return result;
    }

  public:
    WindowEvents(Host &owner, Binding<Host> &route) : host(owner), binding(route) {}
    WindowEvents(const WindowEvents &) = delete;
    WindowEvents &operator=(const WindowEvents &) = delete;
    ~WindowEvents() {
        Stop();
    }
    bool Start(cef_panel_t *row) {
        if (window || !row || !row->base.is_valid(&row->base))
            return false;
        auto *frame = row->base.get_window(&row->base);
        if (!frame)
            return false;
        HWND hwnd = frame->get_window_handle(frame);
        Release(frame);
        if (!hwnd || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId() ||
            !SetWindowSubclass(hwnd, Event, UINT_PTR(this), DWORD_PTR(this)))
            return false;
        window = hwnd;
        binding.Focus(GetForegroundWindow() == hwnd);
        return true;
    }
    void Stop() {
        if (window)
            RemoveWindowSubclass(window, Event, UINT_PTR(this));
        window = nullptr;
        gesture = 0;
    }
};
#endif
} // namespace styler::cefviews
