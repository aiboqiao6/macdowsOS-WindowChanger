#pragma once
#include "mfc-ribbon-title.h"
#include <memory>

namespace styler::mfc {

// MFC owns and deletes the trailing document buttons when a maximized
// child leaves the frame. Keep that contract, including SetActiveMDIChild.
class RibbonDocumentRow final : private CMFCRibbonButtonsGroup {
    struct Frame : CMFCRibbonBar {
        static int Count(CMFCRibbonBar &bar) {
            return bar.*&Frame::m_nSystemButtonsNum;
        }
        static auto &Tabs(CMFCRibbonBar &bar) {
            return bar.*&Frame::m_TabElements;
        }
        static void Forget(CMFCRibbonBar &bar, CMFCRibbonBaseElement *element) {
            for (auto member : {&Frame::m_pPressed, &Frame::m_pHighlighted})
                if (bar.*member == element)
                    bar.*member = nullptr;
        }
    };
    struct Lamp final : CMFCRibbonCaptionButton {
        Lamp *&slot;
        std::unique_ptr<CMFCRibbonCaptionButton> stock;
        CRect native;
        bool placing{}, disabled{};
        HWND pressed{};

        static HWND Target(CMFCRibbonCaptionButton &button) {
            return button.*&Lamp::m_hwndMDIChild;
        }
        Lamp(Lamp *&owner, CMFCRibbonCaptionButton &button, CMFCRibbonBar &bar)
            : CMFCRibbonCaptionButton(button.GetID(), Target(button)), slot(owner), native(button.GetRect()),
              disabled(button.IsDisabled() != FALSE) {
            m_pParentGroup = button.GetParentGroup();
            SetParentRibbonBar(&bar);
            SetToolTipText(button.GetToolTipText());
        }
        ~Lamp() override {
            if (slot == this)
                slot = nullptr;
            Cancel();
        }
        void Take(CMFCRibbonCaptionButton *button) {
            slot = this;
            stock.reset(button);
            button->SetVisible(FALSE);
            (button->*&Lamp::m_bIsDisabled) = TRUE;
            button->SetID(0); // cached accessibility actions must be inert
            button->SetRect(CRect(0, 0, 0, 0));
        }
        CMFCRibbonCaptionButton *GiveBack() {
            auto *button = stock.release();
            (button->*&Lamp::m_hwndMDIChild) = m_hwndMDIChild;
            button->SetID(GetID());
            (button->*&Lamp::m_bIsDisabled) = disabled;
            button->SetVisible(TRUE);
            button->SetRect(native);
            return button;
        }
        bool Current() const {
            HWND doc = m_hwndMDIChild;
            auto *frame = DYNAMIC_DOWNCAST(CMDIFrameWndEx, m_pRibbonBar->GetParent());
            if (!doc || !frame || !frame->IsWindowEnabled() || !m_pRibbonBar->IsWindowEnabled() ||
                !::IsWindowEnabled(doc) || !::IsZoomed(doc) || !::IsWindowVisible(doc) ||
                ::GetParent(doc) != frame->m_hWndMDIClient || frame->MDIGetActive() != CWnd::FromHandlePermanent(doc))
                return false;
            const auto style = ::GetWindowLongW(doc, GWL_STYLE);
            const auto command = GetID();
            if (!(style & WS_SYSMENU) || (command == SC_MINIMIZE && !(style & WS_MINIMIZEBOX)) ||
                (command == SC_RESTORE && !(style & WS_MAXIMIZEBOX)) ||
                (command == SC_CLOSE && (::GetClassLongW(doc, GCL_STYLE) & CS_NOCLOSE)))
                return false;
            return !(::GetMenuState(::GetSystemMenu(doc, FALSE), command, MF_BYCOMMAND) & (MFS_DISABLED | MFS_GRAYED));
        }
        CSize GetSize(CDC *dc) override {
            auto size = CMFCRibbonCaptionButton::GetSize(dc);
            if (m_pRibbonBar && m_pRibbonBar->GetSafeHwnd()) {
                const HWND hwnd = m_pRibbonBar->GetSafeHwnd();
                size.cx = win32_mdi::LampWidth(::GetDpiForWindow(hwnd));
                // Only the enclosing tab group reserves the leading space.
                // The command itself keeps its ordinary hit target.
                if (!placing && GetID() == SC_CLOSE && (m_pRibbonBar->GetExStyle() & WS_EX_LAYOUTRTL))
                    size.cx += RibbonLeadingSpace(hwnd);
            }
            return size;
        }
        BOOL IsDisabled() const override {
            return disabled || !Current();
        }
        void OnDraw(CDC *dc) override {
            const auto color = GetID() == SC_CLOSE      ? RGB(255, 95, 87)
                               : GetID() == SC_MINIMIZE ? RGB(255, 189, 46)
                                                        : RGB(40, 200, 64);
            DrawRibbonLight(dc, m_pRibbonBar ? m_pRibbonBar->GetSafeHwnd() : nullptr, GetRect(), IsDisabled(),
                            IsPressed(), color, IsHighlighted());
        }
        // A new framework layout first assigns the stock trailing cells.
        // Keep them inert until the owning row has arranged the whole group.
        void OnAfterChangeRect(CDC *) override {
            if (!placing) {
                Cancel();
                native = GetRect();
                SetRect(CRect(0, 0, 0, 0));
            }
        }
        static LRESULT CALLBACK Watch(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
            if (msg == WM_MDIACTIVATE || msg == WM_SIZE || msg == WM_STYLECHANGED || msg == WM_ENABLE ||
                msg == WM_CANCELMODE || TitleAppearanceChanged(msg, w) || msg == WM_NCDESTROY ||
                RibbonInputCancelled(msg, w, l))
                reinterpret_cast<Lamp *>(data)->Cancel();
            return ::DefSubclassProc(h, msg, w, l);
        }
        void Cancel() {
            m_bIsPressed = FALSE;
            if (!pressed)
                return;
            ::RemoveWindowSubclass(pressed, Watch, UINT_PTR(this));
            pressed = nullptr;
            if (::GetCapture() == m_pRibbonBar->GetSafeHwnd())
                ::ReleaseCapture();
        }
        void OnLButtonDown(CPoint) override {
            Cancel();
            if (!IsDisabled() && ::SetWindowSubclass(m_hwndMDIChild, Watch, UINT_PTR(this), DWORD_PTR(this)))
                pressed = m_hwndMDIChild;
        }
        void OnLButtonUp(CPoint point) override {
            if (pressed && pressed == m_hwndMDIChild && !IsDisabled() && GetRect().PtInRect(point))
                ::PostMessageW(pressed, WM_SYSCOMMAND, GetID(), 0);
            Cancel();
        }
        void OnAccDefaultAction() override {
            if (stock && !GetRect().IsRectEmpty() && !IsDisabled())
                ::PostMessageW(m_hwndMDIChild, WM_SYSCOMMAND, GetID(), 0);
        }
    };
    Lamp *lamps_[3]{};
    bool mirrored_{}, measuring_{};
    static auto &Items(CMFCRibbonBar &bar) {
        return Frame::Tabs(bar).*&RibbonDocumentRow::m_arButtons;
    }
    static int Role(UINT id) {
        return id == SC_CLOSE ? 0 : id == SC_MINIMIZE ? 1 : id == SC_RESTORE ? 2 : -1;
    }

