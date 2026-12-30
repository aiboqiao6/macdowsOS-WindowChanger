#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <vector>

namespace styler::testing {
// Test-only spatial proof of each expected circular control at its exact location.
class CaptionSignature {
    struct Probe {
        UINT x, y, button;
        bool border;
    };
    std::vector<Probe> probes_;
    std::array<UINT, 3> core_{}, border_{};
    bool compositorScaled_{}, hostedWinUI_{};

  public:
    bool Build(const std::array<POINT, 3> &centers, int diameter, UINT width, UINT height, unsigned roles = 0b111) {
        probes_.clear();
        core_ = {};
        border_ = {};
        compositorScaled_ = false;
        hostedWinUI_ = false;
        if (diameter < 8 || diameter > 64 || !(roles & 1u) || (roles & ~0b111u))
            return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = info.bmiHeader.biHeight = diameter;
        info.bmiHeader.biHeight = -diameter;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void *bits{};
        auto dc = CreateCompatibleDC(nullptr);
        auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto fill = CreateSolidBrush(RGB(17, 34, 51));
        auto pen = CreatePen(PS_SOLID, 1, RGB(68, 85, 102));
        bool ok = dc && bitmap && bits && fill && pen;
        if (ok) {
            auto prior = SelectObject(dc, bitmap);
            auto priorFill = SelectObject(dc, fill);
            auto priorPen = SelectObject(dc, pen);
            ZeroMemory(bits, size_t(diameter) * diameter * sizeof(uint32_t));
            ok = Ellipse(dc, 0, 0, diameter, diameter) && GdiFlush();
            if (ok)
                for (UINT button = 0; button < 3; ++button) {
                    if (!(roles & (1u << button)))
                        continue;
                    const auto left = centers[button].x - diameter / 2, top = centers[button].y - diameter / 2;
                    if (left < 0 || top < 0 || left + diameter > LONG(width) || top + diameter > LONG(height)) {
                        ok = false;
                        break;
                    }
                    for (int y = 0; y < diameter; ++y)
                        for (int x = 0; x < diameter; ++x) {
                            const auto pixel = static_cast<const uint32_t *>(bits)[y * diameter + x] & 0xffffffu;
                            if (pixel != 0x112233u && pixel != 0x445566u)
                                continue;
                            const bool edge = pixel == 0x445566u;
                            probes_.push_back({UINT(left + x), UINT(top + y), button, edge});
                            ++(edge ? border_[button] : core_[button]);
                        }
                }
            SelectObject(dc, priorPen);
            SelectObject(dc, priorFill);
            SelectObject(dc, prior);
        }
        if (pen)
            DeleteObject(pen);
        if (fill)
            DeleteObject(fill);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        if (!ok)
            probes_.clear();
        return ok && !probes_.empty();
    }
    bool BuildCompositorScaled(const std::array<POINT, 3> &centers, int diameter, UINT width, UINT height,
                               unsigned roles = 0b111, bool hostedWinUI = false) {
        probes_.clear();
        core_ = {};
        border_ = {};
        compositorScaled_ = true;
        hostedWinUI_ = hostedWinUI;
        if (diameter < 8 || diameter > 64 || !(roles & 1u) || (roles & ~0b111u))
            return false;
        for (UINT button = 0; button < centers.size(); ++button) {
            if (!(roles & (1u << button)))
                continue;
            const auto center = centers[button];
            const auto left = center.x - diameter / 2, top = center.y - diameter / 2;
            if (left < 0 || top < 0 || left + diameter > LONG(width) || top + diameter > LONG(height))
                return false;
        }
        // Compositor resampling and XAML antialiasing can change the edge.
        // Check exact interior colors and the enclosing corners.
        const int diameterSquared = diameter * diameter;
        for (UINT button = 0; button < centers.size(); ++button) {
            if (!(roles & (1u << button)))
                continue;
            const int left = centers[button].x - diameter / 2, top = centers[button].y - diameter / 2;
            for (int y = 0; y < diameter; ++y)
                for (int x = 0; x < diameter; ++x) {
                    const int dx = 2 * x + 1 - diameter, dy = 2 * y + 1 - diameter;
                    const int distance = 100 * (dx * dx + dy * dy);
                    const bool inside = distance <= 25 * diameterSquared;
                    const bool corner = distance >= 105 * diameterSquared;
                    if (!inside && !corner)
                        continue;
                    probes_.push_back({UINT(left + x), UINT(top + y), button, corner});
                    ++(corner ? border_[button] : core_[button]);
                }
        }
        return true;
    }
    bool Matches(const void *pixels, UINT pitch, UINT width, UINT height) const {
        if (!pixels || pitch < size_t(width) * 4 || probes_.empty())
            return false;
        constexpr std::array<uint32_t, 3> active{0xff5f57u, 0xffbd2eu, 0x28c840u};
        constexpr std::array<uint32_t, 3> outlines{0xde4941u, 0xda9f23u, 0x1ea630u};
        std::array<UINT, 3> colorCore{}, colorBorder{}, grayCore{}, grayBorder{};
        for (const auto &probe : probes_) {
            if (probe.x >= width || probe.y >= height)
                return false;
            const auto row =
                reinterpret_cast<const uint32_t *>(static_cast<const BYTE *>(pixels) + size_t(probe.y) * pitch);
            const auto pixel = row[probe.x] & 0xffffffu;
            const auto i = probe.button;
            if (probe.border) {
                colorBorder[i] += pixel == (compositorScaled_ ? active[i] : outlines[i]);
                grayBorder[i] += pixel == (compositorScaled_ ? 0x969696u : 0x808080u);
            } else {
                colorCore[i] += pixel == active[i];
                grayCore[i] += pixel == 0x969696u;
            }
        }
        for (UINT i = 0; i < 3; ++i) {
            if (!core_[i] && !border_[i])
                continue;
            const auto matches = [&](UINT core, UINT border) {
                if (compositorScaled_)
                    return core * 100 >= core_[i] * 90 && border * 100 <= border_[i] * 5;
                return core * 100 >= core_[i] * 60 && border * 100 >= border_[i] * 88;
            };
            const bool color = matches(colorCore[i], colorBorder[i]),
                       gray = !hostedWinUI_ && matches(grayCore[i], grayBorder[i]);
            if (!core_[i] || !border_[i] || (!color && !gray))
                return false;
        }
        return true;
    }
};
} // namespace styler::testing
