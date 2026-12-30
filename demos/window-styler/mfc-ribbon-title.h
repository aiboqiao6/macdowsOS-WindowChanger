#pragma once

#include <afxcontrolbars.h>
#include <cmath>
#include "native-caption-access.h"
#include "mfc-title-events.h"
#include "native-composed-frame.h"
#include "native-zoom-menu.h"

// For the Office-style MFC Ribbon with its application menu in the upper
// leading slot and system caption commands on the extended DWM frame.
// The application owns the Ribbon and the menu button as it does in MFC.
namespace styler::mfc {
// The caption and tab rows share a physical leading edge. MFC owns
// cell placement, including the application button and quick access bar.
inline int RibbonLeadingSpace(HWND bar) {
    return MulDiv(8, ::GetDpiForWindow(bar), 96);
}
inline void DrawRibbonLight(CDC *dc, HWND bar, CRect area, bool disabled, bool pressed, COLORREF color,
                            bool hot = false) {
    const auto role = color == RGB(255, 95, 87) ? 0u : color == RGB(255, 189, 46) ? 1u : 2u;
    PaintLight(dc->GetSafeHdc(), area, bar, role, !disabled, hot, pressed);
}

class RibbonTitle;
class ExistingRibbonTitle;
class RibbonFrame;
class RibbonMenuButton : public CMFCRibbonApplicationButton {
    friend class RibbonTitle;
    friend class ExistingRibbonTitle;
    friend class RibbonFrame;
    CSize measured_{0, 0};
    class Light : public CMFCRibbonCaptionButton {
      public:
        Light(UINT command, COLORREF ink) : CMFCRibbonCaptionButton(command), ink_(ink) {}
        bool shown{};
        mutable InitialZoomMenu initialMenu;
        CSize GetSize(CDC *dc) override {
            auto size = CMFCRibbonCaptionButton::GetSize(dc);
            if (m_pRibbonBar && m_pRibbonBar->GetSafeHwnd())
                size.cx = win32_mdi::LampWidth(::GetDpiForWindow(m_pRibbonBar->GetSafeHwnd()));
            return size;
        }
        void Attach(CMFCRibbonBar *bar) {
            SetParentRibbonBar(bar);
        }
        void Cancel() {
            m_bIsPressed = m_bIsHighlighted = FALSE;
        }
        bool Enabled() const {
            auto *frame = m_pRibbonBar ? m_pRibbonBar->GetParent() : nullptr;
            if (!frame || !frame->IsWindowEnabled() || !m_pRibbonBar->IsWindowEnabled() ||
                !m_pRibbonBar->IsWindowVisible() || frame->IsIconic())
                return false;
            const auto window = frame->GetSafeHwnd();
            const auto command = GetID() == SC_MAXIMIZE || GetID() == SC_RESTORE
                               ? (frame->IsZoomed() ? SC_RESTORE : SC_MAXIMIZE) : GetID();
            const auto style = frame->GetStyle();
            if (!shown || !(style & WS_SYSMENU))
                return false;
            if (command == SC_CLOSE && (::GetClassLongW(window, GCL_STYLE) & CS_NOCLOSE))
                return false;
            if (command == SC_MINIMIZE && !(style & WS_MINIMIZEBOX))
                return false;
            if ((command == SC_MAXIMIZE || command == SC_RESTORE) &&
                !(style & WS_MAXIMIZEBOX))
                return false;
            return initialMenu.Enabled(window, command);
        }
        void OnLButtonDown(CPoint) override {
            armed = Enabled();
        }
        void OnLButtonUp(CPoint point) override {
            const bool accept = armed && Enabled() && !GetRect().IsRectEmpty();
            armed = false;
            if (accept) {
                if (GetID() == SC_MAXIMIZE || GetID() == SC_RESTORE)
                    SetID(m_pRibbonBar->GetParent()->IsZoomed() ? SC_RESTORE : SC_MAXIMIZE);
                CMFCRibbonCaptionButton::OnLButtonUp(point);
            }
        }
        void Reset() {
            armed = false;
            Cancel();
        }
        void OnDraw(CDC *dc) override {
            DrawRibbonLight(dc, m_pRibbonBar ? m_pRibbonBar->GetSafeHwnd() : nullptr, GetRect(), !Enabled(),
                            IsPressed(), ink_, IsHighlighted());
        }

