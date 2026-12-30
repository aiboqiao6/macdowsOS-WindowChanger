#pragma once

// Include after the host's MFC precompiled header. Link against the host's MFC.
#include <afxcontrolbars.h>
#include "mfc-title-events.h"

namespace styler::mfc {
namespace detail {

// Keep MFC's command, focus, tooltip slot and hit rectangle. Pin and dock menu
// also have HT*BUTTON codes but do not represent window state commands.
class CloseLight final : public CMFCCaptionButton {
    HWND owner_;

  public:
    CloseLight(UINT hit, HWND owner) : CMFCCaptionButton(hit), owner_(owner) {}

    void OnDraw(CDC *dc, BOOL, BOOL, BOOL, BOOL disabled) override {
        if (m_bHidden)
            return;
        PaintLight(dc->GetSafeHdc(), GetRect(), owner_, 0, !disabled && m_bEnabled, m_bFocused, m_bPushed);
    }
};

// A stock MFC button is owned by exactly one slot. Publish the new one
// first. Undo uses the same stock constructor and current command state.
template <class Publish>
void exchange(HWND owner, CMFCCaptionButton *original, bool enabled, bool rtl, Publish publish) {
    CMFCCaptionButton *next = enabled ? static_cast<CMFCCaptionButton *>(new CloseLight(original->GetHit(), owner))
                                      : new CMFCCaptionButton(original->GetHit());
    next->m_bLeftAlign = enabled && !rtl;
    next->m_bEnabled = original->m_bEnabled;
    next->m_bHidden = original->m_bHidden;
    next->SetMiniFrameButton(original->IsMiniFrameButton());
    publish(next);
    original->m_bEnabled = FALSE;
    original->m_bHidden = TRUE;
    delete original;
}

struct FrameOptions {
    virtual void SetTitleLights(bool enabled) = 0;
    virtual void RefreshClosePolicy() = 0;
    virtual void TabSelectionChanged() {}
};

inline bool refresh(UINT message) {
    return message == WM_SHOWWINDOW || message == WM_ENABLE || message == WM_STYLECHANGED ||
           message == WM_THEMECHANGED || message == WM_DPICHANGED || message == WM_SETTINGCHANGE ||
           message == WM_NCCALCSIZE || message == WM_CANCELMODE;
}
} // namespace detail

// The stock docked pane walks this array front to back during WM_NCCALCSIZE.
template <class Base = CDockablePane> class DockablePane : public Base {
  public:
    void SetTitleLights(bool enabled) {
        if (lights_ == enabled)
            return;
        lights_ = enabled;
        if (!this->GetSafeHwnd())
            return;
        cancelClose();
        updateSlot();
        if (auto *frame = floating())
            frame->SetTitleLights(enabled);
        else
            relayout();
    }

    int HitTest(CPoint point, BOOL caption = FALSE) override {
        const int hit = Base::HitTest(point, caption);
        if (!lights_ || caption || hit == HTNOWHERE || !(this->GetExStyle() & WS_EX_LAYOUTRTL))
            return hit;
        // In a mirrored window MFC's ordinary hit test and its hover tracker
        // disagree. Use the same native button lookup that arms a mouse press.
        if (auto *target = this->FindButton(point))
            return target->GetHit();
        return this->FindButtonByHit(hit) ? HTCLIENT : hit;
    }

    void SetControlBarStyle(DWORD style) override {
        const bool allowed = this->CanBeClosed() != FALSE;
        Base::SetControlBarStyle(style);
        if (!this->GetSafeHwnd() || allowed == (this->CanBeClosed() != FALSE))
            return;
        cancelClose();
        // SetCaptionButtons consults the embedded pane even in a shared
        // miniframe. Its own gripper may simultaneously have a close slot.
        auto *parent = this->GetParentMiniFrame();
        if (parent && parent->GetPane() == this) {
            if (auto *frame = dynamic_cast<detail::FrameOptions *>(parent)) {
                const bool shared = parent->GetPaneCount() > 1;
                frame->RefreshClosePolicy();
                if (!shared)
                    return;
            }
        }
        relayout();
    }

    CPaneFrameWnd *CreateDefaultMiniframe(CRect initial) override {
        auto *frame = Base::CreateDefaultMiniframe(initial);
        if (auto *options = dynamic_cast<detail::FrameOptions *>(frame))
            options->SetTitleLights(lights_);
        return frame;
    }

  private:
    bool lights_ = true;

    detail::FrameOptions *floating() const {
        auto *frame = this->GetParentMiniFrame(TRUE);
        return frame && frame->GetPaneCount() == 1 && frame->GetPane() == this
                   ? dynamic_cast<detail::FrameOptions *>(frame)
                   : nullptr;
    }

    void cancelClose() {
        if (this->m_nHit == AFX_HTCLOSE || this->m_nHot == AFX_HTCLOSE)
            this->StopCaptionButtonsTracking();
    }

    void relayout() {
        this->SetWindowPos(nullptr, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    void updateSlot() {
        if (this->m_arrButtons.IsEmpty())
            return;
        auto *original = this->m_arrButtons[0];
        if (!original || original->GetHit() != AFX_HTCLOSE)
            return;
        detail::exchange(this->GetSafeHwnd(), original, lights_, this->GetExStyle() & WS_EX_LAYOUTRTL,
                         [this](CMFCCaptionButton *next) { this->m_arrButtons.SetAt(0, next); });
    }

  protected:
    bool TitleLightsEnabled() const {
        return lights_;
    }
    void SetCaptionButtons() override {
        if (this->m_nHit != HTNOWHERE || this->m_nHot != HTNOWHERE)
            this->StopCaptionButtonsTracking();
        Base::SetCaptionButtons();
        if (lights_)
            updateSlot();
    }

    LRESULT WindowProc(UINT message, WPARAM w, LPARAM l) override {
        if (!lights_)
            return Base::WindowProc(message, w, l);
        if (detail::refresh(message))
            cancelClose();

        if (message == WM_NCCALCSIZE && !this->m_arrButtons.IsEmpty()) {
            // MFC's left overflow pass can unhide a non-closable command.
            // Let its ordinary hidden-button path run when close is disallowed.
            auto *first = this->m_arrButtons[0];
            if (first && first->GetHit() == AFX_HTCLOSE)
                first->m_bLeftAlign = this->CanBeClosed() && !(this->GetExStyle() & WS_EX_LAYOUTRTL);
        }
        if ((message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) &&
            (this->m_nHot == AFX_HTCLOSE || this->m_nHit == AFX_HTCLOSE)) {
            auto *close = this->FindButtonByHit(AFX_HTCLOSE);
            if (!close || !close->m_bEnabled || close->m_bHidden || !this->CanBeClosed()) {
                this->StopCaptionButtonsTracking();
                return 0;
            }
        }
        return Base::WindowProc(message, w, l);
    }
};

// The stock tasks pane overwrites SetMiniFrameRTC on every float. Keep
// the host factory only if it supplies MFC's required frame type.
class TasksPane : public DockablePane<CMFCTasksPane> {
  public:
    CPaneFrameWnd *CreateDefaultMiniframe(CRect initial) override {
        const auto *expected =
            (GetStyle() & CBRS_FLOAT_MULTI) ? RUNTIME_CLASS(CMultiPaneFrameWnd) : RUNTIME_CLASS(CMFCTasksPaneFrameWnd);
        if (!m_pMiniFrameRTC || !m_pMiniFrameRTC->IsDerivedFrom(expected))
            return DockablePane<CMFCTasksPane>::CreateDefaultMiniframe(initial);
        auto *frame = CPane::CreateDefaultMiniframe(initial);
        if (auto *options = dynamic_cast<detail::FrameOptions *>(frame))
            options->SetTitleLights(TitleLightsEnabled());
        return frame;
    }
};

// CTabbedPane routes one caption close to the active page. Both the frame's
// approval and its per-page notification can synchronously change that page.
class TabbedPane : public DockablePane<CTabbedPane> {
    using Parent = DockablePane<CTabbedPane>;
    struct Target {
        CMFCBaseTabCtrl *tabs{};
        CWnd *page{};
        HWND window{};
    } pressed_;
    bool releasing_ = false, hidingLast_ = false;

    bool current() const {
        if (!pressed_.window || pressed_.tabs != m_pTabWnd || !TitleLightsEnabled() || !CanBeClosed() ||
            CWnd::FromHandlePermanent(pressed_.window) != pressed_.page)
            return false;
        int index = m_pTabWnd->GetActiveTab();
        return index >= 0 && index < m_pTabWnd->GetTabsNum() && m_pTabWnd->IsTabVisible(index) &&
               m_pTabWnd->GetTabWnd(index) == pressed_.page;
    }

  protected:
    LRESULT WindowProc(UINT message, WPARAM w, LPARAM l) override {
        if (message == AFX_WM_CHANGE_ACTIVE_TAB) {
            if (auto *frame = dynamic_cast<detail::FrameOptions *>(GetParentMiniFrame()))
                frame->TabSelectionChanged();
        }
        if (message == AFX_WM_CHANGE_ACTIVE_TAB || message == WM_ENABLE ||
            (message == WM_SHOWWINDOW && (!hidingLast_ || w)) || message == WM_CANCELMODE ||
            (message == WM_STYLECHANGED && !hidingLast_)) {
            pressed_ = {};
            if (TitleLightsEnabled() && m_nHit == AFX_HTCLOSE)
                StopCaptionButtonsTracking();
        }
        if (message == WM_LBUTTONDOWN && TitleLightsEnabled() && m_nHot == AFX_HTCLOSE) {
            if (releasing_)
                return 0;
            auto *page = m_pTabWnd ? m_pTabWnd->GetActiveWnd() : nullptr;
            pressed_ = {m_pTabWnd, page, page ? page->GetSafeHwnd() : nullptr};
        }
        if (message != WM_LBUTTONUP || m_nHit != AFX_HTCLOSE || !TitleLightsEnabled())
            return Parent::WindowProc(message, w, l);
        if (!current() || releasing_) {
            StopCaptionButtonsTracking();
            return 0;
        }
        const HWND owner = GetSafeHwnd();
        releasing_ = true;
        const auto result = Parent::WindowProc(message, w, l);
        if (CWnd::FromHandlePermanent(owner) == this) {
            releasing_ = false;
            pressed_ = {};
        }
        return result;
    }

    void OnPressCloseButton() override {
        if (!releasing_) {
            CTabbedPane::OnPressCloseButton();
            return;
        }
        // Preserve both native veto opportunities. Stock MFC re-reads the
        // active index after notification and can hide a different page.
        if (!current())
            return;
        const HWND owner = GetSafeHwnd();
        auto *frame = AFXGetParentFrame(this);
        auto approve = [&](CWnd *recipient) {
            if (frame && frame->SendMessage(AFX_WM_ON_PRESS_CLOSE_BUTTON, 0, reinterpret_cast<LPARAM>(recipient)))
                return false;
            return CWnd::FromHandlePermanent(owner) == this && current() && AFXGetParentFrame(this) == frame;
        };
        if (!approve(pressed_.page))
            return;
        if (m_pTabWnd->GetVisibleTabsNum() == 1) {
            if (!approve(this) || m_pTabWnd->GetVisibleTabsNum() != 1)
                return;
            if (IsAutoHideMode())
                SetAutoHideMode(FALSE, GetCurrentAlignment());
            if (CWnd::FromHandlePermanent(owner) != this || !current())
                return;
            // Our own hide sends visibility/style notifications before
            // MFC retires the last tab. A page change still cancels it.
            hidingLast_ = true;
            ShowPane(FALSE, FALSE, FALSE);
            if (CWnd::FromHandlePermanent(owner) != this)
                return;
            AdjustDockingLayout();
            if (CWnd::FromHandlePermanent(owner) != this)
                return;
            hidingLast_ = false;
            if (!current())
                return;
        }
        m_pTabWnd->ShowTab(m_pTabWnd->GetActiveTab(), FALSE);
    }
};

// Register the derived host frame with MFC's runtime class factory and use
// SetMiniFrameRTC after Create. Preserve CMultiPaneFrameWnd for multi-pane hosts.
template <class Base = CPaneFrameWnd> class FloatingFrame : public Base, public detail::FrameOptions {
    bool lights_ = true;
    bool closeInitiallyDenied_ = false;

    void updateSlot() {
        if (this->m_lstCaptionButtons.IsEmpty())
            return;
        auto *original = static_cast<CMFCCaptionButton *>(this->m_lstCaptionButtons.GetTail());
        if (original->GetHit() != HTCLOSE)
            return;
        detail::exchange(this->GetSafeHwnd(), original, lights_, this->GetExStyle() & WS_EX_LAYOUTRTL,
                         [this](CMFCCaptionButton *next) {
                             this->m_lstCaptionButtons.SetAt(this->m_lstCaptionButtons.GetTailPosition(), next);
                         });
    }

  public:
    void SetTitleLights(bool enabled) override {
        if (lights_ == enabled)
            return;
        lights_ = enabled;
        if (!this->GetSafeHwnd() || !this->FindButton(HTCLOSE))
            return;
        if (this->m_nHit == HTCLOSE || this->m_nHot == HTCLOSE)
            this->StopCaptionButtonsTracking();
        updateSlot();
        this->ArrangeCaptionButtons();
        this->SendMessage(WM_NCPAINT, 1);
    }

    LRESULT HitTest(CPoint point, BOOL caption) override {
        const auto hit = Base::HitTest(point, caption);
        if (!lights_ || caption || hit == HTNOWHERE || !(this->GetExStyle() & WS_EX_LAYOUTRTL))
            return hit;
        if (auto *target = this->FindButton(point))
            return target->GetHit();
        return this->FindButton(static_cast<UINT>(hit)) ? HTCLIENT : hit;
    }

    void AddPane(CBasePane *pane) override {
        Base::AddPane(pane);
        closeInitiallyDenied_ =
            !this->m_dwCaptionButtons && !pane->CanBeClosed() && this->GetPaneCount() == 1 && this->GetPane() == pane;
    }

    void RefreshClosePolicy() override {
        // Reapply the host's mask. MFC checks the embedded pane's CanBeClosed.
        // A pane that started with close forbidden has no initial mask.
        if (!closeInitiallyDenied_ && !(this->m_dwCaptionButtons & AFX_CAPTION_BTN_CLOSE))
            return;
        auto *pane = DYNAMIC_DOWNCAST(CBasePane, this->GetPane());
        if (pane && (pane->CanBeClosed() != FALSE) != (this->FindButton(HTCLOSE) != nullptr))
            SetCaptionButtons(this->m_dwCaptionButtons | AFX_CAPTION_BTN_CLOSE);
    }

    void SetCaptionButtons(DWORD buttons) override {
        closeInitiallyDenied_ = false;
        if (this->m_nHit != HTNOWHERE || this->m_nHot != HTNOWHERE)
            this->StopCaptionButtonsTracking();
        Base::SetCaptionButtons(buttons);
    }

  protected:
    void AddButton(UINT hit) override {
        const bool create = hit == HTCLOSE && this->FindButton(hit) == nullptr;
        Base::AddButton(hit);
        // MFC arranges from the tail after building its button list.
        if (lights_ && create)
            updateSlot();
    }

    LRESULT WindowProc(UINT message, WPARAM w, LPARAM l) override {
        if (!lights_)
            return Base::WindowProc(message, w, l);
        if (detail::refresh(message) && (this->m_nHit == HTCLOSE || this->m_nHot == HTCLOSE))
            this->StopCaptionButtonsTracking();
        if (message == WM_STYLECHANGED && static_cast<int>(w) == GWL_EXSTYLE) {
            const auto *style = reinterpret_cast<const STYLESTRUCT *>(l);
            if ((style->styleOld ^ style->styleNew) & WS_EX_LAYOUTRTL) {
                if (auto *close = this->FindButton(HTCLOSE)) {
                    close->m_bLeftAlign = !(style->styleNew & WS_EX_LAYOUTRTL);
                    this->ArrangeCaptionButtons();
                }
            }
        }
        return Base::WindowProc(message, w, l);
    }
};

// A merged frame has a separate close command which can hide *all* panes.
// MFC can replace the set of recipients without rebuilding the button list.
class MultiPaneFrame : public FloatingFrame<CMultiPaneFrameWnd> {
    using Parent = FloatingFrame<CMultiPaneFrameWnd>;
    bool releasingLight_ = false, recipientsChanged_ = false;

    void TabSelectionChanged() override {
        if (releasingLight_ || dynamic_cast<detail::CloseLight *>(FindButton(HTCLOSE)))
            cancelGroupClose();
    }
    void cancelGroupClose() {
        if (releasingLight_)
            recipientsChanged_ = true;
        if (m_nHit == HTCLOSE || m_nHot == HTCLOSE)
            StopCaptionButtonsTracking();
    }

  protected:
    LRESULT WindowProc(UINT message, WPARAM w, LPARAM l) override {
        if (message != WM_LBUTTONUP || m_nHit != HTCLOSE || !dynamic_cast<detail::CloseLight *>(FindButton(HTCLOSE)))
            return Parent::WindowProc(message, w, l);
        if (releasingLight_) {
            cancelGroupClose();
            return 0;
        }
        const HWND owner = GetSafeHwnd();
        releasingLight_ = true;
        recipientsChanged_ = false;
        const auto result = Parent::WindowProc(message, w, l);
        if (CWnd::FromHandlePermanent(owner) == this)
            releasingLight_ = false;
        return result;
    }

    BOOL OnCloseMiniFrame() override {
        // MFC stops tracking *before* the frame asks the application for
        // approval. Changes to pages or group members still cancel the click.
        if (!releasingLight_)
            return Parent::OnCloseMiniFrame();
        const HWND owner = GetSafeHwnd();
        return !recipientsChanged_ && Parent::OnCloseMiniFrame() && CWnd::FromHandlePermanent(owner) == this &&
               !recipientsChanged_ && dynamic_cast<detail::CloseLight *>(FindButton(HTCLOSE));
    }

  public:
    void CheckGripperVisibility() override {
        cancelGroupClose();
        CMultiPaneFrameWnd::CheckGripperVisibility();
    }
    void ReplacePane(CBasePane *oldPane, CBasePane *next) override {
        cancelGroupClose();
        CMultiPaneFrameWnd::ReplacePane(oldPane, next);
        RefreshClosePolicy();
    }
    void RemovePane(CBasePane *pane, BOOL destroy = FALSE, BOOL immediate = TRUE) override {
        cancelGroupClose();
        const bool embedded = GetPane() == pane;
        const HWND frame = GetSafeHwnd();
        CMultiPaneFrameWnd::RemovePane(pane, destroy, immediate);
        if (embedded && CWnd::FromHandlePermanent(frame) == this && GetPaneCount())
            RefreshClosePolicy();
    }
};
} // namespace styler::mfc
