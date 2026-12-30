#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <algorithm>
#include <array>
static bool reject;
static BOOL BlendForTest(HDC target, int x, int y, int width, int height, HDC source, int sx, int sy,
                         int sw, int sh, BLENDFUNCTION blend) {
    return !reject && GdiAlphaBlend(target, x, y, width, height, source, sx, sy, sw, sh, blend);
}
#define GdiAlphaBlend BlendForTest
#include "../mfc-title-events.h"
#undef GdiAlphaBlend

int main() {
    using namespace styler::mfc;
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 96;
    info.bmiHeader.biHeight = -80;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *data{};
    auto image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
    auto old = SelectObject(dc, image);
    if (!data || !old || PaintTitleDot(dc, {}, 96, 0) || PaintTitleDot(nullptr, {0, 0, 10, 20}, 96, 0))
        return 2;
    auto pixels = static_cast<DWORD *>(data);
    SetDCBrushColor(dc, RGB(17, 31, 42));
    int checked = 0;
    for (auto dpi : {96, 120, 144, 168, 192, 240, 288})
        for (RECT cell : {RECT{7, 5, 89, 75}, RECT{10, 7, 78, 18}, RECT{21, 6, 34, 51}, RECT{8, 8, 9, 9}})
            for (auto ink : {RGB(255, 95, 87), RGB(255, 189, 46), RGB(40, 200, 64), DisabledLight}) {
                const int side = MulDiv(14, dpi, 96);
                const int span = (std::min)({side, int(cell.right-cell.left), int(cell.bottom-cell.top)});
                const int left = cell.left + (cell.right-cell.left-span)/2;
                const int top = cell.top + (cell.bottom-cell.top-span)/2;
                for (bool fallback : {false, true}) {
                    reject = fallback;
                    std::fill_n(pixels, 96*80, 0u);
                    if (!PaintTitleDot(dc, cell, dpi, ink) || GetDCBrushColor(dc) != RGB(17, 31, 42))
                        return 3;
                    GdiFlush();
                    int count = 0;
                    for (int y = 0; y < 80; ++y)
                        for (int x = 0; x < 96; ++x) {
                            DWORD actual = pixels[y*96+x] & 0xffffff;
                            if (actual && (x < left || x >= left+span || y < top || y >= top+span))
                                return 4;
                            if (actual)
                                ++count;
                            if (fallback) {
                                double dist = std::hypot(x+.5-left-span*.5,y+.5-top-span*.5);
                                DWORD expected = dist <= 6.0*dpi/96*span/side
                                                     ? RGB(GetBValue(ink),GetGValue(ink),GetRValue(ink)) : 0;
                                if (actual != expected) {
                                    std::printf("FAIL dpi=%d span=%d x=%d y=%d actual=%lx expected=%lx\n",
                                                dpi, span, x, y, actual, expected);
                                    return 5;
                                }
                            }
                        }
                    if (!count && (fallback || span == side))
                        return 6;
                    ++checked;
                }
            }
    SelectObject(dc, old);
    DeleteObject(image);
    DeleteDC(dc);
    std::printf("PASS %d MFC dot surfaces, 7 DPI levels, 4 cell shapes, 4 states, native and fallback\n", checked);
    return 0;
}
