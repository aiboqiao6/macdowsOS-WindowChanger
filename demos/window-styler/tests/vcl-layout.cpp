#include <windows.h>
#include <dwmapi.h>
#include <cstdio>

#include <vector>
struct Item {
    int type, x, y, w, h;
};
struct Sample {
    int id, kind, mask, w, h;
    std::vector<Item> items;
};
Sample cases[] = {
    {0,
     5,
     1,
     504,
     362,
     {{0, 8, 8, 488, 21},
      {0, 0, 319, 504, 43},
      {0, 8, 37, 488, 227},
      {0, 0, 272, 504, 20},
      {4, 8, 296, 488, 17}}},
    {10,
     2,
     1,
     564,
     199,
     {{0, 8, 12, 242, 15},
      {0, 8, 62, 347, 15},
      {2, 8, 29, 548, 23},
      {1, 386, 161, 80, 26},
      {1, 476, 161, 80, 26},
      {0, 8, 80, 548, 70}}},
    {14, 3, 1, 267, 216, {{0, 16, 16, 233, 82}, {1, 40, 104, 185, 41}, {1, 40, 147, 185, 41}}},
    {15, 4, 0, 326, 36, {{0, 0, 0, 326, 36}, {0, 11, 11, 72, 13}, {0, 95, 10, 210, 16}}},
    {17,
     1,
     1,
     467,
     266,
     {{1, 303, 233, 75, 25}, {1, 384, 233, 75, 25}, {3, 8, 8, 209, 217}, {3, 223, 8, 236, 217}}},
    {18,
     1,
     3,
     775,
     480,
     {{0, 16, 16, 193, 13},
      {0, 577, 15, 51, 13},
      {0, 11, 36, 753, 394},
      {0, 8, 36, 756, 394},
      {1, 605, 444, 76, 25},
      {1, 528, 444, 76, 25},
      {1, 689, 444, 75, 25},
      {1, 8, 444, 114, 25},
      {0, 645, 12, 116, 22}}}};
