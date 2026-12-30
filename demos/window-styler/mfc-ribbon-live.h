#pragma once
#include "mfc-ribbon-document.h"

// Existing, standard shared-MFC Ribbon instances. The host owns this object
// on the frame's UI thread. The menu must be the stock application button.
namespace styler::mfc {
class ExistingRibbonTitle final : private RibbonFrame {
    // Use the SDK declarations of the protected layout properties.
    // Neither the frame nor the Ribbon is recast to a derived C++ object.
    struct Layout : CMFCRibbonBar {
        static CSize MenuSize(CMFCRibbonBar &bar) {
            return bar.*&Layout::m_sizeMainButton;
        }
        static CRect Caption(CMFCRibbonBar &bar) {
            return bar.*&Layout::m_rectCaption;
        }
        static CRect System(CMFCRibbonBar &bar) {
            return bar.*&Layout::m_rectSysButtons;
        }
    };
    struct PaintMenu final : RibbonMenuButton {
        CMFCRibbonApplicationButton *original{};
        BOOL IsHighlighted() const override {
            return original->IsHighlighted();
        }
        BOOL IsFocused() const override {
            return original->IsFocused();
        }
        BOOL IsPressed() const override {
            return original->IsPressed();
        }
        BOOL IsDroppedDown() const override {
            return original->IsDroppedDown();
        }
        BOOL IsDisabled() const override {
            return original->IsDisabled();
        }
        void OnDraw(CDC *dc) override {
            static_cast<CMFCRibbonBaseElement *>(original)->OnDraw(dc);
            DrawLights(dc);
        }
    } paint_;
    RibbonTitle::Row row_;
    RibbonDocumentRow documents_;
    CMFCRibbonBar *bar_{};
    HWND hwnd_{};
    CSize natural_{0, 0}, reserved_{0, 0};
    CRect menu_{0, 0, 0, 0}, band_{0, 0, 0, 0};
    bool allocated_{}, painting_{}, arranging_{}, releasing_{};
    int commandWidth_{};
    RibbonMenuButton::Light *armed_{};

