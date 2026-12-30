#pragma once
#include <windows.h>
#include "caption-light.h"

namespace styler::light {
struct Surface {
    HDC dc{};
    HGDIOBJ old{};
    HBITMAP bmp{};
    DWORD *pixels{};
    int w{}, h{};
    Surface(int width, int height) : w(width), h(height) {
        // Bound memory and index arithmetic independently of the display aspect ratio.
        constexpr unsigned long long budget = 48ULL * 1024 * 1024;
        if (w < 1 || h < 1 || 1ULL * w * h > budget / sizeof(DWORD) || !(dc = CreateCompatibleDC(nullptr)))
            return;
        BITMAPINFO b{};
        b.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        bmp = CreateDIBSection(dc, &b, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
        if (bmp)
            old = SelectObject(dc, bmp);
    }
    Surface(const Surface &) = delete;
    ~Surface() {
        if (old)
            SelectObject(dc, old);
        if (bmp)
            DeleteObject(bmp);
        if (dc)
            DeleteDC(dc);
    }
    DWORD &at(int x, int y) { return pixels[y * w + x]; }
    bool show(HWND hWnd, POINT pos) {
        SIZE size{w, h};
        POINT zero{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        return old && UpdateLayeredWindow(hWnd, nullptr, &pos, &size, dc, &zero, 0, &blend, ULW_ALPHA);
    }
};

// Paint only a newly allocated native slot. The transparent, disabled
// child has no input or command role. The host retains its real button.
class SlotImage {
    HWND child{};
    POINT origin{};
    int side{};
    Pixel fill{};
    unsigned role{};
    bool marked{};
    static constexpr auto key = L"Macdows.WindowStyler.SlotImage";
    bool owned() const { return child && GetPropW(child, key) == this; }
  public:
    SlotImage() = default;
    SlotImage(const SlotImage&) = delete;
    SlotImage& operator=(const SlotImage&) = delete;
    ~SlotImage() { clear(); }
    void clear() {
        if (owned()) {
            RemovePropW(child, key);
            DestroyWindow(child);
        }
        child = nullptr;
        side = 0;
    }
    bool create(HWND parent) {
        clear();
        child = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                WS_EX_NOPARENTNOTIFY | WS_EX_NOINHERITLAYOUT, L"STATIC", nullptr,
                                WS_CHILD | WS_DISABLED, 0, 0, 1, 1, parent, nullptr, nullptr, nullptr);
        if (!child) return false;
        if (!SetPropW(child, key, this)) {
            DestroyWindow(child);
            child = nullptr;
            return false;
        }
        return true;
    }
    bool update(const RECT& bounds, int diameter, Face face) {
        if (!owned()) return false;
        const int n = (std::min)({diameter, int(bounds.right - bounds.left), int(bounds.bottom - bounds.top)});
        if (n <= 0) {
            if (side) ShowWindow(child, SW_HIDE);
            side = 0;
            return true;
        }
        POINT pos{bounds.left + (bounds.right - bounds.left - n) / 2,
                        bounds.top + (bounds.bottom - bounds.top - n) / 2};
        // UpdateLayeredWindow takes physical parent-client positions,
        // while a mirrored toolkit arranges children from the logical right.
        const HWND parent = GetParent(child);
        if (GetWindowLongW(parent, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) {
            RECT client{};
            if (!GetClientRect(parent, &client)) return false;
            pos.x = client.right - pos.x - n;
        }
        const bool ink = face.enabled && (face.hot || face.pressed);
        if (n == side && pos.x == origin.x && pos.y == origin.y && face.fill() == fill && ink == marked && role == face.role)
            return true;
        Surface image(n, n);
        if (!image.old) return false;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                image.at(x, y) = face.pixel(x + .5 - n * .5, y + .5 - n * .5, n * .5);
        if (!image.show(child, pos)) return false;
        if (!side) ShowWindow(child, SW_SHOWNOACTIVATE);
        origin = pos;
        side = n;
        fill = face.fill();
        marked = ink;
        role = face.role;
        return true;
    }
};
} // namespace styler::light
