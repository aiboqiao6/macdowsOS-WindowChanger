#pragma once
#include "feedback.h"
// Include after NIM Duilib's UIlib.h. Use the host's own SDK and UI thread.
// Only the confirmed caption row, its system buttons and its zoom container
// use these subclasses. Other controls stay in the original factory.
#include <array>
#include <memory>
#include <typeinfo>
#include "nim-layered-surface.h"

namespace WindowChangerNim {

// NIM targets the XP SDK. Its Windows headers omit the DWM notifications.
constexpr UINT compositionChanged = 0x031E; // WM_DWMCOMPOSITIONCHANGED
constexpr UINT colorizationChanged = 0x0320; // WM_DWMCOLORIZATIONCOLORCHANGED

class TitleRow;
struct Link {
    TitleRow* row = nullptr;
    bool active = false;
    void Changed();
};

// Preserve the skin's requested values. Disabling the adapter never writes a
// snapshot back over changes made by the window while the originals were hidden.
template<class T>
class Original : public T {
    friend class TitleRow;
    std::weak_ptr<Link> link_;

    bool Masked() const {
        auto link = link_.lock();
        return link && link->active;
    }
protected:
    void Changed() {
        if (auto link = link_.lock()) link->Changed();
    }
public:
    bool Requested() const { return this->m_bVisible; }
    bool Enabled() const { return T::IsEnabled(); }
    bool Mouse() const { return T::IsMouseEnabled(); }
    bool Keyboard() const { return T::IsKeyboardEnabled(); }
    bool IsVisible() const override { return !Masked() && T::IsVisible(); }
    bool IsEnabled() const override { return !Masked() && Enabled(); }
    bool IsMouseEnabled() const override { return !Masked() && Mouse(); }
    bool IsKeyboardEnabled() const override { return !Masked() && Keyboard(); }
    void SetVisible_(bool value) override {
        auto guard = this->GetWeakFlag();
        T::SetVisible_(value);
        if (!guard.expired()) Changed();
    }
    void SetEnabled(bool value = true) override {
        T::SetEnabled(value);
        Changed();
    }
    void SetMouseEnabled(bool value = true) override {
        T::SetMouseEnabled(value);
        Changed();
    }
    void SetKeyboardEnabled(bool value = true) override {
        T::SetKeyboardEnabled(value);
        Changed();
    }
};
using Command = Original<ui::Button>;
// A Box can withdraw hit testing from both zoom commands without changing
// either button's own mouse or keyboard policy.
class ZoomSlot final : public Original<ui::Box> {
public:
    void SetMouseChildEnabled(bool enabled = true) override {
        if (IsMouseChildEnabled() == enabled) return;
        ui::Box::SetMouseChildEnabled(enabled);
        Changed();
    }
};

namespace detail {
class Dot final : public ui::Control {
    DWORD color_;
public:
    explicit Dot(DWORD color) : color_(color) {
        SetFixedWidth(12);
        SetFixedHeight(12);
        SetBorderRound(ui::CSize(12, 12));
        SetHorAlignType(ui::kHorAlignCenter);
        SetVerAlignType(ui::kVerAlignCenter);
        SetMouseEnabled(false);
        SetKeyboardEnabled(false);
    }
    void PaintBkColor(ui::IRenderContext* render) override {
        const auto state = GetParent()->GetState();
        const WindowChangerDuiFeedback::Face face{color_, !!GetParent()->IsEnabled(),
            state == ui::kControlStateHot, state == ui::kControlStatePushed,
            GetWindow() ? GetWindow()->GetHWND() : nullptr};
        render->DrawColor(m_rcItem, face.Color());
        const int r = (m_rcItem.right - m_rcItem.left) / 4;
        face.Symbol((m_rcItem.left + m_rcItem.right)/2, (m_rcItem.top + m_rcItem.bottom)/2, r,
            [&](int a, int b, int c, int d) {
                render->DrawLine(ui::UiRect(a, b, c, d), (std::max)(1, r / 2), 0xff4c3f31);
            });
    }
};

class Light final : public ui::ButtonBox {
    std::weak_ptr<Link> link_;
    int index_;
    Command* target_ = nullptr;
    Command* pressed_ = nullptr;
    bool releasing_ = false;
public:
    Light(const std::shared_ptr<Link>& link, int i, DWORD color)
        : link_(link), index_(i) {
        SetFixedWidth(20);
        SetMouseChildEnabled(false);
        Add(new Dot(color));
    }
    void CancelPress() {
        pressed_ = nullptr;
        SetMouseFocused(false);
    }
    // Box propagates ancestor visibility directly to its children, even
    // when the entire hide/show transition precedes the next layout pass.
    void SetInternVisible(bool visible = true) override {
        if (!visible) CancelPress();
        ui::ButtonBox::SetInternVisible(visible);
    }
    void SetEnabled(bool enabled = true) override {
        if (!enabled) CancelPress();
        ui::ButtonBox::SetEnabled(enabled);
    }
    void Follow(Command* command, bool available, bool visible, bool mouseAllowed) {
        const bool enabled = command && available && command->Enabled();
        const bool mouse = enabled && mouseAllowed && command->Mouse();
        if (target_ != command || !mouse) {
            // A press belongs to the old role, even across max -> restore -> max.
            CancelPress();
        }
        target_ = command;
        if (m_bVisible != visible) {
            auto alive = GetWeakFlag();
            SetVisible_(visible);
            if (alive.expired()) return;
        }
        SetEnabled(enabled);
        SetMouseEnabled(mouse);
        SetKeyboardEnabled(enabled && command->Keyboard());
    }
    void Activate() override;
protected:
    bool ButtonDown(ui::EventArgs& msg) override {
        if (!IsMouseEnabled() || !ui::ButtonBox::ButtonDown(msg)) return false;
        pressed_ = target_;
        return true;
    }
    bool ButtonUp(ui::EventArgs& msg) override {
        auto guard = GetWeakFlag();
        releasing_ = true;
        bool handled = ui::ButtonBox::ButtonUp(msg);
        if (!guard.expired()) {
            pressed_ = nullptr;
            releasing_ = false;
        }
        return handled;
    }
};
} // namespace detail

class TitleRow final : public ui::HBox {
    friend struct Link;
    friend class detail::Light;
    // System role order: close, minimize, maximize, restore.
    std::array<Command*, 4> commands_{};
    ZoomSlot* slot_ = nullptr;
    ui::HBox* strip_ = nullptr;
    std::array<detail::Light*, 3> lights_{};
    std::shared_ptr<Link> link_;
    std::weak_ptr<nbase::WeakFlag> stripLife_, slotLife_;
    std::array<std::weak_ptr<nbase::WeakFlag>, 4> commandLife_;
    bool updating_ = false;
    bool mirrored_ = false;
    bool deferred_ = false;

