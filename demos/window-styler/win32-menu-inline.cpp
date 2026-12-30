// USER32 owns the nonclient layout. The leading row replaces the caption.
// A borrowed business row keeps the original popup handles, command
// indices and item data on the application's menu.
#include "adapter-api.h"
#include "native-dwm-caption.h"
#include "win32-frame-role.h"
#include "native-frame-link.h"
#include "adapter-owner-watch.h"
#include "native-dialog-presentation.h"
#include "native-caption-access.h"
#include "native-caption-frame.h"
#include "native-menu-paint.h"
#include "measured-candidate.h"
#include "native-zoom-menu.h"
#include "win32-awt-menu.h"
#include <windowsx.h>
#include "xui-caption.h"
#include "win32-ribbon-lane.h"
#include <bit>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace styler;
using native_frame::Role;
constexpr UINT_PTR profile = 301;
constexpr UINT first = NativeMenuRow::firstCommand, title = NativeMenuRow::titleCommand;
constexpr UINT help = title + 1, imageSlots = 4, maxSlots = help - first + 1;
constexpr UINT refreshFlags =
    SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED;
UINT Expire() {
    static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.MenuSelection.v1");
    return message;
}
// An empty menu frame or owned web view is provisional until the
// authorized show transition. Check native layout again before Bind().
Role EmptyFrameRole(HWND h) {
    const auto request = GetPropW(h, RequestProperty);
    if (!request || GetPropW(h, PendingShowProperty) != request || IsWindowVisible(h) || GetWindow(h, GW_CHILD) ||
        GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() ||
        GetClassLongPtrW(h, GCLP_HMODULE) != ULONG_PTR(GetModuleHandleW(nullptr)) ||
        GetClassLongW(h, GCL_STYLE) & CS_NOCLOSE ||
        GetWindowLongW(h, GWL_EXSTYLE) & ~(WS_EX_WINDOWEDGE | WS_EX_LAYOUTRTL | WS_EX_RTLREADING | WS_EX_RIGHT))
        return Role::None;
    const auto engine = GetModuleHandleW(L"EmbeddedBrowserWebView.dll");
    const DWORD style = GetWindowLongW(h, GWL_STYLE) & ~WS_CLIPSIBLINGS;
    const auto owner = GetWindow(h, GW_OWNER);
    if (!owner) {
        if (style != (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN))
            return Role::None;
        // Menu-free redraw surfaces are already classified by SurfaceCandidate.
        if (!GetMenu(h))
            return Role::None;
        if (engine)
            return Role::WebView2;
        // Before even the loader exists, identify only a plain Win32
        // menu surface. Do not infer a browser from its future contents.
        if (GetClassLongW(h, GCL_STYLE) || GetClassLongW(h, GCL_CBWNDEXTRA) || GetClassLongW(h, GCL_CBCLSEXTRA) ||
            GetClassLongPtrW(h, GCLP_HCURSOR) != ULONG_PTR(LoadCursorW(nullptr, IDC_ARROW)))
            return Role::None;
        return Role::Surface;
    }
    // A bare single-close frame has no menu to identify it. Require the
    // same host class and an actual SDK view on its managed owner.
    if (!engine || style != (WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN) || GetMenu(h) ||
        GetWindowThreadProcessId(owner, nullptr) != GetCurrentThreadId() ||
        GetClassWord(owner, GCW_ATOM) != GetClassWord(h, GCW_ATOM) || GetPropW(owner, OwnerProperty) != request ||
        GetPropW(owner, InlineProperty) != reinterpret_cast<HANDLE>(profile))
        return Role::None;
    auto view = FindWindowExW(owner, nullptr, L"Chrome_WidgetWin_0", nullptr);
    if (!view) {
        for (auto pane = FindWindowExW(owner, nullptr, L"Static", nullptr); pane;
             pane = FindWindowExW(owner, pane, L"Static", nullptr)) {
            view = native_frame::WebViewPaneHost(pane, GetCurrentThreadId());
            if (!view) {
                auto tab = native_frame::WebViewPaneChild(pane, GetCurrentThreadId(), WC_TABCONTROLW);
                if (tab)
                    view = native_frame::WebViewTabHost(tab, GetCurrentThreadId());
            }
            if (view)
                break;
        }
    }
    if (!view) {
        auto tabs = FindWindowExW(owner, nullptr, WC_TABCONTROLW, nullptr);
        if (tabs)
            view = native_frame::WebViewTabHost(tabs, GetCurrentThreadId());
    }
    return view && GetWindowThreadProcessId(view, nullptr) == GetCurrentThreadId() &&
                   GetClassLongPtrW(view, GCLP_HMODULE) == ULONG_PTR(engine)
               ? Role::WebView2
               : Role::None;
}
// A Forms MainMenu can contain direct WM_COMMAND items beside
// dropdowns. Use the borrowed menu path to keep source indices intact.
// Leave popup-only menus on their existing path.
bool FormsCommands(HWND window) {
    if (!native_frame::ClassicMenuStyle(window, false))
        return false;
    const HMENU menu = GetMenu(window);
    const int count = GetMenuItemCount(menu);
    if (count <= 0 || !NativeMenuRow::Accepts(menu, first, help))
        return false;
    for (int i = 0; i < count; ++i) {
        auto item = win32_mdi::Item();
        if (!GetMenuItemInfoW(menu, i, TRUE, &item))
            return false;
        if (!item.hSubMenu && !(item.fType & MFT_SEPARATOR) && item.wID && item.wID < 0xf000)
            return true;
    }
    return false;
}
bool ShowingMenuFrame(HWND window) {
    const auto owner = GetPropW(window, RequestProperty);
    return owner && GetPropW(window, PendingShowProperty) == owner && !IsWindowVisible(window) &&
           (!GetMenu(window) || GetMenuItemCount(GetMenu(window)) > 0) &&
           native_frame::ReservedFrameCandidate(window, true);
}
Role WindowRole(HWND window) {
    wchar_t name[256]{};
    GetClassNameW(window, name, ARRAYSIZE(name));
    // Do not fall through to a generic three-button frame while the
    // framework is still building a graphic page or a hidden helper.
    if (!wcscmp(name, L"WTWindow") && (!GetMenu(window) || GetMenuItemCount(GetMenu(window)) == 0))
        return native_frame::ScriptForm(window, name, false) ? Role::ScriptForm : Role::None;
    // A provisional ActiveX frame must wait for the hosted view.
    // Its menu alone does not establish ownership of the title.
    if (!GetWindow(window, GW_CHILD) && native_frame::AtlAxFrame(window, name, true))
        return Role::None;
    const auto role = native_frame::Classify(name, window);
    if ((role == Role::None || role == Role::Dialog) && native_frame::ClassicMenuStyle(window, role == Role::Dialog) &&
        (role != Role::Dialog || GetWindowLongPtrW(window, DWLP_DLGPROC)) &&
        native_frame::ClassicMenuBody(window, role == Role::Dialog))
        return Role::ClassicMenu;
    // Centered, font-bearing WTL dialogs can have the same style as a
    // page wizard. The wizard's own navigation template takes precedence.
    if ((role == Role::Dialog || (role == Role::PageWizard && !native_frame::PageWizardBody(window))) &&
        (native_frame::DataForm(window, false) || native_frame::KeyMapDialog(window, false)))
        return Role::FormDialog;
    if (role == Role::Dialog && native_frame::PlainCommandDialog(window, false))
        return Role::FormDialog;
    if ((role == Role::Dialog || role == Role::None || role == Role::PageWizard) &&
        native_frame::DynamicBodyDialog(window, role, false))
        return Role::FormDialog;
    if (role == Role::None &&
        (native_frame::DirectUIForm(window, name, false) || native_frame::MfcOwnedPage(window, name, false) ||
         native_frame::PtyOptions(window, false) || native_frame::RegisteredDataDialog(window, false)))
        return Role::FormDialog;
    if (role == Role::None && native_frame::PairedFormFrame(window, false))
        return Role::PairedForm;
    if (role == Role::None && native_frame::ScriptForm(window, name, false))
        return Role::ScriptForm;
    if (role == Role::None && native_frame::HtmlHelpFrame(window, name, false))
        return Role::HtmlHelp;
    if (role == Role::None && native_frame::WxNotebookFrame(window, name, false))
        return Role::WxNotebook;
    if (role == Role::None && windows_ribbon::SystemSlot(window))
        return native_frame::DirectUINavigation(window, true) ? Role::ShellNavigation : Role::WindowsRibbon;
    if (role == Role::None && native_frame::DirectPanel(window))
        return Role::DirectPanel;
    if (role == Role::None && native_frame::DirectUINavigation(window))
        return Role::ShellNavigation;
    if (role == Role::None && native_frame::DirectUIOperation(window, name))
        return Role::OperationStatus;
    if ((role == Role::None && native_frame::ReportFrame(window, name, false)) ||
        (role == Role::Dialog && native_frame::MenuReportDialog(window, false)))
        return Role::ReportFrame;
    if (role == Role::None && native_frame::CommandBarFrame(window, false))
        return Role::CommandBars;
    if (role == Role::None && native_frame::AtlAxFrame(window, name, false))
        return Role::AtlAx;
    if (native_frame::GlfwFrame(window, name, false))
        return Role::Glfw;
    if (native_frame::StaticQtDialog(window, name))
        return Role::StaticQtDialog;
    if (native_frame::QtSystemFrame(window, name))
        return Role::QtSystemFrame;
    if (native_frame::WinitCandidate(window, name))
        return Role::Winit;
    if (native_frame::TauriCandidate(window, name) && native_frame::TauriView(window))
        return Role::Tauri;
    if (role == Role::Forms && FormsCommands(window))
        return Role::ClassicMenu;
    if (role == Role::Forms && !GetMenu(window) && (IsWindowVisible(window) || GetPropW(window, PendingShowProperty)) &&
        native_frame::FormsBody(window))
        return Role::FormsBody;
    if (role == Role::None && native_frame::VclShape(window, name) && native_frame::VclReady(window))
        return measured::ClientPageTop(window) ? Role::None : Role::Vcl;
    if (role == Role::None && native_frame::XuiStyle(window) && native_frame::XuiTree(window))
        return Role::Xui;
    if (role == Role::None && native_frame::ThemeCandidate(window))
        return Role::Theme;
    if (role == Role::None && native_frame::ScrollTextFrame(window))
        return Role::ScrollText;
    if (role == Role::None && native_frame::FlutterCandidate(window, name) && native_frame::FlutterView(window))
        return Role::Flutter;
    if (role == Role::None && native_frame::ElectronSystemFrame(window, name))
        return Role::ElectronFrame;
    if (role == Role::None &&
        (native_frame::CefViewsFrame(window, name) || native_frame::ViewsDialogFrame(window, name)))
        return Role::ViewsFrame;
    if (role == Role::None && native_frame::WebViewFrame(window, false))
        return Role::WebView2;
    if (role == Role::None && native_frame::IslandFrame(window, false))
        return Role::IslandFrame;
    if (role == Role::None && native_frame::SurfaceCandidate(window, false))
        return Role::Surface;
    if (role == Role::None && (native_frame::ReservedFrameCandidate(window) || ShowingMenuFrame(window)))
        return Role::ReservedFrame;
    return role == Role::None ? EmptyFrameRole(window) : role;
}
bool TkClient(HWND window) {
    const auto client = FindWindowExW(window, nullptr, L"TkChild", nullptr);
    return client && GetWindowThreadProcessId(client, nullptr) == GetCurrentThreadId();
}
// Keep command identity even when a style change swaps yellow for green
// without changing the number of buttons. LayoutCommands adds measured placeholders.
constexpr UINT closeLight = 1, minimizeLight = 2, maximizeLight = 4;
constexpr UINT allLights = closeLight | minimizeLight | maximizeLight;
// Keep help independent from the three traffic lights. Only dialogs
// without min/max boxes expose a native question mark.
constexpr UINT helpSlot = 1u << (help - first);
// A NetUI document can replace its command dock with a system caption
// above a maximized MDI canvas. Only the top frame owns window commands.
// Standard MDI sessions and documents with a mergeable system menu stay out.
bool SeparateMdiCaption(HWND root, Role role) {
    const auto mdi = FindWindowExW(root, nullptr, L"MDIClient", nullptr);
    if (!mdi)
        return false;
    if (role != Role::ManagedFrame || GetPropW(root, AdapterProperty) != HANDLE(297) ||
        GetWindowThreadProcessId(mdi, nullptr) != GetCurrentThreadId() || !IsWindowVisible(mdi) ||
        FindWindowExW(root, mdi, L"MDIClient", nullptr))
        return true;
    const auto active = reinterpret_cast<HWND>(SendMessageW(mdi, WM_MDIGETACTIVE, 0, 0));
    constexpr DWORD mask = WS_CHILD | WS_MAXIMIZE | WS_SYSMENU;
    return !active || GetParent(active) != mdi || !IsWindowVisible(active) ||
           GetWindowThreadProcessId(active, nullptr) != GetCurrentThreadId() ||
           !(GetWindowLongW(active, GWL_EXSTYLE) & WS_EX_MDICHILD) ||
           (DWORD(GetWindowLongW(active, GWL_STYLE)) & mask) != (WS_CHILD | WS_MAXIMIZE);
}
// On a non-layered modal dialog WS_EX_TRANSPARENT controls sibling
// paint order. Keep click-through overlays and unrelated popups excluded.
bool PaintOrderedNotice(HWND h, DWORD style, DWORD ex) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME | DS_FIXEDSYS;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    constexpr DWORD extended = WS_EX_TRANSPARENT | WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    if ((style & ~transient) != frame || (ex & ~WS_EX_WINDOWEDGE) != extended)
        return false;
    unsigned icons{}, labels{}, checks{}, actions{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != GetCurrentThreadId() || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            if ((f & SS_TYPEMASK) == SS_ICON)
                ++icons;
            else if ((f & SS_TYPEMASK) == SS_LEFT)
                ++labels;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW) && (f & WS_TABSTOP)) {
            if ((f & BS_TYPEMASK) == BS_AUTOCHECKBOX)
                ++checks;
            else if ((f & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
                ++actions;
            else
                return false;
        } else
            return false;
    }
    return icons == 1 && labels == 5 && checks == 1 && actions == 1;
}
UINT ControlMask(HWND hwnd, Role role, bool retired, bool fixedPadding = false) {
    const DWORD style = DWORD(GetWindowLongW(hwnd, GWL_STYLE)) & ~(fixedPadding ? WS_THICKFRAME : 0);
    const DWORD ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (role == Role::Glfw && ((style & WS_POPUP) || GetWindow(hwnd, GW_CHILD) || !GetPropW(hwnd, L"GLFW")))
        return 0;
    if (((role == Role::Xui || role == Role::ScrollText) && (style & WS_POPUP)) ||
        (style & (WS_CHILD | WS_CAPTION)) != DWORD(retired ? WS_BORDER : WS_CAPTION) ||
        ((ex & WS_EX_NOACTIVATE) && role != Role::DirectPanel) ||
        ((ex & WS_EX_TRANSPARENT) && (role != Role::Dialog || !PaintOrderedNotice(hwnd, style | WS_CAPTION, ex))) ||
        ((ex & WS_EX_TOOLWINDOW) && role != Role::Vcl && role != Role::ManagedFrame && role != Role::QtFrame &&
         role != Role::ElectronFrame &&
         !(role == Role::FormDialog &&
           native_frame::UtilityDialogBody(hwnd, GetCurrentThreadId(), style | WS_CAPTION, retired))) ||
        SeparateMdiCaption(hwnd, role))
        return 0;
    if (ex & WS_EX_LAYERED) {
        DWORD flags{};
        if ((role != Role::Console && role != Role::DirectPanel) || !GetLayeredWindowAttributes(hwnd, nullptr, nullptr, &flags) || flags != LWA_ALPHA)
            return 0;
    }
    // Resizable SDM dialogs can retain the context-help flag even
    // though USER32 presents Maximize in place of the question mark.
    if (role == Role::Sdm && (style & WS_MAXIMIZEBOX))
        return native_frame::FixedStyle(hwnd, style, role) ? closeLight | maximizeLight : 0;
    const bool hasHelp = (ex & WS_EX_CONTEXTHELP) != 0;
    const bool quickHelp =
        role == Role::ManagedFrame && GetPropW(hwnd, AdapterProperty) == HANDLE(257) && !(ex & WS_EX_TOOLWINDOW);
    if (hasHelp && ((!quickHelp && role != Role::QtFrame && role != Role::FormDialog && role != Role::FormsBody &&
                     !native_frame::SystemDialog(role)) ||
                    (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))))
        return 0;
    if (native_frame::Awt(role) && !native_frame::AwtStyle(style, role))
        return 0;
    if (native_frame::Awt(role) || role == Role::QtFrame || role == Role::Xui || native_frame::SwitchableFrame(role) ||
        role == Role::Vcl || role == Role::ClassicMenu || role == Role::FormsBody ||
        (role == Role::Tk && TkClient(hwnd))) {
        if (!(style & WS_SYSMENU) || (role == Role::FormsBody && (style & WS_POPUP)))
            return 0;
        // A VCL, Qt, Electron or WPF tool caption exposes only Close, including floating forms
        // that keep the main form's min/max style bits when restyled.
        if (ex & WS_EX_TOOLWINDOW)
            return closeLight;
        return closeLight | (hasHelp ? helpSlot : 0) | (style & WS_MINIMIZEBOX ? minimizeLight : 0) |
               (style & WS_MAXIMIZEBOX ? maximizeLight : 0);
    }
    if (role == Role::Dialog && native_frame::ResizableDialogStyle(hwnd, style))
        return native_frame::DialogReady(hwnd) ? closeLight | (hasHelp ? helpSlot : 0) : 0;
    if (native_frame::Fixed(role)) {
        if (!native_frame::FixedStyle(hwnd, style, role))
            return 0;
        return closeLight | (style & WS_MINIMIZEBOX ? minimizeLight : 0) | (hasHelp ? helpSlot : 0);
    }
    constexpr DWORD required = WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    return (style & required) == required ? allLights : 0;
}
bool Conventional(HMENU bar) {
    const int count = GetMenuItemCount(bar);
    if (count < 1 || !win32_mdi::Row::ByCommand(bar))
        return false;
    for (int i = 0; i < count; ++i) {
        auto item = win32_mdi::Item();
        if (!GetMenuItemInfoW(bar, i, TRUE, &item) || item.fType || !item.hSubMenu || item.hbmpItem)
            return false;
    }
    for (UINT id = first; id <= title; ++id)
        if (GetMenuState(bar, id, MF_BYCOMMAND) != UINT(-1))
            return false;
    return true;
}
// These hosts retain an application-owned HMENU, including its original
// ordinals. AWT and Tk have their own peer and destruction contracts.
bool NativeBusinessMenu(Role role) {
    return role == Role::ReservedFrame || role == Role::ClassicMenu || role == Role::Surface ||
           role == Role::ReportFrame || role == Role::AtlAx || role == Role::Tauri || role == Role::WebView2 ||
           role == Role::Vcl || role == Role::ManagedFrame || role == Role::QtFrame || role == Role::ScriptForm;
}
bool WaitingForGlfwDecoration(HWND h, Role role) {
    return role == Role::Glfw && native_frame::GlfwCanvas(GetWindowLongW(h, GWL_STYLE));
}
// Positions below are evidence only. USER32 allocates the replacement
// controls on its leading menu row, independently of the old rectangles.
bool ConfirmSystemButtons(HWND h, Role role) {
    const bool pending = role == Role::ReservedFrame && ShowingMenuFrame(h);
    auto valid = [&] {
        if (role == Role::QtSystemFrame || role == Role::ScriptForm || role == Role::FormsBody)
            return WindowRole(h) == role && !GetPropW(h, chrome::OriginalTitleProperty);
        if (pending) return ShowingMenuFrame(h);
        return role == Role::DirectPanel ? native_frame::DirectPanel(h) : native_frame::ReservedFrameCandidate(h);
    };
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(h, WM_GETTITLEBARINFOEX, 0, LPARAM(&info));
    if (!valid() || IsRectEmpty(&info.rcTitleBar))
        return false;
    TITLEBARINFOEX stock{sizeof(stock)};
    DefWindowProcW(h, WM_GETTITLEBARINFOEX, 0, LPARAM(&stock));
    if (pending && !EqualRect(&info.rcTitleBar, &stock.rcTitleBar))
        return false;
    const auto center = [](const RECT &r) { return MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2); };
    if (SendMessageW(h, WM_NCHITTEST, 0, center(info.rcTitleBar)) != HTCAPTION)
        return false;
    for (int part : {2, 3, 5}) {
        const auto &button = info.rgrect[part];
        if ((role == Role::ScriptForm || role == Role::FormsBody || role == Role::ReservedFrame) && part != 5 &&
            !(GetWindowLongW(h, GWL_STYLE) & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))) {
            if (!IsRectEmpty(&button) || !IsRectEmpty(&stock.rgrect[part]))
                return false;
            continue;
        }
        // DWM and USER32 can round a scaled edge in opposite directions.
        // Only the visible native row can use this tolerance. Hit tests below
        // still have to identify the corresponding system command.
        const auto &expected = stock.rgrect[part];
        const LONG tolerance = !pending && role == Role::ReservedFrame ? MulDiv(1, GetDpiForWindow(h), 96) : 0;
        if (IsRectEmpty(&button) || IsRectEmpty(&expected) ||
            std::abs(button.left - expected.left) > tolerance || std::abs(button.right - expected.right) > tolerance ||
            std::abs(button.top - expected.top) > tolerance || std::abs(button.bottom - expected.bottom) > tolerance ||
            (info.rgstate[part] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)))
            return false;
        // DWM can own the input while USER32 returns HTCAPTION at the
        // center of a composed glyph. Require the exact stock reply there.
        const auto point = center(button);
        const auto actual = SendMessageW(h, WM_NCHITTEST, 0, point);
        // USER32 can report pre-composition button boxes while its own
        // hit testing already uses the wider DWM slots. Never use those
        // provisional boxes for placement or dispatch.
        if (pending) {
            if ((actual != HTCAPTION && actual != HTMINBUTTON && actual != HTMAXBUTTON && actual != HTCLOSE) ||
                actual != DefWindowProcW(h, WM_NCHITTEST, 0, point) || info.rgstate[part] != stock.rgstate[part])
                return false;
            continue;
        }
        if (actual != (part == 2   ? HTMINBUTTON
                       : part == 3 ? HTMAXBUTTON
                                   : HTCLOSE) &&
            (actual != HTCAPTION || DefWindowProcW(h, WM_NCHITTEST, 0, point) != HTCAPTION))
            return false;
    }
    return valid();
}

bool Candidate(const AdapterContextV1 *ctx) {
    if (!ValidContext(ctx) || ctx->adapterId != profile)
        return false;
    HWND h = ctx->window;
    const auto role = WindowRole(h);
    // Console APIs can report the client thread instead of the UI thread.
    if (role == Role::Console) {
        if (!native_frame::ConsoleFrame(h) || !IsWindowOnThread(h, GetCurrentThreadId()))
            return false;
    } else if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
        return false;
    if (role == Role::None || GetAncestor(h, GA_ROOT) != h || GetPropW(h, OwnerProperty) ||
        GetPropW(h, OwnerLeaseProperty) || GetPropW(h, InlineProperty) ||
        (!ControlMask(h, role, false) && !WaitingForGlfwDecoration(h, role)))
        return false;
    // EVENT_OBJECT_CREATE precedes the Windows peer's own subclass and
    // optional heavyweight MenuBar. Wait for the authorized show hook.
    if (role == Role::ReservedFrame || role == Role::DirectPanel) {
        // Borrow the original popups through NativeMenuRow. Its source
        // ordinals remain unchanged, including MNS_NOTIFYBYPOS menus.
        const auto source = GetMenu(h);
        if (role == Role::ReservedFrame && !IsWindowVisible(h) &&
            (GetPropW(h, RequestProperty) != ctx->owner || GetPropW(h, PendingShowProperty) != ctx->owner))
            return false;
        return (!source || NativeMenuRow::Accepts(source, first, title)) && ConfirmSystemButtons(h, role) &&
               source == GetMenu(h);
    }
    if (native_frame::Awt(role)) {
        if (!IsWindowVisible(h) && GetPropW(h, PendingShowProperty) != ctx->owner)
            return false;
        const auto menu = GetMenu(h);
        return !menu || (role == Role::AwtFrame && NativeMenuRow::Accepts(menu, first, title));
    }
    if (native_frame::SwitchableFrame(role) && GetPropW(h, chrome::OriginalTitleProperty))
        return false;
    if (role == Role::QtSystemFrame)
        return (IsWindowVisible(h) || GetPropW(h, PendingShowProperty) == ctx->owner) && ConfirmSystemButtons(h, role);
    if (role == Role::ScriptForm) {
        wchar_t cls[64]{};
        if (!GetClassNameW(h, cls, ARRAYSIZE(cls)))
            return false;
        if (!wcscmp(cls, L"WTWindow"))
            return (IsWindowVisible(h) || GetPropW(h, PendingShowProperty) == ctx->owner) &&
                   ConfirmSystemButtons(h, role);
    }
    if (NativeBusinessMenu(role) && GetMenu(h) && !NativeMenuRow::Accepts(GetMenu(h), first, title))
        return false;
    if (NativeBusinessMenu(role) || role == Role::ScrollText || native_frame::SwitchableFrame(role)) {
        if (IsWindowVisible(h) || GetPropW(h, PendingShowProperty) == ctx->owner)
            return true;
        // A controller snapshot can encounter complete, still-hidden frames.
        // Unlike the CREATE callback, this explicit before-show request can
        // commit a validated native layout before *any* show-related message.
        return (role == Role::Surface || role == Role::Tauri || role == Role::Winit) &&
               GetPropW(h, RequestProperty) == ctx->owner &&
               (reinterpret_cast<UINT_PTR>(GetPropW(h, InitialAppearanceProperty)) & BeforeShowFlag);
    }
    if (role == Role::WindowsRibbon)
        return IsWindowVisible(h) || GetPropW(h, PendingShowProperty) == ctx->owner;
    if (role == Role::Xui || role == Role::FormsBody)
        return true; // matched the client controls
    if (native_frame::Fixed(role))
        return native_frame::Ready(h, role);
    const auto menu = GetMenu(h);
    if (role == Role::Tk && TkClient(h))
        return !menu || NativeMenuRow::Accepts(menu, first, title);
    return menu && Conventional(menu);
}

