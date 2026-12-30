// Native WiX 3 theme host. No Burn engine, package actions or installer code.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <ole2.h>
#include <oleacc.h>
#include <commctrl.h>
#include <dutil.h>
#include <locutil.h>
#include <thmutil.h>
#include <cstdio>
#include <cwchar>
#include "../../adapter-api.h"

static styler::AdapterAttachV1 attach{};
static HWND owner{};
// Exercise the runtime signature without relying on the standard BA class.
static constexpr auto themeClass = L"CustomThemeFrame";
static bool titleReady(HWND w) {
    auto menu = GetMenu(w);
    TITLEBARINFOEX title{sizeof(title)};
    SendMessageW(w, WM_GETTITLEBARINFOEX, 0, LPARAM(&title));
    RECT red{}, yellow{}, text{};
    return (GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_BORDER &&
           (title.rgstate[5] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE)) ==
                (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE) &&
           GetMenuItemCount(menu)==3 && GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa1 &&
           GetMenuItemID(menu,2)==0xefa3 && GetMenuItemRect(w,menu,0,&red) && GetMenuItemRect(w,menu,1,&yellow) &&
           GetMenuItemRect(w,menu,2,&text) && red.left < red.right && red.right <= yellow.left &&
           yellow.right <= text.left && red.top == text.top;
}

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' " \
    "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    auto* theme = reinterpret_cast<THEME*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        theme = static_cast<THEME*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(theme));
    }
    return ThemeDefWindowProc(theme, w, msg, a, b);
}

struct Caption {
    DWORD style{};
    bool visible[6]{}, available[6]{};
    bool read(HWND w) {
        style = GetWindowLongW(w, GWL_STYLE);
        TITLEBARINFOEX title{sizeof(title)};
        SendMessageW(w, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&title));
        for (int i = 0; i < 6; ++i) {
            const auto& r = i ? title.rgrect[i] : title.rcTitleBar;
            const auto flags = title.rgstate[i];
            visible[i] = !(flags & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) && !IsRectEmpty(&r);
            available[i] = visible[i] && !(flags & STATE_SYSTEM_UNAVAILABLE);
        }
        return visible[0] && (style & WS_CAPTION)==WS_CAPTION;
    }
    bool same(const Caption& other) const {
        if (style != other.style) return false;
        for (int i = 0; i < 6; ++i)
            if (visible[i]!=other.visible[i] || available[i]!=other.available[i]) return false;
        return true;
    }
};

