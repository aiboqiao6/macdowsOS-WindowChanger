#include "../outer-title.h"
#include <cstdio>
#include <cstdlib>
using namespace styler::outer;

namespace {
void pump(unsigned ms = 100) {
    auto end = GetTickCount64() + ms;
    do {
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (GetTickCount64() >= end) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 8, QS_ALLINPUT);
    } while (true);
}
int fail(int line, const char *condition) {
    printf("FAIL line=%d error=%lu condition=%s\n", line, GetLastError(), condition);
    return 1;
}
#define CHECK(expr) do { if (!(expr)) return fail(__LINE__, #expr); } while (0)
constexpr wchar_t sample[] = L"OuterTitle.Sample.Window";
constexpr UINT Change = WM_APP + 90;
LRESULT CALLBACK Sample(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) {
        SetPropW(w, L"VetoCount", HANDLE(UINT_PTR(GetPropW(w, L"VetoCount")) + 1));
        return 0;
    }
    const bool clientDrawn = GetPropW(w, L"ClientDrawn") != nullptr;
    if (msg == WM_NCCALCSIZE && clientDrawn) return 0;
    if (msg == WM_SYSCOMMAND && (clientDrawn || !(GetWindowLongW(w, GWL_STYLE) & WS_CAPTION)))
        return 0; // A custom frame that consumes system commands.
    if (msg == Change) {
        switch (wp) {
        case 1: SetWindowTextW(w, L"Document && Changed"); break;
        case 2: SetWindowPos(w, nullptr, 210, 250, 620, 330, SWP_NOZORDER); break;
        case 3: ShowWindow(w, SW_HIDE); break;
        case 4: ShowWindow(w, SW_SHOW); break;
        case 5: ShowWindow(w, SW_RESTORE); break;
        case 6: DestroyWindow(w); break;
        case 8: SetWindowTextW(w, L""); break;
        case 9: SetWindowTextW(w, std::wstring(1700, L'A').c_str()); break;
        case 10: SetWindowLongW(w, GWL_EXSTYLE, GetWindowLongW(w, GWL_EXSTYLE) | WS_EX_TOOLWINDOW); break;
        case 12:
        case 13:
            if (wp == 12) SetPropW(w, L"ClientDrawn", w);
            else RemovePropW(w, L"ClientDrawn");
            SetWindowPos(w, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);
            break;
        case 11:
            SetWindowLongW(w, GWL_STYLE, WS_VISIBLE | WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
            SetWindowPos(w, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE);
            break;
        case 7: SetWindowLongW(w, GWL_STYLE, GetWindowLongW(w, GWL_STYLE) & ~WS_MINIMIZEBOX); break;
        }
        return 0;
    }
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(w, msg, wp, lp);
}
int child() {
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = sample;
    cls.lpfnWndProc = Sample;
    CHECK(RegisterClassW(&cls));
    CHECK(CreateWindowExW(0, sample, L"Document", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                          120, 180, 540, 320, nullptr, nullptr, cls.hInstance, nullptr));
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}
struct Process {
    PROCESS_INFORMATION info{};
    HWND w{};
    ~Process() {
        if (w && IsWindow(w)) PostMessageW(w, Change, 6, 0);
        if (info.hProcess) {
            WaitForSingleObject(info.hProcess, 1500);
            CloseHandle(info.hProcess);
            CloseHandle(info.hThread);
        }
    }
};
unsigned checksum(HWND w, int width, int height) {
    HDC dc = GetDC(w);
    unsigned hash = 0;
    for (int y = 2; y < height - 2; y += 2)
        for (int x = height * 3; x < width - 2; x += 2) hash = hash * 31 + GetPixel(dc, x, y);
    ReleaseDC(w, dc);
    return hash;
}
}
int wmain(int argc, wchar_t **) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) return child();
    for (int dpi : {96,120,144,168,192,240,288}) {
        Geometry g;
        CHECK(g.place({100, 120, 1000, 700}, {0, 0, 1920, 1080}, dpi, false));
        CHECK(!g.compact && g.rect.top + g.bar == 120);
        for (int i = 0; i < 3; ++i) {
            CHECK(g.hit(g.center(i), g.bar/2) == i);
            CHECK(g.hit(g.center(i), g.bar) == -1);
        }
        auto region = g.region();
        CHECK(region && !PtInRegion(region, 0, 0) && !PtInRegion(region, 200, 200));
        CHECK(PtInRegion(region, g.center(0), g.bar/2));
        DeleteObject(region);
        CHECK(g.place({150, 220, 195, 320}, {0, 0, 1920, 1080}, dpi, false));
        region = g.region();
        CHECK(region && PtInRegion(region, g.center(2), g.bar/2) &&
              !PtInRegion(region, g.center(2), g.bar + 20) && !PtInRegion(region, 20, g.bar + 20));
        DeleteObject(region);
        CHECK(g.place({-400, 130, 300, 520}, {0, 0, 1920, 1080}, dpi, false));
        CHECK(g.rect.left == 0 && g.hole.left < 0);
        CHECK(g.place({-1920,0,0,1040}, {-1920,0,0,1040}, dpi, false) && g.compact && g.bar == g.px(4));
        CHECK(g.place({-1920,0,0,1040}, {-1920,0,0,1040}, dpi, true) && g.bar == g.px(32));
    }
    puts("PASS geometry, region, DPI, negative monitor and docked reveal");
    Process p;
    wchar_t file[MAX_PATH]{};
    GetModuleFileNameW(nullptr, file, MAX_PATH);
    auto args = std::wstring(L"\"") + file + L"\" child";
    STARTUPINFOW start{sizeof(start)};
    CHECK(CreateProcessW(file, args.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &p.info));
    for (int i = 0; i < 50 && !p.w; ++i) {
        pump(30);
        auto w = FindWindowW(sample, nullptr);
        DWORD pid{};
        if (GetWindowThreadProcessId(w, &pid) && pid == p.info.dwProcessId) p.w = w;
    }
    CHECK(p.w);
    const auto w = p.w;
    const auto host = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    CHECK(host);
    const auto before = GetWindowLongW(w, GWL_STYLE);
    RECT original{}, now{};
    GetWindowRect(w, &original);
    Frame f;
    CHECK(!f.attach(host, w, 0));
    CHECK(f.attach(host, w, p.info.dwProcessId));
    pump();
    auto h = f.handle();
    CHECK(IsWindowVisible(h));
    CHECK(GetWindowRect(w, &now) && EqualRect(&original, &now));
    CHECK(GetWindowLongW(w, GWL_STYLE) == before);
    RECT rect{};
    GetWindowRect(h, &rect);
    auto px = [h](int value) { return MulDiv(value, GetDpiForWindow(h), 96); };
    auto point = [&](int role) { return MAKELPARAM(px(18 + role * 20), px(16)); };
    auto pixel = [&](int role, int offset) {
        UpdateWindow(h);
        auto dc = GetDC(h);
        auto color = GetPixel(dc, px(18 + role * 20) + px(offset), px(16));
        ReleaseDC(h, dc);
        return color;
    };
    auto click = [&](int i) {
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, point(i));
        SendMessageW(h, WM_LBUTTONUP, 0, point(i));
        pump(240);
    };
    auto change = [&](int op) { PostMessageW(w, Change, op, 0); pump(230); };
    auto hash = checksum(h, rect.right - rect.left, px(32));
    change(1);
    CHECK(hash != checksum(h, rect.right - rect.left, px(32)));
    wchar_t name[100]{};
    CHECK(GetWindowTextW(h, name, 100) && !lstrcmpW(name, L"Document && Changed"));
    change(8);
    CHECK(!IsWindowVisible(h) && f.valid());
    change(9);
    CHECK(IsWindowVisible(h) && GetWindowTextLengthW(h) == 1700 && f.valid());
    change(1);
    puts("PASS transient blank and long caption restore without duplicate frame");
    change(2);
    CHECK(GetWindowRect(h, &now) && now.left != rect.left && now.top != rect.top);
    CHECK(WindowFromPoint({360, 340}) == w);
    puts("PASS title refresh, move, resize, body hit and unchanged target");
    RECT oldFrame{}, oldTarget{}, movedFrame{}, movedTarget{};
    CHECK(GetWindowRect(h, &oldFrame) && GetWindowRect(w, &oldTarget));
    const auto grab = MAKELPARAM(px(98), px(16));
    SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, grab);
    CHECK(GetCapture() == h);
    SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(px(98) + 35, px(16) + 22));
    // Both HWNDs must have moved before the event queue is pumped.
    OffsetRect(&oldFrame, 35, 22);
    OffsetRect(&oldTarget, 35, 22);
    CHECK(GetWindowRect(h, &movedFrame) && EqualRect(&movedFrame, &oldFrame));
    CHECK(GetWindowRect(w, &movedTarget) && EqualRect(&movedTarget, &oldTarget));
    SendMessageW(h, WM_LBUTTONUP, 0, grab);
    CHECK(GetCapture() != h);
    pump();
    CHECK(GetWindowRect(h, &movedFrame) && EqualRect(&movedFrame, &oldFrame));
    puts("PASS atomic outer frame and target drag");
    for (int i = 0; i < 3; ++i) {
        const auto base = pixel(i, 0);
        SendMessageW(h, WM_MOUSEMOVE, 0, point(i));
        CHECK(pixel(i, 0) != base);
        const auto hot = pixel(i, 4);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, point(i));
        CHECK(pixel(i, 4) != hot);
        SendMessageW(h, WM_LBUTTONUP, 0, point(4));
        CHECK(!IsIconic(w) && !IsZoomed(w) && !GetPropW(w, L"VetoCount"));
    }
    click(0);
    CHECK(UINT_PTR(GetPropW(w, L"VetoCount")) == 1);
    click(2);
    CHECK(IsZoomed(w));
    SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(px(15), 1));
    pump();
    click(2);
    CHECK(!IsZoomed(w));
    click(1);
    CHECK(IsIconic(w) && !IsWindowVisible(h));
    change(5);
    CHECK(!IsIconic(w) && IsWindowVisible(h));
    change(3);
    CHECK(!IsWindowVisible(h));
    change(4);
    CHECK(IsWindowVisible(h));
    change(12);
    CHECK((GetWindowLongW(w, GWL_STYLE) & WS_CAPTION) == WS_CAPTION);
    click(2);
    CHECK(IsZoomed(w));
    SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(px(15), 1));
    pump();
    click(2);
    CHECK(!IsZoomed(w));
    change(13);
    puts("PASS client-drawn frame retaining WS_CAPTION executes zoom and restore");
    change(11);
    click(2);
    CHECK(IsZoomed(w));
    SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(px(15), 1));
    pump();
    click(2);
    CHECK(!IsZoomed(w));
    click(1);
    CHECK(IsIconic(w) && !IsWindowVisible(h));
    change(5);
    CHECK(!IsIconic(w) && IsWindowVisible(h));
    click(0);
    CHECK(UINT_PTR(GetPropW(w, L"VetoCount")) == 2);
    puts("PASS custom frame consumes system commands but executes zoom, restore, minimize and one close");
    SetWindowLongW(w, GWL_STYLE, before);
    change(10);
    CHECK(Eligible(w) && f.valid() && IsWindowVisible(h));
    CHECK(!styler::HasOuterTitleStyle(WS_POPUP | WS_SYSMENU, WS_EX_TOOLWINDOW));
    CHECK(!styler::HasOuterTitleStyle(WS_OVERLAPPEDWINDOW, WS_EX_NOACTIVATE));
    CHECK(!styler::HasOuterTitleStyle(WS_OVERLAPPEDWINDOW, WS_EX_TRANSPARENT));
    click(0);
    CHECK(UINT_PTR(GetPropW(w, L"VetoCount")) == 3);
    puts("PASS captioned tool and close veto, passive layers excluded");
    change(7);
    click(1);
    CHECK(!IsIconic(w));
    puts("PASS hover, press, drag-out, veto, zoom/restore, minimize, reveal, unsupported command");
    CHECK(PostMessageW(w, Change, 6, 0));
    const auto startDestroy = GetTickCount64();
    // EVENT_OBJECT_DESTROY crosses a process boundary. Wait for the
    // transition, not for a fixed scheduler interval under build load.
    while ((IsWindow(w) || IsWindowVisible(h) || f.valid()) &&
           GetTickCount64() - startDestroy < 5000) pump(12);
    printf("target=%d frame=%d valid=%d elapsed=%llu ms\n",
           int(IsWindow(w)), int(IsWindowVisible(h)), int(f.valid()), GetTickCount64() - startDestroy);
    CHECK(!IsWindow(w) && !IsWindowVisible(h) && !f.valid());
    DestroyWindow(host);
    puts("PASS target destruction");
    return 0;
}
