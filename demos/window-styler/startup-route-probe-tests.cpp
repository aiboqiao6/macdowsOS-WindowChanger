// Feasibility probe only. It never installs a hook on the user's active desktop.
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
void Pump() {
    MSG m{};
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}
int wmain(int argc, wchar_t **argv) {
    const bool originOnly = argc == 4 && !wcscmp(argv[3], L"--origin-registration-only");
    const bool localOnly = argc == 4 && !wcscmp(argv[3], L"--origin-local-registration");
    const bool autoStation = argc == 4 && !wcscmp(argv[3], L"--auto-station");
    const bool freshStation = autoStation || (argc == 4 && !wcscmp(argv[3], L"--fresh-station"));
    if (argc != 3 && !freshStation && !originOnly && !localOnly)
        return 2;
    PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY extension{};
    const bool extensionRead = GetProcessMitigationPolicy(GetCurrentProcess(), ProcessExtensionPointDisablePolicy,
                                                          &extension, sizeof(extension)) != FALSE;
    std::cout << "extension-policy-read=" << extensionRead << "; disabled=" << extension.DisableExtensionPoints
              << std::endl;
    if (!wcscmp(argv[1], L"--target")) {
        WNDCLASSW cls{};
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpfnWndProc = DefWindowProcW;
        cls.lpszClassName = L"WindowChanger.RouteProbe.Target";
        if (!RegisterClassW(&cls))
            return 3;
        auto window = CreateWindowExW(0, cls.lpszClassName, L"Owned callback-delivery fixture", WS_OVERLAPPEDWINDOW, 80,
                                      80, 500, 300, nullptr, nullptr, cls.hInstance, nullptr);
        if (!window)
            return 4;
        const auto end = GetTickCount64() + 200;
        while (GetTickCount64() < end) {
            Pump();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        const bool cbt = GetPropW(window, L"WindowChanger.RouteProbe.Cbt") != nullptr,
                   winEvent = GetPropW(window, L"WindowChanger.RouteProbe.WinEvent") != nullptr;
        std::ofstream report{std::filesystem::path(argv[2])};
        report << std::boolalpha << "{\"cbtDelivered\":" << cbt << ",\"winEventDelivered\":" << winEvent
               << ",\"extensionPolicyRead\":" << extensionRead
               << ",\"extensionPointsDisabled\":" << bool(extension.DisableExtensionPoints) << "}" << std::endl;
        DestroyWindow(window);
        Pump();
        return report ? 0 : 5;
    }
    const std::filesystem::path output = std::filesystem::absolute(argv[2]);
    std::filesystem::create_directories(output);
    const auto reportPath = output / L"target.json";
    const auto originalStation = GetProcessWindowStation();
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    struct Station {
        HWINSTA previous{}, owned{};
        ~Station() {
            if (owned) {
                SetProcessWindowStation(previous);
                CloseWindowStation(owned);
            }
        }
    } station{originalStation};
    std::wstring stationName = L"WindowChanger.RouteProbe.Station." + std::to_wstring(GetCurrentProcessId());
    bool stationExisted{};
    if (freshStation) {
        SetLastError(ERROR_SUCCESS);
        station.owned =
            CreateWindowStationW(autoStation ? nullptr : stationName.c_str(), 0, WINSTA_ALL_ACCESS, nullptr);
        const auto createStatus = GetLastError();
        stationExisted = station.owned && createStatus == ERROR_ALREADY_EXISTS;
        const auto createError = station.owned ? ERROR_SUCCESS : createStatus;
        const bool selected = station.owned && SetProcessWindowStation(station.owned);
        const auto selectError = selected ? ERROR_SUCCESS : station.owned ? GetLastError() : ERROR_SUCCESS;
        std::cout << "private-window-station-created=" << bool(station.owned) << "; create-error=" << createError
                  << "; auto-name=" << autoStation << "; already-existed=" << stationExisted
                  << "; selected=" << selected << "; select-error=" << selectError << std::endl;
        if (!selected) {
            std::ofstream summary{output / L"summary.json"};
            summary << std::boolalpha << "{\"freshWindowStation\":true,\"stationCreated\":" << bool(station.owned)
                    << ",\"stationCreateError\":" << createError
                    << ",\"stationSelectAttempted\":" << bool(station.owned)
                    << ",\"stationSelected\":false,\"stationSelectError\":" << selectError
                    << ",\"registrationAttempted\":false}" << std::endl;
            return 9;
        }
    }
    if (station.owned) {
        wchar_t actualName[256]{};
        DWORD bytes{};
        if (!GetUserObjectInformationW(station.owned, UOI_NAME, actualName, sizeof(actualName), &bytes)) {
            std::cout << "station-name-query-error=" << GetLastError() << std::endl;
            return 10;
        }
        stationName = actualName;
    }
    auto restoreDesktop = [&] {
        if (freshStation)
            SetProcessWindowStation(originalStation);
        SetThreadDesktop(original);
    };
    std::cout << "fresh-window-station=" << freshStation << std::endl;
    const auto name = L"WindowChanger.RouteProbe." + std::to_wstring(GetCurrentProcessId()) + L"." +
                      std::to_wstring(GetTickCount64());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::cout << "private-desktop-error=" << GetLastError() << std::endl;
        restoreDesktop();
        if (desktop)
            CloseDesktop(desktop);
        return 6;
    }
    auto module = LoadLibraryW(std::filesystem::absolute(argv[1]).c_str());
    if (!module) {
        std::cout << "module-load-error=" << GetLastError() << std::endl;
        restoreDesktop();
        CloseDesktop(desktop);
        return 7;
    }
    if (localOnly) {
        auto entry = [&](const char *symbolName, const char *decorated) {
            auto value = GetProcAddress(module, symbolName);
            return reinterpret_cast<HOOKPROC>(value ? value : GetProcAddress(module, decorated));
        };
        const auto before = entry("MacdowsStartupBefore", "_MacdowsStartupBefore@12"),
                   after = entry("MacdowsStartupAfter", "_MacdowsStartupAfter@12");
        auto belongs = [&](HOOKPROC callback) {
            HMODULE owner{};
            return callback &&
                   GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCWSTR>(callback), &owner) &&
                   owner == module;
        };
        const bool exact = belongs(before) && belongs(after);
        if (!exact) {
            FreeLibrary(module);
            restoreDesktop();
            CloseDesktop(desktop);
            return 8;
        }
        std::ofstream summary{output / L"summary.json"};
        summary << std::boolalpha
                << "{\"privateDesktop\":true,\"registrationOnly\":true,\"callbackDeliveryTested\":false,"
                   "\"sameCallbackAndThread\":true,\"results\":[";
        bool first = true, clean = true;
        for (int type : {WH_CALLWNDPROC, WH_CALLWNDPROCRET})
            for (bool passModule : {false, true}) {
                SetLastError(ERROR_SUCCESS);
                auto hook = SetWindowsHookExW(type, type == WH_CALLWNDPROC ? before : after,
                                              passModule ? module : nullptr, GetCurrentThreadId());
                const auto error = hook ? ERROR_SUCCESS : GetLastError();
                const bool removed = !hook || UnhookWindowsHookEx(hook);
                clean &= removed;
                if (!first)
                    summary << ",";
                first = false;
                summary << "{\"type\":" << type << ",\"passModule\":" << passModule << ",\"registered\":" << bool(hook)
                        << ",\"error\":" << error << ",\"removed\":" << removed << "}";
                std::cout << "origin-local; type=" << type << "; pass-module=" << passModule
                          << "; registered=" << bool(hook) << "; error=" << error << "; removed=" << removed
                          << std::endl;
            }
        summary << "],\"allHooksRemoved\":" << clean << "}" << std::endl;
        FreeLibrary(module);
        restoreDesktop();
        CloseDesktop(desktop);
        return clean ? 0 : 1;
    }
    if (originOnly) {
        const char *exportName{};
        WINEVENTPROC callback{};
        for (auto name :
             {"MacdowsStartupBridge", "_MacdowsStartupBridge@28", "MacdowsStartupHook", "_MacdowsStartupHook@28"}) {
            callback = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, name));
            if (callback) {
                exportName = name;
                break;
            }
        }
        HOOKPROC messageCallback{};
        for (auto name : {"MacdowsStyleHook", "_MacdowsStyleHook@12"}) {
            messageCallback = reinterpret_cast<HOOKPROC>(GetProcAddress(module, name));
            if (messageCallback)
                break;
        }
        auto belongs = [&](const void *address) {
            HMODULE owner{};
            return address &&
                   GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCWSTR>(address), &owner) &&
                   owner == module;
        };
        const bool sameModule = (!callback || belongs(reinterpret_cast<const void *>(callback))) &&
                                (!messageCallback || belongs(reinterpret_cast<const void *>(messageCallback))) &&
                                (callback || messageCallback);
        if (!exportName)
            exportName = "";
        if (!sameModule) {
            std::cout << "startup-export-origin-unavailable" << std::endl;
            FreeLibrary(module);
            restoreDesktop();
            CloseDesktop(desktop);
            return 8;
        }
        std::ofstream summary{output / L"summary.json"};
        summary << std::boolalpha
                << "{\"privateDesktop\":true,\"registrationOnly\":true,\"callbackDeliveryTested\":false,"
                   "\"exportOriginVerified\":true,\"export\":\""
                << exportName << "\",\"results\":[";
        bool any{}, first = true;
        if (callback)
            for (bool selfOnly : {true, false})
                for (DWORD event : {DWORD(EVENT_OBJECT_CREATE), DWORD(EVENT_OBJECT_NAMECHANGE)}) {
                    SetLastError(ERROR_SUCCESS);
                    auto hook = SetWinEventHook(event, event, module, callback, selfOnly ? GetCurrentProcessId() : 0, 0,
                                                WINEVENT_INCONTEXT | WINEVENT_SKIPOWNPROCESS);
                    const auto error = hook ? ERROR_SUCCESS : GetLastError();
                    any |= hook != nullptr;
                    if (!first)
                        summary << ",";
                    first = false;
                    summary << "{\"event\":" << event << ",\"selfPidOnly\":" << selfOnly
                            << ",\"skipOwnProcess\":true,\"registered\":" << bool(hook) << ",\"error\":" << error
                            << "}";
                    std::cout << "origin-register; export=" << exportName << "; self-pid-only=" << selfOnly
                              << "; event=" << event << "; registered=" << bool(hook) << "; error=" << error
                              << std::endl;
                    if (hook)
                        UnhookWinEvent(hook);
                }
        summary << "],\"messageCallbackAvailable\":" << bool(messageCallback);
        if (messageCallback) {
            SetLastError(ERROR_SUCCESS);
            auto hook = SetWindowsHookExW(WH_CALLWNDPROC, messageCallback, module, 0);
            const auto error = hook ? ERROR_SUCCESS : GetLastError();
            any |= hook != nullptr;
            summary << ",\"globalCallWndProcRegistered\":" << bool(hook) << ",\"globalCallWndProcError\":" << error;
            std::cout << "origin-global-callwndproc; registered=" << bool(hook) << "; error=" << error << std::endl;
            if (hook)
                UnhookWindowsHookEx(hook);
        }
        summary << "}" << std::endl;
        FreeLibrary(module);
        restoreDesktop();
        CloseDesktop(desktop);
        return any ? 0 : 1;
    }
    auto cbt = reinterpret_cast<HOOKPROC>(GetProcAddress(module, "MacdowsRouteProbeCbt"));
    if (!cbt)
        cbt = reinterpret_cast<HOOKPROC>(GetProcAddress(module, "_MacdowsRouteProbeCbt@12"));
    auto winEvent = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsRouteProbeWinEvent"));
    if (!winEvent)
        winEvent = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsRouteProbeWinEvent@28"));
    if (!cbt || !winEvent) {
        std::cout << "missing-callback-export" << std::endl;
        FreeLibrary(module);
        restoreDesktop();
        CloseDesktop(desktop);
        return 8;
    }
    SetLastError(0);
    auto eventHook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, module, winEvent, 0, 0,
                                     WINEVENT_INCONTEXT | WINEVENT_SKIPOWNPROCESS);
    const DWORD eventError = eventHook ? 0 : GetLastError();
    SetLastError(0);
    auto cbtHook = SetWindowsHookExW(WH_CBT, cbt, module, 0);
    const DWORD cbtError = cbtHook ? 0 : GetLastError();
    auto job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const bool bounded =
        job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    wchar_t executable[32768]{};
    GetModuleFileNameW(nullptr, executable, 32768);
    auto command = L"\"" + std::wstring(executable) + L"\" --target \"" + reportPath.wstring() + L"\"";
    const auto childDesktop = freshStation ? stationName + L"\\" + name : name;
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = const_cast<wchar_t *>(childDesktop.c_str());
    PROCESS_INFORMATION child{};
    const bool created =
        bounded && CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE,
                                  CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child);
    bool started = created && AssignProcessToJobObject(job, child.hProcess) && ResumeThread(child.hThread) != DWORD(-1);
    DWORD exit = 99;
    if (started) {
        const auto end = GetTickCount64() + 5000;
        while (WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT && GetTickCount64() < end) {
            Pump();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        }
        if (WaitForSingleObject(child.hProcess, 0) == WAIT_OBJECT_0)
            GetExitCodeProcess(child.hProcess, &exit);
    }
    if (created && exit == 99) {
        TerminateProcess(child.hProcess, 99);
        WaitForSingleObject(child.hProcess, 2000);
    }
    if (child.hThread)
        CloseHandle(child.hThread);
    if (child.hProcess)
        CloseHandle(child.hProcess);
    if (job)
        CloseHandle(job);
    if (cbtHook)
        UnhookWindowsHookEx(cbtHook);
    if (eventHook)
        UnhookWinEvent(eventHook);
    FreeLibrary(module);
    Pump();
    restoreDesktop();
    CloseDesktop(desktop);
    std::ifstream report{reportPath};
    std::string delivery;
    std::getline(report, delivery);
    const bool delivered = delivery.find("\"cbtDelivered\":true") != std::string::npos;
    std::ofstream summary{output / L"summary.json"};
    summary << std::boolalpha << "{\"freshWindowStation\":" << freshStation << ",\"autoStationName\":" << autoStation
            << ",\"stationAlreadyExisted\":" << stationExisted << ",\"winEventRegistered\":" << (eventHook != nullptr)
            << ",\"winEventError\":" << eventError << ",\"cbtRegistered\":" << (cbtHook != nullptr)
            << ",\"cbtError\":" << cbtError << ",\"targetExit\":" << exit
            << ",\"delivery\":" << (delivery.empty() ? "null" : delivery) << "}" << std::endl;
    std::cout << "win-event-registration=" << bool(eventHook) << "; error=" << eventError
              << "; cbt-registration=" << bool(cbtHook) << "; error=" << cbtError << "; target-exit=" << exit
              << std::endl
              << delivery << std::endl;
    return cbtHook && started && exit == 0 && delivered ? 0 : 1;
}
