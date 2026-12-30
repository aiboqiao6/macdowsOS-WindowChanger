#ifndef NOMINMAX
#define NOMINMAX
#endif
// PW_RENDERFULLCONTENT can bypass WM_PRINT on a composited desktop.
// Keep the frame provider deterministic while exercising real HWND input,
// activation, timer dispatch, layered controls, and ownership cleanup.
#include <windows.h>
#include <dwmapi.h>
static HWND fixtureRoot{};
static UINT fixtureDpi{};
static int fixtureEdge{};
static int flutterDelta{};
static BOOL FixtureClientRect(HWND h, RECT *r) {
    if (!GetClientRect(h, r))
        return FALSE;
    if (h == fixtureRoot)
        r->bottom += flutterDelta;
    return TRUE;
}
static UINT FixtureDpi(HWND h) {
    return h == fixtureRoot && fixtureDpi ? fixtureDpi : GetDpiForWindow(h);
}
static HRESULT FixtureBounds(HWND h, DWORD key, PVOID value, DWORD size) {
    if (h == fixtureRoot && fixtureDpi && key == DWMWA_EXTENDED_FRAME_BOUNDS && size == sizeof(RECT)) {
        auto &r = *static_cast<RECT *>(value);
        if (!GetWindowRect(h, &r))
            return E_FAIL;
        r.left += fixtureEdge;
        r.right -= fixtureEdge;
        return S_OK;
    }
    return DwmGetWindowAttribute(h, key, value, size);
}
#define GetDpiForWindow FixtureDpi
#define DwmGetWindowAttribute FixtureBounds
static BOOL FixturePrint(HWND h, HDC dc, UINT) {
    SendMessageW(h, WM_PRINT, WPARAM(dc), 0);
    return TRUE;
}
#define GetClientRect FixtureClientRect
// Observe what the real layered-window API accepted, without changing
// desktops, sampling other windows or forcing a repaint in the assertion.
static HWND watchedBar{};
static int commits{};
static COLORREF submitted[3]{};
static BOOL ObserveLayer(HWND h, HDC dst, POINT *pos, SIZE *size, HDC src,
                         POINT *from, COLORREF key, BLENDFUNCTION *blend, DWORD flags) {
    const BOOL result = UpdateLayeredWindow(h, dst, pos, size, src, from, key, blend, flags);
    if (result && h == watchedBar && size && src) {
        for (int i = 0; i < 3; ++i)
            submitted[i] = GetPixel(src, (2 * i + 1) * size->cx / 6, size->cy / 2);
        ++commits;
    }
    return result;
}
#define UpdateLayeredWindow ObserveLayer
#define PrintWindow FixturePrint
// The inactive test desktop cannot become the system foreground.
// Only substitute that one observation; use real dispatcher active HWNDs.
static HWND testForeground{};
static HWND FixtureForeground() {
    return testForeground ? testForeground : GetForegroundWindow();
}
#define GetForegroundWindow FixtureForeground
#include "../measured-caption.h"
#undef GetForegroundWindow
#include <future>
#include <thread>
#include "../client-caption.h"
#undef PrintWindow
#undef UpdateLayeredWindow
#undef GetClientRect
#include <cstdio>

