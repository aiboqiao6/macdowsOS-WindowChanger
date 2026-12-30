#include "module-snapshot.h"
#include <iostream>
using namespace styler;
int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    };
    const auto token = reinterpret_cast<HANDLE>(UINT_PTR(0x123));
    {
        ULONGLONG time{};
        unsigned calls{}, waits{};
        bool bounded = true;
        auto result = CaptureModuleSnapshotUntil(
            10,
            [&] {
                ++calls;
                if (calls < 3) {
                    SetLastError(ERROR_BAD_LENGTH);
                    return INVALID_HANDLE_VALUE;
                }
                SetLastError(0x514);
                return token;
            },
            [&] { return time; },
            [&](DWORD ms) {
                bounded = bounded && ms == 1;
                ++waits;
                time += ms;
            });
        const auto resultError = GetLastError();
        check(result == token && calls == 3 && waits == 2 && time == 2 && bounded,
              "retry only transient loader-length changes with bounded waits");
        check(resultError == 0x514, "successful snapshot preserves the capture API error state");
    }
    for (DWORD fatal : {DWORD(ERROR_ACCESS_DENIED), DWORD(ERROR_PARTIAL_COPY), DWORD(ERROR_INVALID_PARAMETER)}) {
        ULONGLONG time{};
        unsigned calls{}, waits{};
        auto result = CaptureModuleSnapshotUntil(
            10,
            [&] {
                ++calls;
                SetLastError(fatal);
                return INVALID_HANDLE_VALUE;
            },
            [&] { return time; },
            [&](DWORD ms) {
                ++waits;
                time += ms;
            });
        check(result == INVALID_HANDLE_VALUE && GetLastError() == fatal && calls == 1 && !waits,
              "preserve fatal snapshot errors without retrying a denied or wrong-architecture request");
    }
    {
        ULONGLONG time{};
        unsigned calls{}, waits{};
        auto result = CaptureModuleSnapshotUntil(
            3,
            [&] {
                ++calls;
                SetLastError(ERROR_BAD_LENGTH);
                return INVALID_HANDLE_VALUE;
            },
            [&] { return time; },
            [&](DWORD ms) {
                ++waits;
                time += ms;
            });
        check(result == INVALID_HANDLE_VALUE && GetLastError() == ERROR_TIMEOUT && time == 3 && calls == 3 &&
                  waits == 3,
              "persistent loader churn exhausts the original deadline without extending it");
    }
    {
        ULONGLONG time = 5;
        unsigned calls{}, waits{};
        auto result = CaptureModuleSnapshotUntil(
            5,
            [&] {
                ++calls;
                SetLastError(ERROR_BAD_LENGTH);
                return INVALID_HANDLE_VALUE;
            },
            [&] { return time; },
            [&](DWORD ms) {
                ++waits;
                time += ms;
            });
        check(result == INVALID_HANDLE_VALUE && GetLastError() == ERROR_TIMEOUT && !calls && !waits,
              "expired requests never capture another module snapshot");
    }
    {
        ULONGLONG time{};
        unsigned calls{}, waits{};
        auto result = CaptureModuleSnapshotUntil(
            5,
            [&] {
                ++calls;
                time = 8;
                SetLastError(ERROR_BAD_LENGTH);
                return INVALID_HANDLE_VALUE;
            },
            [&] { return time; },
            [&](DWORD ms) {
                ++waits;
                time += ms;
            });
        check(result == INVALID_HANDLE_VALUE && GetLastError() == ERROR_TIMEOUT && calls == 1 && !waits,
              "a slow failed capture cannot add a wait after the deadline");
    }
    auto real = CaptureModuleSnapshot(GetCurrentProcessId(), GetTickCount64() + 1000);
    check(real != INVALID_HANDLE_VALUE, "capture a real read-only snapshot of the owned process");
    if (real != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W entry{sizeof(entry)};
        check(Module32FirstW(real, &entry) != FALSE, "a real successful snapshot remains caller-owned and enumerable");
        CloseHandle(real);
    }
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
