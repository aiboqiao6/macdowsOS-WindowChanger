#include <windows.h>
#include <commctrl.h>
#include <winrt/base.h>
#include <cstdio>
// Simulate the desktop rejecting registration without changing USER32
// or the adapter. The fallback and all child creation still run normally.
namespace {
bool rejectEventModule{};
HWINEVENTHOOK WINAPI FixtureWinEvent(DWORD first, DWORD last, HMODULE module, WINEVENTPROC proc, DWORD pid, DWORD tid,
                                     DWORD flags) {
    if (!rejectEventModule)
        return SetWinEventHook(first, last, module, proc, pid, tid, flags);
    SetLastError(ERROR_MOD_NOT_FOUND);
    return nullptr;
}
} // namespace
#define WINDOWCHANGER_CAPTION_TEST
#define SetWinEventHook FixtureWinEvent
#include "winui3-caption-buttons.h"
#undef SetWinEventHook
#undef WINDOWCHANGER_CAPTION_TEST

namespace {
NativeCaptionButtons buttons, peerButtons;
int notices{}, silentClaims{};
int claimed{}, errors{}, shows{}, captionLeaks{}, rewriteCalls{};
bool rebuild{}, releaseInCallback{}, revive{}, refuseCreate{};
int positionCalls{};
bool overrideMaximum{}, dropWhileSizing{};
LRESULT CALLBACK CaptionGuard(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    if (m == WM_GETMINMAXINFO && l)
        return buttons.frame.AfterLimits(h, w, l, CaptionGuard, id, data);
    if (m == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l)
        return NativeCaptionFrame::AfterStyle(h, w, l, CaptionGuard, id, data,
                                              [](STYLESTRUCT &style) { buttons.GuardRefresh(style); });
    return buttons.frame.Route(
        h, m, w, l, [&] { return DefSubclassProc(h, m, w, l); },
        [&] {
            DWORD_PTR value{};
            return GetWindowSubclass(h, CaptionGuard, id, &value) && value == data;
        });
}
bool probeInput{};
LRESULT CALLBACK Parent(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (probeInput && m == WM_NCHITTEST)
        return HTCLOSE;
    if (probeInput && m == WM_NCLBUTTONUP)
        return 17;
    if (m == WM_GETMINMAXINFO && l) {
        if (overrideMaximum) {
            auto &limits = *reinterpret_cast<MINMAXINFO *>(l);
            limits.ptMaxSize = {905, 705};
            limits.ptMaxPosition = {5, 7};
            limits.ptMaxTrackSize = {1250, 905};
            return 0;
        }
        if (dropWhileSizing)
            RemoveWindowSubclass(h, CaptionGuard, 1);
    }
    if (rebuild && (m == WM_STYLECHANGING || m == WM_STYLECHANGED) && w == WPARAM(GWL_STYLE) && l) {
        auto &change = *reinterpret_cast<STYLESTRUCT *>(l);
        if (m == WM_STYLECHANGING) {
            ++rewriteCalls;
            // A framework can restore the entire title while changing
            // independent flags in its own handler, after the subclass.
            change.styleNew = (change.styleNew | WS_CAPTION) & ~WS_MAXIMIZEBOX;
            if (releaseInCallback)
                RemoveWindowSubclass(h, CaptionGuard, 1);
        } else if (m == WM_STYLECHANGED && (change.styleNew & WS_CAPTION) == WS_CAPTION)
            ++captionLeaks;
    }
    if (m == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE && buttons.IsReplacement(reinterpret_cast<HWND>(l))) {
        try {
            buttons.Suppress(reinterpret_cast<HWND>(l));
            if (buttons.child == reinterpret_cast<HWND>(l) && buttons.Hidden())
                ++claimed;
            else
                ++errors;
        } catch (...) {
            ++errors;
        }
    }
    return DefWindowProcW(h, m, w, l);
}
LRESULT CALLBACK Child(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CREATE && refuseCreate)
        return -1;
    if (revive && m == WM_WINDOWPOSCHANGING && l) {
        ++positionCalls;
        if (releaseInCallback) {
            revive = false;
            buttons.Restore();
        }
        reinterpret_cast<WINDOWPOS *>(l)->flags |= SWP_SHOWWINDOW;
    }
    if (rebuild && m == WM_STYLECHANGING && w == WPARAM(GWL_STYLE) && l) {
        auto &style = reinterpret_cast<STYLESTRUCT *>(l)->styleNew;
        style = (style | WS_VISIBLE | WS_CLIPSIBLINGS) & ~WS_DISABLED;
    }
    if (m == WM_WINDOWPOSCHANGED && (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW))
        ++shows;
    return DefWindowProcW(h, m, w, l);
}
void Check(bool ok, char const *label) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    std::fflush(stdout);
    if (!ok)
        winrt::throw_hresult(E_FAIL);
}
} // namespace