    bool UnsupportedMirror() const {
        constexpr DWORD both = WS_EX_LAYOUTRTL | WS_EX_LAYERED;
        return (Styles() & both) == both &&
            !dynamic_cast<detail::LayeredSurface*>(GetWindow()->GetRenderContext());
    }
    int allocatedWidth_ = -1;

    LONG_PTR Styles() const {
        auto window = GetWindow();
        return window ? ::GetWindowLongPtrW(window->GetHWND(), GWL_EXSTYLE) : 0;
    }
    bool Mirrored() const { return (Styles() & WS_EX_LAYOUTRTL) != 0; }
    int PhysicalIndex(int logical) const {
        return mirrored_ && slot_ ? 2 - logical : logical;
    }
    static ui::UiRect StripMargin(bool mirror) {
        return ui::UiRect(mirror ? 0 : 8, 0, mirror ? 8 : 0, 0);
    }
    void AlignStrip() {
        const bool mirror = Mirrored();
        if (mirror == mirrored_) return;
        // On a mirrored window DC the physical left is the last logical cell.
        // HLayout distributes surplus to the original stretch item.
        SetItemIndex(strip_, mirror ? GetCount() - 1 : 0);
        mirrored_ = mirror;
        strip_->SetMargin(StripMargin(mirror));
        for (int i = 0; i < strip_->GetCount(); ++i) {
            auto light = lights_[PhysicalIndex(i)];
            light->CancelPress();
            strip_->SetItemIndex(light, i);
        }
    }