static bool inspect(PCWSTR file) {
    THEME* theme{};
    HRESULT hr = ThemeLoadFromFile(file, &theme);
    if (FAILED(hr)) {
        printf("load=0x%08lx\n", hr);
        return false;
    }
    HWND w = CreateWindowExW(0, themeClass, theme->sczCaption,
        attach ? (theme->dwStyle & ~WS_VISIBLE) : theme->dwStyle,
        CW_USEDEFAULT, CW_USEDEFAULT, theme->nWidth, theme->nHeight, HWND_DESKTOP, nullptr,
        GetModuleHandleW(nullptr), theme);
    if (!w) {
        printf("create=%lu\n",GetLastError());
        ThemeFree(theme);
        return false;
    }
    Caption before;
    const bool system = before.read(w);
    if (attach) {
        styler::AdapterContextV1 ctx{};
        ctx.window = w;
        ctx.owner = owner;
        ctx.adapterId = 301;
        if (!SetPropW(w,styler::RequestProperty,owner) || attach(&ctx)) {
            printf("attach failed\n");
            DestroyWindow(w);
            ThemeFree(theme);
            return false;
        }
        RemovePropW(w,styler::RequestProperty);
        ShowWindow(w,SW_SHOWNOACTIVATE);
    }
    hr = ThemeLoadControls(theme,w,nullptr,0);
    unsigned headers=0, commands=0, children=0, unassigned=0, shown=0, unchanged=0;
    if (SUCCEEDED(hr)) {
        for (DWORD i=0; i<theme->cControls; ++i) {
            auto& c = theme->rgControls[i];
            if (c.hWnd && IsChild(w,c.hWnd)) ++children;
            if (!c.wPageId) ++headers;
            if (c.type == THEME_CONTROL_TYPE_BUTTON && c.sczName &&
                (wcsstr(c.sczName,L"Close") || wcsstr(c.sczName,L"Cancel"))) {
                ++commands;
                if (!c.wPageId) ++unassigned;
            }
        }
        for (DWORD i=0; i<theme->cPages; ++i) {
            const auto& page = theme->rgPages[i];
            ThemeShowPage(theme,page.wId,SW_SHOW);
            UpdateWindow(w);
            Caption after;
            if (attach ? titleReady(w) : (after.read(w)==system && before.same(after))) ++unchanged;
            for (DWORD j=0; j<page.cControlIndices; ++j) {
                auto& c=theme->rgControls[page.rgdwControlIndices[j]];
                if (c.hWnd && IsWindowVisible(c.hWnd)) { ++shown; break; }
            }
            ThemeShowPage(theme,page.wId,SW_HIDE);
        }
    }
    printf("declared=%08lx actual=%08lx system=%d close=%d minimize=%d maximize=%d maxVisible=%d "
           "controlsHr=%08lx controls=%lu children=%u global=%u closeOrCancel=%u globalCloseOrCancel=%u "
           "pages=%lu shown=%u stable=%u\n",theme->dwStyle,before.style,system,
           before.available[5],before.available[2],before.available[3],before.visible[3],hr,theme->cControls,
           children,headers,commands,unassigned,theme->cPages,shown,unchanged);
    bool restored = true;
    if (attach) {
        Caption original;
        restored = SendMessageW(w,styler::DetachMessage(),WPARAM(owner),0)==styler::Acknowledged &&
            !GetMenu(w) && original.read(w) && original.available[2] && original.available[5] && !original.available[3];
        printf("layout=red+yellow restored=%d\n",restored);
    }
    const bool complete = restored && SUCCEEDED(hr) && theme->cControls && children==theme->cControls &&
        theme->cPages && shown==theme->cPages && unchanged==shown;
    DestroyWindow(w);
    ThemeUnloadControls(theme);
    ThemeFree(theme);
    return complete;
}

int wmain(int argc, wchar_t** argv) {
    wchar_t desktop[160]{};
    DWORD length{};
    constexpr wchar_t prefix[] = L"WindowChanger-StartupTest-Capture-";
    if (argc<2 || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,
        desktop,sizeof(desktop),&length) || wcsncmp(desktop,prefix,_countof(prefix)-1)) return 2;
    if (FAILED(OleInitialize(nullptr))) return 3;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES | ICC_LINK_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    if (FAILED(ThemeInitialize(GetModuleHandleW(nullptr)))) return 4;
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=proc;
    wc.lpszClassName=themeClass;
    if (!RegisterClassW(&wc)) return 5;
    bool ok=true;
    int start = 1;
    if (argc >= 4 && !wcscmp(argv[1], L"--layout")) {
        auto module = LoadLibraryW(argv[2]);
        if (!module) return 6;
        attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(module, "_MacdowsTitleLayoutAttachV1@4"));
        if (!attach) attach = reinterpret_cast<styler::AdapterAttachV1>(GetProcAddress(module,"MacdowsTitleLayoutAttachV1"));
        owner = CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
        if (!attach || !owner) return 7;
        start = 3;
    }
    for(int i=start;i<argc;i++) {
        printf("sample=%d ",i-start+1);
        ok=inspect(argv[i]) && ok;
        fflush(stdout);
    }
    if (owner) DestroyWindow(owner);
    UnregisterClassW(wc.lpszClassName,wc.hInstance);
    ThemeUninitialize();
    OleUninitialize();
    return ok ? 0 : 1;
}
