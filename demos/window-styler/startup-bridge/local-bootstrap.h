#pragma once
#include "api.h"
namespace styler::startup_bridge {
inline constexpr DWORD LocalBootstrapVersion=2;
inline constexpr DWORD LocalInitialized=0x4d575301;
inline constexpr DWORD LocalStopped=0x4d575302;
struct LocalRouteTiming {
    DWORD size{sizeof(LocalRouteTiming)}, thread{};
    ULONGLONG setupMs{}, originalMs{}, dispatchMs{}, teardownMs{};
};
// Experimental, targeted same-architecture process bootstrap protocol.
struct LocalBootstrapRequest {
    DWORD size{sizeof(LocalBootstrapRequest)}, version{LocalBootstrapVersion};
    DWORD routeMode{}; // 0: existing GUI thread; 1: scoped documented USER32 API entry.
    HWND owner{};
    DWORD guiThread{};
    HWINEVENTHOOK policy{};
    wchar_t bridge[32768]{};
};
enum class LocalBootstrapStage : LONG { None, Entered, RequestValidated, ThreadValidated, DesktopReady,
    OwnerValidated, PolicyValidated, BridgeLoaded, ModulesPinned, InstallerStarted, Ready };
// Independent diagnostic envelope; request protocol 2 remains unchanged.
struct LocalBootstrapProbe {
    DWORD size{sizeof(LocalBootstrapProbe)}, version{1};
    volatile LONG phase{}; // 0: not entered, 1: running, 2: returned.
    volatile LONG stage{};
    DWORD thread{}, result{ERROR_IO_PENDING}, lastError{};
    LocalBootstrapRequest request;
};
}
