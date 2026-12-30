#pragma once
#include "startup-application-presentation.h"
// Manual installed-application observation. Only job-owned processes on a new
// private desktop by default; explicit caption sampling uses only the created PID.
int RunOriginApplication(const wchar_t *originArg, const wchar_t *targetArg, const wchar_t *outputArg,
                         const wchar_t *arguments, bool pixels = false, bool negative = false) {
    const auto origin = std::filesystem::absolute(originArg).wstring(),
               target = std::filesystem::absolute(targetArg).wstring();
    const auto output = std::filesystem::absolute(outputArg);
    std::filesystem::create_directories(output);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    const auto previous = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"WindowChanger-ApplicationOrigin-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                      std::to_wstring(GetTickCount64());
    const auto desktop = pixels ? nullptr : CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!pixels && !check(desktop && SetThreadDesktop(desktop),
                          "enter a fresh private desktop for only this application's owned process tree")) {
        if (desktop)
            CloseDesktop(desktop);
        return 1;
    }
    OriginApplicationPresentation presentation;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    auto owner = CreateWindowW(cls.lpszClassName, L"Owned application startup host", 0, 0, 0, 0, 0, nullptr, nullptr,
                               instance, nullptr);
    const bool ownerReady = owner && SetPropW(owner, L"Macdows.WindowStyler.Host.Parent.v2", owner);
    struct Child {
        Handle process, thread, job;
        ~Child() {
            if (job.value)
                TerminateJobObject(job.value, 0);
            if (process.value && WaitForSingleObject(process.value, 0) == WAIT_TIMEOUT) {
                TerminateProcess(process.value, 0);
                WaitForSingleObject(process.value, 3000);
            }
        }
    } child;
    child.job.value = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    auto command = L"\"" + target + L"\" " + arguments;
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = pixels ? nullptr : const_cast<wchar_t *>(name.c_str());
    PROCESS_INFORMATION info{};
    const bool created =
        ownerReady && child.job.value &&
        SetInformationJobObject(child.job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
        CreateProcessW(target.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                       nullptr, output.c_str(), &startup, &info);
    child.process.value = info.hProcess;
    child.thread.value = info.hThread;
    bool registered{}, completed{};
    DWORD registrationError{};
    unsigned observed{}, attached{}, usable{};
    if (check(created && AssignProcessToJobObject(child.job.value, child.process.value),
              "create a job-owned installed application suspended before its first instruction")) {
        styler::Session session(owner);
        styler::settings::WindowRule rule;
        rule.inject = !negative;
        registered = session.WatchStartup(pixels ? info.dwProcessId : styler::StartupDesktopTarget,
                                          styler::settings::EncodeRules({rule}), origin);
        registrationError = GetLastError();
        if (check(registered,
                  "publish real system startup policies and both message hooks before any application instructions")) {
            if (pixels) {
                if (presentation.Begin(check, PumpOrigin))
                    presentation.Observe(
                        {child.job.value}, [&] { return ResumeThread(child.thread.value) != DWORD(-1); }, output, check,
                        PumpOrigin);
            } else {
                check(ResumeThread(child.thread.value) != DWORD(-1),
                      "release normal application startup without a debugger or API interceptor");
                const auto until = GetTickCount64() + 6500;
                while (GetTickCount64() < until) {
                    PumpOrigin();
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
                }
            }
            const auto windows = styler::testing::OwnedVisibleWindows(child.job.value);
            observed = static_cast<unsigned>(windows.size());
            check(!windows.empty(), "observe eligible actual windows in this test's owned application process tree");
            std::ofstream records{output / L"windows.json"};
            records << std::boolalpha << "[";
            bool first = true;
            for (auto window : windows) {
                DWORD pid{};
                const auto thread = GetWindowThreadProcessId(window, &pid);
                wchar_t type[256]{};
                GetClassNameW(window, type, ARRAYSIZE(type));
                const bool owned = GetPropW(window, styler::OwnerProperty) == owner,
                           hidden = GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1);
                const auto original =
                    reinterpret_cast<UINT_PTR>(GetPropW(window, styler::chrome::OriginalTitleProperty));
                DWORD_PTR paints{}, captionTop{}, captionBottom{};
                auto metric = [&](styler::Metric value, DWORD_PTR &result) {
                    return owned && SendMessageTimeoutW(window, styler::DiagnosticMessage(), static_cast<WPARAM>(value),
                                                        0, SMTO_BLOCK | SMTO_ABORTIFHUNG, 1000, &result) != 0;
                };
                const bool queried = metric(styler::Metric::CaptionPaints, paints);
                metric(styler::Metric::CaptionTop, captionTop);
                metric(styler::Metric::CaptionBottom, captionBottom);
                const bool rendered = owned && hidden && original != 2 && queried && paints > 0;
                attached += owned && hidden;
                usable += rendered;
                BOOL debugged{};
                Handle targetProcess{OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid)};
                check(owned && hidden,
                      "the actual application HWND was attached while hidden by the real system route");
                check(rendered, "ownership has a usable original-row button position and successful caption rendering");
                check(targetProcess.value && CheckRemoteDebuggerPresent(targetProcess.value, &debugged) && !debugged,
                      "the actual window process has no entry debugger");
                check(OriginImage(pid, origin) != nullptr,
                      "the actual window process loaded the current bridge from the byte-verified origin");
                check(OriginImage(pid,
                                  (std::filesystem::path(styler::ExecutableDirectory()) / L"LocalStartupExperiment.dll")
                                      .wstring()) == nullptr,
                      "the actual window process did not load the experimental API interceptor");
                std::wcout << L"application-window; pid=" << pid << L"; thread=" << thread << L"; class=" << type
                           << L"; hidden=" << hidden << L"; original-title=" << original << L"; paints=" << paints
                           << std::endl;
                if (!first)
                    records << ",";
                first = false;
                records << "{\"hwnd\":" << reinterpret_cast<UINT_PTR>(window) << ",\"pid\":" << pid
                        << ",\"thread\":" << thread << ",\"owned\":" << owned << ",\"hiddenAttachment\":" << hidden
                        << ",\"originalTitlePlacement\":" << original << ",\"captionPaints\":" << paints
                        << ",\"captionTop\":" << captionTop << ",\"captionBottom\":" << captionBottom
                        << ",\"usableOriginalRow\":" << rendered << "}";
            }
            records << "]" << std::endl;
            for (auto window : windows)
                if (GetPropW(window, styler::OwnerProperty) == owner) {
                    DWORD_PTR detached{};
                    check(SendMessageTimeoutW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0,
                                              SMTO_BLOCK | SMTO_ABORTIFHUNG, 2000, &detached) &&
                              detached == styler::Acknowledged && !GetPropW(window, styler::OwnerProperty),
                          "restore only the test-owned application's window before closing it");
                }
            session.StopStartup();
            for (auto window : windows)
                if (IsWindow(window))
                    PostMessageW(window, WM_CLOSE, 0, 0);
            const auto deadline = GetTickCount64() + 3000;
            while (GetTickCount64() < deadline) {
                JOBOBJECT_BASIC_ACCOUNTING_INFORMATION members{};
                if (QueryInformationJobObject(child.job.value, JobObjectBasicAccountingInformation, &members,
                                              sizeof(members), nullptr) &&
                    !members.ActiveProcesses)
                    break;
                PumpOrigin();
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            }
            completed = true;
        }
        session.StopStartup();
        check(!GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
                  !GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
              "remove both startup policy publications before cleanup");
    }
    if (child.job.value) {
        TerminateJobObject(child.job.value, 0);
        const auto deadline = GetTickCount64() + 3000;
        bool empty{};
        while (GetTickCount64() < deadline) {
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION members{};
            if (QueryInformationJobObject(child.job.value, JobObjectBasicAccountingInformation, &members,
                                          sizeof(members), nullptr) &&
                !members.ActiveProcesses) {
                empty = true;
                break;
            }
            PumpOrigin();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        check(empty, "no process remains in this test's owned job");
    }
    if (child.process.value && WaitForSingleObject(child.process.value, 0) == WAIT_TIMEOUT) {
        TerminateProcess(child.process.value, 0);
        check(WaitForSingleObject(child.process.value, 3000) == WAIT_OBJECT_0,
              "remove only the explicitly created root process if job assignment did not complete");
    }
    if (owner) {
        RemovePropW(owner, L"Macdows.WindowStyler.Host.Parent.v2");
        DestroyWindow(owner);
    }
    PumpOrigin();
    UnregisterClassW(cls.lpszClassName, instance);
    if (!pixels)
        check(SetThreadDesktop(previous) && CloseDesktop(desktop), "release only the owned application-test desktop");
    std::ofstream summary{output / L"summary.json"};
    summary << std::boolalpha << "{\"registered\":" << registered << ",\"registrationError\":" << registrationError
            << ",\"completed\":" << completed << ",\"observedWindows\":" << observed
            << ",\"hiddenAttachedWindows\":" << attached << ",\"usableOriginalRowWindows\":" << usable
            << ",\"checks\":" << checks << ",\"failures\":" << failures
            << ",\"debuggerUsed\":false,\"experimentalApiInterceptorUsed\":false,\"privateDesktop\":" << !pixels
            << ",\"defaultCanonicalOrigin\":false,\"compositorFramesVerified\":false,\"captionPixelsRequested\":"
            << pixels << ",\"captionPixelsVerified\":" << presentation.verified << ",\"negativeControl\":" << negative
            << ",\"policyScopeCreatedPidOnly\":" << pixels << ",\"naturalStartupAccepted\":false}" << std::endl;
    std::cout << "application-checks=" << checks << "; failures=" << failures << "; compositor-frames-verified=false"
              << std::endl;
    return failures ? 1 : 0;
}