      private:
        bool armed{};
        const COLORREF ink_;
    } lights_[3]{{SC_CLOSE, RGB(255, 95, 87)}, {SC_MINIMIZE, RGB(255, 189, 46)}, {SC_MAXIMIZE, RGB(40, 200, 64)}};
    bool active_{}, mirrored_{};
    int leadingSpace_{};
    int Measure(CMFCRibbonBar &bar, HWND frame, CDC &dc) {
        const auto style = ::GetWindowLongW(frame, GWL_STYLE);
        lights_[0].shown = true;
        lights_[1].shown = (style & WS_MINIMIZEBOX) != 0;
        lights_[2].shown = (style & WS_MAXIMIZEBOX) != 0;
        lights_[2].SetID(::IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE);
        mirrored_ = (bar.GetExStyle() & WS_EX_LAYOUTRTL) != 0;
        leadingSpace_ = RibbonLeadingSpace(bar.GetSafeHwnd());
        int width = leadingSpace_;
        for (auto &light : lights_) {
            light.Attach(&bar);
            if (light.shown)
                width += light.GetSize(&dc).cx;
            else
                light.SetRect(CRect(0, 0, 0, 0));
        }
        return width;
    }
    Light *Pick(CPoint input, CRect system) {
        if (mirrored_) {
            if (!system.PtInRect(input))
                return nullptr;
            // Convert incoming input only. Layout stays entirely with MFC.
            CClientDC dc(GetParentRibbonBar());
            dc.LPtoDP(&input);
        }
        for (auto &light : lights_)
            if (light.shown && light.GetRect().PtInRect(input))
                return &light;
        return nullptr;
    }

  protected:
    CSize GetSize(CDC *dc) override {
        return measured_.cx ? measured_ : CMFCRibbonApplicationButton::GetSize(dc);
    }
    void OnDraw(CDC *dc) override {
        CMFCRibbonApplicationButton::OnDraw(dc);
        DrawLights(dc);
    }
    void DrawLights(CDC *dc) {
        if (!active_)
            return;
        // MFC reserves the system-button area on the physical left of an
        // RTL Ribbon. Only the command row paints in physical reading order.
        const auto layout = mirrored_ ? dc->GetLayout() : 0;
        if (mirrored_)
            dc->SetLayout(LAYOUT_LTR);
        for (auto &light : lights_)
            if (light.shown)
                light.OnDraw(dc);
        if (mirrored_)
            dc->SetLayout(layout);
    }

  public:
    using CMFCRibbonApplicationButton::CMFCRibbonApplicationButton;
    RibbonMenuButton() = default;
};

// An active press also ends on a nonactivating move. Z-order alone
// does not change the target. Forward all keyboard messages to MFC.
inline bool RibbonInputCancelled(UINT msg, WPARAM w, LPARAM l) {
    return TitleEscape(msg, w) || TitleFrameChanged(msg, l) || msg == WM_SHOWWINDOW ||
           (msg == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW));
}

// Both host-created and existing Ribbon windows use the same frame handoff.
class RibbonFrame {
  protected:
    HWND parent_{};
    RibbonMenuButton *button_{};
    ComposedCaptionFrame frame_;
    SystemZoomMenu zoomMenu_;
    bool requested_{}, changing_{};
    virtual bool HasTitleLight() const = 0;
    virtual void Cancel() = 0;
    virtual void RecalcLayout() = 0;

