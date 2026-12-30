#include "session.h"
#include "startup-window-role.h"
#include <array>
#include <iostream>
#include <string>
namespace {
constexpr DWORD Surface = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
constexpr wchar_t Marker[] = L"WindowChanger.EligibilityFixture";
constexpr wchar_t MessageTitle[] = L"Message-only capability fixture";
int Fixture() {
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"WindowChanger.Eligibility";
    if (!RegisterClassW(&cls))
        return 2;
    const auto messageOnly = CreateWindowExW(0, cls.lpszClassName, MessageTitle, WS_OVERLAPPEDWINDOW, 0, 0, 300, 180,
                                             HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    if (!messageOnly)
        return 5;
    std::array<HWND, 9> windows{};
    const DWORD extensions[]{Surface,
                             Surface & ~WS_EX_TRANSPARENT,
                             Surface,
                             Surface | WS_EX_APPWINDOW,
                             WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
                             WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                             WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_APPWINDOW,
                             0,
                             WS_EX_LAYERED};
    for (unsigned i = 0; i < windows.size(); ++i) {
        const DWORD style = i == 2 ? WS_OVERLAPPEDWINDOW : WS_POPUP;
        windows[i] = CreateWindowExW(extensions[i], cls.lpszClassName, L"Capability fixture", style, 40 + int(i) * 20,
                                     40, 300, 180, nullptr, nullptr, cls.hInstance, nullptr);
        if (!windows[i] || !SetPropW(windows[i], Marker, reinterpret_cast<HANDLE>(UINT_PTR(i + 1))))
            return 3;
        if (i != 8 && (extensions[i] & WS_EX_LAYERED) && !SetLayeredWindowAttributes(windows[i], 0, 200, LWA_ALPHA))
            return 4;
        ShowWindow(windows[i], SW_SHOWNOACTIVATE);
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DestroyWindow(messageOnly);
    for (auto window : windows)
        DestroyWindow(window);
    return 0;
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--fixture")
        return Fixture();
    if (argc != 1)
        return 2;
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *text) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << text << std::endl;
        return ok;
    };
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"WindowChanger.Eligibility." + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!check(desktop && SetThreadDesktop(desktop), "isolate owned eligibility fixtures"))
        return 1;
    WNDCLASSW wpf{};
    wpf.hInstance = GetModuleHandleW(nullptr);
    wpf.lpfnWndProc = DefWindowProcW;
    wpf.lpszClassName = L"HwndWrapper[Fixture;;Layout]";
    if (!RegisterClassW(&wpf))
        return 1;
    const auto dialog = CreateWindowExW(WS_EX_LAYERED, wpf.lpszClassName, L"Dialog", WS_POPUP, CW_USEDEFAULT,
                                        CW_USEDEFAULT, 300, 180, nullptr, nullptr, wpf.hInstance, nullptr);
    check(dialog && styler::IsLayeredWpfLayout(dialog, WS_POPUP, WS_EX_LAYERED),
          "allow WPF to validate a layered dialog title");
    for (auto extra : {WS_EX_TOOLWINDOW, WS_EX_NOACTIVATE, WS_EX_TRANSPARENT})
        check(!styler::IsLayeredWpfLayout(dialog, WS_POPUP, WS_EX_LAYERED | extra),
              "exclude WPF auxiliary and click-through surfaces");
    check(!styler::IsLayeredWpfLayout(dialog, WS_CHILD, WS_EX_LAYERED) &&
              !styler::IsLayeredWpfLayout(GetDesktopWindow(), WS_POPUP, WS_EX_LAYERED),
          "exclude child handles and unrelated per-pixel classes");
    DestroyWindow(dialog);
    UnregisterClassW(wpf.lpszClassName, wpf.hInstance);
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    auto command = L"\"" + std::wstring(path) + L"\" --fixture";
    STARTUPINFOW startup{sizeof(startup)};
    startup.lpDesktop = const_cast<wchar_t *>(name.c_str());
    PROCESS_INFORMATION child{};
    if (!check(CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child) !=
                   FALSE,
               "create same-token capability fixtures"))
        return 1;
    struct Query {
        DWORD pid{};
        std::array<HWND, 9> windows{};
    } query{child.dwProcessId};
    for (unsigned spin = 0; spin < 200; ++spin) {
        EnumWindows(
            [](HWND w, LPARAM lp) -> BOOL {
                auto &q = *reinterpret_cast<Query *>(lp);
                DWORD pid{};
                GetWindowThreadProcessId(w, &pid);
                const auto index = reinterpret_cast<UINT_PTR>(GetPropW(w, Marker));
                if (pid == q.pid && index > 0 && index <= q.windows.size() && IsWindowVisible(w))
                    q.windows[index - 1] = w;
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&query));
        bool all = true;
        for (auto window : query.windows)
            all = all && window;
        if (all)
            break;
        Sleep(10);
    }
    const char *descriptions[]{"skip nonactivating transparent utility without window controls",
                               "keep ordinary frameless layered window eligible",
                               "keep caption-bearing noactivate window eligible",
                               "keep explicit app window eligible",
                               "skip a nonactivating no-redirection surface without management controls",
                               "skip a nonactivating topmost surface without management controls",
                               "keep an explicit nonactivating topmost application window eligible",
                               "keep an activating plain frameless window eligible",
                               "decline an unclaimed per-pixel popup without the registered title runtime"};
    for (unsigned i = 0; i < query.windows.size(); ++i) {
        const auto w = query.windows[i];
        const auto beforeStyle = GetWindowLongPtrW(w, GWL_STYLE), beforeEx = GetWindowLongPtrW(w, GWL_EXSTYLE);
        RECT before{}, after{};
        GetWindowRect(w, &before);
        const auto candidate = styler::Inspect(w, true, true);
        GetWindowRect(w, &after);
        std::wcout << L"case=" << i << L"; supported=" << candidate.supported << L"; reason=" << candidate.reason
                   << std::endl;
        check(w && candidate.supported == (i != 0 && i != 4 && i != 5 && i != 8), descriptions[i]);
        check(w && beforeStyle == GetWindowLongPtrW(w, GWL_STYLE) && beforeEx == GetWindowLongPtrW(w, GWL_EXSTYLE) &&
                  EqualRect(&before, &after) && !GetPropW(w, styler::OwnerProperty),
              "eligibility query preserves window and ownership");
    }
    const auto messageOnly = FindWindowExW(HWND_MESSAGE, nullptr, L"WindowChanger.Eligibility", MessageTitle);
    check(messageOnly && GetAncestor(messageOnly, GA_ROOT) == messageOnly &&
              !styler::IsDesktopTopLevelWindow(messageOnly) &&
              !styler::Inspect(messageOnly, true, true, styler::AttachTiming::BeforeShow).supported,
          "message-only windows cannot be prepared as desktop titles");
    PostThreadMessageW(child.dwThreadId, WM_QUIT, 0, 0);
    const bool clean = WaitForSingleObject(child.hProcess, 5000) == WAIT_OBJECT_0;
    DWORD code{};
    GetExitCodeProcess(child.hProcess, &code);
    check(clean && code == 0, "owned fixture exits normally");
    if (!clean) {
        TerminateProcess(child.hProcess, 99);
        WaitForSingleObject(child.hProcess, 2000);
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
