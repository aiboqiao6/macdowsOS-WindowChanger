#pragma once
#include <windows.h>
#include "native-display-events.h"
#include "win32-mdi-title.h"

namespace styler::mfc {
inline constexpr COLORREF DisabledLight = RGB(150, 150, 150);
// Draw the same 12 DIP disc within the 14 DIP image, even when the DC
// cannot blend an alpha bitmap. Do not depend on the current font or pen.
inline bool PaintSolidDot(HDC dc, int x, int y, int span, int side, UINT dpi, COLORREF color, const light::Face *face = nullptr) {
    if (!dc || span <= 0 || side <= 0 || !dpi)
        return false;
    auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    if (!brush)
        return false;
    const auto previous = SetDCBrushColor(dc, color);
    if (previous == CLR_INVALID)
        return false;
    const double radius = 6.0 * dpi / 96 * span / side;
    bool painted = true;
    for (int row = 0; row < span; ++row) {
        const double dy = row + .5 - span * .5;
        if (dy * dy > radius * radius)
            continue;
        const int inset = int(std::ceil(span * .5 - std::sqrt(radius * radius - dy * dy) - .5));
        const RECT strip{x + inset, y + row, x + span - inset, y + row + 1};
        if (strip.left < strip.right && !FillRect(dc, &strip, brush)) {
            painted = false;
            break;
        }
    }
    if (face && face->enabled && (face->hot || face->pressed)) {
        for (int j = 0; j < span; ++j) for (int i = 0; i < span; ++i) {
            auto rgb = face->ink(i + .5 - span * .5, j + .5 - span * .5, radius);
            if (rgb != face->fill()) SetPixelV(dc, x + i, y + j, RGB(rgb >> 16, rgb >> 8, rgb));
        }
    }
    SetDCBrushColor(dc, previous);
    return painted;
}

// Only paint inside the item allocated by MFC. Preserve the complete hit target.
inline bool PaintTitleDot(HDC dc, RECT cell, UINT dpi, COLORREF color, const light::Face *face = nullptr) {
    const int side = win32_mdi::LampHeight(dpi);
    if (!dc || side <= 0 || cell.right <= cell.left || cell.bottom <= cell.top)
        return false;
    const int span = (std::min)({side, int(cell.right - cell.left), int(cell.bottom - cell.top)});
    const int x = cell.left + (cell.right - cell.left - span) / 2;
    const int y = cell.top + (cell.bottom - cell.top - span) / 2;
    auto image = win32_mdi::DotInSlot(dpi, RGB(GetBValue(color), GetGValue(color), GetRValue(color)), side, side, 0, face);
    auto source = image ? CreateCompatibleDC(dc) : nullptr;
    auto old = source ? SelectObject(source, image) : nullptr;
    const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const bool painted = old && GdiAlphaBlend(dc, x, y, span, span, source, 0, 0, side, side, blend);
    if (old)
        SelectObject(source, old);
    if (source)
        DeleteDC(source);
    if (image)
        DeleteObject(image);
    return painted || PaintSolidDot(dc, x, y, span, side, dpi, color, face);
}

inline void PaintLight(HDC dc, RECT area, HWND bar, unsigned role, bool enabled, bool hot, bool pressed) {
    const light::Face face{role, enabled, !bar || GetForegroundWindow() == GetAncestor(bar, GA_ROOT), hot, pressed};
    const auto rgb = face.fill();
    PaintTitleDot(dc, area, bar ? GetDpiForWindow(bar) : GetDeviceCaps(dc, LOGPIXELSX),
                  RGB(rgb >> 16, rgb >> 8, rgb), &face);
}

inline bool TitleEscape(UINT msg, WPARAM w) {
    return (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w == VK_ESCAPE;
}
// A program can move a title without any sizing loop or WM_SIZE.
// Observe the committed operation without measuring or moving the host.
inline bool TitleFrameChanged(UINT msg, LPARAM l) {
    if (msg != WM_WINDOWPOSCHANGED || !l)
        return false;
    const auto flags = reinterpret_cast<const WINDOWPOS *>(l)->flags;
    constexpr UINT unchanged = SWP_NOMOVE | SWP_NOSIZE;
    return (flags & SWP_HIDEWINDOW) || (flags & unchanged) != unchanged;
}
// The frame may receive the settings broadcast without forwarding a theme
// message to its Ribbon or MDI children. Ignore unrelated preferences.
inline bool TitleAppearanceChanged(UINT msg, WPARAM w) {
    return TitleDisplayChanged(msg) || msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE ||
           (msg == WM_SETTINGCHANGE && (w == SPI_SETHIGHCONTRAST || w == SPI_SETNONCLIENTMETRICS));
}
} // namespace styler::mfc
