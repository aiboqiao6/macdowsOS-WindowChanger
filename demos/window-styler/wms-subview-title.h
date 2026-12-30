#pragma once
#include "native-display-events.h"
#include <atlbase.h>
#include <atlcomcli.h>
#include <commctrl.h>
#include <string>
#include <memory>
#include <string_view>
#include "native-toolbar-lights.h"
#include "wms-mapped-buttons.h"

// For local WMS views with no writable caption row. The host supplies the
// same script functions as the originals. Release before replacing objects.
namespace macdows {
// In a windowless ActiveX view the native frame can lose activation while
// the focused skin element stays the same. Bind the generated appearance
// callback to its own frame (on the hosting STA) until the view unloads.
class WmsViewActivation final {
    HWND frame{};
    ATL::CComPtr<IDispatch> action;
    static bool apply(IDispatch* script, bool active) {
        ATL::CComPtr<IDispatch> keep(script);
        ATL::CComVariant value(active ? 1 : 0);
        DISPPARAMS args{&value, nullptr, 1, 0};
        return SUCCEEDED(keep->Invoke(DISPID_VALUE, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD,
                                      &args, nullptr, nullptr, nullptr));
    }
    static LRESULT CALLBACK input(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<WmsViewActivation*>(data);
        if (msg == WM_NCDESTROY) self.detach();
        else if (msg == WM_ACTIVATE) apply(self.action, LOWORD(w) != WA_INACTIVE);
        return DefSubclassProc(h, msg, w, l);
    }
  public:
    WmsViewActivation() = default;
    WmsViewActivation(const WmsViewActivation&) = delete;
    WmsViewActivation& operator=(const WmsViewActivation&) = delete;
    ~WmsViewActivation() { detach(); }
    bool attach(HWND h, IDispatch* script) {
        if (frame || !script || !h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() ||
            !SetWindowSubclass(h, input, UINT_PTR(this), DWORD_PTR(this))) return false;
        frame = h;
        action = script;
        if (apply(script, GetActiveWindow() == h)) return true;
        detach();
        return false;
    }
    void detach() {
        if (frame) RemoveWindowSubclass(frame, input, UINT_PTR(this));
        frame = nullptr;
        action.Release();
    }
};

// Keep one per registered owned view in the primary STA site. The host
// dispatches only after returning from WMS and checking for native views.
// A queued ticket never keeps a replaced script document alive.
class WmsOwnedRequest final {
    struct Pending {
        ATL::CComPtr<IDispatch> acknowledge;
    };
    std::wstring target;
    std::shared_ptr<Pending> latest;

  public:
    using Ticket = std::weak_ptr<Pending>;
    explicit WmsOwnedRequest(std::wstring id) : target(std::move(id)) {}
    WmsOwnedRequest(const WmsOwnedRequest &) = delete;
    WmsOwnedRequest &operator=(const WmsOwnedRequest &) = delete;
    void reset() {
        latest.reset();
    }
    bool current(const Ticket &ticket) const {
        return latest && ticket.lock() == latest;
    }
    bool opening(const Ticket &ticket) const {
        return current(ticket) && latest->acknowledge.p;
    }

    HRESULT receive(const DISPPARAMS &args, Ticket &ticket) {
        if (args.cArgs != 3 || args.cNamedArgs || !args.rgvarg)
            return DISP_E_BADPARAMCOUNT;
        const auto &fn = args.rgvarg[0], &state = args.rgvarg[1], &id = args.rgvarg[2];
        if (id.vt != VT_BSTR || !id.bstrVal || target.empty() ||
            std::wstring_view(id.bstrVal, SysStringLen(id.bstrVal)) != target || state.vt != VT_BSTR ||
            !state.bstrVal || fn.vt != VT_DISPATCH || !fn.pdispVal)
            return DISP_E_TYPEMISMATCH;
        const std::wstring_view value(state.bstrVal, SysStringLen(state.bstrVal));
        if (value != L"true" && value != L"false")
            return DISP_E_TYPEMISMATCH;
        std::shared_ptr<Pending> next;
        try {
            next = std::make_shared<Pending>();
        } catch (const std::bad_alloc &) {
            return E_OUTOFMEMORY;
        }
        if (value == L"true")
            next->acknowledge = fn.pdispVal;
        latest.swap(next);
        ticket = latest;
        return S_OK;
    }

    // Call after the owned window actually closes. Consume first because
    // invoking a skin preference callback can synchronously reenter the site.
    HRESULT closed(const Ticket &ticket) {
        if (!current(ticket))
            return S_FALSE;
        auto done = std::move(latest);
        if (!done->acknowledge)
            return S_OK;
        DISPPARAMS empty{};
        return done->acknowledge->Invoke(DISPID_VALUE, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &empty, nullptr,
                                         nullptr, nullptr);
    }
};

class WmsSubviewTitle final {
    HWND bands{}, bar{}, body{}, ownerFrame{};
    std::wstring buttonLabel;
    int requiredWidth{}, requiredHeight{};
    styler::NativeToolbarLights lamps{12};
    UINT imageDpi{}, measuredDpi{};
    UINT id{}, pressedCommand{};
    WPARAM pressedIndex{};
    std::unique_ptr<WmsMappedButtons> mapped;
    UINT second() const {
        return mapped ? mapped->minimizeId : 0;
    }
    ATL::CComPtr<IDispatch> part, group, button, command;
    bool active{}, changing{}, mouseDown{}, cancelled{};
    bool releasing{}, pendingBands{};
    unsigned missing{}, enabledBeforeDelete{};