// A toolkit can save the managed HWND style before fullscreen. That
// snapshot can contain the single border bit of our retired caption.
constexpr DWORD savedFrameMask =
    WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_POPUP;
// Some window_manager builds drop both bits on entry and set both on exit, even
// when the window did not originally allow maximizing.
constexpr DWORD flutterResize = WS_THICKFRAME | WS_MAXIMIZEBOX;

// A WUI workbench can change its sizing policy while fullscreen. Match
// the retired system border and menu, never reapply the old permissions.
// Other toolkits still have to restore their exact frame snapshot.
bool ReturnsToFrame(DWORD style, DWORD saved, bool workbench) noexcept {
    constexpr DWORD permissions = WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const DWORD mask = workbench ? savedFrameMask & ~permissions : savedFrameMask;
    return ((style ^ saved) & mask) == 0;
}

// No session or toolkit pointer outlives detach. This callback removes
// itself on the first framed style.
template <bool Workbench>
LRESULT CALLBACK ReturnSavedFrame(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR snapshot) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, ReturnSavedFrame<Workbench>, id);
    if (msg != WM_STYLECHANGING || w != WPARAM(GWL_STYLE) || !l)
        return DefSubclassProc(h, msg, w, l);
    return NativeCaptionFrame::AfterStyle(h, w, l, ReturnSavedFrame<Workbench>, id, snapshot, [&](STYLESTRUCT &style) {
        if (!(style.styleNew & (WS_CHILD | WS_CAPTION)) || !((style.styleOld ^ style.styleNew) & savedFrameMask))
            return;
        RemoveWindowSubclass(h, ReturnSavedFrame<Workbench>, id);
        if (ReturnsToFrame(style.styleNew, static_cast<DWORD>(snapshot), Workbench))
            style.styleNew |= WS_DLGFRAME;
    });
}

struct Binding;
using Owner = std::shared_ptr<Binding>;
LRESULT CALLBACK Control(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR) noexcept;