    static bool FullWidth(ui::Box* box) {
        if (!box || box->IsFloat() || box->GetFixedWidth() != DUI_LENGTH_STRETCH)
            return false;
        auto m = box->GetMargin();
        auto p = box->GetLayout()->GetPadding();
        return !m.left && !m.top && !m.right && !p.left && !p.top && !p.right;
    }

    // Notification children in a stock VBox follow its top padding.
    // Compare the layout constraints, never the previous frame's rectangles.
    bool LeavesCaptionClear(ui::VBox* overlay) const {
        if (!overlay) return false;
        if (!overlay->IsVisible()) return true;
        if (overlay->IsMouseEnabled()) return false;
        if (!overlay->GetCount()) return true;
        auto layout = overlay->GetLayout();
        if (typeid(*overlay) != typeid(ui::VBox) || typeid(*layout) != typeid(ui::VLayout) ||
            overlay->IsFloat() || overlay->GetMargin().top < 0 || overlay->GetRenderOffset().y ||
            overlay->GetFixedHeight() != DUI_LENGTH_STRETCH || layout->GetChildMargin() < 0 ||
            layout->GetPadding().top < GetFixedHeight() ||
            !overlay->GetBkColor().empty() || !overlay->GetBkImage().empty()) return false;
        for (int i = 0; i < overlay->GetCount(); ++i) {
            auto item = overlay->GetItemAt(i);
            if (!item->IsVisible()) continue;
            auto margin = item->GetMargin();
            if (item->IsFloat() || margin.top < 0 || margin.bottom < 0 ||
                item->GetRenderOffset().y) return false;
        }
        return true;
    }

    // A message card is a child of a full-client input shield, not a
    // second caption. Keep the underlying caption masked during its lifetime.
    static bool MessageLayers(ui::Box* layer, bool& covered) {
        if (layer->GetCount() == 1) return true;
        if (typeid(*layer->GetLayout()) != typeid(ui::Layout)) return false;
        for (int i = 1; i < layer->GetCount(); ++i) {
            auto shield = dynamic_cast<ui::Box*>(layer->GetItemAt(i));
            if (!FullWidth(shield) || shield->GetFixedHeight() != DUI_LENGTH_STRETCH ||
                shield->GetMargin().bottom || shield->GetRenderOffset().x || shield->GetRenderOffset().y ||
                typeid(*shield->GetLayout()) != typeid(ui::Layout) || shield->GetCount() != 1)
                return false;
            auto card = dynamic_cast<ui::VBox*>(shield->GetItemAt(0));
            if (!card || card->IsFloat() || card->GetHorAlignType() != ui::kHorAlignCenter ||
                card->GetVerAlignType() != ui::kVerAlignCenter) return false;
            if (!shield->IsVisible()) continue;
            if (!shield->IsMouseEnabled() || !shield->IsEnabled()) return false;
            covered = true;
        }
        return true;
    }

    bool InCaption(bool& covered) {
        auto window = GetWindow();
        auto column = dynamic_cast<ui::VBox*>(GetParent());
        if (!window || !window->GetHWND() || !FullWidth(this) || !FullWidth(column) ||
            column->GetCount() < 2 || column->GetItemAt(0) != this ||
            !IsAutoDestroy() || !IsMouseChildEnabled()) return false;
        auto caption = window->GetCaptionRect();
        if (caption.left || caption.top || caption.right || caption.bottom <= 0 ||
            caption.bottom != GetFixedHeight()) return false;

        ui::Box* content = column;
        if (slot_) {
            auto layer = column->GetParent();
            if (!FullWidth(layer) || layer->GetItemAt(0) != column ||
                !MessageLayers(layer, covered)) return false;
            content = layer->GetParent();
            if (!FullWidth(content) || content->GetCount() != 2 ||
                content->GetItemAt(0) != layer) return false;
            auto overlay = dynamic_cast<ui::VBox*>(content->GetItemAt(1));
            if (!LeavesCaptionClear(overlay)) return false;
        }
        auto root = dynamic_cast<ui::Box*>(window->GetRoot());
        if (content == root) return true;
        // The stock shadow wraps the whole skin and pads by the shadow corner.
        if (!root || content->GetParent() != root || root->GetCount() != 1 ||
            root->GetItemAt(0) != content) return false;
        auto pad = root->GetLayout()->GetPadding();
        auto shadow = window->GetShadowCorner();
        return pad.left == shadow.left && pad.top == shadow.top &&
               pad.right == shadow.right && pad.bottom == shadow.bottom;
    }

