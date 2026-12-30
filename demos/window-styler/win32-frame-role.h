#pragma once
#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>
#include "caption-geometry.h"
#include "native-ribbon-surface.h"
#include <algorithm>
#include <cwchar>
#include <string_view>

namespace styler::native_frame {
enum class Role {
    None,
    ClassicMenu,
    ReportFrame,
    CommandBars,
    OperationStatus,
    ShellNavigation,
    WindowsRibbon,
    AtlAx,
    HtmlHelp,
    WxNotebook,
    ScriptForm,
    Glfw,
    Forms,
    FormsBody,
    Vcl,
    Tk,
    ScrollText,
    Console,
    Surface,
    StaticQtDialog,
    QtFrame,
    ManagedFrame,
    Winit,
    Tauri,
    ViewsFrame,
    ElectronFrame,
    WebView2,
    IslandFrame,
    Flutter,
    Dialog,
    FormDialog,
    PairedForm,
    Sdm,
    Nui,
    Theme,
    Wizard,
    PageWizard,
    Prompt,
    TaskPrompt,
    Xui,
    AwtFrame,
    AwtDialog,
    ReservedFrame,
    DirectPanel,
    QtSystemFrame
};

inline bool RequiresSystemFrame(Role role) {
    return role == Role::DirectPanel || role == Role::ReservedFrame || role == Role::StaticQtDialog || role == Role::Console ||
           role == Role::Surface || role == Role::QtSystemFrame ||
           role == Role::ReportFrame || role == Role::AtlAx || role == Role::CommandBars ||
           role == Role::OperationStatus || role == Role::ShellNavigation || role == Role::FormDialog ||
           role == Role::PairedForm || role == Role::HtmlHelp || role == Role::WxNotebook || role == Role::ScriptForm ||
           role == Role::Glfw || role == Role::ViewsFrame || role == Role::ElectronFrame || role == Role::WebView2 ||
           role == Role::ManagedFrame || role == Role::IslandFrame;
}
inline bool SwitchableFrame(Role role) {
    return role == Role::Winit || role == Role::Tauri || role == Role::Flutter || RequiresSystemFrame(role);
}

// No Widgets ABI is needed when USER32 owns the entire caption.
// Distinguish static Qt from a dynamic Quick host on its own UI thread.
inline bool StaticQtRegistration(HWND window) {
    return GetClassLongPtrW(window, GCLP_HMODULE) == ULONG_PTR(GetModuleHandleW(nullptr)) &&
           !GetModuleHandleW(L"Qt5Core.dll") && !GetModuleHandleW(L"Qt5Cored.dll") &&
           !GetModuleHandleW(L"Qt5Gui.dll") && !GetModuleHandleW(L"Qt5Guid.dll") && !GetModuleHandleW(L"Qt6Core.dll") &&
           !GetModuleHandleW(L"Qt6Cored.dll") && !GetModuleHandleW(L"Qt6Gui.dll") && !GetModuleHandleW(L"Qt6Guid.dll");
}

inline bool QtSystemFrame(HWND window, std::wstring_view name) {
    const auto prefix = QtClassPrefix(name, L"QWindowIcon");
    if (prefix.empty())
        return false;
    constexpr DWORD required = WS_POPUP | WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    constexpr DWORD allowed = required | WS_VISIBLE | WS_DISABLED | WS_MINIMIZE | WS_MAXIMIZE;
    constexpr DWORD extended = WS_EX_WINDOWEDGE | WS_EX_APPWINDOW | WS_EX_LAYOUTRTL | WS_EX_RTLREADING;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if ((style & required) != required || (style & ~allowed) || (GetWindowLongW(window, GWL_EXSTYLE) & ~extended) ||
        GetMenu(window) || GetWindow(window, GW_CHILD) || GetWindow(window, GW_OWNER))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    if (pid != GetCurrentProcessId() || StaticQtRegistration(window))
        return true;
    if (GetModuleHandleW(L"Qt5Widgets.dll") || GetModuleHandleW(L"Qt5Widgetsd.dll") ||
        GetModuleHandleW(L"Qt6Widgets.dll") || GetModuleHandleW(L"Qt6Widgetsd.dll"))
        return false;
    const bool qt6 = prefix.starts_with(L"Qt6");
    return GetModuleHandleW(qt6 ? L"Qt6Core.dll" : L"Qt5Core.dll") &&
           GetModuleHandleW(qt6 ? L"Qt6Gui.dll" : L"Qt5Gui.dll") &&
           GetModuleHandleW(qt6 ? L"Qt6Quick.dll" : L"Qt5Quick.dll");
}

// Static Qt has no public Widgets DLL to call. Only accept the standard
// close-only popup shape. Binding also compares the host's NCCALCSIZE
// result with USER32 before taking ownership of the caption.
inline bool StaticQtDialog(HWND window, std::wstring_view name) {
    if (QtClassPrefix(name, L"QWindowIcon").empty())
        return false;
    constexpr DWORD required = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    constexpr DWORD allowed = required | WS_THICKFRAME | WS_VISIBLE | WS_DISABLED;
    constexpr DWORD extended = WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME | WS_EX_LAYOUTRTL | WS_EX_RTLREADING;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if ((style & required) != required || (style & ~allowed) || (GetWindowLongW(window, GWL_EXSTYLE) & ~extended) ||
        GetMenu(window) || GetWindow(window, GW_CHILD))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    if (pid != GetCurrentProcessId())
        return true; // Verify registration on the UI thread.
    return StaticQtRegistration(window);
}

// The stock runner creates its HWND before the engine view. Only a
// native view on this UI thread proves ownership at the first show.
inline bool FlutterView(HWND root) {
    const auto view = GetWindow(root, GW_CHILD);
    wchar_t cls[32]{};
    return view && !GetWindow(view, GW_HWNDNEXT) && GetClassNameW(view, cls, ARRAYSIZE(cls)) &&
           !wcscmp(cls, L"FLUTTERVIEW") &&
           GetWindowThreadProcessId(view, nullptr) == GetWindowThreadProcessId(root, nullptr);
}
inline bool FlutterCandidate(HWND window, std::wstring_view name) {
    const bool stock = name == L"FLUTTER_RUNNER_WIN32_WINDOW";
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) || GetMenu(window))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    if (pid != GetCurrentProcessId())
        return stock || FlutterView(window);
    const auto engine = GetModuleHandleW(L"flutter_windows.dll");
    if (!engine || !GetProcAddress(engine, "FlutterDesktopViewGetHWND") ||
        !GetProcAddress(engine, "FlutterDesktopViewControllerGetView"))
        return false;
    // Custom runners can also publish their direct view before ShowWindow.
    // On creation, only queue a retry for the normal runner class style.
    return stock || FlutterView(window) ||
           (!IsWindowVisible(window) && (GetClassLongW(window, GCL_STYLE) & ~CS_NOCLOSE) == (CS_HREDRAW | CS_VREDRAW) &&
            (style & WS_OVERLAPPEDWINDOW) == WS_OVERLAPPEDWINDOW);
}

// Both event loops create a non-presenting window on the UI thread.
// Check the registration module too, including in multi-toolkit processes.
inline bool EventTarget(HWND window, DWORD thread, const wchar_t *name) {
    struct Match {
        HWND window;
        const wchar_t *name;
        bool found;
    } match{window, name};
    EnumThreadWindows(
        thread,
        [](HWND peer, LPARAM data) -> BOOL {
            constexpr DWORD flags = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;
            // The event target has WS_VISIBLE for WM_PAINT delivery even
            // though it is transparent and never presents application content.
            if ((GetWindowLongW(peer, GWL_EXSTYLE) & flags) != flags ||
                (DWORD(GetWindowLongW(peer, GWL_STYLE)) & (WS_VISIBLE | WS_POPUP)) != (WS_VISIBLE | WS_POPUP))
                return TRUE;
            wchar_t cls[64]{};
            auto &match = *reinterpret_cast<Match *>(data);
            if (GetClassNameW(peer, cls, ARRAYSIZE(cls)) && !wcscmp(cls, match.name) &&
                GetClassLongPtrW(peer, GCLP_HMODULE) == GetClassLongPtrW(match.window, GCLP_HMODULE)) {
                match.found = true;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&match));
    return match.found;
}

// GLFW keeps its native window and property when toggling decoration.
// A canvas can be registered for style events, but owns no caption slots.
inline bool GlfwCanvas(DWORD style) {
    constexpr DWORD canvas = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    return (style & (canvas | WS_CHILD | WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX)) == canvas;
}
inline bool GlfwFrame(HWND window, std::wstring_view name, bool allowPending) {
    if (name != L"GLFW30")
        return false;
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if (((style & (required | WS_POPUP | WS_CHILD)) != required && !GlfwCanvas(style)) ||
        (GetWindowLongW(window, GWL_EXSTYLE) &
         (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_CONTEXTHELP | WS_EX_LAYERED | WS_EX_TRANSPARENT)) ||
        !(GetClassLongW(window, GCL_STYLE) & CS_OWNDC) || GetMenu(window) || GetWindow(window, GW_CHILD))
        return false;
    return GetPropW(window, L"GLFW") || (allowPending && !IsWindowVisible(window) &&
                                         GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId());
}

// winit 0.28 uses a very generic public class. Its event loop creates
// a layered event target on the same thread before any public windows.
// Match both registrations, never an executable name or window title.
inline bool WinitCandidate(HWND window, std::wstring_view name) {
    if (name != L"Window Class" || GetMenu(window))
        return false;
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    const DWORD ex = GetWindowLongW(window, GWL_EXSTYLE);
    if ((style & (required | WS_CHILD)) != required ||
        (ex & (WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP |
               WS_EX_CONTEXTHELP)))
        return false;
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    if (!thread || GetClassLongW(window, GCL_STYLE) != (CS_HREDRAW | CS_VREDRAW))
        return false;
    return EventTarget(window, thread, L"Winit Thread Event Target");
}

// Tao creates the outer window before WRY adds the WebView2 container.
// Queue the normal class at creation, require the real child at handoff.
inline bool TauriView(HWND root) {
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    bool webview = false, border = false;
    // Undecorated resizable windows keep a dedicated input surface
    // alongside WRY. Leave it in place throughout the handoff.
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t cls[48]{};
        if (GetWindowThreadProcessId(child, nullptr) != thread || !GetClassNameW(child, cls, ARRAYSIZE(cls)))
            return false;
        // Each pane gets its own WRY child. They share one Tao outer frame.
        if (!wcscmp(cls, L"WRY_WEBVIEW"))
            webview = true;
        else if (!border && !wcscmp(cls, L"TAURI_DRAG_RESIZE_BORDERS"))
            border = true;
        else
            return false;
    }
    return webview;
}
inline bool TauriCandidate(HWND window, std::wstring_view name) {
    if (name != L"Tauri Window")
        return false;
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_CLIPSIBLINGS;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    const DWORD ex = GetWindowLongW(window, GWL_EXSTYLE);
    if ((style & (required | WS_CHILD)) != required ||
        (ex & (WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP |
               WS_EX_CONTEXTHELP)))
        return false;
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    return thread && GetClassLongW(window, GCL_STYLE) == (CS_HREDRAW | CS_VREDRAW | CS_OWNDC) &&
           EventTarget(window, thread, L"Tao Thread Event Target");
}

// A plain DesktopWindowXamlSource fills the client below a system
// caption. A separate drag/input child is handled by the XAML adapter.
inline bool IslandFrame(HWND root, bool allowPending) {
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU;
    constexpr DWORD excluded = WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                               WS_EX_NOREDIRECTIONBITMAP | WS_EX_CONTEXTHELP;
    const DWORD style = GetWindowLongW(root, GWL_STYLE);
    if ((style & (required | WS_CHILD)) != required || (GetWindowLongW(root, GWL_EXSTYLE) & excluded) ||
        GetMenu(root) || (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE))
        return false;
    constexpr DWORD main = WS_THICKFRAME | WS_MINIMIZEBOX;
    const bool fixed = !(style & (main | WS_MAXIMIZEBOX));
    // A standalone fixed island can minimize but has no sizing border.
    // Its system frame must be separate from a real content bridge below.
    const bool fixedMain = (style & (main | WS_MAXIMIZEBOX | WS_POPUP)) == WS_MINIMIZEBOX &&
                           !GetWindow(root, GW_OWNER) && (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_WINDOWEDGE);
    if (!fixed && !fixedMain && (style & (main | WS_POPUP)) != main)
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(root, &pid);
    const bool local = pid == GetCurrentProcessId();
    if (!thread || (local && !GetModuleHandleW(L"Windows.UI.Xaml.dll")))
        return false;
    // Fixed dialogs can be owned popups or owned overlapped windows.
    // A content dialog without a system Close command stays untouched.
    if (fixed) {
        const auto owner = GetWindow(root, GW_OWNER);
        if (!owner || GetWindowThreadProcessId(owner, nullptr) != thread || GetAncestor(owner, GA_ROOT) != owner)
            return false;
    }
    const auto runtime = local ? GetModuleHandleW(L"Windows.UI.dll") : nullptr;
    const auto bridge = FindWindowExW(root, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
    const auto core = FindWindowExW(root, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
    // The first island on a thread can also own an invisible CoreWindow.
    // Independent client islands can share the same system caption.
    // Reject other siblings (including glass/drag surfaces); a content
    // bridge must have the same window class, registration and UI thread.
    const auto bridgeAtom = bridge ? GetClassWord(bridge, GCW_ATOM) : 0;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const auto ex = GetWindowLongW(child, GWL_EXSTYLE);
        if (GetWindowThreadProcessId(child, nullptr) != thread ||
            (local && (!runtime || GetClassLongPtrW(child, GCLP_HMODULE) != ULONG_PTR(runtime))) ||
            (ex & (WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP)) != WS_EX_NOREDIRECTIONBITMAP)
            return false;
        if (bridgeAtom && GetClassWord(child, GCW_ATOM) == bridgeAtom &&
            (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_POPUP | WS_SYSMENU)) == WS_CHILD)
            continue;
        if (child != core || !(ex & WS_EX_TOOLWINDOW) || (GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE))
            return false;
    }
    return bridge || (allowPending && local && !IsWindowVisible(root));
}

