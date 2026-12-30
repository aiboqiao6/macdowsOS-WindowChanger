#pragma once
#include <windows.h>
#include <oleacc.h>
#include <commctrl.h>

namespace styler::caption_input {
// Call only while the replacement row owns the native caption. Preserve
// HTSYSMENU, HTHELP, sizing, keyboard commands and all client input.
constexpr bool IsButton(LRESULT hit) noexcept {
    return hit == HTCLOSE || hit == HTMINBUTTON || hit == HTMAXBUTTON;
}
// A button-down can predate the layout change. Hosts may dispatch a whole
// command on button-up alone. Pointer and X messages pack the hit differently.
inline bool RetiredMessage(HWND window, UINT msg, WPARAM w, LPARAM l, LRESULT &reply) noexcept {
    reply = 0;
    if (msg == WM_GETTITLEBARINFOEX && l) {
        auto &info = *reinterpret_cast<TITLEBARINFOEX *>(l);
        if (info.cbSize != sizeof(info))
            return false;
        // The host owns the title rectangle, system menu and Help button.
        reply = DefSubclassProc(window, msg, w, l);
        constexpr int retired[] = {2, 3, 5};
        for (int role : retired) {
            info.rgrect[role] = {};
            info.rgstate[role] = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
        }
        return true;
    }
    if ((msg >= WM_NCMOUSEMOVE && msg <= WM_NCMBUTTONDBLCLK) || msg == WM_NCMOUSEHOVER)
        return IsButton(w);
    if (msg == WM_NCPOINTERDOWN || msg == WM_NCPOINTERUPDATE || msg == WM_NCPOINTERUP)
        return IsButton(HIWORD(w));
    if (msg >= WM_NCXBUTTONDOWN && msg <= WM_NCXBUTTONDBLCLK && IsButton(LOWORD(w))) {
        reply = TRUE;
        return true;
    }
    return false;
}
} // namespace styler::caption_input
