#pragma once
#include "native-caption-frame.h"
#include "native-dwm-caption.h"
#include "native-caption-access.h"

namespace styler {
// Shared by client-rendered rows that already own and disable their controls.
// Do not invalidate the framework's client area or change its chosen frame color.
struct ClientCaption : NativeCaptionFrame {
    DwmCaption state;
    winrt::com_ptr<IAccessible> hiddenTitle;
    bool Mount(HWND window) noexcept {
        if (guardedWindow == window)
            return state.retired;
        if (!GetPropW(window, DwmCaption::retiredKey) && RetireProxy(window) &&
            (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION)
            state.Retire(window, true);
        if (!state.retired)
            Restore(window);
        return state.retired;
    }
    void Drop(HWND window) noexcept {
        state.Retire(window, false);
        Restore(window);
    }
    // Both callers hold their binding across reentrant window messages.
    bool Handle(HWND window, UINT msg, WPARAM w, LPARAM l, LRESULT &result) noexcept {
        if (!state.retired)
            return false;
        if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR) {
            result = HiddenCaption::Reply(w, hiddenTitle);
            return result != 0;
        }
        if (msg == WM_STYLECHANGING && int(w) == GWL_STYLE && l) {
            result = AfterStyle(
                window, w, l, [&] { return state.retired; }, [&](STYLESTRUCT &style) { GuardRefresh(style); });
            return true;
        }
        if (msg == WM_GETMINMAXINFO && l && retiredDialogFrame) {
            result = AfterLimits(window, w, l, [&] { return state.retired; });
            return true;
        }
        return caption_input::RetiredMessage(window, msg, w, l, result);
    }
    LRESULT Hit(HWND window, WPARAM w, LPARAM l, LRESULT hit) const noexcept {
        return state.retired && DwmCaption::RetiredHit(window, w, l, hit) ? HTCAPTION : hit;
    }
};
} // namespace styler