// BrowserWindow with native decorations. The renderer and the optional
// GPU surface belong to the client. The host exports the Node-API and
// libuv even when the executable was renamed. A controller-side match is
// only a candidate. Confirm the runtime and USER32 frame on the UI thread.
inline bool ElectronSystemFrame(HWND root, std::wstring_view name) {
    if (name != L"Chrome_WidgetWin_1" || GetMenu(root))
        return false;
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    constexpr DWORD excluded = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_CONTEXTHELP | WS_EX_TRANSPARENT |
                               WS_EX_DLGMODALFRAME | WS_EX_NOREDIRECTIONBITMAP;
    if ((GetWindowLongW(root, GWL_STYLE) & (frame | WS_CHILD | WS_POPUP)) != frame ||
        (GetWindowLongW(root, GWL_EXSTYLE) & (excluded | WS_EX_WINDOWEDGE)) != WS_EX_WINDOWEDGE ||
        GetClassLongW(root, GCL_STYLE) != CS_DBLCLKS)
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(root, &pid);
    const auto owner = GetWindow(root, GW_OWNER);
    if (!thread || (owner && GetWindowThreadProcessId(owner, nullptr) != thread))
        return false;
    auto exe = pid == GetCurrentProcessId() ? GetModuleHandleW(nullptr) : nullptr;
    if (exe && (GetClassLongPtrW(root, GCLP_HMODULE) != ULONG_PTR(exe) || !GetProcAddress(exe, "napi_get_version") ||
                !GetProcAddress(exe, "node_module_register") || !GetProcAddress(exe, "uv_version")))
        return false;
    bool surface = false;
    for (auto h = GetWindow(root, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        if (!GetClassNameW(h, cls, ARRAYSIZE(cls)) ||
            (GetWindowLongW(h, GWL_STYLE) & (WS_CHILD | WS_CAPTION | WS_POPUP)) != WS_CHILD)
            return false;
        if (!wcscmp(cls, L"Chrome_RenderWidgetHostHWND")) {
            if (GetWindowThreadProcessId(h, nullptr) != thread ||
                (exe && GetClassLongPtrW(h, GCLP_HMODULE) != ULONG_PTR(exe)))
                return false;
        } else if (!surface && !wcscmp(cls, L"Intermediate D3D Window") &&
                   (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) {
            // The composition surface may live on the GPU thread.
            surface = true;
        } else
            return false;
    }
    return true;
}

// Desktop Views tools can use the dialog edge and a native nonclient
// frame even when the browser on the same thread draws its own tabs.
// A compositor surface is optional at first show. Never accept a web
// rendering child here. UsesSystemFrame still has to confirm the caption.
inline bool ViewsDialogFrame(HWND root, std::wstring_view name) {
    if (name != L"Chrome_WidgetWin_1" || GetMenu(root))
        return false;
    constexpr DWORD frame = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    constexpr DWORD edges = WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_NOREDIRECTIONBITMAP;
    constexpr DWORD excluded =
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_CONTEXTHELP | WS_EX_TRANSPARENT;
    if ((GetWindowLongW(root, GWL_STYLE) & (frame | WS_CHILD | WS_POPUP)) != frame ||
        (GetWindowLongW(root, GWL_EXSTYLE) & (edges | excluded)) != edges)
        return false;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    const auto owner = GetWindow(root, GW_OWNER);
    if (!thread || (owner && GetWindowThreadProcessId(owner, nullptr) != thread))
        return false;
    auto surface = GetWindow(root, GW_CHILD);
    if (!surface)
        return true;
    wchar_t type[48]{};
    return !GetWindow(surface, GW_HWNDNEXT) && GetClassNameW(surface, type, ARRAYSIZE(type)) &&
           !wcscmp(type, L"Intermediate D3D Window") &&
           (GetWindowLongW(surface, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) == WS_CHILD;
}

// A CEF Views top level can retain the stock Windows nonclient frame.
// The same class is used for embedded browser surfaces. Verify the actual
// class registration and defer the USER32 frame comparison to first show.
inline bool CefViewsFrame(HWND root, std::wstring_view name) {
    if (name != L"Chrome_WidgetWin_0")
        return false;
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    constexpr DWORD excluded = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                               WS_EX_CONTEXTHELP | WS_EX_NOREDIRECTIONBITMAP;
    if ((GetWindowLongW(root, GWL_STYLE) & (required | WS_CHILD | WS_POPUP)) != required ||
        (GetWindowLongW(root, GWL_EXSTYLE) & excluded) || GetMenu(root))
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(root, &pid);
    const auto owner = GetWindow(root, GW_OWNER);
    if (!thread || (owner && GetWindowThreadProcessId(owner, nullptr) != thread))
        return false;
    // A BrowserView can create its rendering HWND before the first show.
    // It belongs to the client area. Never move or subclass this child.
    const bool local = pid == GetCurrentProcessId();
    HMODULE cef{};
    if (local) {
        // Vendors can rename CEF. Resolve only the module that actually
        // registered this class, even if another CEF is loaded alongside it.
        const auto registration = GetClassLongPtrW(root, GCLP_HMODULE);
        if (!registration ||
            !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(registration), &cef) ||
            ULONG_PTR(cef) != registration || !GetProcAddress(cef, "cef_api_hash") ||
            !GetProcAddress(cef, "cef_window_create_top_level") || !GetProcAddress(cef, "cef_panel_create"))
            return false;
    }
    const auto first = GetWindow(root, GW_CHILD);
    if (first && local && !GetProcAddress(cef, "cef_browser_view_create"))
        return false;
    for (auto view = first; view; view = GetWindow(view, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        if (GetWindowThreadProcessId(view, nullptr) != thread || !GetClassNameW(view, cls, ARRAYSIZE(cls)) ||
            wcscmp(cls, L"Chrome_RenderWidgetHostHWND") ||
            (GetWindowLongW(view, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD ||
            (local && GetClassLongPtrW(view, GCLP_HMODULE) != ULONG_PTR(cef)))
            return false;
    }
    return true;
}

// A passive STATIC can clip one SDK controller or a native tab group.
// Never search an arbitrary subtree or take over a sibling's controls.
inline HWND WebViewPaneChild(HWND pane, DWORD thread, LPCWSTR expected) {
    constexpr DWORD clipping = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    if ((DWORD(GetWindowLongW(pane, GWL_STYLE)) & ~(WS_VISIBLE | WS_DISABLED)) != clipping ||
        GetWindowThreadProcessId(pane, nullptr) != thread)
        return nullptr;
    auto host = FindWindowExW(pane, nullptr, expected, nullptr);
    return host && GetWindow(pane, GW_CHILD) == host && !GetWindow(host, GW_HWNDNEXT) &&
                   GetWindowThreadProcessId(host, nullptr) == thread
               ? host
               : nullptr;
}

inline HWND WebViewPaneHost(HWND pane, DWORD thread) {
    return WebViewPaneChild(pane, thread, L"Chrome_WidgetWin_0");
}

// A single-select list is client navigation. Its own header stays with
// the list. It cannot establish SDK ownership by itself.
inline bool WebViewNavigationList(HWND h) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    if ((style & (WS_CHILD | WS_DLGFRAME | WS_POPUP | LVS_SINGLESEL)) != (WS_CHILD | LVS_SINGLESEL))
        return false;
    const auto mode = style & LVS_TYPEMASK;
    return mode == LVS_REPORT || mode == LVS_LIST;
}

// Validate each controller independently, including inactive tab pages.
// A class name by itself does not establish WebView2 ownership.
inline bool WebViewControllerHost(HWND sdk, DWORD pid, HMODULE runtime, bool hidden) {
    const bool local = pid == GetCurrentProcessId();
    if (local && (!runtime || GetClassLongPtrW(sdk, GCLP_HMODULE) != ULONG_PTR(runtime)))
        return false;
    auto view = FindWindowExW(sdk, nullptr, L"Chrome_WidgetWin_1", nullptr);
    if (!view) {
        constexpr DWORD host = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP;
        const auto style = DWORD(GetWindowLongW(sdk, GWL_STYLE));
        // A pending view has no browser yet. A composition controller keeps
        // an empty hidden leaf after presentation. Recheck the SDK locally.
        return (local && hidden && (style & host) == host) ||
               (style == host && !GetWindowLongW(sdk, GWL_EXSTYLE) && !GetWindow(sdk, GW_CHILD));
    }
    DWORD browser{};
    return GetWindowThreadProcessId(view, &browser) && browser != pid;
}

// A native tab can own the controller directly or through its clipping
// pane. The tab scroller and an edit page are client content, not titles.
inline HWND WebViewTabHost(HWND tab, DWORD thread) {
    DWORD pid{};
    if (GetWindowThreadProcessId(tab, &pid) != thread)
        return nullptr;
    const auto runtime = pid == GetCurrentProcessId() ? GetModuleHandleW(L"EmbeddedBrowserWebView.dll") : nullptr;
    const bool hidden = !IsWindowVisible(GetAncestor(tab, GA_ROOT));
    HWND first{};
    for (auto page = GetWindow(tab, GW_CHILD); page; page = GetWindow(page, GW_HWNDNEXT)) {
        wchar_t cls[48]{};
        if (GetWindowThreadProcessId(page, nullptr) != thread || !GetClassNameW(page, cls, ARRAYSIZE(cls)))
            return nullptr;
        if (!_wcsicmp(cls, UPDOWN_CLASSW) || !_wcsicmp(cls, L"Edit"))
            continue;
        HWND sdk{};
        if (!_wcsicmp(cls, L"Static"))
            sdk = WebViewPaneHost(page, thread);
        else if (!wcscmp(cls, L"Chrome_WidgetWin_0"))
            sdk = page;
        if (!sdk || !WebViewControllerHost(sdk, pid, runtime, hidden))
            return nullptr;
        if (!first)
            first = sdk;
    }
    return first;
}

// A windowed ICoreWebView2Controller registers its host child in the
// embedding process, with a browser-owned view below it. Chrome classes
// alone also occur in unrelated frameworks. Verify the registration on
// the host thread, never the application name or page title.
inline bool WebViewFrame(HWND root, bool allowPending) {
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU;
    constexpr DWORD excluded = WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                               WS_EX_NOREDIRECTIONBITMAP | WS_EX_CONTEXTHELP;
    if ((GetWindowLongW(root, GWL_STYLE) & (WS_CHILD | required)) != required ||
        (GetWindowLongW(root, GWL_EXSTYLE) & excluded))
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(root, &pid);
    if (!thread)
        return false;
    const bool local = pid == GetCurrentProcessId();
    auto child = GetWindow(root, GW_CHILD);
    if (!child && (!allowPending || !local || IsWindowVisible(root)))
        return false;
    const auto runtime = local ? GetModuleHandleW(L"EmbeddedBrowserWebView.dll") : nullptr;
    if (local) {
        if (GetClassLongPtrW(root, GCLP_HMODULE) != ULONG_PTR(GetModuleHandleW(nullptr)))
            return false;
        // The controller can be created asynchronously between CreateWindow
        // and ShowWindow. Only queue a one-shot retry until the view exists.
        if (!runtime && !(allowPending && !IsWindowVisible(root) && GetModuleHandleW(L"WebView2Loader.dll")))
            return false;
    }
    bool hasView = false;
    for (; child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t cls[48]{};
        if (GetWindowThreadProcessId(child, nullptr) != thread || !GetClassNameW(child, cls, ARRAYSIZE(cls)))
            return false;
        // These siblings belong to the client, including any controls
        // hosted by a toolbar. Only the SDK window can establish hasView.
        if (!_wcsicmp(cls, WC_TREEVIEWW) && (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) == WS_CHILD)
            continue;
        if (!_wcsicmp(cls, WC_LISTVIEWW) && WebViewNavigationList(child))
            continue;
        if (!_wcsicmp(cls, L"Edit") || !_wcsicmp(cls, TOOLBARCLASSNAMEW) || !_wcsicmp(cls, STATUSCLASSNAMEW))
            continue;
        if (!_wcsicmp(cls, L"Button")) {
            auto type = GetWindowLongW(child, GWL_STYLE) & BS_TYPEMASK;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
                continue;
            return false;
        }
        HWND sdk = child;
        if (!_wcsicmp(cls, L"Static")) {
            sdk = WebViewPaneHost(child, thread);
            if (!sdk) {
                auto tab = WebViewPaneChild(child, thread, WC_TABCONTROLW);
                if (!tab || !WebViewTabHost(tab, thread))
                    return false;
                hasView = true;
                continue;
            }
        } else if (!_wcsicmp(cls, WC_TABCONTROLW)) {
            if (!WebViewTabHost(child, thread))
                return false;
            hasView = true;
            continue;
        } else if (wcscmp(cls, L"Chrome_WidgetWin_0"))
            return false;
        if (!WebViewControllerHost(sdk, pid, runtime, !IsWindowVisible(root)))
            return false;
        hasView = true;
    }
    // A host may create its native controls first. They can qualify for
    // the creation-time retry, never for attachment on their own.
    return hasView || (allowPending && local && !IsWindowVisible(root));
}

inline bool Awt(Role role) {
    return role == Role::AwtFrame || role == Role::AwtDialog;
}
inline bool AwtStyle(DWORD style, Role role) {
    // Dialog peers can be resizable without exposing min/max commands.
    constexpr DWORD mask = WS_SYSMENU | WS_POPUP | WS_CHILD | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (role == Role::AwtDialog)
        return (style & mask) == (WS_SYSMENU | WS_POPUP);
    return (style & (mask & ~WS_MAXIMIZEBOX)) == (WS_SYSMENU | WS_MINIMIZEBOX) &&
           bool(style & WS_MAXIMIZEBOX) == bool(style & WS_THICKFRAME);
}

inline std::wstring_view FormsControlType(HWND child, DWORD thread, wchar_t (&name)[256]) {
    if (GetWindowThreadProcessId(child, nullptr) != thread || !GetClassNameW(child, name, ARRAYSIZE(name)))
        return {};
    constexpr std::wstring_view prefix = L"WindowsForms10.";
    std::wstring_view type(name);
    return type.starts_with(prefix) ? type.substr(prefix.size()) : std::wstring_view{};
}

inline bool FormsFixedCloseOnly(HWND root) {
    constexpr DWORD mask =
        WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    return (GetWindowLongW(root, GWL_STYLE) & mask) == (WS_CAPTION | WS_SYSMENU) &&
           (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) && !(GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE);
}

// Fixed wizards often use Control-derived actions rather than BUTTON.
// Only inspect the table and page slot at attachment. Never treat a tab
// stop as a caption command or descend into the changing page.
inline bool FormsTableWizard(HWND root, DWORD thread) {
    if (!FormsFixedCloseOnly(root))
        return false;
    bool commands = false, page = false, heading = false;
    unsigned groups = 0, notes = 0;
    HWND illustratedSlot{};
    wchar_t name[256]{};
    for (auto group = GetWindow(root, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        const auto type = FormsControlType(group, thread, name);
        if (type.starts_with(L"Static.") || type.starts_with(L"STATIC.")) {
            ++notes;
            continue;
        }
        ++groups;
        if (!type.starts_with(L"Window."))
            return false;
        if (!(GetWindowLongW(group, GWL_EXSTYLE) & WS_EX_CONTROLPARENT)) {
            if (GetWindow(group, GW_CHILD) || (GetWindowLongW(group, GWL_STYLE) & WS_TABSTOP))
                return false;
            continue; // standalone image
        }
        HWND slot{};
        unsigned actions = 0, labels = 0, panes = 0, images = 0;
        for (auto item = GetWindow(group, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            const auto kind = FormsControlType(item, thread, name);
            if (kind.starts_with(L"Window.") && (GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT)) {
                ++panes;
                slot = item;
            } else if (GetWindow(item, GW_CHILD))
                return false;
            else if (kind.starts_with(L"Static.") || kind.starts_with(L"STATIC."))
                ++labels;
            else if (!kind.starts_with(L"Window."))
                return false;
            else if (GetWindowLongW(item, GWL_STYLE) & WS_TABSTOP)
                ++actions;
            else
                ++images;
        }
        if (actions >= 2 && !panes && !labels && !images)
            commands = true;
        if (panes == 1 && !actions && !labels) {
            page = true;
            if (images == 1)
                illustratedSlot = slot;
        }
        if (labels && actions == 1 && !panes)
            heading = true;
    }
    if (commands)
        return page || heading;
    // A welcome page can hide both navigation tables before their HWNDs
    // exist. The only live siblings are its illustrated table and a label.
    if (groups != 1 || notes != 1 || !illustratedSlot ||
        (GetWindowLongW(root, GWL_EXSTYLE) & (WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP)))
        return false;
    auto content = GetWindow(illustratedSlot, GW_CHILD);
    return content && !GetWindow(content, GW_HWNDNEXT) &&
           FormsControlType(content, thread, name).starts_with(L"Window.") &&
           (GetWindowLongW(content, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
}

// A two-panel wizard has an independent navigation bar and a replaceable
// page. The page may not have a handle until Load. Do not inspect its fields
// or use the enabled state of Next/Finish to infer caption permissions.
inline bool FormsNavigationWizard(HWND root, DWORD thread) {
    if (!FormsFixedCloseOnly(root))
        return false;
    bool separator = false, navigation = false, page = false;
    wchar_t name[256]{};
    for (auto group = GetWindow(root, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        const auto type = FormsControlType(group, thread, name);
        if (type.starts_with(L"STATIC.") || type.starts_with(L"Static.")) {
            if (separator || GetWindow(group, GW_CHILD) || (GetWindowLongW(group, GWL_STYLE) & WS_TABSTOP))
                return false;
            separator = true;
            continue;
        }
        if (!type.starts_with(L"Window.") || !(GetWindowLongW(group, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
            return false;
        unsigned buttons = 0, pages = 0;
        for (auto item = GetWindow(group, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            const auto kind = FormsControlType(item, thread, name);
            if (kind.starts_with(L"Window.") && (GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
                ++pages;
            else if (kind.starts_with(L"BUTTON.") && !GetWindow(item, GW_CHILD) &&
                     (GetWindowLongW(item, GWL_STYLE) & BS_TYPEMASK) != BS_GROUPBOX)
                ++buttons;
            else
                return false;
        }
        if (!navigation && buttons == 4 && !pages)
            navigation = true;
        else if (!page && !buttons)
            page = true;
        else
            return false;
    }
    return separator && navigation && page;
}

// A fixed form may contain only an action row and one anchored page or
// options panel. Inspect the container once, without walking the selected
// page or treating any of its buttons as window commands.
inline bool FormsFixedContent(HWND window, HWND group, DWORD thread, bool tabs) {
    const auto style = GetWindowLongW(window, GWL_STYLE);
    const auto ex = GetWindowLongW(window, GWL_EXSTYLE);
    if ((style & WS_THICKFRAME) || !(ex & WS_EX_CONTROLPARENT))
        return false;
    wchar_t name[256]{};
    auto item = GetWindow(group, GW_CHILD);
    if (!item)
        return false;
    if (tabs) {
        // TabControl itself need not have WS_EX_CONTROLPARENT. Its TabPage does.
        if (!(ex & WS_EX_DLGMODALFRAME))
            return false;
        for (; item; item = GetWindow(item, GW_HWNDNEXT))
            if (!FormsControlType(item, thread, name).starts_with(L"Window.") ||
                !(GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
                return false;
        return true;
    }
    if (!(GetWindowLongW(group, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
        return false;
    bool label = false, option = false;
    for (; item; item = GetWindow(item, GW_HWNDNEXT)) {
        const auto kind = FormsControlType(item, thread, name);
        if (GetWindow(item, GW_CHILD) && !kind.starts_with(L"COMBOBOX."))
            return false;
        if (kind.starts_with(L"Static.") || kind.starts_with(L"STATIC."))
            label = true;
        else if (kind.starts_with(L"BUTTON."))
            option = true;
        else if (kind.starts_with(L"COMBOBOX.") || kind.starts_with(L"LISTBOX."))
            option = true;
        else
            return false;
    }
    return option && (label || (ex & WS_EX_DLGMODALFRAME));
}

// The managed adapter has first choice. Keep anchored controls in place
// when there is no dock slot for a managed title.
// Fixed task dialogs wrap both the page and the action strip in an
// extra panel. Keep the page opaque: it can be replaced during navigation.
inline bool FormsTaskDialog(HWND root, DWORD thread) {
    constexpr DWORD mask =
        WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    constexpr DWORD edges = WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP;
    if ((GetWindowLongW(root, GWL_STYLE) & mask) != (WS_CAPTION | WS_SYSMENU) ||
        (GetWindowLongW(root, GWL_EXSTYLE) & edges) != edges || (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE))
        return false;
    wchar_t name[256]{};
    auto panel = [&](HWND child) {
        return child && FormsControlType(child, thread, name).starts_with(L"Window.") &&
               (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
    };
    auto first = GetWindow(root, GW_CHILD);
    auto second = first ? GetWindow(first, GW_HWNDNEXT) : nullptr;
    if (!panel(first) || !panel(second) || GetWindow(second, GW_HWNDNEXT))
        return false;
    bool actions = false;
    for (HWND outer : {first, second}) {
        auto inner = GetWindow(outer, GW_CHILD);
        if (!panel(inner) || GetWindow(inner, GW_HWNDNEXT))
            return false;
        unsigned buttons = 0, separators = 0;
        for (auto item = GetWindow(inner, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            if (GetWindow(item, GW_CHILD))
                break;
            const auto style = GetWindowLongW(item, GWL_STYLE);
            if (FormsControlType(item, thread, name).starts_with(L"BUTTON.") && (style & WS_TABSTOP) &&
                (style & BS_TYPEMASK) == BS_OWNERDRAW)
                ++buttons;
            else if (panel(item) && !(style & WS_TABSTOP))
                ++separators;
            else
                break;
            if (!GetWindow(item, GW_HWNDNEXT) && ((buttons == 2 && !separators) || (buttons == 4 && separators == 1)))
                actions = true;
        }
    }
    return actions;
}

// Fixed form with one outer table, a labelled edit/browse row and a
// separate flow of action buttons. All of these controls belong to the
// client. Only the native close command is transferred to the title.
inline bool FormsFieldTable(HWND root, HWND table, DWORD thread) {
    constexpr DWORD edges = WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP;
    if (!table || !FormsFixedCloseOnly(root) || (GetWindowLongW(root, GWL_EXSTYLE) & edges) != WS_EX_DLGMODALFRAME)
        return false;
    wchar_t name[256]{};
    auto panel = [&](HWND h) {
        return FormsControlType(h, thread, name).starts_with(L"Window.") &&
               (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
    };
    if (!panel(table))
        return false;
    auto push = [](HWND h) {
        const auto type = GetWindowLongW(h, GWL_STYLE) & BS_TYPEMASK;
        return type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON || type == BS_OWNERDRAW;
    };
    unsigned fields = 0, actions = 0, pictures = 0;
    for (auto group = GetWindow(table, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        if (!panel(group)) {
            if (++pictures > 1 || GetWindow(group, GW_CHILD) || (GetWindowLongW(group, GWL_STYLE) & WS_TABSTOP) ||
                !FormsControlType(group, thread, name).starts_with(L"Window."))
                return false;
            continue;
        }
        unsigned labels = 0, buttons = 0, rows = 0;
        for (auto item = GetWindow(group, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            const auto kind = FormsControlType(item, thread, name);
            if (!GetWindow(item, GW_CHILD)) {
                if (kind.starts_with(L"STATIC.") || kind.starts_with(L"Static."))
                    ++labels;
                else if (kind.starts_with(L"BUTTON.") && push(item))
                    ++buttons;
                else
                    return false;
                continue;
            }
            if (++rows > 1 || !panel(item))
                return false;
            unsigned edits = 0, browse = 0;
            for (auto c = GetWindow(item, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
                if (GetWindow(c, GW_CHILD))
                    return false;
                const auto type = FormsControlType(c, thread, name);
                if (type.starts_with(L"EDIT."))
                    ++edits;
                else if (type.starts_with(L"BUTTON.") && push(c))
                    ++browse;
                else
                    return false;
            }
            if (edits != 1 || browse != 1)
                return false;
        }
        if (rows && labels && !buttons)
            ++fields;
        else if (!rows && !labels && buttons >= 2)
            ++actions;
        else
            return false;
    }
    return fields == 1 && actions == 1;
}

// The property grid creates its EDIT lazily after the show notification.
// The description pane already has separate name and description labels.
// Recognize either structure without forcing activation of a grid cell.
inline bool FormsPropertyGrid(HWND root, HWND grid, DWORD thread) {
    constexpr DWORD mask = WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    constexpr DWORD edges = WS_EX_CONTROLPARENT | WS_EX_CONTEXTHELP;
    wchar_t name[256]{};
    if ((GetWindowLongW(root, GWL_STYLE) & mask) != WS_THICKFRAME ||
        (GetWindowLongW(root, GWL_EXSTYLE) & edges) != edges ||
        !FormsControlType(grid, thread, name).starts_with(L"Window.") ||
        !(GetWindowLongW(grid, GWL_STYLE) & WS_TABSTOP) || !(GetWindowLongW(grid, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
        return false;
    bool hasView = false, description = false;
    for (auto view = GetWindow(grid, GW_CHILD); view; view = GetWindow(view, GW_HWNDNEXT)) {
        if (!FormsControlType(view, thread, name).starts_with(L"Window."))
            continue;
        const bool focusable = (GetWindowLongW(view, GWL_STYLE) & WS_TABSTOP) != 0;
        hasView |= focusable;
        unsigned labels = 0;
        for (auto item = GetWindow(view, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            const auto kind = FormsControlType(item, thread, name);
            if (focusable && kind.starts_with(L"EDIT."))
                return true;
            if (!focusable && (kind.starts_with(L"STATIC.") || kind.starts_with(L"Static.")))
                ++labels;
        }
        description |= labels == 2;
    }
    return hasView && description;
}

// Fixed illustrated dialogs may consist only of an image with text and
// a link, or one image per radio option plus a separate confirmation.
// LinkLabel can have no text or tab stop until the load animation runs.
inline bool FormsIllustratedDialog(HWND root, DWORD thread) {
    constexpr DWORD edges = WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP;
    if (!FormsFixedCloseOnly(root) || (GetWindowLongW(root, GWL_EXSTYLE) & edges) != WS_EX_DLGMODALFRAME)
        return false;

    wchar_t name[256]{};
    unsigned images = 0, labels = 0, buttons = 0, stops = 0;
    for (auto item = GetWindow(root, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
        if (GetWindow(item, GW_CHILD))
            return false;
        const auto type = FormsControlType(item, thread, name);
        const auto style = GetWindowLongW(item, GWL_STYLE);
        if (type.starts_with(L"Window.") && !(style & WS_TABSTOP) &&
            !(GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
            ++images;
        else if ((type.starts_with(L"STATIC.") || type.starts_with(L"Static.")) &&
                 (style & SS_TYPEMASK) == SS_OWNERDRAW)
            ++labels;
        else if (type.starts_with(L"BUTTON.") && (style & BS_TYPEMASK) == BS_OWNERDRAW) {
            ++buttons;
            if (style & WS_TABSTOP)
                ++stops;
        } else
            return false;
    }
    return (images == 1 && labels == 2 && !buttons) || (images >= 2 && !labels && buttons == images + 1 && stops == 2);
}

// A fixed options form has direct buttons and two panel groups. The
// resizable editor puts its action, editor host and button flow in a single
// table. Its Help is a system command, never one of the client buttons.
inline bool FormsGroupedActions(HWND root, DWORD thread, HWND editorTable = nullptr, bool selectors = false) {
    if (editorTable) {
        constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
        constexpr DWORD extended = WS_EX_CONTROLPARENT | WS_EX_CONTEXTHELP | WS_EX_DLGMODALFRAME;
        if ((GetWindowLongW(root, GWL_STYLE) & (style | WS_CHILD | WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) !=
                style ||
            (GetWindowLongW(root, GWL_EXSTYLE) & extended) != extended ||
            (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE) ||
            GetWindowThreadProcessId(GetWindow(root, GW_OWNER), nullptr) != thread)
            return false;
    } else if (!FormsFixedCloseOnly(root))
        return false;
    wchar_t name[256]{};
    auto panel = [&](HWND item) {
        return FormsControlType(item, thread, name).starts_with(L"Window.") &&
               !(GetWindowLongW(item, GWL_STYLE) & WS_TABSTOP) &&
               (GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
    };
    auto action = [&](HWND item) {
        return FormsControlType(item, thread, name).starts_with(L"BUTTON.") &&
               (GetWindowLongW(item, GWL_STYLE) & (WS_TABSTOP | BS_TYPEMASK)) == (WS_TABSTOP | BS_OWNERDRAW) &&
               !GetWindow(item, GW_CHILD);
    };
    if (editorTable && !panel(editorTable))
        return false;
    // Fixed selector dialogs keep both default/cancel actions on the form
    // and another action strip beside a table of labelled editable fields.
    // Their status and illustration panels can be rebuilt independently.
    if (selectors && !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME))
        return false;
    bool options = false, strip = false;
    unsigned direct = 0;
    for (auto item = GetWindow(editorTable ? editorTable : root, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
        if (action(item)) {
            ++direct;
            continue;
        }
        if (!panel(item))
            return false;
        auto child = GetWindow(item, GW_CHILD);
        if (!child)
            return false;
        if (selectors && !action(child)) {
            unsigned fields = 0, labels = 0, panels = 0;
            for (; child; child = GetWindow(child, GW_HWNDNEXT)) {
                const auto type = FormsControlType(child, thread, name);
                const DWORD flags = GetWindowLongW(child, GWL_STYLE);
                if (type.starts_with(L"COMBOBOX.") && (flags & (WS_TABSTOP | 3)) == (WS_TABSTOP | CBS_DROPDOWN) &&
                    FindWindowExW(child, nullptr, L"Edit", nullptr))
                    ++fields;
                else if (type.starts_with(L"STATIC.") && !(flags & (WS_TABSTOP | SS_NOTIFY)))
                    ++labels;
                else if (type.starts_with(L"Window.") && !(flags & WS_TABSTOP))
                    ++panels;
                else
                    return false;
            }
            if (fields) {
                if (options || fields != 2 || labels != 2 || panels)
                    return false;
                options = true;
            } else if (!panels)
                return false;
            continue;
        }
        // The editor UserControl can still be empty at first show. Its
        // internal view belongs to the host and can be replaced independently.
        const bool editor = editorTable && FormsControlType(child, thread, name).starts_with(L"Window.") &&
                            (GetWindowLongW(child, GWL_STYLE) & WS_TABSTOP) &&
                            (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
        if (editor || (!editorTable && panel(child))) {
            if (options || GetWindow(child, GW_HWNDNEXT) || (!editor && !GetWindow(child, GW_CHILD)))
                return false;
            options = true;
        } else {
            if (strip || !GetWindow(child, GW_HWNDNEXT))
                return false;
            for (; child; child = GetWindow(child, GW_HWNDNEXT))
                if (!action(child))
                    return false;
            strip = true;
        }
    }
    return options && strip && (selectors ? direct == 2 : !editorTable || direct == 1);
}

// Anchored forms can place actions alongside or inside a single field
// group. The tree, editor, report and their commands stay in the client.
inline bool FormsFieldGroup(HWND root, HWND group, DWORD thread, unsigned outerActions,
                            bool labelsOnly) {
    wchar_t name[256]{};
    if (!(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        !FormsControlType(group, thread, name).starts_with(L"Window.") ||
        !(GetWindowLongW(group, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
        return false;
    enum class Field {
        None,
        Tree,
        Report,
        Log,
        Edit
    };
    // A standalone editor may keep commands and non-focusable illustrations
    // inside its only group. Do not extend the tree/report policies to accept
    // arbitrary panels, nested containers or a second input area.
    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const bool editor = labelsOnly && !outerActions && !GetWindow(root, GW_OWNER) && !GetMenu(root) &&
                        (GetWindowLongW(root, GWL_STYLE) & mask) == (WS_CAPTION | WS_SYSMENU) &&
                        !(GetWindowLongW(root, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP | WS_EX_LAYOUTRTL)) &&
                        !(GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE) && !(GetWindowLongW(group, GWL_STYLE) & WS_TABSTOP);
    bool illustrated = false;
    Field field = Field::None;
    unsigned actions = 0;
    for (auto item = GetWindow(group, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
        const auto type = FormsControlType(item, thread, name);
        const auto style = GetWindowLongW(item, GWL_STYLE);
        if ((type.starts_with(L"STATIC.") || type.starts_with(L"Static.")) && !GetWindow(item, GW_CHILD))
            continue;
        if (type.starts_with(L"BUTTON.") && !GetWindow(item, GW_CHILD) &&
            (style & (BS_TYPEMASK | WS_TABSTOP)) == (BS_OWNERDRAW | WS_TABSTOP)) {
            ++actions;
            continue;
        }
        if (editor && type.starts_with(L"Window.") && !(style & WS_TABSTOP) &&
            !(GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) && !GetWindow(item, GW_CHILD)) {
            illustrated = true;
            continue;
        }
        if (field != Field::None)
            return false;
        if (type.starts_with(L"SysTreeView32.") && (style & WS_TABSTOP))
            field = Field::Tree;
        else if (type.starts_with(L"SysListView32."))
            field = Field::Report;
        else if (type.starts_with(L"RichEdit20W.") || type.starts_with(L"RICHEDIT50W."))
            field = Field::Log;
        else if (type.starts_with(L"EDIT.") && (style & WS_TABSTOP))
            field = Field::Edit;
        else
            return false;
    }
    if (editor && field == Field::Edit)
        return actions >= 2;
    if (illustrated)
        return false;
    if (!outerActions)
        return field == Field::Tree && actions >= 2 && FormsFixedCloseOnly(root) &&
               GetWindowThreadProcessId(GetWindow(root, GW_OWNER), nullptr) == thread;
    if (field == Field::Edit)
        return actions && outerActions >= 2;
    return field != Field::None && !(GetWindowLongW(root, GWL_STYLE) & WS_THICKFRAME);
}

// Fixed option sheets with independent groups of choices and actions.
// Inspect only the form and its direct groups at first show. A single
// generic panel, toolbar or painted title is not enough evidence.
inline bool FormsOptionGroups(HWND root, DWORD thread) {
    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MAXIMIZEBOX;
    constexpr DWORD edges = WS_EX_CONTROLPARENT | WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP;
    if ((GetWindowLongW(root, GWL_STYLE) & mask) != (WS_CAPTION | WS_SYSMENU) ||
        (GetWindowLongW(root, GWL_EXSTYLE) & edges) != WS_EX_CONTROLPARENT ||
        (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE))
        return false;
    wchar_t name[256]{};
    auto action = [&](HWND h, std::wstring_view type) {
        if (!type.starts_with(L"BUTTON.") || GetWindow(h, GW_CHILD))
            return false;
        const auto kind = GetWindowLongW(h, GWL_STYLE) & BS_TYPEMASK;
        return kind == BS_OWNERDRAW || kind == BS_PUSHBUTTON || kind == BS_DEFPUSHBUTTON;
    };
    unsigned groups = 0, buttons = 0;
    bool selector = false;
    for (auto group = GetWindow(root, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        const auto type = FormsControlType(group, thread, name);
        if (action(group, type)) {
            ++buttons;
            continue;
        }
        if (!type.starts_with(L"Window.") || !(GetWindowLongW(group, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
            (GetWindowLongW(group, GWL_STYLE) & WS_TABSTOP))
            return false;
        unsigned choices = 0;
        for (auto c = GetWindow(group, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            const auto field = FormsControlType(c, thread, name);
            if (action(c, field))
                ++choices;
            else if (field.starts_with(L"COMBOBOX.") && (GetWindowLongW(c, GWL_STYLE) & WS_TABSTOP))
                selector = true;
            else if (!field.starts_with(L"STATIC.") && !field.starts_with(L"Static."))
                return false;
        }
        if (!choices)
            return false;
        ++groups;
        buttons += choices;
    }
    return groups >= 2 && buttons >= 3 && (selector || buttons >= 5);
}

inline bool FormsBody(HWND window) {
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    HWND group{};
    unsigned actions = 0;
    bool anyButton = false, body = false, oneGroup = true, tabs = false;
    bool onlyChoices = true, labelsOnly = true;
    wchar_t name[256]{};
    for (auto child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const auto type = FormsControlType(child, thread, name);
        const bool button = type.starts_with(L"BUTTON.");
        anyButton |= button;
        onlyChoices = onlyChoices && button &&
                      (GetWindowLongW(child, GWL_STYLE) & (WS_TABSTOP | BS_TYPEMASK)) == (WS_TABSTOP | BS_OWNERDRAW) &&
                      !GetWindow(child, GW_CHILD);
        if (button && (GetWindowLongW(child, GWL_STYLE) & BS_TYPEMASK) != BS_GROUPBOX)
            ++actions;
        else if (type.starts_with(L"EDIT.") || type.starts_with(L"RichEdit20W.") || type.starts_with(L"RICHEDIT50W.") ||
                 type.starts_with(L"STATIC.") || type.starts_with(L"Static.") || type.starts_with(L"COMBOBOX.") ||
                 type.starts_with(L"SysListView32."))
            body = true;
        else if (!group && (button || type.starts_with(L"Window.") || type.starts_with(L"SysTabControl32."))) {
            group = child;
            tabs = type.starts_with(L"SysTabControl32.");
        } else
            oneGroup = false;
        if (child != group && (!(type.starts_with(L"STATIC.") || type.starts_with(L"Static.")) || GetWindow(child, GW_CHILD)))
            labelsOnly = false;
        if (anyButton && body)
            return true;
    }
    // WinForms renders both check boxes and action buttons as owner-drawn
    // BUTTONs. Leave all of them to the dialog, including default and cancel.
    if (onlyChoices && actions >= 3 && FormsFixedCloseOnly(window) &&
        (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) &&
        GetWindowThreadProcessId(GetWindow(window, GW_OWNER), nullptr) == thread)
        return true;
    if ((body || (actions >= 3 && !oneGroup)) && FormsIllustratedDialog(window, thread))
        return true;
    if ((actions || (!anyButton && body)) && oneGroup && group && !tabs &&
        FormsFieldGroup(window, group, thread, actions, labelsOnly))
        return true;
    if (!anyButton && oneGroup && group && !body && !tabs &&
        (FormsFieldTable(window, group, thread) || FormsGroupedActions(window, thread, group)))
        return true;
    if (!oneGroup && FormsOptionGroups(window, thread))
        return true;
    if (!anyButton)
        return FormsTableWizard(window, thread) || FormsTaskDialog(window, thread) ||
               (body && !oneGroup && FormsNavigationWizard(window, thread));
    if (!oneGroup)
        return actions >= 2 && (FormsGroupedActions(window, thread) ||
                                (actions == 2 && !body && FormsGroupedActions(window, thread, nullptr, true)));
    if (!actions || !group)
        return false;
    return FormsFixedContent(window, group, thread, tabs) ||
           (actions == 2 && !tabs && FormsPropertyGrid(window, group, thread));
}

// Keep script/tray owners and embedded GUIs out of native form handling.
// AutoHotkey registers its GUI separately from its hidden script owner.
inline bool ScriptForm(HWND root, std::wstring_view cls, bool allowPending) {
    const bool fields = cls == L"WTWindow";
    const bool hotkey = cls == L"AutoHotkeyGUI";
    if (hotkey) {
        if (GetClassLongW(root, GCL_CBWNDEXTRA) != DLGWINDOWEXTRA || !(GetClassLongW(root, GCL_STYLE) & CS_DBLCLKS))
            return false;
    } else if (fields) {
        // Graphic pages and layered skins own their own title. Only
        // ordinary field forms can use the stock nonclient row.
        const auto menu = GetMenu(root);
        if ((menu && GetMenuItemCount(menu) != 0) ||
            (GetWindowLongW(root, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP)))
            return false;
    } else if (cls != L"AutoIt v3 GUI" && cls != L"AutoIt3GUI")
        return false;
    const DWORD style = GetWindowLongW(root, GWL_STYLE);
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
        (GetWindowLongW(root, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_CONTEXTHELP)))
        return false;
    // A captioned WS_POPUP may not have an owner.
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    if (!thread)
        return false;
    if (!fields && allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    bool action = false, field = false, option = false, readOnly = false;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(child, nullptr) != thread || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (fields && !wcscmp(name, L"_EL_Label"))
            continue;
        if (!_wcsicmp(name, L"Button")) {
            switch (GetWindowLongW(child, GWL_STYLE) & BS_TYPEMASK) {
            case BS_PUSHBUTTON:
            case BS_DEFPUSHBUTTON:
                action = true;
                break;
            case BS_RADIOBUTTON:
            case BS_AUTORADIOBUTTON:
            case BS_CHECKBOX:
            case BS_AUTOCHECKBOX:
            case BS_3STATE:
            case BS_AUTO3STATE:
                option = field = true;
                break;
            case BS_GROUPBOX:
                break;
            default:
                return false;
            }
        } else if (!_wcsicmp(name, L"Edit") || !_wcsicmp(name, L"ComboBox") || !_wcsicmp(name, L"ListBox") ||
                   (hotkey && !_wcsicmp(name, WC_LISTVIEWW))) {
            field = true;
            if (hotkey && !_wcsicmp(name, L"Edit") && (GetWindowLongW(child, GWL_STYLE) & ES_READONLY))
                readOnly = true;
        } else if (_wcsicmp(name, L"Static") && _wcsicmp(name, STATUSCLASSNAMEW) && _wcsicmp(name, PROGRESS_CLASSW) &&
                   !(hotkey && (!_wcsicmp(name, WC_TABCONTROLW) || !_wcsicmp(name, L"SysLink"))))
            return false;
    }
    // Inspector forms expose read-only values and switches without a
    // default push button. A label or tray helper alone is not a form.
    return (action && field) || (option && readOnly);
}

// HTML Help owns the title independently of the navigation and topic
// panes. Both can be hidden or recreated while the frame stays alive.
inline bool HtmlHelpFrame(HWND root, std::wstring_view cls, bool allowPending) {
    if (cls != L"HH Parent" || GetMenu(root))
        return false;
    const DWORD style = GetWindowLongW(root, GWL_STYLE);
    if ((style & (WS_CHILD | WS_POPUP | WS_OVERLAPPEDWINDOW)) != WS_OVERLAPPEDWINDOW)
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(root, &pid);
    if (!thread)
        return false;
    if (allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    const auto toolbar = FindWindowExW(root, nullptr, TOOLBARCLASSNAMEW, nullptr);
    const auto pane = FindWindowExW(root, nullptr, L"HH Child", nullptr);
    if (!pane) {
        // A topic-only window hosts the document directly. Its browser may
        // be created after the first show, so check the registered frame
        // itself rather than waiting for asynchronous document loading.
        const auto child = GetWindow(root, GW_CHILD);
        if (child && (GetWindow(child, GW_HWNDNEXT) || GetWindowThreadProcessId(child, nullptr) != thread ||
                      FindWindowExW(root, nullptr, L"Shell Embedding", nullptr) != child))
            return false;
        if (pid != GetCurrentProcessId())
            return true;
        const auto control = GetModuleHandleW(L"hhctrl.ocx");
        return control && GetClassLongPtrW(root, GCLP_HMODULE) == ULONG_PTR(control);
    }
    if (!toolbar || GetWindowThreadProcessId(toolbar, nullptr) != thread ||
        GetWindowThreadProcessId(pane, nullptr) != thread)
        return false;
    // Verify the framework class registration on the owning UI thread.
    if (pid != GetCurrentProcessId())
        return true;
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    return module && module == GetClassLongPtrW(pane, GCLP_HMODULE);
}

// wxMSW wraps the native tab class and registers it with the same
// window module as its panels. Match the notebook, not the page contents.
inline bool WxNotebookFrame(HWND root, std::wstring_view cls, bool allowPending) {
    if (cls != L"wxWindowNR" && cls != L"wxWindow")
        return false;
    const auto style = GetWindowLongW(root, GWL_STYLE);
    if ((style & (WS_CHILD | WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU) ||
        ((style & WS_POPUP) && !GetWindow(root, GW_OWNER)) || GetMenu(root))
        return false;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    if (!thread)
        return false;
    if (allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    auto book = FindWindowExW(root, nullptr, L"_wx_SysTabCtl32", nullptr);
    if (!book || !module || GetClassLongPtrW(book, GCLP_HMODULE) != module)
        return false;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(child, nullptr) != thread)
            return false;
        if (child == book)
            continue;
        wchar_t name[48]{};
        if (!GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, STATUSCLASSNAMEW))
            continue;
        if (_wcsicmp(name, L"Button"))
            return false;
        const auto kind = GetWindowLongW(child, GWL_STYLE) & BS_TYPEMASK;
        if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON)
            return false;
    }
    // One page is sufficient. The tab control can also own a spin button.
    auto page = FindWindowExW(book, nullptr, L"wxWindowNR", nullptr);
    if (!page)
        page = FindWindowExW(book, nullptr, L"wxWindow", nullptr);
    return page && GetWindowThreadProcessId(page, nullptr) == thread &&
           GetClassLongPtrW(page, GCLP_HMODULE) == module &&
           (GetWindowLongW(page, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) == WS_CHILD;
}

// Stock file panes share a rebar with an address editor and navigation
// toolbar. Match only the immediate layout, never the list contents or
// the application's choice of frame and panel class names.
inline bool ListPane(HWND pane, DWORD tid) {
    auto band = FindWindowExW(pane, nullptr, L"ReBarWindow32", nullptr);
    if (!band || GetWindowThreadProcessId(band, nullptr) != tid)
        return false;
    auto list = FindWindowExW(pane, nullptr, L"SysListView32", nullptr);
    auto status = FindWindowExW(pane, nullptr, L"msctls_statusbar32", nullptr);
    auto address = FindWindowExW(band, nullptr, L"ComboBoxEx32", nullptr);
    auto navigation = FindWindowExW(band, nullptr, L"ToolbarWindow32", nullptr);
    if (!list || !status || !address || !navigation)
        return false;
    for (auto item : {list, status, address, navigation})
        if (GetWindowThreadProcessId(item, nullptr) != tid)
            return false;
    for (auto item = GetWindow(pane, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT))
        if (item != list && item != status && item != band)
            return false;
    return true;
}
inline bool ClassicMenuStyle(HWND h, bool dialog) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    if ((style & (WS_OVERLAPPEDWINDOW | WS_CHILD)) != WS_OVERLAPPEDWINDOW)
        return false;
    // Resizable dialog templates can carry all three system commands
    // without an application menu. Exclude child pages and frameless hosts.
    if (style & WS_POPUP)
        return dialog && !(style & DS_CONTROL);
    return GetMenu(h) != nullptr;
}
// A tree/report frame may also have a single-line address editor and a
// status bar. Never enumerate the tree nodes, list entries or editor text.
inline bool TreeReport(HWND root, DWORD tid) {
    const auto list = FindWindowExW(root, nullptr, WC_LISTVIEWW, nullptr);
    if (!list || (GetWindowLongW(list, GWL_STYLE) & LVS_TYPEMASK) != LVS_REPORT)
        return false;
    const auto tree = FindWindowExW(root, nullptr, WC_TREEVIEWW, nullptr);
    const auto header = FindWindowExW(list, nullptr, WC_HEADERW, nullptr);
    if (!tree || !header || GetWindowThreadProcessId(header, nullptr) != tid)
        return false;
    HWND address{}, status{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(child, nullptr) != tid)
            return false;
        if (child == tree || child == list)
            continue;
        if (!address && child == FindWindowExW(root, nullptr, L"Edit", nullptr) &&
            !(GetWindowLongW(child, GWL_STYLE) & (ES_MULTILINE | ES_PASSWORD)))
            address = child;
        else if (!status && child == FindWindowExW(root, nullptr, STATUSCLASSNAMEW, nullptr))
            status = child;
        else
            return false;
    }
    return true;
}
// A native query frame can use the list in any view mode. Its header
// survives a switch to icons. Identify the editor's own toolbar, never
// the query, column names, result data or application class.
inline bool QueryListFrame(HWND root, DWORD tid) {
    const auto list = FindWindowExW(root, nullptr, WC_LISTVIEWW, nullptr);
    if (!list || !(GetWindowLongW(list, GWL_STYLE) & WS_TABSTOP))
        return false;
    const auto status = FindWindowExW(root, nullptr, STATUSCLASSNAMEW, nullptr);
    const auto header = FindWindowExW(list, nullptr, WC_HEADERW, nullptr);
    if (!header || GetWindowThreadProcessId(header, nullptr) != tid)
        return false;
    // A view command may destroy the status bar and create a sibling
    // preview pane. Identify the toolbar by its editor, never by Z-order.
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    HWND bar{}, preview{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const auto style = GetWindowLongW(child, GWL_STYLE);
        if (GetWindowThreadProcessId(child, nullptr) != tid || (style & (WS_CHILD | WS_CAPTION)) != WS_CHILD)
            return false;
        if (child == status || child == list)
            continue;
        if (!module || GetClassLongPtrW(child, GCLP_HMODULE) != module)
            return false;
        if (FindWindowExW(child, nullptr, WC_EDITW, nullptr)) {
            if (bar)
                return false;
            bar = child;
        } else {
            if (preview ||
                (style & (WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP)) != (WS_CLIPSIBLINGS | WS_CLIPCHILDREN))
                return false;
            preview = child;
        }
    }
    if (!bar)
        return false;
    const auto field = FindWindowExW(bar, nullptr, WC_EDITW, nullptr);
    if (!field || (GetWindowLongW(field, GWL_STYLE) &
                   (WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | ES_MULTILINE | ES_PASSWORD | ES_READONLY)) !=
                      (WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL))
        return false;
    const auto filter = FindWindowExW(bar, nullptr, WC_COMBOBOXW, nullptr);
    for (auto child = GetWindow(bar, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        if ((child != field && child != filter) || GetWindowThreadProcessId(child, nullptr) != tid)
            return false;
    return true;
}
// AtlAxWinInit registers both host classes in the embedding module.
// Before show the registrations only qualify the frame for a retry.
// Never query the hosted COM object or walk the control's descendants.
inline bool AtlAxFrame(HWND root, std::wstring_view cls, bool allowPending) {
    if (!cls.starts_with(L"ATL:") ||
        (GetWindowLongW(root, GWL_STYLE) & (WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD)) != WS_OVERLAPPEDWINDOW ||
        (GetWindowLongW(root, GWL_EXSTYLE) &
         (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_CONTEXTHELP)))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(root, &pid);
    const auto view = GetWindow(root, GW_CHILD);
    const bool local = pid == GetCurrentProcessId();
    if (!tid || (!view && !(allowPending && local && tid == GetCurrentThreadId() && !IsWindowVisible(root))))
        return false;
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    if (local) {
        WNDCLASSEXW wc{sizeof(wc)};
        for (auto name : {L"AtlAxWin140", L"AtlAxWinLic140"})
            if (!module || !GetClassInfoExW(reinterpret_cast<HINSTANCE>(module), name, &wc) || wc.style != CS_DBLCLKS ||
                reinterpret_cast<ULONG_PTR>(wc.hInstance) != module)
                return false;
    }
    if (!view)
        return true;
    wchar_t name[32]{};
    return !GetWindow(view, GW_HWNDNEXT) && GetWindowThreadProcessId(view, nullptr) == tid &&
           (GetWindowLongW(view, GWL_STYLE) & (WS_CHILD | WS_DLGFRAME)) == WS_CHILD &&
           GetClassNameW(view, name, ARRAYSIZE(name)) &&
           (!wcscmp(name, L"AtlAxWin140") || !wcscmp(name, L"AtlAxWinLic140")) &&
           (!local || (GetClassLongPtrW(view, GCLP_HMODULE) == module && GetWindowLongPtrW(view, GWLP_USERDATA)));
}

// An ATL workspace can have a command pane next to a two-way splitter.
// Check only its immediate layout. A hosted view may belong to a different
// module, and either divider can be hidden when the orientation changes.
inline bool AtlSplitWorkspace(HWND root, DWORD tid) {
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    // A thin border on an embedded pane is not a caption.
    constexpr DWORD childMask = WS_CHILD | WS_DLGFRAME;
    auto atlPane = [=](HWND child) {
        wchar_t name[64]{};
        return module && GetWindowThreadProcessId(child, nullptr) == tid &&
               GetClassLongPtrW(child, GCLP_HMODULE) == module && GetClassNameW(child, name, ARRAYSIZE(name)) &&
               std::wstring_view(name).starts_with(L"ATL:") &&
               (GetWindowLongW(child, GWL_STYLE) & childMask) == WS_CHILD;
    };
    auto a = GetWindow(root, GW_CHILD);
    auto b = a ? GetWindow(a, GW_HWNDNEXT) : nullptr;
    if (!b || GetWindow(b, GW_HWNDNEXT) || !atlPane(a) || !atlPane(b))
        return false;
    auto vertical = FindWindowExW(a, nullptr, L"VertSplitter", nullptr);
    auto split = vertical ? a : b;
    if (!vertical)
        vertical = FindWindowExW(b, nullptr, L"VertSplitter", nullptr);
    auto horizontal = FindWindowExW(split, nullptr, L"HorzSplitter", nullptr);
    if (!vertical || !horizontal || GetClassLongPtrW(vertical, GCLP_HMODULE) != module ||
        GetClassLongPtrW(horizontal, GCLP_HMODULE) != module)
        return false;
    unsigned views = 0;
    bool hasPane = false;
    for (auto child = GetWindow(split, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(child, nullptr) != tid ||
            (GetWindowLongW(child, GWL_STYLE) & childMask) != WS_CHILD)
            return false;
        if (child == vertical || child == horizontal)
            continue;
        if (++views > 2)
            return false;
        hasPane |= atlPane(child);
    }
    return views == 2 && hasPane;
}
// CSplitterWnd reuses MFC's MDI frame registration, even in a single
// document window. Identify a tree and form by the framework's pane IDs.
// The toolbar and status bar may be hidden or absent.
inline bool MfcDocumentFrame(HWND root, DWORD tid) {
    constexpr int firstPane = 0xe900;
    HWND split{}, view{}, dialogBar{};
    bool tools = false, status = false;
    auto childOfFrame = [tid](HWND child) {
        return GetWindowThreadProcessId(child, nullptr) == tid &&
               (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_DLGFRAME)) == WS_CHILD;
    };
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (!childOfFrame(child) || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const int id = GetDlgCtrlID(child);
        if (!tools && id == 0xe800 && !_wcsicmp(name, TOOLBARCLASSNAMEW))
            tools = true;
        else if (!status && id == 0xe801 && !_wcsicmp(name, STATUSCLASSNAMEW))
            status = true;
        else if (!split && id == firstPane && std::wstring_view(name).starts_with(L"AfxMDIFrame") &&
                 GetClassLongPtrW(child, GCLP_HMODULE) == GetClassLongPtrW(root, GCLP_HMODULE))
            split = child;
        else if (!view && id == firstPane && std::wstring_view(name).starts_with(L"AfxFrameOrView") &&
                 GetClassLongPtrW(child, GCLP_HMODULE) == GetClassLongPtrW(root, GCLP_HMODULE))
            view = child;
        else if (!dialogBar && !wcscmp(name, L"#32770") &&
                 !(GetWindowLongW(child, GWL_STYLE) & (WS_SYSMENU | WS_POPUP | WS_CAPTION)))
            dialogBar = child;
        else
            return false;
    }
    // In a single-view SDI frame the seek controls live in a CDialogBar,
    // outside the document. Its checkbox can be hidden or disabled.
    if (view || dialogBar) {
        if (split || !view || !dialogBar || !tools || !status || GetWindow(view, GW_CHILD))
            return false;
        const auto slider = FindWindowExW(dialogBar, nullptr, TRACKBAR_CLASSW, nullptr);
        const auto toggle = FindWindowExW(dialogBar, nullptr, WC_BUTTONW, nullptr);
        if (!slider || !toggle || (GetWindowLongW(toggle, GWL_STYLE) & BS_TYPEMASK) != BS_AUTOCHECKBOX)
            return false;
        for (auto c = GetWindow(dialogBar, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
            if ((c != slider && c != toggle) || !childOfFrame(c))
                return false;
        return true;
    }
    if (!split)
        return false;
    const auto tree = FindWindowExW(split, nullptr, WC_TREEVIEWW, nullptr);
    const auto form = FindWindowExW(split, nullptr, L"#32770", nullptr);
    if (!tree || !form || !childOfFrame(tree) || !childOfFrame(form))
        return false;
    const int left = GetDlgCtrlID(tree), right = GetDlgCtrlID(form);
    // MFC numbers columns consecutively and rows in steps of sixteen.
    if (std::min(left, right) != firstPane ||
        (std::max(left, right) != firstPane + 1 && std::max(left, right) != firstPane + 16))
        return false;
    for (auto item = GetWindow(split, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT))
        if (item != tree && item != form)
            return false;
    return true;
}
// A DirectUI report hosts its tabs and lists in separate notification
// sinks. Graphs, filters and buttons belong to the page, not the frame.
// Match the layout only. Never query report text or enumerate its rows.
inline bool DirectUIReport(HWND root, DWORD tid, bool allowPending) {
    auto onlyChild = [tid](HWND parent, PCWSTR cls) -> HWND {
        auto child = GetWindow(parent, GW_CHILD);
        if (!child || GetWindow(child, GW_HWNDNEXT) || GetWindowThreadProcessId(child, nullptr) != tid ||
            (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) != WS_CHILD ||
            (cls && child != FindWindowExW(parent, nullptr, cls, nullptr)))
            return nullptr;
        return child;
    };
    auto host = onlyChild(root, DirectUIHostWindowClass);
    if (!host)
        return false;
    auto body = onlyChild(host, DirectUIContentWindowClass);
    if (!body)
        return false;
    // The show hook rechecks the completed layout before attaching.
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    bool tabs = false, report = false;
    for (auto sink = GetWindow(body, GW_CHILD); sink; sink = GetWindow(sink, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(sink, nullptr) != tid || !GetClassNameW(sink, name, ARRAYSIZE(name)) ||
            wcscmp(name, L"CtrlNotifySink"))
            return false;
        auto view = onlyChild(sink, nullptr);
        if (!view || !GetClassNameW(view, name, ARRAYSIZE(name)))
            return false;
        if (!wcscmp(name, WC_TABCONTROLW)) {
            if (tabs)
                return false;
            tabs = true;
        } else if (!report && !wcscmp(name, WC_LISTVIEWW)) {
            auto header = FindWindowExW(view, nullptr, WC_HEADERW, nullptr);
            report = header && GetWindowThreadProcessId(header, nullptr) == tid;
        }
    }
    return tabs && report;
}
// Legacy Office command bars live in a client dock, beside a workspace
// with framed document children. There is no application HMENU to move.
inline bool CommandBarDocument(HWND child, DWORD tid) {
    constexpr DWORD doc = WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_THICKFRAME;
    return (GetWindowLongW(child, GWL_STYLE) & doc) == doc && (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) &&
           GetWindowThreadProcessId(child, nullptr) == tid;
}
inline HWND CommandBarWorkspace(HWND root, DWORD tid) {
    constexpr DWORD pane = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    auto local = [tid](HWND h) {
        return GetWindowThreadProcessId(h, nullptr) == tid &&
               (GetWindowLongW(h, GWL_STYLE) & (pane | WS_CAPTION)) == pane;
    };
    HWND dock{};
    for (auto group = GetWindow(root, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        if (!local(group))
            continue;
        HWND bar{};
        unsigned count = 0;
        while ((bar = FindWindowExW(group, bar, L"MsoCommandBar", nullptr))) {
            if (!local(bar) || FindWindowExW(bar, nullptr, L"MsoWorkPane", nullptr))
                return nullptr;
            ++count;
        }
        if (count >= 2)
            dock = group;
    }
    if (!dock)
        return nullptr;
    for (auto group = GetWindow(root, GW_CHILD); group; group = GetWindow(group, GW_HWNDNEXT)) {
        if (group == dock || !local(group) || FindWindowExW(group, nullptr, L"MsoCommandBar", nullptr))
            continue;
        for (auto child = GetWindow(group, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            if (CommandBarDocument(child, tid))
                return group;
    }
    return nullptr;
}
inline bool CommandBarFrame(HWND root, bool allowPending) {
    constexpr DWORD frame = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS;
    if ((GetWindowLongW(root, GWL_STYLE) & (frame | WS_CHILD | WS_POPUP)) != frame || GetMenu(root) ||
        GetWindow(root, GW_OWNER))
        return false;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    if (!tid)
        return false;
    if (tid == GetCurrentThreadId() && allowPending && !IsWindowVisible(root) && GetModuleHandleW(L"mso.dll"))
        return true; // recheck the complete tree at first show
    return CommandBarWorkspace(root, tid) != nullptr;
}
// A private report view can expose just its stock full-drag header.
// Accept only a normal file-drop frame with a native menu and size grip.
inline bool HeaderReportFrame(HWND root, DWORD tid, bool allowPending) {
    constexpr DWORD mask = WS_EX_APPWINDOW | WS_EX_ACCEPTFILES;
    if ((GetWindowLongW(root, GWL_EXSTYLE) & mask) != mask || GetWindow(root, GW_OWNER) ||
        !(GetWindowLongW(root, GWL_STYLE) & WS_CLIPCHILDREN) || !(GetClassLongW(root, GCL_STYLE) & CS_DBLCLKS))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    const auto status = FindWindowExW(root, nullptr, STATUSCLASSNAMEW, nullptr);
    if (!status || !(GetWindowLongW(status, GWL_STYLE) & SBARS_SIZEGRIP))
        return false;
    HWND view{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(child, nullptr) != tid ||
            (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) != WS_CHILD)
            return false;
        if (child == status)
            continue;
        if (view || !GetClassLongPtrW(root, GCLP_HMODULE) ||
            GetClassLongPtrW(child, GCLP_HMODULE) != GetClassLongPtrW(root, GCLP_HMODULE))
            return false;
        view = child;
    }
    if (!view)
        return false;
    const auto header = FindWindowExW(view, nullptr, WC_HEADERW, nullptr);
    return header && GetWindowThreadProcessId(header, nullptr) == tid && !GetWindow(header, GW_HWNDPREV) &&
           !GetWindow(header, GW_HWNDNEXT) &&
           (GetWindowLongW(header, GWL_STYLE) & (HDS_BUTTONS | HDS_FULLDRAG | HDS_HIDDEN)) ==
               (HDS_BUTTONS | HDS_FULLDRAG);
}
inline bool ReportFrame(HWND root, std::wstring_view cls, bool allowPending) {
    if ((GetWindowLongW(root, GWL_STYLE) & WS_POPUP) || !ClassicMenuStyle(root, false))
        return false;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    if (!tid)
        return false;
    if (TreeReport(root, tid) || QueryListFrame(root, tid) || HeaderReportFrame(root, tid, allowPending) ||
        DirectUIReport(root, tid, allowPending))
        return true;
    if (cls.starts_with(L"Afx:") || cls.starts_with(L"AfxFrameOrView"))
        return (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root)) || MfcDocumentFrame(root, tid);
    // ATL generates class names at registration. Resolve the layout at show.
    if (!cls.starts_with(L"ATL:"))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    const auto status = FindWindowExW(root, nullptr, L"msctls_statusbar32", nullptr);
    if (!status)
        return AtlSplitWorkspace(root, tid);
    if (GetWindowThreadProcessId(status, nullptr) != tid)
        return false;
    HWND splitter{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (child == status)
            continue;
        wchar_t name[64]{};
        if (splitter || GetWindowThreadProcessId(child, nullptr) != tid ||
            !GetClassNameW(child, name, ARRAYSIZE(name)) || !std::wstring_view(name).starts_with(L"ATL:") ||
            GetClassLongPtrW(child, GCLP_HMODULE) != GetClassLongPtrW(root, GCLP_HMODULE))
            return false;
        splitter = child;
    }
    if (!splitter)
        return false;
    unsigned pages = 0;
    for (auto page = GetWindow(splitter, GW_CHILD); page; page = GetWindow(page, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (++pages > 2 || GetWindowThreadProcessId(page, nullptr) != tid ||
            !GetClassNameW(page, name, ARRAYSIZE(name)) || wcscmp(name, L"#32770") ||
            (GetWindowLongW(page, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) != WS_CHILD)
            return false;
        auto list = FindWindowExW(page, nullptr, L"SysListView32", nullptr);
        if (!list || GetWindowThreadProcessId(list, nullptr) != tid || GetWindow(page, GW_CHILD) != list ||
            GetWindow(list, GW_HWNDNEXT))
            return false;
    }
    return pages != 0;
}
inline bool DialogControls(HWND h, DWORD tid, bool dataForm) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    if (style & DS_CONTROL)
        return false;
    const bool sizingForm = dataForm && (style & WS_THICKFRAME);
    bool edit = false, listBox = false;
    bool dateOrSpin = false, trackbar = false;
    bool content = false, action = false;
    bool accept = false, cancel = false, list = false;
    bool choice = dataForm && (style & (WS_POPUP | WS_MINIMIZEBOX)) == WS_POPUP;
    bool combo = false, rich = false, status = false, scroll = false, grid = false;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Edit"))
            edit = content = true;
        else if (!_wcsicmp(name, L"SysTreeView32") || !_wcsicmp(name, L"SysListView32"))
            content = true;
        else if (!_wcsicmp(name, L"ComboBox"))
            combo = true;
        else if (!_wcsicmp(name, L"Button")) {
            const auto type = GetWindowLongW(child, GWL_STYLE) & BS_TYPEMASK;
            if (type == BS_OWNERDRAW)
                return false;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
                action = true;
                if (choice) {
                    const int id = GetDlgCtrlID(child);
                    accept |= id == IDOK;
                    cancel |= id == IDCANCEL;
                }
            } else
                choice = false;
        } else if (!_wcsicmp(name, L"ListBox")) {
            listBox = true;
            // A single native selection list can be the entire data area.
            // It needs both dialog commands, unlike an incidental list.
            if (choice) {
                constexpr DWORD required = WS_TABSTOP | LBS_NOTIFY;
                constexpr DWORD excluded = LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_NODATA | LBS_NOSEL;
                choice = !list && (GetWindowLongW(child, GWL_STYLE) & (required | excluded)) == required;
                list = true;
            }
        } else if (!_wcsicmp(name, L"Static")) {
            if (choice && (GetWindowLongW(child, GWL_STYLE) & SS_TYPEMASK) == SS_OWNERDRAW)
                choice = false;
        } else if (!_wcsicmp(name, L"msctls_progress32"))
            choice = false;
        else if (!_wcsicmp(name, L"RichEdit20A") || !_wcsicmp(name, L"RichEdit20W") ||
                 !_wcsicmp(name, L"RICHEDIT50W")) {
            // Rich Edit owns its text, selection, scrolling and notifications.
            // Three-command dialogs can also present a standalone report.
            if (sizingForm)
                return false;
            constexpr DWORD body = WS_CHILD | ES_MULTILINE;
            if (!dataForm && (GetWindowLongW(child, GWL_STYLE) & (body | WS_CAPTION)) != body)
                return false;
            rich = true;
        } else if (!dataForm || sizingForm)
            return false;
        else if (!_wcsicmp(name, DATETIMEPICK_CLASSW) || !_wcsicmp(name, UPDOWN_CLASSW)) {
            dateOrSpin = true;
            choice = false;
        } else if (!_wcsicmp(name, TRACKBAR_CLASSW)) {
            trackbar = true;
            choice = false;
        } else if (!_wcsicmp(name, L"Hyperlink") || !_wcsicmp(name, WC_LINK))
            choice = false;
        else if (!_wcsicmp(name, STATUSCLASSNAMEW))
            status = true;
        else if (!_wcsicmp(name, L"ScrollBar") && (GetWindowLongW(child, GWL_STYLE) & SBS_VERT))
            scroll = true;
        else {
            // A palette can supply one keyboard-focusable grid of its own.
            // Require a leaf registered by the dialog's module, alongside
            // the standard editor, selector, vertical scroll and status bar.
            const auto module = GetClassLongPtrW(child, GCLP_HMODULE);
            constexpr DWORD mask = WS_CHILD | WS_TABSTOP | WS_CAPTION | WS_POPUP;
            if (grid || !module || module != ULONG_PTR(GetWindowLongPtrW(h, GWLP_HINSTANCE)) ||
                (GetWindowLongW(child, GWL_STYLE) & mask) != (WS_CHILD | WS_TABSTOP) || GetWindow(child, GW_CHILD))
                return false;
            grid = true;
        }
    }
    // A resizable filter form has list boxes, editors and a selector.
    if (sizingForm)
        return edit && listBox && combo && action;
    // Fixed settings dialogs pair date/time and spin fields with editors.
    // Sliders can instead accompany a selector. Leave their nested controls
    // (calendar, buddy edit, tooltip) to the common controls library.
    if (dateOrSpin || trackbar)
        return (style & (WS_POPUP | DS_SETFONT)) == (WS_POPUP | DS_SETFONT) && !grid && !scroll && !status && action &&
               (edit || (!dateOrSpin && combo));
    if (grid || scroll || status)
        return grid && rich && combo && scroll && status && action;
    if (choice && list && accept && cancel)
        return true;
    return (content || combo || rich) && (action || (!dataForm && !(style & WS_POPUP)));
}
// Some templates create their controls after the first show. Preselection
// can run before USER32 installs the local dialog procedure.
inline bool DynamicBodyDialog(HWND h, Role role, bool allowPending) {
    constexpr DWORD common = WS_CAPTION | WS_SYSMENU | DS_SHELLFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    const DWORD style = DWORD(GetWindowLongW(h, GWL_STYLE)) & ~transient;
    if (role == Role::PageWizard) {
        // A centered, minimizable shell can be empty until its first show.
        // Actual wizard templates already contain their navigation controls.
        constexpr DWORD shell = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT | DS_CENTER;
        if (style != shell || GetWindow(h, GW_CHILD))
            return false;
    } else if (role == Role::Dialog) {
        constexpr DWORD standard = common | DS_MODALFRAME;
        constexpr DWORD basic = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
        constexpr DWORD centered = basic | WS_POPUP | DS_CENTER;
        const bool insetHelp = style == (basic | WS_POPUP | DS_MODALFRAME) &&
                               (GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_CLIENTEDGE | WS_EX_CONTEXTHELP)) ==
                                   (WS_EX_CLIENTEDGE | WS_EX_CONTEXTHELP);
        const bool modal =
            insetHelp || style == standard || style == (standard | WS_POPUP) ||
            style == (standard | WS_POPUP | WS_MINIMIZEBOX) || style == (standard | WS_POPUP | DS_CENTER) ||
            style == (standard | WS_POPUP | WS_MINIMIZEBOX | DS_CENTER | DS_SETFOREGROUND) ||
            style == (standard | WS_POPUP | WS_MINIMIZEBOX | DS_CENTER | DS_NOIDLEMSG) ||
            style == (basic | WS_POPUP | DS_MODALFRAME | DS_SETFOREGROUND) || style == (centered | DS_MODALFRAME) ||
            style == (centered | DS_MODALFRAME | DS_SETFOREGROUND);
        const bool sizing = style == (basic | WS_THICKFRAME) || style == (common | WS_POPUP | WS_THICKFRAME) ||
                            // Uncentered modal shells retain the sizing frame. Some
                            // modeless viewers offer maximize and restore, but no minimize.
                            style == (common | WS_POPUP | WS_THICKFRAME | DS_MODALFRAME) ||
                            style == (basic | WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX) ||
                            style == (basic | WS_THICKFRAME | WS_MAXIMIZEBOX | DS_CENTER) ||
                            style == (centered | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX) ||
                            style == (centered | WS_THICKFRAME | DS_MODALFRAME) ||
                            style == (centered | WS_THICKFRAME | DS_MODALFRAME | DS_NOFAILCREATE);
        if (!modal && !sizing)
            return false;
    } else if (role != Role::None || style != (common | WS_POPUP | WS_MINIMIZEBOX) ||
               GetClassLongW(h, GCL_CBWNDEXTRA) != DLGWINDOWEXTRA)
        return false;
    if (GetMenu(h))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    if (!tid)
        return false;
    // A template can add its action during WM_INITDIALOG or after showing.
    // The dialog manager still owns the caption in either order.
    if (auto action = GetWindow(h, GW_CHILD)) {
        if (GetWindow(action, GW_HWNDNEXT) || GetWindow(action, GW_CHILD) ||
            GetWindowThreadProcessId(action, nullptr) != tid || FindWindowExW(h, nullptr, L"Button", nullptr) != action)
            return false;
        const auto kind = GetWindowLongW(action, GWL_STYLE) & BS_TYPEMASK;
        if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON)
            return false;
    }
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    // Resizable shells may have a plain sizing border or a modal edge.
    const DWORD frame = WS_EX_CONTROLPARENT | ((style & DS_MODALFRAME) ? WS_EX_DLGMODALFRAME : 0);
    if ((GetWindowLongW(h, GWL_EXSTYLE) & frame) != frame)
        return false;
    if (pid != GetCurrentProcessId())
        return allowPending;
    return GetWindowLongPtrW(h, DWLP_DLGPROC) != 0;
}

// MFC can create an owned wizard page as a CWnd rather than a dialog.
// Its borderless owner carries no caption. The page owns a standard
// close-only nonclient frame and keeps all navigation in its client.
inline bool MfcOwnedPage(HWND root, std::wstring_view cls, bool allowPending) {
    constexpr DWORD mask =
        WS_POPUP | WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    constexpr DWORD edges = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    if (!cls.starts_with(L"Afx:") || (GetWindowLongW(root, GWL_STYLE) & mask) != (WS_POPUP | WS_CAPTION | WS_SYSMENU) ||
        (GetWindowLongW(root, GWL_EXSTYLE) & edges) != edges || GetMenu(root))
        return false;
    auto owner = GetWindow(root, GW_OWNER);
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    wchar_t name[128]{};
    if (!owner || !tid || GetWindowThreadProcessId(owner, nullptr) != tid ||
        (GetWindowLongW(owner, GWL_STYLE) & mask) != WS_POPUP || !GetClassNameW(owner, name, ARRAYSIZE(name)) ||
        !std::wstring_view(name).starts_with(L"Afx:") ||
        GetClassLongPtrW(owner, GCLP_HMODULE) != GetClassLongPtrW(root, GCLP_HMODULE))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    bool content = false;
    unsigned actions = 0;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const auto style = GetWindowLongW(child, GWL_STYLE);
        if (!_wcsicmp(name, L"Button")) {
            if ((style & BS_TYPEMASK) != BS_OWNERDRAW)
                return false;
            if (style & WS_TABSTOP)
                ++actions;
        } else if (!_wcsicmp(name, L"Edit") || !_wcsicmp(name, L"Static") || !_wcsicmp(name, L"ComboBox") ||
                   !_wcsicmp(name, L"ListBox") || !_wcsicmp(name, PROGRESS_CLASSW))
            content = true;
        else
            return false;
    }
    return content && actions >= 2;
}

// A modeless main dialog can register its own class instead of #32770.
// The dialog manager populates DWLP_DLGPROC and the child controls after
// class creation. Only the local show hook can confirm the procedure.
// Registered dialog panels can group fields in repeated child dialogs.
// A separate owner-drawn help action is client content, even if its
// appearance resembles a caption button. Leave its focus and handler alone.
inline bool TiledDialogBody(HWND root, DWORD tid) {
    ATOM kind{};
    unsigned tiles = 0, tools = 0;
    for (auto item = GetWindow(root, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(item, nullptr) != tid)
            return false;
        const DWORD style = GetWindowLongW(item, GWL_STYLE);
        if ((style & (WS_CHILD | WS_CAPTION | WS_POPUP | WS_SYSMENU)) != WS_CHILD)
            return false;
        if (!GetWindow(item, GW_CHILD)) {
            if (!(style & WS_TABSTOP) || (style & BS_TYPEMASK) != BS_OWNERDRAW || ++tools > 1)
                return false;
            continue;
        }
        const auto atom = GetClassWord(item, GCW_ATOM);
        if (!atom || (kind && atom != kind) || !(style & DS_SETFONT) ||
            !(GetWindowLongW(item, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
            return false;
        bool field = false;
        for (auto child = GetWindow(item, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            wchar_t cls[128]{};
            if (GetWindowThreadProcessId(child, nullptr) != tid ||
                (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) != WS_CHILD ||
                !GetClassNameW(child, cls, ARRAYSIZE(cls)))
                return false;
            if (!_wcsicmp(cls, L"Button") || !_wcsicmp(cls, L"ComboBox") || !_wcsicmp(cls, TRACKBAR_CLASSW))
                field = true;
        }
        if (!field)
            return false;
        kind = atom;
        ++tiles;
    }
    return tiles >= 2 && tools == 1;
}

// A registered connection form has one non-interactive picture leaf,
// two read-only status fields and a group of ordinary dialog commands.
// Identify the template through its class registration and children;
// do not read any edit text or depend on the name of the provider.
inline bool RegisteredStatusBody(HWND root, DWORD tid) {
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    unsigned pictures{}, outputs{}, fields{}, selectors{}, groups{}, actions{};
    bool accept{}, cancel{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if ((f & (WS_CAPTION | WS_CHILD)) != WS_CHILD || GetWindowThreadProcessId(c, nullptr) != tid ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_COMBOBOXW) && (f & 3) == CBS_DROPDOWNLIST)
            ++selectors;
        else if (GetWindow(c, GW_CHILD))
            return false;
        else if (!_wcsicmp(name, WC_EDITW)) {
            if (f & ES_READONLY)
                ++outputs;
            else
                ++fields;
        } else if (!_wcsicmp(name, WC_STATICW)) {
            if ((f & SS_TYPEMASK) > SS_ICON || (f & SS_NOTIFY))
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = f & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else if (type == BS_GROUPBOX)
                ++groups;
            else if (type != BS_AUTOCHECKBOX && type != BS_AUTORADIOBUTTON)
                return false;
        } else if (module && GetClassLongPtrW(c, GCLP_HMODULE) == module &&
                   (f & (WS_TABSTOP | SS_NOTIFY | SS_TYPEMASK | SS_CENTERIMAGE)) == (SS_BITMAP | SS_CENTERIMAGE))
            ++pictures;
        else
            return false;
    }
    return pictures == 1 && groups == 1 && outputs == 2 && fields <= 3 && selectors <= 1 && actions == 3 && accept &&
           cancel;
}
inline bool RegisteredDataDialog(HWND h, bool allowPending, bool menuForm = false) {
    constexpr DWORD mask = WS_OVERLAPPEDWINDOW | WS_CHILD | WS_POPUP | DS_CONTROL | DS_SETFONT | DS_MODALFRAME;
    constexpr DWORD fixed = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT;
    const bool tiles = !menuForm && (GetWindowLongW(h, GWL_STYLE) & mask) == fixed;
    constexpr DWORD panel = fixed | WS_POPUP | DS_MODALFRAME;
    const bool status = !menuForm && (GetWindowLongW(h, GWL_STYLE) & mask) == panel;
    const auto expected = status ? panel : (menuForm || tiles) ? fixed : WS_OVERLAPPEDWINDOW | DS_SETFONT;
    const auto owner = GetWindow(h, GW_OWNER);
    if ((GetWindowLongW(h, GWL_STYLE) & mask) != expected || GetClassLongW(h, GCL_CBWNDEXTRA) != DLGWINDOWEXTRA ||
        (!menuForm && GetMenu(h)) ||
        (owner && (!status || GetWindowThreadProcessId(h, nullptr) != GetWindowThreadProcessId(owner, nullptr))))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    if (!tid)
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC)))
        return false;
    if (status)
        return RegisteredStatusBody(h, tid);
    if (tiles)
        return TiledDialogBody(h, tid);
    // A fixed keypad dialog can install its business menu in WM_INITDIALOG.
    // Confirm the editable dropdown and both kinds of client buttons at show.
    if (menuForm && !GetMenu(h))
        return false;
    bool action = false, field = false, multiline = false;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"ComboBox")) {
            if (menuForm && (field || (GetWindowLongW(child, GWL_STYLE) & 3) != CBS_DROPDOWN ||
                             !FindWindowExW(child, nullptr, L"Edit", nullptr)))
                return false;
            field = true;
        } else if (!_wcsicmp(name, L"Button")) {
            const auto style = GetWindowLongW(child, GWL_STYLE);
            const auto type = style & BS_TYPEMASK;
            if (type == BS_OWNERDRAW)
                return false;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
                if (menuForm && (style & BS_MULTILINE))
                    multiline = true;
                else
                    action = true;
            } else if (menuForm && type != BS_GROUPBOX)
                return false;
        } else if (_wcsicmp(name, L"Static"))
            return false;
    }
    return action && field && (!menuForm || multiline);
}

// MFC IDD_AFXBARRES_KEYMAP has a sizing border, no modal frame and
// owner-drawn Copy/Print commands. They belong to the client, not the title.
inline bool KeyMapDialog(HWND h, bool allowPending) {
    constexpr DWORD required = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    constexpr DWORD excluded = WS_CHILD | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | DS_CONTROL | DS_MODALFRAME;
    const auto owner = GetWindow(h, GW_OWNER);
    if ((GetWindowLongW(h, GWL_STYLE) & (required | excluded)) != required || !owner || GetMenu(h) ||
        !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(h, &pid);
    if (!thread || GetWindowThreadProcessId(owner, nullptr) != thread)
        return false;
    if (allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC))
        return false;
    auto matches = [&](int id, const wchar_t *type, DWORD mask, DWORD expected) {
        const auto child = GetDlgItem(h, id);
        wchar_t name[32]{};
        return child && GetParent(child) == h && GetWindowThreadProcessId(child, nullptr) == thread &&
               GetClassNameW(child, name, ARRAYSIZE(name)) && !_wcsicmp(name, type) &&
               (GetWindowLongW(child, GWL_STYLE) & mask) == expected;
    };
    return matches(16992, L"SysListView32", LVS_TYPEMASK, LVS_REPORT) &&
           matches(16601, L"ComboBox", 3, CBS_DROPDOWNLIST) && matches(16642, L"ComboBox", 3, CBS_DROPDOWNLIST) &&
           matches(16990, L"Button", BS_TYPEMASK, BS_OWNERDRAW) &&
           matches(16991, L"Button", BS_TYPEMASK, BS_OWNERDRAW) && matches(16526, L"Static", SS_TYPEMASK, SS_ICON);
}
// Data forms can be overlapped main windows or fixed popup templates
// without DS_MODALFRAME (including WTL memory templates). Let the dialog
// manager finish creating the controls before committing to a title.
// Resizable display dialogs can have just a framed output area and
// a default OK button. Neither control is a caption command.
inline bool DisplayDialogBody(HWND h, DWORD tid) {
    bool frame = false, ok = false;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || GetWindow(child, GW_CHILD) ||
            !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (!frame && !_wcsicmp(name, L"Static") && (style & SS_TYPEMASK) >= SS_BLACKFRAME &&
            (style & SS_TYPEMASK) <= SS_WHITEFRAME)
            frame = true;
        else if (!ok && !_wcsicmp(name, L"Button") && GetDlgCtrlID(child) == IDOK &&
                 (style & (WS_TABSTOP | BS_TYPEMASK)) == (WS_TABSTOP | BS_DEFPUSHBUTTON))
            ok = true;
        else
            return false;
    }
    return frame && ok;
}
// A resizable control panel can group a master slider and toolbars
// alongside a scrolling host for a variable number of child dialogs.
// Only inspect the two navigation containers, not the changing page set.
inline bool SliderPanelBody(HWND root, DWORD tid) {
    unsigned sliders = 0, bars = 0, labels = 0;
    HWND pages{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, TRACKBAR_CLASSW))
            ++sliders;
        else if (!_wcsicmp(name, TOOLBARCLASSNAMEW))
            ++bars;
        else if (!_wcsicmp(name, L"Static"))
            ++labels;
        // Decorative leaves can also have WS_EX_CONTROLPARENT.
        else if (GetWindow(child, GW_CHILD) && (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT)) {
            if (pages)
                return false;
            pages = child;
        } else if (GetWindow(child, GW_CHILD) || !_wcsicmp(name, L"Button"))
            return false;
    }
    if (sliders != 1 || bars < 2 || !labels || !pages)
        return false;
    const auto strip = GetWindow(pages, GW_CHILD);
    return strip && !GetWindow(strip, GW_HWNDNEXT) && GetWindowThreadProcessId(strip, nullptr) == tid &&
           (GetWindowLongW(strip, GWL_EXSTYLE) & WS_EX_CONTROLPARENT);
}
// Small utility dialogs use the native small caption. Only inspect styles,
// never field contents. Each phase owns its own body and one close slot.
// Single-selection native lists with one client action. Owner drawing
// belongs to list items only. Keep the original list, editor and button
// untouched, and never infer a caption action from the button identifier.
inline bool ListActionBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    const auto ex = GetWindowLongW(h, GWL_EXSTYLE);
    const bool tool = (ex & WS_EX_TOOLWINDOW) != 0;
    const bool editList = (style & WS_CLIPCHILDREN) != 0;
    if (tool) {
        if ((style & ~(transient | DS_FIXEDSYS)) != (frame | DS_MODALFRAME) || !(ex & WS_EX_DLGMODALFRAME))
            return false;
    } else if ((style & ~(transient | WS_CLIPCHILDREN)) != (frame | WS_THICKFRAME))
        return false;
    bool list = false, action = false, edit = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            (flags & (WS_CHILD | WS_TABSTOP | WS_DLGFRAME)) != (WS_CHILD | WS_TABSTOP) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!list && !_wcsicmp(name, WC_LISTBOXW)) {
            constexpr DWORD mask = LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_HASSTRINGS |
                                   LBS_NODATA | LBS_NOSEL | LBS_MULTIPLESEL | LBS_EXTENDEDSEL;
            const DWORD draw = tool       ? LBS_OWNERDRAWVARIABLE | LBS_HASSTRINGS
                               : editList ? LBS_OWNERDRAWFIXED | LBS_HASSTRINGS
                                          : 0;
            if ((flags & mask) != (LBS_NOTIFY | draw))
                return false;
            list = true;
        } else if (!action && !_wcsicmp(name, WC_BUTTONW)) {
            if ((flags & BS_TYPEMASK) != DWORD(editList ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON))
                return false;
            action = true;
        } else if (!edit && editList && !_wcsicmp(name, WC_EDITW) &&
                   !(flags & (ES_MULTILINE | ES_PASSWORD | ES_READONLY)))
            edit = true;
        else
            return false;
    }
    return list && action && edit == editList;
}
inline bool PropertyEditorBody(HWND h, DWORD frame, bool allowPending, bool retired = false);

inline bool UtilityDialogBody(HWND h, DWORD tid, DWORD style, bool retired = false) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_CENTER | DS_FIXEDSYS;
    const bool tool = (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0;
    // Reuse the admission check after the native buttons have been retired.
    if (tool && (style & DS_CENTERMOUSE)) {
        constexpr DWORD ignored = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | WS_MINIMIZE | WS_MAXIMIZE;
        return PropertyEditorBody(h, style & ~ignored, false, retired);
    }
    if ((style & ~(transient | (tool ? DS_MODALFRAME : 0))) != frame)
        return false;
    if (tool && FindWindowExW(h, nullptr, WC_LISTBOXW, nullptr))
        return ListActionBody(h, tid, style);
    // A property tool can start with only the common-controls tab host.
    // Its tabs and page contents are populated independently of the caption.
    if (tool && (style & DS_MODALFRAME)) {
        const auto tabs = FindWindowExW(h, nullptr, WC_TABCONTROLW, nullptr);
        if (tabs) {
            constexpr DWORD mask =
                WS_CHILD | WS_TABSTOP | WS_POPUP | WS_CAPTION | TCS_OWNERDRAWFIXED | TCS_BUTTONS | TCS_VERTICAL;
            return GetWindow(h, GW_CHILD) == tabs && !GetWindow(tabs, GW_HWNDNEXT) &&
                   GetWindowThreadProcessId(tabs, nullptr) == tid &&
                   (GetWindowLongW(tabs, GWL_STYLE) & mask) == (WS_CHILD | WS_TABSTOP);
        }
    }
    unsigned labels = 0, actions = 0, checks = 0, text = 0, masked = 0;
    bool bar = false, icon = false, line = false, link = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (!bar && !_wcsicmp(name, PROGRESS_CLASSW))
            bar = true;
        else if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY)) {
            const auto type = flags & SS_TYPEMASK;
            if (type <= SS_RIGHT)
                ++labels;
            else if (!icon && type == SS_ICON)
                icon = true;
            else if (!line && type == SS_ETCHEDHORZ)
                line = true;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = flags & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON)
                ++actions;
            else if (type == BS_AUTOCHECKBOX)
                ++checks;
            else
                return false;
        } else if (tool && !_wcsicmp(name, WC_EDITW) && !(flags & ES_MULTILINE)) {
            if (flags & ES_PASSWORD)
                ++masked;
            else
                ++text;
        } else if (tool && !link && !_wcsicmp(name, WC_LINK))
            link = true;
        else
            return false;
    }
    if (bar)
        return labels == 1 && actions == 1 && !checks && !text && !masked && !icon && !line && !link;
    return tool && icon && line && link && text == 1 && masked == 1 && checks <= 1 && actions == 2 + checks &&
           labels == 4 + checks;
}
// Native transfer dialogs keep cancellation in the client. Their companion
// captionless templates must not acquire a title row.
inline bool ProgressDialogBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SHELLFONT;
    constexpr DWORD ignored = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_CENTER;
    const bool minimize = (style & WS_MINIMIZEBOX) != 0;
    const DWORD transient = minimize ? WS_MINIMIZE | WS_MINIMIZEBOX | DS_SETFOREGROUND : 0;
    const bool status = (style & ~(ignored | WS_MINIMIZE)) == (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT |
                                                               DS_MODALFRAME | DS_SETFOREGROUND) &&
                        (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    if (!status && (style & ~(ignored | transient)) != frame)
        return false;
    bool animation = false, progress = false, cancel = false, separator = false, link = false;
    unsigned labels = 0, actions = 0, defaults = 0;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (!animation && !_wcsicmp(name, ANIMATE_CLASSW))
            animation = true;
        else if (!progress && !_wcsicmp(name, PROGRESS_CLASSW))
            progress = true;
        else if (!_wcsicmp(name, L"Static") && !(flags & SS_NOTIFY)) {
            const auto type = flags & SS_TYPEMASK;
            if (type <= SS_RIGHT)
                ++labels;
            else if (minimize && !separator && type == SS_ETCHEDHORZ)
                separator = true;
            else
                return false;
        } else if (!_wcsicmp(name, L"Button") && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            defaults += (flags & BS_TYPEMASK) == BS_DEFPUSHBUTTON;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else if (minimize && !link && !_wcsicmp(name, WC_LINK) && (flags & WS_TABSTOP))
            link = true;
        else
            return false;
    }
    if (!progress)
        return false;
    if (status)
        return animation && !separator && !link && labels && actions == 1;
    if (animation)
        return !separator && !link && cancel && actions == 1 && labels == (minimize ? 3u : 1u);
    // The separated action strip has either one command or three and a help link.
    return minimize && separator && labels == 2 && defaults <= 1 && actions == (link ? 3u : 1u);
}
// A fixed report viewer can rely entirely on the caption for dismissal.
// Its column header and selection belong to the list, never to the title.
inline bool SingleReportBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_FIXEDSYS | DS_3DLOOK | DS_CENTER;
    if ((style & ~transient) != frame)
        return false;
    // A descriptive label can appear before or after the report. Do not
    // accept links, clickable statics, owner drawing or child title hosts.
    const auto list = FindWindowExW(h, nullptr, WC_LISTVIEWW, nullptr);
    const auto label = FindWindowExW(h, nullptr, WC_STATICW, nullptr);
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (c == list)
            continue;
        constexpr DWORD mask = WS_CHILD | WS_VISIBLE | WS_TABSTOP | SS_TYPEMASK | SS_NOTIFY;
        if (c != label || GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            (GetWindowLongW(c, GWL_STYLE) & mask) != (WS_CHILD | WS_VISIBLE | SS_LEFT))
            return false;
    }
    constexpr DWORD required = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT;
    constexpr DWORD mask = required | LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA | LVS_NOCOLUMNHEADER;
    wchar_t name[32]{};
    if (!list || GetWindowThreadProcessId(list, nullptr) != tid ||
        (GetWindowLongW(list, GWL_STYLE) & mask) != required || !GetClassNameW(list, name, ARRAYSIZE(name)) ||
        _wcsicmp(name, WC_LISTVIEWW))
        return false;
    const auto header = FindWindowExW(list, nullptr, WC_HEADERW, nullptr);
    return header && GetWindowThreadProcessId(header, nullptr) == tid;
}
// Non-modal shell-font notices can have no input controls at all.
// A noninteractive owner-drawn illustration is allowed only beside OK and Cancel.
inline bool NoticeBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SHELLFONT;
    constexpr DWORD ignored = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_CENTER;
    const DWORD shape = style & ~ignored;
    const bool about = shape == (WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT);
    const bool cancelOnly = shape == (frame & ~DS_FIXEDSYS);
    const bool confirmation = shape == (frame | DS_SETFOREGROUND);
    const bool picture = shape == (frame | DS_NOFAILCREATE);
    if (shape != frame && !about && !cancelOnly && !confirmation && !picture)
        return false;
    unsigned dividers{}, borders{}, choices{};
    unsigned links = 0, plainOK = 0, commands = 0, defaults = 0;
    unsigned labels = 0, icons = 0, accepts = 0, illustrations = 0, cancels = 0;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) || !(flags & WS_VISIBLE) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Static") && !(flags & (SS_NOTIFY | WS_TABSTOP))) {
            const auto type = flags & SS_TYPEMASK;
            if (type == SS_ICON)
                ++icons;
            else if (type == SS_OWNERDRAW && confirmation)
                ++illustrations;
            else if (type == SS_BITMAP && picture)
                ++illustrations;
            else if (type == SS_BLACKFRAME && picture)
                ++borders;
            else if (type == SS_ETCHEDHORZ && picture)
                ++dividers;
            else if (type <= SS_RIGHT)
                ++labels;
            else
                return false;
        } else if (!_wcsicmp(name, WC_LINK) && (flags & WS_TABSTOP))
            ++links;
        else if (!_wcsicmp(name, L"Button") && (flags & WS_TABSTOP) &&
                 ((flags & BS_TYPEMASK) == BS_COMMANDLINK || (flags & BS_TYPEMASK) == BS_DEFCOMMANDLINK)) {
            ++commands;
            if ((flags & BS_TYPEMASK) == BS_DEFCOMMANDLINK)
                ++defaults;
        } else if (!_wcsicmp(name, L"Button") && GetDlgCtrlID(c) == IDOK && (flags & BS_TYPEMASK) == BS_PUSHBUTTON)
            ++plainOK;
        else if (!_wcsicmp(name, L"Button") && GetDlgCtrlID(c) == IDOK && (flags & BS_TYPEMASK) == BS_DEFPUSHBUTTON)
            ++accepts;
        else if (!_wcsicmp(name, L"Button") && GetDlgCtrlID(c) == IDCANCEL &&
                 (flags & BS_TYPEMASK) == DWORD(cancelOnly ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON))
            ++cancels;
        else if (picture && !_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) &&
                 (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            ++choices;
        else
            return false;
    }
    if (picture)
        return !commands && !links && icons == 2 && illustrations == 1 && borders == 1 && dividers == 2 &&
               labels == 3 && cancels == 1 && choices + accepts + plainOK == 3;
    // Command-link choices are body actions, even when focus changes the default button.
    if (commands)
        return shape == frame && !icons && !accepts && !plainOK && !cancels && defaults <= 1 &&
               ((commands == 2 && !labels && !links) || (commands == 3 && labels == 1 && links == 1));
    // Keep the original keyboard link in the body, including when OK loses default status.
    if (links || plainOK)
        return shape == frame && links == 1 && icons == 1 && labels == 1 && accepts + plainOK == 1 && !cancels;
    if (confirmation)
        return labels == 1 && !icons && illustrations == 1 && accepts == 1 && cancels == 1;
    if (cancelOnly)
        return labels == 1 && !icons && !accepts && cancels == 1;
    if (cancels || (about && !icons))
        return false;
    return labels == 2 && icons == accepts && icons <= 1;
}
// WIA common dialogs can start with the preview hidden behind the list.
// The text, preview, radio group and Apply/Cancel are all client controls.
inline bool ImagingDialogBody(HWND h, DWORD tid, bool resizable) {
    unsigned previews = 0, texts = 0, lists = 0, radios = 0, combos = 0;
    unsigned defaults = 0, cancels = 0, actions = 0;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (!_wcsicmp(name, L"WiaPreviewControlFrame"))
            ++previews;
        else if (!_wcsicmp(name, L"WiaTextControl") && (style & WS_TABSTOP))
            ++texts;
        else if (!_wcsicmp(name, WC_LISTVIEWW))
            ++lists;
        else if (!_wcsicmp(name, L"ComboBox"))
            ++combos;
        else if (!_wcsicmp(name, L"Button")) {
            const auto type = style & BS_TYPEMASK;
            if (type == BS_AUTORADIOBUTTON)
                ++radios;
            else if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
                if (GetDlgCtrlID(child) == IDCANCEL)
                    ++cancels;
                else
                    ++actions;
                if (type == BS_DEFPUSHBUTTON)
                    ++defaults;
            } else
                return false;
        } else if (_wcsicmp(name, L"Static") || (style & SS_TYPEMASK) == SS_OWNERDRAW)
            return false;
    }
    if (texts != 1 || previews != unsigned(resizable) || cancels != 1 || defaults != 1)
        return false;
    if (lists)
        return resizable && lists == 1 && !radios && !combos && actions == 1;
    return radios == 4 && (resizable ? actions == 2 && (!combos || combos == 2) : actions == 1 && !combos);
}
// Paired report lists with native filter fields and an options group.
// Button counts and enabled states may vary with the current selection.
inline bool DualReportBody(HWND h, DWORD tid) {
    unsigned lists = 0, fields = 0;
    bool accept = false, cancel = false, option = false, action = false;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(child, nullptr) != tid || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (!_wcsicmp(name, WC_LISTVIEWW) && (style & LVS_TYPEMASK) == LVS_REPORT)
            ++lists;
        else if (!_wcsicmp(name, L"Edit") && !(style & ES_MULTILINE))
            ++fields;
        else if (!_wcsicmp(name, L"Button")) {
            const auto type = style & BS_TYPEMASK;
            if (type == BS_AUTOCHECKBOX)
                option = true;
            else if (type <= BS_DEFPUSHBUTTON) {
                if (GetDlgCtrlID(child) == IDOK)
                    accept = true;
                else if (GetDlgCtrlID(child) == IDCANCEL)
                    cancel = true;
                else
                    action = true;
            } else if (type != BS_GROUPBOX)
                return false;
        } else if (_wcsicmp(name, L"Static") || (style & SS_TYPEMASK) == SS_OWNERDRAW)
            return false;
    }
    return lists == 2 && fields == 2 && accept && cancel && option && action;
}
// Maximize-only dialogs retain the original close and maximize capabilities.
// Resizable modal editors with a system size grip and no minimize
// command. The report organizer and the scrollable criteria page share
// the same outer frame. All body controls stay in their original parent.
inline bool ModalEditorBody(HWND root, DWORD tid) {
    HWND list{}, page{}, grip{};
    bool ok{}, cancel{};
    unsigned actions{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[48]{};
        const DWORD style = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (style & (WS_CHILD | WS_CAPTION)) != WS_CHILD ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_BUTTONW) && (style & WS_TABSTOP) && (style & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            ok |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else if (!grip && !_wcsicmp(name, WC_SCROLLBARW) && (style & SBS_SIZEGRIP))
            grip = c;
        else if (!list && !_wcsicmp(name, WC_LISTBOXW) &&
                 (style & (WS_TABSTOP | LBS_NOTIFY | LBS_NODATA | LBS_NOSEL | LBS_OWNERDRAWFIXED |
                           LBS_OWNERDRAWVARIABLE)) == (WS_TABSTOP | LBS_NOTIFY))
            list = c;
        else if (!page && !wcscmp(name, L"#32770") &&
                 (style & (DS_CONTROL | WS_VSCROLL)) == (DS_CONTROL | WS_VSCROLL) &&
                 (GetWindowLongW(c, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
            page = c;
        else
            return false;
    }
    if (!grip || !ok || !cancel)
        return false;
    if (list)
        return !page && actions >= 3;
    if (!page || actions != 2)
        return false;
    // No enumeration of the field values or date ranges.
    for (auto type : {L"Edit", L"Button", L"ComboBox", L"SysDateTimePick32"}) {
        auto field = FindWindowExW(page, nullptr, type, nullptr);
        if (!field || GetWindowThreadProcessId(field, nullptr) != tid ||
            !(GetWindowLongW(field, GWL_STYLE) & WS_TABSTOP))
            return false;
    }
    return true;
}
inline bool MaximizeOnlyForm(HWND h, DWORD style, bool allowPending) {
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | WS_MAXIMIZE;
    const DWORD shape = style & ~transient;
    const bool settings = shape == (frame | DS_CENTER);
    const bool status = shape == (frame | WS_POPUP | DS_CENTER | DS_SETFOREGROUND);
    const bool reports = shape == (frame | WS_POPUP | DS_MODALFRAME | DS_FIXEDSYS);
    const bool editor = shape == (frame | WS_POPUP | WS_CLIPCHILDREN | DS_MODALFRAME | DS_FIXEDSYS);
    if ((!settings && !status && !reports && !editor && shape != frame) || GetMenu(h))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    const auto owner = GetWindow(h, GW_OWNER);
    if (!tid || ((settings || editor) && !owner) || (owner && GetWindowThreadProcessId(owner, nullptr) != tid))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC)))
        return false;
    if (editor)
        return (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) && ModalEditorBody(h, tid);
    if (reports)
        return DualReportBody(h, tid);
    const auto body = FindWindowExW(h, nullptr,
                                    settings ? L"DirectUIHWND"
                                    : status ? L"Static"
                                             : L"RichEdit50W",
                                    nullptr);
    if (!body || GetWindowThreadProcessId(body, nullptr) != tid)
        return false;
    const DWORD content = GetWindowLongW(body, GWL_STYLE);
    if ((content & (WS_CHILD | WS_CAPTION)) != WS_CHILD)
        return false;
    if (!status) {
        if (GetWindow(body, GW_HWNDPREV) || GetWindow(body, GW_HWNDNEXT))
            return false;
        return settings ? !GetDlgCtrlID(body)
                        : (content & (ES_MULTILINE | ES_READONLY)) == (ES_MULTILINE | ES_READONLY);
    }
    const auto cancel = FindWindowExW(h, nullptr, L"Button", nullptr);
    if (!cancel || GetDlgCtrlID(cancel) != IDCANCEL || GetWindowThreadProcessId(cancel, nullptr) != tid ||
        (content & SS_TYPEMASK) != SS_LEFT || (GetWindowLongW(cancel, GWL_STYLE) & BS_TYPEMASK) > BS_DEFPUSHBUTTON)
        return false;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        if (child != body && child != cancel)
            return false;
    return true;
}
// System dialogs with a resize border can expose just Close. Keep the
// report header, filters and editors under their original parent.
// Read-only inspectors with an independent system context-help key.
// A details pane may omit its report when the selected item has only
// scalar fields. A command can be hidden until a row is selected.
inline bool HelpInspectorBody(HWND root, DWORD tid) {
    unsigned reports{}, actions{}, edits{}, groups{}, labels{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_LISTVIEWW) &&
            (flags & (WS_TABSTOP | LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA)) == (WS_TABSTOP | LVS_REPORT))
            ++reports;
        else if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY)) {
            const DWORD type = flags & SS_TYPEMASK;
            if (type == SS_LEFT)
                ++labels;
            else if (type != SS_ETCHEDHORZ)
                return false;
        } else if (!_wcsicmp(name, WC_EDITW) && (flags & (ES_READONLY | ES_MULTILINE)) == ES_READONLY)
            ++edits;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & BS_TYPEMASK) == BS_GROUPBOX)
            ++groups;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            ++actions;
        else
            return false;
    }
    if (reports > 1 || groups > 1 || !labels)
        return false;
    if (!edits)
        return reports && !groups && actions <= 1;
    return !actions && labels >= edits && (reports || groups);
}
inline bool SizingInputBody(HWND h, DWORD tid) {
    unsigned edits = 0, reports = 0, selectors = 0, actions = 0, labels = 0;
    bool accept = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_LISTVIEWW) && (flags & LVS_TYPEMASK) == LVS_REPORT)
            ++reports;
        else if (!_wcsicmp(name, L"ComboBox") && (flags & 3) == CBS_DROPDOWNLIST)
            ++selectors;
        else if (!_wcsicmp(name, L"Edit") && (flags & WS_TABSTOP) && !(flags & ES_MULTILINE))
            ++edits;
        else if (!_wcsicmp(name, L"Static") && !(flags & SS_NOTIFY) && (flags & SS_TYPEMASK) != SS_OWNERDRAW)
            ++labels;
        else if (!_wcsicmp(name, L"Button") && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else
            return false;
    }
    if (!labels)
        return false;
    if (edits)
        return edits == 1 && !reports && !selectors && actions == 2 && accept && cancel;
    return reports == 1 && actions >= 2;
}

// Status-only windows have a focusable message, optionally accompanied
// by a bitmap and progress bar, or a passive message and Cancel.
inline bool StatusMessageBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    if ((style & ~(WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_FIXEDSYS | DS_3DLOOK)) != frame)
        return false;
    bool text = false, focusable = false, bitmap = false, progress = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) || !(flags & WS_VISIBLE) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Static") && !(flags & SS_NOTIFY)) {
            const auto type = flags & SS_TYPEMASK;
            if (!bitmap && type == SS_BITMAP && !(flags & WS_TABSTOP))
                bitmap = true;
            else if (!text && type <= SS_RIGHT) {
                text = true;
                focusable = (flags & WS_TABSTOP) != 0;
            } else
                return false;
        } else if (!progress && !_wcsicmp(name, PROGRESS_CLASSW))
            progress = true;
        else if (!cancel && !_wcsicmp(name, L"Button") && GetDlgCtrlID(c) == IDCANCEL &&
                 (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            cancel = true;
        else
            return false;
    }
    return text && bitmap == progress && (focusable ? !cancel : cancel && !progress);
}
// Grouped options can be top-level overlapped dialogs or popups. The
// report variant has a numeric buddy and links alongside the radio group.
inline bool GroupedOptionsBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_CENTER | DS_FIXEDSYS;
    const auto shape = style & ~(transient | ((style & WS_THICKFRAME) ? DS_MODALFRAME : 0));
    if (shape != frame && shape != (frame | WS_POPUP) && shape != (frame | WS_POPUP | WS_THICKFRAME))
        return false;
    unsigned groups{}, checks{}, radios{}, links{}, labels{}, icons{}, actions{};
    bool accept{}, cancel{}, list{}, number{}, spin{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!list && !_wcsicmp(name, WC_LISTVIEWW) &&
            (flags & (LVS_TYPEMASK | LVS_OWNERDATA | LVS_OWNERDRAWFIXED)) == LVS_REPORT)
            list = true;
        else if (GetWindow(c, GW_CHILD))
            return false;
        else if (!number && !_wcsicmp(name, WC_EDITW) && (flags & ES_NUMBER))
            number = true;
        else if (!spin && !_wcsicmp(name, UPDOWN_CLASSW) && (flags & UDS_AUTOBUDDY))
            spin = true;
        else if (!_wcsicmp(name, WC_LINK) && (flags & WS_TABSTOP))
            ++links;
        else if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY)) {
            if ((flags & SS_TYPEMASK) == SS_ICON)
                ++icons;
            else if ((flags & SS_TYPEMASK) <= SS_RIGHT)
                ++labels;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            switch (flags & BS_TYPEMASK) {
            case BS_GROUPBOX:
                ++groups;
                break;
            case BS_AUTOCHECKBOX:
                ++checks;
                break;
            case BS_AUTORADIOBUTTON:
                ++radios;
                break;
            case BS_PUSHBUTTON:
            case BS_DEFPUSHBUTTON:
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
                break;
            default:
                return false;
            }
        } else
            return false;
    }
    if (!accept || !cancel || !labels)
        return false;
    if (style & WS_THICKFRAME)
        return list && number && spin && radios == 2 && !groups && !checks && links && actions >= 2;
    if (number || spin || list || actions != 2)
        return false;
    if (style & WS_POPUP)
        return groups == 1 && radios == 4 && !checks && links == 1 && icons;
    return groups == 2 && checks == 4 && !radios && !links && !icons;
}
// Owned overlapped options dialogs can have neither WS_POPUP nor
// DS_MODALFRAME. Require the standard option group and both dialog actions.
// The owner may disable the entire group while keeping Cancel available.
inline bool OwnedOptionsBody(HWND h, DWORD tid) {
    bool group = false, edit = false, accept = false, cancel = false;
    unsigned radios = 0;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Button")) {
            switch (flags & BS_TYPEMASK) {
            case BS_GROUPBOX:
                group = true;
                break;
            case BS_AUTORADIOBUTTON:
                ++radios;
                break;
            case BS_AUTOCHECKBOX:
                break;
            case BS_PUSHBUTTON:
            case BS_DEFPUSHBUTTON:
                if (GetDlgCtrlID(c) == IDOK)
                    accept = true;
                else if (GetDlgCtrlID(c) == IDCANCEL)
                    cancel = true;
                else
                    return false;
                break;
            default:
                return false;
            }
        } else if (!_wcsicmp(name, L"Edit") && (flags & WS_TABSTOP))
            edit = true;
        else if (_wcsicmp(name, L"Static") || (flags & SS_TYPEMASK) > SS_RIGHT)
            return false;
    }
    return group && radios >= 2 && edit && accept && cancel;
}
// A Shell tab can place DefView beside its navigation view or inside a
// DirectUI notification sink. Only follow those relationships, never a
// generic child search. The native adapter also verifies USER32 ownership.
inline HWND ShellTabContent(HWND page, DWORD thread) {
    auto child = [thread](HWND parent, LPCWSTR name) -> HWND {
        if (!parent)
            return nullptr;
        auto item = FindWindowExW(parent, nullptr, name, nullptr);
        return item && GetWindowThreadProcessId(item, nullptr) == thread ? item : nullptr;
    };
    if (!page || GetWindowThreadProcessId(page, nullptr) != thread)
        return nullptr;
    auto body = child(child(page, L"DUIViewWndClassName"), DirectUIContentWindowClass);
    if (!body)
        return nullptr;
    if (auto direct = child(page, L"SHELLDLL_DefView"))
        return direct;
    for (HWND sink{}; (sink = FindWindowExW(body, sink, L"CtrlNotifySink", nullptr));) {
        if (GetWindowThreadProcessId(sink, nullptr) != thread)
            continue;
        if (auto view = child(sink, L"SHELLDLL_DefView"))
            return view;
    }
    return nullptr;
}
inline bool DirectUINavigation(HWND root, bool withRibbon = false) {
    // Tab hosts can clip sibling windows instead of clipping their children.
    // Only extend admission to complete overlapped frames in that variant.
    const DWORD style = GetWindowLongW(root, GWL_STYLE);
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU;
    constexpr DWORD siblingFrame = WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS;
    if ((style & (WS_CHILD | WS_POPUP | frame)) != frame ||
        (!(style & WS_CLIPCHILDREN) && (style & siblingFrame) != siblingFrame) || GetMenu(root) ||
        (GetWindowLongW(root, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)))
        return false;
    auto page = FindWindowExW(root, nullptr, L"ShellTabWindowClass", nullptr);
    if (!page || windows_ribbon::ShellBridge(root))
        return false;
    if (!withRibbon)
        for (HWND dock{}; (dock = FindWindowExW(root, dock, L"UIRibbonCommandBarDock", nullptr));)
            if (GetWindowLongW(dock, GWL_STYLE) & WS_VISIBLE)
                return false;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    for (; page; page = FindWindowExW(root, page, L"ShellTabWindowClass", nullptr))
        if ((GetWindowLongW(page, GWL_STYLE) & WS_VISIBLE) && ShellTabContent(page, thread))
            return true;
    return false;
}

inline constexpr wchar_t OperationStatusClass[] = L"OperationStatusWindow";
// The Shell copy/move host owns the system caption. The collision choices
// and progress controls share one DirectUI client, including during page changes.
inline bool DirectUIOperation(HWND root, std::wstring_view cls) {
    if (cls != OperationStatusClass || GetMenu(root))
        return false;
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    if ((GetWindowLongW(root, GWL_STYLE) & (WS_CHILD | WS_POPUP | required)) != required)
        return false;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    if (!tid)
        return false;
    const auto body = GetWindow(root, GW_CHILD);
    // Arm after DirectUI creates its body. The host replaces its initial window procedure.
    return body && !GetWindow(body, GW_HWNDNEXT) && GetWindowThreadProcessId(body, nullptr) == tid &&
           (GetWindowLongW(body, GWL_STYLE) & (WS_CHILD | WS_CAPTION)) == WS_CHILD &&
           FindWindowExW(root, nullptr, DirectUIContentWindowClass, nullptr) == body;
}

// A scrolling DirectUI page can delegate tab traversal through
// WS_EX_CONTROLPARENT without setting DS_CONTROL. Use the same rule
// when watching the active page for cancellation of a pending close.
inline bool WizardPage(HWND child, DWORD style) {
    return (style & DS_CONTROL) || ((style & (WS_CHILD | WS_CAPTION | WS_VSCROLL | WS_POPUP | WS_SYSMENU |
                                              WS_THICKFRAME)) == (WS_CHILD | WS_VSCROLL) &&
                                    (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT));
}

// A fixed native workflow can alternate two client views without a
// dialog-manager page or a tab control. Both views stay in the HWND tree.
inline bool PairedFormFrame(HWND root, bool pending) {
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    constexpr DWORD mask = frame | WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX;
    if ((DWORD(GetWindowLongW(root, GWL_STYLE)) & mask) != frame ||
        !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) || GetWindow(root, GW_OWNER) || GetMenu(root))
        return false;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    if (!tid)
        return false;
    if (pending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    unsigned pages = 0, setup = 0, progress = 0;
    for (auto view = GetWindow(root, GW_CHILD); view; view = GetWindow(view, GW_HWNDNEXT)) {
        constexpr DWORD flags = WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
        if (++pages > 2 || GetWindowThreadProcessId(view, nullptr) != tid ||
            (GetWindowLongW(view, GWL_STYLE) & (flags | WS_POPUP | WS_CAPTION | WS_SYSMENU)) != flags ||
            !(GetWindowLongW(view, GWL_EXSTYLE) & WS_EX_CONTROLPARENT))
            return false;
        bool tree = false, choice = false, action = false, field = false, bar = false;
        for (auto item = GetWindow(view, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
            wchar_t name[48]{};
            const DWORD style = GetWindowLongW(item, GWL_STYLE);
            if (GetWindowThreadProcessId(item, nullptr) != tid || (style & (WS_CHILD | WS_CAPTION)) != WS_CHILD ||
                !GetClassNameW(item, name, ARRAYSIZE(name)))
                return false;
            if (!_wcsicmp(name, WC_TREEVIEWW))
                tree = true;
            else if (!_wcsicmp(name, WC_COMBOBOXW))
                choice = true;
            else if (!_wcsicmp(name, WC_EDITW))
                field = true;
            else if (!_wcsicmp(name, PROGRESS_CLASSW))
                bar = true;
            else if (!_wcsicmp(name, WC_BUTTONW))
                action |= (style & BS_TYPEMASK) <= BS_DEFPUSHBUTTON;
            else if (_wcsicmp(name, WC_STATICW))
                return false;
        }
        if (!action || !field)
            return false;
        if (tree && choice && !bar)
            ++setup;
        else if (bar && !tree)
            ++progress;
        else
            return false;
    }
    return setup == 1 && progress == 1;
}

// NativeHWNDHost is also used for notifications and frameless popups.
// A system wizard has a dedicated DirectUI body, navigation buttons and
// an embedded dialog page. Its CtrlNotifySink children own no caption.
// Resizable hosts can contain either wizard pages with navigation or
// one selection tree with exactly two action buttons. Never mix the two.
inline bool DirectUIForm(HWND root, std::wstring_view cls, bool allowPending) {
    if (cls != DirectUIHostWindowClass || GetMenu(root))
        return false;
    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
                           WS_MAXIMIZEBOX | WS_CLIPCHILDREN;
    const DWORD frame = GetWindowLongW(root, GWL_STYLE) & mask;
    const bool resizable = frame == (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN);
    // An overlapped wizard keeps Minimize while navigating child pages.
    const bool minimizable = frame == (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN);
    if (!minimizable && !resizable && frame != (WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN))
        return false;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    const auto owner = GetWindow(root, GW_OWNER);
    if (!thread || (owner && GetWindowThreadProcessId(owner, nullptr) != thread))
        return false;
    const auto body = GetWindow(root, GW_CHILD);
    wchar_t name[32]{};
    if (!body || GetWindow(body, GW_HWNDNEXT) || GetWindowThreadProcessId(body, nullptr) != thread ||
        !GetClassNameW(body, name, ARRAYSIZE(name)) || wcscmp(name, DirectUIContentWindowClass))
        return false;
    // The host replaces its creation-time window procedure. Wait for
    // the existing DirectUI child-create route before arming the show hook.
    if (allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    unsigned actions = 0, pages = 0, trees = 0;
    for (auto sink = GetWindow(body, GW_CHILD); sink; sink = GetWindow(sink, GW_HWNDNEXT)) {
        if (GetWindowThreadProcessId(sink, nullptr) != thread || !GetClassNameW(sink, name, ARRAYSIZE(name)) ||
            wcscmp(name, L"CtrlNotifySink"))
            return false;
        const auto child = GetWindow(sink, GW_CHILD);
        if (!child || GetWindow(child, GW_HWNDNEXT) || GetWindowThreadProcessId(child, nullptr) != thread ||
            !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if ((style & (WS_CHILD | WS_CAPTION)) != WS_CHILD)
            return false;
        if (!wcscmp(name, L"Button") && (style & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            ++actions;
        else if (!wcscmp(name, L"#32770") && WizardPage(child, style))
            ++pages;
        else if (resizable && !wcscmp(name, WC_TREEVIEWW) && (style & TVS_HASBUTTONS))
            ++trees;
        else
            return false;
    }
    return trees ? !pages && trees == 1 && actions == 2 : pages && actions >= (resizable ? 3u : 2u);
}

// A native fixed dialog can supply its own scrolling data fields. Match
// the read-only name + editor pair or a set of homogeneous column views.
// Do not treat arbitrary custom controls or nested title hosts as fields.
inline bool ScrollingFieldBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SHELLFONT | DS_NOIDLEMSG | DS_SETFOREGROUND;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    if ((style & ~transient) != frame)
        return false;
    const auto module = ULONG_PTR(GetWindowLongPtrW(h, GWLP_HINSTANCE));
    ATOM fieldClass{};
    unsigned fields = 0, commands = 0;
    bool nameField = false, ok = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Static")) {
            if ((flags & SS_TYPEMASK) > SS_RIGHT || (flags & SS_NOTIFY))
                return false;
        } else if (!_wcsicmp(name, L"Button")) {
            const auto type = flags & BS_TYPEMASK;
            if (type == BS_GROUPBOX)
                continue;
            if (type > BS_DEFPUSHBUTTON || !(flags & WS_TABSTOP))
                return false;
            ++commands;
            ok |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else if (!_wcsicmp(name, L"Edit")) {
            if (nameField || !(flags & ES_READONLY))
                return false;
            nameField = true;
        } else {
            constexpr DWORD field = WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL;
            const auto atom = ATOM(GetClassLongW(c, GCW_ATOM));
            if (!module || GetClassLongPtrW(c, GCLP_HMODULE) != module ||
                (flags & (field | WS_POPUP | WS_DLGFRAME)) != field || !atom || (fieldClass && atom != fieldClass))
                return false;
            fieldClass = atom;
            ++fields;
        }
    }
    return commands == 2 && ok && (nameField ? cancel && fields == 1 : !cancel && fields != 0);
}
// DS_MODALFRAME can accompany a resize border. In these selection
// dialogs the actions and the read-only result fields are client controls.
inline bool ResizableSelectionBody(HWND h, DWORD tid) {
    unsigned labels{}, combos{}, buttons{}, checks{}, edits{}, lists{}, results{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Static") && (flags & SS_TYPEMASK) == SS_LEFT) {
            ++labels;
            continue;
        }
        if (!(flags & WS_TABSTOP))
            return false;
        if (!_wcsicmp(name, L"ComboBox")) {
            if ((flags & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) || (flags & 3) < CBS_DROPDOWN)
                return false;
            ++combos;
        } else if (!_wcsicmp(name, L"Button")) {
            const auto kind = flags & BS_TYPEMASK;
            if (kind <= BS_DEFPUSHBUTTON)
                ++buttons;
            else if (kind == BS_AUTOCHECKBOX)
                ++checks;
            else
                return false;
        } else if (!_wcsicmp(name, L"Edit") && !(flags & ES_MULTILINE))
            ++edits;
        else if (!_wcsicmp(name, L"ListBox") && (flags & LBS_NOTIFY) &&
                 !(flags & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_NODATA | LBS_NOSEL)))
            ++lists;
        else if (!_wcsicmp(name, L"RichEdit20W") &&
                 (flags & (ES_MULTILINE | ES_READONLY)) == (ES_MULTILINE | ES_READONLY))
            ++results;
        else
            return false;
    }
    if (lists || results)
        return lists == 1 && results && labels == results + 1 && !combos && !edits && !buttons && !checks;
    return combos >= 2 && labels == combos + edits && edits <= 1 && buttons && buttons <= 2;
}
// The system resize helper interleaves hidden layout records with native
// controls. The size grip belongs to the client, not to the caption.
inline bool ResizeGridBody(HWND h, DWORD tid) {
    unsigned records{}, grips{}, reports{}, groups{}, labels{}, edits{}, actions{};
    bool accept = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"DialogResizeControlClassW") || !_wcsicmp(name, L"DialogResizeDataClassW")) {
            if ((flags & (WS_VISIBLE | WS_TABSTOP)) || GetDlgCtrlID(c) != -1)
                return false;
            if (!_wcsicmp(name, L"DialogResizeControlClassW"))
                ++records;
        } else if (!_wcsicmp(name, L"ScrollBar") && (flags & SBS_SIZEGRIP))
            ++grips;
        else if (!_wcsicmp(name, WC_LISTVIEWW) && (flags & LVS_TYPEMASK) == LVS_REPORT && (flags & WS_TABSTOP))
            ++reports;
        else if (!_wcsicmp(name, L"Static") && (flags & (SS_TYPEMASK | SS_NOTIFY)) == SS_LEFT)
            ++labels;
        else if (!_wcsicmp(name, L"Edit") && (flags & (WS_TABSTOP | ES_MULTILINE)) == WS_TABSTOP)
            ++edits;
        else if (!_wcsicmp(name, L"Button") && (flags & BS_TYPEMASK) == BS_GROUPBOX)
            ++groups;
        else if (!_wcsicmp(name, L"Button") && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else
            return false;
    }
    if (!accept || !cancel || grips != 1 || records != grips + reports + groups + edits + labels + actions)
        return false;
    if (edits)
        return !reports && !groups && edits == 2 && labels == 2 && actions == 4;
    return !labels && ((reports == 2 && groups == 2 && actions == 8) || (reports == 1 && !groups && actions == 9));
}
// Resizable search settings use a report and a client size grip in
// both the progress view and the tree-selection view. Hidden secondary
// actions are still owned by the dialog, including when disabled.
// A query dialog can keep both the simple and advanced set of filters
// alive. Ignore their current visibility and the current default action.
inline bool TabbedQueryBody(HWND root, DWORD tid) {
    unsigned labels{}, images{}, actions{}, groups{}, filters{}, edits{}, tabs{}, lists{}, reports{}, activity{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, ARRAYSIZE(name)) ||
            (f & (WS_CHILD | WS_DLGFRAME | WS_POPUP)) != WS_CHILD)
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            if ((f & SS_TYPEMASK) == SS_BITMAP)
                ++images;
            else if ((f & SS_TYPEMASK) <= SS_RIGHT)
                ++labels;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW) && (f & BS_TYPEMASK) == BS_GROUPBOX)
            ++groups;
        else if (!_wcsicmp(name, WC_LISTVIEWW) &&
                 (f & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA)) == LVS_REPORT)
            ++reports;
        else if (!_wcsicmp(name, ANIMATE_CLASSW))
            ++activity;
        else if (!(f & WS_TABSTOP))
            return false;
        else if (!_wcsicmp(name, WC_TABCONTROLW))
            ++tabs;
        else if (!_wcsicmp(name, WC_BUTTONW) && (f & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            ++actions;
        else if (!_wcsicmp(name, WC_EDITW) && !(f & (ES_MULTILINE | ES_PASSWORD)))
            ++edits;
        else if (!_wcsicmp(name, WC_LISTBOXW) && (f & LBS_NOTIFY))
            ++lists;
        else if (!_wcsicmp(name, WC_COMBOBOXW) && (f & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
            ++filters;
        else
            return false;
    }
    return tabs == 1 && activity == 1 && lists == 1 && reports == 1 && groups == 1 && images == 1 && labels == 6 &&
           filters == 3 && edits == 6 && actions == 14;
}

inline bool SearchPanelBody(HWND root, DWORD tid) {
    unsigned reports{}, trees{}, animations{}, actions{}, labels{}, groups{}, links{}, grips{};
    bool accept = false, cancel = false;
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_LISTVIEWW) && (flags & (WS_TABSTOP | LVS_TYPEMASK | LVS_SINGLESEL | LVS_OWNERDRAWFIXED |
                                                       LVS_OWNERDATA)) == (WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL))
            ++reports;
        else if (!_wcsicmp(name, WC_TREEVIEWW) && (flags & WS_TABSTOP))
            ++trees;
        else if (!_wcsicmp(name, WC_SCROLLBARW) && (flags & SBS_SIZEGRIP))
            ++grips;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & BS_TYPEMASK) == BS_GROUPBOX)
            ++groups;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else if (!_wcsicmp(name, WC_LINK) && (flags & WS_TABSTOP))
            ++links;
        else if (!_wcsicmp(name, ANIMATE_CLASSW))
            ++animations;
        else if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY) &&
                 ((flags & SS_TYPEMASK) == SS_LEFT || (flags & SS_TYPEMASK) == SS_LEFTNOWORDWRAP))
            ++labels;
        else
            return false;
    }
    if (grips != 1 || reports != 1 || !cancel)
        return false;
    if (trees)
        return trees == 1 && groups == 2 && !labels && !animations && !links && accept && actions >= 2;
    return animations == 1 && links == 2 && labels && !groups && actions >= 3;
}
// Resizable forms can switch between an input pair, a transfer report
// and a single read-only Rich Edit. The parent owns the native caption.
inline bool SizingUtilityBody(HWND h, DWORD tid, bool modal) {
    unsigned fields{}, masked{}, numbers{}, outputs{}, selectors{}, labels{}, actions{}, checks{}, radios{};
    bool cancel{}, accept{}, report{}, bar{}, rich{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (f & (WS_CAPTION | WS_CHILD)) != WS_CHILD ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!modal && !report && !_wcsicmp(name, WC_LISTVIEWW) &&
            (f & (LVS_TYPEMASK | LVS_OWNERDATA | LVS_OWNERDRAWFIXED | WS_TABSTOP)) == (LVS_REPORT | WS_TABSTOP))
            report = true;
        else if (modal && !_wcsicmp(name, WC_COMBOBOXW) && (f & 3) == CBS_DROPDOWNLIST)
            ++selectors;
        else if (GetWindow(c, GW_CHILD))
            return false;
        else if (!modal && !rich && !_wcsicmp(name, L"RichEdit20W") &&
                 (f & (ES_READONLY | ES_MULTILINE | WS_TABSTOP)) == (ES_READONLY | ES_MULTILINE | WS_TABSTOP))
            rich = true;
        else if (!modal && !bar && !_wcsicmp(name, PROGRESS_CLASSW))
            bar = true;
        else if (modal && !_wcsicmp(name, WC_EDITW) && (f & (WS_TABSTOP | ES_MULTILINE)) == WS_TABSTOP) {
            ++fields;
            masked += !!(f & ES_PASSWORD);
            numbers += !!(f & ES_NUMBER);
            outputs += !!(f & ES_READONLY);
        } else if (!_wcsicmp(name, WC_STATICW) && (f & (SS_TYPEMASK | SS_NOTIFY)) == SS_LEFT)
            ++labels;
        else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = f & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else if (modal && type == BS_AUTOCHECKBOX)
                ++checks;
            else if (modal && type == BS_AUTORADIOBUTTON)
                ++radios;
            else
                return false;
        } else
            return false;
    }
    if (rich)
        return !report && !bar && !labels && !actions;
    if (!modal)
        return report && bar && labels && actions == 1 && cancel;
    if (!accept || !cancel || !labels || fields != 2)
        return false;
    if (masked)
        return masked == 1 && !numbers && !outputs && !selectors && !radios && checks == 1 && actions == 2;
    return numbers == 1 && outputs == 1 && selectors == 1 && radios && !checks && actions >= 2;
}
// The size grip is a separate native child on command forms. Output
// dialogs instead frame a multiline read-only field or link a report
// to a keyboard-accessible action.
inline bool SizingContentBody(HWND root, DWORD tid, bool modal) {
    unsigned inputs{}, outputs{}, labels{}, groups{}, actions{}, grips{}, reports{}, links{};
    bool accept = false, cancel = false;
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_EDITW)) {
            if ((flags & (ES_READONLY | ES_MULTILINE)) == (ES_READONLY | ES_MULTILINE))
                ++outputs;
            else if ((flags & (ES_READONLY | ES_MULTILINE | WS_TABSTOP)) == WS_TABSTOP)
                ++inputs;
            else
                return false;
        } else if (!_wcsicmp(name, WC_LISTVIEWW) && (flags & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA |
                                                              WS_TABSTOP)) == (LVS_REPORT | WS_TABSTOP))
            ++reports;
        else if (!_wcsicmp(name, WC_LINK) && (flags & WS_TABSTOP))
            ++links;
        else if (!_wcsicmp(name, WC_STATICW) && (flags & (SS_TYPEMASK | SS_NOTIFY)) == SS_LEFT)
            ++labels;
        else if (!_wcsicmp(name, WC_SCROLLBARW) && (flags & SBS_SIZEGRIP))
            ++grips;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & BS_TYPEMASK) == BS_GROUPBOX)
            ++groups;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else
            return false;
    }
    if (modal)
        return grips == 1 && inputs == 1 && labels && actions == 3 && accept && cancel && !outputs && !groups &&
               !reports && !links;
    if (grips || inputs)
        return false;
    if (reports || links)
        return reports == 1 && links == 1 && !outputs && !groups && !actions && !labels;
    return outputs == 1 && ((actions == 1 && accept && labels && !groups) || (!actions && groups == 1 && !labels));
}
// Native criteria editors use one report and one or more fields.
// The dialog can have a task animation or body radio buttons. Never
// promote those actions into caption commands.
inline bool CriteriaReportBody(HWND h, DWORD tid) {
    unsigned reports{}, edits{}, selectors{}, groups{}, checks{}, radios{}, actions{}, animations{}, labels{};
    bool accept = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_LISTVIEWW) &&
            (flags & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA | WS_TABSTOP)) == (LVS_REPORT | WS_TABSTOP))
            ++reports;
        else if (!_wcsicmp(name, WC_EDITW) && (flags & WS_TABSTOP))
            ++edits;
        else if (!_wcsicmp(name, WC_COMBOBOXW) && (flags & WS_TABSTOP) &&
                 (flags & (3 | CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) == CBS_DROPDOWNLIST)
            ++selectors;
        else if (!_wcsicmp(name, ANIMATE_CLASSW))
            ++animations;
        else if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY)) {
            const auto type = flags & SS_TYPEMASK;
            if (type == SS_LEFT)
                ++labels;
            else if (type != SS_ICON && type != SS_BLACKFRAME)
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = flags & BS_TYPEMASK;
            if (type == BS_GROUPBOX)
                ++groups;
            else if (!(flags & WS_TABSTOP))
                return false;
            else if (type == BS_AUTOCHECKBOX)
                ++checks;
            else if (type == BS_AUTORADIOBUTTON)
                ++radios;
            else if (type <= BS_DEFPUSHBUTTON) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else
                return false;
        } else
            return false;
    }
    if (reports != 1 || !labels || !edits || actions < 2)
        return false;
    if (animations)
        return animations == 1 && selectors == 2 && edits == 1 && !groups && !checks && !radios && actions == 3;
    if (!accept || !cancel)
        return false;
    if (selectors)
        return selectors == 1 && edits == 1 && radios == 2 && checks == 1 && !groups;
    return !radios && ((edits == 2 && checks == 1 && !groups) || (edits == 3 && checks == 3 && groups == 1));
}
// Property-like forms with direct tabs rather than a property sheet.
// The parent can own two filters above the tabs or a report for a
// secondary page. Keep these controls in place during page changes.
inline bool SizingTabBody(HWND root, DWORD tid, bool query = false) {
    unsigned tabs{}, selectors{}, labels{}, edits{}, reports{}, actions{}, animations{};
    bool accept = false, cancel = false, help = false;
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !(flags & WS_CHILD) || (flags & WS_CAPTION) == WS_CAPTION ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_TABCONTROLW) && !(flags & TCS_OWNERDRAWFIXED))
            ++tabs;
        else if (query && !_wcsicmp(name, ANIMATE_CLASSW))
            ++animations;
        else if (!_wcsicmp(name, WC_COMBOBOXEXW) && (flags & WS_TABSTOP) && (flags & 3) == CBS_DROPDOWNLIST)
            ++selectors;
        else if (!_wcsicmp(name, WC_EDITW) &&
                 (flags & (ES_READONLY | ES_MULTILINE | WS_TABSTOP)) == (ES_READONLY | WS_TABSTOP))
            ++edits;
        else if (!_wcsicmp(name, WC_LISTVIEWW) && (flags & WS_TABSTOP) &&
                 (flags & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED)) == LVS_REPORT)
            ++reports;
        else if (!_wcsicmp(name, WC_STATICW) && (flags & (SS_TYPEMASK | SS_NOTIFY)) == SS_LEFT)
            ++labels;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
            help |= GetDlgCtrlID(c) == IDHELP;
        } else
            return false;
    }
    if (tabs != 1 || !accept)
        return false;
    if (query)
        return selectors == 2 && labels && actions >= 3 && animations == 1 && !reports && !edits;
    if (selectors)
        return selectors == 2 && labels == 2 && actions == 3 && cancel && !reports && !edits;
    if (reports)
        return reports == 1 && edits == 2 && labels == 3 && actions >= 2 && cancel;
    return !edits && !labels && actions == 2 && (cancel || help);
}

