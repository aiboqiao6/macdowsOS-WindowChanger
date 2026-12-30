// Manual origin experiment: job-owned gated child, private desktop by default.
// Explicit presentation modes use a small active-desktop region and PID-scoped policy.
#include "session.h"
#include "window-rules.h"
#include "startup-origin-presentation.h"
#include "startup-origin-framework.h"
#include <tlhelp32.h>
#include <filesystem>
#include <fstream>
#include <iostream>
struct Handle {
    HANDLE value{};
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    void Reset() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
        value = nullptr;
    }
};
void PumpOrigin() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}
bool AwaitOrigin(HANDLE event, HANDLE process, DWORD timeout) {
    const auto end = GetTickCount64() + timeout;
    while (GetTickCount64() < end) {
        PumpOrigin();
        if (WaitForSingleObject(event, 0) == WAIT_OBJECT_0)
            return true;
        if (process && process != event && WaitForSingleObject(process, 0) == WAIT_OBJECT_0)
            return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    return false;
}
HMODULE OriginImage(DWORD pid, const std::wstring &path) {
    auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE)
        return nullptr;
    MODULEENTRY32W entry{sizeof(entry)};
    HMODULE found{};
    for (BOOL more = Module32FirstW(snapshot, &entry); more; more = Module32NextW(snapshot, &entry))
        if (!_wcsicmp(entry.szExePath, path.c_str())) {
            found = entry.hModule;
            break;
        }
    CloseHandle(snapshot);
    return found;
}
bool SameOriginImage(HANDLE process, HMODULE remote, HMODULE local) {
    IMAGE_DOS_HEADER dos{};
    SIZE_T read{};
    if (!remote || !local || !ReadProcessMemory(process, remote, &dos, sizeof(dos), &read) || read != sizeof(dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || dos.e_lfanew > 1048576)
        return false;
    IMAGE_NT_HEADERS other{};
    if (!ReadProcessMemory(process, reinterpret_cast<BYTE *>(remote) + dos.e_lfanew, &other, sizeof(other), &read) ||
        read != sizeof(other))
        return false;
    const auto ownDos = reinterpret_cast<const IMAGE_DOS_HEADER *>(local);
    const auto own =
        reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const BYTE *>(local) + ownDos->e_lfanew);
    return other.Signature == IMAGE_NT_SIGNATURE && other.FileHeader.TimeDateStamp == own->FileHeader.TimeDateStamp &&
           other.OptionalHeader.SizeOfImage == own->OptionalHeader.SizeOfImage &&
           other.OptionalHeader.AddressOfEntryPoint == own->OptionalHeader.AddressOfEntryPoint &&
           other.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress ==
               own->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
}
#include "startup-origin-application.h"
int wmain(int argc, wchar_t **argv) {
    if (argc == 6 && !wcscmp(argv[4], L"--application-session"))
        return RunOriginApplication(argv[1], argv[2], argv[3], argv[5]);
    if (argc == 6 &&
        (!wcscmp(argv[4], L"--application-caption-session") || !wcscmp(argv[4], L"--application-caption-negative")))
        return RunOriginApplication(argv[1], argv[2], argv[3], argv[5], true,
                                    !wcscmp(argv[4], L"--application-caption-negative"));
    const bool concurrent = argc == 6 && (!wcscmp(argv[4], L"--message-route-concurrent-future") ||
                                          !wcscmp(argv[4], L"--message-route-concurrent-cross-thread"));
    if (concurrent && (wcslen(argv[5]) > 64 || wcsspn(argv[5], L"0123456789abcdef-") != wcslen(argv[5]) || !argv[5][0]))
        return 2;
    const bool framework = argc == 6 && !wcscmp(argv[4], L"--message-route-framework");
    const bool presentation = framework || (argc == 7 && (!wcscmp(argv[4], L"--message-route-presentation") ||
                                                          !wcscmp(argv[4], L"--message-route-presentation-future") ||
                                                          !wcscmp(argv[4], L"--presentation-baseline")));
    const bool pixelFuture = presentation && !wcscmp(argv[4], L"--message-route-presentation-future");
    if (presentation && !framework && (wcstoul(argv[5], nullptr, 10) > 1 || wcstoul(argv[6], nullptr, 10) > 2))
        return 2;
    auto fixtureKind = framework ? std::wstring(argv[5]) : std::wstring();
    if (fixtureKind.ends_with(L"-async-show"))
        fixtureKind.resize(fixtureKind.size() - 11);
    else if (fixtureKind.ends_with(L"-async-position"))
        fixtureKind.resize(fixtureKind.size() - 15);
    if (framework && fixtureKind != L"composition" && fixtureKind != L"composition-title-controls" &&
        fixtureKind != L"composition-title-child-controls" && fixtureKind != L"composition-title-nested-controls" &&
        fixtureKind != L"composition-title-mirrored-controls")
        return 2;
    const bool childTitle = framework && (fixtureKind == L"composition-title-child-controls" ||
                                          fixtureKind == L"composition-title-nested-controls" ||
                                          fixtureKind == L"composition-title-mirrored-controls");
    const bool originalTitle = childTitle || (framework && fixtureKind == L"composition-title-controls");
    const bool reject = argc == 5 && !wcscmp(argv[4], L"--expect-reject");
    const bool future = pixelFuture || (argc == 5 && !wcscmp(argv[4], L"--message-route-future")) ||
                        (concurrent && !wcscmp(argv[4], L"--message-route-concurrent-future"));
    const bool cross = (argc == 5 && !wcscmp(argv[4], L"--message-route-cross-thread")) ||
                       (concurrent && !wcscmp(argv[4], L"--message-route-concurrent-cross-thread"));
    const bool messages = future || cross || (argc == 5 && !wcscmp(argv[4], L"--message-route")) ||
                          (presentation && wcscmp(argv[4], L"--presentation-baseline"));
    if (argc != 4 && !reject && !messages && !presentation)
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    const auto origin = std::filesystem::absolute(argv[1]).wstring(),
               target = std::filesystem::absolute(argv[2]).wstring();
    const auto output = std::filesystem::absolute(argv[3]);
    std::filesystem::create_directories(output);
    const auto previous = GetThreadDesktop(GetCurrentThreadId());
    const auto id = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const auto desktopName = L"WindowChanger-StartupTest-origin-session-" + (concurrent ? std::wstring(argv[5]) : id);
    auto desktop =
        presentation ? nullptr : CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!check(presentation || (desktop && SetThreadDesktop(desktop)),
               presentation ? "use the active desktop only for the owned pixel experiment"
                            : "enter only this origin experiment's private desktop"))
        return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = styler::HostClass;
    RegisterClassW(&cls);
    auto owner = CreateWindowW(cls.lpszClassName, L"Owned origin-session host", 0, 0, 0, 0, 0, nullptr, nullptr,
                               instance, nullptr);
    const auto prefix =
        (framework ? L"Local\\Macdows.WindowStyler.Fixture." : L"Local\\WindowChanger.LocalBootstrap.") + id;
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, (prefix + (framework ? L".Ready" : L".ready")).c_str())},
        start{CreateEventW(nullptr, TRUE, FALSE, (prefix + (framework ? L".Start" : L".start")).c_str())},
        done{CreateEventW(nullptr, TRUE, FALSE, (prefix + L".done").c_str())},
        stop{CreateEventW(nullptr, TRUE, FALSE, (prefix + L".stop").c_str())};
    struct Child {
        Handle process, thread, job;
        ~Child() {
            if (process.value && WaitForSingleObject(process.value, 0) == WAIT_TIMEOUT) {
                job.Reset();
                WaitForSingleObject(process.value, 3000);
            }
        }
    } child;
    child.job.value = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const auto report = output / L"target.txt";
    auto command = L"\"" + target + L"\" --external-target " + std::to_wstring(reinterpret_cast<UINT_PTR>(owner)) +
                   L" " + id + L" \"" + report.wstring() + L"\"";
    if (framework)
        command = L"\"" + target + L"\" --presentation-fixture " + argv[5] + L" --fixture-gate " + id +
                  L" --message-transport";
    else if (presentation)
        command +=
            std::wstring(pixelFuture ? L" --message-route-presentation-future " : L" --message-route-presentation ") +
            argv[5] + L" " + argv[6];
    else if (future)
        command += L" --message-route-future";
    if (cross)
        command += L" --message-route-cross-thread";
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = presentation ? nullptr : const_cast<wchar_t *>(desktopName.c_str());
    PROCESS_INFORMATION process{};
    const bool bounded =
        owner && ready.value && start.value && done.value && stop.value && child.job.value &&
        SetInformationJobObject(child.job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
    const bool created =
        bounded && CreateProcessW(target.c_str(), command.data(), nullptr, nullptr, FALSE,
                                  CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    child.process.value = process.hProcess;
    child.thread.value = process.hThread;
    bool completed{}, registered{}, messagesReady{}, pixelsVerified{}, peerReady{}, peerCompleted{};
    HWND frameworkWindow{};
    DWORD watchError{};
    const auto pairPrefix = concurrent ? L"Local\\WindowChanger.OriginPair." + std::wstring(argv[5]) : std::wstring();
    const auto ownSide = sizeof(void *) == 8 ? L".x64" : L".x86", peerSide = sizeof(void *) == 8 ? L".x86" : L".x64";
    Handle ownPairReady, peerPairReady, ownPairDone, peerPairDone;
    if (concurrent) {
        ownPairReady.value = CreateEventW(nullptr, TRUE, FALSE, (pairPrefix + ownSide + L".ready").c_str());
        peerPairReady.value = CreateEventW(nullptr, TRUE, FALSE, (pairPrefix + peerSide + L".ready").c_str());
        ownPairDone.value = CreateEventW(nullptr, TRUE, FALSE, (pairPrefix + ownSide + L".done").c_str());
        peerPairDone.value = CreateEventW(nullptr, TRUE, FALSE, (pairPrefix + peerSide + L".done").c_str());
    }
    if (check(created && AssignProcessToJobObject(child.job.value, child.process.value) &&
                  ResumeThread(child.thread.value) != DWORD(-1) && AwaitOrigin(ready.value, child.process.value, 5000),
              "start and bound the target before its first HWND")) {
        styler::Session session(owner);
        styler::settings::WindowRule rule;
        rule.inject = true;
        styler::Session superseded(owner);
        if (!reject)
            check(superseded.WatchStartup(process.dwProcessId, styler::settings::EncodeRules({rule}), origin,
                                          messages ? styler::StartupTransport::BeforeShowMessages
                                                   : styler::StartupTransport::WinEventOnly),
                  "install an earlier Session on the same controller before the replacement watch");
        registered = session.WatchStartup(process.dwProcessId, styler::settings::EncodeRules({rule}), origin,
                                          messages ? styler::StartupTransport::BeforeShowMessages
                                                   : styler::StartupTransport::WinEventOnly);
        watchError = GetLastError();
        std::cout << "origin-session-registered=" << registered << "; error=" << watchError << std::endl;
        if (reject) {
            check(!registered && watchError == ERROR_REVISION_MISMATCH,
                  "reject previously registered bytes that are not the current stable bridge before loading or "
                  "registration");
            check(!GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
                      !GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
                  "rejected origin publishes neither startup hook");
        } else if (check(registered,
                         "register the real Session's complete synchronous watches from the byte-verified origin")) {
            check(GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
                      GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
                  "publish both current policies before releasing window creation");
            const auto createPolicy = GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE));
            const auto namePolicy = GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE));
            superseded.StopStartup();
            check(GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) == createPolicy &&
                      GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)) == namePolicy,
                  "a superseded Session removes only its own hooks and preserves the replacement policies");

            {
                styler::Session unrelated(owner);
                unrelated.StopStartup();
            }
            if (check(createPolicy && namePolicy &&
                          GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) == createPolicy &&
                          GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)) == namePolicy,
                      "stopping and destroying an unrelated Session cannot revoke this live Session's policies")) {

                messagesReady = messages && registered;
                if (messages)
                    check(messagesReady,
                          "the real Session installs both before-show hooks after publishing both policies");
                if (concurrent)
                    peerReady =
                        check(ownPairReady.value && peerPairReady.value && ownPairDone.value && peerPairDone.value &&
                                  SetEvent(ownPairReady.value) && AwaitOrigin(peerPairReady.value, nullptr, 30000),
                              "both architectures keep real Session hooks published on the same private desktop before "
                              "first HWND creation");
                bool released{};
                if (presentation) {
                    OriginPresentation capture;
                    if (capture.Begin(check, PumpOrigin)) {
                        released = capture.Observe(child.job.value, start.value, output, check, PumpOrigin,
                                                   originalTitle, childTitle);
                        pixelsVerified = capture.verified;
                    }
                    if (framework) {
                        frameworkWindow =
                            released ? styler::testing::InspectOriginFixture(child.job.value, owner, fixtureKind, check)
                                     : nullptr;
                        completed = frameworkWindow != nullptr;
                    } else
                        completed = released && AwaitOrigin(done.value, child.process.value, 10000);
                } else
                    completed = (!concurrent || peerReady) && SetEvent(start.value) &&
                                AwaitOrigin(done.value, child.process.value, (future || cross) ? 30000 : 10000);
                check(completed,
                      "complete actual first-show and restore cases without local bootstrap or an entry debugger");
                if (completed) {
                    auto remote = OriginImage(process.dwProcessId, origin);
                    auto local = GetModuleHandleW(origin.c_str());
                    check(SameOriginImage(child.process.value, remote, local),
                          "the target loaded the same current bridge image at the exact reused origin");
                    const auto implementation =
                        std::filesystem::path(styler::ExecutableDirectory()) / STYLER_TEST_HOOK_NAME;
                    check(OriginImage(process.dwProcessId, implementation.wstring()) != nullptr,
                          "the synchronous bridge loaded the current generic style implementation");
                    if (framework) {
                        const auto experiment =
                            std::filesystem::path(styler::ExecutableDirectory()) / L"LocalStartupExperiment.dll";
                        check(!OriginImage(process.dwProcessId, experiment.wstring()),
                              "system hooks reached the composition fixture without an experimental API interceptor");
                        styler::testing::RestoreOriginFixture(frameworkWindow, owner, fixtureKind, check);
                    } else {
                        std::ifstream input(report);
                        std::string text((std::istreambuf_iterator<char>(input)), {});
                        std::cout << text;
                        check(text.find("; failures=0; compositor-frames-verified=false") != std::string::npos,
                              "all target-side ownership, first show/paint, detach and exact geometry checks pass");
                    }
                }
            }
        }
        if (concurrent && registered)
            peerCompleted = check(SetEvent(ownPairDone.value) && AwaitOrigin(peerPairDone.value, nullptr, 30000),
                                  "both architecture targets complete while both startup sessions remain installed");
        session.StopStartup();
        check(!GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE)) &&
                  !GetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE)),
              "revoke both current startup policies before unloading the reused origin");
    }
    if (completed) {
        if (frameworkWindow)
            PostMessageW(frameworkWindow, WM_CLOSE, 0, 0);
        else
            SetEvent(stop.value);
        const bool exited = AwaitOrigin(child.process.value, nullptr, 3000);
        DWORD code{};
        if (exited)
            GetExitCodeProcess(child.process.value, &code);
        check(exited && code == 0, "the owned target exits normally after synchronous watch removal");
    } else if (child.process.value && WaitForSingleObject(child.process.value, 0) == WAIT_TIMEOUT) {
        child.job.Reset();
        check(WaitForSingleObject(child.process.value, 3000) == WAIT_OBJECT_0,
              "remove only the owned target that remains at its first-window gate");
    }
    DestroyWindow(owner);
    PumpOrigin();
    UnregisterClassW(cls.lpszClassName, instance);
    check(presentation || (SetThreadDesktop(previous) && CloseDesktop(desktop)),
          presentation ? "remove only the owned active-desktop test windows"
                       : "release the owned origin experiment desktop");
    std::ofstream summary{output / L"summary.json"};
    summary << std::boolalpha << "{\"registered\":" << registered << ",\"registrationError\":" << watchError
            << ",\"messageRouteRequested\":" << messages << ",\"futureThreadRequested\":" << future
            << ",\"crossThreadRequested\":" << cross << ",\"messageRouteRegistered\":" << messagesReady
            << ",\"concurrentRequested\":" << concurrent << ",\"peerReady\":" << peerReady
            << ",\"peerCompleted\":" << peerCompleted << ",\"expectedRejection\":" << reject
            << ",\"targetCompleted\":" << completed << ",\"checks\":" << checks << ",\"failures\":" << failures
            << ",\"frameworkRequested\":" << framework << ",\"presentationRequested\":" << presentation
            << ",\"compositorFramesVerified\":" << pixelsVerified << "}" << std::endl;
    std::cout << "parent-checks=" << checks << "; failures=" << failures
              << "; compositor-frames-verified=" << std::boolalpha << pixelsVerified << std::endl;
    return failures ? 1 : 0;
}