    bool Matches(bool preparingLayout = false, bool* blocked = nullptr) {
        bool covered = false;
        if (!InCaption(covered) || (!preparingLayout && Mirrored() != mirrored_)) return false;
        if (blocked) *blocked = covered;
        const int first = strip_ && !mirrored_ ? 1 : 0;
        if (GetCount() != (strip_ ? 1 : 0) + (slot_ ? 7 : 2)) return false;
        if (strip_) {
            if (stripLife_.expired() || GetItemAt(mirrored_ ? GetCount() - 1 : 0) != strip_ ||
                strip_->GetCount() != (slot_ ? 3 : 1)) return false;
            for (int i = 0; i < strip_->GetCount(); ++i)
                if (strip_->GetItemAt(i) != lights_[PhysicalIndex(i)]) return false;
        }
        auto spacer = GetItemAt(first + (slot_ ? 2 : 0));
        if (typeid(*spacer) != typeid(ui::Control) || spacer->IsFloat() ||
            spacer->GetFixedWidth() != DUI_LENGTH_STRETCH ||
            GetItemAt(first + (slot_ ? 6 : 1)) != commands_[0]) return false;
        if (Mirrored() && ((!spacer->IsVisible() && IsVisible()) ||
            spacer->GetMaxWidth() < GetMaxWidth() || GetLayout()->GetChildMargin() < 0))
            return false;
        if (slot_) {
            if (slotLife_.expired() || GetItemAt(first + 5) != slot_ ||
                slot_->IsFloat() || slot_->GetCount() != 2 ||
                GetItemAt(first + 4) != commands_[1] ||
                slot_->GetItemAt(0) != commands_[2] || slot_->GetItemAt(1) != commands_[3] ||
                !dynamic_cast<ui::Label*>(GetItemAt(first)) ||
                !dynamic_cast<ui::Label*>(GetItemAt(first + 1)) ||
                !dynamic_cast<ui::HBox*>(GetItemAt(first + 3))) return false;
        }
        static const wchar_t* const names[] = { L"closebtn", L"minbtn", L"maxbtn", L"restorebtn" };
        for (int i = 0; i < (slot_ ? 4 : 1); ++i) {
            auto c = commands_[i];
            if (commandLife_[i].expired() || c->IsFloat() || c->GetWindow() != GetWindow() ||
                c->GetName() != names[i] || GetWindow()->FindControl(names[i]) != c)
                return false;
        }
        // Never require more fixed space than the original system controls.
        int unit = 20;
        ui::DpiManager::GetInstance()->ScaleInt(unit);
        return GetFixedHeight() >= unit && commands_[0]->GetFixedWidth() >= unit &&
               (!slot_ || (commands_[1]->GetFixedWidth() >= unit && slot_->GetFixedWidth() >= unit));
    }

    Command* Target(int index) const {
        if (index != 2)
            return commands_[index]->Requested() ? commands_[index] : nullptr;
        if (!slot_->Requested() || commands_[2]->Requested() == commands_[3]->Requested())
            return nullptr;
        return commands_[2]->Requested() ? commands_[2] : commands_[3];
    }