// Some resizable selectors keep the native size grip and a single
// tree or list, without a separate resize-record control. The selector
// can be the dialog's initial focus even without WS_TABSTOP.
inline bool SizingPickerBody(HWND root, DWORD tid) {
    unsigned trees{}, lists{}, labels{}, grips{}, actions{};
    bool accept = false, cancel = false;
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (flags & (WS_CHILD | WS_POPUP)) != WS_CHILD ||
            (flags & WS_CAPTION) == WS_CAPTION || !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_TREEVIEWW) && (flags & WS_TABSTOP))
            ++trees;
        else if (!_wcsicmp(name, WC_LISTBOXW) && (flags & LBS_NOTIFY) &&
                 !(flags & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_MULTIPLESEL | LBS_EXTENDEDSEL |
                            LBS_NODATA | LBS_NOSEL)))
            ++lists;
        else if (!_wcsicmp(name, WC_STATICW) && (flags & (SS_TYPEMASK | SS_NOTIFY)) == SS_LEFT)
            ++labels;
        else if (!_wcsicmp(name, WC_SCROLLBARW) && (flags & SBS_SIZEGRIP))
            ++grips;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & WS_TABSTOP) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON) {
            ++actions;
            accept |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
        } else
            return false;
    }
    if (!accept || !cancel || trees + lists != 1 || grips > 1)
        return false;
    return trees ? (labels && actions <= 3) : (!labels && actions == 2);
}
// Diagnostic dialogs use both popup and overlapped frames. The close
// command belongs to USER32 even when the body also has a Cancel action.
inline bool DiagnosticBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD base = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    const DWORD frame = style & ~transient;
    const bool info = frame == (base | DS_MODALFRAME);
    const bool log = frame == (base | WS_POPUP | DS_MODALFRAME);
    if (!info && !log && frame != (base | WS_POPUP))
        return false;
    unsigned labels{}, icons{}, borders{}, plain{}, lines{}, lists{}, single{}, multi{}, actions{}, checks{};
    bool accept{}, cancel{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            (flags & (WS_CHILD | WS_POPUP)) != WS_CHILD || !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_STATICW) && !(flags & SS_NOTIFY)) {
            const auto type = flags & SS_TYPEMASK;
            if (type <= SS_RIGHT)
                ++labels;
            else if (type == SS_ICON)
                ++icons;
            else if (type == SS_BLACKFRAME)
                ++borders;
            else if (type == SS_SIMPLE)
                ++plain;
            else if (type == SS_LEFTNOWORDWRAP)
                ++lines;
            else
                return false;
        } else if (info && !_wcsicmp(name, WC_LISTBOXW) &&
                   (flags & (LBS_NOTIFY | WS_TABSTOP | LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_NODATA |
                             LBS_NOSEL)) == (LBS_NOTIFY | WS_TABSTOP))
            ++lists;
        else if (log && !_wcsicmp(name, WC_EDITW) && (flags & ES_READONLY)) {
            if (flags & ES_MULTILINE)
                ++multi;
            else
                ++single;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = flags & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else if (log && type == BS_AUTOCHECKBOX)
                ++checks;
            else
                return false;
        } else
            return false;
    }
    if (log)
        return multi && single && checks && actions >= 2 && labels && !icons && !borders && !plain && !lines;
    if (info)
        return accept && actions == 1u + unsigned(cancel) && !borders && !plain && !lines &&
               ((lists == 1 && labels == 1 && !icons) || (!lists && icons == 1 && labels == 3));
    return cancel && actions == 2 && !icons &&
           ((borders == 1 && labels == 1 && !plain && !lines) || (!borders && !labels && plain && plain == lines));
}
// A non-resizable dialog can still expose minimize and maximize. Keep
// its body commands distinct from whichever system commands are enabled.
inline bool FixedCommandBody(HWND h, DWORD tid, DWORD style) {
    constexpr DWORD commands = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_FIXEDSYS | WS_MINIMIZE |
                                WS_MAXIMIZE | WS_MAXIMIZEBOX;
    if ((style & ~transient) != commands)
        return false;
    unsigned actions{}, radios{}, labels{};
    bool report{}, bitmap{}, progress{}, accept{}, cancel{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (f & (WS_CHILD | WS_CAPTION)) != WS_CHILD ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!report && !_wcsicmp(name, WC_LISTVIEWW) &&
            (f & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED | LVS_OWNERDATA | WS_TABSTOP)) == (LVS_REPORT | WS_TABSTOP))
            report = true;
        else if (GetWindow(c, GW_CHILD))
            return false;
        else if (!progress && !_wcsicmp(name, PROGRESS_CLASSW))
            progress = true;
        else if (!_wcsicmp(name, WC_STATICW) && !(f & SS_NOTIFY)) {
            if ((f & SS_TYPEMASK) <= SS_RIGHT)
                ++labels;
            else if (!bitmap && (f & SS_TYPEMASK) == SS_BITMAP)
                bitmap = true;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            if ((f & BS_TYPEMASK) == BS_AUTORADIOBUTTON)
                ++radios;
            else if ((f & BS_TYPEMASK) <= BS_DEFPUSHBUTTON && (f & WS_TABSTOP)) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else
                return false;
        } else
            return false;
    }
    if (style & WS_MAXIMIZEBOX) {
        if (progress)
            return false;
        if (report)
            return !bitmap && labels && radios == 2 && actions >= 2;
        return bitmap && !labels && !radios && actions >= 2;
    }
    if (bitmap || report || radios || !cancel)
        return false;
    return progress ? labels == 1 && actions == 1 : !labels && accept && actions == 4;
}
// Overlapped dialogs can carry DS_MODALFRAME without WS_POPUP.
// Follow the actual controls, including hidden progress fields. Do not claim a
// child page, an empty shell, owner-drawn buttons or a custom title container.
inline bool PlainCommandDialog(HWND h, bool pending) {
    constexpr DWORD base = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_FIXEDSYS;
    constexpr DWORD excluded = WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    const DWORD frame = DWORD(GetWindowLongW(h, GWL_STYLE)) & ~transient;
    const bool modalEdge = frame == (base | DS_MODALFRAME);
    const bool sizing = frame == (base | WS_POPUP | WS_THICKFRAME | DS_CENTER);
    if ((!modalEdge && !sizing && frame != base && frame != (base | WS_POPUP)) ||
        (GetWindowLongW(h, GWL_EXSTYLE) & excluded) || GetMenu(h))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    const auto owner = GetWindow(h, GW_OWNER);
    if (!tid || (owner && GetWindowThreadProcessId(owner, nullptr) != tid))
        return false;
    if (pending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (!(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC)))
        return false;

    unsigned labels = 0, actions = 0, options = 0, edits = 0, trees = 0;
    unsigned progress = 0, lists = 0, combos = 0;
    for (auto item = GetWindow(h, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT)) {
        wchar_t name[48]{};
        const DWORD style = GetWindowLongW(item, GWL_STYLE);
        if (GetWindowThreadProcessId(item, nullptr) != tid ||
            (style & (WS_CHILD | WS_DLGFRAME | WS_POPUP)) != WS_CHILD || !GetClassNameW(item, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            const auto type = style & SS_TYPEMASK;
            if (type > SS_RIGHT && type != SS_BLACKRECT)
                return false;
            ++labels;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = style & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON)
                ++actions;
            else if (!sizing && (type == BS_GROUPBOX || type == BS_AUTORADIOBUTTON || type == BS_AUTOCHECKBOX))
                ++options;
            else
                return false;
        } else if (!_wcsicmp(name, WC_EDITW) && !(style & ES_MULTILINE))
            ++edits;
        else if (!sizing && !_wcsicmp(name, WC_TREEVIEWW))
            ++trees;
        else if (sizing && !_wcsicmp(name, PROGRESS_CLASSW))
            ++progress;
        else if (sizing && !_wcsicmp(name, WC_LISTVIEWW))
            ++lists;
        else if (sizing && !_wcsicmp(name, WC_COMBOBOXEXW))
            ++combos;
        else
            return false;
    }
    if (!labels)
        return false;
    if (sizing)
        return actions && ((progress == 1 && edits == 1 && !lists && !combos) ||
                           (lists == 1 && combos == 1 && !edits && !progress));
    if (trees)
        return trees == 1 && actions == 2 && !options && !edits;
    if (edits || options)
        return actions >= 2 && options && edits <= 1;
    return actions || (frame & WS_POPUP);
}