  public:
    void Cancel() {
        for (auto *lamp : lamps_)
            if (lamp)
                lamp->Cancel();
    }
    bool Pressed() const {
        for (auto *lamp : lamps_)
            if (lamp && lamp->pressed)
                return true;
        return false;
    }
    // Stock MFC extends the application button's hit area all the way to
    // the corner. Give only the actually allocated document cells precedence.
    bool Input(HWND ribbon, UINT message, CPoint point) {
        Lamp *hit = nullptr;
        for (auto *lamp : lamps_)
            if (lamp) {
                if (lamp->GetRect().PtInRect(point))
                    hit = lamp;
                if (message == WM_LBUTTONUP && lamp->pressed) {
                    lamp->OnLButtonUp(point);
                    return true;
                }
            }
        // An up from a sibling still belongs to MFC, even over a lamp.
        if (!hit || message == WM_LBUTTONUP)
            return false;
        if (message == WM_LBUTTONDOWN && !::GetCapture()) {
            hit->OnLButtonDown(point);
            if (hit->pressed) {
                ::SetCapture(ribbon);
                if (::GetCapture() != ribbon)
                    Cancel();
            }
        }
        return true;
    }
    void Restore(CMFCRibbonBar &bar) {
        auto &items = Items(bar);
        for (auto *lamp : lamps_)
            if (lamp) {
                const auto index = Frame::Tabs(bar).GetButtonIndex(lamp);
                if (index < 0)
                    continue;
                Frame::Forget(bar, lamp);
                items[index] = lamp->GiveBack();
                delete lamp;
            }
    }
    bool Arrange(CMFCRibbonBar &bar, CRect caption, CRect menu, bool rtl, bool measured = false) {
        if (measuring_)
            return true;
        const int count = Frame::Count(bar);
        if (!count)
            return true;
        if (count < 1 || count > 3)
            return false;
        auto &items = Items(bar);
        const int first = int(items.GetSize()) - count;
        if (first < 0)
            return false;
        auto band = Frame::Tabs(bar).GetRect();
        if (band.IsRectEmpty())
            return false;
        Lamp *roles[3]{};
        std::unique_ptr<Lamp> pending[3];
        HWND target{};
        bool layout = false;
        for (int i = first; i < items.GetSize(); ++i) {
            auto *button = DYNAMIC_DOWNCAST(CMFCRibbonCaptionButton, items[i]);
            if (!button || !button->IsMDIChildButton() || !button->IsVisible())
                return false;
            const auto role = Role(button->GetID());
            if (role < 0 || roles[role] || (target && target != Lamp::Target(*button)))
                return false;
            target = Lamp::Target(*button);
            auto *lamp = lamps_[role];
            if (!lamp) {
                if (button->GetRuntimeClass() != RUNTIME_CLASS(CMFCRibbonCaptionButton) || button->IsPressed() ||
                    button->GetRect().IsRectEmpty())
                    return false;
                pending[role] = std::make_unique<Lamp>(lamps_[role], *button, bar);
                lamp = pending[role].get();
            } else if (lamp != button)
                return false;
            layout = layout || lamp->GetRect().IsRectEmpty();
            roles[role] = lamp;
            if (rtl && i == first)
                band.left = lamp->native.left;
        }
        auto *frame = DYNAMIC_DOWNCAST(CMDIFrameWndEx, bar.GetParent());
        auto *doc = DYNAMIC_DOWNCAST(CMDIChildWnd, CWnd::FromHandlePermanent(target));
        if (!roles[0] || !frame || !doc || !doc->IsZoomed() || ::GetParent(target) != frame->m_hWndMDIClient ||
            frame->MDIGetActive() != doc)
            return false;
        if (!layout && mirrored_ == rtl)
            return true;
        auto commit = [&] {
            for (int i = first; i < items.GetSize(); ++i) {
                auto *button = static_cast<CMFCRibbonCaptionButton *>(items[i]);
                auto &replacement = pending[Role(button->GetID())];
                if (!replacement)
                    continue;
                Frame::Forget(bar, button);
                items[i] = replacement.get();
                replacement->Take(button);
                replacement.release();
            }
        };
        // In RTL, neighboring tab actions share the same native reservation.
        // Let MFC measure the new elements before positioning either group.
        if (rtl && (pending[0] || pending[1] || pending[2])) {
            if (measured)
                return false;
            commit();
            measuring_ = true;
            bar.RecalcLayout();
            measuring_ = false;
            if (!lamps_[0] || !lamps_[0]->GetRect().IsRectEmpty())
                return false;
            return Arrange(bar, caption, menu, rtl, true);
        }
        mirrored_ = rtl;
        // The tab strip and the caption share the same outer edge. In RTL
        // the trailing system group already occupies the physical left slot.
        if (!rtl)
            band.left = caption.left;
        // MDI tab elements keep the native mirrored coordinate system.
        const int inset = RibbonLeadingSpace(bar.GetSafeHwnd());
        band.DeflateRect(rtl ? 0 : inset, 0, rtl ? inset : 0, 0);
        if (band.IsRectEmpty())
            return false;
        SetRect(band);
        CClientDC dc(&bar);
        for (int i = 0; i < 3; ++i)
            if (auto *lamp = roles[rtl ? 2 - i : i]) {
                lamp->placing = true;
                m_arButtons.Add(lamp);
            }
        OnAfterChangeRect(&dc);
        m_arButtons.RemoveAll(); // the original tab group owns the lamps
        for (auto *lamp : roles)
            if (lamp)
                lamp->placing = false;
        for (auto *lamp : roles)
            if (lamp) {
                const auto cell = lamp->GetRect();
                CRect overlap;
                if (cell.IsRectEmpty() || overlap.IntersectRect(cell, menu) || overlap.IntersectRect(cell, caption))
                    return false;
                for (int i = 0; i < first; ++i)
                    if (overlap.IntersectRect(cell, items[i]->GetRect()))
                        return false;
                for (int i = 0; i < bar.GetCategoryCount(); ++i)
                    if (overlap.IntersectRect(cell, bar.GetCategory(i)->GetTabRect()))
                        return false;
            }
        commit();
        return true;
    }
};
} // namespace styler::mfc
