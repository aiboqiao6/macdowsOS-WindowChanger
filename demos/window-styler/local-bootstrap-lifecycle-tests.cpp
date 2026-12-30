// Explicitly owned endpoints, private desktop, real local hooks and actual style DLL.
#include "startup-bridge/local-bootstrap.h"
#include "startup-hook.h"
#include "protocol.h"
#include "window-rules.h"
#include <atomic>
#include <filesystem>
#include <iostream>
#include <thread>
#include <new>
#include <functional>
#include <fstream>
namespace {
using Entry = DWORD(WINAPI *)(void *);
unsigned checks{}, failures{};
bool Check(bool ok, const char *text) {
    ++checks;
    failures += !ok;
    std::cout << (ok ? "PASS " : "FAIL ") << text << std::endl;
    return ok;
}
struct Handle {
    HANDLE value{};
    ~Handle() {
        if (value)
            CloseHandle(value);
    }
};
struct Section {
    Handle handle;
    void *view{};
    bool Create(const std::wstring &name, DWORD bytes) {
        handle.value = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, name.c_str());
        if (!handle.value || GetLastError() == ERROR_ALREADY_EXISTS)
            return false;
        view = MapViewOfFile(handle.value, FILE_MAP_WRITE, 0, 0, bytes);
        return view != nullptr;
    }
    ~Section() {
        if (view)
            UnmapViewOfFile(view);
    }
};
void Pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
bool Until(const std::function<bool()> &ready, DWORD ms = 3000) {
    const auto end = GetTickCount64() + ms;
    do {
        Pump();
        if (ready())
            return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    } while (GetTickCount64() < end);
    return ready();
}
void Publish(HWND owner, HWINEVENTHOOK key, bool enabled) {
    for (auto event : styler::StartupEvents)
        if (enabled)
            SetPropW(owner, styler::StartupHookProperty(event), key);
        else
            RemovePropW(owner, styler::StartupHookProperty(event));
}
DWORD Run(Entry entry, void *argument) {
    DWORD result{ERROR_IO_PENDING};
    std::atomic<bool> done{};
    std::thread worker([&] {
        result = entry(argument);
        done = true;
    });
    Until([&] { return done.load(); }, 6000);
    worker.join();
    return result;
}
struct Gui {
    std::atomic<DWORD> id{};
    std::atomic<HWND> window{};
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, nullptr)}, create{CreateEventW(nullptr, FALSE, FALSE, nullptr)},
        quit{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::thread thread;
    Gui(HDESK desktop)
        : thread([&, desktop] {
              if (!SetThreadDesktop(desktop)) {
                  SetEvent(ready.value);
                  return;
              }
              id = GetCurrentThreadId();
              SetEvent(ready.value);
              const HANDLE waits[]{quit.value, create.value};
              for (;;) {
                  auto wait = MsgWaitForMultipleObjects(2, waits, FALSE, INFINITE, QS_ALLINPUT);
                  if (wait == WAIT_OBJECT_0)
                      break;
                  if (wait == WAIT_OBJECT_0 + 1)
                      window = CreateWindowW(L"WindowChanger.LocalLifecycle.Target", L"Lifecycle native fixture",
                                             WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 600, 360, nullptr, nullptr,
                                             GetModuleHandleW(nullptr), nullptr);
                  if (wait == WAIT_FAILED)
                      break;
                  Pump();
              }
              if (window.load())
                  DestroyWindow(window.load());
              window = nullptr;
          }) {
        Until([&] { return WaitForSingleObject(ready.value, 0) == WAIT_OBJECT_0; });
    }
    ~Gui() {
        Stop();
    }
    void Stop() {
        if (thread.joinable()) {
            SetEvent(quit.value);
            thread.join();
        }
    }
};
int OwnerChild(int argc, wchar_t **argv) {
    if (argc != 4)
        return 2;
    auto key = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(_wcstoui64(argv[3], nullptr, 10)));
    Handle section{OpenFileMappingW(FILE_MAP_WRITE, FALSE, argv[2])};
    auto view =
        section.value ? static_cast<HWND *>(MapViewOfFile(section.value, FILE_MAP_WRITE, 0, 0, sizeof(HWND))) : nullptr;
    if (!view)
        return 3;
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    auto window = CreateWindowW(cls.lpszClassName, L"Owned controller process", 0, 0, 0, 0, 0, nullptr, nullptr,
                                cls.hInstance, nullptr);
    Publish(window, key, true);
    *view = window;
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    UnmapViewOfFile(view);
    return 0;
}
} // namespace
int Lifecycle(int argc, wchar_t **argv, const wchar_t *suppliedDesktop, const wchar_t *logPath, bool api) {
    if (argc != 4)
        return 2;
    std::ofstream log(std::filesystem::path(logPath), std::ios::trunc);
    struct Redirect {
        std::streambuf *before;
        ~Redirect() {
            std::cout.rdbuf(before);
        }
    } redirect{std::cout.rdbuf(log.rdbuf())};
    const auto oldDesktop = GetThreadDesktop(GetCurrentThreadId());
    std::wstring name(suppliedDesktop);
    auto desktop = OpenDesktopW(name.c_str(), 0, FALSE, GENERIC_ALL);
    if (!Check(desktop && SetThreadDesktop(desktop), "isolate every lifecycle HWND on an owned private desktop"))
        return 1;
    WNDCLASSW host{}, target{};
    host.hInstance = target.hInstance = GetModuleHandleW(nullptr);
    host.lpfnWndProc = target.lpfnWndProc = DefWindowProcW;
    host.lpszClassName = styler::HostClass;
    target.lpszClassName = L"WindowChanger.LocalLifecycle.Target";
    RegisterClassW(&host);
    RegisterClassW(&target);
    auto owner = CreateWindowW(host.lpszClassName, L"Owned lifecycle controller", 0, 0, 0, 0, 0, nullptr, nullptr,
                               host.hInstance, nullptr);
    auto key = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId()) + 0xc0000);
    Section bridgeSection, styleSection, ownerSection;
    const auto ownerName = L"Local\\WindowChanger.Lifecycle.Owner." + std::to_wstring(GetCurrentProcessId());
    if (!Check(
            owner &&
                bridgeSection.Create(styler::startup_bridge::PolicyName(key), sizeof(styler::startup_bridge::Policy)) &&
                styleSection.Create(styler::StartupPolicyName(key), sizeof(styler::StartupPolicy)) &&
                ownerSection.Create(ownerName, sizeof(HWND)),
            "create isolated policies and controller-process handshake"))
        return 1;
    auto bridge = new (bridgeSection.view) styler::startup_bridge::Policy;
    bridge->owner = owner;
    bridge->targetPid = GetCurrentProcessId();
    const auto stylePath = std::filesystem::absolute(argv[3]).wstring();
    if (stylePath.size() >= std::size(bridge->implementation))
        return 2;
    std::copy_n(stylePath.c_str(), stylePath.size() + 1, bridge->implementation);
    auto style = new (styleSection.view) styler::StartupPolicy{};
    style->owner = owner;
    style->targetPid = GetCurrentProcessId();
    const auto rules = styler::settings::EncodeRules({styler::settings::WindowRule{}});
    style->ruleLength = static_cast<DWORD>(rules.size());
    std::copy_n(rules.c_str(), rules.size() + 1, style->rules);
    Publish(owner, key, true);
    auto module = LoadLibraryExW(std::filesystem::absolute(argv[1]).c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto entry = [&](const char *plain, const char *decorated) {
        auto p = module ? GetProcAddress(module, plain) : nullptr;
        return reinterpret_cast<Entry>(p ? p : module ? GetProcAddress(module, decorated) : nullptr);
    };
    auto init = entry("MacdowsLocalStartupInitialize", "_MacdowsLocalStartupInitialize@4");
    auto probeEntry = entry("MacdowsLocalStartupInitializeProbe", "_MacdowsLocalStartupInitializeProbe@4");
    auto stop = entry("MacdowsLocalStartupStop", "_MacdowsLocalStartupStop@4");
    auto status = entry("MacdowsLocalStartupStatus", "_MacdowsLocalStartupStatus@4");
    if (!Check(init && probeEntry && stop && status, "resolve initializer, precise stop and actual route status"))
        return 1;
    styler::startup_bridge::LocalBootstrapRequest request;
    request.owner = owner;
    request.policy = key;
    request.routeMode = api ? 1 : 0;
    auto active = [&] {
        const auto state = status(nullptr);
        return api ? (state & 1u) != 0 : state == 257;
    };
    SetLastError(0);
    CreateWindowExW(0, L"WindowChanger.Nonexistent.LifecycleClass", L"", WS_OVERLAPPEDWINDOW, 0, 0, 40, 40, nullptr,
                    nullptr, host.hInstance, nullptr);
    const auto originalError = GetLastError();
    const auto bridgePath = std::filesystem::absolute(argv[2]).wstring();
    if (bridgePath.size() >= std::size(request.bridge))
        return 2;
    std::copy_n(bridgePath.c_str(), bridgePath.size() + 1, request.bridge);
    {
        Gui gui(desktop);
        request.guiThread = gui.id;
        Check(request.guiThread != 0, "prepare an existing GUI thread without its first top-level window");
        auto wrong = request;
        wrong.guiThread = 0;
        Check(Run(init, &wrong) == ERROR_INVALID_THREAD_ID && status(nullptr) == 0,
              "invalid GUI threads cannot create partial installations");
        styler::startup_bridge::LocalBootstrapProbe invalidProbe;
        invalidProbe.version = 0;
        Check(Run(probeEntry, &invalidProbe) == ERROR_INVALID_PARAMETER && !invalidProbe.phase && status(nullptr) == 0,
              "invalid diagnostic envelopes cannot claim entry or initialize a route");
        styler::startup_bridge::LocalBootstrapProbe rejectedProbe;
        rejectedProbe.request = wrong;
        const auto rejected = Run(probeEntry, &rejectedProbe);
        Check(rejected == ERROR_INVALID_THREAD_ID && rejectedProbe.phase == 2 && rejectedProbe.result == rejected &&
                  rejectedProbe.stage ==
                      static_cast<LONG>(styler::startup_bridge::LocalBootstrapStage::RequestValidated) &&
                  rejectedProbe.thread && rejectedProbe.thread != GetCurrentThreadId() && status(nullptr) == 0,
              "a completed rejected call reports actual worker, checkpoint and nonzero result");
        bridge->targetPid++;
        Check(Run(init, &request) == ERROR_ACCESS_DENIED && status(nullptr) == 0,
              "another process policy is rejected before hook installation");
        bridge->targetPid = GetCurrentProcessId();
        styler::startup_bridge::LocalBootstrapProbe prepared;
        prepared.request = request;
        const auto initialized = Run(probeEntry, &prepared);
        Check(initialized == styler::startup_bridge::LocalInitialized && active(),
              "installation survives its short-lived initiating worker");
        Check(prepared.phase == 2 && prepared.result == initialized && prepared.thread &&
                  prepared.stage == static_cast<LONG>(styler::startup_bridge::LocalBootstrapStage::Ready),
              "successful acknowledgement includes completed target-side initialization evidence");
        SetLastError(0);
        auto invalid = CreateWindowExW(0, L"WindowChanger.Nonexistent.LifecycleClass", L"", WS_OVERLAPPEDWINDOW, 0, 0,
                                       40, 40, nullptr, nullptr, host.hInstance, nullptr);
        Check(!invalid && GetLastError() == originalError,
              "invalid application CreateWindowEx keeps its original return and Win32 error");
        Check(Run(init, &request) == ERROR_ALREADY_EXISTS && active(),
              "duplicate initialization keeps exactly one live route");
        wrong = request;
        wrong.policy = reinterpret_cast<HWINEVENTHOOK>(reinterpret_cast<UINT_PTR>(key) + 1);
        Check(Run(stop, &wrong) == ERROR_ACCESS_DENIED && active(), "a mismatched policy cannot stop the active route");
        Check(Run(stop, &request) == styler::startup_bridge::LocalStopped && status(nullptr) == 0,
              "precise stop joins installer and removes both hooks");
        Check(Run(init, &request) == styler::startup_bridge::LocalInitialized && active(),
              "explicit stop permits reinitialization on the same GUI thread");
        SetEvent(gui.create.value);
        Check(Until([&] { return gui.window.load() != nullptr; }) &&
                  GetPropW(gui.window, styler::OwnerProperty) == owner,
              "reinitialized route prepares a real immediate-show window");
        Publish(owner, key, false);
        Check(Run(stop, &request) == styler::startup_bridge::LocalStopped,
              "policy revocation and exact stop remain reversible");
        gui.Stop();
        Publish(owner, key, true);
    }
    {
        Gui gui(desktop);
        request.guiThread = gui.id;
        Check(Run(init, &request) == styler::startup_bridge::LocalInitialized,
              "install before independent GUI-thread shutdown");
        gui.Stop();
        if (api) {
            Check(active(), "process-wide API route survives initial GUI-thread exit");
            Check(Run(stop, &request) == styler::startup_bridge::LocalStopped && status(nullptr) == 0,
                  "explicit stop releases the process-wide route after initial GUI-thread exit");
        } else
            Check(Until([&] { return status(nullptr) == 0; }),
                  "GUI-thread exit removes installer and all local routes without polling it");
    }
    {
        DWORD baseline{}, after{};
        Gui gui(desktop);
        request.guiThread = gui.id;
        // Warm the CRT and USER paths before counting repeated initialization resources.
        Run(init, &request);
        Run(stop, &request);
        GetProcessHandleCount(GetCurrentProcess(), &baseline);
        bool cycles = true;
        for (unsigned i = 0; i < 24; ++i)
            cycles = Run(init, &request) == styler::startup_bridge::LocalInitialized &&
                     Run(stop, &request) == styler::startup_bridge::LocalStopped && status(nullptr) == 0 && cycles;
        GetProcessHandleCount(GetCurrentProcess(), &after);
        std::cout << "lifecycle-handles-before=" << baseline << "; after=" << after << std::endl;
        Check(cycles && after <= baseline + 2,
              "24 start-stop cycles retain no per-cycle process, thread, event or GUI handles");
    }
    {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
        auto command = L"\"" + std::wstring(exe) + L"\" --owner-child " + ownerName + L" " +
                       std::to_wstring(reinterpret_cast<UINT_PTR>(key));
        STARTUPINFOW startup{sizeof(startup)};
        startup.lpDesktop = name.data();
        PROCESS_INFORMATION child{};
        if (Check(CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                 &startup, &child),
                  "launch only an owned disposable controller process")) {
            Handle childProcess{child.hProcess}, childThread{child.hThread};
            const bool announced = Until([&] { return *static_cast<HWND *>(ownerSection.view) != nullptr; });
            auto childOwner = *static_cast<HWND *>(ownerSection.view);
            Check(announced && IsWindow(childOwner),
                  "receive the child controller HWND before publishing its policies");
            Gui gui(desktop);
            request.guiThread = gui.id;
            request.owner = childOwner;
            bridge->owner = style->owner = childOwner;
            Check(Run(init, &request) == styler::startup_bridge::LocalInitialized && active(),
                  "route tracks the actual external controlling process handle");
            SetEvent(gui.create.value);
            Check(Until([&] { return gui.window.load() != nullptr; }) &&
                      GetPropW(gui.window, styler::OwnerProperty) == childOwner,
                  "external controller owns the live GUI window before crash");
            // This process was created by this test solely to simulate controller death.
            Check(TerminateProcess(childProcess.value, 71) &&
                      WaitForSingleObject(childProcess.value, 2000) == WAIT_OBJECT_0,
                  "simulate a crash of only the disposable controller");
            Check(Until([&] { return status(nullptr) == 0; }),
                  "controller process death removes message routes and installer automatically");
            Check(Until([&] { return !GetPropW(gui.window, styler::OwnerProperty); }),
                  "controller death also restores the previously attached live window");
            request.owner = owner;
            bridge->owner = style->owner = owner;
            Check(Run(init, &request) == styler::startup_bridge::LocalInitialized && active(),
                  "a replacement controller can install after crash without stale route state");
            Check(Run(stop, &request) == styler::startup_bridge::LocalStopped && status(nullptr) == 0,
                  "replacement controller removes its own route cleanly");
        }
    }
    Publish(owner, key, false);
    DestroyWindow(owner);
    Pump();
    FreeLibrary(module);
    UnregisterClassW(target.lpszClassName, target.hInstance);
    UnregisterClassW(host.lpszClassName, host.hInstance);
    Check(status(nullptr) == 0 && SetThreadDesktop(oldDesktop),
          "all controlled routes are gone before process-scoped desktop cleanup");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}