// Resizable dialog resources with a custom client component. Only the
// dialog manager's frame belongs to us. Never traverse embedded content.
inline bool ComponentDialog(HWND h, DWORD frame, bool pending) {
    constexpr DWORD basic = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | DS_SETFONT;
    constexpr DWORD picker = basic | DS_MODALFRAME;
    constexpr DWORD lists = picker | WS_POPUP | DS_CENTER | DS_NOFAILCREATE;
    constexpr DWORD browser = basic | WS_POPUP | DS_CENTER | DS_FIXEDSYS;
    if (frame != picker && frame != lists && frame != browser)
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    const auto owner = GetWindow(h, GW_OWNER);
    if (!tid || (owner && GetWindowThreadProcessId(owner, nullptr) != tid))
        return false;
    if (pending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC))
        return false;
    if (frame == browser) {
        auto view = GetWindow(h, GW_CHILD);
        return view && !GetWindow(view, GW_HWNDNEXT) && GetWindowThreadProcessId(view, nullptr) == tid &&
               (GetWindowLongW(view, GWL_STYLE) & WS_TABSTOP) &&
               (view == FindWindowExW(h, nullptr, L"{8856F961-340A-11D0-A96B-00C04FD705A2}", nullptr) ||
                view == FindWindowExW(h, nullptr, L"Shell Embedding", nullptr));
    }
    unsigned fields = 0, links = 0, rich = 0, grips = 0, reports = 0, combos = 0, scrollers = 0;
    unsigned actions = 0, groups = 0;
    bool ok = false, cancel = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(c, GWL_STYLE);
        if (!_wcsicmp(name, L"Button")) {
            const auto kind = style & BS_TYPEMASK;
            if (kind == BS_GROUPBOX && frame == lists) {
                ++groups;
                continue;
            }
            if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON)
                return false;
            ok |= GetDlgCtrlID(c) == IDOK;
            cancel |= GetDlgCtrlID(c) == IDCANCEL;
            ++actions;
        } else if (!_wcsicmp(name, L"Static"))
            continue;
        else if (frame == picker) {
            if (!_wcsicmp(name, L"Edit") && (style & ES_READONLY))
                ++fields;
            else if (!_wcsicmp(name, L"Link Window"))
                ++links;
            else if (!_wcsicmp(name, L"RichEdit50W") && (style & ES_MULTILINE))
                ++rich;
            else if (!_wcsicmp(name, L"ScrollBar") && (style & SBS_SIZEGRIP))
                ++grips;
            else
                return false;
        } else if (!_wcsicmp(name, WC_LISTVIEWW))
            ++reports;
        else if (!_wcsicmp(name, L"ComboBox"))
            ++combos;
        else if (!_wcsicmp(name, L"WMPScrolledWindow"))
            ++scrollers;
        else
            return false;
    }
    if (!ok || !cancel)
        return false;
    return frame == picker ? fields == 2 && links == 1 && rich == 1 && grips == 1 && actions == 6
                           : reports == 2 && combos == 2 && scrollers == 1 && groups == 1 && actions >= 3;
}
// A standalone fixed selector. The two tab stops are application
// controls in the client, not replacements for caption commands.
inline bool ShapeSelectorBody(HWND root, DWORD tid) {
    unsigned choices{}, separators{}, shapes{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (f & (WS_CHILD | WS_POPUP)) != WS_CHILD ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_COMBOBOXW) && (f & (CBS_DROPDOWNLIST | WS_TABSTOP)) == (CBS_DROPDOWNLIST | WS_TABSTOP))
            ++choices;
        else if (!_wcsicmp(name, WC_STATICW) && (f & SS_TYPEMASK) == SS_ETCHEDFRAME)
            ++separators;
        else if (!_wcsicmp(name, L"SimpleShape") && (f & WS_TABSTOP))
            ++shapes;
        else
            return false;
    }
    return choices == 1 && separators == 1 && shapes == 2;
}
// Some shell-font templates can be used either as a property page or as
// a separate options panel. The enclosing dialog owns the only caption.
// No text, child identifiers or positions are needed for this decision.
inline bool OverlappedOptions(HWND h, DWORD tid, bool resizable) {
    unsigned labels{}, actions{}, split{}, checks{}, combos{}, lists{}, icons{}, trees{};
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (GetWindowThreadProcessId(child, nullptr) != tid ||
            (style & (WS_CHILD | WS_DLGFRAME | WS_POPUP)) != WS_CHILD || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            if ((style & SS_TYPEMASK) > SS_CENTER || (style & SS_NOTIFY) || GetWindow(child, GW_CHILD))
                return false;
            ++labels;
            continue;
        }
        if (!(style & WS_TABSTOP))
            return false;
        if (!_wcsicmp(name, WC_BUTTONW)) {
            if (GetWindow(child, GW_CHILD))
                return false;
            switch (style & BS_TYPEMASK) {
            case BS_PUSHBUTTON:
                ++actions;
                break;
            case BS_SPLITBUTTON:
                ++split;
                break;
            case BS_AUTOCHECKBOX:
                ++checks;
                break;
            default:
                return false;
            }
        } else if (!_wcsicmp(name, WC_COMBOBOXW) &&
                   (style & (CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) == CBS_DROPDOWNLIST)
            ++combos;
        else if (!_wcsicmp(name, WC_TREEVIEWW) && (style & TVS_HASBUTTONS))
            ++trees;
        else if (!_wcsicmp(name, WC_LISTBOXW) &&
                 (style & (LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) == LBS_NOTIFY)
            ++lists;
        else if (!_wcsicmp(name, WC_LISTVIEWW) && (style & (LVS_TYPEMASK | LVS_SINGLESEL | LVS_OWNERDRAWFIXED |
                                                            LVS_OWNERDATA)) == (LVS_ICON | LVS_SINGLESEL))
            ++icons;
        else
            return false;
    }
    if (!resizable)
        return trees == 1 && combos == 2 && checks == 1 && actions == 4 && labels == 5 && !lists && !icons && !split;
    if (combos || trees)
        return false;
    if (icons)
        return icons == 1 && labels == 1 && actions == 2 && split == 1 && !checks && !lists;
    if (split)
        return false;
    if (lists)
        return lists == 1 && actions == 2 && labels == 5 && !checks;
    return !actions && (checks ? labels == 4 && (checks == 2 || checks == 4) : labels == 1 || labels == 2);
}

// Native command dialogs keep their own tab pages, embedded edit and list
// header. Only inspect immediate children. Hidden actions still belong to the form.
inline bool CommandSheetBody(HWND h, DWORD frame, bool allowPending) {
    constexpr DWORD base = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD tabs = base | WS_MINIMIZEBOX | DS_CENTER | DS_ABSALIGN;
    constexpr DWORD link = base | WS_POPUP | WS_MINIMIZEBOX | DS_CENTER | DS_SETFOREGROUND;
    constexpr DWORD editor = base | WS_THICKFRAME | WS_MAXIMIZEBOX | DS_CENTER | DS_SETFOREGROUND | DS_ABSALIGN;
    constexpr DWORD sizing = WS_OVERLAPPEDWINDOW | DS_SETFONT;
    constexpr DWORD combo = sizing | DS_CENTER;
    constexpr DWORD slider = sizing | WS_POPUP;
    constexpr DWORD report = slider | DS_FIXEDSYS | DS_MODALFRAME;
    constexpr DWORD panel = WS_OVERLAPPEDWINDOW | DS_SHELLFONT;
    const bool options = frame == panel || frame == (panel & ~WS_THICKFRAME);
    if (!options && frame != tabs && frame != link && frame != editor && frame != combo && frame != slider &&
        frame != report)
        return false;
    const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT)) != WS_EX_CONTROLPARENT ||
        (frame == report && !(ex & WS_EX_DLGMODALFRAME)) || GetMenu(h))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    const auto owner = GetWindow(h, GW_OWNER);
    if (!tid || (owner && GetWindowThreadProcessId(owner, nullptr) != tid))
        return false;
    if (options)
        return (pid != GetCurrentProcessId() || GetWindowLongPtrW(h, DWLP_DLGPROC)) &&
               !(ex &
                 (WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) &&
               OverlappedOptions(h, tid, frame == panel);
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC))
        return false;
    int actions = 0, defaults = 0, labels = 0, checks = 0, groups = 0, custom = 0;
    bool body = false;
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (flags & (WS_CHILD | WS_DLGFRAME)) != WS_CHILD ||
            !GetClassNameW(c, name, 40))
            return false;
        if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto kind = flags & BS_TYPEMASK;
            if (kind == BS_OWNERDRAW && frame == combo)
                ++custom;
            else if (kind == BS_GROUPBOX && frame == slider)
                ++groups;
            else if (!(flags & WS_TABSTOP))
                return false;
            else if (kind == BS_AUTOCHECKBOX && (frame == slider || frame == link))
                ++checks;
            else if (kind == BS_DEFPUSHBUTTON || kind == BS_PUSHBUTTON) {
                ++actions;
                if (kind == BS_DEFPUSHBUTTON)
                    ++defaults;
            } else
                return false;
        } else if ((frame == slider || frame == link) && !_wcsicmp(name, WC_STATICW) &&
                   (flags & SS_TYPEMASK) == SS_LEFT)
            ++labels;
        else {
            if (body || !(flags & WS_TABSTOP))
                return false;
            switch (frame) {
            case tabs:
                body = !_wcsicmp(name, WC_TABCONTROLW) && !(flags & TCS_OWNERDRAWFIXED);
                break;
            case link:
                body = !_wcsicmp(name, L"SysLink");
                break;
            case editor:
                body = !_wcsicmp(name, WC_EDITW) && (flags & ES_MULTILINE);
                break;
            case combo:
                body = !_wcsicmp(name, WC_COMBOBOXW) &&
                       (flags & (CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) == CBS_DROPDOWN;
                break;
            case slider:
                body = !_wcsicmp(name, TRACKBAR_CLASSW);
                break;
            case report:
                body = !_wcsicmp(name, WC_LISTVIEWW) && (flags & (LVS_TYPEMASK | LVS_SINGLESEL | LVS_OWNERDATA |
                                                                  LVS_OWNERDRAWFIXED)) == (LVS_REPORT | LVS_SINGLESEL);
                break;
            }
            if (!body)
                return false;
        }
    }
    if (!body)
        return false;
    if (frame == combo)
        return custom == 1 && !actions;
    if (frame == report)
        return !actions;
    if (defaults != 1)
        return false;
    if (frame == tabs)
        return actions == 4 || actions == 5;
    if (frame == editor)
        return actions == 3;
    if (frame == link)
        return actions == 2 && checks == 1 && labels == 4;
    return actions == 2 && checks == 3 && labels == 3 && groups == 1;
}

