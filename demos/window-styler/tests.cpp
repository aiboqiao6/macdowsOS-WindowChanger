#include "session.h"
#include "controller-settings.h"
#include "host-client.h"
#include "inline.h"
#include "framework.h"
#include <windowsx.h>
#include <algorithm>
#include <functional>
#include <iostream>
#include "module-snapshot.h"

namespace {
int failures{};
void Check(bool condition, const char *description) {
    std::cout << (condition ? "PASS " : "FAIL ") << description << std::endl;
    if (!condition)
        ++failures;
}
bool Until(const std::function<bool()> &condition, DWORD timeout = 4000) {
    ULONGLONG deadline = GetTickCount64() + timeout;
    do {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (condition())
            return true;
        Sleep(15);
    } while (GetTickCount64() < deadline);
    return condition();
}
bool Settled(HWND window, const std::function<bool()> &condition) {
    RECT previous{};
    ULONGLONG stableSince{};
    return Until([&] {
        RECT current{};
        GetWindowRect(window, &current);
        bool ready = condition() && !GetPropW(window, L"Macdows.Sample.CommandDepth");
        if (!ready || !EqualRect(&current, &previous))
            stableSince = GetTickCount64();
        previous = current;
        return ready && GetTickCount64() - stableSince >= 200;
    });
}
struct Child {
    PROCESS_INFORMATION process{};
    Child(const std::wstring &path, const std::wstring &arguments) {
        std::wstring command = L"\"" + path + L"\" " + arguments;
        STARTUPINFOW startup{sizeof(startup)};
        if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                           &startup, &process))
            CloseHandle(process.hThread);
    }
    ~Child() {
        if (process.hProcess) {
            if (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT)
                TerminateProcess(process.hProcess, 99);
            CloseHandle(process.hProcess);
        }
    }
};
HWND Controller() {
    WNDCLASSW cls{};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = styler::ControllerClass;
    RegisterClassW(&cls);
    return CreateWindowExW(0, cls.lpszClassName, L"Styler test controller", WS_OVERLAPPEDWINDOW, 0, 0, 320, 200,
                           nullptr, nullptr, cls.hInstance, nullptr);
}
std::vector<HWND> Windows(DWORD pid) {
    struct Search {
        DWORD pid;
        std::vector<HWND> windows;
    } search{pid, {}};
    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto *search = reinterpret_cast<Search *>(param);
            DWORD windowPid{};
            GetWindowThreadProcessId(window, &windowPid);
            if (windowPid == search->pid && GetPropW(window, styler::SampleProperty) && IsWindowVisible(window))
                search->windows.push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.windows;
}
bool Send(HWND window, UINT message, WPARAM wParam = 0, LPARAM lParam = 0, DWORD_PTR *result = nullptr) {
    DWORD_PTR ignored{};
    return SendMessageTimeoutW(window, message, wParam, lParam, SMTO_ABORTIFHUNG, 2000, result ? result : &ignored) !=
           0;
}
bool HasCurrentHook(HWND window) {
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    // Qt may still be loading modules when the first frame completes.
    HANDLE snapshot = styler::CaptureModuleSnapshot(pid, GetTickCount64() + 50);
    if (snapshot == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        std::cout << "Module snapshot failed, error=" << error << std::endl;
        return false;
    }
    MODULEENTRY32W entry{sizeof(entry)};
    bool found = false;
    if (Module32FirstW(snapshot, &entry)) {
        do {
            if (!_wcsicmp(entry.szModule, STYLER_TEST_HOOK_NAME)) {
                found = true;
                break;
            }
        } while (Module32NextW(snapshot, &entry));
    }
    if (!found) {
        const auto error = GetLastError();
        std::wcout << L"Expected module missing: " << STYLER_TEST_HOOK_NAME << L", enumeration error=" << error
                   << std::endl;
    }
    CloseHandle(snapshot);
    return found;
}
} // namespace

