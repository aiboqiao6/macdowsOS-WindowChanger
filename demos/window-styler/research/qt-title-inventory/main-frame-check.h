#pragma once
#include "../../adapter-api.h"
#include <oleacc.h>
#include <initializer_list>

// Observe the layout allocated by USER32. Only the test reads positions.
inline bool QtFrameReady(HWND window, std::initializer_list<UINT> ids, int businessItems = 0) {
    using namespace styler;
    const auto bar = GetMenu(window);
    const int count = int(ids.size());
    if (!bar || GetMenuItemCount(bar) != count + businessItems || IsOriginalTitlePending(window) ||
        GetPropW(window, InlineProperty) != reinterpret_cast<HANDLE>(301) ||
        (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) != WS_BORDER) return false;
    const bool rtl = (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    RECT frame{}, previous{};
    if (!GetWindowRect(window, &frame)) return false;
    for (int i = 0; i < count; ++i) {
        const int index = rtl ? count-1-i : i;
        RECT r{};
        if (GetMenuItemID(bar,index) != ids.begin()[i] || !GetMenuItemRect(window,bar,index,&r) ||
            IsRectEmpty(&r) || (i && (r.top != previous.top || r.left < previous.right))) return false;
        if (!i && (r.left < frame.left ||
            r.left-frame.left > GetSystemMetricsForDpi(SM_CXMENUSIZE,GetDpiForWindow(window)))) return false;
        previous = r;
    }
    TITLEBARINFOEX state{sizeof(state)};
    SendMessageW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&state));
    constexpr DWORD retired = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
    for (int i : {2,3,5})
        if ((state.rgstate[i] & retired) != retired) return false;
    return true;
}

inline bool QtMainFrameReady(HWND window, int businessItems = 0) {
    return QtFrameReady(window, {0xefa0, 0xefa1, 0xefa2, 0xefa3}, businessItems);
}

inline bool QtDialogFrameReady(HWND window) {
    const auto ex = GetWindowLongW(window, GWL_EXSTYLE);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_CONTEXTHELP)) == WS_EX_TOOLWINDOW) {
        RECT body{};
        if (!GetClientRect(window, &body)) return false;
        if (body.right >= 5 * MulDiv(20, GetDpiForWindow(window), 96))
            return QtMainFrameReady(window) &&
                   (GetMenuState(GetMenu(window), 0xefa1, MF_BYCOMMAND) & MFS_DISABLED) &&
                   (GetMenuState(GetMenu(window), 0xefa2, MF_BYCOMMAND) & MFS_DISABLED);
    }
    if (!(ex & WS_EX_CONTEXTHELP))
        return QtFrameReady(window, {0xefa0, 0xefa3});
    const auto bar = GetMenu(window);
    return QtFrameReady(window, {0xefa0, 0xefa1, 0xefa2, 0xefa3, 0xefa4}) &&
           (GetMenuState(bar, 0xefa1, MF_BYCOMMAND) & MFS_DISABLED) &&
           (GetMenuState(bar, 0xefa2, MF_BYCOMMAND) & MFS_DISABLED) &&
           !(GetMenuState(bar, 0xefa4, MF_BYCOMMAND) & MFS_DISABLED);
}

inline bool QtMainFrameReturned(HWND window, HMENU source = nullptr) {
    return IsWindow(window) && GetMenu(window) == source && !GetPropW(window, styler::InlineProperty) &&
        !GetPropW(window, styler::chrome::OriginalTitleProperty) &&
        (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
}