// Standard editor and property dialogs, including property editors with a
// native context-help button. The caption never owns controls in the body.
inline bool TreePropertyFields(HWND h, DWORD tid, bool paired) {
    // Both tree controls are private leaves. Do not dispatch their messages,
    // enter the tree or treat the inactive view as a second window.
    unsigned labels{}, actions{}, groups{}, checks{}, combos{}, lists{}, edits{}, trees{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, 40) ||
            (flags & (WS_CHILD | WS_DLGFRAME)) != WS_CHILD)
            return false;
        if (!_wcsicmp(name, paired ? L"VSTreeListView" : L"LiteTreeView32") && (flags & WS_TABSTOP))
            ++trees;
        else if (!_wcsicmp(name, WC_STATICW))
            ++labels;
        else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto kind = flags & BS_TYPEMASK;
            if (kind == BS_GROUPBOX)
                ++groups;
            else if (kind == BS_AUTOCHECKBOX)
                ++checks;
            else if (kind <= BS_DEFPUSHBUTTON && (flags & WS_TABSTOP))
                ++actions;
            else
                return false;
        } else if (paired && !_wcsicmp(name, WC_COMBOBOXW))
            ++combos;
        else if (paired && !_wcsicmp(name, WC_EDITW) && (flags & ES_READONLY))
            ++edits;
        else if (paired && !_wcsicmp(name, WC_LISTVIEWW) && (flags & LVS_TYPEMASK) == LVS_REPORT)
            ++lists;
        else
            return false;
    }
    if (trees != 1)
        return false;
    if (!paired)
        return labels == 6 && actions == 2 && !groups && !checks;
    return labels == 8 && actions == 6 && groups == 2 && checks == 3 && lists == 1 && edits == 1 && combos == 2;
}

