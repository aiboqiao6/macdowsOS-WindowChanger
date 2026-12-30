#include "window-rules.h"
#include "protocol.h"
#include "startup-presentation-tests.h"
#include <dwmapi.h>
#include <iostream>
#include <string>
#include <functional>

namespace {
void Pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}
bool Until(const std::function<bool()> &condition, DWORD timeout = 10000) {
    auto end = GetTickCount64() + timeout;
    do {
        Pump();
        if (condition())
            return true;
        Sleep(10);
    } while (GetTickCount64() < end);
    return condition();
}
HWND Find(DWORD pid, const wchar_t *property) {
    struct Query {
        DWORD pid;
        const wchar_t *property;
        HWND found{};
    } query{pid, property};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto &q = *reinterpret_cast<Query *>(data);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            if (pid == q.pid && GetPropW(window, q.property))
                q.found = window;
            return !q.found;
        },
        reinterpret_cast<LPARAM>(&query));
    return query.found;
}
LRESULT Send(HWND window, UINT message, WPARAM wp = 0) {
    DWORD_PTR result{};
    return SendMessageTimeoutW(window, message, wp, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &result)
               ? static_cast<LRESULT>(result)
               : -1;
}
struct Process {
    PROCESS_INFORMATION info{};
    HANDLE job{CreateJobObjectW(nullptr, nullptr)};
    bool Start(const std::wstring &exe, const std::wstring &arguments) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return false;
        STARTUPINFOW startup{sizeof(startup)};
        auto command = L"\"" + exe + L"\" " + arguments;
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr,
                            &startup, &info))
            return false;
        if (!AssignProcessToJobObject(job, info.hProcess)) {
            TerminateProcess(info.hProcess, 1);
            return false;
        }
        return ResumeThread(info.hThread) != static_cast<DWORD>(-1);
    }
    void Stop() {
        if (info.hProcess) {
            const auto pid = info.dwProcessId;
            EnumWindows(
                [](HWND window, LPARAM data) -> BOOL {
                    DWORD pid{};
                    GetWindowThreadProcessId(window, &pid);
                    if (pid == static_cast<DWORD>(data))
                        PostMessageW(window, WM_CLOSE, 0, 0);
                    return TRUE;
                },
                pid);
            Until([&] { return WaitForSingleObject(info.hProcess, 0) == WAIT_OBJECT_0; }, 3000);
        }
        if (job)
            CloseHandle(job);
        job = nullptr;
        if (info.hThread)
            CloseHandle(info.hThread);
        if (info.hProcess)
            CloseHandle(info.hProcess);
        info = {};
    }
    ~Process() {
        Stop();
    }
};
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc < 5 || argc > 6 || (argc == 6 && std::wstring(argv[5]) != L"--observe-only"))
        return 2;
    const bool observeOnly = argc == 6;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    std::filesystem::create_directories(argv[4]);
    styler::settings::Scope scope{L"present-" + std::to_wstring(GetCurrentProcessId())};
    const auto prefix = L"Local\\Macdows.WindowStyler.Fixture." + scope.testId;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Ready").c_str());
    HANDLE start = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Start").c_str());
    Process fixture, controller;
    PresentedStartup capture;
    HWND backdrop{}, control{};
    HBRUSH brush{};
    bool ok = check(ready && start && SUCCEEDED(capture.Initialize()), "initialize gate and DXGI capture");
    if (ok)
        ok = check(
            fixture.Start(std::filesystem::absolute(argv[2]).wstring(),
                          L"--presentation-fixture " + std::wstring(argv[3]) + L" --fixture-gate " + scope.testId),
            "start gated window-type fixture");
    if (ok)
        ok = check(Until([&] { return WaitForSingleObject(ready, 0) == WAIT_OBJECT_0; }) &&
                       !Find(fixture.info.dwProcessId, styler::SampleProperty),
                   "no sample HWND exists before capture");
    const auto testMessage = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    if (ok && !observeOnly) {
        ok = check(controller.Start(std::filesystem::absolute(argv[1]).wstring(),
                                    L"--background --test-mode " + scope.testId + L" --verify-startup --scope-pid " +
                                        std::to_wstring(fixture.info.dwProcessId)),
                   "start generic PID-scoped controller");
        if (ok)
            ok = check(Until([&] {
                           control = Find(controller.info.dwProcessId, L"Macdows.WindowChanger.Primary.v3");
                           return control != nullptr;
                       }) &&
                           Until([&] { return Send(control, testMessage, 22) == TRUE; }),
                       "synchronous startup hook ready before first HWND");
    }
    if (!ok && control) {
        EnumWindows(
            [](HWND window, LPARAM owner) -> BOOL {
                if (GetPropW(window, styler::HostParentProperty) == reinterpret_cast<HANDLE>(owner)) {
                    wchar_t text[512]{};
                    GetWindowTextW(window, text, ARRAYSIZE(text));
                    std::wcout << L"host-startup-diagnostic=" << text << std::endl;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(control));
    }
    if (ok) {
        brush = CreateSolidBrush(PresentedStartup::Background);
        WNDCLASSW cls{};
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpfnWndProc = DefWindowProcW;
        cls.lpszClassName = L"Macdows.WindowStyler.ClientPresentationBackdrop";
        cls.hbrBackground = brush;
        RegisterClassW(&cls);
        backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"",
                                   WS_POPUP, PresentedStartup::Left - 24, PresentedStartup::Top - 24,
                                   PresentedStartup::Right - PresentedStartup::Left + 48,
                                   PresentedStartup::Bottom - PresentedStartup::Top + 48, nullptr, nullptr,
                                   cls.hInstance, nullptr);
        ok = check(backdrop != nullptr, "create owned capture backdrop");
    }
    if (ok) {
        ShowWindow(backdrop, SW_SHOWNOACTIVATE);
        UpdateWindow(backdrop);
        DwmFlush();
        bool background{};
        auto end = GetTickCount64() + 1000;
        while (!background && GetTickCount64() < end) {
            UINT updates{};
            background = capture.Sample(16, updates) == PresentedStartup::Frame::Background;
        }
        ok = check(background, "observe background before releasing creation gate");
    }
    if (ok) {
        unsigned styled{}, unstyled{}, blank{}, missing{}, unavailable{}, disappeared{}, contentFrames{}, earlyMissed{},
            lateMissed{};
        LARGE_INTEGER began{}, first{}, frequency{};
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&began);
        SetEvent(start);
        const auto end = GetTickCount64() + 2000;
        while (GetTickCount64() < end && !unavailable) {
            UINT updates{};
            LARGE_INTEGER presented{};
            PresentedStartup::ClientSample client;
            const auto frame = capture.Sample(16, updates, &presented, &client);
            const auto missed = updates > 1 ? updates - 1 : 0;
            missing += missed;
            (first.QuadPart ? lateMissed : earlyMissed) += missed;
            if (missed)
                std::cout << "coalesced-frame-kind=" << static_cast<int>(frame) << ", client-pixels=" << client.matched
                          << std::endl;
            unavailable += frame == PresentedStartup::Frame::Unavailable;
            if (frame == PresentedStartup::Frame::Styled || frame == PresentedStartup::Frame::Changed) {
                styled += frame == PresentedStartup::Frame::Styled;
                unstyled += frame == PresentedStartup::Frame::Changed;
                blank += client.matched < client.minimum;
                contentFrames += client.matched >= client.minimum;
                if (!first.QuadPart)
                    first = presented;
            } else if (frame == PresentedStartup::Frame::Background && first.QuadPart)
                ++disappeared;
            Pump();
        }
        Pump();
        capture.SaveChanged(std::filesystem::path(argv[4]) / argv[3]);
        std::wcout << L"mode=" << argv[3] << L", observe-only=" << observeOnly << std::endl;
        std::cout << "styled=" << styled << ", unstyled=" << unstyled << ", blank-client=" << blank
                  << ", content=" << contentFrames << ", coalesced=" << missing << " (before-first=" << earlyMissed
                  << ", after-first=" << lateMissed << ")"
                  << ", disappeared=" << disappeared;
        if (first.QuadPart)
            std::cout << ", first-visible-ms=" << (first.QuadPart - began.QuadPart) * 1000.0 / frequency.QuadPart;
        std::cout << std::endl;
        check(!unavailable && !missing, "capture has no errors or coalesced presentation updates");
        check(contentFrames && !blank && !disappeared,
              "client content is present from the first visible sampled frame");
        if (!observeOnly)
            check(styled && !unstyled, "caption is configured in every visible sampled frame");
        auto window = Find(fixture.info.dwProcessId, styler::SampleProperty);
        check(window && IsWindowVisible(window), "fixture remains alive and visible after startup");
        if (window) {
            RECT outer{};
            POINT client{};
            GetWindowRect(window, &outer);
            ClientToScreen(window, &client);
            std::cout << "adapter=" << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty))
                      << ", style=" << std::hex << GetWindowLongPtrW(window, GWL_STYLE) << std::dec
                      << ", client-top=" << client.y - outer.top << std::endl;
        }
        if (!observeOnly && window) {
            check(GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                      GetPropW(window, styler::SynchronousStartupProperty) == GetPropW(window, styler::OwnerProperty) &&
                      GetPropW(window, styler::OwnerProperty),
                  "generic synchronous attach completed while hidden");
            check(Send(control, testMessage, 23) == 0, "no redundant asynchronous hidden injection");
            Send(control, testMessage, 9);
            check(Until([&] { return !GetPropW(window, styler::OwnerProperty); }),
                  "explicit detach restores the owned fixture");
        }
    }
    controller.Stop();
    fixture.Stop();
    if (backdrop)
        DestroyWindow(backdrop);
    if (brush)
        DeleteObject(brush);
    if (ready)
        CloseHandle(ready);
    if (start)
        CloseHandle(start);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
