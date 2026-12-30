#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <string_view>
#include <tlhelp32.h>

namespace styler::measured {
inline constexpr UINT_PTR Id = 303;
enum class Family {
    None,
    Views,
    Ribbon,
    FixedPages,
    ClientRow,
    OwnedClose,
    FlutterPanel,
    WebPair,
    SystemIsland,
    ComposedFrame,
    PicturePages,
    CoveredIsland,
    SkinDots,
    IconicViews,
    PageCaption,
    SingleBridge,
    WebCaption,
    DialogBand,
    FixedViews,
    IconicFixedViews,
    IconicIsland
};

inline constexpr bool PendingRestore(Family f) {
    return f == Family::IconicViews || f == Family::IconicFixedViews || f == Family::IconicIsland;
}
inline constexpr bool RestoredFamily(Family before, Family after) {
    switch (before) {
    case Family::IconicViews: return after == Family::Views || after == Family::ClientRow;
    case Family::IconicFixedViews: return after == Family::FixedViews;
    case Family::IconicIsland: return after == Family::SystemIsland;
    default: return false;
    }
}

// Shared frames may keep a hidden spare title next to the live one.
// Never subclass an arbitrary sibling or a title on another UI thread.
inline HWND VisibleFrameTitle(HWND root) {
    const auto thread = GetWindowThreadProcessId(root, nullptr);
    HWND result{};
    for (HWND child = nullptr; (child = FindWindowExW(root, child, L"ApplicationFrameTitleBarWindow", nullptr));) {
        if (!IsWindowVisible(child))
            continue;
        if (result || !thread || GetWindowThreadProcessId(child, nullptr) != thread)
            return nullptr;
        result = child;
    }
    return result;
}

// A previously prepared DuiLib skin can still be alive after its XML was
// upgraded. Only admit a flat, client-drawn frame from the shared toolkit.
inline bool HasFlowSkin(HWND h, DWORD style) {
    const DWORD required = WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_SYSMENU;
    if ((style & (required | WS_CHILD | WS_CAPTION)) != required ||
        (GetWindowLongW(h, GWL_EXSTYLE) &
         (WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYOUTRTL)) ||
        GetWindow(h, GW_CHILD))
        return false;
    DWORD pid{};
    auto tid = GetWindowThreadProcessId(h, &pid);
    auto owner = GetWindow(h, GW_OWNER);
    if (!tid || (owner && (GetWindowThreadProcessId(owner, nullptr) != tid || GetWindow(owner, GW_OWNER))) ||
        (!owner && !(style & WS_MINIMIZEBOX)))
        return false;
    if (pid == GetCurrentProcessId())
        return GetModuleHandleW(L"DuiLib_ext.dll") || GetModuleHandleW(L"DuiLib.dll");
    HANDLE modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (modules == INVALID_HANDLE_VALUE)
        return false;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL ok = Module32FirstW(modules, &entry); ok; ok = Module32NextW(modules, &entry))
        if (!_wcsicmp(entry.szModule, L"DuiLib_ext.dll") || !_wcsicmp(entry.szModule, L"DuiLib.dll")) {
            found = true;
            break;
        }
    CloseHandle(modules);
    return found;
}
// A full-width page control below a client-drawn title already reserves
// the header. Inserting a USER32 row would push the page down again.
inline int ClientPageTop(HWND h) {
    const auto page = FindWindowExW(h, nullptr, L"TPageControl", nullptr);
    if (!page || GetMenu(h) || GetWindowThreadProcessId(page, nullptr) != GetWindowThreadProcessId(h, nullptr) ||
        !(GetWindowLongW(page, GWL_STYLE) & WS_VISIBLE) || (GetWindowLongW(h, GWL_STYLE) & WS_CHILD))
        return 0;
    for (auto child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        if (child != page && (GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE))
            return 0;
    RECT frame{}, client{}, body{};
    POINT origin{};
    const auto dpi = GetDpiForWindow(h);
    if (!dpi || !GetClientRect(h, &client) || !ClientToScreen(h, &origin) ||
        !GetWindowRect(h, &frame) || !GetWindowRect(page, &body) ||
        origin.y - frame.top > GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                                  GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) ||
        body.left != origin.x || body.right != origin.x + client.right ||
        body.bottom != origin.y + client.bottom || body.bottom <= body.top)
        return 0;
    const int top = body.top - origin.y;
    return top > 0 && top < client.bottom ? top : 0;
}
inline Family Candidate(HWND h, HWND *cover = nullptr) {
    if (!IsWindowVisible(h))
        return Family::None;
    constexpr DWORD features = WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const DWORD style = GetWindowLongW(h, GWL_STYLE);
    auto menu = GetMenu(h);
    if (IsIconic(h)) {
        // Only retain a restore request. A minimized compositor has no
        // usable client geometry and its renderer may have gone away.
        wchar_t name[128]{};
        if (menu || GetWindow(h, GW_OWNER) ||
            (style & (WS_CAPTION | WS_MINIMIZEBOX | WS_CHILD | WS_DISABLED)) != (WS_CAPTION | WS_MINIMIZEBOX) ||
            (GetWindowLongW(h, GWL_EXSTYLE) &
             (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED | WS_EX_TRANSPARENT)))
            return Family::None;
        const bool full = (style & features) == features;
        const bool fixed = !(style & (WS_THICKFRAME | WS_MAXIMIZEBOX | WS_POPUP));
        if (!full && !fixed)
            return Family::None;
        // The compositor can park the children off screen while minimized.
        // Retain only a same-thread multi-site frame, never a single overlay.
        if ((style & WS_SYSMENU) && !(style & WS_POPUP)) {
            auto input = FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
            const DWORD thread = GetWindowThreadProcessId(h, nullptr);
            if (input && thread && IsWindowVisible(input) && GetWindowThreadProcessId(input, nullptr) == thread &&
                !FindWindowExW(h, input, L"InputNonClientPointerSource", nullptr) &&
                !FindWindowExW(h, nullptr, L"ReunionWindowingCaptionControls", nullptr)) {
                unsigned sites{};
                for (HWND site = nullptr;
                     (site = FindWindowExW(h, site, L"Microsoft.UI.Content.DesktopChildSiteBridge", nullptr));) {
                    if (GetWindowThreadProcessId(site, nullptr) != thread)
                        return Family::None;
                    if (IsWindowVisible(site))
                        ++sites;
                }
                if (sites >= 2)
                    return Family::IconicIsland;
            }
        }
        if (!GetClassNameW(h, name, ARRAYSIZE(name)) || !std::wstring_view(name).starts_with(L"Chrome_WidgetWin_"))
            return Family::None;
        if (fixed && (style & (WS_SYSMENU | WS_CLIPSIBLINGS)) != WS_CLIPSIBLINGS)
            return Family::None;
        if (auto proxy = FindWindowExW(h, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr); full && proxy)
            return GetWindowThreadProcessId(proxy, nullptr) == GetWindowThreadProcessId(h, nullptr)
                       ? Family::IconicViews
                       : Family::None;
        auto surface = FindWindowExW(h, nullptr, L"Intermediate D3D Window", nullptr);
        return surface && IsWindowVisible(surface) && !IsWindowEnabled(surface) &&
                       (GetWindowLongW(surface, GWL_EXSTYLE) & WS_EX_TRANSPARENT)
                   ? (fixed ? Family::IconicFixedViews : Family::IconicViews)
                   : Family::None;
    }
    // Fixed page controls with a separate, full-height graphic sidebar.
    constexpr DWORD pageStyle = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    if (!GetWindow(h, GW_OWNER) && (!menu || GetMenuItemCount(menu) == 0) &&
        (style & (pageStyle | WS_CHILD | WS_MAXIMIZEBOX | WS_THICKFRAME)) == pageStyle &&
        !(GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED)) &&
        FindWindowExW(h, nullptr, L"CPageControl", nullptr) && FindWindowExW(h, nullptr, L"_EL_ShapeBox", nullptr) &&
        FindWindowExW(h, nullptr, L"_EL_PicBox", nullptr))
        return Family::PicturePages;
    if (menu)
        return Family::None;
    // The view covers even the nominal system caption. A compact panel
    // can use a regular redirected surface instead of a layered window.
    constexpr DWORD panel = WS_CAPTION | WS_SYSMENU | WS_CLIPSIBLINGS;
    if ((style & (panel | features | WS_CHILD | WS_POPUP | WS_DISABLED)) == panel &&
        !GetWindow(h, GW_OWNER) &&
        !(GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL |
                                          WS_EX_TRANSPARENT | WS_EX_CONTEXTHELP | WS_EX_NOREDIRECTIONBITMAP))) {
        HWND view = FindWindowExW(h, nullptr, L"FLUTTERVIEW", nullptr);
        RECT frame{}, area{};
        BYTE alpha{};
        DWORD flags{};
        if (view && GetWindow(h, GW_CHILD) == view && !GetWindow(view, GW_HWNDNEXT) &&
            GetWindowThreadProcessId(view, nullptr) == GetWindowThreadProcessId(h, nullptr) &&
            IsWindowEnabled(view) && IsWindowVisible(view) && !GetWindow(view, GW_CHILD) &&
            ((GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYERED)
                 ? GetLayeredWindowAttributes(h, nullptr, &alpha, &flags) && flags == LWA_ALPHA && alpha == 255
                 : (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_WINDOWEDGE) != 0) &&
            GetWindowRect(h, &frame) && GetWindowRect(view, &area) && area.left == frame.left &&
            area.top == frame.top && abs(area.right - frame.right) <= 1 && abs(area.bottom - frame.bottom) <= 1)
            return Family::FlutterPanel;
    }
    if ((style & (WS_POPUP | WS_CAPTION | WS_CHILD | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN |
                  WS_CLIPSIBLINGS | WS_DISABLED | WS_MAXIMIZEBOX)) ==
        (WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS) && !GetWindow(h, GW_OWNER) &&
        !(GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT |
                                            WS_EX_LAYERED | WS_EX_LAYOUTRTL)) &&
        GetClassWord(h, GCW_ATOM) == 32770) {
        auto edit = GetWindow(h, GW_CHILD);
        RECT rc{};
        if (edit && !GetWindow(edit, GW_HWNDNEXT) && !GetWindow(edit, GW_CHILD) &&
            edit == FindWindowExW(h, nullptr, L"Edit", nullptr) &&
            GetWindowThreadProcessId(edit, nullptr) == GetWindowThreadProcessId(h, nullptr) &&
            GetWindowRect(edit, &rc) && IsRectEmpty(&rc))
            return Family::DialogBand;
    }
    if (HasFlowSkin(h, style))
        return Family::SkinDots;
    if (auto parent = GetWindow(h, GW_OWNER)) {
        // A borderless owned web dialog must have the same UI thread and
        // render stack as the independent frame. Never accept a nested popup.
        if (GetWindow(parent, GW_OWNER) || (style & (features | WS_CAPTION | WS_CHILD | WS_SYSMENU)) ||
            (GetWindowLongW(h, GWL_EXSTYLE) &
             (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED | WS_EX_TRANSPARENT)))
            return Family::None;
        const auto thread = GetWindowThreadProcessId(h, nullptr);
        wchar_t name[128]{};
        HWND view = FindWindowExW(h, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr);
        RECT a{}, b{};
        // The compositor can remove its proxy when the dialog loses focus.
        // In that case only admit a childless surface of the owner's class.
        const bool sameView = view && thread == GetWindowThreadProcessId(view, nullptr) && GetWindowRect(view, &a) &&
                              GetWindowRect(h, &b) && EqualRect(&a, &b);
        const bool direct =
            !GetWindow(h, GW_CHILD) && GetClassLongPtrW(h, GCW_ATOM) == GetClassLongPtrW(parent, GCW_ATOM);
        if ((sameView || direct) && thread == GetWindowThreadProcessId(parent, nullptr) &&
            GetClassNameW(h, name, ARRAYSIZE(name)) && std::wstring_view(name).starts_with(L"Chrome_WidgetWin_") &&
            Candidate(parent) == Family::ClientRow)
            return Family::OwnedClose;
        return Family::None;
    }
    // A fixed Chromium surface may drop its input proxy while inactive.
    // Require a full-client compositor. The row probe must still prove a
    // single close island separated from the adjacent application action.
    constexpr DWORD compact = WS_CAPTION | WS_MINIMIZEBOX | WS_CLIPSIBLINGS;
    if ((style & (compact | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CHILD | WS_POPUP)) == compact &&
        !(GetWindowLongW(h, GWL_EXSTYLE) &
          (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED | WS_EX_TRANSPARENT))) {
        wchar_t cls[128]{};
        auto surface = FindWindowExW(h, nullptr, L"Intermediate D3D Window", nullptr);
        RECT frame{}, content{};
        if (surface && IsWindowVisible(surface) && !IsWindowEnabled(surface) &&
            (GetWindowLongW(surface, GWL_EXSTYLE) & WS_EX_TRANSPARENT) &&
            GetClassNameW(h, cls, ARRAYSIZE(cls)) && std::wstring_view(cls).starts_with(L"Chrome_WidgetWin_") &&
            GetWindowRect(h, &frame) && GetWindowRect(surface, &content) && EqualRect(&frame, &content))
            return Family::FixedViews;
    }
    // Fixed, skinned property pages often put the commands directly in
    // the popup and swap dialog children below a client-drawn strip.
    constexpr DWORD fixed = WS_POPUP | WS_CLIPCHILDREN | WS_MINIMIZEBOX;
    if ((style & (fixed | WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX)) == fixed &&
        !(GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED))) {
        const auto thread = GetWindowThreadProcessId(h, nullptr);
        int pages = 0, visible = 0;
        for (HWND page = nullptr; (page = FindWindowExW(h, page, L"#32770", nullptr));) {
            if (GetWindowThreadProcessId(page, nullptr) != thread)
                return Family::None;
            ++pages;
            visible += IsWindowVisible(page) != FALSE;
        }
        if (pages >= 2 && visible == 1)
            return Family::FixedPages;
    }
    // Standalone, fixed-size borderless web surface. Both input and
    // composition children must span the client (allow DPI rounding).
    if ((style & (features | WS_CAPTION | WS_SYSMENU | WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS)) ==
            (WS_MINIMIZEBOX | WS_CLIPSIBLINGS) &&
        !(GetWindowLongW(h, GWL_EXSTYLE) &
          (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED | WS_EX_TRANSPARENT))) {
        wchar_t cls[128]{};
        const HWND view = FindWindowExW(h, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr);
        const HWND surface = FindWindowExW(h, nullptr, L"Intermediate D3D Window", nullptr);
        RECT frame{};
        auto full = [&](HWND child) {
            RECT r{};
            return GetWindowRect(child, &r) && abs(r.left - frame.left) <= 1 && abs(r.top - frame.top) <= 1 &&
                   abs(r.right - frame.right) <= 1 && abs(r.bottom - frame.bottom) <= 1;
        };
        if (view && surface && GetClassNameW(h, cls, ARRAYSIZE(cls)) &&
            std::wstring_view(cls).starts_with(L"Chrome_WidgetWin_") &&
            GetWindowThreadProcessId(view, nullptr) == GetWindowThreadProcessId(h, nullptr) &&
            !FindWindowExW(h, view, L"Chrome_RenderWidgetHostHWND", nullptr) && GetWindowRect(h, &frame) &&
            full(view) && full(surface))
            return Family::WebPair;
    }
    // A fixed XAML window can retain a disabled maximize command.
    // Admit only a standalone, interactive frame with separate sites.
    const bool fixedSites = (style & (WS_CAPTION | WS_SYSMENU | features | WS_CHILD | WS_POPUP)) ==
                                (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX) &&
                            IsWindowEnabled(h) && FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
    if ((!fixedSites && (style & (features | WS_CHILD | WS_CAPTION)) != (features | WS_CAPTION)) ||
        (GetWindowLongW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYOUTRTL | WS_EX_LAYERED)))
        return Family::None;
    wchar_t name[128]{};
    if (!GetClassNameW(h, name, ARRAYSIZE(name)))
        return Family::None;
    const auto tid = GetWindowThreadProcessId(h, nullptr);
    // Extended non-client frames with several independently laid out
    // XAML sites. Require the input owner, not an application classname.
    if (style & WS_SYSMENU) {
        auto same = [&](LPCWSTR kind) {
            auto child = FindWindowExW(h, nullptr, kind, nullptr);
            return child && GetWindowThreadProcessId(child, nullptr) == tid && IsWindowVisible(child);
        };
        if (!fixedSites && !(style & (WS_CHILD | WS_POPUP | WS_DISABLED)) &&
            same(L"WebViewCaptionButton") && same(L"WebViewTopBorder") && same(L"Chrome_WidgetWin_0")) {
            const auto buttons = FindWindowExW(h, nullptr, L"WebViewCaptionButton", nullptr);
            const auto border = FindWindowExW(h, nullptr, L"WebViewTopBorder", nullptr);
            const auto web = FindWindowExW(h, nullptr, L"Chrome_WidgetWin_0", nullptr);
            if (!(GetWindowLongW(buttons, GWL_EXSTYLE) & WS_EX_TRANSPARENT) ||
                !(GetWindowLongW(border, GWL_EXSTYLE) & WS_EX_TRANSPARENT) ||
                !IsWindowEnabled(buttons) || !IsWindowEnabled(web) ||
                !FindWindowExW(web, nullptr, L"Chrome_WidgetWin_0", nullptr))
                return Family::None;
            for (auto part = GetWindow(h, GW_CHILD); part; part = GetWindow(part, GW_HWNDNEXT))
                if (part != buttons && part != border && part != web && IsWindowVisible(part))
                    return Family::None;
            return Family::WebCaption;
        }
        if (!fixedSites && name[0] == L'T' && ClientPageTop(h))
            return Family::PageCaption;
        if (!fixedSites && std::wstring_view(name) == L"ApplicationFrameWindow" &&
            VisibleFrameTitle(h) && same(L"ApplicationFrameInputSinkWindow")) {
            auto core = FindWindowExW(h, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
            DWORD first{}, second{};
            GetWindowThreadProcessId(h, &first);
            if (core && IsWindowVisible(core) && GetWindowThreadProcessId(core, &second) && first != second)
                return Family::ComposedFrame;
        }
        if (same(L"InputNonClientPointerSource")) {
            int count = 0;
            HWND overlay{};
            bool hasRow = false;
            RECT captionRect{}, outer{};
            const bool haveButtons = GetWindowRect(h, &outer) &&
                SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &captionRect, sizeof(captionRect))) &&
                !IsRectEmpty(&captionRect);
            for (HWND child = nullptr;
                 (child = FindWindowExW(h, child, L"Microsoft.UI.Content.DesktopChildSiteBridge", nullptr));) {
                if (GetWindowThreadProcessId(child, nullptr) != tid)
                    return Family::None;
                if (!IsWindowVisible(child))
                    continue;
                RECT r{}, client{};
                POINT o{};
                if (!GetWindowRect(child, &r) || !GetClientRect(h, &client) || !ClientToScreen(h, &o))
                    return Family::None;
                if (IsWindowEnabled(child) && r.left <= o.x && r.top <= o.y && r.right >= o.x + client.right - 2 &&
                    r.bottom >= o.y + client.bottom - 2) {
                    if (overlay)
                        return Family::None;
                    overlay = child;
                    continue;
                }
                if (haveButtons && !IsRectEmpty(&r) && r.left > o.x && r.right <= o.x + client.right &&
                    r.top >= o.y && r.bottom < o.y + client.bottom &&
                    r.top < outer.top + captionRect.bottom && r.bottom > outer.top + captionRect.top)
                    hasRow = true;
                ++count;
            }
            // A modal site is a reason to defer, never evidence of a title by itself.
            if (overlay) {
                if (!count && !fixedSites && !(style & WS_POPUP) &&
                    same(L"Microsoft.UI.Content.DesktopChildSiteBridge")) {
                    auto buttons = FindWindowExW(h, nullptr, L"ReunionWindowingCaptionControls", nullptr);
                    auto input = FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
                    if (buttons && GetWindowThreadProcessId(buttons, nullptr) == tid &&
                        !FindWindowExW(h, buttons, L"ReunionWindowingCaptionControls", nullptr) &&
                        !FindWindowExW(h, input, L"InputNonClientPointerSource", nullptr)) {
                        for (auto item = GetWindow(h, GW_CHILD); item; item = GetWindow(item, GW_HWNDNEXT))
                            if (item != buttons && item != input && item != overlay && IsWindowVisible(item))
                                return Family::None;
                        return Family::SingleBridge;
                    }
                }
                if (!hasRow || count < 2)
                    return Family::None;
                if (cover)
                    *cover = overlay;
                return Family::CoveredIsland;
            }
            if (count >= 2)
                return Family::SystemIsland;
        }
    }
    if (fixedSites)
        return Family::None;
    if (std::wstring_view(name).starts_with(L"Chrome_WidgetWin_")) {
        auto renderer = FindWindowExW(h, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr);
        if (auto surface = FindWindowExW(h, nullptr, L"Intermediate D3D Window", nullptr)) {
            if (renderer && GetWindowThreadProcessId(renderer, nullptr) == tid)
                return Family::Views;
            // A compositor may be the only remaining child. It must be
            // transparent to input and span the client, including after resize.
            RECT view{}, client{};
            POINT origin{};
            if (!renderer && IsWindowVisible(surface) && (GetWindowLongW(surface, GWL_EXSTYLE) & WS_EX_TRANSPARENT) &&
                GetWindowRect(surface, &view) && GetClientRect(h, &client) && ClientToScreen(h, &origin) &&
                abs(view.left - origin.x) <= 1 && abs(view.top - origin.y) <= 1 &&
                abs(view.right - view.left - client.right) <= 1 && abs(view.bottom - view.top - client.bottom) <= 1)
                return Family::Views;
        }
        // Composited render hosts can keep the input proxy hidden after restore.
        // Require a same-thread, client-sized proxy and verify all three command islands below.
        if (renderer && GetWindowThreadProcessId(renderer, nullptr) == tid) {
            RECT view{}, client{};
            if (GetWindowRect(renderer, &view) && GetClientRect(h, &client) &&
                abs(view.right - view.left - client.right) <= 1 && abs(view.bottom - view.top - client.bottom) <= 1)
                return Family::ClientRow;
        }
    } else if (std::wstring_view(name).starts_with(L"Afx:") && (style & WS_SYSMENU)) {
        for (HWND child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            if (IsWindowVisible(child) && GetWindowThreadProcessId(child, nullptr) == tid &&
                GetClassNameW(child, name, ARRAYSIZE(name)) && std::wstring_view(name).starts_with(L"BCGPRibbonBar:"))
                return Family::Ribbon;
    }
    return Family::None;
}
} // namespace styler::measured
