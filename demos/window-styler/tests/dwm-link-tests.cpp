#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include <thread>
#include "../dwm-presentation.h"
#include "../native-dwm-caption.h"
#ifdef WINDOWCHANGER_ROUTE_DWM
#error Unexpected source routing
#endif

extern "C" {
__declspec(dllimport) BOOL CaptionMount(HWND, HWND, HWND) noexcept;
__declspec(dllimport) void CaptionReturn(HWND, HWND, HWND) noexcept;
HRESULT ReadOriginalBounds(HWND, RECT *);
BOOL ProcessOriginalPress(HWND, LRESULT *);
__declspec(dllimport) HRESULT ToolkitBounds(HWND, RECT *);
__declspec(dllimport) HRESULT ToolkitExtend(HWND);
__declspec(dllimport) BOOL ToolkitPress(HWND, LRESULT *);
}

static LRESULT CALLBACK RoutedFrame(HWND window, UINT msg, WPARAM w, LPARAM l) {
    LRESULT result{};
    if (DwmDefWindowProc(window, msg, w, l, &result))
        return result;
    return DefWindowProcW(window, msg, w, l);
}

int main() {
    unsigned failures = 0;
    auto check = [&](bool ok, const char *label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        failures += !ok;
    };
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"WindowChanger.Dwm.Link";
    if (!RegisterClassW(&cls))
        return 2;
    HWND frame = CreateWindowW(cls.lpszClassName, L"Frame", WS_OVERLAPPEDWINDOW, 0, 0, 500, 300, nullptr, nullptr,
                               cls.hInstance, nullptr);
    HWND child = CreateWindowW(L"STATIC", L"", WS_VISIBLE | WS_CHILD, 0, 0, 450, 240, frame, nullptr, cls.hInstance, nullptr);
    HWND row = CreateWindowW(L"STATIC", L"", WS_VISIBLE | WS_CHILD, 0, 0, 450, 35, child, nullptr, cls.hInstance, nullptr);
    if (!frame || !child || !row)
        return 3;
    using namespace styler::presentation;
    // The test runs on its own desktop, with a local notification sink.
    cls.lpszClassName = L"Macdows.WindowStyler.Controller.v1";
    if (!RegisterClassW(&cls))
        return 5;
    HWND sink = CreateWindowW(cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    if (!sink || !SetPropW(sink, readyKey, sink))
        return 6;
    check(DesktopMessage() >= 0xc000 && DesktopMessage() != Message() &&
              DesktopMessage() != RegisterWindowMessageW(L"Macdows.WindowChanger.QtFrontend.v1"),
          "desktop presentation is distinct from controller commands");
    check(SetPropW(sink, desktopKey, sink) != FALSE, "desktop hint advertised");
    LRESULT probe{};
    MSG notice{};
    DwmDefWindowProc(frame, WM_SHOWWINDOW, TRUE, 0, &probe);
    ShowWindow(frame, SW_SHOWNORMAL);
    DwmDefWindowProc(child, WM_SHOWWINDOW, TRUE, 0, &probe);
    check(!PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE), "hidden and child windows do not publish");
    DwmDefWindowProc(frame, WM_SHOWWINDOW, TRUE, 0, &probe);
    DwmDefWindowProc(frame, WM_NCACTIVATE, TRUE, 0, &probe);
    check(PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) &&
              notice.wParam == GetCurrentProcessId() && HWND(notice.lParam) == frame && GetPropW(frame, sentKey) == sink,
          "DWM publishes visible host identity");
    check(!PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE), "activation does not duplicate delivery");
    check(!PeekMessageW(&notice, sink, DesktopMessage(), DesktopMessage(), PM_REMOVE),
          "same privilege does not duplicate the notification on the desktop route");
    RemovePropW(sink, desktopKey);
    RECT late{};
    check(SUCCEEDED(ToolkitBounds(frame, &late)) && !IsRectEmpty(&late) &&
              PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) && HWND(notice.lParam) == frame &&
              GetPropW(frame, measuredKey) == sink, "first measured bounds advance an early show");
    check(SUCCEEDED(ReadOriginalBounds(frame, &late)) &&
              !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE), "late bounds shared across modules");
    DestroyWindow(sink);
    sink = CreateWindowW(cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    if (!sink || !SetPropW(sink, readyKey, sink))
        return 7;
    MARGINS margins{};
    check(SUCCEEDED(DwmExtendFrameIntoClientArea(frame, &margins)) &&
          PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) && HWND(notice.lParam) == frame &&
          GetPropW(frame, sentKey) == sink, "frame extension reaches restarted controller");
    check(!GetPropW(frame, measuredKey), "controller restart clears previous measurement");
    Rearm(frame);
    RECT discovered{};
    check(SUCCEEDED(ToolkitBounds(frame, &discovered)) && !IsRectEmpty(&discovered) &&
          PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) && HWND(notice.lParam) == frame,
          "toolkit caption query publishes visible frame");
    check(SUCCEEDED(ReadOriginalBounds(frame, &discovered)) &&
          !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE), "shared publication across modules");
    const auto oneNotice = [&](HWND expected) {
        return PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) &&
               notice.wParam == GetCurrentProcessId() && HWND(notice.lParam) == expected &&
               GetPropW(expected, sentKey) == sink && !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE);
    };
    HWND plugin = CreateWindowW(L"WindowChanger.Dwm.Link", L"", WS_OVERLAPPEDWINDOW, 0, 0, 500, 300,
                                nullptr, nullptr, cls.hInstance, nullptr);
    if (!plugin)
        return 9;
    RECT hiddenBounds{};
    check(SUCCEEDED(ToolkitBounds(plugin, &hiddenBounds)) && !IsRectEmpty(&hiddenBounds),
          "toolkit pre-show query forwarded");
    check(SUCCEEDED(ToolkitExtend(plugin)), "toolkit pre-show style forwarded");
    ShowWindow(plugin, SW_SHOWNOACTIVATE);
    check(!GetPropW(plugin, sentKey) && !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE),
          "unloadable toolkit does not leave callbacks behind");
    DestroyWindow(plugin);
    // Some toolkits initialize only one DWM style after showing a window.
    auto style = [&](DWORD attribute, DWORD value, const char *label) {
        Rearm(frame);
        const auto hr = DwmSetWindowAttribute(frame, attribute, &value, sizeof(value));
        if (hr == E_INVALIDARG && attribute == 38) {
            check(!GetPropW(frame, sentKey), "unsupported backdrop stays silent");
            return;
        }
        check(SUCCEEDED(hr) && oneNotice(frame) && !GetPropW(frame, measuredKey), label);
    };
    style(DWMWA_NCRENDERING_POLICY, DWMNCRP_USEWINDOWSTYLE, "nonclient policy presents once");
    style(33, 0, "corner preference presents once");
    style(36, DWMWA_COLOR_DEFAULT, "caption text color presents once");
    style(38, 0, "backdrop type presents once");
    Rearm(frame);
    UINT thickness{};
    check(SUCCEEDED(DwmGetWindowAttribute(frame, 37, &thickness, sizeof(thickness))) &&
              oneNotice(frame) && !GetPropW(frame, measuredKey), "visible border measurement presents once");
    for (int i = 0; i < 64; ++i) {
        DwmGetWindowAttribute(frame, 37, &thickness, sizeof(thickness));
        const DWORD color = DWMWA_COLOR_DEFAULT;
        DwmSetWindowAttribute(frame, 36, &color, sizeof(color));
    }
    check(!PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) &&
              SUCCEEDED(ToolkitBounds(frame, &discovered)) && oneNotice(frame),
          "style updates preserve one later command measurement");
    Rearm(frame);
    DWORD invalid{};
    check(FAILED(DwmSetWindowAttribute(frame, 33, &invalid, 1)) &&
              FAILED(DwmGetWindowAttribute(frame, 37, &invalid, 1)) &&
              !GetPropW(frame, sentKey) && !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE),
          "failed style requests stay silent");
    // Hosts without a standard caption often only ask for visual bounds.
    Rearm(frame);
    RECT visual{};
    check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &visual, sizeof(visual))) &&
              !IsRectEmpty(&visual) && oneNotice(frame) && !GetPropW(frame, measuredKey),
          "visual frame query alone publishes without spending button measurement");
    for (int i = 0; i < 64; ++i)
        DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &visual, sizeof(visual));
    check(!PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) &&
              SUCCEEDED(ToolkitBounds(frame, &discovered)) && oneNotice(frame),
          "visual bounds are deduplicated across a later button measurement");
    HWND staged = CreateWindowW(L"WindowChanger.Dwm.Link", L"", WS_POPUP | WS_VISIBLE,
                                0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    if (!staged)
        return 8;
    DwmDefWindowProc(staged, WM_SHOWWINDOW, TRUE, 0, &probe);
    check(!GetPropW(staged, sentKey) && !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE),
          "empty visible proxy keeps the first layout available");
    SetWindowPos(staged, nullptr, 0, 0, 480, 240, SWP_NOACTIVATE | SWP_NOZORDER);
    DwmDefWindowProc(staged, WM_SIZE, SIZE_RESTORED, MAKELPARAM(480, 240), &probe);
    check(oneNotice(staged), "first nonempty proxy layout publishes");
    DestroyWindow(staged);
    BOOL cloak = TRUE;
    check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
              IsWindowVisible(frame) && !GetPropW(frame, sentKey) && !GetPropW(frame, measuredKey),
          "DWM cloak retires both marks without a hide");
    DwmDefWindowProc(frame, WM_SIZE, SIZE_RESTORED, 0, &probe);
    DwmDefWindowProc(frame, WM_NCACTIVATE, TRUE, 0, &probe);
    ToolkitBounds(frame, &discovered);
    DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &visual, sizeof(visual));
    check(SUCCEEDED(DwmExtendFrameIntoClientArea(frame, &margins)) &&
              !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE) &&
              !GetPropW(frame, sentKey) && !GetPropW(frame, measuredKey),
          "cloaked layout does not consume the reveal");
    cloak = FALSE;
    check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
              SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
              oneNotice(frame), "DWM reveal without a show publishes once");
    check(SUCCEEDED(ReadOriginalBounds(frame, &discovered)) && oneNotice(frame),
          "revealed frame can report one fresh measurement");
    for (int i = 0; i < 64; ++i) {
        DwmDefWindowProc(frame, WM_SIZE, SIZE_RESTORED, 0, &probe);
        DwmDefWindowProc(frame, WM_NCACTIVATE, TRUE, 0, &probe);
        ToolkitBounds(frame, &discovered);
    }
    check(!PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE), "resize focus and bounds remain silent");
    cls.lpfnWndProc = RoutedFrame;
    cls.lpszClassName = L"WindowChanger.Dwm.RoutedPeer";
    if (!RegisterClassW(&cls))
        return 8;
    HWND peer = CreateWindowW(cls.lpszClassName, L"Peer", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0,
                              500, 300, nullptr, nullptr, cls.hInstance, nullptr);
    if (!peer)
        return 8;
    check(oneNotice(peer), "second top-level frame has its own presentation");
    ShowWindow(frame, SW_HIDE);
    DwmDefWindowProc(frame, WM_SHOWWINDOW, FALSE, 0, &probe);
    check(!GetPropW(frame, sentKey) && !GetPropW(frame, measuredKey) && GetPropW(peer, sentKey) == sink, "hide rearms only that frame");
    ShowWindow(frame, SW_SHOWNOACTIVATE);
    WINDOWPOS pos{};
    pos.hwnd = frame;
    pos.flags = SWP_SHOWWINDOW;
    DwmDefWindowProc(frame, WM_WINDOWPOSCHANGED, 0, reinterpret_cast<LPARAM>(&pos), &probe);
    DwmDefWindowProc(frame, WM_SIZE, SIZE_RESTORED, 0, &probe);
    check(oneNotice(frame), "show without activation republishes exactly once");
    ShowWindow(frame, SW_MINIMIZE);
    DwmDefWindowProc(frame, WM_SIZE, SIZE_MINIMIZED, 0, &probe);
    DwmDefWindowProc(frame, WM_NCACTIVATE, TRUE, 0, &probe);
    check(!GetPropW(frame, sentKey) && !PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE),
          "iconic activation cannot consume the restore notification");
    ShowWindow(frame, SW_MAXIMIZE);
    DwmDefWindowProc(frame, WM_SIZE, SIZE_MAXIMIZED, 0, &probe);
    ShowWindow(frame, SW_RESTORE);
    DwmDefWindowProc(frame, WM_SIZE, SIZE_RESTORED, 0, &probe);
    check(oneNotice(frame), "restore into maximized layout republishes once");
    pos.flags = SWP_HIDEWINDOW;
    DwmDefWindowProc(frame, WM_WINDOWPOSCHANGED, 0, reinterpret_cast<LPARAM>(&pos), &probe);
    check(!GetPropW(frame, sentKey), "position-only hide also rearms");
    ShowWindow(peer, SW_HIDE);
    ShowWindow(peer, SW_SHOWNOACTIVATE);
    check(oneNotice(peer), "real routed hide/show sequence republishes once");
    ShowWindow(peer, SW_MINIMIZE);
    ShowWindow(peer, SW_RESTORE);
    check(oneNotice(peer), "real routed restore republishes once");
    DestroyWindow(peer);
    DestroyWindow(sink);
    BOOL composing = FALSE;
    check(SUCCEEDED(DwmIsCompositionEnabled(&composing)) && composing, "unrelated DWM function forwarded");
    RECT original{}, current{};
    check(SUCCEEDED(ReadOriginalBounds(frame, &original)) && !IsRectEmpty(&original), "initial native buttons");
    check(SUCCEEDED(ToolkitBounds(frame, &current)) && EqualRect(&original, &current),
          "toolkit starts with native buttons");
    if (!CaptionMount(frame, child, row))
        return 4;
    current = original;
    check(SUCCEEDED(ReadOriginalBounds(frame, &current)) && !current.left && !current.top && !current.right &&
              !current.bottom, "C archive reads retired bounds after mount");
    struct BoundsBuffer {
        RECT bounds;
        DWORD extra[4];
    } wide{original, {1, 2, 3, 4}};
    for (DWORD length : {DWORD(sizeof(RECT) + 1), DWORD(sizeof(wide))}) {
        wide.bounds = original;
        check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &wide, length)) &&
                  !wide.bounds.left && !wide.bounds.top && !wide.bounds.right && !wide.bounds.bottom &&
                  wide.extra[0] == 1 && wide.extra[1] == 2 && wide.extra[2] == 3 && wide.extra[3] == 4,
              "wide retired rectangle is empty with intact tail");
    }
    LRESULT reply = 93;
    check(ProcessOriginalPress(frame, &reply) && reply == 0, "retired close press consumed");
    reply = 93;
    current = original;
    check(SUCCEEDED(ToolkitBounds(frame, &current)) && IsRectEmpty(&current) &&
              ToolkitPress(frame, &reply) && !reply, "toolkit follows the same caption retirement");
    using styler::DwmCaption;
    BOOL dark = TRUE;
    check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark))) &&
              DwmCaption::ResolveDark(frame, E_INVALIDARG, FALSE), "write-only dark mode retained");
    check(!DwmCaption::ResolveDark(frame, S_OK, FALSE) && DwmCaption::ResolveDark(frame, S_OK, TRUE) &&
              !DwmCaption::ResolveDark(frame, E_ACCESSDENIED, TRUE), "system theme and errors take precedence");
    bool foreignDark = true;
    BOOL blocked = TRUE;
    std::thread worker([&] {
        foreignDark = DwmCaption::ResolveDark(frame, E_INVALIDARG, FALSE);
        LRESULT tmp = 93;
        blocked = ProcessOriginalPress(frame, &tmp) || ToolkitPress(frame, &tmp);
    });
    worker.join();
    check(!blocked && !foreignDark, "other thread stays on native path");
    dark = FALSE;
    check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark))) &&
              !DwmCaption::ResolveDark(frame, E_INVALIDARG, TRUE), "light mode replaces cached dark mode");
    DWORD theme[4] = {1, 2, 3, 4};
    const auto wideDark = DwmSetWindowAttribute(frame, 20, theme, sizeof(theme));
    check(DwmCaption::ResolveDark(frame, E_INVALIDARG, FALSE) == bool(SUCCEEDED(wideDark)),
          "wide dark mode cache follows platform acceptance");
    COLORREF expected = RGB(16, 26, 83), read{};
    check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_BORDER_COLOR, &expected, sizeof(expected))) &&
          SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_BORDER_COLOR, &read, sizeof(read))) &&
          read == expected, "C++ retains requested border color");
    COLORREF colors[4] = {0, 1, 2, 3};
    check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_BORDER_COLOR, colors, sizeof(colors))) &&
              colors[0] == expected && colors[1] == 1 && colors[2] == 2 && colors[3] == 3,
          "wide border preserves value and tail");
    check(FAILED(DwmGetWindowAttribute(frame, 0xffff, &read, sizeof(read))), "unknown attribute forwarded");
    check(FAILED(DwmGetWindowAttribute(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &read, sizeof(read))),
          "invalid buffer forwarded");
    DWORD pref{};
    const bool readable = SUCCEEDED(DwmGetWindowAttribute(frame, 33, &pref, sizeof(pref)));
    if (readable) {
        check(pref == 2 && GetPropW(frame, DwmCaption::cornerKey) == frame,
              "replacement owns temporary rounding");
        check(FAILED(DwmSetWindowAttribute(frame, 33, &pref, 1)) && GetPropW(frame, DwmCaption::cornerKey) == frame,
              "failed corner preference keeps ownership");
        pref = 2;
        check(SUCCEEDED(DwmSetWindowAttribute(frame, 33, &pref, sizeof(pref))) &&
                  !GetPropW(frame, DwmCaption::cornerKey), "explicit host rounding supersedes temporary value");
    }
    CaptionReturn(frame, child, row);
    if (readable) {
        check(SUCCEEDED(DwmGetWindowAttribute(frame, 33, &pref, sizeof(pref))) && pref == 2,
              "explicit equal rounding survives handback");
        pref = 0;
        check(SUCCEEDED(DwmSetWindowAttribute(frame, 33, &pref, sizeof(pref))) && CaptionMount(frame, child, row) &&
                  GetPropW(frame, DwmCaption::cornerKey) == frame, "second mount leases automatic corners");
        CaptionReturn(frame, child, row);
        check(SUCCEEDED(DwmGetWindowAttribute(frame, 33, &pref, sizeof(pref))) && pref == 0 &&
                  !GetPropW(frame, DwmCaption::cornerKey), "automatic corners restored without a host override");
        check(CaptionMount(frame, child, row) && GetPropW(frame, DwmCaption::cornerKey) == frame,
              "third mount leases automatic corners");
        const auto wideCorner = DwmSetWindowAttribute(frame, 33, theme, sizeof(theme));
        check(bool(GetPropW(frame, DwmCaption::cornerKey)) == bool(FAILED(wideCorner)),
              "wide corner respects write result");
        CaptionReturn(frame, child, row);
        check(SUCCEEDED(DwmGetWindowAttribute(frame, 33, &pref, sizeof(pref))) &&
                  pref == (SUCCEEDED(wideCorner) ? 1u : 0u), "wide corner survives handback");
    } else
        check(!GetPropW(frame, DwmCaption::cornerKey), "unreadable corner preference left alone");
    DwmFlush();
    check(SUCCEEDED(ReadOriginalBounds(frame, &current)) && EqualRect(&original, &current), "native bounds restored");
    check(!ProcessOriginalPress(frame, &reply), "native input restored");
    check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &wide, sizeof(wide))) &&
              EqualRect(&original, &wide.bounds) && wide.extra[0] == 1 && wide.extra[3] == 4,
          "wide native button bounds restored");
    check(SUCCEEDED(ToolkitBounds(frame, &current)) && EqualRect(&original, &current) &&
              !ToolkitPress(frame, &reply), "toolkit restores native bounds and input");
    DestroyWindow(frame);
    return failures ? 1 : 0;
}