    bool Original() const {
        return bar_ && paint_.original && bar_->GetApplicationButton() == paint_.original;
    }
    bool Eligible() const {
        if (!requested_ || !Original() || !parent_ || !bar_->IsReplaceFrameCaption() || bar_->IsWindows7Look() ||
            !bar_->IsTransparentCaption() || !bar_->GetMainCategory() ||
            (bar_->GetHideFlags() & AFX_RIBBONBAR_HIDE_ALL) || !(bar_->GetStyle() & WS_VISIBLE) ||
            (::GetWindowLongW(parent_, GWL_EXSTYLE) & WS_EX_CONTEXTHELP))
            return false;
        const DWORD style = ::GetWindowLongW(parent_, GWL_STYLE);
        return !(style & WS_CHILD) && (style & (WS_BORDER | WS_SYSMENU)) == (WS_BORDER | WS_SYSMENU) &&
               ((style & WS_DLGFRAME) || frame_.retiredDialogFrame);
    }
    void Cancel() override {
        documents_.Cancel();
        const bool captured = armed_ && ::GetCapture() == hwnd_;
        armed_ = nullptr;
        for (auto &light : paint_.lights_)
            light.Reset();
        if (captured)
            ::ReleaseCapture();
    }
    void Restore(bool layout) {
        documents_.Restore(*bar_);
        Cancel();
        paint_.active_ = false;
        SystemClose(false);
        if (!allocated_)
            return;
        allocated_ = false;
        if (Original() && Layout::MenuSize(*bar_) == reserved_) {
            bar_->SetApplicationButton(paint_.original, natural_);
            if (layout)
                bar_->RecalcLayout();
        }
    }
    bool Arrange() {
        if (!allocated_ || !Eligible() || Layout::MenuSize(*bar_) != reserved_)
            return false;
        auto cell = paint_.original->GetRect();
        const auto caption = Layout::Caption(*bar_);
        if (cell.IsRectEmpty() || caption.IsRectEmpty())
            return false;
        if (paint_.active_ && cell == menu_ && caption == band_)
            return true;
        Cancel();
        CClientDC dc(bar_);
        auto qat = bar_->GetQuickAccessToolbarLocation();
        if (paint_.mirrored_) {
            auto system = Layout::System(*bar_);
            CRect overlap;
            if (system.Width() < commandWidth_ || overlap.IntersectRect(system, cell) ||
                (bar_->IsQuickAccessToolbarOnTop() && overlap.IntersectRect(system, qat)))
                return false;
            paint_.SetRect(cell);
        } else if (!paint_.active_ || cell != menu_) {
            paint_.measured_ = CSize(int(natural_.cx * GetGlobalData()->GetRibbonImageScale() + .5), cell.Height());
            row_.Arrange(&dc, cell, paint_, true);
            paint_.measured_ = CSize(0, 0);
        }
        row_.Arrange(&dc, caption, paint_, false);
        auto slot = paint_.GetRect();
        // MFC lays out the lower toolbar against the bottom of the client,
        // which may still be provisional at first show. It consumes no
        // caption width. Only compare siblings in the upper row.
        if (slot.IsRectEmpty() || (bar_->IsQuickAccessToolbarOnTop() && !qat.IsRectEmpty() && slot.right > qat.left))
            return false;
        for (auto &light : paint_.lights_) {
            if (!light.shown)
                continue;
            auto rect = light.GetRect();
            if (rect.IsRectEmpty() || (!paint_.mirrored_ && rect.right > slot.left))
                return false;
        }
        menu_ = slot;
        band_ = caption;
        paint_.original->SetRect(menu_);
        paint_.active_ = true;
        SystemClose(true);
        return frame_.retiredDialogFrame;
    }
    void RecalcLayout() override {
        if (!bar_ || arranging_ || painting_ || changing_)
            return;
        arranging_ = true;
        Cancel();
        if (!Original()) {
            // A theme can replace just the application button. Its predecessor
            // may have been freed, so never dereference or reinstall it.
            auto *current = bar_->GetApplicationButton();
            paint_.original = current && current->GetRuntimeClass() == RUNTIME_CLASS(CMFCRibbonApplicationButton) &&
                                      current->GetParentRibbonBar() == bar_
                                  ? current
                                  : nullptr;
            allocated_ = paint_.active_ = false;
        }
        if (!Eligible())
            Restore(true);
        else {
            const auto current = Layout::MenuSize(*bar_);
            if (!allocated_ || current != reserved_)
                natural_ = current;
            if (natural_.cx > 0 && natural_.cy > 0) {
                CClientDC dc(bar_);
                reserved_ = natural_;
                commandWidth_ = paint_.Measure(*bar_, parent_, dc);
                band_.SetRectEmpty();
                if (!paint_.mirrored_)
                    reserved_.cx += int(ceil(commandWidth_ / GetGlobalData()->GetRibbonImageScale()));
                if (!allocated_ || current != reserved_) {
                    allocated_ = true;
                    bar_->SetApplicationButton(paint_.original, reserved_);
                    bar_->RecalcLayout();
                }
            }
            if (!Arrange())
                Restore(true);
        }
        arranging_ = false;
    }
    LRESULT Paint(HWND h, UINT msg, WPARAM w, LPARAM l) {
        if (!arranging_ && (!Eligible() || !allocated_ || Layout::MenuSize(*bar_) != reserved_ ||
                            paint_.mirrored_ != !!(bar_->GetExStyle() & WS_EX_LAYOUTRTL)))
            RecalcLayout();
        if (!Arrange()) {
            if (!arranging_ && allocated_)
                Restore(true);
            return ::DefSubclassProc(h, msg, w, l);
        }
        if (!documents_.Arrange(*bar_, band_, menu_, paint_.mirrored_))
            documents_.Restore(*bar_);
        // Draw the original application button and the lamp in MFC's own
        // buffered paint pass. Menu commands, the main category and all
        // input outside the allocated lamp still see the original object.
        painting_ = true;
        bar_->SetApplicationButton(&paint_, reserved_);
        auto result = ::DefSubclassProc(h, msg, w, l);
        if (bar_ && bar_->GetApplicationButton() == &paint_)
            bar_->SetApplicationButton(paint_.original, reserved_);
        painting_ = false;
        return result;
    }
    static LRESULT CALLBACK RibbonProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto &self = *reinterpret_cast<ExistingRibbonTitle *>(data);
        if (msg == WM_DESTROY || msg == WM_NCDESTROY) {
            self.Detach(false);
            return ::DefSubclassProc(h, msg, w, l);
        }
        if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && !self.painting_ && self.requested_)
            return self.Paint(h, msg, w, l);
        if (msg == WM_ENABLE || msg == WM_CANCELMODE || (msg == WM_CAPTURECHANGED && (!self.releasing_ || l)) ||
            msg == WM_SIZE || TitleAppearanceChanged(msg, w) || msg == WM_STYLECHANGED ||
            RibbonInputCancelled(msg, w, l) || msg == WM_DPICHANGED || msg == WM_KILLFOCUS)
            self.Cancel();
        if (self.releasing_ && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP))
            return 0;
        if (msg == WM_LBUTTONUP && (self.armed_ || self.documents_.Pressed())) {
            // Keep the document watcher and the frame press live through
            // WM_CAPTURECHANGED. A nested modal loop can replace either
            // target, destroy the row, or cancel a still-visible command.
            self.releasing_ = true;
            const bool released = ::GetCapture() == h && ::ReleaseCapture();
            DWORD_PTR live{};
            if (!::GetWindowSubclass(h, RibbonProc, id, &live) || live != data)
                return 0;
            self.releasing_ = false;
            if (!released || ::GetCapture() || self.painting_ || !self.HasTitleLight() ||
                (!self.armed_ && !self.documents_.Pressed())) {
                self.Cancel();
                return 0;
            }
        }
        if ((msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP) &&
            !self.armed_ && !self.painting_ && self.HasTitleLight() && self.documents_.Input(h, msg, CPoint(l)))
            return 0;
        if (self.HasTitleLight() && !self.painting_ &&
            (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP)) {
            auto *hit = self.paint_.Pick(CPoint(l), Layout::System(*self.bar_));
            if (msg == WM_LBUTTONUP && self.armed_) {
                const UINT command = hit && hit == self.armed_ && hit->Enabled() ? hit->GetID() : 0;
                self.Cancel();
                if (command && self.HasTitleLight())
                    ::PostMessageW(self.parent_, WM_SYSCOMMAND, command, 0);
                return 0;
            }
            if (hit && msg != WM_LBUTTONUP) {
                if (msg == WM_LBUTTONDOWN && hit->Enabled() && !::GetCapture()) {
                    ::SetCapture(h);
                    if (::GetCapture() == h)
                        self.armed_ = hit;
                }
                return 0;
            }
        }
        const auto result = ::DefSubclassProc(h, msg, w, l);
        DWORD_PTR current{};
        if ((msg == WM_STYLECHANGED || msg == WM_THEMECHANGED || msg == WM_SHOWWINDOW || msg == WM_DPICHANGED) &&
            ::GetWindowSubclass(h, RibbonProc, id, &current) && current == data)
            self.RecalcLayout();
        return result;
    }
    void Detach(bool layout) {
        if (!bar_)
            return;
        requested_ = false;
        ::RemoveWindowSubclass(hwnd_, RibbonProc, UINT_PTR(this));
        if (bar_->GetApplicationButton() == &paint_)
            bar_->SetApplicationButton(paint_.original, reserved_);
        Restore(layout);
        Unwatch();
        paint_.original = nullptr;
        button_ = nullptr;
        hwnd_ = nullptr;
        bar_ = nullptr;
    }

  public:
    ExistingRibbonTitle() = default;
    ExistingRibbonTitle(const ExistingRibbonTitle &) = delete;
    ExistingRibbonTitle &operator=(const ExistingRibbonTitle &) = delete;
    ~ExistingRibbonTitle() {
        Detach();
    }
    bool Attach(CMFCRibbonBar &bar) {
        HWND h = bar.GetSafeHwnd();
        HWND frame = ::GetParent(h);
        if (bar_ || !frame || ::GetWindowThreadProcessId(h, nullptr) != ::GetCurrentThreadId() ||
            CWnd::FromHandlePermanent(h) != &bar || bar.GetRuntimeClass() != RUNTIME_CLASS(CMFCRibbonBar))
            return false;
        auto *button = bar.GetApplicationButton();
        if (!button || button->GetRuntimeClass() != RUNTIME_CLASS(CMFCRibbonApplicationButton) ||
            button->GetRect().IsRectEmpty() || !Watch(frame, paint_))
            return false;
        if (!::SetWindowSubclass(h, RibbonProc, UINT_PTR(this), DWORD_PTR(this))) {
            Unwatch();
            return false;
        }
        hwnd_ = h;
        bar_ = &bar;
        paint_.original = button;
        button_ = &paint_;
        paint_.SetParentRibbonBar(&bar);
        requested_ = true;
        RecalcLayout();
        if (!HasTitleLight()) {
            Detach();
            return false;
        }
        return true;
    }
    void Detach() {
        Detach(true);
    }
    bool HasTitleLight() const override {
        return (Original() || (painting_ && bar_ && bar_->GetApplicationButton() == &paint_)) && paint_.active_ &&
               frame_.retiredDialogFrame;
    }
    CRect CloseSlot() const {
        return HasTitleLight() ? paint_.lights_[0].GetRect() : CRect(0, 0, 0, 0);
    }
    int RowWidth() const {
        return HasTitleLight() ? commandWidth_ : 0;
    }
    bool DiagnosticPoint(unsigned index, CPoint &point) const {
        if (!HasTitleLight() || index >= 3 || !paint_.lights_[index].shown)
            return false;
        point = paint_.lights_[index].GetRect().CenterPoint();
        if (paint_.mirrored_) {
            // The row already uses physical pixels. GDI mirrors pixel indices
            // while USER32 maps rectangle edges, so mixing them adds a pixel.
            CRect client;
            if (!::GetClientRect(hwnd_, &client) || client.IsRectEmpty())
                return false;
            CPoint origin(client.right, client.top);
            if (!::ClientToScreen(hwnd_, &origin))
                return false;
            point += origin;
            return true;
        }
        return ::ClientToScreen(hwnd_, &point) != FALSE;
    }
};
} // namespace styler::mfc
