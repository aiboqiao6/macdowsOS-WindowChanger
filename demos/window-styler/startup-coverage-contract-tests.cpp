// Acknowledged registration alone is not evidence of target-thread delivery.
// The helper never injects or styles: only owned hidden HWNDs are inspected.
#include "host-client.h"
#include "startup-bridge/api.h"
#include <iostream>
#include <filesystem>
namespace {
LRESULT CALLBACK Helper(HWND w, UINT m, WPARAM p, LPARAM l) {
    if (m == WM_COPYDATA)
        return 1; // Intentionally acknowledges but never registers a hook.
    if (m == styler::HostMessage()) {
        if (static_cast<styler::HostCommand>(p & 255) == styler::HostCommand::Stop)
            PostMessageW(w, WM_CLOSE, 0, 0);
        return 1;
    }
    if (m == WM_CLOSE) {
        DestroyWindow(w);
        return 0;
    }
    if (m == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, p, l);
}
int Host(wchar_t *argument) {
    const auto parent = reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argument, nullptr, 10)));
    WNDCLASSW cls{};
    cls.lpfnWndProc = Helper;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    auto w = CreateWindowW(cls.lpszClassName, L"Owned non-injecting coverage helper", 0, 0, 0, 0, 0, nullptr, nullptr,
                           cls.hInstance, nullptr);
    if (!w || !SetPropW(w, styler::HostParentProperty, parent))
        return 2;
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--owner"))
        return Host(argv[2]);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    };
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"WindowChanger.CoverageContract.Hidden";
    RegisterClassW(&cls);
    auto owner = CreateWindowW(cls.lpszClassName, L"Owned coverage caller", 0, 0, 0, 0, 0, nullptr, nullptr,
                               cls.hInstance, nullptr);
    auto window = CreateWindowW(cls.lpszClassName, L"Owned unseen target", WS_OVERLAPPEDWINDOW, 40, 40, 600, 360,
                                nullptr, nullptr, cls.hInstance, nullptr);
    if (!owner || !window)
        return 2;
    HANDLE hostProcess{};
    {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
        styler::GuardedSession session(owner, false, exe);
        hostProcess = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, session.HostPid());
        struct Search {
            HWND parent;
            DWORD pid;
            HWND host{};
        } search{owner, session.HostPid()};
        EnumWindows(
            [](HWND w, LPARAM value) -> BOOL {
                auto &s = *reinterpret_cast<Search *>(value);
                DWORD pid{};
                GetWindowThreadProcessId(w, &pid);
                if (pid == s.pid && GetPropW(w, styler::HostParentProperty) == s.parent)
                    s.host = w;
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&search));
        const auto host = search.host;
        check(host && session.StartStartupWatch(GetCurrentProcessId(), L"test-only acknowledged registration") ==
                          ERROR_SUCCESS,
              "the owned helper acknowledges startup registration without injecting any window");
        check(!session.CoversStartup(window),
              "registration acknowledgement without target delivery cannot suppress hidden fallback");
        SetPropW(window, styler::SynchronousStartupProperty, host);
        check(!session.CoversStartup(window), "a provenance marker without actual ownership is not window coverage");
        RemovePropW(window, styler::SynchronousStartupProperty);
        SetPropW(window, styler::OwnerProperty, host);
        check(!session.CoversStartup(window), "ordinary ownership is not proof of synchronous preparation");
        SetPropW(window, styler::SynchronousStartupProperty, host);
        check(session.CoversStartup(window), "matching synchronous ownership can suppress duplicate preparation");
        RemovePropW(window, styler::OwnerProperty);
        RemovePropW(window, styler::SynchronousStartupProperty);
        SetPropW(window, styler::RequestProperty, owner);
        check(!session.CoversStartup(window),
              "another controller's request cannot be treated as this host's preparation");
        SetPropW(window, styler::RequestProperty, host);
        check(session.CoversStartup(window),
              "an active request to the matching live host avoids a concurrent duplicate attempt");
        SetPropW(window, styler::startup_bridge::ErrorProperty, reinterpret_cast<HANDLE>(126));
        check(!session.CoversStartup(window), "a reported bridge-load failure keeps generic hidden fallback available");
        RemovePropW(window, styler::startup_bridge::ErrorProperty);
        session.StopStartup();
        check(!session.CoversStartup(window), "stopping the watcher revokes even a previously matching request");
        RemovePropW(window, styler::RequestProperty);
    }
    if (hostProcess) {
        const bool ended = WaitForSingleObject(hostProcess, 2000) == WAIT_OBJECT_0;
        check(ended, "the non-injecting helper exits cleanly");
        if (!ended) {
            TerminateProcess(hostProcess, 99);
            WaitForSingleObject(hostProcess, 2000);
        }
        CloseHandle(hostProcess);
    }
    DestroyWindow(window);
    DestroyWindow(owner);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
