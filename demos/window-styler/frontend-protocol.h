#pragma once
#include <windows.h>
namespace styler::frontend {
enum Command : WPARAM {
    Link = 1,
    Snapshot,
    Automatic,
    Startup,
    Refresh,
    Apply,
    Restore,
    RestoreAll,
    Exit,
    Unlink
};
inline constexpr ULONG_PTR SnapshotTag = 0x4D574351, RulesTag = 0x4D574352;
inline UINT Message() {
    static UINT id = RegisterWindowMessageW(L"Macdows.WindowChanger.QtFrontend.v1");
    return id;
}
} // namespace styler::frontend
