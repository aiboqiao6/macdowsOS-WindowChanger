#include "../../protocol.h"
#include "qt-first-show.h"
#include "../../controller-settings.h"
#include "../../frontend-protocol.h"
#include "../../startup-hook.h"
#include <windows.h>
#include <filesystem>
#include <functional>
#include <iostream>
#include <fstream>
#include <psapi.h>
#include <tlhelp32.h>
namespace {
void Pump(DWORD ms) {
    auto end = GetTickCount64() + ms;
    do {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Sleep(10);
    } while (GetTickCount64() < end);
}
bool Until(const std::function<bool()> &condition) {
    auto end = GetTickCount64() + 10000;
    do {
        if (condition())
            return true;
        Pump(20);
    } while (GetTickCount64() < end);
    return condition();
}
LRESULT Send(HWND window, UINT message, WPARAM wp = 0, LPARAM lp = 0) {
    DWORD_PTR result{};
    return SendMessageTimeoutW(window, message, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &result)
               ? static_cast<LRESULT>(result)
               : -1;
}
std::vector<HWND> Windows(DWORD pid) {
    struct Query {
        DWORD pid;
        std::vector<HWND> windows;
    } query{pid, {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto &q = *reinterpret_cast<Query *>(data);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            if (pid == q.pid && GetWindowTextLengthW(window) &&
                (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
                !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                q.windows.push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&query));
    return query.windows;
}
ULONGLONG Cpu(HANDLE process) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return 0;
    return (static_cast<ULONGLONG>(kernel.dwHighDateTime) << 32 | kernel.dwLowDateTime) +
           (static_cast<ULONGLONG>(user.dwHighDateTime) << 32 | user.dwLowDateTime);
}
struct Process {
    PROCESS_INFORMATION info{};
    bool Start(const std::wstring &exe, const std::wstring &args, int show = SW_SHOWNORMAL,
               wchar_t *desktop = nullptr, bool viewerPipe = false, bool suspended = false) {
        STARTUPINFOW startup{sizeof(startup)};
        startup.lpDesktop = desktop;
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = static_cast<WORD>(show);
        auto command = L"\"" + exe + L"\" " + args;
        if (viewerPipe) {
            // Only the sample viewer receives the isolated runner's pipes.
            // The controller never sees or writes a document command.
            startup.dwFlags |= STARTF_USESTDHANDLES;
            startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
            startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
            if (GetFileType(startup.hStdInput) != FILE_TYPE_PIPE) return false;
        }
        return CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, viewerPipe, suspended ? CREATE_SUSPENDED : 0, nullptr, nullptr, &startup,
                              &info) != FALSE;
    }
    bool Done() const {
        return info.hProcess && WaitForSingleObject(info.hProcess, 0) == WAIT_OBJECT_0;
    }
    void Close() {
        if (info.hThread)
            CloseHandle(info.hThread);
        if (info.hProcess)
            CloseHandle(info.hProcess);
        info = {};
    }
    ~Process() {
        Close();
    }
};
int CheckDesktopFrontend(const wchar_t *executable) {
    const auto pid = std::to_wstring(GetCurrentProcessId());
    auto desktopName = styler::StartupTestDesktopPrefix + pid;
    auto previous = GetThreadDesktop(GetCurrentThreadId());
    auto desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::cerr << "Could not enter isolated startup desktop: " << GetLastError() << std::endl;
        if (desktop)
            CloseDesktop(desktop);
        return 1;
    }
    unsigned failures{};
    auto check = [&](bool ok, const char *label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
        failures += !ok;
    };
    styler::settings::Scope scope{L"qt-desktop-" + pid};
    Process controller;
    auto args = L"--desktop-startup --test-mode " + scope.testId;
    check(controller.Start(std::filesystem::absolute(executable).wstring(), args, SW_SHOWNORMAL, desktopName.data()),
          "start the desktop watcher and Qt frontend on the isolated desktop");
    HWND owner{};
    const auto metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    check(Until([&] {
              for (auto window : Windows(controller.info.dwProcessId))
                  if (GetPropW(window, L"Macdows.WindowChanger.Primary.v3"))
                      owner = window;
              return owner && Send(owner, metrics, 22) == TRUE;
          }), "desktop startup watcher is active");
    if (owner) {
        const auto show = RegisterWindowMessageW(L"Macdows.WindowChanger.Show.v3");
        for (int attempt = 0; attempt < 2; ++attempt) {
            HWND frontend{};
            check(Until([&] {
                      const auto result = Send(owner, metrics, 20);
                      frontend = result > 0 ? reinterpret_cast<HWND>(result) : nullptr;
                      return frontend && IsWindowVisible(frontend);
                  }), "Qt frontend opens with the desktop watcher active");
            DWORD frontendPid{};
            GetWindowThreadProcessId(frontend, &frontendPid);
            check(frontendPid &&
                      reinterpret_cast<UINT_PTR>(GetPropW(owner, styler::StartupExcludedPidProperty)) == frontendPid &&
                      !GetPropW(frontend, styler::OwnerProperty),
                  "the controller excludes its own frontend from startup styling");
            if (frontend)
                Send(frontend, WM_CLOSE);
            check(Until([&] { return !GetPropW(owner, styler::StartupExcludedPidProperty); }),
                  "closing the frontend clears its exclusion on process exit");
            if (attempt == 0)
                Send(owner, show);
        }
        Send(owner, styler::frontend::Message(), styler::frontend::Exit);
        check(Until([&] { return controller.Done(); }), "desktop controller exits cleanly");
    }
    if (controller.info.hProcess && !controller.Done())
        TerminateProcess(controller.info.hProcess, 99);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    SetThreadDesktop(previous);
    CloseDesktop(desktop);
    return failures ? 1 : 0;
}
HWND FindDesktopTitleWindow(DWORD process, const wchar_t *title = nullptr, HWND owner = nullptr) {
    struct Search {
        DWORD process;
        const wchar_t *title;
        HWND owner;
        HWND window{};
    } search{process, title, owner};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto &search = *reinterpret_cast<Search *>(data);
        DWORD pid{};
        GetWindowThreadProcessId(window, &pid);
        if (pid != search.process)
            return TRUE;
        if (search.title) {
            wchar_t actualTitle[128]{};
            if (GetWindow(window, GW_OWNER) != search.owner || !IsWindowVisible(window) ||
                !GetWindowTextW(window, actualTitle, ARRAYSIZE(actualTitle)) || wcscmp(actualTitle, search.title))
                return TRUE;
        } else if (!GetPropW(window, L"Macdows.WindowChanger.Primary.v3")) {
            return TRUE;
        }
        search.window = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.window;
}

