#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include "caption-geometry.h"

namespace styler {
// Disabling the native caption also disables DWM's transparent resize margins
// and corner clipping. Retain their ORIGINAL visible footprint on the same HWND.
// Framework title-row backends retain DWM and do not apply this region.
class NonclientFrame {
    static constexpr wchar_t UpdateProperty[] = L"Macdows.WindowStyler.ShapeUpdate.v1";
    HRGN original_{};
    bool hasRegion_{}, captured_{}, changed_{};
    UINT dpi_ = 96;
    RECT insets_{};
    DWORD corner_{};

  public:
    static UINT StateMessage() {
        static UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.NativeState.v1");
        return message;
    }
    static void ToggleMaximize(HWND window) {
        ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
    }
    static bool Updating(HWND window) {
        return GetPropW(window, UpdateProperty) != nullptr;
    }
    static void SystemMenu(HWND window, bool visible) {
        auto style = GetWindowLongPtrW(window, GWL_STYLE);
        SetWindowLongPtrW(window, GWL_STYLE, visible ? style | WS_SYSMENU : style & ~WS_SYSMENU);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    static bool Filter(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message != WM_NCCALCSIZE && message != WM_WINDOWPOSCHANGING && message != WM_WINDOWPOSCHANGED &&
            message != WM_STYLECHANGING && message != WM_STYLECHANGED)
            return false;
        auto *insets = reinterpret_cast<const RECT *>(GetPropW(window, UpdateProperty));
        if (!insets)
            return false;
        // A region update is a shape-only change. Do not let its synthetic
        // FRAMECHANGED rebuild the host's title tree or recalculate its client.
        if (message == WM_NCCALCSIZE) {
            auto *r =
                wParam ? &reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam)->rgrc[0] : reinterpret_cast<RECT *>(lParam);
            r->left += insets->left;
            r->top += insets->top;
            r->right -= insets->right;
            r->bottom -= insets->bottom;
            return true;
        }
        return true;
    }
    ~NonclientFrame() {
        if (original_)
            DeleteObject(original_);
    }
    void CornerPreference(DWORD preference) {
        corner_ = preference;
    }
    bool CaptureFootprint(HWND window, bool beforeShow) {
        BOOL composition{};
        if (FAILED(DwmIsCompositionEnabled(&composition)) || (!beforeShow && composition && FAILED(DwmFlush()))) {
            SetLastError(ERROR_RETRY);
            return false;
        }
        // Capture runs on the host GUI thread. Flush that application's queued
        // surface changes before retaining its original visible footprint;
        // a flush in the controller would not synchronize the target's batch.
        RECT outer{}, visible{};
        if (!GetWindowRect(window, &outer))
            return false;
        dpi_ = GetDpiForWindow(window);
        if (!dpi_)
            dpi_ = 96;
        const auto boundsResult = DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible));
        if (!beforeShow && composition && FAILED(boundsResult)) {
            SetLastError(ERROR_RETRY);
            return false;
        }
        if (SUCCEEDED(boundsResult) && !IsRectEmpty(&visible)) {
            // DWM always returns physical screen coordinates. GetWindowRect
            // follows the target GUI thread's DPI context; legacy applications
            // therefore need the DWM rectangle converted before subtraction.
            POINT first{visible.left, visible.top}, last{visible.right, visible.bottom};
            if (!PhysicalToLogicalPointForPerMonitorDPI(window, &first) ||
                !PhysicalToLogicalPointForPerMonitorDPI(window, &last))
                return false;
            visible = {first.x, first.y, last.x, last.y};
            insets_ = {std::max(0L, visible.left - outer.left), std::max(0L, visible.top - outer.top),
                       std::max(0L, outer.right - visible.right), std::max(0L, outer.bottom - visible.bottom)};
        }
        DwmGetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner_, sizeof(corner_));
        if (IsZoomed(window)) {
            RECT client{};
            if (!GetScreenClientRect(window, client))
                return false;
            const auto caption = MeasureCaptionInsets(window, outer, client, dpi_, true);
            UINT thickness = std::max(1, MulDiv(1, dpi_, 96));
            DwmGetWindowAttribute(window, DWMWA_VISIBLE_FRAME_BORDER_THICKNESS, &thickness, sizeof(thickness));
            insets_ = {std::max(0L, caption.left - LONG(thickness)), 0, std::max(0L, caption.right - LONG(thickness)),
                       std::max(0L, outer.bottom - client.bottom - LONG(thickness))};
        }
        return true;
    }
    bool Capture(HWND window, bool beforeShow) {
        if (!CaptureFootprint(window, beforeShow))
            return false;
        auto original = CreateRectRgn(0, 0, 0, 0);
        if (!original)
            return false;
        const bool hasRegion = GetWindowRgn(window, original) != ERROR;
        // Capture the application's region after its initial map/layout has
        // completed and before applying any managed region.
        if (original_)
            DeleteObject(original_);
        original_ = original;
        hasRegion_ = hasRegion;
        captured_ = true;
        return true;
    }
    RECT Visible(HWND window) const {
        RECT r{};
        GetWindowRect(window, &r);
        OffsetRect(&r, -r.left, -r.top);
        if (!IsZoomed(window)) {
            UINT dpi = GetDpiForWindow(window);
            if (!dpi)
                dpi = 96;
            r.left += MulDiv(insets_.left, dpi, dpi_);
            r.top += MulDiv(insets_.top, dpi, dpi_);
            r.right -= MulDiv(insets_.right, dpi, dpi_);
            r.bottom -= MulDiv(insets_.bottom, dpi, dpi_);
            // An explicit extended-frame backend may use a thinner NC band
            // than the original DWM footprint. A shape must never cut into
            // the current client or its child controls.
            RECT client{}, outer{};
            if (GetWindowRect(window, &outer) && GetScreenClientRect(window, client)) {
                r.left = std::min(r.left, client.left - outer.left);
                r.top = std::min(r.top, client.top - outer.top);
                r.right = std::max(r.right, client.right - outer.left);
                r.bottom = std::max(r.bottom, client.bottom - outer.top);
            }
        }
        return r;
    }
    bool Update(HWND window) {
        if (!captured_ || Updating(window) || IsIconic(window))
            return true;
        UINT dpi = GetDpiForWindow(window);
        if (!dpi)
            dpi = 96;
        bool maximized = IsZoomed(window) != FALSE;
        auto r = Visible(window);
        int radius =
            maximized || corner_ == DWMWCP_DONOTROUND ? 0 : MulDiv(corner_ == DWMWCP_ROUNDSMALL ? 4 : 8, dpi, 96);
        // Round-rectangle regions exclude their final scanline/column; include
        // that extra unit so the region box still covers the full client.
        HRGN region = radius ? CreateRoundRectRgn(r.left, r.top, r.right + 1, r.bottom + 1, radius * 2, radius * 2)
                             : CreateRectRgn(r.left, r.top, r.right, r.bottom);
        if (!region)
            return false;
        if (hasRegion_ && CombineRgn(region, region, original_, RGN_AND) == ERROR) {
            DeleteObject(region);
            return false;
        }
        // Hosts can replace or clear their region on a same-size style/theme
        // notification. Geometry alone cannot establish that our shape survived.
        HRGN current = CreateRectRgn(0, 0, 0, 0);
        bool unchanged = current && GetWindowRgn(window, current) != ERROR && EqualRgn(current, region);
        if (current)
            DeleteObject(current);
        if (unchanged) {
            DeleteObject(region);
            return true;
        }
        // SetWindowRgn reenters the original window procedure. Never transfer a
        // saved HRGN or touch this object afterwards: the host may destroy it.
        RECT outer{}, client{};
        if (!GetWindowRect(window, &outer) || !GetScreenClientRect(window, client)) {
            DeleteObject(region);
            return false;
        }
        RECT insets{client.left - outer.left, client.top - outer.top, outer.right - client.right,
                    outer.bottom - client.bottom};
        if (!SetPropW(window, UpdateProperty, &insets)) {
            DeleteObject(region);
            return false;
        }
        changed_ = true;
        bool ok = SetWindowRgn(window, region, FALSE) != 0;
        if (GetPropW(window, UpdateProperty) == &insets)
            RemovePropW(window, UpdateProperty);
        if (!ok)
            DeleteObject(region);
        return ok;
    }
    DWORD Restore(HWND window) {
        if (!changed_)
            return ERROR_SUCCESS;
        const bool expectedRegion = hasRegion_;
        HRGN region{}, expected = CreateRectRgn(0, 0, 0, 0), actual = CreateRectRgn(0, 0, 0, 0);
        if (expectedRegion) {
            region = CreateRectRgn(0, 0, 0, 0);
            if (!region || !expected || CombineRgn(region, original_, nullptr, RGN_COPY) == ERROR ||
                CombineRgn(expected, original_, nullptr, RGN_COPY) == ERROR) {
                if (region)
                    DeleteObject(region);
                if (expected)
                    DeleteObject(expected);
                if (actual)
                    DeleteObject(actual);
                return ERROR_NOT_ENOUGH_MEMORY;
            }
        }
        if (!expected || !actual) {
            if (region)
                DeleteObject(region);
            if (expected)
                DeleteObject(expected);
            if (actual)
                DeleteObject(actual);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        // Keep the capture until destruction because the window may switch
        // between native and client-drawn titles again.
        const auto originalIsInstalled = [&] {
            const auto kind = GetWindowRgn(window, actual);
            return expectedRegion ? kind != ERROR && EqualRgn(actual, expected) : kind == ERROR;
        };
        const bool unchanged = IsWindow(window) && originalIsInstalled();
        // Even with redraw disabled, SetWindowRgn dispatches position
        // notifications. Skip that transaction if the original shape is present.
        // Its callbacks can destroy this object, so keep the copy and checks local.
        const bool applied = unchanged || SetWindowRgn(window, region, FALSE) != FALSE;
        const auto error = GetLastError();
        if ((unchanged || !applied) && region)
            DeleteObject(region);
        const bool alive = IsWindow(window) != FALSE;
        const bool matches = alive && (unchanged || originalIsInstalled());
        DeleteObject(expected);
        DeleteObject(actual);
        return !applied  ? (error ? error : ERROR_GEN_FAILURE)
               : !alive  ? ERROR_INVALID_WINDOW_HANDLE
               : matches ? ERROR_SUCCESS
                         : ERROR_RETRY;
    }
};
} // namespace styler
