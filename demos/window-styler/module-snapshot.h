#pragma once
#include <windows.h>
#include <tlhelp32.h>

namespace styler {
// Capture one read-only loader snapshot; the caller owns a successful handle.
// Retry policy is clock-injectable so its existing request deadline is testable.
template <class Capture, class Clock, class Wait>
HANDLE CaptureModuleSnapshotUntil(ULONGLONG deadline, Capture capture, Clock clock, Wait wait) {
    for (;;) {
        if (clock() >= deadline) {
            SetLastError(ERROR_TIMEOUT);
            return INVALID_HANDLE_VALUE;
        }
        auto snapshot = capture();
        if (snapshot != INVALID_HANDLE_VALUE)
            return snapshot;
        const auto error = GetLastError();
        // Loader-list changes are retryable. Access, architecture and lifetime
        // failures retain their original error and never become a retry loop.
        if (error != ERROR_BAD_LENGTH) {
            SetLastError(error);
            return INVALID_HANDLE_VALUE;
        }
        if (clock() >= deadline) {
            SetLastError(ERROR_TIMEOUT);
            return INVALID_HANDLE_VALUE;
        }
        wait(1);
    }
}
inline HANDLE CaptureModuleSnapshot(DWORD pid, ULONGLONG deadline) {
    return CaptureModuleSnapshotUntil(
        deadline, [pid] { return CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid); }, [] { return GetTickCount64(); },
        [](DWORD milliseconds) { Sleep(milliseconds); });
}
} // namespace styler
