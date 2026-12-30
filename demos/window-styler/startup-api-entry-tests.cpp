#include "startup-bridge/api-route.h"
#include <iostream>
#include <thread>
#include <array>
using namespace styler::startup_bridge;
namespace {
constexpr wchar_t OwnerProperty[] = L"Macdows.WindowStyler.Owner.v1";
unsigned forwarded{}, originalCalls{};
bool preparedAtEntry{}, argumentsPreserved{}, lastErrorPreserved{};
HWND expectedWindow{};
int expectedCommand{};
UINT expectedFlags{};
void CALLBACK Forward(HWINEVENTHOOK policy, DWORD event, HWND window, LONG object, LONG child, DWORD thread, DWORD) {
    if (policy == reinterpret_cast<HWINEVENTHOOK>(1) && event == EVENT_OBJECT_CREATE && object == OBJID_WINDOW &&
        child == CHILDID_SELF && thread == GetCurrentThreadId()) {
        ++forwarded;
        SetPropW(window, OwnerProperty, reinterpret_cast<HANDLE>(1));
    }
    SetLastError(ERROR_INVALID_DATA);
}
BOOL WINAPI OriginalShow(HWND window, int command) {
    const auto entryError = GetLastError();
    ++originalCalls;
    preparedAtEntry = GetPropW(window, OwnerProperty) != nullptr;
    argumentsPreserved = window == expectedWindow && command == expectedCommand;
    lastErrorPreserved = entryError == ERROR_BAD_FORMAT;
    SetLastError(ERROR_BUSY);
    return 37;
}
BOOL WINAPI OriginalPosition(HWND window, HWND after, int x, int y, int width, int height, UINT flags) {
    const auto entryError = GetLastError();
    ++originalCalls;
    preparedAtEntry = GetPropW(window, OwnerProperty) != nullptr;
    argumentsPreserved = window == expectedWindow && after == HWND_TOP && x == 4 && y == 5 && width == 600 &&
                         height == 360 && flags == expectedFlags;
    lastErrorPreserved = entryError == ERROR_BAD_FORMAT;
    SetLastError(ERROR_BUSY);
    return 37;
}
BOOL WINAPI RejectedAsync(HWND, int) {
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}
LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE)
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
    if (message == WM_NCCALCSIZE && GetWindowLongPtrW(window, GWLP_USERDATA))
        return 0;
    return DefWindowProcW(window, message, wp, lp);
}
} // namespace
int wmain() {
    unsigned checks{}, failures{};
    auto check = [&](bool value, const char *text) {
        ++checks;
        failures += !value;
        std::cout << (value ? "PASS " : "FAIL ") << text << std::endl;
    };
    auto old = GetThreadDesktop(GetCurrentThreadId());
    auto name = std::wstring(L"WindowChanger.ApiEntry.") + std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 2;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = Procedure;
    cls.lpszClassName = L"WindowChanger.GenericApiEntry";
    RegisterClassW(&cls);
    api_route::configuration = {Forward, reinterpret_cast<HWINEVENTHOOK>(1)};
    api_route::show = OriginalShow;
    api_route::showAsync = OriginalShow;
    api_route::position = OriginalPosition;
    for (bool clientDrawn : {false, true})
        for (unsigned method = 0; method < 3; ++method) {
            const bool position = method == 1;
            const auto display = method == 2 ? api_route::ShowAsync : api_route::Show;
            auto window = CreateWindowExW(0, cls.lpszClassName, L"Original titled window",
                                          clientDrawn ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : WS_OVERLAPPEDWINDOW,
                                          100, 100, 600, 360, nullptr, nullptr, cls.hInstance,
                                          reinterpret_cast<void *>(static_cast<UINT_PTR>(clientDrawn)));
            check(window != nullptr, "create hidden original window for API-entry contract");
            expectedWindow = window;
            expectedCommand = SW_SHOWNOACTIVATE;
            expectedFlags = SWP_SHOWWINDOW | SWP_NOACTIVATE;
            const auto before = forwarded, calls = originalCalls;
            SetLastError(ERROR_BAD_FORMAT);
            const auto result = position ? api_route::Position(window, HWND_TOP, 4, 5, 600, 360, expectedFlags)
                                         : display(window, expectedCommand);
            const auto resultError = GetLastError();
            check(
                preparedAtEntry && forwarded == before + 1,
                "prepare hidden title ownership before entering original public display API without message delivery");
            check(result == 37 && resultError == ERROR_BUSY && lastErrorPreserved && argumentsPreserved &&
                      originalCalls == calls + 1,
                  "preserve original display parameters, return value, call count and LastError");
            check(LocalThreadRoute::ActiveRoutes() == 0,
                  "remove the temporary GUI-thread route after the original display call");
            RemovePropW(window, OwnerProperty);
            expectedCommand = SW_HIDE;
            expectedFlags = SWP_HIDEWINDOW | SWP_NOACTIVATE;
            SetLastError(ERROR_BAD_FORMAT);
            const auto skipBefore = forwarded;
            if (position)
                api_route::Position(window, HWND_TOP, 4, 5, 600, 360, expectedFlags);
            else
                display(window, expectedCommand);
            check(!preparedAtEntry && forwarded == skipBefore, "hide-only API calls never prepare a new title lease");
            if (!position) {
                expectedCommand = -7;
                SetLastError(ERROR_BAD_FORMAT);
                display(window, expectedCommand);
                check(!preparedAtEntry && forwarded == skipBefore,
                      "invalid show commands retain original API behavior without title preparation");
            }
            DestroyWindow(window);
        }
    {
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Overlapping GUI route leases", WS_OVERLAPPEDWINDOW, 100,
                                      100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        auto first = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
        auto second = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
        check(first->Ready() && second->Ready() && LocalThreadRoute::ActiveRoutes() == 1,
              "overlapping callers share one ready GUI-thread hook pair");
        auto conflict = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(2));
        check(!conflict->Ready() && conflict->Error() == ERROR_ALREADY_EXISTS && LocalThreadRoute::ActiveRoutes() == 1,
              "a different policy cannot replace a live GUI route");
        conflict.reset();
        first.reset();
        const auto before = forwarded;
        LocalThreadRoute::PrepareShow(window);
        check(second->Ready() && forwarded == before + 1 && GetPropW(window, OwnerProperty),
              "returning the first caller cannot remove the second caller's preparation route");
        second.reset();
        check(LocalThreadRoute::ActiveRoutes() == 0, "remove the shared GUI route only after its last caller returns");
        RemovePropW(window, OwnerProperty);
        DestroyWindow(window);
    }
    {
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Concurrent GUI route callers", WS_OVERLAPPEDWINDOW, 100,
                                      100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        const auto gui = GetCurrentThreadId();
        auto launch = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE ready[]{CreateEventW(nullptr, TRUE, FALSE, nullptr), CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        HANDLE release[]{CreateEventW(nullptr, TRUE, FALSE, nullptr), CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        std::array<bool, 2> readyRoute{}, sameDesktop{};
        auto caller = [&](unsigned index) {
            sameDesktop[index] = SetThreadDesktop(desktop) != FALSE;
            WaitForSingleObject(launch, 2000);
            LocalThreadRoute route(Forward, reinterpret_cast<HWINEVENTHOOK>(1), gui);
            readyRoute[index] = route.Ready();
            SetEvent(ready[index]);
            WaitForSingleObject(release[index], 5000);
        };
        std::thread first(caller, 0), second(caller, 1);
        SetEvent(launch);
        const bool both = WaitForMultipleObjects(2, ready, TRUE, 2000) == WAIT_OBJECT_0;
        check(both && sameDesktop[0] && sameDesktop[1] && readyRoute[0] && readyRoute[1] &&
                  LocalThreadRoute::ActiveRoutes() == 1,
              "concurrent callers acquire the same complete hook pair on the window's GUI thread");
        SetEvent(release[0]);
        first.join();
        const auto before = forwarded;
        LocalThreadRoute::PrepareShow(window);
        check(forwarded == before + 1 && GetPropW(window, OwnerProperty) && LocalThreadRoute::ActiveRoutes() == 1,
              "one caller finishing preserves the other caller's GUI-thread delivery");
        SetEvent(release[1]);
        second.join();
        check(LocalThreadRoute::ActiveRoutes() == 0,
              "concurrent route acquisition leaves no hook after both callers finish");
        for (auto event : ready)
            CloseHandle(event);
        for (auto event : release)
            CloseHandle(event);
        CloseHandle(launch);
        RemovePropW(window, OwnerProperty);
        DestroyWindow(window);
    }
    {
        auto window =
            CreateWindowExW(0, cls.lpszClassName, L"Deferred display survives caller return", WS_OVERLAPPEDWINDOW, 100,
                            100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        auto route = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
        const auto first = route->HoldShow(window), second = route->HoldShow(window);
        route.reset();
        check(first && second && LocalThreadRoute::PendingShows() == 2 && LocalThreadRoute::ActiveRoutes() == 1,
              "queued shows retain one GUI hook pair after all API scopes return");
        LocalThreadRoute::CancelShow(window, second);
        check(LocalThreadRoute::PendingShows() == 1 && LocalThreadRoute::ActiveRoutes() == 1,
              "a failed overlapping request cancels only its own deferred lease");
        ShowWindow(window, SW_SHOWNOACTIVATE);
        check(GetPropW(window, OwnerProperty) && !LocalThreadRoute::PendingShows() && !LocalThreadRoute::ActiveRoutes(),
              "real show delivery prepares the title and releases deferred hooks");
        RemovePropW(window, OwnerProperty);
        DestroyWindow(window);
    }
    {
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Destroy without displaying", WS_OVERLAPPEDWINDOW, 100,
                                      100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        auto route = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
        const auto ticket = route->HoldShow(window);
        route.reset();
        DestroyWindow(window);
        check(ticket && !LocalThreadRoute::PendingShows() && !LocalThreadRoute::ActiveRoutes(),
              "destroying a queued hidden window releases its deferred hooks without display");
    }
    {
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Rejected asynchronous request", WS_OVERLAPPEDWINDOW, 100,
                                      100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        api_route::showAsync = RejectedAsync;
        bool failedContract{};
        std::thread caller([&] {
            SetThreadDesktop(desktop);
            const auto result = api_route::ShowAsync(window, SW_SHOWNOACTIVATE);
            failedContract = !result && GetLastError() == ERROR_ACCESS_DENIED;
        });
        caller.join();
        check(failedContract && !LocalThreadRoute::PendingShows() && !LocalThreadRoute::ActiveRoutes(),
              "a rejected asynchronous API preserves failure and LastError and drops its lease");
        api_route::showAsync = OriginalShow;
        DestroyWindow(window);
    }
    {
        bool held{};
        std::thread gui([&] {
            SetThreadDesktop(desktop);
            auto window = CreateWindowExW(0, cls.lpszClassName, L"Exiting GUI thread", WS_OVERLAPPEDWINDOW, 100, 100,
                                          600, 360, nullptr, nullptr, cls.hInstance, nullptr);
            LocalThreadRoute route(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
            held = route.HoldShow(window) != 0;
            // Deliberately end this GUI thread before it services any display.
        });
        gui.join();
        if (LocalThreadRoute::PendingShows())
            WaitForSingleObject(LocalThreadRoute::CleanupEvent(), 2000);
        LocalThreadRoute::ReapExitedThreads();
        check(held && !LocalThreadRoute::PendingShows() && !LocalThreadRoute::ActiveRoutes(),
              "GUI thread exit releases pending shows through event-driven cleanup");
    }
    {
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Policy revoke with pending display", WS_OVERLAPPEDWINDOW,
                                      100, 100, 600, 360, nullptr, nullptr, cls.hInstance, nullptr);
        auto route = std::make_unique<LocalThreadRoute>(Forward, reinterpret_cast<HWINEVENTHOOK>(1));
        const auto ticket = route->HoldShow(window);
        route.reset();
        api_route::Revoke();
        check(ticket && !LocalThreadRoute::PendingShows() && !LocalThreadRoute::ActiveRoutes(),
              "policy revocation releases every pending display hook");
        DestroyWindow(window);
    }
    {
        const auto gui = GetCurrentThreadId();
        const bool started = LocalThreadRoute::StartInstaller();
        bool canceled{};
        std::thread caller([&] {
            SetThreadDesktop(desktop);
            LocalThreadRoute route(Forward, reinterpret_cast<HWINEVENTHOOK>(1), gui);
            canceled = !route.Ready() && route.Error() == ERROR_OPERATION_ABORTED;
        });
        const bool queued = WaitForSingleObject(LocalThreadRoute::InstallerEvent(), 2000) == WAIT_OBJECT_0;
        LocalThreadRoute::StopInstaller();
        caller.join();
        check(started && queued && canceled && !LocalThreadRoute::ActiveRoutes(),
              "installer shutdown wakes pending cross-thread acquisition with cancellation and no partial hooks");
    }
    api_route::configuration = {};
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    check(SetThreadDesktop(old) && CloseDesktop(desktop), "release only the API contract test desktop");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