LRESULT Metric(HWND w, styler::Metric metric, LPARAM param = 0) {
    DWORD_PTR r{};
    using M = styler::Metric;
    const bool fixture = metric == M::InlineLeft || metric == M::InlineTop || metric == M::InlineTabsLeft ||
                         metric == M::InlineTabIndex || metric == M::ButtonCenterX || metric == M::ButtonCenterY;
    static const UINT geometry = RegisterWindowMessageW(L"Macdows.Test.TitleGeometry.v1");
    if (!Send(w, fixture ? geometry : styler::DiagnosticMessage(), static_cast<WPARAM>(metric), param, &r))
        return -1;
    return static_cast<LRESULT>(r);
}
void ClientClick(HWND w, int x, int y) {
    POINT p{x, y};
    ClientToScreen(w, &p);
    HWND recipient = w;
    for (int i = 0; i < 12; ++i) {
        POINT q = p;
        ScreenToClient(recipient, &q);
        HWND child = ChildWindowFromPointEx(recipient, q, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
        if (!child || child == recipient)
            break;
        recipient = child;
    }
    ScreenToClient(recipient, &p);
    Send(recipient, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(p.x, p.y));
    Send(recipient, WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y));
}
void InlineClick(HWND w, int button) {
    auto dpi = GetDpiForWindow(w);
    int px = static_cast<int>(Metric(w, styler::Metric::InlineLeft)) + MulDiv(18 + button * 20, dpi, 96),
        py = static_cast<int>(Metric(w, styler::Metric::InlineTop) + Metric(w, styler::Metric::InlineHeight) / 2);
    const auto kind = Metric(w, styler::Metric::InlineKind);
    if (kind == 1 || kind == 3 || kind == 4) {
        POINT saved{}, point{px, py};
        GetPhysicalCursorPos(&saved);
        if (kind == 1 || kind == 3) {
            point.x = static_cast<LONG>(Metric(w, styler::Metric::ButtonCenterX, button));
            point.y = static_cast<LONG>(Metric(w, styler::Metric::ButtonCenterY, button));
            if ((point.x == -1 && point.y == -1) || (point.x == 0 && point.y == 0))
                return;
        } else {
            ClientToScreen(w, &point);
        }
        bool topmost = (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetForegroundWindow(w);
        SetPhysicalCursorPos(point.x, point.y);
        Sleep(80);
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        SendInput(1, &input, sizeof(input));
        Sleep(50);
        input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        const bool zoomed = IsZoomed(w) != FALSE;
        SendInput(1, &input, sizeof(input));
        Until(
            [&] {
                if (button == 0)
                    return !IsWindow(w);
                if (button == 1)
                    return IsIconic(w) != FALSE;
                return (IsZoomed(w) != FALSE) != zoomed;
            },
            1000);
        SetPhysicalCursorPos(saved.x, saved.y);
        if (!topmost && IsWindow(w))
            SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }
    ClientClick(w, px, py);
}
size_t TopLevelCount(DWORD pid) {
    struct Data {
        DWORD pid;
        size_t count;
    } data{pid, 0};
    EnumWindows(
        [](HWND w, LPARAM p) -> BOOL {
            auto &d = *reinterpret_cast<Data *>(p);
            DWORD pid{};
            GetWindowThreadProcessId(w, &pid);
            if (pid == d.pid && IsWindowVisible(w)) {
                // Windows creates these input indicators in WPF fixture processes on private desktops.
                wchar_t windowClass[96]{};
                GetClassNameW(w, windowClass, ARRAYSIZE(windowClass));
                if (wcscmp(windowClass, L"UAC_InputIndicatorOverlayWnd") && wcscmp(windowClass, L"UAC Input Indicator"))
                    ++d.count;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&data));
    return data.count;
}
size_t ChildCount(HWND w) {
    size_t n{};
    EnumChildWindows(
        w,
        [](HWND, LPARAM p) -> BOOL {
            ++*reinterpret_cast<size_t *>(p);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&n));
    return n;
}
void CheckWpfCommandPolicy(HWND w, styler::GuardedSession &session) {
    constexpr UINT policy = WM_APP + 78;
    auto stateIs = [&](DWORD_PTR expected) {
        DWORD_PTR state{};
        return Send(w, policy, 0, 0, &state) && state == expected;
    };
    auto redEnabled = [&](bool expected) {
        DWORD_PTR state{};
        return Send(w, policy, 5, 0, &state) && state == (expected ? 2u : 1u);
    };
    Check(Send(w, policy, 1) && stateIs(55), "the WPF app binds caption and menu to shared policy");
    Check(session.Apply(w).ok && stateIs(59) && redEnabled(true),
          "title suppression leaves the WPF app's shared policy and menu alone");
    Check(Send(w, policy, 2) && stateIs(56) && redEnabled(false),
          "disabling the bound Close action disables the red light and preserves the menu policy");
    Check(Send(w, policy, 3) && stateIs(59) && redEnabled(true),
          "the same red light follows the app when it re-enables Close");
    Check(Send(w, policy, 2) && session.Restore(w).ok && stateIs(48),
          "detach restores the WPF caption binding to the latest policy");
    Check(Send(w, policy, 3) && stateIs(55), "the restored WPF caption responds to source changes");
    Send(w, policy, 4);
    Check(Send(w, policy, 6) && session.Apply(w).ok && redEnabled(false) && stateIs(59),
          "an explicitly disabled original Close cannot be invoked through the red light");
    Check(Send(w, policy, 7) && redEnabled(true) && stateIs(59),
          "the app can re-enable Close without reactivating the suppressed button");
    DWORD_PTR invoked{};
    Check(Send(w, policy, 8) && Until([&] { return Send(w, policy, 9, 0, &invoked) && invoked > 1; }) && invoked == 2 &&
              redEnabled(false) && stateIs(59),
          "a local disable during suppression stops the red button before the app receives its command");
    Check(session.Restore(w).ok && stateIs(51), "detach keeps the app's local disable and its active menu");
    Send(w, policy, 7);
}

void CheckDeferredTitle(HWND parent, styler::GuardedSession &session) {
    using namespace styler;
    enum class Outcome {
        Published,
        StillMissing,
        Cancelled
    };
    for (auto outcome : {Outcome::Published, Outcome::StillMissing, Outcome::Cancelled}) {
        DWORD_PTR result{};
        if (!Send(parent, WM_APP + 83, 0, 0, &result) || !result) {
            Check(false, "create a hidden Qt child before the title is ready");
            return;
        }
        const auto child = reinterpret_cast<HWND>(result);
        const auto request = session.Apply(child, DefaultAppearance, AttachTiming::BeforeShow);
        const bool pending = request.waitingForShow && GetPropW(child, PendingShowProperty) && !session.Owns(child) &&
                             !IsWindowVisible(child);
        if (!pending)
            std::wcout << request.message << std::endl;
        Check(pending, "hidden Qt layout schedules exactly one before-show recheck");
        if (outcome == Outcome::Cancelled) {
            session.StopStartup();
            Check(!GetPropW(child, PendingShowProperty) && !GetPropW(child, RequestProperty),
                  "stopping automatic mode cancels the hidden request");
        }
        if (outcome != Outcome::StillMissing)
            Send(child, WM_APP + 76);
        const bool attached = outcome == Outcome::Published;
        const auto expected = reinterpret_cast<HANDLE>(UINT_PTR(attached ? 2 : 3));
        Check(Send(child, WM_APP + 77) && Until([&] { return GetPropW(child, SamplePaintStateProperty) != nullptr; }) &&
                  GetPropW(child, SamplePaintStateProperty) == expected && session.Owns(child) == attached &&
                  !GetPropW(child, PendingShowProperty) && !GetPropW(child, RequestProperty) &&
                  !GetPropW(child, InitialAppearanceProperty),
              attached ? "late title publication installs lights before the first Qt paint"
                       : "ineligible or cancelled titles keep originals and clear all preparation state");
        DWORD_PTR enabled{};
        Check(Send(child, WM_APP + 67, 0, 0, &enabled) && enabled == (attached ? 0u : 1u),
              "original input matches the final layout decision");
        if (attached)
            Check(session.Restore(child).ok && !session.Owns(child), "deferred child restores independently");
        Send(child, WM_CLOSE);
    }
}

// Opt-in observation only. Read two snapshots without generating input
// or sending layout queries to the windows during the idle interval.
void ObserveOwnedIdle(DWORD hostPid, std::initializer_list<HWND> windows) {
    if (!GetEnvironmentVariableW(L"WINDOWCHANGER_MEASURE_IDLE", nullptr, 0))
        return;
    DWORD pid{};
    GetWindowThreadProcessId(*windows.begin(), &pid);
    auto target = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    auto host = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, hostPid);
    auto cpu = [](HANDLE process) {
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!GetProcessTimes(process, &created, &exited, &kernel, &user))
            return -1.0;
        auto ticks = [](FILETIME t) { return (ULONGLONG(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
        return (ticks(kernel) + ticks(user)) / 10000.0;
    };
    auto paints = [&] {
        UINT_PTR count{};
        for (auto window : windows)
            count += reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SamplePaintProperty));
        return count;
    };
    Sleep(300);
    const auto start = GetTickCount64();
    const auto before = paints();
    const auto appStart = cpu(target), hostStart = cpu(host);
    Sleep(4000);
    const auto appEnd = cpu(target), hostEnd = cpu(host);
    const auto after = paints();
    Check(appStart >= 0 && hostStart >= 0 && appEnd >= appStart && hostEnd >= hostStart,
          "sample the application and helper process counters");
    std::cout << "idle windows=" << windows.size() << ", duration ms=" << GetTickCount64() - start
              << ", application CPU ms=" << appEnd - appStart << ", host CPU ms=" << hostEnd - hostStart
              << ", additional paints=" << after - before << std::endl;
    if (target)
        CloseHandle(target);
    if (host)
        CloseHandle(host);
}

void CheckQtOwnedTitles(HWND controller, HWND parent, styler::GuardedSession &session) {
    using namespace styler;
    const auto host = GetPropW(parent, OwnerProperty);
    auto open = [](HWND owner, bool modal = false) {
        DWORD_PTR result{};
        return Send(owner, WM_APP + 82, modal, 0, &result) ? reinterpret_cast<HWND>(result) : nullptr;
    };
    auto painted = [](HWND window, UINT_PTR state) {
        return window && Until([&] { return GetPropW(window, SamplePaintStateProperty) != nullptr; }) &&
               GetPropW(window, SamplePaintStateProperty) == reinterpret_cast<HANDLE>(state);
    };
    auto prepared = [&](HWND owner, HWND child) {
        const bool first = painted(child, 2);
        std::cout << "Qt owned: first paint=" << reinterpret_cast<UINT_PTR>(GetPropW(child, SamplePaintStateProperty))
                  << ", first show=" << reinterpret_cast<UINT_PTR>(GetPropW(child, SampleShowStateProperty))
                  << ", owner matched=" << (GetWindow(child, GW_OWNER) == owner)
                  << ", attached=" << (GetPropW(child, OwnerProperty) == host) << std::endl;
        return first && GetWindow(child, GW_OWNER) == owner && GetPropW(child, OwnerProperty) == host &&
               GetPropW(child, SampleShowStateProperty) == reinterpret_cast<HANDLE>(2) &&
               GetPropW(child, AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
               !GetPropW(child, SynchronousStartupProperty) && !GetPropW(child, RequestProperty);
    };
    Check(host && GetPropW(static_cast<HWND>(host), HostParentProperty) == controller &&
              SetPropW(controller, AutomaticDialogsProperty, controller),
          "enable owned layouts without a desktop startup watcher");
    auto first = open(parent);
    auto second = open(parent);
    Check(prepared(parent, first), "first sibling is prepared before native show");
    Check(prepared(parent, second), "second sibling is prepared before native show");
    DWORD_PTR clicks{};
    Check(first && Send(first, WM_APP + 69, 0, 0, &clicks) && clicks == 1, "owned title menu still receives input");
    auto nested = second ? open(second, true) : nullptr;
    Check(prepared(second, nested), "nested modal first paint keeps the original owner and left-edge layout");
    Check(session.Count() == 4 && !GetPropW(parent, QtOwnedPendingProperty),
          "host tracks both siblings and a nested modal without a desktop scan");
    if (first && second && nested)
        ObserveOwnedIdle(session.HostPid(), {parent, first, second, nested});
    Check(first && session.Restore(first).ok && !GetPropW(first, OwnerProperty) && session.Count() == 3 &&
              session.Owns(parent) && session.Owns(second) && session.Owns(nested),
          "restoring only one sibling leaves the other titles attached");
    auto last = open(parent, true);
    Check(prepared(parent, last), "a direct Qt dialog is ready before native show");
    Check(session.Restore(parent).ok && !session.Owns(parent) && session.Owns(last) && session.Owns(second) &&
              session.Owns(nested) && session.Count() == 3,
          "restoring the parent first records its newest dialog for independent restoration");
    RemovePropW(controller, AutomaticDialogsProperty);
    auto paused = open(second);
    Check(painted(paused, 3) && !GetPropW(paused, OwnerProperty), "paused automatic mode leaves a new title untouched");
    Check(session.RestoreAll().ok && !session.Count() && !GetPropW(parent, OwnerProperty) &&
              !GetPropW(second, OwnerProperty) && !GetPropW(nested, OwnerProperty) && !GetPropW(last, OwnerProperty),
          "restore all releases the sibling and both modal windows");
    for (auto window : {paused, last, nested, second, first})
        if (window && IsWindow(window))
            Send(window, WM_CLOSE);
}

enum class InlineCheck {
    All,
    WpfRefresh,
    WpfPolicy,
    QtOwned,
    QtDeferred
};
int InlineTests(const std::wstring &path, size_t expected, int kind = 0, const std::wstring &arguments = L"",
                InlineCheck mode = InlineCheck::All) {
    HWND controller = Controller();
    Child target(path, arguments);
    std::vector<HWND> windows;
    Check(Until([&] {
              windows = Windows(target.process.dwProcessId);
              return windows.size() == expected;
          }),
          "discover ordinary framework application windows");
    for (HWND w : windows) {
        Check(Until([&] { return GetPropW(w, styler::SamplePaintProperty) != nullptr; }),
              "application renders before injection");
        const auto topLevels = TopLevelCount(target.process.dwProcessId);
        std::wcout << L"Inline: " << styler::WindowTitle(w) << std::endl;
        RECT outer{}, client{}, after{}, currentClient{};
        GetWindowRect(w, &outer);
        GetClientRect(w, &client);
        auto childCount = ChildCount(w);
        auto style = GetWindowLongPtrW(w, GWL_STYLE), ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
        POINT origin{};
        ClientToScreen(w, &origin);
        styler::GuardedSession session(controller);
        if (mode == InlineCheck::QtDeferred) {
            CheckDeferredTitle(w, session);
            continue;
        }
        if (mode == InlineCheck::WpfPolicy) {
            CheckWpfCommandPolicy(w, session);
            continue;
        }
        auto result = session.Apply(w);
        Check(result.ok, "direct framework layout injection succeeds");
        if (!result.ok) {
            std::wcout << result.message << std::endl;
            continue;
        }
        if (mode == InlineCheck::QtOwned) {
            CheckQtOwnedTitles(controller, w, session);
            continue;
        }
        if (mode == InlineCheck::WpfRefresh) {
            const char *cases[]{
                "the first WPF render keeps the same lights on the left after a bulk Dock reset",
                "an RTL refresh can clear docking without moving the lights away from the physical left",
                "a theme refresh cannot hide the light group while original buttons are suppressed",
                "changing the title into a toolbar restores its buttons on the first render",
                "returning to the title role restores leftmost lights without resizing",
                "moving caption commands into a horizontal group retains the same leftmost lights",
                "disabling the original group disables its lights without disabling the menu",
                "enabling the group restores command availability",
                "replacing only the nested close button suppresses the new button before rendering",
                "moving the commands back to the title row preserves the same lights",
                "centering the panel still keeps the lights at the physical left of the window"};
            for (size_t i = 0; i < std::size(cases); ++i) {
                DWORD_PTR firstRender{}, clicks{};
                Check(Send(w, WM_APP + 79, i + 1) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1,
                      cases[i]);
                Check(Send(w, WM_APP + 69, 0, 0, &clicks) && clicks == i + 1,
                      "the existing title menu remains callable after the refresh");
            }
            DWORD_PTR input{}, centered{};
            Check(session.Restore(w).ok && Send(w, WM_APP + 67, 0, 0, &input) && input == 3 &&
                      Send(w, WM_APP + 67, 2, 0, &centered) && centered == 1 &&
                      style == GetWindowLongPtrW(w, GWL_STYLE) && ex == GetWindowLongPtrW(w, GWL_EXSTYLE) &&
                      !GetPropW(w, styler::OwnerProperty),
                  "detach restores caption input and retains the application's window styles");
            continue;
        }
        bool quick = Metric(w, styler::Metric::InlineKind) == 2;
        Check(HasCurrentHook(w), "current hook DLL is mapped in the target process");
        Check(session.Apply(w).ok && session.Count() == 1, "direct attach is idempotent");
        Check(GetPropW(w, styler::InlineProperty) != nullptr, "target acknowledges an original-layout adapter");
        const auto surfaces = TopLevelCount(target.process.dwProcessId);
        if (surfaces != topLevels) {
            std::cout << "Top-level count before attach=" << topLevels << ", after attach=" << surfaces << std::endl;
            EnumWindows(
                [](HWND window, LPARAM targetPid) -> BOOL {
                    DWORD pid{};
                    GetWindowThreadProcessId(window, &pid);
                    if (pid == static_cast<DWORD>(targetPid) && IsWindowVisible(window)) {
                        wchar_t name[128]{};
                        GetClassNameW(window, name, ARRAYSIZE(name));
                        std::wcout << L"Visible target window class: " << name << std::endl;
                    }
                    return TRUE;
                },
                target.process.dwProcessId);
        }
        Check(surfaces == topLevels, "injection creates no visible top-level surface");
        auto control = reinterpret_cast<HWND>(GetPropW(w, styler::InlineControlProperty));
        Check(!control && ChildCount(w) == childCount,
              "controls render inside the original framework tree without any new native surface HWND");
        Check(kind ? Metric(w, styler::Metric::InlineKind) == kind
                   : Metric(w, styler::Metric::InlineKind) == 1 || Metric(w, styler::Metric::InlineKind) == 2,
              "in-process adapter identifies the actual rendering framework");
        GetWindowRect(w, &after);
        GetClientRect(w, &currentClient);
        POINT currentOrigin{};
        ClientToScreen(w, &currentOrigin);
        Check(EqualRect(&outer, &after) && EqualRect(&client, &currentClient) && origin.x == currentOrigin.x &&
                  origin.y == currentOrigin.y,
              "first attach preserves complete outer and client geometry without dragging");
        auto currentStyle = GetWindowLongPtrW(w, GWL_STYLE);
        Check((style == currentStyle || (kind == 4 && (style ^ currentStyle) == WS_SYSMENU && (style & WS_SYSMENU))) &&
                  ex == GetWindowLongPtrW(w, GWL_EXSTYLE),
              "only a native system-button group may change its visibility style");
        Check(Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0,
              "original right-side window buttons are hidden");
        if (!kind || kind == 3 || kind == 4)
            Check(Metric(w, styler::Metric::InlineOriginalButtonsEnabled) == 0,
                  "hidden original commands are disabled for pointer and keyboard input");
        auto dpi = GetDpiForWindow(w);
        auto h = Metric(w, styler::Metric::InlineHeight);
        Check(h == MulDiv(40, dpi, 96) && Metric(w, styler::Metric::InlineTabsLeft) >= MulDiv(84, dpi, 96),
              "lights share the original 40-DIP tab row and tabs move right");
        if (!kind) {
            int tabsLeft = static_cast<int>(Metric(w, styler::Metric::InlineTabsLeft));
            ClientClick(w, tabsLeft + MulDiv(180, dpi, 96), static_cast<int>(h / 2));
            Check(Until([&] { return Metric(w, styler::Metric::InlineTabIndex) == 1; }),
                  "original second tab receives input after the layout shift");
        }
        const bool widgetsOnly = arguments == L"--widgets-only";
        if (widgetsOnly || kind == 3) {
            Send(w, WM_APP + 68);
            Check(Until([&] {
                      return Metric(w, styler::Metric::InlineWidth) >= MulDiv(84, dpi, 96) &&
                             Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0 &&
                             Metric(w, styler::Metric::InlineOriginalButtonsEnabled) == 0;
                  }),
                  "a reconstructed title row is rebound with all three new originals disabled");
            if (kind == 3) {
                DWORD_PTR firstRender{};
                Check(Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1,
                      "the first WPF render after replacement has the new lights and hides the original commands");
            }
            DWORD_PTR menuClicks{};
            Check(Send(w, WM_APP + 69, 0, 0, &menuClicks) && menuClicks == 1,
                  "the rebuilt row's original menu button remains visible, enabled and callable");
            if (kind == 3) {
                DWORD_PTR firstRender{};
                Check(Send(w, WM_APP + 72, 1) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1,
                      "the first render after a command swap suppresses only the current caption buttons");
                Send(w, WM_APP + 72, 0);
                Check(Send(w, WM_APP + 76, 1) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1,
                      "a title button targeting its own window is suppressed");
                Check(Send(w, WM_APP + 76, 2) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1,
                      "changing only the command target to another window restores the original title button");
                Send(w, WM_APP + 76, 0);
                Check(Send(w, WM_APP + 73, 1) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1 && !(GetWindowLongPtrW(w, GWL_STYLE) & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)),
                      "the first close-only WPF render keeps the same lights and disables unavailable actions");
                Check(Send(w, WM_APP + 73, 0) &&
                          Until([&] { return Send(w, WM_APP + 71, 0, 0, &firstRender) && firstRender != 0; }) &&
                          firstRender == 1 && GetWindowLongPtrW(w, GWL_STYLE) == style,
                      "the first resizable WPF render restores the light actions and hides the returned originals");
            }
            Send(w, WM_APP + 70, 1);
            const bool keptLeft = Until([&] {
                return Metric(w, styler::Metric::InlineLeft) == 0 &&
                       (kind == 3 || Metric(w, styler::Metric::InlineTabsLeft) >= MulDiv(84, dpi, 96));
            });
            if (!keptLeft)
                std::cout << "Mirrored layout left=" << Metric(w, styler::Metric::InlineLeft) << '\n';
            Check(keptLeft, "mirroring the layout keeps the new controls on the physical left edge");
            Send(w, WM_APP + 70, 0);
        }
        bool captionStable = true;
        for (int i = 0; i < ((widgetsOnly || kind == 3) ? 1 : 12); ++i) {
            Send(w, WM_APP + 66, 1);
            captionStable = captionStable && Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0 &&
                            Metric(w, styler::Metric::InlineTabsLeft) >= MulDiv(84, dpi, 96);
            if (!kind || kind == 3 || kind == 4)
                captionStable = captionStable && Metric(w, styler::Metric::InlineOriginalButtonsEnabled) == 0;
        }
        Check(captionStable, "host view refresh cannot re-show original buttons or overwrite reserved title space");
        if (widgetsOnly) {
            Check(Send(w, WM_APP + 66, 2) && Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0 &&
                      Metric(w, styler::Metric::InlineOriginalButtonsEnabled) == 0,
                  "original Qt buttons stay suppressed when refreshed inside a hidden title row");
            Check(Send(w, WM_APP + 66, 3) && Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0,
                  "showing the title row keeps its original buttons suppressed");
        }
        Check(Until([&] { return Metric(w, styler::Metric::InlineLeft) == 0; }),
              "host refresh settles the title layout before synchronous resize checks");
        ULONGLONG maximum{};
        bool synchronous = true;
        for (int i = 0; i < ((widgetsOnly || kind == 3) ? 2 : 24); ++i) {
            auto begin = GetTickCount64();
            SetWindowPos(w, nullptr, outer.left + i * 2, outer.top + i, outer.right - outer.left + i * 3,
                         outer.bottom - outer.top + i, SWP_NOZORDER | SWP_NOACTIVATE);
            auto left = Metric(w, styler::Metric::InlineLeft), height = Metric(w, styler::Metric::InlineHeight);
            if (left != 0 || height != h)
                std::cout << "Inline resize i=" << i << " left=" << left << " height=" << height << " expected=" << h
                          << std::endl;
            synchronous = synchronous && left == 0 && height == h;
            maximum = std::max(maximum, GetTickCount64() - begin);
        }
        Check(synchronous, "repeated move/resize keeps controls in the original layout synchronously");
        std::cout << "Maximum synchronous move/resize + diagnostic latency (ms): " << maximum << std::endl;
        SetWindowPos(w, nullptr, outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (kind == 3) {
            Check(Send(w, WM_APP + 74, 1), "the WPF app applies its own maximize restriction");
            InlineClick(w, 2);
            Check(!IsZoomed(w), "the green control respects the original WPF CanExecute restriction");
            if (IsZoomed(w))
                Send(w, WM_SYSCOMMAND, SC_RESTORE);
            Check(Send(w, WM_APP + 74, 0), "the WPF app removes its maximize restriction");
        }
        const auto isMaximized = [&] {
            if (!widgetsOnly)
                return IsZoomed(w) != FALSE;
            DWORD_PTR qtState{};
            return Send(w, WM_APP + 81, 0, 0, &qtState) && (qtState & 8);
        };

        if (widgetsOnly) {
            DWORD_PTR applied{};
            Check(Send(w, WM_APP + 80, 0, 0, &applied) && applied == 1,
                  "the Qt app disables its original maximize button during attachment");
            InlineClick(w, 2);
            Check(!isMaximized(), "the green light respects the original Qt button's disabled state");
            if (IsZoomed(w))
                Send(w, WM_SYSCOMMAND, SC_RESTORE);
            Check(Send(w, WM_APP + 80, 1) && Metric(w, styler::Metric::InlineOriginalButtonsEnabled) == 0 &&
                      Metric(w, styler::Metric::InlineOriginalButtonsVisible) == 0,
                  "reenabling the original Qt command retains input suppression");
        }
        InlineClick(w, 1);
        Check(Settled(w, [&] { return IsIconic(w) != FALSE; }), "injected yellow control minimizes the application");
        if (!IsWindow(w)) {
            DWORD code{};
            GetExitCodeProcess(target.process.hProcess, &code);
            std::cout << "Target exited after pointer input, code=" << std::hex << code << std::dec << std::endl;
        }
        Send(w, WM_SYSCOMMAND, SC_RESTORE);
        Check(Settled(w, [&] { return !IsIconic(w); }), "application restores after minimization");
        InlineClick(w, 2);
        Check(Settled(w,
                      [&] {
                          RECT maximized{};
                          return isMaximized() &&
                                 (!widgetsOnly || (GetWindowRect(w, &maximized) &&
                                                   maximized.right - maximized.left > outer.right - outer.left));
                      }),
              "injected green control maximizes the application and expands its bounds");
        InlineClick(w, 2);
        Check(Settled(w, [&] { return !isMaximized() && !IsIconic(w); }),
              "injected green control restores normal size");
        if (kind == 3) {
            DWORD_PTR routedCommands{};
            Check(Send(w, WM_APP + 75, 0, 0, &routedCommands) && routedCommands == 7,
                  "all WPF resize actions use the original command target and parameter");
            Check(Send(w, WM_APP + 77, 1), "the WPF app keeps one maximize command for both states");
            InlineClick(w, 2);
            Check(Settled(w, isMaximized), "the single WPF green action still maximizes");
            InlineClick(w, 2);
            Settled(w, [] { return true; });
            Check(isMaximized(), "the green light cannot bypass the app's paired Restore CanExecute");
            if (!isMaximized())
                Send(w, WM_SYSCOMMAND, SC_MAXIMIZE);
            Check(Send(w, WM_APP + 77, 2), "the WPF app permits paired Restore with the original parameter");
            InlineClick(w, 2);
            Check(Settled(w, [&] { return !isMaximized(); }) && Send(w, WM_APP + 75, 0, 0, &routedCommands) &&
                      routedCommands == 3,
                  "paired Restore reaches the original WPF command target with its parameter");
            Send(w, WM_APP + 77, 0);
        }
        if (widgetsOnly) {
            DWORD_PTR callbacks{};
            Check(Send(w, WM_APP + 81, 0, 0, &callbacks) && callbacks == 7,
                  "the original Qt buttons run their minimize, maximize and restore callbacks");
        }
        Check(session.Restore(w).ok, "original framework layout detaches");
        GetWindowRect(w, &after);
        GetClientRect(w, &currentClient);
        if (!EqualRect(&outer, &after) || !EqualRect(&client, &currentClient))
            std::cout << "Geometry before=" << outer.left << "," << outer.top << "," << outer.right << ","
                      << outer.bottom << " client=" << client.right << "," << client.bottom << " after=" << after.left
                      << "," << after.top << "," << after.right << "," << after.bottom
                      << " client=" << currentClient.right << "," << currentClient.bottom << std::endl;
        Check(EqualRect(&outer, &after) && EqualRect(&client, &currentClient) &&
                  style == GetWindowLongPtrW(w, GWL_STYLE) && ex == GetWindowLongPtrW(w, GWL_EXSTYLE) &&
                  !GetPropW(w, styler::InlineProperty) && !GetPropW(w, styler::OwnerProperty),
              "detach restores exact geometry/styles and removes injected state");
        Check(ChildCount(w) == childCount, "detach removes all native child HWNDs created by injection");
        if (!kind || kind == 3) {
            DWORD_PTR originalInput{};
            Check(Send(w, WM_APP + 67, 0, 0, &originalInput) && originalInput == 3,
                  "detach restores the original framework command group's input properties");
        }
        if (kind == 3) {
            Check(session.Apply(w).ok, "attach before WPF writes its own caption policy");
            Check(Send(w, WM_APP + 66, 2), "the app explicitly hides and disables its already suppressed buttons");
            Check(session.Restore(w).ok, "detach after WPF changes its caption policy");
            DWORD_PTR originalInput{};
            Check(Send(w, WM_APP + 67, 0, 0, &originalInput) && originalInput == 0,
                  "detach preserves WPF's explicit disable and input suppression");
            Send(w, WM_APP + 66, 1);

            CheckWpfCommandPolicy(w, session);
        }
        if (kind == 4) {
            Check(Until([&] { return session.Apply(w).ok; }), "attach before host disables its original command group");
            Send(w, WM_APP + 66, 2);
            Check(session.Restore(w).ok, "detach after the host changes its own caption policy");
            if (arguments.find(L"--hybrid") != arguments.npos)
                Check(!(GetWindowLongPtrW(w, GWL_STYLE) & WS_SYSMENU),
                      "detach preserves the host's latest disabled system menu");
            Send(w, WM_APP + 66, 1);
        }
        if (quick) {
            SetWindowPos(w, nullptr, 0, 0, MulDiv(750, dpi, 96), outer.bottom - outer.top,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            DWORD_PTR padding{}, visible{};
            bool bound = Until(
                [&] {
                    Send(w, WM_APP + 64, 0, 0, &padding);
                    Send(w, WM_APP + 65, 0, 0, &visible);
                    return padding == 6 && visible == 3;
                },
                1000);
            if (!bound)
                std::cout << "Quick restored padding=" << padding << ", buttons=" << visible << std::endl;
            Check(bound, "Quick padding and original-button bindings still react to resize after detach");
            SetWindowPos(w, nullptr, outer.left, outer.top, outer.right - outer.left, outer.bottom - outer.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        Child worker(styler::ExecutableDirectory() + L"\\StylerTests.exe",
                     L"--inline-lease-worker " + std::to_wstring(reinterpret_cast<UINT_PTR>(w)));
        Check(Until([&] { return GetPropW(w, styler::InlineProperty) != nullptr; }),
              "independent controller attaches to the original layout");
        Check(worker.process.hProcess && TerminateProcess(worker.process.hProcess, 99),
              "terminate only the test controller");
        Check(Until([&] { return !GetPropW(w, styler::OwnerProperty) && !GetPropW(w, styler::InlineProperty); }),
              "guardian restores the layout after controller failure");
        {
            styler::GuardedSession doomed(controller);
            Check(doomed.Apply(w).ok, "attach before host-failure injection");
            HANDLE host = OpenProcess(PROCESS_TERMINATE, FALSE, doomed.HostPid());
            Check(host && TerminateProcess(host, 99), "terminate only the test guardian process");
            if (host)
                CloseHandle(host);
            Check(Until([&] { return !GetPropW(w, styler::OwnerProperty) && !GetPropW(w, styler::InlineProperty); }),
                  "in-process watchdog restores original layout after guardian failure");
        }
        Check(session.Apply(w).ok, "attach again for close-control validation");
        InlineClick(w, 0);
        Check(Until([&] { return !IsWindow(w); }), "injected red control closes only the test application window");
    }
    for (HWND w : windows)
        if (IsWindow(w))
            Send(w, WM_CLOSE);
    Check(WaitForSingleObject(target.process.hProcess, 4000) == WAIT_OBJECT_0,
          "framework applications exit cleanly after close");
    DestroyWindow(controller);
    return failures ? 1 : 0;
}
int XamlOsCaptionTests(const std::wstring &path) {
    HWND controller = Controller();
    auto clientPixels = [](HWND w) {
        RECT r{};
        GetClientRect(w, &r);
        POINT origin{};
        ClientToScreen(w, &origin);
        auto screen = GetDC(nullptr);
        auto dc = CreateCompatibleDC(screen);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = r.right;
        info.bmiHeader.biHeight = -r.bottom;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void *data{};
        auto bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        auto old = bitmap && dc ? SelectObject(dc, bitmap) : nullptr;
        std::vector<DWORD> pixels;
        if (old && BitBlt(dc, 0, 0, r.right, r.bottom, screen, origin.x, origin.y, SRCCOPY | CAPTUREBLT)) {
            GdiFlush();
            for (int y = 3; y < r.bottom - 3; y += 3)
                for (int x = 3; x < r.right - 3; x += 3)
                    pixels.push_back(static_cast<DWORD *>(data)[y * r.right + x] & 0xffffff);
        }
        if (old)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        return pixels;
    };
    for (const auto *arguments :
         {L"--native-caption", L"--native-caption --no-system-menu", L"--native-caption --no-redirection"}) {
        Child target(path, arguments);
        std::vector<HWND> windows;
        Check(Until([&] {
                  windows = Windows(target.process.dwProcessId);
                  return windows.size() == 1 && GetPropW(windows.front(), styler::SamplePaintProperty);
              }),
              "real XAML composition client with a native-looking OS caption renders");
        if (windows.size() != 1)
            continue;
        HWND w = windows.front();
        SetWindowPos(w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(w);
        Check(Until([&] { return GetForegroundWindow() == w; }), "owned XAML fixture is unobscured for pixel checks");
        Until([] { return false; }, 250);
        Check(styler::DetectFramework(w).id == L"winui", "real XAML child identifies the framework");
        RECT outer{}, client{};
        POINT origin{};
        GetWindowRect(w, &outer);
        GetClientRect(w, &client);
        ClientToScreen(w, &origin);
        const auto style = GetWindowLongPtrW(w, GWL_STYLE);
        const auto childCount = ChildCount(w);
        const auto originalPixels = clientPixels(w);
        styler::GuardedSession session(controller);
        Check(!session.Apply(w).ok, "XAML host without a compatible original title tree rejects attachment");
        Check(!GetPropW(w, styler::OwnerProperty) && !GetPropW(w, styler::InlineProperty) &&
                  !GetPropW(w, styler::AdapterProperty),
              "rejected composition layout leaves no active caption lease");
        RECT currentOuter{}, currentClient{};
        POINT currentOrigin{};
        GetWindowRect(w, &currentOuter);
        GetClientRect(w, &currentClient);
        ClientToScreen(w, &currentOrigin);
        Check(EqualRect(&outer, &currentOuter) && EqualRect(&client, &currentClient) && origin.x == currentOrigin.x &&
                  origin.y == currentOrigin.y && ChildCount(w) == childCount,
              "rejection preserves original outer/client geometry, origin and XAML HWND count");
        Check(GetWindowLongPtrW(w, GWL_STYLE) == style, "rejection preserves original button capabilities");
        Check(!originalPixels.empty() && originalPixels == clientPixels(w),
              "rejected layout preserves sampled pixels of the real composed XAML client");
        Send(w, WM_CLOSE);
        Check(WaitForSingleObject(target.process.hProcess, 4000) == WAIT_OBJECT_0,
              "owned composition rejection fixture exits cleanly");
    }
    DestroyWindow(controller);
    return failures ? 1 : 0;
}
int DirectPolicyTests() {
    HWND controller = Controller();
    Child target(styler::ExecutableDirectory() + L"\\StyleTarget.exe", L"--variants");
    std::vector<HWND> windows;
    Check(Until([&] {
              windows = Windows(target.process.dwProcessId);
              return windows.size() == 5;
          }),
          "discover native, Qt-like, Chromium-like and unknown layouts");
    styler::GuardedSession session(controller);
    if (!windows.empty()) {
        HWND child = CreateWindowExW(0, L"STATIC", L"policy child", WS_CHILD | WS_VISIBLE, 0, 0, 40, 20,
                                     windows.front(), nullptr, GetModuleHandleW(nullptr), nullptr);
        styler::Session raw(controller);
        Check(child && !styler::Inspect(child, true, false).supported,
              "do not select a client child as a standalone caption window");
        Check(child && !raw.Apply(child).ok && !GetPropW(child, styler::RequestProperty) &&
                  !GetPropW(child, styler::OwnerProperty),
              "reject child attachment without leaving a request or ownership lease");
        DestroyWindow(child);
    }
    for (HWND w : windows) {
        RECT client{}, outer{}, clientAfter{}, outerAfter{};
        GetClientRect(w, &client);
        GetWindowRect(w, &outer);
        const auto style = GetWindowLongPtrW(w, GWL_STYLE);
        const auto exStyle = GetWindowLongPtrW(w, GWL_EXSTYLE);
        const auto children = ChildCount(w);
        const auto surfaces = TopLevelCount(target.process.dwProcessId);
        const auto result = session.Apply(w);
        GetClientRect(w, &clientAfter);
        GetWindowRect(w, &outerAfter);
        Check(!result.ok && !GetPropW(w, styler::OwnerProperty) && !GetPropW(w, styler::RequestProperty) &&
                  !GetPropW(w, styler::InlineProperty) && !GetPropW(w, styler::AdapterProperty),
              "a window without a validated title layout never acquires an adapter lease");
        Check(EqualRect(&client, &clientAfter) && EqualRect(&outer, &outerAfter) &&
                  style == GetWindowLongPtrW(w, GWL_STYLE) && exStyle == GetWindowLongPtrW(w, GWL_EXSTYLE) &&
                  children == ChildCount(w) && surfaces == TopLevelCount(target.process.dwProcessId),
              "decline preserves the window styles, geometry and rendering surfaces");
    }
    for (HWND w : windows)
        Send(w, WM_CLOSE);
    Check(WaitForSingleObject(target.process.hProcess, 4000) == WAIT_OBJECT_0, "policy test applications exit cleanly");
    Child namedFrame(styler::ExecutableDirectory() + L"\\StyleTarget.exe", L"--native-with-framework-name");
    HWND native{};
    Check(Until([&] {
              auto named = Windows(namedFrame.process.dwProcessId);
              if (!named.empty())
                  native = named.front();
              return native != nullptr;
          }),
          "discover a native frame with a framework-prefixed class");
    if (native) {
        Check(!session.Apply(native).ok && !GetPropW(native, styler::OwnerProperty),
              "a framework-prefixed class is not evidence of a supported original title layout");
        Send(native, WM_CLOSE);
    }
    Child custom(styler::ExecutableDirectory() + L"\\StyleTarget.exe", L"--custom-frameworks");
    Check(Until([&] {
              windows = Windows(custom.process.dwProcessId);
              return windows.size() == 4;
          }),
          "discover unsupported framework policy fixtures");
    std::vector<std::wstring> detected;
    for (auto w : windows) {
        auto kind = styler::DetectFramework(w).id;
        detected.push_back(kind);
        // A registry match is a dispatch candidate. Exercise the actual adapter
        // to prove a fake framework child cannot claim the title.
        const bool candidate = styler::InspectInline(w).supported;
        Check(!session.Apply(w).ok && !GetPropW(w, styler::OwnerProperty) && !GetPropW(w, styler::RequestProperty) &&
                  !GetPropW(w, styler::InlineProperty),
              "framework identity alone cannot acquire a title layout lease");
        ShowWindow(w, SW_MINIMIZE);
        Check(styler::DetectFramework(w).id == kind && styler::InspectInline(w).supported == candidate &&
                  !session.Apply(w).ok,
              "minimizing preserves framework classification and does not permit attachment");
        Check(!GetPropW(w, styler::OwnerProperty), "classification does not mutate the target");
        Send(w, WM_CLOSE);
    }
    std::sort(detected.begin(), detected.end());
    Check(detected == std::vector<std::wstring>{L"mfc-bcg", L"netui", L"txgui", L"winui3"},
          "framework evidence distinguishes BCG, Office NetUI, TXGui and WinUI 3");
    Check(WaitForSingleObject(custom.process.hProcess, 4000) == WAIT_OBJECT_0,
          "framework policy fixtures exit cleanly");
    DestroyWindow(controller);
    return failures ? 1 : 0;
}
int BusyBeforeShowTest() {
    using namespace styler;
    HWND controller = Controller();
    Child target(ExecutableDirectory() + L"\\StyleTarget.exe", L"--pair --startup-fixture --busy-before-show");
    std::vector<HWND> windows;
    Check(controller && target.process.hProcess && Until([&] {
              windows = Windows(target.process.dwProcessId);
              return windows.size() == 2;
          }),
          "private startup fixture is ready");
    if (windows.size() == 2) {
        Session session(controller);
        DWORD_PTR created{};
        Check(Send(windows.front(), SampleCreateStartupWindow, 0, static_cast<LPARAM>(SampleStartupMode::Hidden),
                   &created) &&
                  created,
              "obtain hidden window before startup work completes");
        if (auto hidden = reinterpret_cast<HWND>(created)) {
            const auto style = GetWindowLongPtrW(hidden, GWL_STYLE);
            const auto result = session.Apply(hidden, Adapter::Automatic, DefaultAppearance, AttachTiming::BeforeShow);
            Check(!result.ok && !result.waitingForShow && result.message == L"窗口未在显示前确认接管。",
                  "busy window takes the bounded pre-show cancellation path");
            auto clean = [&] {
                for (auto name : {OwnerProperty, RequestProperty, AdapterProperty, InitialAppearanceProperty,
                                  PendingShowProperty, ResultProperty, AttachTimingProperty})
                    if (auto value = GetPropW(hidden, name)) {
                        std::wcout << L"remaining " << name << L"=" << reinterpret_cast<UINT_PTR>(value) << std::endl;
                        return false;
                    }
                return true;
            };
            Check(clean() && session.Count() == 0, "cancellation clears the request before session pruning");
            Check(Send(hidden, WM_NULL) && !IsWindowVisible(hidden) && GetWindowLongPtrW(hidden, GWL_STYLE) == style &&
                      session.RestoreAll().ok && clean(),
                  "late startup leaves the original frame and no request metadata");
            Send(hidden, WM_CLOSE);
        }
        for (auto window : windows)
            Send(window, WM_CLOSE);
        Check(WaitForSingleObject(target.process.hProcess, 4000) == WAIT_OBJECT_0, "startup fixture exited");
    }
    DestroyWindow(controller);
    return failures ? 1 : 0;
}
int BootstrapTests() {
    HWND controller = Controller();
    Child target(styler::ExecutableDirectory() + L"\\StyleTarget.exe", L"--pair --startup-fixture");
    std::vector<HWND> windows;
    Check(Until([&] {
              windows = Windows(target.process.dwProcessId);
              return windows.size() == 2;
          }),
          "bootstrap discovers separate native application windows");
    if (windows.size() != 2) {
        DestroyWindow(controller);
        return 1;
    }
    {
        styler::Session session(controller, true);
        for (const bool frameless : {false, true}) {
            DWORD_PTR created{};
            Check(Send(windows[0], styler::SampleCreateStartupWindow, frameless,
                       static_cast<LPARAM>(styler::SampleStartupMode::Hidden), &created) &&
                      created,
                  "create an owned hidden startup window for local-thread fallback");
            auto hidden = reinterpret_cast<HWND>(created);
            if (!hidden)
                continue;
            RECT original{}, restored{};
            GetWindowRect(hidden, &original);
            const auto style = GetWindowLongPtrW(hidden, GWL_STYLE);
            const auto begin = GetTickCount64();
            const auto prepared = session.Apply(hidden, static_cast<styler::Adapter>(0), styler::DefaultAppearance,
                                                styler::AttachTiming::BeforeShow);
            const auto preparationError = GetLastError();
            const int diagnosticSize =
                WideCharToMultiByte(CP_UTF8, 0, prepared.message.data(), static_cast<int>(prepared.message.size()),
                                    nullptr, 0, nullptr, nullptr);
            std::string diagnostic(diagnosticSize, '\0');
            WideCharToMultiByte(CP_UTF8, 0, prepared.message.data(), static_cast<int>(prepared.message.size()),
                                diagnostic.data(), diagnosticSize, nullptr, nullptr);
            std::cout << "hidden-bootstrap-result; frameless=" << frameless << "; ok=" << prepared.ok
                      << "; lastError=" << preparationError << "; message=" << diagnostic << std::endl;
            Check(prepared.ok, "local-thread fallback prepares native and client-drawn hidden windows");
            std::cout << "hidden-bootstrap-ms=" << GetTickCount64() - begin << std::endl;
            Check(!IsWindowVisible(hidden) &&
                      GetPropW(hidden, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1) &&
                      GetPropW(hidden, styler::OwnerProperty) == controller &&
                      !GetPropW(hidden, styler::SynchronousStartupProperty),
                  "hidden fallback preserves visibility and does not claim synchronous event provenance");
            Check(session.Restore(hidden).ok && !GetPropW(hidden, styler::RequestProperty) &&
                      !GetPropW(hidden, styler::OwnerProperty) && GetWindowRect(hidden, &restored) &&
                      EqualRect(&original, &restored) && style == GetWindowLongPtrW(hidden, GWL_STYLE),
                  "hidden fallback detach restores exact bounds and style");
            DWORD tid = GetWindowThreadProcessId(hidden, nullptr);
            auto gui = OpenThread(THREAD_SUSPEND_RESUME, FALSE, tid);
            const bool suspended = gui && SuspendThread(gui) != DWORD(-1);
            Check(suspended, "temporarily suspend only the owned fixture GUI thread");
            if (suspended) {
                const auto start = GetTickCount64();
                const auto result = session.Apply(hidden, static_cast<styler::Adapter>(0), styler::DefaultAppearance,
                                                  styler::AttachTiming::BeforeShow);
                const auto elapsed = GetTickCount64() - start;
                ResumeThread(gui);
                std::cout << "unresponsive-hidden-bootstrap-ms=" << elapsed << std::endl;
                Check(!result.ok && elapsed < 1000,
                      "hidden fallback cancels an unresponsive target within its bounded budget");
                Send(hidden, WM_NULL); // Drain the fixture's sent-message boundary after resuming it.
                Check(!GetPropW(hidden, styler::OwnerProperty) && !GetPropW(hidden, styler::RequestProperty) &&
                          !IsWindowVisible(hidden),
                      "a timed-out worker cannot attach later after the hidden request was revoked");
                Check(session.Restore(hidden).ok &&
                          session
                              .Apply(hidden, static_cast<styler::Adapter>(0), styler::DefaultAppearance,
                                     styler::AttachTiming::BeforeShow)
                              .ok &&
                          session.Restore(hidden).ok,
                      "a fresh hidden request succeeds after cancellation without stale ownership");
            }
            if (gui)
                CloseHandle(gui);
            Send(hidden, WM_CLOSE);
        }
        for (auto window : windows) {
            RECT before{}, after{};
            GetClientRect(window, &before);
            auto style = GetWindowLongPtrW(window, GWL_STYLE);
            for (int cycle = 0; cycle < 2; cycle++) {
                Check(session.Apply(window, styler::Adapter::Native).ok,
                      "target-local bootstrap acknowledges GUI-thread attachment");
                DWORD_PTR response{};
                Check(Send(window, styler::QueryMessage(), 0, 0, &response) && response == styler::Acknowledged,
                      "bootstrap reaches the original GUI-thread subclass");
                Check(session.Restore(window).ok && !GetPropW(window, styler::OwnerProperty) &&
                          !GetPropW(window, styler::RequestProperty),
                      "bootstrap repeat detach removes ownership and requests");
            }
            GetClientRect(window, &after);
            Check(EqualRect(&before, &after) && style == GetWindowLongPtrW(window, GWL_STYLE),
                  "bootstrap preserves native styles and client dimensions");
        }
    }
    for (auto window : windows)
        Send(window, WM_CLOSE);
    Check(WaitForSingleObject(target.process.hProcess, 4000) == WAIT_OBJECT_0, "bootstrap target exits cleanly");
    DestroyWindow(controller);
    return failures ? 1 : 0;
}
int QtHiddenTitleRetry(const wchar_t *target, const wchar_t *controllerPath) {
    Child fixture(target, L"");
    HWND parent{};
    if (!Until([&] {
            const auto windows = Windows(fixture.process.dwProcessId);
            if (!windows.empty())
                parent = windows.front();
            return parent != nullptr;
        })) {
        Check(false, "start the owned Qt title fixture");
        return 1;
    }
    DWORD_PTR existingHandle{};
    const auto existing =
        Send(parent, WM_APP + 75, 0, 0, &existingHandle) ? reinterpret_cast<HWND>(existingHandle) : nullptr;
    Check(existing && Until([&] { return GetPropW(existing, styler::SamplePaintStateProperty) != nullptr; }) &&
              GetPropW(existing, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(3),
          "an existing child displays its original controls before the controller starts");
    const styler::settings::Scope scope{L"qt-hide-title-" + std::to_wstring(GetCurrentProcessId())};
    Child controller(controllerPath, L"--background --verify-startup --test-mode " + scope.testId + L" --scope-pid " +
                                         std::to_wstring(fixture.process.dwProcessId));
    const auto test = RegisterWindowMessageW(L"Macdows.WindowChanger.Test.v3");
    HWND owner{};
    const auto ready = Until([&] {
        for (auto window = FindWindowExW(nullptr, nullptr, styler::ControllerClass, nullptr); window;
             window = FindWindowExW(nullptr, window, styler::ControllerClass, nullptr)) {
            DWORD pid{};
            GetWindowThreadProcessId(window, &pid);
            if (pid == controller.process.dwProcessId) {
                owner = window;
                DWORD_PTR hooks{};
                return Send(owner, test, 18, 0, &hooks) && hooks >= 1;
            }
        }
        return false;
    });
    Check(ready, "scoped controller has subscribed to real window events");
    if (ready) {
        DWORD_PTR registered{}, registrationError{};
        Check(Send(owner, test, 22, 0, &registered) && Send(owner, test, 25, 0, &registrationError) &&
                  (registered != 0) == (registrationError == ERROR_SUCCESS),
              "the controller distinguishes a startup registration failure from ordinary window event discovery");
        std::cout << "System startup hook: registered=" << registered << ", error=" << registrationError << '\n';
    }
    if (ready && existing) {
        Check(Send(owner, test, 1) && !GetPropW(existing, styler::OwnerProperty),
              "initial discovery leaves the existing child without an eligible title untouched");
        const auto originalStyle = GetWindowLongPtrW(existing, GWL_STYLE);
        const bool prepared =
            Send(existing, WM_APP + 76) && Until([&] {
                return !IsWindowVisible(existing) &&
                       GetPropW(existing, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1);
            });
        Check(prepared, "a previously discovered window can prepare its title on hide without a create event");
        if (prepared)
            Check(Send(existing, WM_APP + 77) && Until([&] {
                      return IsWindowVisible(existing) &&
                             GetPropW(existing, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2);
                  }) &&
                      GetWindowLongPtrW(existing, GWL_STYLE) == originalStyle &&
                      GetWindow(existing, GW_OWNER) == parent,
                  "the existing child reopens with lights on its first title paint and keeps its style and owner");
        Send(existing, WM_CLOSE);
    }
    DWORD_PTR created{};
    const bool childCreated = ready && Send(parent, WM_APP + 75, 0, 0, &created) && created;
    auto owned = reinterpret_cast<HWND>(created);
    if (childCreated) {
        Check(Until([&] { return GetPropW(owned, styler::SamplePaintStateProperty) != nullptr; }) &&
                  GetPropW(owned, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(3) &&
                  !GetPropW(owned, styler::OwnerProperty),
              "the first display preserves the original controls when the layout is unavailable");
        const auto style = GetWindowLongPtrW(owned, GWL_STYLE);
        Check(Send(owned, WM_APP + 76) && Until([&] {
                  return !IsWindowVisible(owned) && GetPropW(owned, styler::OwnerProperty) &&
                         GetPropW(owned, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1);
              }),
              "the hide event prepares the now-eligible original title while the window is hidden");
        Check(Send(owned, WM_APP + 77) && Until([&] {
                  return IsWindowVisible(owned) &&
                         GetPropW(owned, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2);
              }) &&
                  GetWindowLongPtrW(owned, GWL_STYLE) == style && GetWindow(owned, GW_OWNER) == parent,
              "the reopened child has lights on its first title paint and retains its style and owner");
        DWORD_PTR frame{};
        if (Send(owned, WM_APP + 78, 0, 0, &frame) && frame) {
            owned = reinterpret_cast<HWND>(frame);
            Check(Until([&] { return GetPropW(owned, styler::SamplePaintStateProperty) != nullptr; }) &&
                      GetPropW(owned, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(4),
                  "the first Qt paint with a native frame has no injected lights");
            if (Send(owned, WM_APP + 78, 1, 0, &frame) && frame) {
                owned = reinterpret_cast<HWND>(frame);
                Check(Until([&] { return GetPropW(owned, styler::SamplePaintStateProperty) != nullptr; }) &&
                          GetPropW(owned, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(2) &&
                          GetWindowLongPtrW(owned, GWL_STYLE) == style && GetWindow(owned, GW_OWNER) == parent,
                      "returning to the original Qt title layout restores lights on its first paint");
            } else
                Check(false, "switch the child from native back to its original Qt title layout");
        } else
            Check(false, "switch the child to a native Qt window frame");
    } else {
        Check(false, "create a child whose title layout is published after its first display");
    }
    if (owner)
        Send(owner, test, 9);
    if (controller.process.hProcess)
        Check(WaitForSingleObject(controller.process.hProcess, 4000) == WAIT_OBJECT_0 &&
                  !GetPropW(parent, styler::OwnerProperty) && (!owned || !GetPropW(owned, styler::OwnerProperty)),
              "scoped controller exits and releases all title leases");
    Send(parent, WM_CLOSE);
    Check(WaitForSingleObject(fixture.process.hProcess, 4000) == WAIT_OBJECT_0, "Qt fixture exits cleanly");
    const auto removed = RegDeleteTreeW(HKEY_CURRENT_USER, scope.RegistryPath().c_str());
    Check(removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND, "remove only the scoped controller settings");
    return failures ? 1 : 0;
}
int wmain(int argc, wchar_t **argv) {
    if (argc == 4 && wcscmp(argv[1], L"--qt-hidden-title-retry") == 0)
        return QtHiddenTitleRetry(argv[2], argv[3]);
    if (argc == 2 && wcscmp(argv[1], L"--busy-before-show") == 0)
        return BusyBeforeShowTest();
    if (argc == 2 && wcscmp(argv[1], L"--thread-bootstrap") == 0)
        return BootstrapTests();
    if (argc == 2 && wcscmp(argv[1], L"--direct-policy") == 0)
        return DirectPolicyTests();
    if (argc == 4 && wcscmp(argv[1], L"--inline-framework") == 0)
        return InlineTests(argv[2], static_cast<size_t>(_wtoi(argv[3])), 0,
                           _wtoi(argv[3]) == 1 ? L"--widgets-only" : L"");
    if (argc == 3 && wcscmp(argv[1], L"--qt-deferred-title") == 0)
        return InlineTests(argv[2], 1, 1, L"", InlineCheck::QtDeferred);
    if (argc == 3 && wcscmp(argv[1], L"--qt-owned-titles") == 0)
        return InlineTests(argv[2], 1, 1, L"", InlineCheck::QtOwned);
    if (argc == 3 && wcscmp(argv[1], L"--wpf-title-refresh") == 0)
        return InlineTests(argv[2], 1, 3, L"", InlineCheck::WpfRefresh);
    if (argc == 3 && wcscmp(argv[1], L"--wpf-title-policy") == 0)
        return InlineTests(argv[2], 1, 3, L"", InlineCheck::WpfPolicy);
    if (argc == 3 && wcscmp(argv[1], L"--wpf-inline") == 0)
        return InlineTests(argv[2], 1, 3);
    if (argc == 3 && wcscmp(argv[1], L"--xaml-os-caption") == 0)
        return XamlOsCaptionTests(argv[2]);
    if (argc == 3 && wcscmp(argv[1], L"--inline-lease-worker") == 0) {
        HWND controller = Controller();
        styler::GuardedSession session(controller);
        auto result = session.Apply(reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[2], nullptr, 10))));
        if (!result.ok) {
            // Preserve diagnostics when stderr is redirected without a console
            // locale capable of encoding the controller's Chinese messages.
            int size = WideCharToMultiByte(CP_UTF8, 0, result.message.data(), static_cast<int>(result.message.size()),
                                           nullptr, 0, nullptr, nullptr);
            std::string diagnostic(size, '\0');
            WideCharToMultiByte(CP_UTF8, 0, result.message.data(), static_cast<int>(result.message.size()),
                                diagnostic.data(), size, nullptr, nullptr);
            std::cerr << diagnostic << std::endl;
            return 2;
        }
        Sleep(120000);
        return 0;
    }
    std::cerr << "Select an original-layout, policy or startup test." << std::endl;
    return 2;
}