inline bool RichComparisonFields(HWND h, DWORD tid) {
    unsigned labels{}, actions{}, inputs{}, previews{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, 32) || !(flags & WS_CHILD))
            return false;
        if (!_wcsicmp(name, WC_STATICW) && (flags & WS_DISABLED))
            ++labels;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & BS_TYPEMASK) == BS_DEFPUSHBUTTON)
            ++actions;
        else if (!_wcsicmp(name, L"RichEdit50W") && (flags & ES_MULTILINE) && !(flags & ES_PASSWORD)) {
            if (flags & ES_READONLY)
                ++previews;
            else
                ++inputs;
        } else
            return false;
    }
    return labels == 2 && actions == 1 && inputs == 1 && previews == 1;
}

// The extended file selector keeps a hidden legacy list and an extended
// name combo. The split action and help button belong to the dialog.
inline bool ExtendedPickerFields(HWND h, DWORD tid) {
    unsigned labels{}, lists{}, names{}, edits{}, filters{}, splits{}, actions{};
    bool accept{}, cancel{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, ARRAYSIZE(name)) ||
            (flags & (WS_CHILD | WS_POPUP | WS_DLGFRAME)) != WS_CHILD)
            return false;
        if (!_wcsicmp(name, WC_STATICW) && (flags & SS_TYPEMASK) <= SS_RIGHT)
            ++labels;
        else if (!_wcsicmp(name, WC_LISTBOXW) && (flags & LBS_NOTIFY))
            ++lists;
        else if (!(flags & WS_TABSTOP))
            return false;
        else if (!_wcsicmp(name, WC_COMBOBOXEXW))
            ++names;
        else if (!_wcsicmp(name, WC_COMBOBOXW) && (flags & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
            ++filters;
        else if (!_wcsicmp(name, WC_EDITW) && !(flags & (ES_PASSWORD | ES_MULTILINE)))
            ++edits;
        else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto kind = flags & BS_TYPEMASK;
            if (kind == BS_SPLITBUTTON)
                ++splits;
            else if (kind <= BS_DEFPUSHBUTTON) {
                ++actions;
                accept |= GetDlgCtrlID(c) == IDOK;
                cancel |= GetDlgCtrlID(c) == IDCANCEL;
            } else
                return false;
        } else
            return false;
    }
    return labels == 6 && lists == 1 && names == 1 && filters == 1 && edits == 1 && splits == 1 && actions == 3 &&
           accept && cancel;
}

inline bool PropertyEditorBody(HWND h, DWORD frame, bool allowPending, bool retired) {
    constexpr DWORD caption = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD popup = caption | WS_POPUP;
    constexpr DWORD prompt = caption | DS_MODALFRAME | DS_CENTER;
    constexpr DWORD notice = popup | DS_CONTEXTHELP | DS_CENTER;
    constexpr DWORD progress = popup | DS_FIXEDSYS | DS_SETFOREGROUND | WS_CLIPCHILDREN;
    constexpr DWORD tools = popup | DS_FIXEDSYS | WS_THICKFRAME;
    constexpr DWORD report = popup | DS_MODALFRAME | WS_THICKFRAME;
    constexpr DWORD pages = report | DS_CONTEXTHELP | WS_CLIPCHILDREN;
    constexpr DWORD tabSheet = caption | DS_MODALFRAME;
    constexpr DWORD compact = popup | DS_MODALFRAME | DS_SYSMODAL | DS_CENTERMOUSE;
    constexpr DWORD viewer = popup | DS_MODALFRAME | DS_CENTER | WS_MAXIMIZEBOX;
    constexpr DWORD options = report | WS_CLIPCHILDREN;
    constexpr DWORD picker = report | WS_CLIPCHILDREN | DS_SETFOREGROUND;
    constexpr DWORD singleTree = options | DS_FIXEDSYS;
    constexpr DWORD pairedTree = report | DS_CENTER;
    constexpr DWORD rich = WS_OVERLAPPEDWINDOW | DS_SHELLFONT | DS_MODALFRAME | DS_CENTER | DS_NOFAILCREATE;
    if (frame != picker && frame != singleTree && frame != pairedTree && frame != rich && frame != tabSheet &&
        frame != compact && frame != viewer && frame != options && frame != prompt && frame != notice &&
        frame != progress && frame != tools && frame != report && frame != pages)
        return false;
    const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
    const DWORD expected = WS_EX_CONTROLPARENT | ((frame & DS_MODALFRAME) ? WS_EX_DLGMODALFRAME : 0) |
                           (frame == compact ? WS_EX_TOOLWINDOW : 0) |
                           ((frame == notice || frame == report || frame == pages || frame == options ||
                             frame == singleTree || frame == pairedTree)
                                ? WS_EX_CONTEXTHELP
                                : 0);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP)) != expected ||
        (!retired && GetMenu(h)))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    const auto owner = GetWindow(h, GW_OWNER);
    if (!tid || (owner && GetWindowThreadProcessId(owner, nullptr) != tid))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC))
        return false;
    if (frame == singleTree || frame == pairedTree)
        return TreePropertyFields(h, tid, frame == pairedTree);
    if (frame == rich)
        return RichComparisonFields(h, tid);
    if (frame == picker)
        return ExtendedPickerFields(h, tid);
    unsigned labels{}, icons{}, simple{}, actions{}, defaults{}, groups{}, checks{}, selectors{}, radios{};
    unsigned edits{}, multi{}, readOnly{};
    bool list{}, tree{}, tabs{}, grip{}, meter{};
    for (auto c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[40]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || !GetClassNameW(c, name, 40) ||
            (flags & (WS_CHILD | WS_DLGFRAME)) != WS_CHILD)
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            const auto kind = flags & SS_TYPEMASK;
            if (kind == SS_ICON && frame == prompt)
                ++icons;
            else if (kind == SS_SIMPLE && (frame == report || frame == pages))
                ++simple;
            else if (kind == SS_LEFT || kind == SS_CENTER || (frame == tabSheet && kind == SS_RIGHT))
                ++labels;
            else
                return false;
        } else if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto kind = flags & BS_TYPEMASK;
            if (kind == BS_GROUPBOX && frame == tools)
                ++groups;
            else if (kind == BS_AUTORADIOBUTTON && (frame == report || frame == tabSheet))
                ++radios;
            else if (!(flags & WS_TABSTOP))
                return false;
            else if (kind == BS_AUTOCHECKBOX &&
                     (frame == tools || frame == pages || frame == report || frame == options))
                ++checks;
            else if (kind == BS_PUSHBUTTON || kind == BS_DEFPUSHBUTTON) {
                ++actions;
                if (kind == BS_DEFPUSHBUTTON)
                    ++defaults;
            } else
                return false;
        } else if (frame == progress && !meter && !_wcsicmp(name, PROGRESS_CLASSW))
            meter = true;
        else if (frame == options && !_wcsicmp(name, WC_COMBOBOXW) && (flags & CBS_DROPDOWNLIST) == CBS_DROPDOWN)
            ++selectors;
        else if (frame == pages && !grip && !_wcsicmp(name, WC_SCROLLBARW) && (flags & SBS_SIZEGRIP))
            grip = true;
        else if (!(flags & WS_TABSTOP))
            return false;
        else if (frame == pages && !tree && !_wcsicmp(name, WC_TREEVIEWW))
            tree = true;
        else if ((frame == pages || frame == tabSheet) && !tabs && !_wcsicmp(name, WC_TABCONTROLW))
            tabs = true;
        else if ((frame == report || frame == viewer) && !list && !_wcsicmp(name, WC_LISTVIEWW) &&
                 (flags & (LVS_TYPEMASK | LVS_OWNERDRAWFIXED)) == LVS_REPORT)
            list = true;
        else if ((frame == tools || frame == report || frame == tabSheet) && !_wcsicmp(name, WC_COMBOBOXW) &&
                 (flags & CBS_DROPDOWNLIST) == DWORD(frame == tools ? CBS_DROPDOWN : CBS_DROPDOWNLIST))
            ++selectors;
        else if ((frame == tools || frame == report) && !_wcsicmp(name, WC_EDITW) && !(flags & ES_PASSWORD)) {
            ++edits;
            if (flags & ES_MULTILINE)
                ++multi;
            if (flags & ES_READONLY)
                ++readOnly;
        } else
            return false;
    }
    if (frame == tabSheet) {
        if (actions != 3 || defaults != 1)
            return false;
        if (tabs)
            return !labels && !selectors && !radios;
        return selectors == 1 && ((!radios && labels == 3) || (radios == 2 && labels == 2));
    }
    if (frame == compact)
        return labels == 1 && actions == 1;
    if (frame == viewer)
        return list && labels == 1 && actions == 1;
    if (frame == options)
        return selectors == 1 && checks == 1 && actions == 3 && labels == 3;
    if (frame == notice)
        return labels == 1 && !actions;
    if (frame == prompt)
        return labels == 1 && icons == 1 && defaults == 1 && (actions == 2 || actions == 3);
    if (frame == progress)
        return meter && labels == 3 && defaults == 1 && actions == 1;
    if (frame == pages)
        return tabs && tree && grip && simple == 2 && labels == 2 && checks == 1 && defaults == 1 && actions == 3;
    if (frame == report) {
        if (list) {
            if (checks || defaults != 1)
                return false;
            if (radios)
                return radios == 2 && !selectors && !edits && !labels && simple == 1 && actions == 2;
            return (!selectors && !edits && !labels && simple == 1 && actions == 6) ||
                   (selectors == 2 && edits == 1 && multi == 1 && labels == 4 && !simple && actions == 2);
        }
        if (selectors || radios || simple)
            return false;
        if (actions == 1)
            return !checks && edits == 1 && readOnly == 1 && !multi && labels == 3;
        // A comparison sheet can add an editable input above two read-only
        // previews. Keep hidden actions and the current default in place.
        if (actions != 4 || defaults != 1)
            return false;
        if (checks)
            return checks == 1 && labels == 2 && readOnly == 2 && (edits == 2 || edits == 3) && multi == edits;
        if (!edits)
            return !labels;
        if (!multi)
            return edits == 2 && readOnly == 1 && !labels;
        return multi == edits && labels <= 1 && ((edits == 1 && !readOnly) || (edits == 2 && readOnly == 1));
    }
    return labels == 1 &&
           ((selectors == 1 && edits == 1 && !multi && groups == 2 && !checks && actions == 5 && defaults <= 1) ||
            (selectors == 2 && !edits && groups == 3 && checks == 6 && actions == 3 && defaults == 1));
}

// Native selection sheets can use a read-only list for status or two
// extended-selection lists for transfers. Neither list owns a caption.
// The sizing variant may initially keep the detail panel collapsed.
inline bool SelectionSheetBody(HWND root, DWORD thread, DWORD style) {
    constexpr DWORD base = WS_CAPTION | WS_SYSMENU | DS_SETFONT;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_CENTER;
    const auto frame = style & ~transient;
    const bool sizing = (frame & ~DS_FIXEDSYS) == (base | WS_POPUP | WS_THICKFRAME);
    const bool details = frame == (base | WS_POPUP | WS_THICKFRAME | DS_MODALFRAME) && (style & DS_CENTER) &&
                         (GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    if (!sizing && !details &&
        (frame != (base | DS_MODALFRAME) || !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME)))
        return false;
    unsigned readOnly{}, multiple{}, actions{}, defaults{}, labels{}, hidden{}, lines{};
    bool link{}, check{}, editor{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD flags = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != thread || GetWindow(c, GW_CHILD) ||
            (flags & (WS_CHILD | WS_DLGFRAME | WS_POPUP)) != WS_CHILD || !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_STATICW)) {
            if (flags & (SS_NOTIFY | WS_TABSTOP))
                return false;
            const auto type = flags & SS_TYPEMASK;
            if (type <= SS_RIGHT)
                ++labels;
            else if (type == SS_BLACKFRAME)
                ++lines;
            else
                return false;
            if (!(flags & WS_VISIBLE))
                ++hidden;
            continue;
        }
        if ((flags & (WS_VISIBLE | WS_TABSTOP)) != (WS_VISIBLE | WS_TABSTOP))
            return false;
        if (!_wcsicmp(name, WC_BUTTONW)) {
            const auto type = flags & BS_TYPEMASK;
            if (type <= BS_DEFPUSHBUTTON) {
                ++actions;
                defaults += type == BS_DEFPUSHBUTTON;
            } else if (!check && type == BS_AUTOCHECKBOX)
                check = true;
            else
                return false;
        } else if (!_wcsicmp(name, WC_LISTBOXW)) {
            constexpr DWORD mask = LBS_NOTIFY | LBS_NOSEL | LBS_EXTENDEDSEL | LBS_MULTIPLESEL | LBS_OWNERDRAWFIXED |
                                   LBS_OWNERDRAWVARIABLE | LBS_NODATA | LBS_MULTICOLUMN;
            if ((flags & mask) == (LBS_NOTIFY | LBS_NOSEL))
                ++readOnly;
            else if ((flags & mask) == (LBS_NOTIFY | LBS_EXTENDEDSEL))
                ++multiple;
            else
                return false;
        } else if (!link && !_wcsicmp(name, WC_LINK))
            link = true;
        else if (!editor && !_wcsicmp(name, WC_EDITW) &&
                 (flags & (ES_MULTILINE | ES_WANTRETURN | ES_PASSWORD | ES_READONLY)) == (ES_MULTILINE | ES_WANTRETURN))
            editor = true;
        else
            return false;
    }
    if (defaults != 1 || !actions)
        return false;
    if (details)
        return !readOnly && !multiple && !editor && !check && !link && labels == 2 && hidden == 1 && !lines &&
               actions == 2;
    if (readOnly || multiple) {
        if (lines || hidden || editor || check)
            return false;
        if (multiple)
            return sizing && !readOnly && multiple == 2 && !link && labels >= 2 && actions >= 3;
        return readOnly == 1 && (sizing || labels) && (actions >= 2 || link);
    }
    if (!sizing || link || hidden != 1)
        return false;
    if (!lines)
        return labels >= 1 && !editor && !check && actions == 2;
    return lines == 2 &&
           ((editor && check && labels && actions == 2) || (!editor && !check && !labels && actions == 3));
}

