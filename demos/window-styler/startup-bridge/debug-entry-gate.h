#pragma once
#include <windows.h>
#include <cstdint>
#include <map>

namespace styler::startup_bridge {
// Controlled-launch experiment only. Caller created the process with
// DEBUG_ONLY_THIS_PROCESS, owns its handles/job and is this debugger's thread.
// Does not cover windows created by TLS/DllMain before the executable entry.
inline DWORD PauseBeforeExecutableEntry(const PROCESS_INFORMATION &child, DWORD timeout = 5000, DWORD *stage = nullptr) {
    DWORD error{};
    auto at=[&](DWORD value){if(stage&&!error)*stage=value;};
    std::map<DWORD,HANDLE> debugThreads; HANDLE debugProcess{};
    auto releaseHandles=[&]{for(auto [id,h]:debugThreads)if(h!=child.hThread)CloseHandle(h);debugThreads.clear();
        if(debugProcess&&debugProcess!=child.hProcess)CloseHandle(debugProcess);debugProcess=nullptr;};
    BYTE *entry{}; BYTE original{}; bool patched{}, initialBreakpoint{};
    auto byte = [&](BYTE value) -> DWORD {
        at(2); DWORD protection{}, ignored{}; SIZE_T written{};
        if (!VirtualProtectEx(child.hProcess, entry, 1, PAGE_EXECUTE_READWRITE, &protection)) return GetLastError();
        at(3); const bool ok = WriteProcessMemory(child.hProcess, entry, &value, 1, &written) && written == 1;
        const auto error = ok ? ERROR_SUCCESS : GetLastError();
        at(4); const bool restored = VirtualProtectEx(child.hProcess, entry, 1, protection, &ignored) != FALSE;
        if (!ok) return error ? error : ERROR_WRITE_FAULT;
        if (!restored) return GetLastError();
        at(5); return FlushInstructionCache(child.hProcess, entry, 1) ? ERROR_SUCCESS : GetLastError();
    };
    DebugSetProcessKillOnExit(FALSE);
    const auto until = GetTickCount64() + timeout;
    while (GetTickCount64() < until) {
        DEBUG_EVENT event{};
        if (!WaitForDebugEvent(&event, 50)) {
            if (GetLastError() == ERROR_SEM_TIMEOUT) continue;
            error = GetLastError(); break;
        }
        DWORD disposition = DBG_CONTINUE;
        bool reached{};
        switch (event.dwDebugEventCode) {
        case CREATE_PROCESS_DEBUG_EVENT: {
            at(1);debugProcess=event.u.CreateProcessInfo.hProcess;debugThreads.emplace(event.dwThreadId,event.u.CreateProcessInfo.hThread);
            auto image = static_cast<BYTE *>(event.u.CreateProcessInfo.lpBaseOfImage);
            IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS nt{}; SIZE_T read{};
            if (!ReadProcessMemory(child.hProcess, image, &dos, sizeof(dos), &read) || read != sizeof(dos) ||
                dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 1024 * 1024 ||
                !ReadProcessMemory(child.hProcess, image + dos.e_lfanew, &nt, sizeof(nt), &read) || read != sizeof(nt) ||
                nt.Signature != IMAGE_NT_SIGNATURE || !nt.OptionalHeader.AddressOfEntryPoint ||
                nt.OptionalHeader.AddressOfEntryPoint >= nt.OptionalHeader.SizeOfImage) error = ERROR_BAD_EXE_FORMAT;
            else {
                entry = image + nt.OptionalHeader.AddressOfEntryPoint;
                if (!ReadProcessMemory(child.hProcess, entry, &original, 1, &read) || read != 1) error = GetLastError();
                else { error = byte(0xcc); patched = !error; }
            }
            if (event.u.CreateProcessInfo.hFile) CloseHandle(event.u.CreateProcessInfo.hFile);
            // The debugger retains these until thread exit or successful detach.
            break;
        }
        case CREATE_THREAD_DEBUG_EVENT:
            debugThreads.emplace(event.dwThreadId,event.u.CreateThread.hThread); break;
        case EXIT_THREAD_DEBUG_EVENT:
            // ContinueDebugEvent closes the handle reported for this thread.
            debugThreads.erase(event.dwThreadId); break;
        case LOAD_DLL_DEBUG_EVENT:
            if (event.u.LoadDll.hFile) CloseHandle(event.u.LoadDll.hFile); break;
        case EXCEPTION_DEBUG_EVENT: {
            const auto &exception = event.u.Exception.ExceptionRecord;
            if (exception.ExceptionCode == EXCEPTION_BREAKPOINT && patched && exception.ExceptionAddress == entry &&
                event.dwThreadId == child.dwThreadId) {
                error = byte(original); if (!error) patched = false;
                at(6); CONTEXT context{}; context.ContextFlags = CONTEXT_CONTROL;
                if (!error && !GetThreadContext(child.hThread, &context)) error = GetLastError();
#ifdef _WIN64
                context.Rip = reinterpret_cast<DWORD64>(entry);
#else
                context.Eip = reinterpret_cast<DWORD>(entry);
#endif
                at(7); if (!error && !SetThreadContext(child.hThread, &context)) error = GetLastError();
                at(8); if (!error && SuspendThread(child.hThread) == DWORD(-1)) error = GetLastError();
                reached = !error;
            } else if (exception.ExceptionCode == EXCEPTION_BREAKPOINT && !initialBreakpoint) initialBreakpoint = true;
            else disposition = DBG_EXCEPTION_NOT_HANDLED;
            break;
        }
        case EXIT_PROCESS_DEBUG_EVENT:
            error = ERROR_PROCESS_ABORTED;debugThreads.clear();debugProcess=nullptr;break;
        }
        if (error && patched) { byte(original); patched = false; }
        at(9); if (!ContinueDebugEvent(event.dwProcessId, event.dwThreadId, disposition)) { error = GetLastError(); break; }
        if (reached) {
            at(10); if (!DebugActiveProcessStop(child.dwProcessId)) { error = GetLastError(); ResumeThread(child.hThread); releaseHandles();return error; }
            releaseHandles(); at(11);
            return ERROR_SUCCESS; // Exactly one explicit suspend remains for caller to release.
        }
        if (error) break;
    }
    if (patched) byte(original);
    DebugActiveProcessStop(child.dwProcessId); releaseHandles();
    return error ? error : ERROR_TIMEOUT;
}
} // namespace styler::startup_bridge
