#include "remote-call-lifetime.h"
#include <iostream>

namespace {
struct Argument {
    HANDLE gate;
    DWORD value;
};
DWORD WINAPI Worker(void *value) {
    auto argument = static_cast<Argument *>(value);
    WaitForSingleObject(argument->gate, INFINITE);
    return argument->value; // The allocation must remain committed through this read.
}
bool IsFree(void *argument) {
    MEMORY_BASIC_INFORMATION memory{};
    return VirtualQuery(argument, &memory, sizeof(memory)) && memory.State == MEM_FREE;
}
} // namespace
int main() {
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    };
    for (const bool finished : {false, true}) {
        for (unsigned iteration = 0; iteration < 32; ++iteration) {
            auto gate = CreateEventW(nullptr, TRUE, finished, nullptr);
            auto argument = static_cast<Argument *>(
                VirtualAlloc(nullptr, sizeof(Argument), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            if (!gate || !argument)
                return 2;
            *argument = {gate, 0x4d41u + iteration};
            auto thread = CreateThread(nullptr, 0, Worker, argument, 0, nullptr);
            HANDLE observed{};
            if (!thread || !DuplicateHandle(GetCurrentProcess(), thread, GetCurrentProcess(), &observed, 0, FALSE,
                                            DUPLICATE_SAME_ACCESS))
                return 2;
            if (finished)
                WaitForSingleObject(observed, 2000);
            // Failed setup must leave the argument and thread with the caller.
            check(!styler::ReleaseRemoteArgumentAfterThread(nullptr, thread, argument) && !IsFree(argument),
                  "failed cleanup setup preserves caller ownership and live memory");
            const auto deferred = styler::ReleaseRemoteArgumentAfterThread(GetCurrentProcess(), thread, argument);
            check(deferred, "arm a one-shot completion wait with an independent process handle");
            if (!finished) {
                check(!IsFree(argument), "timed-out work retains its argument until the worker exits");
                SetEvent(gate);
            }
            const bool complete = WaitForSingleObject(observed, 2000) == WAIT_OBJECT_0;
            DWORD exit{};
            check(complete && GetExitCodeThread(observed, &exit) && exit == 0x4d41u + iteration,
                  "the worker reads intact arguments before signalling termination");
            auto deadline = GetTickCount64() + 2000;
            while (deferred && !IsFree(argument) && GetTickCount64() < deadline)
                Sleep(1);
            check(deferred && IsFree(argument), "completion releases the allocation without waiting for process exit");
            if (!deferred) {
                CloseHandle(thread);
                VirtualFree(argument, 0, MEM_RELEASE);
            }
            CloseHandle(observed);
            CloseHandle(gate);
        }
    }
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
