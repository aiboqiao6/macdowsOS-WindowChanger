#pragma once
#include "protocol.h"

// Stable C ABI. The injector calls both functions on the target window's GUI
// thread. Pointers here are local to that process, never cross-process messages.
namespace styler {
inline constexpr DWORD AdapterAbiV1 = 0x00010000;
inline constexpr UINT_PTR PluginAdapterBase = 256;
struct AdapterContextV1 {
    DWORD size = sizeof(AdapterContextV1);
    DWORD abi = AdapterAbiV1;
    HWND window{};
    HWND owner{};
    UINT_PTR adapterId{};
};
// Effective IsWindowVisible also tests the top-level HWND. During startup
// the title children can be ready while that root is intentionally hidden.
inline bool VisibleWithinRoot(HWND child, HWND root) {
    for (auto window = child; window; window = GetAncestor(window, GA_PARENT)) {
        if (window == root)
            return true;
        if (!(GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE))
            break;
    }
    return false;
}
// Optional extension for a framework with owned, untitled popup layouts.
// The supplied entry point runs the normal rules and startup-policy checks.
using AdapterWithOwnedV1 = DWORD(WINAPI *)(const AdapterContextV1 *, WINEVENTPROC);
using AdapterProbeV1 = DWORD(WINAPI *)(const AdapterContextV1 *);
using AdapterAttachV1 = DWORD(WINAPI *)(const AdapterContextV1 *);
inline bool ValidContext(const AdapterContextV1 *c) {
    return c && c->size == sizeof(AdapterContextV1) && c->abi == AdapterAbiV1 && c->adapterId >= PluginAdapterBase &&
           IsWindow(c->window) && IsWindow(c->owner);
}
} // namespace styler

// Formal runtime exports, with ExistingTitle=1 in adapters.ini:
// DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1*);
// DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1*);
// Optional read-only probe with the same signature as MacdowsTitleLayoutProbeV1:
// MacdowsTitleLayoutBeforeFirstPaintV1 may return ERROR_SUCCESS only when
// the window has become visible but its toolkit has yet to draw a first frame.
// The existing layout must arrange a real left-edge item. A computed caption
// rectangle, reserved padding or a layered child window does not qualify.
//
// Legacy research exports:
// DWORD WINAPI MacdowsAdapterProbeV1(const styler::AdapterContextV1*);
// DWORD WINAPI MacdowsAdapterAttachV1(const styler::AdapterContextV1*);
// Probe must be read-only. Unsupported layouts return ERROR_NOT_SUPPORTED.
// Attach saves originals before changing layout and publishes OwnerProperty on
// success. It must implement QueryMessage/DetachMessage/DiagnosticMessage, reject
// nested detach with TransitionBusy, and restore if owner HWND/process dies.
// All visuals must belong to the existing target rendering tree. Top-level
// popups, follow timers and added nonclient caption bands are forbidden.
