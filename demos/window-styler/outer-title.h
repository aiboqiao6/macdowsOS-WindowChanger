#pragma once
#include "protocol.h"
#include "caption-light.h"
#include "caption-geometry.h"
#include "startup-window-role.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <array>
#include <map>
#include <memory>
#include <vector>
#include <string>

namespace styler::outer {
// Last resort only. The window manager owns this separate, hollow window.
// Preserve target style, owner and contents. Move both windows on an explicit drag.
inline constexpr wchar_t ClassName[] = L"Macdows.WindowStyler.OuterTitle.v1";
inline constexpr UINT Retire = WM_APP + 41, Sync = WM_APP + 42;

inline bool Eligible(HWND w) {
    const auto style = GetWindowLongW(w, GWL_STYLE), ex = GetWindowLongW(w, GWL_EXSTYLE);
    if (!IsDesktopTopLevelWindow(w) || !HasOuterTitleStyle(style, ex) ||
        !IsWindowVisible(w) || !GetWindowTextLengthW(w) || IsHungAppWindow(w))
        return false;
    if (ex & WS_EX_LAYERED) {
        BYTE opacity{};
        DWORD flags{};
        if (GetLayeredWindowAttributes(w, nullptr, &opacity, &flags) && (flags & LWA_ALPHA) && !opacity)
            return false;
    }
    return !(GetClassLongW(w, GCL_STYLE) & CS_NOCLOSE) || (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
}

struct Geometry {
    RECT rect{}, hole{};
    int bar{}, dpi{}, radius{};
    bool compact{};
    int px(int n) const { return MulDiv(n, dpi, 96); }
    int width() const { return rect.right - rect.left; }
    int height() const { return rect.bottom - rect.top; }
    int center(int i) const { return px(18 + 20 * i); }
    int hit(int x, int y) const {
        if (y >= 0 && y < bar)
            for (int i = 0; i < 3; ++i)
                if (x >= px(8 + i * 20) && x < px(28 + i * 20)) return i;
        return -1;
    }
    bool place(RECT bounds, RECT work, int scale, bool expanded) {
        dpi = scale;
        int edge = px(2);
        radius = px(10);
        bar = px(32);
        compact = bounds.top - bar < work.top;
        if (bounds.right <= work.left || bounds.left >= work.right || bounds.bottom <= work.top ||
            bounds.top >= work.bottom || IsRectEmpty(&bounds) || work.right - work.left < px(72)) return false;
        // Docked/maximized windows have no external strip above the screen.
        // Use a small reveal tab at the top edge instead of hiding content.
        if (compact) {
            const LONG left = std::clamp<LONG>(bounds.left, work.left, work.right - px(72));
            if (!expanded) bar = px(4);
            rect = {left, work.top, std::min<LONG>(work.right,
                    left + (expanded ? std::clamp<LONG>(bounds.right - left, px(150), px(430)) : px(72))),
                    work.top + bar};
            hole = {};
            return width() >= px(68);
        }
        // Extend just the strip for tiny or partly off-screen windows.
        rect = {std::clamp<LONG>(bounds.left - edge, work.left, work.right - px(72)),
                bounds.top - bar, bounds.right + edge, bounds.bottom + edge};
        rect.right = std::max<LONG>(rect.right, rect.left + px(150));
        hole = {bounds.left - rect.left, bar, bounds.right - rect.left, height() - edge};
        return width() > 0 && height() > bar;
    }
    HRGN region() const {
        const int diameter = std::min(radius * 2, bar);
        auto shape = CreateRoundRectRgn(0, 0, width() + 1, height() + 1, diameter, diameter);
        if (shape && !compact) {
            // Square cutout leaves every target pixel and resize edge reachable.
            auto inner = CreateRectRgnIndirect(&hole);
            if (!inner || CombineRgn(shape, shape, inner, RGN_DIFF) == ERROR) {
                DeleteObject(shape);
                shape = nullptr;
            }
            if (inner) DeleteObject(inner);
        }
        if (shape && !compact && (hole.left != px(2) || hole.right != width() - px(2))) {
            auto clip = CreateRectRgn(hole.left - px(2), bar, hole.right + px(2), height());
            auto title = CreateRectRgn(0, 0, width(), bar);
            if (!clip || !title || CombineRgn(clip, clip, title, RGN_OR) == ERROR ||
                CombineRgn(shape, shape, clip, RGN_AND) == ERROR) {
                DeleteObject(shape);
                shape = nullptr;
            }
            if (clip) DeleteObject(clip);
            if (title) DeleteObject(title);
        }
        return shape;
    }
};

class Frame {
    HWND host{}, target{}, hwnd{};
    DWORD pid{}, thread{};
    Geometry g;
    std::wstring title;
    int hot{-1}, pressed{-1};
    bool expanded{}, queued{}, active{}, retiring{};
    bool dragging{};
    POINT anchor{};
    RECT startWindow{}, startFrame{};
    std::array<HWINEVENTHOOK, 5> hooks{};
    static inline std::map<HWINEVENTHOOK, Frame *> owners;

    bool same() const {
        DWORD current{};
        return thread && GetWindowThreadProcessId(target, &current) == thread && current == pid;
    }
    void queue() {
        if (!queued && !retiring && hwnd)
            queued = PostMessageW(hwnd, Sync, 0, 0) != FALSE;
    }
    void retire() {
        if (retiring) return;
        retiring = true;
        ShowWindow(hwnd, SW_HIDE);
        PostMessageW(host, Retire, WPARAM(hwnd), LPARAM(target));
    }
    static void CALLBACK Event(HWINEVENTHOOK hook, DWORD event, HWND w, LONG object, LONG child, DWORD, DWORD) {
        auto it = owners.find(hook);
        if (it == owners.end()) return;
        auto &f = *it->second;
        if (event == EVENT_SYSTEM_FOREGROUND) {
            if (f.active != (w == f.target)) f.queue();
            return;
        }
        if (w != f.target || object != OBJID_WINDOW || child != CHILDID_SELF) return;
        if (event == EVENT_OBJECT_DESTROY) f.retire();
        else if (!f.dragging || event != EVENT_OBJECT_LOCATIONCHANGE) f.queue();
    }
    bool subscribe() {
        constexpr DWORD ranges[][2]{{EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE},
                                    {EVENT_OBJECT_STATECHANGE, EVENT_OBJECT_NAMECHANGE},
                                    {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
                                    {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
                                    {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND}};
        for (size_t i = 0; i < hooks.size(); ++i) {
            const bool foreground = ranges[i][0] == EVENT_SYSTEM_FOREGROUND;
            auto hook = SetWinEventHook(ranges[i][0], ranges[i][1], nullptr, Event,
                                        foreground ? 0 : pid, foreground ? 0 : thread, WINEVENT_OUTOFCONTEXT);
            if (!hook) return false;
            hooks[i] = hook;
            owners.emplace(hook, this);
        }
        return true;
    }
    UINT command(int i) const {
        if (!same() || !IsWindowEnabled(target) || IsIconic(target) || IsHungAppWindow(target) ||
            GetPropW(target, OwnerProperty) || GetPropW(target, RequestProperty)) return 0;
        const auto style = GetWindowLongW(target, GWL_STYLE);
        if (!(style & WS_SYSMENU)) return 0;
        if (!i && !(GetClassLongW(target, GCL_STYLE) & CS_NOCLOSE)) {
            auto menu = GetSystemMenu(target, FALSE);
            if (menu && (GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) & MFS_DISABLED)) return 0;
            return SC_CLOSE;
        }
        if (i == 1 && (style & WS_MINIMIZEBOX)) return SC_MINIMIZE;
        if (i == 2 && (style & WS_MAXIMIZEBOX)) return IsZoomed(target) ? SC_RESTORE : SC_MAXIMIZE;
        return 0;
    }
    bool customPlacement() const {
        const auto style = GetWindowLongW(target, GWL_STYLE);
        if ((style & WS_CAPTION) != WS_CAPTION) return true;
        // A borderless client can keep WS_CAPTION for snap and shadows.
        const WindowGeometryScope scope(target);
        RECT frame{}, client{};
        return GetWindowRect(target, &frame) && GetScreenClientRect(target, client) &&
               !HasNativeCaption(style, GetWindowLongW(target, GWL_EXSTYLE), GetDpiForWindow(target),
                                 client.top - frame.top, false, false);
    }
    void invoke(int role) {
        if (auto cmd = command(role)) {
            SetForegroundWindow(target);
            if (command(role) != cmd) return;
            // Custom frames can consume WM_SYSCOMMAND without forwarding it.
            // Send a single close request so that save prompts and vetoes still run.
            if (cmd == SC_CLOSE) PostMessageW(target, WM_CLOSE, 0, 0);
            else if (customPlacement())
                ShowWindowAsync(target, cmd == SC_MINIMIZE ? SW_MINIMIZE : cmd == SC_RESTORE ? SW_RESTORE : SW_MAXIMIZE);
            else PostMessageW(target, WM_SYSCOMMAND, cmd, 0);
        }
    }
    void cancel() {
        if (dragging) {
            dragging = false;
            queue();
        }
        pressed = hot = -1;
        if (GetCapture() == hwnd) ReleaseCapture();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    void startDrag(POINT pt) {
        if (!same() || !IsWindowEnabled(target) || !ClientToScreen(hwnd, &pt)) return;
        SetForegroundWindow(target);
        if (IsZoomed(target)) {
            // Windows supplies restore-under-pointer and snap for a maximized frame.
            PostMessageW(target, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(pt.x, pt.y));
            return;
        }
        if (!GetWindowRect(target, &startWindow) || !GetWindowRect(hwnd, &startFrame)) return;
        anchor = pt;
        SetCapture(hwnd);
        dragging = GetCapture() == hwnd;
    }
    void moveDrag(POINT pt) {
        if (GetCapture() != hwnd || !same() || !IsWindowEnabled(target) || IsIconic(target) ||
            IsZoomed(target) || IsHungAppWindow(target) || !ClientToScreen(hwnd, &pt)) {
            cancel();
            return;
        }
        const LONG dx = pt.x - anchor.x, dy = pt.y - anchor.y;
        constexpr UINT flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        auto batch = BeginDeferWindowPos(2);
        if (batch) batch = DeferWindowPos(batch, target, nullptr, startWindow.left + dx, startWindow.top + dy, 0, 0, flags);
        if (batch) batch = DeferWindowPos(batch, hwnd, nullptr, startFrame.left + dx, startFrame.top + dy, 0, 0, flags);
        if (!batch || !EndDeferWindowPos(batch)) cancel();
    }
    bool sync() {
        queued = false;
        if (!same() || GetPropW(target, OwnerProperty) || retiring) return false;
        DWORD cloaked{};
        DwmGetWindowAttribute(target, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (!IsWindowVisible(target) || IsIconic(target) || cloaked || !IsWindowEnabled(target) ||
            !GetWindowTextLengthW(target) || GetPropW(target, RequestProperty)) {
            cancel();
            expanded = active = false;
            ShowWindow(hwnd, SW_HIDE);
            return true;
        }
        if (!Eligible(target)) return false;
        if (dragging) return true;
        RECT bounds{};
        if (FAILED(DwmGetWindowAttribute(target, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            IsRectEmpty(&bounds))
            if (!GetWindowRect(target, &bounds)) return false;
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
        const UINT scale = GetDpiForWindow(hwnd);
        Geometry next;
        if (!next.place(bounds, monitor.rcWork, scale ? scale : 96, expanded)) {
            ShowWindow(hwnd, SW_HIDE);
            active = false;
            return true;
        }
        if (!next.compact) expanded = false;
        if (next.dpi != g.dpi || next.compact != g.compact || next.width() != g.width() ||
            next.height() != g.height() || !EqualRect(&next.hole, &g.hole)) {
            auto shape = next.region();
            if (!shape || !SetWindowRgn(hwnd, shape, FALSE)) {
                if (shape) DeleteObject(shape);
                return false;
            }
        }
        if (!EqualRect(&next.rect, &g.rect)) cancel();
        g = next;
        const bool focused = GetForegroundWindow() == target;
        if (active && !focused) cancel();
        active = focused;
        const auto prev = GetWindow(target, GW_HWNDPREV);
        // Do not inherit the topmost band from an unrelated window.
        const auto pinned = [](HWND w) { return (GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; };
        const bool top = pinned(target);
        auto after = prev;
        if (top && !prev) after = HWND_TOPMOST;
        if (!top && prev && pinned(prev)) after = HWND_NOTOPMOST;
        const bool ordered = prev == hwnd && pinned(hwnd) == top;
        if (!ordered && after == hwnd) after = top ? HWND_TOPMOST : HWND_NOTOPMOST;
        if (!SetWindowPos(hwnd, after, g.rect.left, g.rect.top, g.width(), g.height(),
                          SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER |
                          (ordered ? SWP_NOZORDER : 0))) return false;
        // The target can temporarily clear its caption during navigation.
        // Keep its event subscription. Never substitute a stale page name.
        const auto capacity = (std::min)(GetWindowTextLengthW(target), 32767) + 1;
        std::wstring text(capacity, L'\0');
        text.resize(GetWindowTextW(target, text.data(), capacity));
        if (text != title) {
            title.swap(text);
            SetWindowTextW(hwnd, title.c_str());
        }
        if (title.empty()) ShowWindow(hwnd, SW_HIDE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }
    void paint(HDC dc) const {
        RECT full{0, 0, g.width(), g.height()};
        BOOL dark{};
        DwmGetWindowAttribute(target, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const COLORREF bg = dark ? RGB(46, 46, 49) : RGB(239, 239, 242);
        const COLORREF line = dark ? RGB(91, 91, 94) : RGB(178, 178, 182);
        auto fill = [&](RECT area, COLORREF color) {
            SetDCBrushColor(dc, color);
            FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        };
        fill(full, line);
        if (g.compact && !expanded) {
            for (int i = 0; i < 3; ++i) {
                const auto value = light::Face{unsigned(i), command(i) != 0, active, false, false}.fill();
                fill({g.center(i) - g.px(6), 0, g.center(i) + g.px(6), g.bar},
                     RGB(value >> 16, value >> 8, value));
            }
            return;
        }
        fill({1, 1, g.width() - 1, g.bar - 1}, bg);
        const auto diameter = g.px(12);
        BITMAPINFO info{{sizeof(BITMAPINFOHEADER), diameter, -diameter, 1, 32, BI_RGB}};
        std::vector<light::Pixel> pixels(size_t(diameter) * diameter);
        const unsigned base = (GetRValue(bg) << 16) | (GetGValue(bg) << 8) | GetBValue(bg);
        for (int i = 0; i < 3; ++i) {
            light::Face face{unsigned(i), command(i) != 0, active, hot == i, pressed == i && hot == i};
            for (int y = 0; y < diameter; ++y) for (int x = 0; x < diameter; ++x) {
                const auto p = face.pixel(x + .5 - diameter * .5, y + .5 - diameter * .5, diameter * .5);
                pixels[y * diameter + x] = (p & 0xffffff) + light::Mix(base, 0, p >> 24);
            }
            SetDIBitsToDevice(dc, g.center(i) - diameter / 2, (g.bar - diameter) / 2, diameter, diameter,
                              0, 0, 0, diameter, pixels.data(), &info, DIB_RGB_COLORS);
        }
        const int length = static_cast<int>(title.size());
        RECT text{g.px(74), 0, g.width() - g.px(10), g.bar};
        if (!length || text.right <= text.left) return;
        NONCLIENTMETRICSW metrics{sizeof(metrics)};
        HFONT font{};
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, g.dpi))
            font = CreateFontIndirectW(&metrics.lfCaptionFont);
        auto previous = font ? SelectObject(dc, font) : nullptr;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, dark ? RGB(243, 243, 246) : RGB(42, 42, 45));
        SIZE size{};
        if (GetTextExtentPoint32W(dc, title.c_str(), length, &size) && size.cx + 2 * text.left <= g.width())
            text.right = g.width() - text.left;
        DrawTextW(dc, title.c_str(), length, &text, DT_NOPREFIX | DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
        if (font) { SelectObject(dc, previous); DeleteObject(font); }
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto self = reinterpret_cast<Frame *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Frame *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(self));
            self->hwnd = h;
        }
        if (!self || self->retiring) return DefWindowProcW(h, msg, wp, lp);
        auto &f = *self;
        auto hit = [&] { return f.g.hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); };
        switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE: return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            auto dc = BeginPaint(h, &ps);
            if (f.g.dpi && f.same()) f.paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_TIMER:
            // One-shot hover grace period. Never sample cursor or target state on a timer.
            if (wp == 2) {
                KillTimer(h, 2);
                if (f.expanded && f.pressed < 0 && !f.dragging) { f.expanded = false; f.queue(); }
            }
            return 0;
        case WM_DPICHANGED:
            if (f.dragging) f.cancel();
            f.queue();
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            f.queue();
            return 0;
        case Sync:
            if (!f.sync()) f.retire();
            return 0;
        case WM_MOUSEMOVE: {
            if (f.dragging) {
                f.moveDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
                return 0;
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h};
            TrackMouseEvent(&track);
            KillTimer(h, 2);
            if (f.g.compact && !f.expanded) { f.expanded = true; f.queue(); }
            if (f.hot != hit()) { f.hot = hit(); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        }
        case WM_MOUSELEAVE:
            f.hot = -1;
            if (f.expanded) SetTimer(h, 2, 480, nullptr);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            f.cancel();
            return 0;
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN: {
            if (!f.same() || (f.g.compact && !f.expanded)) return 0;
            const int i = hit();
            if (i >= 0) {
                if (f.command(i)) {
                    SetCapture(h);
                    if (GetCapture() != h) return 0;
                    f.hot = f.pressed = i;
                    InvalidateRect(h, nullptr, FALSE);
                }
            } else if (!f.g.compact && GET_Y_LPARAM(lp) >= f.g.bar) {
                if ((GetWindowLongW(f.target, GWL_STYLE) & WS_THICKFRAME) && !IsZoomed(f.target)) {
                    POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    const bool left = pt.x < f.g.hole.left, right = pt.x >= f.g.hole.right;
                    const auto side = pt.y >= f.g.hole.bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM)
                                                             : (left ? HTLEFT : HTRIGHT);
                    ClientToScreen(h, &pt);
                    SetForegroundWindow(f.target);
                    PostMessageW(f.target, WM_NCLBUTTONDOWN, side, MAKELPARAM(pt.x, pt.y));
                }
            } else if (msg == WM_LBUTTONDBLCLK) f.invoke(2);
            else f.startDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        }
        case WM_LBUTTONUP: {
            const int i = f.pressed;
            const bool fire = i >= 0 && i == hit() && GetCapture() == h;
            f.cancel();
            if (fire) f.invoke(i);
            return 0;
        }
        case WM_RBUTTONUP:
            if (f.same()) {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ClientToScreen(h, &pt);
                SetForegroundWindow(f.target);
                PostMessageW(f.target, WM_NCRBUTTONUP, HTCAPTION, MAKELPARAM(pt.x, pt.y));
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
  public:
    Frame() = default;
    Frame(const Frame &) = delete;
    Frame &operator=(const Frame &) = delete;
    ~Frame() {
        retiring = true;
        if (hwnd && same() && GetPropW(target, RegionWaitProperty) == host && RegionWaitMessage())
            PostMessageW(target, RegionWaitMessage(), WPARAM(host), 0);
        for (auto hook : hooks) if (hook) { owners.erase(hook); UnhookWinEvent(hook); }
        if (hwnd && IsWindow(hwnd)) DestroyWindow(hwnd);
    }
    HWND handle() const { return hwnd; }
    bool valid() const { return !retiring && same() && IsWindow(hwnd); }
    bool attach(HWND controller, HWND w, DWORD expected) {
        host = controller;
        target = w;
        thread = GetWindowThreadProcessId(target, &pid);
        if (!thread || pid != expected || !Eligible(w) || GetPropW(w, OwnerProperty) ||
            GetPropW(w, RequestProperty)) return false;
        WNDCLASSW cls{CS_DBLCLKS, Proc};
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = ClassName;
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        return CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, ClassName, L"", WS_POPUP,
                               0, 0, 0, 0, nullptr, nullptr, cls.hInstance, this) && subscribe() && sync();
    }
};

class Frames {
    std::map<HWND, std::unique_ptr<Frame>> entries;
  public:
    bool owns(HWND w) const {
        auto it = entries.find(w);
        return it != entries.end() && it->second->valid();
    }
    size_t count() const { return entries.size(); }
    bool remove(HWND w, HWND frame = nullptr) {
        auto it = entries.find(w);
        if (it == entries.end() || (frame && frame != it->second->handle())) return false;
        entries.erase(it);
        return true;
    }
    void clear() { entries.clear(); }
    bool add(HWND host, HWND w, DWORD pid) {
        if (owns(w)) {
            PostMessageW(entries.at(w)->handle(), Sync, 0, 0);
            return true;
        }
        remove(w);
        auto f = std::make_unique<Frame>();
        if (!f->attach(host, w, pid)) return false;
        entries.emplace(w, std::move(f));
        return true;
    }
};
} // namespace styler::outer
