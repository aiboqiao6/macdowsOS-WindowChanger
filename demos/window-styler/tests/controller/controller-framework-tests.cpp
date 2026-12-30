#include "../../controller-settings.h"
#include "../../host-client.h"
#include "../../research/framework-probe/research-placement.h"
#include <filesystem>
#include <iostream>
#include <functional>
#include <objbase.h>

namespace {
void Pump(DWORD ms) {
    auto end = GetTickCount64() + ms;
    do {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(15);
    } while (GetTickCount64() < end);
}
bool Until(const std::function<bool()> &fn) {
    auto end = GetTickCount64() + 10000;
    do {
        if (fn())
            return true;
        Pump(50);
    } while (GetTickCount64() < end);
    return fn();
}
LRESULT Send(HWND w, UINT m, WPARAM wp = 0, LPARAM lp = 0) {
    DWORD_PTR r{};
    return SendMessageTimeoutW(w, m, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 3000, &r) ? static_cast<LRESULT>(r) : -1;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc != 3)
        return ERROR_INVALID_PARAMETER;
    auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t *end{};
    auto target = reinterpret_cast<HWND>(static_cast<UINT_PTR>(wcstoull(argv[2], &end, 0)));
    wchar_t type[128]{};
    GetClassNameW(target, type, 128);
    const auto web = !wcscmp(type, L"Tauri Window") ? FindWindowExW(target, nullptr, L"WRY_WEBVIEW", nullptr) : nullptr;
    const bool tauri = web && IsWindowEnabled(target) && IsWindowVisible(target) &&
        GetWindowThreadProcessId(web, nullptr) == GetWindowThreadProcessId(target, nullptr);
    bool tx = !wcscmp(type, L"TXGuiFoundation"), mfc = !wcsncmp(type, L"Afx", 3), office{};
    EnumChildWindows(
        target,
        [](HWND window, LPARAM data) -> BOOL {
            wchar_t name[128]{};
            GetClassNameW(window, name, 128);
            if (!wcscmp(name, L"NetUIHWND"))
                *reinterpret_cast<bool *>(data) = true;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&office));
    // This verifier's supported families match actual framework window classes;
    // it never selects by application title, process name or executable path.
    if (!end || *end || !IsWindow(target) || (!tx && !mfc && !office && !tauri) || GetPropW(target, styler::OwnerProperty))
        return ERROR_NOT_SUPPORTED;
    ResearchPlacement placement;
    if (!placement.Capture(target))
        return GetLastError();
    // Keep an existing Tauri session in the background. Its controller
    // must defer a minimized HWND until the normal restore event.
    if (tauri) {
        placement.foreground = nullptr;
    } else {
        ShowWindow(target, SW_RESTORE);
        SetForegroundWindow(target);
        Pump(350);
    }
    const auto originalMenu = GetMenu(target);
    RECT outer{}, client{};
    GetWindowRect(target, &outer);
    GetClientRect(target, &client);
    auto style = GetWindowLongPtrW(target, GWL_STYLE), exStyle = GetWindowLongPtrW(target, GWL_EXSTYLE);
    DWORD pid{};
    GetWindowThreadProcessId(target, &pid);
    styler::settings::Scope scope{L"framework-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(GetTickCount64())};
    auto exe = (std::filesystem::absolute(argv[1]) / (tauri ? L"ControllerTestHost.exe" : L"WindowStyler.exe")).wstring();
    auto command =
        L"\"" + exe + L"\" --background --test-mode " + scope.testId + L" --scope-pid " + std::to_wstring(pid);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *name) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
        return ok;
    };
    bool started = check(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                                        &startup, &process) != FALSE,
                         tauri ? "start asInvoker controller scoped to the selected Tauri PID" :
                         "start actual packaged controller scoped to the selected framework PID");
    HWND controller{};
    if (started) {
        check(Until([&] {
                  struct Find {
                      DWORD pid;
                      HWND window{};
                  } find{process.dwProcessId};
                  EnumWindows(
                      [](HWND w, LPARAM p) -> BOOL {
                          auto &f = *reinterpret_cast<Find *>(p);
                          DWORD pid{};
                          GetWindowThreadProcessId(w, &pid);
                          if (pid == f.pid && GetPropW(w, L"Macdows.WindowChanger.Primary.v3")) {
                              f.window = w;
                              return FALSE;
                          }
                          return TRUE;
                      },
                      reinterpret_cast<LPARAM>(&find));
                  controller = find.window;
                  return controller != nullptr;
              }),
              "background controller is running with a real tray instance");
        const auto test = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
        const bool scoped = controller && Send(controller, test, 14) == pid;
        if (tauri && placement.iconic && check(scoped, "controller limited to the requested PID")) {
            Pump(250);
            DWORD current{};
            if (check(GetWindowThreadProcessId(target, &current) && current == pid && IsIconic(target) &&
                      !GetPropW(target, styler::OwnerProperty), "deferred while minimized")) {
                ShowWindowAsync(target, SW_SHOWNOACTIVATE);
            }
        }
        bool owned = check(scoped && Until([&] {
                               auto owner = reinterpret_cast<HWND>(GetPropW(target, styler::OwnerProperty));
                               return owner && GetPropW(owner, styler::HostParentProperty) == controller;
                           }),
                           "automatic management claims the real framework through its own architecture helper");
        if (owned) {
            check(!IsWindowVisible(controller), "real framework automatic capture needs no visible controller overlay");
            // The retired paint leases could pass a color check with no title layout at all.
            // Require a live framework row and suppression of both original control states.
            auto metric = [target](styler::Metric id) {
                return Send(target, styler::DiagnosticMessage(), static_cast<WPARAM>(id));
            };
            if (tauri) {
                auto menu = GetMenu(target);
                MENUBARINFO bar{sizeof(bar)};
                RECT red{};
                const bool rtl = (exStyle & WS_EX_LAYOUTRTL) != 0;
                const int first = rtl ? 3 : 0;
                const bool measured = menu && GetMenuBarInfo(target, OBJID_MENU, 0, &bar) &&
                    GetMenuItemRect(target, menu, first, &red);
                std::cout << "adapter=" << reinterpret_cast<UINT_PTR>(GetPropW(target, styler::AdapterProperty))
                          << " pending=" << styler::IsOriginalTitlePending(target)
                          << " visible=" << metric(styler::Metric::InlineOriginalButtonsVisible)
                          << " enabled=" << metric(styler::Metric::InlineOriginalButtonsEnabled)
                          << " menu=" << GetMenuItemCount(menu) << " measured=" << measured
                          << " leftDelta=" << red.left - bar.rcBar.left << std::endl;
                check(!IsIconic(target) && GetForegroundWindow()!=target && GetParent(web)==target,
                      "background restore preserves the existing WebView");
                check(measured && bar.hMenu == menu && red.right > red.left && red.left == bar.rcBar.left &&
                      GetMenuItemID(menu, first)==0xefa0 && GetMenuItemID(menu, rtl ? 2 : 1)==0xefa1 &&
                      GetMenuItemID(menu, rtl ? 1 : 2)==0xefa2 && GetMenuItemID(menu, rtl ? 0 : 3)==0xefa3,
                      "native title begins with the three commands at the physical left");
            }
            check(GetPropW(target, styler::AdapterProperty) && GetPropW(target, styler::InlineProperty) &&
                  !styler::IsOriginalTitlePending(target) && metric(styler::Metric::InlineWidth) > 0 &&
                  metric(styler::Metric::InlineHeight) > 0 &&
                  metric(styler::Metric::InlineOriginalButtonsVisible) == 0 &&
                  metric(styler::Metric::InlineOriginalButtonsEnabled) == 0,
                  "registered adapter mounted the original row and retired its old controls");
            Send(controller, WM_COMMAND, 105);
            check(Until([&] { return !GetPropW(target, styler::OwnerProperty); }),
                  "restore-all from actual controller releases the real framework");
            Pump(tauri ? 150 : 1100);
            check(!GetPropW(target, styler::OwnerProperty),
                  "paused automatic mode does not immediately reclaim the real framework");
        }
        if (controller)
            Send(controller, RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3"), 9);
        if (!Until([&] { return WaitForSingleObject(process.hProcess, 0) == WAIT_OBJECT_0; })) {
            TerminateProcess(process.hProcess, 0x54455354);
            WaitForSingleObject(process.hProcess, 3000);
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    if (tauri) {
        check(GetParent(web)==target && GetMenu(target)==originalMenu &&
              !GetPropW(target, styler::InlineProperty) && !styler::IsOriginalTitlePending(target),
              "original WebView and native menu restored");
        check(placement.Finish(), "return to previous placement without activation");
    }
    RECT nowOuter{}, nowClient{};
    GetWindowRect(target, &nowOuter);
    GetClientRect(target, &nowClient);
    check(IsWindow(target) && EqualRect(&outer, &nowOuter) && EqualRect(&client, &nowClient) &&
              GetWindowLongPtrW(target, GWL_STYLE) == style && GetWindowLongPtrW(target, GWL_EXSTYLE) == exStyle &&
              !GetPropW(target, styler::OwnerProperty),
          "original framework HWND geometry style and ownership are restored");
    if (!tauri) check(placement.Finish(), "restore the user's current minimized or normal placement after verification");
    check(SUCCEEDED(styler::settings::RemoveTestSettings(scope)), "remove only the verifier's isolated preferences");
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    if (SUCCEEDED(com))
        CoUninitialize();
    return failures ? 1 : 0;
}
