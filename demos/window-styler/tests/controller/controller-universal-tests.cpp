#include "../../window-rules.h"
#include "../../native-dwm-caption.h"
#include "../../protocol.h"
#include "../../startup-hook.h"
#include "../../startup-presentation-tests.h"
#include <algorithm>
#include <commctrl.h>
#include <dwmapi.h>
#include <psapi.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string_view>
#include <thread>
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
// Verify the public frame and the two independent leases from the test
// process. A zero-width DWM rectangle alone is common on custom frames.
bool NativeCaptionRetired(HWND window) {
    if (!GetPropW(window, styler::DwmCaption::retiredKey))
        return false;
    TITLEBARINFOEX info{sizeof(info)};
    if (Send(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&info)) == -1)
        return false;
    constexpr DWORD mask = STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;
    for (int role : {2, 3, 5})
        if ((info.rgstate[role] & mask) != mask || !IsRectEmpty(&info.rgrect[role]))
            return false;
    return true;
}
bool CaptionReleased(HWND window) {
    return IsWindow(window) && !GetPropW(window, styler::DwmCaption::retiredKey) &&
           !GetPropW(window, styler::DwmCaption::borderKey) && !GetPropW(window, styler::OwnerLeaseProperty);
}
std::vector<HWND> FixtureWindows(DWORD pid) {
    struct Query {
        DWORD pid;
        std::vector<HWND> windows;
    } query{pid, {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto &q = *reinterpret_cast<Query *>(data);
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            // A successful synchronous attachment has already retired
            // WS_DLGFRAME. The fixture sets its own marker in WM_NCCREATE,
            // independent of the controller's decision and test outcome.
            if (pid == q.pid && GetWindowTextLengthW(window) &&
                ((GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION ||
                 GetPropW(window, styler::SampleShowStateProperty)) &&
                !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                q.windows.push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&query));
    return query.windows;
}
ULONGLONG Cpu(HANDLE process) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user))
        return 0;
    return (static_cast<ULONGLONG>(kernel.dwHighDateTime) << 32 | kernel.dwLowDateTime) +
           (static_cast<ULONGLONG>(user.dwHighDateTime) << 32 | user.dwLowDateTime);
}
bool SaveOwnedWindow(HWND window, const std::filesystem::path &path) {
    RECT rect{};
    if (!GetClientRect(window, &rect))
        return false;
    int width = rect.right - rect.left, height = rect.bottom - rect.top;
    if (width < 1 || width > 2048 || height < 1 || height > 1536)
        return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    auto dc = CreateCompatibleDC(nullptr);
    void *bits{};
    auto bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    auto old = bitmap ? SelectObject(dc, bitmap) : nullptr;
    bool ok = old && PrintWindow(window, dc, PW_CLIENTONLY);
    if (ok) {
        GdiFlush();
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file) + sizeof(info.bmiHeader);
        auto size = static_cast<DWORD>(width * height * 4);
        file.bfSize = file.bfOffBits + size;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(&file), sizeof(file));
        out.write(reinterpret_cast<const char *>(&info.bmiHeader), sizeof(info.bmiHeader));
        out.write(static_cast<const char *>(bits), size);
        ok = out.good();
    }
    if (old)
        SelectObject(dc, old);
    if (bitmap)
        DeleteObject(bitmap);
    if (dc)
        DeleteDC(dc);
    return ok;
}
struct FixtureEvents {
    HANDLE ready{}, start{};
    explicit FixtureEvents(const std::wstring &tag) {
        if (!tag.empty()) {
            const auto prefix = L"Local\\Macdows.WindowStyler.Fixture." + tag;
            ready = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Ready").c_str());
            start = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Start").c_str());
        }
    }
    ~FixtureEvents() {
        if (ready)
            CloseHandle(ready);
        if (start)
            CloseHandle(start);
    }
};
struct TestDesktop {
    std::wstring name;
    HDESK previous{}, handle{};
    bool Create() {
        name = styler::StartupTestDesktopPrefix + std::to_wstring(GetCurrentProcessId());
        previous = GetThreadDesktop(GetCurrentThreadId());
        handle = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        return handle && SetThreadDesktop(handle);
    }
    ~TestDesktop() {
        if (handle) {
            SetThreadDesktop(previous);
            CloseDesktop(handle);
        }
    }
};
struct Process {
    std::wstring desktop;
    PROCESS_INFORMATION info{};
    bool Start(const std::wstring &exe, const std::wstring &args, int show = SW_SHOWNORMAL) {
        STARTUPINFOW startup{sizeof(startup)};
        startup.lpDesktop = desktop.empty() ? nullptr : desktop.data();
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = static_cast<WORD>(show);
        auto command = L"\"" + exe + L"\" " + args;
        return CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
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
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc < 4)
        return 2;
    bool requireFirstFrame{}, verifyStartup{}, desktopStartup{}, verifyPresentation{}, strictPresentation{}, undeliveredStartup{};
    bool captionContract{};
    for (int i = 4; i < argc; ++i) {
        const std::wstring_view option(argv[i]);
        if (option == L"--require-first-frame")
            requireFirstFrame = true;
        else if (option == L"--acknowledged-undelivered-startup")
            undeliveredStartup = true;
        else if (option == L"--verify-startup")
            verifyStartup = true;
        else if (option == L"--verify-desktop-startup")
            verifyStartup = desktopStartup = true;
        else if (option == L"--verify-caption-contract")
            verifyStartup = desktopStartup = captionContract = true;
        else if (option == L"--verify-presentation" || option == L"--verify-presentation-strict") {
            verifyStartup = verifyPresentation = true;
            strictPresentation |= option == L"--verify-presentation-strict";
        }
        else
            return 2;
    }
    if ((verifyPresentation && desktopStartup) || (captionContract && (requireFirstFrame || undeliveredStartup)))
        return 2;
    TestDesktop desktop;
    if (desktopStartup && !desktop.Create()) {
        std::cerr << "Could not create the isolated startup test desktop: " << GetLastError() << std::endl;
        return 1;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto output = std::filesystem::absolute(argv[3]);
    std::filesystem::create_directories(output);
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        if (!ok)
            ++failures;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    styler::settings::Scope scope{L"universal-" + std::to_wstring(GetCurrentProcessId())};
    Process fixture{desktop.name}, ui{desktop.name};
    auto testMessage = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    FixtureEvents fixtureEvents(verifyStartup ? scope.testId : L"");
    std::wstring fixtureArgs = L"--pair --unseen --startup-fixture";
    const bool editor = !verifyStartup && !verifyPresentation && !undeliveredStartup;
    if (editor) fixtureArgs += L" --editor-fixture";
    if (verifyPresentation)
        fixtureArgs += L" --presentation-fixture";
    if (verifyStartup)
        fixtureArgs += L" --fixture-gate " + scope.testId;
    if (!check(fixture.Start(std::filesystem::absolute(argv[2]).wstring(), fixtureArgs), "start unseen owned fixtures"))
        return 1;
    std::vector<HWND> targets;
    auto findWindows = [&] {
        return Until([&] {
            targets = FixtureWindows(fixture.info.dwProcessId);
            return targets.size() == 2;
        });
    };
    if (verifyStartup) {
        if (!check(fixtureEvents.ready && fixtureEvents.start &&
                       Until([&] { return WaitForSingleObject(fixtureEvents.ready, 0) == WAIT_OBJECT_0; }) &&
                       FixtureWindows(fixture.info.dwProcessId).empty(),
                   "fixture has not created any top-level window"))
            return 1;
    } else if (!check(findWindows(), "find two fixture windows")) {
        return 1;
    }
    BOOL originalDark{};
    bool readableDark = !verifyStartup &&
                        SUCCEEDED(DwmGetWindowAttribute(targets[0], 20, &originalDark, sizeof(originalDark)));
    for (auto window : targets)
        ShowWindow(window, SW_HIDE);
    auto args = L"--background --test-mode " + scope.testId;
    if (desktopStartup) {
        args += L" --desktop-startup";
    } else {
        args += L" --scope-pid " + std::to_wstring(fixture.info.dwProcessId);
        if (verifyStartup||undeliveredStartup)
            args += L" --verify-startup";
    }
    check(ui.Start(std::filesystem::absolute(argv[1]).wstring(), args),
          "start identical controller source without elevation manifest");
    HWND controller{};
    bool ready = Until([&] {
        for (auto window : FixtureWindows(ui.info.dwProcessId))
            if (GetPropW(window, L"Macdows.WindowChanger.Primary.v3"))
                controller = window;
        return controller != nullptr;
    });
    check(ready, "controller initializes isolated background instance");
    if(undeliveredStartup&&!check(ready&&Send(controller,testMessage,22)==TRUE,"the test host acknowledges a startup watcher that intentionally never delivers")) {
        if(controller)Send(controller,testMessage,9);
        if(ui.info.hProcess&&!ui.Done()){WaitForSingleObject(ui.info.hProcess,500);if(!ui.Done())TerminateProcess(ui.info.hProcess,1);}
        if(fixture.info.hProcess){TerminateProcess(fixture.info.hProcess,1);WaitForSingleObject(fixture.info.hProcess,2000);}
        RegDeleteTreeW(HKEY_CURRENT_USER,scope.RegistryPath().c_str());
        std::cout<<"checks="<<checks<<"; failures="<<failures<<std::endl;return 1;
    }
    if (ready) {
        if (verifyStartup) {
            if (!check(Send(controller, testMessage, 22) == TRUE, "register a synchronous hook before the first window")) {
                EnumWindows([](HWND host, LPARAM owner) -> BOOL {
                    if (GetPropW(host, styler::HostParentProperty) == reinterpret_cast<HANDLE>(owner)) {
                        wchar_t text[512]{};
                        GetWindowTextW(host, text, ARRAYSIZE(text));
                        std::wcout << L"host-startup-diagnostic=" << text << std::endl;
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(controller));
                Send(controller, testMessage, 9);
                if (ui.info.hProcess && !ui.Done()) {
                    Pump(100);
                    if (!ui.Done()) TerminateProcess(ui.info.hProcess, 1);
                }
                TerminateProcess(fixture.info.hProcess, 1); // Only this test's gated child, before any sample HWND.
                WaitForSingleObject(fixture.info.hProcess, 2000);
                RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
                std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
                return 1;
            }
            check(SetEvent(fixtureEvents.start) && findWindows(), "release the fixture to create its first windows");
            if (targets.size() == 2) {
                for (auto window : targets) {
                    check(Until([&] {
                              return GetPropW(window, styler::SampleShowStateProperty) == reinterpret_cast<HANDLE>(2) &&
                                     GetPropW(window, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2);
                          }),
                          "cold-start window has configured style at first show and paint");
                    check(GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                              GetPropW(window, styler::SynchronousStartupProperty) ==
                                  GetPropW(window, styler::OwnerProperty),
                          "cold-start ownership originates in the synchronous hidden-window callback");
                }
            } else {
                ready = false;
            }
        } else {
            Pump(250);
            for (auto window : targets)
                ShowWindow(window, SW_SHOWNOACTIVATE);
            check(Until([&] {
                      return GetPropW(targets[0], styler::OwnerProperty) && GetPropW(targets[1], styler::OwnerProperty);
                  }),
                  "show events inject previously hidden unseen windows without waiting for a periodic scan");
        }
    }
    if (ready) {
        std::cout << "hooks=" << Send(controller, testMessage, 18)
                  << "; callbacks=" << Send(controller, testMessage, 16)
                  << "; events=" << Send(controller, testMessage, 17)
                  << "; accepted=" << Send(controller, testMessage, 13)
                  << "; attempts=" << Send(controller, testMessage, 11) << std::endl;
        auto attempts = Send(controller, testMessage, 11);
        auto owner = static_cast<HWND>(GetPropW(targets[0], styler::OwnerProperty));
        DWORD hostPid{};
        GetWindowThreadProcessId(owner, &hostPid);
        auto host = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, hostPid);
        auto uiBefore = Cpu(ui.info.hProcess), hostBefore = Cpu(host), start = GetTickCount64();
        Pump(2200);
        auto elapsed = GetTickCount64() - start;
        auto uiTicks = Cpu(ui.info.hProcess) - uiBefore, hostTicks = Cpu(host) - hostBefore;
        PROCESS_MEMORY_COUNTERS_EX uiMemory{}, hostMemory{};
        GetProcessMemoryInfo(ui.info.hProcess, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&uiMemory),
                             sizeof(uiMemory));
        GetProcessMemoryInfo(host, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&hostMemory), sizeof(hostMemory));
        if (host)
            CloseHandle(host);
        std::ofstream perf(output / L"idle.json");
        perf << "{\"sample_ms\":" << elapsed << ",\"controller_cpu_ms\":" << uiTicks / 10000.0
             << ",\"host_cpu_ms\":" << hostTicks / 10000.0
             << ",\"controller_working_set_bytes\":" << uiMemory.WorkingSetSize
             << ",\"host_working_set_bytes\":" << hostMemory.WorkingSetSize
             << ",\"controller_private_bytes\":" << uiMemory.PrivateUsage
             << ",\"host_private_bytes\":" << hostMemory.PrivateUsage << "}";
        const auto afterIdle=Send(controller,testMessage,11);
        if(afterIdle!=attempts){
            std::cout<<"idle-attempt-change; before="<<attempts<<"; after="<<afterIdle<<"; target0="<<targets[0]<<"; target1="<<targets[1]<<std::endl;
            if(attempts>=0&&afterIdle>=0){
                const auto begin=attempts>2?attempts-2:1;
                for(auto sequence=begin;sequence<=afterIdle&&sequence<begin+32;++sequence){
                    std::wstring className;for(unsigned index=0;index<96;++index){const auto c=Send(controller,testMessage,51,(sequence<<8)|index);if(c<=0)break;className.push_back(static_cast<wchar_t>(c));}
                    std::wcout<<L"  attempt; sequence="<<sequence<<L" hwnd="<<reinterpret_cast<HWND>(Send(controller,testMessage,40,sequence))
                        <<L" pid="<<Send(controller,testMessage,41,sequence)<<L" source="<<Send(controller,testMessage,42,sequence)
                        <<L" owner="<<reinterpret_cast<HWND>(Send(controller,testMessage,43,sequence))
                        <<L" ownerParent="<<reinterpret_cast<HWND>(Send(controller,testMessage,44,sequence))
                        <<L" ownedBefore="<<Send(controller,testMessage,45,sequence)<<L" knownBefore="<<Send(controller,testMessage,46,sequence)
                        <<L" accepted="<<Send(controller,testMessage,47,sequence)<<L" style="<<Send(controller,testMessage,48,sequence)
                        <<L" ownedAtApply="<<Send(controller,testMessage,49,sequence)<<L" sessionApplyCalled="<<Send(controller,testMessage,50,sequence)
                        <<L" exStyle="<<Send(controller,testMessage,52,sequence)<<L" class="<<className<<std::endl;
                }
            }
        }
        check(attempts>=0&&afterIdle>=0&&afterIdle==attempts,"idle controller never reinjects owned windows");
        // The desktop path commits at first show. A popup with a drag hit
        // alone, or a caption with no system commands, has nothing to replace.
        auto verifyCaption = [&](HWND window, bool supported) {
            const auto expected = reinterpret_cast<HANDLE>(UINT_PTR(supported ? 2 : 3));
            check(GetPropW(window, styler::SampleShowStateProperty) == expected &&
                      GetPropW(window, styler::SamplePaintStateProperty) == expected,
                  "first show and first paint match the final command surface");
            if (!supported) {
                Pump(350);
                check(!GetPropW(window, styler::OwnerProperty) && !GetPropW(window, styler::AdapterProperty) &&
                          !GetPropW(window, styler::InlineProperty) && !GetMenu(window) && CaptionReleased(window),
                      "no delayed attachment or menu on a surface without caption commands");
                return;
            }
            check(GetPropW(window, styler::OwnerProperty) && GetPropW(window, styler::OwnerLeaseProperty) &&
                      GetPropW(window, styler::AdapterProperty) == reinterpret_cast<HANDLE>(301) &&
                      GetPropW(window, styler::InlineProperty) && GetMenu(window) &&
                      Send(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints)) > 0,
                  "editor has a painted inline caption with a live 301 lease");
            check(NativeCaptionRetired(window), "all three native roles are unavailable, hidden and empty");
        };
        for (const bool frameless : {false, true}) {
            for (const auto mode : {styler::SampleStartupMode::Hidden, styler::SampleStartupMode::TitleLater}) {
                const auto created = Send(targets[0], styler::SampleCreateStartupWindow, frameless,
                                          static_cast<LPARAM>(mode));
                const auto window = created > 0 ? reinterpret_cast<HWND>(created) : nullptr;
                const bool titleLater = mode == styler::SampleStartupMode::TitleLater;
                std::cout << "startup window geometry=" << (frameless ? "frameless" : "native caption")
                          << ", title=" << (titleLater ? "set after creation" : "available at creation") << std::endl;
                check(window && !IsWindowVisible(window), "create a hidden top-level startup window");
                if (!window)
                    continue;
                if (captionContract) {
                    if (titleLater)
                        check(Send(window, styler::SampleNameStartupWindow) == TRUE, "set title on commandless frame");
                    check(!IsWindowVisible(window) && !Send(window, styler::DiagnosticMessage(),
                              static_cast<WPARAM>(styler::Metric::CaptionPaints)), "no hidden caption paint");
                    check(Send(window, styler::SampleShowStartupWindow) == TRUE, "show the hidden fixture");
                    verifyCaption(window, !frameless && !titleLater);
                    Send(window, WM_CLOSE);
                    continue;
                }
                if (editor) {
                    if (titleLater)
                        check(Send(window, styler::SampleNameStartupWindow) == TRUE, "set title after creation");
                    check(Send(window, styler::SampleShowStartupWindow) == TRUE, "show native fixture");
                    if (frameless) {
                        Pump(350);
                        check(!GetPropW(window, styler::OwnerProperty), "no adapter claims a frameless edit control");
                    } else {
                        check(Until([&] { return GetPropW(window, styler::OwnerProperty) &&
                                 GetPropW(window, styler::AdapterProperty) == reinterpret_cast<HANDLE>(301); }),
                              "registered native editor is managed even after first show");
                    }
                    Send(window, WM_CLOSE);
                    continue;
                }
                if (titleLater) {
                    check(Until([&] { return Send(controller, testMessage, 21, reinterpret_cast<LPARAM>(window)) == 1; }),
                          "an untitled HWND retains fallback discovery until actual target delivery");
                    if (verifyStartup)
                        check(Send(controller, testMessage, 22) == TRUE,
                              "synchronous registration remains ready while untitled fallback discovery is retained");
                    check(!GetPropW(window, styler::OwnerProperty), "untitled window remains unmodified");
                    check(Send(window, styler::SampleNameStartupWindow) == TRUE, "set the first title while hidden");
                }
                check(Until([&] { return GetPropW(window, styler::OwnerProperty) != nullptr; }),
                      "creation or initial title completes attach before show");
                check(!IsWindowVisible(window), "preparation keeps the window hidden");
                check(Send(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::Refreshes)) == 1,
                      "commit final frame geometry once before showing");
                check(Send(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints)) == 0,
                      "hidden preparation avoids painting the caption");
                check(Send(window, styler::SampleShowStartupWindow) == TRUE, "show the prepared window");
                check(GetPropW(window, styler::SampleShowStateProperty) == reinterpret_cast<HANDLE>(2),
                      "hook owns the window before its first show");
                check(GetPropW(window, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2),
                      "hook owns the window at its first visible client paint");
                if(!Send(window,styler::DiagnosticMessage(),static_cast<WPARAM>(styler::Metric::CaptionPaints))){
                    RECT outer{};POINT client{};GetWindowRect(window,&outer);ClientToScreen(window,&client);
                    std::cout<<"missing-caption-adapter="<<reinterpret_cast<UINT_PTR>(GetPropW(window,styler::AdapterProperty))
                             <<"; placement="<<reinterpret_cast<UINT_PTR>(GetPropW(window,L"Macdows.WindowStyler.OriginalTitle.v1"))
                             <<"; client-offset="<<client.x-outer.left<<","<<client.y-outer.top<<"; dpi="<<GetDpiForWindow(window)<<std::endl;
                    for(int y : {10,19,28}){std::cout<<"host-hit-row="<<y;
                        for(int x : {12,24,40,60,90,110,160,240})std::cout<<"; x"<<x<<"="<<Send(window,WM_NCHITTEST,0,MAKELPARAM(outer.left+MulDiv(x,GetDpiForWindow(window),96),outer.top+MulDiv(y,GetDpiForWindow(window),96)));
                        std::cout<<std::endl;}
                }
                check(Send(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints)) > 0,
                      "first synchronous show draws the configured caption");
                Send(window, WM_CLOSE);
            }
        }
        if (undeliveredStartup)
            check(Send(controller, testMessage, 24) >= 4,
                  "unseen native and client-drawn windows use hidden fallback despite acknowledged registration");
        PresentedStartup presentation;
        HWND backdrop{};
        HBRUSH backdropBrush{};
        if (verifyPresentation) {
            const auto initialized = presentation.Initialize();
            std::cout << "desktop duplication initialization hr=" << std::hex << initialized << std::dec << std::endl;
            if (check(SUCCEEDED(initialized), "initialize DXGI capture on the primary output")) {
                backdropBrush = CreateSolidBrush(PresentedStartup::Background);
                WNDCLASSW cls{};
                cls.hInstance = GetModuleHandleW(nullptr);
                cls.lpfnWndProc = DefWindowProcW;
                cls.lpszClassName = L"Macdows.WindowStyler.PresentationBackdrop";
                cls.hbrBackground = backdropBrush;
                RegisterClassW(&cls);
                backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                           cls.lpszClassName, L"", WS_POPUP,
                                           PresentedStartup::Left - 24, PresentedStartup::Top - 24,
                                           PresentedStartup::Right - PresentedStartup::Left + 48,
                                           PresentedStartup::Bottom - PresentedStartup::Top + 48,
                                           nullptr, nullptr, cls.hInstance, nullptr);
                if (check(backdrop != nullptr, "create owned presentation backdrop")) {
                    ShowWindow(backdrop, SW_SHOWNOACTIVATE);
                    UpdateWindow(backdrop);
                }
            }
        }
        for (const bool frameless : {false, true}) {
            const auto immediateModes = {styler::SampleStartupMode::ShowImmediately,
                                         styler::SampleStartupMode::VisibleAtCreation,
                                         styler::SampleStartupMode::TitleBeforeImmediateShow,
                                         styler::SampleStartupMode::SwitchFrameBeforeShow};
            for (const auto mode : immediateModes) {
                if (!verifyStartup && mode == styler::SampleStartupMode::TitleBeforeImmediateShow)
                    continue;
                bool backgroundReady = false;
                if (backdrop) {
                    DwmFlush();
                    const auto deadline = GetTickCount64() + 1000;
                    while (GetTickCount64() < deadline && !backgroundReady) {
                        UINT updates{};
                        backgroundReady = presentation.Sample(25, updates) == PresentedStartup::Frame::Background;
                    }
                    check(backgroundReady, "sample unobstructed backdrop before the window appears");
                }
                LRESULT created{};
                unsigned styled{}, changed{}, missed{};
                bool unavailable{};
                if (backgroundReady) {
                    LARGE_INTEGER started{}, frequency{}, firstStyled{};
                    QueryPerformanceFrequency(&frequency);
                    QueryPerformanceCounter(&started);
                    std::thread launch([&] {
                        created = Send(targets[0], styler::SampleCreateStartupWindow, frameless,
                                       static_cast<LPARAM>(mode));
                    });
                    const auto deadline = GetTickCount64() + 500;
                    while (GetTickCount64() < deadline && !unavailable) {
                        UINT updates{};
                        LARGE_INTEGER presented{};
                        const auto frame = presentation.Sample(16, updates, &presented);
                        missed += updates > 1 ? updates - 1 : 0;
                        if (frame == PresentedStartup::Frame::Unavailable)
                            unavailable = true;
                        else if (frame == PresentedStartup::Frame::Styled || frame == PresentedStartup::Frame::Changed) {
                            styled += frame == PresentedStartup::Frame::Styled;
                            changed += frame == PresentedStartup::Frame::Changed;
                            if (frame == PresentedStartup::Frame::Styled && !firstStyled.QuadPart)
                                firstStyled = presented;
                        }
                    }
                    launch.join();
                    presentation.SaveChanged(output / (std::to_wstring(frameless) + L"-" +
                                                        std::to_wstring(static_cast<int>(mode))));
                    std::cout << "presented frames with configured caption=" << styled << ", without=" << changed
                              << ", coalesced updates=" << missed;
                    if (firstStyled.QuadPart && frequency.QuadPart)
                        std::cout << ", first styled presentation ms="
                                  << (firstStyled.QuadPart - started.QuadPart) * 1000.0 / frequency.QuadPart;
                    std::cout << std::endl;
                    check(styled && !changed && !unavailable,
                          "every sampled presentation from the first visible frame has the configured caption");
                    if (strictPresentation)
                        check(!missed, "desktop duplication captured each update during the startup interval");
                } else {
                    created = Send(targets[0], styler::SampleCreateStartupWindow, frameless, static_cast<LPARAM>(mode));
                }
                const auto window = created > 0 ? reinterpret_cast<HWND>(created) : nullptr;
                const bool visibleAfterStartup = window &&
                    (IsWindowVisible(window) || (verifyPresentation && Until([&] { return IsWindowVisible(window); })));
                check(visibleAfterStartup, "create a top-level window that is visible after startup preparation");
                if (!window)
                    continue;
                const auto firstShow = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SampleShowStateProperty));
                const auto firstPaint = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SamplePaintStateProperty));
                const char *modeName = "direct show after setting title";
                if (mode == styler::SampleStartupMode::ShowImmediately)
                    modeName = "direct show";
                else if (mode == styler::SampleStartupMode::VisibleAtCreation)
                    modeName = "WS_VISIBLE";
                else if (mode == styler::SampleStartupMode::SwitchFrameBeforeShow)
                    modeName = "change non-client frame type before first show";
                std::cout << "startup window geometry=" << (frameless ? "frameless" : "native caption")
                          << ", mode=" << modeName
                          << ", owned at first show=" << (firstShow == 2)
                          << ", owned at first visible paint=" << (firstPaint == 2) << std::endl;
                check(firstShow >= 2 && firstPaint >= 2, "observe the actual first show and visible paint");
                if (captionContract) {
                    verifyCaption(window, !frameless);
                    Send(window, WM_CLOSE);
                    continue;
                }
                if (requireFirstFrame)
                    check(firstShow == 2 && firstPaint == 2, "first show and visible paint use the configured frame");
                if (editor && !frameless) {
                    check(Until([&] { return GetPropW(window, styler::OwnerProperty) &&
                                 GetPropW(window, styler::AdapterProperty) == reinterpret_cast<HANDLE>(301); }),
                          "visible discovery attaches the supported editor after a missed show");
                } else if (requireFirstFrame || firstShow == 2) {
                    check(GetPropW(window, styler::OwnerProperty) != nullptr,
                          "first-show preparation keeps the window managed");
                    if (mode == styler::SampleStartupMode::SwitchFrameBeforeShow)
                        check(GetPropW(window, styler::AdapterProperty) == reinterpret_cast<HANDLE>(
                                  frameless ? styler::Adapter::Extended : styler::Adapter::Native),
                              "backend follows the final non-client geometry after a hidden type change");
                } else {
                    Pump(350);
                    check(!GetPropW(window, styler::OwnerProperty),
                          "automatic discovery leaves the missed first show unchanged");
                }
                Send(window, WM_CLOSE);
            }
        }
        if (verifyStartup) {
            const auto hiddenAttempts = Send(controller, testMessage, 23);
            std::cout << "asynchronous hidden-window attempts=" << hiddenAttempts << std::endl;
            // Registration alone must not suppress discovery for an HWND
            // without actual preparation. Test duplicates on a prepared HWND.
            const auto beforeRepeat = Send(controller, testMessage, 11);
            const auto repeatDeadline = GetTickCount64() + 250;
            const bool renamed = SetWindowTextW(targets[0], L"Universal prepared-window delivery check") != FALSE;
            Until([&] { return GetTickCount64() >= repeatDeadline; });
            check(renamed && GetPropW(targets[0], styler::OwnerProperty) &&
                      Send(controller, testMessage, 11) == beforeRepeat &&
                      Send(controller, testMessage, 23) == hiddenAttempts,
                  "name events on an actually prepared HWND do not cause duplicate injection");
        }
        if (backdrop)
            DestroyWindow(backdrop);
        if (backdropBrush)
            DeleteObject(backdropBrush);
        Send(controller, testMessage, 2);
        const wchar_t *pages[]{L"global.bmp", L"rules.bmp", L"windows.bmp", L"settings.bmp"};
        for (int page = 0; page < 4; ++page) {
            Send(controller, WM_COMMAND, 200 + page);
            Pump(80);
            check(SaveOwnedWindow(controller, output / pages[page]), "render navigation page for visual review");
        }
        Send(controller, WM_COMMAND, 200);
        auto theme = GetDlgItem(controller, 212);
        Send(theme, CB_SETCURSEL, 3);
        Send(controller, WM_COMMAND, MAKEWPARAM(212, CBN_SELCHANGE), reinterpret_cast<LPARAM>(theme));
        check(Until([&] {
                  BOOL dark{};
                  return SUCCEEDED(DwmGetWindowAttribute(targets[0], 20, &dark, sizeof(dark))) && dark;
              }),
              "global theme rule updates an already injected window");
        Send(controller, WM_COMMAND, 201);
        wchar_t cls[256]{};
        GetClassNameW(targets[0], cls, 256);
        Send(GetDlgItem(controller, 216), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(cls));
        Send(GetDlgItem(controller, 215), CB_SETCURSEL, 1);
        Send(controller, WM_COMMAND, 217);
        check(styler::settings::LoadRules(scope).size() == 2,
              "add window-class rule through the real UI and persist it");
        Send(GetDlgItem(controller, 211), BM_SETCHECK, BST_UNCHECKED);
        Send(controller, WM_COMMAND, 211);
        check(Until([&] { return !GetPropW(targets[0], styler::OwnerProperty); }),
              "disabled user rule restores matching window");
        if (captionContract)
            check(Until([&] { return CaptionReleased(targets[0]); }), "disabled rule releases input and border");
        if (verifyStartup) {
            const auto created = Send(targets[0], styler::SampleCreateStartupWindow, FALSE,
                                      static_cast<LPARAM>(styler::SampleStartupMode::ShowImmediately));
            const auto excluded = created > 0 ? reinterpret_cast<HWND>(created) : nullptr;
            check(excluded && IsWindowVisible(excluded) && !GetPropW(excluded, styler::OwnerProperty),
                  "disabled window-class rule excludes startup attaches");
            if (excluded)
                Send(excluded, WM_CLOSE);
        }
        const auto attemptsBeforeEnable = Send(controller, testMessage, 11);
        const auto ruleEnabled = GetDlgItem(controller, 211);
        Send(ruleEnabled, BM_SETCHECK, BST_CHECKED);
        const auto enableCommand = Send(controller, WM_COMMAND, 211);
        const bool reapplied = Until([&] { return GetPropW(targets[0], styler::OwnerProperty) != nullptr; });
        const auto attemptsAfterEnable = Send(controller, testMessage, 11);
        const auto enableState = Send(ruleEnabled, BM_GETCHECK);
        const auto enabledRules = styler::settings::LoadRules(scope);
        std::cout << "rule-enable; target=" << targets[0] << "; checkbox=" << enableState
                  << "; command=" << enableCommand << "; saved=" << (enabledRules.size() == 2 && enabledRules[1].inject)
                  << "; visible=" << IsWindowVisible(targets[0]) << "; iconic=" << IsIconic(targets[0])
                  << "; attempts-before=" << attemptsBeforeEnable << "; attempts-after=" << attemptsAfterEnable << '\n';
        if (attemptsBeforeEnable >= 0) {
            const auto firstRecentAttempt = std::max(attemptsBeforeEnable + 1, attemptsAfterEnable - 31);
            for (auto attempt = firstRecentAttempt; attempt <= attemptsAfterEnable; ++attempt) {
                if (Send(controller, testMessage, 40, attempt) == reinterpret_cast<LRESULT>(targets[0]))
                    std::cout << "  rule-enable attempt=" << attempt
                              << "; accepted=" << Send(controller, testMessage, 47, attempt)
                              << "; apply-called=" << Send(controller, testMessage, 50, attempt) << '\n';
            }
        }
        check(reapplied, "re-enabling user rule injects it again");
        if (captionContract)
            check(NativeCaptionRetired(targets[0]), "rule reactivation retires native input again");
        Send(controller, WM_COMMAND, 218);
        check(styler::settings::LoadRules(scope).size() == 1, "delete user rule through the real UI");
        HWND startupWindow{};
        if (verifyStartup) {
            const auto created = Send(targets[0], styler::SampleCreateStartupWindow, !captionContract,
                                      static_cast<LPARAM>(styler::SampleStartupMode::ShowImmediately));
            startupWindow = created > 0 ? reinterpret_cast<HWND>(created) : nullptr;
            check(startupWindow && GetPropW(startupWindow, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2),
                  "re-enabled rule attaches before first visible paint");
            BOOL dark{};
            check(startupWindow && SUCCEEDED(DwmGetWindowAttribute(startupWindow, 20, &dark, sizeof(dark))) && dark,
                  "startup attach applies the configured dark appearance");
        }
        Send(controller, WM_CLOSE);
        check(!IsWindowVisible(controller) && !ui.Done(), "closing UI keeps background controller running");
        check(TerminateProcess(ui.info.hProcess, 0) != FALSE, "simulate crash of only the fixture controller");
        check(Until([&] {
                  return !GetPropW(targets[0], styler::OwnerProperty) && !GetPropW(targets[1], styler::OwnerProperty);
              }),
              "kernel wait restores injected windows after controller crash");
        if (startupWindow) {
            check(Until([&] { return !GetPropW(startupWindow, styler::OwnerProperty); }),
                  "controller failure also restores synchronously attached windows");
            check(!GetPropW(startupWindow, styler::AttachTimingProperty) &&
                      !GetPropW(startupWindow, styler::SynchronousStartupProperty),
                  "restoration removes startup provenance with the ownership lease");
            if (captionContract)
                check(Until([&] {
                          return CaptionReleased(startupWindow) && CaptionReleased(targets[0]) &&
                                 CaptionReleased(targets[1]);
                      }), "controller loss releases both caption properties and all three leases");
            Send(startupWindow, WM_CLOSE);
        }
        BOOL restoredDark{};
        if (readableDark)
            check(SUCCEEDED(DwmGetWindowAttribute(targets[0], 20, &restoredDark, sizeof(restoredDark))) &&
                      restoredDark == originalDark,
                  "controller crash also restores the original DWM theme");
    }
    if (ui.info.hProcess && !ui.Done())
        TerminateProcess(ui.info.hProcess, 1);
    for (auto window : targets)
        Send(window, WM_CLOSE);
    check(Until([&] { return fixture.Done(); }), "owned fixtures exit cleanly");
    if (!fixture.Done())
        TerminateProcess(fixture.info.hProcess, 1);
    check(RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str()) == ERROR_SUCCESS,
          "remove only fixture-created rules");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