inline bool DataForm(HWND h, bool allowPending) {
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU;
    constexpr DWORD excluded = WS_CHILD | DS_CONTROL;
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    // A query sheet can have a native resizable three-command frame,
    // even though it uses a dialog procedure rather than a class menu.
    constexpr DWORD query = WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CLIPCHILDREN | DS_SETFONT;
    constexpr DWORD transientQuery = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | WS_MINIMIZE | WS_MAXIMIZE;
    if (CommandSheetBody(h, style & ~transientQuery, allowPending))
        return true;
    if (PropertyEditorBody(h, style & ~transientQuery, allowPending))
        return true;
    if ((style & ~transientQuery) == query && !GetMenu(h) && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT)) {
        DWORD process{};
        const auto thread = GetWindowThreadProcessId(h, &process);
        const auto parent = GetWindow(h, GW_OWNER);
        if (!thread || (parent && GetWindowThreadProcessId(parent, nullptr) != thread))
            return false;
        if (allowPending && thread == GetCurrentThreadId() && !IsWindowVisible(h))
            return true;
        return (process != GetCurrentProcessId() || GetWindowLongPtrW(h, DWLP_DLGPROC)) &&
               SizingTabBody(h, thread, true);
    }
    const bool commands = (style & (WS_POPUP | WS_MINIMIZEBOX | WS_THICKFRAME)) == WS_MINIMIZEBOX;
    if (!commands && (style & WS_MAXIMIZEBOX))
        return MaximizeOnlyForm(h, style, allowPending);
    if ((style & (required | excluded)) != required || !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        GetMenu(h))
        return false;
    if ((style & WS_THICKFRAME) && ComponentDialog(h, style & ~transientQuery, allowPending))
        return true;
    constexpr DWORD filters = WS_MINIMIZEBOX | DS_MODALFRAME | DS_SETFONT;
    constexpr DWORD display = WS_POPUP | WS_THICKFRAME | DS_SHELLFONT;
    const bool output = (style & (display | filters)) == display;
    constexpr DWORD inputFrame = WS_POPUP | WS_THICKFRAME | DS_SETFONT;
    const bool input = (style & (inputFrame | filters)) == inputFrame;
    constexpr DWORD panel = WS_POPUP | WS_THICKFRAME | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | DS_3DLOOK | DS_SETFONT;
    const bool sliders = (style & (panel | filters)) == panel && !GetWindow(h, GW_OWNER);
    constexpr DWORD imagingFrame = WS_POPUP | DS_CENTER | DS_SETFONT;
    const bool imaging = (style & (imagingFrame | filters)) == imagingFrame;
    constexpr DWORD selectionFrame = required | WS_POPUP | WS_THICKFRAME | DS_MODALFRAME | DS_SETFONT;
    const bool selection = (style & ~(WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK)) == selectionFrame &&
                           (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    const bool resizeGrid = (style & ~(WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_FIXEDSYS)) ==
                                (selectionFrame | DS_CENTER) &&
                            (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    constexpr DWORD picker = required | WS_THICKFRAME | DS_MODALFRAME | DS_SETFONT;
    const bool sizingPicker =
        (style & ~(WS_POPUP | WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK | DS_FIXEDSYS)) == picker &&
        (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    constexpr DWORD tabTransient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | DS_3DLOOK;
    const bool sizingTabs = (style & ~(tabTransient | DS_FIXEDSYS)) == selectionFrame &&
                            (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    const bool reportOptions = (style & ~(WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK)) ==
                                   (selectionFrame | DS_CENTER | DS_NOFAILCREATE) &&
                               (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    if (!reportOptions && !sizingTabs && !sizingPicker && !resizeGrid && !input && !sliders && !imaging &&
        (style & WS_THICKFRAME) && (style & (WS_POPUP | filters)) != filters)
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(h, &pid);
    if (!tid)
        return false;
    const auto owner = GetWindow(h, GW_OWNER);
    constexpr DWORD fixedFrame = required | DS_SETFONT | DS_MODALFRAME;
    constexpr DWORD fixedTransient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_POPUP | DS_3DLOOK;
    const bool diagnostic =
        (style & ~fixedTransient) == fixedFrame && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME);
    // Overlapped status sheets can retain their sizing owner or be standalone.
    if ((!owner || GetWindowThreadProcessId(owner, nullptr) == tid) &&
        (pid != GetCurrentProcessId() || GetWindowLongPtrW(h, DWLP_DLGPROC)) &&
        !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) &&
        (SelectionSheetBody(h, tid, style) || (commands && ProgressDialogBody(h, tid, style))))
        return true;
    if (style & WS_POPUP) {
        if ((style & DS_MODALFRAME) && !diagnostic && !sizingTabs && !sizingPicker && !resizeGrid && !reportOptions &&
            !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
            return false;
        if (owner && GetWindowThreadProcessId(owner, nullptr) != tid)
            return false;
    } else if (owner && (sizingPicker || diagnostic || commands)) {
        if (GetWindowThreadProcessId(owner, nullptr) != tid)
            return false;
    } else if (owner) {
        constexpr DWORD options = required | DS_SETFONT;
        constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
        if ((style & ~transient) != options || GetWindowThreadProcessId(owner, nullptr) != tid)
            return false;
    }
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(h))
        return true;
    if (pid == GetCurrentProcessId() && !GetWindowLongPtrW(h, DWLP_DLGPROC))
        return false;
    if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
        return UtilityDialogBody(h, tid, style);
    if (commands && FixedCommandBody(h, tid, style))
        return true;
    if (!owner && (style & ~transientQuery) == (required | DS_SETFONT) &&
        FindWindowExW(h, nullptr, L"SimpleShape", nullptr) && ShapeSelectorBody(h, tid))
        return true;
    if (diagnostic)
        return DiagnosticBody(h, tid, style);
    if (input && (style & ~transientQuery) == (inputFrame | required | DS_CENTER) &&
        FindWindowExW(h, nullptr, WC_TABCONTROLW, nullptr) && TabbedQueryBody(h, tid))
        return true;
    if (input && FindWindowExW(h, nullptr, WC_LISTBOXW, nullptr) && ListActionBody(h, tid, style))
        return true;
    if ((input || sizingTabs) && SizingUtilityBody(h, tid, sizingTabs))
        return true;
    if ((resizeGrid || sizingPicker) && (style & DS_FIXEDSYS) && FindWindowExW(h, nullptr, WC_SCROLLBARW, nullptr) &&
        FindWindowExW(h, nullptr, WC_LISTVIEWW, nullptr) && SearchPanelBody(h, tid))
        return true;
    if ((resizeGrid || input) && FindWindowExW(h, nullptr, UPDOWN_CLASSW, nullptr) && GroupedOptionsBody(h, tid, style))
        return true;
    if (resizeGrid)
        return (style & DS_FIXEDSYS) && (ResizeGridBody(h, tid) || SizingContentBody(h, tid, true));
    if (input && (style & DS_FIXEDSYS) && SizingContentBody(h, tid, false))
        return true;
    if ((sizingTabs || (input && (style & WS_CLIPCHILDREN))) && FindWindowExW(h, nullptr, WC_TABCONTROLW, nullptr))
        return SizingTabBody(h, tid);
    if (reportOptions)
        return CriteriaReportBody(h, tid);
    if ((input || selection) && FindWindowExW(h, nullptr, WC_LISTVIEWW, nullptr) &&
        FindWindowExW(h, nullptr, WC_EDITW, nullptr) && CriteriaReportBody(h, tid))
        return true;
    if (selection && ResizableSelectionBody(h, tid))
        return true;
    if (sizingPicker)
        return SizingPickerBody(h, tid);
    if (!(style & WS_THICKFRAME) && (!(style & WS_POPUP) || FindWindowExW(h, nullptr, WC_LINK, nullptr)) &&
        GroupedOptionsBody(h, tid, style))
        return true;
    if (owner && !(style & WS_POPUP)) {
        if (OwnedOptionsBody(h, tid))
            return true;
        // Fixed minimize-capable input and report dialogs may have a
        // same-thread owner. Apply the same body check as a standalone
        // dialog, after the owner, procedure, and tool-window checks above.
        constexpr DWORD fixed = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT;
        constexpr DWORD changes = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_MINIMIZE | DS_3DLOOK | DS_FIXEDSYS |
                                  DS_MODALFRAME | DS_SETFOREGROUND;
        return commands && (style & ~changes) == fixed &&
               !(GetWindowLongW(h, GWL_EXSTYLE) &
                 (WS_EX_CONTEXTHELP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) &&
               (FindWindowExW(h, nullptr, WC_EDITW, nullptr) || FindWindowExW(h, nullptr, WC_LISTVIEWW, nullptr)) &&
               DialogControls(h, tid, true);
    }
    if (sliders)
        return SliderPanelBody(h, tid);
    if (output && DisplayDialogBody(h, tid))
        return true;
    if (input && (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) && HelpInspectorBody(h, tid))
        return true;
    if (input && SizingInputBody(h, tid))
        return true;
    if (input && !imaging)
        return false;
    if (imaging && ImagingDialogBody(h, tid, (style & WS_THICKFRAME) != 0))
        return true;
    if (imaging && (style & WS_THICKFRAME))
        return false;
    if (FindWindowExW(h, nullptr, PROGRESS_CLASSW, nullptr) && UtilityDialogBody(h, tid, style))
        return true;
    return DialogControls(h, tid, true) || SingleReportBody(h, tid, style) || NoticeBody(h, tid, style) ||
           ProgressDialogBody(h, tid, style) || StatusMessageBody(h, tid, style) || ScrollingFieldBody(h, tid, style) ||
           DiagnosticBody(h, tid, style);
}
// Reports with a native application menu. A resizable inspector uses two
// trees, read-only output and hidden list panes instead of a tab strip.
inline bool TreeInspectorBody(HWND root, DWORD thread) {
    unsigned trees = 0, lists = 0, edits = 0, output = 0, actions = 0;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[64]{};
        const DWORD flags = GetWindowLongW(child, GWL_STYLE);
        if (GetWindowThreadProcessId(child, nullptr) != thread || (flags & (WS_CHILD | WS_POPUP)) != WS_CHILD ||
            (flags & WS_CAPTION) == WS_CAPTION || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_TREEVIEWW) && (flags & WS_TABSTOP))
            ++trees;
        else if (!_wcsicmp(name, WC_LISTBOXW) && !(flags & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)))
            ++lists;
        else if (!_wcsicmp(name, WC_EDITW) && (flags & ES_READONLY))
            ++edits;
        else if (!_wcsicmp(name, L"RICHEDIT") && (flags & (ES_MULTILINE | ES_READONLY)) == (ES_MULTILINE | ES_READONLY))
            ++output;
        else if (!_wcsicmp(name, WC_BUTTONW) && (flags & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            ++actions;
        else
            return false;
    }
    return trees == 2 && lists && edits && output == 1 && actions == 1;
}
// A menu-driven utility can reveal its edit and actions after selection.
// Use the sunken content pane and controls, independent of their visibility.
inline bool DeferredEditorBody(HWND root, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME | DS_CENTER;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    if ((style & ~transient) != frame)
        return false;
    bool pane{}, edit{}, check{}, action{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(c, nullptr) != tid || GetWindow(c, GW_CHILD) ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (!pane && !_wcsicmp(name, WC_STATICW) && (f & (SS_TYPEMASK | SS_SUNKEN | SS_NOTIFY)) == SS_SUNKEN)
            pane = true;
        else if (!(f & WS_TABSTOP))
            return false;
        else if (!edit && !_wcsicmp(name, WC_EDITW) && !(f & ES_MULTILINE))
            edit = true;
        else if (!check && !_wcsicmp(name, WC_BUTTONW) && (f & BS_TYPEMASK) == BS_AUTOCHECKBOX)
            check = true;
        else if (!action && !_wcsicmp(name, WC_BUTTONW) && (f & BS_TYPEMASK) <= BS_DEFPUSHBUTTON)
            action = true;
        else
            return false;
    }
    return pane && edit && check && action;
}
// A fixed editor with an application menu, three header fields and
// one multiline document. The two picker buttons may share a command.
inline bool DocumentEditorBody(HWND root, DWORD tid, DWORD style) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | DS_3DLOOK;
    if ((style & ~transient) != frame)
        return false;
    unsigned fields{}, documents{}, pickers{}, labels{};
    for (auto c = GetWindow(root, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD f = GetWindowLongW(c, GWL_STYLE);
        if (GetWindowThreadProcessId(c, nullptr) != tid || (f & (WS_CHILD | WS_POPUP)) != WS_CHILD ||
            !GetClassNameW(c, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, WC_EDITW) && (f & (WS_TABSTOP | ES_MULTILINE | ES_READONLY)) == WS_TABSTOP)
            ++fields;
        else if (!_wcsicmp(name, L"RICHEDIT") && (f & (ES_MULTILINE | ES_READONLY)) == ES_MULTILINE)
            ++documents;
        else if (!_wcsicmp(name, WC_BUTTONW) && (f & (WS_TABSTOP | BS_TYPEMASK)) == WS_TABSTOP)
            ++pickers;
        else if (!_wcsicmp(name, WC_STATICW) && (f & SS_TYPEMASK) != SS_OWNERDRAW)
            ++labels;
        else
            return false;
    }
    return fields == 3 && documents == 1 && pickers == 2 && labels == 2;
}
inline bool MenuReportDialog(HWND root, bool pending) {
    constexpr DWORD required = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | DS_SETFONT;
    constexpr DWORD sizing = WS_THICKFRAME | WS_MAXIMIZEBOX;
    constexpr DWORD mask = required | WS_CHILD | sizing | DS_CONTROL | DS_MODALFRAME;
    const DWORD frame = GetWindowLongW(root, GWL_STYLE) & mask;
    const bool diagnostic = frame == ((required & ~WS_MINIMIZEBOX) | DS_MODALFRAME);
    if (!diagnostic && frame != (required | DS_MODALFRAME) && frame != (required | sizing))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(root, &pid);
    const HWND owner = GetWindow(root, GW_OWNER);
    if (!tid || (owner && (!diagnostic || GetWindowThreadProcessId(owner, nullptr) != tid)))
        return false;
    // A modal report can own a menu while the original selection dialog
    // remains disabled. A standard message box never supplies this menu.
    if (diagnostic && !GetMenu(root))
        return false;
    if (pending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    if (!GetMenu(root) || !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) ||
        (pid == GetCurrentProcessId() && !GetWindowLongPtrW(root, DWLP_DLGPROC)))
        return false;
    if (diagnostic) {
        const auto style = GetWindowLongW(root, GWL_STYLE);
        return DiagnosticBody(root, tid, style) || DeferredEditorBody(root, tid, style) ||
               DocumentEditorBody(root, tid, style);
    }
    if (frame & sizing)
        return TreeInspectorBody(root, tid);
    unsigned tabs = 0, views = 0, trees = 0, actions = 0;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (GetWindowThreadProcessId(child, nullptr) != tid || (style & (WS_CAPTION | WS_CHILD)) != WS_CHILD ||
            !GetClassNameW(child, cls, ARRAYSIZE(cls)))
            return false;
        if (!_wcsicmp(cls, WC_TABCONTROLW))
            ++tabs;
        else if (!_wcsicmp(cls, WC_TREEVIEWW))
            ++trees;
        else if (!_wcsicmp(cls, WC_LISTVIEWW) && (style & LVS_TYPEMASK) == LVS_REPORT)
            ++views;
        else if (!_wcsicmp(cls, L"Button")) {
            const auto type = style & BS_TYPEMASK;
            if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON)
                ++actions;
            else if (type != BS_GROUPBOX)
                return false;
        } else if (_wcsicmp(cls, L"Static"))
            return false;
    }
    return tabs == 1 && trees == 1 && views && actions;
}
inline bool ClassicMenuBody(HWND h, bool dialog) {
    auto child = GetWindow(h, GW_CHILD);
    const auto tid = GetWindowThreadProcessId(h, nullptr);
    if (!child || !tid)
        return false;
    if (!dialog) {
        if (!GetWindow(child, GW_HWNDNEXT) && FindWindowExW(h, nullptr, L"SysTreeView32", nullptr) == child)
            return GetWindowThreadProcessId(child, nullptr) == tid;
        auto toolbar = FindWindowExW(h, nullptr, L"ToolbarWindow32", nullptr);
        unsigned panes = 0;
        for (; child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (GetWindowThreadProcessId(child, nullptr) != tid)
                return false;
            if (child != toolbar && (++panes > 2 || !ListPane(child, tid)))
                return false;
        }
        return panes != 0;
    }
    return DialogControls(h, tid, false);
}
inline bool ClassicMenuCandidate(HWND h, bool dialog) {
    if (!ClassicMenuStyle(h, dialog))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(h, &pid))
        return false;
    // The stock dialog manager can install the menu before WM_INITDIALOG.
    // Only defer until show, then require the actual child hierarchy.
    return (pid == GetCurrentProcessId() && !IsWindowVisible(h) && !GetWindow(h, GW_CHILD)) ||
           ClassicMenuBody(h, dialog);
}

