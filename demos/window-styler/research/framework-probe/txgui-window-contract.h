#pragma once
#include "../../txgui-window.h"

// This independent host paints and picks the cells arranged by GF. The
// binding only sees control identities, never rectangles or pointer positions.
namespace txstandardtest {
using Route = styler::txgui::StandardWindow<StandardOwner>;

struct Graphics {
    void* (__cdecl *create)(int, int, void*){};
    void (__cdecl *destroy)(void*){};
    HDC (__cdecl *dc)(void*){};
    BOOL (__cdecl *fill)(void*, DWORD, const RECT*){};
    BOOL (__cdecl *circle)(void*, const RECT*, const SIZE*, DWORD){};

    bool Load() {
        auto image = GetModuleHandleW(L"xGraphic32.dll");
        constexpr GUID id{0x0fd7d531, 0xc786, 0x4d0b, {0xb0, 0xfb, 0x1e, 0x97, 0x99, 0x6f, 0xdf, 0xbc}};
        if (!image || !styler::MatchesPdb(image, id, 3)) return false;
        create = reinterpret_cast<decltype(create)>(GetProcAddress(image, "CreateCanvas"));
        destroy = reinterpret_cast<decltype(destroy)>(GetProcAddress(image, "DeleteCanvas"));
        dc = reinterpret_cast<decltype(dc)>(GetProcAddress(image, "GetCanvasHandle"));
        fill = reinterpret_cast<decltype(fill)>(GetProcAddress(image, "FillSolidRect"));
        circle = reinterpret_cast<decltype(circle)>(GetProcAddress(image, "FillRoundRectEx"));
        return create && destroy && dc && fill && circle;
    }
};

struct Sample {
    StandardOwner& h;
    Route::Parts p;
    Route::Buttons commands;
    Node business;
    Route route{h};
    Graphics gfx;
    unsigned paints{}, invalidPaints{}, closes{}, actions{};
    bool bodyDown{}, hideDuringRelease{}, interruptRelease{}, activateDuringCancel{}, resized = true;
    bool resetTheme{}, themeRevived{};

    ~Sample() { if (h.target) DestroyWindow(h.target); }

