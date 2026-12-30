#pragma once
#include "protocol.h"
#include <array>
#include <climits>
#include <span>

namespace styler::startup_native_caption {
inline constexpr wchar_t PaintProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.Paint.v1";
inline constexpr wchar_t LeaseProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.Lease.v1";
inline constexpr wchar_t TransferAcquiredProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.Acquired.v1";
inline constexpr wchar_t TransferBeginProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.ReleaseBegin.v1";
inline constexpr wchar_t TransferEndProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.ReleaseEnd.v1";
inline constexpr wchar_t HostedWinUIProperty[] = L"Macdows.WindowStyler.StartupNativeCaption.HostedWinUI.v1";
inline UINT WaitForHostedRenderMessage() {
    static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.WaitForHostedCaptionRender.v1");
    return message;
}

inline UINT HostedHoverSampleMessage() {
    static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.HostedCaptionHoverSample.v1");
    return message;
}

inline constexpr const wchar_t *Points[]{
    L"Macdows.WindowStyler.StartupNativeCaption.OuterStart.v1",
    L"Macdows.WindowStyler.StartupNativeCaption.OuterEnd.v1",
    L"Macdows.WindowStyler.StartupNativeCaption.Close.v1",
    L"Macdows.WindowStyler.StartupNativeCaption.Minimize.v1",
    L"Macdows.WindowStyler.StartupNativeCaption.Maximize.v1",
    L"Macdows.WindowStyler.StartupNativeCaption.DiameterAndDpi.v1",
};

inline void Clear(HWND window) {
    RemovePropW(window, PaintProperty);
    RemovePropW(window, LeaseProperty);
    RemovePropW(window, HostedWinUIProperty);
    for (const auto property : Points)
        RemovePropW(window, property);
}

inline HANDLE Pack(POINT point) {
    if (point.x < SHRT_MIN || point.x > SHRT_MAX || point.y < SHRT_MIN || point.y > SHRT_MAX)
        return nullptr;
    return reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(DWORD(MAKELONG(point.x, point.y))) + 1);
}

inline POINT Unpack(HANDLE value) {
    const auto packed = reinterpret_cast<UINT_PTR>(value) - 1;
    return {static_cast<SHORT>(LOWORD(packed)), static_cast<SHORT>(HIWORD(packed))};
}

inline void Publish(HWND window, std::span<const RECT, 3> buttons, UINT dpi, UINT paint, bool hostedWinUI = false) {
    Clear(window);
    const auto lease = GetPropW(window, OwnerLeaseProperty);
    RECT outer{};
    if (!lease || !paint || !dpi || !GetWindowRect(window, &outer) || IsRectEmpty(&outer))
        return;

    std::array<POINT, 6> points{{{outer.left, outer.top}, {outer.right, outer.bottom}}};
    for (size_t i = 0; i < buttons.size(); ++i) {
        const auto &button = buttons[i];
        if (IsRectEmpty(&button))
            return;
        points[i + 2] = {outer.left + (button.left + button.right) / 2, outer.top + (button.top + button.bottom) / 2};
    }
    POINT diameterEnd{points[2].x + buttons[0].right - buttons[0].left, points[2].y};
    if (!LogicalToPhysicalPointForPerMonitorDPI(window, &diameterEnd))
        return;
    for (size_t i = 0; i + 1 < points.size(); ++i)
        if (!LogicalToPhysicalPointForPerMonitorDPI(window, &points[i]))
            return;
    if (diameterEnd.x <= points[2].x || dpi > SHRT_MAX)
        return;
    points.back() = {diameterEnd.x - points[2].x, static_cast<LONG>(dpi)};

    for (size_t i = 0; i < points.size(); ++i) {
        const auto packed = Pack(points[i]);
        if (!packed || !SetPropW(window, Points[i], packed)) {
            Clear(window);
            return;
        }
    }
    if ((hostedWinUI && !SetPropW(window, HostedWinUIProperty, lease)) || !SetPropW(window, LeaseProperty, lease) ||
        !SetPropW(window, PaintProperty, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(paint))))
        Clear(window);
}

struct Geometry {
    HANDLE lease{};
    UINT_PTR paint{};
    LONG diameter{};
    bool hostedWinUI{};
    std::array<LONG, 6> centers{};
    bool operator==(const Geometry &) const = default;
};

inline Geometry Read(HWND window, const RECT &outer, UINT dpi) {
    Geometry out;
    out.paint = reinterpret_cast<UINT_PTR>(GetPropW(window, PaintProperty));
    if (!out.paint)
        return {};
    out.lease = GetPropW(window, LeaseProperty);
    if (!out.lease || !GetPropW(window, OwnerProperty))
        return {};
    std::array<POINT, 6> points{};
    for (size_t i = 0; i < points.size(); ++i) {
        const auto value = GetPropW(window, Points[i]);
        if (!value)
            return {};
        points[i] = Unpack(value);
    }
    if (points[0].x != outer.left || points[0].y != outer.top || points[1].x != outer.right ||
        points[1].y != outer.bottom || points.back().y != static_cast<LONG>(dpi) || points.back().x <= 0 ||
        out.lease != GetPropW(window, OwnerLeaseProperty) ||
        out.paint != reinterpret_cast<UINT_PTR>(GetPropW(window, PaintProperty)))
        return {};
    out.diameter = points.back().x;
    out.hostedWinUI = GetPropW(window, HostedWinUIProperty) == out.lease;
    for (size_t i = 0; i < 3; ++i) {
        out.centers[i * 2] = points[i + 2].x;
        out.centers[i * 2 + 1] = points[i + 2].y;
    }
    return out;
}
} // namespace styler::startup_native_caption