// GTable supplies a scrolling view beside a separate client bar. The
// bar can be hidden before there is a document. Neither owns the caption.
inline bool TableSurface(HWND root, HWND first) {
    const auto second = GetWindow(first, GW_HWNDNEXT);
    if (!second || GetWindow(second, GW_HWNDNEXT))
        return false;
    const auto table = FindWindowExW(root, nullptr, L"GTableClass", nullptr);
    if (table != first && table != second)
        return false;
    const auto bar = table == first ? second : first;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    if (!tid || !module || GetClassLongW(table, GCL_STYLE) != (CS_GLOBALCLASS | CS_DBLCLKS) ||
        GetClassLongW(bar, GCL_STYLE) != (CS_HREDRAW | CS_VREDRAW))
        return false;
    for (auto child : {table, bar}) {
        if (GetWindowThreadProcessId(child, nullptr) != tid || GetClassLongPtrW(child, GCLP_HMODULE) != module ||
            (GetWindowLongW(child, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD ||
            GetWindow(child, GW_CHILD))
            return false;
    }
    return true;
}

// A fixed frame can reuse its own window class for one client container.
// The display and command pages are child dialogs. The top-level HMENU
// belongs to the application and must survive page switches unchanged.
inline bool DialogPageSurface(HWND root, bool allowPending) {
    constexpr DWORD frame = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    constexpr DWORD transient = WS_VISIBLE | WS_DISABLED | WS_MINIMIZE | WS_CLIPSIBLINGS;
    const DWORD style = GetWindowLongW(root, GWL_STYLE);
    if ((style & ~transient) != frame || GetWindow(root, GW_OWNER) || GetClassLongW(root, GCL_STYLE) ||
        GetClassLongW(root, GCL_CBWNDEXTRA))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(root, &pid);
    if (!tid ||
        (pid == GetCurrentProcessId() && GetClassLongPtrW(root, GCLP_HMODULE) != ULONG_PTR(GetModuleHandleW(nullptr))))
        return false;
    // The creation event can precede both SetMenu and the first page.
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    const auto body = GetWindow(root, GW_CHILD);
    if (!GetMenu(root) || !body || GetWindow(body, GW_HWNDNEXT) || GetWindowThreadProcessId(body, nullptr) != tid ||
        GetClassWord(body, GCW_ATOM) != GetClassWord(root, GCW_ATOM) ||
        (GetWindowLongW(body, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD)
        return false;
    bool display = false, actions = false;
    for (auto page = GetWindow(body, GW_CHILD); page; page = GetWindow(page, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(page, nullptr) != tid || !GetClassNameW(page, name, ARRAYSIZE(name)))
            return false;
        if (!_wcsicmp(name, L"Static"))
            continue;
        if (wcscmp(name, L"#32770") ||
            (GetWindowLongW(page, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD)
            return false;
        display |= FindWindowExW(page, nullptr, L"Static", nullptr) != nullptr;
        actions |= FindWindowExW(page, nullptr, L"Button", nullptr) != nullptr;
    }
    return display && actions;
}

// Word wrap can recreate the multiline edit. Keep the binding on the
// root without reading text. Compact editors can omit both menu and status.
inline bool EditorSurface(HWND root, DWORD style) {
    if ((style & (WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD)) != WS_OVERLAPPEDWINDOW || GetWindow(root, GW_OWNER))
        return false;
    const auto a = GetWindow(root, GW_CHILD);
    if (!a)
        return false;
    const auto b = GetWindow(a, GW_HWNDNEXT);
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    if (!tid || GetWindowThreadProcessId(a, nullptr) != tid)
        return false;
    if (b) {
        if (!GetMenu(root) || GetWindow(b, GW_HWNDNEXT) || GetWindowThreadProcessId(b, nullptr) != tid ||
            !FindWindowExW(root, nullptr, STATUSCLASSNAMEW, nullptr))
            return false;
    } else if (!(style & WS_CLIPCHILDREN) || GetWindow(a, GW_CHILD) || !(GetWindowLongW(a, GWL_STYLE) & WS_VISIBLE) ||
               (GetClassLongW(root, GCL_STYLE) & CS_NOCLOSE)) {
        return false;
    }
    const auto edit = FindWindowExW(root, nullptr, WC_EDITW, nullptr);
    if (!edit)
        return false;
    constexpr DWORD required = WS_CHILD | ES_MULTILINE | WS_VSCROLL;
    return (GetWindowLongW(edit, GWL_STYLE) & (required | ES_PASSWORD | WS_POPUP)) == required;
}

// A log viewer switches between an extended-selection list and a plain
// multiline view. Both remain children, even while one is hidden. Retain
// the status bar and the application's menu in either presentation.
inline bool LogSurface(HWND root, DWORD style) {
    constexpr DWORD frame = WS_OVERLAPPEDWINDOW;
    if ((style & (frame | WS_POPUP | WS_CHILD)) != frame || !(style & (WS_CLIPCHILDREN | WS_CLIPSIBLINGS)) ||
        GetWindow(root, GW_OWNER) || !GetMenu(root))
        return false;
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    bool list = false, text = false, status = false;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        const DWORD bits = GetWindowLongW(child, GWL_STYLE);
        if (!tid || GetWindowThreadProcessId(child, nullptr) != tid || (bits & (WS_CHILD | WS_POPUP)) != WS_CHILD ||
            (bits & WS_CAPTION) == WS_CAPTION || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        constexpr DWORD scroll = WS_HSCROLL | WS_VSCROLL;
        constexpr DWORD log = scroll | LBS_NOTIFY | LBS_HASSTRINGS | LBS_EXTENDEDSEL;
        constexpr DWORD output = scroll | ES_MULTILINE;
        if (!status && !_wcsicmp(name, STATUSCLASSNAMEW))
            status = true;
        else if (!list && !_wcsicmp(name, WC_LISTBOXW) &&
                 (bits & (log | LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE | LBS_NODATA | LBS_NOSEL)) == log)
            list = true;
        else if (!text && !_wcsicmp(name, WC_EDITW) && (bits & (output | ES_PASSWORD)) == output)
            text = true;
        else
            return false;
    }
    return list && text && status;
}

// A preview frame clips its two push buttons and a separately registered
// scrollable drawing surface. The commands are client controls, not a menu.
inline bool ClippedRedrawSurface(HWND root, bool allowPending) {
    constexpr DWORD repaint = CS_HREDRAW | CS_VREDRAW;
    if (GetMenu(root) || GetClassLongW(root, GCL_STYLE) != repaint || GetClassLongW(root, GCL_CBWNDEXTRA))
        return false;
    DWORD pid{};
    const auto tid = GetWindowThreadProcessId(root, &pid);
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    if (!tid || !module || (pid == GetCurrentProcessId() && module != ULONG_PTR(GetModuleHandleW(nullptr))))
        return false;
    if (allowPending && tid == GetCurrentThreadId() && !IsWindowVisible(root))
        return true;
    // A stock redraw frame may be shown before its client view exists.
    // Use the same class contract at startup and on controller restart.
    // Nonclient geometry is still compared with USER32 before mounting.
    if (!GetWindow(root, GW_CHILD))
        return !(GetWindowLongW(root, GWL_EXSTYLE) & WS_EX_TOPMOST) && !GetClassLongW(root, GCL_CBCLSEXTRA) &&
               GetClassLongPtrW(root, GCLP_HBRBACKGROUND) &&
               GetClassLongPtrW(root, GCLP_HCURSOR) == ULONG_PTR(LoadCursorW(nullptr, IDC_ARROW));
    unsigned buttons = 0;
    bool preview = false;
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if ((style & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD ||
            GetWindowThreadProcessId(child, nullptr) != tid || GetWindow(child, GW_CHILD))
            return false;
        wchar_t cls[64]{};
        if (!GetClassNameW(child, cls, ARRAYSIZE(cls)))
            return false;
        if (!_wcsicmp(cls, L"Button")) {
            if (++buttons > 2 || (style & BS_TYPEMASK) > BS_DEFPUSHBUTTON)
                return false;
        } else {
            if (preview || !(style & WS_VSCROLL) || GetClassLongW(child, GCL_STYLE) != repaint ||
                GetClassLongPtrW(child, GCLP_HMODULE) != module ||
                GetClassLongPtrW(child, GCW_ATOM) == GetClassLongPtrW(root, GCW_ATOM))
                return false;
            preview = true;
        }
    }
    return preview && buttons == 2;
}

// Clipped native preview with a command strip, leaf canvas and nested
// navigation strip. The two strips use the same registered action class.
// A secondary tools panel can also be present. Never traverse the image
// content or treat an action in either strip as a window command.
inline bool CommandCanvas(HWND root) {
    constexpr DWORD clip = WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    if ((GetWindowLongW(root, GWL_STYLE) & clip) != clip || GetMenu(root) || GetClassLongW(root, GCL_STYLE) ||
        GetClassLongW(root, GCL_CBWNDEXTRA))
        return false;
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    const auto module = GetClassLongPtrW(root, GCLP_HMODULE);
    if (!thread || !module)
        return false;
    auto local = [&](HWND part) {
        return GetWindowThreadProcessId(part, nullptr) == thread && GetClassLongPtrW(part, GCLP_HMODULE) == module &&
               (GetWindowLongW(part, GWL_STYLE) & (WS_POPUP | WS_CHILD | WS_CAPTION)) == WS_CHILD;
    };
    auto pane = [&](HWND part) { return local(part) && (GetWindowLongW(part, GWL_STYLE) & clip) == WS_CLIPCHILDREN; };
    ULONG_PTR actionClass{};
    auto actions = [&](HWND first) {
        unsigned n = 0;
        for (auto item = first; item; item = GetWindow(item, GW_HWNDNEXT)) {
            if (++n > 32 || !local(item) || GetWindow(item, GW_CHILD) ||
                !(GetWindowLongW(item, GWL_STYLE) & WS_CLIPSIBLINGS) || GetClassLongW(item, GCL_STYLE) != CS_PARENTDC)
                return false;
            const auto atom = GetClassLongPtrW(item, GCW_ATOM);
            if (!atom || (actionClass && actionClass != atom))
                return false;
            actionClass = atom;
        }
        return n >= 2;
    };
    bool canvas = false, commands = false, navigation = false, tools = false;
    for (auto part = GetWindow(root, GW_CHILD); part; part = GetWindow(part, GW_HWNDNEXT)) {
        if (!pane(part))
            return false;
        const auto child = GetWindow(part, GW_CHILD);
        const auto flags = GetClassLongW(part, GCL_STYLE);
        if (!(GetWindowLongW(part, GWL_EXSTYLE) & WS_EX_CONTROLPARENT)) {
            if (canvas || child || flags != CS_PARENTDC)
                return false;
            canvas = true;
        } else if (flags == (CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS)) {
            if (tools || !child)
                return false;
            tools = true;
        } else if (flags != CS_PARENTDC || !child) {
            return false;
        } else if (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) {
            if (navigation || !pane(child) || GetWindow(child, GW_HWNDNEXT) ||
                GetClassLongW(child, GCL_STYLE) != CS_PARENTDC || !actions(GetWindow(child, GW_CHILD)))
                return false;
            navigation = true;
        } else {
            if (commands || !actions(child))
                return false;
            commands = true;
        }
    }
    return canvas && commands && navigation;
}

// A single composition island can fill the client of an ordinary native
// frame. Its hidden input source must not own any nonclient hit regions.
// The low word of GWL_STYLE belongs to the host's registered window class.
inline bool ClientSiteBelowCaption(HWND root, DWORD style, DWORD ex) {
    if (!(ex & WS_EX_NOREDIRECTIONBITMAP) || !(style & (WS_CLIPCHILDREN | WS_CLIPSIBLINGS)) || GetMenu(root))
        return false;
    constexpr auto bridge = L"Microsoft.UI.Content.DesktopChildSiteBridge";
    auto site = FindWindowExW(root, nullptr, bridge, nullptr);
    auto source = FindWindowExW(root, nullptr, L"InputNonClientPointerSource", nullptr);
    auto thread = GetWindowThreadProcessId(root, nullptr);
    if (!thread || FindWindowExW(root, nullptr, L"ReunionWindowingCaptionControls", nullptr))
        return false;
    if (site) {
        if (!source || IsWindowVisible(source) || GetWindowThreadProcessId(source, nullptr) != thread ||
            FindWindowExW(root, site, bridge, nullptr))
            return false;
    } else {
        // Windows.UI.Xaml uses a content bridge and, on the first island,
        // a hidden CoreWindow. Never cover sibling input or caption surfaces.
        if (source || (style & 0xffffu))
            return false;
        site = FindWindowExW(root, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
        const auto core = FindWindowExW(root, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
        if (!site || (GetWindowLongW(site, GWL_STYLE) & (WS_CHILD | WS_POPUP | WS_CAPTION)) != WS_CHILD)
            return false;
        for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (child != site && (child != core || GetWindowThreadProcessId(child, nullptr) != thread ||
                                  (GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE)))
                return false;
        }
    }
    if (!IsWindowVisible(site) || GetWindowThreadProcessId(site, nullptr) != thread)
        return false;
    RECT view{}, client{}, frame{};
    POINT origin{};
    return GetClientRect(root, &client) && !IsRectEmpty(&client) && GetWindowRect(root, &frame) &&
           ClientToScreen(root, &origin) && GetWindowRect(site, &view) && origin.y > frame.top &&
           view.left == origin.x && view.top == origin.y && view.right-origin.x == client.right &&
           view.bottom-origin.y == client.bottom;
}

// Last resort for a visible, ordinary three-command system caption.
// Nonactivating input panels must keep their focus policy, topmost state
// and whole-window alpha. A floating overlay or tooltip is not a panel.
inline bool DirectPanel(HWND h) {
    constexpr DWORD required = WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN |
                               WS_CLIPSIBLINGS | WS_MINIMIZEBOX;
    constexpr DWORD extended = WS_EX_NOACTIVATE | WS_EX_APPWINDOW | WS_EX_TOPMOST;
    const DWORD style = GetWindowLongW(h, GWL_STYLE), ex = GetWindowLongW(h, GWL_EXSTYLE);
    if ((style & (required | WS_CHILD | WS_DISABLED | WS_POPUP | WS_MINIMIZE)) != required ||
        (ex & (extended | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_LAYOUTRTL | WS_EX_CONTEXTHELP)) != extended ||
        GetWindow(h, GW_OWNER) || GetMenu(h) || (GetClassLongW(h, GCL_STYLE) & CS_NOCLOSE))
        return false;
    DWORD flags{};
    if ((ex & WS_EX_LAYERED) && (!GetLayeredWindowAttributes(h, nullptr, nullptr, &flags) || flags != LWA_ALPHA))
        return false;
    auto content = GetWindow(h, GW_CHILD);
    POINT pt{};
    RECT bounds{}, rc{}, frame{};
    return content && !GetWindow(content, GW_HWNDNEXT) && content == FindWindowExW(h, nullptr, L"DirectUIHWND", nullptr) &&
           GetWindowThreadProcessId(h, nullptr) == GetWindowThreadProcessId(content, nullptr) &&
           IsWindowVisible(content) && IsWindowEnabled(content) && GetWindowRect(content, &bounds) &&
           GetWindowRect(h, &frame) && GetClientRect(h, &rc) && ClientToScreen(h, &pt) &&
           pt.y > frame.top && !IsRectEmpty(&rc) &&
           bounds.left == pt.x && bounds.top == pt.y && bounds.right == pt.x + rc.right &&
           bounds.bottom == pt.y + rc.bottom;
}

inline bool PrivateCanvas(HWND h, UINT classFlags = CS_HREDRAW | CS_VREDRAW) {
    return GetClassLongW(h, GCL_STYLE) == (classFlags | CS_OWNDC) &&
           !GetWindow(h, GW_CHILD) && !GetClassLongW(h, GCL_CBCLSEXTRA) && !GetClassLongW(h, GCL_CBWNDEXTRA);
}

// This cheap prefilter never sends messages to a foreign UI thread. The
// adapter must still verify the live command slots and the frame procedure.
// Stock frames can be announced while their title is still hidden. Only
// reserve a first-show inspection here. The window thread checks the live
// title geometry, command hits and application menu before changing layout.
inline bool PendingSystemFrame(HWND h) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    constexpr DWORD transient = WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    if ((style & ~transient) != WS_OVERLAPPEDWINDOW || GetWindow(h, GW_OWNER) ||
        GetWindow(h, GW_CHILD) || (GetClassLongW(h, GCL_STYLE) & CS_NOCLOSE))
        return false;
    const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (ex & ~(WS_EX_WINDOWEDGE | WS_EX_APPWINDOW | WS_EX_ACCEPTFILES | WS_EX_CONTROLPARENT))
        return false;
    WindowGeometryScope geometry(h);
    RECT frame{}, client{};
    const auto dpi = GetDpiForWindow(h);
    return dpi && GetWindowRect(h, &frame) && GetScreenClientRect(h, client) && !IsRectEmpty(&client) &&
           client.right - client.left >= 4 * GetSystemMetricsForDpi(SM_CXSIZE, dpi) &&
           HasNativeCaption(style, ex, dpi, client.top - frame.top, false, GetMenu(h) != nullptr);
}
inline bool ReservedFrameCandidate(HWND h, bool pendingMenu = false) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    // Only the local menu adapter can validate an imminent first show.
    // Ordinary discovery still requires a visible frame.
    if (pendingMenu && ((style & (WS_VISIBLE | WS_MAXIMIZE)) || (!GetMenu(h) && !PendingSystemFrame(h)) ||
                        GetWindow(h, GW_CHILD) || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId()))
        return false;
    // The visible USER32 row can be fixed-size or offer only Close.
    // Hidden menu preparation still requires the full original frame.
    const DWORD required = pendingMenu ? WS_OVERLAPPEDWINDOW : WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    if ((style & required) != required)
        return false;
    const DWORD ex = GetWindowLongW(h, GWL_EXSTYLE);
    // A decorated popup can be an independent toolkit shell or a
    // single rendering surface with a private DC. Do not infer caption
    // ownership from WS_POPUP alone. The adapter verifies stock hits
    // and NCCALCSIZE on the target thread before it retires the row.
    constexpr DWORD clip = WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
    constexpr DWORD common = WS_EX_WINDOWEDGE | WS_EX_APPWINDOW | WS_EX_LAYOUTRTL | WS_EX_RTLREADING;
    const bool popup = (style & WS_POPUP) != 0;
    if (GetWindow(h, GW_OWNER) || (GetClassLongW(h, GCL_STYLE) & CS_NOCLOSE))
        return false;
    if (popup) {
        if (pendingMenu || (style & clip) != clip || (!(ex & WS_EX_NOINHERITLAYOUT) && !PrivateCanvas(h)) ||
            (ex & ~(common | WS_EX_NOINHERITLAYOUT)) || GetMenu(h))
            return false;
    }
    // Compare title and client bounds in one logical coordinate space,
    // including when discovery runs in a differently scaled controller.
    WindowGeometryScope geometry(h);
    const bool site = !popup && ClientSiteBelowCaption(h, style, ex);
    const DWORD allowed = required | WS_OVERLAPPEDWINDOW | clip | WS_MAXIMIZE | WS_POPUP |
                          (pendingMenu ? 0u : WS_HSCROLL | WS_VSCROLL) | (site ? 0xffffu : 0u);
    constexpr DWORD extended = common | WS_EX_ACCEPTFILES | WS_EX_CONTROLPARENT | WS_EX_RIGHT | WS_EX_TOPMOST;
    constexpr DWORD clientEdges = WS_EX_CLIENTEDGE | WS_EX_STATICEDGE | WS_EX_COMPOSITED;
    if ((style & ~allowed) || (!popup && (ex & ~(extended | (pendingMenu ? 0u : clientEdges) |
                                               (site ? WS_EX_NOREDIRECTIONBITMAP : 0u)))))
        return false;
    TITLEBARINFO title{sizeof(title)};
    RECT client{};
    POINT origin{};
    if (!GetTitleBarInfo(h, &title) || IsRectEmpty(&title.rcTitleBar) || !GetClientRect(h, &client) ||
        !ClientToScreen(h, &origin) || title.rcTitleBar.bottom > origin.y ||
        client.right < 4 * GetSystemMetricsForDpi(SM_CXSIZE, GetDpiForWindow(h)))
        return false;
    for (int part : {2, 3, 5}) {
        if (part != 5 && !(style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))) continue;
        if (title.rgstate[part] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN))
            return false;
    }
    return true;
}

// SFML registers its own unpainted top-level class with the executable.
// A host-provided handle can also be used as a render target. Leave those
// and decoration-free sprites, overlay canvases and fullscreen popups alone.
inline bool SfmlSurface(HWND h, DWORD style, bool allowPending) {
    constexpr DWORD caption = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    constexpr DWORD resize = WS_THICKFRAME | WS_MAXIMIZEBOX;
    constexpr DWORD state = WS_VISIBLE | WS_DISABLED | WS_CLIPSIBLINGS | WS_MINIMIZE | WS_MAXIMIZE;
    if ((style & ~state) != caption && (style & ~state) != (caption | resize))
        return false;
    wchar_t cls[32]{};
    if (!GetClassNameW(h, cls, ARRAYSIZE(cls)) || wcscmp(cls, L"SFML_Window") ||
        GetMenu(h) || GetWindow(h, GW_CHILD) || GetWindow(h, GW_OWNER) ||
        GetClassLongW(h, GCL_STYLE) || GetClassLongW(h, GCL_CBCLSEXTRA) ||
        GetClassLongW(h, GCL_CBWNDEXTRA) || GetClassLongPtrW(h, GCLP_HBRBACKGROUND))
        return false;
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(h, &pid);
    if (!thread || pid != GetCurrentProcessId())
        return thread != 0; // The adapter verifies the local registration and instance below.
    return GetClassLongPtrW(h, GCLP_HMODULE) == ULONG_PTR(GetModuleHandleW(nullptr)) &&
           (GetWindowLongPtrW(h, GWLP_USERDATA) ||
            (allowPending && thread == GetCurrentThreadId() && !(style & WS_VISIBLE)));
}

// Match native drawing registrations and the stock outer frame, never
// the image name. A leaf surface can also own a native menu. Its items
// are validated by the adapter before changing the system frame.
inline bool SurfaceCandidate(HWND h, bool allowPending) {
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    constexpr DWORD allowed =
        WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPSIBLINGS | WS_MINIMIZE | WS_MAXIMIZE | WS_DISABLED;
    constexpr DWORD extensions = WS_EX_WINDOWEDGE | WS_EX_LAYOUTRTL | WS_EX_RTLREADING | WS_EX_RIGHT | WS_EX_TOPMOST;
    const DWORD extraStyle = GetWindowLongW(h, GWL_EXSTYLE) & ~extensions;
    if (!(extraStyle & ~WS_EX_ACCEPTFILES) && EditorSurface(h, style))
        return true;
    if (!(extraStyle & ~WS_EX_APPWINDOW) && LogSurface(h, style))
        return true;
    if (extraStyle == WS_EX_CONTROLPARENT && !(style & WS_MAXIMIZEBOX))
        return RegisteredDataDialog(h, allowPending, true);
    if (extraStyle)
        return false;
    if (SfmlSurface(h, style, allowPending))
        return true;
    if (!(style & WS_MAXIMIZEBOX))
        return DialogPageSurface(h, allowPending);
    if ((style & WS_OVERLAPPEDWINDOW) != WS_OVERLAPPEDWINDOW || (style & ~(allowed | WS_CLIPCHILDREN)) ||
        GetWindow(h, GW_OWNER))
        return false;
    if (style & WS_CLIPCHILDREN)
        return ClippedRedrawSurface(h, allowPending) || CommandCanvas(h);
    const auto bits = GetClassLongW(h, GCL_STYLE);
    const auto first = GetWindow(h, GW_CHILD);
    constexpr DWORD repaint = CS_HREDRAW | CS_VREDRAW;
    if (first) {
        if (bits || GetMenu(h) || !TableSurface(h, first))
            return false;
    } else if (bits != repaint && bits != (repaint | CS_DBLCLKS))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(h, &pid) ||
        (pid == GetCurrentProcessId() && GetClassLongPtrW(h, GCLP_HMODULE) != ULONG_PTR(GetModuleHandleW(nullptr))))
        return false;
    if (first)
        return true;
    const auto extra = GetClassLongW(h, GCL_CBWNDEXTRA);
    if (bits == repaint)
        return !extra && GetClassLongPtrW(h, GCLP_HBRBACKGROUND) &&
               GetClassLongPtrW(h, GCLP_HCURSOR) == ULONG_PTR(LoadCursorW(nullptr, IDC_ARROW));
    return (pid == GetCurrentProcessId() ? extra == sizeof(void *) : extra == 4 || extra == 8) &&
           !GetClassLongPtrW(h, GCLP_HBRBACKGROUND) && GetClassLongPtrW(h, GCLP_HICON);
}

// MDI frames with an application command bar can have no HMENU at all.
// Match the client and its sibling rebar host, not the frame's class name.
inline bool MdiRebar(HWND root, HWND client) {
    constexpr DWORD mask = WS_OVERLAPPEDWINDOW | WS_POPUP | WS_CHILD;
    if (!client || GetMenu(root) || (GetWindowLongW(root, GWL_STYLE) & mask) != WS_OVERLAPPEDWINDOW ||
        GetWindow(root, GW_OWNER) || GetParent(client) != root)
        return false;
    const DWORD tid = GetWindowThreadProcessId(root, nullptr);
    const auto host = GetWindow(root, GW_CHILD);
    const auto sibling = host == client ? GetWindow(client, GW_HWNDNEXT) : host;
    if (!sibling || !tid || GetWindowThreadProcessId(client, nullptr) != tid ||
        GetWindowThreadProcessId(sibling, nullptr) != tid ||
        (host != client && GetWindow(host, GW_HWNDNEXT) != client) ||
        GetWindow(host == client ? sibling : client, GW_HWNDNEXT))
        return false;
    const auto rebar = FindWindowExW(sibling, nullptr, REBARCLASSNAMEW, nullptr);
    if (!rebar || GetWindowThreadProcessId(rebar, nullptr) != tid || GetWindow(sibling, GW_CHILD) != rebar ||
        GetWindow(rebar, GW_HWNDNEXT))
        return false;
    const auto tools = FindWindowExW(rebar, nullptr, TOOLBARCLASSNAMEW, nullptr);
    const auto commands = tools ? FindWindowExW(rebar, tools, TOOLBARCLASSNAMEW, nullptr) : nullptr;
    return commands && GetWindowThreadProcessId(tools, nullptr) == tid &&
           GetWindowThreadProcessId(commands, nullptr) == tid;
}

// A WUI command bar contains two independent client controls. Neither
// belongs to the outer window's system caption, including in RTL mode.
inline bool XuiStyle(HWND window) {
    // The command bar identifies the framework. The outer frame can
    // independently withdraw sizing, minimization or maximization.
    constexpr DWORD required = WS_CAPTION | WS_SYSMENU;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    return (style & (required | WS_POPUP | WS_CHILD)) == required && !GetMenu(window);
}
inline bool XuiTree(HWND window) {
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    if (!thread)
        return false;
    // Check only the direct bar or a single containing band. Do not search
    // document, sidebar or nested popup subtrees for a coincidental TForm.
    auto matches = [thread](HWND parent) {
        // A retiring command bar may precede its replacement during a
        // theme change. Match one complete bar, never two partial ones.
        HWND bar = nullptr;
        while ((bar = FindWindowExW(parent, bar, L"wui.unibar.Bar", nullptr))) {
            if (GetWindowThreadProcessId(bar, nullptr) != thread)
                continue;
            auto actions = FindWindowExW(bar, nullptr, L"wui.unibar.Toolbar", nullptr);
            auto form = FindWindowExW(bar, nullptr, L"xui::TForm", nullptr);
            if (actions && form && GetWindowThreadProcessId(actions, nullptr) == thread &&
                GetWindowThreadProcessId(form, nullptr) == thread)
                return true;
        }
        return false;
    };
    if (matches(window))
        return true;
    for (auto band = GetWindow(window, GW_CHILD); band; band = GetWindow(band, GW_HWNDNEXT))
        if (GetWindowThreadProcessId(band, nullptr) == thread && matches(band))
            return true;
    return false;
}
inline bool XuiCandidate(HWND window) {
    if (!XuiStyle(window))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    if (pid != GetCurrentProcessId())
        return XuiTree(window);
    // During WM_CREATE the children may not exist yet. Only an already
    // loaded WUI runtime can defer this probe to the one-shot show hook.
    // The adapter still requires the live hierarchy before claiming a frame.
    return GetModuleHandleW(L"vmwarewui.dll") != nullptr;
}

// VCL installs a process-specific Delphi atom and a ControlOfs atom
// on its HWND controls. The suffix is runtime-specific. Do not read the
// object addresses stored in the properties or depend on a Delphi ABI.
inline bool VclShape(HWND window, std::wstring_view cls) {
    if (cls.size() < 2 || cls.front() != L'T' || cls == L"TApplication")
        return false;
    constexpr DWORD mask = WS_CHILD | WS_CAPTION | WS_SYSMENU;
    return (GetWindowLongW(window, GWL_STYLE) & mask) == (WS_CAPTION | WS_SYSMENU);
}
inline bool VclReady(HWND window) {
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    wchar_t key[16]{};
    swprintf_s(key, L"Delphi%08lX", pid);
    if (!GetPropW(window, key))
        return false;
    bool found = false;
    EnumPropsExW(
        window,
        [](HWND, LPWSTR name, HANDLE, ULONG_PTR context) -> int {
            wchar_t atom[64]{};
            if (IS_INTRESOURCE(name)) {
                if (!GlobalGetAtomNameW(LOWORD(name), atom, ARRAYSIZE(atom)))
                    return TRUE;
                name = atom;
            }
            constexpr std::wstring_view prefix = L"ControlOfs";
            std::wstring_view value(name);
            if (!value.starts_with(prefix))
                return TRUE;
            value.remove_prefix(prefix.size());
            if (value.size() < 16 || value.size() > 24 ||
                value.find_first_not_of(L"0123456789abcdefABCDEF") != value.npos)
                return TRUE;
            *reinterpret_cast<bool *>(context) = true;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}
inline bool VclCandidate(HWND window, std::wstring_view cls) {
    if (!VclShape(window, cls))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    // Object creation can precede registration of the two atoms. A
    // deferred request cannot attach unless both exist at show time.
    return (pid == GetCurrentProcessId() && !IsWindowVisible(window)) || VclReady(window);
}

// A single text surface may start with its vertical scroll bar hidden.
// Subsequent search controls and scroll bar changes are client state.
inline bool ScrollTextFrame(HWND window) {
    constexpr DWORD required = WS_OVERLAPPEDWINDOW;
    constexpr DWORD mask = required | WS_POPUP | WS_CHILD | WS_HSCROLL;
    return (GetWindowLongW(window, GWL_STYLE) & mask) == required && !GetWindow(window, GW_OWNER) &&
           !GetWindow(window, GW_CHILD) && !GetMenu(window) && !GetClassLongPtrW(window, GCLP_HBRBACKGROUND) &&
           GetClassLongPtrW(window, GCLP_HCURSOR) == ULONG_PTR(LoadCursorW(nullptr, IDC_IBEAM));
}
inline bool PtyRuntime() {
    auto runtime = GetModuleHandleW(L"msys-2.0.dll");
    if (!runtime)
        runtime = GetModuleHandleW(L"cygwin1.dll");
    return runtime && GetProcAddress(runtime, "forkpty") && GetProcAddress(runtime, "cygwin_internal");
}
inline bool PtyCandidate(HWND window) {
    if (!ScrollTextFrame(window))
        return false;
    DWORD pid{};
    if (!GetWindowThreadProcessId(window, &pid))
        return false;
    // Automatic discovery checks the loaded POSIX runtime on the window
    // thread. Never load a runtime into the target or inspect its terminal.
    if (pid != GetCurrentProcessId())
        return true;
    return PtyRuntime();
}
// Registered PTY options dialogs build their property pages dynamically.
// The tree and the cancel command survive page switches. Do not depend on
// transient editors, localized labels, the terminal class or its menu.
inline bool PtyOptions(HWND h, bool pending) {
    constexpr DWORD frame = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT;
    constexpr DWORD mask = frame | WS_CHILD | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | DS_CONTROL;
    if ((GetWindowLongW(h, GWL_STYLE) & mask) != frame || !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) ||
        GetMenu(h))
        return false;
    const auto extra = GetClassLongW(h, GCL_CBWNDEXTRA);
    if (extra != DLGWINDOWEXTRA + 2 * sizeof(void *) && extra != DLGWINDOWEXTRA + 2 * sizeof(DWORD))
        return false;
    const auto owner = GetWindow(h, GW_OWNER);
    DWORD pid{};
    const auto thread = GetWindowThreadProcessId(h, &pid);
    if (!owner || !thread || GetWindowThreadProcessId(owner, nullptr) != thread || GetWindow(owner, GW_OWNER) ||
        (pid == GetCurrentProcessId() && !PtyRuntime()))
        return false;
    if (pending && pid == GetCurrentProcessId() && !IsWindowVisible(h))
        return true;
    const auto tree = FindWindowExW(h, nullptr, L"SysTreeView32", nullptr);
    const auto cancel = GetDlgItem(h, IDCANCEL);
    wchar_t name[24]{};
    return tree && cancel && GetParent(cancel) == h && GetWindowThreadProcessId(tree, nullptr) == thread &&
           GetWindowThreadProcessId(cancel, nullptr) == thread && GetClassNameW(cancel, name, ARRAYSIZE(name)) &&
           !wcscmp(name, L"Button");
}

// Custom WiX bootstrappers register their own top-level class. ThmUtil
// registers both control classes before it creates that window, even when
// a WS_VISIBLE frame has no children yet. Only inspect the fixed BA frame.
inline bool ThemeCandidate(HWND window) {
    constexpr DWORD mask =
        WS_CHILD | WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if ((GetWindowLongW(window, GWL_STYLE) & mask) != (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX) || GetMenu(window))
        return false;
    DWORD pid{};
    const DWORD thread = GetWindowThreadProcessId(window, &pid);
    if (!thread)
        return false;
    constexpr auto imageClass = L"ThemeStaticOwnerDraw";
    if (pid != GetCurrentProcessId()) {
        // Class registrations are local to the UI process. Use a direct
        // child for discovery only. The window thread verifies the module.
        const auto image = FindWindowExW(window, nullptr, imageClass, nullptr);
        return image && GetWindowThreadProcessId(image, nullptr) == thread;
    }
    const auto module = reinterpret_cast<HINSTANCE>(GetClassLongPtrW(window, GCLP_HMODULE));
    WNDCLASSW image{}, link{};
    return module && GetClassInfoW(module, imageClass, &image) && image.hInstance == module &&
           GetClassInfoW(module, L"ThemeHyperLink", &link);
}

// Both classic and modern NSIS pages run inside a non-modal-frame
// system dialog. A minimizing caption alone does not identify a wizard.
inline bool PageWizardStyle(DWORD style) {
    constexpr DWORD required = WS_POPUP | WS_SYSMENU | DS_CENTER | DS_SETFONT;
    constexpr DWORD rejected = WS_CHILD | WS_THICKFRAME | WS_MAXIMIZEBOX | DS_MODALFRAME | DS_CONTROL;
    return (style & (required | rejected)) == required;
}
inline bool PageWizardBody(HWND window) {
    if (!GetWindowLongPtrW(window, DWLP_DLGPROC))
        return false;
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    auto control = [&](int id, const wchar_t *type) -> HWND {
        const auto child = GetDlgItem(window, id);
        wchar_t name[32]{};
        return child && GetParent(child) == window && GetWindowThreadProcessId(child, nullptr) == thread &&
                       GetClassNameW(child, name, ARRAYSIZE(name)) && !_wcsicmp(name, type)
                   ? child
                   : nullptr;
    };
    // IDC_CHILDRECT and the branding label belong to the outer template,
    // independent of page creation, localization or navigation visibility.
    const auto page = control(1018, L"Static");
    if (!page || (GetWindowLongW(page, GWL_STYLE) & SS_TYPEMASK) != SS_BLACKRECT || !control(1028, L"Static"))
        return false;
    for (int id : {IDOK, IDCANCEL, 3}) {
        const auto button = control(id, L"Button");
        if (!button)
            return false;
        const auto type = GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK;
        if (type != BS_PUSHBUTTON && type != BS_DEFPUSHBUTTON)
            return false;
    }
    return true;
}

// These are toolkit window classes, never process names or localized titles.
// Give the dialog manager and VCL a chance to create their children before
// committing to an otherwise ordinary top-level system frame.
inline bool ConsoleFrame(HWND window) {
    constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_OVERLAPPEDWINDOW;
    return (GetWindowLongW(window, GWL_STYLE) & mask) == WS_OVERLAPPEDWINDOW && !GetWindow(window, GW_OWNER) &&
           !GetWindow(window, GW_CHILD) && !GetMenu(window);
}
// Inno task dialogs put the command buttons and the body in distinct
// stacks. Ordinary VCL forms can share the root class name, so leave
// those on the generic VCL path unless the native hierarchy is present.
inline bool TaskPromptBody(HWND root, HWND *stacks = nullptr, HWND retiring = nullptr) {
    const auto tid = GetWindowThreadProcessId(root, nullptr);
    HWND commands{}, body{};
    for (HWND panel{}; (panel = FindWindowExW(root, panel, L"TPanel", nullptr));) {
        if (GetWindowThreadProcessId(panel, nullptr) != tid)
            continue;
        auto stack = FindWindowExW(panel, nullptr, L"TStackPanel", nullptr);
        if (stack && stack == retiring)
            stack = FindWindowExW(panel, stack, L"TStackPanel", nullptr);
        if (!stack || GetWindowThreadProcessId(stack, nullptr) != tid)
            continue;
        const auto text = FindWindowExW(stack, nullptr, L"TNewStaticText", nullptr);
        const auto button = FindWindowExW(stack, nullptr, L"TNewButton", nullptr);
        if (text && GetWindowThreadProcessId(text, nullptr) == tid)
            body = stack;
        else if (button && GetWindowThreadProcessId(button, nullptr) == tid)
            commands = stack;
        if (commands && body) {
            if (stacks) {
                stacks[0] = commands;
                stacks[1] = body;
            }
            return true;
        }
    }
    return false;
}
inline Role Classify(std::wstring_view name, HWND window) {
    if (name == L"ConsoleWindowClass")
        return Role::Console;
    if (name == L"#32770")
        return PageWizardStyle(GetWindowLongW(window, GWL_STYLE)) ? Role::PageWizard : Role::Dialog;
    if (name.starts_with(L"bosa_sdm_"))
        return Role::Sdm;
    if (name == L"NUIDialog")
        return Role::Nui;
    if (name == L"WixStdBA")
        return Role::Theme;
    if (name == L"TWizardForm")
        return Role::Wizard;
    if (name == L"TTaskDialogForm" && TaskPromptBody(window))
        return Role::TaskPrompt;
    if (name == L"TNewDiskForm" || name == L"TSelectFolderForm" || name == L"TSelectLanguageForm" ||
        name == L"TUninstallProgressForm" || name == L"TUninstSharedFileForm" || name == L"TUninstallSharedFileForm")
        return Role::Prompt;
    if (name == L"SunAwtFrame")
        return Role::AwtFrame;
    if (name == L"SunAwtDialog")
        return Role::AwtDialog;
    if (name == L"TkTopLevel")
        return Role::Tk;
    if (name.starts_with(L"WindowsForms10.Window."))
        return Role::Forms;
    return Role::None;
}
inline bool SystemDialog(Role role) {
    return role == Role::Dialog || role == Role::Sdm || role == Role::Nui;
}
inline bool Fixed(Role role) {
    return SystemDialog(role) || role == Role::Theme || role == Role::Wizard || role == Role::PageWizard ||
           role == Role::Prompt || role == Role::TaskPrompt;
}
// The Common Item Dialog can resize even though its only title command
// is Close. A thick frame alone cannot identify a file picker.
inline bool PickerStyle(DWORD style) {
    constexpr DWORD mask =
        WS_CHILD | WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | DS_MODALFRAME | DS_CONTROL;
    return (style & mask) == (WS_POPUP | WS_SYSMENU | WS_THICKFRAME | DS_MODALFRAME);
}
// Some dialog managers apply WS_EX_DLGMODALFRAME directly, without
// DS_MODALFRAME in the resource. Only the prompt path accepts that form.
inline bool ResizableDialogStyle(HWND window, DWORD style) {
    return PickerStyle(style) ||
           (PickerStyle(style | DS_MODALFRAME) && (style & DS_SETFONT) &&
            (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) && GetWindow(window, GW_OWNER));
}
inline bool DialogProcedure(LONG_PTR proc, const wchar_t *library) {
    // Resolve the dialog procedure itself. Common Controls 5 and 6 can
    // coexist in one process, so checking a loaded module is insufficient.
    HMODULE module{};
    wchar_t path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(proc), &module))
        return false;
    const auto n = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!n || n == ARRAYSIZE(path))
        return false;
    const auto name = wcsrchr(path, L'\\');
    return name && !_wcsicmp(name + 1, library);
}
// MB_SYSTEMMODAL uses DS_SYSMODAL without DS_MODALFRAME. The dialog
// procedure and its controls become available only after creation.
inline bool SystemAlertStyle(HWND window, DWORD style) {
    constexpr DWORD required = WS_POPUP | WS_SYSMENU | DS_SYSMODAL | DS_SETFONT | DS_NOIDLEMSG;
    constexpr DWORD excluded = WS_CHILD | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | DS_CONTROL | DS_MODALFRAME;
    return (style & (required | excluded)) == required && (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOPMOST);
}
// A resizable Yes/No prompt can share the file picker's frame bits.
// Match its direct controls, including hidden optional actions, without
// depending on the owner framework or localized labels.
inline bool ResizableChoicePrompt(HWND window) {
    const auto owner = GetWindow(window, GW_OWNER);
    const auto thread = GetWindowThreadProcessId(window, nullptr);
    if (!owner || GetWindowThreadProcessId(owner, nullptr) != thread ||
        !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME))
        return false;
    bool yes = false, no = false, text = false;
    for (auto child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        if (GetWindowThreadProcessId(child, nullptr) != thread || !GetClassNameW(child, name, ARRAYSIZE(name)))
            return false;
        const DWORD style = GetWindowLongW(child, GWL_STYLE);
        if (!wcscmp(name, L"Static")) {
            if ((style & WS_VISIBLE) && (style & SS_TYPEMASK) <= SS_RIGHT)
                text = true;
        } else if (!wcscmp(name, L"Button")) {
            const auto kind = style & BS_TYPEMASK;
            if (kind != BS_PUSHBUTTON && kind != BS_DEFPUSHBUTTON && kind != BS_OWNERDRAW)
                return false;
            if (!(style & WS_VISIBLE))
                continue;
            const int id = GetDlgCtrlID(child);
            if (id == IDYES && !yes)
                yes = true;
            else if (id == IDNO && !no)
                no = true;
            else
                return false;
        } else
            return false;
    }
    return yes && no && text;
}
// A common-control property sheet can remove DS_MODALFRAME in
// PSCB_PRECREATE. Its own dialog proc and the standard control IDs remain.
// Never send PSM_* probes to an unknown or cross-thread dialog.
inline bool CommonTabSheet(HWND h, DWORD style) {
    constexpr DWORD required = WS_POPUP | WS_SYSMENU;
    constexpr DWORD excluded = WS_CHILD | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | DS_CONTROL | DS_MODALFRAME;
    constexpr DWORD exMask =
        WS_EX_CONTROLPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    if ((style & (required | excluded)) != required || (GetWindowLongW(h, GWL_EXSTYLE) & exMask) != WS_EX_CONTROLPARENT)
        return false;
    DWORD pid{};
    const DWORD thread = GetWindowThreadProcessId(h, &pid);
    if (!thread ||
        (pid == GetCurrentProcessId() && !DialogProcedure(GetWindowLongPtrW(h, DWLP_DLGPROC), L"comctl32.dll")))
        return false;
    const auto tabs = GetDlgItem(h, 0x3020); // standard property sheet tab control
    if (!tabs || FindWindowExW(h, nullptr, WC_TABCONTROLW, nullptr) != tabs ||
        FindWindowExW(h, tabs, WC_TABCONTROLW, nullptr) || GetWindowThreadProcessId(tabs, nullptr) != thread ||
        (GetWindowLongW(tabs, GWL_STYLE) & (WS_CHILD | TCS_OWNERDRAWFIXED)) != WS_CHILD)
        return false;
    for (int id : {IDOK, IDCANCEL}) {
        const auto button = GetDlgItem(h, id);
        wchar_t cls[16]{};
        if (!button || GetWindowThreadProcessId(button, nullptr) != thread ||
            !GetClassNameW(button, cls, ARRAYSIZE(cls)) || _wcsicmp(cls, WC_BUTTONW) ||
            (GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK) > BS_DEFPUSHBUTTON)
            return false;
    }
    return true;
}
inline bool DialogReady(HWND window) {
    auto proc = GetWindowLongPtrW(window, DWLP_DLGPROC);
    if (!proc || !GetWindow(window, GW_CHILD))
        return false;
    const DWORD style = GetWindowLongW(window, GWL_STYLE);
    if (CommonTabSheet(window, style)) {
        auto page = FindWindowExW(window, nullptr, L"#32770", nullptr);
        constexpr DWORD mask = WS_CHILD | WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_CONTROL;
        return page && GetWindowThreadProcessId(page, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
               (GetWindowLongW(page, GWL_STYLE) & mask) == (WS_CHILD | DS_CONTROL);
    }
    if (SystemAlertStyle(window, style))
        return DialogProcedure(proc, L"user32.dll") && FindWindowExW(window, nullptr, L"Button", nullptr) &&
               FindWindowExW(window, nullptr, L"Static", nullptr);
    if (ResizableDialogStyle(window, style)) {
        if (ResizableChoicePrompt(window))
            return true;
        if (!PickerStyle(style))
            return false;
        if (!GetDlgItem(window, IDOK) || !GetDlgItem(window, IDCANCEL))
            return false;
        // SHBrowseForFolder uses shell32's tree host. The Explorer-style
        // OPENFILENAME dialog with a hook has a native folder view and an
        // application-owned child dialog. Leave both clients intact.
        if (FindWindowExW(window, nullptr, L"SHBrowseForFolder ShellNameSpace Control", nullptr))
            return DialogProcedure(proc, L"shell32.dll");
        return (FindWindowExW(window, nullptr, L"DUIViewWndClassName", nullptr) ||
                FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr)) &&
               DialogProcedure(proc, L"comdlg32.dll");
    }
    if (auto content = FindWindowExW(window, nullptr, L"DirectUIHWND", nullptr)) {
        if (GetWindow(window, GW_CHILD) != content || GetWindow(content, GW_HWNDNEXT))
            return false;
        if (DialogProcedure(proc, L"comctl32.dll"))
            return true;
        // Shell IProgressDialog builds its DirectUI body at runtime. The
        // optional minimize box belongs to USER32, not the progress view.
        constexpr DWORD progress = WS_POPUP | DS_CENTER | DS_NOIDLEMSG | DS_MODALFRAME | DS_SETFONT | DS_FIXEDSYS;
        if (GetDlgCtrlID(content) ||
            GetWindowThreadProcessId(content, nullptr) != GetWindowThreadProcessId(window, nullptr) ||
            !DialogProcedure(proc, L"shell32.dll"))
            return false;
        if ((style & progress) == progress)
            return true;
        // The file comparison sheet has no DS_CENTER. Its owner keeps the
        // conflict choices and may already have surrendered its caption.
        constexpr DWORD compare = WS_POPUP | WS_CLIPSIBLINGS | DS_MODALFRAME | DS_SETFONT | DS_SETFOREGROUND;
        if ((style & (compare | WS_MINIMIZEBOX)) != compare)
            return false;
        const auto owner = GetWindow(window, GW_OWNER);
        DWORD pid{};
        wchar_t name[32]{};
        return owner && GetWindowThreadProcessId(owner, &pid) && pid == GetCurrentProcessId() &&
               GetClassNameW(owner, name, ARRAYSIZE(name)) && !wcscmp(name, OperationStatusClass);
    }
    return true;
}
inline bool FixedStyle(HWND window, DWORD style, Role role) {
    if (!(style & WS_SYSMENU) || (style & WS_CHILD))
        return false;
    if (style & WS_MAXIMIZEBOX)
        return role == Role::Sdm && (style & (WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX)) == (WS_POPUP | WS_THICKFRAME);
    if (role == Role::Nui || role == Role::Sdm)
        return (style & (WS_POPUP | WS_MINIMIZEBOX)) == WS_POPUP;
    // WizardResizable changes bsSingle to bsSizeable without adding
    // Maximize. Ready still requires the notebook and buttons.
    if ((style & WS_THICKFRAME) && role != Role::Wizard)
        return false;
    if (role == Role::PageWizard)
        return PageWizardStyle(style);
    if (role == Role::Dialog) {
        if ((style & (DS_MODALFRAME | DS_CONTROL)) != DS_MODALFRAME)
            return SystemAlertStyle(window, style) || CommonTabSheet(window, style);
        if (style & WS_POPUP)
            return true;
        // Some owned dialog templates use an overlapped modal frame.
        // Exclude standalone windows, resizable sheets and embedded pages.
        const auto owner = GetWindow(window, GW_OWNER);
        return owner && !(style & WS_MINIMIZEBOX) && (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) &&
               GetWindowThreadProcessId(owner, nullptr) == GetWindowThreadProcessId(window, nullptr);
    }
    return Fixed(role);
}
inline bool Ready(HWND window, Role role) {
    if (GetMenu(window))
        return false;
    switch (role) {
    case Role::Dialog:
        return DialogReady(window);
    case Role::Nui: {
        // Separate modal frame, never a document ribbon or embedded page.
        const auto content = FindWindowExW(window, nullptr, L"NetUIHWND", nullptr);
        return content && (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) &&
               GetWindow(window, GW_CHILD) == content && !GetWindow(content, GW_HWNDNEXT) &&
               GetWindowThreadProcessId(content, nullptr) == GetWindowThreadProcessId(window, nullptr);
    }
    case Role::Sdm: {
        const auto owner = GetWindow(window, GW_OWNER);
        return owner && GetWindowThreadProcessId(owner, nullptr) == GetWindowThreadProcessId(window, nullptr) &&
               (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_DLGMODALFRAME) &&
               !FindWindowExW(window, nullptr, L"NetUIHWND", nullptr);
    }
    case Role::PageWizard:
        return PageWizardBody(window);
    case Role::Wizard:
        return FindWindowExW(window, nullptr, L"TNewNotebook", nullptr) &&
               FindWindowExW(window, nullptr, L"TNewButton", nullptr);
    case Role::TaskPrompt:
        return true; // Classify already verified both stacks.
    case Role::Prompt:
        return FindWindowExW(window, nullptr, L"TNewButton", nullptr) != nullptr;
    case Role::Theme:
        // ThmUtil may build all controls after a WS_VISIBLE CreateWindowEx.
        return true;
    default:
        return false;
    }
}
} // namespace styler::native_frame