// Live, opt-in Win32 test against a running controller. The six fixtures
// represent VCL layouts at design DPI, without any application code.
// Item types: placeholder, push button, edit, group, checkbox.
// Kinds: single, dialog, tool, borderless, resizable. Mask bits: close, minimize.
int closes = 0;
LRESULT CALLBACK handle(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CLOSE) {
        ++closes;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
void pump(int ms) {
    auto end = GetTickCount64() + ms;
    do {
        MSG m{};
        while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(10);
    } while (GetTickCount64() < end);
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.lpfnWndProc = handle;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TCaptionSample";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&wc))
        return 1;

    wchar_t key[16]{};
    swprintf_s(key, L"Delphi%08lX", GetCurrentProcessId());
    bool passed = true;
    for (auto &t : cases) {
        int k = t.id;
        DWORD style = WS_CLIPCHILDREN | (t.mask ? WS_CAPTION | WS_SYSMENU : WS_POPUP);
        DWORD ex = WS_EX_CONTROLPARENT;
        if (t.mask & 2)
            style |= WS_MINIMIZEBOX;
        if (t.kind == 2)
            ex |= WS_EX_DLGMODALFRAME;
        if (t.kind == 3) {
            style |= WS_POPUP;
            ex |= WS_EX_TOOLWINDOW;
        }
        if (t.kind == 5)
            style |= WS_THICKFRAME;
        auto dpi = GetDpiForSystem();
        auto px = [&](int i) { return MulDiv(i, dpi, 96); };
        RECT b{0, 0, px(t.w), px(t.h)};
        if (!AdjustWindowRectExForDpi(&b, style, FALSE, ex, dpi))
            return 11;
        HWND h = CreateWindowExW(ex, wc.lpszClassName, L"Layout", style, 110, 100, b.right - b.left,
                                 b.bottom - b.top, nullptr, nullptr, wc.hInstance, nullptr);
        if (!h || !SetPropW(h, key, h) || !SetPropW(h, L"ControlOfs0040000000000D54", h))
            return 12;
        auto body = [](HWND a) {
            RECT r{};
            GetClientRect(a, &r);
            MapWindowPoints(a, nullptr, (POINT *)&r, 2);
            return r;
        };
        std::vector<HWND> wins{h};
        std::vector<RECT> before{body(h)};
        for (auto &item : t.items) {
            LPCWSTR cls[] = {L"Static", L"Button", L"Edit", L"Button", L"Button"};
            DWORD flags[] = {SS_GRAYRECT, BS_PUSHBUTTON, ES_AUTOHSCROLL, BS_GROUPBOX, BS_AUTOCHECKBOX};
            HWND a = CreateWindowW(cls[item.type], L"", WS_CHILD | WS_VISIBLE | flags[item.type], px(item.x),
                                   px(item.y), px(item.w), px(item.h), h, nullptr, wc.hInstance, nullptr);
            if (!a)
                return 13;
            wins.push_back(a);
            before.push_back(body(a));
        }
        BOOL nc{};
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_NCRENDERING_ENABLED, &nc, sizeof nc)))
            return 4;
        RECT original{};
        if (!GetWindowRect(h, &original))
            return 14;
        ShowWindow(h, SW_SHOWNOACTIVATE);
        for (int i = 0; i < 60 && !GetMenu(h); ++i)
            pump(40);
        pump(180);
        auto m = GetMenu(h);
        auto id = UINT(UINT_PTR(GetPropW(h, L"Macdows.WindowStyler.Adapter.v1")));
        bool valid = t.mask ? (id == 301 && m) : (!id && !m && !(GetWindowLongW(h, GWL_STYLE) & WS_CAPTION));
        printf("case=%d dpi=%d adapter=%u items=%zu\n", t.id, dpi, id, t.items.size());
        for (size_t i = 0; i < wins.size(); i++) {
            RECT now = body(wins[i]);
            auto old = before[i];
            if (!EqualRect(&now, &old)) {
                printf("delta[%zu]=(%ld,%ld,%ld,%ld)\n", i, now.left - old.left, now.top - old.top,
                       now.right - old.right, now.bottom - old.bottom);
                valid = false;
            }
        }
        if (m) {
            RECT r{};
            if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)))
                return 5;
            UINT msg = RegisterWindowMessageW(L"Macdows.WindowStyler.Diagnostics.v1");
            int count = 0;
            for (int i = 0; i < 3; ++i) {
                auto flags = GetMenuState(m, 0xefa0 + i, MF_BYCOMMAND);
                bool present = flags != UINT(-1), enabled = present && !(flags & MFS_DISABLED);
                int x = int(SendMessageW(h, msg, 16, i)), y = int(SendMessageW(h, msg, 17, i));
                printf("role=%d present=%d enabled=%d center=%d,%d\n", i, present, enabled,
                       x ? x - r.left : 0, y ? y - r.top : 0);
                valid &= enabled == bool(t.mask & (1 << i));
                if (present) {
                    valid &= abs(x - r.left - MulDiv(18 + 20 * count, GetDpiForWindow(h), 96)) <= 1;
                    valid &= y >= r.top && y < before[0].top;
                    ++count;
                } else
                    valid &= !x && !y;
            }
            TITLEBARINFOEX tb{};
            tb.cbSize = sizeof tb;
            SendMessageW(h, WM_GETTITLEBARINFOEX, 0, (LPARAM)&tb);
            for (int i = 2; i <= 5; i++)
                if (i != 4)
                    valid &= IsRectEmpty(&tb.rgrect[i]) && (tb.rgstate[i] & 0x8001) == 0x8001;
            auto press = [&](UINT commandId) {
                SendMessageW(h, WM_ENTERMENULOOP, 0, 0);
                SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(commandId, MF_MOUSESELECT), LPARAM(GetMenu(h)));
                SendMessageW(h, WM_MENUSELECT, MAKEWPARAM(0, 0xffff), 0);
                SendMessageW(h, WM_EXITMENULOOP, 0, 0);
                SendMessageW(h, WM_COMMAND, commandId, 0);
                pump(240);
            };

            // Exercise the command path even when the system menu reports disabled.
            const int old = closes;
            for (int role = 1; role < 3; role++) {
                if ((t.mask & (1 << role)) || GetMenuState(m, 0xefa0 + role, MF_BYCOMMAND) == UINT(-1))
                    continue;
                press(0xefa0 + role);
                valid &= !IsIconic(h) && !IsZoomed(h) && closes == old;
            }
            RECT outer{};
            valid &= GetWindowRect(h, &outer) && EqualRect(&outer, &original);
            const int dx = px(22), dy = px(12), dw = t.kind == 5 ? px(64) : 0;
            // A real move and width change must use the new DWM frame, and the
            // original client and each child must follow without an extra header.
            for (int step : {1, 0}) {
                int mx = dx * step, my = dy * step, grow = dw * step;
                if (!SetWindowPos(h, nullptr, original.left + mx, original.top + my,
                                  original.right - original.left + grow, original.bottom - original.top,
                                  SWP_NOACTIVATE | SWP_NOZORDER))
                    return 15;
                pump(180);
                RECT frame{};
                if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof frame)))
                    return 16;
                valid &= GetMenu(h) == m && frame.left == r.left + mx && frame.top == r.top + my &&
                         frame.right == r.right + mx + grow;
                for (size_t i = 0; i < wins.size(); ++i) {
                    RECT expected = before[i], now = body(wins[i]);
                    OffsetRect(&expected, mx, my);
                    if (!i)
                        expected.right += grow;
                    if (!EqualRect(&expected, &now)) {
                        printf("body mismatch step=%d index=%zu\n", step, i);
                        valid = false;
                    }
                }
                int pos = 0;
                for (int role = 0; role < 3; ++role) {
                    UINT command = 0xefa0 + role;
                    if (GetMenuState(m, command, MF_BYCOMMAND) == UINT(-1))
                        continue;
                    RECT item{};
                    POINT center{LONG(SendMessageW(h, msg, 16, role)), LONG(SendMessageW(h, msg, 17, role))};
                    bool found = false;
                    for (int i = 0; i < GetMenuItemCount(m); ++i)
                        if (GetMenuItemID(m, i) == command && GetMenuItemRect(h, m, i, &item) &&
                            PtInRect(&item, center))
                            found = true;
                    valid &= found && abs(center.x - frame.left - px(18 + 20 * pos)) <= 1 &&
                             center.y >= frame.top && center.y < before[0].top + my;
                    ++pos;
                }
                valid &= pos == count;
                printf("move=%d,%d grow=%d menuItems=%d valid=%d\n", mx, my, grow, pos, valid);
            }

            SendMessageW(h, WM_COMMAND, 0xefa0, 0);
            pump(80);
            valid &= closes == old;
            if (t.mask & 2) {
                press(0xefa1);
                valid &= IsIconic(h) != FALSE;
                ShowWindow(h, SW_SHOWNOACTIVATE);
                pump(250);
                valid &= !IsIconic(h) && GetMenu(h) == m;
                for (size_t i = 0; i < wins.size(); i++) {
                    auto now = body(wins[i]);
                    valid &= EqualRect(&before[i], &now) != 0;
                }
            }
            press(0xefa0);
            valid &= IsWindow(h) && closes == old + 1;

            printf("veto=%d\n", closes - old);
            fflush(stdout);
        }
        printf("%s variant %d\n", valid ? "PASS" : "FAIL", k);
        passed &= valid;
        DestroyWindow(h);
    }
    return passed ? 0 : 6;
}
