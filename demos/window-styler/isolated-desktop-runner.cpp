// Manual GUI verification utility; never installed in the injection runtime.
#include <windows.h>
#include <iostream>
#include <string>
namespace {
struct Handle {
    HANDLE value{};
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
struct Desktop {
    HDESK value{};
    ~Desktop() {
        if (value)
            CloseDesktop(value);
    }
};
std::wstring Name(HDESK desktop) {
    DWORD bytes{};
    GetUserObjectInformationW(desktop, UOI_NAME, nullptr, 0, &bytes);
    if (!bytes)
        return {};
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (!GetUserObjectInformationW(desktop, UOI_NAME, value.data(), bytes, &bytes))
        return {};
    value.resize(wcslen(value.c_str()));
    return value;
}
std::wstring ActiveName() {
    Desktop active{OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS)};
    return active.value ? Name(active.value) : std::wstring{};
}
bool RestoreIfCurrent(HDESK original, const std::wstring &capture) {
    const auto active = ActiveName();
    if (active.empty())
        return false;
    if (active != capture)
        return true;
    return SwitchDesktop(original) != FALSE;
}
std::wstring Quote(const std::wstring &value) {
    std::wstring result = L"\"";
    size_t slashes{};
    for (auto c : value) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        result.append(c == L'\"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        result.push_back(c);
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'\"');
    return result;
}
std::wstring Command(int argc, wchar_t **argv, int first) {
    std::wstring command;
    for (int i = first; i < argc; ++i) {
        if (!command.empty())
            command.push_back(L' ');
        command += Quote(argv[i]);
    }
    return command;
}
int Watchdog(int argc, wchar_t **argv) {
    if (argc != 8)
        return 2;
    const auto pid = wcstoul(argv[2], nullptr, 10);
    const auto timeout = wcstoul(argv[7], nullptr, 10);
    Handle parent{OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid)};
    Handle ready{OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[3])}, done{OpenEventW(SYNCHRONIZE, FALSE, argv[4])};
    Desktop original{OpenDesktopW(argv[5], 0, FALSE, DESKTOP_SWITCHDESKTOP | DESKTOP_READOBJECTS)};
    Desktop capture{OpenDesktopW(argv[6], 0, FALSE, DESKTOP_SWITCHDESKTOP | DESKTOP_READOBJECTS)};
    if (!parent.value || !ready.value || !done.value || !original.value || !capture.value)
        return 3;
    SetEvent(ready.value);
    HANDLE signals[]{done.value, parent.value};
    const auto result = WaitForMultipleObjects(2, signals, FALSE, timeout + 5000);
    if (result == WAIT_TIMEOUT)
        TerminateProcess(parent.value, ERROR_TIMEOUT);
    return RestoreIfCurrent(original.value, argv[6]) ? 0 : 4;
}
struct Recovery {
    HDESK original{};
    std::wstring capture;
    HANDLE done{}, watchdog{};
    ~Recovery() {
        if (watchdog)
            RestoreIfCurrent(original, capture);
        if (done)
            SetEvent(done);
        if (watchdog)
            WaitForSingleObject(watchdog, 2000);
    }
};
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc > 1 && !wcscmp(argv[1], L"--watchdog"))
        return Watchdog(argc, argv);
    if (argc == 2 && !wcscmp(argv[1], L"--status")) {
        std::wcout << ActiveName() << std::endl;
        return ActiveName().empty() ? 3 : 0;
    }
    const bool inactive = argc > 1 && !wcscmp(argv[1], L"--inactive");
    if (argc < 5 || (!inactive && wcscmp(argv[1], L"--active")) || wcscmp(argv[2], L"--timeout-ms")) {
        std::wcerr << L"Usage: IsolatedDesktopRunner --active|--inactive --timeout-ms 1000..900000 [--startup-desktop] "
                      L"executable [arguments...]\n";
        return 2;
    }
    wchar_t *end{};
    const auto timeout = wcstoul(argv[3], &end, 10);
    if (*end || timeout < 1000 || timeout > 900000)
        return 2;
    Desktop original{inactive ? nullptr : OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP | DESKTOP_READOBJECTS)};
    if (!inactive && !original.value) {
        std::wcerr << L"input-desktop-open-error=" << GetLastError() << std::endl;
        return 3;
    }
    const auto originalName = inactive ? std::wstring{} : Name(original.value);
    const auto id = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const bool startupDesktop = argc > 4 && !wcscmp(argv[4], L"--startup-desktop");
    const int executable = startupDesktop ? 5 : 4;
    if (argc <= executable)
        return 2;
    const auto captureName = (startupDesktop ? L"WindowChanger-StartupTest-Capture-" : L"WindowChanger-Capture-") + id;
    Desktop capture{CreateDesktopW(captureName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr)};
    Handle job{CreateJobObjectW(nullptr, nullptr)};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if ((!inactive && originalName.empty()) || !capture.value || !job.value ||
        !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return 3;
    const auto readyName = L"Local\\WindowChanger.Capture.Ready." + id,
               doneName = L"Local\\WindowChanger.Capture.Done." + id;
    Handle ready{CreateEventW(nullptr, TRUE, FALSE, readyName.c_str())},
        done{CreateEventW(nullptr, TRUE, FALSE, doneName.c_str())};
    if (!ready.value || !done.value)
        return 3;
    std::wstring self(32768, L'\0');
    const auto selfLength = GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
    if (!selfLength || selfLength >= self.size())
        return 3;
    self.resize(selfLength);
    std::wstring guardCommand = Quote(self) + L" --watchdog " + std::to_wstring(GetCurrentProcessId()) + L" " +
                                Quote(readyName) + L" " + Quote(doneName) + L" " + Quote(originalName) + L" " +
                                Quote(captureName) + L" " + std::to_wstring(timeout);
    STARTUPINFOW guardStartup{sizeof(guardStartup)};
    guardStartup.lpDesktop = const_cast<wchar_t *>(originalName.c_str());
    PROCESS_INFORMATION guardInfo{};
    if (!inactive && !CreateProcessW(self.c_str(), guardCommand.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                     nullptr, nullptr, &guardStartup, &guardInfo))
        return 3;
    Handle watchdog{guardInfo.hProcess}, watchdogThread{guardInfo.hThread};
    Recovery recovery{original.value, captureName, done.value, watchdog.value};
    if (!inactive && WaitForSingleObject(ready.value, 3000) != WAIT_OBJECT_0) {
        std::wcerr << L"watchdog-not-ready" << std::endl;
        return 3;
    }
    Handle input, output, error;
    auto duplicate = [&](DWORD source, Handle &target) {
        const auto value = GetStdHandle(source);
        return value && value != INVALID_HANDLE_VALUE &&
               DuplicateHandle(GetCurrentProcess(), value, GetCurrentProcess(), &target.value, 0, TRUE,
                               DUPLICATE_SAME_ACCESS);
    };
    if (!duplicate(STD_INPUT_HANDLE, input)) {
        SECURITY_ATTRIBUTES inheritable{sizeof(inheritable), nullptr, TRUE};
        input.value = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (!input.value || input.value == INVALID_HANDLE_VALUE || !duplicate(STD_OUTPUT_HANDLE, output) ||
        !duplicate(STD_ERROR_HANDLE, error))
        return 3;
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = const_cast<wchar_t *>(captureName.c_str());
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.value;
    startup.hStdOutput = output.value;
    startup.hStdError = error.value;
    PROCESS_INFORMATION info{};
    auto command = Command(argc, argv, executable);
    if (!CreateProcessW(argv[executable], command.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                        nullptr, nullptr, &startup, &info)) {
        std::wcerr << L"child-create-error=" << GetLastError() << std::endl;
        return 3;
    }
    Handle process{info.hProcess}, thread{info.hThread};
    if (!AssignProcessToJobObject(job.value, process.value)) {
        const auto errorCode = GetLastError();
        TerminateProcess(process.value, 99);
        WaitForSingleObject(process.value, 5000);
        std::wcerr << L"child-job-error=" << errorCode << std::endl;
        return 3;
    }
    if (!inactive && (!SwitchDesktop(capture.value) || ActiveName() != captureName)) {
        TerminateJobObject(job.value, 99);
        return 3;
    }
    std::wcout << L"isolated-desktop-start; name=" << captureName << L"; watchdog-ready=" << !inactive
               << L"; child-pid=" << info.dwProcessId << L"; timeout-ms=" << timeout << std::endl;
    if (ResumeThread(thread.value) == DWORD(-1)) {
        TerminateJobObject(job.value, 99);
        return 3;
    }
    const auto waited = WaitForSingleObject(process.value, timeout);
    DWORD exitCode = ERROR_TIMEOUT;
    if (waited == WAIT_OBJECT_0)
        GetExitCodeProcess(process.value, &exitCode);
    else {
        TerminateJobObject(job.value, ERROR_TIMEOUT);
        WaitForSingleObject(process.value, 5000);
    }
    // End the entire owned test tree before returning to the user's input desktop.
    TerminateJobObject(job.value, exitCode);
    if (inactive) {
        std::wcout << L"isolated-desktop-end; child-exit=" << exitCode << L"; timed-out=" << (waited == WAIT_TIMEOUT)
                   << L"; inactive=1" << std::endl;
        return static_cast<int>(exitCode);
    }
    const bool recovered = RestoreIfCurrent(original.value, captureName);
    const auto active = ActiveName();
    std::wcout << L"isolated-desktop-end; child-exit=" << exitCode << L"; timed-out=" << (waited == WAIT_TIMEOUT)
               << L"; left-capture=" << (active != captureName && !active.empty()) << L"; original-restored="
               << (active == originalName) << L"; restore-call=" << recovered << std::endl;
    return recovered && active == originalName ? static_cast<int>(exitCode) : 4;
}
