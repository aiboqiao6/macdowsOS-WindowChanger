// Real thread-local Windows hooks -> stable bridge -> actual universal style DLL.
// Private desktop: verifies synchronous message ordering, not compositor frames.
#include "startup-bridge/api.h"
#include "startup-bridge/local-bootstrap.h"
#include "startup-bridge/local-thread.h"
#include "startup-hook.h"
#include "protocol.h"
#include "original-title-layout.h"
#include "window-rules.h"
#include <filesystem>
#include <iostream>
#include <atomic>
#include <array>
#include <thread>
#include <new>
#include <fstream>

namespace {
unsigned checks{}, failures{};
bool Check(bool ok, const char *message) {
    ++checks;
    failures += !ok;
    std::cout << (ok ? "PASS " : "FAIL ") << message << std::endl;
    return ok;
}
struct Traits {
    bool frameless{}, selfShow{}, paintBlue{}, zeroTextResult{}, rejectText{};
    RECT original{};
    LONG_PTR style{};
    DWORD activeRoutesAtCreate{}, zeroTextCalls{};
    int titleLengthAtCreate{-1}, titleLengthAtShow{-1};
    bool visibleAtShow{}, showGeometryValid{};
    POINT showClient{};
    RECT showBounds{};
    ULONGLONG ncCreateAt{}, createAt{}, showAt{}, positionAt{}, positionDoneAt{};
    struct Trace {
        UINT message;
        ULONGLONG time, returned;
    } trace[128]{};
    unsigned traceCount{};
};
void Observe(HWND window, UINT message, WPARAM wp) {
    if (message == WM_SHOWWINDOW && wp && !GetPropW(window, L"LocalRoute.FirstShow"))
        SetPropW(window, L"LocalRoute.FirstShow",
                 reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(GetPropW(window, styler::OwnerProperty) ? 2 : 1)));
    if (message == WM_PAINT && IsWindowVisible(window) && !GetPropW(window, L"LocalRoute.FirstPaint"))
        SetPropW(window, L"LocalRoute.FirstPaint",
                 reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(GetPropW(window, styler::OwnerProperty) ? 2 : 1)));
}
LRESULT CALLBACK Target(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE)
        SetPropW(window, L"LocalRoute.Traits",
                 static_cast<CREATESTRUCTW *>(reinterpret_cast<void *>(lp))->lpCreateParams);
    auto traits = static_cast<Traits *>(GetPropW(window, L"LocalRoute.Traits"));
    if (message == WM_NCCREATE && traits && traits->paintBlue)
        SetPropW(window, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
    struct TraceReturn {
        Traits::Trace *entry{};
        ~TraceReturn() {
            if (entry)
                entry->returned = GetTickCount64();
        }
    } traceReturn;
    if (traits) {
        const auto now = GetTickCount64();
        if (message != WM_NCHITTEST && traits->traceCount < 128) {
            traceReturn.entry = &traits->trace[traits->traceCount++];
            *traceReturn.entry = {message, now, 0};
        }
        if (message == WM_NCCREATE)
            traits->ncCreateAt = now;
        if (message == WM_CREATE) {
            traits->createAt = now;
            traits->titleLengthAtCreate = GetWindowTextLengthW(window);
        }
        if (message == WM_SHOWWINDOW && wp) {
            traits->showAt = now;
            traits->titleLengthAtShow = GetWindowTextLengthW(window);
            traits->visibleAtShow = IsWindowVisible(window) != FALSE;
            traits->showGeometryValid =
                GetWindowRect(window, &traits->showBounds) && ClientToScreen(window, &traits->showClient);
        }
        if (message == WM_WINDOWPOSCHANGING && lp && (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_SHOWWINDOW)) {
            traits->positionAt = now;
            if (!GetPropW(window, L"LocalRoute.FirstPositionShow"))
                SetPropW(
                    window, L"LocalRoute.FirstPositionShow",
                    reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(GetPropW(window, styler::OwnerProperty) ? 2 : 1)));
        }
        if (message == WM_WINDOWPOSCHANGED && lp && (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_SHOWWINDOW))
            traits->positionDoneAt = now;
    }
    Observe(window, message, wp);
    if (message == WM_SETTEXT && traits && traits->rejectText)
        return 0;
    if (message == WM_SETTEXT && traits && traits->zeroTextResult) {
        ++traits->zeroTextCalls;
        DefWindowProcW(window, message, wp, lp);
        return 0;
    }
    if (message == WM_NCCALCSIZE && traits && traits->frameless)
        return 0;
    // A real client-drawn title row, independent of any application/framework.
    if (message == WM_NCHITTEST && traits && traits->frameless) {
        RECT outer{};
        POINT origin{};
        GetWindowRect(window, &outer);
        ClientToScreen(window, &origin);
        const auto dpi = GetDpiForWindow(window);
        const LONG x = SHORT(LOWORD(lp)) - outer.left, y = SHORT(HIWORD(lp)) - origin.y;
        if (y >= 0 && y < MulDiv(36, dpi, 96))
            return x < MulDiv(8, dpi, 96) ? HTBORDER : HTCAPTION;
    }
    if (message == WM_PAINT && traits && traits->paintBlue) {
        PAINTSTRUCT paint{};
        auto dc = BeginPaint(window, &paint);
        auto brush = CreateSolidBrush(RGB(63, 115, 208));
        FillRect(dc, &paint.rcPaint, brush);
        DeleteObject(brush);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_CREATE && traits) {
        auto agent = GetModuleHandleW(L"LocalStartupExperiment.dll");
        auto entry = agent ? GetProcAddress(agent, "MacdowsLocalStartupStatus") : nullptr;
        if (!entry && agent)
            entry = GetProcAddress(agent, "_MacdowsLocalStartupStatus@4");
        if (entry)
            traits->activeRoutesAtCreate = reinterpret_cast<DWORD(WINAPI *)(void *)>(entry)(nullptr) >> 8;
        GetWindowRect(window, &traits->original);
        traits->style = GetWindowLongPtrW(window, GWL_STYLE);
        if (traits->selfShow)
            ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    return DefWindowProcW(window, message, wp, lp);
}
INT_PTR CALLBACK Dialog(HWND window, UINT message, WPARAM wp, LPARAM) {
    Observe(window, message, wp);
    if (message == WM_CLOSE) {
        SetPropW(window, L"LocalRoute.DialogClose", reinterpret_cast<HANDLE>(1));
        return TRUE;
    }
    return FALSE;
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
void Pump() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}
} // namespace
int ExternalTarget(int argc, wchar_t **argv) {
    const bool presentationFuture = argc == 8 && (!wcscmp(argv[5], L"--presentation-future") ||
                                                  !wcscmp(argv[5], L"--message-route-presentation-future"));
    const bool presentation =
        presentationFuture ||
        (argc == 8 && (!wcscmp(argv[5], L"--presentation") || !wcscmp(argv[5], L"--message-route-presentation")));
    const bool routeControl = argc == 6 && !wcscmp(argv[5], L"--route-control-future");
    const bool messageTransport = (argc == 6 && (!wcscmp(argv[5], L"--message-route-future") ||
                                                 !wcscmp(argv[5], L"--message-route-cross-thread"))) ||
                                  (presentation && (!wcscmp(argv[5], L"--message-route-presentation") ||
                                                    !wcscmp(argv[5], L"--message-route-presentation-future")));
    const bool crossThread =
        argc == 6 && (!wcscmp(argv[5], L"--cross-thread") || !wcscmp(argv[5], L"--message-route-cross-thread"));
    const bool futureThread = (messageTransport && !presentation) || crossThread || presentationFuture ||
                              routeControl || (argc == 6 && !wcscmp(argv[5], L"--future-thread"));
    if (argc != 5 && !presentation && !futureThread)
        return 2;
    std::ofstream targetLog(std::filesystem::path(argv[4]), std::ios::trunc);
    struct Redirect {
        std::streambuf *old;
        ~Redirect() {
            std::cout.rdbuf(old);
        }
    } redirect{std::cout.rdbuf(targetLog.rdbuf())};
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto owner = reinterpret_cast<HWND>(static_cast<UINT_PTR>(_wcstoui64(argv[2], nullptr, 10)));
    const auto prefix = std::wstring(L"Local\\WindowChanger.LocalBootstrap.") + argv[3];
    auto ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".ready").c_str());
    auto start = OpenEventW(SYNCHRONIZE, FALSE, (prefix + L".start").c_str());
    auto done = OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".done").c_str());
    auto stop = OpenEventW(SYNCHRONIZE, FALSE, (prefix + L".stop").c_str());
    if (!ready || !start || !done || !stop)
        return 3;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW target{};
    target.hInstance = instance;
    target.lpfnWndProc = Target;
    target.lpszClassName = L"WindowChanger.LocalBootstrap.ExternalTarget";
    if (!RegisterClassW(&target) || !SetEvent(ready) || WaitForSingleObject(start, 8000) != WAIT_OBJECT_0)
        return 4;
    if (messageTransport)
        Check(!GetModuleHandleW(L"LocalStartupExperiment.dll"),
              "desktop message transport starts without the experimental API interceptor");
    auto exercise = [&] {
        std::cout << "fixture-gui-thread=" << GetCurrentThreadId() << std::endl;
        for (const bool frameless : {false, true}) {
            for (unsigned mode = 0; mode < 3; ++mode) {
                if (presentation &&
                    (frameless != (wcstoul(argv[6], nullptr, 10) != 0) || mode != wcstoul(argv[7], nullptr, 10)))
                    continue;
                const auto createdAt = GetTickCount64();
                Traits traits{frameless, mode == 1, presentation};
                traits.zeroTextResult = frameless && mode == 2;
                const DWORD frame = mode == 2 ? WS_CAPTION | WS_THICKFRAME : WS_OVERLAPPEDWINDOW;
                auto window = CreateWindowExW(
                    presentation ? WS_EX_TOPMOST : 0, target.lpszClassName, mode == 2 ? L"" : L"External startup type",
                    (frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : frame) | (mode == 0 ? WS_VISIBLE : 0),
                    presentation ? 260 : 40, presentation ? 220 : 40, 600, 360, nullptr, nullptr, instance, &traits);
                if (!Check(window != nullptr, "externally bootstrapped target creates its first HWND normally"))
                    continue;
                if (futureThread) {
                    auto agent = GetModuleHandleW(L"LocalStartupExperiment.dll");
                    auto entry = agent ? GetProcAddress(agent, "MacdowsLocalStartupTiming") : nullptr;
                    if (!entry && agent)
                        entry = GetProcAddress(agent, "_MacdowsLocalStartupTiming@4");
                    styler::startup_bridge::LocalRouteTiming timing;
                    if (entry && reinterpret_cast<DWORD(WINAPI *)(void *)>(entry)(&timing) == ERROR_SUCCESS)
                        std::cout << "api-create-thread=" << timing.thread << "; setup-ms=" << timing.setupMs
                                  << "; original-ms=" << timing.originalMs << "; dispatch-ms=" << timing.dispatchMs
                                  << "; teardown-ms=" << timing.teardownMs << std::endl;
                }
                if (futureThread)
                    std::cout << "stage-nccreate-ms=" << (traits.ncCreateAt ? traits.ncCreateAt - createdAt : 0)
                              << "; create-ms=" << (traits.createAt ? traits.createAt - createdAt : 0)
                              << "; show-ms=" << (traits.showAt ? traits.showAt - createdAt : 0)
                              << "; show-position-ms=" << (traits.positionAt ? traits.positionAt - createdAt : 0)
                              << "; show-position-done-ms="
                              << (traits.positionDoneAt ? traits.positionDoneAt - createdAt : 0) << std::endl;
                if (futureThread)
                    std::cout << "stage-create-title-length=" << traits.titleLengthAtCreate
                              << "; show-title-length=" << traits.titleLengthAtShow
                              << "; visible-at-first-show=" << traits.visibleAtShow
                              << "; first-show-geometry-valid=" << traits.showGeometryValid
                              << "; first-show-client-top=" << (traits.showClient.y - traits.showBounds.top)
                              << std::endl;
                if (futureThread && GetTickCount64() - createdAt > 500)
                    for (unsigned i = 0; i < traits.traceCount; ++i)
                        std::cout << "slow-create-message=" << std::hex << traits.trace[i].message << std::dec
                                  << "; at-ms=" << traits.trace[i].time - createdAt << "; duration-ms="
                                  << (traits.trace[i].returned ? traits.trace[i].returned - traits.trace[i].time : 0)
                                  << std::endl;
                if (mode == 2) {
                    SetWindowTextW(window, L"");
                    Check(!GetWindowTextLengthW(window) && !GetPropW(window, styler::OwnerProperty),
                          "an empty title does not make a hidden window eligible");
                    traits.rejectText = true;
                    SetWindowTextW(window, L"Rejected title");
                    traits.rejectText = false;
                    Check(!GetWindowTextLengthW(window) && !GetPropW(window, styler::OwnerProperty),
                          "a rejected text update with an empty actual title remains unmodified");
                    const auto result = SetWindowTextW(window, L"Externally prepared title");
                    if (!frameless)
                        SetWindowLongPtrW(window, GWL_STYLE, WS_OVERLAPPEDWINDOW);
                    if (traits.zeroTextResult) {
                        std::cout << "public-set-text-result=" << result
                                  << "; zero-result-handler-calls=" << traits.zeroTextCalls
                                  << "; actual-title-length=" << GetWindowTextLengthW(window) << std::endl;
                        Check(traits.zeroTextCalls && GetWindowTextLengthW(window) > 0,
                              "custom title handler returns zero while the actual HWND title is nonempty");
                    }
                }
                std::cout << "type=" << frameless << "; mode=" << mode << "; bridge-error="
                          << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::startup_bridge::ErrorProperty))
                          << "; creation-ms=" << GetTickCount64() - createdAt << std::endl;
                if (!routeControl && (GetPropW(window, styler::OwnerProperty) != owner ||
                                      GetPropW(window, styler::AttachTimingProperty) != reinterpret_cast<HANDLE>(1)))
                    std::cout << "before-show-owner="
                              << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::OwnerProperty))
                              << "; expected-owner=" << reinterpret_cast<UINT_PTR>(owner) << "; attach-timing="
                              << reinterpret_cast<UINT_PTR>(GetPropW(window, styler::AttachTimingProperty))
                              << "; title-length=" << GetWindowTextLengthW(window) << std::endl;
                if (routeControl)
                    Check(!GetPropW(window, styler::OwnerProperty), "disabled-rule control remains unmodified");
                else
                    Check(GetPropW(window, styler::OwnerProperty) == owner &&
                              GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1),
                          "external initialization attaches on the original GUI thread before first show");
                if (!IsWindowVisible(window))
                    ShowWindow(window, SW_SHOWNOACTIVATE);
                UpdateWindow(window);
                Pump();
                if (presentation) {
                    const auto until = GetTickCount64() + 2500;
                    while (GetTickCount64() < until) {
                        Pump();
                        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
                    }
                }
                const auto expected = reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(routeControl ? 1 : 2));
                if (GetPropW(window, L"LocalRoute.FirstShow") != expected ||
                    GetPropW(window, L"LocalRoute.FirstPaint") != expected) {
                    std::cout << "first-show-owner-state="
                              << reinterpret_cast<UINT_PTR>(GetPropW(window, L"LocalRoute.FirstShow"))
                              << "; first-paint-owner-state="
                              << reinterpret_cast<UINT_PTR>(GetPropW(window, L"LocalRoute.FirstPaint")) << std::endl;
                    for (unsigned i = 0; i < traits.traceCount; ++i)
                        std::cout << "ordering-message=" << std::hex << traits.trace[i].message << std::dec
                                  << "; at-ms=" << traits.trace[i].time - createdAt << "; duration-ms="
                                  << (traits.trace[i].returned ? traits.trace[i].returned - traits.trace[i].time : 0)
                                  << std::endl;
                }
                Check(GetPropW(window, L"LocalRoute.FirstShow") == expected &&
                          GetPropW(window, L"LocalRoute.FirstPaint") == expected,
                      routeControl ? "disabled-rule control retains original first show and paint"
                                   : "external preparation precedes the application's first show and visible paint");
                if (!routeControl)
                    Check(SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                                  styler::Acknowledged &&
                              !GetPropW(window, styler::OwnerProperty),
                          "externally prepared target restores without stale ownership");
                RECT restored{};
                GetWindowRect(window, &restored);
                Check(EqualRect(&restored, &traits.original),
                      "external startup preparation restores exact original geometry");
                DestroyWindow(window);
            }
        }
    };
    if (!presentationFuture && !crossThread)
        exercise();
    if (futureThread && !routeControl && !presentation && !crossThread) {
        for (const auto ex : {DWORD(WS_EX_NOACTIVATE), DWORD(WS_EX_TOOLWINDOW)}) {
            Traits traits{};
            auto utility = CreateWindowExW(ex, target.lpszClassName, L"Generic non-interactive utility", WS_POPUP, 40,
                                           40, 200, 120, nullptr, nullptr, instance, &traits);
            Check(utility && !traits.activeRoutesAtCreate && !GetPropW(utility, styler::OwnerProperty),
                  "non-activating and popup-tool window types skip temporary hook installation and styling");
            if (utility)
                DestroyWindow(utility);
        }
        Traits traits{};
        auto tool = CreateWindowExW(WS_EX_TOOLWINDOW, target.lpszClassName, L"Interactive captioned tool",
                                    WS_OVERLAPPEDWINDOW, 40, 40, 300, 200, nullptr, nullptr, instance, &traits);
        Check(tool && (messageTransport ? !traits.activeRoutesAtCreate : traits.activeRoutesAtCreate) &&
                  GetPropW(tool, styler::OwnerProperty) == owner,
              "a captioned interactive tool window uses the selected generic startup transport");
        if (tool) {
            Check(SendMessageW(tool, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                      styler::Acknowledged,
                  "the interactive tool window restores normally");
            DestroyWindow(tool);
        }
    }
    if (crossThread) {
        struct CrossCase {
            Traits traits;
            HWND window{};
            RECT bounds{}, client{};
            bool position{}, publicTitle{}, titleOwned{}, titleNonempty{};
            DWORD callerThread{};
        };
        std::array<CrossCase, 8> cases{};
        for (unsigned i = 0; i < cases.size(); ++i) {
            auto &item = cases[i];
            item.traits.frameless = (i % 4) >= 2;
            item.traits.zeroTextResult = item.traits.frameless;
            item.position = (i % 2) != 0;
            item.publicTitle = i < 4;
            item.window = CreateWindowExW(0, target.lpszClassName, L"",
                                          item.traits.frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU
                                                                : WS_CAPTION | WS_THICKFRAME,
                                          40, 40, 600, 360, nullptr, nullptr, instance, &item.traits);
            Check(item.window && !GetPropW(item.window, styler::OwnerProperty),
                  "an initially untitled cross-thread fixture remains unmodified");
            GetWindowRect(item.window, &item.bounds);
            GetClientRect(item.window, &item.client);
            if (!item.publicTitle)
                SendMessageW(item.window, WM_SETTEXT, 0,
                             reinterpret_cast<LPARAM>(L"Internal title before cross-thread display"));
        }
        const auto desktop = GetThreadDesktop(GetCurrentThreadId());
        std::atomic<bool> finished{};
        bool joinedDesktop{};
        std::thread caller([&] {
            joinedDesktop = SetThreadDesktop(desktop) != FALSE;
            for (auto &item : cases) {
                if (!item.window)
                    continue;
                item.callerThread = GetCurrentThreadId();
                if (item.publicTitle)
                    SetWindowTextW(item.window, L"Cross-thread late title");
                item.titleNonempty = GetWindowTextLengthW(item.window) > 0;
                item.titleOwned = GetPropW(item.window, styler::OwnerProperty) == owner;
                if (item.position)
                    SetWindowPos(item.window, nullptr, 0, 0, 0, 0,
                                 SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                else
                    ShowWindow(item.window, SW_SHOWNOACTIVATE);
                UpdateWindow(item.window);
            }
            finished = true;
        });
        while (!finished) {
            Pump();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        caller.join();
        Pump();
        Check(joinedDesktop, "the separate public-API caller joins only the fixture desktop");
        for (auto &item : cases) {
            auto window = item.window;
            if (!window)
                continue;
            const auto gui = GetWindowThreadProcessId(window, nullptr);
            std::cout << "cross-api; frameless=" << item.traits.frameless << "; position=" << item.position
                      << "; public-title=" << item.publicTitle << "; gui-thread=" << gui
                      << "; caller-thread=" << item.callerThread << "; owner-after-title=" << item.titleOwned
                      << "; show-owner="
                      << reinterpret_cast<UINT_PTR>(GetPropW(window, item.position ? L"LocalRoute.FirstPositionShow"
                                                                                   : L"LocalRoute.FirstShow"))
                      << std::endl;
            Check(item.callerThread && item.callerThread != gui && item.titleNonempty,
                  "a different thread supplies an actual nonempty title");
            Check((messageTransport || item.publicTitle) ? item.titleOwned : !item.titleOwned,
                  messageTransport
                      ? "actual title messages prepare on the owning GUI thread regardless of their public API source"
                  : item.publicTitle
                      ? "cross-thread title completion prepares on the owning GUI thread before returning"
                      : "display-only preparation does not rely on public title interception");
            Check(GetPropW(window, item.position ? L"LocalRoute.FirstPositionShow" : L"LocalRoute.FirstShow") ==
                          reinterpret_cast<HANDLE>(2) &&
                      GetPropW(window, L"LocalRoute.FirstPaint") == reinterpret_cast<HANDLE>(2),
                  "cross-thread display is prepared before first show and visible paint");
            Check(SendMessageW(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints),
                               0) > 0,
                  "cross-thread preparation produces real caption rendering");
            RECT after{}, client{};
            GetWindowRect(window, &after);
            GetClientRect(window, &client);
            Check(EqualRect(&after, &item.bounds) && EqualRect(&client, &item.client),
                  "cross-thread preparation does not add a title band or resize the client");
            Check(SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                          styler::Acknowledged &&
                      !GetPropW(window, styler::OwnerProperty),
                  "cross-thread prepared windows restore without stale ownership");
            GetWindowRect(window, &after);
            GetClientRect(window, &client);
            Check(EqualRect(&after, &item.bounds) && EqualRect(&client, &item.client),
                  "cross-thread restore retains the exact original window and client geometry");
            DestroyWindow(window);
        }
    }
    if (crossThread) {
        // Queue asynchronous display while the owning GUI thread deliberately
        // does not pump; the API has returned before the first show can run.
        for (unsigned i = 0; i < 4; ++i) {
            Traits traits{};
            traits.frameless = i >= 2;
            auto window =
                CreateWindowExW(0, target.lpszClassName, L"",
                                traits.frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : WS_CAPTION | WS_THICKFRAME,
                                40, 40, 600, 360, nullptr, nullptr, instance, &traits);
            Check(window && !GetPropW(window, styler::OwnerProperty),
                  "create an unowned hidden asynchronous display fixture");
            if (!window)
                continue;
            SendMessageW(window, WM_SETTEXT, 0,
                         reinterpret_cast<LPARAM>(L"Internal title before asynchronous display"));
            RECT bounds{}, client{};
            GetWindowRect(window, &bounds);
            GetClientRect(window, &client);
            const bool position = (i % 2) != 0;
            const auto desktop = GetThreadDesktop(GetCurrentThreadId());
            std::atomic<bool> finished{};
            bool joined{}, accepted{};
            std::thread caller([&] {
                joined = SetThreadDesktop(desktop) != FALSE;
                accepted = (position ? SetWindowPos(window, nullptr, 0, 0, 0, 0,
                                                    SWP_ASYNCWINDOWPOS | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE |
                                                        SWP_NOZORDER | SWP_NOACTIVATE)
                                     : ShowWindowAsync(window, SW_SHOWNOACTIVATE)) != FALSE;
                finished = true;
            });
            const auto until = GetTickCount64() + 2000;
            while (!finished && GetTickCount64() < until)
                Sleep(1);
            Check(finished && joined && accepted,
                  "asynchronous display returns successfully before the GUI thread pumps");
            while (!finished) {
                Pump();
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            }
            caller.join();
            Pump();
            UpdateWindow(window);
            Pump();
            std::cout << "async-api; frameless=" << traits.frameless << "; position=" << position << std::endl;
            Check(GetPropW(window, position ? L"LocalRoute.FirstPositionShow" : L"LocalRoute.FirstShow") ==
                          reinterpret_cast<HANDLE>(2) &&
                      GetPropW(window, L"LocalRoute.FirstPaint") == reinterpret_cast<HANDLE>(2),
                  "queued display prepares before its first show and visible paint after the API has returned");
            Check(SendMessageW(window, styler::DiagnosticMessage(), static_cast<WPARAM>(styler::Metric::CaptionPaints),
                               0) > 0,
                  "queued display produces actual caption rendering");
            RECT after{}, afterClient{};
            GetWindowRect(window, &after);
            GetClientRect(window, &afterClient);
            Check(EqualRect(&after, &bounds) && EqualRect(&afterClient, &client),
                  "asynchronous preparation keeps the original title row and exact client geometry");
            Check(SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                          styler::Acknowledged &&
                      !GetPropW(window, styler::OwnerProperty),
                  "queued display restores without stale ownership");
            DestroyWindow(window);
        }
    }
    if (futureThread && !crossThread) {
        const auto desktop = GetThreadDesktop(GetCurrentThreadId());
        std::atomic<bool> finished{};
        std::thread worker([&] {
            Check(SetThreadDesktop(desktop) != FALSE,
                  "a future GUI thread joins the application desktop without installing a route");
            exercise();
            finished = true;
        });
        while (!finished) {
            Pump();
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
        worker.join();
    }
    if (messageTransport)
        Check(!GetModuleHandleW(L"LocalStartupExperiment.dll"),
              "all first-show cases complete without loading the experimental API interceptor");
    std::cout << "checks=" << checks << "; failures=" << failures << "; compositor-frames-verified=false" << std::endl;
    targetLog.flush();
    SetEvent(done);
    if (WaitForSingleObject(stop, 8000) != WAIT_OBJECT_0)
        return 5;
    if (messageTransport) {
        Traits revoked{};
        auto window = CreateWindowW(target.lpszClassName, L"After synchronous watch revocation", WS_OVERLAPPEDWINDOW,
                                    40, 40, 300, 200, nullptr, nullptr, instance, &revoked);
        Check(window && !GetPropW(window, styler::OwnerProperty) && !GetPropW(window, styler::RequestProperty),
              "a new HWND remains unmodified after the real Session revokes both startup transports");
        if (window)
            DestroyWindow(window);
        std::cout << "post-revocation-checks=" << checks << "; failures=" << failures << std::endl;
        targetLog.flush();
    }

    CloseHandle(ready);
    CloseHandle(start);
    CloseHandle(done);
    CloseHandle(stop);
    UnregisterClassW(target.lpszClassName, instance);
    return failures ? 1 : 0;
}
int StartupControl(const wchar_t *report) {
    std::ofstream log(std::filesystem::path(report), std::ios::trunc);
    struct Redirect {
        std::streambuf *old;
        ~Redirect() {
            std::cout.rdbuf(old);
        }
    } redirect{std::cout.rdbuf(log.rdbuf())};
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto old = GetThreadDesktop(GetCurrentThreadId());
    auto name = std::wstring(styler::StartupTestDesktopPrefix) + L"no-injection-control-" +
                std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!Check(desktop && SetThreadDesktop(desktop), "enter a private desktop without loading any injection DLL"))
        return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW target{};
    target.hInstance = instance;
    target.lpfnWndProc = Target;
    target.lpszClassName = L"WindowChanger.LocalRoute.Control";
    RegisterClassW(&target);
    auto exercise = [&] {
        for (bool frameless : {false, true})
            for (unsigned mode = 0; mode < 3; ++mode) {
                Traits traits{frameless, mode == 1};
                const auto begin = GetTickCount64();
                auto window = CreateWindowW(target.lpszClassName, mode == 2 ? L"" : L"Uninjected control type",
                                            (frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : WS_OVERLAPPEDWINDOW) |
                                                (mode == 0 ? WS_VISIBLE : 0),
                                            40, 40, 600, 360, nullptr, nullptr, instance, &traits);
                if (!Check(window != nullptr, "create the same original application window without injection"))
                    continue;
                if (mode == 2)
                    SetWindowTextW(window, L"Uninjected title before show");
                std::cout << "control-gui-thread=" << GetCurrentThreadId() << "; frameless=" << frameless
                          << "; mode=" << mode << "; creation-ms=" << GetTickCount64() - begin << std::endl;
                if (!IsWindowVisible(window))
                    ShowWindow(window, SW_SHOWNOACTIVATE);
                UpdateWindow(window);
                Pump();
                Check(!GetPropW(window, styler::OwnerProperty) &&
                          GetPropW(window, L"LocalRoute.FirstShow") == reinterpret_cast<HANDLE>(1),
                      "the control has original first-show behavior and no injected owner");
                DestroyWindow(window);
            }
    };
    exercise();
    std::atomic<bool> done{};
    std::thread future([&] {
        Check(SetThreadDesktop(desktop) != FALSE, "new control GUI thread enters the same private desktop");
        exercise();
        done = true;
    });
    while (!done) {
        Pump();
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    future.join();
    UnregisterClassW(target.lpszClassName, instance);
    Check(SetThreadDesktop(old) && CloseDesktop(desktop), "release only the private control desktop");
    std::cout << "checks=" << checks << "; failures=" << failures << "; no-injection-control=true" << std::endl;
    return failures ? 1 : 0;
}
int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--no-injection-control"))
        return StartupControl(argv[2]);
    if (argc > 1 && !wcscmp(argv[1], L"--external-target"))
        return ExternalTarget(argc, argv);
    if (argc != 3)
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto originalDesktop = GetThreadDesktop(GetCurrentThreadId());
    const auto desktopName =
        std::wstring(styler::StartupTestDesktopPrefix) + L"local-route-" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(desktopName.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!Check(desktop && SetThreadDesktop(desktop),
               "enter an owned private desktop without changing the user's visible desktop"))
        return 1;
    auto module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto dispatch = module ? reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "MacdowsStartupBridge")) : nullptr;
    if (!dispatch && module)
        dispatch = reinterpret_cast<WINEVENTPROC>(GetProcAddress(module, "_MacdowsStartupBridge@28"));
    if (!Check(dispatch != nullptr, "load the real bridge callback"))
        return 1;
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW host{}, target{};
    host.hInstance = target.hInstance = instance;
    host.lpfnWndProc = DefWindowProcW;
    target.lpfnWndProc = Target;
    host.lpszClassName = styler::HostClass;
    target.lpszClassName = L"WindowChanger.LocalRoute.TypeFixture";
    RegisterClassW(&host);
    RegisterClassW(&target);
    auto owner = CreateWindowW(host.lpszClassName, L"Owned local route controller", 0, 0, 0, 0, 0, nullptr, nullptr,
                               instance, nullptr);
    const auto policyKey = reinterpret_cast<HWINEVENTHOOK>(static_cast<UINT_PTR>(GetCurrentProcessId()) + 0x70000);
    Section bridgeSection, styleSection;
    if (!Check(owner &&
                   bridgeSection.Create(styler::startup_bridge::PolicyName(policyKey),
                                        sizeof(styler::startup_bridge::Policy)) &&
                   styleSection.Create(styler::StartupPolicyName(policyKey), sizeof(styler::StartupPolicy)),
               "publish isolated targeted policies for actual style dispatch"))
        return 1;
    auto bridge = new (bridgeSection.view) styler::startup_bridge::Policy;
    bridge->owner = owner;
    bridge->targetPid = GetCurrentProcessId();
    auto path = std::filesystem::absolute(argv[2]).wstring();
    if (path.size() >= std::size(bridge->implementation))
        return 2;
    std::copy_n(path.c_str(), path.size() + 1, bridge->implementation);
    auto policy = new (styleSection.view) styler::StartupPolicy{};
    policy->owner = owner;
    policy->targetPid = GetCurrentProcessId();
    auto rules = [&](bool inject) {
        std::vector<styler::settings::WindowRule> list(1);
        list[0].inject = inject;
        const auto text = styler::settings::EncodeRules(list);
        policy->ruleLength = static_cast<DWORD>(text.size());
        std::copy_n(text.c_str(), text.size() + 1, policy->rules);
    };
    auto publish = [&](bool enabled) {
        for (const auto event : styler::StartupEvents)
            if (enabled)
                SetPropW(owner, styler::StartupHookProperty(event), policyKey);
            else
                RemovePropW(owner, styler::StartupHookProperty(event));
    };
    auto detach = [&](HWND window) {
        Check(SendMessageW(window, styler::DetachMessage(), reinterpret_cast<WPARAM>(owner), 0) ==
                      styler::Acknowledged &&
                  !GetPropW(window, styler::OwnerProperty),
              "detach a locally prepared window without stale ownership");
    };
    rules(true);
    publish(true);
    auto exercise = [&] {
        styler::startup_bridge::LocalThreadRoute route(dispatch, policyKey);
        if (!Check(route.Ready(), "install real process-local pre/post message hooks with no module registration")) {
            std::cout << "local-route-error=" << route.Error() << std::endl;
            return;
        }
        for (const bool frameless : {false, true}) {
            for (unsigned mode = 0; mode < 7; ++mode) {
                const bool appRole = mode >= 4;
                Traits traits{frameless, mode == 2 || mode == 6};
                const DWORD frame = mode == 3 ? WS_CAPTION | WS_THICKFRAME : WS_OVERLAPPEDWINDOW;
                const auto style = (frameless ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU : frame) |
                                   (mode == 1 || mode == 5 ? WS_VISIBLE : 0);
                std::cout << "thread=" << GetCurrentThreadId() << "; frameless=" << frameless << "; mode=" << mode
                          << std::endl;
                auto window = CreateWindowExW(appRole ? WS_EX_APPWINDOW : 0, target.lpszClassName,
                                              mode >= 3 ? L"" : L"Generic startup type", style, 40, 40, 600, 360,
                                              nullptr, nullptr, instance, &traits);
                if (!Check(window != nullptr, "create a window through the application's ordinary API"))
                    continue;
                if (mode == 3) {
                    Check(!GetPropW(window, styler::OwnerProperty), "an untitled hidden window remains unchanged");
                    SetWindowTextW(window, L"Generic title assigned before show");
                }
                Check(GetPropW(window, styler::OwnerProperty) == owner &&
                          GetPropW(window, styler::AttachTimingProperty) == reinterpret_cast<HANDLE>(1),
                      "ordinary creation or title return synchronously completes hidden attachment");
                if (appRole)
                    Check(GetWindowTextLengthW(window) == 0,
                          "explicit application identity permits preparation without inventing a title");
                if (!IsWindowVisible(window))
                    ShowWindow(window, SW_SHOWNOACTIVATE);
                UpdateWindow(window);
                Pump();
                if (appRole)
                    Check(GetWindowTextLengthW(window) == 0 &&
                              (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_APPWINDOW) &&
                              SendMessageW(window, styler::DiagnosticMessage(),
                                           static_cast<WPARAM>(styler::Metric::CaptionPaints), 0) > 0,
                          "the still-untitled application renders controls while retaining its declared role");
                Check(GetPropW(window, L"LocalRoute.FirstShow") == reinterpret_cast<HANDLE>(2) &&
                          GetPropW(window, L"LocalRoute.FirstPaint") == reinterpret_cast<HANDLE>(2),
                      "the original window procedure observes ownership at its first show and visible paint");
                Check(GetPropW(window, styler::AdapterProperty) ==
                          reinterpret_cast<HANDLE>(frameless ? styler::Adapter::Extended : styler::Adapter::Native),
                      "actual non-client geometry selects the universal backend");
                detach(window);
                RECT restored{};
                GetWindowRect(window, &restored);
                Check(EqualRect(&restored, &traits.original) &&
                          (GetWindowLongPtrW(window, GWL_STYLE) & ~WS_VISIBLE) == (traits.style & ~WS_VISIBLE),
                      "restoration preserves exact original bounds and application style bits");
                DestroyWindow(window);
            }
        }
        Traits clientDrawn{true};
        const auto withoutNativeCaption = CreateWindowExW(0, target.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 40, 40,
                                                          600, 360, nullptr, nullptr, instance, &clientDrawn);
        Check(withoutNativeCaption && !GetPropW(withoutNativeCaption, styler::OwnerProperty),
              "caption flags alone do not qualify an untitled window with an entirely client-drawn frame");
        if (withoutNativeCaption)
            DestroyWindow(withoutNativeCaption);

        alignas(DWORD) struct Template {
            DLGTEMPLATE dialog;
            WORD menu, cls, title;
        } dialog{};
        dialog.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_MODALFRAME;
        dialog.dialog.cx = 250;
        dialog.dialog.cy = 140;
        auto window = CreateDialogIndirectParamW(instance, &dialog.dialog, nullptr, Dialog, 0);
        if (Check(window != nullptr, "create an untitled dialog through USER32")) {
            UpdateWindow(window);
            Pump();
            Check(GetWindowTextLengthW(window) == 0 && GetPropW(window, styler::OwnerProperty) == owner &&
                      GetPropW(window, styler::AdapterProperty) == reinterpret_cast<HANDLE>(styler::Adapter::Native) &&
                      GetPropW(window, L"LocalRoute.FirstShow") == reinterpret_cast<HANDLE>(2),
                  "untitled native dialog is prepared before its first-show handler without adding title text");

            RECT client{}, outer{};
            styler::GetScreenClientRect(window, client);
            GetWindowRect(window, &outer);
            const auto dpi = GetDpiForWindow(window);
            const auto button =
                styler::chrome::CaptionButtonBounds({client.left, outer.top, client.right, client.top}, dpi, 0);
            const auto center = [&](styler::Metric metric) {
                return static_cast<LONG>(
                    SendMessageW(window, styler::DiagnosticMessage(), static_cast<WPARAM>(metric), 0));
            };
            const auto x = center(styler::Metric::ButtonCenterX);
            const auto y = center(styler::Metric::ButtonCenterY);
            const auto point = MAKELPARAM(x, y);
            const bool closeHit = SendMessageW(window, WM_NCHITTEST, 0, point) == HTCLOSE;
            Check(x == (button.left + button.right) / 2 && y >= outer.top && y < client.top && closeHit,
                  "close sits at the physical left of the original native caption");
            const auto trailingClose = [&] {
                for (LONG sample = (client.left + client.right) / 2; sample < client.right; ++sample)
                    if (SendMessageW(window, WM_NCHITTEST, 0, MAKELPARAM(sample, y)) == HTCLOSE)
                        return true;
                return false;
            };
            Check(!trailingClose(), "the original right-side close command is disabled");
            if (closeHit) {
                SendMessageW(window, WM_NCLBUTTONDOWN, HTCLOSE, point);
                SendMessageW(window, WM_NCLBUTTONUP, HTCLOSE, point);
                Pump();
            }
            Check(GetPropW(window, L"LocalRoute.DialogClose") != nullptr,
                  "left button invokes the application's dialog close handler");
            detach(window);
            RECT restored{};
            Check(styler::GetScreenClientRect(window, restored) && EqualRect(&restored, &client) && trailingClose(),
                  "detaching restores the native close hit and retains client geometry");
            DestroyWindow(window);
        }
    };
    exercise();
    std::atomic<bool> done{};
    std::thread other([&] {
        if (Check(SetThreadDesktop(desktop) != FALSE, "the second GUI thread enters the same owned test desktop"))
            exercise();
        done = true;
    });
    while (!done) {
        Pump();
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
    other.join();
    // A worker in an injected module must be able to prepare an existing GUI
    // thread before a gate is released, without a new global hook-module slot.
    auto installed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const auto guiThread = GetCurrentThreadId();
    std::atomic<bool> workerReady{};
    std::atomic<DWORD> workerError{};
    std::thread installer([&] {
        if (!SetThreadDesktop(desktop)) {
            workerError = GetLastError();
            SetEvent(installed);
            return;
        }
        styler::startup_bridge::LocalThreadRoute route(dispatch, policyKey, guiThread);
        workerReady = route.Ready();
        workerError = route.Error();
        SetEvent(installed);
        WaitForSingleObject(stop, 5000);
    });
    Check(WaitForSingleObject(installed, 2000) == WAIT_OBJECT_0 && workerReady,
          "an in-process worker can install on a different existing GUI thread");
    if (!workerReady)
        std::cout << "worker-install-error=" << workerError << std::endl;
    {
        Traits traits{};
        rules(false);
        auto window = CreateWindowW(target.lpszClassName, L"Disabled global rule", WS_OVERLAPPEDWINDOW, 40, 40, 600,
                                    360, nullptr, nullptr, instance, &traits);
        Check(window && !GetPropW(window, styler::OwnerProperty),
              "local message injection respects disabled generic rules");
        if (window)
            DestroyWindow(window);
        rules(true);
        window = CreateWindowW(target.lpszClassName, L"Worker-installed startup", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40,
                               40, 600, 360, nullptr, nullptr, instance, &traits);
        Check(window && GetPropW(window, styler::OwnerProperty) == owner &&
                  GetPropW(window, L"LocalRoute.FirstShow") == reinterpret_cast<HANDLE>(2),
              "worker-installed local hooks style an immediate first show synchronously");
        if (window) {
            detach(window);
            DestroyWindow(window);
        }
        publish(false);
        window = CreateWindowW(target.lpszClassName, L"Revoked local policy", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40,
                               600, 360, nullptr, nullptr, instance, &traits);
        Check(window && !GetPropW(window, styler::OwnerProperty),
              "revocation stops a still-installed worker route immediately");
        if (window)
            DestroyWindow(window);
    }
    SetEvent(stop);
    installer.join();
    CloseHandle(installed);
    CloseHandle(stop);
    publish(true);
    Traits traits{};
    auto window = CreateWindowW(target.lpszClassName, L"After local route removal", WS_OVERLAPPEDWINDOW, 40, 40, 600,
                                360, nullptr, nullptr, instance, &traits);
    Check(window && !GetPropW(window, styler::OwnerProperty),
          "removing local hooks ends automatic dispatch on that GUI thread");
    if (window)
        DestroyWindow(window);
    publish(false);
    DestroyWindow(owner);
    Pump();
    UnregisterClassW(target.lpszClassName, instance);
    UnregisterClassW(host.lpszClassName, instance);
    FreeLibrary(module);
    Check(SetThreadDesktop(originalDesktop) && CloseDesktop(desktop), "release only the owned test desktop");
    std::cout << "checks=" << checks << "; failures=" << failures << "; compositor-frames-verified=false" << std::endl;
    return failures ? 1 : 0;
}
