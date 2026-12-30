#pragma once
#include "adapter-window-role.h"
#include "win32-mdi-title.h"
#include <oleacc.h>
#include <windowsx.h>
#include <atlbase.h>
#include <atlcomcli.h>
#include <new>

namespace styler::netui {
// A floating command bar paints its title above its work pane. Keep the
// native extent, docking, dropdown and drag surface. Only the original
// close command and the leading part of that existing row are replaced.
class Floating {
    using Dispatch = ATL::CComPtr<IDispatch>;
    using Variant = ATL::CComVariant;
    static constexpr UINT_PTR profile = 297;
    static constexpr long floatingPosition = 4, workPaneType = 25;
    static constexpr long noHide = 8; // msoBarNoChangeVisible
    HWND h{}, owner{}, document{};
    HANDLE process{};
    AdapterOwnerWatch watch;
    Dispatch bar;
    DISPID protectionId{DISPID_UNKNOWN};
    win32_mdi::Lights lights;
    RECT button{};
    unsigned depth{}, inputEpoch{};
    bool pendingProtect{}, mouseDown{}, deferred{};
    bool changing{true}, dead{}, retire{}, protectedBar{}, cancelled{}, painting{};

    static bool Get(IDispatch *from, LPCOLESTR key, Variant &result, Variant *arg = nullptr) {
        if (!from)
            return false;
        auto name = const_cast<LPOLESTR>(key);
        DISPID id{};
        if (FAILED(from->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &id)))
            return false;
        DISPPARAMS parameters{arg, nullptr, arg ? 1u : 0u, 0};
        return SUCCEEDED(from->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &parameters, &result,
                                      nullptr, nullptr));
    }
    static Dispatch Object(IDispatch *from, LPCOLESTR key, Variant *arg = nullptr) {
        Variant value;
        if (Get(from, key, value, arg) && value.vt == VT_DISPATCH)
            return Dispatch(value.pdispVal);
        return {};
    }
    static long Number(IDispatch *from, LPCOLESTR key) {
        Variant value;
        return Get(from, key, value) && SUCCEEDED(value.ChangeType(VT_I4)) ? value.lVal : -1;
    }
    static bool Protection(Dispatch &bar, long value) {
        Variant next(value);
        return bar && SUCCEEDED(bar.PutPropertyByName(L"Protection", &next)) && Number(bar, L"Protection") == value;
    }
    static bool ReturnClose(Dispatch &target) {
        const auto policy = Number(target, L"Protection");
        return policy >= 0 && (!(policy & noHide) || Protection(target, policy & ~noHide));
    }
    // Office can reject Protection writes while moving a pane between HWNDs.
    // Hold only the COM object until the document thread leaves that transaction.
    static UINT ReturnMessage() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.NetUI.ReturnClose.v1");
        return message;
    }
    static LRESULT CALLBACK ReturnOnce(HWND doc, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        const bool posted = msg == ReturnMessage() && w == id;
        if (posted || msg == WM_NCDESTROY) {
            RemoveWindowSubclass(doc, ReturnOnce, id);
            Dispatch pending;
            pending.Attach(reinterpret_cast<IDispatch *>(data));
            ATL::CComQIPtr<IAccessible> acc(pending);
            HWND current{};
            if (!acc || FAILED(WindowFromAccessibleObject(acc, &current)) || !current ||
                GetPropW(current, InlineProperty) != HANDLE(profile))
                ReturnClose(pending);
            if (posted)
                return 0;
        }
        return DefSubclassProc(doc, msg, w, l);
    }
    bool DeferReturn() {
        static LONG sequence{};
        const UINT_PTR id = static_cast<UINT_PTR>(InterlockedIncrement(&sequence));
        if (!ReturnMessage() || !SetWindowSubclass(document, ReturnOnce, id, DWORD_PTR(bar.p)))
            return false;
        if (!PostMessageW(document, ReturnMessage(), id, 0)) {
            RemoveWindowSubclass(document, ReturnOnce, id);
            return false;
        }
        bar.Detach();
        return true;
    }
    static bool Matches(IDispatch *candidate, HWND target) {
        ATL::CComQIPtr<IAccessible> acc(candidate);
        HWND found{};
        return acc && SUCCEEDED(WindowFromAccessibleObject(acc, &found)) && found == target;
    }
    bool Resolve() {
        // Resolve the native document model once. The localised label is
        // only a collection key. Both COM objects must map to this HWND.
        struct Search {
            Dispatch bars;
        } search;
        EnumChildWindows(
            document,
            [](HWND view, LPARAM data) -> BOOL {
                if (!IsWindowVisible(view) || GetWindowThreadProcessId(view, nullptr) != GetCurrentThreadId())
                    return TRUE;
                wchar_t cls[48]{};
                GetClassNameW(view, cls, ARRAYSIZE(cls));
                if (wcscmp(cls, L"_WwG") && wcscmp(cls, L"EXCEL7") && wcscmp(cls, L"paneClassDC"))
                    return TRUE;
                Dispatch model;
                if (FAILED(AccessibleObjectFromWindow(view, DWORD(OBJID_NATIVEOM), IID_PPV_ARGS(&model))) || !model)
                    return TRUE;
                auto &state = *reinterpret_cast<Search *>(data);
                auto app = Object(model, L"Application");
                state.bars = Object(app, L"CommandBars");
                return !state.bars;
            },
            LPARAM(&search));
        wchar_t text[512]{};
        if (!search.bars || !GetWindowTextW(h, text, ARRAYSIZE(text)))
            return false;
        Variant name(text), first(1L);
        bar = Object(search.bars, L"Item", &name);
        if (!bar || !Matches(bar, h)) {
            const long count = Number(search.bars, L"Count");
            for (long i = 1; i <= count; ++i) {
                Variant index(i);
                auto item = Object(search.bars, L"Item", &index);
                if (item && Number(item, L"Position") == floatingPosition && Matches(item, h)) {
                    bar = item;
                    break;
                }
            }
        }
        if (!bar || !Matches(bar, h) || Number(bar, L"Position") != floatingPosition || Number(bar, L"Type") != 0)
            return false;
        auto controls = Object(bar, L"Controls");
        if (Number(controls, L"Count") != 1)
            return false;
        auto content = Object(controls, L"Item", &first);
        return content && Number(content, L"Type") == workPaneType && Matches(content, h);
    }
    // The single work-pane HWND supplies the lower edge and side insets
    // of the host's existing header. Never infer a title from window width.
    bool Header(RECT &row, RECT &slot) const {
        RECT client{}, body{};
        HWND pane{};
        if (GetMenu(h) || !GetClientRect(h, &client))
            return false;
        for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            RECT r{};
            if (!(GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE) || !GetWindowRect(child, &r) || IsRectEmpty(&r))
                continue;
            if (pane || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId())
                return false;
            pane = child;
            body = r;
        }
        if (!pane)
            return false;
        MapWindowPoints(HWND_DESKTOP, h, reinterpret_cast<POINT *>(&body), 2);
        const int dpi = GetDpiForWindow(h);
        const int side = win32_mdi::LampWidth(dpi);
        const int inset = MulDiv(8, dpi, 96);
        // The host updates the work pane's width after its outer size.
        // Its top and leading inset stay valid throughout that transaction.
        const int edge = body.left;
        const int height = body.top - edge;
        if (dpi < 72 || edge < 0 || edge > side || height < side || height > 3 * side ||
            body.top >= client.bottom || body.right <= client.right / 2)
            return false;
        // Leave the whole trailing command area to the framework.
        row = {std::max(1, edge / 2), std::max(1, edge / 2), client.right - edge - 2 * height, body.top};
        const int y = (edge + body.top - side) / 2;
        slot = {inset, y, inset + side, y + side};
        return row.left <= slot.left && row.top <= y && row.right >= slot.right + 2 * side;
    }
    // Copy the host-rendered title, including its font, theme and baseline.
    // Use an offscreen buffer so an overlapping shift never erases the label.
    bool Paint(HDC dc) {
        RECT row{}, next{};
        const UINT dpi = GetDpiForWindow(h);
        if (!dc || !Header(row, next) || !lights.Prepare(dpi))
            return false;
        const int width = row.right - row.left, height = row.bottom - row.top;
        const int side = next.right - next.left, glyph = win32_mdi::LampHeight(dpi);
        const int shift = side + MulDiv(4, dpi, 96);
        const int saved = SaveDC(dc);
        if (!saved)
            return false;
        SetLayout(dc, 0);
        auto copy = CreateCompatibleDC(dc);
        auto bmp = CreateCompatibleBitmap(dc, width, height);
        auto old = copy && bmp ? SelectObject(copy, bmp) : nullptr;
        bool ok = old && BitBlt(copy, 0, 0, width, height, dc, row.left, row.top, SRCCOPY);
        if (ok) {
            // The left gutter is part of the original header. Repeat only
            // its empty column and leave the frame border untouched.
            ok = StretchBlt(dc, row.left, row.top, shift, height, copy, 0, 0, 1, height, SRCCOPY) &&
                 BitBlt(dc, row.left + shift, row.top, width - shift, height, copy, 0, 0, SRCCOPY);
            SelectObject(copy, InputEnabled() ? lights.dots[0] : lights.disabledDot);
            ok = ok && GdiAlphaBlend(dc, next.left, (next.top + next.bottom - glyph) / 2, side, glyph,
                                    copy, 0, 0, side, glyph, {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA});
        }
        if (old)
            SelectObject(copy, old);
        if (bmp)
            DeleteObject(bmp);
        if (copy)
            DeleteDC(copy);
        RestoreDC(dc, saved);
        if (ok)
            button = next;
        return ok;
    }
    bool Hit(LPARAM l) const {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        RECT client{}, row{}, slot{};
        if (!protectedBar || !Header(row, slot) || !EqualRect(&slot, &button) || !GetClientRect(h, &client))
            return false;
        if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
            pt.x = client.right - 1 - pt.x;
        return PtInRect(&button, pt);
    }
    bool Mount() {
        if (!Resolve() || retire || dead)
            return false;
        const auto policy = CurrentProtection();
        if (policy < 0 || (policy & noHide) || GetMenu(h) || !NetUIFloatingBar(h))
            return false;
        RECT row{}, slot{};
        if (IsWindowVisible(h) && !Header(row, slot))
            return false;
        protectedBar = Protection(bar, policy | noHide);
        if (!protectedBar && !retire && !dead && !IsWindowVisible(h) && ReturnMessage())
            pendingProtect = PostMessageW(h, ReturnMessage(), 0, 0) != FALSE;
        return (protectedBar || pendingProtect) && !retire && !dead && !GetMenu(h) &&
               SetPropW(h, InlineProperty, HANDLE(profile));
    }
    bool Release() {
        changing = true;
        bool ok = true;
        RemoveWindowSubclass(document, DocumentState, UINT_PTR(this));
        if (mouseDown && GetCapture() == h)
            ReleaseCapture();
        if (!dead) {
            RemoveWindowSubclass(h, Control, profile);
            if (GetPropW(h, InlineProperty) == HANDLE(profile))
                RemovePropW(h, InlineProperty);
            if (GetPropW(h, OwnerProperty) == owner)
                for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                    RemovePropW(h, key);
        }
        // Office may destroy just the HWND during WM_CLOSE and retain
        // the COM bar for the next opening. Always return its original bit.
        if (protectedBar && !ReturnClose(bar))
            ok = DeferReturn();
        if (!dead)
            InvalidateRect(h, nullptr, FALSE);
        watch.Stop();
        if (process)
            CloseHandle(process);
        delete this;
        return ok;
    }
    // The command bar is pinned for this lease. Resolve its property once,
    // including for client-only repaints that carry no style notification.
    long CurrentProtection() {
        if (!bar)
            return -1;
        if (protectionId == DISPID_UNKNOWN) {
            wchar_t key[] = L"Protection";
            LPOLESTR name = key;
            if (FAILED(bar->GetIDsOfNames(IID_NULL, &name, 1, LOCALE_USER_DEFAULT, &protectionId)))
                return -1;
        }
        DISPPARAMS args{};
        Variant value;
        if (FAILED(bar->Invoke(protectionId, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &args, &value,
                               nullptr, nullptr)) ||
            FAILED(value.ChangeType(VT_I4)))
            return -1;
        return value.lVal;
    }
    void RefreshProtection() {
        if (!protectedBar || changing || retire || dead)
            return;
        // A theme reload can restore the entire Office protection mask.
        // Reapply only our own bit, guarding synchronous Office callbacks.
        changing = true;
        const auto policy = CurrentProtection();
        if (policy >= 0 && !(policy & noHide)) {
            protectedBar = false;
            CancelInput();
            if (!dead && !retire && Matches(bar, h) && !retire && !GetMenu(h))
                protectedBar = Protection(bar, policy | noHide);
            if (!protectedBar)
                retire = true;
        }
        changing = false;
    }
    bool InputEnabled() const {
        return IsWindowEnabled(h) && IsWindowEnabled(document) && IsWindowVisible(document);
    }
    void CancelInput() {
        ++inputEpoch;
        cancelled = true;
        if (mouseDown && GetCapture() == h) {
            mouseDown = false;
            ReleaseCapture();
        }
    }
    // Office may cancel input on the document alone, including between
    // the press and release of a close gesture.
    static LRESULT CALLBACK DocumentState(HWND doc, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(doc, DocumentState, id);
        if (win32_mdi::TitleEscape(msg, w) || msg == WM_CANCELMODE || msg == WM_ENTERMENULOOP ||
            msg == WM_ENTERSIZEMOVE || (msg == WM_ACTIVATEAPP && !w) || (msg == WM_ENABLE && !w) ||
            (msg == WM_SHOWWINDOW && !w) ||
            (msg == WM_WINDOWPOSCHANGED && l && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW)) ||
            win32_mdi::TitlePaletteChanged(msg, w) || msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
            msg == WM_NCDESTROY)
            reinterpret_cast<Floating *>(data)->CancelInput();
        return DefSubclassProc(doc, msg, w, l);
    }
    void ClosePane() {
        if (!protectedBar || cancelled || retire)
            return;
        const auto epoch = inputEpoch;
        const auto policy = CurrentProtection();
        if (policy >= 0 && (policy & noHide) && Matches(bar, h) && epoch == inputEpoch && !cancelled && !retire &&
            !IsRectEmpty(&button) && InputEnabled() && IsWindowVisible(h) && GetWindow(h, GW_OWNER) == document &&
            NetUIFloatingBar(h))
            SendMessageW(h, WM_CLOSE, 0, 0);
    }
    LRESULT DispatchMessageForBar(UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_NCDESTROY) {
            dead = retire = true;
            RemoveWindowSubclass(h, Control, profile);
        }
        if (changing || retire || painting)
            return DefSubclassProc(h, msg, w, l);
        if (deferred && w == 1 && msg == ReturnMessage()) {
            deferred = false;
            RECT row{}, slot{};
            if (!Header(row, slot))
                retire = true;
            else
                InvalidateRect(h, &row, FALSE);
            return 0;
        }
        if (pendingProtect && !w && msg == ReturnMessage()) {
            pendingProtect = false;
            const auto policy = CurrentProtection();
            if (policy >= 0 && !(policy & noHide) && Matches(bar, h) && !retire && !GetMenu(h))
                protectedBar = Protection(bar, policy | noHide);
            if (!protectedBar)
                retire = true;
            else
                InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && Hit(l)) {
            if (InputEnabled()) {
                cancelled = false;
                const auto epoch = inputEpoch;
                SetCapture(h);
                mouseDown = epoch == inputEpoch && !dead && !retire && !cancelled && GetCapture() == h;
                if (!mouseDown && GetCapture() == h)
                    ReleaseCapture();
            }
            return 0;
        }
        if (msg == WM_CAPTURECHANGED)
            mouseDown = false;
        if (msg == WM_LBUTTONUP && mouseDown) {
            mouseDown = false;
            if (GetCapture() == h) {
                const auto epoch = inputEpoch;
                ReleaseCapture();
                if (epoch == inputEpoch && !dead && !retire && Hit(l))
                    ClosePane();
            }
            return 0;
        }
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        const bool appearance = win32_mdi::TitlePaletteChanged(msg, w) || msg == WM_THEMECHANGED ||
                                msg == WM_DPICHANGED || msg == WM_STYLECHANGED || msg == WM_ENABLE;
        if (msg == WM_ENTERSIZEMOVE || msg == WM_SIZE || msg == WM_ENTERMENULOOP ||
            win32_mdi::TitleDismissed(msg, w, l) || appearance ||
            (msg == WM_WINDOWPOSCHANGED && l &&
             (reinterpret_cast<const WINDOWPOS *>(l)->flags & stationary) != stationary))
            CancelInput();
        const bool hiding = msg == WM_WINDOWPOSCHANGED && l &&
                            (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW);
        RECT dirty{}, row{}, slot{}, overlap{};
        const bool print = (msg == WM_PRINT || msg == WM_PRINTCLIENT) && w && (l & PRF_CLIENT);
        const bool paint = msg == WM_PAINT && GetUpdateRect(h, &dirty, FALSE);
        const bool refresh = (print || paint) && protectedBar && Header(row, slot) &&
                             (print || IntersectRect(&overlap, &dirty, &row));
        if (refresh || appearance)
            RefreshProtection();
        if (dead)
            return 0;
        if (refresh && paint)
            InvalidateRect(h, &row, FALSE);
        painting = refresh;
        const auto result = DefSubclassProc(h, msg, w, l);
        painting = false;
        if (!dead && (hiding || ((msg == WM_STYLECHANGED || msg == WM_WINDOWPOSCHANGED) &&
                                 (!NetUIFloatingBar(h) || GetWindow(h, GW_OWNER) != document || GetMenu(h) ||
                                  (GetWindowLongW(h, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_SYSMENU))))))
            retire = true;
        if (!dead && !retire && protectedBar) {
            if (refresh) {
                auto dc = print ? reinterpret_cast<HDC>(w) : GetDC(h);
                if (!Paint(dc))
                    retire = true;
                if (!print && dc)
                    ReleaseDC(h, dc);
            } else if (appearance || msg == WM_SIZE) {
                InvalidateRect(h, nullptr, FALSE);
            } else if (paint && IsWindowVisible(h) && !Header(row, slot) && !deferred) {
                // A dock/resize can paint while replacing its child HWND.
                // Recheck once after that transaction, without a timer.
                SetRectEmpty(&button);
                deferred = ReturnMessage() && PostMessageW(h, ReturnMessage(), 1, 0);
                if (!deferred)
                    retire = true;
            }
        }
        return result;
    }
    static LRESULT CALLBACK Control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Floating *>(data);
        const bool busy = self.changing || self.depth || self.painting;
        if (msg == QueryMessage())
            return busy ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage()) {
            switch (Metric(w)) {
            case Metric::AdapterMode:
            case Metric::InlineKind:
                return profile;
            case Metric::InlineOriginalButtonsEnabled:
            case Metric::InlineOriginalButtonsVisible:
                return !self.protectedBar;
            case Metric::InlineWidth:
                return self.button.right - self.button.left;
            case Metric::InlineHeight:
                return self.button.bottom - self.button.top;
            case Metric::ButtonCenterX:
            case Metric::ButtonCenterY: {
                RECT r{};
                if (l || IsRectEmpty(&self.button) || !GetWindowRect(h, &r))
                    return 0;
                return Metric(w) == Metric::ButtonCenterX ? r.left + (self.button.left + self.button.right) / 2
                                                          : r.top + (self.button.top + self.button.bottom) / 2;
            }
            default:
                return 0;
            }
        }
        if (msg == DetachMessage()) {
            if (HWND(w) != self.owner || !self.watch.Matches(l))
                return 0;
            if (busy)
                return TransitionBusy;
            return self.Release() ? Acknowledged : 0;
        }
        if (self.watch.Take(msg, w, l)) {
            if (self.watch.ReleaseRequested() || !IsWindow(self.owner) ||
                WaitForSingleObject(self.process, 0) == WAIT_OBJECT_0) {
                if (busy)
                    self.watch.Defer();
                else
                    self.Release();
            }
            return 0;
        }
        ++self.depth;
        auto result = self.DispatchMessageForBar(msg, w, l);
        if (!--self.depth && !self.changing) {
            if (self.retire)
                self.Release();
            else
                self.watch.Resume();
        }
        return result;
    }

  public:
    static bool Eligible(const AdapterContextV1 *c) {
        if (!ValidContext(c) || c->adapterId != profile || !NetUIFloatingBar(c->window))
            return false;
        const auto h = c->window;
        return GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId() &&
               (GetWindowLongW(h, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU)) == WS_POPUP &&
               !(GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_NOACTIVATE)) &&
               (IsWindowVisible(h) || GetPropW(h, PendingShowProperty)) && !GetMenu(h) && !GetPropW(h, OwnerProperty) &&
               !GetPropW(h, InlineProperty);
    }
    static DWORD Attach(const AdapterContextV1 &c) {
        if (GetPropW(c.window, RequestProperty) != c.owner)
            return ERROR_NOT_SUPPORTED;
        auto s = new (std::nothrow) Floating;
        if (!s)
            return ERROR_NOT_ENOUGH_MEMORY;
        s->h = c.window;
        s->owner = c.owner;
        s->document = GetWindow(c.window, GW_OWNER);
        DWORD pid{};
        GetWindowThreadProcessId(c.owner, &pid);
        s->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (GetPropW(s->document, OwnerProperty) != c.owner || !s->process ||
            !s->watch.Start(c.window, s->process, c.owner) ||
            !SetWindowSubclass(c.window, Control, profile, DWORD_PTR(s)) ||
            !SetWindowSubclass(s->document, DocumentState, UINT_PTR(s), DWORD_PTR(s)) || !s->Mount() ||
            s->watch.ReleaseRequested() || GetPropW(c.window, RequestProperty) != c.owner ||
            !SetPropW(c.window, OwnerProperty, c.owner)) {
            s->Release();
            return ERROR_NOT_SUPPORTED;
        }
        s->changing = false;
        InvalidateRect(c.window, nullptr, FALSE);
        s->watch.Resume();
        return ERROR_SUCCESS;
    }
};
} // namespace styler::netui
