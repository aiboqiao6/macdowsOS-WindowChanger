#pragma once
#include <windows.h>
#include <memory>
#include <new>

namespace styler {
namespace remote_call_detail {
struct Completion {
    HANDLE process{}, thread{};
    void *argument{};
};
inline void CALLBACK Finished(PTP_CALLBACK_INSTANCE, void *context, PTP_WAIT wait, TP_WAIT_RESULT) {
    std::unique_ptr<Completion> call(static_cast<Completion *>(context));
    // Thread termination is the argument's lifetime boundary, including process exit.
    VirtualFreeEx(call->process, call->argument, 0, MEM_RELEASE);
    CloseHandle(call->thread);
    CloseHandle(call->process);
    CloseThreadpoolWait(wait); // One-shot wait; release completes after this callback returns.
}
} // namespace remote_call_detail
// On success takes the thread and allocation, retaining its own process handle.
// On failure the caller still owns both; never free an argument consumed by a live thread.
inline bool ReleaseRemoteArgumentAfterThread(HANDLE process, HANDLE thread, void *argument) {
    auto call = std::unique_ptr<remote_call_detail::Completion>(new (std::nothrow) remote_call_detail::Completion);
    if (!call || !DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(), &call->process, 0, FALSE,
                                  DUPLICATE_SAME_ACCESS))
        return false;
    auto wait = CreateThreadpoolWait(remote_call_detail::Finished, call.get(), nullptr);
    if (!wait) {
        CloseHandle(call->process);
        return false;
    }
    call->thread = thread;
    call->argument = argument;
    auto owned = call.release();
    SetThreadpoolWait(wait, owned->thread, nullptr);
    return true; // A signaled thread may have already completed cleanup; do not touch owned again.
}
} // namespace styler