    // Toolbar children may miss activation or enable changes on the owner.
    // Watch through capture release, even if the owner returns immediately.
    HWND pressedFrame{}, pressedBands{};
    void stopWatching() {
        if (pressedFrame)
            RemoveWindowSubclass(pressedFrame, ownerInput, UINT_PTR(this));
        if (pressedBands)
            RemoveWindowSubclass(pressedBands, ownerInput, UINT_PTR(this));
        pressedFrame = pressedBands = nullptr;
    }
    // SetWindowPos may change visibility without WM_SHOWWINDOW. Watch
    // the committed flags on the toolbar and both of its ancestors.
    static bool visibilityChanged(UINT msg, WPARAM wp, LPARAM lp) {
        return (msg == WM_SHOWWINDOW && !wp) ||
               (msg == WM_WINDOWPOSCHANGED && lp &&
                (reinterpret_cast<const WINDOWPOS *>(lp)->flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)));
    }
    // The frame can move directly, without an interactive move loop.
    // Only observe window messages for the duration of the gesture.
    static bool interrupted(UINT msg, WPARAM wp, LPARAM lp) {
        if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && wp == VK_ESCAPE)
            return true;
        if (msg != WM_WINDOWPOSCHANGED || !lp)
            return false;
        constexpr UINT unchanged = SWP_NOMOVE | SWP_NOSIZE;
        return (reinterpret_cast<const WINDOWPOS *>(lp)->flags & unchanged) != unchanged;
    }
    static bool appearanceChanged(UINT msg) {
        return styler::TitleDisplayChanged(msg) || msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE ||
               msg == WM_SETTINGCHANGE || msg == WM_DPICHANGED || msg == WM_DPICHANGED_BEFOREPARENT ||
               msg == WM_DPICHANGED_AFTERPARENT;
    }
    static LRESULT CALLBACK ownerInput(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
        const auto *style = msg == WM_STYLECHANGED ? reinterpret_cast<const STYLESTRUCT *>(lp) : nullptr;
        const DWORD mask = int(wp) == GWL_EXSTYLE ? WS_EX_LAYOUTRTL : (WS_DISABLED | WS_VISIBLE);
        if (msg == WM_CANCELMODE || msg == WM_NCDESTROY || appearanceChanged(msg) || msg == WM_SIZE ||
            msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE || interrupted(msg, wp, lp) ||
            (msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) || ((msg == WM_ACTIVATEAPP || msg == WM_ENABLE) && !wp) ||
            visibilityChanged(msg, wp, lp) || (style && ((style->styleOld ^ style->styleNew) & mask))) {
            auto &title = *reinterpret_cast<WmsSubviewTitle *>(data);
            title.cancelled = true;
            title.stopWatching();
            if (title.bar && GetCapture() == title.bar)
                SendMessageW(title.bar, WM_CANCELMODE, 0, 0);
        }
        return DefSubclassProc(w, msg, wp, lp);
    }
    void beginPress(LPARAM location) {
        stopWatching();
        mouseDown = true;
        cancelled = true;
        pressedCommand = 0;
        if (changing || !active || !IsWindowVisible(bar) || !IsWindowEnabled(bands))
            return;
        // Use the toolbar's own hit and command identity. A disabled Close
        // must not suppress a different, enabled Minimize command.
        const auto hit = MAKEPOINTS(location);
        POINT point{hit.x, hit.y};
        const auto index = SendMessageW(bar, TB_HITTEST, 0, LPARAM(&point));
        TBBUTTON key{};
        if (index < 0 || !SendMessageW(bar, TB_GETBUTTON, index, LPARAM(&key)) || !(key.fsState & TBSTATE_ENABLED) ||
            (key.fsState & TBSTATE_HIDDEN))
            return;
        pressedCommand = UINT(key.idCommand);
        pressedIndex = WPARAM(index);
        pressedFrame = GetParent(bands);
        pressedBands = bands;
        if (!IsWindowEnabled(pressedFrame) ||
            !SetWindowSubclass(pressedFrame, ownerInput, UINT_PTR(this), DWORD_PTR(this)) ||
            !SetWindowSubclass(pressedBands, ownerInput, UINT_PTR(this), DWORD_PTR(this))) {
            stopWatching();
            return;
        }
        cancelled = false;
    }
    // Hit testing only. The native toolbar owns the button layout, including
    // padding. Screen input goes back to the top-level window unchanged.
    bool dragHit(HWND window, LPARAM location) const {
        if (changing || !active || window != bar || (mouseDown && !cancelled) || !IsWindowVisible(window) ||
            !IsWindowEnabled(window) || !IsWindowEnabled(bands) || !IsWindowEnabled(ownerFrame) ||
            GetParent(window) != bands || GetParent(bands) != ownerFrame)
            return false;
        const auto screen = MAKEPOINTS(location);
        POINT point{screen.x, screen.y};
        RECT client{};
        return ScreenToClient(window, &point) && GetClientRect(window, &client) && PtInRect(&client, point) &&
               int(SendMessageW(window, TB_HITTEST, 0, LPARAM(&point))) < 0;
    }
    bool revoked(UINT msg, WPARAM wp, LPARAM lp) const {
        constexpr auto mask = TBSTATE_ENABLED | TBSTATE_HIDDEN;
        if (msg == TB_SETBUTTONINFOA || msg == TB_SETBUTTONINFOW) {
            // Both encodings have the same fixed fields. No string access.
            const auto *info = reinterpret_cast<const TBBUTTONINFOW *>(lp);
            return info && info->cbSize == sizeof(*info) &&
                   wp == ((info->dwMask & TBIF_BYINDEX) ? pressedIndex : pressedCommand) &&
                   (((info->dwMask & TBIF_STATE) && (info->fsState & mask) != TBSTATE_ENABLED) ||
                    ((info->dwMask & TBIF_COMMAND) && UINT(info->idCommand) != pressedCommand));
        }
        return wp == pressedCommand &&
               ((msg == TB_ENABLEBUTTON && !LOWORD(lp)) || (msg == TB_HIDEBUTTON && LOWORD(lp)) ||
                (msg == TB_SETSTATE && (lp & mask) != TBSTATE_ENABLED));
    }
    static LRESULT CALLBACK input(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR token, DWORD_PTR data) {
        auto &title = *reinterpret_cast<WmsSubviewTitle *>(data);
        if (msg == TB_DELETEBUTTON && !title.changing) {
            TBBUTTON old{};
            if (!SendMessageW(window, TB_GETBUTTON, wp, LPARAM(&old)))
                return FALSE;
            const unsigned bit = UINT(old.idCommand) == title.id                           ? 1u
                                 : title.second() && UINT(old.idCommand) == title.second() ? 2u
                                                                                           : 0u;
            if (!bit)
                return DefSubclassProc(window, msg, wp, lp);
            DWORD_PTR live{};
            if (title.mouseDown || title.releasing) {
                SendMessageW(window, WM_CANCELMODE, 0, 0);
                if (!GetWindowSubclass(window, input, token, &live) || live != data)
                    return FALSE;
            }
            const auto result = DefSubclassProc(window, msg, wp, lp);
            if (!result || !GetWindowSubclass(window, input, token, &live) || live != data)
                return result;
            title.missing |= bit;
            if (old.fsState & TBSTATE_ENABLED)
                title.enabledBeforeDelete |= bit;
            else
                title.enabledBeforeDelete &= ~bit;
            title.queueLayout();
            return result;
        }
        if (title.missing && !title.changing && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
            title.changing = true;
            if (!title.restoreLights())
                title.clear();
            title.changing = false;
            if (title.bar != window)
                return 0;
        }
        if (msg == WM_STYLECHANGING && int(wp) == GWL_EXSTYLE && lp) {
            // A skin may copy the parent's mirrored layout to every child.
            // Keep this toolbar left-to-right before USER32 commits the style.
            auto &style = *reinterpret_cast<STYLESTRUCT *>(lp);
            if (style.styleNew & WS_EX_LAYOUTRTL) {
                style.styleNew &= ~WS_EX_LAYOUTRTL;
                if (title.mouseDown || title.releasing)
                    SendMessageW(window, WM_CANCELMODE, 0, 0);
            }
            return DefSubclassProc(window, msg, wp, lp);
        }
        if (msg == WM_NCHITTEST && title.dragHit(window, lp))
            return HTCAPTION;
        if (msg == WM_NCLBUTTONDOWN && wp == HTCAPTION) {
            // The owner can rebuild the skin or close inside the move loop.
            if (!GetCapture() && title.dragHit(window, lp) && title.intact())
                return SendMessageW(title.ownerFrame, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, lp);
            return 0;
        }
        if ((title.mouseDown || title.releasing) && !title.cancelled && title.revoked(msg, wp, lp)) {
            title.cancelled = true;
            title.stopWatching();
            if (GetCapture() == window)
                SendMessageW(window, WM_CANCELMODE, 0, 0);
            if (!IsWindow(window))
                return 0;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
            if (title.releasing)
                return 0;
            title.beginPress(lp);
        } else if (msg == WM_LBUTTONUP) {
            // The toolbar releases capture before sending WM_COMMAND. A
            // modal round trip in that callback must still cancel the click.
            if (title.releasing)
                return 0;
            title.mouseDown = false;
            title.releasing = true;
            const auto result = DefSubclassProc(window, msg, wp, lp);
            DWORD_PTR live{};
            if (GetWindowSubclass(window, input, token, &live) && live == data) {
                title.releasing = false;
                title.stopWatching();
            }
            return result;
        } else if (msg == WM_NCDESTROY) {
            title.stopWatching();
            RemoveWindowSubclass(window, input, token);
            title.bar = nullptr;
        } else if ((title.mouseDown || title.releasing) &&
                   (msg == WM_CANCELMODE || (msg == WM_CAPTURECHANGED && !title.releasing) || appearanceChanged(msg) ||
                    (msg == WM_ENABLE && !wp) || visibilityChanged(msg, wp, lp) || interrupted(msg, wp, lp))) {
            title.cancelled = true;
            title.stopWatching();
            if ((appearanceChanged(msg) || visibilityChanged(msg, wp, lp) || interrupted(msg, wp, lp)) &&
                GetCapture() == window)
                SendMessageW(window, WM_CANCELMODE, 0, 0);
        }
        // An ordinary click may destroy the owner synchronously.
        return DefSubclassProc(window, msg, wp, lp);
    }

    static bool flag(IDispatch *item, LPCOLESTR name, bool value, bool write = false) {
        ATL::CComPtr<IDispatch> obj(item);
        if (!obj)
            return false;
        ATL::CComVariant v(value);
        if (write && FAILED(obj.PutPropertyByName(name, &v)))
            return false;
        ATL::CComVariant result;
        return SUCCEEDED(obj.GetPropertyByName(name, &result)) && result.vt == VT_BOOL &&
               (result.boolVal != VARIANT_FALSE) == value;
    }
    bool sameSource() const {
        if (mapped)
            return mapped->same();
        ATL::CComVariant count;
        ATL::CComPtr<IDispatch> owner(group);
        return owner && SUCCEEDED(owner.GetPropertyByName(L"buttonCount", &count)) && count.vt == VT_I4 &&
               count.lVal == 1;
    }
    bool original(bool available) const {
        if (mapped)
            return mapped->layers(!available) && flag(group, L"visible", true) && flag(group, L"enabled", true) &&
                   flag(button, L"enabled", available) && (!second() || flag(mapped->minimize, L"enabled", available));
        return flag(part, L"visible", available) && flag(group, L"visible", true) &&
               flag(group, L"enabled", available) && flag(button, L"enabled", available);
    }
    int index() const {
        if (!bar || !IsWindow(bands))
            return -1;
        // The host may renumber bands independently of toolbar commands.
        // Check the usual first slot directly. Only a displaced or removed
        // toolbar needs a lookup through the remaining children.
        REBARBANDINFOW info{REBARBANDINFOW_V6_SIZE};
        info.fMask = RBBIM_CHILD;
        if (SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&info)) && info.hwndChild == bar)
            return 0;
        const auto count = int(SendMessageW(bands, RB_GETBANDCOUNT, 0, 0));
        for (int at = 1; at < count; ++at)
            if (SendMessageW(bands, RB_GETBANDINFOW, at, LPARAM(&info)) && info.hwndChild == bar)
                return at;
        return -1;
    }
    // The parent may still be waiting for its first show. Each child
    // in the layout must nevertheless be present and locally visible.
    static bool shownChild(HWND child, HWND parent) {
        return child && GetParent(child) == parent && (GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE);
    }
    bool intact() const {
        REBARBANDINFOW content{REBARBANDINFOW_V6_SIZE};
        content.fMask = RBBIM_CHILD | RBBIM_STYLE;
        RECT client{}, strip{}, row{};
        SIZE required{};
        auto frame = GetParent(bands);
        return frame && frame == ownerFrame && GetAncestor(bands, GA_ROOT) == frame && shownChild(bands, frame) &&
               shownChild(bar, bands) && shownChild(body, bands) && !(GetWindowLongW(bands, GWL_STYLE) & CCS_VERT) &&
               IsWindowEnabled(bar) && SendMessageW(bar, TB_GETMAXSIZE, 0, LPARAM(&required)) && required.cx > 0 &&
               required.cy > 0 && GetClientRect(bar, &strip) && strip.right >= required.cx &&
               strip.bottom >= required.cy && !(GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) &&
               GetClientRect(frame, &client) && SendMessageW(bands, RB_GETBARHEIGHT, 0, 0) <= client.bottom &&
               SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&content)) && content.hwndChild == body &&
               SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) == 2 && SendMessageW(bands, RB_GETROWCOUNT, 0, 0) == 2 &&
               index() == 0 && !(GetWindowLongW(bar, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) && GetClientRect(bands, &row) &&
               row.right == client.right && strip.right == row.right &&
               SendMessageW(bar, TB_BUTTONCOUNT, 0, 0) == (second() ? 2 : 1) &&
               (!second() || (SendMessageW(bar, TB_COMMANDTOINDEX, second(), 0) == 1 &&
                              !SendMessageW(bar, TB_ISBUTTONHIDDEN, second(), 0))) &&
               SendMessageW(bar, TB_COMMANDTOINDEX, id, 0) == 0 && !SendMessageW(bar, TB_ISBUTTONHIDDEN, id, 0);
    }
    bool keepBodyRow(int at) {
        // Native rebar can transfer RBBS_BREAK to a new first band.
        // Put back only this bit on the very same original child.
        REBARBANDINFOW info{REBARBANDINFOW_V6_SIZE};
        info.fMask = RBBIM_STYLE | RBBIM_CHILD;
        if (!SendMessageW(bands, RB_GETBANDINFOW, at, LPARAM(&info)) || info.hwndChild != body)
            return false;
        if (info.fStyle & RBBS_BREAK)
            return true;
        info.fMask = RBBIM_STYLE;
        info.fStyle |= RBBS_BREAK;
        return SendMessageW(bands, RB_SETBANDINFOW, at, LPARAM(&info)) != 0;
    }
    bool applyDpi(UINT dpi) {
        if (!dpi)
            return false;
        if (imageDpi == dpi)
            return true;
        if (!lamps.Install(bar, dpi)) return false;
        imageDpi = dpi;
        const int slot = MulDiv(20, dpi, 96);
        const int pad = slot - MulDiv(12, dpi, 96);
        SendMessageW(bar, TB_SETPADDING, 0, MAKELPARAM(pad, pad));
        SendMessageW(bar, TB_SETBUTTONWIDTH, 0, MAKELPARAM(slot, slot));
        return SendMessageW(bar, TB_SETBUTTONSIZE, 0, MAKELPARAM(slot, slot)) != 0;
    }
    bool insert(HWND frame) {
        bar = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr,
                              WS_CHILD | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_NORESIZE | CCS_NOPARENTALIGN |
                                  CCS_NODIVIDER,
                              0, 0, 0, 0, bands, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!bar || !SetWindowSubclass(bar, input, 1, DWORD_PTR(this)))
            return false;
        // A mirrored rebar passes its direction to new child windows.
        // Only the private full-width toolbar needs physical left-to-right
        // order. Keep the rebar and the existing player view untouched.
        const auto style = GetWindowLongW(bar, GWL_EXSTYLE);
        if (style & WS_EX_LAYOUTRTL) {
            SetWindowLongW(bar, GWL_EXSTYLE, style & ~WS_EX_LAYOUTRTL);
            if (GetWindowLongW(bar, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
                return false;
        }
        SendMessageW(bar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SendMessageW(bar, TB_SETPARENT, WPARAM(frame), 0);
        if (!applyDpi(GetDpiForWindow(frame)))
            return false;
        // List mode can ignore the requested width for icons at elevated
        // DPI. Keep command names for accessibility without a text row.
        SendMessageW(bar, TB_SETMAXTEXTROWS, 0, 0);
        if (!insertLight(0, false) || (second() && !insertLight(1, false)))
            return false;
        SIZE size{};
        if (!SendMessageW(bar, TB_GETMAXSIZE, 0, LPARAM(&size)) || size.cx <= 0 || size.cy <= 0)
            return false;
        REBARBANDINFOW band{REBARBANDINFOW_V6_SIZE};
        band.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_ID;
        band.fStyle = RBBS_NOGRIPPER | RBBS_BREAK | RBBS_FIXEDSIZE;
        band.wID = id;
        band.hwndChild = bar;
        band.cxMinChild = size.cx;
        band.cyMinChild = size.cy;
        if (!SendMessageW(bands, RB_INSERTBANDW, 0, LPARAM(&band)))
            return false;
        if (!keepBodyRow(1))
            return false;
        measuredDpi = imageDpi;
        requiredWidth = size.cx;
        requiredHeight = int(SendMessageW(bands, RB_GETBARHEIGHT, 0, 0));
        return requiredHeight > 0;
    }
    bool insertLight(unsigned slot, bool enabled) {
        TBBUTTON key{};
        key.idCommand = int(slot ? second() : id);
        key.iBitmap = int(slot);
        key.fsStyle = BTNS_BUTTON;
        key.fsState = enabled ? TBSTATE_ENABLED : 0;
        key.iString = INT_PTR(slot ? mapped->minimizeLabel.c_str() : buttonLabel.c_str());
        return SendMessageW(bar, TB_INSERTBUTTONW, slot, LPARAM(&key)) != 0;
    }
    // A skin can empty all toolbars in a delete-until-empty loop. Wait
    // for its next paint or layout turn and restore only our missing keys.
    bool restoreLights() {
        for (unsigned slot = 0; missing && slot < 2; ++slot) {
            const unsigned bit = 1u << slot;
            if (!(missing & bit))
                continue;
            const auto at = SendMessageW(bar, TB_COMMANDTOINDEX, slot ? second() : id, 0);
            if (at < 0 && !insertLight(slot, active && (enabledBeforeDelete & bit)))
                return false;
            missing &= ~bit;
        }
        return true;
    }
    void disableLights() {
        SendMessageW(bar, TB_ENABLEBUTTON, id, FALSE);
        if (second())
            SendMessageW(bar, TB_ENABLEBUTTON, second(), FALSE);
    }
    bool retire(bool enable = true) {
        if (mapped) {
            return mapped->hide() && flag(button, L"enabled", false, true) &&
                   (!second() || flag(mapped->minimize, L"enabled", false, true)) && sameSource() && original(false) &&
                   intact() &&
                   (!enable || (SendMessageW(bar, TB_ENABLEBUTTON, id, TRUE) &&
                                (!second() || SendMessageW(bar, TB_ENABLEBUTTON, second(), TRUE))));
        }
        return flag(button, L"enabled", false, true) && flag(group, L"enabled", false, true) &&
               flag(part, L"visible", false, true) && original(false) && intact() &&
               (!enable || SendMessageW(bar, TB_ENABLEBUTTON, id, TRUE));
    }
    // Retain only the declaration during a temporary space shortage. A
    // removed toolbar cannot finish an old press on the replacement row.
    void removeRow(bool restore) {
        active = false;
        stopWatching();
        const bool ours = bar && IsWindow(bar);
        if (ours) {
            disableLights();
            SendMessageW(bar, WM_CANCELMODE, 0, 0);
            const auto at = index();
            if (at >= 0 && SendMessageW(bands, RB_DELETEBAND, at, 0) && at == 0)
                keepBodyRow(0);
            RemoveWindowSubclass(bar, input, 1);
            DestroyWindow(bar);
        }
        lamps.Clear();
        imageDpi = 0;
        missing = enabledBeforeDelete = 0;
        mouseDown = cancelled = releasing = false;
        bar = nullptr;
        if (restore)
            restoreOriginal();
    }
    void restoreOriginal() {
        if (mapped) {
            mapped->restore();
            flag(button, L"enabled", true, true);
            if (second())
                flag(mapped->minimize, L"enabled", true, true);
        } else {
            flag(button, L"enabled", true, true);
            flag(group, L"enabled", true, true);
            flag(part, L"visible", true, true);
        }
    }
    void clear() {
        if (bands)
            RemoveWindowSubclass(bands, bandLayout, UINT_PTR(this));
        pendingBands = false;
        if (ownerFrame)
            RemoveWindowSubclass(ownerFrame, frameSize, UINT_PTR(this));
        ownerFrame = nullptr;
        removeRow(active);
        body = bands = nullptr;
        requiredWidth = requiredHeight = 0;
        buttonLabel.clear();
        mapped.reset();
        command.Release();
        button.Release();
        group.Release();
        part.Release();
    }

    // Use the same layout and command checks at first show and on return.
    void mount() {
        REBARBANDINFOW content{REBARBANDINFOW_V6_SIZE};
        content.fMask = RBBIM_CHILD | RBBIM_STYLE;
        if (!shownChild(bands, ownerFrame) || (GetWindowLongW(ownerFrame, GWL_STYLE) & WS_CAPTION) ||
            (GetWindowLongW(bands, GWL_STYLE) & CCS_VERT) || SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) != 1 ||
            SendMessageW(bands, RB_IDTOINDEX, id, 0) >= 0 ||
            !SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&content)) ||
            // A first band recreated from RB_GETBANDINFO can lack BREAK.
            // Only the previously validated body may regain it in insert().
            (!body && !(content.fStyle & RBBS_BREAK)) || !shownChild(content.hwndChild, bands) ||
            (body && body != content.hwndChild) || !sameSource() || !original(true)) {
            clear();
            return;
        }
        body = content.hwndChild;
        RECT client{};
        if (!insert(ownerFrame) || !GetClientRect(ownerFrame, &client)) {
            clear();
            return;
        }
        // On compact first show leave the original skin completely usable.
        // Keep the registration only; WM_SIZE will retry once both rows fit.
        if (!fits(client)) {
            removeRow(false);
            return;
        }
        ShowWindow(bar, SW_SHOWNOACTIVATE);
        if (!intact()) {
            clear();
            return;
        }
        active = true; // rollback must also undo a partial retirement
        if (!retire())
            clear();
    }
    // The toolbar and rebar provide the two minimum extents. Neither is
    // used to position a control; both placements remain native.
    bool fits(const RECT &client) const {
        return client.right >= requiredWidth && client.bottom >= requiredHeight;
    }
    void reconcileFrame(const RECT &client) {
        if (changing || !ownerFrame)
            return;
        const auto dpi = GetDpiForWindow(ownerFrame);
        if (bar && dpi && imageDpi != dpi) {
            changing = true;
            SendMessageW(bar, WM_CANCELMODE, 0, 0);
            const int at = index();
            SIZE size{};
            REBARBANDINFOW band{REBARBANDINFOW_V6_SIZE};
            band.fMask = RBBIM_CHILDSIZE;
            bool ready = at >= 0 && applyDpi(dpi) && SendMessageW(bar, TB_GETMAXSIZE, 0, LPARAM(&size)) &&
                         size.cx > 0 && size.cy > 0;
            if (ready) {
                band.cxMinChild = size.cx;
                band.cyMinChild = size.cy;
                ready = SendMessageW(bands, RB_SETBANDINFOW, at, LPARAM(&band)) != 0;
            }
            if (ready) {
                measuredDpi = imageDpi;
                requiredWidth = size.cx;
            } else
                removeRow(active);
            changing = false;
            if (!ready)
                return;
        }
        const bool framed = (GetWindowLongW(ownerFrame, GWL_STYLE) & WS_CAPTION) != 0;
        if (active) {
            const int needed = int(SendMessageW(bands, RB_GETBARHEIGHT, 0, 0));
            if (needed > 0)
                requiredHeight = needed;
            if (!framed && fits(client))
                return;
            changing = true;
            removeRow(true);
            changing = false;
            return;
        }
        if (bar || framed || pendingBands || (dpi == measuredDpi && !fits(client)) ||
            !SendMessageW(bands, RB_GETBANDCOUNT, 0, 0))
            return;
        changing = true;
        mount();
        changing = false;
    }
    // A skin can replay the stored band order without destroying either
    // child. Only reorder our own two-band layout, never unrelated rows.
    bool restoreOrder() {
        if (SendMessageW(bands, RB_GETBANDCOUNT, 0, 0) != 2)
            return false;
        const auto at = index();
        if (at == 0)
            return true;
        REBARBANDINFOW info{REBARBANDINFOW_V6_SIZE};
        info.fMask = RBBIM_CHILD;
        return at == 1 && SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&info)) && info.hwndChild == body &&
               SendMessageW(bands, RB_MOVEBAND, 1, 0);
    }
    // A hidden band still owns its index. Keep both native slots so
    // subsequent RB_SHOWBAND calls continue to address the same child.
    // While parked (bar && !active), only the original skin owns input.
    void reconcileBands() {
        REBARBANDINFOW info{REBARBANDINFOW_V6_SIZE};
        info.fMask = RBBIM_STYLE;
        if (!restoreLights() || !restoreOrder() || !SendMessageW(bands, RB_GETBANDINFOW, 0, LPARAM(&info))) {
            removeRow(active);
            return;
        }
        const bool hiddenTitle = (info.fStyle & RBBS_HIDDEN) != 0;
        info.fMask = RBBIM_STYLE | RBBIM_CHILD;
        if (!SendMessageW(bands, RB_GETBANDINFOW, 1, LPARAM(&info)) || info.hwndChild != body) {
            removeRow(active);
            return;
        }
        if (hiddenTitle || (info.fStyle & RBBS_HIDDEN)) {
            if (active) {
                active = false;
                SendMessageW(bar, WM_CANCELMODE, 0, 0);
                disableLights();
                restoreOriginal();
            }
            return;
        }
        if (!keepBodyRow(1) || !intact()) {
            removeRow(active);
        } else if (!active) {
            if (!sameSource() || !original(true)) {
                clear();
                return;
            }
            active = true;
            if (!retire())
                clear();
        }
    }
    // Do not insert a row inside the host's delete-all loop. Coalesce
    // structural changes until it has finished restoring the native bands.
    static UINT layoutMessage() {
        static const UINT message = RegisterWindowMessageW(L"Macdows.WmsSubviewTitle.Bands.v1");
        return message;
    }
    void queueLayout() {
        if (!pendingBands && layoutMessage())
            pendingBands = PostMessageW(bands, layoutMessage(), UINT_PTR(this), 0) != FALSE;
    }
    static LRESULT CALLBACK bandLayout(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR token, DWORD_PTR data) {
        auto &title = *reinterpret_cast<WmsSubviewTitle *>(data);
        if (msg == layoutMessage() && wp == token && msg) {
            if (!title.pendingBands)
                return 0;
            title.pendingBands = false;
            if (title.changing)
                return 0;
            RECT client{};
            if (title.active || title.bar) {
                title.changing = true;
                title.reconcileBands();
                title.changing = false;
            } else if (!IsIconic(title.ownerFrame) && shownChild(title.body, w) &&
                       SendMessageW(w, RB_GETBANDCOUNT, 0, 0) == 1 && GetClientRect(title.ownerFrame, &client)) {
                title.reconcileFrame(client);
            }
            return 0;
        }
        if (msg == WM_DESTROY) {
            title.detach();
            return DefSubclassProc(w, msg, wp, lp);
        }
        if (title.changing)
            return DefSubclassProc(w, msg, wp, lp);
        constexpr UINT structure = RBBIM_CHILD | RBBIM_STYLE | RBBIM_ID;
        const bool layoutWrite =
            lp && ((msg == RB_SETBANDINFOW && (reinterpret_cast<const REBARBANDINFOW *>(lp)->fMask & structure)) ||
                   (msg == RB_SETBANDINFOA && (reinterpret_cast<const REBARBANDINFOA *>(lp)->fMask & structure)));
        if (!layoutWrite && msg != RB_SHOWBAND && msg != RB_MOVEBAND && msg != RB_DELETEBAND && msg != RB_INSERTBANDA &&
            msg != RB_INSERTBANDW)
            return DefSubclassProc(w, msg, wp, lp);
        const auto result = DefSubclassProc(w, msg, wp, lp);
        DWORD_PTR live{};
        if (!result || !GetWindowSubclass(w, bandLayout, token, &live) || live != data || title.changing)
            return result;
        if ((title.active || title.bar) && title.index() < 0) {
            // USER32 leaves the removed child alive. Retire it and restore
            // the skin now, even when the next body arrives much later.
            title.changing = true;
            title.removeRow(title.active);
            title.keepBodyRow(0);
            title.changing = false;
        }
        title.queueLayout();
        if (title.active && (title.mouseDown || title.releasing))
            SendMessageW(title.bar, WM_CANCELMODE, 0, 0);
        return result;
    }
    static LRESULT CALLBACK frameSize(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR token, DWORD_PTR data) {
        if (msg == WM_DESTROY)
            reinterpret_cast<WmsSubviewTitle *>(data)->detach();
        const auto *style =
            msg == WM_STYLECHANGED && int(wp) == GWL_STYLE ? reinterpret_cast<const STYLESTRUCT *>(lp) : nullptr;
        const bool borderChanged = style && ((style->styleOld ^ style->styleNew) & WS_CAPTION);
        const auto result = DefSubclassProc(w, msg, wp, lp);
        // The host may have replaced its view or disposed the binding.
        DWORD_PTR live{};
        RECT client{};
        if ((borderChanged || msg == WM_DPICHANGED || (msg == WM_SIZE && wp != SIZE_MINIMIZED)) &&
            GetWindowSubclass(w, frameSize, token, &live) && live == data && !IsIconic(w) && GetClientRect(w, &client))
            reinterpret_cast<WmsSubviewTitle *>(data)->reconcileFrame(client);
        return result;
    }

  public:
    WmsSubviewTitle() = default;
    WmsSubviewTitle(const WmsSubviewTitle &) = delete;
    WmsSubviewTitle &operator=(const WmsSubviewTitle &) = delete;
    ~WmsSubviewTitle() {
        detach();
    }
    // attach/attachMapped report an accepted binding. A compact view may
    // still have the original controls until its first usable layout.
    HWND toolbar() const {
        return active ? bar : nullptr;
    }
    bool attach(HWND rebar, UINT commandId, LPCWSTR accessibleName, IDispatch *subview, IDispatch *onlyGroup,
                IDispatch *onlyButton, IDispatch *action) {
        return begin(rebar, commandId, accessibleName, subview, onlyGroup, onlyButton, action, nullptr);
    }
    bool attachMapped(HWND rebar, IDispatch *view, IDispatch *buttons, std::shared_ptr<const WmsMappedArt> art,
                      const WmsMappedKey &close, const WmsMappedKey &minimize = {}) {
        if (changing || ownerFrame || GetWindowThreadProcessId(rebar, nullptr) != GetCurrentThreadId())
            return false;
        auto binding = std::make_unique<WmsMappedButtons>();
        if (!binding->bind(view, buttons, std::move(art), close, minimize))
            return false;
        return begin(rebar, close.id, close.label, view, buttons, close.element, close.action, std::move(binding));
    }

  private:
    bool begin(HWND rebar, UINT commandId, LPCWSTR accessibleName, IDispatch *subview, IDispatch *onlyGroup,
               IDispatch *onlyButton, IDispatch *action, std::unique_ptr<WmsMappedButtons> binding) {
        if (changing || ownerFrame || !subview || !onlyGroup || !onlyButton || !action || !accessibleName ||
            !*accessibleName || !commandId || commandId > 0xffff ||
            GetWindowThreadProcessId(rebar, nullptr) != GetCurrentThreadId())
            return false;
        auto frame = GetAncestor(rebar, GA_ROOT);
        wchar_t cls[64]{};
        if (!frame || GetParent(rebar) != frame || !IsWindowEnabled(frame) || !IsWindowEnabled(rebar) ||
            !GetClassNameW(rebar, cls, ARRAYSIZE(cls)) || _wcsicmp(cls, REBARCLASSNAMEW))
            return false;
        buttonLabel = accessibleName;
        mapped = std::move(binding);
        changing = true;
        ownerFrame = frame;
        bands = rebar;
        id = commandId;
        part = subview;
        group = onlyGroup;
        button = onlyButton;
        command = action;
        if (SetWindowSubclass(frame, frameSize, UINT_PTR(this), DWORD_PTR(this)) &&
            SetWindowSubclass(bands, bandLayout, UINT_PTR(this), DWORD_PTR(this)))
            mount();
        else
            clear();
        changing = false;
        return ownerFrame != nullptr;
    }

  public:
    // Called by the owner after an in-place reapply of the same skin, or
    // a native band/layout change. Never carry a press across this event.
    bool refresh() {
        if (changing || !ownerFrame)
            return false;
        RECT client{};
        if (releasing)
            cancelled = true;
        if (bar && (pendingBands || missing)) {
            const bool wasActive = active;
            pendingBands = false;
            changing = true;
            reconcileBands();
            changing = false;
            if (!wasActive || !active)
                return active;
        }
        const bool mounted = active;
        if (!IsIconic(ownerFrame) && GetClientRect(ownerFrame, &client))
            reconcileFrame(client);
        if (!active || !mounted)
            return active;
        changing = true;
        if (intact() && sameSource()) {
            if (mouseDown || releasing)
                SendMessageW(bar, WM_CANCELMODE, 0, 0);
            // Dispatch is blocked by changing. Keep independent toolbar
            // permissions during a skin rewrite and skip clean setters.
            if (!original(false) && !retire(false))
                clear();
        } else
            clear();
        changing = false;
        return active;
    }
    void detach() {
        if (!changing && ownerFrame) {
            changing = true;
            clear();
            changing = false;
        }
    }
    // Forward WM_COMMAND from the current native toolbar only. Hold the
    // action locally: closing can synchronously destroy the entire site.
    bool handle(WPARAM wp, LPARAM lp) {
        const UINT requested = LOWORD(wp);
        if (!active || changing || (releasing && (cancelled || requested != pressedCommand)) || !requested ||
            (requested != id && requested != second()) || HIWORD(wp) || HWND(lp) != bar)
            return false;
        if (!intact() || !IsWindowVisible(bar) || !IsWindowEnabled(bands) ||
            !IsWindowEnabled(GetAncestor(bar, GA_ROOT)) || !SendMessageW(bar, TB_ISBUTTONENABLED, requested, 0) ||
            !sameSource() || !original(false))
            return false;
        ATL::CComPtr<IDispatch> action(requested == id ? command : mapped->minimizeAction);
        DISPPARAMS empty{};
        return SUCCEEDED(action->Invoke(DISPID_VALUE, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &empty, nullptr,
                                        nullptr, nullptr));
    }
};
} // namespace macdows