struct Binding {
    HWND root, owner;
    const Role role;
    const bool quickFrame;
    UINT slots{}, controls{};
    UINT frameRefreshes{}, captionPaints{};
    NativeCaptionFrame frame;
    DwmCaption dwmCaption;
    XuiCaption xuiCaption;
    std::shared_ptr<windows_ribbon::SystemToolbar> toolbar;
    winrt::com_ptr<IAccessible> hidden;
    AdapterOwnerWatch watch;
    native_frame::DialogPresentation dialogs;
    HANDLE process{};
    HMENU bar{}, leading{}, staging{};
    NativeMenuRow menus;
    mutable InitialZoomMenu zoomState;
    SystemZoomMenu zoomLoop;
    // The shared row only colors our owner-drawn items. Setting a menu-wide
    // brush there would recolor the application's ordinary text and popups.
    HBRUSH captionBrush{};
    COLORREF captionColor{CLR_INVALID}, captionText{CLR_INVALID};
    bool lastActive{};
    bool CaptionActive() const {
        WINDOWINFO info{sizeof(info)};
        return GetWindowInfo(root, &info) ? (info.dwWindowStatus & WS_ACTIVECAPTION) != 0 : GetActiveWindow() == root;
    }
    // A composition-only client has no redirected GDI surface. USER32
    // still owns the menu, input, measurement and accessible commands.
    // Publish its private row as an input-transparent bitmap in that exact
    // slot. Never create another menu or extend the frame for the bitmap.
    HWND menuImage{};
    UINT frameDpi{};
    LONG originalInset{};
    NativeMenuOrigin nativeOrigin;
    LONG fixedStroke{-1};
    LONG scriptClassicStroke{-1};
    UINT scriptClassicDpi{};
    HMENU sizePopup{};
    void ReturnSizeCommand() {
        // Undo only our own change to this exact system popup.
        auto popup = sizePopup;
        sizePopup = nullptr;
        if (popup && popup == GetSystemMenu(root, FALSE) &&
            (GetMenuState(popup, SC_SIZE, MF_BYCOMMAND) & MFS_DISABLED) == MFS_DISABLED)
            EnableMenuItem(popup, SC_SIZE, MF_BYCOMMAND | MF_ENABLED);
    }
    bool fixedZoomSlot{}, fixedPanel{}, sizingPicker{}, sizingForm{}, modelessPanel{}, systemDialog{}, ownedPage{}, scriptRow{};
    bool PanelSlots() const {
        return role == Role::Winit || scriptRow || fixedPanel || sizingPicker || sizingForm || modelessPanel ||
               systemDialog ||
               ownedPage || role == Role::Sdm ||
               nativeOrigin.tool || role == Role::StaticQtDialog || role == Role::IslandFrame;
    }
    bool RowSpace(UINT dpi, UINT mask) const {
        if (!dpi || width <= 0) return false;
        const int commands = std::popcount(mask & allLights) * win32_mdi::LampWidth(dpi);
        const int helpWidth = mask & helpSlot ? GetSystemMetricsForDpi(SM_CXSIZE, dpi) : 0;
        const int gutter = GetSystemMetricsForDpi(SM_CXMENUSIZE, dpi) + 2 * GetSystemMetricsForDpi(SM_CXEDGE, dpi);
        // USER32 pads the trailing title item. Leave a draggable portion
        // after the last command and never wrap a command to the next row.
        return width >= commands + MulDiv(8, dpi, 96) + helpWidth + gutter + GetSystemMetricsForDpi(SM_CXDRAG, dpi);
    }
    bool PanelLights(UINT dpi) const {
        if (!PanelSlots() || !RowSpace(dpi, allLights))
            return false;
        if (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
            return nativeOrigin.tool && (!menus.source || (role == Role::ManagedFrame && !link));
        if (nativeOrigin.tool)
            return false;
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        if (style & WS_CHILD)
            return false;
        // Keep the two unavailable commands visible on a resizable
        // close-only Forms caption. Allowed still checks the live style.
        if (sizingForm)
            return (style & WS_SYSMENU) != 0;
        // Static Qt wizards can be resizable even when only Close exists.
        // Do not turn either gray slot into a new system command.
        if (role == Role::StaticQtDialog)
            return (style & (WS_POPUP | WS_SYSMENU)) == (WS_POPUP | WS_SYSMENU);
        return sizingPicker ? native_frame::PickerStyle(style) : frame.fixedPadding || !(style & WS_THICKFRAME);
    }
    // The private help caption has no application menu below it. Reserve
    // space for the real help item and at least one title cell before
    // offering two unavailable lights in the same USER32 row.
    bool PrivateHelpRow() const {
        return systemDialog || role == Role::QtFrame || quickFrame || role == Role::Nui || role == Role::Sdm;
    }
    bool FullHelpRow(UINT dpi) const {
        if (!PrivateHelpRow() || !dpi)
            return false;
        return RowSpace(dpi, allLights | helpSlot);
    }
    bool BusinessRow() const {
        // Retain the source handle for handback even when USER32 has
        // no application items to lay out underneath the caption.
        return NativeMenuOrigin::HasBusinessRow(menus.source);
    }
    UINT LayoutCommands() const {
        const UINT commands = ControlMask(root, role, frame.retiredDialogFrame, frame.fixedPadding);
        // An SFML surface can drop WS_MAXIMIZEBOX after creation while
        // retaining the sizing border and a disabled system button.
        // Keep the title stable and let Allowed reject each missing action.
        const bool surfaceSlots = sfmlSurface && commands == (closeLight | minimizeLight) &&
                                  !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
        if ((role == Role::Winit || surfaceSlots || (scriptRow && !BusinessRow()) ||
             ((systemDialog || role == Role::Sdm) && (commands & closeLight) && !(commands & helpSlot))) &&
            commands && RowSpace(GetDpiForWindow(root), allLights))
            return allLights;
        if (commands == (closeLight | helpSlot) && FullHelpRow(GetDpiForWindow(root)))
            return allLights | helpSlot;
        if (commands == closeLight && PanelLights(GetDpiForWindow(root)))
            return allLights;
        // Native XAML island frames and input panels can be resizable with Maximize disabled.
        // Keep that measured third slot without granting a new command.
        return fixedZoomSlot && commands == (closeLight | minimizeLight) &&
                       (role == Role::DirectPanel || role == Role::IslandFrame || role == Role::Glfw || frame.fixedPadding ||
                        !(GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME)) &&
                       !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
                   ? allLights
                   : commands;
    }
    // A MessageBox can intentionally disable Close (e.g. Yes/No).
    // Keep its original default action and every command permission.
    // Only the trusted dialog template, never the text, identifies it.
    bool SystemNotice() const {
        if (GetClassLongPtrW(root, GCW_ATOM) != 32770 ||
            !native_frame::DialogProcedure(GetWindowLongPtrW(root, DWLP_DLGPROC), L"user32.dll"))
            return false;
        bool text = false, action = false;
        const auto tid = GetCurrentThreadId();
        for (HWND child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (GetWindowThreadProcessId(child, nullptr) != tid)
                return false;
            wchar_t name[32]{};
            if (!GetClassNameW(child, name, ARRAYSIZE(name)))
                return false;
            const DWORD style = GetWindowLongW(child, GWL_STYLE);
            if (!wcscmp(name, WC_STATICW)) {
                text |= (style & WS_VISIBLE) && (style & SS_TYPEMASK) != SS_ICON;
            } else if (!wcscmp(name, WC_BUTTONW)) {
                const int id = GetDlgCtrlID(child);
                if (id < IDOK || id > IDCONTINUE || (style & BS_TYPEMASK) > BS_DEFPUSHBUTTON)
                    return false;
                action |= (style & WS_VISIBLE) != 0;
            } else
                return false;
        }
        return text && action;
    }
    bool SelectionPanel() const {
        // Before first show IsWindowVisible also inspects the hidden parent.
        // Read each direct control's own style instead.
        constexpr DWORD focus = WS_VISIBLE | WS_TABSTOP;
        bool field = false;
        for (auto cls : {WC_COMBOBOXW, WC_EDITW, WC_LISTBOXW}) {
            for (HWND item = nullptr; (item = FindWindowExW(root, item, cls, nullptr));) {
                const DWORD style = GetWindowLongW(item, GWL_STYLE);
                if ((style & focus) == focus && (wcscmp(cls, WC_EDITW) || !(style & ES_READONLY)) &&
                    (wcscmp(cls, WC_LISTBOXW) || !(style & LBS_NOSEL))) {
                    field = true;
                    break;
                }
            }
            if (field)
                break;
        }
        if (!field)
            return false;
        unsigned actions = 0;
        for (HWND item = nullptr; (item = FindWindowExW(root, item, WC_BUTTONW, nullptr));) {
            const DWORD style = GetWindowLongW(item, GWL_STYLE);
            if ((style & focus) == focus && (style & BS_TYPEMASK) <= BS_DEFPUSHBUTTON && ++actions == 2)
                return true;
        }
        return false;
    }
    // TaskDialogIndirect uses one notification sink per command link.
    // Ordinary OK/Cancel prompts and hidden page controls are not choices.
    HWND CommandLinks() const {
        const auto body = FindWindowExW(root, nullptr, DirectUIContentWindowClass, nullptr);
        if (!body || GetWindow(root, GW_CHILD) != body || GetWindow(body, GW_HWNDNEXT) ||
            !native_frame::DialogProcedure(GetWindowLongPtrW(root, DWLP_DLGPROC), L"comctl32.dll"))
            return nullptr;
        unsigned links = 0;
        for (HWND sink = nullptr; (sink = FindWindowExW(body, sink, L"CtrlNotifySink", nullptr));) {
            if (!(GetWindowLongW(sink, GWL_STYLE) & WS_VISIBLE))
                continue;
            const auto button = FindWindowExW(sink, nullptr, WC_BUTTONW, nullptr);
            if (!button || GetWindowThreadProcessId(button, nullptr) != GetCurrentThreadId())
                continue;
            const DWORD style = GetWindowLongW(button, GWL_STYLE);
            const auto type = style & BS_TYPEMASK;
            if ((style & WS_VISIBLE) && (type == BS_COMMANDLINK || type == BS_DEFCOMMANDLINK) && ++links == 2)
                return body;
        }
        return nullptr;
    }
    // PropertySheet can be owned by a hidden application frame. Confirm
    // the real page, tab strip and standard actions instead of testing owner visibility.
    bool PropertyPanel() const {
        const auto tabs = FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr);
        if (!tabs || GetWindowThreadProcessId(tabs, nullptr) != GetCurrentThreadId() ||
            (GetWindowLongW(tabs, GWL_STYLE) & (WS_VISIBLE | TCS_OWNERDRAWFIXED)) != WS_VISIBLE ||
            !GetDlgItem(root, IDOK) || !GetDlgItem(root, IDCANCEL))
            return false;
        for (HWND page = nullptr; (page = FindWindowExW(root, page, L"#32770", nullptr));) {
            constexpr DWORD mask = WS_CHILD | WS_CAPTION | WS_POPUP | DS_CONTROL;
            if (GetWindowThreadProcessId(page, nullptr) == GetCurrentThreadId() &&
                (GetWindowLongW(page, GWL_STYLE) & mask) == (WS_CHILD | DS_CONTROL))
                return true;
        }
        return false;
    }
    // A native Chromium frame can submit the exact work area without
    // the resize margins once WS_DLGFRAME is retired. USER32 still
    // removes these margins from the maximized client. Restore only
    // the missing symmetric trim of this live, measured sizing frame.
    void RestoreMaximizedTrim(WINDOWPOS &pos) const {
        constexpr DWORD mask = WS_MAXIMIZE | WS_THICKFRAME | WS_CAPTION | WS_CHILD | WS_POPUP | WS_MAXIMIZEBOX;
        constexpr DWORD framed = WS_MAXIMIZE | WS_THICKFRAME | WS_BORDER | WS_MAXIMIZEBOX;
        if (!nativeOrigin.thick || !nativeOrigin.dpi || nativeOrigin.tool || menus.source ||
            pos.hwnd != root || (pos.flags & (SWP_NOSIZE | SWP_NOMOVE)) || GetMenu(root) != bar)
            return;
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        MONITORINFO monitor{sizeof(monitor)};
        if ((style & mask) != framed || !GetMonitorInfoW(MonitorFromWindow(root, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        const auto &work = monitor.rcWork;
        if (IsRectEmpty(&work) || pos.x != work.left || pos.y != work.top ||
            pos.cx != work.right - work.left || pos.cy != work.bottom - work.top)
            return;
        RECT trim{};
        const UINT dpi = GetDpiForWindow(root);
        if (!dpi || !AdjustWindowRectExForDpi(&trim, style, FALSE, GetWindowLongW(root, GWL_EXSTYLE), dpi) ||
            trim.left >= 0 || -trim.left != trim.right || trim.top >= 0 || -trim.top != trim.bottom)
            return;
        pos.x += trim.left;
        pos.y += trim.top;
        pos.cx += trim.right - trim.left;
        pos.cy += trim.bottom - trim.top;
    }
    bool sfmlSurface{}, alignedCanvas{}, interactiveMove{};
    RECT canvasBounds{};
    // A render host can reapply the same client rectangle with the
    // retired style, no menu and SWP_NOSENDCHANGING. It skips the usual
    // sizing callback. Correct only a frame refresh losing exactly the
    // caption inset, with all three other edges unchanged.
    bool RestoreCanvasInset(const WINDOWPOS &pos) {
        RECT now{};
        if (pos.hwnd != root || !GetWindowRect(root, &now)) return false;
        const RECT prior = canvasBounds;
        canvasBounds = now;
        // USER32 may strip SWP_SHOWWINDOW from an already visible frame.
        constexpr UINT refresh = SWP_NOZORDER | SWP_NOSENDCHANGING | SWP_NOACTIVATE | SWP_FRAMECHANGED;
        if ((pos.flags & refresh) != refresh || (pos.flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW)) ||
            now.left != prior.left || now.right != prior.right || now.bottom != prior.bottom || now.top <= prior.top ||
            stopped || changing || interactiveMove || clientFrame || !frame.retiredDialogFrame || !bar ||
            GetMenu(root) != bar || IsZoomed(root) || IsIconic(root) || !native_frame::PrivateCanvas(root))
            return false;
        const DWORD style = GetWindowLongW(root, GWL_STYLE), ex = GetWindowLongW(root, GWL_EXSTYLE);
        RECT plain{}, original{};
        if ((style & (WS_POPUP | WS_CHILD | WS_CAPTION)) != (WS_POPUP | WS_BORDER) ||
            !AdjustWindowRectEx(&plain, style, FALSE, ex) ||
            !AdjustWindowRectEx(&original, style | WS_CAPTION, FALSE, ex) ||
            plain.top - original.top != now.top - prior.top)
            return false;
        return SetWindowPos(root, nullptr, prior.left, prior.top, prior.right - prior.left, prior.bottom - prior.top,
                            SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE) != FALSE;
    }
    // Only translate the exact client-to-frame calls used by these
    // toolkits. Interactive sizing, snapping and outer layout stay native.
    void ToolkitClientBounds(WINDOWPOS &pos) const {
        constexpr UINT sizeOnly = SWP_NOMOVE | SWP_NOZORDER;
        constexpr UINT keepOrder = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE;
        constexpr UINT inner = keepOrder | SWP_NOMOVE;
        constexpr UINT place = SWP_NOCOPYBITS | SWP_NOACTIVATE;
        const bool aligned = alignedCanvas && (pos.flags == place || pos.flags == (inner | SWP_NOCOPYBITS) ||
                                              pos.flags == (keepOrder | SWP_NOCOPYBITS | SWP_NOSIZE));
        const bool sfml = sfmlSurface && pos.flags == sizeOnly;
        if (!aligned && !sfml && !(role == Role::Winit && (pos.flags & ~SWP_ASYNCWINDOWPOS) == inner))
            return;
        if (pos.hwnd != root || pos.cx <= 0 || pos.cy <= 0 || changing || interactiveMove || stopped || clientFrame ||
            !nativeOrigin.dpi || menus.source || !frame.retiredDialogFrame || GetMenu(root) != bar ||
            IsIconic(root) || IsZoomed(root))
            return;
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        if ((style & (WS_CAPTION | WS_CHILD)) != WS_BORDER || (sfml && (style & WS_POPUP)))
            return;
        RECT current{}, original{};
        if (sfml) {
            // SFML 2 uses AdjustWindowRect and never includes the menu.
            if (!AdjustWindowRect(&current, style, FALSE) || !AdjustWindowRect(&original, style | WS_CAPTION, FALSE))
                return;
        } else {
            const DWORD before = (style | WS_CAPTION) & ~(frame.fixedPadding ? WS_THICKFRAME : 0);
            const DWORD ex = GetWindowLongW(root, GWL_EXSTYLE);
            const UINT dpi = GetDpiForWindow(root);
            if (!dpi || !AdjustWindowRectExForDpi(&current, style, TRUE, ex, dpi) ||
                !AdjustWindowRectExForDpi(&original, before, FALSE, ex, dpi))
                return;
        }
        const LONG dx = original.right - original.left - (current.right - current.left);
        const LONG dy = original.bottom - original.top - (current.bottom - current.top);
        if (dx < 0 || dy <= 0 || pos.cx > INT_MAX - dx || pos.cy > INT_MAX - dy)
            return;
        if (aligned) {
            // SDL 2 moves a full client rectangle. SDL 3 can submit just
            // the origin with the zero-client trim, or just a new size.
            if (dx || original.bottom != current.bottom || original.left != current.left ||
                !native_frame::PrivateCanvas(root, CS_BYTEALIGNCLIENT))
                return;
            if (pos.flags & SWP_NOSIZE) {
                if (pos.cx != current.right - current.left || pos.cy != current.bottom - current.top)
                    return;
            } else if (pos.cx <= current.right - current.left || pos.cy <= current.bottom - current.top)
                return;
            if (!(pos.flags & SWP_NOMOVE)) {
                if (pos.y < INT_MIN + dy) return;
                pos.y -= dy;
            }
            if (pos.flags & SWP_NOSIZE) return;
        }
        pos.cx += dx;
        pos.cy += dy;
    }
    void CaptureSystemRow() {
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        sfmlSurface = role == Role::Surface && native_frame::SfmlSurface(root, style, false);
        constexpr DWORD clipped = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        alignedCanvas = (style & (clipped | WS_POPUP | WS_CHILD)) == clipped && !GetMenu(root) &&
                        native_frame::PrivateCanvas(root, CS_BYTEALIGNCLIENT);
        if (role == Role::ReservedFrame && (style & WS_POPUP) && native_frame::PrivateCanvas(root))
            GetWindowRect(root, &canvasBounds);
        // A sizing dialog (including the common file picker) uses the
        // same USER32 caption inset as its fixed counterpart.
        // A report dialog has its own menu under the system caption.
        // Keep both rows and the original padded frame around its controls.
        const bool reportDialog = role == Role::ReportFrame && GetClassLongPtrW(root, GCW_ATOM) == 32770 &&
                                  GetMenu(root) && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
        const bool dialog = role == Role::FormDialog || role == Role::Dialog || role == Role::Nui ||
                            role == Role::Sdm || reportDialog;
        const bool standard = role == Role::Surface || role == Role::Vcl || role == Role::ClassicMenu;
        const DWORD ex = GetWindowLongW(root, GWL_EXSTYLE);
        const bool simple = !(style & (WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CHILD)) &&
                            !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)) && !GetMenu(root);
        const auto formOwner = GetWindow(root, GW_OWNER);
        // Keep the dialog's own frame and client margins. A missing
        // command only reserves a disabled slot in an existing wide row.
        // A resizable dialog with all commands can also be classified
        // by its list and report controls. It still owns a system row
        // when no application menu was attached.
        systemDialog = (dialog || role == Role::ClassicMenu) && GetClassLongW(root, GCW_ATOM) == 32770 &&
                       (!formOwner || GetWindowThreadProcessId(formOwner, nullptr) == GetCurrentThreadId()) &&
                       !(style & WS_CHILD) && (style & WS_SYSMENU) && !GetMenu(root) && !(ex & WS_EX_TOOLWINDOW);
        // The role probe already validated the page controls. A hidden
        // owner may carry no caption of its own. Measure the page itself,
        // without borrowing its owner's command mask or menu.
        ownedPage = formOwner && simple && (style & WS_POPUP) && (style & WS_SYSMENU) &&
                    (role == Role::FormDialog || role == Role::Tk) &&
                    GetWindowThreadProcessId(formOwner, nullptr) == GetCurrentThreadId() &&
                    GetWindow(root, GW_CHILD);
        // Script GUIs may change from a fixed popup to an overlapped
        // resizable frame without replacing the HWND. Capture the actual
        // system row before changing any menu or style.
        if (role == Role::ScriptForm && !NativeMenuOrigin::HasBusinessRow(GetMenu(root))) {
            nativeOrigin.Capture(root, true);
            scriptRow = nativeOrigin.dpi && (nativeOrigin.thick || nativeOrigin.bodyRim);
            if (scriptRow && !nativeOrigin.thick) {
                fixedStroke = nativeOrigin.FixedStroke(root);
                if (fixedStroke < 0) {
                    nativeOrigin.CaptureClassic(root);
                    scriptClassicStroke = nativeOrigin.classicStroke;
                    scriptClassicDpi = nativeOrigin.dpi;
                }
            }
            return;
        }
        const bool standalone = simple && !formOwner;
        // DirectUIForm already checked the single body, notification sinks
        // and page structure. These hosts do not require CONTROLPARENT.
        if ((standalone || ownedPage) && role == Role::FormDialog) {
            wchar_t cls[32]{};
            if (GetClassNameW(root, cls, ARRAYSIZE(cls)) && !wcscmp(cls, DirectUIHostWindowClass))
                nativeOrigin.pageBody = FindWindowExW(root, nullptr, DirectUIContentWindowClass, nullptr);
        }
        const bool panel = standalone && !reportDialog && (ex & WS_EX_CONTROLPARENT);
        if (panel && dialog && (ex & WS_EX_DLGMODALFRAME) && !nativeOrigin.pageBody)
            nativeOrigin.pageBody = CommandLinks();
        const bool application = panel && (ex & WS_EX_APPWINDOW) &&
                                 (role == Role::FormsBody ||
                                  (role == Role::Vcl && GetWindow(root, GW_CHILD)));
        const bool property = panel && dialog && (ex & WS_EX_DLGMODALFRAME) &&
                              (FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr) ||
                               FindWindowExW(root, nullptr, WC_LISTVIEWW, nullptr) ||
                               FindWindowExW(root, nullptr, WC_TREEVIEWW, nullptr));
        // A dialog template can supply all fields after first show. Its
        // original frame and dialog manager already identify the panel.
        // Use the same disabled slots before and after population.
        const bool stockPanel = panel && dialog && (ex & WS_EX_DLGMODALFRAME) &&
                                GetClassLongPtrW(root, GCW_ATOM) == 32770;
        // An overlapped dialog can lack DS_MODALFRAME while retaining
        // invisible DWM margins. Keep its original USER32 client bounds.
        modelessPanel = panel && dialog && !(ex & (WS_EX_DLGMODALFRAME | WS_EX_LAYOUTRTL)) &&
                        !(style & (WS_POPUP | DS_CONTROL | DS_MODALFRAME)) &&
                        (style & (WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU) &&
                        GetClassLongPtrW(root, GCW_ATOM) == 32770 && GetWindowLongPtrW(root, DWLP_DLGPROC) &&
                        GetWindow(root, GW_CHILD);
        // DialogReady has already checked the picker procedure and child view.
        // Keep its sizing frame, and never apply fixed-body rim adjustments.
        sizingPicker = role == Role::Dialog && native_frame::PickerStyle(style) && !GetMenu(root) &&
                       !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)) && GetDlgItem(root, IDOK) &&
                       GetDlgItem(root, IDCANCEL) &&
                       (FindWindowExW(root, nullptr, L"DUIViewWndClassName", nullptr) ||
                        FindWindowExW(root, nullptr, L"SHELLDLL_DefView", nullptr) ||
                        FindWindowExW(root, nullptr, L"SHBrowseForFolder ShellNameSpace Control", nullptr));
        // A VCL single-border page can have an owner but no dialog edge.
        // Its controls still depend on the original padded client bounds.
        const bool vclPage = role == Role::Vcl && (ex & WS_EX_CONTROLPARENT) &&
                             ((ex & WS_EX_DLGMODALFRAME) || formOwner) && GetWindow(root, GW_CHILD);
        const bool options = simple && vclPage;
        // ShowDialog can omit the taskbar hint while its owner is disabled.
        // The body and controls have already been verified by FormsBody.
        // Its DWM margins and command slots belong to the dialog alone.
        const bool managedForm = role == Role::FormsBody && !GetMenu(root) &&
                                 (!formOwner || (GetWindowThreadProcessId(formOwner, nullptr) == GetCurrentThreadId() &&
                                                 !IsWindowEnabled(formOwner)));
        sizingForm = managedForm && (style & WS_THICKFRAME) && !(style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) &&
                     !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP | WS_EX_LAYOUTRTL));
        // A business menu does not change the underlying VCL client rim.
        const bool fixedForm = (role == Role::Vcl || managedForm) && (ex & WS_EX_CONTROLPARENT) &&
                               !(ex & (WS_EX_CONTEXTHELP | WS_EX_TOOLWINDOW | WS_EX_LAYOUTRTL)) &&
                               !(style & (WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX)) &&
                               GetWindow(root, GW_CHILD);
        const bool propertySheet = simple && dialog && (ex & WS_EX_CONTROLPARENT) && PropertyPanel();
        // Restrict modal choices to a dialog-manager frame with its own
        // editable field and two actions. Never enable or restyle its owner.
        const bool ownedChoice = formOwner && simple && dialog && (ex & WS_EX_CONTROLPARENT) &&
                                 (ex & WS_EX_DLGMODALFRAME) && !(ex & WS_EX_LAYOUTRTL) &&
                                 GetClassLongPtrW(root, GCW_ATOM) == 32770 &&
                                 GetWindowThreadProcessId(formOwner, nullptr) == GetCurrentThreadId() &&
                                 GetDlgItem(root, IDOK) && GetDlgItem(root, IDCANCEL) && SelectionPanel();
        fixedPanel = ownedPage || nativeOrigin.pageBody || application || property || stockPanel || options ||
                     (fixedForm && !(style & WS_MINIMIZEBOX)) || ownedChoice || propertySheet ||
                     (simple && dialog && SystemNotice()) ||
                     (panel && dialog && SelectionPanel());
        // Fixed Forms may expose a disabled zoom button beside Minimize.
        // Keep their original client inset even when an owner or the
        // minimize style excludes them from the standalone panel policy.
        const bool formsBody = role == Role::FormsBody && (ex & WS_EX_CONTROLPARENT) && !GetMenu(root);
        // The host can delegate a system caption above a managed body
        // or native control pages. Preserve its client rim and the actual
        // disabled zoom slot, without changing menus or tool captions.
        // wxWidgets notebooks expose their page ownership through the
        // same-module tab control, even without WS_EX_CONTROLPARENT.
        const bool pageFrame = native_frame::RequiresSystemFrame(role) && !link &&
                               ((ex & WS_EX_CONTROLPARENT) || role == Role::WxNotebook);
        const bool fixedBody = (role == Role::ManagedFrame || pageFrame || vclPage) && !GetMenu(root) &&
                               !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)) &&
                               (style & (WS_CHILD | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) == WS_MINIMIZEBOX;
        // IslandFrame has an independently verified USER32 caption above
        // the XAML bridge. Keep the original client rectangle on takeover.
        const bool island = role == Role::IslandFrame && !GetMenu(root);
        const bool fixed = !(style & WS_THICKFRAME) &&
                           (standard || dialog || fixedPanel || formsBody || fixedBody || island || role == Role::ReservedFrame);
        const bool nativeMenu = (standard || role == Role::ReportFrame) && GetMenu(root);
        const bool stock = (role == Role::ReservedFrame || role == Role::DirectPanel) &&
                           !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP);
        // A delegated WPF sizing frame still has its real system caption
        // above the client. Preserve the measured top across menu takeover.
        const bool managedCaption = role == Role::ManagedFrame && !link &&
                                    GetPropW(root, AdapterProperty) == HANDLE(258);
        // Forms can also delegate a stock sizing frame when the client
        // contains anchored controls rather than a docked layout. Preserve
        // its measured client origin just as for native FormsBody frames.
        const bool delegatedForms = role == Role::ManagedFrame && !link && !GetMenu(root) &&
                                    (ex & WS_EX_CONTROLPARENT) && GetPropW(root, AdapterProperty) == HANDLE(283);
        const bool managedSizing = (managedCaption || delegatedForms) &&
                                   (style & WS_THICKFRAME) && !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP));
        // A drawing surface with no business menu still loses the difference
        // between the USER32 caption and menu heights. Keep the measured
        // inset only for a normal sizing frame. Client modes bypass Preserve.
        // Resizable WinForms with a verified body have the same USER32
        // caption/menu height difference. Capture before retiring the row,
        // including in DPI-virtualized processes. Fixed forms keep their rim.
        // HTML Help positions both the toolbar and its navigation panes
        // relative to the client origin. Preserve it even in topic-only mode.
        // VCL sizing forms without a business menu also anchor controls
        // to the original client top, even when one system command is absent.
        // Native Chromium frames without a menu have the same difference
        // between caption and menu height. Preserve their measured origin
        // while the system owns the frame, including after a zoom cycle.
        const bool drawing = (role == Role::Surface || formsBody || role == Role::HtmlHelp ||
                              role == Role::ShellNavigation ||
                              role == Role::Vcl || role == Role::ElectronFrame) &&
                             !GetMenu(root) && (style & WS_THICKFRAME) &&
                             !(ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP));
        // A delegated WPF menu keeps a separate business row. Reuse
        // only the measured small caption directly above it.
        const bool smallCaption = role == Role::Vcl || role == Role::FormDialog ||
                                  (role == Role::ManagedFrame && !link) ||
                                  role == Role::QtFrame || role == Role::ElectronFrame;
        const bool tool = smallCaption && (!GetMenu(root) || managedCaption) &&
                          (ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)) == WS_EX_TOOLWINDOW &&
                          (style & (WS_CHILD | WS_SYSMENU | WS_HSCROLL | WS_VSCROLL)) == WS_SYSMENU;
        if (!dialog && !fixed && !nativeMenu && !stock && !managedSizing && !drawing && !island && !tool &&
            role != Role::ScrollText)
            return;
        // Losing the padded frame moves even the read-only controls in
        // a fixed dialog. Its client belongs to the dialog manager regardless
        // of how many caption commands the host exposes.
        const bool fixedDialog = fixed && (reportDialog || ((role == Role::Dialog || role == Role::FormDialog) &&
                                                           (ex & WS_EX_CONTROLPARENT) && !GetMenu(root)));
        nativeOrigin.Capture(root, tool || island || fixedPanel || fixedDialog || fixedForm || role == Role::Sdm ||
                                   (fixed && stock) ||
                                   (fixed && (formsBody || fixedBody)) ||
                                   (fixed && (style & WS_MINIMIZEBOX) && !formOwner), tool);
        if (nativeOrigin.bodyRim && stockPanel && !nativeOrigin.pageBody) {
            const auto tabs = FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr);
            nativeOrigin.wizard = tabs && !(GetWindowLongW(tabs, GWL_STYLE) & WS_VISIBLE);
        }
        // The dialog manager and DirectUI can both leave a padded rim.
        // Retain it only when all three client margins and the DWM stroke
        // agree. Page painting remains exclusive to the matching layout.
        // A property sheet may be owned by a hidden frame. The live tab,
        // DS_CONTROL page and dialog actions identify its native title.
        // A fixed modal notice can have only a static label and one action.
        // Its disabled owner does not participate in the dialog's layout.
        // Require the same UI thread and the dialog manager's actual frame.
        const bool modalNotice = formOwner && simple && dialog && (style & WS_POPUP) && (style & DS_MODALFRAME) &&
                                 (ex & WS_EX_DLGMODALFRAME) && (ex & WS_EX_CONTROLPARENT) &&
                                 GetClassLongPtrW(root, GCW_ATOM) == 32770 && GetWindow(root, GW_CHILD) &&
                                 GetWindowThreadProcessId(formOwner, nullptr) == GetCurrentThreadId() &&
                                 !IsWindowEnabled(formOwner) && IsWindowEnabled(root);
        // An owned modeless dialog also loses the invisible DWM rim
        // when the frame is retired. FixedStroke verifies all three
        // margins independently of the enabled state of its owner.
        const bool ownedFrame = formOwner && systemDialog && fixed && nativeOrigin.bodyRim &&
                                (ex & WS_EX_CONTROLPARENT) && GetWindow(root, GW_CHILD);
        const bool dialogBody = dialog && !GetMenu(root) &&
                                (!formOwner || propertySheet || ownedChoice || modalNotice || ownedFrame) &&
                                (GetClassLongPtrW(root, GCW_ATOM) == 32770 || nativeOrigin.pageBody) &&
                                !(ex & (WS_EX_CONTEXTHELP | WS_EX_TOOLWINDOW | WS_EX_LAYOUTRTL));
        const bool fixedPopup = (style & WS_POPUP) &&
                                (dialogBody || ownedPage || role == Role::Sdm || nativeOrigin.wizard ||
                                 (reportDialog && (style & WS_MINIMIZEBOX)));
        // WS_POPUP and DS_MODALFRAME do not determine the DWM inset.
        // Also measure menu-free, fixed dialog-manager frames, including
        // overlapped forms and those with a context-help command. A
        // retained rim never authorizes SC_SIZE or resize hit testing.
        const bool fixedSystemBody = systemDialog && fixedDialog && nativeOrigin.bodyRim &&
                                     !(style & DS_CONTROL) && GetWindowLongPtrW(root, DWLP_DLGPROC) &&
                                     GetWindow(root, GW_CHILD);
        // A fixed, minimizable island can have invisible DWM margins on
        // three sides. Preserve the measured stroke as well as its client.
        const bool fixedIsland = fixed && island && !formOwner && (style & WS_MINIMIZEBOX) &&
                                 !(style & (WS_MAXIMIZEBOX | WS_POPUP));
        if (!(style & (WS_THICKFRAME | WS_MAXIMIZEBOX)) &&
            (fixedPopup || fixedSystemBody || fixedForm || fixedIsland || nativeOrigin.tool))
            fixedStroke = nativeOrigin.FixedStroke(root);
        if ((fixedForm || fixedIsland || nativeOrigin.tool) && fixedStroke < 0 && !GetMenu(root))
            nativeOrigin.CaptureClassic(root);
        if (nativeOrigin.bodyRim && (fixedDialog || (dialog && (ex & WS_EX_DLGMODALFRAME))) &&
            GetClassLongPtrW(root, GCW_ATOM) == 32770) {
            if (auto dc = GetDC(root)) {
                const int saved = SaveDC(dc);
                if (saved) {
                    const auto brush = reinterpret_cast<HBRUSH>(SendMessageW(root, WM_CTLCOLORDLG, WPARAM(dc), LPARAM(root)));
                    nativeOrigin.DialogColor(dc, brush);
                    RestoreDC(dc, saved);
                }
                ReleaseDC(root, dc);
            }
        }
        if ((!fixed && !island && role != Role::DirectPanel) || !nativeOrigin.dpi ||
            (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) != WS_MINIMIZEBOX ||
            !RowSpace(nativeOrigin.dpi, allLights))
            return;
        TITLEBARINFOEX info{sizeof(info)};
        SendMessageW(root, WM_GETTITLEBARINFOEX, 0, LPARAM(&info));
        fixedZoomSlot = (info.rgstate[3] & STATE_SYSTEM_UNAVAILABLE) && !(info.rgstate[3] & STATE_SYSTEM_INVISIBLE) &&
                        !IsRectEmpty(&info.rgrect[3]) && !IsRectEmpty(&info.rgrect[2]) && !IsRectEmpty(&info.rgrect[5]);
    }
    bool mirroring{}, imageDirty{};
    void DropImage() {
        auto image = menuImage;
        menuImage = nullptr;
        if (image && GetWindow(image, GW_OWNER) == root)
            DestroyWindow(image);
    }
    // A no-redirection window keeps a narrow DWM-painted strip above
    // the USER32 row. Its final color can differ from the app's request.
    // Cache a single uniform sample per active theme, never on mouse moves.
    COLORREF composedActive{CLR_INVALID};
    COLORREF ActiveStrip(POINT at, int span) const {
        RECT bounds{};
        DWORD cloaked{};
        if (GetForegroundWindow() != root || IsZoomed(root) || span < 48 ||
            FAILED(DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked ||
            FAILED(DwmGetWindowAttribute(root, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            at.x < bounds.left || at.x + span > bounds.right || at.y - bounds.top < 5 || at.y >= bounds.bottom)
            return CLR_INVALID;
        const LONG y = at.y - 2;
        POINT points[]{{at.x + span / 4, y}, {at.x + span / 2, y}, {at.x + 3 * span / 4, y}};
        for (auto pt : points)
            if (WindowFromPoint(pt) != root)
                return CLR_INVALID;
        auto dc = GetDC(nullptr);
        if (!dc)
            return CLR_INVALID;
        const auto color = GetPixel(dc, points[0].x, y);
        const bool uniform = color != CLR_INVALID && color == GetPixel(dc, points[1].x, y) &&
                             color == GetPixel(dc, points[2].x, y);
        ReleaseDC(nullptr, dc);
        if (!uniform || GetForegroundWindow() != root)
            return CLR_INVALID;
        for (auto pt : points)
            if (WindowFromPoint(pt) != root)
                return CLR_INVALID;
        return color;
    }
    bool SyncImage(bool redraw) {
        if (mirroring || stopped)
            return true;
        struct Guard {
            bool &active;
            ~Guard() { active = false; }
        } guard{mirroring};
        mirroring = true;
        if (IsIconic(root) || !IsWindowVisible(root)) {
            if (menuImage)
                ShowWindow(menuImage, SW_HIDE);
            return true;
        }
        RECT client{}, item{}, last{}, old{};
        POINT origin{};
        if (!bar || bar != staging || menus.source || slots != imageSlots || GetMenu(root) != bar ||
            !GetMenuItemRect(root, bar, 0, &item) || !GetMenuItemRect(root, bar, slots - 1, &last) ||
            last.top != item.top || !GetClientRect(root, &client) || !ClientToScreen(root, &origin))
            return false;
        const int cx = client.right, cy = origin.y - item.top;
        if (cx < 1 || cy < 1 || 1ULL * cx * cy > 8ULL * 1024 * 1024 ||
            origin.y < item.bottom || origin.y < last.bottom || IsRectEmpty(&item) || IsRectEmpty(&last))
            return false;
        POINT at{origin.x, item.top};
        if (!menuImage) {
            menuImage = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                        L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, root, nullptr,
                                        GetModuleHandleW(nullptr), nullptr);
            if (!menuImage)
                return false;
            redraw = true;
        }
        if (GetWindow(menuImage, GW_OWNER) != root || !GetWindowRect(menuImage, &old))
            return false;
        // A restore can finish after WM_NCACTIVATE without another
        // nc paint. Use the final foreground state after the transition.
        if (redraw && !IsIconic(root)) {
            const bool active = GetForegroundWindow() == root || CaptionActive();
            auto color = FrameColor(active);
            if (active && color != CLR_INVALID && composedActive == CLR_INVALID) {
                composedActive = ActiveStrip(at, cx);
                if (stopped)
                    return false;
                if (composedActive != CLR_INVALID)
                    color = composedActive;
            }
            UpdateCaptionColor(color);
        }
        if (redraw || imageDirty || old.right - old.left != cx || old.bottom - old.top != cy) {
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), cx, -cy, 1, 32, BI_RGB};
            auto dc = CreateCompatibleDC(nullptr);
            if (!dc)
                return false;
            void *bits{};
            auto bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            auto saved = bitmap ? SelectObject(dc, bitmap) : nullptr;
            RECT fill{0, 0, cx, cy};
            bool ok = saved && FillRect(dc, &fill, captionBrush ? captionBrush : GetSysColorBrush(COLOR_MENUBAR));
            NONCLIENTMETRICSW metrics{sizeof(metrics)};
            auto font = SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, lights.dpi)
                            ? CreateFontIndirectW(&metrics.lfCaptionFont) : nullptr;
            auto prior = font ? SelectObject(dc, font) : nullptr;
            for (UINT i = 0; ok && i < slots; ++i) {
                DRAWITEMSTRUCT draw{};
                draw.hDC = dc;
                draw.itemID = GetMenuItemID(bar, i);
                if ((draw.itemID != title && !HasLamp(draw.itemID)) || !GetMenuItemRect(root, bar, i, &draw.rcItem)) {
                    ok = false;
                    break;
                }
                if (GetMenuState(bar, i, MF_BYPOSITION) & (MF_DISABLED | MF_GRAYED))
                    draw.itemState = ODS_DISABLED;
                OffsetRect(&draw.rcItem, -at.x, -at.y);
                ok = Painter().Draw(draw) && !stopped;
            }
            SIZE size{cx, cy};
            POINT zero{};
            ok = ok && UpdateLayeredWindow(menuImage, nullptr, &at, &size, dc, &zero, 0, nullptr, ULW_OPAQUE);
            if (prior)
                SelectObject(dc, prior);
            if (font)
                DeleteObject(font);
            if (saved)
                SelectObject(dc, saved);
            if (bitmap)
                DeleteObject(bitmap);
            DeleteDC(dc);
            if (!ok)
                return false;
            imageDirty = false;
        }
        return SetWindowPos(menuImage, nullptr, at.x, at.y, 0, 0,
                            SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE | SWP_NOOWNERZORDER) != FALSE;
    }
    bool QtCaption() const {
        return role == Role::QtFrame || role == Role::StaticQtDialog || role == Role::QtSystemFrame;
    }
    bool QtSystemRow() const {
        return QtCaption() && bar && bar == staging &&
               !menus.source && !clientFrame && frame.retiredDialogFrame;
    }
    // The stock Qt menu and toolbar begin at the original client origin.
    // Preserve that origin only for a single, unmodified USER32 row.
    bool PreserveQtInset(RECT &area, LONG top, UINT dpi) const {
        RECT before{}, after{};
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        const DWORD ex = GetWindowLongW(root, GWL_EXSTYLE);
        if (!dpi || (style & WS_CAPTION) != WS_BORDER ||
            !AdjustWindowRectExForDpi(&before, style | WS_CAPTION, FALSE, ex, dpi) ||
            !AdjustWindowRectExForDpi(&after, style, TRUE, ex, dpi) || area.top != top - after.top ||
            before.top >= after.top || top - before.top >= area.bottom)
            return false;
        area.top = top - before.top;
        return true;
    }
    HWND pendingPage{};
    void ClearPendingPage() {
        if (pendingPage) {
            RemoveWindowSubclass(pendingPage, FirstPagePaint, UINT_PTR(this));
            pendingPage = nullptr;
        }
    }
    // On navigation the new page may still be invalid when the parent
    // finishes processing the button. Consume just its first completed paint.
    static LRESULT CALLBACK FirstPagePaint(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) noexcept {
        if (msg != WM_PAINT && msg != WM_NCDESTROY && !(msg == WM_SHOWWINDOW && !w))
            return DefSubclassProc(h, msg, w, l);
        RemoveWindowSubclass(h, FirstPagePaint, id);
        DWORD_PTR binding{};
        Owner keep;
        if (GetWindowSubclass(HWND(data), Control, profile, &binding)) {
            keep = *reinterpret_cast<Owner *>(binding);
            if (UINT_PTR(keep.get()) != id || keep->pendingPage != h)
                keep.reset();
            else
                keep->pendingPage = nullptr;
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        if (keep && !keep->stopped && msg == WM_PAINT && IsWindowVisible(h) && GetParent(h) == keep->root)
            keep->PaintMenuEdge(nullptr, false, false);
        return result;
    }
    void PaintMenuEdge(HDC print = nullptr, bool printedBody = false, bool defer = true) {
        // USER32 fills a system-color separator just below the last item.
        // Only touch the private menu's nonclient gap, never the web view.
        if (nativeOrigin.dpi && bar && bar == staging && !clientFrame && frame.retiredDialogFrame) {
            if (nativeOrigin.wizard && !print && defer) {
                RECT page{};
                const auto next = nativeOrigin.WizardPage(root, page);
                if (pendingPage != next)
                    ClearPendingPage();
                if (next && !pendingPage && GetUpdateRect(next, nullptr, FALSE) &&
                    SetWindowSubclass(next, FirstPagePaint, UINT_PTR(this), DWORD_PTR(root)))
                    pendingPage = next;
            }
            nativeOrigin.Fill(root, bar, menus.source ? nullptr : captionBrush, print, printedBody,
                              menus.source && fixedStroke >= 0 ? captionBrush : nullptr);
            return;
        }
        const bool peerMenu = role == Role::Tk || native_frame::Awt(role);
        const bool qt = QtSystemRow();
        if (!bar || bar != staging || (!peerMenu && !qt && (!captionBrush || menus.source)) || GetMenu(root) != bar ||
            IsIconic(root) || !IsWindowVisible(root))
            return;
        // Tk and AWT may have an application menu below the caption.
        // Fill only the remainder between its last item and the real client.
        RECT item{}, bounds{}, client{};
        POINT origin{};
        const int index = peerMenu ? GetMenuItemCount(bar) - 1 : 0;
        if (index < 0 || !GetMenuItemRect(root, bar, index, &item) || !GetWindowRect(root, &bounds) ||
            !GetClientRect(root, &client) || !ClientToScreen(root, &origin) || origin.y < item.bottom ||
            IsRectEmpty(&item) || item.top < bounds.top || origin.y >= bounds.bottom ||
            (peerMenu && origin.y == item.bottom))
            return;
        RECT strip{origin.x - bounds.left, std::min(item.bottom, origin.y - 1) - bounds.top,
                   origin.x - bounds.left + client.right, origin.y - bounds.top};
        if (strip.top < 0 || strip.bottom <= strip.top || strip.left < 0 || strip.right > bounds.right - bounds.left)
            return;
        if (auto dc = print ? print : GetWindowDC(root)) {
            auto brush = menus.source || !captionBrush ? GetSysColorBrush(COLOR_MENUBAR) : captionBrush;
            FillRect(dc, &strip, brush);
            if (!print)
                ReleaseDC(root, dc);
        }
    }
    bool KeepDialogPadding() const {
        // Removing the caption of a fixed AWT peer otherwise drops
        // the invisible DWM margins on both sides and along the bottom.
        return (fixedStroke >= 0 || native_frame::Awt(role)) &&
               !(GetWindowLongW(root, GWL_STYLE) & WS_MAXIMIZEBOX);
    }
    bool ToolkitRow() const { return role == Role::Glfw || role == Role::Winit || scriptRow; }
    bool DrawingRow() const {
        return nativeOrigin.dpi && !BusinessRow() &&
               (ToolkitRow() || (role == Role::Surface && nativeOrigin.thick));
    }
    bool UsesFrameColor() const {
        // A dedicated title menu has no application-owned items to recolor.
        return role == Role::ElectronFrame || role == Role::ReservedFrame || role == Role::Tk ||
               ((!BusinessRow() || fixedStroke >= 0) && bar && bar == staging);
    }
    COLORREF FrameColor(bool active) {
        lastActive = active;
        HIGHCONTRASTW hc{sizeof(hc)};
        if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) || (hc.dwFlags & HCF_HIGHCONTRASTON))
            return CLR_INVALID;
        if (frameDpi && active && composedActive != CLR_INVALID)
            return composedActive;
        COLORREF custom{};
        if (DwmCaption::HostColor(root, DWMWA_CAPTION_COLOR, custom))
            return custom;
        DWORD useAccent{}, accent{}, size = sizeof(DWORD);
        constexpr auto key = LR"(Software\Microsoft\Windows\DWM)";
        // A nonactivating input surface can receive WM_NCACTIVATE(TRUE)
        // while the typing target retains focus. DWM keeps the inactive
        // resize strip, so never paint an accent across this panel's row.
        // A local dialog can be the active HWND of a background thread
        // while DWM paints its upper margin in the inactive frame color.
        // Qt retains the resize strip above the private row even when a
        // background UI thread reports an active caption.
        const bool padded = fixedStroke >= 0 || nativeOrigin.classicStroke >= 0 || nativeOrigin.tool ||
                            ToolkitRow() || (QtCaption() && !menus.source);
        if (active && role != Role::DirectPanel && (!padded || GetForegroundWindow() == root) &&
            !RegGetValueW(HKEY_CURRENT_USER, key, L"ColorPrevalence", RRF_RT_REG_DWORD, nullptr, &useAccent, &size) &&
            useAccent &&
            !RegGetValueW(HKEY_CURRENT_USER, key, L"AccentColor", RRF_RT_REG_DWORD, nullptr, &accent, &size))
            return accent & 0xffffff;
        return DwmCaption::HostDark(root)
                   ? RGB(32, 32, 32)
                   : (padded || role == Role::DirectPanel || DrawingRow()) ? RGB(243, 243, 243) : CLR_INVALID;
    }
    bool UpdateCaptionColor(COLORREF color) {
        if (!bar || bar != staging)
            return false;
        COLORREF text = CLR_INVALID;
        if (color != CLR_INVALID && !DwmCaption::HostColor(root, DWMWA_TEXT_COLOR, text))
            text = 299 * GetRValue(color) + 587 * GetGValue(color) + 114 * GetBValue(color) > 145000
                       ? RGB(0, 0, 0) : RGB(255, 255, 255);
        if (color == captionColor) {
            if (captionText == text)
                return false;
            captionText = text;
            imageDirty = true;
            return true;
        }
        MENUINFO info{sizeof(info), MIM_BACKGROUND};
        if (!menus.source && (!GetMenuInfo(bar, &info) || info.hbrBack != captionBrush))
            return false;
        auto next = color == CLR_INVALID ? nullptr : CreateSolidBrush(color);
        if (color != CLR_INVALID && !next)
            return false;
        info.hbrBack = next;
        if (!menus.source && !SetMenuInfo(bar, &info)) {
            if (next)
                DeleteObject(next);
            return false;
        }
        if (captionBrush)
            DeleteObject(captionBrush);
        imageDirty = true;
        captionBrush = next;
        captionColor = color;
        captionText = text;
        return true;
    }
    bool pendingMenuRefresh{}, cancelledLamp{};
    win32_mdi::Lights lights;
    bool rtl{}, insetZoomed{}, changing{}, stopped{}, tracking{}, publishing{};
    UINT selected{}, selectedAction{}, enabled{};
    win32_mdi::TitleSelectionBounds selectionBounds;
    UINT_PTR ticket{};
    // USER32 posts WM_MENUCOMMAND after WM_EXITMENULOOP. The old
    // ordinal must never select a different item after a rebuild.
    HMENU positionMenu{};
    bool translatePopup{}, selectingBusiness{};
    UINT popupCommand{};
    // Keep the selected command's origin until USER32 dispatches or cancels
    // it. A refresh may revoke permission while a popup uses the same ID.
    UINT pendingCommand{};
    UINT_PTR selectionTicket{};
    int width{}, lampWidth{}, mirroredGap{}, labelAdjustment{}, faceShift{};
    NativeFrameLinkV1 *link{};
    DWORD savedFrame{};
    // A client-drawn fullscreen frame can keep WS_BORDER and restore a
    // different resize policy. Never normalize a fully removed frame.
    DWORD flutterClientFrame{};
    bool checkingFrame{}, clientFrame{}, recheckFrame{}, initialDialogLayout{};
    explicit Binding(const AdapterContextV1 &ctx, NativeFrameLinkV1 *host = nullptr)
        : root(ctx.window), owner(ctx.owner),
          role(host && IsQtWidgetsAdapter(ctx.adapterId) ? Role::QtFrame
               : (ctx.adapterId == 257 || ctx.adapterId == 258 || ctx.adapterId == 266 || ctx.adapterId == 283 ||
                  ctx.adapterId == 297)
                   ? Role::ManagedFrame
                   : WindowRole(root)),
          quickFrame(ctx.adapterId == 257), link(host) {}
    bool RestoresStyleSnapshot() const noexcept {
        // wxMSW and Chromium BrowserWindow replay the saved style on exit.
        return link || quickFrame || QtCaption() || role == Role::Xui || role == Role::WxNotebook ||
               role == Role::ElectronFrame || role == Role::Flutter;
    }
    void Resume() {
        if (stopped)
            return;
        if (!link && !native_frame::SwitchableFrame(role) && role != Role::WindowsRibbon) {
            watch.Resume();
            return;
        }
        if ((bar || (toolbar && toolbar->Ready())) && frame.retiredDialogFrame) {
            if (IsOriginalTitlePending(root)) {
                SetPropW(root, InlineProperty, reinterpret_cast<HANDLE>(profile));
                RemovePropW(root, chrome::OriginalTitleProperty);
            }
        } else if (!IsOriginalTitlePending(root)) {
            RemovePropW(root, InlineProperty);
            SetPropW(root, chrome::OriginalTitleProperty, reinterpret_cast<HANDLE>(2));
        }
        if (link)
            link->resume(link->host);
        else
            watch.Resume();
    }
    ~Binding() {
        watch.Stop();
        if (process)
            CloseHandle(process);
    }
    bool HelpAccountedFor() const {
        return HasHelp() || (role == Role::Sdm && (controls & maximizeLight));
    }
    bool HasHelp() const {
        return (controls & helpSlot) != 0;
    }
    bool HasLamp(UINT id) const {
        return id >= first && id < title && (controls & (1u << (id - first)));
    }
    bool HasCommand(UINT id) const {
        return HasLamp(id) || (id == help && HasHelp());
    }
    UINT Position(UINT id) const {
        if (id == help)
            return rtl ? 0 : slots - 1;
        const UINT ordinal = std::popcount(controls & ((1u << (id - first)) - 1));
        return rtl ? slots - 1 - ordinal : ordinal;
    }
    UINT ItemId(UINT pos) const {
        if (HasHelp() && pos == Position(help))
            return help;
        for (UINT id = first; id < title; ++id)
            if (HasLamp(id) && Position(id) == pos)
                return id;
        return title;
    }
    bool Mine(const MENUITEMINFOW &item) const {
        if (item.hSubMenu || (item.wID != title && !HasCommand(item.wID)))
            return false;
        if (item.dwItemData == reinterpret_cast<ULONG_PTR>(this))
            return true;
        // A managed dialog owner can clear dwItemData on bitmap commands
        // while leaving the private HMENU, bitmap and command intact.
        // Never infer ownership by ID alone or on a business menu.
        return bar && bar == staging && !item.dwItemData && item.wID < title && item.hbmpItem &&
               item.hbmpItem == lights.dots[item.wID - first];
    }
    UINT HelpType() const {
        // Native text rendering can clip the question mark in a legacy
        // DPI context. Keep the command and its string on the same HMENU.
        return (rtl ? 0u : MFT_RIGHTJUSTIFY) | (PrivateHelpRow() ? MFT_OWNERDRAW : 0u);
    }
    bool CaptionCurrent() const {
        if (!bar || GetMenu(root) != bar)
            return false;
        for (UINT pos = 0; pos < slots; ++pos) {
            const auto id = ItemId(pos);
            auto item = win32_mdi::Item();
            if (!GetMenuItemInfoW(bar, pos, TRUE, &item) || !Mine(item) || item.wID != id ||
                (id == help ? item.fType != HelpType() : !(item.fType & MFT_OWNERDRAW)) ||
                (id < title && item.hbmpItem != lights.dots[id - first]))
                return false;
        }
        return true;
    }
    bool Current(bool compareContent = false) const {
        if (!CaptionCurrent() || GetSubMenu(bar, slots) != leading)
            return false;
        if (bar == staging)
            return menus.Current(bar, slots, compareContent);
        MENUITEMINFOW item{sizeof(item), MIIM_FTYPE};
        return GetMenuItemInfoW(bar, slots, TRUE, &item) && (item.fType & MFT_MENUBREAK);
    }
    // Do not remove and reinsert the caption when the host rebuilds its own
    // menu. This can also happen inside WM_INITMENU.
    bool RefreshBusinessRow() {
        selected = 0;
        ++ticket;
        menus.Unlink(bar);
        if (GetMenuItemCount(bar) != int(slots) || !menus.Populate(bar, first, title, role == Role::AwtFrame, slots)) {
            menus.Unlink(bar);
            leading = nullptr;
            return false;
        }
        leading = GetSubMenu(bar, slots);
        return true;
    }
    UINT Remove(bool replacing = false) {
        ClearPageSelection();
        selected = 0;
        ++ticket;
        if (!replacing) {
            nativeOrigin.RestoreClassic(root);
            dwmCaption.Update(root, false);
        }
        if (!bar)
            return 0;
        if (captionBrush && !UpdateCaptionColor(CLR_INVALID)) {
            MENUINFO info{sizeof(info), MIM_BACKGROUND};
            // An application can destroy or repaint the menu before detaching it.
            if (!IsMenu(bar) || (GetMenuInfo(bar, &info) && info.hbrBack != captionBrush))
                DeleteObject(captionBrush);
            captionBrush = nullptr;
            captionColor = captionText = CLR_INVALID;
        }
        UINT disabledByHost = 0;
        if (menus.source)
            menus.Unlink(bar);
        for (int i = GetMenuItemCount(bar) - 1; i >= 0; --i) {
            auto item = win32_mdi::Item();
            if (!GetMenuItemInfoW(bar, i, TRUE, &item))
                continue;
            if (Mine(item)) {
                // Preserve host restrictions by command, not by the old RTL ordinal.
                if (item.wID != title && (item.fState & MFS_DISABLED))
                    disabledByHost |= enabled & (1u << (item.wID - first));
                RemoveMenu(bar, i, MF_BYPOSITION);
            } else if (leading && item.hSubMenu == leading && (item.fType & MFT_MENUBREAK)) {
                item.fMask = MIIM_FTYPE;
                item.fType &= ~MFT_MENUBREAK;
                SetMenuItemInfoW(bar, i, TRUE, &item);
            }
        }
        bar = leading = nullptr;
        return disabledByHost;
    }
    // Fixed frames, AWT and XUI use one row in the USER32 nonclient layout.
    // Tk can replace this menu with its own bar after ShowWindow. Never
    // destroy an application-owned menu or a popup added to our own menu.
    void RetireStaging(bool destroy = false) {
        if (!staging)
            return;
        auto old = staging;
        const auto original = menus.source;
        menus.source = nullptr;
        menus.byPosition = pendingMenuRefresh = false;
        staging = nullptr;
        if (!IsMenu(old) || GetMenuItemCount(old) != 0)
            return;
        if (GetMenu(root) == old && (destroy || !SetMenu(root, IsMenu(original) ? original : nullptr)))
            return;
        DestroyMenu(old);
    }
    UINT Command(UINT id) const {
        if (id == help)
            return SC_CONTEXTHELP;
        return id == first ? SC_CLOSE : id == first + 1 ? SC_MINIMIZE : IsZoomed(root) ? SC_RESTORE : SC_MAXIMIZE;
    }
    bool Allowed(UINT id) const {
        // Help replaces both zoom commands. Never authorize a placeholder,
        // even if the system menu still contains an enabled command.
        if (id == first + 1 || id == first + 2) {
            const DWORD permission = id == first + 1 ? WS_MINIMIZEBOX : WS_MAXIMIZEBOX;
            // A floating form can inherit live style bits and menu entries
            // from a normal frame. Its small caption never grants zoom.
            if (HasHelp() || (nativeOrigin.tool && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) ||
                (PanelSlots() && !(GetWindowLongW(root, GWL_STYLE) & permission)))
                return false;
        }
        if ((fixedZoomSlot || sfmlSurface) && id == first + 2 && !(GetWindowLongW(root, GWL_STYLE) & WS_MAXIMIZEBOX))
            return false;
        if (id == first + 2)
            return zoomState.Enabled(root, Command(id));
        if ((role == Role::Flutter || role == Role::WebView2) && id == first &&
            (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE))
            return false;
        const auto sys = GetSystemMenu(root, FALSE);
        if (!sys)
            return false;
        const auto state = GetMenuState(sys, Command(id), MF_BYCOMMAND);
        // SC_CONTEXTHELP is normally a caption command only.
        if (id == help)
            return HasHelp() && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) &&
                   (state == UINT(-1) || !(state & MFS_DISABLED));
        return !(state & MFS_DISABLED);
    }
    // Property sheets, browser tabs, SDM and DirectUI wizards may change pages while
    // keeping the same menu and close permission. Watch only while the
    // selected lamp is outstanding. SDM also uses a green lamp on
    // resizable color dialogs. Help must stay independent of page changes.
    bool PageSensitive(UINT id) const {
        return id == first || (role == Role::Sdm && id == first + 2);
    }
    std::vector<HWND> pageNodes;
    HWND selectionTab{};
    HWINEVENTHOOK sdmReorder{};
    static void CALLBACK SdmPageChanged(HWINEVENTHOOK hook, DWORD, HWND window, LONG object, LONG child, DWORD thread,
                                        DWORD) noexcept {
        if (!window || object != OBJID_CLIENT || child != CHILDID_SELF || thread != GetCurrentThreadId())
            return;
        DWORD_PTR binding{};
        if (!GetWindowSubclass(window, Control, profile, &binding))
            return;
        auto keep = *reinterpret_cast<Owner *>(binding);
        if (keep->sdmReorder != hook || keep->stopped || !keep->PageSensitive(keep->selected))
            return;
        keep->selected = 0;
        if (keep->tracking)
            keep->cancelledLamp = true;
        keep->ClearPageSelection();
    }
    bool CanHostBrowserTabs() const {
        return role == Role::WebView2 || role == Role::Surface;
    }
    bool IsSelectionTab(HWND node) const {
        if (!node)
            return false;
        if (node == selectionTab)
            return true;
        // The browser path may also watch a clipping pane for its
        // own WM_NOTIFY. Only the tab itself accepts TCM_* messages.
        if (CanHostBrowserTabs()) {
            for (auto watched : pageNodes)
                if (node == watched) {
                    wchar_t cls[48]{};
                    return GetClassNameW(node, cls, ARRAYSIZE(cls)) && !_wcsicmp(cls, WC_TABCONTROLW);
                }
        }
        return false;
    }
    void ClearPageSelection() {
        selectionTab = nullptr;
        if (sdmReorder) {
            const auto hook = sdmReorder;
            sdmReorder = nullptr;
            UnhookWinEvent(hook);
        }
        for (auto node : pageNodes)
            RemoveWindowSubclass(node, PageEvent, UINT_PTR(this));
        pageNodes.clear();
    }
    static bool ListSelectionChanged(HWND parent, const NMHDR &event, UINT mask, bool browser) noexcept {
        if (event.code != LVN_ITEMCHANGED && event.code != LVN_ODSTATECHANGED)
            return false;
        wchar_t name[32]{};
        const auto sender = event.hwndFrom;
        if (!sender || GetParent(sender) != parent || !GetClassNameW(sender, name, ARRAYSIZE(name)) ||
            _wcsicmp(name, WC_LISTVIEWW) || (browser && !native_frame::WebViewNavigationList(sender)))
            return false;
        if (event.code == LVN_ITEMCHANGED) {
            const auto &item = reinterpret_cast<const NMLISTVIEW &>(event);
            return (item.uChanged & LVIF_STATE) && ((item.uNewState ^ item.uOldState) & mask);
        }
        const auto &range = reinterpret_cast<const NMLVODSTATECHANGE &>(event);
        return ((range.uNewState ^ range.uOldState) & mask) != 0;
    }
    static bool ComboSource(HWND parent, LPARAM l) noexcept {
        const auto source = reinterpret_cast<HWND>(l);
        wchar_t name[256]{};
        return GetWindowThreadProcessId(source, nullptr) == GetCurrentThreadId() && GetParent(source) == parent &&
               GetClassNameW(source, name, ARRAYSIZE(name)) &&
               (!_wcsicmp(name, WC_COMBOBOXW) || !_wcsicmp(name, WC_COMBOBOXEXW) ||
                std::wstring_view(name).starts_with(L"WindowsForms10.COMBOBOX."));
    }
    // A combo notifies its immediate parent, which may be the current
    // property page rather than the title owner. BN_KILLFOCUS has the
    // same notification code, so also check the sender. ComboBoxEx
    // forwards CBN_DROPDOWN under its own HWND, not the inner combo's.
    static bool DropdownOpened(HWND parent, UINT msg, WPARAM w, LPARAM l) noexcept {
        if (!l)
            return false;
        // The month calendar can pump a queued command from inside the
        // parent's notification, before any date or permission changes.
        if (msg == WM_NOTIFY) {
            const auto &event = *reinterpret_cast<const NMHDR *>(l);
            if (event.code != DTN_DROPDOWN)
                return false;
            wchar_t name[64]{};
            return GetWindowThreadProcessId(event.hwndFrom, nullptr) == GetCurrentThreadId() &&
                   GetParent(event.hwndFrom) == parent && GetClassNameW(event.hwndFrom, name, ARRAYSIZE(name)) &&
                   !_wcsicmp(name, DATETIMEPICK_CLASSW);
        }
        if (msg != WM_COMMAND || HIWORD(w) != CBN_DROPDOWN)
            return false;
        return ComboSource(parent, l);
    }
    static LRESULT CALLBACK PageEvent(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) noexcept {
        const bool tabMessage = msg == TCM_SETCURSEL || msg == TCM_DELETEITEM || msg == TCM_DELETEALLITEMS;
        const auto notification = msg == WM_NOTIFY ? reinterpret_cast<const NMHDR *>(l) : nullptr;
        const bool tabSwitch = notification && notification->code == TCN_SELCHANGE;
        const UINT flags = (msg == WM_WINDOWPOSCHANGING || msg == WM_WINDOWPOSCHANGED) && l
                               ? reinterpret_cast<WINDOWPOS *>(l)->flags
                               : 0;
        const bool showing = (msg == WM_SHOWWINDOW && w) || (flags & SWP_SHOWWINDOW);
        // Some workspaces transfer the system controls between documents
        // without hiding either HWND. Ignore unrelated style changes.
        const auto style =
            msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) ? reinterpret_cast<const STYLESTRUCT *>(l) : nullptr;
        const bool handoff = style && ((style->styleOld ^ style->styleNew) &
                                       (WS_SYSMENU | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
        // A document can zoom by resizing inside its workspace. It keeps
        // the same caption flags and never acquires WS_MAXIMIZE.
        const bool moved = !(flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)) && win32_mdi::TitleMoveOrResize(msg, l);
        if (handoff || moved || tabMessage || tabSwitch || DropdownOpened(h, msg, w, l) || msg == WM_DESTROY ||
            msg == WM_NCDESTROY || msg == WM_SHOWWINDOW || (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW))) {
            DWORD_PTR binding{};
            if (GetWindowSubclass(HWND(data), Control, profile, &binding)) {
                auto keep = *reinterpret_cast<Owner *>(binding);
                // Programmatic tab switches need not send TCN_SELCHANGE.
                if (UINT_PTR(keep.get()) == id && (!showing || keep->role == Role::Sdm) &&
                    (!handoff || keep->role == Role::CommandBars) &&
                    (!moved || (keep->role == Role::CommandBars && (GetWindowLongW(h, GWL_STYLE) & WS_SYSMENU))) &&
                    (!tabSwitch || (keep->CanHostBrowserTabs() && GetParent(notification->hwndFrom) == h &&
                                    keep->IsSelectionTab(notification->hwndFrom))) &&
                    (!tabMessage ||
                     (keep->IsSelectionTab(h) && (msg != TCM_SETCURSEL || int(w) != TabCtrl_GetCurSel(h))))) {
                    keep->selected = 0;
                    if (keep->tracking)
                        keep->cancelledLamp = true;
                    keep->ClearPageSelection();
                }
            }
        }
        return DefSubclassProc(h, msg, w, l);
    }
    bool WatchPageNode(HWND node) {
        try {
            pageNodes.push_back(node);
            if (SetWindowSubclass(node, PageEvent, UINT_PTR(this), DWORD_PTR(root)))
                return true;
        } catch (...) {
        }
        ClearPageSelection();
        return false;
    }
    void WatchPageSelection() {
        if (!pageNodes.empty() || sdmReorder)
            return;
        if (role == Role::Sdm) {
            // A modal SDM can switch between pages with no child HWNDs.
            // Observe its own client reorder only for a pending lamp.
            sdmReorder = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, nullptr, SdmPageChanged,
                                         GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
            // SDM keeps the editors for inactive pages hidden under the same
            // dialog. Returning to a larger page can show a field without
            // hiding any other field or changing the frame.
            for (HWND edit = nullptr; (edit = FindWindowExW(root, edit, L"RichEdit20W", nullptr));)
                if (GetWindowThreadProcessId(edit, nullptr) == GetCurrentThreadId() && !WatchPageNode(edit))
                    break;
            return;
        }
        if (role == Role::ShellNavigation) {
            // Expire pending input if the active tab is hidden or its
            // DefView is replaced. No subscriptions between commands.
            for (HWND page{}; (page = FindWindowExW(root, page, L"ShellTabWindowClass", nullptr));) {
                if (!(GetWindowLongW(page, GWL_STYLE) & WS_VISIBLE))
                    continue;
                auto view = native_frame::ShellTabContent(page, GetCurrentThreadId());
                if (!view || !WatchPageNode(page) || !WatchPageNode(view)) {
                    if (tracking)
                        cancelledLamp = true;
                    selected = 0;
                    ClearPageSelection();
                    return;
                }
            }
            return;
        }
        if (role == Role::CommandBars) {
            const auto tid = GetCurrentThreadId();
            auto desk = native_frame::CommandBarWorkspace(root, tid);
            if (!desk)
                return;
            for (auto child = GetWindow(desk, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
                if (native_frame::CommandBarDocument(child, tid) && !WatchPageNode(child))
                    return;
            return;
        }
        if (role == Role::Xui) {
            // The tab strip and content pane are siblings. Switching a tab
            // can replace just the pane's dialog, leaving the frame intact.
            const auto thread = GetCurrentThreadId();
            auto local = [thread](HWND h) {
                return h && GetWindowThreadProcessId(h, nullptr) == thread && IsWindowVisible(h);
            };
            for (auto view = GetWindow(root, GW_CHILD); view; view = GetWindow(view, GW_HWNDNEXT)) {
                if (!local(view))
                    continue;
                auto tabs = FindWindowExW(view, nullptr, L"vmware.TabStrip", nullptr);
                if (!local(tabs))
                    continue;
                for (auto pane = GetWindow(view, GW_CHILD); pane; pane = GetWindow(pane, GW_HWNDNEXT)) {
                    if (pane == tabs || !local(pane))
                        continue;
                    HWND page = nullptr;
                    while ((page = FindWindowExW(pane, page, L"#32770", nullptr))) {
                        if (!local(page))
                            continue;
                        if (WatchPageNode(page) && WatchPageNode(pane))
                            WatchPageNode(view);
                        return;
                    }
                }
            }
            return;
        }
        if (role == Role::Surface && !(GetWindowLongW(root, GWL_STYLE) & WS_MAXIMIZEBOX)) {
            // A fixed menu frame can host its date picker inside a page
            // of a child dialog. Only that page gets DTN_DROPDOWN.
            const auto body = GetWindow(root, GW_CHILD);
            auto local = [](HWND h) {
                return h && GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId() && IsWindowVisible(h);
            };
            if (local(body) && GetClassWord(body, GCW_ATOM) == GetClassWord(root, GCW_ATOM)) {
                for (HWND panel = nullptr; (panel = FindWindowExW(body, panel, L"#32770", nullptr));) {
                    if (!local(panel))
                        continue;
                    for (HWND page = nullptr; (page = FindWindowExW(panel, page, L"#32770", nullptr));) {
                        if (!local(page) || !local(FindWindowExW(page, nullptr, DATETIMEPICK_CLASSW, nullptr)))
                            continue;
                        if (WatchPageNode(page))
                            WatchPageNode(panel);
                        return;
                    }
                }
            }
        }
        if (role == Role::IslandFrame) {
            // An island page can be hidden or closed without a WM_NOTIFY.
            // Subscribe only to direct visible bridges for this press.
            for (HWND view = nullptr;
                 (view = FindWindowExW(root, view, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr));)
                if (GetWindowThreadProcessId(view, nullptr) == GetCurrentThreadId() && IsWindowVisible(view) &&
                    !WatchPageNode(view))
                    return;
            return;
        }
        if (role == Role::PairedForm) {
            // Both pages can exist throughout the workflow. Only the active
            // page needs a temporary listener while a command is pending.
            for (auto page = GetWindow(root, GW_CHILD); page; page = GetWindow(page, GW_HWNDNEXT))
                if (GetWindowThreadProcessId(page, nullptr) == GetCurrentThreadId() && IsWindowVisible(page) &&
                    (GetWindowLongW(page, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) && !WatchPageNode(page))
                    return;
            return;
        }
        if (role == Role::ReportFrame) {
            // The tab strip may be hidden until a second page is available.
            // Watch it only during a press, including programmatic switches.
            auto tabs = FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr);
            if (tabs && GetWindowThreadProcessId(tabs, nullptr) == GetCurrentThreadId() && WatchPageNode(tabs))
                selectionTab = tabs;
            return;
        }
        if (CanHostBrowserTabs()) {
            // A frame shown before SDK startup can still be a native surface.
            // Split workspaces can have several independent browser groups.
            // Observe each only while a caption command is outstanding.
            const auto thread = GetCurrentThreadId();
            for (auto item = GetWindow(root, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
                wchar_t cls[48]{};
                if (!GetClassNameW(item, cls, ARRAYSIZE(cls)))
                    continue;
                auto tabs = item;
                if (!_wcsicmp(cls, L"Static"))
                    tabs = native_frame::WebViewPaneChild(item, thread, WC_TABCONTROLW);
                else if (_wcsicmp(cls, WC_TABCONTROLW))
                    continue;
                if (tabs && native_frame::WebViewTabHost(tabs, thread) &&
                    (!WatchPageNode(tabs) || (item != tabs && !WatchPageNode(item)))) {
                    selected = 0;
                    if (tracking)
                        cancelledLamp = true;
                    return;
                }
            }
            return;
        }
        if (role != Role::Dialog && role != Role::FormDialog)
            return;
        const auto body =
            role == Role::FormDialog ? FindWindowExW(root, nullptr, DirectUIContentWindowClass, nullptr) : nullptr;
        if (!body) {
            // A native tab dialog can reuse its body and change the selection
            // without hiding a page or sending TCN_SELCHANGE. Watch the tab
            // only for the lifetime of the pending close, like the page itself.
            auto tabs = FindWindowExW(root, nullptr, WC_TABCONTROLW, nullptr);
            // A list or tree can replace a DS_CONTROL page without any tab
            // control. Observe the page itself, not ordinary list selections.
            if (tabs && GetWindowThreadProcessId(tabs, nullptr) == GetCurrentThreadId() && IsWindowVisible(tabs) &&
                WatchPageNode(tabs))
                selectionTab = tabs;
        }
        auto parent = body ? FindWindowExW(body, nullptr, L"CtrlNotifySink", nullptr) : root;
        for (; parent; parent = body ? FindWindowExW(body, parent, L"CtrlNotifySink", nullptr) : nullptr) {
            for (HWND page = nullptr; (page = FindWindowExW(parent, page, L"#32770", nullptr));) {
                if (!IsWindowVisible(page) || GetWindowThreadProcessId(page, nullptr) != GetCurrentThreadId())
                    continue;
                const DWORD pageStyle = GetWindowLongW(page, GWL_STYLE);
                if (body ? !native_frame::WizardPage(page, pageStyle) : !(pageStyle & DS_CONTROL))
                    continue;
                if (WatchPageNode(page) && body)
                    WatchPageNode(parent);
                return;
            }
        }
    }
    // VCL may dispatch a nested button directly to its event handler.
    // Observe the original parent after the event, without forwarding it.
    HWND stacks[2]{};
    // Only while an attached dialog is between pages. VCL children can
    // suppress WM_PARENTNOTIFY, including the last button of a new stack.
    HWINEVENTHOOK stackCreated{};
    static void CALLBACK ChildCreated(HWINEVENTHOOK hook, DWORD, HWND child, LONG object, LONG item, DWORD thread,
                                      DWORD) noexcept {
        if (!child || object != OBJID_WINDOW || item != CHILDID_SELF || thread != GetCurrentThreadId() ||
            GetWindowThreadProcessId(child, nullptr) != thread)
            return;
        const auto root = GetAncestor(child, GA_ROOT);
        DWORD_PTR binding{};
        if (!root || !GetWindowSubclass(root, Control, profile, &binding))
            return;
        auto keep = *reinterpret_cast<Owner *>(binding);
        if (keep->stackCreated == hook && !keep->stopped)
            keep->ResumeStacks();
    }
    void EndStackWait() {
        const auto hook = stackCreated;
        stackCreated = nullptr;
        if (hook)
            UnhookWinEvent(hook);
    }
    void ResumeStacks() {
        if (!WatchStacks())
            return;
        const auto before = enabled;
        Permissions();
        if (before != enabled && IsWindowVisible(root))
            SendMessageW(root, WM_NCPAINT, 1, 0);
    }
    static LRESULT CALLBACK StackEvent(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) noexcept {
        const bool retiring = msg == WM_NCDESTROY;
        if (retiring)
            RemoveWindowSubclass(h, StackEvent, id);
        if (!retiring && (msg != WM_COMMAND || !l || HIWORD(w) != BN_CLICKED))
            return DefSubclassProc(h, msg, w, l);
        DWORD_PTR binding{};
        const auto root = reinterpret_cast<HWND>(data);
        if (!GetWindowSubclass(root, Control, profile, &binding))
            return DefSubclassProc(h, msg, w, l);
        auto keep = *reinterpret_cast<Owner *>(binding);
        if (retiring && UINT_PTR(keep.get()) == id) {
            for (auto &stack : keep->stacks)
                if (stack == h)
                    stack = nullptr;
            keep->selected = 0;
            if (keep->tracking)
                keep->cancelledLamp = true;
        }
        const auto result = DefSubclassProc(h, msg, w, l);
        if (UINT_PTR(keep.get()) == id && !keep->stopped) {
            if (retiring && !keep->WatchStacks(h)) {
                if (!keep->stackCreated)
                    keep->stackCreated =
                        SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr, ChildCreated,
                                        GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
                return result;
            }
            if (!keep->bar || keep->changing)
                return result;
            const auto before = keep->enabled;
            keep->Permissions();
            if (before != keep->enabled && IsWindowVisible(root))
                SendMessageW(root, WM_NCPAINT, 1, 0);
        }
        return result;
    }
    void ClearStacks() {
        EndStackWait();
        for (auto &stack : stacks) {
            if (stack)
                RemoveWindowSubclass(stack, StackEvent, UINT_PTR(this));
            stack = nullptr;
        }
    }
    bool WatchStacks(HWND retiring = nullptr) {
        HWND next[2]{};
        if (!native_frame::TaskPromptBody(root, next, retiring))
            return false;
        for (int i = 0; i < 2; ++i) {
            if (stacks[i] && stacks[i] != next[i])
                RemoveWindowSubclass(stacks[i], StackEvent, UINT_PTR(this));
            stacks[i] = next[i];
            if (!SetWindowSubclass(stacks[i], StackEvent, UINT_PTR(this), DWORD_PTR(root)))
                return false;
        }
        EndStackWait();
        return true;
    }
    bool CanDispatch(UINT id) const {
        return IsWindowEnabled(root) && Allowed(id) && !(GetMenuState(bar, Position(id), MF_BYPOSITION) & MFS_DISABLED);
    }
    void Permissions(UINT only = 0) {
        if (!bar || GetMenu(root) != bar)
            return;
        for (UINT id = first; id <= help; ++id) {
            if ((only && id != only) || !HasCommand(id))
                continue;
            const UINT bit = 1u << (id - first);
            const bool allowed = Allowed(id);
            const auto pos = Position(id);
            auto item = win32_mdi::Item();
            if (!GetMenuItemInfoW(bar, pos, TRUE, &item) || item.wID != id || !Mine(item))
                continue;
            const bool disabled = (item.fState & MFS_DISABLED) != 0;
            // enabled records what we last applied. A grayed item we left
            // enabled belongs to the host, even across a system policy cycle.
            if (!disabled)
                enabled |= bit;
            if (disabled && !(enabled & bit) && allowed) {
                if (EnableMenuItem(bar, pos, MF_BYPOSITION | MF_ENABLED) != UINT(-1))
                    enabled |= bit;
            } else if (!disabled && !allowed) {
                if (EnableMenuItem(bar, pos, MF_BYPOSITION | MF_GRAYED) != UINT(-1))
                    enabled &= ~bit;
            }
            if ((!allowed || disabled) && selected == id) {
                // A second WM_MENUSELECT in this loop must not rearm a
                // command that the page just withdrew and then restored.
                if (tracking)
                    cancelledLamp = true;
                selected = 0;
            }
        }
    }
    // On maximize USER32 moves the resize border outside the visible
    // window. Only remeasure when the physical left inset can change.
    bool insetReserved{};
    bool RoomForInset(UINT dpi) const {
        // A single remaining slot still has room for the usual leading pad
        // and title. Dropping the other two slots must not shift Close.
        return RowSpace(dpi, controls);
    }
    bool PaddingChanged() const {
        // A parked window has no useful client width. Re-evaluate only
        // when its own title row crosses the minimum width for padding.
        return (PanelSlots() || (bar && bar == staging && !menus.source)) &&
               HasLamp(first) && insetReserved != RoomForInset(lights.dpi);
    }
    bool InsetChanged() const {
        return bar && HasLamp(first) && !IsIconic(root) &&
               (insetZoomed != (IsZoomed(root) != FALSE) || PaddingChanged());
    }
    bool Insert(HMENU menu, UINT dpi, bool mirror, UINT disabledByHost) {
        // A mirrored row with a business menu keeps its original slack on
        // the left. A standalone mirrored group is right-justified by
        // USER32, so the close item itself must reserve the left inset.
        const bool flush = !mirror || (menu == staging && !BusinessRow());
        insetReserved = HasLamp(first) && RoomForInset(dpi);
        int inset = insetReserved ? MulDiv(8, dpi, 96) : 0;
        insetZoomed = IsZoomed(root) != FALSE;
        if (inset && !insetZoomed) {
            // USER32 starts the first item at the client edge. Account for
            // the visible DWM frame once, in the first item's own padding.
            UINT edge{};
            const DWORD style = GetWindowLongW(root, GWL_STYLE) & ~WS_DLGFRAME;
            const DWORD extended = GetWindowLongW(root, GWL_EXSTYLE);
            RECT trim{};
            // A fixed frame retains the USER32 border after caption
            // retirement. It can be thinner OR thicker than the DWM stroke.
            if (nativeOrigin.classicStroke >= 0)
                edge = UINT(MulDiv(nativeOrigin.classicStroke, dpi, nativeOrigin.dpi));
            else if (fixedStroke >= 0 && (!frame.retiredDialogFrame || frame.fixedPadding))
                edge = UINT(MulDiv(fixedStroke, dpi, nativeOrigin.dpi));
            else if (!ToolkitRow() && !(style & WS_THICKFRAME) &&
                (nativeOrigin.dpi || (extended & WS_EX_DLGMODALFRAME) || role == Role::QtFrame ||
                 role == Role::StaticQtDialog) &&
                AdjustWindowRectExForDpi(&trim, style, FALSE, extended, dpi) && trim.left < 0)
                edge = UINT(-trim.left);
            else if (FAILED(DwmGetWindowAttribute(root, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS, &edge, sizeof(edge))))
                edge = 0;
            // WS_EX_CLIENTEDGE belongs to the content below the menu.
            // Compare the two USER32 layouts at this window's DPI. A
            // measured stroke (or a fixed trim) includes the client edge,
            // while DWM's visible border already excludes it.
            if (systemDialog && (extended & WS_EX_CLIENTEDGE) && edge &&
                (nativeOrigin.classicStroke >= 0 || (fixedStroke >= 0 && (!frame.retiredDialogFrame || frame.fixedPadding)) ||
                 trim.left < 0)) {
                RECT body{}, row{};
                if (AdjustWindowRectExForDpi(&body, style, TRUE, extended, dpi) &&
                    AdjustWindowRectExForDpi(&row, style, TRUE, extended & ~WS_EX_CLIENTEDGE, dpi) &&
                    row.left > body.left && row.left - body.left == body.right - row.right)
                    edge -= std::min(edge, UINT(row.left - body.left));
            }
            if (edge <= UINT(inset))
                inset -= int(edge);
        }
        mirroredGap = flush ? 0 : inset;
        faceShift = 0;
        labelAdjustment = 0;
        if (!menu || (menu != staging && !Conventional(menu)) || !lights.Prepare(dpi, flush ? inset : 0))
            return false;
        BITMAP dot{};
        if (!GetObjectW(lights.dots[1], sizeof(dot), &dot))
            return false;
        lampWidth = dot.bmWidth;
        rtl = mirror;
        // A native extension can subclass the AWT peer above us and consume
        // a lamp's WM_COMMAND as its own. Use ordinals on our bar only.
        if (menus.source && !menus.Populate(menu, first, title, role == Role::AwtFrame)) {
            menus.Unlink(menu);
            return false;
        }
        leading = GetSubMenu(menu, 0);
        MENUITEMINFOW split{sizeof(split), MIIM_FTYPE};
        split.fType = MFT_MENUBREAK;
        if (menu != staging && !SetMenuItemInfoW(menu, 0, TRUE, &split))
            return false;
        bar = menu;
        if (UsesFrameColor())
            UpdateCaptionColor(FrameColor(CaptionActive()));
        enabled = 0;
        wchar_t helpLabel[] = L"?";
        for (UINT i = 0; i < slots; ++i) {
            MENUITEMINFOW item{sizeof(item), MIIM_ID | MIIM_DATA | MIIM_FTYPE | MIIM_STATE};
            item.wID = ItemId(i);
            item.dwItemData = reinterpret_cast<ULONG_PTR>(this);
            // A bitmap-only menu command can be present yet blank on
            // nonclient redraw. Keep measurement and paint on the same path.
            item.fType = MFT_OWNERDRAW;
            if (item.wID == title) {
                item.fState = MFS_DISABLED;
            } else if (item.wID == help) {
                item.fType = HelpType();
                item.fMask |= MIIM_STRING;
                item.dwTypeData = helpLabel;
            } else {
                // Retain the native bitmap width and secondary identity.
                // Right justification must not propagate into business menus.
                if (rtl && !leading && !menus.count && i == Position(title) + 1)
                    item.fType |= MFT_RIGHTJUSTIFY;
                item.fMask |= MIIM_BITMAP;
                item.hbmpItem = lights.dots[item.wID - first];
            }
            if (item.wID != title) {
                const UINT bit = 1u << (item.wID - first);
                if (disabledByHost & bit) {
                    enabled |= bit;
                    item.fState = MFS_GRAYED;
                } else if (Allowed(item.wID))
                    enabled |= bit;
                else
                    item.fState = MFS_GRAYED;
            }
            if (!InsertMenuItemW(bar, i, TRUE, &item))
                return false;
        }
        if (menu == staging && GetMenu(root) == menus.source) {
            // USER32 sends WM_NCCALCSIZE synchronously once the completed
            // menu is in its slot. Retire the caption in that same pass.
            // The detached menu already owns the three leading slots. Close
            // the original accessibility and input path before publishing it.
            // Avoid even a transient client resize on CS_HREDRAW/CS_VREDRAW
            // surfaces. Their application may draw directly to the client DC.
            if ((role == Role::ReservedFrame || role == Role::DirectPanel || DrawingRow()) && !frame.retiredDialogFrame &&
                (!frame.RetireProxy(root, false, ToolkitRow() && nativeOrigin.bodyRim != 0 && (!scriptRow || fixedStroke >= 0)) ||
                 stopped || !frame.retiredDialogFrame || GetMenu(root) != menus.source))
                return false;
            publishing = true;
            const auto installed = SetMenu(root, menu);
            publishing = false;
            if (!installed)
                return false;
        }
        return Current();
    }
    // A frame can reserve a custom inset while delegating the caption to
    // USER32. Validate that row with the host, then check the mounted items
    // against the original client. A full-client reply owns its own title.
    RECT measuredBody{};
    bool UsesSystemFrame() {
        measuredBody = {};
        RECT bounds{};
        if (!GetWindowRect(root, &bounds))
            return false;
        const bool initial = IsRectEmpty(&bounds);
        if (initial && !GetWindowRect(GetWindow(root, GW_OWNER), &bounds))
            return false;
        WINDOWPOS pos{root, nullptr, 0, 0, 0, 0, refreshFlags};
        NCCALCSIZE_PARAMS layout{{bounds, bounds, bounds}, &pos};
        auto system = layout;
        checkingFrame = true;
        SendMessageW(root, WM_NCCALCSIZE, TRUE, reinterpret_cast<LPARAM>(&layout));
        if (!stopped)
            DefWindowProcW(root, WM_NCCALCSIZE, TRUE, reinterpret_cast<LPARAM>(&system));
        checkingFrame = false;
        const auto &body = layout.rgrc[0];
        if (stopped || EqualRect(&body, &bounds))
            return false;
        // During restore USER32 can still be calculating from the iconic
        // bounds. A matching system pass does not need a visible client.
        if (EqualRect(&body, &system.rgrc[0]))
            return true;
        if (body.top <= bounds.top || IsRectEmpty(&body))
            return false;
        if (bar && bar == staging && GetMenu(root) == bar && nativeOrigin.dpi && !menus.source)
            return body.top < bounds.bottom && body.left >= bounds.left && body.right <= bounds.right;
        if (initial || IsIconic(root) || GetMenu(root) || !(GetWindowLongW(root, GWL_STYLE) & WS_SYSMENU))
            return false;
        RECT live{};
        if (!GetClientRect(root, &live) || IsRectEmpty(&live))
            return false;
        MapWindowPoints(root, nullptr, reinterpret_cast<POINT *>(&live), 2);
        const LONG end = (std::min)(live.top, body.top);
        if (end <= bounds.top || live.bottom > bounds.bottom || live.left < bounds.left || live.right > bounds.right)
            return false;
        bool drag = false;
        const LONG y = bounds.top + (end - bounds.top) / 2;
        for (int x : {1, 2, 3}) {
            const LONG point = live.left + MulDiv(live.right - live.left, x, 4);
            const auto hit = SendMessageW(root, WM_NCHITTEST, 0, MAKELPARAM(point, y));
            if (stopped || hit == HTCLIENT || hit == HTMENU)
                return false;
            drag |= hit == HTCAPTION;
        }
        if (!drag || GetMenu(root) || !GetDpiForWindow(root))
            return false;
        nativeOrigin.dpi = GetDpiForWindow(root);
        nativeOrigin.captionInset = live.top - bounds.top;
        nativeOrigin.thick = !!(GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME);
        nativeOrigin.tool = !!(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
        measuredBody = live;
        return true;
    }
    bool MeasuredRowFits() {
        if (IsRectEmpty(&measuredBody))
            return true;
        RECT live{}, row{};
        if (!bar || bar != staging || GetMenu(root) != bar || !GetClientRect(root, &live))
            return false;
        MapWindowPoints(root, nullptr, reinterpret_cast<POINT *>(&live), 2);
        if (!EqualRect(&live, &measuredBody))
            return false;
        for (UINT i = 0; i < slots; ++i) {
            RECT item{};
            if (!GetMenuItemRect(root, bar, i, &item) || stopped || IsRectEmpty(&item) ||
                item.bottom > live.top || (i && (item.top != row.top || item.bottom != row.bottom)))
                return false;
            row = item;
        }
        measuredBody = {};
        return true;
    }
    // A navigation frame can create, show or discard its Ribbon after
    // first paint. Follow only the frame's own direct dock(s). Never change
    // their styles, commands, children or layout.
    bool ribbonActive{}, ribbonQueued{};
    HWND fullHeightSurface{};
    // Shell extensions can use a compact row only when restored. Sample
    // each native layout once, after the sizing transaction has unwound.
    struct ShellInset { LONG top{}; UINT dpi{}; } shellInsets[2]{};
    bool shellZoom{}, shellParked{};
    void CaptureShellInset() {
        nativeOrigin.Capture(root);
        shellZoom = IsZoomed(root) != FALSE;
        shellInsets[shellZoom] = {nativeOrigin.captionInset, nativeOrigin.dpi};
    }
    void RefreshShellRow() {
        if (role != Role::ShellNavigation || toolbar || ribbonActive || changing || tracking || stopped ||
            IsIconic(root) || !IsWindowVisible(root))
            return;
        const bool zoom = IsZoomed(root) != FALSE;
        if (bar && (bar != staging || menus.source || GetMenu(root) != bar))
            return;
        const bool resumed = shellParked;
        shellParked = false;
        if (bar && shellZoom == zoom && !resumed)
            return;
        changing = true;
        if (bar && shellZoom == zoom) {
            recheckFrame = true;
            if (!Bind())
                Reflow();
        } else if (bar && shellInsets[zoom].dpi == GetDpiForWindow(root) && shellInsets[zoom].dpi) {
            shellZoom = zoom;
            nativeOrigin.captionInset = shellInsets[zoom].top;
            nativeOrigin.dpi = shellInsets[zoom].dpi;
            Reflow();
        } else {
            if (bar) {
                Remove();
                if (!stopped) {
                    frame.Restore(root);
                    RetireStaging();
                    Reflow();
                }
            }
            // A transient iconic rectangle is not evidence that the
            // restored tab owns its caption. Probe only a complete tab.
            if (!stopped && native_frame::DirectUINavigation(root)) {
                recheckFrame = true;
                if (Bind())
                    Reflow();
            }
        }
        changing = false;
    }
    std::vector<HWND> ribbonNodes;
    void QueueRibbon() {
        const auto msg = windows_ribbon::ReconcileMessage();
        if (!stopped && !ribbonQueued && msg)
            ribbonQueued = PostMessageW(root, msg, 0, 0) != FALSE;
    }
    // Observe only the direct SDK path. A dock may outlive the inner NetUI
    // pane, and a hidden ancestor need not send WM_SHOWWINDOW to the leaf.
    static LRESULT CALLBACK RibbonNode(HWND node, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
        const bool retiring = msg == WM_NCDESTROY;
        const bool position = msg == WM_WINDOWPOSCHANGED && l &&
                              (reinterpret_cast<WINDOWPOS *>(l)->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW));
        const bool visible =
            msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && l &&
            ((reinterpret_cast<STYLESTRUCT *>(l)->styleOld ^ reinterpret_cast<STYLESTRUCT *>(l)->styleNew) &
             WS_VISIBLE);
        if (retiring)
            RemoveWindowSubclass(node, RibbonNode, id);
        if (retiring || position || visible || msg == WM_SHOWWINDOW ||
            (msg == WM_PARENTNOTIFY && (LOWORD(w) == WM_CREATE || LOWORD(w) == WM_DESTROY))) {
            DWORD_PTR data{};
            if (GetWindowSubclass(HWND(id), Control, profile, &data) && data)
                (*reinterpret_cast<Owner *>(data))->QueueRibbon();
        }
        return DefSubclassProc(node, msg, w, l);
    }
    void ObserveRibbon(bool detach = false) {
        const auto id = UINT_PTR(root);
        std::vector<HWND> next;
        if (!detach) {
            for (HWND dock{}; (dock = FindWindowExW(root, dock, L"UIRibbonCommandBarDock", nullptr));) {
                HWND node = dock;
                for (auto cls : {L"UIRibbonCommandBar", L"UIRibbonWorkPane", L"NUIPane", L"NetUIHWND", L""}) {
                    if (!node || GetWindowThreadProcessId(node, nullptr) != GetCurrentThreadId())
                        break;
                    if (SetWindowSubclass(node, RibbonNode, id, 0))
                        next.push_back(node);
                    if (*cls)
                        node = FindWindowExW(node, nullptr, cls, nullptr);
                }
            }
        }
        for (auto node : ribbonNodes)
            if (std::find(next.begin(), next.end(), node) == next.end())
                RemoveWindowSubclass(node, RibbonNode, id);
        ribbonNodes.swap(next);
    }
    bool StartToolbar() {
        RECT bounds{};
        POINT client{};
        HWND dock{};
        fullHeightSurface = role == Role::ShellNavigation && GetWindowRect(root, &bounds) &&
                            ClientToScreen(root, &client) && client.y == bounds.top
                                ? windows_ribbon::ExtendedSurface(root, dock) : nullptr;
        toolbar = std::make_shared<windows_ribbon::SystemToolbar>();
        if (!toolbar->Create(root, first) || stopped || !frame.RetireProxy(root) || !frame.retiredDialogFrame ||
            stopped || !toolbar->Layout())
            return false;
        dwmCaption.Update(root, true);
        toolbar->Show();
        SyncToolbar();
        return !stopped && toolbar->Ready();
    }
    void RestoreToolbar() {
        fullHeightSurface = nullptr;
        toolbar->Stop(false);
        toolbar.reset();
        dwmCaption.Update(root, false);
        frame.Restore(root);
        Reflow();
    }
    void ReconcileRibbon() {
        if (stopped || changing || tracking || IsIconic(root) || !IsWindowVisible(root))
            return;
        ObserveRibbon();
        changing = true;
        if (toolbar && (!frame.retiredDialogFrame || !toolbar->Ready() || !toolbar->Layout()))
            RestoreToolbar();
        if (!stopped && !toolbar && !bar && windows_ribbon::SystemSlot(root)) {
            if (!StartToolbar())
                RestoreToolbar();
        }
        changing = false;
        if (!toolbar && role == Role::ShellNavigation) {
            ChangeRibbon(false);
            RefreshShellRow();
        }
        Resume();
    }
    static LRESULT CALLBACK RibbonDock(HWND dock, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
        const bool retiring = msg == WM_NCDESTROY;
        const bool position = (msg == WM_WINDOWPOSCHANGING || msg == WM_WINDOWPOSCHANGED) && l &&
                              (reinterpret_cast<const WINDOWPOS *>(l)->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW));
        const bool style =
            msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) && l &&
            ((reinterpret_cast<const STYLESTRUCT *>(l)->styleOld ^ reinterpret_cast<const STYLESTRUCT *>(l)->styleNew) &
             WS_VISIBLE);
        if (!retiring && !position && !style && msg != WM_SHOWWINDOW)
            return DefSubclassProc(dock, msg, w, l);
        auto parent = reinterpret_cast<HWND>(id);
        DWORD_PTR data{};
        Owner keep;
        if (GetWindowSubclass(parent, Control, profile, &data) && data)
            keep = *reinterpret_cast<Owner *>(data);
        const bool detached = GetAncestor(dock, GA_PARENT) != parent;
        if (retiring || detached || !keep)
            RemoveWindowSubclass(dock, RibbonDock, id);
        if (!keep || keep->role != Role::ShellNavigation || keep->toolbar)
            return DefSubclassProc(dock, msg, w, l);
        const bool showing =
            (msg == WM_SHOWWINDOW && w && !l) ||
            (msg == WM_WINDOWPOSCHANGING && (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW));
        if (showing && !detached)
            keep->ChangeRibbon(true);
        const auto result = DefSubclassProc(dock, msg, w, l);
        if (!showing && !keep->stopped && (retiring || detached || style || msg == WM_WINDOWPOSCHANGED))
            keep->ChangeRibbon(false, retiring || detached ? dock : nullptr);
        return result;
    }
    bool RibbonDocks(bool detach = false, HWND skip = nullptr) {
        bool visible = !detach && windows_ribbon::ShellBridge(root);
        const auto id = reinterpret_cast<UINT_PTR>(root);
        for (HWND dock{}; (dock = FindWindowExW(root, dock, L"UIRibbonCommandBarDock", nullptr));) {
            if (dock == skip)
                continue;
            if (detach) {
                RemoveWindowSubclass(dock, RibbonDock, id);
                continue;
            }
            DWORD_PTR data{};
            if (GetWindowThreadProcessId(dock, nullptr) == GetCurrentThreadId() &&
                !GetWindowSubclass(dock, RibbonDock, id, &data))
                SetWindowSubclass(dock, RibbonDock, id, 0);
            if (GetWindowLongW(dock, GWL_STYLE) & WS_VISIBLE)
                visible = true;
        }
        return visible;
    }
    void ChangeRibbon(bool showing, HWND retiring = nullptr) {
        if (stopped || changing)
            return;
        const bool visible = showing || RibbonDocks(false, retiring);
        if (visible == ribbonActive)
            return;
        selected = 0;
        recheckFrame = true;
        if (tracking) {
            cancelledLamp = true;
            return; // The menu exit path rechecks actual ownership.
        }
        changing = true;
        Bind(false, showing, retiring);
        Reflow();
        changing = false;
        Resume();
    }
    // These backends support decoration changes. GLFW uses its requested
    // decorations while winit reads the live style in adjust_rect. Restore
    // the original margins before either commits new window bounds.
    bool ToolkitFixed(DWORD style) const {
        if (role == Role::Winit || scriptRow)
            return (style & (WS_CHILD | WS_SYSMENU | WS_THICKFRAME)) == WS_SYSMENU;
        constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME;
        return (style & mask) == (WS_SYSMENU | WS_MINIMIZEBOX);
    }
    void ToolkitMetrics(UINT dpi) {
        // Keep measured script form margins across title updates. The
        // host supplies a new frame when it changes sizing capabilities.
        if (scriptRow) {
            const bool sizing = !frame.fixedPadding && (GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME);
            if (!clientFrame && nativeOrigin.dpi && nativeOrigin.thick == sizing)
                return;
            // Do not leave a temporary modal edge or rendering policy on
            // the new resizable frame when a script replaces its style.
            nativeOrigin.RestoreClassic(root);
            fixedStroke = -1;
        }
        nativeOrigin = {};
        fixedZoomSlot = false;
        if (clientFrame || !dpi)
            return;
        DWORD style = DWORD(GetWindowLongW(root, GWL_STYLE)) | WS_CAPTION;
        if (role == Role::Tauri && !(style & WS_THICKFRAME))
            return;
        if (frame.fixedPadding)
            style &= ~WS_THICKFRAME;
        RECT frameRect{};
        const DWORD ex = GetWindowLongW(root, GWL_EXSTYLE);
        if ((style & WS_CHILD) || (role == Role::Glfw && (style & WS_POPUP)) ||
            !AdjustWindowRectExForDpi(&frameRect, style, FALSE, ex, dpi))
            return;
        nativeOrigin.dpi = dpi;
        nativeOrigin.captionInset = -frameRect.top;
        nativeOrigin.thick = (style & WS_THICKFRAME) != 0;
        if (ToolkitFixed(style)) {
            nativeOrigin.bodyRim = -frameRect.left;
            // A return to the same classic frame must reuse the measured
            // stroke. DWM still reports the previous resize frame here.
            if (scriptRow && scriptClassicDpi == dpi &&
                nativeOrigin.bodyRim == GetSystemMetricsForDpi(SM_CXDLGFRAME, dpi))
                nativeOrigin.classicStroke = scriptClassicStroke;
            fixedZoomSlot = !(style & WS_MAXIMIZEBOX);
        }
    }
    bool Bind(bool remeasure = false, bool showingRibbon = false, HWND retiringDock = nullptr) {
        if (role == Role::ShellNavigation) {
            const bool visible = showingRibbon || RibbonDocks(false, retiringDock);
            // While the dock owned the header the host may have switched
            // to a different page, caption bridge or a business menu.
            // Do not reclaim a row until the original navigation role returns.
            if (!visible && ribbonActive && !native_frame::DirectUINavigation(root))
                return false;
            if (visible != ribbonActive)
                recheckFrame = true;
            ribbonActive = visible;
            if (visible) {
                shellInsets[0] = shellInsets[1] = {};
                recheckFrame = false;
                clientFrame = true;
                if (bar || frame.retiredDialogFrame) {
                    Remove();
                    frame.Restore(root);
                    RetireStaging();
                }
                return false;
            }
        }
        if (role == Role::Xui)
            xuiCaption.Refresh(root);
        // IsIconic clears before the parked rectangle is replaced. Do not
        // remove our menu in that interval: the Shell would lay out its
        // navigation and details panes against the minimized width.
        const bool parkedRow = shellParked && bar && bar == staging && GetMenu(root) == bar &&
                               frame.retiredDialogFrame && !menus.source;
        if (recheckFrame && !parkedRow && !IsIconic(root) && (GetWindowLongW(root, GWL_STYLE) & WS_BORDER)) {
            recheckFrame = false;
            clientFrame = !UsesSystemFrame();
            if (stopped)
                return false;
            if (role == Role::Flutter) {
                // window_manager saves our retired border just before
                // switching to a client frame, then reuses it on restore.
                if (clientFrame && frame.retiredDialogFrame && bar)
                    flutterClientFrame = (GetWindowLongW(root, GWL_STYLE) & savedFrameMask) | flutterResize;
                if (!clientFrame)
                    flutterClientFrame = 0;
            }
        }
        // Some plugins write back the retired border before they stop
        // reporting a fullscreen client. No row is mounted at this point.
        // Keep that exact border through the interim pass. The next frame
        // change binds the row, or detach returns the original caption.
        if (role == Role::Flutter && clientFrame && frame.retiredDialogFrame && !bar)
            return false;
        auto menu = GetMenu(root);
        if (role == Role::ShellNavigation && !menu && !clientFrame && !frame.retiredDialogFrame && !IsIconic(root))
            CaptureShellInset();
        const auto dpi = GetDpiForWindow(root);
        const bool mirror = (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
        // A resizable Tao webview uses the same native frame as winit.
        // Restore the original body inset even when first seen minimized.
        if (ToolkitRow() || (role == Role::Tauri &&
            (nativeOrigin.dpi || (GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME))))
            ToolkitMetrics(dpi);
        const UINT next = clientFrame ? 0 : LayoutCommands();
        // Swing's JMenuBar and WUI's command bar stay in the client.
        // Heavyweight AWT and Tk menus keep their own original indices.
        const bool singleRow = native_frame::Fixed(role) || role == Role::Xui || role == Role::Vcl ||
                               role == Role::FormsBody || role == Role::ScrollText || role == Role::QtFrame ||
                               native_frame::SwitchableFrame(role) || native_frame::Awt(role);
        const bool nativeItems =
            role == Role::AwtFrame || NativeBusinessMenu(role) || (role == Role::Tk && TkClient(root));
        // A Qt context-help caption has a trailing help command, with no
        // provision for an additional native menu beneath it.
        const bool borrow = nativeItems && menu && menu != staging &&
                            !((role == Role::QtFrame || quickFrame) && (next & helpSlot)) &&
                            NativeMenuRow::Accepts(menu, first, title);
        if (next && ((!singleRow && !nativeItems) || !menu || menu == staging || borrow)) {
            if (controls == next && dpi == lights.dpi && mirror == rtl && !InsetChanged()) {
                // A no-op DrawMenuBar on exit must not cancel a queued
                // positional command or lamp. Compare labels on refresh
                // so a real row change still invalidates the selection.
                const bool queued = (menus.byPosition && positionMenu) || (selected && selected == pendingCommand);
                if ((!remeasure || queued) && Current(remeasure))
                    return true;
                if (menus.source && CaptionCurrent() && RefreshBusinessRow())
                    return true;
            }
            const bool sameBar = bar && menu == bar;
            const UINT disabledByHost = Remove(true);
            if (staging && menu != staging)
                RetireStaging();
            if (borrow) {
                staging = CreateMenu();
                if (staging) {
                    menus.source = menu;
                }
                menu = staging;
            } else if (!menu && (singleRow || nativeItems)) {
                // Tk may add, remove or replace the menu independently of
                // showing the wrapper. Keep its TkChild in the client area.
                menu = staging = CreateMenu();
            }
            controls = next;
            slots = std::popcount(controls) + 1;
            if (Insert(menu, dpi, mirror, sameBar ? disabledByHost : 0) &&
                (frame.retiredDialogFrame || frame.RetireProxy(root, HelpAccountedFor(), KeepDialogPadding())) && frame.retiredDialogFrame &&
                !stopped && Current() && nativeOrigin.MountClassic(root) && !stopped) {
                AlignMirroredMenu();
                if (stopped || !bar)
                    return false;
                dwmCaption.Update(root, true);
                return !stopped;
            }
        }
        Remove();
        if (!stopped) {
            frame.Restore(root);
            RetireStaging();
        }
        return false;
    }
    void Reflow() {
        if (stopped)
            return;
        if (SetWindowPos(root, nullptr, 0, 0, 0, 0, refreshFlags))
            ++frameRefreshes;
        // Recheck late caption acquisition as well as the initial attach.
        if (!stopped && !IsRectEmpty(&measuredBody) && !MeasuredRowFits() && !stopped) {
            measuredBody = {};
            Remove();
            if (!stopped) {
                frame.Restore(root);
                RetireStaging();
            }
        }
    }
    // A mirrored business menu cannot use MFT_RIGHTJUSTIFY: that flag
    // would also move the app's popups. Measure the native leftover space
    // once per bind and let USER32 resize only our disabled title item.
    void AlignMirroredMenu() {
        if (!mirroredGap || !rtl || !bar || !leading || tracking || IsIconic(root))
            return;
        RECT client{}, close{}, label{};
        if (!GetClientRect(root, &client) || !GetMenuItemRect(root, bar, Position(first), &close) ||
            !GetMenuItemRect(root, bar, Position(title), &label) || stopped || !bar ||
            close.top != label.top || close.right > label.left)
            return;
        MapWindowPoints(root, nullptr, reinterpret_cast<POINT *>(&client), 2);
        int gap = close.left - client.left;
        int target = mirroredGap;
        // The preserved body can be narrower than the small caption.
        // Measure from the visible frame before adjusting the title item.
        RECT visible{};
        if (nativeOrigin.dpi && SUCCEEDED(DwmGetWindowAttribute(root, DWMWA_EXTENDED_FRAME_BOUNDS,
                                                               &visible, sizeof(visible)))) {
            POINT edge{visible.left, visible.top};
            if (visible.right > visible.left && PhysicalToLogicalPointForPerMonitorDPI(root, &edge)) {
                gap = close.left - edge.x;
                target = MulDiv(8, lights.dpi, 96);
            }
        }
        if (gap < 0 || gap > lampWidth || gap == target || label.right - label.left <= target)
            return;
        // At fractional scale the last pixel can belong to USER32's
        // keyboard gutter. Consuming it can force Close onto a second row.
        if (std::abs(gap - target) == 1) {
            faceShift = target - gap;
            return;
        }
        labelAdjustment = gap - target;
        RemeasureTitle();
        // USER32 may reserve an extra gutter for native keyboard cues.
        // Never spend that space if doing so breaks the caption row.
        if (!stopped && bar &&
            (!GetMenuItemRect(root, bar, Position(first), &close) ||
             !GetMenuItemRect(root, bar, Position(title), &label) || close.top != label.top ||
             close.right > label.left) && !stopped && bar) {
            labelAdjustment = 0;
            RemeasureTitle();
        }
    }
    // Ask USER32 to remeasure just the label when the available width changes.
    void MeasureWidth(const RECT &proposed) {
        RECT trim{};
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        const DWORD ex = GetWindowLongW(root, GWL_EXSTYLE);
        if (IsIconic(root) || !AdjustWindowRectExForDpi(&trim, style, FALSE, ex, lights.dpi))
            return;
        const int next = (proposed.right - proposed.left) - (trim.right - trim.left);
        if (width == next || next <= 0)
            return;
        width = next;
        if (!changing && ((HasHelp() && PrivateHelpRow() && FullHelpRow(lights.dpi) != HasLamp(first + 1)) ||
                          (PanelSlots() && controls != LayoutCommands()) || PaddingChanged())) {
            changing = true;
            Bind();
            changing = false;
            Resume();
            return;
        }
        RemeasureTitle();
    }
    void RemeasureTitle() {
        // USER32 caches owner-draw widths for the lifetime of the item.
        // Changing fType to its existing value does not discard this cache.
        auto text = win32_mdi::Item();
        const auto pos = Position(title);
        if (!GetMenuItemInfoW(bar, pos, TRUE, &text) || !Mine(text) || text.wID != title)
            return;
        text.fMask = MIIM_ID | MIIM_DATA | MIIM_FTYPE | MIIM_STATE;
        if (RemoveMenu(bar, pos, MF_BYPOSITION) && !InsertMenuItemW(bar, pos, TRUE, &text)) {
            Remove();
            frame.Restore(root);
        }
    }
    bool OwnPaint(UINT id, ULONG_PTR data) const {
        if (id == help)
            return PrivateHelpRow() && HasHelp() && data == reinterpret_cast<ULONG_PTR>(this);
        if (id != title && !HasLamp(id))
            return false;
        if (data == reinterpret_cast<ULONG_PTR>(this))
            return true;
        if (data || id == title || !bar || bar != staging)
            return false;
        auto item = win32_mdi::Item();
        return GetMenuItemInfoW(bar, Position(id), TRUE, &item) && item.wID == id && Mine(item);
    }
    NativeMenuPaint Painter() const {
        return {root, lights,    first,        title,      UINT(std::popcount(controls & allLights)), width + labelAdjustment, lampWidth,
                rtl,  HasHelp(), captionBrush, captionText,
                lights.firstInset, faceShift};
    }
    bool Measure(MEASUREITEMSTRUCT &item) const {
        if (item.CtlType != ODT_MENU || !OwnPaint(item.itemID, item.itemData))
            return false;
        Painter().Measure(item);
        return true;
    }
    bool Draw(DRAWITEMSTRUCT &item) {
        if (item.CtlType != ODT_MENU || !OwnPaint(item.itemID, item.itemData) ||
            reinterpret_cast<HMENU>(item.hwndItem) != bar || !Painter().Draw(item))
            return false;
        // USER32 leaves a drag gutter after the last item. Use the actual
        // menu bounds, never the monitor or the application's popup row.
        if (menus.source && captionBrush && !HasHelp() && Position(item.itemID) == slots - 1) {
            MENUBARINFO info{sizeof(info)};
            RECT last{};
            if (GetMenuBarInfo(root, OBJID_MENU, 0, &info) && info.hMenu == bar &&
                GetMenuItemRect(root, bar, slots - 1, &last) && last.top == info.rcBar.top) {
                const LONG gap = rtl ? last.left - info.rcBar.left : info.rcBar.right - last.right;
                if (gap > 0) {
                    auto gutter = item.rcItem;
                    gutter.left = gutter.right;
                    gutter.right += gap;
                    FillRect(item.hDC, &gutter, captionBrush);
                }
            }
        }
        // Count the caption once, not each of the individual lamp glyphs.
        if (item.itemID == title)
            ++captionPaints;
        return true;
    }
    LRESULT MetricValue(Metric key, LPARAM index) const {
        if (key == Metric::ButtonCenterX || key == Metric::ButtonCenterY) {
            if (toolbar)
                return toolbar->Center(int(index), key == Metric::ButtonCenterX);
            RECT r{};
            if (index < 0 || index > 2 || !bar || !HasLamp(first + UINT(index)) || !Current() ||
                !GetMenuItemRect(root, bar, Position(first + UINT(index)), &r))
                return 0;
            return key == Metric::ButtonCenterX
                ? r.left + (r.right - r.left + Painter().Inset(first + UINT(index), r.right - r.left)) / 2 + faceShift
                : (r.top + r.bottom) / 2;
        }
        if (key == Metric::Refreshes)
            return frameRefreshes;
        if (key == Metric::CaptionPaints)
            return captionPaints;
        if (key == Metric::AdapterMode)
            return (link || role == Role::ManagedFrame) ? reinterpret_cast<UINT_PTR>(GetPropW(root, AdapterProperty))
                                                        : profile;
        if (key == Metric::InlineKind)
            return toolbar ? 13 : 23;
        if (toolbar && (key == Metric::InlineWidth || key == Metric::InlineHeight))
            return toolbar->Size(key == Metric::InlineWidth);
        if (key == Metric::InlineOriginalButtonsEnabled || key == Metric::InlineOriginalButtonsVisible)
            return !frame.retiredDialogFrame;
        if ((key == Metric::InlineWidth || key == Metric::InlineHeight) && Current()) {
            RECT red{}, last{};
            if (GetMenuItemRect(root, bar, Position(first), &red) &&
                GetMenuItemRect(root, bar, (rtl ? Position(title) + 1 : Position(title) - 1), &last) &&
                red.top == last.top)
                return key == Metric::InlineWidth ? last.right - red.left : red.bottom - red.top;
        }
        return 0;
    }
    void Release(bool destroy) {
        if (stopped)
            return;
        stopped = changing = true;
        if (!destroy)
            ReturnSizeCommand();
        ClearPendingPage();
        DropImage();
        if (toolbar)
            toolbar->Stop(destroy);
        if (role == Role::Xui)
            xuiCaption.Stop(destroy);
        if (role == Role::ShellNavigation)
            RibbonDocks(true);
        if (!ribbonNodes.empty())
            ObserveRibbon(true);
        ClearPageSelection();
        if (role == Role::TaskPrompt)
            ClearStacks();
        DWORD_PTR data{};
        if (GetWindowSubclass(root, Control, profile, &data) && reinterpret_cast<Owner *>(data)->get() == this &&
            RemoveWindowSubclass(root, Control, profile))
            delete reinterpret_cast<Owner *>(data);
        watch.Stop();
        if (!destroy && (savedFrame || flutterClientFrame)) {
            const auto current = GetWindowLongW(root, GWL_STYLE) & savedFrameMask;
            if (savedFrame && !(current & (WS_CHILD | WS_CAPTION)))
                SetWindowSubclass(root, role == Role::Xui ? ReturnSavedFrame<true> : ReturnSavedFrame<false>, profile,
                                  savedFrame);
            else if (flutterClientFrame && current == ((flutterClientFrame & ~flutterResize) | WS_DLGFRAME))
                SetWindowSubclass(root, ReturnSavedFrame<false>, profile, flutterClientFrame);
        }
        if (link) {
            link->binding = nullptr;
            link = nullptr;
        } else if (GetPropW(root, OwnerProperty) == owner) {
            if ((native_frame::SwitchableFrame(role) || role == Role::WindowsRibbon) && IsOriginalTitlePending(root))
                RemovePropW(root, chrome::OriginalTitleProperty);
            for (auto key :
                 {OwnerProperty, InlineProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(root, key);
        }
        bool restore = bar || frame.retiredDialogFrame;
        // Let SetMenu remove the row and restore the caption in the same
        // frame pass. Qt otherwise lays out a page for a captionless window.
        if (!destroy && (role == Role::StaticQtDialog || role == Role::QtSystemFrame || frameDpi || DrawingRow()) && restore)
            frame.Restore(root);
        Remove();
        RetireStaging(destroy);
        if (!destroy && restore) {
            frame.Restore(root);
            SetWindowPos(root, nullptr, 0, 0, 0, 0, refreshFlags);
        }
    }
    DWORD Attach(const Owner &self) {
        if (role == Role::None)
            return ERROR_NOT_SUPPORTED;
#if !defined(WINDOWCHANGER_LOCAL_TK) && !defined(WINDOWCHANGER_LOCAL_AWT)
        if (!link) {
            DWORD pid{};
            GetWindowThreadProcessId(owner, &pid);
            process = OpenProcess(SYNCHRONIZE, FALSE, pid);
            if (!process || !watch.Start(root, process, owner, role != Role::ReservedFrame))
                return ERROR_NOT_SUPPORTED;
        }
#endif
        RECT client{};
        if (!Expire() || !GetClientRect(root, &client))
            return ERROR_NOT_SUPPORTED;
        width = client.right - client.left;
        CaptureSystemRow();
        if (nativeOrigin.dpi && (!IsWindow(root) || GetPropW(root, RequestProperty) != owner))
            return ERROR_NOT_SUPPORTED;

        if (role == Role::ReservedFrame && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP)) {
            RECT original{};
            POINT pt{};
            frameDpi = GetDpiForWindow(root);
            if (!frameDpi || !GetWindowRect(root, &original) || !ClientToScreen(root, &pt) || pt.y <= original.top)
                return ERROR_NOT_SUPPORTED;
            originalInset = pt.y - original.top;
        }
        auto ptr = std::make_unique<Owner>(self);
        if (!SetWindowSubclass(root, Control, profile, reinterpret_cast<DWORD_PTR>(ptr.get())))
            return ERROR_NOT_SUPPORTED;
        if (link) {
            link->binding = ptr.get();
            link->busy = [](void *p) -> BOOL {
                const auto &self = *static_cast<Owner *>(p);
                return self->changing || self->tracking;
            };
            link->release = [](void *p) {
                auto keep = *static_cast<Owner *>(p);
                keep->Release(false);
            };
        }
        ptr.release();
        if (role == Role::TaskPrompt && !WatchStacks()) {
            Release(false);
            return ERROR_NOT_SUPPORTED;
        }
        changing = true;
        initialDialogLayout = role == Role::StaticQtDialog && !IsWindowVisible(root);
        const bool canvas = WaitingForGlfwDecoration(root, role);
        // A Shell tab may start with the Ribbon extended into the caption.
        // Keep its navigation role for later transitions to a system row.
        ribbonActive = role == Role::ShellNavigation && windows_ribbon::SystemSlot(root);
        if (!ribbonActive && native_frame::SwitchableFrame(role))
            clientFrame = canvas || !UsesSystemFrame();
        // An already minimized frame missed WM_SIZE before this binding existed.
        recheckFrame = IsIconic(root) && (role == Role::Tauri || role == Role::Winit);
        // A generic drawing surface must actually use the system frame.
        // Leave a custom nonclient layout alone, including its ownership.
        if (clientFrame && !canvas && native_frame::RequiresSystemFrame(role)) {
            Release(false);
            return ERROR_NOT_SUPPORTED;
        }
        zoomState.Capture(root);
        if (role == Role::WindowsRibbon || role == Role::ShellNavigation)
            ObserveRibbon();
        if (role == Role::WindowsRibbon || ribbonActive) {
            if (!StartToolbar()) {
                Release(false);
                return ERROR_NOT_SUPPORTED;
            }
        } else if (!stopped && !clientFrame && Bind())
            Reflow();
        if (!stopped && frameDpi && !SyncImage(true)) {
            Release(false);
            return ERROR_NOT_SUPPORTED;
        }
        if (stopped || (!clientFrame && (!(toolbar ? toolbar->Ready() : Current()) || !frame.retiredDialogFrame)) ||
            watch.ReleaseRequested() ||
            (link && role == Role::ManagedFrame ? !GetPropW(root, OwnerLeaseProperty)
                                                : GetPropW(root, RequestProperty) != owner) ||
            (link ? GetPropW(root, OwnerProperty) != owner
                  : (GetPropW(root, OwnerProperty) || !SetPropW(root, OwnerProperty, owner))) ||
            !SetPropW(root, clientFrame ? chrome::OriginalTitleProperty : InlineProperty,
                      reinterpret_cast<HANDLE>(clientFrame ? 2 : profile))) {
            Release(false);
            return ERROR_NOT_SUPPORTED;
        }
        changing = false;
        Resume();
        return ERROR_SUCCESS;
    }
    bool ToolbarAllowed(UINT id) const {
        if (id < first || id > first + 2 || !IsWindowEnabled(root) || IsIconic(root))
            return false;
        const auto style = GetWindowLongW(root, GWL_STYLE);
        if (!(style & WS_SYSMENU) || (id == first && (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE)) ||
            (id == first + 1 && !(style & WS_MINIMIZEBOX)) || (id == first + 2 && !(style & WS_MAXIMIZEBOX)))
            return false;
        return Allowed(id);
    }
    void SyncToolbar() {
        toolbar->Sync([this](UINT id) { return ToolbarAllowed(id); });
    }
    // Both the menu and Ribbon replace native commands. Without a title
    // object, MSAA synthesizes five children even for a non-visible caption.
    // Leave the actual toolbar and all other accessibility requests alone.
    bool RetiredCaption(UINT msg, WPARAM w, LPARAM l, LRESULT &reply) noexcept {
        if (caption_input::RetiredMessage(root, msg, w, l, reply))
            return true;
        if (msg != WM_GETOBJECT || LONG(l) != OBJID_TITLEBAR)
            return false;
        reply = styler::HiddenCaption::Reply(w, hidden);
        return reply != 0;
    }
    LRESULT ToolbarDispatch(UINT msg, WPARAM w, LPARAM l, DWORD_PTR data) {
        if (msg == WM_NOTIFY && l && toolbar->Toolbar() && reinterpret_cast<NMHDR *>(l)->hwndFrom == toolbar->Toolbar())
            return 0;
        if (stopped || changing)
            return DefSubclassProc(root, msg, w, l);
        if (msg == WM_GETMINMAXINFO && l)
            return frame.AfterLimits(root, w, l, Control, profile, data);
        if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l)
            return NativeCaptionFrame::AfterStyle(root, w, l, Control, profile, data,
                                                  [this](STYLESTRUCT &s) { frame.GuardRefresh(s); });
        if (msg == WM_COMMAND && l && HWND(l) == toolbar->Toolbar() && !HIWORD(w)) {
            const UINT id = LOWORD(w);
            if (toolbar->Ready() && frame.retiredDialogFrame && ToolbarAllowed(id))
                SendMessageW(root, WM_SYSCOMMAND, Command(id), 0);
            return 0;
        }
        if (msg == WM_CONTEXTMENU && HWND(w) == toolbar->Toolbar())
            return DefWindowProcW(root, WM_NCRBUTTONUP, HTCAPTION, l);
        if (frame.retiredDialogFrame) {
            LRESULT reply{};
            if (RetiredCaption(msg, w, l, reply))
                return reply;
            if (msg == WM_NCHITTEST) {
                const auto hit = DefSubclassProc(root, msg, w, l);
                return stopped ? hit : toolbar->Hit(w, l, hit);
            }
            if (toolbar->Forward(msg, w, l))
                return 0;
        }
        const auto result = DefSubclassProc(root, msg, w, l);
        if (stopped || changing)
            return result;
        if (msg == WM_PAINT || msg == WM_NCACTIVATE || msg == WM_NCPAINT)
            toolbar->Paint();
        const bool layout = msg == WM_SIZE || msg == WM_DPICHANGED || (msg == WM_SHOWWINDOW && w) ||
                            msg == WM_STYLECHANGED || DwmCaption::LayoutMessage(msg);
        if (layout && !IsIconic(root) && IsWindowVisible(root)) {
            changing = true;
            if (!frame.retiredDialogFrame || !toolbar->Layout()) {
                RestoreToolbar();
                changing = false;
                Resume();
                return result;
            }
            changing = false;
            Resume();
        }
        if (!stopped &&
            (layout || msg == WM_ENABLE || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP))
            SyncToolbar();
        return result;
    }
    LRESULT Dispatch(UINT msg, WPARAM w, LPARAM l, DWORD_PTR data) {
        if (sizePopup && ((msg == WM_UNINITMENUPOPUP && HMENU(w) == sizePopup) || msg == WM_EXITMENULOOP))
            ReturnSizeCommand();
        if (frame.fixedPadding) {
            if ((msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_SIZE) ||
                ((msg == WM_NCLBUTTONDOWN || msg == WM_NCLBUTTONDBLCLK) && w >= HTLEFT && w <= HTBOTTOMRIGHT))
                return 0;
            if (msg == WM_INITMENUPOPUP && HIWORD(l) && HMENU(w) == GetSystemMenu(root, FALSE)) {
                const auto result = DefSubclassProc(root, msg, w, l);
                if (!stopped && frame.fixedPadding && HMENU(w) == GetSystemMenu(root, FALSE) &&
                    !(GetMenuState(HMENU(w), SC_SIZE, MF_BYCOMMAND) & MFS_DISABLED) &&
                    EnableMenuItem(HMENU(w), SC_SIZE, MF_BYCOMMAND | MF_GRAYED) == MF_ENABLED)
                    sizePopup = HMENU(w);
                return result;
            }
        }
        if (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_EXITMENULOOP)
            zoomLoop.Observe(root, msg, w, &zoomState);
        // TDM_* shares WM_USER values with host-defined messages. Only
        // the Common Controls task dialog owns this DirectUI page protocol.
        const bool taskEvent = role == Role::Dialog &&
                               (msg == TDM_NAVIGATE_PAGE || (msg == TDM_ENABLE_BUTTON && w == IDCANCEL)) &&
                               FindWindowExW(root, nullptr, L"DirectUIHWND", nullptr) &&
                               native_frame::DialogProcedure(GetWindowLongPtrW(root, DWLP_DLGPROC), L"comctl32.dll");
        // TDN_NAVIGATED may dispatch the previous page's queued command
        // before DefSubclassProc returns. Preserve its origin, cancel the action.
        // A frame refresh may reuse the same menu and repeat WM_MENUSELECT.
        // Invalidate only an outstanding lamp, before the host handles it.
        const bool tabChanged = !pageNodes.empty() && msg == WM_NOTIFY && l &&
                                reinterpret_cast<const NMHDR *>(l)->code == TCN_SELCHANGE &&
                                IsSelectionTab(reinterpret_cast<const NMHDR *>(l)->hwndFrom);
        bool navigationChanged = false;
        if (selected && CanHostBrowserTabs() && msg == WM_NOTIFY && l) {
            const auto &event = *reinterpret_cast<const NMHDR *>(l);
            wchar_t cls[48]{};
            navigationChanged = (event.code == TVN_SELCHANGEDW || event.code == TVN_SELCHANGEDA) && event.hwndFrom &&
                                GetParent(event.hwndFrom) == root &&
                                GetClassNameW(event.hwndFrom, cls, ARRAYSIZE(cls)) && !_wcsicmp(cls, WC_TREEVIEWW);
            if (!navigationChanged)
                navigationChanged = ListSelectionChanged(root, event, LVIS_SELECTED, true);
        }
        if (tabChanged || navigationChanged)
            ClearPageSelection();
        const bool dropdown = selected && DropdownOpened(root, msg, w, l);
        // A help handler can pump messages or return to the same page
        // without changing focus. Retire the old lamp before calling it.
        const bool helpRequested =
            selected && (msg == WM_HELP || (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_CONTEXTHELP));
        // Both native dialogs and hosted forms can replace their body in
        // the original action callback. Invalidate the selected caption
        // command before forwarding it, even when the menu never changed.
        // A menu command or accelerator carries no child HWND.
        const bool dialogLamp =
            (role == Role::FormDialog || role == Role::Dialog) && selected >= first && selected <= first + 2;
        const bool formAction =
            dialogLamp &&
            ((msg == WM_COMMAND && l && HIWORD(w) == BN_CLICKED && GetParent(reinterpret_cast<HWND>(l)) == root) ||
             (msg == WM_PARENTNOTIFY && (LOWORD(w) == WM_CREATE || LOWORD(w) == WM_DESTROY)));
        if (helpRequested || formAction || dropdown || tabChanged || navigationChanged ||
            (taskEvent && msg == TDM_NAVIGATE_PAGE) ||
            (selected && (msg == WM_THEMECHANGED || msg == WM_DPICHANGED || win32_mdi::TitlePaletteChanged(msg, w))) ||
            (selected && selectionBounds.Changed(root, msg, l)) ||
            (selected == first + 2 && win32_mdi::ZoomChanged(root, msg, selectedAction)) ||
            win32_mdi::TitleDismissed(msg, w, l)) {
            // Preserve pendingCommand and positionMenu. Consume a late lamp
            // command without dropping an independent application command.
            if (tracking)
                cancelledLamp = true;
            selected = 0;
        }
        if (msg == WM_DESTROY && NativeBusinessMenu(role) && menus.source && GetMenu(root) == staging) {
            // USER32 destroys the window's attached menu. Hand back the
            // source before the host processes destruction, not after it.
            changing = true;
            Remove();
            RetireStaging();
        }
        if (msg == WM_NCDESTROY) {
            nativeOrigin.ForgetClassic();
            dwmCaption.Forget(root);
            Release(true);
            return DefSubclassProc(root, msg, w, l);
        }
        if (link && (msg == DetachMessage() || msg == QueryMessage()))
            return DefSubclassProc(root, msg, w, l);
        if (msg == QueryMessage())
            return changing ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage()) {
            if ((link || native_frame::SwitchableFrame(role) || role == Role::WindowsRibbon) && !bar && !toolbar)
                return DefSubclassProc(root, msg, w, l);
            return MetricValue(static_cast<Metric>(w), l);
        }
        if (msg == DetachMessage()) {
            if (reinterpret_cast<HWND>(w) != owner || !watch.Matches(l))
                return 0;
            if (changing || tracking)
                return TransitionBusy;
            Release(false);
            return Acknowledged;
        }
        if ((msg == WM_ACTIVATE || msg >= 0xc000) &&
            dialogs.Handle(root, owner, msg, w, l, !link && !stopped && !changing && !watch.ReleaseRequested()))
            return 0;
        if (watch.Take(msg, w, l)) {
            if (watch.ReleaseRequested() || !IsWindow(owner) || WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
                if (changing || tracking)
                    watch.Defer();
                else
                    Release(false);
            }
            return 0;
        }
        if (role == Role::WindowsRibbon || role == Role::ShellNavigation) {
            if (msg && msg == windows_ribbon::ReconcileMessage()) {
                if (!w)
                    ribbonQueued = false;
                if (!w || (toolbar && !toolbar->Ready()))
                    ReconcileRibbon();
                return 0;
            }
            if (msg == WM_PARENTNOTIFY && l && (LOWORD(w) == WM_CREATE || LOWORD(w) == WM_DESTROY) &&
                GetParent(HWND(l)) == root) {
                wchar_t name[64]{};
                GetClassNameW(HWND(l), name, ARRAYSIZE(name));
                const bool dock = !wcscmp(name, L"UIRibbonCommandBarDock");
                const bool bridge = role == Role::ShellNavigation &&
                    (!wcscmp(name, L"ReunionWindowingCaptionControls") ||
                     !wcscmp(name, L"Microsoft.UI.Content.DesktopChildSiteBridge"));
                if (dock || bridge) {
                    if (role == Role::ShellNavigation && !toolbar && LOWORD(w) == WM_CREATE)
                        ChangeRibbon(false);
                    QueueRibbon();
                }
            }
            if (role == Role::ShellNavigation && msg == WM_SIZE && w == SIZE_MINIMIZED && bar)
                shellParked = true;
            if (role == Role::ShellNavigation && (msg == WM_THEMECHANGED || msg == WM_DPICHANGED ||
                                                  msg == WM_SETTINGCHANGE))
                shellInsets[0] = shellInsets[1] = {};
            if (!changing && ((msg == WM_SHOWWINDOW && w) ||
                (msg == WM_SIZE && !toolbar && (w == SIZE_RESTORED || w == SIZE_MAXIMIZED) &&
                 (!bar || shellParked || (role == Role::ShellNavigation && shellZoom != (w == SIZE_MAXIMIZED))))))
                QueueRibbon();
            if (toolbar)
                return ToolbarDispatch(msg, w, l, data);
            if (role == Role::WindowsRibbon)
                return DefSubclassProc(root, msg, w, l);
        }
        if (!stopped && !changing && bar && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE))
            dwmCaption.Update(root, frame.retiredDialogFrame);
        const bool palette = msg >= 0xc000 && msg == DwmCaption::PaletteMessage();
        if (palette)
            RemovePropW(root, DwmCaption::palettePendingKey);
        if (UsesFrameColor() && bar && !stopped &&
            (palette || msg == WM_NCACTIVATE || ((msg == WM_NCPAINT || msg == WM_PRINT) &&
                                      (lastActive != CaptionActive() || role == Role::DirectPanel)) ||
             (msg == WM_SHOWWINDOW && w) || msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE ||
             msg == WM_SYSCOLORCHANGE || msg == WM_DWMCOLORIZATIONCOLORCHANGED || msg == WM_DWMCOMPOSITIONCHANGED)) {
            if (frameDpi && (palette || DwmCaption::LayoutMessage(msg) || msg == WM_SYSCOLORCHANGE ||
                             msg == WM_DWMCOLORIZATIONCOLORCHANGED))
                composedActive = CLR_INVALID;
            const bool active = msg == WM_NCACTIVATE ? w != 0 : CaptionActive();
            if (UpdateCaptionColor(FrameColor(active)) && !changing && msg != WM_NCPAINT && msg != WM_PRINT) {
                if (DrawingRow()) {
                    // Refresh only the actual nonclient area. The drawing
                    // surface need not reconstruct its pixels on activation.
                    if (msg != WM_NCACTIVATE)
                        SendMessageW(root, WM_NCPAINT, 1, 0);
                } else
                    RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_NOCHILDREN);
            }
        }
        if (msg == WM_MEASUREITEM && !w && l && Measure(*reinterpret_cast<MEASUREITEMSTRUCT *>(l)))
            return TRUE;
        if (msg == WM_DRAWITEM && !w && l && Draw(*reinterpret_cast<DRAWITEMSTRUCT *>(l)))
            return TRUE;
        if (msg == WM_GETMINMAXINFO && l)
            return frame.AfterLimits(root, w, l, Control, profile, data);
        if (msg == WM_WINDOWPOSCHANGED && l && !IsRectEmpty(&canvasBounds) &&
            RestoreCanvasInset(*reinterpret_cast<WINDOWPOS *>(l)))
            return 0;
        if ((sfmlSurface || alignedCanvas || role == Role::Winit || !IsRectEmpty(&canvasBounds)) &&
            (msg == WM_ENTERSIZEMOVE || msg == WM_EXITSIZEMOVE))
            interactiveMove = msg == WM_ENTERSIZEMOVE;
        // Any toolkit can issue a second default sizing request after
        // WM_GETMINMAXINFO. Only constrain a still-managed system frame.
        if (msg == WM_WINDOWPOSCHANGING && l && bar) {
            auto &pos = *reinterpret_cast<WINDOWPOS *>(l);
            ToolkitClientBounds(pos);
            const bool repeatedShow = role == Role::Xui && (pos.flags & SWP_SHOWWINDOW) && IsWindowVisible(root);
            const auto result = DefSubclassProc(root, msg, w, l);
            if (!stopped && bar && !clientFrame && frame.retiredDialogFrame) {
                LimitNativeMaximize(root, pos, repeatedShow);
                if (role == Role::ElectronFrame)
                    RestoreMaximizedTrim(pos);
            }
            return result;
        }
        // Some script runtimes commit the extended style separately
        // after restoring a fixed caption. Retain the measured DWM
        // margin until that caption is released or becomes resizable.
        if (scriptRow && bar && nativeOrigin.classicStroke >= 0 && !changing &&
            msg == WM_STYLECHANGING && w == WPARAM(GWL_EXSTYLE) && l)
            return NativeCaptionFrame::AfterStyle(root, w, l, Control, profile, data, [&](STYLESTRUCT &s) {
                if (frame.retiredDialogFrame && nativeOrigin.classicStroke >= 0 && !(s.styleNew & WS_EX_DLGMODALFRAME)) {
                    nativeOrigin.modalEdge = true;
                    s.styleNew |= WS_EX_DLGMODALFRAME;
                }
            });
        if (msg == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l && !changing)
            return NativeCaptionFrame::AfterStyle(root, w, l, Control, profile, data, [&](STYLESTRUCT &s) {
                if (RestoresStyleSnapshot()) {
                    if (frame.retiredDialogFrame && !(s.styleNew & (WS_CHILD | WS_CAPTION))) {
                        savedFrame = s.styleOld & savedFrameMask;
                    } else if (savedFrame && (s.styleNew & (WS_CHILD | WS_CAPTION))) {
                        if (ReturnsToFrame(s.styleNew, savedFrame, role == Role::Xui)) {
                            frame.guardedWindow = root;
                            frame.retiredDialogFrame = true;
                        }
                        savedFrame = 0;
                    }
                }
                if (role == Role::Flutter && clientFrame && flutterClientFrame) {
                    const auto requested = s.styleNew & savedFrameMask;
                    if (requested == flutterClientFrame || requested == (flutterClientFrame & ~flutterResize))
                        s.styleNew |= WS_DLGFRAME;
                }
                // A complete toolkit style transaction describes the next
                // decoration. Its fixed and resizable variants share the
                // same DWM margins but have different sizing permissions.
                const bool toolkitStyle = ToolkitRow() && frame.retiredDialogFrame &&
                                       (s.styleNew & WS_CAPTION) == WS_CAPTION;
                const bool fixed = toolkitStyle && ToolkitFixed(s.styleNew) &&
                                   (!scriptRow || fixedStroke >= 0);
                // AWT setResizable updates the resize and zoom bits
                // together. Its fixed peer still needs the invisible frame.
                // A dialog briefly sets MAXIMIZEBOX with THICKFRAME,
                // then clears MAXIMIZEBOX again. Relinquish synthetic
                // padding before that first handoff to preserve real sizing.
                constexpr DWORD awtMask = WS_POPUP | WS_CHILD | WS_BORDER | WS_SYSMENU | WS_MINIMIZEBOX;
                const DWORD awtBase = WS_BORDER | WS_SYSMENU |
                                      (role == Role::AwtDialog ? WS_POPUP : WS_MINIMIZEBOX);
                if (native_frame::Awt(role) && frame.retiredDialogFrame && (s.styleNew & awtMask) == awtBase) {
                    if ((s.styleNew & (WS_THICKFRAME | WS_MAXIMIZEBOX)) == (WS_THICKFRAME | WS_MAXIMIZEBOX))
                        frame.fixedPadding = false;
                    else if (!(s.styleNew & (WS_THICKFRAME | WS_MAXIMIZEBOX))) {
                        frame.fixedPadding = true;
                        s.styleNew |= WS_THICKFRAME;
                    }
                }
                frame.GuardRefresh(s, HelpAccountedFor());
                if (toolkitStyle && frame.retiredDialogFrame) {
                    frame.fixedPadding = fixed;
                    if (fixed)
                        s.styleNew |= WS_THICKFRAME;
                }
            });
        if (msg == WM_NCCALCSIZE && checkingFrame)
            return DefSubclassProc(root, msg, w, l);
        // Tao and winit can switch decorations while iconic without a
        // style delta on restore. Consume the deferred check in the first
        // normal frame pass, even if the previous title was client-drawn.
        if (msg == WM_SIZE && w == SIZE_MINIMIZED && (role == Role::Tauri || role == Role::Winit))
            recheckFrame = true;
        if (msg == WM_NCCALCSIZE && w && l && !changing && (role == Role::Tauri || role == Role::Winit)) {
            // A decoration switch can also be committed with FRAMECHANGED
            // alone. Never replace a row while its menu is being tracked.
            const auto pos = reinterpret_cast<const NCCALCSIZE_PARAMS *>(l)->lppos;
            if (pos && (pos->flags & SWP_FRAMECHANGED)) {
                recheckFrame = true;
                if (tracking && selected) {
                    selected = 0;
                    cancelledLamp = true;
                }
            }
            if (recheckFrame && !tracking && !IsIconic(root)) {
                changing = true;
                Bind();
                changing = false;
                Resume();
                if (stopped)
                    return 0;
            }
        }
        if ((role == Role::Flutter || native_frame::RequiresSystemFrame(role)) && msg == WM_NCCALCSIZE && w && l &&
            !changing) {
            // A host can take over or release the nonclient area by
            // requesting a frame pass without writing any style bits.
            const auto pos = reinterpret_cast<const NCCALCSIZE_PARAMS *>(l)->lppos;
            if (pos && (pos->flags & SWP_FRAMECHANGED)) {
                recheckFrame = true;
                if (tracking && selected) {
                    // DWM can request a frame pass during the very first
                    // menu loop. Compare that pass with USER32, without
                    // calling the application's layout procedure twice.
                    if (menus.source)
                        pendingMenuRefresh = true;
                    const auto layout = reinterpret_cast<NCCALCSIZE_PARAMS *>(l);
                    auto expected = *layout;
                    auto copy = *pos;
                    expected.lppos = &copy;
                    DefWindowProcW(root, msg, w, reinterpret_cast<LPARAM>(&expected));
                    const auto loop = ticket;
                    const auto result = DefSubclassProc(root, msg, w, l);
                    // A restored system frame can repeat WM_MENUSELECT before
                    // this loop ends. Do not re-arm a command from the old row.
                    if (!stopped && loop == ticket && (!EqualRect(&expected.rgrc[0], &layout->rgrc[0]) || !Current())) {
                        if (tracking)
                            cancelledLamp = true;
                        selected = 0;
                    }
                    return result;
                }
                if (!tracking) {
                    changing = true;
                    Bind();
                    changing = false;
                    Resume();
                    if (stopped)
                        return 0;
                }
            }
        }
        if (msg == WM_NCCALCSIZE && w && l && tracking && menus.source && !changing) {
            const auto pos = reinterpret_cast<const NCCALCSIZE_PARAMS *>(l)->lppos;
            if (pos && (pos->flags & SWP_FRAMECHANGED))
                pendingMenuRefresh = true;
        }
        if (msg == WM_NCCALCSIZE && l && !tracking && !clientFrame) {
            if (publishing && !frame.retiredDialogFrame && Current())
                frame.RetireProxy(root, HelpAccountedFor(), KeepDialogPadding());
            // Leaving fullscreen can commit a saved normal style after
            // the nested SetMenu has already retired the system caption.
            // Reconcile in the host's frame pass, before USER32 lays it out.
            if (!changing &&
                (role == Role::ScrollText || role == Role::QtFrame || native_frame::RequiresSystemFrame(role)) && bar &&
                (GetWindowLongW(root, GWL_STYLE) & WS_CAPTION) == WS_CAPTION && ControlMask(root, role, false) &&
                Current()) {
                changing = true;
                if (!frame.RetireProxy(root))
                    Bind();
                changing = false;
                Resume();
            }
            // Hosts call DrawMenuBar after a rebuild. Text can
            // change width without changing the popup handle or data.
            const auto pos = w ? reinterpret_cast<const NCCALCSIZE_PARAMS *>(l)->lppos : nullptr;
            const bool measure = menus.source && pos && (pos->flags & SWP_FRAMECHANGED);
            if (!changing && (measure || !Current() || InsetChanged() || GetDpiForWindow(root) != lights.dpi)) {
                changing = true;
                Bind(measure);
                changing = false;
                Resume();
            }
            if (bar) {
                const RECT &proposed =
                    w ? reinterpret_cast<const NCCALCSIZE_PARAMS *>(l)->rgrc[0] : *reinterpret_cast<const RECT *>(l);
                MeasureWidth(proposed);
            }
        }
        if (stopped)
            return 0;
        // Qt initializes the page inside ShowWindow. Keep SetMenu's nested
        // frame pass out of the pending page layout. Relay the current size
        // once the show transaction has unwound, never queue a stale WM_SIZE.
        if (initialDialogLayout) {
            static const UINT ready = RegisterWindowMessageW(L"Macdows.WindowStyler.QtDialogShown.v1");
            if (changing && (msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE) && !IsWindowVisible(root))
                return 0;
            if (!changing && msg == WM_WINDOWPOSCHANGED && l &&
                (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW)) {
                const auto result = DefSubclassProc(root, msg, w, l);
                if (!stopped && (!ready || !PostMessageW(root, ready, WPARAM(owner), data)))
                    initialDialogLayout = false;
                return result;
            }
            if (ready && msg == ready && w == WPARAM(owner) && l == LPARAM(data)) {
                initialDialogLayout = false;
                RECT client{};
                if (!changing && bar && IsWindowVisible(root) && !IsIconic(root) && GetClientRect(root, &client))
                    SendMessageW(root, WM_SIZE, IsZoomed(root) ? SIZE_MAXIMIZED : SIZE_RESTORED,
                                 MAKELPARAM(client.right, client.bottom));
                return 0;
            }
        }
        if (changing)
            return DefSubclassProc(root, msg, w, l);
        if (msg == WM_STYLECHANGED || msg == WM_THEMECHANGED || msg == WM_DPICHANGED || msg == WM_SETTINGCHANGE) {
            // Defer the rebuild until menu exit, but revoke a selection
            // before the host can restore a withdrawn button in a nested
            // callback. Keep the pending ID to consume the late command.
            if (msg == WM_STYLECHANGED && l && selected) {
                const auto &s = *reinterpret_cast<const STYLESTRUCT *>(l);
                constexpr DWORD normal = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CHILD;
                constexpr DWORD extended = WS_EX_CONTEXTHELP | WS_EX_LAYOUTRTL | WS_EX_TOOLWINDOW;
                if ((s.styleOld ^ s.styleNew) & (w == WPARAM(GWL_STYLE) ? normal : extended)) {
                    selected = 0;
                    if (tracking)
                        cancelledLamp = true;
                }
            }
            const auto result = DefSubclassProc(root, msg, w, l);
            if (!stopped && role == Role::TaskPrompt && !WatchStacks() && stacks[0] && stacks[1]) {
                Release(false);
                return result;
            }
            if (native_frame::SwitchableFrame(role) && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE)) {
                // Decoration changes can leave every style bit unchanged.
                // Never replace a tracked menu or deliver its stale command.
                selected = 0;
                recheckFrame = true;
            }
            if (!stopped && !tracking) {
                changing = true;
                const auto old = bar;
                const auto oldControls = controls;
                const bool mirror = rtl;
                const auto dpi = lights.dpi;
                // A script can replace its decoration without requesting
                // SWP_FRAMECHANGED. All three seats survive the change,
                // but USER32 must recompute their origin and client trim.
                const bool resizedFrame = scriptRow && msg == WM_STYLECHANGED && w == WPARAM(GWL_STYLE) &&
                                          nativeOrigin.thick != (!frame.fixedPadding &&
                                              !!(GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME));
                Bind(resizedFrame);
                // A reserved lamp can lose its command while the same
                // three menu items stay in place. Update both hit testing
                // and ink without invalidating the client area.
                const auto previous = enabled;
                if (bar && (native_frame::SwitchableFrame(role) || PanelSlots()))
                    Permissions();
                if (resizedFrame || old != bar || oldControls != controls || mirror != rtl || dpi != lights.dpi)
                    Reflow();
                else if (!stopped && previous != enabled && IsWindowVisible(root))
                    SendMessageW(root, WM_NCPAINT, 1, 0);
                changing = false;
                Resume();
            }
            return result;
        }
        if (msg == WM_COMMAND && !tracking && !l && pendingCommand && w == pendingCommand) {
            const bool valid =
                selected == pendingCommand && selectionTicket == ticket && selectedAction == Command(pendingCommand);
            selected = pendingCommand = 0;
            ClearPageSelection();
            if (valid && bar && Current() && CanDispatch(UINT(w)))
                SendMessageW(root, WM_SYSCOMMAND, Command(UINT(w)), 0);
            return 0;
        }
        if (msg == WM_MENUCOMMAND && positionMenu && reinterpret_cast<HMENU>(l) == positionMenu) {
            ClearPageSelection();
            positionMenu = nullptr;
            if (selectionTicket != ticket || !IsWindowEnabled(root))
                return 0;
            // USER32 also sends ordinal notifications for borrowed submenus
            // under a positional bar. Preserve each popup's own protocol.
            auto popup = reinterpret_cast<HMENU>(l);
            if (popup != bar && translatePopup) {
                MENUINFO info{sizeof(info), MIM_STYLE};
                if (!GetMenuInfo(popup, &info))
                    return 0;
                if (!(info.dwStyle & MNS_NOTIFYBYPOS)) {
                    auto item = win32_mdi::Item();
                    if (!GetMenuItemInfoW(popup, UINT(w), TRUE, &item) || item.hSubMenu ||
                        (item.fType & MFT_SEPARATOR) || (item.fState & MFS_DISABLED) ||
                        LOWORD(item.wID) != popupCommand)
                        return 0;
                    return SendMessageW(root, WM_COMMAND, popupCommand, 0);
                }
            }
        }
        if (msg == Expire()) {
            const bool lamp = pendingCommand && w == selectionTicket;
            const bool position = positionMenu && w == selectionTicket;
            if ((lamp || position) && (l || !PostMessageW(root, Expire(), w, 1))) {
                ClearPageSelection();
                selected = pendingCommand = 0;
                positionMenu = nullptr;
            }
            return 0;
        }
        if (!bar)
            return DefSubclassProc(root, msg, w, l);
        LRESULT retiredReply{};
        if (RetiredCaption(msg, w, l, retiredReply))
            return retiredReply;
        if (msg == WM_NCHITTEST) {
            auto result = DefSubclassProc(root, msg, w, l);
            if (!stopped && frame.fixedPadding && result >= HTLEFT && result <= HTBOTTOMRIGHT)
                return result >= HTTOP && result <= HTTOPRIGHT ? HTCAPTION : HTBORDER;
            if (!stopped && bar && frame.retiredDialogFrame && DwmCaption::RetiredHit(root, w, l, result))
                return HTCAPTION;
            const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (!stopped && (QtSystemRow() || ((nativeOrigin.dpi || native_frame::Awt(role)) &&
                bar && bar == staging && frame.retiredDialogFrame)) &&
                (result == HTMENU || result == HTNOWHERE || result == HTBORDER)) {
                RECT label{}, body{};
                const int last = menus.source ? GetMenuItemCount(bar) - 1 : int(Position(title));
                if (last >= 0 && GetMenuItemRect(root, bar, last, &label) && p.y >= label.bottom &&
                    GetClientRect(root, &body)) {
                    MapWindowPoints(root, nullptr, reinterpret_cast<POINT *>(&body), 2);
                    if (nativeOrigin.dpi)
                        NativeMenuOrigin::IncludeScroll(root, body);
                    if (p.y < body.top && p.x >= body.left && p.x < body.right)
                        return HTCAPTION;
                }
            }
            if (result != HTMENU || stopped || !bar)
                return result;
            RECT row{};
            if (GetMenuItemRect(root, bar, Position(title), &row) && p.y >= row.top && p.y < row.bottom) {
                const int i = MenuItemFromPoint(root, bar, p);
                if (i < 0 || i == int(Position(title)))
                    return HTCAPTION;
            }
            return result;
        }
        // Ask USER32 to start keyboard navigation on the original menu.
        // Arrow keys still reach the lamps explicitly. Keep caption-only
        // windows and actual mnemonics on their existing paths.
        constexpr WORD entryToken = 0xe001;
        if (msg == WM_SYSCOMMAND && (w & 0xfff0) == SC_KEYMENU && !l && !selectingBusiness &&
            GetMenuItemCount(bar) > int(slots) && Current()) {
            selectingBusiness = true;
            const auto result = DefSubclassProc(root, msg, w, entryToken);
            selectingBusiness = false;
            return result;
        }
        if (msg == WM_MENUCHAR && selectingBusiness && LOWORD(w) == entryToken) {
            if (reinterpret_cast<HMENU>(l) == bar && !(HIWORD(w) & (MF_POPUP | MF_SYSMENU)) && Current()) {
                MENUITEMINFOW item{sizeof(item), MIIM_FTYPE};
                for (UINT i = slots; GetMenuItemInfoW(bar, i, TRUE, &item); ++i)
                    if (!(item.fType & MFT_SEPARATOR))
                        return MAKELRESULT(i, MNC_SELECT);
            }
            return MAKELRESULT(0, MNC_IGNORE);
        }
        // The displayed bar has extra caption items before the business row.
        if (menus.source) {
            if (msg == WM_MENUCOMMAND && reinterpret_cast<HMENU>(l) == bar && menus.byPosition) {
                if (!Current() || w >= slots + UINT(menus.count))
                    return 0;
                if (w < slots) {
                    const UINT id = ItemId(UINT(w));
                    if (selected == id && HasCommand(id) && selectedAction == Command(id)) {
                        selected = 0;
                        if (CanDispatch(id))
                            SendMessageW(root, WM_SYSCOMMAND, Command(id), 0);
                    }
                    return 0;
                }
                const auto index = UINT(w - slots);
                auto item = win32_mdi::Item();
                if (!GetMenuItemInfoW(menus.source, index, TRUE, &item) || item.hSubMenu ||
                    (item.fType & MFT_SEPARATOR) || (item.fState & MFS_DISABLED))
                    return 0;
                if (!menus.sourceByPosition)
                    return SendMessageW(root, WM_COMMAND, item.wID, 0);
                return DefSubclassProc(root, msg, index, reinterpret_cast<LPARAM>(menus.source));
            }
            if (msg == WM_INITMENU && reinterpret_cast<HMENU>(w) == bar) {
                translatePopup = tracking && menus.byPosition && !menus.sourceByPosition;
                w = reinterpret_cast<WPARAM>(menus.source);
            }
            if (msg == WM_DRAWITEM && !w && l) {
                auto item = *reinterpret_cast<const DRAWITEMSTRUCT *>(l);
                if (item.CtlType == ODT_MENU && reinterpret_cast<HMENU>(item.hwndItem) == bar) {
                    item.hwndItem = reinterpret_cast<HWND>(menus.source);
                    return DefSubclassProc(root, msg, w, reinterpret_cast<LPARAM>(&item));
                }
            }
            if (msg == WM_MENUCHAR && reinterpret_cast<HMENU>(l) == bar && !(HIWORD(w) & (MF_POPUP | MF_SYSMENU))) {
                const auto generation = ticket;
                const auto result = DefSubclassProc(root, msg, w, reinterpret_cast<LPARAM>(menus.source));
                int index = LOWORD(result);
                if (HIWORD(result) != MNC_EXECUTE && HIWORD(result) != MNC_SELECT)
                    return result;
                if (stopped || generation != ticket || !Current())
                    return MAKELRESULT(0, MNC_IGNORE);
                // Tk can count the logical tear-off entry at zero even
                // though Windows omits it from a menubar.
                if (role == Role::Tk && index && !menus.MatchesKey(index, LOWORD(w)) &&
                    menus.MatchesKey(index - 1, LOWORD(w)))
                    --index;
                // GetMenuState packs the popup count into the same bits as MF_SEPARATOR.
                MENUITEMINFOW item{sizeof(item), MIIM_STATE | MIIM_FTYPE};
                if (index >= menus.count || !GetMenuItemInfoW(bar, slots + index, TRUE, &item) ||
                    (item.fType & MFT_SEPARATOR) || (item.fState & MFS_DISABLED))
                    return MAKELRESULT(0, MNC_IGNORE);
                return MAKELRESULT(slots + index, HIWORD(result));
            }
        }
        if (msg == WM_MENUCHAR && leading && reinterpret_cast<HMENU>(l) == bar &&
            !(HIWORD(w) & (MF_POPUP | MF_SYSMENU))) {
            // The host may answer with the original popup ordinal. A lamp
            // has no mnemonic. Translate only replies landing on our items.
            const auto before = bar;
            const auto generation = ticket;
            HMENU popups[maxSlots]{};
            for (UINT i = 0; i < slots; ++i)
                popups[i] = GetSubMenu(before, slots + i);
            const auto result = DefSubclassProc(root, msg, w, l);
            const auto action = HIWORD(result);
            const auto i = LOWORD(result);
            if (i >= slots || (action != MNC_EXECUTE && action != MNC_SELECT))
                return result;
            if (stopped || before != bar || generation != ticket || !Current() || !popups[i] ||
                GetSubMenu(bar, slots + i) != popups[i] || (GetMenuState(bar, slots + i, MF_BYPOSITION) & MFS_DISABLED))
                return MAKELRESULT(0, MNC_IGNORE);
            return MAKELRESULT(slots + i, action);
        }
        if (msg == WM_ENTERMENULOOP) {
            ClearPageSelection();
            tracking = true;
            cancelledLamp = false;
            translatePopup = false;
            selected = pendingCommand = 0;
            positionMenu = nullptr;
            ++ticket;
        } else if (msg == WM_MENUSELECT && l) {
            // Drop the watcher when switching to Help or another item.
            // Repeated selection of the same command keeps its event hook.
            if ((sdmReorder || !pageNodes.empty()) && (reinterpret_cast<HMENU>(l) != bar || LOWORD(w) != selected ||
                                                       (HIWORD(w) & (MF_POPUP | MFS_DISABLED | MF_SEPARATOR))))
                ClearPageSelection();
            selected = pendingCommand = 0;
            positionMenu = nullptr;
            if (reinterpret_cast<HMENU>(l) == bar) {
                const UINT id = LOWORD(w);
                if (tracking && menus.byPosition && !(HIWORD(w) & MF_POPUP)) {
                    positionMenu = bar;
                    selectionTicket = ticket;
                }
                if (menus.source)
                    l = reinterpret_cast<LPARAM>(menus.source);
                if (HIWORD(w) & MF_POPUP) {
                    if (id >= slots)
                        w = MAKEWPARAM(id - slots, HIWORD(w));
                } else if (tracking && HasCommand(id) && !(HIWORD(w) & MFS_DISABLED) && Current()) {
                    selected = cancelledLamp ? 0 : id;
                    if (PageSensitive(selected))
                        WatchPageSelection();
                    selectionBounds.Capture(root);
                    selectedAction = Command(id);
                    if (!menus.byPosition) {
                        pendingCommand = id;
                        selectionTicket = ticket;
                    }
                    return 0;
                }
            } else if (tracking && translatePopup &&
                       !(HIWORD(w) & (MF_POPUP | MF_SYSMENU | MF_SEPARATOR | MFS_DISABLED))) {
                positionMenu = reinterpret_cast<HMENU>(l);
                popupCommand = LOWORD(w);
                selectionTicket = ticket;
            }
        } else if (msg == WM_INITMENUPOPUP && (leading || menus.count) && !HIWORD(l) && LOWORD(l) >= slots &&
                   GetSubMenu(bar, LOWORD(l)) == reinterpret_cast<HMENU>(w)) {
            l = MAKELPARAM(LOWORD(l) - slots, 0);
        } else if (msg == WM_EXITMENULOOP) {
            tracking = false;
            if ((pendingCommand || positionMenu) && !PostMessageW(root, Expire(), selectionTicket, 0)) {
                selected = pendingCommand = 0;
                positionMenu = nullptr;
            }
            if (!pendingCommand && !(positionMenu && PageSensitive(selected)))
                ClearPageSelection();
            Resume();
        } else if (msg == WM_ENABLE && !w) {
            // A modal child may return inside the same menu loop.
            if (tracking && selected)
                cancelledLamp = true;
            selected = 0;
            if (positionMenu)
                ++ticket;
        }
        // A settings callback can revoke and restore Close before an
        // already queued lamp command arrives. Read the notification before
        // the host potentially destroys its sender, then recheck permissions.
        bool dialogChange = false;
        if (l && (role == Role::Dialog || role == Role::FormDialog)) {
            if (msg == WM_NOTIFY) {
                const auto code = reinterpret_cast<const NMHDR *>(l)->code;
                dialogChange = code == TCN_SELCHANGE || code == DTN_DATETIMECHANGE || code == UDN_DELTAPOS ||
                               code == IPN_FIELDCHANGED;
                // A tree can change Close policy in its selection callback.
                // Ignore expansion, drawing and changes to other items.
                if (code == TVN_SELCHANGEDW || code == TVN_SELCHANGEDA) {
                    const auto sender = reinterpret_cast<const NMHDR *>(l)->hwndFrom;
                    wchar_t name[32]{};
                    dialogChange = sender && GetParent(sender) == root &&
                                   GetClassNameW(sender, name, ARRAYSIZE(name)) && !_wcsicmp(name, WC_TREEVIEWW);
                }
                // A ListView can change Close policy on selection or a
                // checkbox toggle. Ignore focus and unrelated item updates.
                if (ListSelectionChanged(root, *reinterpret_cast<const NMHDR *>(l), LVIS_SELECTED | LVIS_STATEIMAGEMASK,
                                         false))
                    dialogChange = true;
            } else if (msg == WM_COMMAND && HIWORD(w) == CBN_EDITCHANGE) {
                // The combo forwards edits under its own HWND. The same
                // code also denotes a button double-click or list focus loss.
                dialogChange = ComboSource(root, l);
            } else if (msg == WM_COMMAND && HIWORD(w) == EN_CHANGE) {
                // Standard and network address edits report changes to the
                // dialog without a page switch. Never read the field text.
                dialogChange = true;
            } else if (msg == WM_HSCROLL || msg == WM_VSCROLL) {
                dialogChange = true;
            }
        }
        auto result = DefSubclassProc(root, msg, w, l);
        if (!stopped && bar) {
            if (role == Role::TaskPrompt && msg == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE &&
                (!stacks[0] || !stacks[1]))
                ResumeStacks();
            // Tk runs postcommand callbacks inside WM_INITMENU. Apply a
            // changed business row before USER32 starts selecting items.
            if (msg == WM_INITMENU && menus.source && menus.source == reinterpret_cast<HMENU>(w) && CaptionCurrent() &&
                (pendingMenuRefresh || !Current(NativeBusinessMenu(role)))) {
                changing = true;
                pendingMenuRefresh = !RefreshBusinessRow();
                changing = false;
                Resume();
            }
            if (msg == WM_EXITMENULOOP &&
                (recheckFrame || pendingMenuRefresh || !Current() || InsetChanged() ||
                 controls != LayoutCommands() || lights.dpi != GetDpiForWindow(root) ||
                 rtl != !!(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))) {
                changing = true;
                const bool refresh = pendingMenuRefresh;
                pendingMenuRefresh = false;
                Bind(refresh);
                Reflow();
                changing = false;
                Resume();
            }
            // Rebuilding during NCCALCSIZE can read the old SC_RESTORE
            // or SC_MAXIMIZE state. Forms updates its system menu during
            // the size transition. Recover only an adapter-grayed lamp
            // when the current reverse command is now explicitly enabled.
            // A host-grayed lamp retains its enabled bit and stays gray.
            const bool formsZoom = msg == WM_SIZE && (w == SIZE_MAXIMIZED || w == SIZE_RESTORED) &&
                                   !tracking && !(enabled & (1u << 2)) && HasLamp(first + 2) &&
                                   (role == Role::FormsBody || (role == Role::ManagedFrame && !link &&
                                    GetPropW(root, AdapterProperty) == HANDLE(283))) &&
                                   (GetWindowLongW(root, GWL_STYLE) & WS_MAXIMIZEBOX) &&
                                   !!IsZoomed(root) == (w == SIZE_MAXIMIZED) &&
                                   !(GetMenuState(GetSystemMenu(root, FALSE), Command(first + 2), MF_BYCOMMAND) &
                                     MFS_DISABLED);
            // A wizard can update SC_CLOSE inside the page button handler
            // without opening a menu. Revoke the old selection on that edge.
            // List and combo selections share a notification code. A dialog
            // may withdraw Close until another item is selected, even while
            // a previously chosen lamp command is waiting for dispatch.
            static_assert(LBN_SELCHANGE == CBN_SELCHANGE);
            const bool pageEvent =
                taskEvent || dialogChange ||
                ((role == Role::Dialog || role == Role::FormDialog) && msg == WM_COMMAND && l &&
                 HIWORD(w) == LBN_SELCHANGE) ||
                ((role == Role::Wizard || role == Role::PageWizard || role == Role::Prompt ||
                  role == Role::TaskPrompt || role == Role::Dialog || role == Role::FormDialog) &&
                 ((msg == WM_COMMAND && l && HIWORD(w) == BN_CLICKED) || (msg == WM_SHOWWINDOW && w)));
            const auto previous = enabled;
            if (pageEvent || msg == WM_INITMENU || msg == WM_EXITMENULOOP || msg == WM_ENABLE ||
                (selected && (msg == WM_INITMENUPOPUP || msg == WM_UNINITMENUPOPUP)))
                Permissions();
            else if (formsZoom)
                Permissions(first + 2);
            if ((msg == WM_SETTEXT || ((pageEvent || formsZoom) && previous != enabled)) && IsWindowVisible(root))
                SendMessageW(root, WM_NCPAINT, 1, 0);
        }
        return result;
    }
};
LRESULT CALLBACK Control(HWND, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) noexcept {
    auto keep = *reinterpret_cast<Owner *>(data);
    // A composition site may ignore a frame-only WM_SIZE. Preserve the
    // original measured inset so the island never needs a compensating
    // resize when USER32 replaces the title or restores it on detach.
    const bool preserve = keep->fullHeightSurface || keep->frameDpi || keep->role == Role::Tk || native_frame::Awt(keep->role) || keep->QtCaption() ||
                          keep->role == Role::Winit || keep->role == Role::Tauri || keep->nativeOrigin.dpi;
    RECT *area = msg == WM_NCCALCSIZE && preserve && !keep->checkingFrame && l && !IsIconic(keep->root)
                     ? reinterpret_cast<RECT *>(l) : nullptr;
    const LONG outerTop = area ? area->top : 0;
    const auto result = keep->Dispatch(msg, w, l, data);
    if (area && !keep->stopped && keep->toolbar && keep->fullHeightSurface && keep->frame.retiredDialogFrame &&
        area->top > outerTop && area->bottom > area->top && !GetMenu(keep->root)) {
        // Removing WS_DLGFRAME may expose a sizing rim inside an extended
        // client. Undo just that rim while the same NetUI pane owns it.
        HWND dock{};
        RECT trim{};
        const DWORD style = GetWindowLongW(keep->root, GWL_STYLE);
        const DWORD ex = GetWindowLongW(keep->root, GWL_EXSTYLE);
        const UINT dpi = GetDpiForWindow(keep->root);
        if (dpi && (style & WS_CAPTION) == WS_BORDER &&
            AdjustWindowRectExForDpi(&trim, style, FALSE, ex, dpi) && area->top == outerTop - trim.top &&
            windows_ribbon::ExtendedSurface(keep->root, dock) == keep->fullHeightSurface) {
            area->top = outerTop;
            return 0;
        }
    }
    if (area && !keep->stopped && keep->bar && keep->frame.retiredDialogFrame &&
        GetMenu(keep->root) == keep->bar) {
        if (keep->nativeOrigin.dpi)
            return keep->bar == keep->staging && !keep->clientFrame &&
                           keep->nativeOrigin.Preserve(keep->root, *area, outerTop, keep->BusinessRow(),
                                                       keep->frame.fixedPadding)
                       ? 0 : result;
        const UINT dpi = GetDpiForWindow(keep->root);
        if (keep->QtCaption())
            return keep->QtSystemRow() && keep->PreserveQtInset(*area, outerTop, dpi) ? 0 : result;
        LONG expected{};
        if (keep->role == Role::Tk || native_frame::Awt(keep->role)) {
            // Tk and AWT lay out the client against the full system caption
            // and optional menu. A shorter replacement moves the whole body.
            // Never clip additional rows of a wrapping application menu.
            RECT original{};
            const auto style = DWORD(GetWindowLongW(keep->root, GWL_STYLE)) | WS_CAPTION;
            const auto ex = DWORD(GetWindowLongW(keep->root, GWL_EXSTYLE));
            if (!dpi || !AdjustWindowRectExForDpi(&original, style, keep->menus.source != nullptr, ex, dpi))
                return result;
            expected = outerTop - original.top;
        } else {
            expected = outerTop + MulDiv(keep->originalInset, dpi, keep->frameDpi);
        }
        if (dpi && area->top > outerTop && expected > area->top && expected < area->bottom) {
            area->top = expected;
            return 0;
        }
    }
    const bool faceChanged = msg == WM_CTLCOLORDLG && HWND(l) == keep->root && !keep->stopped &&
                             keep->nativeOrigin.DialogColor(HDC(w), HBRUSH(result));
    const bool wizardChanged = keep->nativeOrigin.wizard &&
        ((msg == WM_COMMAND && l && HIWORD(w) == BN_CLICKED) || (msg == WM_SHOWWINDOW && w) ||
         msg == PSM_SETCURSEL || msg == PSM_SETCURSELID || msg == PSM_PRESSBUTTON ||
         msg == WM_THEMECHANGED || msg == WM_DPICHANGED);
    if ((msg == WM_NCPAINT || msg == WM_NCACTIVATE || faceChanged || wizardChanged ||
         ((keep->role == Role::Tk || native_frame::Awt(keep->role)) && msg == WM_WINDOWPOSCHANGED)) && !keep->stopped)
        keep->PaintMenuEdge();
    if (msg == WM_PRINT && w && (l & PRF_NONCLIENT) && !keep->stopped &&
        (keep->QtSystemRow() || native_frame::Awt(keep->role) || keep->nativeOrigin.dpi))
        keep->PaintMenuEdge(reinterpret_cast<HDC>(w), (l & (PRF_CLIENT | PRF_CHILDREN)) == (PRF_CLIENT | PRF_CHILDREN));
    if (keep->menuImage && !keep->stopped && !keep->changing &&
        (msg == WM_WINDOWPOSCHANGED || msg == WM_SETTEXT || msg == WM_NCACTIVATE || msg == WM_DPICHANGED ||
         msg == WM_ACTIVATE || (msg == WM_NCPAINT && keep->imageDirty) || msg == WM_SETTINGCHANGE ||
         (msg == WM_SIZE && w == SIZE_RESTORED) ||
         msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || msg == WM_ENABLE || msg == WM_SHOWWINDOW ||
         msg == WM_EXITMENULOOP || msg == WM_DWMCOLORIZATIONCOLORCHANGED) &&
        !keep->SyncImage(msg != WM_WINDOWPOSCHANGED) && !keep->tracking)
        keep->Release(false);
    if (DwmCaption::RefreshMessage(msg) && !keep->stopped && !keep->changing && (keep->bar || keep->toolbar))
        keep->dwmCaption.Refresh(keep->root, keep->frame.retiredDialogFrame);
    return result;
}
} // namespace