HWND OpenWpfDialog(HWND parent, DWORD appPid) {
    HWND child{};
    if (Send(parent, WM_APP + 80) == 1 && Until([&] {
            child = FindDesktopTitleWindow(appPid, L"WPF owned title dialog", parent);
            return child && GetPropW(child, styler::SamplePaintStateProperty);
        }))
        return child;
    return nullptr;
}

HWND CheckWpfDialogClose(HWND parent, DWORD appPid, const std::function<bool(bool, const char *)> &check) {
    const auto lease = GetPropW(parent, styler::OwnerProperty);
    auto child = OpenWpfDialog(parent, appPid);
    if (!check(child && lease && GetPropW(child, styler::OwnerProperty) == lease,
               "open managed dialog for the red button command"))
        return child;
    if (!check(Send(child, WM_APP + 81) == 1 &&
               Until([&] { return !IsWindow(child) && IsWindowEnabled(parent); }) &&
               GetPropW(parent, L"WindowChanger.WpfFixture.DialogCloseCommand") == child &&
               GetPropW(parent, styler::OwnerProperty) == lease && !GetPropW(parent, styler::OwnedDialogProperty) &&
               Send(parent, WM_APP + 69) == 2, "the red button runs the original dialog command and releases its owner"))
        return IsWindow(child) ? child : nullptr;
    // Do not request a session count before shutdown. The host must discover
    // this independent lease even when exit follows the dialog's first render.
    child = OpenWpfDialog(parent, appPid);
    check(child && GetPropW(child, styler::OwnerProperty) == lease && !IsWindowEnabled(parent) &&
          GetPropW(child, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2),
          "the next modal has its own managed first frame when the controller exits");
    return child;
}

void CheckOwnedWpfTitle(HWND controller, HWND parent, DWORD appPid,
                        const std::function<bool(bool, const char *)> &check) {
    const auto parentLease = GetPropW(parent, styler::OwnerProperty);
    const auto parentStyle = GetWindowLongPtrW(parent, GWL_STYLE);
    const auto metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    const auto initialAttempts = Send(controller, metrics, 11);
    const auto initialCount = Send(controller, metrics, 8);
    auto child = OpenWpfDialog(parent, appPid);
    if (!check(child != nullptr, "the WPF application opens its own modal dialog"))
        return;
    const auto style = GetWindowLongPtrW(child, GWL_STYLE);
    const auto exStyle = GetWindowLongPtrW(child, GWL_EXSTYLE);
    auto lease = GetPropW(child, styler::OwnerProperty);
    const auto state = reinterpret_cast<UINT_PTR>(GetPropW(child, styler::SamplePaintStateProperty));
    const auto show = reinterpret_cast<UINT_PTR>(GetPropW(child, styler::SampleShowStateProperty));
    std::cout << "owned WPF: style=0x" << std::hex << style << ", ex-style=0x" << exStyle << std::dec
              << ", source-state=" << reinterpret_cast<UINT_PTR>(GetPropW(child, L"WindowChanger.WpfFixture.SourceState"))
              << ", owner-watch=" << (GetPropW(child, L"WindowChanger.WpfFixture.OwnerWatch") == parentLease)
              << ", request-at-show=" << !!GetPropW(child, L"WindowChanger.WpfFixture.RequestAtShow")
              << ", native-show=" << show << ", first-render=" << state
              << ", adapter=" << reinterpret_cast<UINT_PTR>(GetPropW(child, styler::AdapterProperty)) << std::endl;
    const auto attempts = Send(controller, metrics, 11);
    for (auto i = initialAttempts + 1; i <= attempts; ++i)
        if (reinterpret_cast<HWND>(Send(controller, metrics, 40, i)) == child)
            std::cout << "owned WPF discovery: source=" << Send(controller, metrics, 42, i)
                      << ", applied=" << Send(controller, metrics, 50, i)
                      << ", accepted=" << Send(controller, metrics, 47, i) << std::endl;
    check(lease && lease == parentLease && GetPropW(child, L"WindowChanger.WpfFixture.FirstOwner") == lease &&
          GetPropW(child, styler::AdapterProperty) == reinterpret_cast<HANDLE>(258) &&
          GetPropW(child, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) && show == 2 && state == 2,
          "the dialog starts with leftmost lights, only Close enabled, and no active original caption button");
    check(IsWindowEnabled(child) && !IsWindowEnabled(parent) && GetWindow(child, GW_OWNER) == parent,
          "the modal child keeps its native owner disabled");
    // Keep testing the independent dialog lifecycle when automatic startup failed.
    // The first-render assertion above remains a hard failure in that case.
    if (!lease) {
        Send(controller, styler::frontend::Message(), styler::frontend::Apply, reinterpret_cast<LPARAM>(child));
        lease = GetPropW(child, styler::OwnerProperty);
        check(lease && lease == parentLease, "manual dialog attachment after a missed first render");
    }
    if (lease) {
        const auto currentCount = Send(controller, metrics, 8);
        const bool waiting = GetPropW(parent, styler::AwaitingDialogProperty) != nullptr;
        const bool requested = GetPropW(child, styler::RequestProperty) != nullptr;
        std::cout << "owned WPF tracking: before=" << initialCount << ", after=" << currentCount
                  << ", awaiting=" << waiting << ", request=" << requested << std::endl;
        check(currentCount == initialCount + 1 && !waiting && !requested,
              "the host tracks the dialog independently with no pending request");
        LRESULT rendered{};
        check(Send(child, WM_APP + 68) == 1 &&
              Until([&] { return (rendered = Send(child, WM_APP + 71)) != 0; }) && rendered == 1 &&
              GetPropW(parent, styler::OwnerProperty) == parentLease && GetPropW(child, styler::OwnerProperty) == lease,
              "the rebuilt child title is ready on its first render without disrupting either window");
        check(Send(child, WM_APP + 69) == 1, "the rebuilt dialog menu remains callable");
        check(Send(controller, styler::frontend::Message(), styler::frontend::Restore,
                   reinterpret_cast<LPARAM>(child)) == 1 &&
              !GetPropW(child, styler::OwnerProperty) && !GetPropW(child, styler::PendingShowProperty) &&
              !GetPropW(parent, styler::OwnedDialogProperty) &&
              Send(child, WM_APP + 67, 1) == 1 && GetPropW(parent, styler::OwnerProperty) == parentLease &&
              GetWindow(child, GW_OWNER) == parent && !IsWindowEnabled(parent) &&
              GetWindowLongPtrW(child, GWL_STYLE) == style && GetWindowLongPtrW(child, GWL_EXSTYLE) == exStyle,
              "restoring only the child returns its close button and preserves owner, styles and parent lights");
    }
    PostMessageW(child, WM_CLOSE, 0, 0);
    check(Until([&] { return !IsWindow(child) && IsWindowEnabled(parent); }) &&
          GetPropW(parent, styler::OwnerProperty) == parentLease &&
          GetWindowLongPtrW(parent, GWL_STYLE) == parentStyle && Send(parent, WM_APP + 69) == 2,
          "closing the modal restores the parent and its menu");
    if (!lease || !check(Send(controller, metrics, 6) == 0 && Send(controller, metrics, 8) == initialCount,
                         "child restore pauses automatic management and releases only the dialog"))
        return;
    child = OpenWpfDialog(parent, appPid);
    if (!check(child != nullptr, "the application opens another modal while paused"))
        return;
    check(!GetPropW(child, styler::OwnerProperty) && !GetPropW(parent, styler::OwnedDialogProperty) &&
          !GetPropW(child, L"WindowChanger.WpfFixture.OwnerWatch") && !GetPropW(parent, styler::AwaitingDialogProperty) &&
          !GetPropW(child, L"WindowChanger.WpfFixture.FirstOwner") && Send(child, WM_APP + 67, 1) == 1 &&
          Send(child, WM_APP + 69) == 1 && GetPropW(parent, styler::OwnerProperty) == parentLease,
          "the paused dialog retains its original close button and menu while the parent keeps its lights");
    PostMessageW(child, WM_CLOSE, 0, 0);
    check(Until([&] { return !IsWindow(child) && IsWindowEnabled(parent); }),
          "the paused dialog closes normally");
}