    static POINT Center(RECT const& r) {
        return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    }
    bool Cell(Node node, RECT& rect) const {
        FrameState state{};
        if (!node || !ReadFrame(node, state) || !state.enabled || state.hidden || IsRectEmpty(&state.rect))
            return false;
        rect = state.rect;
        // Only the fixture's renderer and hit tester translate the GF
        // children from their panel's local space to the host canvas.
        if (node == p.icon || node == p.caption ||
            std::any_of(commands.begin(), commands.end(), [node](auto pair) { return node == pair.light; })) {
            FrameState panel{};
            if (!ReadFrame(p.stack, panel)) return false;
            OffsetRect(&rect, panel.rect.left, panel.rect.top);
        }
        return true;
    }
    Node Pick(LPARAM coords) {
        const auto mouse = MAKEPOINTS(coords);
        const POINT point{mouse.x, mouse.y};
        RECT cell{};
        for (auto pair : commands)
            if (Cell(pair.light, cell) && PtInRect(&cell, point)) return pair.light;
        return Cell(business, cell) && PtInRect(&cell, point) ? business : nullptr;
    }
    bool Pointer(Node button, UINT message) {
        RECT cell{};
        if (!Cell(button, cell)) return false;
        const auto point = Center(cell);
        return SendMessageW(h.target, message, message == WM_LBUTTONDOWN ? MK_LBUTTON : 0,
                            MAKELPARAM(point.x, point.y)) != 0;
    }
    bool Click(Node button) {
        return Pointer(button, WM_LBUTTONDOWN) && Pointer(button, WM_LBUTTONUP);
    }
    bool Render(HDC output) {
        RECT bounds{}, panel{}, client{}, cell{};
        const bool rtl = GetWindowLongW(h.target, GWL_EXSTYLE) & WS_EX_LAYOUTRTL;
        if (!GetClientRect(h.target, &bounds) || !h.SystemRetired(p.system) || !h.leased ||
            !Cell(p.stack, panel) || panel.top || !Cell(p.client, client) ||
            client.left || client.top || !h.Leading()) return false;
        if (rtl != bool(GetLayout(output) & LAYOUT_RTL) || (rtl ? panel.right != bounds.right : panel.left)) {
            std::wcout << L"mirror=" << rtl << L" layout=" << GetLayout(output) << L" group=" << RectText(panel)
                       << L" client=" << RectText(bounds) << std::endl;
            return false;
        }
        auto canvas = gfx.create(bounds.right, bounds.bottom, nullptr);
        if (!canvas) return false;
        struct Cleanup {
            Graphics& gfx;
            void* canvas;
            ~Cleanup() { gfx.destroy(canvas); }
        } cleanup{gfx, canvas};
        auto dc = gfx.dc(canvas);
        if (!dc || !gfx.fill(canvas, 0xff20252a, &bounds)) return false;
        LONG end = rtl ? panel.right : panel.left;
        auto ordered = [&](Node node) {
            if (!Cell(node, cell) || cell.left < panel.left || cell.right > panel.right ||
                cell.bottom > panel.bottom || (rtl ? cell.right > end : cell.left < end)) return false;
            end = rtl ? cell.left : cell.right;
            return true;
        };
        for (unsigned i = 0; i < commands.size(); ++i) {
            auto node = commands[i].light;
            if (!node) continue;
            if (!ordered(node) || h.styled[i] != node) return false;
            if (i == 0) {
                POINT edge{rtl ? cell.right - 1 : cell.left, cell.top};
                if (!LPtoDP(output, &edge, 1) || edge.x != 0) return false;
            }
            const SIZE diameter{cell.right - cell.left, cell.bottom - cell.top};
            if (!gfx.circle(canvas, &cell, &diameter, 0xff000000 | h.colors[i])) return false;
            const auto center = Center(cell);
            auto rgb = styler::txgui::LightRgb[i];
            if (GetPixel(dc, center.x, center.y) != RGB(rgb >> 16, rgb >> 8, rgb)) return false;
        }
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        if (!ordered(p.icon) || !gfx.fill(canvas, 0xff477896, &cell)) return false;
        if (!ordered(p.caption) ||
            !DrawTextW(dc, L"GF Window", -1, &cell, DT_SINGLELINE | DT_VCENTER)) return false;
        if (!Cell(business, cell) || cell.top < panel.bottom || cell.bottom > bounds.bottom ||
            !gfx.fill(canvas, 0xff365268, &cell) ||
            !DrawTextW(dc, L"Action", -1, &cell, DT_SINGLELINE | DT_VCENTER | DT_CENTER)) return false;
        if (!BitBlt(output, 0, 0, bounds.right, bounds.bottom, dc, 0, 0, SRCCOPY) ||
            !Cell(commands[0].light, cell)) return false;
        const auto spot = Center(cell);
        return GetPixel(output, spot.x, spot.y) == RGB(255, 95, 87);
    }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto self = reinterpret_cast<Sample*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Sample*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->h.target = hwnd;
        }
        if (!self) return DefWindowProcW(hwnd, msg, w, l);
        auto& s = *self;
        switch (msg) {
        case WM_SIZE:
            if (w != SIZE_MINIMIZED) {
                auto& layout = s.h.layout;
                s.resized &= layout.Size(s.p.window, LOWORD(l), HIWORD(l)) &&
                             layout.Size(s.p.client, LOWORD(l), HIWORD(l)) &&
                             layout.Layout(s.p.client) && layout.Layout(s.p.window);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_DPICHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            if (std::exchange(s.resetTheme, false)) {
                s.themeRevived = s.h.SetRetired(s.p.system, false) &&
                    s.h.SetSystemMask(s.p.system, s.h.policy) && s.h.Ready(s.p.system) &&
                    s.h.layout.Anchor(s.p.stack, L"TOPLEFT") && s.h.Arrange(s.p.window);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(hwnd, &ps);
            if (!IsIconic(hwnd)) {
                ++s.paints;
                if (!s.Render(dc)) ++s.invalidPaints;
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            Node hit = s.Pick(l);
            s.bodyDown = hit == s.business;
            return s.bodyDown || s.route.Down(hit);
        }
        case WM_LBUTTONUP: {
            Node hit = s.Pick(l);
            if (std::exchange(s.bodyDown, false) && hit == s.business)
                return SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(100, BN_CLICKED), 0);
            return s.route.Up(hit);
        }
        case WM_COMMAND:
            if (LOWORD(w) == 100) { ++s.actions; return TRUE; }
            break;
        case WM_CAPTURECHANGED:
            if (std::exchange(s.activateDuringCancel, false)) s.route.Invoke(s.commands[0].light);
            if (std::exchange(s.hideDuringRelease, false)) {
                constexpr UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
                Check(SetWindowPos(hwnd, nullptr, 0,0,0,0, keep | SWP_HIDEWINDOW) && !IsWindowVisible(hwnd) &&
                      SetWindowPos(hwnd, nullptr, 0,0,0,0, keep | SWP_SHOWWINDOW) && IsWindowVisible(hwnd),
                      "nested visibility transition");
            }
            if (std::exchange(s.interruptRelease, false)) {
                EnableWindow(hwnd, FALSE);
                EnableWindow(hwnd, TRUE);
            }
            break;
        case WM_CLOSE:
            ++s.closes; // The original owner can decline close.
            return 0;
        case WM_NCDESTROY:
            s.h.target = nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }
};

inline void RunWindow(HMODULE gf, StandardOwner& h, Route::Parts const& p,
                      Route::Buttons buttons, Node business, HWND parent, Node spareYellow, Node spareGreen) {
    constexpr auto name = L"WindowChanger.GF.StandardFixture";
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = Sample::Proc;
    cls.lpszClassName = name;
    if (!parent && !Check(RegisterClassW(&cls) != 0, "register independent GF frame")) return;
    if (parent) {
        h.policy = 1;
        buttons[1] = buttons[2] = {};
        if (!Check(h.SetSystemMask(p.system, h.policy), "owned template requests only close")) return;
    }
    auto parts = p;
    parts.anchor = [](StandardOwner& host, Node stack, bool rtl) {
        host.leadingFromEnd = rtl;
        return host.layout.Anchor(stack, rtl ? L"TOPRIGHT" : L"TOPLEFT");
    };
    Sample s{h, parts, buttons, business};
    if (!Check(s.gfx.Load() && h.layout.Size(business, 100, 32) && h.layout.Anchor(business, L"BOTTOMLEFT"),
               "native GF renderer and separate body action")) return;
    auto style = WS_POPUP | WS_SYSMENU | (parent ? 0 : WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    auto hwnd = CreateWindowExW(WS_EX_LAYOUTRTL, name, L"GF sample", style, CW_USEDEFAULT, CW_USEDEFAULT, 444, 369,
                                parent, nullptr, cls.hInstance, &s);
    if (!Check(hwnd && s.route.Mount(hwnd, parts, buttons) && !h.premature && h.SystemRetired(p.system),
               "take input and retire native group before showing frame")) return;
    auto red = buttons[0].light;
    Check(!s.route.Invoke(red), "hidden frame rejects activation");
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    if (!Check(s.paints && !s.invalidPaints && s.resized, "mirrored first paint has leftmost red pixel and usable body")) return;
    Check(!s.route.Invoke(business) && !s.route.Down(h.sources[0]) && s.Click(business) && s.actions == 1,
          "original client button retains its own command");
    Check(s.Click(red) && s.closes == 1 && IsWindowVisible(hwnd) && !GetCapture(),
          "red reaches the intended HWND and respects its close veto");
    const auto originalRetires = h.retireCalls;
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN) && GetCapture()==hwnd &&
               h.Remove(p.stack,p.caption) && h.Remove(p.stack,p.icon),
               "remove both borrowed members during a press")) return;
    for (auto pair : buttons)
        if (pair.light && !Check(h.Remove(p.stack,pair.light), "remove current lamp")) return;
    if (!Check(h.StackSequence(p.stack,{}) && (!parent || h.Remove(p.window,p.stack)) &&
               !s.route.Invoke(red) && s.route.Refresh(true) && !GetCapture() &&
               h.StackSequence(p.stack,{p.caption,p.icon,buttons[2].light,buttons[1].light,red}) &&
               h.SystemRetired(p.system) && h.retireCalls==originalRetires && !h.inputReleases &&
               !s.Pointer(red,WM_LBUTTONUP) && s.closes==1,
               "restore empty mirrored row before paint without handing back system commands")) return;
    const auto beforeResetPaint = s.paints;
    RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE | RDW_UPDATENOW);
    if (!Check(s.paints>beforeResetPaint && !s.invalidPaints && s.actions==1,
               "first paint after reset keeps the red edge and original body")) return;
    constexpr UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN) && GetCapture() == hwnd &&
               SetWindowPos(hwnd, nullptr, 0,0,0,0, keep | SWP_HIDEWINDOW) && !IsWindowVisible(hwnd) &&
               SetWindowPos(hwnd, nullptr, 0,0,0,0, keep | SWP_SHOWWINDOW) && IsWindowVisible(hwnd),
               "hide and reshow the pressed frame without activating it")) return;
    const bool freeBeforeUp = !GetCapture();
    if (!Check(!s.Pointer(red, WM_LBUTTONUP) && freeBeforeUp && s.closes == 1 &&
               h.SystemRetired(p.system) && !s.invalidPaints,
               "visibility change cancels old red without reviving original buttons")) return;
    s.hideDuringRelease = true;
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN) && !s.Pointer(red, WM_LBUTTONUP) &&
               !s.hideDuringRelease && s.closes == 1 && !GetCapture(),
               "visibility transition during capture release cancels red")) return;
    if (parent) {
        Check(GetWindow(hwnd, GW_OWNER) == parent && !IsWindowEnabled(parent) && !h.invoked[1] && !h.invoked[2],
              "owned window uses its own single control while owner is disabled");
        Check(s.Pointer(red, WM_LBUTTONDOWN) && DestroyWindow(hwnd) && !GetCapture() &&
              !h.leased && h.Ready(p.system) && h.Unparented(p.stack) && !s.route.Invoke(red),
              "destroy during press releases input and native controls");
        return;
    }
    const auto turns = h.retireCalls;
    auto direction = [&](bool rtl) {
        const auto old = GetWindowLongW(hwnd, GWL_EXSTYLE);
        SetWindowLongW(hwnd, GWL_EXSTYLE, rtl ? old | WS_EX_LAYOUTRTL : old & ~WS_EX_LAYOUTRTL);
        auto count = s.paints;
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        return !GetCapture() && s.paints > count && !s.invalidPaints &&
               h.SystemRetired(p.system) && h.retireCalls == turns && !h.inputReleases &&
               !s.Pointer(red, WM_LBUTTONUP) && s.closes == 1;
    };
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN) && direction(false) && s.Pointer(red, WM_LBUTTONDOWN) &&
               direction(true), "direction changes cancel the press without restoring the system group")) return;
    auto yellow = buttons[1].light, green = buttons[2].light;
    Check(s.Click(green) && IsZoomed(hwnd) && s.Click(green) && !IsZoomed(hwnd) && s.resized,
          "green maximizes and restores the actual window");
    Check(s.Click(yellow) && IsIconic(hwnd) && !s.route.Invoke(red), "yellow minimizes and blocks hidden commands");
    ShowWindow(hwnd, SW_RESTORE);
    Check(!IsIconic(hwnd) && h.invoked == h.sources && s.Click(business) && s.actions == 2,
          "all original command identities and client action survive resizing");
    Check(s.Pointer(red, WM_LBUTTONDOWN) && !s.Pointer(green, WM_LBUTTONUP) && !IsZoomed(hwnd) && !GetCapture(),
          "release over another lamp cancels");
    s.activateDuringCancel = true;
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN), "capture before cancelling title input")) return;
    SendMessageW(hwnd, WM_CANCELMODE, 0, 0);
    Check(!s.activateDuringCancel && !GetCapture() && s.closes == 1 && !s.Pointer(red, WM_LBUTTONUP),
          "cancel rejects synchronous activation from the capture callback");
    s.interruptRelease = true;
    Check(s.Pointer(red, WM_LBUTTONDOWN) && !s.Pointer(red, WM_LBUTTONUP) && !s.interruptRelease && s.closes == 1,
          "synchronous disable and re-enable during capture release cancels the click");
    if (!Check(s.Pointer(red, WM_LBUTTONDOWN), "press before host theme refresh")) return;
    s.resetTheme = true;
    auto beforeTheme = s.paints;
    SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    Check(s.themeRevived && s.paints == beforeTheme && h.SystemRetired(p.system) &&
          !s.Pointer(red, WM_LBUTTONUP) && s.closes == 1 && !GetCapture(),
          "native theme reset revives originals then retires them before repaint and cancels stale release");
    UpdateWindow(hwnd);
    Check(s.paints > beforeTheme && !s.invalidPaints, "theme restores mirrored anchor on first paint");
    for (UINT action : {0u, UINT(SPI_SETHIGHCONTRAST), UINT(SPI_SETNONCLIENTMETRICS)}) {
        if (!Check(s.Pointer(red, WM_LBUTTONDOWN), "press before system appearance change")) return;
        s.resetTheme = true;
        s.themeRevived = false;
        SendMessageW(hwnd, action ? WM_SETTINGCHANGE : WM_SYSCOLORCHANGE, action, 0);
        if (!Check(s.themeRevived && !GetCapture() && h.SystemRetired(p.system) &&
                   !s.Pointer(red, WM_LBUTTONUP) && s.closes == 1,
                   "system appearance reset retires original keys and cancels press")) return;
    }
    RECT suggested{};
    if (!Check(GetWindowRect(hwnd, &suggested) && s.Pointer(red, WM_LBUTTONDOWN),
               "hold close before DPI reset")) return;
    s.resetTheme = true;
    s.themeRevived = false;
    beforeTheme = s.paints;
    SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&suggested));
    if (!Check(s.themeRevived && s.paints == beforeTheme && h.SystemRetired(p.system) &&
               !GetCapture() && !s.Pointer(red, WM_LBUTTONUP) && s.closes == 1,
               "DPI reset retires restored system controls before paint and cancels close")) return;
    UpdateWindow(hwnd);
    Check(s.paints > beforeTheme && !s.invalidPaints && h.Ready(business),
          "DPI first paint keeps the mirrored title and body action");
    const auto writes = h.layoutCalls + h.skinCalls + h.inputTakes + h.retireCalls;
    Check(s.route.Refresh() && writes == h.layoutCalls + h.skinCalls + h.inputTakes + h.retireCalls,
          "unchanged template notification leaves layout and styles alone");
    const auto retired = h.retireCalls, skinned = h.skinCalls;
    auto change = [&](unsigned policy, Node minimize, Node maximize) {
        h.policy = policy;
        s.commands[1] = {minimize ? h.sources[1] : nullptr, minimize};
        s.commands[2] = {maximize ? h.sources[2] : nullptr, maximize};
        if (!s.route.UpdateCommands(s.commands)) return false;
        const auto before = s.paints;
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        return !GetCapture() && s.paints > before && !s.invalidPaints &&
               h.SystemRetired(p.system) && h.retireCalls == retired && !h.inputReleases &&
               h.Contains(p.stack, red) && h.leased && s.closes == 1;
    };
    if (!Check(s.Pointer(green, WM_LBUTTONDOWN) && change(3, yellow, nullptr) &&
               !s.route.Up(green) && !s.route.Invoke(green) && h.Unparented(green) &&
               !IsZoomed(hwnd) && h.skinCalls == skinned,
               "withdraw maximize during press without releasing the group or restyling retained lights")) return;
    if (!Check(change(1, nullptr, nullptr) && h.Unparented(yellow) && !s.route.Invoke(yellow) &&
               !IsIconic(hwnd) && h.StackSequence(p.stack, {p.caption, p.icon, red}),
               "close-only policy preserves the original label, icon and red")) return;
    if (!Check(change(7, spareYellow, spareGreen) && h.skinCalls == skinned + 2 &&
               !s.route.Invoke(yellow) && !s.route.Invoke(green) && s.Click(spareGreen) &&
               IsZoomed(hwnd) && s.Click(spareGreen) && !IsZoomed(hwnd),
               "restore fresh native commands, reject both stale senders and maximize normally")) return;
    Check(s.Click(spareYellow) && IsIconic(hwnd), "new yellow minimizes the same owner");
    ShowWindow(hwnd, SW_RESTORE);
    const auto policyWrites = h.layoutCalls + h.skinCalls + h.inputTakes + h.retireCalls;
    Check(s.route.UpdateCommands(s.commands) &&
          policyWrites == h.layoutCalls + h.skinCalls + h.inputTakes + h.retireCalls,
          "unchanged policy performs no control writes");
    ComPtr<IUnknown> panel;
    if (!Check(FixtureFactory(StackPanelId, StackPanelId, reinterpret_cast<void**>(panel.GetAddressOf())) && panel &&
               s.Pointer(red, WM_LBUTTONDOWN), "prepare owned GF window during owner press")) return;
    EnableWindow(hwnd, FALSE);
    Check(!s.route.Invoke(red) && !GetCapture(), "disabled owner has no live title input");
    Run(gf, panel.Get(), true, hwnd);
    EnableWindow(hwnd, TRUE);
    Check(!s.Pointer(red, WM_LBUTTONUP) && s.closes == 1 && s.route.Invoke(red) && s.closes == 2,
          "child close stays local and a fresh owner activation works");
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    Check(s.paints >= 2 && !s.invalidPaints && s.resized, "paint after skin and window state changes");
    unsigned mask{};
    Check(s.route.Detach() && !h.leased && !h.leadingFromEnd && h.Ready(p.system) && SUCCEEDED(h.getMask(p.system, &mask)) &&
          mask == h.policy && h.Sequence(p.window, {p.client, p.status, p.icon, p.caption, p.system}) &&
          !s.route.Invoke(red) && s.Click(business) && s.actions == 3,
          "detach restores original mask and frame order without taking the client action");
}
} // namespace txstandardtest