#if defined(WINDOWCHANGER_LOCAL_TK) || defined(WINDOWCHANGER_LOCAL_AWT)
// The owning toolkit calls on its own UI thread. Its HWND lifetime
// is the lease. No controller, worker or WinEvent hook is involved.
static bool LocalCaption(HWND root, Role expected, bool install) noexcept {
    using namespace styler;
    if (!root || GetWindowThreadProcessId(root, nullptr) != GetCurrentThreadId() ||
        GetAncestor(root, GA_ROOT) != root)
        return false;
    DWORD_PTR data{};
    if (GetWindowSubclass(root, Control, profile, &data)) {
        auto self = *reinterpret_cast<Owner *>(data);
        if (self->owner != root || self->role != expected || self->changing || self->tracking)
            return false;
        if (install)
            return self->Current();
        self->Release(false);
        return true;
    }
    if (!install || !IsWindowVisible(root) || IsIconic(root) || GetPropW(root, RequestProperty) ||
        GetPropW(root, AdapterProperty) || WindowRole(root) != expected || (expected == Role::Tk && !TkClient(root)))
        return false;
    if (expected == Role::FormsBody) {
        // Claim only a visible stock caption. A form with its own controls
        // in the nonclient area needs the managed layout adapter instead.
        RECT buttons{};
        if (GetMenu(root) || DwmCaption::Retired(root) ||
            FAILED(DwmGetWindowAttribute(root, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons))) ||
            IsRectEmpty(&buttons) || !ConfirmSystemButtons(root, expected))
            return false;
    }
    AdapterContextV1 ctx;
    ctx.window = ctx.owner = root;
    ctx.adapterId = profile;
    if (!Candidate(&ctx) || GetPropW(root, RequestProperty) || !SetPropW(root, RequestProperty, root))
        return false;
    bool mounted = false;
    try {
        auto self = std::make_shared<Binding>(ctx);
        mounted = self->role == expected && self->Attach(self) == ERROR_SUCCESS;
    } catch (...) {
    }
    if (GetPropW(root, RequestProperty) == root)
        RemovePropW(root, RequestProperty);
    return mounted;
}