extern "C" __declspec(dllexport) int RunCaptionChildTests() try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto module = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.lpfnWndProc = Child;
    wc.lpszClassName = NativeCaptionButtons::ClassName;
    winrt::check_bool(RegisterClassW(&wc));
    wc.lpfnWndProc = Parent;
    wc.lpszClassName = L"CaptionChildFixture";
    winrt::check_bool(RegisterClassW(&wc));
    auto parent = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 320, 160, nullptr, nullptr,
                                  module, nullptr);
    winrt::check_bool(parent != nullptr);
    buttons.parent = parent;
    winrt::check_bool(SetWindowSubclass(parent, CaptionGuard, 1, DWORD_PTR(&buttons)));
    auto add = [=](HWND owner, LPCWSTR type, DWORD flags, DWORD extended = 0) {
        auto window =
            CreateWindowExW(extended, type, L"", WS_CHILD | flags, 0, 0, 80, 24, owner, nullptr, module, nullptr);
        winrt::check_bool(window != nullptr);
        return window;
    };
    // Match StandardTitle::Suppress when the renderer is created lazily.
    if (!buttons.Hidden())
        buttons.Suppress();
    auto lazy = add(parent, buttons.ClassName, WS_VISIBLE);
    bool lazyOk = !errors && claimed == 1 && !shows && buttons.Hidden();
    std::printf("lazy claimed=%d shows=%d errors=%d\n", claimed, shows, errors);
    buttons.Restore();
    DestroyWindow(lazy);
    claimed = shows = errors = 0;
    auto first = add(parent, buttons.ClassName, WS_VISIBLE);
    Check(!claimed && IsWindowVisible(first) && IsWindowEnabled(first), "before layout original usable");
    buttons.Suppress();
    Check(buttons.Hidden(), "initial renderer hidden and disabled");
    shows = 0;
    auto early = add(parent, buttons.ClassName, WS_VISIBLE);
    std::printf("overlap claimed=%d shows=%d errors=%d\n", claimed, shows, errors);
    Check(lazyOk && !errors && claimed == 1 && !shows && buttons.Hidden() && !IsWindowVisible(first) &&
              !IsWindowEnabled(first) && !IsWindowVisible(early) && !IsWindowEnabled(early),
          "lazy and overlapping creation before show");
    DestroyWindow(first);
    Check(buttons.Hidden() && !IsWindowVisible(early), "retired renderer destruction keeps new one suppressed");
    auto next = add(parent, buttons.ClassName, WS_DISABLED);
    buttons.Restore();
    Check(IsWindowVisible(early) && IsWindowEnabled(early) && !IsWindowVisible(next) && !IsWindowEnabled(next),
          "restore both overlapping renderers independently");
    bool refused = false;
    try {
        buttons.Suppress();
    } catch (winrt::hresult_error const &) {
        refused = true;
    }
    Check(refused && !buttons.active && IsWindowVisible(early), "ambiguous initial pair stays untouched");
    DestroyWindow(early);
    DestroyWindow(next);
    claimed = shows = errors = 0;
    buttons.Suppress();
    auto ordinary = add(parent, L"BUTTON", WS_VISIBLE);
    auto nested = add(ordinary, buttons.ClassName, WS_VISIBLE);
    Check(!claimed && IsWindowVisible(ordinary) && IsWindowEnabled(ordinary) && IsWindowVisible(nested) &&
              IsWindowEnabled(nested),
          "unrelated and nested controls unchanged");
    shows = 0;
    auto second = add(parent, buttons.ClassName, WS_VISIBLE);
    Check(!errors && claimed == 1 && buttons.Hidden() && !shows, "replacement suppressed before first show");
    DWORD_PTR original{};
    Check(buttons.Owned(second, original) && (original & WS_VISIBLE), "initial show saved before later style edits");
    EnableWindow(second, TRUE);
    ShowWindow(second, SW_SHOWNA);
    Check(buttons.Hidden() && !shows, "replacement resists show and enable");
    buttons.Restore();
    Check(IsWindowVisible(second) && IsWindowEnabled(second), "restore replacement visibility and enablement");
    DestroyWindow(second);
    buttons.Suppress();
    auto third = add(parent, buttons.ClassName, WS_DISABLED);
    Check(!errors && claimed == 2 && buttons.Hidden(), "late initially disabled renderer");
    buttons.Restore();
    Check(!IsWindowVisible(third) && !IsWindowEnabled(third), "preserve originally hidden disabled state");
    DestroyWindow(third);
    // Windows omits WM_PARENTNOTIFY for a child with this extended style.
    // Observe actual show commits, not just final visibility after dispatch.
    CaptionCreationEvents events, peerEvents;
    auto observe = [](HWND frame, HWND candidate) noexcept {
        ++notices;
        auto &target = frame == buttons.parent ? buttons : peerButtons;
        if (frame != target.parent || !target.IsReplacement(candidate))
            return;
        try {
            target.Suppress(candidate);
            ++silentClaims;
        } catch (...) {
            ++errors;
        }
    };
    rejectEventModule = wcsstr(GetCommandLineW(), L"--local-create") != nullptr;
    events.Start(observe);
    events.Start(observe);
    if (rejectEventModule)
        Check(CaptionCreationEvents::UsingCreateReturn(), "module error uses local creation");
    buttons.Suppress();
    std::printf("creation observer=%s\n", CaptionCreationEvents::UsingCreateReturn() ? "WM_CREATE" : "WinEvent");
    if (CaptionCreationEvents::UsingCreateReturn()) {
        refuseCreate = true;
        auto failed = CreateWindowExW(WS_EX_NOPARENTNOTIFY, buttons.ClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1,
                                      parent, nullptr, module, nullptr);
        refuseCreate = false;
        Check(!failed && !silentClaims && !errors && buttons.Hidden(), "failed child creation ignored");
    }
    shows = 0;
    auto silent = add(parent, buttons.ClassName, WS_VISIBLE, WS_EX_NOPARENTNOTIFY);
    std::printf("no parent notice claimed=%d shows=%d visible=%d enabled=%d\n", silentClaims, shows,
                IsWindowVisible(silent), IsWindowEnabled(silent));
    Check(claimed == 2 && silentClaims == 1 && !shows && !errors && !IsWindowVisible(silent) &&
              !IsWindowEnabled(silent) && buttons.Hidden() && buttons.Owned(silent, original) &&
              (original & WS_VISIBLE),
          "renderer without parent notification suppressed before first show");
    EnableWindow(silent, TRUE);
    ShowWindow(silent, SW_SHOWNA);
    auto overlap = add(parent, buttons.ClassName, WS_DISABLED, WS_EX_NOPARENTNOTIFY);
    Check(silentClaims == 2 && !errors && !shows && buttons.Hidden() && !IsWindowEnabled(overlap),
          "silent overlapping replacements reject reactivation");
    auto peer = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 320, 160, nullptr, nullptr,
                                module, nullptr);
    winrt::check_bool(peer != nullptr);
    auto unmanaged = add(peer, buttons.ClassName, WS_VISIBLE, WS_EX_NOPARENTNOTIFY);
    auto foreign = add(parent, L"BUTTON", WS_VISIBLE, WS_EX_NOPARENTNOTIFY);
    auto deep = add(foreign, buttons.ClassName, WS_VISIBLE, WS_EX_NOPARENTNOTIFY);
    Check(silentClaims == 2 && IsWindowEnabled(unmanaged) && IsWindowVisible(unmanaged) && IsWindowEnabled(foreign) &&
              IsWindowVisible(foreign) && IsWindowEnabled(deep) && IsWindowVisible(deep),
          "silent business controls, descendants and unregistered frame untouched");
    DestroyWindow(unmanaged);
    peerButtons.parent = peer;
    peerEvents.Start(observe);
    peerButtons.Suppress();
    events.Stop();
    buttons.Restore();
    Check(IsWindowVisible(silent) && IsWindowEnabled(silent) && !IsWindowVisible(overlap) && !IsWindowEnabled(overlap),
          "silent overlapping renderers handed back with independent state");
    DestroyWindow(silent);
    DestroyWindow(overlap);
    shows = 0;
    auto another = add(peer, buttons.ClassName, WS_VISIBLE | WS_DISABLED, WS_EX_NOPARENTNOTIFY);
    Check(silentClaims == 3 && !shows && !errors && peerButtons.Hidden(),
          "second frame stays protected after the first frame leaves");
    peerEvents.Stop();
    peerButtons.Restore();
    Check(IsWindowVisible(another) && !IsWindowEnabled(another), "original disabled state survives first show");
    const auto previous = notices;
    auto afterStop = add(peer, buttons.ClassName, WS_VISIBLE, WS_EX_NOPARENTNOTIFY);
    Check(notices == previous && IsWindowVisible(afterStop) && IsWindowEnabled(afterStop),
          "last frame releases creation observer");
    DestroyWindow(peer);
    DestroyWindow(foreign);
    auto last = add(parent, buttons.ClassName, WS_VISIBLE);
    Check(claimed == 2 && IsWindowVisible(last) && IsWindowEnabled(last),
          "detached parent leaves later children alone");
    // Begin without a title. Keep command flags, accept a host border
    // removal, and only restore a frame that the host still wants.
    auto style = [parent] { return DWORD(GetWindowLongW(parent, GWL_STYLE)); };
    const auto bare = style() & ~WS_CAPTION;
    const auto full = bare | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    buttons.Suppress();
    buttons.RetireProxy();
    SetWindowLongW(parent, GWL_STYLE, LONG(full));
    Check(style() == (full & ~WS_DLGFRAME) && buttons.Hidden() && GetSystemMenu(parent, FALSE),
          "first native caption suppressed with menu and commands preserved");
    probeInput = true;
    Check(SendMessageW(parent, WM_NCHITTEST, 0, 0) == HTCAPTION &&
              SendMessageW(parent, WM_NCLBUTTONUP, HTCLOSE, 0) == 0 &&
              SendMessageW(parent, WM_NCLBUTTONUP, HTHELP, 0) == 17,
          "retired title hit and stale click blocked, help retained");
    TITLEBARINFOEX info{sizeof(info)};
    SendMessageW(parent, WM_GETTITLEBARINFOEX, 0, LPARAM(&info));
    for (int index : {2, 3, 5})
        Check(IsRectEmpty(&info.rgrect[index]) &&
                  info.rgstate[index] == (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE),
              "hidden and disabled native provider");
    auto bounds = [&](bool retired) {
        RECT native{11, 12, 13, 14}, routed = native;
        const auto system = DwmGetWindowAttribute(parent, DWMWA_CAPTION_BUTTON_BOUNDS, &native, sizeof(native));
        SetLastError(4242);
        const auto result =
            styler::DwmCaption::GetAttribute(parent, DWMWA_CAPTION_BUTTON_BOUNDS, &routed, sizeof(routed));
        if (retired)
            Check(result == S_OK && GetLastError() == 4242 && !routed.left && !routed.right && !routed.top &&
                      !routed.bottom,
                  "retired caption has no compositor button rectangle");
        else
            Check(system == result && (FAILED(system) || EqualRect(&native, &routed)),
                  "released caption reports the compositor result");
    };
    bounds(true);
    LRESULT stale = 77;
    Check(styler::DwmCaption::Dispatch(parent, WM_NCLBUTTONUP, HTCLOSE, 0, &stale) && stale == 0,
          "DWM routing blocks stale button up");
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        !(contrast.dwFlags & HCF_HIGHCONTRASTON) && GetPropW(parent, styler::DwmCaption::borderKey)) {
        COLORREF color = RGB(45, 60, 70), actual{};
        Check(SUCCEEDED(styler::DwmCaption::SetAttribute(parent, DWMWA_BORDER_COLOR, &color, sizeof(color))),
              "border color request accepted");
        SendMessageW(parent, WM_DWMCOLORIZATIONCOLORCHANGED, 0, 0);
        Check(styler::DwmCaption::Requested(parent, actual) && color == actual, "accent preserves border request");
    }
    SetWindowLongW(parent, GWL_STYLE, LONG(bare));
    Check(!GetPropW(parent, styler::DwmCaption::borderKey) && SendMessageW(parent, WM_NCHITTEST, 0, 0) == HTCLOSE &&
              SendMessageW(parent, WM_NCLBUTTONUP, HTCLOSE, 0) == 17,
          "frame withdrawal immediately returns DWM and native input");
    bounds(false);
    Check(!styler::DwmCaption::Retired(parent), "released caption no longer intercepts DWM");
    probeInput = false;
    buttons.Restore();
    Check(style() == bare && IsWindowVisible(last) && IsWindowEnabled(last),
          "release respects host removal of the entire frame");
    buttons.Suppress();
    buttons.RetireProxy();
    SetWindowLongW(parent, GWL_STYLE, LONG(full));
    SetWindowLongW(parent, GWL_STYLE, LONG(bare));
    auto updated = full & ~WS_MAXIMIZEBOX;
    SetWindowLongW(parent, GWL_STYLE, LONG(updated));
    Check(style() == (updated & ~WS_DLGFRAME) && buttons.Hidden(),
          "returning caption suppressed in the original style write");
    buttons.Restore();
    Check(style() == updated, "release keeps the latest command flags");
    SetWindowLongW(parent, GWL_STYLE, LONG(bare));
    SetWindowLongW(parent, GWL_EXSTYLE, GetWindowLongW(parent, GWL_EXSTYLE) | WS_EX_CONTEXTHELP);
    buttons.Suppress();
    buttons.RetireProxy();
    auto help = bare | WS_CAPTION | WS_SYSMENU;
    SetWindowLongW(parent, GWL_STYLE, LONG(help));
    Check(style() == help, "context help caption remains available");
    buttons.Restore();
    SetWindowLongW(parent, GWL_EXSTYLE, GetWindowLongW(parent, GWL_EXSTYLE) & ~WS_EX_CONTEXTHELP);
    SetWindowLongW(parent, GWL_STYLE, LONG(full));
    buttons.Suppress();
    buttons.RetireProxy();
    rebuild = true;
    SetWindowLongW(parent, GWL_STYLE, LONG(bare | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
    const bool guarded = style() == (updated & ~WS_DLGFRAME) && rewriteCalls == 1 && !captionLeaks;
    SetWindowLongW(last, GWL_STYLE, GetWindowLongW(last, GWL_STYLE) | WS_VISIBLE);
    const auto childStyle = DWORD(GetWindowLongW(last, GWL_STYLE));
    std::printf("host rewrites=%d old title exposures=%d parent=%08lX child=%08lX\n", rewriteCalls, captionLeaks,
                style(), childStyle);
    Check(guarded, "host-completed caption never published, maximize change preserved");
    Check(buttons.Hidden() && (childStyle & WS_CLIPSIBLINGS),
          "recreated renderer cannot reinstate its own visibility and input");
    shows = 0;
    revive = true;
    constexpr UINT showOnly = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW;
    winrt::check_bool(SetWindowPos(last, nullptr, 0, 0, 0, 0, showOnly));
    revive = false;
    std::printf("position rewrites=%d shows=%d child=%08lX\n", positionCalls, shows,
                DWORD(GetWindowLongW(last, GWL_STYLE)));
    Check(positionCalls == 1 && !shows && buttons.Hidden(), "renderer cannot show itself during position change");
    // During the host callback another owner can reclaim the window.
    releaseInCallback = true;
    SetWindowLongW(parent, GWL_STYLE, LONG(full));
    Check(style() == updated && captionLeaks == 1, "synchronous removal leaves host style untouched");
    rebuild = false;
    buttons.Restore();
    Check(IsWindowVisible(last) && IsWindowEnabled(last) && style() == updated,
          "rollback after host rewrite keeps latest flags and restores renderer");
    DestroyWindow(last);
    auto detached = add(parent, buttons.ClassName, 0);
    buttons.Suppress();
    revive = true;
    winrt::check_bool(SetWindowPos(detached, nullptr, 0, 0, 0, 0, showOnly));
    Check(!buttons.active && IsWindowVisible(detached) && IsWindowEnabled(detached),
          "synchronous detach honors the host show request");
    DestroyWindow(parent);
    releaseInCallback = false;
    revive = false;
    MONITORINFO synthetic{sizeof(MONITORINFO), {-1920, -100, 0, 980}, {-1880, -70, 0, 980}, 0};
    MINMAXINFO test{};
    test.ptMaxSize = {1936, 1096};
    test.ptMaxPosition = {-8, -8};
    test.ptMinTrackSize = {120, 80};
    test.ptMaxTrackSize = {4096, 2048};
    Check(NativeCaptionFrame::WorkArea(test, synthetic) && test.ptMaxSize.x == 1896 && test.ptMaxSize.y == 1066 &&
              test.ptMaxPosition.x == 32 && test.ptMaxPosition.y == 22 && test.ptMinTrackSize.x == 120 &&
              test.ptMaxTrackSize.y == 2048,
          "secondary display with left and top reservations keeps resize limits");
    Check(!NativeCaptionFrame::WorkArea(test, synthetic), "do not trim a host-specified maximum twice");
    auto framed = CreateWindowExW(0, wc.lpszClassName, L"Frame check", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                  CW_USEDEFAULT, 620, 420, nullptr, nullptr, module, nullptr);
    winrt::check_bool(framed != nullptr);
    auto maximize = [framed] {
        ShowWindow(framed, SW_MAXIMIZE);
        RECT r{};
        winrt::check_bool(IsZoomed(framed) && GetWindowRect(framed, &r));
        ShowWindow(framed, SW_RESTORE);
        return r;
    };
    const RECT stock = maximize();
    buttons.parent = framed;
    winrt::check_bool(SetWindowSubclass(framed, CaptionGuard, 1, DWORD_PTR(&buttons)));
    buttons.Suppress();
    buttons.RetireProxy();
    const RECT mounted = maximize();
    std::printf("stock=%ldx%ld mounted=%ldx%ld\n", stock.right - stock.left, stock.bottom - stock.top,
                mounted.right - mounted.left, mounted.bottom - mounted.top);
    Check(EqualRect(&stock, &mounted) && buttons.Hidden(), "maximized work area matches the original window");
    overrideMaximum = true;
    SendMessageW(framed, WM_GETMINMAXINFO, 0, LPARAM(&test));
    overrideMaximum = false;
    Check(test.ptMaxSize.x == 905 && test.ptMaxSize.y == 705 && test.ptMaxPosition.x == 5 &&
              test.ptMaxPosition.y == 7 && test.ptMaxTrackSize.x == 1250,
          "preserve host maximum and tracking size");
    dropWhileSizing = true;
    test.ptMaxSize = {GetSystemMetrics(SM_CXSCREEN) + 16, GetSystemMetrics(SM_CYSCREEN) + 16};
    test.ptMaxPosition = {-8, -8};
    const auto before = test.ptMaxSize;
    SendMessageW(framed, WM_GETMINMAXINFO, 0, LPARAM(&test));
    DWORD_PTR saved{};
    Check(!GetWindowSubclass(framed, CaptionGuard, 1, &saved) && test.ptMaxSize.x == before.x &&
              test.ptMaxSize.y == before.y,
          "synchronous release during sizing keeps the host result");
    buttons.Restore();
    DestroyWindow(framed);
    dropWhileSizing = false;
    for (auto flags : {DWORD(WS_OVERLAPPEDWINDOW | WS_POPUP), DWORD(WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX)}) {
        auto doc = CreateWindowExW(0, wc.lpszClassName, L"Caption role", flags, 50, 50, 620, 420, nullptr, nullptr,
                                   module, nullptr);
        winrt::check_bool(doc != nullptr);
        ShowWindow(doc, SW_MAXIMIZE);
        RECT expected{}, actual{};
        winrt::check_bool(GetWindowRect(doc, &expected));
        ShowWindow(doc, SW_RESTORE);
        buttons.parent = doc;
        winrt::check_bool(SetWindowSubclass(doc, CaptionGuard, 1, DWORD_PTR(&buttons)));
        buttons.Suppress();
        buttons.RetireProxy();
        ShowWindow(doc, SW_MAXIMIZE);
        winrt::check_bool(GetWindowRect(doc, &actual));
        Check(EqualRect(&expected, &actual), (flags & WS_POPUP) ? "framed popup follows original work area"
                                                                : "no maximize capability retains original extent");
        buttons.Restore();
        DestroyWindow(doc);
    }
    return 0;
} catch (...) {
    return 1;
}
