#pragma once
#include <windows.h>

// UI thread only. These properties are equality tokens, never pointers to
// dereference. Only the host knows the element it passed to SetTitleBar.
namespace styler::tab_route {
inline constexpr wchar_t View[] = L"Macdows.WindowStyler.TabView.v1";
inline constexpr wchar_t Footer[] = L"Macdows.WindowStyler.TabFooter.v1";
inline constexpr wchar_t Ready[] = L"Macdows.WindowStyler.TabRouteReady.v1";
inline UINT Changed() {
    static const UINT id = RegisterWindowMessageW(L"Macdows.WindowStyler.TabRouteChanged.v1");
    return id;
}
inline bool Matches(HWND hwnd, HANDLE view, HANDLE footer) {
    return hwnd && view && footer && GetPropW(hwnd, View) == view && GetPropW(hwnd, Footer) == footer;
}
} // namespace styler::tab_route