    bool Watch(HWND hwnd, RibbonMenuButton &button) {
        if (parent_ && parent_ != hwnd)
            return false;
        if (!::SetWindowSubclass(hwnd, FrameProc, UINT_PTR(this), DWORD_PTR(this)))
            return false;
        // Capture once per attachment, not during transient layout withdrawals.
        if (!parent_ || button_ != &button)
            button.lights_[2].initialMenu.Capture(hwnd);
        parent_ = hwnd;
        return true;
    }
    static LRESULT CALLBACK FrameProc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto &self = *reinterpret_cast<RibbonFrame *>(data);
        if (msg == WM_NCDESTROY) {
            ::RemoveWindowSubclass(h, FrameProc, id);
            self.parent_ = nullptr;
            self.frame_.border.Forget(h);
            self.frame_ = {};
            self.requested_ = false;
        } else if (!self.changing_ && self.HasTitleLight()) {
            if (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP)
                self.zoomMenu_.Observe(h, msg, w);
            if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l)
                return NativeCaptionFrame::AfterStyle(h, w, l, FrameProc, id, data,
                                                      [&self](STYLESTRUCT &next) { self.frame_.GuardRefresh(next); });
            if (msg == WM_GETMINMAXINFO && l)
                return self.frame_.AfterLimits(h, w, l, FrameProc, id, data);
            if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR) {
                winrt::com_ptr<IAccessible> leaf;
                if (const auto result = styler::HiddenCaption::Reply(w, leaf))
                    return result;
            }
            if (msg == WM_ENABLE || msg == WM_CANCELMODE || msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE ||
                (msg == WM_ACTIVATEAPP && !w) || RibbonInputCancelled(msg, w, l) || msg == WM_DPICHANGED ||
                TitleAppearanceChanged(msg, w) || (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
                (msg == WM_SIZE && w == SIZE_MINIMIZED))
                self.Cancel();
        }
        DWORD_PTR live{};
        const auto reply = self.frame_.Route(
            h, msg, w, l, [&] { return ::DefSubclassProc(h, msg, w, l); },
            [&] { return ::GetWindowSubclass(h, FrameProc, id, &live) && live == data; });
        if ((msg == WM_STYLECHANGED || msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
             msg == WM_DWMCOMPOSITIONCHANGED || msg == WM_EXITMENULOOP || msg == WM_ENABLE ||
             (msg == WM_SIZE && w != SIZE_MINIMIZED)) &&
            ::GetWindowSubclass(h, FrameProc, id, &live) && live == data && !self.changing_ && self.requested_) {
            if (msg != WM_SIZE || (self.button_->lights_[2].GetID() == SC_RESTORE) != !!::IsZoomed(h))
                self.RecalcLayout();
        }
        return reply;
    }
    void Unwatch() {
        if (parent_)
            ::RemoveWindowSubclass(parent_, FrameProc, UINT_PTR(this));
        parent_ = nullptr;
        requested_ = false;
    }
    void SystemClose(bool retire) {
        if (changing_ || frame_.retiredDialogFrame == retire || !parent_)
            return;
        changing_ = true;
        if (!retire)
            zoomMenu_ = {};
        if (retire) {
            if (!frame_.RetireProxy(parent_))
                frame_.Restore(parent_);
        } else
            frame_.Restore(parent_);
        ::SetWindowPos(parent_, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        changing_ = false;
    }
};

class RibbonTitle : public CMFCRibbonBar, private RibbonFrame {
    friend class ExistingRibbonTitle;

    // Use MFC's row layout. Both elements already have an owner; the
    // temporary layout must not destroy them or change menu ownership.
    struct Row : CMFCRibbonButtonsGroup {
        ~Row() override {
            m_arButtons.RemoveAll();
        }
        void Arrange(CDC *dc, CRect slot, RibbonMenuButton &menu, bool includeMenu) {
            // This group paints in physical order even on mirrored ribbons.
            slot.DeflateRect(menu.leadingSpace_, 0, 0, 0);
            SetRect(slot);
            for (auto &light : menu.lights_)
                if (light.shown)
                    m_arButtons.Add(&light);
            if (includeMenu)
                m_arButtons.Add(&menu);
            OnAfterChangeRect(dc);
            m_arButtons.RemoveAll();
        }
    } row_;
    bool reflow_{}, pending_{};
    CSize natural_{0, 0};
    int commandWidth_{};

