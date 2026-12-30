#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include <initializer_list>
#include <cstring>
#include "../dwm-presentation.h"

// Deliberately no DwmDefWindowProc and no post-show DWM writes.
int main() {
    using namespace styler::presentation;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"Macdows.WindowStyler.Controller.v1";
    if (!RegisterClassW(&cls))
        return 2;
    HWND sink = CreateWindowW(cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, cls.hInstance, nullptr);
    if (!sink || !SetPropW(sink, readyKey, sink))
        return 3;
    unsigned failures = 0;
    auto check = [&](bool ok, const char *label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        failures += !ok;
    };
    MSG notice{};
    auto pending = [&] { return PeekMessageW(&notice, sink, Message(), Message(), PM_REMOVE); };
    auto single = [&](HWND frame) {
        return pending() && HWND(notice.lParam) == frame && notice.wParam == GetCurrentProcessId() &&
               GetPropW(frame, sentKey) == sink && !pending();
    };
    auto create = [&] {
        return CreateWindowW(L"STATIC", L"Test", WS_OVERLAPPEDWINDOW, 0, 0, 500, 300, nullptr, nullptr,
                             cls.hInstance, nullptr);
    };
    const DWORD policy = DWMNCRP_USEWINDOWSTYLE;
    MARGINS margins{};
    const DWORD themeKeys[] = {20, 33, 38, 34, 35, 36, DWMWA_NCRENDERING_ENABLED, 20, 33, 38, 37, 34, 35, 36};
    const int firstWrite = 15 + 2 * int(ARRAYSIZE(themeKeys));
    const DWORD styleKeys[] = {20, 33, 38, DWMWA_BORDER_COLOR, 35, 36, DWMWA_NCRENDERING_POLICY};
    for (int mode = 0; mode < firstWrite + 2 * int(ARRAYSIZE(styleKeys)); ++mode) {
        HWND frame = create();
        if (!frame)
            return 4;
        const auto original = GetWindowLongPtrW(frame, GWLP_WNDPROC);
        if (mode >= firstWrite) {
            // Give a separate unmodified window exactly the same call. Width
            // support varies by attribute, OS build and composition settings.
            const DWORD key = styleKeys[(mode - firstWrite) / 2];
            using Write = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
            auto native = reinterpret_cast<Write>(GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),
                                                                 "DwmSetWindowAttribute"));
            HWND control = create();
            if (!native || !control)
                return 6;
            DWORD data[4] = {1, 0x13579bdf, 0x2468ace0, 0xfeedbeef};
            const HRESULT expected = native(control, key, data, sizeof(data));
            DestroyWindow(control);
            const bool visible = (mode - firstWrite) % 2 == 1;
            if (visible)
                ShowWindow(frame, SW_SHOWNOACTIVATE);
            check(FAILED(DwmSetWindowAttribute(frame, key, data, 1)) && !pending() &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "short style write is inert");
            for (int i = 0; i != 3; ++i) {
                const auto result = DwmSetWindowAttribute(frame, key, data, sizeof(data));
                check(result == expected && data[0] == 1 && data[1] == 0x13579bdf &&
                          data[2] == 0x2468ace0 && data[3] == 0xfeedbeef, "wide setter follows native result");
            }
            if (FAILED(expected) || visible) {
                check((FAILED(expected) ? !pending() : single(frame)) && !GetPropW(frame, measuredKey) &&
                          GetWindowLongPtrW(frame, GWLP_WNDPROC) == original,
                      FAILED(expected) ? "rejected wide setter is inert" : "wide visible style publishes once");
                DestroyWindow(frame);
                continue;
            }
            check(GetWindowLongPtrW(frame, GWLP_WNDPROC) != original, "wide hidden style waits for first show");
        } else if (mode >= 15) {
            const auto key = themeKeys[(mode - 15) / 2];
            DWORD value{};
            check(FAILED(DwmGetWindowAttribute(frame, key, &value, 1)) &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original && !pending(),
                  "short theme read ignored");
            // Compare against the platform, including older systems where
            // GetWindowAttribute does not implement a particular attribute.
            using Read = HRESULT(WINAPI *)(HWND, DWORD, PVOID, DWORD);
            auto native = reinterpret_cast<Read>(GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),
                                                               "DwmGetWindowAttribute"));
            if (!native)
                return 5;
            if (!(mode & 1)) {
                ShowWindow(frame, SW_SHOWNOACTIVATE);
                check(!pending(), "theme host silent before read");
            }
            const bool wide = mode >= 15 + 2 * 6;
            const DWORD capacity = wide ? sizeof(RECT) : sizeof(DWORD);
            DWORD expected[4] = {0xffffffffu, 0x13579bdf, 0x2468ace0, 0xfeedbeef};
            const HRESULT hr = native(frame, key, expected, capacity);
            for (int repeat = 0; repeat != 5; ++repeat) {
                DWORD actual[4] = {0xffffffffu, 0x13579bdf, 0x2468ace0, 0xfeedbeef};
                const auto result = DwmGetWindowAttribute(frame, key, actual, capacity);
                check(result == hr && !std::memcmp(actual, expected, sizeof(actual)),
                      wide ? "wide getter preserves native buffer" : "theme getter preserves native result");
            }
            if (FAILED(hr)) {
                check(!pending() && GetWindowLongPtrW(frame, GWLP_WNDPROC) == original,
                      "unsupported theme getter is inert");
                DestroyWindow(frame);
                continue;
            }
            if (!(mode & 1)) {
                check(single(frame) && !GetPropW(frame, measuredKey), "visible theme reads coalesced");
                check(GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "visible theme leaves procedure alone");
                DestroyWindow(frame);
                continue;
            }
        } else if (mode >= 13) {
            BOOL rendering{};
            check(FAILED(DwmGetWindowAttribute(frame, DWMWA_NCRENDERING_ENABLED, &rendering, 1)) &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "failed policy query ignored");
            if (mode == 13) {
                check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_NCRENDERING_ENABLED, &rendering,
                                                      sizeof(rendering))), "pre-show rendering query");
            }
        } else if (mode >= 11) {
            // The host prepares a hidden window under a cloak, removes
            // it before showing and never again writes an attribute.
            BOOL cloak = TRUE;
            check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original,
                  "applying a cloak alone leaves procedure alone");
            cloak = FALSE;
            check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_CLOAK, &cloak, sizeof(cloak))),
                  "successful pre-show reveal");
        } else if (mode >= 9) {
            // Some frameworks measure a zero-area placeholder, then realize
            // the title and client together without another call into DWM.
            SetWindowLongW(frame, GWL_STYLE, WS_POPUP);
            SetWindowPos(frame, nullptr, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER |
                         (mode == 10 ? SWP_SHOWWINDOW : 0));
            RECT bounds{};
            check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) &&
                      IsRectEmpty(&bounds), "successful empty placeholder query");
        } else if (mode == 0) {
            check(FAILED(DwmSetWindowAttribute(frame, 0xffff, &policy, sizeof(policy))) &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "failed write leaves procedure alone");
            check(SUCCEEDED(DwmSetWindowAttribute(frame, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy))),
                  "pre-show style only");
        } else if (mode >= 5) {
            // Geometry-only clients do not write a style or pass their
            // messages through DwmDefWindowProc after displaying the frame.
            RECT bounds{};
            UINT border{};
            check(FAILED(DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, 1)) &&
                      GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "failed read leaves procedure alone");
            if (mode == 7) {
                check(SUCCEEDED(DwmGetWindowAttribute(frame, 37, &border, sizeof(border))),
                      "pre-show border only");
            } else {
                const auto attr = mode == 6 ? DWMWA_CAPTION_BUTTON_BOUNDS : DWMWA_EXTENDED_FRAME_BOUNDS;
                check(SUCCEEDED(DwmGetWindowAttribute(frame, attr, &bounds, sizeof(bounds))) &&
                          !IsRectEmpty(&bounds), "pre-show native geometry");
                if (mode == 8)
                    for (int i = 0; i < 16; ++i)
                        DwmGetWindowAttribute(frame, attr, &bounds, sizeof(bounds));
            }
        } else {
            check(SUCCEEDED(DwmExtendFrameIntoClientArea(frame, &margins)), "pre-show margins");
            if (mode == 2)
                for (int i = 0; i < 16; ++i)
                    DwmSetWindowAttribute(frame, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
        }
        check(!pending() && !GetPropW(frame, sentKey), "hidden window silent");
        if (mode == 4) {
            check(DestroyWindow(frame) && !pending(), "destroy before display discards pending work");
            continue;
        }
        if (mode == 2 || mode == 8 || mode == 12) {
            ShowWindow(frame, SW_SHOWMINNOACTIVE);
            check(IsIconic(frame) && !pending(), "iconic show waits for restore");
            ShowWindow(frame, SW_RESTORE);
        } else if (mode == 3 || mode == 9 || mode == 10) {
            SetWindowLongW(frame, GWL_STYLE, WS_POPUP);
            SetWindowPos(frame, nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER);
            check(!pending(), "empty surface waits for layout");
            SetWindowPos(frame, nullptr, 0, 0, 400, 200, SWP_NOACTIVATE | SWP_NOZORDER);
        } else {
            ShowWindow(frame, SW_SHOWNOACTIVATE);
        }
        if (mode == 14) {
            check(!pending(), "no implicit notification");
            BOOL rendering{};
            for (int i = 0; i < 5; ++i)
                check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_NCRENDERING_ENABLED, &rendering,
                                                      sizeof(rendering))), "visible rendering query");
        }
        check(single(frame) && !GetPropW(frame, measuredKey), "first layout publishes once without measuring buttons");
        check(GetWindowLongPtrW(frame, GWLP_WNDPROC) == original, "original procedure restored");
        if (mode == firstWrite + 2 * (int(ARRAYSIZE(styleKeys)) - 1)) {
            // DWMNCRP_DISABLED explicitly switches off nonclient rendering.
            // Trust the OS result; a missing rectangle must not publish a measurement.
            using Read = HRESULT(WINAPI *)(HWND, DWORD, PVOID, DWORD);
            auto native = reinterpret_cast<Read>(GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),
                                                               "DwmGetWindowAttribute"));
            if (!native)
                return 7;
            RECT expected{}, actual{};
            const auto hr = native(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &expected, sizeof(expected));
            const auto seen = DwmGetWindowAttribute(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &actual, sizeof(actual));
            const bool available = SUCCEEDED(hr) && !IsRectEmpty(&expected);
            check(hr == seen && EqualRect(&expected, &actual) && (available ? single(frame) : !pending()) &&
                      bool(GetPropW(frame, measuredKey)) == available,
                  "disabled rendering uses actual button availability");
        } else if (mode == 0 || mode == 6 || mode == 13 || mode >= 15) {
            RECT bounds{};
            check(SUCCEEDED(DwmGetWindowAttribute(frame, DWMWA_CAPTION_BUTTON_BOUNDS, &bounds, sizeof(bounds))) &&
                      !IsRectEmpty(&bounds) && single(frame), "later button bounds advance presentation");
        }
        Rearm(frame);
        ShowWindow(frame, SW_HIDE);
        ShowWindow(frame, SW_SHOWNOACTIVATE);
        check(!pending(), "no persistent listener");
        DestroyWindow(frame);
    }
    // Exercise a shell-driven change without routing its setter.
    HWND visibility = create();
    using Write = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    auto rawWrite = reinterpret_cast<Write>(GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute"));
    if (!visibility || !rawWrite)
        return 8;
    const auto original = GetWindowLongPtrW(visibility, GWLP_WNDPROC);
    ShowWindow(visibility, SW_SHOWNOACTIVATE);
    DWORD state[2] = {0xffffffff, 0x1234abcd};
    auto read = [&] { return DwmGetWindowAttribute(visibility, DWMWA_CLOAKED, state, sizeof(DWORD)); };
    check(FAILED(DwmGetWindowAttribute(visibility, DWMWA_CLOAKED, state, 1)) && !pending(),
          "short cloak query silent");
    check(SUCCEEDED(read()) && !state[0] && single(visibility) && !GetPropW(visibility, measuredKey),
          "visible cloak query announces layout");
    RECT buttons{};
    check(SUCCEEDED(DwmGetWindowAttribute(visibility, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons))) &&
              !IsRectEmpty(&buttons) && single(visibility) && GetPropW(visibility, measuredKey),
          "visibility leaves a later button measurement available");
    BOOL cloak = TRUE;
    check(SUCCEEDED(rawWrite(visibility, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
              GetPropW(visibility, measuredKey) && SUCCEEDED(read()) && state[0] &&
              !GetPropW(visibility, sentKey) && !GetPropW(visibility, measuredKey) && !pending(),
          "observed cloak releases layout and measurement");
    cloak = FALSE;
    check(SUCCEEDED(rawWrite(visibility, DWMWA_CLOAK, &cloak, sizeof(cloak))) &&
              !pending() && SUCCEEDED(read()) && !state[0] && single(visibility),
          "external reveal announced on first successful visibility read");
    bool stable = true;
    for (int j = 0; j < 64; ++j)
        stable = SUCCEEDED(read()) && !state[0] && stable;
    check(stable && !pending() && state[1] == 0x1234abcd && !GetPropW(visibility, measuredKey) &&
              GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original, "visibility reads coalesced without callbacks");
    for (auto hide : {SW_HIDE, SW_MINIMIZE}) {
        ShowWindow(visibility, hide);
        check(!pending() && GetPropW(visibility, sentKey) == sink &&
                  GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original,
              "unrouted hide leaves prior lifetime for query");
        check(FAILED(DwmGetWindowAttribute(visibility, DWMWA_CLOAKED, state, 1)) &&
                  GetPropW(visibility, sentKey) == sink && !pending() &&
                  GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original,
              "short hidden read preserves prior lifetime");
        bool ok = true;
        for (int i = 0; i < 64; ++i)
            ok = SUCCEEDED(read()) && ok;
        check(ok && !pending() && !GetPropW(visibility, sentKey) && !GetPropW(visibility, measuredKey) &&
                  GetWindowLongPtrW(visibility, GWLP_WNDPROC) != original,
              "hidden visibility read defers without publishing");
        ShowWindow(visibility, SW_RESTORE);
        check(single(visibility) && !GetPropW(visibility, measuredKey) &&
                  GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original,
              "visibility-only restore publishes once and detaches");
        check(SUCCEEDED(DwmGetWindowAttribute(visibility, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons))) &&
                  !IsRectEmpty(&buttons) && single(visibility) && GetPropW(visibility, measuredKey) == sink,
              "restored lifetime accepts fresh button measurement");
    }
    // Exercise hosts which never query DWMWA_CLOAKED. Each cycle
    // begins with both marks set by the previous visible lifetime.
    for (auto hide : {SW_HIDE, SW_MINIMIZE}) {
        for (int kind = 0; kind < 4; ++kind) {
            ShowWindow(visibility, hide);
            check(GetPropW(visibility, sentKey) == sink && GetPropW(visibility, measuredKey) == sink &&
                      GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original && !pending(),
                  "previous title measurement present before hidden hint");
            RECT outer{};
            BOOL enabled{};
            auto hint = [&]() {
                if (kind == 0)
                    return DwmGetWindowAttribute(visibility, DWMWA_NCRENDERING_ENABLED, &enabled, sizeof(enabled));
                if (kind == 1)
                    return DwmGetWindowAttribute(visibility, DWMWA_EXTENDED_FRAME_BOUNDS, &outer, sizeof(outer));
                if (kind == 2)
                    return DwmSetWindowAttribute(visibility, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
                return DwmExtendFrameIntoClientArea(visibility, &margins);
            };
            bool ok = true;
            for (int i = 0; i < 16; ++i)
                ok = SUCCEEDED(hint()) && ok;
            check(ok && !GetPropW(visibility, sentKey) && !GetPropW(visibility, measuredKey) && !pending() &&
                      GetWindowLongPtrW(visibility, GWLP_WNDPROC) != original,
                  "hidden layout hint releases previous measurement and arms once");
            ShowWindow(visibility, SW_RESTORE);
            check(single(visibility) && !GetPropW(visibility, measuredKey) &&
                      GetWindowLongPtrW(visibility, GWLP_WNDPROC) == original,
                  "layout hint announces restore once and detaches");
            check(SUCCEEDED(hint()) && !pending() &&
                      SUCCEEDED(DwmGetWindowAttribute(visibility, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons))) &&
                      !IsRectEmpty(&buttons) && single(visibility) && GetPropW(visibility, measuredKey) == sink,
                  "restored layout permits a fresh measurement");
        }
    }
    DestroyWindow(visibility);
    DestroyWindow(sink);
    return failures ? 1 : 0;
}