int wmain(int argc, wchar_t **argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--owner-child"))
        return OwnerChild(argc, argv);
    if ((argc == 7 || argc == 8) && !wcscmp(argv[1], L"--lifecycle-body"))
        return Lifecycle(4, argv + 1, argv[5], argv[6], argc == 8);
    const bool api = argc == 5 && !wcscmp(argv[4], L"--api");
    if (argc != 4 && !api)
        return 2;
    const auto name = std::wstring(styler::StartupTestDesktopPrefix) + L"lifecycle-supervisor-" +
                      std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!Check(desktop != nullptr, "supervisor owns the private desktop without binding its own threads"))
        return 1;
    wchar_t temp[32768]{}, exe[32768]{};
    GetTempPathW(ARRAYSIZE(temp), temp);
    GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    auto log =
        std::filesystem::path(temp) / (L"WindowChanger-Lifecycle-" + std::to_wstring(GetCurrentProcessId()) + L".log");
    auto command = L"\"" + std::wstring(exe) + L"\" --lifecycle-body \"" +
                   std::filesystem::absolute(argv[1]).wstring() + L"\" \"" +
                   std::filesystem::absolute(argv[2]).wstring() + L"\" \"" +
                   std::filesystem::absolute(argv[3]).wstring() + L"\" " + name + L" \"" + log.wstring() + L"\"";
    if (api)
        command += L" --api";
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = const_cast<wchar_t *>(name.c_str());
    PROCESS_INFORMATION child{};
    bool launched = CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                   &startup, &child) != FALSE;
    Check(launched, "run the lifecycle workload in a disposable process so its OS background threads are isolated");
    if (launched) {
        Handle process{child.hProcess}, thread{child.hThread};
        const bool exited = WaitForSingleObject(process.value, 25000) == WAIT_OBJECT_0;
        if (!exited) {
            TerminateProcess(process.value, 99);
            WaitForSingleObject(process.value, 2000);
        }
        DWORD result{};
        GetExitCodeProcess(process.value, &result);
        std::ifstream output(log);
        std::cout << output.rdbuf();
        output.close();
        Check(exited && result == 0, "all lifecycle checks finish and all child process threads have exited");
    }
    Check(CloseDesktop(desktop) != FALSE, "after child exit the supervisor releases the private desktop successfully");
    DeleteFileW(log.c_str());
    std::cout << "supervisor-checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
