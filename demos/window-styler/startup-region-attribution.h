#pragma once
#include "protocol.h"
#include "startup-owned-windows.h"
#include <dwmapi.h>
#include <algorithm>
#include <span>
#include <vector>
namespace styler::testing {
// Read-only markers retained for observing older captures and test fixtures.
inline constexpr wchar_t LegacyCaptionSurfaceProperty[] = L"Macdows.WindowStyler.CaptionSurface.v1";
inline constexpr wchar_t LegacyCaptionCenterProperty[] = L"Macdows.WindowStyler.CaptionSurface.ApplicationCenter.v1";
inline constexpr wchar_t LegacyCaptionRolesProperty[] = L"Macdows.WindowStyler.CaptionSurface.ApplicationRoles.v1";

inline bool UncoveredStartupRegion(HWND target, const RECT &region, HWND *blocker = nullptr,
                                   bool allowCaptionSurface = true) {
    for (auto above = GetTopWindow(nullptr); above; above = GetWindow(above, GW_HWNDNEXT)) {
        if (above == target)
            return true;
        if (allowCaptionSurface && GetPropW(target, LegacyCaptionSurfaceProperty) == above)
            continue;
        if (!IsWindowVisible(above) || IsIconic(above))
            continue;
        DWORD cloaked{};
        if (SUCCEEDED(DwmGetWindowAttribute(above, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
            continue;
        RECT bounds{}, intersection{};
        if (GetWindowRect(above, &bounds) && IntersectRect(&intersection, &region, &bounds)) {
            if (blocker)
                *blocker = above;
            return false;
        }
    }
    return false;
}
inline bool ContainsStartupRect(const RECT &outer, const RECT &inner) {
    return !IsRectEmpty(&inner) && inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

inline bool StartupRootsClearOfAuxiliary(std::span<const HWND> roots, const RECT &auxiliary) {
    // GetWindowRect includes the invisible resize borders. Keep a cloaked
    // root in this check because window queries can run after the GPU update.
    return std::all_of(roots.begin(), roots.end(), [&](HWND root) {
        RECT bounds{}, overlap{};
        return GetWindowRect(root, &bounds) && !IsRectEmpty(&bounds) && !IntersectRect(&overlap, &bounds, &auxiliary);
    });
}

struct StartupAuxiliarySnapshot {
    HWND window{};
    DWORD thread{}, pid{};
    RECT bounds{};
};

inline bool HasStartupAuxiliaryShape(LONG_PTR style, LONG_PTR extended, const RECT &bounds, UINT dpi) {
    constexpr auto required = WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP;
    constexpr auto forbidden = WS_CHILD | WS_SYSMENU | WS_THICKFRAME;
    const int limit = MulDiv(128, dpi, 96);
    return dpi && (style & WS_POPUP) && !(style & forbidden) && (style & WS_CAPTION) != WS_CAPTION &&
           (extended & required) == required && !(extended & WS_EX_APPWINDOW) && !IsRectEmpty(&bounds) &&
           static_cast<LONGLONG>(bounds.right) - bounds.left <= limit &&
           static_cast<LONGLONG>(bounds.bottom) - bounds.top <= limit;
}

inline StartupAuxiliarySnapshot ReadStartupAuxiliary(HWND window, StartupWindowScope scope, const RECT &output,
                                                     const char **rejection = nullptr) {
    if (rejection)
        *rejection = nullptr;
    const auto reject = [rejection](const char *reason) {
        if (rejection)
            *rejection = reason;
        return StartupAuxiliarySnapshot{};
    };
    if (!window || !scope.job)
        return reject("missing-window-or-job");
    if (!IsWindowVisible(window) || IsIconic(window) || GetForegroundWindow() == window ||
        GetAncestor(window, GA_ROOT) != window || GetWindowTextLengthW(window) ||
        GetPropW(window, styler::OwnerProperty))
        return reject("window-role");
    StartupAuxiliarySnapshot candidate;
    if (!GetWindowRect(window, &candidate.bounds) || !ContainsStartupRect(output, candidate.bounds) ||
        !HasStartupAuxiliaryShape(GetWindowLongPtrW(window, GWL_STYLE), GetWindowLongPtrW(window, GWL_EXSTYLE),
                                  candidate.bounds, GetDpiForWindow(window)))
        return reject("window-geometry-or-style");
    DWORD cloak{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || cloak ||
        !UncoveredStartupRegion(window, candidate.bounds, nullptr, false))
        return reject("window-composition");
    candidate.thread = GetWindowThreadProcessId(window, &candidate.pid);
    if (!candidate.thread || !candidate.pid)
        return reject("window-identity");
    if (!scope.Owns(candidate.pid))
        return reject("process-scope");
    candidate.window = window;
    return candidate;
}

inline StartupAuxiliarySnapshot ReadStartupAuxiliary(HWND window, HANDLE job, const RECT &output,
                                                     const char **rejection = nullptr) {
    return ReadStartupAuxiliary(window, StartupWindowScope{job}, output, rejection);
}

inline bool SameStartupAuxiliary(const StartupAuxiliarySnapshot &before, const StartupAuxiliarySnapshot &after) {
    return before.window && before.window == after.window && before.thread == after.thread && before.pid == after.pid &&
           EqualRect(&before.bounds, &after.bounds);
}

class StartupBackgroundCoverage {
    const RECT *auxiliary_;
    bool changed_{};

  public:
    explicit StartupBackgroundCoverage(const RECT *auxiliary) : auxiliary_(auxiliary) {}
    bool AcceptDifference(POINT point) {
        if (!auxiliary_ || !PtInRect(auxiliary_, point))
            return false;
        changed_ = true;
        return true;
    }
    bool Changed() const {
        return changed_;
    }
};

inline constexpr LONG StartupClientSampleWidth = 64;
inline constexpr LONG StartupClientSampleHeight = 56;

// Keep the horizontal sample at the same document-relative location after
// leading-edge reservation. The vertical band stays below the caption.
inline RECT StartupClientSampleRect(const RECT &crop, const RECT &client) {
    const LONG left = client.left + 12;
    const LONG top = crop.top + 88;
    const RECT sample{left, top, left + StartupClientSampleWidth, top + StartupClientSampleHeight};
    return ContainsStartupRect(crop, sample) && ContainsStartupRect(client, sample) ? sample : RECT{};
}

// Client pixels must exclude any caption overlay, including an owned overlay.
inline bool ReadStartupClientPatch(HWND window, const RECT &bounds, const RECT &patch, RECT &clientRelative) {
    RECT current{}, client{};
    if (!GetWindowRect(window, &current) || !EqualRect(&bounds, &current) || !IsWindowVisible(window) ||
        IsIconic(window) || !ContainsStartupRect(bounds, patch) || !GetClientRect(window, &client))
        return false;
    SetLastError(ERROR_SUCCESS);
    const auto ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((!ex && GetLastError() != ERROR_SUCCESS) || (ex & WS_EX_TRANSPARENT))
        return false;
    if (ex & WS_EX_LAYERED) {
        // A uniform opaque layer still supplies every pixel of the patch.
        // Require the public attributes to prove opacity without a color key.
        BYTE alpha{};
        DWORD flags{};
        if (!GetLayeredWindowAttributes(window, nullptr, &alpha, &flags) || flags != LWA_ALPHA || alpha != 255)
            return false;
    }
    DWORD cloaked{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked)
        return false;
    POINT points[] = {{client.left, client.top}, {client.right, client.bottom}};
    SetLastError(ERROR_SUCCESS);
    if (!MapWindowPoints(window, nullptr, points, 2) && GetLastError() != ERROR_SUCCESS)
        return false;
    client = {points[0].x, points[0].y, points[1].x, points[1].y};
    if (!ContainsStartupRect(client, patch) || !UncoveredStartupRegion(window, patch, nullptr, false))
        return false;

    const auto windowRegion = CreateRectRgn(0, 0, 0, 0);
    const auto difference = CreateRectRgn(patch.left - bounds.left, patch.top - bounds.top, patch.right - bounds.left,
                                          patch.bottom - bounds.top);
    bool inside{};
    if (windowRegion && difference) {
        // With no explicit window region GetWindowRgn returns ERROR.
        const auto regionType = GetWindowRgn(window, windowRegion);
        inside = regionType == ERROR || CombineRgn(difference, difference, windowRegion, RGN_DIFF) == NULLREGION;
    }
    if (difference)
        DeleteObject(difference);
    if (windowRegion)
        DeleteObject(windowRegion);
    if (!inside)
        return false;
    clientRelative = {patch.left - client.left, patch.top - client.top, patch.right - client.left,
                      patch.bottom - client.top};
    return true;
}
inline void RemoveCloakedStartupWindows(std::vector<HWND> &windows) {
    windows.erase(
        std::remove_if(windows.begin(), windows.end(),
                       [](HWND window) {
                           DWORD cloaked{};
                           return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
                                  cloaked;
                       }),
        windows.end());
}
struct StartupRegionAttribution {
    std::vector<HWND> windows;
    HWND target{}, blocker{}, appearanceBlocker{};
    bool uncovered{}, appearanceAttempted{}, appearanceResolved{}, misplaced{};
};
template <class QueryOwned>
StartupRegionAttribution AttributeStartupRegion(HWND backdrop, const RECT &region, QueryOwned queryOwned) {
    StartupRegionAttribution result;
    result.windows = queryOwned();
    RemoveCloakedStartupWindows(result.windows);
    result.target = result.windows.empty() ? backdrop : result.windows.front();
    result.uncovered = UncoveredStartupRegion(result.target, region, &result.blocker);
    // A first window can appear after the empty owned-window snapshot, with its
    // caption surface now above the backdrop. Requery ownership once; never
    // discard a frame or retry away an unrelated blocker.
    if (!result.uncovered && result.windows.empty() && result.blocker) {
        const auto candidate = GetAncestor(result.blocker, GA_ROOTOWNER);
        if (candidate && GetPropW(candidate, styler::SampleProperty) &&
            (result.blocker == candidate || GetPropW(candidate, LegacyCaptionSurfaceProperty) == result.blocker)) {
            result.appearanceAttempted = true;
            result.appearanceBlocker = result.blocker;
            auto current = queryOwned();
            RemoveCloakedStartupWindows(current);
            if (current.size() == 1 && current.front() == candidate) {
                result.windows = std::move(current);
                result.target = candidate;
                RECT bounds{};
                result.misplaced = !GetWindowRect(candidate, &bounds) || bounds.left != region.left ||
                                   bounds.top != region.top || bounds.right < region.right ||
                                   bounds.bottom < region.bottom;
                result.blocker = result.misplaced ? candidate : nullptr;
                result.uncovered = !result.misplaced && UncoveredStartupRegion(candidate, region, &result.blocker);
                result.appearanceResolved = result.uncovered;
            } else if (current.size() > 1)
                result.windows = std::move(current);
        }
    }
    return result;
}
} // namespace styler::testing