    bool Eligible() const {
        if (!requested_ || !parent_ || m_pMainButton != button_ || !button_ || !IsReplaceFrameCaption() ||
            IsWindows7Look() || (m_dwHideFlags & AFX_RIBBONBAR_HIDE_ALL) || !(GetStyle() & WS_VISIBLE) ||
            !GetGlobalData()->IsDwmCompositionEnabled())
            return false;
        const auto style = ::GetWindowLongW(parent_, GWL_STYLE);
        return !(style & WS_CHILD) && (style & (WS_SYSMENU | WS_BORDER)) == (WS_SYSMENU | WS_BORDER) &&
               ((style & WS_DLGFRAME) || frame_.retiredDialogFrame) &&
               !(::GetWindowLongW(parent_, GWL_EXSTYLE) & WS_EX_CONTEXTHELP);
    }
    void Cancel() override {
        if (!button_)
            return;
        bool captured = false;
        for (auto &light : button_->lights_) {
            if (m_pPressed == &light) {
                m_pPressed = nullptr;
                captured = GetSafeHwnd() && ::GetCapture() == GetSafeHwnd();
            }
            if (m_pHighlighted == &light)
                m_pHighlighted = nullptr;
            light.Reset();
        }
        if (captured)
            ::ReleaseCapture();
    }
    void Arrange(CDC *dc) {
        if (!pending_)
            return;
        pending_ = false;
        if (!Eligible() || button_->GetRect().IsRectEmpty() || m_rectCaption.IsRectEmpty()) {
            Withdraw();
            return;
        }
        const auto cell = button_->GetRect();
        if (button_->mirrored_) {
            // No menu displacement in RTL. Reuse the space already reserved
            // by MFC for the retired system buttons.
            CRect overlap;
            if (m_rectSysButtons.Width() < commandWidth_ || overlap.IntersectRect(m_rectSysButtons, cell) ||
                (IsQuickAccessToolbarOnTop() &&
                 overlap.IntersectRect(m_rectSysButtons, GetQuickAccessToolbarLocation()))) {
                Withdraw();
                return;
            }
        } else {
            const auto scale = GetGlobalData()->GetRibbonImageScale();
            button_->measured_ = CSize(int(natural_.cx * scale + .5), int(natural_.cy * scale + .5));
            row_.Arrange(dc, cell, *button_, true);
            button_->measured_ = CSize(0, 0);
        }
        // The menu spans caption and tabs. Keep the command's own height
        // constrained to the original caption band by the same MFC layout.
        row_.Arrange(dc, m_rectCaption, *button_, false);
        bool fits = !button_->GetRect().IsRectEmpty();
        for (auto &light : button_->lights_)
            if (light.shown && light.GetRect().IsRectEmpty())
                fits = false;
        if (!fits) {
            button_->SetRect(cell);
            Withdraw();
            return;
        }
        button_->active_ = true;
        SystemClose(true);
        if (!frame_.retiredDialogFrame) {
            button_->SetRect(cell);
            Withdraw();
        }
    }
    void Withdraw() {
        Cancel();
        if (button_)
            button_->active_ = false;
        SystemClose(false);
    }

  protected:
    void OnFillBackground(CDC *dc, CRect client) override {
        // RecalcLayout can synchronously repaint before it returns.
        Arrange(dc);
        CMFCRibbonBar::OnFillBackground(dc, client);
    }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        if (msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED || msg == WM_ENABLE || TitleAppearanceChanged(msg, w) ||
            RibbonInputCancelled(msg, w, l))
            Cancel();
        if (msg == WM_DESTROY) {
            requested_ = false;
            Withdraw();
            Unwatch();
            button_ = nullptr;
        }
        auto result = CMFCRibbonBar::WindowProc(msg, w, l);
        if (HasTitleLight() && button_->mirrored_ &&
            (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE))
            InvalidateRect(m_rectSysButtons, FALSE);
        if (requested_ && (msg == WM_STYLECHANGED || msg == WM_THEMECHANGED || msg == WM_SHOWWINDOW))
            RecalcLayout();
        return result;
    }

  public:
    void SetTitleLights(RibbonMenuButton &button, bool enable) {
        if (!GetSafeHwnd() || (enable && m_pMainButton != &button))
            return;
        if (button_ && button_ != &button)
            Withdraw();
        auto hwnd = ::GetParent(GetSafeHwnd());
        if (enable && !Watch(hwnd, button))
            return;
        button_ = &button;
        parent_ = hwnd;
        requested_ = enable;
        RecalcLayout();
        if (!enable) {
            Unwatch();
            button_ = nullptr;
        }
    }
    bool HasTitleLight() const override {
        return button_ && button_ == m_pMainButton && button_->active_ && frame_.retiredDialogFrame;
    }
    CMFCRibbonBaseElement *HitTest(CPoint point, BOOL category = FALSE, BOOL caption = FALSE) override {
        if (HasTitleLight())
            if (auto *hit = button_->Pick(point, m_rectSysButtons))
                return hit;
        return CMFCRibbonBar::HitTest(point, category, caption);
    }
    void RecalcLayout() override {
        if (reflow_ || changing_)
            return;
        reflow_ = true;
        Cancel();
        natural_ = m_sizeMainButton;
        pending_ = Eligible();
        if (pending_) {
            CClientDC dc(this);
            commandWidth_ = button_->Measure(*this, parent_, dc);
            // Reserve intrinsic width only. MFC allocates all rectangles.
            if (!button_->mirrored_)
                m_sizeMainButton.cx += int(ceil(commandWidth_ / GetGlobalData()->GetRibbonImageScale()));
        } else
            Withdraw();
        CMFCRibbonBar::RecalcLayout();
        m_sizeMainButton = natural_;
        if (pending_) {
            CClientDC dc(this);
            Arrange(&dc);
        }
        reflow_ = false;
    }
};
} // namespace styler::mfc
