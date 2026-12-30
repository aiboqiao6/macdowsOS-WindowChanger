#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string.h>
#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif

// Included by the source and delay-load routes. Only the executable
// can leave a callback behind after the DWM call returns. Never hold a
// reference to an unloadable toolkit, even for a never-shown window.
#ifdef __cplusplus
#define WC_SHOW_INLINE inline
#else
#define WC_SHOW_INLINE static __inline
#endif

// DWM may return zero for a valid light theme, default corners, no
// backdrop or an invisible border. These DWORDs never identify buttons.
WC_SHOW_INLINE BOOL WindowChangerFrameQuery(DWORD attribute, DWORD size) {
    // For getters cbAttribute is capacity. Some hosts reuse a RECT-sized
    // buffer for every query. Only callers with a successful HRESULT reach
    // here, so the platform still decides which capacities are supported.
    return size >= sizeof(DWORD) &&
           (attribute == DWMWA_NCRENDERING_ENABLED || attribute == 20 /* immersive dark mode */ ||
            // Corner, border/caption/text colors, visible border and backdrop.
            (attribute >= 33 && attribute <= 38));
}

#ifndef WINDOWCHANGER_DWM_IMPLEMENTATION
WC_SHOW_INLINE BOOL WindowChangerHasLayout(HWND frame) {
    RECT rect;
    return IsWindowVisible(frame) && !IsIconic(frame) && GetWindowRect(frame, &rect) && !IsRectEmpty(&rect);
}

WC_SHOW_INLINE LRESULT CALLBACK WindowChangerFirstLayout(HWND frame, UINT msg, WPARAM w, LPARAM l,
                                                        UINT_PTR id, DWORD_PTR data) {
    const DWORD saved = GetLastError();
    (void)data;
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(frame, WindowChangerFirstLayout, id);
    } else if ((msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE) && WindowChangerHasLayout(frame)) {
        // Remove before publication, including when no controller is running.
        if (RemoveWindowSubclass(frame, WindowChangerFirstLayout, id) &&
            !(GetWindowLongW(frame, GWL_STYLE) & WS_CHILD))
            WindowChangerPresentLayout(frame);
    }
    SetLastError(saved);
    return DefSubclassProc(frame, msg, w, l);
}

WC_SHOW_INLINE void WindowChangerAwaitLayout(HWND frame) {
    const DWORD saved = GetLastError();
    if (frame && GetWindowThreadProcessId(frame, NULL) == GetCurrentThreadId() &&
        !(GetWindowLongW(frame, GWL_STYLE) & WS_CHILD) && !WindowChangerHasLayout(frame)) {
        static WCHAR imageMarker;
        HMODULE image = NULL;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               &imageMarker, &image) && image == GetModuleHandleW(NULL)) {
            // SetWindowSubclass replaces the same (procedure, id) on repeated reads or writes.
            SetWindowSubclass(frame, WindowChangerFirstLayout, 1, 0);
        }
    }
    SetLastError(saved);
}

// Read-only hosts may query once while their native frame is hidden.
// A hidden measurement is never reused as a visible button rectangle.
// Published frames take the short path without additional geometry calls.
WC_SHOW_INLINE void WindowChangerAwaitGeometry(HWND frame, DWORD attribute, LPCVOID value, DWORD size) {
    const BOOL bounds = attribute == DWMWA_EXTENDED_FRAME_BOUNDS || attribute == DWMWA_CAPTION_BUTTON_BOUNDS;
    // A host may ask only for cloak state before ShowWindow or restore.
    // It is a visibility hint, never evidence of button geometry.
    const BOOL visibility = attribute == DWMWA_CLOAKED && size >= sizeof(DWORD);
    if (frame && value && (visibility || WindowChangerFrameQuery(attribute, size) ||
                           (bounds && size >= sizeof(RECT)))) {
        const DWORD saved = GetLastError();
        if (!GetPropW(frame, L"WindowChanger.DwmPresentation.Sent.v1")) {
            RECT rect;
            // A successful outer-frame read can precede the first nonzero
            // size. Only button bounds use an empty rectangle to signal
            // retired controls. Never treat either as measured geometry.
            const BOOL buttons = attribute == DWMWA_CAPTION_BUTTON_BOUNDS;
            if (buttons)
                memcpy(&rect, value, sizeof(rect));
            if (!buttons || !IsRectEmpty(&rect))
                WindowChangerAwaitLayout(frame);
        }
        SetLastError(saved);
    }
}

WC_SHOW_INLINE BOOL WindowChangerTitleStyle(DWORD attribute) {
    // Older SDKs omit immersive dark mode, corners, border/caption/text and backdrop.
    return attribute == DWMWA_NCRENDERING_POLICY || attribute == 20 ||
           (attribute >= 33 && attribute <= 36) || attribute == 38;
}
#endif // !WINDOWCHANGER_DWM_IMPLEMENTATION
#undef WC_SHOW_INLINE
