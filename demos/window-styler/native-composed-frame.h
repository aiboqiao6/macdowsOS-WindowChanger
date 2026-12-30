#pragma once
#include "native-caption-frame.h"
#include "native-dwm-caption.h"

// Reuse the framework's existing subclass and lifetime check. A toolkit can
// drop WS_CAPTION on any style change, then bring it back on the same HWND.
struct ComposedCaptionFrame : NativeCaptionFrame {
    styler::DwmCaption border;

    void Restore(HWND window) noexcept {
        if (guardedWindow == window)
            border.Update(window, false);
        NativeCaptionFrame::Restore(window);
    }

    template <class Dispatch, class Current>
    LRESULT Route(HWND h, UINT msg, WPARAM w, LPARAM l, Dispatch dispatch, Current current) {
        if (guardedWindow != h)
            return dispatch();
        if (msg == WM_NCDESTROY) {
            border.Forget(h);
            return dispatch();
        }
        LRESULT reply{};
        if (retiredDialogFrame && styler::caption_input::RetiredMessage(h, msg, w, l, reply))
            return reply;
        const bool style = msg == WM_STYLECHANGED && int(w) == GWL_STYLE;
        const bool refresh = styler::DwmCaption::RefreshMessage(msg);
        const bool hit = msg == WM_NCHITTEST && retiredDialogFrame;
        const auto result = dispatch();
        // Nested dispatch can destroy the window or swap the entire template.
        if ((style || refresh || hit) && current() && guardedWindow == h) {
            if (style)
                border.Update(h, retiredDialogFrame);
            else if (refresh)
                border.Refresh(h, retiredDialogFrame);
            else if (retiredDialogFrame && styler::DwmCaption::RetiredHit(h, w, l, result))
                return HTCAPTION;
        }
        return result;
    }
};
