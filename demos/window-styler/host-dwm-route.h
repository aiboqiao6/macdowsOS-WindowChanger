#pragma once
// Visual Studio generators share forced includes between C and C++.
#if defined(__cplusplus) && !defined(RC_INVOKED)
#include "native-dwm-caption.h"
#include "dwm-presentation.h"

#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
inline void WindowChangerPresentLayout(HWND frame) noexcept {
    styler::presentation::Publish(frame);
}
#endif
#include "host-dwm-show.h"

namespace styler::presentation {
// A host can call only DWM and never route SHOW or SIZE. In that case
// any successful layout hint while hidden ends the previous lifetime.
// Keep this in the shared route so the delay-load EXE sees the cleared
// marker before it decides whether to await a new layout.
inline void ObserveLayout(HWND window, bool measured = false, bool cloaked = false,
                          bool emptyFrame = false) noexcept {
    const auto error = GetLastError();
    if (window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId()) {
        if (cloaked || !IsWindowVisible(window) || IsIconic(window)) {
            if (GetPropW(window, sentKey))
                Rearm(window);
        } else if (!emptyFrame) {
            Publish(window, measured);
        }
    }
    SetLastError(error);
}
inline HRESULT WINAPI GetAttribute(HWND window, DWORD attribute, PVOID value, DWORD size) noexcept {
    const auto result = DwmCaption::GetAttribute(window, attribute, value, size);
    if (SUCCEEDED(result) && value && size >= sizeof(RECT) &&
        (attribute == DWMWA_CAPTION_BUTTON_BOUNDS || attribute == DWMWA_EXTENDED_FRAME_BOUNDS)) {
        // An extended frame says nothing about when the buttons are ready.
        // Keep the later measurement available to all modules in the host.
        RECT bounds{};
        std::memcpy(&bounds, value, sizeof(bounds));
        if (bounds.left < bounds.right && bounds.top < bounds.bottom)
            ObserveLayout(window, attribute == DWMWA_CAPTION_BUTTON_BOUNDS);
        else if (attribute == DWMWA_EXTENDED_FRAME_BOUNDS)
            ObserveLayout(window, false, false, true);
    }
    // The shell or another component can cloak a live frame without
    // routing a setter through this host. A visibility read can then be
    // the only hint at reveal. Do not treat it as a button measurement.
    if (SUCCEEDED(result) && window && attribute == DWMWA_CLOAKED && value && size >= sizeof(DWORD)) {
        DWORD cloaked{};
        std::memcpy(&cloaked, value, sizeof(cloaked));
        ObserveLayout(window, false, cloaked != 0);
    }
    // Theme-only reads also announce a frame. A later geometry query
    // remains free to publish the actual button bounds once.
    if (SUCCEEDED(result) && value && WindowChangerFrameQuery(attribute, size))
        ObserveLayout(window);
#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
    if (SUCCEEDED(result))
        WindowChangerAwaitGeometry(window, attribute, value, size);
#endif
    return result;
}
inline void StyleLayout(HWND window) noexcept {
#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
    WindowChangerAwaitLayout(window);
#endif
    ObserveLayout(window);
}
inline HRESULT WINAPI ExtendFrame(HWND window, const MARGINS *margins) noexcept {
    const auto result = DwmExtendFrameIntoClientArea(window, margins);
    if (SUCCEEDED(result))
        StyleLayout(window);
    return result;
}
inline HRESULT WINAPI SetAttribute(HWND window, DWORD attribute, LPCVOID value, DWORD size) noexcept {
    const auto result = DwmCaption::SetAttribute(window, attribute, value, size);
    // A DWM-cloaked frame can keep WS_VISIBLE throughout the transition.
    if (SUCCEEDED(result) && attribute == DWMWA_CLOAK && value && size >= sizeof(BOOL)) {
        BOOL cloak{};
        std::memcpy(&cloak, value, sizeof(cloak));
        if (cloak)
            Rearm(window);
        else
            StyleLayout(window);
    }
    // All are 32-bit values. Older SDKs omit the Windows 11 names.
    // Never synthesize a button measurement from a style change.
    if (SUCCEEDED(result) && value && size >= sizeof(DWORD) &&
        (attribute == DWMWA_NCRENDERING_POLICY || attribute == DwmCaption::cornerPreference ||
         attribute == DWMWA_BORDER_COLOR || DwmCaption::PaletteKey(attribute) ||
         attribute == 38 /* DWMWA_SYSTEMBACKDROP_TYPE */))
        StyleLayout(window);
    return result;
}
inline BOOL WINAPI Dispatch(HWND window, UINT msg, WPARAM w, LPARAM l, LRESULT *result) noexcept {
#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
    if (msg == WM_CREATE) WindowChangerAwaitLayout(window);
#endif
    OnMessage(window, msg, w, l);
    return DwmCaption::Dispatch(window, msg, w, l, result);
}
} // namespace styler::presentation

#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
#ifndef WINDOWCHANGER_ROUTE_DWM
#define WINDOWCHANGER_ROUTE_DWM
#endif
#undef DwmGetWindowAttribute
#undef DwmSetWindowAttribute
#undef DwmDefWindowProc
#define DwmGetWindowAttribute styler::presentation::GetAttribute
#define DwmExtendFrameIntoClientArea styler::presentation::ExtendFrame
#define DwmSetWindowAttribute styler::presentation::SetAttribute
#define DwmDefWindowProc styler::presentation::Dispatch
#endif
#endif