    // HLayout only shrinks stretch items to their minimum. If the requested
    // sizes cannot fit, the final cell can be clipped on a mirrored DC.
    // Measure capacity only. HLayout owns all placement and child rectangles.
    bool Fits() {
        if (allocatedWidth_ < 0 || !IsVisible()) return true;
        const int gap = GetLayout()->GetChildMargin();
        if (gap < 0) return false;
        const int first = mirrored_ ? 0 : 1;
        const int spacer = slot_ ? 2 : 0;
        ui::CSize available(allocatedWidth_, GetFixedHeight());
        long long required = 0;
        for (int i = 0; i < (slot_ ? 3 : 1); ++i) {
            if (i == 2 ? slot_->Requested() : commands_[i]->Requested())
                required += lights_[i]->GetFixedWidth();
        }
        bool occupied = required > 0;
        if (occupied) {
            const auto inset = strip_->GetMargin();
            required += inset.left + inset.right;
        }
        for (int i = 0; i < (slot_ ? 4 : 1); ++i) {
            auto item = GetItemAt(first + i);
            if (!item->IsVisible()) continue;
            auto margin = item->GetMargin();
            if (item->IsFloat() || margin.left < 0 || margin.right < 0) return false;
            int width = item->EstimateSize(available).cx;
            if (width == DUI_LENGTH_STRETCH) {
                // A second stretch with independent limits can consume or
                // leave surplus in HLayout's equal-share distribution.
                if (i != spacer) return false;
                width = 0;
            }
            if (width < 0) return false;
            if (width < item->GetMinWidth()) width = item->GetMinWidth();
            if (item->GetMaxWidth() >= 0 && width > item->GetMaxWidth())
                width = item->GetMaxWidth();
            required += width;
            required += margin.left;
            required += margin.right;
            if (occupied) required += gap;
            occupied = true;
        }
        return required <= allocatedWidth_;
    }

    void CancelStripPress() {
        if (!strip_ || stripLife_.expired()) return;
        for (int i = 0; i < strip_->GetCount(); ++i)
            if (auto light = dynamic_cast<detail::Light*>(strip_->GetItemAt(i)))
                light->CancelPress();
    }

    void Refresh() {
        if (!link_ || updating_) return;
        updating_ = true;
        bool covered = false;
        const bool matched = Matches(true, &covered);
        const bool valid = matched && !UnsupportedMirror() && Fits();
        if (valid) AlignStrip();
        auto link = link_;
        auto alive = GetWeakFlag();
        int transfer = -1;
        if (link->active != valid) {
            if (matched) {
                auto focus = GetWindow()->GetFocus();
                for (int i = 0; focus && i < (slot_ ? 3 : 1); ++i) {
                    if ((valid && focus == Target(i)) || (!valid && focus == lights_[i]))
                        transfer = i;
                }
            }
            if (valid) {
                // Make the new children available before masking the sources.
                strip_->SetVisible_(true);
                for (auto command : commands_) if (command) command->SetMouseFocused(false);
            }
            link->active = valid;
            if (!valid && !stripLife_.expired()) {
                CancelStripPress();
                strip_->SetVisible_(false);
                if (alive.expired() || link->row != this) return;
            }
            if (!slotLife_.expired()) slot_->SetInternVisible(IsVisible());
            if (alive.expired() || link->row != this) return;
            Arrange();
        }
        if (valid) {
            for (int i = 0; i < (slot_ ? 3 : 1); ++i) {
                auto target = Target(i);
                // Leave the slot in the layout during the two visibility
                // notifications of a maximize/restore transition.
                lights_[i]->Follow(target, !covered && IsEnabled() && (i != 2 || slot_->Enabled()),
                                   i == 2 ? slot_->Requested() : target != nullptr,
                                   i != 2 || slot_->IsMouseChildEnabled());
                if (alive.expired() || link->row != this) return;
            }
        }
        updating_ = false;
        if (transfer >= 0 && Matches(true)) {
            auto focus = GetWindow()->GetFocus();
            if (valid && (!focus || focus == Target(transfer)))
                GetWindow()->SetFocus(lights_[transfer]);
            else if (!valid && !focus)
                GetWindow()->SetFocus(Target(transfer));
        }
    }