// Exercise the same desktop-wide controller and event-based shutdown
// protocol with installed Qt samples and the owned Avalonia fixture.
enum class TitleSample { Dock, Popup, Mdi, Nested, Empty, LateCenter, BusinessGrid, Panels, LiveTool, Preview, HelpCollection, Viewer, Avalonia };
int CheckTitleSample(const wchar_t *controllerExe, const wchar_t *application,
                     const wchar_t *plugins, const wchar_t *evidence, TitleSample sample) {
    const bool avalonia = sample == TitleSample::Avalonia;
    const bool popup = sample == TitleSample::Popup;
    const bool mdi = sample == TitleSample::Mdi;
    const bool preview = sample == TitleSample::Preview;
    const bool viewer = sample == TitleSample::Viewer;
    const bool liveTool = sample == TitleSample::LiveTool;
    const bool help = sample == TitleSample::HelpCollection;
    const bool panels = sample == TitleSample::Panels || preview || liveTool || help;
    const bool nested = sample == TitleSample::Nested || sample == TitleSample::Empty ||
                        sample == TitleSample::LateCenter || sample == TitleSample::BusinessGrid;
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof desktop, nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) return 2;
    const auto profile = std::filesystem::path(evidence) / L"profile";
    if (mdi && !std::filesystem::is_regular_file(profile.parent_path() / L"WindowChangerBlank.ui")) return 2;
    if (help && (!std::filesystem::is_regular_file(profile.parent_path() / L"Local.qhc") ||
                 !std::filesystem::is_regular_file(profile.parent_path() / L"Local.qch"))) return 2;
    if (preview && (!std::filesystem::is_regular_file(profile.parent_path() / L"Preview_de.ts") ||
                    !std::filesystem::is_regular_file(profile.parent_path() / L"Preview.ui"))) return 2;
    if (!std::filesystem::create_directory(profile)) return 2;
    styler::settings::Scope scope{std::wstring(avalonia ? L"avalonia-title-" :
                                             nested ? L"qt-nested-frame-" : mdi ? L"qt-installed-mdi-" : popup ? L"qt-installed-popup-" : L"qt-installed-dock-") +
                                 std::to_wstring(GetCurrentProcessId())};
    const auto signalName = L"Local\\WindowChanger-" + scope.testId;
    HANDLE stop = CreateEventW(nullptr, FALSE, FALSE, signalName.c_str());
    if (!stop || GetLastError() == ERROR_ALREADY_EXISTS) return 2;
    Process controller, test;
    HWND owner{};
    const auto metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    const auto args = L"--background --desktop-startup --test-mode " + scope.testId;
    auto listening = [&] {
        owner = FindDesktopTitleWindow(controller.info.dwProcessId);
        if (!owner || Send(owner, metrics, 6) != 1) return false;
        // Observe the real event fallback when the desktop hook cannot
        // register. Never attach from this driver. First paint, ownership
        // and release must still pass the same independent checks.
        return Send(owner, metrics, 22) == 1 || (viewer && Send(owner, metrics, 25) == ERROR_MOD_NOT_FOUND);
    };
    bool ok = controller.Start(controllerExe, args, SW_HIDE, desktop, false, liveTool);
    bool suspended = ok && liveTool;
    if (ok && !suspended) ok = Until(listening);
    if (sample == TitleSample::Dock)
        std::cout << "dock-controller=" << ok << " ready=" << (owner ? Send(owner, metrics, 22) : -1)
                  << " watchError=" << (owner ? Send(owner, metrics, 25) : -1) << std::endl;
    if (viewer)
        std::cout << "viewer-controller=" << ok << " owner=" << bool(owner)
                  << " process=" << bool(controller.info.hProcess) << " ended=" << controller.Done()
                  << " input=" << GetFileType(GetStdHandle(STD_INPUT_HANDLE))
                  << " managed=" << (owner ? Send(owner, metrics, 6) : -1)
                  << " ready=" << (owner ? Send(owner, metrics, 22) : -1)
                  << " watchError=" << (owner ? Send(owner, metrics, 25) : -1) << std::endl;
    if (ok) {
        if (mdi) std::cout << "document policy=" << (GetPropW(owner, styler::AutomaticDialogsProperty) == owner)
                           << " desktop=" << Send(owner, metrics, 22) << std::endl;
        SetEnvironmentVariableW(L"WC_DOCK_CHECK", evidence);
        SetEnvironmentVariableW(L"WC_DOCK_STOP", signalName.c_str());
        SetEnvironmentVariableW(L"WC_DOCK_PID", std::to_wstring(controller.info.dwProcessId).c_str());
        std::wstring options;
        if (avalonia) {
            options = L"--fixture-controller \"--fixture-output=" + std::wstring(evidence) + L"\"";
        } else if (nested) {
            options = sample == TitleSample::BusinessGrid ? L"--desktop-start-grid" :
                      sample == TitleSample::LateCenter ? L"--desktop-late-center" :
                      sample == TitleSample::Empty ? L"--desktop-empty" : L"--desktop-nested";
        } else {
            SetEnvironmentVariableW(L"QT_PLUGIN_PATH", plugins);
            options = L"-settingspath \"" + profile.wstring() + L"\" -no-crashcheck -plugin ";
            if (mdi || panels || viewer) {
                const auto folder = std::filesystem::path(evidence);
                const auto sampleFile = folder / L"WindowChangerBlank.ui";
                SetEnvironmentVariableW(L"WC_SURVEY_FILE", (folder / L"windows.json").c_str());
                SetEnvironmentVariableW(L"WC_SURVEY_MDI", mdi ? L"1" : L"0");
                SetEnvironmentVariableW(L"WC_SURVEY_FRAME_HISTORY", panels ? L"1" : L"0");
                SetEnvironmentVariableW(L"WC_SURVEY_CONTROLLER", L"1");
                SetEnvironmentVariableW(L"WC_SURVEY_ADAPTER", nullptr);
                SetEnvironmentVariableW(L"WC_SURVEY_VISIBLE_TOOL", liveTool ? L"1" : nullptr);
                SetEnvironmentVariableW(L"WC_SURVEY_LIVE_TOOL", liveTool ? L"1" : nullptr);
                SetEnvironmentVariableW(L"USERPROFILE", profile.c_str());
                SetEnvironmentVariableW(L"HOME", profile.c_str());
                SetEnvironmentVariableW(L"APPDATA", profile.c_str());
                SetEnvironmentVariableW(L"LOCALAPPDATA", profile.c_str());
                SetEnvironmentVariableW(L"TEMP", profile.c_str());
                SetEnvironmentVariableW(L"TMP", profile.c_str());
                options = L"-plugin WindowChangerTitleSurvey";
                if (viewer) options += L" --stdio";
                if (help) options += L" -collectionFile \"" + (folder / L"Local.qhc").wstring() + L"\"";
                if (preview) {
                    SetEnvironmentVariableW(L"WC_SURVEY_PREVIEW", L"1");
                    options += L" \"" + (folder / L"Preview_de.ts").wstring() + L"\"";
                }
                if (mdi) options += L" \"" + sampleFile.wstring() + L"\"";
            } else if (popup) {
                const auto project = std::filesystem::path(evidence) / L"sample" / L"Blank.qmlproject";
                options += L"WindowChangerPopupCheck \"" + project.wstring() + L"\"";
            } else {
                options += L"WindowChangerDockCheck";
            }
        }
        ok = test.Start(application, options, SW_SHOWNORMAL, desktop, viewer);
        if (viewer && ok) std::cout << "viewer-pid=" << test.info.dwProcessId << std::endl;
        if (viewer && !ok) std::cout << "viewer-start-error=" << GetLastError() << std::endl;
        if (ok) {
            const HANDLE handles[]{stop, test.info.hProcess};
            // The first signal acknowledges a painted native tool. The second
            // can only arrive after the controller has attached and gone idle.
            if (suspended && WaitForMultipleObjects(2, handles, FALSE, 9000) == WAIT_OBJECT_0 &&
                ResumeThread(controller.info.hThread) == 1) {
                suspended = false;
                ok = Until(listening);
                std::cout << "native tool before controller, listening=" << ok << std::endl;
            }
            const auto result = ok && !suspended ? WaitForMultipleObjects(2, handles, FALSE, popup ? 27000 : 20000) : WAIT_FAILED;
            auto count = owner ? Send(owner, metrics, 8) : -1;
            if (mdi || viewer || (liveTool && owner)) {
                auto attempts = Send(owner, metrics, 11);
                std::cout << "attempts=" << attempts << " hidden=" << Send(owner, metrics, 23)
                          << " accepted=" << Send(owner, metrics, 13) << std::endl;
                for (auto n = std::max<LRESULT>(1, attempts-7); n <= attempts; ++n)
                    if (Send(owner, metrics, 41, n) == test.info.dwProcessId)
                        std::cout << "source=" << Send(owner, metrics, 42, n) << " style=" << std::hex
                                  << Send(owner, metrics, 48, n) << std::dec << " attached="
                                  << Send(owner, metrics, 47, n) << " preflight-us="
                                  << Send(owner, metrics, 53, n) << std::endl;
            }
            std::cout << "restore request=" << (result == WAIT_OBJECT_0) << " managed=" << count << std::endl;
            // LateCenter exits with the main frame, settings dialog and its editor tool visible.
            const int expected = sample == TitleSample::LateCenter ? 3 :
                (avalonia || popup || sample == TitleSample::Dock ? 2 : 1);
            ok = result == WAIT_OBJECT_0 && count == expected;
        }
    }
    if (suspended) TerminateProcess(controller.info.hProcess, ERROR_CANCELLED);
    if (owner) Send(owner, metrics, 9);
    if (controller.info.hProcess && WaitForSingleObject(controller.info.hProcess, 6500) != WAIT_OBJECT_0) ok = false;
    if (test.info.hProcess && WaitForSingleObject(test.info.hProcess, 6500) != WAIT_OBJECT_0) ok = false;
    CloseHandle(stop);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    std::ifstream log(std::filesystem::path(evidence) / L"layout.log");
    std::string line, last;
    while (std::getline(log, line)) last = line;
    DWORD code{};
    return ok && last == "PASS" && GetExitCodeProcess(test.info.hProcess, &code) && code == 0 ? 0 : 1;
}

