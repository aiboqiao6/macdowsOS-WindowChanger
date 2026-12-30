// Direct bridge integration with the real universal implementation on owned HWNDs.
// Message and geometry checks are independent of compositor frame verification.
#include "startup-bridge/api.h"
#include "startup-hook.h"
#include "protocol.h"
#include "original-title-layout.h"
#include "window-rules.h"
#include <dwmapi.h>
#include <array>
#include <filesystem>
#include <iostream>
#include <new>

namespace {
constexpr wchar_t CloseProbe[] = L"WindowChanger.BridgeFixture.CloseProbe";
LRESULT CALLBACK Target(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lp);
        SetPropW(window, L"WindowChanger.BridgeFixture.Frameless", create->lpCreateParams);
    }
    if (message == WM_NCCALCSIZE && GetPropW(window, L"WindowChanger.BridgeFixture.Frameless"))
        return 0;
    if (message == WM_CLOSE && GetPropW(window, CloseProbe)) {
        SetPropW(window, CloseProbe, reinterpret_cast<HANDLE>(2));
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

void Pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}
struct Section {
    HANDLE handle{};
    void *view{};
    bool Create(const std::wstring &name, DWORD size) {
        handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name.c_str());
        if (!handle || GetLastError() == ERROR_ALREADY_EXISTS)
            return false;
        view = MapViewOfFile(handle, FILE_MAP_WRITE, 0, 0, size);
        return view != nullptr;
    }
    ~Section() {
        if (view)
            UnmapViewOfFile(view);
        if (handle)
            CloseHandle(handle);
    }
};
} // namespace
int wmain(int argc, wchar_t **argv) {
    const bool nonactivating = argc == 4 && !wcscmp(argv[3], L"--nonactivating");
    if (argc != 3 && !nonactivating)
        return 2;
    unsigned checks{}, failures{};
    auto check = [&](bool ok, const char *message) {
        ++checks;
        failures += !ok;
        std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
        return ok;
    };
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto originalDesktop = GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop{};
    if (nonactivating) {
        const auto name =
            std::wstring(styler::StartupTestDesktopPrefix) + L"nonactivating-" + std::to_wstring(GetCurrentProcessId());
        desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (!check(desktop && SetThreadDesktop(desktop), "enter a private test desktop"))
            return 1;
    }
    auto module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto dispatch = module ? reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsStartupBridge")) : nullptr;
    if (!dispatch && module)
        dispatch = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsStartupBridge@28"));
    if (!check(dispatch != nullptr, "load stable bridge entry point"))
        return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW hostClass{}, targetClass{};
    hostClass.hInstance = targetClass.hInstance = instance;
    hostClass.lpfnWndProc = DefWindowProcW;
    targetClass.lpfnWndProc = Target;
    hostClass.lpszClassName = styler::HostClass;
    targetClass.lpszClassName = L"WindowChanger.BridgeStyle.HiddenFixture";
    RegisterClassW(&hostClass);
    RegisterClassW(&targetClass);
    auto owner = CreateWindowExW(0, styler::HostClass, L"Owned bridge controller", 0, 0, 0, 0, 0, nullptr, nullptr,
                                 instance, nullptr);
    const auto hook = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId()) + 0x40000);
    Section bridgeSection, implementationSection;
    if (!check(owner &&
                   bridgeSection.Create(styler::startup_bridge::PolicyName(hook),
                                        sizeof(styler::startup_bridge::Policy)) &&
                   implementationSection.Create(styler::StartupPolicyName(hook), sizeof(styler::StartupPolicy)),
               "create owned controller and both isolated policy mappings"))
        return 1;
    auto *bridge = new (bridgeSection.view) styler::startup_bridge::Policy;
    bridge->owner = owner;
    bridge->targetPid = GetCurrentProcessId();
    const auto path = std::filesystem::absolute(argv[2]).wstring();
    if (path.size() >= std::size(bridge->implementation))
        return 2;
    std::copy_n(path.c_str(), path.size() + 1, bridge->implementation);
    auto *policy = new (implementationSection.view) styler::StartupPolicy{};
    policy->owner = owner;
    policy->targetPid = GetCurrentProcessId();
    auto rules = [&](bool inject) {
        std::vector<styler::settings::WindowRule> list(1);
        list[0].inject = inject;
        const auto encoded = styler::settings::EncodeRules(list);
        policy->ruleLength = static_cast<DWORD>(encoded.size());
        std::copy_n(encoded.c_str(), encoded.size() + 1, policy->rules);
    };
    SetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE), hook);
    SetPropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE), hook);
    auto invoke = [&](HWND window, DWORD event) {
        dispatch(hook, event, window, OBJID_WINDOW, CHILDID_SELF, GetCurrentThreadId(), GetTickCount());
    };
    if (nonactivating) {
        rules(true);
        auto utility = CreateWindowExW(WS_EX_NOACTIVATE, targetClass.lpszClassName, L"Owned auxiliary popup", WS_POPUP,
                                       0, 0, 300, 160, nullptr, nullptr, instance, nullptr);
        invoke(utility, EVENT_OBJECT_CREATE);
        check(utility && !GetPropW(utility, styler::OwnerProperty), "bare nonactivating popup is ineligible");
        if (utility)
            DestroyWindow(utility);

        SetWindowPos(owner, nullptr, 10, 10, 220, 120, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(owner, SW_SHOW);
        SetActiveWindow(owner);
        check(GetActiveWindow() == owner, "establish an independent active window");
    }
    for (const bool frameless : {false, true}) {
        if (nonactivating && frameless)
            continue;
        std::cout << "window-type=" << (frameless ? "client-drawn" : "native-caption") << std::endl;
        const DWORD extended = nonactivating ? WS_EX_NOACTIVATE : 0;
        auto window = CreateWindowExW(
            extended, targetClass.lpszClassName, L"Owned hidden style fixture",
            frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX : WS_OVERLAPPEDWINDOW,
            nonactivating ? 80 : 0, nonactivating ? 80 : 0, 600, 360, nullptr, nullptr, instance,
            reinterpret_cast<void *>(static_cast<UINT_PTR>(frameless)));
        if (!check(window != nullptr, "create a hidden window before publishing its attach event"))
            continue;
        RECT original{}, originalClient{};
        GetWindowRect(window, &original);
        styler::GetScreenClientRect(window, originalClient);
        const auto originalStyle = GetWindowLongPtrW(window, GWL_STYLE);
        const auto originalExtended = GetWindowLongPtrW(window, GWL_EXSTYLE);
        const auto originalFocus = GetFocus();
        RECT regionBounds{};
        const int originalRegion = nonactivating ? GetWindowRgnBox(window, &regionBounds) : 0;
        BOOL hiddenRendering{};
        const auto hiddenRenderingResult =
            nonactivating
                ? DwmGetWindowAttribute(window, DWMWA_NCRENDERING_ENABLED, &hiddenRendering, sizeof(hiddenRendering))
                : S_FALSE;
        rules(false);
        invoke(window, EVENT_OBJECT_CREATE);
        check(!GetPropW(window, styler::OwnerProperty), "disabled generic rule prevents bridge attachment");
        rules(true);
        invoke(window, nonactivating ? EVENT_OBJECT_CREATE : EVENT_OBJECT_NAMECHANGE);
        const bool attached = GetPropW(window, styler::OwnerProperty) == owner;
        check(attached, "bridge routes to the real universal style implementation");
        check(GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                  GetPropW(window, styler::SynchronousStartupProperty) == owner,
              "the real implementation records hidden synchronous provenance");
        check(GetPropW(window, styler::AdapterProperty) ==
                  reinterpret_cast<HANDLE>(frameless ? styler::Adapter::Extended : styler::Adapter::Native),
              "backend selection follows actual HWND non-client geometry");
        check(!IsWindowVisible(window) && !GetPropW(window, styler::startup_bridge::ErrorProperty),
              "bridge dispatch preserves hidden state without loading errors");
        constexpr std::array<LRESULT, 3> roles{HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
        HWND unstyled{};
        LONG probeRow{};
        if (attached && nonactivating) {
            auto metric = [&](styler::Metric value, LPARAM button = 0) {
                return SendMessageW(window, styler::DiagnosticMessage(), static_cast<WPARAM>(value), button);
            };
            const auto preparedRegion = GetWindowRgnBox(window, &regionBounds);
            ShowWindow(window, SW_SHOWNOACTIVATE);
            const auto shownRegion = GetWindowRgnBox(window, &regionBounds);
            UpdateWindow(window);
            Pump();
            std::cout << "region initial=" << originalRegion << " prepared=" << preparedRegion
                      << " first-show=" << shownRegion << " first-paint=" << GetWindowRgnBox(window, &regionBounds)
                      << '\n';
            auto buttonPoint = [&](int index) {
                return MAKELPARAM(metric(styler::Metric::ButtonCenterX, index),
                                  metric(styler::Metric::ButtonCenterY, index));
            };
            auto preservesActivationStyle = [&] { return GetWindowLongPtrW(window, GWL_EXSTYLE) == originalExtended; };
            RECT client{};
            styler::GetScreenClientRect(window, client);
            check(IsWindowVisible(window) && metric(styler::Metric::CaptionPaints) > 0 &&
                      EqualRect(&client, &originalClient) && preservesActivationStyle() && GetActiveWindow() == owner &&
                      GetFocus() == originalFocus,
                  "first show draws within the original caption and keeps the active window and focus");
            const auto dpi = GetDpiForWindow(window);
            const RECT slot{originalClient.left, original.top, original.right, originalClient.top};
            for (int i = 0; i < static_cast<int>(roles.size()); ++i) {
                const auto bounds = styler::chrome::CaptionButtonBounds(slot, dpi, i);
                const auto point = buttonPoint(i);
                check(GET_X_LPARAM(point) == (bounds.left + bounds.right) / 2 && GET_Y_LPARAM(point) >= original.top &&
                          GET_Y_LPARAM(point) < originalClient.top &&
                          SendMessageW(window, WM_NCHITTEST, 0, point) == roles[i],
                      "replacement occupies its physical left slot and exposes its expected hit");
            }

            constexpr std::array<WPARAM, 3> commands{SC_MAXIMIZE, SC_RESTORE, SC_MINIMIZE};
            std::array<bool, commands.size()> nativeActivates{};
            unstyled = CreateWindowExW(extended, targetClass.lpszClassName, L"Original caption", WS_OVERLAPPEDWINDOW,
                                       80, 80, 600, 360, nullptr, nullptr, instance, nullptr);
            if (check(unstyled != nullptr, "create a native baseline for the original hits and commands")) {
                ShowWindow(unstyled, SW_SHOWNOACTIVATE);
                UpdateWindow(unstyled);
                Pump();
                probeRow = originalClient.top - styler::CaptionHeight(originalExtended, dpi) / 2;
                std::array<bool, roles.size()> found{};
                bool suppressed = true;
                for (LONG x = originalClient.left; x < originalClient.right; ++x) {
                    const auto point = MAKELPARAM(x, probeRow);
                    const auto role = std::ranges::find(roles, SendMessageW(unstyled, WM_NCHITTEST, 0, point));
                    if (role == roles.end())
                        continue;
                    found[static_cast<size_t>(role - roles.begin())] = true;
                    const auto hit = SendMessageW(window, WM_NCHITTEST, 0, point);
                    suppressed = suppressed && std::ranges::find(roles, hit) == roles.end();
                }
                check(std::ranges::all_of(found, [](bool present) { return present; }),
                      "locate all working original caption buttons on the baseline");
                check(suppressed, "suppress all original caption command hits across the measured row");
                for (size_t i = 0; i < commands.size(); ++i) {
                    SetActiveWindow(owner);
                    SendMessageW(unstyled, WM_SYSCOMMAND, commands[i], 0);
                    nativeActivates[i] = GetActiveWindow() == unstyled;
                }
                check(IsIconic(unstyled), "native baseline processes the state commands");
                SetActiveWindow(owner);
                ShowWindow(unstyled, SW_SHOWNOACTIVATE);
                UpdateWindow(unstyled);
                Pump();
            }
            auto press = [&](int index) {
                const auto point = buttonPoint(index);
                if (SendMessageW(window, WM_NCHITTEST, 0, point) != roles[index])
                    return false;
                SendMessageW(window, WM_NCLBUTTONDOWN, roles[index], point);
                SendMessageW(window, WM_NCLBUTTONUP, roles[index], point);
                Pump();
                return true;
            };
            auto matchesActivation = [&](size_t command) {
                return GetActiveWindow() == (nativeActivates[command] ? window : owner) && preservesActivationStyle();
            };
            check(press(2) && IsZoomed(window) && matchesActivation(0),
                  "green maximizes with the same activation behavior as the native command");
            SetActiveWindow(owner);
            check(press(2) && !IsZoomed(window) && matchesActivation(1),
                  "green restores with the same activation behavior as the native command");
            SetActiveWindow(owner);
            check(press(1) && IsIconic(window) && matchesActivation(2),
                  "yellow minimizes with the same activation behavior as the native command");
            SetActiveWindow(owner);
            ShowWindow(window, SW_SHOWNOACTIVATE);
            UpdateWindow(window);
            Pump();
            SetPropW(window, CloseProbe, reinterpret_cast<HANDLE>(1));
            check(press(0) && GetPropW(window, CloseProbe) == reinterpret_cast<HANDLE>(2) &&
                      preservesActivationStyle() && GetActiveWindow() == owner && GetFocus() == originalFocus,
                  "red reaches the original close handler after reopening");
            RemovePropW(window, CloseProbe);
        }
        if (attached) {
            check(SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                      styler::Acknowledged,
                  "explicit detach is acknowledged by the real implementation");
            RECT restored{};
            GetWindowRect(window, &restored);
            check(!GetPropW(window, styler::OwnerProperty) && !GetPropW(window, styler::AttachTimingProperty) &&
                      !GetPropW(window, styler::SynchronousStartupProperty) && EqualRect(&original, &restored),
                  "detach restores geometry and removes all ownership provenance");
            DWORD cloaked{};
            check(SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && !cloaked,
                  "detach leaves no preparation cloak");
            if (nonactivating) {
                RECT client{};
                const auto restoredStyle = GetWindowLongPtrW(window, GWL_STYLE) & ~WS_VISIBLE;
                check(restoredStyle == originalStyle && GetWindowLongPtrW(window, GWL_EXSTYLE) == originalExtended &&
                          styler::GetScreenClientRect(window, client) && EqualRect(&originalClient, &client),
                      "detach restores the original client layout and style flags");
                Pump();
                DwmFlush();
                BOOL baselineRendering{}, restoredRendering{};
                const auto baselineResult = DwmGetWindowAttribute(unstyled, DWMWA_NCRENDERING_ENABLED,
                                                                  &baselineRendering, sizeof(baselineRendering));
                const auto restoredResult = DwmGetWindowAttribute(window, DWMWA_NCRENDERING_ENABLED, &restoredRendering,
                                                                  sizeof(restoredRendering));
                std::cout << "rendering: hidden=" << hiddenRendering << "/" << std::hex << hiddenRenderingResult
                          << " baseline=" << baselineRendering << "/" << baselineResult
                          << " restored=" << restoredRendering << "/" << restoredResult << std::dec << '\n';
                check(SUCCEEDED(baselineResult) && SUCCEEDED(restoredResult) && baselineRendering == restoredRendering,
                      "detach recovers the baseline DWM rendering state");
                check(GetWindowRgnBox(window, &regionBounds) == originalRegion &&
                          GetWindowRgnBox(unstyled, &regionBounds) == originalRegion,
                      "detach restores the native absence of a clip region");
                std::array<unsigned, roles.size()> originalWidths{}, restoredWidths{};
                for (LONG x = originalClient.left; x < originalClient.right; ++x) {
                    const auto point = MAKELPARAM(x, probeRow);
                    const auto expected = SendMessageW(unstyled, WM_NCHITTEST, 0, point);
                    const auto role = std::ranges::find(roles, expected);
                    if (role == roles.end())
                        continue;
                    const auto index = static_cast<size_t>(role - roles.begin());
                    ++originalWidths[index];
                    if (SendMessageW(window, WM_NCHITTEST, 0, point) == expected)
                        ++restoredWidths[index];
                }
                for (size_t i = 0; i < roles.size(); ++i) {
                    std::cout << "role=" << roles[i] << " original-width=" << originalWidths[i]
                              << " restored-width-at-original-positions=" << restoredWidths[i] << '\n';
                    check(originalWidths[i] && originalWidths[i] == restoredWidths[i],
                          "restored caption has the original native hit region");
                }
            }
        }
        if (unstyled)
            DestroyWindow(unstyled);
        DestroyWindow(window);
    }
    RemovePropW(owner, styler::StartupHookProperty(EVENT_OBJECT_CREATE));
    RemovePropW(owner, styler::StartupHookProperty(EVENT_OBJECT_NAMECHANGE));
    DestroyWindow(owner);
    FreeLibrary(module);
    if (nonactivating) {
        Pump();
        check(SetThreadDesktop(originalDesktop) && CloseDesktop(desktop), "release the private test desktop");
    }
    std::cout << "checks=" << checks << "; failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