    void Invoke(int index, Command* command) {
        bool covered = false;
        if (!IsVisible() || !IsEnabled() || UnsupportedMirror() || !Matches(false, &covered) || covered || !command ||
            Target(index) != command || !command->Enabled() ||
            (index == 2 && !slot_->Enabled())) return;
        const HWND hwnd = GetWindow()->GetHWND();
        if (!::IsWindowEnabled(hwnd) || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd)) return;
        // Use the same sender and the same callback chain as Button::Activate.
        // The callback may destroy this window or replace its entire skin.
        GetWindow()->SendNotify(command, ui::kEventClick);
    }

public:
    // Call after the host confirms that these are the system roles of this
    // caption. The original WindowImplBase subsequently wires the same buttons.
    bool Enable() {
        if (link_) {
            auto link = link_;
            Refresh();
            return link->active;
        }
        deferred_ = false;
        if (GetCount() != 2 && GetCount() != 7) return false;
        mirrored_ = Mirrored();
        const bool shared = GetCount() == 7;
        slot_ = shared ? dynamic_cast<ZoomSlot*>(GetItemAt(5)) : nullptr;
        if (shared && (!slot_ || slot_->GetCount() != 2)) return false;
        if (slot_) slotLife_ = slot_->GetWeakFlag();
        else slotLife_.reset();
        commands_ = {};
        commands_[0] = dynamic_cast<Command*>(GetItemAt(GetCount() - 1));
        if (shared) {
            commands_[1] = dynamic_cast<Command*>(GetItemAt(4));
            commands_[2] = dynamic_cast<Command*>(slot_->GetItemAt(0));
            commands_[3] = dynamic_cast<Command*>(slot_->GetItemAt(1));
        }
        for (int i = 0; i < (shared ? 4 : 1); ++i) {
            if (!commands_[i]) return false;
            commandLife_[i] = commands_[i]->GetWeakFlag();
        }
        if (!Matches() || (shared && commands_[2]->Requested() == commands_[3]->Requested()))
            return false;
        if (UnsupportedMirror()) {
            // Keep the SDK tree intact. Only retry for these same host-confirmed
            // command objects, on the first compatible layout.
            deferred_ = true;
            return false;
        }
        auto link = std::make_shared<Link>();
        auto strip = std::make_unique<ui::HBox>();
        strip->SetFixedWidth(DUI_LENGTH_AUTO);
        strip->SetMargin(StripMargin(mirrored_));
        static const DWORD colors[] = { 0xffff5f57, 0xffffbd2e, 0xff28c840 };
        for (int i = 0; i < (shared ? 3 : 1); ++i) {
            auto light = std::make_unique<detail::Light>(link, i, colors[i]);
            if (!strip->Add(light.get())) return false;
            lights_[i] = light.release();
        }
        if (mirrored_ && shared) {
            strip->SetItemIndex(lights_[1], 0);
            strip->SetItemIndex(lights_[2], 0);
        }
        strip->SetVisible_(false);
        if (!AddAt(strip.get(), mirrored_ ? GetCount() : 0)) return false;
        strip_ = strip.release();
        stripLife_ = strip_->GetWeakFlag();
        link_ = link;
        link->row = this;
        for (auto command : commands_) if (command) command->link_ = link;
        if (slot_) slot_->link_ = link;
        Refresh();
        // Keep the inactive row subscribed while there is insufficient space.
        // The next native layout can resume without a timer or a new strip.
        return link->active;
    }

    bool Active() const { return link_ && link_->active; }

    void Disable() {
        deferred_ = false;
        if (!link_) return;
        auto window = GetWindow();
        ui::Control* focus = window->GetFocus();
        bool fromLight = false;
        Command* restore = nullptr;
        if (focus && !stripLife_.expired()) {
            for (int i = 0; i < (slot_ ? 3 : 1); ++i)
                if (focus == lights_[i]) {
                    fromLight = true;
                    if (Matches()) restore = Target(i);
                }
        }
        link_->active = false;
        link_->row = nullptr;
        link_.reset();
        updating_ = false;
        if (!slotLife_.expired()) slot_->SetInternVisible(IsVisible());
        auto strip = strip_;
        auto alive = GetWeakFlag();
        auto targetLife = restore ? restore->GetWeakFlag() : std::weak_ptr<nbase::WeakFlag>{};
        strip_ = nullptr;
        if (!stripLife_.expired() && GetItemIndex(strip) >= 0) {
            strip->SetVisible_(false);
            if (alive.expired()) return;
            if (!stripLife_.expired()) Remove(strip);
        }
        Arrange();
        if (fromLight && !window->GetFocus() && !targetLife.expired())
            window->SetFocus(restore);
    }

