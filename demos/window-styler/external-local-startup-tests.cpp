// External DLL loading -> target-local Windows hooks -> bridge -> real style.
// Only explicitly supplied owned targets; private desktop unless capture is selected.
#include "startup-bridge/local-bootstrap.h"
#include "startup-bridge/debug-entry-gate.h"
#include "startup-hook.h"
#include "caption-geometry.h"
#include "original-title-layout.h"
#include <array>
#include <vector>
#include <algorithm>
#include <wct.h>
#include <set>
#include "protocol.h"
#include "window-rules.h"
#include "remote-call-lifetime.h"
#include "startup-presentation-tests.h"
#include "startup-region-attribution.h"
#include "startup-owned-windows.h"
#include <tlhelp32.h>
#include <dwmapi.h>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <new>

namespace {
unsigned checks{}, failures{};
bool Check(bool ok, const char *message) {
    ++checks;
    failures += !ok;
    std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    return ok;
}
struct Handle {
    HANDLE value{};
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
struct Section {
    Handle handle;
    void *view{};
    bool Create(const std::wstring &name, DWORD size) {
        handle.value = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name.c_str());
        if (!handle.value || GetLastError() == ERROR_ALREADY_EXISTS)
            return false;
        view = MapViewOfFile(handle.value, FILE_MAP_WRITE, 0, 0, size);
        return view != nullptr;
    }
    ~Section() {
        if (view)
            UnmapViewOfFile(view);
    }
};
BYTE *Image(DWORD pid, const wchar_t *path) {
    Handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid)};
    if (snapshot.value == INVALID_HANDLE_VALUE)
        return nullptr;
    MODULEENTRY32W entry{sizeof(entry)};
    if (Module32FirstW(snapshot.value, &entry))
        do {
            if (!_wcsicmp(path, entry.szExePath))
                return entry.modBaseAddr;
        } while (Module32NextW(snapshot.value, &entry));
    return nullptr;
}
DWORD Invoke(HANDLE process, BYTE *entry, const void *argument, size_t size, DWORD &result, void *response = nullptr) {
    auto data = VirtualAllocEx(process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!data)
        return GetLastError();
    SIZE_T written{};
    if (!WriteProcessMemory(process, data, argument, size, &written) || written != size) {
        const auto error = GetLastError();
        VirtualFreeEx(process, data, 0, MEM_RELEASE);
        return error ? error : ERROR_WRITE_FAULT;
    }
    auto thread =
        CreateRemoteThread(process, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(entry), data, 0, nullptr);
    if (!thread) {
        const auto error = GetLastError();
        VirtualFreeEx(process, data, 0, MEM_RELEASE);
        return error;
    }
    const auto wait = WaitForSingleObject(thread, 2500);
    DWORD error{};
    if (wait == WAIT_OBJECT_0) {
        if (!GetExitCodeThread(thread, &result))
            error = GetLastError();
        SIZE_T read{};
        if (!error && response && (!ReadProcessMemory(process, data, response, size, &read) || read != size))
            error = GetLastError() ? GetLastError() : ERROR_READ_FAULT;
        VirtualFreeEx(process, data, 0, MEM_RELEASE);
    } else {
        error = wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError();
        if (styler::ReleaseRemoteArgumentAfterThread(process, thread, data))
            thread = nullptr;
    }
    if (thread)
        CloseHandle(thread);
    return error;
}
using styler::testing::OwnedVisibleWindows;
HWND FixtureControl(HWND root, int id) {
    struct Search {
        int id;
        HWND found{};
        unsigned visited{};
    } search{id};
    EnumChildWindows(
        root,
        [](HWND child, LPARAM value) -> BOOL {
            auto &search = *reinterpret_cast<Search *>(value);
            if (++search.visited > 512)
                return FALSE;
            if (GetDlgCtrlID(child) == search.id) {
                search.found = child;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}
bool UncoveredRegion(HWND target, const RECT &region, HWND *blocker = nullptr) {
    return styler::testing::UncoveredStartupRegion(target, region, blocker);
}
struct WindowObservation {
    HWND window{}, owner{}, root{};
    DWORD pid{}, thread{}, cloaked{}, jobError{};
    RECT bounds{};
    LONG_PTR style{}, ex{};
    bool visible{}, sample{}, inJob{}, jobKnown{}, cloakKnown{};
    wchar_t cls[256]{};
    static WindowObservation Read(HWND window, HANDLE job) {
        WindowObservation value;
        value.window = window;
        if (!window)
            return value;
        value.thread = GetWindowThreadProcessId(window, &value.pid);
        GetClassNameW(window, value.cls, ARRAYSIZE(value.cls));
        value.owner = GetWindow(window, GW_OWNER);
        value.root = GetAncestor(window, GA_ROOTOWNER);
        GetWindowRect(window, &value.bounds);
        value.style = GetWindowLongPtrW(window, GWL_STYLE);
        value.ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
        value.visible = IsWindowVisible(window) != FALSE;
        value.sample = GetPropW(window, styler::SampleProperty) != nullptr;
        value.cloakKnown =
            SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &value.cloaked, sizeof(value.cloaked)));
        auto process = value.pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, value.pid) : nullptr;
        if (process) {
            BOOL belongs{};
            value.jobKnown = IsProcessInJob(process, job, &belongs) != FALSE;
            value.inJob = belongs != FALSE;
            if (!value.jobKnown)
                value.jobError = GetLastError();
            CloseHandle(process);
        } else
            value.jobError = GetLastError();
        return value;
    }
    void Print(const char *name) const {
        std::cout << name << "; hwnd=" << window << "; pid=" << pid << "; thread=" << thread << "; owner=" << owner
                  << "; root-owner=" << root << "; visible=" << visible << "; sample=" << sample
                  << "; job-known=" << jobKnown << "; in-job=" << inJob << "; job-error=" << jobError
                  << "; cloak-known=" << cloakKnown << "; cloak=" << cloaked << "; style=" << std::hex << style
                  << "; ex=" << ex << std::dec << "; rect=" << bounds.left << "," << bounds.top << "," << bounds.right
                  << "," << bounds.bottom;
        std::wcout << L"; class=" << cls << std::endl;
    }
};
struct FirstOcclusion {
    bool saved{}, targetWasBackdrop{};
    size_t selectedWindows{};
    int frame{-1};
    LARGE_INTEGER observed{}, presented{};
    WindowObservation target, blocker, root;
    void Capture(HWND selected, HWND above, HWND backdrop, size_t count, HANDLE job) {
        if (saved)
            return;
        saved = true;
        targetWasBackdrop = selected == backdrop;
        selectedWindows = count;
        QueryPerformanceCounter(&observed);
        target = WindowObservation::Read(selected, job);
        blocker = WindowObservation::Read(above, job);
        root = WindowObservation::Read(blocker.root, job);
    }
    void Print(LARGE_INTEGER frequency) const {
        if (!saved)
            return;
        std::cout << "first-occlusion; target-was-backdrop=" << targetWasBackdrop
                  << "; selected-windows=" << selectedWindows << "; frame-kind=" << frame
                  << "; observed-minus-presented-ms="
                  << (observed.QuadPart - presented.QuadPart) * 1000.0 / frequency.QuadPart << std::endl;
        target.Print("first-occlusion-target");
        blocker.Print("first-occlusion-blocker");
        root.Print("first-occlusion-blocker-root");
    }
};
void Pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
bool Await(HANDLE event, DWORD timeout = 5000) {
    const auto end = GetTickCount64() + timeout;
    do {
        Pump();
        if (WaitForSingleObject(event, 0) == WAIT_OBJECT_0)
            return true;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    } while (GetTickCount64() < end);
    return false;
}
bool AwaitProfile(HANDLE done, DWORD pid, DWORD timeout) {
    auto session = OpenThreadWaitChainSession(0, nullptr);
    std::set<std::string> seen;
    const auto end = GetTickCount64() + timeout;
    auto next = GetTickCount64();
    while (GetTickCount64() < end) {
        Pump();
        if (WaitForSingleObject(done, 0) == WAIT_OBJECT_0) {
            if (session)
                CloseThreadWaitChainSession(session);
            return true;
        }
        if (session && GetTickCount64() >= next) {
            next = GetTickCount64() + 200;
            struct Search {
                DWORD pid;
                std::set<DWORD> threads;
                std::vector<std::pair<DWORD, std::wstring>> windows;
            } search{pid};
            EnumWindows(
                [](HWND window, LPARAM value) -> BOOL {
                    auto &search = *reinterpret_cast<Search *>(value);
                    DWORD pid{};
                    const auto thread = GetWindowThreadProcessId(window, &pid);
                    if (pid == search.pid) {
                        search.threads.insert(thread);
                        wchar_t cls[256]{};
                        GetClassNameW(window, cls, ARRAYSIZE(cls));
                        auto description = std::wstring(cls) + L"; style=" +
                                           std::to_wstring(GetWindowLongPtrW(window, GWL_STYLE)) + L"; ex=" +
                                           std::to_wstring(GetWindowLongPtrW(window, GWL_EXSTYLE)) + L"; owned=" +
                                           std::to_wstring(GetPropW(window, styler::OwnerProperty) != nullptr) +
                                           L"; owner-window=" + std::to_wstring(GetWindow(window, GW_OWNER) != nullptr);
                        search.windows.push_back({thread, description});
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&search));
            for (const auto &[thread, cls] : search.windows) {
                std::string key = "window-thread=" + std::to_string(thread) + "; class=";
                for (wchar_t c : cls)
                    key += c < 128 ? static_cast<char>(c) : '?';
                if (seen.insert(key).second)
                    std::cout << key << std::endl;
            }
            for (auto thread : search.threads) {
                WAITCHAIN_NODE_INFO nodes[WCT_MAX_NODE_COUNT]{};
                DWORD count = WCT_MAX_NODE_COUNT;
                BOOL cycle{};
                if (GetThreadWaitChain(session, 0, WCT_OUT_OF_PROC_FLAG, thread, &count, nodes, &cycle)) {
                    std::string chain =
                        "wait-chain-root=" + std::to_string(thread) + "; cycle=" + std::to_string(cycle);
                    for (DWORD i = 0; i < count; ++i) {
                        chain += "; type=" + std::to_string(nodes[i].ObjectType) +
                                 ",status=" + std::to_string(nodes[i].ObjectStatus);
                        if (nodes[i].ObjectType == WctMutexType) {
                            chain += ",name=";
                            for (wchar_t c : nodes[i].LockObject.ObjectName) {
                                if (!c)
                                    break;
                                chain += c < 128 ? static_cast<char>(c) : '?';
                            }
                        }
                        if (nodes[i].ObjectType == WctThreadType)
                            chain += ",pid=" + std::to_string(nodes[i].ThreadObject.ProcessId) +
                                     ",tid=" + std::to_string(nodes[i].ThreadObject.ThreadId);
                    }
                    if (seen.insert(chain).second)
                        std::cout << chain << std::endl;
                }
            }
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    if (session)
        CloseThreadWaitChainSession(session);
    return false;
}
} // namespace
void InspectTitleCapabilities(HWND window, DWORD pid, HANDLE job, const std::wstring &desktop,
                              const std::filesystem::path &executable, const std::filesystem::path &report,
                              bool raster) {
    const auto command = L"\"" + executable.wstring() + L"\" " + std::to_wstring(reinterpret_cast<UINT_PTR>(window)) +
                         L" " + std::to_wstring(pid) + L" \"" + report.wstring() + L"\"";
    auto mutableCommand = command + (raster ? L" --original-raster" : L"");
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = const_cast<wchar_t *>(desktop.c_str());
    PROCESS_INFORMATION child{};
    if (!Check(CreateProcessW(executable.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE,
                              CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup, &child) != FALSE,
               "start a separate read-only title capability probe"))
        return;
    Handle process{child.hProcess}, thread{child.hThread};
    if (!Check(AssignProcessToJobObject(job, process.value) != FALSE,
               "bind the read-only probe to the owned test job")) {
        TerminateProcess(process.value, 90);
        WaitForSingleObject(process.value, 1000);
        return;
    }
    if (ResumeThread(thread.value) == DWORD(-1) || !Await(process.value, 4000)) {
        TerminateProcess(process.value, 91);
        WaitForSingleObject(process.value, 1000);
        Check(false, "public UIA title capability inspection completes within four seconds");
        return;
    }
    DWORD code{};
    GetExitCodeProcess(process.value, &code);
    std::cout << "title-capability-exit-code=" << code << std::endl;
    Check(code == 0, "public UIA title capability inspection completes successfully");
    std::ifstream input(report, std::ios::binary);
    std::string contents((std::istreambuf_iterator<char>(input)), {});
    const auto summary = contents.rfind("],");
    std::cout << "title-capability-summary="
              << (summary == std::string::npos ? "incomplete" : contents.substr(summary + 2)) << std::endl;
    std::wcout << L"title-capability-report=" << report.wstring() << std::endl;
}
int wmain(int argc, wchar_t **argv) {
    const bool installedCaption = argc == 8 && !wcscmp(argv[6], L"--installed-caption");
    const bool titleRaster = argc == 8 && !wcscmp(argv[6], L"--installed-title-raster");
    const bool titleCapabilities = titleRaster || (argc == 8 && !wcscmp(argv[6], L"--installed-title-capabilities"));
    const bool delayedUser32 = argc == 7 && !wcscmp(argv[6], L"--entry-api-delayed-launch");
    const bool futurePresentation = argc == 9 && !wcscmp(argv[6], L"--entry-api-thread-presentation");
    const bool profile = argc == 7 && !wcscmp(argv[6], L"--entry-api-profile");
    const bool frameworkControl = argc == 8 && !wcscmp(argv[6], L"--api-framework-control");
    const bool routeControl = frameworkControl || (argc == 7 && !wcscmp(argv[6], L"--entry-api-control"));
    const bool crossThread = argc == 7 && !wcscmp(argv[6], L"--entry-api-cross-thread");
    const bool apiRoute =
        crossThread || installedCaption || titleCapabilities || delayedUser32 || futurePresentation || profile ||
        routeControl ||
        (argc > 6 && (!wcscmp(argv[6], L"--installed-api") || !wcscmp(argv[6], L"--entry-api-launch") ||
                      !wcscmp(argv[6], L"--api-presentation") || !wcscmp(argv[6], L"--entry-api-presentation") ||
                      !wcscmp(argv[6], L"--api-framework")));
    const bool installed = installedCaption || titleCapabilities ||
                           (argc == 8 && (!wcscmp(argv[6], L"--installed") || !wcscmp(argv[6], L"--installed-api")));
    const bool entryLaunch =
        crossThread || delayedUser32 || futurePresentation || profile || (routeControl && !frameworkControl) ||
        installed || (argc == 7 && (!wcscmp(argv[6], L"--entry-launch") || !wcscmp(argv[6], L"--entry-api-launch"))) ||
        (argc == 9 && (!wcscmp(argv[6], L"--entry-presentation") || !wcscmp(argv[6], L"--entry-api-presentation")));
    const bool framework =
        argc == 8 && (frameworkControl || !wcscmp(argv[6], L"--framework") || !wcscmp(argv[6], L"--api-framework"));
    std::wstring fixtureKind = framework ? argv[7] : L"";
    if (fixtureKind.ends_with(L"-async-show"))
        fixtureKind.resize(fixtureKind.size() - 11);
    else if (fixtureKind.ends_with(L"-async-position"))
        fixtureKind.resize(fixtureKind.size() - 15);
    const bool presentation =
        installedCaption || futurePresentation || framework ||
        (argc == 9 && (!wcscmp(argv[6], L"--presentation") || !wcscmp(argv[6], L"--entry-presentation") ||
                       !wcscmp(argv[6], L"--api-presentation") || !wcscmp(argv[6], L"--entry-api-presentation")));
    if (argc != 6 && !presentation && !entryLaunch)
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto dllPath = std::filesystem::absolute(argv[1]).wstring();
    const auto bridgePath = std::filesystem::absolute(argv[2]).wstring();
    const auto stylePath = std::filesystem::absolute(argv[3]).wstring();
    const auto targetPath = std::filesystem::absolute(argv[4]).wstring();
    const auto output = std::filesystem::absolute(argv[5]);
    std::filesystem::create_directories(output);
    const auto id = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const auto prefix =
        (framework ? L"Local\\Macdows.WindowStyler.Fixture." : L"Local\\WindowChanger.LocalBootstrap.") + id;
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, (prefix + (framework ? L".Ready" : L".ready")).c_str())};
    Handle start{CreateEventW(nullptr, TRUE, FALSE, (prefix + (framework ? L".Start" : L".start")).c_str())};
    Handle done{CreateEventW(nullptr, TRUE, FALSE, (prefix + L".done").c_str())};
    Handle stop{CreateEventW(nullptr, TRUE, FALSE, (prefix + L".stop").c_str())};
    const auto originalDesktop = GetThreadDesktop(GetCurrentThreadId());
    auto desktopName = std::wstring(styler::StartupTestDesktopPrefix) + L"external-local-" + id;
    auto desktop =
        presentation ? nullptr : CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (presentation) {
        wchar_t current[256]{};
        DWORD bytes{};
        if (!GetUserObjectInformationW(originalDesktop, UOI_NAME, current, sizeof(current), &bytes))
            return 1;
        desktopName = current;
    }
    if (!Check(ready.value && start.value && done.value && stop.value &&
                   (presentation || (desktop && SetThreadDesktop(desktop))),
               presentation ? "use active desktop for explicit owned-region capture"
                            : "create isolated startup gates and enter an owned private desktop"))
        return 1;
    WNDCLASSW host{};
    host.hInstance = GetModuleHandleW(nullptr);
    host.lpfnWndProc = DefWindowProcW;
    host.lpszClassName = styler::HostClass;
    RegisterClassW(&host);
    auto owner = CreateWindowW(host.lpszClassName, L"External startup controller", 0, 0, 0, 0, 0, nullptr, nullptr,
                               host.hInstance, nullptr);
    Handle job{CreateJobObjectW(nullptr, nullptr)};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!Check(owner && job.value &&
                   SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)),
               "bound all launched fixture processes to this test's lifetime"))
        return 1;
    const auto report = output / (id + L".txt");
    auto command = L"\"" + targetPath + L"\" --external-target " + std::to_wstring(reinterpret_cast<UINT_PTR>(owner)) +
                   L" " + id + L" \"" + report.wstring() + L"\"";
    if (installed)
        command = L"\"" + targetPath + L"\" " + argv[7];
    else if (framework)
        command = L"\"" + targetPath + L"\" --presentation-fixture " + std::wstring(argv[7]) + L" --fixture-gate " + id;
    else if (presentation)
        command += (futurePresentation ? L" --presentation-future " : L" --presentation ") + std::wstring(argv[7]) +
                   L" " + argv[8];
    else if (apiRoute && !installed)
        command += crossThread ? L" --cross-thread" : routeControl ? L" --route-control-future" : L" --future-thread";
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = desktopName.data();
    PROCESS_INFORMATION child{};
    if (!Check(CreateProcessW(targetPath.c_str(), command.data(), nullptr, nullptr, FALSE,
                              (entryLaunch ? DEBUG_ONLY_THIS_PROCESS : CREATE_SUSPENDED) | CREATE_NO_WINDOW, nullptr,
                              nullptr, &startup, &child),
               "start only the explicitly gated target"))
        return 1;
    Handle process{child.hProcess}, mainThread{child.hThread};
    if (!AssignProcessToJobObject(job.value, process.value)) {
        TerminateProcess(process.value, 99);
        return 1;
    }
    if (entryLaunch) {
        // Pre-signal the fixture's optional gate: the application cannot wait
        // for our installation once its normal entry point begins executing.
        SetEvent(start.value);
        DWORD entryStage{};
        const auto entryError = styler::startup_bridge::PauseBeforeExecutableEntry(child, 5000, &entryStage);
        std::cout << "entry-pause-error=" << entryError << "; stage=" << entryStage << std::endl;
        if (!Check(!entryError,
                   "pause the owned executable at its normal entry point without an application creation gate"))
            return 1;
        if (delayedUser32 && !Check(!GetThreadDesktop(child.dwThreadId),
                                    "the initial application thread has no USER32 desktop before GUI initialization"))
            return 1;
    } else {
        ResumeThread(mainThread.value);
        if (!Check(Await(ready.value), "target loader is initialized but its first application HWND is still gated"))
            return 1;
    }
    const auto policyKey = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId()) + 0xa0000);
    Section bridgeSection, styleSection;
    if (!Check(bridgeSection.Create(styler::startup_bridge::PolicyName(policyKey),
                                    sizeof(styler::startup_bridge::Policy)) &&
                   styleSection.Create(styler::StartupPolicyName(policyKey), sizeof(styler::StartupPolicy)),
               "create both policy mappings for the exact target PID"))
        return 1;
    auto bridge = new (bridgeSection.view) styler::startup_bridge::Policy;
    bridge->owner = owner;
    bridge->targetPid = child.dwProcessId;
    if (stylePath.size() >= std::size(bridge->implementation))
        return 2;
    std::copy_n(stylePath.c_str(), stylePath.size() + 1, bridge->implementation);
    auto policy = new (styleSection.view) styler::StartupPolicy{};
    policy->owner = owner;
    policy->targetPid = child.dwProcessId;
    styler::settings::WindowRule global;
    global.inject = !routeControl;
    const auto rules = styler::settings::EncodeRules({global});
    policy->ruleLength = static_cast<DWORD>(rules.size());
    std::copy_n(rules.c_str(), rules.size() + 1, policy->rules);
    for (auto event : styler::StartupEvents)
        SetPropW(owner, styler::StartupHookProperty(event), policyKey);
    auto local =
        LoadLibraryExW(dllPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto init = local ? GetProcAddress(local, "MacdowsLocalStartupInitializeProbe") : nullptr;
    auto finish = local ? GetProcAddress(local, "MacdowsLocalStartupStop") : nullptr;
    if (local && !init)
        init = GetProcAddress(local, "_MacdowsLocalStartupInitializeProbe@4");
    if (local && !finish)
        finish = GetProcAddress(local, "_MacdowsLocalStartupStop@4");
    if (!Check(local && init && finish, "resolve only the experimental bootstrap protocol exports"))
        return 1;
    auto load = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HMODULE system{};
    wchar_t systemPath[32768]{};
    const bool systemReady =
        load &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(load), &system) &&
        GetModuleFileNameW(system, systemPath, ARRAYSIZE(systemPath));
    auto systemRemote = systemReady ? Image(child.dwProcessId, systemPath) : nullptr;
    DWORD result{};
    auto remoteLoad =
        systemRemote ? systemRemote + (reinterpret_cast<BYTE *>(load) - reinterpret_cast<BYTE *>(system)) : nullptr;
    if (!Check(remoteLoad && Invoke(process.value, remoteLoad, dllPath.c_str(), (dllPath.size() + 1) * sizeof(wchar_t),
                                    result) == ERROR_SUCCESS,
               "load the experimental DLL from outside the target without system hook registration"))
        return 1;
    auto remote = Image(child.dwProcessId, dllPath.c_str());
    if (!Check(remote != nullptr, "verify the exact experimental module origin in the owned target"))
        return 1;
    styler::startup_bridge::LocalBootstrapRequest request;
    request.owner = owner;
    request.guiThread = child.dwThreadId;
    request.policy = policyKey;
    request.routeMode = apiRoute ? 1 : 0;
    if (bridgePath.size() >= std::size(request.bridge))
        return 2;
    std::copy_n(bridgePath.c_str(), bridgePath.size() + 1, request.bridge);
    const auto initEntry = remote + (reinterpret_cast<BYTE *>(init) - reinterpret_cast<BYTE *>(local));
    styler::startup_bridge::LocalBootstrapProbe probe;
    probe.request = request;
    const auto error = Invoke(process.value, initEntry, &probe, sizeof(probe), result, &probe);
    std::cout << "bootstrap-probe-phase=" << probe.phase << "; checkpoint=" << probe.stage
              << "; target-thread=" << probe.thread << "; function-result=" << probe.result
              << "; function-last-error=" << probe.lastError << std::endl;
    std::cout << "external-initialization-error=" << error << "; route-mode=" << request.routeMode
              << "; target-result=" << result << std::endl;
    if (!Check(error == ERROR_SUCCESS && probe.phase == 2 && probe.result == result &&
                   result == styler::startup_bridge::LocalInitialized,
               "receive versioned nonzero acknowledgement before releasing window creation"))
        return 1;
    if (installed) {
        auto state = GetProcAddress(local, "MacdowsLocalStartupStatus");
        if (!state)
            state = GetProcAddress(local, "_MacdowsLocalStartupStatus@4");
        if (state) {
            DWORD code{};
            auto query =
                Invoke(process.value, remote + (reinterpret_cast<BYTE *>(state) - reinterpret_cast<BYTE *>(local)),
                       &request, sizeof(request), code);
            std::cout << "before-entry-status-query=" << query << "; installed-state=" << code << std::endl;
        }
    }
    HWND backdrop{};
    HBRUSH backdropBrush{};
    std::vector<HWND> installedWindows;
    if (installedCaption) {
        PresentedStartup capture;
        if (!Check(SUCCEEDED(capture.Initialize()), "initialize active output capture for an owned launch"))
            return 1;
        backdropBrush = CreateSolidBrush(PresentedStartup::Background);
        WNDCLASSW backdropClass{};
        backdropClass.hInstance = host.hInstance;
        backdropClass.lpfnWndProc = DefWindowProcW;
        backdropClass.lpszClassName = L"WindowChanger.OwnedLaunch.Backdrop";
        backdropClass.hbrBackground = backdropBrush;
        RegisterClassW(&backdropClass);
        backdrop = CreateWindowExW(WS_EX_TOOLWINDOW, backdropClass.lpszClassName, L"", WS_POPUP, 0, 0,
                                   GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr,
                                   host.hInstance, nullptr);
        if (!Check(backdrop != nullptr, "create a temporary owned background for unambiguous pre-launch pixels"))
            return 1;
        ShowWindow(backdrop, SW_SHOW);
        SetForegroundWindow(backdrop);
        UpdateWindow(backdrop);
        DwmFlush();
        bool backdropVisible{};
        const auto baselineEnd = GetTickCount64() + 1000;
        while (!backdropVisible && GetTickCount64() < baselineEnd) {
            UINT n{};
            backdropVisible = capture.Sample(16, n) == PresentedStartup::Frame::Background;
            Pump();
        }
        if (!Check(backdropVisible, "confirm the owned background is presented before releasing the application"))
            return 1;
        DwmFlush();
        if (!Check(SUCCEEDED(capture.CaptureBaseline()), "retain the GPU background for target-region attribution"))
            return 1;
        unsigned styled{}, unstyled{}, missed{}, unavailable{}, background{}, disappeared{}, multiple{}, notExposed{},
            occluded{};
        bool visible{};
        LARGE_INTEGER frequency{}, began{}, first{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&began);
        Check(ResumeThread(mainThread.value) != DWORD(-1),
              "release the owned installed program for caption-only pixel observation");
        const auto end = GetTickCount64() + 5500;
        auto locate = [&](POINT &origin) {
            auto windows = OwnedVisibleWindows(job.value);
            windows.erase(std::remove_if(windows.begin(), windows.end(),
                                         [&](HWND window) {
                                             DWORD cloaked{};
                                             return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked,
                                                                                    sizeof(cloaked))) &&
                                                    cloaked;
                                         }),
                          windows.end());
            if (windows.empty()) {
                ++notExposed;
                return false;
            }
            if (windows.size() != 1) {
                ++multiple;
                return false;
            }
            RECT rect{};
            if (!GetWindowRect(windows.front(), &rect))
                return false;
            static unsigned diagnostics{};
            if (diagnostics++ < 1) {
                RECT bounds{};
                DwmGetWindowAttribute(windows.front(), DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
                std::cout << "caption-window=" << windows.front() << "; rect=" << rect.left << "," << rect.top << ","
                          << rect.right << "," << rect.bottom << "; dwm-bounds=" << bounds.left << "," << bounds.top
                          << "," << bounds.right << "," << bounds.bottom << "; dpi=" << GetDpiForWindow(windows.front())
                          << "; style=" << GetWindowLongPtrW(windows.front(), GWL_STYLE)
                          << "; original-title-placement="
                          << reinterpret_cast<UINT_PTR>(
                                 GetPropW(windows.front(), styler::chrome::OriginalTitleProperty))
                          << "; client-offset=" << ([&] {
                                 POINT p{};
                                 ClientToScreen(windows.front(), &p);
                                 return p.y - rect.top;
                             })()
                          << "; exstyle=" << GetWindowLongPtrW(windows.front(), GWL_EXSTYLE);
                for (auto metric :
                     {styler::Metric::CaptionPaints, styler::Metric::ClientPaints, styler::Metric::CaptionTop,
                      styler::Metric::CaptionBottom, styler::Metric::AdapterMode, styler::Metric::ButtonCenterX,
                      styler::Metric::ButtonCenterY}) {
                    DWORD_PTR value{};
                    auto sent = SendMessageTimeoutW(windows.front(), styler::DiagnosticMessage(), WPARAM(metric), 0,
                                                    SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &value);
                    std::cout << "; metric-" << WPARAM(metric) << "=" << (sent ? value : 0);
                }
                std::cout << std::endl;
            }
            const RECT region{rect.left, rect.top, rect.left + LONG(PresentedStartup::Right - PresentedStartup::Left),
                              rect.top + LONG(PresentedStartup::Bottom - PresentedStartup::Top)};
            if (!UncoveredRegion(windows.front(), region)) {
                ++occluded;
                return false;
            }
            origin = {rect.left, rect.top};
            return true;
        };
        while (GetTickCount64() < end && !unavailable) {
            UINT updates{};
            LARGE_INTEGER presented{};
            const auto frame = capture.Sample(16, updates, &presented, nullptr, locate);
            missed += updates > 1 ? updates - 1 : 0;
            unavailable += frame == PresentedStartup::Frame::Unavailable;
            if (frame == PresentedStartup::Frame::Styled) {
                ++styled;
                visible = true;
                if (!first.QuadPart)
                    first = presented;
            } else if (frame == PresentedStartup::Frame::Changed)
                ++unstyled;
            else if (frame == PresentedStartup::Frame::Background) {
                ++background;
                if (visible)
                    ++disappeared;
            } else if (frame == PresentedStartup::Frame::NoUpdate && updates && visible)
                ++disappeared;
            Pump();
        }
        std::cout << "caption-styled=" << styled << "; caption-unclassified=" << unstyled << "; coalesced=" << missed
                  << "; unavailable=" << unavailable << "; disappeared=" << disappeared
                  << "; baseline-background=" << background << "; not-exposed=" << notExposed
                  << "; occluded=" << occluded << "; multiple-roots=" << multiple;
        if (first.QuadPart)
            std::cout << "; first-caption-ms=" << (first.QuadPart - began.QuadPart) * 1000.0 / frequency.QuadPart;
        std::cout << std::endl;
        capture.SaveChanged(output / L"owned-caption");
        Check(!occluded, "owned caption region is never hidden by another window during observation");
        Check(!unavailable && !missed, "caption observation has no unavailable or coalesced compositor updates");
        Check(styled && !unstyled && !disappeared && !multiple,
              "every classified owned-region sample retains the expected styled caption");
        installedWindows = OwnedVisibleWindows(job.value);
    } else if (presentation) {
        PresentedStartup capture;
        if (!Check(SUCCEEDED(capture.Initialize()),
                   "initialize Desktop Duplication before releasing the creation gate"))
            return 1;
        backdropBrush = CreateSolidBrush(PresentedStartup::Background);
        WNDCLASSW cls{};
        cls.hInstance = host.hInstance;
        cls.lpfnWndProc = DefWindowProcW;
        cls.lpszClassName = L"WindowChanger.ExternalLocal.Backdrop";
        cls.hbrBackground = backdropBrush;
        RegisterClassW(&cls);
        backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"",
                                   WS_POPUP, PresentedStartup::Left - 24, PresentedStartup::Top - 24, 248, 208, nullptr,
                                   nullptr, host.hInstance, nullptr);
        if (!Check(backdrop != nullptr, "occlude the sampled region with this test's own backdrop"))
            return 1;
        ShowWindow(backdrop, SW_SHOWNOACTIVATE);
        UpdateWindow(backdrop);
        DwmFlush();
        bool background{};
        const auto backgroundEnd = GetTickCount64() + 1000;
        while (!background && GetTickCount64() < backgroundEnd) {
            UINT n{};
            background = capture.Sample(16, n) == PresentedStartup::Frame::Background;
            Pump();
        }
        if (!Check(background, "confirm only the owned backdrop is visible before creation"))
            return 1;
        const bool childTitle = framework && (fixtureKind == L"composition-title-child-controls" ||
                                              (fixtureKind == L"composition-title-nested-controls" ||
                                               fixtureKind == L"composition-title-mirrored-controls"));
        const bool originalTitle = childTitle || (framework && fixtureKind == L"composition-title-controls");
        unsigned styled{}, unstyled{}, blank{}, missed{}, unavailable{}, disappeared{}, overwrittenControls{},
            occluded{}, misplaced{}, multiple{};
        bool visible{};
        struct UpdateGap {
            UINT updates{};
            LONGLONG sinceStart{}, frameAge{}, attemptGap{}, priorSample{}, priorAttribution{}, priorPump{};
            PresentedStartup::UpdateRegion region{};
            LONGLONG priorAcquire{}, priorMap{};
        };
        std::array<UpdateGap, 32> gaps{};
        size_t gapCount{};
        LONGLONG attributionTicks{};
        HWND firstBlocker{}, firstAppearanceRoot{}, firstAppearanceBlocker{};
        FirstOcclusion firstOcclusion;
        bool occlusionNeedsFrame{};
        unsigned ownedAppearances{};
        auto locate = [&](POINT &origin) {
            origin = {PresentedStartup::Left, PresentedStartup::Top};
            const RECT region{LONG(PresentedStartup::Left), LONG(PresentedStartup::Top), LONG(PresentedStartup::Right),
                              LONG(PresentedStartup::Bottom)};
            LARGE_INTEGER started{}, finished{};
            QueryPerformanceCounter(&started);
            auto attribution = styler::testing::AttributeStartupRegion(backdrop, region,
                                                                       [&] { return OwnedVisibleWindows(job.value); });
            QueryPerformanceCounter(&finished);
            attributionTicks = finished.QuadPart - started.QuadPart;
            auto &windows = attribution.windows;
            const auto target = attribution.target;
            multiple += windows.size() > 1;
            if (attribution.appearanceResolved) {
                ++ownedAppearances;
                if (!firstAppearanceRoot) {
                    firstAppearanceRoot = target;
                    firstAppearanceBlocker = attribution.appearanceBlocker;
                }
            }
            if (attribution.misplaced)
                ++misplaced;
            else if (target != backdrop) {
                RECT rect{};
                if (!GetWindowRect(target, &rect) || rect.left != LONG(PresentedStartup::Left) ||
                    rect.top != LONG(PresentedStartup::Top))
                    ++misplaced;
            }
            if (!attribution.uncovered) {
                ++occluded;
                if (!firstOcclusion.saved) {
                    firstBlocker = attribution.blocker;
                    firstOcclusion.Capture(target, firstBlocker, backdrop, windows.size(), job.value);
                    occlusionNeedsFrame = true;
                }
            }

            // Retain and classify every acquired frame, including ambiguous ones.
            // Occlusion/geometry ambiguity invalidates this entire trial below.
            return true;
        };
        LARGE_INTEGER frequency{}, began{}, first{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&began);
        if (entryLaunch)
            ResumeThread(mainThread.value);
        else
            SetEvent(start.value);
        const auto end = GetTickCount64() + 2000;
        LONGLONG priorStart = began.QuadPart, priorSample{}, priorAttribution{}, priorPump{};
        PresentedStartup::SampleDiagnostics priorDetails{};
        while (GetTickCount64() < end && !unavailable) {
            UINT updates{};
            LARGE_INTEGER presented{}, sampleStart{}, sampleEnd{}, pumpEnd{};
            PresentedStartup::ClientSample client;
            PresentedStartup::ClientSample retained{170, 10, 195, 35, 0x22aa99, 625};
            if (childTitle) {
                const auto dpi = GetDpiForSystem();
                retained.left = MulDiv(98, dpi, 96);
                retained.right = MulDiv(110, dpi, 96);
                retained.top = MulDiv(5, dpi, 96);
                retained.bottom = MulDiv(20, dpi, 96);
                retained.minimum = (retained.right - retained.left) * (retained.bottom - retained.top);
            }
            attributionTicks = 0;
            QueryPerformanceCounter(&sampleStart);
            PresentedStartup::SampleDiagnostics details{};
            const auto frame = capture.Sample(16, updates, &presented, &client, locate,
                                              originalTitle ? &retained : nullptr, {}, {}, &details);
            QueryPerformanceCounter(&sampleEnd);
            if (updates > 1 && gapCount < gaps.size()) {
                gaps[gapCount++] = {updates,
                                    presented.QuadPart - began.QuadPart,
                                    sampleEnd.QuadPart - presented.QuadPart,
                                    sampleStart.QuadPart - priorStart,
                                    priorSample,
                                    priorAttribution,
                                    priorPump,
                                    details.updateRegion,
                                    priorDetails.acquireTicks,
                                    priorDetails.mapTicks};
            }
            if (occlusionNeedsFrame) {
                firstOcclusion.frame = static_cast<int>(frame);
                firstOcclusion.presented = presented;
                occlusionNeedsFrame = false;
            }
            missed += updates > 1 ? updates - 1 : 0;
            unavailable += frame == PresentedStartup::Frame::Unavailable;
            if (frame == PresentedStartup::Frame::Styled || frame == PresentedStartup::Frame::Changed) {
                styled += frame == PresentedStartup::Frame::Styled;
                unstyled += frame == PresentedStartup::Frame::Changed;
                blank += client.matched < client.minimum;
                overwrittenControls += originalTitle && retained.matched < retained.minimum;
                visible = true;
                if (!first.QuadPart)
                    first = presented;
            } else if (frame == PresentedStartup::Frame::Background && visible)
                ++disappeared;
            Pump();
            QueryPerformanceCounter(&pumpEnd);
            priorStart = sampleStart.QuadPart;
            priorSample = sampleEnd.QuadPart - sampleStart.QuadPart;
            priorAttribution = attributionTicks;
            priorPump = pumpEnd.QuadPart - sampleEnd.QuadPart;
            priorDetails = details;
        }
        const auto ms = [&](LONGLONG ticks) { return ticks * 1000.0 / frequency.QuadPart; };
        for (size_t i = 0; i < gapCount; ++i) {
            const auto &gap = gaps[i];
            std::cout << "coalesced-update; frames=" << gap.updates << "; presented-ms=" << ms(gap.sinceStart)
                      << "; age-at-readback-ms=" << ms(gap.frameAge) << "; prior-attempt-gap-ms=" << ms(gap.attemptGap)
                      << "; prior-sample-ms=" << ms(gap.priorSample)
                      << "; prior-attribution-ms=" << ms(gap.priorAttribution)
                      << "; prior-postsample-ms=" << ms(gap.priorPump) << "; prior-acquire-ms=" << ms(gap.priorAcquire)
                      << "; prior-map-ms=" << ms(gap.priorMap) << "; merged-crop="
                      << (gap.region == PresentedStartup::UpdateRegion::OutsideCrop      ? "outside"
                          : gap.region == PresentedStartup::UpdateRegion::IntersectsCrop ? "intersects"
                                                                                         : "unknown")
                      << std::endl;
        }
        const auto artifactPrefix =
            output / ((framework ? std::wstring(argv[7]) : L"presentation-" + std::wstring(argv[7]) + L"-" + argv[8]) +
                      L"-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        capture.SaveChanged(artifactPrefix);
        std::wcout << L"pixel-artifact-prefix=" << artifactPrefix.wstring() << std::endl;
        std::cout << "styled=" << styled << "; unstyled=" << unstyled << "; blank-client=" << blank
                  << "; coalesced=" << missed << "; unavailable=" << unavailable << "; disappeared=" << disappeared
                  << "; occluded=" << occluded << "; misplaced=" << misplaced << "; multiple-roots=" << multiple
                  << "; owned-appearance-transitions=" << ownedAppearances;
        if (first.QuadPart)
            std::cout << "; first-visible-ms=" << (first.QuadPart - began.QuadPart) * 1000.0 / frequency.QuadPart;
        std::cout << std::endl;
        if (ownedAppearances)
            std::cout << "first-owned-appearance-root=" << firstAppearanceRoot
                      << "; source-blocker=" << firstAppearanceBlocker << std::endl;
        DWORD blockerPid = firstOcclusion.blocker.pid;
        firstOcclusion.Print(frequency);
        std::cout << "first-blocker=" << firstBlocker << "; blocker-pid=" << blockerPid << std::endl;
        Check(!occluded && !misplaced && !multiple,
              "sampled region remains attributable to the owned fixture without occlusion");
        Check(!unavailable && !missed, "capture has no unavailable or coalesced compositor updates");
        Check(styled && !unstyled && !blank && !disappeared,
              "every visible sampled frame includes the styled caption and blue client");
        if (originalTitle)
            Check(styled && !overwrittenControls,
                  "all observed original title-control pixels retain their original color and position");
        if (!framework)
            Check(Await(done.value), "the visible fixture completes without leaving an unobserved startup window");
    } else if (installed) {
        Check(ResumeThread(mainThread.value) != DWORD(-1),
              "release the actual installed program without a cooperating application gate");
        const auto until = GetTickCount64() + 5500;
        while (GetTickCount64() < until) {
            Pump();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        }
        installedWindows = OwnedVisibleWindows(job.value);
    } else {
        const bool released =
            entryLaunch ? ResumeThread(mainThread.value) != DWORD(-1) : SetEvent(start.value) != FALSE;
        Check(released && (profile ? AwaitProfile(done.value, child.dwProcessId, 10000) : Await(done.value, 10000)),
              "the externally bootstrapped target completes all first-show cases");
    }
    if (installed) {
        Check(!installedWindows.empty(),
              "observe at least one actual eligible window in the owned application process tree");
        for (auto window : installedWindows) {
            wchar_t cls[256]{};
            GetClassNameW(window, cls, ARRAYSIZE(cls));
            DWORD pid{};
            const auto thread = GetWindowThreadProcessId(window, &pid);
            std::wcout << L"installed-window-class=" << cls << L"; pid=" << pid << L"; gui-thread=" << thread
                       << L"; initial-thread=" << child.dwThreadId << L"; owner="
                       << (GetPropW(window, styler::OwnerProperty) == owner) << L"; timing="
                       << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AttachTimingProperty)) << std::endl;
            Check(GetPropW(window, styler::OwnerProperty) == owner &&
                      GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1),
                  "actual application window has hidden attachment provenance from the entry bootstrap");
            DWORD_PTR paints{};
            const bool queried =
                SendMessageTimeoutW(window, styler::DiagnosticMessage(), WPARAM(styler::Metric::CaptionPaints), 0,
                                    SMTO_ABORTIFHUNG | SMTO_BLOCK, 1000, &paints) != FALSE;
            Check(GetPropW(window, styler::chrome::OriginalTitleProperty) != reinterpret_cast<HANDLE>(2) && queried &&
                      paints > 0,
                  "ownership is backed by a usable title slot and successful button rendering");
            if (titleCapabilities) {
                const auto program = std::filesystem::absolute(argv[0]).parent_path() / L"TitleCapabilityProbe.exe";
                const auto stem = id + L"-" + std::to_wstring(reinterpret_cast<UINT_PTR>(window));
                InspectTitleCapabilities(window, pid, job.value, desktopName, program,
                                         output / (stem + L"-title-capabilities.json"), titleRaster);
            }
        }
    }
    HWND frameworkWindow{};
    if (framework) {
        struct Search {
            DWORD pid;
            HWND window{};
        } search{child.dwProcessId};
        EnumWindows(
            [](HWND window, LPARAM value) -> BOOL {
                auto &search = *reinterpret_cast<Search *>(value);
                DWORD pid{};
                GetWindowThreadProcessId(window, &pid);
                if (pid == search.pid && GetPropW(window, styler::SampleProperty))
                    search.window = window;
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        frameworkWindow = search.window;
        Check(frameworkWindow && GetPropW(frameworkWindow, styler::OwnerProperty) == owner &&
                  GetPropW(frameworkWindow, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1),
              "the external generic route prepared the framework fixture while hidden");
    }
    if (installed) {
        auto current = Image(child.dwProcessId, dllPath.c_str());
        std::cout << "experiment-image-still-same=" << (current == remote) << "; image-present=" << (current != nullptr)
                  << std::endl;
        auto state = GetProcAddress(local, "MacdowsLocalStartupStatus");
        if (!state)
            state = GetProcAddress(local, "_MacdowsLocalStartupStatus@4");
        if (state) {
            DWORD code{};
            auto query =
                Invoke(process.value, remote + (reinterpret_cast<BYTE *>(state) - reinterpret_cast<BYTE *>(local)),
                       &request, sizeof(request), code);
            std::cout << "after-entry-status-query=" << query << "; installed-state=" << code << std::endl;
        }
    }
    if (frameworkWindow && framework &&
        (fixtureKind == L"composition-title-controls" || (fixtureKind == L"composition-title-child-controls" ||
                                                          (fixtureKind == L"composition-title-nested-controls" ||
                                                           fixtureKind == L"composition-title-mirrored-controls")))) {
        RECT outer{}, client{};
        POINT origin{};
        GetWindowRect(frameworkWindow, &outer);
        GetClientRect(frameworkWindow, &client);
        ClientToScreen(frameworkWindow, &origin);
        Check(GetPropW(frameworkWindow, styler::chrome::OriginalTitleProperty) == reinterpret_cast<HANDLE>(1) &&
                  outer.right - outer.left == 600 && outer.bottom - outer.top == 360 && origin.y == outer.top &&
                  client.bottom == 360,
              "original title injection retains exact creation-time outer and client bounds");
    }
    if (frameworkWindow && framework &&
        (fixtureKind == L"composition-title-child-controls" ||
         (fixtureKind == L"composition-title-nested-controls" ||
          fixtureKind == L"composition-title-mirrored-controls"))) {
        RECT first{}, second{};
        GetWindowRect(FixtureControl(frameworkWindow, 71), &first);
        GetWindowRect(FixtureControl(frameworkWindow, 72), &second);
        MapWindowPoints(nullptr, frameworkWindow, reinterpret_cast<POINT *>(&first), 2);
        MapWindowPoints(nullptr, frameworkWindow, reinterpret_cast<POINT *>(&second), 2);
        const auto dpi = GetDpiForWindow(frameworkWindow);
        Check(first.left == MulDiv(92, dpi, 96) && second.left == MulDiv(132, dpi, 96) && first.top == 0 &&
                  second.top == 0 && first.right - first.left == MulDiv(30, dpi, 96),
              "original HWND controls are translated once into the existing title row without resizing");
    }
    if (frameworkWindow && framework &&
        (fixtureKind == L"composition-title-nested-controls" ||
         fixtureKind == L"composition-title-mirrored-controls")) {
        auto container = FixtureControl(frameworkWindow, 70);
        RECT bounds{}, client{};
        GetWindowRect(container, &bounds);
        GetClientRect(container, &client);
        MapWindowPoints(nullptr, frameworkWindow, reinterpret_cast<POINT *>(&bounds), 2);
        Check(container && bounds.left == 0 && bounds.top == 0 && bounds.right == 600 && bounds.bottom == 360 &&
                  client.right == 600 && client.bottom == 360,
              "nested title reservation retains the full-client ancestor's original bounds and client size");
    }
    if (crossThread) {
        auto state = GetProcAddress(local, "MacdowsLocalStartupStatus");
        if (!state)
            state = GetProcAddress(local, "_MacdowsLocalStartupStatus@4");
        DWORD status{};
        const auto query =
            state ? Invoke(process.value, remote + (reinterpret_cast<BYTE *>(state) - reinterpret_cast<BYTE *>(local)),
                           &request, sizeof(request), status)
                  : ERROR_PROC_NOT_FOUND;
        Check(query == ERROR_SUCCESS && status == 1,
              "all synchronous and queued displays release their routes while the installer remains ready");
    }
    auto diagnostic = GetProcAddress(local, "MacdowsLocalStartupDiagnostics");
    if (!diagnostic)
        diagnostic = GetProcAddress(local, "_MacdowsLocalStartupDiagnostics@4");
    if (diagnostic) {
        DWORD counts{};
        const auto diagnosticError =
            Invoke(process.value, remote + (reinterpret_cast<BYTE *>(diagnostic) - reinterpret_cast<BYTE *>(local)),
                   &request, sizeof(request), counts);
        std::cout << "local-hook-counts=" << counts << "; diagnostic-call-error=" << diagnosticError
                  << "; style-image-loaded=" << (Image(child.dwProcessId, stylePath.c_str()) != nullptr) << std::endl;
    }
    if (installed) {
        auto reason = GetProcAddress(local, "MacdowsLocalStartupExitReason");
        if (!reason)
            reason = GetProcAddress(local, "_MacdowsLocalStartupExitReason@4");
        if (reason) {
            DWORD code{};
            auto queryError =
                Invoke(process.value, remote + (reinterpret_cast<BYTE *>(reason) - reinterpret_cast<BYTE *>(local)),
                       &request, sizeof(request), code);
            std::cout << "installer-exit-query-error=" << queryError << "; installer-exit-code=" << code << std::endl;
        }
    }
    if (installed) {
        auto wake = GetProcAddress(local, "MacdowsLocalStartupWakeReason");
        if (!wake)
            wake = GetProcAddress(local, "_MacdowsLocalStartupWakeReason@4");
        if (wake) {
            DWORD code{};
            const auto queryError =
                Invoke(process.value, remote + (reinterpret_cast<BYTE *>(wake) - reinterpret_cast<BYTE *>(local)),
                       &request, sizeof(request), code);
            std::cout << "installer-wake-query-error=" << queryError << "; installer-wake-reason=" << code << std::endl;
        }
    }
    for (auto event : styler::StartupEvents)
        RemovePropW(owner, styler::StartupHookProperty(event));
    const auto stopEntry = remote + (reinterpret_cast<BYTE *>(finish) - reinterpret_cast<BYTE *>(local));
    const auto stopError = Invoke(process.value, stopEntry, &request, sizeof(request), result);
    std::cout << "stop-call-error=" << stopError << "; target-stop-result=" << result << std::endl;
    Check(stopError == ERROR_SUCCESS && result == styler::startup_bridge::LocalStopped,
          "revoke policy and remove both local message hooks from outside the target");
    for (auto window : installedWindows) {
        DWORD_PTR detached{};
        Check(SendMessageTimeoutW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0,
                                  SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &detached) &&
                  detached == styler::Acknowledged && !GetPropW(window, styler::OwnerProperty),
              "restore each owned installed-program window before closing it");
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
    if (frameworkWindow) {
        DWORD_PTR detached{};
        Check(SendMessageTimeoutW(frameworkWindow, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0,
                                  SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &detached) &&
                  detached == styler::Acknowledged && !GetPropW(frameworkWindow, styler::OwnerProperty),
              "framework fixture explicitly restores before its process exits");
        if (framework && (fixtureKind == L"composition-title-child-controls" ||
                          (fixtureKind == L"composition-title-nested-controls" ||
                           fixtureKind == L"composition-title-mirrored-controls"))) {
            RECT first{}, second{};
            GetWindowRect(FixtureControl(frameworkWindow, 71), &first);
            GetWindowRect(FixtureControl(frameworkWindow, 72), &second);
            MapWindowPoints(nullptr, frameworkWindow, reinterpret_cast<POINT *>(&first), 2);
            MapWindowPoints(nullptr, frameworkWindow, reinterpret_cast<POINT *>(&second), 2);
            Check(first.left == 0 && second.left == MulDiv(40, GetDpiForWindow(frameworkWindow), 96),
                  "external detach restores the original HWND title-control positions");
        }
        PostMessageW(frameworkWindow, WM_CLOSE, 0, 0);
    }
    SetEvent(stop.value);
    Check(Await(process.value), "the owned target exits normally after local-hook removal");
    DWORD exit{};
    GetExitCodeProcess(process.value, &exit);
    Check(exit == 0, installed ? "owned installed program exits normally"
                               : "all target-side first-show and restoration checks pass");
    if (!framework && !installed) {
        std::ifstream evidence(report);
        std::cout << evidence.rdbuf();
    }
    if (backdrop)
        DestroyWindow(backdrop);
    if (backdropBrush)
        DeleteObject(backdropBrush);
    FreeLibrary(local);
    DestroyWindow(owner);
    Pump();
    UnregisterClassW(host.lpszClassName, host.hInstance);
    Check(presentation || (SetThreadDesktop(originalDesktop) && CloseDesktop(desktop)),
          "release only this experiment's desktop");
    std::cout << "parent-checks=" << checks << "; failures=" << failures
              << "; compositor-capture-requested=" << presentation << "; installed-diagnostic=" << installed
              << std::endl;
    return failures ? 1 : 0;
}
