#include "protocol.h"
#include <commctrl.h>
#include <shellapi.h>
#include <algorithm>
#include <vector>
#include <string>

namespace {
int windows = 0;
bool unseenNative{}, editorFixture{};
bool startupFixture{}, presentationFixture{};
constexpr wchar_t KindProperty[] = L"Macdows.WindowStyler.Sample.Kind";
constexpr UINT_PTR StartupSample = 0x100;
HFONT CreateBodyFont(UINT dpi) {
    return CreateFontW(-MulDiv(15, dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                       L"Microsoft YaHei UI");
}
LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_SYSCOMMAND: {
        auto depth = reinterpret_cast<UINT_PTR>(GetPropW(window, L"Macdows.Sample.CommandDepth"));
        SetPropW(window, L"Macdows.Sample.CommandDepth", reinterpret_cast<HANDLE>(depth + 1));
        SetPropW(window, L"Macdows.Sample.LastCommand", reinterpret_cast<HANDLE>(wParam));
        if ((wParam & 0xfff0) == SC_MAXIMIZE && GetPropW(window, L"Macdows.Sample.FullscreenMaxCommand")) {
            SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) & ~WS_CAPTION);
            ShowWindow(window, SW_MAXIMIZE);
            SetPropW(window, L"Macdows.Sample.CommandDepth", reinterpret_cast<HANDLE>(depth));
            return 0;
        }
        auto result = DefWindowProcW(window, message, wParam, lParam);
        if (IsWindow(window))
            SetPropW(window, L"Macdows.Sample.CommandDepth", reinterpret_cast<HANDLE>(depth));
        return result;
    }
    case WM_NCCREATE: {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        const auto kind = reinterpret_cast<UINT_PTR>(create->lpCreateParams);
        SetPropW(window, KindProperty, reinterpret_cast<HANDLE>((kind & ~StartupSample) + 1));
        if (startupFixture && (kind & StartupSample)) {
            SetPropW(window, styler::SampleShowStateProperty, reinterpret_cast<HANDLE>(1));
            SetPropW(window, styler::SamplePaintStateProperty, reinterpret_cast<HANDLE>(1));
        }
        break;
    }
    case WM_NCCALCSIZE:
        if (reinterpret_cast<UINT_PTR>(GetPropW(window, KindProperty)) >= 3)
            return 0;
        break;
    case WM_NCHITTEST:
        if (reinterpret_cast<UINT_PTR>(GetPropW(window, KindProperty)) >= 3) {
            RECT outer{};
            POINT origin{};
            GetWindowRect(window, &outer);
            ClientToScreen(window, &origin);
            const auto dpi = GetDpiForWindow(window);
            const LONG x = SHORT(LOWORD(lParam)) - outer.left, y = SHORT(HIWORD(lParam)) - origin.y;
            if (y >= 0 && y < MulDiv(36, dpi, 96))
                return x < MulDiv(8, dpi, 96) ? HTBORDER : HTCAPTION;
            return HTCLIENT;
        }
        break;
    case WM_CREATE: {
        ++windows;
        if (!unseenNative)
            SetPropW(window, styler::SampleProperty, reinterpret_cast<HANDLE>(1));
        if (GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL) {
            SCROLLINFO scroll{sizeof(scroll), SIF_RANGE | SIF_PAGE | SIF_POS, 0, 100, 10, 30};
            SetScrollInfo(window, SB_VERT, &scroll, TRUE);
            SetScrollInfo(window, SB_HORZ, &scroll, TRUE);
        }
        if (editorFixture && !CreateWindowExW(0, STATUSCLASSNAMEW, L"就绪", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(201), nullptr, nullptr))
            return -1;
        HFONT body = CreateBodyFont(GetDpiForWindow(window));
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(body));
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT",
                                    L"这是独立的 Win32 "
                                    L"进程。\r\n\r\n你可以在这里输入，测试标题栏变化后原有控件是否仍然正常。\r\n\r\n试"
                                    L"试拖动窗口、调整大小、双击标题栏，以及左上角的红黄绿按钮。",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL, 28,
                                    146, 560, 200, window, reinterpret_cast<HMENU>(200), nullptr, nullptr);
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
        return 0;
    }
    case WM_SIZE: {
        if (editorFixture)
            SendDlgItemMessageW(window, 201, WM_SIZE, wParam, lParam);
        UINT dpi = GetDpiForWindow(window);
        int margin = MulDiv(28, dpi, 96);
        int top = MulDiv(146, dpi, 96);
        RECT client{};
        GetClientRect(window, &client);
        MoveWindow(GetDlgItem(window, 200), margin, top, std::max(1L, client.right - 2 * margin),
                   std::max(1L, client.bottom - top - margin), TRUE);
        InvalidateRect(window, nullptr, TRUE);
        return 0;
    }
    case WM_DPICHANGED: {
        auto previousFont = reinterpret_cast<HFONT>(GetWindowLongPtrW(window, GWLP_USERDATA));
        HFONT body = CreateBodyFont(HIWORD(wParam));
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(body));
        SendMessageW(GetDlgItem(window, 200), WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
        DeleteObject(previousFont);
        const auto *rect = reinterpret_cast<const RECT *>(lParam);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == 301)
            SetWindowTextW(window, L"标题已更新 · 原生菜单正常工作");
        if (LOWORD(wParam) == 302)
            PostMessageW(window, WM_CLOSE, 0, 0);
        return 0;
    case WM_APP + 42:
        // Fault injection used by the integration test for a hung GUI thread.
        SetPropW(window, L"Macdows.Sample.GuiBlocked", reinterpret_cast<HANDLE>(1));
        Sleep(static_cast<DWORD>(std::min<WPARAM>(wParam, 10000)));
        RemovePropW(window, L"Macdows.Sample.GuiBlocked");
        return 0;
    case WM_APP + 43:
        DeleteMenu(GetSystemMenu(window, FALSE), SC_CLOSE, MF_BYCOMMAND);
        return 0;
    case WM_APP + 47:
        return EnableMenuItem(GetSystemMenu(window, FALSE), static_cast<UINT>(wParam),
                              MF_BYCOMMAND | static_cast<UINT>(lParam)) != UINT(-1);
    case styler::SampleCreateStartupWindow: {
        if (!startupFixture)
            break;
        wchar_t className[256]{};
        GetClassNameW(window, className, 256);
        const bool frameless = wParam != 0;
        const auto mode = static_cast<styler::SampleStartupMode>(lParam);
        const bool visibleAtCreation = mode == styler::SampleStartupMode::VisibleAtCreation;
        const bool switchFrame = mode == styler::SampleStartupMode::SwitchFrameBeforeShow;
        const bool initialFrameless = switchFrame ? !frameless : frameless;
        const DWORD frame = !editorFixture && mode == styler::SampleStartupMode::TitleLater ? WS_CAPTION | WS_THICKFRAME
                                                                                            : WS_OVERLAPPEDWINDOW;
        const DWORD style =
            (initialFrameless ? WS_POPUP : frame) | WS_CLIPCHILDREN | (visibleAtCreation ? WS_VISIBLE : 0);
        const bool titleBeforeShow = mode == styler::SampleStartupMode::TitleBeforeImmediateShow;
        auto title = titleBeforeShow || mode == styler::SampleStartupMode::TitleLater ? L"" : L"Startup fixture";
        HMENU editorMenu{};
        if (editorFixture && !frameless) {
            editorMenu = CreateMenu();
            auto file = CreatePopupMenu();
            AppendMenuW(file, MF_STRING, 302, L"关闭");
            AppendMenuW(editorMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"文件(&F)");
        }
        auto sample = CreateWindowExW(presentationFixture ? WS_EX_TOPMOST : 0, className, title, style, 260, 220, 580,
                                      380, nullptr, editorMenu, GetModuleHandleW(nullptr),
                                      reinterpret_cast<void *>(StartupSample | (initialFrameless ? 2u : 0u)));
        if (sample && switchFrame) {
            SetPropW(sample, KindProperty, reinterpret_cast<HANDLE>(frameless ? 3u : 1u));
            SetWindowLongPtrW(sample, GWL_STYLE, (frameless ? WS_POPUP : WS_OVERLAPPEDWINDOW) | WS_CLIPCHILDREN);
            SetWindowPos(sample, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        if (sample && titleBeforeShow)
            SetWindowTextW(sample, L"Startup fixture");
        if (sample && (titleBeforeShow || switchFrame || mode == styler::SampleStartupMode::ShowImmediately))
            SendMessageW(sample, styler::SampleShowStartupWindow, 0, 0);
        if (sample && visibleAtCreation)
            UpdateWindow(sample);
        // Reply with the hidden handle before a bounded startup task. Only
        // this fixture thread is busy, and it never holds a controller lock.
        if (sample && mode == styler::SampleStartupMode::Hidden && wcsstr(GetCommandLineW(), L"--busy-before-show") &&
            ReplyMessage(reinterpret_cast<LRESULT>(sample)))
            Sleep(1000);
        return reinterpret_cast<LRESULT>(sample);
    }
    case styler::SampleNameStartupWindow:
        if (!startupFixture || !GetPropW(window, styler::SampleShowStateProperty))
            break;
        return SetWindowTextW(window, L"Startup fixture");
    case styler::SampleShowStartupWindow:
        if (!startupFixture || !GetPropW(window, styler::SampleShowStateProperty))
            break;
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        return IsWindowVisible(window);
    case WM_WINDOWPOSCHANGING:
        if (startupFixture && GetPropW(window, styler::SampleShowStateProperty) == reinterpret_cast<HANDLE>(1) &&
            (reinterpret_cast<WINDOWPOS *>(lParam)->flags & SWP_SHOWWINDOW))
            SetPropW(window, styler::SampleShowStateProperty,
                     reinterpret_cast<HANDLE>(GetPropW(window, styler::OwnerProperty) ? 2uLL : 3uLL));
        break;
    case WM_PAINT: {
        if (startupFixture && GetPropW(window, styler::SamplePaintStateProperty) == reinterpret_cast<HANDLE>(1) &&
            IsWindowVisible(window))
            SetPropW(window, styler::SamplePaintStateProperty,
                     reinterpret_cast<HANDLE>(GetPropW(window, styler::OwnerProperty) ? 2uLL : 3uLL));
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT client{};
        GetClientRect(window, &client);
        HBRUSH brush = CreateSolidBrush(RGB(253, 252, 250));
        FillRect(dc, &client, brush);
        DeleteObject(brush);
        UINT dpi = GetDpiForWindow(window);
        auto scale = [dpi](int value) { return MulDiv(value, dpi, 96); };
        auto old = SelectObject(dc, reinterpret_cast<HFONT>(GetWindowLongPtrW(window, GWLP_USERDATA)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(56, 64, 75));
        RECT text{scale(28), scale(28), client.right - scale(28), scale(58)};
        DrawTextW(dc, L"A familiar window. A different feeling.", -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        text.top = scale(70);
        text.bottom = scale(128);
        SetTextColor(dc, RGB(113, 119, 128));
        DrawTextW(dc, L"客户区由这个程序自己绘制。\n标题栏由 Window Lab 在进程内替换，菜单和输入框保持原生行为。", -1,
                  &text, DT_LEFT | DT_WORDBREAK);
        SelectObject(dc, old);
        EndPaint(window, &paint);
        auto count = reinterpret_cast<UINT_PTR>(GetPropW(window, styler::SamplePaintProperty));
        if (!unseenNative)
            SetPropW(window, styler::SamplePaintProperty, reinterpret_cast<HANDLE>(count + 1));
        return 0;
    }
    case WM_DESTROY:
        DeleteObject(reinterpret_cast<HFONT>(GetWindowLongPtrW(window, GWLP_USERDATA)));
        if (--windows == 0)
            PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR command, int show) {
    editorFixture = wcsstr(command, L"--editor-fixture") != nullptr;
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    WNDCLASSEXW cls{sizeof(cls)};
    cls.lpfnWndProc = Procedure;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    const wchar_t *classes[] = {styler::TargetClass, styler::TargetClass, L"Qt6QWindowIcon.Sample",
                                L"Chrome_WidgetWin_1.Sample", L"Macdows.CustomClient.Sample"};
    const bool misleadingClass = wcsstr(command, L"--native-with-framework-name") != nullptr;
    if (misleadingClass)
        classes[0] = classes[3];
    unseenNative = wcsstr(command, L"--unseen") != nullptr;
    startupFixture = wcsstr(command, L"--startup-fixture") != nullptr;
    presentationFixture = startupFixture && wcsstr(command, L"--presentation-fixture") != nullptr;
    std::wstring unseenClass =
        L"UnverifiedNative-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    if (unseenNative)
        classes[0] = classes[1] = unseenClass.c_str();
    for (const auto *name : classes) {
        cls.lpszClassName = name;
        RegisterClassExW(&cls);
    }
    bool gatedStartup = false;
    if (startupFixture) {
        constexpr wchar_t option[] = L"--fixture-gate ";
        if (const auto value = wcsstr(command, option)) {
            const auto prefix = L"Local\\Macdows.WindowStyler.Fixture." + std::wstring(value + ARRAYSIZE(option) - 1);
            auto ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, (prefix + L".Ready").c_str());
            auto start = OpenEventW(SYNCHRONIZE, FALSE, (prefix + L".Start").c_str());
            gatedStartup = ready && start && SetEvent(ready) && WaitForSingleObject(start, 15000) == WAIT_OBJECT_0;
            if (start)
                CloseHandle(start);
            if (ready)
                CloseHandle(ready);
            if (!gatedStartup)
                return ERROR_CANCELLED;
        }
    }
    bool frameworkPolicy = wcsstr(command, L"--custom-frameworks") != nullptr;
    if (frameworkPolicy) {
        // These are deliberately ordinary native frames with framework evidence.
        // They catch unsafe native fallback when minimized client geometry is zero.
        const wchar_t *evidence[]{L"Microsoft.UI.Content.DesktopChildSiteBridge", L"BCGPRibbonBar:Sample", L"NetUIHWND",
                                  L"TXGuiFoundation"};
        for (int i = 0; i < 4; i++) {
            WNDCLASSEXW marker{sizeof(marker)};
            marker.hInstance = instance;
            marker.lpfnWndProc = i == 3 ? Procedure : DefWindowProcW;
            marker.lpszClassName = evidence[i];
            RegisterClassExW(&marker);
            auto w = CreateWindowExW(0, i == 3 ? evidence[i] : styler::TargetClass, L"Framework policy fixture",
                                     WS_OVERLAPPEDWINDOW, 60 + i * 30, 60 + i * 30, 640, 420, nullptr, nullptr,
                                     instance, nullptr);
            if (i < 3)
                CreateWindowExW(0, evidence[i], L"", WS_CHILD | WS_VISIBLE, 0, 0, 300, 50, w, nullptr, instance,
                                nullptr);
            ShowWindow(w, SW_SHOWNOACTIVATE);
        }
    }
    bool pair = wcsstr(command, L"--pair") != nullptr;
    bool variants = wcsstr(command, L"--variants") != nullptr;
    const wchar_t *titles[] = {L"Win32 Sample · Native frame", L"Win32 Sample · Native menu",
                               L"Sample · Qt-like frameless", L"Sample · Chromium-like custom frame",
                               L"Sample · Unknown custom frame"};
    for (int i = 0; i < (frameworkPolicy ? 0 : variants ? 5 : pair ? 2 : 1); ++i) {
        HMENU menu{};
        if (editorFixture || i == 1 || wcsstr(command, L"--menu")) {
            menu = CreateMenu();
            HMENU file = CreatePopupMenu();
            AppendMenuW(file, MF_STRING, 301, L"更新窗口标题");
            AppendMenuW(file, MF_STRING, 302, L"关闭");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"文件(&F)");
        }
        UINT dpi = GetDpiForSystem();
        DWORD style =
            i == 2 ? WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX : WS_OVERLAPPEDWINDOW;
        if (i == 1 && !editorFixture)
            style |= WS_VSCROLL | WS_HSCROLL;
        if (gatedStartup && i == 1)
            style |= WS_VISIBLE;
        const auto kind = static_cast<UINT_PTR>(i) | (gatedStartup ? StartupSample : 0);
        HWND window = CreateWindowExW(0, classes[i], titles[i], style | WS_CLIPCHILDREN, 120 + i * 50, 90 + i * 35,
                                      MulDiv(680, dpi, 96), MulDiv(480, dpi, 96), nullptr, menu, instance,
                                      reinterpret_cast<void *>(kind));
        if (!window)
            return 1;
        if (unseenNative) {
            auto title =
                L"Unverified application " + std::to_wstring(GetCurrentProcessId()) + L" / " + std::to_wstring(i);
            SetWindowTextW(window, title.c_str());
        }
        ShowWindow(window, show);
        UpdateWindow(window);
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