    void SetMouseChildEnabled(bool enabled = true) override {
        if (!enabled) CancelStripPress();
        ui::HBox::SetMouseChildEnabled(enabled);
    }

    // Layout updates are delivered before child arrangement, including at
    // initial display. Forward the framework's allocation unchanged.
    void SetPos(ui::UiRect allocation) override {
        allocatedWidth_ = allocation.GetWidth();
        auto alive = GetWeakFlag();
        if (deferred_ && !UnsupportedMirror()) {
            deferred_ = false;
            if (Matches(true)) Enable();
        } else {
            Refresh();
        }
        if (!alive.expired()) ui::HBox::SetPos(allocation);
    }
};

inline void Link::Changed() {
    if (row) row->Refresh();
}

inline void detail::Light::Activate() {
    auto link = link_.lock();
    if (!link || !link->active || !link->row || !IsActivatable() ||
        (releasing_ && (!IsMouseEnabled() || pressed_ != target_))) return;
    link->row->Invoke(index_, target_);
}

// In this SDK AttachDialog defers deletion of the previous tree. ReapObjects
// removes a name even if the index already points into the NEW skin. Preserve
// only live replacements for colliding names on that one cleanup message.
template<class Base = ui::WindowImplBase>
class SkinWindow : public Base {
    bool replaced_ = false;
    bool releasingMouse_ = false;
    // The SDK can arrange only the notification VBox. Include the sibling
    // title in that same layout pass, before either subtree is painted.
    void IncludeNotificationTitle() {
        auto content = dynamic_cast<ui::Box*>(this->GetRoot());
        if (!content || content->IsArranged()) return;
        if (content->GetCount() == 1)
            content = dynamic_cast<ui::Box*>(content->GetItemAt(0)); // stock shadow
        if (!content || content->GetCount() != 2 || content->IsArranged()) return;
        auto overlay = dynamic_cast<ui::VBox*>(content->GetItemAt(1));
        if (!overlay || !overlay->IsArranged()) return;
        auto layer = dynamic_cast<ui::Box*>(content->GetItemAt(0));
        if (!layer || !layer->GetCount()) return;
        auto column = dynamic_cast<ui::VBox*>(layer->GetItemAt(0));
        if (!column || !column->GetCount()) return;
        auto row = dynamic_cast<TitleRow*>(column->GetItemAt(0));
        if (row && !row->IsArranged()) row->Arrange();
    }
    void CancelTitlePress() {
        for (auto pressed : {this->m_pEventClick, this->m_pEventTouch, this->m_pEventPointer}) {
            if (auto light = dynamic_cast<detail::Light*>(pressed)) light->CancelPress();
            else if (auto command = dynamic_cast<Command*>(pressed)) command->SetMouseFocused(false);
        }
    }
    struct Replacement {
        ui::Control* control;
        std::weak_ptr<nbase::WeakFlag> alive;
    };
    using Entries = std::map<std::wstring, Replacement>;
    struct Pending { SkinWindow* window; Entries entries; };
    static ui::Control* CALLBACK Remember(ui::Control* old, void* data) {
        auto& pending = *static_cast<Pending*>(data);
        auto name = old->GetName();
        if (!name.empty()) {
            auto current = pending.window->FindControl(name);
            if (current && current != old)
                pending.entries.emplace(name, Replacement{current, current->GetWeakFlag()});
        }
        return nullptr;
    }
public:
    using Base::Base;
    // Call in InitWindow before Enable and the first paint. The surface belongs
    // to the window, including its native controls after light removal. Custom
    // paths, direct DC rendering and embedded child surfaces are not supported.
    bool UseLayeredBoxSurface() {
        auto& current = this->m_renderContext;
        if (!this->m_bIsLayeredWindow || !this->GetHWND() || !current ||
            current->GetWidth() || typeid(*current) != typeid(ui::RenderContext_GdiPlus))
            return false;
        auto next = std::make_unique<detail::LayeredSurface>(this->GetHWND());
        if (!next->GetDC()) return false;
        next->SetRenderTransparent(current->IsRenderTransparent());
        current = std::move(next);
        return true;
    }
    bool AttachSkin(ui::Box* next) {
        if (!next || next == this->GetRoot()) return false;
        const bool replacing = this->GetRoot() != nullptr;
        if (!this->AttachDialog(next)) return false;
        replaced_ |= replacing;
        return true;
    }
    LRESULT HandleMessage(UINT msg, WPARAM w, LPARAM l) override {
        if (msg == WM_ACTIVATE) ::InvalidateRect(this->GetHWND(), nullptr, FALSE);
        if (msg == WM_PAINT && this->m_bIsArranged) IncludeNotificationTitle();
        // The SDK releases capture synchronously inside mouse-up, before
        // dispatching the click. A bare release at any other time cancels it,
        // even if the same HWND regains capture before the next input.
        if (msg == WM_LBUTTONUP && this->m_pEventClick) {
            auto guard = this->GetWeakFlag();
            releasingMouse_ = true;
            auto result = Base::HandleMessage(msg, w, l);
            if (!guard.expired()) releasingMouse_ = false;
            return result;
        }
        if (msg == WM_CAPTURECHANGED && !l && this->m_pEventClick && !releasingMouse_) {
            if (auto light = dynamic_cast<detail::Light*>(this->m_pEventClick)) light->CancelPress();
        }
        // The host may consume the position change before WM_MOVE or WM_SIZE.
        const auto pos = msg == WM_WINDOWPOSCHANGED ? reinterpret_cast<const WINDOWPOS*>(l) : nullptr;
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        if (msg == WM_CANCELMODE || msg == WM_CLOSE || msg == WM_KILLFOCUS ||
            msg == WM_POINTERCAPTURECHANGED || (msg == WM_CAPTURECHANGED && l) ||
            msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE ||
            ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w == VK_ESCAPE) ||
            (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || (msg == WM_ACTIVATEAPP && !w) ||
            msg == WM_ENABLE || msg == WM_SHOWWINDOW || msg == WM_SIZE ||
            msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
            msg == WM_DISPLAYCHANGE || msg == compositionChanged || msg == colorizationChanged ||
            msg == WM_SYSCOLORCHANGE || msg == WM_SETTINGCHANGE ||
            (pos && ((pos->flags & stationary) != stationary || (pos->flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))))
            CancelTitlePress();
        if (msg == WM_STYLECHANGED && static_cast<int>(w) == GWL_EXSTYLE && l) {
            const auto style = reinterpret_cast<const STYLESTRUCT*>(l);
            if (((style->styleOld ^ style->styleNew) & (WS_EX_LAYOUTRTL | WS_EX_LAYERED)) &&
                this->GetRoot()) {
                // A style round trip can finish before the next layout or
                // even before mouse-up. Leave unrelated captures untouched.
                CancelTitlePress();
                this->GetRoot()->Arrange();
            }
        }
        if (msg != WM_APP + 1 || !replaced_)
            return Base::HandleMessage(msg, w, l);
        replaced_ = false;
        Pending pending{this, {}};
        for (auto old : this->m_aDelayedCleanup)
            old->FindControl(Remember, &pending, UIFIND_ALL);
        auto guard = this->GetWeakFlag();
        auto result = Base::HandleMessage(msg, w, l);
        if (!guard.expired()) {
            for (const auto& entry : pending.entries) {
                const auto& keep = entry.second;
                if (!keep.alive.expired() && keep.control->GetWindow() == this &&
                    keep.control->GetName() == entry.first)
                    this->m_mNameHash.emplace(entry.first, keep.control);
            }
        }
        return result;
    }
};

// Both native templates leave the first HBox unnamed. Resolve it from
// the current factory-created close command on every skin installation.
inline TitleRow* FindTitleRow(ui::Window* window) {
    auto close = window ? dynamic_cast<Command*>(window->FindControl(L"closebtn")) : nullptr;
    return close && close->GetWindow() == window ? dynamic_cast<TitleRow*>(close->GetParent()) : nullptr;
}

inline ui::Control* CreateControl(const std::wstring& type) {
    if (type == L"CaptionHBox") return new TitleRow;
    if (type == L"CaptionCommand") return new Command;
    if (type == L"CaptionZoomSlot") return new ZoomSlot;
    return nullptr;
}

} // namespace WindowChangerNim