#ifdef WINDOWCHANGER_LOCAL_AWT
bool LocalAwtCaption(HWND root, bool dialog, bool install) noexcept {
    return LocalCaption(root, dialog ? Role::AwtDialog : Role::AwtFrame, install);
}
#else
bool LocalTkCaption(HWND root, HWND child, bool install) noexcept {
    if (!child || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() || GetParent(child) != root)
        return false;
    return LocalCaption(root, Role::Tk, install);
}

// Explicit local WinForms integration, never a way to target another process.
extern "C" __declspec(dllexport) BOOL WINAPI CaptionUseForm(HWND window, BOOL install) noexcept {
    return LocalCaption(window, Role::FormsBody, install != FALSE);
}
#endif
#else
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    return Candidate(context) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *context) {
    if (!Candidate(context) || GetPropW(context->window, styler::RequestProperty) != context->owner)
        return ERROR_NOT_SUPPORTED;
    try {
        auto self = std::make_shared<Binding>(*context);
        return self->Attach(self);
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
}

// Qt retains its existing document/dock session and is the sole authority
// for detach and owner death. This layer owns just the USER32 caption.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsNativeFrameV1(const styler::AdapterContextV1 *ctx,
                                                                   styler::NativeFrameLinkV1 *link) {
    using namespace styler;
    if (!ValidContext(ctx))
        return ERROR_INVALID_PARAMETER;
    const auto h = ctx->window;
    if ((ctx->adapterId == 266 || ctx->adapterId == 297) && link) {
        // WinUI and NetUI retain the controller lease when switching
        // between a native frame and a client title on this UI thread.
        const auto menu = GetMenu(h);
        if (!link->host || !link->resume || link->binding ||
            GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetAncestor(h, GA_ROOT) != h ||
            GetPropW(h, OwnerProperty) != ctx->owner || !GetPropW(h, OwnerLeaseProperty) ||
            reinterpret_cast<UINT_PTR>(GetPropW(h, AdapterProperty)) != ctx->adapterId || GetPropW(h, InlineProperty) ||
            GetPropW(h, chrome::OriginalTitleProperty) ||
            (menu && (ctx->adapterId != 266 || !NativeMenuRow::Accepts(menu, first, title))) ||
            !ControlMask(h, Role::ManagedFrame, false))
            return ERROR_NOT_SUPPORTED;
        try {
            auto self = std::make_shared<Binding>(*ctx, link);
            return self->Attach(self);
        } catch (...) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if ((ctx->adapterId == 257 || ctx->adapterId == 258 || ctx->adapterId == 283) && !link) {
        // Quick and Forms clients own their command controls. Only
        // the WPF frame path can delegate a pre-existing native menu.
        const bool clientCommands = ctx->adapterId != 258;
        const auto menu = GetMenu(h);
        if (clientCommands && menu)
            return ERROR_NOT_SUPPORTED;
        const bool beforeShow = (clientCommands || menu) && GetPropW(h, PendingShowProperty) == ctx->owner;
        if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetAncestor(h, GA_ROOT) != h ||
            (!beforeShow && !IsWindowVisible(h)) || (menu && !NativeMenuRow::Accepts(menu, first, title)) ||
            GetPropW(h, RequestProperty) != ctx->owner ||
            reinterpret_cast<UINT_PTR>(GetPropW(h, AdapterProperty)) != ctx->adapterId || GetPropW(h, OwnerProperty) ||
            GetPropW(h, OwnerLeaseProperty) || GetPropW(h, InlineProperty) ||
            GetPropW(h, chrome::OriginalTitleProperty) || !ControlMask(h, Role::ManagedFrame, false))
            return ERROR_NOT_SUPPORTED;
        try {
            auto self = std::make_shared<Binding>(*ctx);
            return self->Attach(self);
        } catch (...) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    if (!IsQtWidgetsAdapter(ctx->adapterId) || !link || !link->host || !link->resume || link->binding)
        return ERROR_INVALID_PARAMETER;
    if (GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() || GetAncestor(h, GA_ROOT) != h ||
        GetPropW(h, RequestProperty) != ctx->owner || GetPropW(h, OwnerProperty) != ctx->owner ||
        !IsOriginalTitlePending(h) || GetPropW(h, InlineProperty) ||
        (GetMenu(h) && !NativeMenuRow::Accepts(GetMenu(h), first, title)) || !ControlMask(h, Role::QtFrame, false))
        return ERROR_NOT_SUPPORTED;
    try {
        auto self = std::make_shared<Binding>(*ctx, link);
        return self->Attach(self);
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
}
#endif