int CheckDesktopTitle(const wchar_t *executable, const wchar_t *fixturePath, bool wpf, bool modalExit = false,
                      bool dock = false, bool nativeMain = false, UINT_PTR widgetsId = styler::Qt6WidgetsAdapter,
                      bool eventsOnly = false) {
    const auto title = dock ? L"Qt Widgets / floating title" : wpf ? L"WPF framework inline compatibility target" : L"Qt Widgets / original tab row";
    wchar_t desktop[128]{};
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME,
                                   desktop, sizeof(desktop), nullptr) ||
        !std::wstring_view(desktop).starts_with(styler::StartupTestDesktopPrefix)) {
        std::cerr << "Run this check with IsolatedDesktopRunner --startup-desktop" << std::endl;
        return 2;
    }

    unsigned failures{};
    auto check = [&](bool ok, const char *label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
        failures += !ok;
        return ok;
    };
    styler::settings::Scope scope{(wpf ? L"wpf-desktop-title-" : L"qt-desktop-title-") +
                                  std::to_wstring(GetCurrentProcessId())};
    Process controller, fixture;
    HWND owner{}, window{}, openDialog{}, floating{};
    const UINT metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    const auto args = L"--background --desktop-startup --test-mode " + scope.testId;
    const bool started = check(controller.Start(std::filesystem::absolute(executable).wstring(),
                                                args, SW_HIDE, desktop), "start desktop controller");
    if (started && check(Until([&] {
            owner = FindDesktopTitleWindow(controller.info.dwProcessId);
            return owner && Send(owner, metrics, 18) > 0 && Send(owner, metrics, 6) == 1;
        }), "the controller is listening before the target process exists")) {
        const auto scopePid = Send(owner, metrics, 14);
        const auto hookReady = Send(owner, metrics, 22);
        const auto hookError = Send(owner, metrics, 25);
        std::cout << "startup-watch: scope-pid=" << scopePid << ", ready=" << hookReady
                  << ", error=" << hookError << std::endl;
        check(scopePid == 0, "desktop discovery has no target PID filter");
        if (eventsOnly)
            check(!hookReady && hookError != ERROR_SUCCESS, "fixture has no synchronous registration");
        else if (!wpf)
            check(hookReady == 1 && hookError == ERROR_SUCCESS,
                  "system synchronous registration is ready with desktop-wide scope");

        if (check(fixture.Start(std::filesystem::absolute(fixturePath).wstring(),
                                nativeMain ? L"--controller-native-dock" : dock ? L"--controller-dock" : L"",
                                SW_SHOWNORMAL, desktop),
                  "launch the ordinary application show path in a separate process")) {
            UINT_PTR paint{};
            const bool painted = Until([&] {
                window = FindDesktopTitleWindow(fixture.info.dwProcessId, title);
                if (dock) return window && GetPropW(window, styler::OwnerProperty) &&
                                  (!nativeMain || IsWindowVisible(window));
                return window && (paint = reinterpret_cast<UINT_PTR>(
                    GetPropW(window, styler::SamplePaintStateProperty))) != 0;
            });
            const auto lease = window ? GetPropW(window, styler::OwnerProperty) : nullptr;
            const auto adapter = window ? reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AdapterProperty)) : 0;
            const auto timing = window ? reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AttachTimingProperty)) : 0;
            const bool ourLease = lease && GetPropW(static_cast<HWND>(lease), styler::HostParentProperty) == owner;
            const bool synchronous = ourLease && GetPropW(window, styler::SynchronousStartupProperty) == lease;
            const auto show = window ? reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SampleShowStateProperty)) : 0;
            if (dock) {
                const auto command = [window](WPARAM action) { return Send(window, WM_APP + 84, action); };
                const auto count = [&] { return Send(owner, metrics, 8); };
                constexpr int baseline = 1;
                const auto open = [&] {
                    auto value = command(1);
                    floating = value > 0 ? reinterpret_cast<HWND>(value) : nullptr;
                    auto host = floating ? static_cast<HWND>(GetPropW(floating, styler::OwnerProperty)) : nullptr;
                    return host && GetWindow(floating, GW_OWNER) == window &&
                           GetPropW(host, styler::HostParentProperty) == owner && host == lease &&
                           GetPropW(floating, styler::AdapterProperty) == reinterpret_cast<HANDLE>(widgetsId) &&
                           GetPropW(floating, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                           count() == baseline + 1 && !GetPropW(window, styler::QtOwnedPendingProperty);
                };
                const bool parentReady = check(painted && ourLease && adapter == widgetsId && count() == baseline,
                    "desktop controller registers the Qt main window") &&
                    (!nativeMain || check(command(5) == 1 && count() == baseline,
                        "native main title remains active without taking a plain tool's document action"));
                if (parentReady &&
                    check(open(), "controller tracks the custom tool title at first float") &&
                    check(command(2) == 1 && !GetPropW(floating, styler::OwnerProperty) && count() == baseline,
                          "docking retires the tool lease and restores the original button") &&
                    check(open(), "floating again registers exactly one new lease")) {
                    const auto toolLease = GetPropW(floating, styler::OwnerProperty);
                    const auto closed = command(3);
                    const auto after = count();
                    std::cout << "close=" << closed << " visible=" << IsWindowVisible(floating)
                              << " live=" << IsWindow(floating) << " owned=" << !!GetPropW(floating, styler::OwnerProperty)
                              << " count=" << after << std::endl;
                    // A close can destroy the native handle while retaining the QDockWidget.
                    const bool live = IsWindow(floating);
                    if (check(closed == 1 && !IsWindowVisible(floating) && after == baseline + int(live) &&
                              (!live || GetPropW(floating, styler::OwnerProperty) == toolLease),
                              "original close leaves no stale tool lease"))
                        check(open(), "reopening registers the visible panel before its first paint");
                }
            } else {
                if (!wpf && show) {
                    const auto reply = reinterpret_cast<UINT_PTR>(GetPropW(window, qt_fixture::ReplyAtShow));
                    std::cout << "native-show: prepared=" << (show == 2)
                              << ", request=" << !!GetPropW(window, qt_fixture::RequestAtShow)
                              << ", module=" << !!GetPropW(window, qt_fixture::ModuleAtShow)
                              << ", reply=" << (reply ? static_cast<LRESULT>(reply - 1) : -1) << std::endl;
                }
                if (wpf && window) {
                    const auto state = reinterpret_cast<UINT_PTR>(GetPropW(window, L"WindowChanger.WpfFixture.SourceState"));
                    std::cout << "WPF source initialized: " << (state == 3 ? "pending show" : state == 2 ?
                        "requested" : state == 1 ? "no request" : "unobserved")
                              << ", native-show=" << show << ", request-at-show="
                              << !!GetPropW(window, L"WindowChanger.WpfFixture.RequestAtShow") << std::endl;
                } else if (window) {
                    const auto phase = reinterpret_cast<UINT_PTR>(GetPropW(window, qt_fixture::ApplyPhase));
                    const auto result = reinterpret_cast<UINT_PTR>(GetPropW(window, qt_fixture::ApplyReply));
                    std::cout << "explicit apply: phase=" << (phase == 1 ? "hidden" : phase == 2 ? "before paint" :
                                  phase == 3 ? "after paint" : "not observed")
                              << ", reply=" << (result ? static_cast<LRESULT>(result - 1) : -1) << std::endl;
                }
                std::cout << "desktop events: hidden attempts=" << Send(owner, metrics, 23)
                          << ", accepted=" << Send(owner, metrics, 24) << std::endl;
                const auto attempts = Send(owner, metrics, 11);
                for (auto n = std::max<LRESULT>(1, attempts - 7); n <= attempts; ++n)
                    if (Send(owner, metrics, 41, n) == fixture.info.dwProcessId)
                        std::cout << "event-source=" << Send(owner, metrics, 42, n)
                                  << " preflight-us=" << Send(owner, metrics, 53, n)
                                  << " visible-at-apply=" << !!(Send(owner, metrics, 48, n) & WS_VISIBLE)
                                  << " accepted=" << Send(owner, metrics, 47, n) << std::endl;
                std::cout << "first-title-paint: state=" << paint << ", adapter=" << adapter
                          << ", attach-timing=" << timing << ", synchronous=" << synchronous << std::endl;
                check(painted && paint == 2,
                      "the actual first title paint has leftmost lights and hidden disabled original buttons");
                if (wpf) {
                    check(show == 2 && ourLease && adapter == 258 && timing == 1 &&
                          GetPropW(window, L"WindowChanger.WpfFixture.FirstOwner") == lease,
                          "the current controller owned the WPF title before show and at its first render");
                    DWORD_PTR clicks{};
                    check(window && SendMessageTimeoutW(window, WM_APP + 69, 0, 0, SMTO_ABORTIFHUNG, 2000, &clicks) &&
                          clicks == 1, "the original WPF title menu handles its command");
                    if (window && ourLease) {
                        if (modalExit)
                            openDialog = CheckWpfDialogClose(window, fixture.info.dwProcessId, check);
                        else
                            CheckOwnedWpfTitle(owner, window, fixture.info.dwProcessId, check);
                    }
                } else {
                    check(ourLease && adapter == widgetsId && (timing == 1 || timing == styler::PreparedBeforeFirstPaint),
                          "the current controller prepared the Qt layout before its first paint");
                    check(show == 2 && ourLease && adapter == widgetsId && timing == 1,
                          "the current controller prepared the Qt layout at the native show");
                    if (eventsOnly)
                        check(!synchronous && ourLease && Send(owner, metrics, 24) == 1,
                              "ordinary window events prepared exactly one hidden title");
                    else check(adapter == widgetsId && timing == 1 && synchronous,
                          "the desktop hook delivered the attach in the Qt target before first show");
                    if (ourLease && widgetsId == styler::Qt5WidgetsAdapter) {
                        // Sample only the two processes created by this test. No polling in either.
                        const auto paints = [&] {
                            return reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SamplePaintProperty));
                        };
                        const auto app = fixture.info.hProcess;
                        const auto control = controller.info.hProcess;
                        Sleep(350);
                        const auto initial = paints();
                        const auto appStart = Cpu(app), controlStart = Cpu(control), start = GetTickCount64();
                        Sleep(1800);
                        const auto appEnd = Cpu(app), controlEnd = Cpu(control), end = GetTickCount64();
                        const auto finalCount = paints();
                        std::cout << "idle sample ms=" << end - start
                                  << " controllerCpuMs=" << (controlEnd - controlStart) / 10000.0
                                  << " fixtureCpuMs=" << (appEnd - appStart) / 10000.0
                                  << " WM_PAINT=" << initial << "->" << finalCount << std::endl;
                        check(appStart && controlStart && appEnd >= appStart && controlEnd >= controlStart &&
                              initial && initial == finalCount && GetPropW(window, styler::OwnerProperty) == lease,
                              "idle title stays attached without window repaints");
                    }
                }
            }
        }
    }
    if (owner)
        check(Send(owner, metrics, 9) != -1 && Until([&] { return controller.Done(); }),
              "the desktop controller exits cleanly");
    if (window)
        check(!GetPropW(window, styler::OwnerProperty) && !GetPropW(window, styler::RequestProperty) &&
              !GetPropW(window, styler::PendingShowProperty), "controller exit clears the target title lease and request");
    if (dock && window)
        check(floating && IsWindow(floating) && !GetPropW(floating, styler::OwnerProperty) &&
              !GetPropW(floating, styler::AdapterProperty) && Send(window, WM_APP + 84, 4) == 1,
              "global exit restores the reopened tool title, main title and body command");
    if (openDialog) {
        check(IsWindowVisible(openDialog) && IsWindowEnabled(openDialog) && !IsWindowEnabled(window) &&
              GetWindow(openDialog, GW_OWNER) == window &&
              !GetPropW(window, styler::AwaitingDialogProperty) && !GetPropW(window, styler::OwnedDialogProperty) &&
              !GetPropW(openDialog, styler::OwnerProperty) && !GetPropW(openDialog, styler::AdapterProperty) &&
              !GetPropW(openDialog, styler::RequestProperty) && !GetPropW(openDialog, styler::PendingShowProperty) &&
              Send(openDialog, WM_APP + 67, 1) == 1 && Send(openDialog, WM_APP + 69) == 1,
              "controller exit restores the dialog close button and menu without breaking modality");
        PostMessageW(openDialog, WM_CLOSE, 0, 0);
        check(Until([&] { return !IsWindow(openDialog) && IsWindowEnabled(window); }) &&
              Send(window, WM_APP + 67, 1) == 1 && Send(window, WM_APP + 69) == 3,
              "the original parent title works after the restored modal closes");
    }
    if (window)
        PostMessageW(window, WM_CLOSE, 0, 0);
    for (auto *process : {&fixture, &controller})
        if (process->info.hProcess && WaitForSingleObject(process->info.hProcess, 3000) == WAIT_TIMEOUT)
            TerminateProcess(process->info.hProcess, 99);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    return failures ? 1 : 0;
}

