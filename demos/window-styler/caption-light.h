#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace styler::light {
// RGB, independent of platform byte order. Availability belongs to the
// command provider. Activation affects only paint, never hit testing.
using Pixel = std::uint32_t;
inline constexpr Pixel Palette[]{0xff5f57, 0xffbd2e, 0x28c840};
inline constexpr Pixel Disabled = 0x969696, Inactive = 0xb5b5b5, Mark = 0x4c3f31;
constexpr Pixel Mix(Pixel base, Pixel ink, unsigned alpha) noexcept {
    const auto channel = [=](unsigned shift) {
        return ((((base >> shift) & 255) * (255 - alpha) + ((ink >> shift) & 255) * alpha + 127) / 255) << shift;
    };
    return channel(0) | channel(8) | channel(16);
}
struct Face {
    unsigned role;
    bool enabled, focused, hot, pressed;
    constexpr Pixel fill() const noexcept {
        if (!enabled || role >= 3) return Disabled;
        const auto color = focused ? Palette[role] : Inactive;
        return pressed ? Mix(color, 0, 58) : color;
    }
    Pixel ink(double x, double y, double radius) const noexcept {
        const auto color = fill();
        if (!enabled || (!hot && !pressed) || role >= 3) return color;
        const double dx = std::abs(x), dy = std::abs(y);
        const double edge = (std::max)(dx, dy) - radius * .49;
        const double stroke = role == 0 ? std::abs(dx - dy) * .707106781
                            : role == 1 ? dy : (std::min)(dx, dy);
        return Mix(color, Mark, std::clamp(int((.5 - (std::max)(stroke - radius * .11, edge)) * 255), 0, 255));
    }
    // Return premultiplied BGRA for a top-down layered DIB.
    Pixel pixel(double x, double y, double radius) const noexcept {
        const auto alpha = std::clamp(int((radius + .5 - std::hypot(x, y)) * 255), 0, 255);
        return alpha ? (Pixel(alpha) << 24) | Mix(0, ink(x, y, radius), alpha) : 0;
    }
};
} // namespace styler::light