using namespace styler;
using namespace styler::measured;
namespace {
int prints{}, closes{}, contacts{}, testBaseline{};
bool painted{};
int menuWidth{};
HWND consumesSystemCommands{};
bool island{}, invalidCommand{};
HWND clientFrame{}, dialogFrame{}, compactFrame{}, fixedFrame{};
bool compactPainted{};
int compactPrints{};
POINT lastContact{};
POINT lastClick{-1, -1}, lastRelease{-2, -2};
LRESULT CALLBACK Target(HWND h, UINT m, WPARAM w, LPARAM l) {
    RECT rc{};
    if (m == WM_DPICHANGED && h == fixtureRoot)
        return 0;
    if (m == WM_SYSCOMMAND && h == consumesSystemCommands)
        return 0;
    if (m == WM_CLOSE) {
        ++closes;
        return 0;
    }
    if (m == WM_NCCALCSIZE)
        return 0;
    if (m == WM_ACTIVATE)
        return 0;
    int dpi = GetDpiForWindow(h);
    auto dip = [=](int x) { return MulDiv(x, dpi, 96); };
    int pitch = dip(46), cy = dip(testBaseline ? testBaseline : 17);
    if (h == compactFrame) {
        pitch = dip(32);
        cy = dip(14);
    }
    if (island && m == WM_GETTITLEBARINFOEX && l) {
        auto &roles = *reinterpret_cast<TITLEBARINFOEX *>(l);
        GetWindowRect(h, &rc);
        for (int i : {5, 3, 2}) {
            roles.rgrect[i] = {rc.right - pitch, rc.top + dip(4), rc.right, rc.top + 2 * cy};
            rc.right -= pitch;
        }
        if (invalidCommand)
            roles.rgstate[3] = STATE_SYSTEM_INVISIBLE;
        return 0;
    }
    if (m == WM_POINTERDOWN || m == WM_POINTERUPDATE || m == WM_POINTERUP) {
        lastContact = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ++contacts;
        return 0;
    }
    if (m == WM_LBUTTONUP)
        lastRelease = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    if (m == WM_LBUTTONDOWN) {
        lastClick = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        return 0;
    }
    if (m == WM_PRINT) {
        ++prints;
        auto dc = reinterpret_cast<HDC>(w);
        GetClientRect(h, &rc);
        FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
        if (h == fixtureRoot && flutterDelta) {
            FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
            RECT pane{dip(28), dip(12), rc.right - dip(28), rc.bottom};
            FillRect(dc, &pane, (HBRUSH)GetStockObject(WHITE_BRUSH));
            const bool tools = !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYERED);
            const int x = pane.right - dip(tools ? 18 : 14), y = pane.top + dip(tools ? 30 : 14);
            for (int i = -dip(10) / 2; i <= dip(10) / 2; ++i) {
                SetPixelV(dc, x + i, y + i, 0);
                SetPixelV(dc, x - i, y + i, 0);
            }
            if (tools) {
                const int tx = x - dip(32), radius = dip(6);
                RECT ring{tx - radius, y - radius, tx + radius, y + radius};
                FrameRect(dc, &ring, (HBRUSH)GetStockObject(BLACK_BRUSH));
                RECT label{rc.right/2 - dip(20), y - radius, rc.right/2 + dip(20), y + radius};
                FrameRect(dc, &label, (HBRUSH)GetStockObject(BLACK_BRUSH));
            }
            return 0;
        }
        if (h == fixedFrame) {
            const int x = rc.right - dip(16), y = dip(14);
            for (int i = -dip(5); i <= dip(5); ++i) {
                SetPixelV(dc, x + i, y + i, 0);
                SetPixelV(dc, x - i, y + i, 0);
            }
            return 0;
        }
        if (h == dialogFrame) {
            const int edge = dip(20);
            for (int i = -dip(5); i <= dip(5); ++i) {
                SetPixelV(dc, rc.right - edge + i, edge + i, 0);
                SetPixelV(dc, rc.right - edge + i, edge - i, 0);
            }
            return 0;
        }
        if (h == compactFrame) {
            ++compactPrints;
            if (!compactPainted)
                return 0;
            for (int i = -dip(4); i <= dip(4); ++i)
                SetPixelV(dc, rc.right - 3 * pitch - pitch / 2 + i, cy + i, 0);
        }
        if (!painted)
            return 0;
        if (island) {
            RECT logo{dip(16), dip(14), dip(31), dip(29)};
            FillRect(dc, &logo, (HBRUSH)GetStockObject(BLACK_BRUSH));
        }
        int side = dip(10), top = cy - side / 2, x = rc.right - pitch / 2;
        for (int i = 0; i < side; ++i) {
            int a = x + i - side / 2, b = a - pitch;
            SetPixelV(dc, b - pitch, cy, 0);
            SetPixelV(dc, b, top, 0);
            SetPixelV(dc, b, top + side - 1, 0);
            SetPixelV(dc, x - pitch - side / 2, top + i, 0);
            SetPixelV(dc, x - pitch - side / 2 + side - 1, top + i, 0);
            SetPixelV(dc, a, top + i, 0);
            SetPixelV(dc, a, top + side - i - 1, 0);
        }
        return 0;
    }
    if (m == WM_NCHITTEST) {
        if (flutterDelta && GetParent(h) == fixtureRoot)
            return HTCLIENT;
        GetWindowRect(h, &rc);
        int y = GET_Y_LPARAM(l) - rc.top;
        if (h == fixedFrame) {
            const int right = rc.right - GET_X_LPARAM(l);
            return y < dip(28) && (right <= dip(32) || (right > dip(36) && right <= dip(56))) ? HTCLIENT : HTCAPTION;
        }
        if (h == compactFrame) {
            int right = rc.right - GET_X_LPARAM(l);
            if (y < dip(5))
                return HTTOP;
            if (right <= dip(5))
                return HTRIGHT;
            return right <= 4 * pitch && y < dip(28) ? HTCLIENT : HTCAPTION;
        }
        if (y < dip(4))
            return HTTOP;
        if (y >= 2 * cy)
            return HTCLIENT;
        if (h == clientFrame || h == dialogFrame) {
            const int right = rc.right - GET_X_LPARAM(l);
            if (h == dialogFrame)
                return abs(right - dip(20)) < dip(10) && abs(y - dip(20)) < dip(10) ? HTCLIENT : HTCAPTION;
            for (int i = 0; i < 3; ++i)
                if (abs(right - pitch / 2 - i * pitch) < dip(10) && abs(y - cy) < dip(10))
                    return HTCLIENT;
            return HTCAPTION;
        }
        const int X = GET_X_LPARAM(l) - rc.left;
        if (island && X >= dip(16) && X < dip(31))
            return HTSYSMENU;
        if (island && X >= dip(40) && X < dip(300))
            return HTCLIENT;
        if (GET_X_LPARAM(l) - rc.left < menuWidth)
            return HTCLIENT;
        const int x = rc.right - GET_X_LPARAM(l);
        return x <= pitch ? HTCLOSE : x <= 2 * pitch ? HTMAXBUTTON : x <= 3 * pitch ? HTMINBUTTON : HTCAPTION;
    }
    return DefWindowProcW(h, m, w, l);
}
int presentations{};
void pump(unsigned ms, HWND pending = nullptr) {
    const auto end = GetTickCount64() + ms;
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == presentation::Message())
                ++presentations;
            DispatchMessageW(&msg);
        }
        auto now = GetTickCount64();
        if (now >= end || (pending && !IsOriginalTitlePending(pending)))
            break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD(end - now), QS_ALLINPUT);
    }
}
} // namespace
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("line %d failed: %s, prints=%d, error=%lu\n", __LINE__, #x, prints, GetLastError());           \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)
static winrt::com_ptr<IAccessible> ReadTitle(HWND h, DWORD object = DWORD(OBJID_TITLEBAR)) {
    winrt::com_ptr<IAccessible> result;
    AccessibleObjectFromWindow(h, object, IID_IAccessible, result.put_void());
    return result;
}
static bool RetiredTitle(IAccessible *a) {
    VARIANT self{}, state{};
    self.vt = VT_I4;
    long children = -1;
    if (!a || a->get_accChildCount(&children) != S_OK || children != 0 ||
        a->get_accState(self, &state) != S_OK || state.vt != VT_I4 ||
        state.lVal != (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE))
        return false;
    self.lVal = 5;
    return a->accDoDefaultAction(self) == E_NOTIMPL;
}
static bool OriginalTitle(HWND h) {
    auto a = ReadTitle(h);
    long children = 0;
    return a && a->get_accChildCount(&children) == S_OK && children == 5;
}
static LRESULT CALLBACK ClientRoute(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    LRESULT result{};
    return reinterpret_cast<ClientCaption *>(data)->Handle(h,m,w,l,result) ? result : DefSubclassProc(h,m,w,l);
}
int main(int argc, char **argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // Exercise the actual premultiplied DIB renderer, including the
    // opaque icon cover, disabled zoom and the two trimmed outer cells.
    HWND sampleRoot = CreateWindowW(L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, nullptr,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(sampleRoot);
    testForeground = sampleRoot;
    // A 15-DIP control occupies [10,25). Its center belongs at 18,
    // including when Windows maps the 96-DPI row onto a 144-DPI monitor.
    CHECK(Row::PictureInset(RECT{10,9,25,24},20)==8);
    CHECK(Row::PictureInset(RECT{10,9,26,25},20)==8);
    CHECK(Row::PictureInset(RECT{15,13,38,36},30)==12);
    CHECK(Row::PictureInset(RECT{20,18,50,48},40)==15);
    int samples = 0;
    for (int dpi : {96, 120, 144, 168, 192, 240, 288}) {
        const Scan scan{nullptr, 0, 0, dpi};
        const int cell = scan.dip(20);
        {
            Binding fixed;
            fixed.root = sampleRoot;
            fixed.family = Family::FixedViews;
            fixed.row.dpi = dpi;
            fixed.row.slot = {scan.dip(8), 0, cell, 0, scan.dip(14)};
            Surface lights(3 * cell, fixed.row.slot.height());
            CHECK(lights.old && fixed.commandMask() == 1);
            testForeground = HWND_MESSAGE;
            fixed.drawLights(lights, fixed.commandMask());
            CHECK(lights.pixels[lights.h / 2 * lights.w + fixed.row.slot.center(0)] == 0xffb5b5b5u);
            CHECK(fixed.allowedCommand(0) == SC_CLOSE);
            testForeground = sampleRoot;
            fixed.drawLights(lights, fixed.commandMask());
            for (int i = 0; i < 3; ++i) {
                const int x = fixed.row.slot.center(i), y = lights.h / 2;
                CHECK(fixed.index({x,y}) == i);
                CHECK(lights.pixels[y * lights.w + x] == (i ? 0xff969696u : 0xffff5f57u));
                CHECK(fixed.allowedCommand(i) == (i ? 0u : SC_CLOSE));
                const auto center = y * lights.w + x;
                const auto original = lights.pixels[center];
                fixed.feedback = i + 1;
                fixed.drawLights(lights, 1);
                CHECK((lights.pixels[center] == original) == (i != 0));
                fixed.drawLights(lights, 7);
                const auto hot = lights.pixels[center];
                const auto edge = center + scan.dip(4);
                const auto fill = lights.pixels[edge];
                fixed.feedback = -(i + 1);
                fixed.drawLights(lights, 7);
                CHECK((hot >> 24) == 255 && lights.pixels[edge] != fill);
                fixed.feedback = 0;
                fixed.drawLights(lights, 7);
                CHECK(lights.pixels[center] != hot);
                fixed.drawLights(lights, 1);
                CHECK(lights.pixels[center] == original);
            }
        }
        for (auto family : {Family::OwnedClose, Family::WebPair, Family::FlutterPanel}) {
            Binding b;
            b.root = sampleRoot;
            b.family = family;
            b.row.dpi = dpi;
            const int n = Row::lampCount(family);
            b.row.slot = {scan.dip(8), 0, cell};
            Surface row(4 * cell, cell), dots(3 * cell, cell);
            CHECK(row.old && dots.old);
            std::fill_n(row.pixels, row.w * row.h, 0x303030);
            Scan band{row.pixels, row.w, row.h, dpi};
            auto clear = [](int, int) { return true; };
            const int end = b.row.slot.left + b.row.slot.width();
            CHECK(!band.spareCells(b.row.slot, n, 0, [=](int x, int) { return x != end - 1; }));
            row.pixels[row.w * (cell / 2) + end - 2] = 0xf0f0f0;
            CHECK(!band.spareCells(b.row.slot, n, 0, clear));
            row.pixels[row.w * (cell / 2) + end - 2] = 0x303030;
            b.row.spare = band.spareCells(b.row.slot, n, 0, clear);
            CHECK(b.row.visibleLamps(family) == 3 && b.commandMask() == (1u << n) - 1);
            b.drawLights(dots, b.commandMask());
            for (int i = n; i < 3; ++i) {
                CHECK(!b.allowedCommand(i));
                CHECK(dots.pixels[cell / 2 * dots.w + b.row.slot.center(i)] == 0xff969696u);
            }
            b.row.spare = false;
            CHECK(b.row.visibleLamps(family) == n);
        }
        for (auto family : {Family::FixedPages, Family::PicturePages, Family::Views, Family::OwnedClose, Family::WebPair}) {
            Binding b;
            b.family = family;
            b.row.dpi = dpi;
            b.row.iconColor = 0x303030;
            b.row.iconHeight = family == Family::PicturePages ? cell : 0;
            const int lamps = Row::lampCount(family);
            b.row.slot = {0, 0, cell, lamps < 3 ? 0 : cell / 2 - scan.inkHalf()};
            Surface surface(lamps < 3 ? lamps * cell : b.row.slot.width(), cell);
            CHECK(surface.old);
            b.root = sampleRoot;
            b.drawLights(surface, b.commandMask());
            const DWORD colors[]{0xffff5f57u, 0xffffbd2eu, family == Family::Views ? 0xff28c840u : 0xff969696u};
            int count = -1;
            for (int i = 0; i < lamps; ++i) {
                const int cx = b.row.slot.center(i), cy = cell / 2;
                CHECK(b.index({cx, cy}) == i && surface.pixels[cy * surface.w + cx] == colors[i]);
                const int inkPixels = int(std::count(surface.pixels, surface.pixels + surface.w * cell, colors[i]));
                CHECK(inkPixels > 0 && (count < 0 || count == inkPixels));
                count = inkPixels;
                ++samples;
            }
            const DWORD margin = b.row.iconHeight ? 0xff303030u : 0u;
            for (int y = 0; y < cell; ++y)
                CHECK(surface.pixels[y * surface.w] == margin && surface.pixels[(y + 1) * surface.w - 1] == margin);
        }
    }
    std::puts("PASS compact rows, disabled spare lights and adjacent content at seven scales");
    std::puts("PASS fixed compositor close only, two inert lamps at seven scales");
    std::printf("%d lamp colors and footprints passed\n", samples);
    testForeground = nullptr;
    CHECK(DestroyWindow(sampleRoot));
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = Target;
    for (auto name :
         {L"Chrome_WidgetWin_Test", L"Chrome_RenderWidgetHostHWND", L"Intermediate D3D Window",
          L"Microsoft.UI.Content.DesktopChildSiteBridge", L"InputNonClientPointerSource", L"XamlTestFrame", L"FLUTTERVIEW"}) {
        wc.lpszClassName = name;
        CHECK(RegisterClassW(&wc));
    }
    {
        HWND frame = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_VISIBLE | WS_CLIPSIBLINGS | WS_MINIMIZEBOX,
                                   0, 0, 600, 400, nullptr, nullptr, wc.hInstance, nullptr);
        // USER32 supplies WS_CAPTION at creation. Match the style after
        // the web framework has removed its non-client decoration.
        CHECK(frame);
        SetWindowLongW(frame, GWL_STYLE, WS_VISIBLE | WS_CLIPSIBLINGS | WS_MINIMIZEBOX);
        CHECK(SetWindowPos(frame, nullptr, 0, 0, 600, 400, SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE));
        CHECK(Candidate(frame) == Family::None);
        HWND input = CreateWindowW(L"Chrome_RenderWidgetHostHWND", L"", WS_CHILD, 0, 0, 601, 400, frame, nullptr,
                                   wc.hInstance, nullptr);
        CHECK(input && Candidate(frame) == Family::None);
        HWND gpu = CreateWindowW(L"Intermediate D3D Window", L"", WS_CHILD | WS_VISIBLE, 0, 0, 600, 400, frame,
                                 nullptr, wc.hInstance, nullptr);
        CHECK(gpu && Candidate(frame) == Family::WebPair);
        CHECK(MoveWindow(input, 0, 0, 590, 400, FALSE) && Candidate(frame) == Family::None);
        CHECK(MoveWindow(input, 0, 0, 600, 400, FALSE) && Candidate(frame) == Family::WebPair);
        HWND extra = CreateWindowW(L"Chrome_RenderWidgetHostHWND", L"", WS_CHILD, 0, 0, 600, 400, frame, nullptr,
                                   wc.hInstance, nullptr);
        CHECK(extra && Candidate(frame) == Family::None);
        CHECK(DestroyWindow(frame));
        std::puts("Fixed web pair, rounded DPI, partial and duplicate proxy checks passed");
    }
    {
        const DWORD style = WS_VISIBLE | WS_CLIPSIBLINGS | WS_CAPTION | WS_SYSMENU;
        auto frame = CreateWindowExW(WS_EX_LAYERED, L"XamlTestFrame", L"Panel", style, 0, 0, 600, 400,
                                     nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(frame && SetLayeredWindowAttributes(frame, 0, 255, LWA_ALPHA));
        RECT rect{};
        CHECK(GetWindowRect(frame, &rect));
        POINT origin{rect.left, rect.top};
        CHECK(ScreenToClient(frame, &origin));
        auto view = CreateWindowW(L"FLUTTERVIEW", L"", WS_CHILD | WS_VISIBLE, origin.x, origin.y, 600, 401,
                                  frame, nullptr, wc.hInstance, nullptr);
        CHECK(view && Candidate(frame) == Family::FlutterPanel);
        fixtureRoot = frame;
        fixtureDpi = 144;
        for (int delta : {1, -1, 2, -2}) {
            flutterDelta = delta;
            Row probe{};
            CHECK(probe.read(frame, Family::FlutterPanel) == (abs(delta) == 1));
            if (abs(delta) == 1)
                CHECK(probe.spare && probe.slot.left + probe.slot.center(0) == 69 && probe.g.close.x == 537);
        }
        fixtureRoot = nullptr;
        fixtureDpi = 0;
        flutterDelta = 0;
        std::puts("Flutter client rounding and paint checks passed");
        auto ex = GetWindowLongW(frame, GWL_EXSTYLE);
        CHECK(SetWindowLongW(frame, GWL_EXSTYLE, (ex & ~WS_EX_LAYERED) | WS_EX_WINDOWEDGE));
        CHECK(Candidate(frame) == Family::FlutterPanel);
        fixtureRoot = frame;
        fixtureDpi = 144;
        flutterDelta = 1;
        Row tools{};
        CHECK(tools.read(frame, Family::FlutterPanel));
        CHECK(tools.spare && tools.g.close.x == 531 && tools.g.close.y == 63 && tools.slot.left + tools.slot.center(0) == 69);
        CHECK(tools.g.left > 483 + 20 && tools.g.right <= 558);
        fixtureRoot = nullptr;
        fixtureDpi = 0;
        flutterDelta = 0;
        CHECK(SetWindowLongW(frame, GWL_EXSTYLE, ex));
        std::puts("Flutter toolbar geometry and neighbor checks passed");
        CHECK(SetLayeredWindowAttributes(frame, 0, 210, LWA_ALPHA) && Candidate(frame) == Family::None);
        CHECK(SetLayeredWindowAttributes(frame, 0, 255, LWA_ALPHA));
        CHECK(MoveWindow(view, origin.x, origin.y, 560, 400, FALSE) && Candidate(frame) == Family::None);
        CHECK(MoveWindow(view, origin.x, origin.y, 600, 400, FALSE) && Candidate(frame) == Family::FlutterPanel);
        auto extra = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 1, 1, frame, nullptr, wc.hInstance, nullptr);
        CHECK(extra && Candidate(frame) == Family::None);
        CHECK(DestroyWindow(frame));
        std::puts("Flutter panel alpha, full view, rounding and sibling checks passed");
    }
    HWND owner = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    CHECK(owner);
    {
        auto client = CreateWindowW(L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 600, 400, nullptr, nullptr, wc.hInstance, nullptr);
        ClientCaption caption;
        CHECK(client && OriginalTitle(client) && SetWindowSubclass(client, ClientRoute, 1, DWORD_PTR(&caption)));
        CHECK(caption.Mount(client));
        auto stale = ReadTitle(client);
        CHECK(RetiredTitle(stale.get()) && ReadTitle(client, DWORD(OBJID_CLIENT)));
        caption.Drop(client);
        CHECK(OriginalTitle(client) && RetiredTitle(stale.get()));
        CHECK(RemoveWindowSubclass(client, ClientRoute, 1) && DestroyWindow(client));
        CHECK(RetiredTitle(stale.get()));
        std::puts("Client caption: MSAA title retired, client retained, stale object inert after destroy");
    }
    HWND h = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_OVERLAPPEDWINDOW, -12000, -10000, 1100, 680, nullptr,
                           nullptr, wc.hInstance, nullptr);
    CHECK(h);
    for (auto name : {L"Chrome_RenderWidgetHostHWND", L"Intermediate D3D Window"})
        CHECK(CreateWindowW(name, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1100, 680, h, nullptr, wc.hInstance, nullptr));
    ShowWindow(h, SW_SHOWNOACTIVATE);
    CHECK(Candidate(h) == Family::Views && GetForegroundWindow() != h);
    if (argc == 2 && !lstrcmpA(argv[1], "--dispatchers")) {
        CHECK(DestroyWindow(h));
        island = painted = true;
        auto makeFrame = [&]() -> HWND {
            HWND frame = CreateWindowW(L"XamlTestFrame", L"", WS_OVERLAPPEDWINDOW, -11000, -10000, 1100, 680,
                                       nullptr, nullptr, wc.hInstance, nullptr);
            const auto scale = GetDpiForWindow(frame);
            auto dip = [&](int n) { return MulDiv(n, scale, 96); };
            auto add = [&](LPCWSTR name, int x, int y, int width, int height) {
                return CreateWindowW(name, L"", WS_CHILD | WS_VISIBLE, dip(x), dip(y), dip(width), dip(height),
                                     frame, nullptr, wc.hInstance, nullptr);
            };
            const auto site = L"Microsoft.UI.Content.DesktopChildSiteBridge";
            if (!frame || !add(L"InputNonClientPointerSource", 0, 0, 0, 0) ||
                !add(site, 40, 8, 230, 32) || !add(site, 0, 40, 600, 30))
                return nullptr;
            ShowWindow(frame, SW_SHOWNOACTIVATE);
            return frame;
        };
        h = makeFrame();
        HWND controller = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(h && controller && SetPropW(owner, HostParentProperty, controller));
        CHECK(SetPropW(controller, presentation::readyKey, controller));
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        pump(1200, h);
        CHECK(GetPropW(h, InlineControlProperty));
        std::promise<HWND> created;
        auto result = created.get_future();
        std::jthread dispatcher([&](std::stop_token stop) {
            auto frame = makeFrame();
            SetActiveWindow(frame);
            created.set_value(GetActiveWindow() == frame ? frame : nullptr);
            while (!stop.stop_requested()) {
                MSG msg{};
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&msg);
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
            }
            DestroyWindow(frame);
        });
        auto peer = result.get();
        CHECK(peer && Candidate(peer) == Family::SystemIsland);
        CHECK(GetWindowThreadProcessId(peer, nullptr) != GetCurrentThreadId());
        auto transfer = [&] {
            // USER32 supplies no peer HWND across independent input queues.
            SendMessageW(h, WM_ACTIVATE, WA_INACTIVE, 0);
            pump(350);
            return GetPropW(peer, presentation::sentKey);
        };
        testForeground = h;
        CHECK(!transfer() && !presentations);
        testForeground = peer;
        presentation::Publish(peer, false, controller);
        CHECK(!GetPropW(peer, presentation::sentKey));
        CHECK(SetPropW(peer, RequestProperty, owner));
        CHECK(!transfer() && !presentations);
        RemovePropW(peer, RequestProperty);
        SendMessageW(h, WM_ACTIVATE, WA_INACTIVE, LPARAM(peer));
        SendMessageW(h, WM_ACTIVATE, WA_ACTIVE, 0);
        pump(350);
        CHECK(!GetPropW(peer, presentation::sentKey) && !presentations);
        CHECK(transfer() == controller && presentations == 1);
        CHECK(transfer() == controller && presentations == 1);
        testForeground = nullptr;
        dispatcher.request_stop();
        dispatcher.join();
        CHECK(!IsWindow(peer));
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) ==
              Acknowledged);
        CHECK(DestroyWindow(h) && DestroyWindow(owner) && DestroyWindow(controller));
        std::puts("PASS separate XAML dispatchers, focus reversal, outstanding request, SDK isolation, one notice");
        return 0;
    }
    if (argc == 2 && !lstrcmpA(argv[1], "--owned")) {
        painted = true;
        clientFrame = h;
        CHECK(DestroyWindow(FindWindowExW(h, nullptr, L"Intermediate D3D Window", nullptr)));
        CHECK(Candidate(h) == Family::ClientRow);
        for (int cy : {28, 38, 56, 70}) {
            testBaseline = cy;
            Row measured{};
            CHECK(measured.read(h, Family::ClientRow) && measured.slot);
            const auto expected = MulDiv(cy, GetDpiForWindow(h), 96);
            CHECK(abs(measured.y - expected) <= 1 && measured.bottom > expected);
        }
        testBaseline = 0;
        std::puts("PASS client commands measured across tall title rows");
        HWND controller = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(controller && SetPropW(owner, HostParentProperty, controller));
        CHECK(SetPropW(controller, presentation::readyKey, controller));
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        CHECK(GetPropW(h, InlineControlProperty));
        SetActiveWindow(h);
        pump(320);
        dialogFrame = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_POPUP, -10500, -10000, 580, 480,
                                    h, nullptr, wc.hInstance, nullptr);
        CHECK(dialogFrame);
        SetWindowLongW(dialogFrame, GWL_STYLE, WS_CLIPSIBLINGS);
        CHECK(SetWindowPos(dialogFrame, nullptr, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE |
                           SWP_NOMOVE | SWP_FRAMECHANGED | SWP_SHOWWINDOW));
        auto renderer = CreateWindowW(L"Chrome_RenderWidgetHostHWND", L"", WS_CHILD | WS_VISIBLE,
                                      0, 0, 300, 480, dialogFrame, nullptr, wc.hInstance, nullptr);
        CHECK(renderer && Candidate(dialogFrame) == Family::None);
        auto transfer = [&] {
            SetActiveWindow(h);
            SetActiveWindow(dialogFrame);
            pump(320);
            return GetActiveWindow() == dialogFrame && GetLastActivePopup(h) == dialogFrame &&
                   GetPropW(h, InlineControlProperty);
        };
        CHECK(transfer() && !presentations);
        pump(530);
        CHECK(!presentations); // A permanently narrow view gets no more attempts.
        CHECK(MoveWindow(renderer, 0, 0, 580, 480, FALSE) && Candidate(dialogFrame) == Family::OwnedClose);
        pump(530);
        CHECK(!presentations);
        CHECK(MoveWindow(renderer, 0, 0, 300, 480, FALSE));
        CHECK(transfer() && !presentations);
        SetActiveWindow(h);
        CHECK(MoveWindow(renderer, 0, 0, 580, 480, FALSE));
        pump(530);
        CHECK(!presentations); // Focus returned before the final check.
        CHECK(SetPropW(dialogFrame, RequestProperty, owner));
        CHECK(transfer() && !presentations);
        RemovePropW(dialogFrame, RequestProperty);
        CHECK(MoveWindow(renderer, 0, 0, 300, 480, FALSE));
        CHECK(transfer() && !presentations);
        CHECK(MoveWindow(renderer, 0, 0, 580, 480, FALSE));
        pump(530); // No reactivation after the renderer finishes layout.
        CHECK(presentations == 1 && GetPropW(dialogFrame, presentation::sentKey) == controller);
        CHECK(transfer() && presentations == 1);
        CHECK(SetPropW(dialogFrame, RequestProperty, owner) && Attach(dialogFrame, owner));
        RemovePropW(dialogFrame, RequestProperty);
        pump(260);
        CHECK(GetPropW(dialogFrame, InlineControlProperty) && GetPropW(h, InlineControlProperty));
        CHECK(SendMessageW(dialogFrame, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(dialogFrame, OwnerLeaseProperty))) ==
              Acknowledged);
        CHECK(DestroyWindow(dialogFrame) && GetPropW(h, InlineControlProperty));
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) ==
              Acknowledged);
        CHECK(DestroyWindow(h) && DestroyWindow(owner) && DestroyWindow(controller));
        std::puts("PASS delayed owned web dialog, one-shot render completion, focus cancellation, incomplete render surface, outstanding request, single notification, independent handback");
        return 0;
    }
    if (argc == 2 && !lstrcmpA(argv[1], "--compact-cold")) {
        // A precreated sibling becomes active before its first GPU frame.
        // Reproduce only the frame structure on the isolated test desktop.
        painted = true;
        HWND controller = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(controller && SetPropW(owner, HostParentProperty, controller));
        CHECK(SetPropW(controller, presentation::readyKey, controller));
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        SetActiveWindow(h);
        compactFrame = CreateWindowExW(WS_EX_WINDOWEDGE, L"Chrome_WidgetWin_Test", L"",
                                       WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPSIBLINGS,
                                       40, 40, 800, 600, nullptr, nullptr, wc.hInstance, nullptr);
        auto peer = compactFrame;
        CHECK(peer);
        for (auto name : {L"Chrome_RenderWidgetHostHWND", L"Intermediate D3D Window"})
            CHECK(CreateWindowW(name, L"", WS_CHILD | WS_VISIBLE, 0, 0, 800, 600, peer, nullptr, wc.hInstance, nullptr));
        CHECK(!IsWindowVisible(peer) && !GetPropW(peer, presentation::sentKey));
        ShowWindow(peer, SW_SHOWNOACTIVATE);
        testForeground = peer;
        SetActiveWindow(peer);
        pump(420);
        CHECK(GetActiveWindow() == peer && Candidate(peer) == Family::Views);
        CHECK(GetPropW(peer, presentation::sentKey) == controller && presentations == 1);
        const int dpi = GetDpiForWindow(peer);
        auto dip = [=](int x) { return MulDiv(x, dpi, 96); };
        auto hit = [&](int cell) {
            RECT rect{};
            GetWindowRect(peer, &rect);
            return SendMessageW(peer, WM_NCHITTEST, 0,
                                MAKELPARAM(rect.right - cell * dip(32) - dip(32) / 2, rect.top + dip(14)));
        };
        auto layout = [&] {
            RECT rect{};
            if (!GetPropW(peer, InlineControlProperty) || hit(3) != HTCLIENT ||
                FAILED(DwmGetWindowAttribute(peer, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))))
                return false;
            for (int n = 0; n < 3; ++n) {
                int x = int(SendMessageW(peer, DiagnosticMessage(), WPARAM(Metric::ButtonCenterX), n)) - rect.left;
                std::printf("compact lamp %d x=%d old=%d\n", n, x, int(hit(n)));
                if (abs(x - dip(18 + n * 20)) > 1 || hit(n) != HTCAPTION)
                    return false;
            }
            return true;
        };
        for (bool visible : {false, true}) {
            compactPrints = 0;
            CHECK(SetPropW(peer, RequestProperty, owner));
            CHECK(Attach(peer, owner));
            RemovePropW(peer, RequestProperty);
            CHECK(IsOriginalTitlePending(peer) && !GetPropW(peer, InlineControlProperty) && hit(0) == HTCLIENT);
            compactPainted = visible;
            pump(2200, peer);
            if (!visible) {
                CHECK(compactPrints == 3 && !GetPropW(peer, OwnerProperty) && hit(0) == HTCLIENT);
                CHECK(!GetPropW(peer, OwnerLeaseProperty) && !GetPropW(peer, InlineControlProperty));
                continue;
            }
            CHECK(compactPrints == 2 && layout());
            ShowWindow(peer, SW_MAXIMIZE);
            pump(900);
            CHECK(IsZoomed(peer) && layout());
            ShowWindow(peer, SW_RESTORE);
            pump(900);
            CHECK(!IsZoomed(peer) && layout());
            int count = compactPrints;
            pump(650);
            CHECK(count == compactPrints && presentations == 1);
            CHECK(SendMessageW(peer, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(peer, OwnerLeaseProperty))) ==
                  Acknowledged);
            CHECK(!GetPropW(peer, InlineControlProperty) && hit(0) == HTCLIENT && GetPropW(h, InlineControlProperty));
        }
        testForeground = nullptr;
        CHECK(DestroyWindow(peer));
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) ==
              Acknowledged);
        CHECK(DestroyWindow(h) && DestroyWindow(owner) && DestroyWindow(controller));
        std::puts("PASS active blank timeout, delayed compact caption, adjacent tool, zoom, restore, idle, handback");
        return 0;
    }
    if (argc == 2 && !lstrcmpA(argv[1], "--peer")) {
        // This case runs on an inactive desktop. The controller is local
        // to this fixture: the user's desktop receives no notifications.
        painted = true;
        HWND controller = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(controller && SetPropW(owner, HostParentProperty, controller));
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        CHECK(GetPropW(h, InlineControlProperty));
        auto peer = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_OVERLAPPEDWINDOW, -10000, -10000, 1100, 680,
                                  nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(peer);
        for (auto name : {L"Chrome_RenderWidgetHostHWND", L"Intermediate D3D Window"})
            CHECK(CreateWindowW(name, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1100, 680, peer, nullptr, wc.hInstance, nullptr));
        ShowWindow(peer, SW_SHOWNOACTIVATE);
        CHECK(Candidate(peer) == Family::Views);
        auto transfer = [&] {
            SetActiveWindow(h);
            SetActiveWindow(peer);
            pump(360);
            return GetActiveWindow() == peer && GetPropW(h, InlineControlProperty);
        };
        CHECK(transfer() && !GetPropW(peer, presentation::sentKey));
        CHECK(SetPropW(controller, presentation::readyKey, controller));
        CHECK(SetPropW(peer, RequestProperty, owner));
        CHECK(transfer() && !GetPropW(peer, presentation::sentKey));
        RemovePropW(peer, RequestProperty);
        SetActiveWindow(h);
        SetActiveWindow(peer);
        SetActiveWindow(h);
        pump(320);
        CHECK(!GetPropW(peer, presentation::sentKey));
        CHECK(transfer() && GetPropW(peer, presentation::sentKey) == controller);
        CHECK(!GetPropW(peer, presentation::measuredKey) && presentations == 1);
        CHECK(transfer() && GetPropW(peer, presentation::sentKey) == controller && presentations == 1);
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) ==
              Acknowledged);
        CHECK(!GetPropW(h, InlineControlProperty));
        CHECK(DestroyWindow(peer) && DestroyWindow(h) && DestroyWindow(owner) && DestroyWindow(controller));
        std::puts("PASS active sibling, paused controller, outstanding request, focus reversal, coalescing, handback");
        return 0;
    }
    RECT frame{};
    GetWindowRect(h, &frame);
    auto old = MAKELPARAM(frame.right - 25, frame.top + MulDiv(17, GetDpiForWindow(h), 96));
    for (int stage = 0; stage < 3; ++stage) {
        prints = 0;
        painted = false;
        CHECK(SetPropW(h, RequestProperty, owner));
        CHECK(Attach(h, owner));
        RemovePropW(h, RequestProperty);
        CHECK(IsOriginalTitlePending(h) && !GetPropW(h, InlineControlProperty));
        CHECK(OriginalTitle(h));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, old) == HTCLOSE);
        pump(250);
        CHECK(prints == 1);
        if (stage) {
            painted = stage == 1;
            SendMessageW(h, WM_ACTIVATE, WA_ACTIVE, 0);
            // WM_TIMER runs only after the GUI queue drains. Wait for
            // the pending lease transition instead of assuming two timer
            // deliveries within a fixed sleep on a busy desktop.
            pump(2500, h);
            if (painted) {
                CHECK(!IsOriginalTitlePending(h) && GetPropW(h, InlineControlProperty));
                CHECK(SendMessageW(h, WM_NCHITTEST, 0, old) == HTCAPTION);
                CHECK(prints == 2);
            } else
                CHECK(prints == 3 && !GetPropW(h, OwnerProperty));
        }
        if (stage != 2)
            CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) ==
                  Acknowledged);
        CHECK(!GetPropW(h, OwnerProperty) && !IsOriginalTitlePending(h) && !GetPropW(h, OwnerLeaseProperty));
        CHECK(!GetPropW(h, InlineControlProperty) && !GetPropW(h, AdapterProperty));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, old) == HTCLOSE);
        std::printf("stage %d passed, captures %d\n", stage, prints);
    }
    // Simulate a compositor-only frame already minimized when the
    // controller starts. No capture, metric or command interception yet.
    painted = true;
    for (int step = 0; step < 4; ++step) {
        painted = step != 3;
        HWND app = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_OVERLAPPEDWINDOW, -12000, -10000, 1100, 680,
                                 nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(app);
        ShowWindow(app, SW_SHOWMINNOACTIVE);
        CHECK(IsIconic(app) && Candidate(app) == Family::None);
        HWND gpu = CreateWindowExW(WS_EX_TRANSPARENT, L"Intermediate D3D Window", L"", WS_CHILD | WS_VISIBLE,
                                   0, 0, 1100, 680, app, nullptr, wc.hInstance, nullptr);
        CHECK(gpu && Candidate(app) == Family::None);
        EnableWindow(gpu, FALSE);
        CHECK(Candidate(app) == Family::IconicViews);
        prints = 0;
        CHECK(SetPropW(app, RequestProperty, owner) && Attach(app, owner));
        RemovePropW(app, RequestProperty);
        pump(190);
        CHECK(!prints && IsIconic(app) && IsOriginalTitlePending(app) && GetPropW(app, OwnerLeaseProperty) &&
              !GetPropW(app, InlineControlProperty) && !GetPropW(app, InlineProperty));
        if (step) {
            if (step == 2)
                CHECK(DestroyWindow(gpu));
            ShowWindow(app, SW_SHOWNOACTIVATE);
            CHECK(!IsIconic(app) && GetForegroundWindow() != app);
            RECT client{}, restored{}, bounds{};
            CHECK(GetClientRect(app, &client) && GetWindowRect(app, &restored));
            if (step == 3) {
                pump(950);
                CHECK(prints == 2 && IsOriginalTitlePending(app) && !GetPropW(app, InlineControlProperty));
                SendMessageW(app, WM_SIZE, SIZE_RESTORED, MAKELPARAM(client.right, client.bottom));
                pump(225);
                CHECK(prints == 2);
                painted = true;
                SendMessageW(app, WM_ACTIVATE, WA_ACTIVE, 0);
            }
            pump(2300, app);
            CHECK(!IsOriginalTitlePending(app));
            if (step == 1 || step == 3) {
                CHECK(prints == (step == 1 ? 1 : 3) && GetWindowRect(HWND(GetPropW(app, InlineControlProperty)), &bounds));
                const int scale = GetDpiForWindow(app);
                CHECK(bounds.left == restored.left + MulDiv(8, scale, 96));
                CHECK(SendMessageW(app, WM_NCHITTEST, 0,
                                   MAKELPARAM(restored.right - 25, restored.top + MulDiv(17, scale, 96))) == HTCAPTION);
                RECT current{};
                CHECK(GetClientRect(app, &current) && EqualRect(&client, &current));
            } else
                CHECK(!prints && !GetPropW(app, OwnerProperty));
        }
        if (step != 2)
            CHECK(SendMessageW(app, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(app, OwnerLeaseProperty))) ==
                  Acknowledged);
        CHECK(!GetPropW(app, OwnerProperty) && !GetPropW(app, OwnerLeaseProperty) && !IsOriginalTitlePending(app) &&
              !GetPropW(app, InlineControlProperty) && !GetPropW(app, AdapterProperty));
        CHECK(DestroyWindow(app));
        std::printf("iconic step %d passed, captures %d\n", step, prints);
    }
    CHECK(!RestoredFamily(Family::IconicIsland, Family::FixedViews));
    CHECK(!RestoredFamily(Family::IconicFixedViews, Family::ClientRow));
    for (bool removeSurface : {true, false}) {
        fixedFrame = CreateWindowW(L"Chrome_WidgetWin_Test", L"", WS_CAPTION | WS_MINIMIZEBOX | WS_CLIPSIBLINGS,
                                   -12000, -10000, 800, 600, nullptr, nullptr, wc.hInstance, nullptr);
        CHECK(fixedFrame);
        ShowWindow(fixedFrame, SW_SHOWMINNOACTIVE);
        auto gpu = CreateWindowExW(WS_EX_TRANSPARENT, L"Intermediate D3D Window", L"", WS_CHILD | WS_VISIBLE,
                                   0, 0, 800, 600, fixedFrame, nullptr, wc.hInstance, nullptr);
        CHECK(gpu && Candidate(fixedFrame) == Family::None);
        EnableWindow(gpu, FALSE);
        CHECK(Candidate(fixedFrame) == Family::IconicFixedViews);
        prints = 0;
        CHECK(SetPropW(fixedFrame, RequestProperty, owner) && Attach(fixedFrame, owner));
        RemovePropW(fixedFrame, RequestProperty);
        pump(190);
        CHECK(IsIconic(fixedFrame) && !prints && IsOriginalTitlePending(fixedFrame) &&
              !GetPropW(fixedFrame, InlineControlProperty));
        if (removeSurface)
            CHECK(DestroyWindow(gpu));
        ShowWindow(fixedFrame, SW_SHOWNOACTIVATE);
        CHECK(Candidate(fixedFrame) == (removeSurface ? Family::None : Family::FixedViews));
        pump(1500, fixedFrame);
        CHECK(!IsOriginalTitlePending(fixedFrame));
        if (removeSurface) {
            CHECK(!prints && !GetPropW(fixedFrame, OwnerProperty));
        } else {
            CHECK(prints && GetPropW(fixedFrame, InlineControlProperty));
            RECT box{};
            CHECK(SUCCEEDED(DwmGetWindowAttribute(fixedFrame, DWMWA_EXTENDED_FRAME_BOUNDS, &box, sizeof(box))));
            for (int i = 0; i < 3; ++i) {
                auto center = SendMessageW(fixedFrame, DiagnosticMessage(), WPARAM(Metric::ButtonCenterX), i);
                CHECK(abs(int(center) - box.left - MulDiv(18 + i * 20, GetDpiForWindow(fixedFrame), 96)) <= 1);
            }
            CHECK(SendMessageW(fixedFrame, DetachMessage(), WPARAM(owner),
                               LPARAM(GetPropW(fixedFrame, OwnerLeaseProperty))) == Acknowledged);
        }
        CHECK(!GetPropW(fixedFrame, OwnerLeaseProperty) && DestroyWindow(fixedFrame));
        fixedFrame = nullptr;
    }
    std::puts("PASS minimized fixed compositor restore and missing surface rollback");
    // Occupied navigation remains clickable. No caption, inset or outer
    // height may be added even when there is no space in the original row.
    painted = true;
    const auto dpi = GetDpiForWindow(h);
    RECT before{}, after{}, lights{}, outer{};
    POINT start{}, end{};
    CHECK(GetClientRect(h, &before) && ClientToScreen(h, &start));
    for (bool full : {false, true}) {
        end = {};
        menuWidth = full ? int(before.right) - 3 * MulDiv(46, dpi, 96) - 1 : MulDiv(125, dpi, 96);
        CHECK(SetPropW(h, RequestProperty, owner));
        CHECK(Attach(h, owner));
        RemovePropW(h, RequestProperty);
        CHECK(GetClientRect(h, &after) && EqualRect(&before, &after) && ClientToScreen(h, &end) && end.x == start.x &&
              end.y == start.y && GetWindowRect(h, &outer) && EqualRect(&frame, &outer));
        auto staleTitle = ReadTitle(h);
        const HWND oldPeer = GetDlgItem(HWND(GetPropW(h, InlineControlProperty)), 1);
        auto staleButton = ReadTitle(oldPeer, DWORD(OBJID_CLIENT));
        CHECK(staleButton);
        CHECK(RetiredTitle(staleTitle.get()) && ReadTitle(h, DWORD(OBJID_CLIENT)));
        CHECK(GetWindowRect(HWND(GetPropW(h, InlineControlProperty)), &lights));
        CHECK(lights.left == frame.left + MulDiv(8, dpi, 96) && lights.right - lights.left == 3 * MulDiv(20, dpi, 96) &&
              lights.top + (lights.bottom - lights.top) / 2 == frame.top + MulDiv(17, dpi, 96));
        if (!full) {
            const HWND bar = HWND(GetPropW(h, InlineControlProperty));
            const auto at = MAKELPARAM(MulDiv(10,dpi,96), MulDiv(10,dpi,96));
            DWORD_PTR context{};
            CHECK(GetWindowSubclass(bar, Binding::Part, Id, &context) && context);
            auto *binding = reinterpret_cast<Binding *>(context);
            SendMessageW(bar, WM_MOUSEMOVE, 0, at);
            CHECK(binding->feedback == 1);
            SendMessageW(bar, WM_MOUSELEAVE, 0, 0);
            CHECK(binding->feedback == 0);
            SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, at);
            CHECK(binding->feedback == -1);
            SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-2, -2));
            CHECK(binding->feedback == 0);
            SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, at);
            CHECK(binding->feedback == -1);
            SendMessageW(bar, WM_CANCELMODE, 0, 0);
            CHECK(binding->feedback == 0 && GetCapture() != bar);
            std::puts("PASS lamp hover leave hold drag-out reentry cancel");
            auto down = [&] {
                SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, at);
                return GetCapture()==bar;
            };
            auto release = [&] {
                SendMessageW(bar, WM_LBUTTONUP, 0, at);
                pump(0);
                return closes;
            };
            for (UINT interrupt : {WM_THEMECHANGED, WM_DISPLAYCHANGE, WM_DWMCOMPOSITIONCHANGED,
                                    WM_DWMCOLORIZATIONCOLORCHANGED, WM_SYSCOLORCHANGE, WM_SETTINGCHANGE,
                                    WM_ACTIVATEAPP, WM_ENTERSIZEMOVE}) {
                CHECK(down());
                SendMessageW(h,interrupt,interrupt==WM_SETTINGCHANGE ? SPI_SETNONCLIENTMETRICS : 0,0);
                CHECK(GetCapture()!=bar && release()==0);
                if (interrupt==WM_ENTERSIZEMOVE)
                    SendMessageW(h,WM_EXITSIZEMOVE,0,0);
            }
            const UINT keep=SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE;
            CHECK(down());
            CHECK(SetWindowPos(h,nullptr,frame.left+10,frame.top,0,0,keep));
            CHECK(SetWindowPos(h,nullptr,frame.left,frame.top,0,0,keep));
            CHECK(GetCapture()!=bar && release()==0);
            CHECK(down());
            CHECK(SetWindowPos(h,nullptr,0,0,0,0,keep|SWP_NOMOVE|SWP_HIDEWINDOW));
            CHECK(SetWindowPos(h,nullptr,0,0,0,0,keep|SWP_NOMOVE|SWP_SHOWWINDOW));
            CHECK(GetCapture()!=bar && release()==0);
            CHECK(down());
            CHECK(SetWindowPos(h,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE));
            CHECK(GetCapture()==bar);
            CHECK(release()==1);
            CHECK(GetCapture()!=bar);
            std::puts("PASS stale presses cancelled on display, theme, movement and hidden transitions; z-order preserves one close");
            const auto red = MAKELPARAM(lights.left + MulDiv(10,dpi,96), lights.top + MulDiv(10,dpi,96));
            const auto yellow = MAKELPARAM(lights.left + MulDiv(30,dpi,96), lights.top + MulDiv(10,dpi,96));
            const WPARAM primary = MAKEWPARAM(43, POINTER_MESSAGE_FLAG_PRIMARY);
            const WPARAM touch = MAKEWPARAM(43, POINTER_MESSAGE_FLAG_PRIMARY | POINTER_MESSAGE_FLAG_FIRSTBUTTON);
            auto begin = [&] { SendMessageW(bar, WM_POINTERDOWN, touch, red); };
            auto finish = [&] {
                SendMessageW(bar, WM_POINTERUP, primary, red);
                pump(0);
                return closes;
            };
            begin();
            SendMessageW(bar, WM_POINTERCAPTURECHANGED, 43, 0);
            CHECK(finish()==1);
            begin();
            SendMessageW(bar, WM_POINTERUPDATE, MAKEWPARAM(43, POINTER_MESSAGE_FLAG_CANCELED), red);
            CHECK(finish()==1);
            begin();
            SendMessageW(bar, WM_POINTERUP, primary, yellow);
            CHECK(finish()==1);
            begin();
            SendMessageW(h, WM_ACTIVATEAPP, FALSE, 0);
            CHECK(finish()==1);
            SendMessageW(bar, WM_POINTERDOWN, MAKEWPARAM(43, POINTER_MESSAGE_FLAG_FIRSTBUTTON), red);
            CHECK(finish()==1);
            begin();
            SendMessageW(bar, WM_POINTERUP, MAKEWPARAM(44, POINTER_MESSAGE_FLAG_PRIMARY), red);
            CHECK(release()==1 && GetCapture()!=bar);
            CHECK(finish()==2 && finish()==2);
            const auto oldKey = MAKELPARAM(frame.right - MulDiv(22,dpi,96), frame.top + MulDiv(17,dpi,96));
            const auto body = MAKELPARAM(frame.right - MulDiv(22,dpi,96), frame.top + MulDiv(100,dpi,96));
            contacts = 0;
            for (auto msg : {WM_POINTERDOWN, WM_POINTERUPDATE, WM_POINTERUP}) {
                SendMessageW(h, msg, touch, oldKey);
                SendMessageW(h, msg, touch, red);
            }
            CHECK(contacts==0);
            for (auto msg : {WM_POINTERDOWN, WM_POINTERUPDATE, WM_POINTERUP})
                SendMessageW(h, msg, touch, body);
            CHECK(contacts==3);
            std::puts("PASS primary pointer, capture loss, cancellation, wrong key, mouse isolation, retired keys and body");
            SendMessageW(bar, WM_LBUTTONDBLCLK, MK_LBUTTON, at);
            WINDOWPOS repeated{h, nullptr, frame.left, frame.top, frame.right-frame.left, frame.bottom-frame.top,
                               SWP_NOACTIVATE | SWP_NOZORDER};
            SendMessageW(h, WM_WINDOWPOSCHANGED, 0, LPARAM(&repeated));
            CHECK(GetCapture() == bar && release() == 3 && release() == 3);
            std::puts("PASS repeated layout and double-click deliver one vetoable close per release");
            const int previousCloses = closes;
            for (int id = 1; id <= 3; ++id) {
                HWND peer = GetDlgItem(bar,id);
                RECT rc{};
                CHECK(peer && IsWindowVisible(peer) && GetWindowRect(peer,&rc));
                CHECK(rc.left == lights.left + (id-1)*MulDiv(20,dpi,96) && rc.top == lights.top);
                CHECK(SendMessageW(peer,WM_NCHITTEST,0,red)==HTTRANSPARENT);
                auto accessible = ReadTitle(peer,DWORD(OBJID_CLIENT));
                VARIANT child{}, role{};
                child.vt = VT_I4;
                CHECK(accessible && accessible->get_accRole(child,&role)==S_OK && role.vt==VT_I4 &&
                      role.lVal==ROLE_SYSTEM_PUSHBUTTON);
                BSTR label{};
                CHECK(accessible->get_accName(child,&label)==S_OK && SysStringLen(label)>0);
                SysFreeString(label);
            }
            const HWND closePeer = GetDlgItem(bar,1);
            testForeground = h;
            CHECK(binding->refreshCommands());
            watchedBar = bar;
            commits = 0;
            const int priorPrints = prints;
            const auto colors = [](unsigned mask) {
                const COLORREF rgb[]{RGB(255,95,87), RGB(255,189,46), RGB(40,200,64)};
                for (int i = 0; i < 3; ++i)
                    if (submitted[i] != ((mask & (1u << i)) ? rgb[i] : RGB(150,150,150)) ||
                        !!IsWindowEnabled(GetDlgItem(watchedBar, i + 1)) != !!(mask & (1u << i)))
                        return false;
                return true;
            };
            EnableWindow(h,FALSE);
            CHECK(!IsWindowEnabled(closePeer) && commits == 1 && colors(0));
            SendMessageW(closePeer,BM_CLICK,0,0);
            EnableWindow(h,TRUE);
            CHECK(commits == 2 && colors(7));
            const auto menu = GetSystemMenu(h, FALSE);
            CHECK(menu && down());
            CHECK(commits == 3 && binding->feedback == -1 && !colors(7));
            SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, at);
            CHECK(commits == 3 && prints == priorPrints);
            CHECK(EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED) != UINT(-1));
            SendMessageW(h, WM_EXITMENULOOP, FALSE, 0);
            CHECK(commits == 4 && colors(6) && GetCapture() != bar && !down());
            SendMessageW(bar, WM_MOUSEMOVE, 0, at);
            CHECK(!binding->feedback && commits == 4 && colors(6));
            SendMessageW(closePeer, BM_CLICK, 0, 0);
            CHECK(EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | MF_ENABLED) != UINT(-1));
            SendMessageW(h, WM_EXITMENULOOP, FALSE, 0);
            CHECK(commits == 5 && colors(7));
            SendMessageW(h, WM_EXITMENULOOP, FALSE, 0);
            CHECK(commits == 5 && prints == priorPrints);
            CHECK(release() == previousCloses);
            const LONG initialStyle = GetWindowLongW(h, GWL_STYLE);
            CHECK(SetWindowLongW(h, GWL_STYLE, initialStyle & ~WS_MINIMIZEBOX));
            CHECK(colors(5));
            CHECK(SetWindowLongW(h, GWL_STYLE, initialStyle));
            CHECK(colors(7));
            const HWND green = GetDlgItem(bar,3);
            wchar_t maximize[96]{}, restore[96]{}, again[96]{};
            CHECK(GetWindowTextW(green, maximize, ARRAYSIZE(maximize)));
            consumesSystemCommands = h;
            auto clickLamp = [&](int i) {
                const auto pos = MAKELPARAM(MulDiv(10 + i * 20, dpi, 96), MulDiv(10, dpi, 96));
                SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, pos);
                SendMessageW(bar, WM_LBUTTONUP, 0, pos);
                pump(0);
            };
            clickLamp(2);
            CHECK(IsZoomed(h) && GetWindowTextW(green, restore, ARRAYSIZE(restore)) && wcscmp(maximize, restore));
            clickLamp(2);
            CHECK(!IsZoomed(h) && GetWindowTextW(green, again, ARRAYSIZE(again)) && !wcscmp(maximize, again));
            CHECK(IsWindowEnabled(green) && GetDlgItem(bar,3) == green);
            clickLamp(1);
            CHECK(IsIconic(h));
            ShowWindow(h, SW_SHOWNOACTIVATE);
            pump(0);
            CHECK(!IsIconic(h) && !IsZoomed(h));
            consumesSystemCommands = nullptr;
            std::puts("PASS custom client consumes system commands but lamps change actual placement");
            RECT returned{};
            CHECK(GetWindowRect(bar, &returned) && EqualRect(&lights, &returned));
            testForeground = HWND_MESSAGE;
            CHECK(binding->refreshCommands());
            for (int i = 0; i < 3; ++i)
                CHECK(submitted[i] == RGB(181,181,181) && IsWindowEnabled(GetDlgItem(bar,i+1)));
            testForeground = h;
            CHECK(binding->refreshCommands() && colors(7));
            testForeground = nullptr;
            watchedBar = nullptr;
            std::puts("PASS command colors, menu revocation, stable slots and maximize/restore labels");
            SendMessageW(bar,WM_COMMAND,MAKEWPARAM(1,BN_CLICKED),LPARAM(GetDlgItem(bar,2)));
            pump(0);
            CHECK(closes==previousCloses && IsWindowEnabled(closePeer));
            SendMessageW(closePeer,BM_CLICK,0,0);
            pump(0);
            CHECK(closes==previousCloses+1);
            std::puts("PASS native accessible buttons, slot geometry, transparent hit, disabled and mismatched actions");
        }
        auto role = [&](int x) {
            return SendMessageW(h, WM_NCHITTEST, 0,
                                MAKELPARAM(frame.left + MulDiv(x, dpi, 96), frame.top + MulDiv(17, dpi, 96)));
        };
        CHECK(role(18) == HTCAPTION && role(90) == HTCLIENT);
        CHECK(role(215) == (full ? HTCLIENT : HTCAPTION));
        const int advance = 2 * MulDiv(8, dpi, 96) + 3 * MulDiv(20, dpi, 96) - MulDiv(4, dpi, 96);
        const int first = MulDiv(18, dpi, 96), mid = MulDiv(17, dpi, 96);
        auto click = [&](int x, int y) {
            lastClick = {-1, -1};
            SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
            SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
        };
        click(first, mid);
        CHECK(lastClick.x == -1);
        click(first + advance, mid);
        CHECK(lastClick.x == first && lastClick.y == mid);
        click(first + advance, mid * 3);
        CHECK(lastClick.x == first + advance && lastClick.y == mid * 3);
        // A new tab can extend underneath the old minimize button.
        if (!full) {
            const int x = int(before.right) - 3 * MulDiv(46, dpi, 96) + 6;
            menuWidth = x - 7;
            CHECK(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, frame.top + mid)) == HTCLIENT);
            click(x, mid);
            CHECK(lastClick.x == x - advance);
            const auto wp = MAKEWPARAM(47, POINTER_MESSAGE_FLAG_PRIMARY | POINTER_MESSAGE_FLAG_FIRSTBUTTON);
            const auto pos = MAKELPARAM(frame.left + x, frame.top + mid);
            contacts = 0;
            SendMessageW(h, WM_POINTERDOWN, wp, pos);
            CHECK(contacts == 1 && lastContact.x == frame.left + x - advance && lastContact.y == frame.top + mid);
            const auto outside = MAKELPARAM(frame.left + first, frame.top + 3 * mid);
            SendMessageW(h, WM_POINTERUPDATE, wp, outside);
            CHECK(contacts == 2 && lastContact.x == frame.left + first - advance);
            SendMessageW(h, WM_POINTERUP, MAKEWPARAM(47, POINTER_MESSAGE_FLAG_PRIMARY), outside);
            CHECK(contacts == 3 && lastContact.x == frame.left + first - advance);
            SendMessageW(h, WM_POINTERUPDATE, wp, outside);
            CHECK(contacts == 4 && lastContact.x == frame.left + first);
            SendMessageW(h, WM_POINTERDOWN, wp, pos);
            SendMessageW(h, WM_POINTERCAPTURECHANGED, 47, 0);
            SendMessageW(h, WM_POINTERUPDATE, wp, outside);
            CHECK(contacts == 6 && lastContact.x == frame.left + first);
            std::puts("PASS pointer on shifted tab across retired minimize, drag out, release and lost capture");
        }
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, old) == HTCAPTION);
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) == Acknowledged);
        CHECK(OriginalTitle(h) && RetiredTitle(staleTitle.get()));
        CHECK(!IsWindow(oldPeer));
        const int detachedCloses = closes;
        VARIANT child{};
        child.vt = VT_I4;
        staleButton->accDoDefaultAction(child);
        pump(0);
        CHECK(closes == detachedCloses);
        std::puts("PASS detached accessible button inert");
        std::puts("Measured MSAA: pending intact, active suppressed, restored after detach");
        CHECK(role(18) == HTCLIENT);
        click(first, mid);
        CHECK(lastClick.x == first && lastClick.y == mid);
        CHECK(!GetPropW(h, InlineControlProperty) && !GetPropW(h, OwnerLeaseProperty));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, old) == HTCLOSE);
    }
    std::puts("inline menu and full row passed");
    // Change the fixture's DWM margins and backing pixels independently
    // of the monitor. Keep a real HWND, private timer and command path.
    fixtureRoot = h;
    fixtureDpi = 96;
    menuWidth = 125;
    CHECK(SetPropW(h, RequestProperty, owner));
    CHECK(Attach(h, owner));
    RemovePropW(h, RequestProperty);
    const HWND dpiBar = HWND(GetPropW(h, InlineControlProperty));
    CHECK(dpiBar);
    const int baselineCloses = closes;
    for (int next : {144, 192, 96}) {
        const auto oldAt = MAKELPARAM(MulDiv(10, fixtureDpi, 96), MulDiv(10, fixtureDpi, 96));
        SendMessageW(dpiBar, WM_LBUTTONDOWN, MK_LBUTTON, oldAt);
        CHECK(GetCapture() == dpiBar);
        fixtureDpi = next;
        fixtureEdge = next == 144 ? 9 : next == 192 ? 16 : 0;
        auto px = [=](int n) { return MulDiv(n, next, 96); };
        menuWidth = px(125);
        if (next == 144)
            SendMessageW(h, WM_ENTERSIZEMOVE, 0, 0);
        if (next == 192)
            ShowWindow(h, SW_HIDE);
        SendMessageW(h, WM_DPICHANGED, MAKEWPARAM(next, next), LPARAM(&frame));
        if (next == 144) {
            RECT oldLights{}, moving{};
            CHECK(GetWindowRect(dpiBar, &oldLights));
            const UINT keep = SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE;
            CHECK(SetWindowPos(h, nullptr, frame.left + 50, frame.top, 0, 0, keep));
            CHECK(GetWindowRect(dpiBar, &moving) && moving.left == oldLights.left + 50);
            CHECK(SetWindowPos(h, nullptr, frame.left, frame.top, 0, 0, keep));
        }
        if (next == 192)
            ShowWindow(h, SW_SHOWNOACTIVATE);
        CHECK(GetCapture() != dpiBar);
        SendMessageW(dpiBar, WM_LBUTTONDOWN, MK_LBUTTON, oldAt);
        CHECK(GetCapture() != dpiBar);
        SendMessageW(dpiBar, WM_LBUTTONUP, 0, oldAt);
        auto cx = [&](int i) { return SendMessageW(h, DiagnosticMessage(), WPARAM(Metric::ButtonCenterX), i); };
        CHECK(cx(0) == 0);
        contacts = 0;
        SendMessageW(h, WM_POINTERDOWN, MAKEWPARAM(43, POINTER_MESSAGE_FLAG_PRIMARY),
                     MAKELPARAM(frame.left + 96, frame.top + 16));
        CHECK(contacts == 0);
        lastClick = {-1, -1};
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(96, 16));
        CHECK(lastClick.x == -1);
        pump(380);
        CHECK(closes == baselineCloses && GetPropW(h, InlineControlProperty) == dpiBar);
        CHECK(GetWindowRect(h, &outer) && EqualRect(&frame, &outer));
        CHECK(GetClientRect(h, &after) && EqualRect(&before, &after));
        CHECK(GetWindowRect(dpiBar, &lights) && lights.right - lights.left == px(60));
        for (int i = 0; i < 3; ++i)
            CHECK(cx(i) == frame.left + fixtureEdge + px(18 + i * 20));
        const int advance = fixtureEdge + px(72);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(advance + px(18), px(17)));
        CHECK(lastClick.x == px(18) && lastClick.y == px(17));
        SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(advance + px(18), px(17)));
        CHECK(lastRelease.x == px(18));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.right - px(23), frame.top + px(17))) == HTCAPTION);
        if (next == 144) {
            SendMessageW(h, WM_EXITSIZEMOVE, 0, 0);
            pump(280);
        }
        const int settled = prints;
        pump(220);
        CHECK(settled == prints);
        std::printf("PASS simulated DPI %d edge %d centers %d %d %d, no stale input or idle captures\n",
                    next, fixtureEdge, px(18), px(38), px(58));
    }
    CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) == Acknowledged);
    CHECK(!IsWindow(dpiBar));
    fixtureRoot = nullptr;
    fixtureDpi = 0;
    DestroyWindow(h);
    menuWidth = 0;
    island = true;
    auto dip = [&](int x) { return MulDiv(x, dpi, 96); };
    for (bool fixed : {false, true}) {
        const DWORD styles = fixed ? WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX : WS_OVERLAPPEDWINDOW;
        h = CreateWindowW(L"XamlTestFrame", L"", styles, -12000, -10000, 1100, 680, nullptr, nullptr, wc.hInstance,
                          nullptr);
        CHECK(h);
        auto child = [&](LPCWSTR name, int x, int y, int width, int height) {
            return CreateWindowW(name, L"", WS_CHILD | WS_VISIBLE, x, y, width, height, h, nullptr, wc.hInstance,
                                 nullptr);
        };
        auto site = L"Microsoft.UI.Content.DesktopChildSiteBridge";
        CHECK(child(L"InputNonClientPointerSource", 0, 0, 0, 0));
        HWND tabs = child(site, dip(40), dip(8), dip(230), dip(32));
        HWND below = child(site, 0, dip(40), 1100, dip(30));
        CHECK(tabs && below);
        ShowWindow(h, SW_SHOWMINNOACTIVE);
        CHECK(IsIconic(h) && Candidate(h) == Family::IconicIsland);
        ShowWindow(below, SW_HIDE);
        CHECK(Candidate(h) == Family::None);
        ShowWindow(below, SW_SHOWNOACTIVATE);
        prints = 0;
        painted = true;
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        pump(190);
        CHECK(!prints && IsIconic(h) && IsOriginalTitlePending(h) && !GetPropW(h, InlineProperty));
        HWND blocker = fixed ? child(site, 0, 0, 1100, 680) : nullptr;
        ShowWindow(h, SW_SHOWNOACTIVATE);
        if (fixed) {
            pump(350);
            CHECK(blocker && !prints && IsOriginalTitlePending(h));
            CHECK(DestroyWindow(blocker));
        }
        pump(1600, h);
        CHECK(prints && GetPropW(h, InlineControlProperty) && !IsOriginalTitlePending(h));
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) == Acknowledged);
        CHECK(!GetPropW(h, OwnerProperty) && !GetPropW(h, InlineProperty));
        std::printf("PASS minimized XAML restore with original row, modal=%d\n", fixed);
        auto overlay = child(site, 0, 0, 1100, 680);
        HWND modal{};
        CHECK(overlay && Candidate(h, &modal) == Family::CoveredIsland && modal == overlay);
        // A full site alone must never be treated as a usable frame.
        ShowWindow(tabs, SW_HIDE);
        CHECK(Candidate(h) == Family::None);
        ShowWindow(tabs, SW_SHOWNA);
        prints = 0;
        CHECK(SetPropW(h, RequestProperty, owner) && Attach(h, owner));
        RemovePropW(h, RequestProperty);
        pump(240);
        CHECK(IsOriginalTitlePending(h) && !GetPropW(h, InlineControlProperty) && prints == 0);
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) == Acknowledged);
        CHECK(!IsOriginalTitlePending(h) && !GetPropW(h, OwnerLeaseProperty));
        DestroyWindow(overlay);
        CHECK(Candidate(h) == Family::SystemIsland);
        RECT orig{}, origBelow{}, current{}, check{}, base{};
        CHECK(GetWindowRect(h, &base) && GetWindowRect(tabs, &orig) && GetWindowRect(below, &origBelow));
        // Faded title marks: reconstruct only from cross-checked native roles.
        Row faded{};
        faded.dpi = dpi;
        Surface framePixels(1100, dip(46));
        CHECK(framePixels.old);
        std::fill_n(framePixels.pixels, framePixels.w * framePixels.h, 0x202020);
        const Scan scan{framePixels.pixels, 1100, framePixels.h, int(dpi)};
        RECT bounds{1100 - 3 * dip(46), 0, 1100, 2 * dip(17) - dip(4)};
        CHECK(faded.systemCommands(h, base, bounds, scan, 0, 0) && faded.g.color == 0x202020);
        invalidCommand = true;
        CHECK(!faded.systemCommands(h, base, bounds, scan, 0, 0));
        invalidCommand = false;
        bounds.left += dip(20);
        CHECK(!faded.systemCommands(h, base, bounds, scan, 0, 0));
        // A menu flush with the bottom of a maximized tab site is not
        // part of the icon, even when it is in the same print buffer.
        RECT icon{dip(16), dip(8), dip(30), dip(24)}, menu{0, dip(32), 1100, dip(46)};
        FillRect(framePixels.dc, &icon, (HBRUSH)GetStockObject(WHITE_BRUSH));
        FillRect(framePixels.dc, &menu, (HBRUSH)GetStockObject(WHITE_BRUSH));
        GdiFlush();
        auto clipped = scan;
        clipped.height = menu.top;
        auto role = [&](int x, int) { return x >= icon.left && x < icon.right ? HTSYSMENU : HTCAPTION; };
        int extent{};
        DWORD fill{};
        CHECK(!scan.iconCell(0, dip(17), dip(40), true, role, extent, fill));
        CHECK(clipped.iconCell(0, dip(17), dip(40), true, role, extent, fill));
        painted = fixed;
        if (fixed)
            overlay = child(site, 0, 0, 1100, 680);
        prints = 0;
        CHECK(SetPropW(h, RequestProperty, owner));
        CHECK(Attach(h, owner));
        RemovePropW(h, RequestProperty);
        CHECK(IsOriginalTitlePending(h) && !GetPropW(h, InlineControlProperty));
        CHECK(OriginalTitle(h));
        pump(250);
        CHECK(prints == (fixed ? 0 : 1));
        if (fixed)
            ShowWindow(overlay, SW_HIDE);
        else {
            painted = true;
            SendMessageW(h, WM_ACTIVATE, WA_ACTIVE, 0);
        }
        pump(1200, h);
        CHECK(!IsOriginalTitlePending(h));
        auto verify = [&] {
            return GetWindowRect(tabs, &current) && current.left == base.left + dip(8) + 3 * dip(20) + dip(4) &&
                   current.right - current.left == orig.right - orig.left && current.top == orig.top &&
                   GetWindowRect(below, &check) && EqualRect(&origBelow, &check) && GetWindowRect(h, &check) &&
                   EqualRect(&base, &check) && GetWindowRect(HWND(GetPropW(h, InlineControlProperty)), &lights) &&
                   lights.left == base.left + dip(8) && lights.right - lights.left == 3 * dip(20) &&
                   lights.right < current.left;
        };
        CHECK(verify());
        if (!fixed) {
            // The framework can leave the title child in place across
            // maximization. Only the visible DWM margin has changed.
            fixtureRoot = h;
            fixtureDpi = dpi;
            const auto bar = GetPropW(h, InlineControlProperty);
            for (int edge : {dip(7), dip(5), 0}) {
                fixtureEdge = edge;
                SendMessageW(h, WM_THEMECHANGED, 0, 0);
                pump(280);
                CHECK(bar && GetPropW(h, InlineControlProperty) == bar);
                CHECK(GetWindowRect(tabs, &current) &&
                      current.left == base.left + edge + dip(8) + 3 * dip(20) + dip(4) &&
                      current.right - current.left == orig.right - orig.left && current.top == orig.top);
                CHECK(GetWindowRect(HWND(bar), &lights) && lights.left == base.left + edge + dip(8) &&
                      lights.right < current.left);
                CHECK(GetWindowRect(below, &check) && EqualRect(&check, &origBelow));
            }
            fixtureRoot = nullptr;
            fixtureDpi = 0;
            CHECK(verify());
            std::puts("PASS retained XAML site across visible margin changes and restore");
        }
        if (fixed)
            DestroyWindow(overlay);
        overlay = child(site, 0, 0, 1100, 680);
        SendMessageW(h, WM_ACTIVATE, WA_ACTIVE, 0);
        pump(320);
        CHECK(IsOriginalTitlePending(h) && !GetPropW(h, InlineControlProperty));
        CHECK(OriginalTitle(h));
        CHECK(GetWindowRect(tabs, &current) && EqualRect(&current, &orig));
        int suspended = prints;
        pump(280);
        CHECK(prints == suspended);
        DestroyWindow(overlay);
        pump(1200, h);
        CHECK(!IsOriginalTitlePending(h) && verify());
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(base.left + dip(45), base.top + dip(21))) == HTCAPTION);
        SendMessageW(h, WM_THEMECHANGED, 0, 0);
        pump(300);
        CHECK(verify());
        CHECK(SetWindowPos(tabs, nullptr, dip(40), dip(8), 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE));
        pump(300);
        CHECK(verify());
        CHECK(SendMessageW(h, DetachMessage(), WPARAM(owner), LPARAM(GetPropW(h, OwnerLeaseProperty))) == Acknowledged);
        CHECK(GetWindowRect(tabs, &current) && EqualRect(&orig, &current));
        CHECK(GetWindowRect(below, &check) && EqualRect(&origBelow, &check));
        DestroyWindow(h);
    }
    std::puts(
        "XAML site, fixed frame, modal defer/hide/destroy, blank frame, reflow, original bounds and rollback passed");
    // Test the old flow-skin input transform without sending a command
    // to a real application or loading a third-party skin library.
    island = false;
    h = CreateWindowW(L"XamlTestFrame", L"", WS_OVERLAPPEDWINDOW, -12000, -10000, 1100, 680, nullptr, nullptr,
                      wc.hInstance, nullptr);
    CHECK(h);
    for (int count : {2, 3}) {
        auto b = std::make_shared<Binding>();
        b->family = Family::SkinDots;
        b->root = h;
        b->row.skinCount = count;
        b->row.dpi = dpi;
        b->row.slot = {dip(8), dip(8), dip(20)};
        b->row.skinRows.assign(b->row.slot.cell, 0xff557799);
        for (int i = 0; i < count; ++i)
            b->row.skinMarks[i] = {dip(10 + 22 * i), dip(18), dip(5), dip(5)};
        Surface image(dip(8) + count * dip(20), dip(20));
        CHECK(image.old);
        testForeground = HWND_MESSAGE;
        b->drawLights(image, b->commandMask());
        CHECK(image.pixels[image.w * (image.h / 2) + dip(8) + dip(20) / 2] == 0xffb5b5b5u);
        testForeground = h;
        b->drawLights(image, b->commandMask());
        testForeground = nullptr;
        CHECK(SetWindowSubclass(h, Binding::Frame, Id, DWORD_PTR(b.get())));
        for (int i = 0; i < count; ++i) {
            const int center = dip(8) + dip(20) / 2 + i * dip(20);
            CHECK(image.pixels[image.w * (image.h / 2) + center] == (i == 0   ? 0xffff5f57u
                                                                     : i == 1 ? 0xffffbd2eu
                                                                              : 0xff28c840u));
            for (int x : {center - dip(5), center, center + dip(5)}) {
                SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, dip(18)));
                CHECK(lastClick.x == dip(10 + 22 * i) && lastClick.y == dip(18));
            }
        }
        const auto previousMenu = menuWidth;
        menuWidth = dip(70);
        POINT limit{b->buttons[0].left - 1, dip(18)};
        const LPARAM gap = MAKELPARAM(limit.x, limit.y);
        lastClick = {-1, -1};
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, gap);
        CHECK(lastClick.x == -1);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(b->buttons[0].left, dip(18)));
        CHECK(lastClick.x == b->row.skinMarks[0].x);
        lastRelease = {-2, -2};
        SendMessageW(h, WM_LBUTTONUP, 0, gap);
        CHECK(lastRelease.x == -1 && lastRelease.y == -1);
        CHECK(ClientToScreen(h, &limit));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(limit.x, limit.y)) == HTCAPTION);
        POINT edge{dip(2), dip(1)};
        CHECK(ClientToScreen(h, &edge));
        CHECK(SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(edge.x, edge.y)) == HTTOP);
        menuWidth = previousMenu;
        for (POINT pt : {POINT{dip(12 + 20 * count), dip(18)}, POINT{dip(18), dip(50)}}) {
            SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pt.x, pt.y));
            CHECK(lastClick.x == pt.x && lastClick.y == pt.y);
        }
        CHECK(RemoveWindowSubclass(h, Binding::Frame, Id));
    }
    DestroyWindow(h);
    std::puts("Two and three skin dots: colors, inset drag, cancelled release, resize edge and adjacent content passed");
    DestroyWindow(owner);
}