int CheckStartupAlert(const wchar_t *executable, bool expectShared) {
    const auto pid = std::to_wstring(GetCurrentProcessId());
    auto desktopName = std::wstring(styler::StartupTestDesktopPrefix) + L"alert-" + pid;
    const auto previous = GetThreadDesktop(GetCurrentThreadId());
    const auto desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::cerr << "Could not enter isolated startup alert desktop: " << GetLastError() << '\n';
        if (desktop)
            CloseDesktop(desktop);
        return 1;
    }

    unsigned failures{};
    auto check = [&](bool ok, const char *label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
        failures += !ok;
        return ok;
    };
    const auto installedController = std::filesystem::absolute(executable);
    const auto sharedPath = installedController.parent_path() / L"Files" / L"macdowsOS Files.exe";
    styler::settings::Scope scope{L"qt-alert-" + pid};
    Process controller;
    const auto args = L"--paused --test-mode " + scope.testId;
    HWND owner{};
    if (check(controller.Start(installedController.wstring(), args, SW_SHOWNORMAL, desktopName.data()),
              "start controller in an isolated package and desktop")) {
        check(Until([&] {
                  for (auto candidate : Windows(controller.info.dwProcessId)) {
                      if (GetPropW(candidate, L"Macdows.WindowChanger.Primary.v3"))
                          owner = candidate;
                  }
                  return owner != nullptr;
              }), "hidden controller window exists");
    }

    struct StartupAlertWindows {
        HWND owner;
        HWND window{};
        unsigned count{};
    };
    const auto visibleAlerts = [owner] {
        StartupAlertWindows alerts{owner};
        EnumWindows([](HWND candidate, LPARAM data) -> BOOL {
            auto &result = *reinterpret_cast<StartupAlertWindows *>(data);
            if (GetWindow(candidate, GW_OWNER) != result.owner || !IsWindowVisible(candidate))
                return TRUE;
            wchar_t title[32]{};
            GetWindowTextW(candidate, title, static_cast<int>(std::size(title)));
            if (std::wstring_view(title) == L"WindowChanger") {
                result.window = candidate;
                ++result.count;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&alerts));
        return alerts;
    };

    if (owner) {
        HWND alert{};
        if (check(Until([&] { return (alert = visibleAlerts().window) != nullptr; }),
                  "startup failure opens a controller-owned alert")) {
            DWORD alertPid{};
            GetWindowThreadProcessId(alert, &alertPid);
            check(!IsWindowEnabled(owner), "alert disables input on its owner");
            if (expectShared) {
                const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, alertPid);
                wchar_t image[32768]{};
                DWORD length = static_cast<DWORD>(std::size(image));
                std::error_code error;
                check(process && QueryFullProcessImageNameW(process, 0, image, &length) &&
                          std::filesystem::equivalent(sharedPath, image, error),
                      "startup alert runs the deployed macdowsOS Files executable");
                if (process)
                    CloseHandle(process);
                Send(owner, RegisterWindowMessageW(L"Macdows.WindowChanger.Show.v3"));
                const auto afterShow = visibleAlerts();
                check(afterShow.window == alert && afterShow.count == 1,
                      "a repeated open keeps the same startup alert");
            } else {
                wchar_t type[32]{};
                GetClassNameW(alert, type, static_cast<int>(std::size(type)));
                check(alertPid == controller.info.dwProcessId && std::wstring_view(type) == L"#32770",
                      "startup failure falls back to a native dialog in the controller process");
            }
            check(PostMessageW(alert, WM_CLOSE, 0, 0) != FALSE, "send close to the error dialog");
            check(Until([&] { return !visibleAlerts().window && IsWindowEnabled(owner); }),
                  "closing the alert restores owner input");
        }
        PostMessageW(owner, styler::frontend::Message(), styler::frontend::Exit, 0);
        check(Until([&] { return controller.Done(); }), "controller exits after reporting startup failure");
    }
    if (controller.info.hProcess && !controller.Done())
        TerminateProcess(controller.info.hProcess, 99);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    SetThreadDesktop(previous);
    CloseDesktop(desktop);
    return failures ? 1 : 0;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-dock")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Dock);
    if (argc == 5 && std::wstring_view(argv[2]) == L"--desktop-start-grid")
        return CheckTitleSample(argv[1], argv[3], nullptr, argv[4], TitleSample::BusinessGrid);
    if (argc == 5 && std::wstring_view(argv[2]) == L"--desktop-late-center")
        return CheckTitleSample(argv[1], argv[3], nullptr, argv[4], TitleSample::LateCenter);
    if (argc == 5 && std::wstring_view(argv[2]) == L"--desktop-empty")
        return CheckTitleSample(argv[1], argv[3], nullptr, argv[4], TitleSample::Empty);
    if (argc == 5 && std::wstring_view(argv[2]) == L"--desktop-nested")
        return CheckTitleSample(argv[1], argv[3], nullptr, argv[4], TitleSample::Nested);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-viewer")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Viewer);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-preview")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Preview);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-live-tool")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::LiveTool);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-help-collection")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::HelpCollection);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-panels")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Panels);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-mdi")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Mdi);
    if (argc == 6 && std::wstring_view(argv[2]) == L"--installed-popup")
        return CheckTitleSample(argv[1], argv[3], argv[4], argv[5], TitleSample::Popup);
    if (argc == 5 && std::wstring_view(argv[2]) == L"--avalonia-title")
        return CheckTitleSample(argv[1], argv[3], nullptr, argv[4], TitleSample::Avalonia);
    if (argc == 3 && std::wstring_view(argv[2]) == L"--desktop-startup")
        return CheckDesktopFrontend(argv[1]);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--events-title-first-paint")
        return CheckDesktopTitle(argv[1], argv[3], false, false, false, false, styler::Qt6WidgetsAdapter, true);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--desktop-title-first-paint")
        return CheckDesktopTitle(argv[1], argv[3], false);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--controller-qt5-idle")
        return CheckDesktopTitle(argv[1], argv[3], false, false, false, false, styler::Qt5WidgetsAdapter);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--controller-qt5-dock")
        return CheckDesktopTitle(argv[1], argv[3], false, false, true, false, styler::Qt5WidgetsAdapter);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--controller-qt5-native-dock")
        return CheckDesktopTitle(argv[1], argv[3], false, false, true, true, styler::Qt5WidgetsAdapter);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--controller-native-dock")
        return CheckDesktopTitle(argv[1], argv[3], false, false, true, true);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--controller-dock")
        return CheckDesktopTitle(argv[1], argv[3], false, false, true);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--wpf-modal-exit")
        return CheckDesktopTitle(argv[1], argv[3], true, true);
    if (argc == 4 && std::wstring_view(argv[2]) == L"--wpf-desktop-title-first-paint")
        return CheckDesktopTitle(argv[1], argv[3], true);
    if (argc == 3 && std::wstring_view(argv[2]) == L"--startup-alert-files")
        return CheckStartupAlert(argv[1], true);
    if (argc == 3 && std::wstring_view(argv[2]) == L"--startup-alert-native")
        return CheckStartupAlert(argv[1], false);
    if (argc != 5)
        return 2;
    unsigned failures{};
    auto check = [&](bool ok, const char *name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        failures += !ok;
        return ok;
    };
    auto absolute = [](const wchar_t *file) { return std::filesystem::absolute(file).wstring(); };
    styler::settings::Scope scope{L"qt-ui-" + std::to_wstring(GetCurrentProcessId())};
    Process fixture, controller, ui;
    // The native editor adapter requires both the menu and status bar.
    check(fixture.Start(absolute(argv[3]), L"--pair --unseen --editor-fixture"), "start scoped native window fixtures");
    std::vector<HWND> targets;
    check(Until([&] {
              targets = Windows(fixture.info.dwProcessId);
              return targets.size() == 2;
          }),
          "two fixture windows exist");
    auto args =
        L"--background --test-mode " + scope.testId + L" --scope-pid " + std::to_wstring(fixture.info.dwProcessId);
    check(controller.Start(absolute(argv[1]), args), "start headless production controller source");
    HWND owner{};
    check(Until([&] {
              for (auto w : Windows(controller.info.dwProcessId))
                  if (GetPropW(w, L"Macdows.WindowChanger.Primary.v3"))
                      owner = w;
              return owner != nullptr;
          }),
          "headless controller initializes");
    if (owner && targets.size() == 2) {
        const auto metrics = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
        check(WaitForInputIdle(controller.info.hProcess, 5000) == WAIT_OBJECT_0, "controller reaches its initial message-loop idle before frontend checks");
        const auto initialFrontendPid = Send(owner, metrics, 19);
        if (initialFrontendPid) std::cout << "background-frontend-pid=" << initialFrontendPid << std::endl;
        check(!initialFrontendPid && !Send(owner, metrics, 20), "explicit background startup does not create a frontend when the tray is unavailable");
        check(!IsWindowVisible(owner) && !GetDlgItem(owner, 100), "backend allocates no legacy native page controls");
        check(Until([&] {
                  return GetPropW(targets[0], styler::OwnerProperty) && GetPropW(targets[1], styler::OwnerProperty);
              }),
              "headless controller injects without starting Qt");
        auto uiArgs = L"--controller " + std::to_wstring(reinterpret_cast<UINT_PTR>(owner)) + L" --self-test \"" +
                      absolute(argv[4]) + L"\"";
        check(ui.Start(absolute(argv[2]), uiArgs), "start real Qt Quick frontend against the backend protocol");
        auto end = GetTickCount64() + 45000;
        while (!ui.Done() && GetTickCount64() < end)
            Pump(50);
        DWORD code = 999;
        if (ui.Done())
            GetExitCodeProcess(ui.info.hProcess, &code);
        if (code != 0)
            std::cout << "frontend-exit=" << code << std::endl;
        check(ui.Done() && code == 0, "Qt pages render and rule add/edit/delete reaches actual injected windows");
        if (!ui.Done() && ui.info.hProcess)
            TerminateProcess(ui.info.hProcess, 99);
        check(!controller.Done() && GetPropW(targets[0], styler::OwnerProperty) &&
                  GetPropW(targets[1], styler::OwnerProperty),
              "closing Qt releases frontend process while retaining active leases and backend");
        Send(owner, RegisterWindowMessageW(L"Macdows.WindowChanger.Show.v3"));
        HWND reopened{};
        check(Until([&] {
                  reopened = reinterpret_cast<HWND>(Send(owner, metrics, 20));
                  return reopened && IsWindowVisible(reopened);
              }),
              "tray show launches a fresh Qt frontend after the prior one has exited");
        DWORD reopenedPid{};
        GetWindowThreadProcessId(reopened, &reopenedPid);
        auto reopenedProcess = OpenProcess(SYNCHRONIZE, FALSE, reopenedPid);
        if (reopened)
            Send(reopened, WM_CLOSE);
        check(reopenedProcess && Until([&] { return WaitForSingleObject(reopenedProcess, 0) == WAIT_OBJECT_0; }),
              "normal Qt close destroys its process instead of retaining the Qt runtime in background");
        if (reopenedProcess)
            CloseHandle(reopenedProcess);
        auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, controller.info.dwProcessId);
        MODULEENTRY32W module{sizeof(module)};
        bool qtLoaded = false;
        if (snapshot != INVALID_HANDLE_VALUE) {
            if (Module32FirstW(snapshot, &module)) do { qtLoaded |= !_wcsicmp(module.szModule, L"Qt6Core.dll"); } while (Module32NextW(snapshot, &module));
            CloseHandle(snapshot);
        }
        check(snapshot != INVALID_HANDLE_VALUE && !qtLoaded, "idle backend never maps the Qt runtime into its process");
        auto cpuBefore = Cpu(controller.info.hProcess), start = GetTickCount64();
        Pump(2000);
        auto ticks = Cpu(controller.info.hProcess) - cpuBefore;
        PROCESS_MEMORY_COUNTERS_EX memory{};
        GetProcessMemoryInfo(controller.info.hProcess, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory), sizeof(memory));
        std::filesystem::create_directories(absolute(argv[4]));
        std::ofstream perf(std::filesystem::path(absolute(argv[4])) / L"backend-idle.json");
        perf << "{\"sample_ms\":" << GetTickCount64() - start << ",\"cpu_ms\":" << ticks / 10000.0
             << ",\"working_set_bytes\":" << memory.WorkingSetSize << ",\"private_bytes\":" << memory.PrivateUsage
             << ",\"qt_loaded\":" << (qtLoaded ? "true" : "false") << "}";
        Send(owner, styler::frontend::Message(), styler::frontend::Exit);
        check(Until([&] {
                  return controller.Done() && !GetPropW(targets[0], styler::OwnerProperty) &&
                         !GetPropW(targets[1], styler::OwnerProperty);
              }),
              "backend exit restores original windows after Qt has quit");
    }
    if (controller.info.hProcess && !controller.Done())
        TerminateProcess(controller.info.hProcess, 99);
    for (auto target : targets)
        Send(target, WM_CLOSE);
    check(Until([&] { return fixture.Done(); }), "fixture windows exit cleanly");
    if (fixture.info.hProcess && !fixture.Done())
        TerminateProcess(fixture.info.hProcess, 99);
    RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    return failures ? 1 : 0;
}
