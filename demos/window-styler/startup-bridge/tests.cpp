// Exercises dispatch directly: consumes no system hook-module registration slots.
#include "api.h"
#include <filesystem>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <new>
#include <chrono>

int wmain(int argc, wchar_t **argv) {
    using namespace styler::startup_bridge;
    if (argc != 4 && argc != 5) return 2;
    const bool benchmark = argc == 5 && !wcscmp(argv[4], L"--benchmark");
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    auto bridge = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto callback = bridge ? reinterpret_cast<WINEVENTPROC>(GetProcAddress(bridge, "MacdowsStartupBridge")) : nullptr;
    if (!callback && bridge) callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(bridge, "_MacdowsStartupBridge@28"));
    if (!check(callback != nullptr, "load bridge with system and static runtime dependencies")) return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW hostClass{}, targetClass{};
    hostClass.hInstance = targetClass.hInstance = instance;
    hostClass.lpfnWndProc = targetClass.lpfnWndProc = DefWindowProcW;
    hostClass.lpszClassName = HostClass;
    targetClass.lpszClassName = L"WindowChanger.StartupBridge.TestTarget";
    RegisterClassW(&hostClass);
    RegisterClassW(&targetClass);
    auto owner = CreateWindowExW(0, HostClass, L"Owned bridge controller", 0, 0, 0, 0, 0,
                                  nullptr, nullptr, instance, nullptr);
    auto window = CreateWindowExW(0, targetClass.lpszClassName, L"Owned bridge target", WS_OVERLAPPEDWINDOW,
                                  0, 0, 600, 360, nullptr, nullptr, instance, nullptr);
    auto hook = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId()) + 0x10000);
    const auto name = PolicyName(hook);
    auto section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Policy), name.c_str());
    auto view = section ? static_cast<Policy *>(MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, sizeof(Policy))) : nullptr;
    if (!check(owner && window && view, "create only owned windows and an isolated bridge policy")) return 1;
    new(view) Policy;
    view->owner = owner;
    view->targetPid = GetCurrentProcessId();
    auto path = [&](const std::wstring &value) {
        std::fill_n(view->implementation, std::size(view->implementation), wchar_t{});
        std::copy_n(value.c_str(), value.size() + 1, view->implementation);
    };
    path(std::filesystem::absolute(argv[2]).wstring());
    auto invoke = [&](DWORD event = EVENT_OBJECT_CREATE, LONG object = OBJID_WINDOW, DWORD thread = GetCurrentThreadId()) {
        callback(hook, event, window, object, CHILDID_SELF, thread, 123);
    };
    auto calls = [&] { return reinterpret_cast<UINT_PTR>(GetPropW(window, L"WindowChanger.BridgeTest.Calls")); };
    invoke();
    check(!calls(), "unpublished hook ownership cannot dispatch a module");
    SetPropW(owner, HookProperty(EVENT_OBJECT_CREATE), hook);
    SetPropW(owner, HookProperty(EVENT_OBJECT_NAMECHANGE), hook);
    view->version++;
    invoke();
    check(!calls(), "incompatible policy version is rejected");
    view->version = Version;
    view->size--;
    invoke();
    check(!calls(), "incompatible policy size is rejected");
    view->size = sizeof(Policy);
    view->owner = window;
    invoke();
    check(!calls(), "a non-controller window cannot publish executable paths");
    view->owner = owner;
    view->implementation[std::size(view->implementation) - 1] = L'X';
    invoke();
    check(!calls(), "unterminated implementation paths are rejected");
    view->implementation[std::size(view->implementation) - 1] = 0;
    view->targetPid++;
    invoke();
    check(!calls(), "another PID cannot use a targeted policy");
    view->targetPid = GetCurrentProcessId();
    path(L"relative.dll");
    invoke();
    check(!calls() && !GetPropW(window, ErrorProperty), "relative implementation paths are rejected before loading");
    path(std::filesystem::absolute(argv[2]).wstring());
    invoke(EVENT_OBJECT_SHOW);
    invoke(EVENT_OBJECT_CREATE, OBJID_CLIENT);
    invoke(EVENT_OBJECT_CREATE, OBJID_WINDOW, 0);
    check(!calls(), "irrelevant events and asynchronous notifications cannot dispatch");
    for (const auto property : {L"Macdows.WindowStyler.Owner.v1", L"Macdows.WindowStyler.Request.v1"}) {
        SetPropW(window, property, owner);
        invoke(EVENT_OBJECT_NAMECHANGE);
        check(!calls(), "owned and pending windows skip repeat dispatch before policy mapping");
        RemovePropW(window, property);
    }
    if (benchmark) {
        for (const auto property : {L"Macdows.WindowStyler.Owner.v1", L"Macdows.WindowStyler.Request.v1"}) {
            SetPropW(window, property, owner);
            constexpr unsigned count = 20000;
            const auto start = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < count; ++i) invoke(EVENT_OBJECT_NAMECHANGE);
            const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            std::wcout << L"benchmark-property=" << property << L"; events=" << count
                       << L"; microseconds-per-event=" << elapsed / count << std::endl;
            RemovePropW(window, property);
            RemovePropW(window, L"WindowChanger.BridgeTest.Calls");
        }
    }
    invoke();
    check(calls() == 1 && GetPropW(window, L"WindowChanger.BridgeTest.Time") == reinterpret_cast<HANDLE>(123),
          "forward the first synchronous event with unchanged arguments");
    SetPropW(window, L"WindowChanger.BridgeTest.Reenter", reinterpret_cast<HANDLE>(callback));
    invoke(EVENT_OBJECT_NAMECHANGE);
    check(calls() == 2, "module-load or payload reentrancy is bounded on the target thread");
    RemovePropW(window, L"WindowChanger.BridgeTest.Reenter");
    path(std::filesystem::absolute(argv[2]).wstring() + L".missing");
    invoke();
    check(calls() == 2 && GetPropW(window, ErrorProperty), "missing implementations report failure without a stale callback");
    path(std::filesystem::absolute(argv[3]).wstring());
    invoke();
    check(calls() == 3 && !GetPropW(window, ErrorProperty), "route a new implementation revision without registering another hook module");
    view->targetPid = DesktopTarget;
    view->identity = CurrentIdentity();
    SetPropW(owner, L"Macdows.WindowStyler.Host.Parent.v2", owner);
    invoke();
    check(calls() == 3, "desktop policies exclude the controlling process before loading a payload");
    view->targetPid = GetCurrentProcessId();
    RemovePropW(owner, HookProperty(EVENT_OBJECT_CREATE));
    invoke();
    check(calls() == 3, "revoked ownership stops cached callbacks immediately");
    RemovePropW(owner, HookProperty(EVENT_OBJECT_NAMECHANGE));
    DestroyWindow(window);
    DestroyWindow(owner);
    UnmapViewOfFile(view);
    CloseHandle(section);
    FreeLibrary(bridge);
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
