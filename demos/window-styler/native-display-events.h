#pragma once
#include <windows.h>

namespace styler {
// Hosts may replace the caption in place even if the new display uses
// the same DPI, and never raise WM_THEMECHANGED. Do not compare geometry.
inline constexpr bool TitleDisplayChanged(UINT message) noexcept {
    return message == WM_DISPLAYCHANGE || message == WM_DWMCOLORIZATIONCOLORCHANGED ||
           message == WM_DWMCOMPOSITIONCHANGED;
}
} // namespace styler
