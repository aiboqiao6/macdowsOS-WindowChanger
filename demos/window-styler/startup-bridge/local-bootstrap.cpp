// Experimental target-local route. Not part of the default runtime package.
#include "local-bootstrap.h"
#include "local-thread.h"
#include "api-route.h"
#include <memory>
#include <cwchar>
#include <iterator>
namespace {
struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};
thread_local styler::startup_bridge::LocalBootstrapProbe *activeProbe{};
void Note(styler::startup_bridge::LocalBootstrapStage stage) {
    if(activeProbe)InterlockedExchange(&activeProbe->stage,static_cast<LONG>(stage));
}
std::mutex control;
struct Installation {
    WINEVENTPROC dispatch{};
    HWINEVENTHOOK policy{};
    HWND owner{};
    DWORD guiThread{}, routeMode{}, result{ERROR_IO_PENDING};
    Handle ready, stop, thread, ownerProcess, gui;
};
std::unique_ptr<Installation> installation;
DWORD lastInstallerExit{ERROR_IO_PENDING};
std::atomic<DWORD> lastWakeReason{ERROR_IO_PENDING};
void Reap() {
    if (installation && WaitForSingleObject(installation->thread.value, 0) == WAIT_OBJECT_0) {
        GetExitCodeThread(installation->thread.value,&lastInstallerExit);installation.reset();
    }
}
DWORD WINAPI Installer(void *value) {
    auto &state = *static_cast<Installation *>(value);
    MSG message{};
    if(state.routeMode==0){
        SetLastError(ERROR_SUCCESS);const auto desktop=GetThreadDesktop(state.guiThread);
        if(!desktop){const auto error=GetLastError();state.result=error?error:ERROR_INVALID_HANDLE;}
        else {SetLastError(ERROR_SUCCESS);if(!SetThreadDesktop(desktop)){const auto error=GetLastError();state.result=error?error:ERROR_ACCESS_DENIED;}}
        if(state.result!=ERROR_IO_PENDING){SetEvent(state.ready.value);return state.result;}
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    }
    std::unique_ptr<styler::startup_bridge::LocalThreadRoute> route;
    if(state.routeMode==0){route=std::make_unique<styler::startup_bridge::LocalThreadRoute>(state.dispatch,state.policy,state.guiThread);
        state.result=route->Ready()?ERROR_SUCCESS:(route->Error()?route->Error():ERROR_NOT_SUPPORTED);}
    else state.result=styler::startup_bridge::api_route::Arm(state.dispatch,state.policy);
    SetEvent(state.ready.value);
    if(state.result!=ERROR_SUCCESS)return state.result;
    // No idle polling. Either endpoint dying ends both local hooks even if
    // the controlling process cannot send its normal Stop request.
    const HANDLE waits[]{state.stop.value, state.ownerProcess.value, state.routeMode?styler::startup_bridge::LocalThreadRoute::CleanupEvent():state.gui.value,styler::startup_bridge::LocalThreadRoute::InstallerEvent()};
    const DWORD count=state.routeMode?4:3;
    for (;;) {
        // Process-wide API mode has no thread-bound message hooks. It must not
        // create an artificial GUI queue before the application initializes its UI.
        const auto wait = state.routeMode ? WaitForMultipleObjects(count,waits,FALSE,INFINITE) :
            MsgWaitForMultipleObjects(count, waits, FALSE, INFINITE, QS_ALLINPUT);
        if(state.routeMode&&wait==WAIT_OBJECT_0+3){styler::startup_bridge::LocalThreadRoute::ServiceInstalls();continue;}
        if(state.routeMode&&wait==WAIT_OBJECT_0+2){styler::startup_bridge::LocalThreadRoute::ReapExitedThreads();continue;}
        if (wait >= WAIT_OBJECT_0 && wait < WAIT_OBJECT_0 + count) {lastWakeReason=wait-WAIT_OBJECT_0;break;}
        if (wait == WAIT_FAILED) {const auto error=GetLastError();lastWakeReason=0x10000|error;styler::startup_bridge::api_route::Revoke();return error;}
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message); DispatchMessageW(&message);
        }
    }
    if(state.routeMode)styler::startup_bridge::api_route::Revoke();
    return ERROR_SUCCESS;
}
struct PolicyView {
    Handle section;
    const styler::startup_bridge::Policy *view{};
    ~PolicyView() { if (view) UnmapViewOfFile(view); }
};
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupInitialize(void *argument) {
    using namespace styler::startup_bridge;
    if (!argument) return ERROR_INVALID_PARAMETER;
    try {
        const auto &request = *static_cast<const LocalBootstrapRequest *>(argument);
        if (request.size != sizeof(request) || request.version != styler::startup_bridge::LocalBootstrapVersion || request.routeMode>1 || !request.bridge[0] ||
            request.bridge[std::size(request.bridge)-1]) return ERROR_INVALID_PARAMETER;
        Note(LocalBootstrapStage::RequestValidated);
        auto pending = std::make_unique<Installation>();
        pending->gui.value = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, request.guiThread);
        if (!pending->gui.value || GetProcessIdOfThread(pending->gui.value) != GetCurrentProcessId() ||
            WaitForSingleObject(pending->gui.value, 0) != WAIT_TIMEOUT) return ERROR_INVALID_THREAD_ID;
        Note(LocalBootstrapStage::ThreadValidated);
        // A process API route binds hooks on each actual calling GUI thread.
        // Its initial thread may not have entered USER32 yet. Only mode 0
        // needs a desktop for cross-thread message-hook installation.
        if(request.routeMode==0){
            SetLastError(ERROR_SUCCESS);const auto desktop=GetThreadDesktop(request.guiThread);
            if(!desktop){const auto error=GetLastError();return error?error:ERROR_INVALID_HANDLE;}
            SetLastError(ERROR_SUCCESS);if(!SetThreadDesktop(desktop)){const auto error=GetLastError();return error?error:ERROR_ACCESS_DENIED;}
        }
        Note(LocalBootstrapStage::DesktopReady);
        wchar_t cls[64]{}; DWORD ownerPid{};
        if (!GetClassNameW(request.owner, cls, ARRAYSIZE(cls)) || wcscmp(cls, HostClass) ||
            !GetWindowThreadProcessId(request.owner, &ownerPid) ||
            GetPropW(request.owner, HookProperty(EVENT_OBJECT_CREATE)) != request.policy ||
            GetPropW(request.owner, HookProperty(EVENT_OBJECT_NAMECHANGE)) != request.policy) return ERROR_ACCESS_DENIED;
        pending->ownerProcess.value = OpenProcess(SYNCHRONIZE, FALSE, ownerPid);
        if (!pending->ownerProcess.value || WaitForSingleObject(pending->ownerProcess.value, 0) != WAIT_TIMEOUT)
            return ERROR_ACCESS_DENIED;
        Note(LocalBootstrapStage::OwnerValidated);
        PolicyView policy;
        const auto name = PolicyName(request.policy);
        policy.section.value = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
        if (policy.section.value) policy.view = static_cast<const Policy *>(
            MapViewOfFile(policy.section.value, FILE_MAP_READ, 0, 0, sizeof(Policy)));
        if (!policy.view || policy.view->version != Version || policy.view->size != sizeof(Policy) ||
            policy.view->owner != request.owner || policy.view->targetPid != GetCurrentProcessId()) return ERROR_ACCESS_DENIED;
        Note(LocalBootstrapStage::PolicyValidated);
        const std::wstring path(request.bridge);
        if (!((path.size() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/')) ||
              (path.size() >= 3 && path[0] == L'\\' && path[1] == L'\\'))) return ERROR_INVALID_NAME;
        auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) {const auto error=GetLastError();return error?error:ERROR_MOD_NOT_FOUND;}
        auto callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsStartupBridge"));
        if (!callback) callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsStartupBridge@28"));
        if (!callback) { const auto error = GetLastError(); FreeLibrary(module); return error?error:ERROR_PROC_NOT_FOUND; }
        Note(LocalBootstrapStage::BridgeLoaded);
        HMODULE pinned{};
        const bool pinnedSelf = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&MacdowsLocalStartupInitialize), &pinned) != FALSE;
        const bool pinnedBridge = pinnedSelf && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(callback), &pinned) != FALSE;
        const auto pinError = GetLastError(); FreeLibrary(module);
        if (!pinnedBridge) return pinError?pinError:ERROR_DLL_INIT_FAILED;
        Note(LocalBootstrapStage::ModulesPinned);
        std::scoped_lock lock(control);
        Reap();
        if (installation) return ERROR_ALREADY_EXISTS;
        pending->dispatch = callback; pending->policy = request.policy;
        pending->guiThread = request.guiThread; pending->owner = request.owner;pending->routeMode=request.routeMode;
        pending->ready.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        pending->stop.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!pending->ready.value || !pending->stop.value) {const auto error=GetLastError();return error?error:ERROR_NOT_ENOUGH_MEMORY;}
        lastWakeReason=ERROR_IO_PENDING;lastInstallerExit=ERROR_IO_PENDING;
        pending->thread.value = CreateThread(nullptr, 0, Installer, pending.get(), 0, nullptr);
        if (!pending->thread.value) {const auto error=GetLastError();return error?error:ERROR_NOT_ENOUGH_MEMORY;}
        installation = std::move(pending);
        Note(LocalBootstrapStage::InstallerStarted);
        if (WaitForSingleObject(installation->ready.value, 2000) != WAIT_OBJECT_0) {
            SetEvent(installation->stop.value); return ERROR_TIMEOUT;
        }
        Note(LocalBootstrapStage::Ready);
        return installation->result ? installation->result : LocalInitialized;
    } catch (...) { return ERROR_NOT_ENOUGH_MEMORY; }
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupInitializeProbe(void *argument) {
    using namespace styler::startup_bridge;
    auto probe=static_cast<LocalBootstrapProbe *>(argument);
    if(!probe||probe->size!=sizeof(*probe)||probe->version!=1)return ERROR_INVALID_PARAMETER;
    activeProbe=probe;probe->thread=GetCurrentThreadId();
    InterlockedExchange(&probe->phase,1);Note(LocalBootstrapStage::Entered);
    probe->result=MacdowsLocalStartupInitialize(&probe->request);probe->lastError=GetLastError();
    InterlockedExchange(&probe->phase,2);activeProbe=nullptr;return probe->result;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupStop(void *argument) {
    if (!argument) return ERROR_INVALID_PARAMETER;
    try {
        const auto &request = *static_cast<const styler::startup_bridge::LocalBootstrapRequest *>(argument);
        if (request.size != sizeof(request) || request.version != styler::startup_bridge::LocalBootstrapVersion) return ERROR_INVALID_PARAMETER;
        std::scoped_lock lock(control);
        Reap();
        if (!installation) return ERROR_NOT_FOUND;
        if (installation->owner != request.owner || installation->policy != request.policy ||
            installation->guiThread != request.guiThread) return ERROR_ACCESS_DENIED;
        SetEvent(installation->stop.value);
        if (WaitForSingleObject(installation->thread.value, 2500) != WAIT_OBJECT_0) return ERROR_TIMEOUT;
        installation.reset();
        return styler::startup_bridge::LocalStopped;
    } catch (...) { return ERROR_NOT_ENOUGH_MEMORY; }
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupDiagnostics(void *) {
    return styler::startup_bridge::LocalThreadRoute::Diagnostics();
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupStatus(void *) {
    std::scoped_lock lock(control);
    Reap();
    return (installation ? 1u : 0u) | (styler::startup_bridge::LocalThreadRoute::ActiveRoutes() << 8);
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupExitReason(void *) {
    std::scoped_lock lock(control);Reap();return lastInstallerExit;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupWakeReason(void *) {return lastWakeReason.load();}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsLocalStartupTiming(void *argument) {
    if(!argument||static_cast<styler::startup_bridge::LocalRouteTiming*>(argument)->size!=sizeof(styler::startup_bridge::LocalRouteTiming))return ERROR_INVALID_PARAMETER;
    *static_cast<styler::startup_bridge::LocalRouteTiming*>(argument)=styler::startup_bridge::api_route::timing;return ERROR_SUCCESS;
}
