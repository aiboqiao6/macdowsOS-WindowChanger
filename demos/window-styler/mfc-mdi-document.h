#pragma once
#include <afxext.h>
#include <afxpriv.h>
#include "win32-mdi-workspace.h"
#include "native-caption-input.h"
#include <windowsx.h>
#include <afxcmn.h>
#include "native-caption-access.h"
#include "mfc-title-events.h"

namespace styler::mfc {
// A WS_CHILD reserves its menu slot for its control ID. Let the child
// frame arrange one top bar and its existing AFX_IDW_PANE_FIRST together.
class DocumentBar final : public CToolBar {
  public:
    static constexpr UINT barId = AFX_IDW_CONTROLBAR_FIRST + 24;
    static constexpr UINT first = 0xefa0;
    static constexpr UINT commands[] = {SC_CLOSE, SC_MINIMIZE, SC_MAXIMIZE};
    // These are system actions, not application command IDs. Never run
    // the main frame's idle command routing over the document buttons.
    void OnUpdateCmdUI(CFrameWnd *, BOOL) override {}
    CSize CalcDynamicLayout(int, DWORD) override {
        auto size = CControlBar::CalcFixedLayout(TRUE, TRUE);
        size.cy = ::GetSystemMetricsForDpi(SM_CYCAPTION, ::GetDpiForWindow(m_hWnd));
        return size;
    }
    void Label() {
        CString text;
        GetParent()->GetWindowText(text);
        TBBUTTONINFOW info{sizeof(info), TBIF_TEXT};
        info.pszText = text.GetBuffer();
        SendMessage(TB_SETBUTTONINFOW, first + 3, LPARAM(&info));
        text.ReleaseBuffer();
    }
    void Left() {
        ModifyStyleEx(WS_EX_LAYOUTRTL, WS_EX_NOINHERITLAYOUT);
    }
    bool Build(CWnd &frame) {
        if (!CreateEx(&frame, TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_NOPREFIX,
                      WS_CHILD | CBRS_ALIGN_TOP | CBRS_SIZE_FIXED, CRect(0, 0, 0, 0), barId))
            return false;
        Left();
        // Retain the native command strings for accessibility. Only the
        // document label participates in the toolbar's text measurement.
        SendMessage(TB_SETEXTENDEDSTYLE, TBSTYLE_EX_MIXEDBUTTONS, TBSTYLE_EX_MIXEDBUTTONS);
        TBBUTTON buttons[4]{};
        wchar_t labels[3][128]{};
        auto menu = ::GetSystemMenu(frame.m_hWnd, FALSE);
        for (unsigned i = 0; i < 4; ++i) {
            auto &b = buttons[i];
            b.idCommand = first + i;
            b.iBitmap = I_IMAGENONE;
            b.fsStyle = i < 3 ? BTNS_BUTTON : BTNS_BUTTON | BTNS_AUTOSIZE | BTNS_SHOWTEXT;
            if (i < 3) {
                ::GetMenuStringW(menu, commands[i], labels[i], 128, MF_BYCOMMAND);
                b.iString = INT_PTR(labels[i]);
                b.fsState = TBSTATE_ENABLED;
            } else
                b.iString = INT_PTR(L" ");
        }
        if (!SendMessage(TB_ADDBUTTONSW, 4, LPARAM(buttons)))
            return false;
        Label();
        return true;
    }
    void Metrics() {
        const auto dpi = ::GetDpiForWindow(m_hWnd);
        const auto height = ::GetSystemMetricsForDpi(SM_CYCAPTION, dpi);
        const auto width = win32_mdi::LampWidth(dpi);
        // CToolBar initially reserves a 16px stock bitmap plus padding,
        // even for I_IMAGENONE. Use the lamp's own size as the image metric.
        const auto face = MulDiv(12, dpi, 96);
        SendMessage(TB_SETINDENT, MulDiv(8, dpi, 96), 0);
        SendMessage(TB_SETBITMAPSIZE, 0, MAKELPARAM(face, face));
        SendMessage(TB_SETBUTTONSIZE, 0, MAKELPARAM(width, height));
        TBBUTTONINFOW info{sizeof(info), TBIF_SIZE};
        info.cx = WORD(width);
        for (UINT i = 0; i < 3; ++i)
            SendMessage(TB_SETBUTTONINFOW, first + i, LPARAM(&info));
    }
    // MDI parents receive modal and activation transitions on behalf of
    // the ordinary document. Listen only during a press or queued command.
    static UINT Interrupt() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.MfcMdi.CancelDocumentInput.V1");
        return message;
    }
    static LRESULT CALLBACK ParentInput(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR doc) {
        if (msg == WM_NCDESTROY)
            ::RemoveWindowSubclass(h, ParentInput, id);
        if (msg == WM_CANCELMODE || msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE ||
            (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
            ((msg == WM_ENABLE || msg == WM_ACTIVATEAPP || msg == WM_SHOWWINDOW) && !w) || TitleEscape(msg, w) ||
            TitleAppearanceChanged(msg, w) || TitleFrameChanged(msg, l))
            ::SendMessageW(HWND(doc), Interrupt(), id, 0);
        return ::DefSubclassProc(h, msg, w, l);
    }
    HWND client{}, root{};
    unsigned pending{};
    bool pressing{}, discardRelease{};
    void UnwatchInput() {
        if (client)
            ::RemoveWindowSubclass(client, ParentInput, UINT_PTR(m_hWnd));
        if (root)
            ::RemoveWindowSubclass(root, ParentInput, UINT_PTR(m_hWnd));
        client = root = nullptr;
    }
    bool WatchInput() {
        if (client)
            return true;
        auto doc = ::GetParent(m_hWnd);
        client = ::GetParent(doc);
        root = ::GetAncestor(doc, GA_ROOT);
        if (Interrupt() && ::SetWindowSubclass(client, ParentInput, UINT_PTR(m_hWnd), DWORD_PTR(doc)) &&
            ::SetWindowSubclass(root, ParentInput, UINT_PTR(m_hWnd), DWORD_PTR(doc)))
            return true;
        UnwatchInput();
        return false;
    }
    void CancelPress() {
        pending = 0;
        UnwatchInput();
        if (!pressing)
            return;
        pressing = false;
        discardRelease = true;
        SendMessage(WM_CANCELMODE);
        if (::GetCapture() == m_hWnd)
            ::ReleaseCapture();
        for (UINT i = 0; i < 3; ++i)
            SendMessage(TB_PRESSBUTTON, first + i, FALSE);
    }
    LRESULT WindowProc(UINT msg, WPARAM w, LPARAM l) override {
        if (msg == WM_NCDESTROY)
            UnwatchInput();
        if ((pressing || pending) && TitleEscape(msg, w))
            ::SendMessageW(::GetParent(m_hWnd), Interrupt(), WPARAM(m_hWnd), 0);
        if (msg == WM_LBUTTONUP) {
            pressing = false;
            if (discardRelease) {
                discardRelease = false;
                return 0;
            }
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
            discardRelease = false;
        if (msg == WM_CAPTURECHANGED && pressing) {
            pressing = false;
            discardRelease = true;
            if (!pending)
                UnwatchInput();
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONUP) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto item = SendMessage(TB_HITTEST, 0, LPARAM(&p));
            if (item < 0 || item == 3) {
                auto nc = msg == WM_LBUTTONDOWN     ? WM_NCLBUTTONDOWN
                          : msg == WM_LBUTTONDBLCLK ? WM_NCLBUTTONDBLCLK
                                                    : WM_NCRBUTTONUP;
                return ::SendMessageW(::GetParent(m_hWnd), nc, HTCAPTION, ::GetMessagePos());
            }
            if (msg != WM_RBUTTONUP) {
                if (!WatchInput())
                    return 0;
                pressing = true;
            }
        }
        if (msg == WM_LBUTTONUP && !pending)
            UnwatchInput();
        // An MFC frame can broadcast the new font or metrics to the toolbar
        // after the document already processed the same settings change.
        // Reapply the three slot widths before returning to that caller.
        const auto result = CToolBar::WindowProc(msg, w, l);
        if ((msg == WM_SETFONT || msg == WM_DPICHANGED_AFTERPARENT || TitleAppearanceChanged(msg, w)) &&
            GetSafeHwnd() && SendMessage(TB_BUTTONCOUNT) == 4)
            Metrics();
        return result;
    }
};

class DocumentTitle {
    HWND doc;
    // A legacy MFC runtime has its own permanent handle map. Do not cast
    // its objects to MFC 14 types. Register only a borrowed HWND wrapper.
    CWnd legacy;
    HWND status{}, view{};
    mdi_workspace::Pages pages;
    bool arranging{};
    DocumentBar bar;
    void Unwatch() {
        if (pages.grid)
            RemoveWindowSubclass(pages.grid, Part, key);
        if (pages.design)
            RemoveWindowSubclass(pages.design, Part, key);
        if (status)
            RemoveWindowSubclass(status, Part, key);
        if (view)
            RemoveWindowSubclass(view, Part, key);
    }
    ~DocumentTitle() {
        Unwatch();
        if (legacy.GetSafeHwnd())
            legacy.Detach();
    }
    bool active{}, changing{}, ending{};
    unsigned depth{};
    static UINT_PTR NextRevision() {
        static thread_local UINT_PTR sequence{};
        return ++sequence;
    }
    UINT_PTR revision{NextRevision()};
    static UINT Deliver() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.MfcMdi.DocumentCommand.V1");
        return message;
    }
    void CancelInput() {
        revision = NextRevision();
        bar.CancelPress();
    }
    winrt::com_ptr<IAccessible> hidden;
    static constexpr UINT_PTR key = 0x4d464344;
    static constexpr UINT first = DocumentBar::first;
    explicit DocumentTitle(HWND h) : doc(h) {}
    CMDIChildWnd *Frame() const {
        auto *frame = DYNAMIC_DOWNCAST(CMDIChildWnd, CWnd::FromHandlePermanent(doc));
        return frame && !frame->IsKindOf(RUNTIME_CLASS(CMDIChildWndEx)) ? frame : nullptr;
    }
    bool Allowed(UINT i) const {
        if (i >= 3 || !active || changing || ending || !IsWindowVisible(doc) || IsZoomed(doc) || IsIconic(doc))
            return false;
        for (HWND h = doc; h; h = GetAncestor(h, GA_PARENT)) {
            if (!IsWindowEnabled(h))
                return false;
            if (h == GetAncestor(doc, GA_ROOT))
                break;
        }
        const DWORD style = GetWindowLongW(doc, GWL_STYLE);
        if (!(style & WS_SYSMENU) || (!i && (GetClassLongW(doc, GCL_STYLE) & CS_NOCLOSE)) ||
            (i == 1 && !(style & WS_MINIMIZEBOX)) || (i == 2 && !(style & WS_MAXIMIZEBOX)))
            return false;
        return !(GetMenuState(GetSystemMenu(doc, FALSE), DocumentBar::commands[i], MF_BYCOMMAND) & MFS_DISABLED);
    }
    // A view can be resized independently by its host. Reapply the MFC
    // layout in the same notification, before the pane paints. Never
    // subscribe to descendants of the view or to idle messages.
    static LRESULT CALLBACK Part(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto *self = reinterpret_cast<DocumentTitle *>(data);
        if (msg != WM_WINDOWPOSCHANGED && msg != WM_NCDESTROY)
            return DefSubclassProc(h, msg, w, l);
        ++self->depth;
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(h, Part, key);
        auto result = DefSubclassProc(h, msg, w, l);
        if (!self->ending && (self->active || self->pages.result) && !self->changing && !self->arranging) {
            if (msg == WM_NCDESTROY) {
                // Release the old page identities before a replacement
                // workspace is offered by the next creation notification.
                if (self->pages.result)
                    Change(self->doc, false);
                else {
                    self->Unwatch();
                    self->Reflow(false);
                }
            } else if (l) {
                const auto flags = reinterpret_cast<WINDOWPOS *>(l)->flags;
                constexpr UINT unchanged = SWP_NOMOVE | SWP_NOSIZE;
                if ((flags & unchanged) != unchanged || (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW))) {
                    if (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW))
                        self->CancelInput();
                    if (self->pages.result)
                        self->Sync();
                    if (self->active)
                        self->Arrange();
                }
            }
        }
        if (!--self->depth && self->ending)
            delete self;
        return result;
    }
    // RepositionBars reserves pane ID zero for "no leftover pane".
    // Use its WM_SIZEPARENT protocol and pass the framework's remaining
    // rectangle straight to MFC, without renumbering any host controls.
    bool ArrangePages() {
        bool betweenPages = false, split = false;
        auto body = pages.Content(doc, bar.GetSafeHwnd(), &betweenPages, &split);
        if (betweenPages && active)
            return true;
        AFX_SIZEPARENTPARAMS layout{};
        if (!body || !GetClientRect(doc, &layout.rect) || IsRectEmpty(&layout.rect))
            return false;
        // In a split workspace the host owns all dividers and lower panes.
        // Restrict only the first pane to MFC's leftover area. Its own
        // horizontal margins and the original split boundary stay intact.
        RECT pane{};
        if (!GetWindowRect(body, &pane))
            return false;
        MapWindowPoints(nullptr, doc, reinterpret_cast<POINT *>(&pane), 2);
        layout.bStretch = TRUE;
        layout.hDWP = BeginDeferWindowPos(2);
        if (!layout.hDWP)
            return false;
        bar.SendMessage(WM_SIZEPARENT, 0, LPARAM(&layout));
        // The host can position the lower pane before showing its new
        // sibling. Never expand that pane back over a pending split.
        if (!IsRectEmpty(&pane) && pane.top > layout.rect.top)
            return layout.hDWP && EndDeferWindowPos(layout.hDWP);
        if (split) {
            pane.top = layout.rect.top;
            if (IsRectEmpty(&pane)) {
                if (layout.hDWP)
                    EndDeferWindowPos(layout.hDWP);
                return false;
            }
        }
        if (layout.hDWP)
            AfxRepositionWindow(&layout, body, split ? &pane : &layout.rect);
        return layout.hDWP && EndDeferWindowPos(layout.hDWP);
    }
    bool Arrange() {
        if (pages.result) {
            if (arranging)
                return true;
            arranging = true;
            const bool ok = ArrangePages();
            arranging = false;
            return ok;
        }
        if (!status) {
            if (auto *frame = Frame()) {
                frame->RecalcLayout(FALSE);
                return true;
            }
            return false;
        }
        if (arranging || !legacy.GetSafeHwnd() || GetParent(status) != doc ||
            GetDlgItem(doc, AFX_IDW_PANE_FIRST) != view)
            return false;
        // Pass just the status control's requested bottom inset. MFC owns
        // both the leading bar and the remaining pane, including RTL.
        CRect inset(0, 0, 0, 0);
        if (GetWindowLongW(status, GWL_STYLE) & WS_VISIBLE) {
            CRect size;
            if (!GetClientRect(status, &size))
                return false;
            inset.bottom = size.Height();
        }
        arranging = true;
        legacy.RepositionBars(DocumentBar::barId, DocumentBar::barId, AFX_IDW_PANE_FIRST, CWnd::reposExtra, &inset);
        arranging = false;
        return true;
    }
    void Reflow(bool on) {
        if (changing || on == active)
            return;
        if ((!view && !Frame()) || !bar.GetSafeHwnd())
            return;
        changing = true;
        if (on) {
            bar.Metrics();
            bar.ShowWindow(SW_SHOWNOACTIVATE);
            if (Arrange() && !ending && bar.GetSafeHwnd() && (bar.GetStyle() & WS_VISIBLE) &&
                bar.SendMessage(TB_BUTTONCOUNT) == 4) {
                const DWORD style = GetWindowLongW(doc, GWL_STYLE);
                active = (style & WS_CAPTION) == WS_CAPTION && SetWindowLongW(doc, GWL_STYLE, style & ~WS_DLGFRAME) &&
                         !(GetWindowLongW(doc, GWL_STYLE) & WS_DLGFRAME);
            }
            if (!active && bar.GetSafeHwnd())
                bar.ShowWindow(SW_HIDE);
        } else {
            CancelInput();
            active = false;
            bar.ShowWindow(SW_HIDE);
            const auto style = GetWindowLongW(doc, GWL_STYLE);
            if (style & WS_BORDER)
                SetWindowLongW(doc, GWL_STYLE, style | WS_DLGFRAME);
        }
        SetWindowPos(doc, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (active || !view)
            Arrange();
        changing = false;
    }
    void Sync() {
        if (changing || ending || !bar.GetSafeHwnd())
            return;
        const DWORD style = GetWindowLongW(doc, GWL_STYLE);
        constexpr DWORD required = WS_CHILD | WS_BORDER | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        // Hiding the outgoing page precedes showing the incoming one.
        // Keep the existing title through the gap, but never take ownership
        // of an empty document for the first time.
        bool betweenPages = false;
        bool ready = !pages.result || pages.Content(doc, bar.GetSafeHwnd(), &betweenPages);
        Reflow((ready || (active && betweenPages)) && (style & required) == required &&
               (active || (style & WS_DLGFRAME)) && !(style & (WS_MAXIMIZE | WS_MINIMIZE)));
    }
    LRESULT Draw(NMCUSTOMDRAW &draw) {
        if (draw.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
        if (draw.dwDrawStage != CDDS_ITEMPREPAINT)
            return CDRF_DODEFAULT;
        const auto i = UINT(draw.dwItemSpec) - first;
        if (i > 3)
            return CDRF_DODEFAULT;
        const auto dc = draw.hdc;
        auto old = SaveDC(dc);
        SetBkMode(dc, TRANSPARENT);
        constexpr UINT format = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
        if (i == 3) {
            wchar_t title[1024]{};
            GetWindowTextW(doc, title, ARRAYSIZE(title));
            SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
            DrawTextW(dc, title, -1, &draw.rc, format | DT_LEFT | DT_END_ELLIPSIS);
        } else {
            PaintLight(dc, draw.rc, bar.GetSafeHwnd(), unsigned(i), Allowed(i),
                       (draw.uItemState & CDIS_HOT) != 0, (draw.uItemState & CDIS_SELECTED) != 0);
        }
        RestoreDC(dc, old);
        return CDRF_SKIPDEFAULT;
    }
    LRESULT Dispatch(UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_DESTROY)
            Unwatch();
        if (msg == WM_NCDESTROY) {
            ending = true;
            RemoveWindowSubclass(doc, Proc, key);
        }
        LRESULT retiredReply{};
        if (active && styler::caption_input::RetiredMessage(doc, msg, w, l, retiredReply))
            return retiredReply;
        if (active && msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR) {
            return styler::HiddenCaption::Reply(w, hidden);
        }
        // Leave the toolbar notification before a close can destroy the bar.
        // A style or activation change in the meantime retires that click.
        if ((bar.pending || bar.pressing) &&
            (TitleEscape(msg, w) || TitleAppearanceChanged(msg, w) || TitleFrameChanged(msg, l)))
            CancelInput();
        if (msg >= 0xc000 && msg == DocumentBar::Interrupt() && HWND(w) == bar.GetSafeHwnd()) {
            CancelInput();
            return 0;
        }
        if (msg >= 0xc000 && msg == Deliver()) {
            if (w != revision || !bar.pending)
                return 0;
            if (!--bar.pending && !bar.pressing)
                bar.UnwatchInput();
            if (UINT_PTR(l) < 3 && Allowed(UINT(l)) && w == revision)
                return SendMessageW(doc, WM_SYSCOMMAND, DocumentBar::commands[l], 0);
            return 0;
        }
        if (msg == WM_COMMAND && l && HWND(l) == bar.GetSafeHwnd()) {
            const auto i = LOWORD(w) - first;
            if (Allowed(i) && Deliver() && bar.WatchInput()) {
                if (PostMessageW(doc, Deliver(), revision, i))
                    ++bar.pending;
                else if (!bar.pending && !bar.pressing)
                    bar.UnwatchInput();
            }
            return 0;
        }
        if (msg == WM_NOTIFY && l && bar.GetSafeHwnd()) {
            auto &nm = *reinterpret_cast<NMHDR *>(l);
            if (nm.hwndFrom == bar.GetSafeHwnd() && nm.code == NM_CUSTOMDRAW)
                return Draw(*reinterpret_cast<NMCUSTOMDRAW *>(l));
        }
        if (msg == WM_STYLECHANGING && int(w) == GWL_STYLE && l && active && !changing) {
            auto result = DefSubclassProc(doc, msg, w, l);
            auto &style = reinterpret_cast<STYLESTRUCT *>(l)->styleNew;
            if (!ending && active && (style & WS_CAPTION) == WS_CAPTION && !(style & (WS_MAXIMIZE | WS_MINIMIZE)))
                style &= ~WS_DLGFRAME;
            return result;
        }
        if (msg == WM_WINDOWPOSCHANGING || msg == WM_SIZE)
            Sync();
        auto result = DefSubclassProc(doc, msg, w, l);
        if (msg == WM_NCHITTEST && !ending && active && caption_input::IsButton(result))
            return HTCAPTION;
        if (!ending && !changing && bar.GetSafeHwnd()) {
            if (view && active && msg == WM_SIZE && !arranging && !Arrange())
                Reflow(false);
            if (msg == WM_SETTEXT)
                bar.Label();
            if (TitleAppearanceChanged(msg, w) || msg == WM_DPICHANGED_AFTERPARENT || msg == WM_STYLECHANGED ||
                msg == WM_ENABLE || msg == WM_MDIACTIVATE || msg == WM_CANCELMODE || msg == WM_SHOWWINDOW) {
                CancelInput();
                if (msg == WM_STYLECHANGED) {
                    bar.Left();
                    Sync();
                }
                if (msg == WM_DPICHANGED_AFTERPARENT || msg == WM_THEMECHANGED ||
                    (msg == WM_SETTINGCHANGE && w == SPI_SETNONCLIENTMETRICS)) {
                    bar.Metrics();
                    if (active)
                        Arrange();
                }
                bar.Invalidate(FALSE);
            }
        }
        return result;
    }
    static LRESULT CALLBACK Proc(HWND, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto *self = reinterpret_cast<DocumentTitle *>(data);
        ++self->depth;
        auto result = self->Dispatch(msg, w, l);
        if (!--self->depth && self->ending)
            delete self;
        return result;
    }

  public:
    static void Change(HWND h, bool add) {
        DWORD_PTR data{};
        if (GetWindowSubclass(h, Proc, key, &data)) {
            if (add)
                return;
            auto *self = reinterpret_cast<DocumentTitle *>(data);
            ++self->depth;
            self->ending = true;
            self->Unwatch();
            self->Reflow(false);
            RemoveWindowSubclass(h, Proc, key);
            if (self->bar.GetSafeHwnd())
                self->bar.DestroyWindow();
            if (!--self->depth)
                delete self;
            return;
        }
        if (!add || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return;
        constexpr DWORD normal = WS_CHILD | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        DWORD style = GetWindowLongW(h, GWL_STYLE);
        if ((style & normal) != normal || !(style & (WS_SYSMENU | WS_MAXIMIZE)) ||
            (GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)))
            return;
        auto pane = GetDlgItem(h, AFX_IDW_PANE_FIRST);
        if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_MDICHILD))
            return;
        mdi_workspace::Pages pages;
        if (!pane) {
            if (CWnd::FromHandlePermanent(h) || !pages.Match(h))
                return;
            pane = pages.result;
        } else if (GetWindow(h, GW_CHILD) != pane)
            return;
        auto status = pages.result ? nullptr : GetWindow(pane, GW_HWNDNEXT);
        auto root = GetAncestor(h, GA_ROOT);
        if (status) {
            if (!GetModuleHandleW(L"mfc42u.dll") || GetWindow(status, GW_HWNDNEXT) ||
                FindWindowExW(h, nullptr, STATUSCLASSNAMEW, nullptr) != status || GetDlgItem(h, DocumentBar::barId) ||
                CWnd::FromHandlePermanent(h) || GetWindowThreadProcessId(pane, nullptr) != GetCurrentThreadId() ||
                GetWindowThreadProcessId(status, nullptr) != GetCurrentThreadId())
                return;
        } else if (!pages.result) {
            auto *mdi = DYNAMIC_DOWNCAST(CMDIFrameWnd, CWnd::FromHandlePermanent(root));
            auto *content = CWnd::FromHandlePermanent(pane);
            if (!mdi || mdi->m_hWndMDIClient != GetParent(h) ||
                (!DYNAMIC_DOWNCAST(CView, content) && !DYNAMIC_DOWNCAST(CSplitterWnd, content)))
                return;
        }
        auto *self = new DocumentTitle(h);
        CWnd *frame = nullptr;
        if ((pages.result || status) && self->legacy.Attach(h)) {
            self->pages = pages;
            self->status = status;
            self->view = pane;
            frame = &self->legacy;
        } else if (!status && !pages.result)
            frame = self->Frame();
        if (!frame || !self->bar.Build(*frame) ||
            (self->view && !SetWindowSubclass(pane, Part, key, DWORD_PTR(self))) ||
            (status && !SetWindowSubclass(status, Part, key, DWORD_PTR(self))) ||
            (pages.result && (!SetWindowSubclass(pages.grid, Part, key, DWORD_PTR(self)) ||
                              !SetWindowSubclass(pages.design, Part, key, DWORD_PTR(self)))) ||
            !SetWindowSubclass(h, Proc, key, DWORD_PTR(self))) {
            if (self->bar.GetSafeHwnd())
                self->bar.DestroyWindow();
            delete self;
            return;
        }
        ++self->depth;
        self->Sync();
        if (!--self->depth && self->ending)
            delete self;
    }
};
} // namespace styler::mfc
