#pragma once
#include "measured-candidate.h"
#include "dwm-presentation.h"
#include "measured-geometry.h"
#include "caption-surface.h"
#include "adapter-owner-watch.h"
#include "native-dwm-caption.h"
#include "native-caption-access.h"
#include "views-caption-access.h"
#include "native-display-events.h"
#include "native-zoom-menu.h"
#include "caption-geometry.h"
#include <memory>
#include <vector>
#include <windowsx.h>

namespace styler::measured {
#ifdef STYLER_BRIDGE_REGIONS
bool BridgeRegions(HWND, int, int, int, int &, RECT (&)[3]) noexcept;
bool BridgeRenderer(HWND, HWND, bool) noexcept;
bool BridgeRoom(HWND, int, int, int &) noexcept;
std::shared_ptr<void> WatchBridge(HWND, HWND, UINT) noexcept;
void AwaitBridgeSpace(HWND, HWND) noexcept;
#else
inline bool BridgeRegions(HWND, int, int, int, int &, RECT (&)[3]) noexcept { return false; }
inline bool BridgeRenderer(HWND, HWND, bool) noexcept { return false; }
inline bool BridgeRoom(HWND, int, int, int &) noexcept { return false; }
inline std::shared_ptr<void> WatchBridge(HWND, HWND, UINT) noexcept { return {}; }
inline void AwaitBridgeSpace(HWND, HWND) noexcept {}
#endif
using light::Surface;

// A single observation on attach, then only when the host changes layout or
// palette. No polling, desktop event subscription, saved bitmap or screen DC.
struct Row {
    Geometry g{};
    Slot slot{};
    int measuredWidth{};
    // Original client coordinates. A live DWM crop occupies the same
    // title row, offset horizontally by the reserved leading width.
    RECT source{};
    int advance{};
    bool joined{}, unpainted{}, wholeStrip{};
    int visualLeft{};
    FrameInsets insets{};
    // The DWM frame excludes invisible sizing margins. Keep all hit
    // probes in client units, and reject stale or virtualized bounds.
    int edgeOffset(HWND h, RECT frame, RECT client, POINT origin) const {
        RECT bounds{};
        if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            IsRectEmpty(&bounds) || bounds.left < frame.left || bounds.right > frame.right ||
            abs(bounds.right - bounds.left - client.right) > dip(24))
            return 0;
        const int edge = bounds.left - origin.x;
        return edge >= -dip(4) && edge <= dip(16) ? edge : 0;
    }
    int iconHeight{}, visualTop{}, maskRise{}, maskBorder{}, maskExtra{};
    DWORD iconColor{};
    bool fixedIsland{};
    int skinCount{};
    std::array<Ink, 3> skinMarks{};
    std::vector<DWORD> skinRows;
    HWND tabSite{};
    int tabStart{}, tabInset{};
    RECT tabBounds{};
    // On a compositor size transition the latest bitmap need not have
    // arrived yet. Reuse only the measured spacing; the current frame must
    // independently reproduce the drag, resize, content and button edges.
    bool reflowJoined(HWND h, const Row &prior) {
        RECT frame{}, client{}, group{};
        POINT pt{};
        if (!prior.slot || !prior.joined || prior.dpi != int(GetDpiForWindow(h)) || !GetWindowRect(h, &frame) ||
            !GetClientRect(h, &client) || !ClientToScreen(h, &pt))
            return false;
        const int width = frame.right - frame.left, inset = pt.x - frame.left;
        if (width <= 0 || inset < 0 || client.right < prior.slot.left + prior.slot.width() ||
            abs(width - 2 * inset - client.right) > 1 || abs(pt.y - frame.top - inset) > prior.dip(3))
            return false;
        if (prior.bottom > client.bottom || prior.edgeOffset(h, frame, client, pt) != prior.visualLeft)
            return false;
        *this = prior;
        const int delta = width - inset - g.right;
        g.minimize.x += delta;
        g.zoom.x += delta;
        g.close.x += delta;
        g.left += delta;
        g.right += delta;
        auto hit = [&](int x, int yy) {
            return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, pt.y + yy));
        };
        if (!Scan{nullptr, width, client.bottom, dpi}.contiguous(g, inset, y, hit, group) || Candidate(h) != Family::Views)
            return false;
        if (advance) {
            // Keep the live strip tied to the remeasured command edge.
            // Never carry a stale menu cut through a width transition.
            if (!wholeStrip || group.left - inset <= source.left || group.right - group.left <= advance)
                return false;
            source.right = group.left - inset;
        } else {
            if (inset + slot.left + slot.width() + dip(4) > group.left)
                return false;
            for (int yy : {slot.top, slot.top + slot.cell / 2, slot.top + slot.cell - 1})
                for (int x = 0; x < slot.width(); ++x)
                    if (hit(inset + slot.left + x, yy) != HTCAPTION)
                        return false;
        }
        joined = true;
        measuredWidth = width;
        left = width - group.left;
        right = width - group.right;
        resize = group.top;
        bottom = group.bottom;
        return true;
    }
    std::vector<DWORD> coverRows;
    int dpi{}, y{}, left{}, right{}, bottom{}, resize{};
    int dip(int v) const {
        return MulDiv(v, dpi, 96);
    }
    HWND pictures[2]{};
    RECT pictureCells[2]{};
    HWND sidebar{};
    // Round a half-unit picture center once before positioning its hit
    // cell. Truncation moves the group toward the edge on virtualized DPI.
    static int PictureInset(const RECT &first, int pitch) {
        return first.left + (first.right - first.left + 1) / 2 - pitch / 2;
    }
    // A colored picture alone is not a command. Require a matching page,
    // a sidebar triplet and independent dash/cross controls on the right.
    bool pictureRow(HWND h, const RECT &frame, const Scan &scan) {
        DWORD thread = GetWindowThreadProcessId(h, nullptr);
        auto local = [&](HWND child, RECT &r) {
            if (!child || GetWindowThreadProcessId(child, nullptr) != thread || !IsWindowVisible(child) ||
                !IsWindowEnabled(child) || !GetWindowRect(child, &r))
                return false;
            OffsetRect(&r, -frame.left, -frame.top);
            return r.left >= 0 && r.top >= 0 && r.right <= measuredWidth + dip(2) && !IsRectEmpty(&r);
        };
        RECT page{}, side{};
        if (!local(FindWindowExW(h, nullptr, L"CPageControl", nullptr), page) || page.top <= 0 ||
            page.top > scan.height || page.left <= 0 || page.left >= scan.width)
            return false;
        for (HWND a = nullptr; (a = FindWindowExW(h, a, L"_EL_ShapeBox", nullptr));) {
            if (local(a, side) && !side.left && !side.top && abs(side.right - page.left) <= 1 &&
                side.bottom >= page.bottom - 1) {
                sidebar = a;
                break;
            }
        }
        if (!sidebar)
            return false;
        std::array<RECT, 3> dots{};
        int count = 0;
        for (HWND a = nullptr; (a = FindWindowExW(sidebar, a, L"_EL_PicBox", nullptr));) {
            RECT r{};
            if (!local(a, r) || r.top >= page.top)
                continue;
            if (count == 3 || r.bottom > page.top || r.right > page.left || abs(r.right - r.left - r.bottom + r.top) > 1)
                return false;
            dots[count++] = r;
        }
        if (count != 3)
            return false;
        std::sort(dots.begin(), dots.end(), [](const RECT &a, const RECT &b) { return a.left < b.left; });
        const int pitch = dots[1].left - dots[0].left, cy = (dots[0].top + dots[0].bottom) / 2;
        const int x0 = PictureInset(dots[0], pitch);
        if (pitch < 2 * scan.inkHalf() || x0 < 0 || x0 + 3 * pitch > page.left ||
            cy - pitch / 2 < 0 || cy + (pitch + 1) / 2 > page.top)
            return false;
        for (int i = 0; i < 3; ++i) {
            const RECT &dot = dots[i];
            int x = x0 + pitch * i + pitch / 2;
            if (abs(dot.left + dot.right - 2 * x) > 2 || abs(dot.top + dot.bottom - 2 * cy) > 2 ||
                dot.left < x - pitch / 2 || dot.right > x + (pitch + 1) / 2 ||
                dot.right - dot.left >= pitch)
                return false;
            DWORD c = scan.at(x, cy);
            int red = (c >> 16) & 255, green = (c >> 8) & 255, blue = c & 255;
            if (i == 0   ? red < std::max(green, blue) + 24
                : i == 1 ? (red < green + 15 || green < blue + 15)
                         : green < std::max(red, blue) + 24)
                return false;
        }
        slot = {x0, cy - pitch / 2, pitch};
        iconHeight = pitch;
        iconColor = scan.at(x0, cy);
        for (int yy = slot.top; yy < slot.top + pitch; ++yy)
            for (int x = x0; x < x0 + 3 * pitch; ++x) {
                auto &r = dots[(x - x0) / pitch];
                if (!PtInRect(&r, POINT{x, yy}) && Distance(scan.at(x, yy), iconColor) > 12)
                    return false;
            }
        HWND last = nullptr, prior = nullptr;
        RECT a{}, b{};
        for (HWND w = nullptr; (w = FindWindowExW(h, w, L"_EL_PicBox", nullptr));) {
            RECT r{};
            if (!local(w, r) || r.bottom > page.top)
                continue;
            if (r.left > b.left) {
                prior = last;
                a = b;
                last = w;
                b = r;
            } else if (r.left > a.left) {
                prior = w;
                a = r;
            }
        }
        if (!prior || !last || a.left < page.left || abs(a.right - b.left) > 1 ||
            abs(b.right - measuredWidth) > dip(2) || abs(a.top - b.top) > 1 || abs(a.bottom - b.bottom) > 1 ||
            abs((a.right - a.left) - (b.right - b.left)) > 1 || a.right - a.left <= 2 * dip(9) ||
            a.bottom - a.top <= 2 * dip(9) || b.right > scan.width)
            return false;
        y = (a.top + a.bottom) / 2;
        int x = (a.left + a.right) / 2, z = (b.left + b.right) / 2;
        DWORD color = scan.at(a.left + 1, y);
        if (!scan.glyph(x, y, dip(9), color, g.minimize, 0) || !scan.glyph(z, y, dip(9), color, g.close, 2) ||
            abs(g.close.y - g.minimize.y) > dip(3) || abs(g.close.x - z) > dip(3) || abs(g.minimize.x - x) > dip(3) ||
            SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, frame.top + y)) != HTCAPTION ||
            SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + z, frame.top + y)) != HTCAPTION)
            return false;
        g.left = a.left;
        g.right = std::min(int(b.right), measuredWidth);
        g.color = color;
        left = measuredWidth - g.left;
        right = measuredWidth - g.right;
        resize = a.top;
        bottom = a.bottom;
        pictures[0] = prior;
        pictures[1] = last;
        pictureCells[0] = a;
        pictureCells[1] = b;
        return true;
    }
    // XAML can fade inactive caption glyphs into the background. Take
    // native role rectangles only when DWM and the frame's non-client
    // hit tests agree. The normal edge refinement still runs afterwards.
    bool systemCommands(HWND h, const RECT &frame, const RECT &dwm, const Scan &scan, int dx, int dy) {
        if (IsRectEmpty(&dwm) || dx < 0 || scan.height <= 0)
            return false;
        TITLEBARINFOEX roles{};
        roles.cbSize = sizeof(roles);
        SendMessageW(h, WM_GETTITLEBARINFOEX, 0, LPARAM(&roles));
        const int ids[]{2, 3, 5}, hits[]{HTMINBUTTON, HTMAXBUTTON, HTCLOSE};
        Ink marks[3]{};
        RECT cells[3]{};
        for (int i = 0; i < 3; ++i) {
            auto &r = cells[i];
            r = roles.rgrect[ids[i]];
            if (IsRectEmpty(&r) || (roles.rgstate[ids[i]] & STATE_SYSTEM_INVISIBLE))
                return false;
            OffsetRect(&r, -frame.left, -frame.top - dy);
            int w = r.right - r.left, height = r.bottom - r.top;
            if (w <= 0 || height <= 0 || r.left < dx + dip(70) ||
                r.right > scan.width || r.top < 0 || r.bottom > scan.height ||
                (i && (abs(cells[i - 1].right - r.left) > dip(2) || abs(r.top - cells[0].top) > dip(2) ||
                       abs(r.bottom - cells[0].bottom) > dip(2))))
                return false;
            auto &m = marks[i];
            m = {int(r.left + r.right) / 2, int(r.top + r.bottom) / 2, 0, 0};
            for (int x : {m.x - w / 4, m.x, m.x + w / 4})
                if (SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, frame.top + dy + m.y)) != hits[i])
                    return false;
        }
        if (abs(scan.width - dx - cells[2].right) > dip(6) ||
            abs((cells[2].right - cells[0].left) - (dwm.right - dwm.left)) > dip(12) ||
            abs((cells[0].bottom - cells[0].top) - (dwm.bottom - dwm.top)) > dip(5))
            return false;
        const int x = cells[0].left - dip(2), mid = marks[0].y;
        if (SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, frame.top + dy + mid)) != HTCAPTION)
            return false;
        const auto bg = scan.at(x, mid);
        int agree = 0;
        for (const auto &cell : cells)
            if (Distance(scan.at(cell.left + (cell.right - cell.left) / 8, mid), bg) <= 12 &&
                Distance(scan.at(cell.right - 1 - (cell.right - cell.left) / 8, mid), bg) <= 12)
                ++agree;
        if (agree < 2)
            return false;
        g = {marks[0],
             marks[1],
             marks[2],
             marks[2].x - marks[1].x,
             int(cells[0].left),
             int(cells[2].right),
             int(cells[0].top),
             int(cells[0].bottom),
             bg,
             false};
        return true;
    }
    bool webRow(HWND h, RECT frame, RECT client, POINT origin, const Scan &scan) {
        auto buttons = FindWindowExW(h, nullptr, L"WebViewCaptionButton", nullptr);
        auto border = FindWindowExW(h, nullptr, L"WebViewTopBorder", nullptr);
        auto web = FindWindowExW(h, nullptr, L"Chrome_WidgetWin_0", nullptr);
        RECT commands{}, top{}, surface{};
        if (!buttons || !border || !web || !GetWindowRect(buttons, &commands) ||
            !GetWindowRect(border, &top) || !GetWindowRect(web, &surface) ||
            surface.left != origin.x || surface.top != origin.y ||
            surface.right != origin.x + client.right || surface.bottom != origin.y + client.bottom ||
            top.left != surface.left || top.right != surface.right || top.top != origin.y ||
            commands.right > surface.right + 1 || commands.right < surface.right - 1 || commands.top != origin.y)
            return false;
        const int dx = origin.x - frame.left, dy = origin.y - frame.top;
        const int height = commands.bottom - origin.y, edge = commands.left - origin.x;
        const int pitch = (commands.right - commands.left) / 3;
        if (height < dip(20) || height + dy > scan.height ||
            dx + client.right > scan.width || edge <= 0 || pitch <= 0 ||
            top.bottom >= origin.y + height / 2)
            return false;
        y = height / 2;
        auto role = [&](HWND target, int x, int yy) {
            return SendMessageW(target, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy));
        };
        constexpr int roles[] = {HTMINBUTTON, HTMAXBUTTON, HTCLOSE};
        for (int i = 0; i < 3; ++i)
            if (role(buttons, edge + i * pitch + pitch / 2, y) != roles[i])
                return false;
        // The browser exposes draggable fragments as transparent children.
        // Stop at the first gap, even if its background looks uniform.
        int limit = 0;
        for (HWND part = nullptr; (part = FindWindowExW(web, part, L"Chrome_WidgetWin_0", nullptr));) {
            RECT rc{};
            if (!IsWindowVisible(part) || GetWindowThreadProcessId(part, nullptr) != GetCurrentThreadId() ||
                !(GetWindowLongW(part, GWL_EXSTYLE) & WS_EX_TRANSPARENT) || !GetWindowRect(part, &rc) ||
                rc.left != origin.x || rc.right > commands.left + 1 || rc.top > origin.y + y ||
                rc.bottom <= origin.y + y || rc.bottom > commands.bottom)
                continue;
            if (limit || role(part, dip(12), y) != HTCAPTION ||
                role(part, rc.right - origin.x - dip(4), y) != HTCAPTION)
                return false;
            limit = rc.right - origin.x;
        }
        const Scan band{scan.pixels + dy * scan.width, scan.width, height, dpi};
        g.color = band.at(dx + dip(6), y);
        visualLeft = edgeOffset(h, frame, client, origin);
        advance = dip(72) + std::max(0, visualLeft);
        source = band.webPrefix(dx, limit, advance, g.color);
        if (IsRectEmpty(&source))
            return false;
        slot = {dip(8) + visualLeft, y - dip(20) / 2, dip(20)};
        g.pitch = pitch;
        g.minimize = {dx + edge + pitch / 2, y};
        g.zoom = {g.minimize.x + pitch, y};
        g.close = {g.zoom.x + pitch, y};
        left = frame.right - commands.left;
        right = frame.right - surface.right;
        resize = std::max(int(top.bottom - origin.y), dip(8));
        bottom = height - dip(4);
        return Candidate(h) == Family::WebCaption;
    }
    RECT bridgeCells[3]{};
    bool bridgeRow(HWND h, RECT frame, RECT client, POINT origin, const Scan &scan) {
        HWND input = FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
        HWND buttons = FindWindowExW(h, nullptr, L"ReunionWindowingCaptionControls", nullptr);
        RECT band{}, commands{};
        if (!input || !buttons || !IsWindowEnabled(input) || !GetWindowRect(input, &band) ||
            !GetWindowRect(buttons, &commands) || band.top != origin.y || band.left != origin.x ||
            band.right != origin.x + client.right || commands.right != band.right ||
            commands.top != band.top || commands.bottom != band.bottom)
            return false;
        const int height = band.bottom - band.top, edge = commands.left - band.left;
        const int dx = origin.x - frame.left, dy = origin.y - frame.top;
        int available{};
        if (height <= 0 || dy + height > scan.height ||
            dx + client.right > scan.width || edge <= 0 ||
            !BridgeRegions(h, client.right, height, edge, available, bridgeCells))
            return false;
        y = height / 2;
        auto role = [&](HWND target, int x) {
            return SendMessageW(target, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + y));
        };
        auto center = [&](int i) { return (bridgeCells[i].left + bridgeCells[i].right) / 2; };
        int margin = 0;
        for (HWND target : {h, input}) {
            constexpr int roles[] = {HTMINBUTTON, HTMAXBUTTON, HTCLOSE};
            for (int i = 0; i < 3; ++i)
                if (role(target, center(i)) != roles[i])
                    return false;
            int x = 0;
            while (x < available && role(target, x) == HTLEFT)
                ++x;
            margin = std::max(margin, x);
            if (x == available || role(target, x) != HTCAPTION || role(target, (x + available) / 2) != HTCAPTION)
                return false;
        }
        visualLeft = edgeOffset(h, frame, client, origin);
        slot = scan.bridgeSlot(margin, available, y, visualLeft);
        if (!slot)
            return false;

        // Only a single compact, non-interactive mark on a uniform field
        // may move. The search field and the rest of the row stay in place.
        const int limit = std::min(available, slot.left + slot.width() + dip(4));
        g.color = scan.at(dx + margin, dy + y);
        RECT ink{limit, height, 0, 0};
        for (int j = dip(5); j < height - dip(5); ++j)
            for (int i = margin; i < limit; ++i)
                if (Distance(scan.at(dx + i, dy + j), g.color) > 2) {
                    ink.left = std::min(ink.left, LONG(i));
                    ink.right = std::max(ink.right, LONG(i + 1));
                    ink.top = std::min(ink.top, LONG(j));
                    ink.bottom = std::max(ink.bottom, LONG(j + 1));
                }
        if (!IsRectEmpty(&ink)) {
            const int pad = dip(2);
            if (ink.left < margin + pad || ink.right + pad > limit || ink.top < dip(5) + pad ||
                ink.bottom + pad > height - dip(5) || ink.right - ink.left > dip(26) ||
                ink.bottom - ink.top > dip(26) || abs(ink.top + ink.bottom - 2 * y) > dip(6))
                return false;
            InflateRect(&ink, pad, pad);
            source = ink;
            advance = ink.right - ink.left;
        }
        g.minimize = {int(dx + center(0)), y};
        g.zoom = {int(dx + center(1)), y};
        g.close = {int(dx + center(2)), y};
        g.pitch = bridgeCells[0].right - edge;
        if (advance > g.pitch)
            return false;
        left = frame.right - commands.left;
        right = frame.right - commands.right;
        bottom = height;
        return Candidate(h) == Family::SingleBridge;
    }
    bool spare{};
    int visibleLamps(Family family) const {
        return spare ? 3 : lampCount(family);
    }
    static int lampCount(Family family) {
        return (family == Family::OwnedClose || family == Family::FlutterPanel) ? 1 :
               family == Family::WebPair ? 2 : 3;
    }
    bool read(HWND h, Family family, const Row *prior = nullptr) {
        RECT client{}, frame{}, dwm{};
        POINT origin{};
        fixedIsland = family == Family::SystemIsland && !(GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZEBOX);
        dpi = GetDpiForWindow(h);
        if (!dpi || !GetClientRect(h, &client) || !ClientToScreen(h, &origin) || !GetWindowRect(h, &frame) ||
            (family != Family::SkinDots && family != Family::SingleBridge && family != Family::WebCaption &&
             family != Family::DialogBand &&
             FAILED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &dwm, sizeof(dwm)))))
            return false;
        const int width = frame.right - frame.left, dx = origin.x - frame.left, dy = origin.y - frame.top;
        // Flutter rounds its logical client size separately. Its own
        // check below permits one pixel and indexes the frame exclusively.
        if (width <= 0 || dx < 0 || dy < 0 || IsRectEmpty(&client) ||
            (family != Family::FlutterPanel &&
             (dx + client.right > width || dy + client.bottom > frame.bottom - frame.top)))
            return false;
        const bool toolbarPanel = family == Family::FlutterPanel && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_LAYERED);
        // A maximized shared frame can keep part of its client above
        // the visible title. The scan needs its full depth below that edge.
        // Do not shorten the clear band required around a live title crop.
        if (family == Family::ComposedFrame) {
            RECT visible{};
            if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))) ||
                !insets.read(frame, visible, origin, client.right, dpi))
                return false;
        }
        // Use the system row only as a starting point. Prefer the actual
        // command bounds, independent page or the end of a live drag strip.
        const int unit = std::max(dip(20), GetSystemMetricsForDpi(SM_CYCAPTION, dpi));
        int rows = 2 * unit + (toolbarPanel ? unit : 0);
        if (!IsRectEmpty(&dwm) && dwm.bottom > dy && dwm.bottom <= frame.bottom - frame.top)
            rows = std::max(rows, int(dwm.bottom - dy) + dip(7));
        if (family == Family::WebCaption || family == Family::SingleBridge) {
            const auto name = family == Family::WebCaption ? L"WebViewCaptionButton" : L"ReunionWindowingCaptionControls";
            RECT commands{};
            auto buttons = FindWindowExW(h, nullptr, name, nullptr);
            if (!buttons || !GetWindowRect(buttons, &commands))
                return false;
            rows = commands.bottom - origin.y;
        } else if (family == Family::PageCaption) {
            rows = std::max(rows, ClientPageTop(h));
        } else if (family == Family::PicturePages || family == Family::ComposedFrame) {
            RECT bounds{};
            const auto part = family == Family::PicturePages ? FindWindowExW(h, nullptr, L"CPageControl", nullptr)
                                                             : VisibleFrameTitle(h);
            if (part && GetWindowRect(part, &bounds)) {
                const int edge = (family == Family::PicturePages ? bounds.top : bounds.bottom) - origin.y;
                if (edge > 0 && edge <= client.bottom) rows = std::max(rows, edge + dip(7));
            }
        } else if (family != Family::FlutterPanel) {
            for (int x : {client.right / 2, client.right / 4, client.right * 3 / 4}) {
                int edge = unit / 2;
                while (edge < client.bottom && SendMessageW(h, WM_NCHITTEST, 0,
                    MAKELPARAM(origin.x + x, origin.y + edge)) == HTCAPTION)
                    edge += std::max(1, unit / 4);
                if (edge < client.bottom) rows = std::max(rows, edge + dip(7));
            }
        }
        // Bound allocation by the actual capture size. A wide display does
        // not require a large bitmap when only the title strip is read.
        const int lines = std::min(int(frame.bottom - frame.top), dy + insets.top + rows);
        if (rows <= 0 || lines <= dy)
            return false;
        Surface s(width, lines);
        if (!s.old || !PrintWindow(h, s.dc, PW_RENDERFULLCONTENT) || !IsWindow(h))
            return false;
        GdiFlush();
        measuredWidth = width;
        if (family == Family::DialogBand) {
            if (dx || dy || client.right != width || client.bottom != frame.bottom - frame.top)
                return false;
            const Scan scan{s.pixels, width, s.h, dpi};
            auto hit = [&](int x, int yy) {
                return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy));
            };
            if (!scan.dialogBand(hit, g, source, slot, advance) || Candidate(h) != family)
                return false;
            left = width - g.left;
            right = width - g.right;
            resize = g.top;
            bottom = g.bottom;
            y = (bottom + resize) / 2;
            return true;
        }
        if (family == Family::WebCaption)
            return webRow(h, frame, client, origin, {s.pixels, width, s.h, dpi});
        if (family == Family::SingleBridge)
            return bridgeRow(h, frame, client, origin, {s.pixels, width, s.h, dpi});
        if (family == Family::FlutterPanel) {
            const Scan scan{s.pixels, width, s.h, dpi};
            // The Flutter runner rounds the client and outer extents independently
            // at fractional scale. Keep the origin exact and use the captured frame
            // for every index, even when the view extends one pixel beyond it.
            if (dx || dy || abs(client.right - width) > 1 || abs(client.bottom - (frame.bottom - frame.top)) > 1 ||
                !scan.flutterPanel(g, slot, toolbarPanel) || Candidate(h) != family)
                return false;
            auto child = FindWindowExW(h, nullptr, L"FLUTTERVIEW", nullptr);
            if (!child || SendMessageW(child, WM_NCHITTEST, 0,
                     MAKELPARAM(origin.x + g.close.x, origin.y + g.close.y)) != HTCLIENT)
                return false;
            spare = scan.spareCells(slot, 1, 0, [&](int x, int yy) {
                return SendMessageW(child, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy)) == HTCLIENT;
            });
            left = width - g.left;
            right = width - g.right;
            y = g.close.y;
            resize = g.top;
            bottom = g.bottom;
            return true;
        }
        if (family == Family::SkinDots) {
            if (dx || dy || client.right != width || client.bottom != frame.bottom - frame.top)
                return false;
            const Scan band{s.pixels, width, s.h, dpi};
            skinCount = band.skinDots(skinMarks);
            if (!skinCount)
                return false;
            y = skinMarks[0].y;
            auto hit = [&](int x) { return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + y)); };
            for (int i = 0; i < skinCount; ++i)
                if (hit(skinMarks[i].x) != HTCLIENT || hit(dip(18 + 20 * i)) != HTCLIENT)
                    return false;
            bool drag = false;
            // The row may also contain a logo and a long product title.
            // Require a real stretch of free caption before the trailing commands.
            for (int x = dip(8 + 20 * skinCount); x < width - dip(40); x += dip(8))
                if (hit(x) == HTCAPTION && hit(x + dip(6)) == HTCAPTION) {
                    drag = true;
                    break;
                }
            if (!drag)
                return false;
            slot = {dip(8), y - dip(20) / 2, dip(20)};
            if (slot.top < 0 || slot.top + slot.cell > s.h)
                return false;
            skinRows.resize(slot.cell);
            for (int yy = 0; yy < slot.cell; ++yy)
                skinRows[yy] = 0xff000000 | band.at(dip(3), slot.top + yy);
            return true;
        }
        // Native role rectangles can be present before the redirected image.
        // A placeholder cannot supply a trustworthy color or an icon boundary.
        if (family == Family::SystemIsland) {
            const DWORD sample = s.pixels[dy * width] & 0xffffff;
            if ((sample == 0 || sample == 0xffffff) && std::all_of(s.pixels + dy * width, s.pixels + s.h * width,
                                                                   [&](DWORD c) { return (c & 0xffffff) == sample; })) {
                unpainted = true;
                return false;
            }
        }
        if (family == Family::PicturePages)
            return !dx && !dy && pictureRow(h, frame, {s.pixels, width, s.h, dpi});
        auto finish = [&] {
            const bool pageCaption = family == Family::PageCaption;
            if (pageCaption) {
                const int page = ClientPageTop(h);
                if (page <= y || page > s.h - dy || std::abs(page - bottom) > dip(4))
                    return false;
                bottom = std::min(bottom, page);
            }
            const bool movable = family == Family::Views || family == Family::ClientRow || pageCaption ||
                                 family == Family::FixedPages || family == Family::Ribbon;
            const bool pair = family == Family::WebPair;
            const bool sharedFrame = family == Family::SystemIsland || family == Family::ComposedFrame;
            if (family == Family::ComposedFrame) {
                RECT visible{};
                FrameInsets painted{};
                if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible))) ||
                    !painted.read(frame, visible, origin, client.right, dpi) ||
                    painted.left != insets.left || painted.top != insets.top)
                    return false;
                visualLeft = insets.left;
            } else if (movable || pair || sharedFrame)
                visualLeft = edgeOffset(h, frame, client, origin);
            slot = Scan{s.pixels + dy * width, width, s.h - dy, dpi}.leading(
                dx, y,
                [&](int x, int yy) {
                    return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy)) == HTCAPTION;
                },
                lampCount(family), visualLeft, movable || pair, family == Family::ClientRow || pair);
            if (!slot && (family == Family::SystemIsland || family == Family::ComposedFrame)) {
                int limit = dx + dip(70);
                HWND siteWindow{};
                RECT siteRect{};
                if (family == Family::SystemIsland) {
                    RECT tab{};
                    for (HWND site = nullptr;
                         (site = FindWindowExW(h, site, L"Microsoft.UI.Content.DesktopChildSiteBridge", nullptr));) {
                        if (!IsWindowVisible(site) || !GetWindowRect(site, &tab) || tab.top > origin.y + y ||
                            tab.bottom <= origin.y + y)
                            continue;
                        // An overlay spanning the whole frame owns input above
                        // the underlying title. Never paint on top of it.
                        if (tab.left <= origin.x && tab.bottom >= origin.y + client.bottom - dip(2) &&
                            IsWindowEnabled(site))
                            return false;
                        if (tab.left <= origin.x)
                            continue;
                        OffsetRect(&tab, -origin.x, -origin.y);
                        if (prior && prior->tabSite == site && tab.left == prior->tabInset)
                            OffsetRect(&tab, prior->tabStart - tab.left, 0);
                        if (dx + tab.left < limit) {
                            limit = dx + tab.left;
                            siteWindow = site;
                            siteRect = tab;
                        }
                    }
                }
                // A maximized composition frame can put part of the client
                // above the visible monitor. Never sample that invisible strip.
                RECT visual{};
                if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &visual, sizeof(visual))))
                    return false;
                visualTop = std::max(0, int(visual.top - origin.y));
                if ((family == Family::ComposedFrame && visualTop != insets.top) ||
                    visualTop >= y || visualTop + dy >= s.h)
                    return false;
                const int start = dy + visualTop;
                // Maximized XAML content may start above the visible monitor.
                // The next menu row has its own fill. Never treat that fill as
                // part of the application icon.
                const int available =
                    siteWindow ? std::min(s.h - start, int(siteRect.bottom) - visualTop) : s.h - start;
                if (family == Family::ComposedFrame) {
                    const auto child = VisibleFrameTitle(h);
                    RECT commands{};
                    if (!child || !GetWindowRect(child, &commands))
                        return false;
                    if (commands.left > origin.x + dip(70)) {
                        const int edge = width - left - dx;
                        const int cell = dip(20), pad = dip(8) + visualLeft, shift = std::max(dip(8), pad) + 3 * cell + dip(4);
                        if (abs(commands.right - origin.x - client.right) > dip(3) ||
                            abs(commands.bottom - origin.y - bottom) > dip(3) ||
                            commands.left > origin.x + edge + dip(2) || y - visualTop < cell / 2)
                            return false;
                        const Scan band{s.pixels + start * width, width, available, dpi};
                        auto drag = [&](int x, int yy) {
                            return SendMessageW(h, WM_NCHITTEST, 0,
                                                MAKELPARAM(origin.x + x, origin.y + visualTop + yy)) == HTCAPTION;
                        };
                        source = band.labelPrefix(dx, y - visualTop, bottom - visualTop,
                                                  int(commands.left - origin.x), shift, g.color, drag);
                        if (IsRectEmpty(&source)) {
                            const int startX = int(commands.left - origin.x);
                            auto clear = [&](int x, int yy) {
                                if (!drag(x, yy))
                                    return false;
                                return x < startX ||
                                       SendMessageW(child, WM_NCHITTEST, 0,
                                                    MAKELPARAM(origin.x + x, origin.y + visualTop + yy)) == HTCAPTION;
                            };
                            source = band.centeredPrefix(dx, y - visualTop, bottom - visualTop,
                                                         startX, edge, shift, g.color, clear);
                        }
                        if (IsRectEmpty(&source) || !IsWindow(h) || child != VisibleFrameTitle(h))
                            return false;
                        OffsetRect(&source, 0, visualTop);
                        advance = shift;
                        slot = {pad, y - cell / 2, cell};
                        return Candidate(h) == family;
                    }
                }
                // A label-only shared title has no icon cell. Verify the
                // entire leading band belongs to the same title control,
                // then move its text as a single live DWM source.
                if (family == Family::ComposedFrame) {
                    RECT r{};
                    const auto title = VisibleFrameTitle(h);
                    const int cell = dip(20), pad = dip(8) + visualLeft, shift = std::max(dip(8), pad) + 3 * cell + dip(4);
                    const int end = bottom - visualTop, edge = width - left - dx;
                    if (!title || !GetWindowRect(title, &r) || abs(r.left - origin.x) > dip(2) ||
                        abs(r.right - origin.x - client.right) > dip(2) ||
                        abs(r.bottom - origin.y - bottom) > dip(2) || end > available ||
                        y - visualTop < cell / 2 || y + cell / 2 > bottom)
                        return false;
                    const Scan band{s.pixels + start * width, width, available, dpi};
                    auto drag = [&](int x, int yy) {
                        return SendMessageW(h, WM_NCHITTEST, 0,
                                            MAKELPARAM(origin.x + x, origin.y + visualTop + yy)) == HTCAPTION;
                    };
                    const int cut = band.seam(dx, y - visualTop, end, edge, shift, drag);
                    const int top = dip(5);
                    if (cut > dip(16) && cut + shift < edge && end > top) {
                        bool plain = true;
                        for (int x = dip(4); plain && x < cut; ++x)
                            plain = drag(x, y - visualTop) &&
                                    Distance(band.at(dx + x, top), g.color) <= 10 &&
                                    Distance(band.at(dx + x, end - 2), g.color) <= 10;
                        if (plain && title == VisibleFrameTitle(h) && Candidate(h) == family) {
                            source = {dip(4), visualTop + top, cut, bottom - 1};
                            advance = shift;
                            slot = {pad, y - cell / 2, cell};
                            return true;
                        }
                    }
                }
                slot = Scan{s.pixels + start * width, width, available, dpi}.iconCell(
                    dx, y - visualTop, limit, family == Family::SystemIsland,
                    [&](int x, int yy) {
                        return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, origin.y + visualTop + yy));
                    },
                    iconHeight, iconColor);
                if (slot) {
                    // A visible border is already part of the leading gap.
                    // Keep the original business content translation intact.
                    const int pad = dip(8) + visualLeft;
                    const int cell = dip(20), lane = std::max(dip(8), pad) + 3 * cell + dip(4);
                    const int center = slot.top + iconHeight / 2;
                    const int extent = std::max(iconHeight, cell);
                    const int top = center - extent / 2;
                    const int edge = width - left - dx;
                    if (family == Family::SystemIsland && siteWindow && IsWindowEnabled(siteWindow) &&
                        top + extent <= available && dx + siteRect.left <= width && std::min(pad, slot.left) >= 0 &&
                        siteRect.left >= slot.left + slot.width() && siteRect.left < lane && siteRect.top >= visualTop &&
                        siteRect.bottom < client.bottom && !IsRectEmpty(&siteRect) &&
                        siteRect.right + lane - siteRect.left + dip(4) <= edge && top >= dip(4) &&
                        top + extent + visualTop <= siteRect.bottom && slot.left <= pad &&
                        slot.left + slot.width() >= pad) {
                        // The site is an independent child, so move its real
                        // input and automation bounds along with its contents.
                        // Verify the exposed margin before expanding the mask.
                        bool clear = true;
                        for (int yy = top; yy < top + extent && clear; ++yy)
                            for (int xx = std::min(pad, slot.left); xx < siteRect.left; ++xx)
                                if ((xx < pad || xx >= slot.left + slot.width() || yy < slot.top ||
                                     yy >= slot.top + iconHeight) &&
                                    Distance(s.pixels[(start + yy) * width + dx + xx], iconColor) > 10) {
                                    clear = false;
                                    break;
                                }
                        if (clear) {
                            tabSite = siteWindow;
                            tabStart = siteRect.left;
                            tabInset = lane;
                            tabBounds = siteRect;
                            slot = {pad, top, cell};
                            iconHeight = extent;
                        }
                    } else if (family == Family::ComposedFrame && top >= dip(4) && bottom - visualTop <= s.h - start &&
                               bottom - visualTop >= top + extent) {
                        // Keep the original icon and title together. Only take
                        // space from a verified stretch of plain caption.
                        const Scan band{s.pixels + start * width, width, s.h - start, dpi};
                        const int shift = lane, end = bottom - visualTop;
                        auto drag = [&](int x, int yy) {
                            return SendMessageW(h, WM_NCHITTEST, 0,
                                                MAKELPARAM(origin.x + x, origin.y + visualTop + yy)) == HTCAPTION;
                        };
                        const int cut = band.seam(dx, y - visualTop, end, edge, shift, drag);
                        if (cut >= slot.left + slot.width() && Distance(iconColor, g.color) <= 10) {
                            source = {dip(4), visualTop + dip(5), cut, bottom - 1};
                            advance = shift;
                            slot = {pad, top, cell};
                            iconHeight = extent;
                        }
                    }
                }
            }
            if (!slot && movable) {
                const Scan scan{s.pixels + dy * width, width, s.h - dy, dpi};
                const int last = width - left - dx;
                const int cell = dip(20), pad = dip(8) + visualLeft;
                const int shift = pad + dip(8) + 3 * cell - dip(4);
                if (last < shift + dip(50) || y < cell / 2 || bottom > scan.height || bottom <= y)
                    return false;
                auto drag = [&](int x, int yy) {
                    return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy)) == HTCAPTION;
                };
                // A native tab strip grows without an HWND resize. Move
                // the entire strip into the retired command space, including
                // the new-tab button, even while there is only one tab.
                const bool tabs = family == Family::Views &&
                                  (joined || SendMessageW(h, WM_NCHITTEST, 0,
                                                          MAKELPARAM(frame.left + g.close.x, origin.y + y)) == HTCLOSE);
                int end = bottom;
                if (family == Family::Views || family == Family::ClientRow) {
                    const int column = dx + last - dip(3);
                    const auto bg = scan.at(column, y);
                    int edge = y + 1;
                    while (edge < scan.height && Distance(scan.at(column, edge), bg) <= 8)
                        ++edge;
                    if (edge < scan.height && edge >= y + cell / 2 && abs(edge - bottom) <= dip(10))
                        end = edge;
                }
                wholeStrip = tabs && left - right > shift + dip(10);
                const int cut = wholeStrip ? last : scan.seam(dx, y, end, last, shift, drag);
                if (cut <= dip(4) || cut + shift > width - dx - right)
                    return false;
                // Preserve the original top resize border, including the
                // compositor's corner clip. Maximized tabs can touch the top.
                int start = IsZoomed(h) ? 0 : std::min(dip(4), y - cell / 2);
                if (!IsZoomed(h)) {
                    for (int yy = 1; yy < start; ++yy)
                        for (int xx = dx + dip(4); xx < dx + dip(76) + visualLeft; ++xx)
                            if (Distance(scan.at(xx, yy), g.color) > 12) {
                                start = yy;
                                break;
                            }
                }
                source = {dip(4), start, cut, end};
                advance = shift;
                slot = {pad, y - cell / 2, cell};
                iconHeight = visualTop = 0;
            }
            if (slot && (pair || family == Family::OwnedClose)) {
                const Scan band{s.pixels + dy * width, width, s.h - dy, dpi};
                spare = band.spareCells(slot, lampCount(family), dx, [&](int x, int yy) {
                    return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy)) == HTCAPTION;
                });
            }
            return slot && IsWindow(h) && Candidate(h) == family;
        };
        if (family == Family::FixedViews) {
            const Scan scan{s.pixels, width, s.h, dpi};
            auto hit = [&](int x, int j) {
                return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + j));
            };
            RECT group{};
            if (dx || dy || client.right != width || client.bottom != frame.bottom - frame.top ||
                !scan.compactViews(g, true, 0, edgeOffset(h, frame, client, origin), hit, group, slot) ||
                group.top < 0 || group.bottom <= group.top || group.bottom > s.h || Candidate(h) != family)
                return false;
            coverRows.resize(group.bottom - group.top);
            left = width - group.left;
            right = width - group.right;
            resize = group.top;
            bottom = group.bottom;
            y = g.close.y;
            for (int j = resize; j < bottom; ++j)
                coverRows[j - resize] = 0xff000000 | scan.at(group.left + dip(3), j);
            return true;
        }
        if (family == Family::OwnedClose) {
            Scan scan{s.pixels, width, s.h, dpi};
            if (dx || dy || !scan.closeOnly(g))
                return false;
            const int x = g.close.x;
            y = g.close.y;
            auto hit = [&](int xx, int yy) {
                return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + xx, origin.y + yy));
            };
            if (hit(x, y) != HTCLIENT)
                return false;
            int a = x, b = x + 1;
            resize = y;
            bottom = y + 1;
            while (a > 1 && hit(a - 1, y) == HTCLIENT)
                --a;
            while (b < width - 1 && hit(b, y) == HTCLIENT)
                ++b;
            while (resize > 1 && hit(x, resize - 1) == HTCLIENT)
                --resize;
            while (bottom < s.h - 1 && hit(x, bottom) == HTCLIENT)
                ++bottom;
            if (hit(a - 1, y) != HTCAPTION || hit(b, y) != HTCAPTION || hit(x, resize - 1) != HTCAPTION ||
                hit(x, bottom) != HTCAPTION || abs(a + b - 2 * x) > dip(2) || abs(resize + bottom - 2 * y) > dip(2) ||
                abs((b - a) - (bottom - resize)) > dip(3) || b - a < g.close.width ||
                bottom - resize < g.close.height)
                return false;
            coverRows.resize(bottom - resize);
            for (int yy = resize; yy < bottom; ++yy) {
                auto color = scan.at(a - 1, yy);
                if (Distance(color, scan.at(b, yy)) > 8 || Distance(color, g.color) > 12)
                    return false;
                coverRows[yy - resize] = 0xff000000 | color;
            }
            left = width - a;
            right = width - b;
            return finish() && bool(slot);
        }
        if (family == Family::WebPair) {
            if (dx || dy || client.right != width || client.bottom != frame.bottom - frame.top)
                return false;
            const Scan band{s.pixels, width, s.h, dpi};
            if (!band.webPair(g, [&](int x, int yy) {
                    return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + yy));
                }))
                return false;
            y = g.close.y;
            left = width - g.left;
            right = width - g.right;
            resize = g.top;
            bottom = g.bottom;
            return finish();
        }
        if (family == Family::FixedPages) {
            if (dx || dy != 0 || !Scan{s.pixels + dy * width, width, s.h - dy, dpi}.fixedPair(g))
                return false;
            y = g.close.y;
            auto hit = [&](int x) { return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(origin.x + x, origin.y + y)); };
            if (hit(g.close.x) != HTCLIENT || hit(g.minimize.x) != HTCLIENT)
                return false;
            bool drag = false;
            for (int x = g.left - g.pitch; x >= 0 && x > g.left - 2 * g.pitch; --x)
                if (hit(x) == HTCAPTION) {
                    drag = true;
                    break;
                }
            if (!drag)
                return false;
            left = width - g.left;
            right = width - g.right;
            resize = 1;
            bottom = std::min(2 * y + dip(3), s.h - dy);
            return finish();
        }
        // Some GPU hosts print from client (0,0) even for PW_RENDERFULLCONTENT.
        int offset = dy;
        const Scan caption{s.pixels + dy * width, width, s.h - dy, dpi};
        if (!((family == Family::SystemIsland || family == Family::PageCaption) &&
              systemCommands(h, frame, dwm, caption, dx, dy)) &&
            !caption.find(g, family == Family::ClientRow || family == Family::Views || family == Family::SystemIsland ||
                                     family == Family::ComposedFrame || family == Family::PageCaption
                                 ? dx
                                 : 0, family == Family::ComposedFrame)) {
            if (!dy || !Scan{s.pixels, width, s.h, dpi}.find(g)) {
                // Occluded compositor surfaces can supply a solid white/black
                // placeholder. Never use that as evidence for a button layout.
                // A newly activated peer can precede its first GPU frame.
                // Foreground bindings use the existing bounded settle timer.
                if (family == Family::Views) {
                    const DWORD sample = s.pixels[dy * width] & 0xffffff;
                    unpainted = (sample == 0 || sample == 0xffffff) &&
                                std::all_of(s.pixels + dy * width, s.pixels + s.h * width,
                                            [&](DWORD c) { return (c & 0xffffff) == sample; });
                }
                return false;
            }
            offset = 0;
        }
        y = g.close.y + offset - dy;
        const int scanEnd = std::min(int(client.bottom), s.h - dy);
        if (y < g.close.height / 2 || y + g.close.height / 2 >= scanEnd)
            return false;
        auto hit = [&](int x, int yy) {
            return SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(frame.left + x, origin.y + yy));
        };
        // Client-drawn web captions may report only HTCLIENT and
        // HTCAPTION. Require three separate action islands with all
        // four borders, a shared baseline and draggable gaps.
        if ((family == Family::ClientRow || family == Family::Views) && hit(g.zoom.x, y) == HTCLIENT &&
            hit(g.close.x, y) == HTCLIENT && hit(g.minimize.x, y) == HTCLIENT) {
            RECT group{};
            if (family == Family::Views && Scan{s.pixels, width, s.h, dpi}.contiguous(g, dx, y, hit, group)) {
                joined = true;
                left = width - group.left;
                right = width - group.right;
                resize = group.top;
                bottom = group.bottom;
                return finish();
            }
            // The caption scan is relative to the client top. Maximized
            // Chromium frames keep invisible DWM margins on both axes.
            if (family == Family::Views && offset == dy &&
                caption.compactViews(g, false, dx, edgeOffset(h, frame, client, origin), hit, group, slot) &&
                Candidate(h) == family) {
                left = width - group.left;
                right = width - group.right;
                resize = group.top;
                bottom = group.bottom;
                return true;
            }
            RECT cells[3]{};
            Ink marks[]{g.minimize, g.zoom, g.close};
            for (int i = 0; i < 3; ++i) {
                const Ink &a = marks[i];
                RECT &cell = cells[i];
                cell = {a.x, y, a.x + 1, y + 1};
                while (cell.left > a.x - g.pitch / 2 && hit(cell.left - 1, y) == HTCLIENT)
                    --cell.left;
                while (cell.right < a.x + g.pitch / 2 && hit(cell.right, y) == HTCLIENT)
                    ++cell.right;
                while (cell.top > 0 && hit(a.x, cell.top - 1) == HTCLIENT)
                    --cell.top;
                while (cell.bottom < scanEnd && hit(a.x, cell.bottom) == HTCLIENT)
                    ++cell.bottom;
                if (cell.bottom >= scanEnd || hit(cell.left - 1, y) != HTCAPTION || hit(cell.right, y) != HTCAPTION ||
                    hit(a.x, cell.top - 1) != HTCAPTION || hit(a.x, cell.bottom) != HTCAPTION ||
                    cell.right - cell.left < a.width || cell.bottom - cell.top < g.close.height ||
                    abs(cell.right + cell.left - 2 * a.x) > dip(4) || abs(cell.top - cells[0].top) > dip(2) ||
                    abs(cell.bottom - cells[0].bottom) > dip(2))
                    return false;
            }
            left = width - cells[0].left;
            right = width - cells[2].right;
            resize = std::min({cells[0].top, cells[1].top, cells[2].top});
            bottom = std::max({cells[0].bottom, cells[1].bottom, cells[2].bottom});
            return finish();
        }
        if (family == Family::ClientRow)
            return false;
        const auto m = hit(g.minimize.x, y), z = hit(g.zoom.x, y), c = hit(g.close.x, y);
        const bool native = m == HTMINBUTTON && z == HTMAXBUTTON && c == HTCLOSE;
        const bool overlay = family == Family::Views && m == HTCLIENT && z == HTMAXBUTTON && c == HTCLIENT;
        const bool ribbon = family == Family::Ribbon && (m == 27 || m == HTMINBUTTON) && z == HTMAXBUTTON &&
                            (c == HTOBJECT || c == HTCLOSE);
        if (!native && !overlay && !ribbon)
            return false;
        left = g.left;
        // Refine the measured left boundary to the transition into the
        // caption. Never extend through another toolbar action.
        for (int x = g.minimize.x; x >= g.left - dip(10); --x)
            if (hit(x, y) != m) {
                left = x + 1;
                break;
            }
        if (abs(left - g.left) > dip(ribbon ? 10 : 5) || hit(left - 1, y) != HTCAPTION)
            return false;
        int edge = width - dx;
        if (family == Family::SystemIsland || family == Family::ComposedFrame || family == Family::PageCaption) {
            while (edge < width && hit(edge, y) == c)
                ++edge;
        }
        while (edge > g.close.x && hit(edge - 1, y) != c)
            --edge;
        if (abs(edge - g.right) > dip(8) || edge <= g.close.x)
            return false;
        left = width - left;
        right = width - edge;
        // Leave the top resize strip and the entire tab/content area alone.
        resize = 0;
        while (resize < y && hit(g.zoom.x, resize) != z)
            ++resize;
        bottom = y + 1;
        while (bottom < scanEnd && hit(g.zoom.x, bottom) == z)
            ++bottom;
        if (resize > y - g.close.height / 2 || bottom < y + g.close.height / 2 || bottom >= scanEnd)
            return false;
        if (family == Family::ComposedFrame) {
            // A separate accent brush can extend above the caption hits
            // to the inside edge of the DWM border. Paint that gap only.
            RECT bounds{}, title{};
            UINT border{};
            if (GetWindowRect(VisibleFrameTitle(h), &title) &&
                SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) &&
                SUCCEEDED(DwmGetWindowAttribute(h, 37, &border, sizeof(border))) && border <= UINT(dip(4))) {
                const int start = int(std::max(bounds.top + LONG(border), title.top) - origin.y);
                if (start >= 0 && start < resize && resize - start <= dip(12))
                    maskRise = resize - start;
                // Hit testing can stop just inside the painted edge.
                // Extend only to the measured interior of both frames.
                const int end = int(std::min(bounds.right - LONG(border), title.right) - frame.left);
                if (start == resize - maskRise && end >= edge && end <= width && end - edge <= dip(2)) {
                    maskBorder = int(border);
                    maskExtra = end - edge;
                }
            }
        }
        if (ribbon) {
            // The Ribbon HWND gets the lower half of each button. Its
            // input continues past the parent's nonclient hit transition.
            // Follow the uniform caption fill down to the toolbar boundary.
            int end = y + g.close.height / 2;
            const int column = g.left - dip(3);
            while (end + dy < s.h && end < 2 * y + dip(3) &&
                   Distance(s.pixels[(end + dy) * width + column], g.color) < 12)
                ++end;
            if (end >= 2 * y - dip(3))
                bottom = std::max(bottom, end);
            right = std::min(right, std::max(dx, width - g.right));
            resize = 0;
        }
        return finish();
    }
};

struct Binding : std::enable_shared_from_this<Binding> {
    HWND root{}, owner{}, bar{}, mask{}, titleChild{}, strip{}, plate{};
    HWND bridgeButtons{};
    static constexpr UINT bridgeChanged = WM_APP + 57;
    std::shared_ptr<void> bridgeWatch;
    bool bridgeFits() const {
        RECT client{};
        int available{};
        RECT cells[3]{};
        const int edge = row.bridgeCells[0].right - row.g.pitch;
        if (!GetClientRect(root, &client) || !BridgeRegions(root, client.right, row.bottom, edge, available, cells))
            return false;
        for (int i = 0; i < 3; ++i)
            if (!EqualRect(&cells[i], &row.bridgeCells[i]))
                return false;
        return available >= row.slot.left + row.slot.width() + row.dip(2);
    }
    HTHUMBNAIL thumbnail{};
    RECT moved{}, reserved{};
    bool trackingStrip{};
    UINT32 stripContact{};
    HWND modalSite{};
    static LRESULT CALLBACK Modal(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->shared_from_this();
        bool wake = msg == WM_NCDESTROY || (msg == WM_SHOWWINDOW && !w) || (msg == WM_ENABLE && !w);
        if (msg == WM_WINDOWPOSCHANGED && l) {
            const auto flags = reinterpret_cast<WINDOWPOS *>(l)->flags;
            wake = (flags & SWP_HIDEWINDOW) || (flags & SWP_NOSIZE) == 0;
        }
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Modal, Id);
            self->modalSite = nullptr;
        }
        auto result = DefSubclassProc(h, msg, w, l);
        if (wake && !self->queued && !self->stopped)
            self->schedule();
        return result;
    }
    void releaseModal() {
        if (modalSite)
            RemoveWindowSubclass(modalSite, Modal, Id);
        modalSite = nullptr;
    }
    bool waitForModal(HWND site) {
        if (!site || GetParent(site) != root || GetWindowThreadProcessId(site, nullptr) != GetCurrentThreadId())
            return false;
        if (site != modalSite) {
            releaseModal();
            if (!SetWindowSubclass(site, Modal, Id, DWORD_PTR(this)))
                return false;
            modalSite = site;
        }
        if (!awaiting && GetPropW(root, OwnerProperty) == owner) {
            if (GetPropW(root, chrome::OriginalTitleProperty) ||
                !SetPropW(root, chrome::OriginalTitleProperty, HANDLE(2)))
                return false;
            awaiting = true;
            RemovePropW(root, InlineControlProperty);
            RemovePropW(root, InlineProperty);
            cancel();
            ShowWindow(bar, SW_HIDE);
            ShowWindow(mask, SW_HIDE);
            restoreSite();
            previous = {};
        }
        awaiting = true;
        secondFrame = false;
        return !stopped;
    }
    HWND shiftedSite{};
    static LRESULT CALLBACK Site(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->shared_from_this();
        if (msg == WM_NCDESTROY) {
            self->shiftedSite = nullptr;
            RemoveWindowSubclass(h, Site, Id);
            self->schedule();
        } else if (msg == WM_WINDOWPOSCHANGED && l && !self->busy) {
            const auto flags = reinterpret_cast<WINDOWPOS *>(l)->flags;
            if ((flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE) ||
                (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))
                self->schedule();
        }
        return DefSubclassProc(h, msg, w, l);
    }
    void restoreSite(bool destroying = false) {
        HWND site = shiftedSite;
        shiftedSite = nullptr;
        if (!site || !RemoveWindowSubclass(site, Site, Id) || destroying || GetParent(site) != root)
            return;
        RECT r{};
        POINT o{};
        if (ClientToScreen(root, &o) && GetWindowRect(site, &r) && r.left - o.x == row.tabInset)
            SetWindowPos(site, nullptr, row.tabStart, r.top - o.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER);
    }
    bool arrangeSite(const Row &next) {
        if (shiftedSite && shiftedSite != next.tabSite)
            restoreSite();
        if (!next.tabSite)
            return !stopped;
        HWND site = next.tabSite;
        POINT o{};
        RECT r{};
        if (stopped || GetParent(site) != root || !ClientToScreen(root, &o) || !GetWindowRect(site, &r))
            return false;
        OffsetRect(&r, -o.x, -o.y);
        // read() measured the unshifted site. A maximized frame may
        // change the visible inset while the site is still at our old x.
        const bool retained = shiftedSite == site && r.left == row.tabInset;
        const int oldInset = row.tabInset;
        if (retained)
            OffsetRect(&r, row.tabStart - oldInset, 0);
        if (!EqualRect(&r, &next.tabBounds))
            return false;
        if (retained && oldInset == next.tabInset)
            return true;
        if (shiftedSite != site && !SetWindowSubclass(site, Site, Id, DWORD_PTR(this)))
            return false;
        shiftedSite = site;
        row.tabStart = next.tabStart;
        row.tabInset = next.tabInset;
        if (!SetWindowPos(site, nullptr, next.tabInset, r.top, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER)) {
            if (retained)
                row.tabInset = oldInset;
            return false;
        }
        if (stopped || shiftedSite != site || !GetWindowRect(site, &r))
            return false;
        OffsetRect(&r, -o.x + next.tabStart - next.tabInset, -o.y);
        return EqualRect(&r, &next.tabBounds);
    }
    void releaseStrip() {
        if (thumbnail)
            DwmUnregisterThumbnail(thumbnail);
        thumbnail = nullptr;
        moved = reserved = {};
        trackingStrip = false;
        stripContact = 0;
        for (HWND *partWindow : {&strip, &plate}) {
            HWND h = *partWindow;
            *partWindow = nullptr;
            if (h && RemoveWindowSubclass(h, Part, Id))
                DestroyWindow(h);
        }
    }
    HANDLE process{};
    AdapterOwnerWatch watch;
    std::shared_ptr<Binding> alive;
    winrt::com_ptr<IAccessible> hiddenTitle;
    views_access::Session viewsAccess;
    Family family{};
    // WM_ACTIVATE identifies a possible second document before its first layout.
    // Resolve only that HWND during the existing one-shot refresh. A focus
    // change invalidates the hint. XAML may put each
    // document on a separate dispatcher, even in the same process.
    HWND activatedPeer{};
    DWORD peerThread{};
    static constexpr UINT_PTR settlePeer = 2;
    HWND deferredPeer{}, deferredView{};
    void cancelPeer() noexcept {
        if (deferredPeer && bar)
            KillTimer(bar, settlePeer);
        deferredPeer = deferredView = nullptr;
    }
    bool islandPeer() const noexcept {
        return family == Family::SystemIsland || family == Family::SingleBridge;
    }
    void rememberPeer(HWND peer) noexcept {
        cancelPeer();
        activatedPeer = nullptr;
        DWORD pid{};
        if (!peer || peer == root)
            return;
        const auto tid = GetWindowThreadProcessId(peer, &pid);
        if (tid && pid == GetCurrentProcessId() && (tid == GetCurrentThreadId() || islandPeer())) {
            activatedPeer = peer;
            peerThread = tid;
        }
    }
    bool activePeer(HWND peer) const noexcept {
        DWORD pid{};
        if (GetWindowThreadProcessId(peer, &pid) != peerThread || pid != GetCurrentProcessId())
            return false;
        if (peerThread == GetCurrentThreadId())
            return peer == GetActiveWindow();
        GUITHREADINFO gui{sizeof(GUITHREADINFO)};
        return islandPeer() && GetGUIThreadInfo(peerThread, &gui) && gui.hwndActive == peer &&
               !gui.hwndMenuOwner && !gui.hwndMoveSize && GetForegroundWindow() == peer;
    }
    void presentPeer(HWND peer, HWND expectedView = nullptr) noexcept {
        if (!peer || !activePeer(peer) || !IsWindowVisible(peer) ||
            GetClassLongW(peer, GCW_ATOM) != GetClassLongW(root, GCW_ATOM) ||
            !IsWindowEnabled(peer) || IsIconic(peer) ||
            (GetWindowLongW(peer, GWL_STYLE) & (WS_CHILD | WS_POPUP)) ||
            GetPropW(peer, OwnerProperty) || GetPropW(peer, RequestProperty) ||
            GetPropW(peer, OwnerLeaseProperty) || GetPropW(root, OwnerProperty) != owner ||
            !GetPropW(root, OwnerLeaseProperty) || GetPropW(root, InlineControlProperty) != bar)
            return;
        const auto parent = static_cast<HWND>(GetPropW(owner, HostParentProperty));
        const auto controller = parent ? parent : owner;
        if (GetPropW(controller, presentation::readyKey) != controller ||
            GetPropW(peer, presentation::sentKey) == controller)
            return;
        // A delayed client-drawn web dialog can open well after the launch
        // request has ended. Only its own managed frame can present it.
        // Candidate verifies the render surface and the adapter still has
        // to measure the single close glyph and all four hit boundaries.
        const auto frame = GetWindow(peer, GW_OWNER);
        if (frame && (frame != root || family != Family::ClientRow ||
                      peerThread != GetCurrentThreadId() || GetLastActivePopup(root) != peer))
            return;
        // The dialog may activate before its renderer fills the frame.
        // Recheck that same renderer once, without measuring the owner again.
        if (frame || expectedView) {
            const auto view = FindWindowExW(peer, nullptr, L"Chrome_RenderWidgetHostHWND", nullptr);
            if (expectedView && (!frame || view != expectedView))
                return;
            RECT surface{}, bounds{};
            if (!expectedView && view && GetWindowThreadProcessId(view, nullptr) == peerThread &&
                GetWindowRect(view, &surface) && GetWindowRect(peer, &bounds) && !EqualRect(&surface, &bounds)) {
                if (SetTimer(bar, settlePeer, 460, nullptr)) {
                    deferredPeer = peer;
                    deferredView = view;
                }
                return;
            }
        }
        const auto kind = Candidate(peer);
        if (frame ? kind != Family::OwnedClose : islandPeer() ? kind != family :
            (kind != Family::Views && kind != Family::ClientRow && kind != Family::FixedViews &&
             kind != Family::WebPair))
            return;
        RECT bounds{};
        if (FAILED(DwmGetWindowAttribute(peer, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            IsRectEmpty(&bounds))
            return;
        if (peerThread == GetCurrentThreadId()) {
            presentation::Publish(peer, false, controller);
            return;
        }
        // Keep the public DWM route thread-affine. Only notify the existing
        // controller after checking the other dispatcher's actual activation.
        DWORD cloak{};
        if (FAILED(DwmGetWindowAttribute(peer, DWMWA_CLOAKED, &cloak, sizeof(cloak))) || cloak ||
            !activePeer(peer) || GetPropW(peer, presentation::sentKey) || GetPropW(peer, OwnerProperty) ||
            GetPropW(peer, RequestProperty) || GetPropW(peer, OwnerLeaseProperty) ||
            GetPropW(controller, presentation::readyKey) != controller || !presentation::Message() ||
            !SetPropW(peer, presentation::sentKey, controller))
            return;
        if (!presentation::Notify(controller, peer) && GetPropW(peer, presentation::sentKey) == controller)
            RemovePropW(peer, presentation::sentKey);
    }
    Row row{};
    RECT buttons[3]{}, previous{};
    int press{-1}, width{};
    RECT pressFrame{}, pressClient{};
    mutable InitialZoomMenu zoomState;
    SystemZoomMenu zoomLoop;
    bool beginPress(int index) {
        if (!GetWindowRect(root, &pressFrame) || !GetClientRect(root, &pressClient))
            return false;
        press = index;
        showFeedback(index);
        return true;
    }
    // Positive values show the hot command, negative values the held one.
    int feedback{};
    bool trackingLeave{};
    UINT32 pointerId{};
    bool busy{}, queued{}, stopped{}, sizing{}, hidden{};
    static constexpr UINT_PTR settle = 1;
    static UINT Refresh() {
        static const auto msg = RegisterWindowMessageW(L"WindowChanger.Measured.Refresh.v1");
        return msg;
    }
    bool dpiPending{};
    bool valid() const {
        return !stopped && !hidden && !awaiting && !dpiPending && !busy && IsWindow(root) && IsWindow(owner) && IsWindowEnabled(root) &&
               IsWindowVisible(root) && !IsIconic(root) && bar && IsWindowVisible(bar) &&
               GetPropW(root, OwnerProperty) == owner && GetPropW(root, InlineControlProperty) == bar;
    }
    void cancel() {
        pointerId = 0;
        press = -1;
        showFeedback(-1);
        if (bar && GetCapture() == bar)
            ReleaseCapture();
    }
    static bool contact(UINT msg) {
        return msg == WM_POINTERDOWN || msg == WM_POINTERUPDATE || msg == WM_POINTERUP;
    }
    // Pointer positions are already in screen coordinates. A shifted tab
    // can overlap the old minimize glyph and still owns that portion.
    bool retiredContact(LPARAM l) const {
        const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (dpiPending) {
            RECT old{};
            return PtInRect(&previous, p) || PtInRect(&reserved, p) || PtInRect(&moved, p) ||
                   (bar && GetWindowRect(bar, &old) && PtInRect(&old, p));
        }
        return !row.skinCount && !(row.advance && PtInRect(&moved, p)) &&
               (PtInRect(&previous, p) || (row.advance && PtInRect(&reserved, p)));
    }
    bool interruptsPress(UINT msg, WPARAM w, LPARAM l) const {
        if (msg == WM_WINDOWPOSCHANGED || msg == WM_SIZE) {
            if (msg == WM_WINDOWPOSCHANGED && l &&
                (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW))
                return true;
            // Activation can reassert the current size and position.
            RECT frame{}, client{};
            return press < 0 || IsIconic(root) || !GetWindowRect(root, &frame) || !EqualRect(&frame, &pressFrame) ||
                   !GetClientRect(root, &client) || !EqualRect(&client, &pressClient);
        }
        return msg == WM_CANCELMODE || (msg == WM_ENABLE && !w) || (msg == WM_SHOWWINDOW && !w) || msg == WM_DPICHANGED ||
               msg == WM_ENTERSIZEMOVE || msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE ||
               TitleDisplayChanged(msg) || (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
               (msg == WM_ACTIVATEAPP && !w) ||
               (msg == WM_SETTINGCHANGE && (w == SPI_SETNONCLIENTMETRICS || w == SPI_SETHIGHCONTRAST));
    }
    static constexpr LPCWSTR pictureKey = L"WindowChanger.PictureButton.Owner.v1";
    bool retiredPictures{};
    bool retirePictures() {
        retiredPictures = true;
        for (auto child : row.pictures) {
            if (!IsWindow(child) || GetParent(child) != root || GetPropW(child, pictureKey) ||
                !IsWindowEnabled(child) || !IsWindowVisible(child) || !SetPropW(child, pictureKey, bar))
                return false;
            EnableWindow(child, FALSE);
            if (stopped || GetPropW(child, pictureKey) != bar)
                return false;
            ShowWindow(child, SW_HIDE);
            if (stopped || IsWindowEnabled(child) || IsWindowVisible(child))
                return false;
        }
        return true;
    }
    bool picturesIntact() const {
        RECT f{};
        if (!GetWindowRect(root, &f) || f.right - f.left != row.measuredWidth ||
            int(GetDpiForWindow(root)) != row.dpi || GetParent(row.sidebar) != root || !IsWindowVisible(row.sidebar))
            return false;
        for (int i = 0; i < 2; ++i) {
            auto child = row.pictures[i];
            RECT r{};
            if (GetPropW(child, pictureKey) != bar || GetParent(child) != root || IsWindowVisible(child) ||
                IsWindowEnabled(child) || !GetWindowRect(child, &r))
                return false;
            OffsetRect(&r, -f.left, -f.top);
            if (!EqualRect(&r, &row.pictureCells[i]))
                return false;
        }
        return true;
    }
    void stop(bool destroying = false) {
        if (stopped)
            return;
        stopped = true;
        bridgeWatch.reset();
        cancelPeer();
        viewsAccess.reset();
        cancel();
        RemoveWindowSubclass(root, Frame, Id);
        if (titleChild) {
            RemoveWindowSubclass(titleChild, Frame, Id);
            titleChild = nullptr;
        }
        if (bridgeButtons) {
            BridgeRenderer(root, bridgeButtons, false);
            bridgeButtons = nullptr;
        }
        releaseModal();
        restoreSite(destroying);
        watch.Stop();
        if (process)
            CloseHandle(process);
        if (awaiting && GetPropW(root, OwnerProperty) == owner && IsOriginalTitlePending(root))
            RemovePropW(root, chrome::OriginalTitleProperty);
        if (GetPropW(root, OwnerProperty) == owner)
            for (auto p : {OwnerProperty, AdapterProperty, InlineProperty, InlineControlProperty, AttachTimingProperty})
                RemovePropW(root, p);
        if (retiredPictures) {
            for (auto child : row.pictures) {
                if (child && GetPropW(child, pictureKey) == bar) {
                    RemovePropW(child, pictureKey);
                    if (!destroying && GetParent(child) == root) {
                        EnableWindow(child, TRUE);
                        if (GetParent(child) == root)
                            ShowWindow(child, SW_SHOWNA);
                    }
                }
            }
            retiredPictures = false;
        }
        releaseStrip();
        for (auto h : {bar, mask}) {
            DWORD_PTR data{};
            if (h && GetWindowSubclass(h, Part, Id, &data) && data == DWORD_PTR(this)) {
                RemoveWindowSubclass(h, Part, Id);
                DestroyWindow(h);
            }
        }
        alive.reset();
    }
    bool skinGap(POINT p) const {
        // The left inset can overlap the original first command. Its frame
        // edge still belongs to the host and may be a resize handle.
        return row.skinCount && p.x >= 0 && p.x < buttons[0].left && p.y >= row.slot.top &&
               p.y < row.slot.top + row.slot.cell;
    }
    int index(POINT p) const {
        for (int i = 0; i < 3; ++i)
            if (PtInRect(&buttons[i], p))
                return i;
        return -1;
    }
    UINT allowedCommand(int i) const {
        if (i < 0 || i >= Row::lampCount(family) || row.skinCount || (family == Family::FixedViews && i != 0) ||
            (i == 2 && (row.fixedIsland || family == Family::FixedPages || family == Family::PicturePages)))
            return 0;
        DWORD style = GetWindowLongW(root, GWL_STYLE);
        if ((i == 1 && !(style & WS_MINIMIZEBOX)) || (i == 2 && !(style & WS_MAXIMIZEBOX)))
            return 0;
        UINT cmd = i == 0 ? SC_CLOSE : i == 1 ? SC_MINIMIZE : IsZoomed(root) ? SC_RESTORE : SC_MAXIMIZE;
        HMENU menu = (style & WS_SYSMENU) ? GetSystemMenu(root, FALSE) : nullptr;
        UINT status = menu ? GetMenuState(menu, cmd, MF_BYCOMMAND) : UINT(-1);
        // A custom Ribbon may leave the system menu in its pre-zoom state
        // until WM_INITMENU. The measured maximize/restore control is live.
        const bool ribbonRestore =
            (family == Family::Ribbon || family == Family::ComposedFrame || family == Family::SystemIsland ||
             family == Family::SingleBridge || family == Family::WebCaption) &&
            cmd == SC_RESTORE && IsZoomed(root);
        if (i == 2 && menu && !ribbonRestore)
            return zoomState.Enabled(root, cmd, true) ? cmd : 0;
        return !ribbonRestore && status != UINT(-1) && (status & (MF_GRAYED | MF_DISABLED)) ? 0 : cmd;
    }
    bool customPlacement() const {
        const DWORD style = GetWindowLongW(root, GWL_STYLE);
        if ((style & WS_CAPTION) != WS_CAPTION || family == Family::FixedPages || family == Family::PicturePages)
            return true;
        // A client-drawn title can retain WS_CAPTION for snap while handling
        // the entire frame itself. Such hosts may consume WM_SYSCOMMAND.
        RECT frame{}, client{};
        return (family == Family::Views || family == Family::ClientRow || family == Family::WebPair ||
                family == Family::WebCaption || family == Family::FlutterPanel) &&
               GetWindowRect(root, &frame) && GetScreenClientRect(root, client) &&
               !HasNativeCaption(style, GetWindowLongW(root, GWL_EXSTYLE), GetDpiForWindow(root),
                                 client.top - frame.top, false, false);
    }
    void command(int i) {
        const auto cmd = valid() && i >= 0 && i < 3 && !IsRectEmpty(&buttons[i]) ? allowedCommand(i) : 0;
        if (!cmd || stopped)
            return;
        if (cmd == SC_CLOSE)
            PostMessageW(root, WM_CLOSE, 0, 0);
        else if (customPlacement())
            ShowWindowAsync(root, cmd == SC_MINIMIZE ? SW_MINIMIZE : cmd == SC_RESTORE ? SW_RESTORE : SW_MAXIMIZE);
        else
            PostMessageW(root, WM_SYSCOMMAND, cmd, 0);
    }
    // Give the existing layered surface native button semantics. USER32
    // supplies MSAA/UIA. The DIB remains the only painter and the bar owns
    // physical input, including transparent gaps and pointer cancellation.
    HWND peers[3]{};
    static LRESULT CALLBACK Peer(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(h, Peer, id);
        if (msg == WM_NCHITTEST)
            return HTTRANSPARENT;
        if (msg == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (msg == WM_ERASEBKGND)
            return 1;
        if (msg == BM_CLICK) {
            if (IsWindowEnabled(h) && IsWindowVisible(h))
                SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), LPARAM(h));
            return 0;
        }
        return DefSubclassProc(h, msg, w, l);
    }
    // Only native commands use this mask. Skinned controls keep their
    // original state and input path. Never cache permission for dispatch.
    unsigned paintedMask{};
    bool paintedFocus{};
    unsigned commandMask() const {
        if (row.skinCount)
            return 7;
        if (!IsWindowEnabled(root))
            return 0;
        unsigned maskBits = 0;
        for (int i = 0; i < Row::lampCount(family); ++i)
            if (allowedCommand(i))
                maskBits |= 1u << i;
        return maskBits;
    }
    void syncPeers(bool layout = true) {
        if (!bar || stopped || row.skinCount)
            return;
        RECT bounds{};
        if (!GetClientRect(bar, &bounds))
            return;
        const int count = row.visibleLamps(family);
        for (int i = count; i < 3 && !stopped; ++i) {
            if (peers[i] && GetParent(peers[i]) == bar) {
                EnableWindow(peers[i], FALSE);
                ShowWindow(peers[i], SW_HIDE);
            }
        }
        for (int i = 0; i < count && !stopped; ++i) {
            RECT r{};
            if (!IntersectRect(&r, &bounds, &buttons[i]))
                continue;
            const UINT id = 1 + i;
            const UINT action = i == 0 ? SC_CLOSE : i == 1 ? SC_MINIMIZE : IsZoomed(root) ? SC_RESTORE : SC_MAXIMIZE;
            wchar_t label[96]{};
            if (auto menu = (GetWindowLongW(root, GWL_STYLE) & WS_SYSMENU) ? GetSystemMenu(root, FALSE) : nullptr)
                GetMenuStringW(menu, action, label, ARRAYSIZE(label), MF_BYCOMMAND);
            label[wcscspn(label, L"\t")] = 0;
            const auto name = *label ? label : i == 0 ? L"Close" : i == 1 ? L"Minimize" :
                              action == SC_RESTORE ? L"Restore" : L"Maximize";
            HWND &peer = peers[i];
            const bool create = !peer || GetParent(peer) != bar;
            if (create) {
                peer = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, L"BUTTON", name,
                                       WS_CHILD | BS_OWNERDRAW, 0, 0, 0, 0, bar, HMENU(UINT_PTR(id)),
                                       GetModuleHandleW(nullptr), nullptr);
                if (!peer)
                    continue;
                if (!SetWindowSubclass(peer, Peer, id, 0)) {
                    DestroyWindow(peer);
                    peer = nullptr;
                    continue;
                }
            } else {
                wchar_t current[96]{};
                GetWindowTextW(peer, current, ARRAYSIZE(current));
                if (wcscmp(name, current))
                    SetWindowTextW(peer, name);
            }
            EnableWindow(peer, (paintedMask >> i) & 1u);
            if (layout || create)
                SetWindowPos(peer, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOREDRAW);
        }
    }
    static LRESULT CALLBACK Part(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->shared_from_this();
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Part, Id);
            self->stop(!IsWindow(self->root));
            return DefSubclassProc(h, msg, w, l);
        }
        if (h == self->bar && msg == bridgeChanged && self->bridgeWatch) {
            if (!self->busy && !self->stopped && !self->sizing && !self->dpiPending &&
                !IsIconic(self->root) && !self->bridgeFits() && !self->stopped) {
                auto controller = static_cast<HWND>(GetPropW(self->owner, HostParentProperty));
                if (!controller) controller = self->owner;
                self->stop();
                if (GetPropW(controller, presentation::readyKey) == controller) {
                    presentation::Rearm(self->root);
                    presentation::Publish(self->root, false, controller);
                }
            }
            return 0;
        }
        if (h == self->bar && msg == WM_DRAWITEM)
            return TRUE;
        if (h == self->bar && msg == WM_COMMAND && l && HIWORD(w) == BN_CLICKED) {
            const int i = int(LOWORD(w)) - 1;
            if (i >= 0 && i < 3 && self->peers[i] == HWND(l) && GetParent(HWND(l)) == h &&
                IsWindowEnabled(HWND(l)))
                self->command(i);
            return 0;
        }
        if (h == self->bar && msg == WM_TIMER && w == settlePeer) {
            const auto peer = self->deferredPeer;
            const auto view = self->deferredView;
            self->cancelPeer();
            if (peer && view && !self->stopped && !self->busy && !self->hidden && !IsIconic(self->root))
                self->presentPeer(peer, view);
            return 0;
        }
        if (h == self->bar && msg == WM_TIMER && w == settle) {
            KillTimer(h, settle);
            if (self->queued && !self->stopped && !PostMessageW(self->root, Refresh(), 0, 0))
                self->queued = false;
            return 0;
        }
        if (msg == WM_MOUSEACTIVATE)
            return MA_NOACTIVATE;
        if (msg == WM_NCHITTEST && h == self->bar && self->row.spare) {
            // Spare lights do not take away the underlying drag surface.
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (ScreenToClient(h, &p) && self->index(p) >= Row::lampCount(self->family))
                return HTTRANSPARENT;
        }
        if (msg == WM_NCHITTEST)
            return h == self->strip || h == self->plate ||
                           (h == self->mask && (GET_Y_LPARAM(l) < self->previous.top ||
                                                PtInRect(&self->moved, POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)})))
                       ? HTTRANSPARENT
                       : HTCLIENT;
        if (h == self->strip || h == self->plate) {
            if (msg == WM_ERASEBKGND)
                return 1;
            if (msg == WM_PAINT && h == self->strip) {
                PAINTSTRUCT ps{};
                BeginPaint(h, &ps);
                EndPaint(h, &ps);
                return 0;
            }
            return DefSubclassProc(h, msg, w, l);
        }
        if (h == self->bar && msg == WM_CANCELMODE)
            self->cancel();
        if (h == self->bar && msg == WM_CAPTURECHANGED && !self->pointerId) {
            self->press = -1;
            self->showFeedback(-1);
        }
        if (h == self->bar && msg == WM_MOUSELEAVE) {
            self->trackingLeave = false;
            if (!self->pointerId)
                self->showFeedback(-1);
        }
        // USER32 captures a contact to its down target. Do not take mouse
        // capture, or let a promoted mouse up complete a pen/touch press.
        if (h == self->bar && !self->row.skinCount &&
            (contact(msg) || msg == WM_POINTERCAPTURECHANGED)) {
            const UINT32 id = GET_POINTERID_WPARAM(w);
            const auto hit = [&] {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                return self->valid() && self->bar == h && ScreenToClient(h, &p) ? self->index(p) : -1;
            };
            if (id && id == self->pointerId) {
                if (msg == WM_POINTERCAPTURECHANGED || IS_POINTER_CANCELED_WPARAM(w) || !self->valid()) {
                    self->cancel();
                } else if (msg == WM_POINTERUP) {
                    const int i = self->press;
                    const bool same = i >= 0 && hit() == i && IS_POINTER_PRIMARY_WPARAM(w);
                    self->cancel();
                    if (same)
                        self->command(i);
                } else {
                    self->showFeedback(hit());
                }
                return 0;
            }
            if (msg == WM_POINTERDOWN) {
                const int i = hit();
                if (i >= 0) {
                    if (id && self->press < 0 && self->allowedCommand(i) && IS_POINTER_PRIMARY_WPARAM(w) &&
                        IS_POINTER_FIRSTBUTTON_WPARAM(w) && !IS_POINTER_CANCELED_WPARAM(w)) {
                        SetForegroundWindow(self->root);
                        if (hit() == i && self->press < 0) {
                            self->pointerId = id;
                            if (!self->beginPress(i))
                                self->cancel();
                        }
                    }
                    return 0;
                }
            }
        }
        if (msg == WM_CLOSE)
            return 0;
        if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
            if (self->pointerId)
                return 0;
            if (!self->valid()) {
                if (self->press >= 0)
                    self->cancel();
                return 0;
            }
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            int i = h == self->bar ? self->index(p) : -1;
            if (msg == WM_MOUSEMOVE && h == self->bar && !self->row.skinCount) {
                if (!self->trackingLeave && i >= 0) {
                    TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, h, 0};
                    self->trackingLeave = TrackMouseEvent(&leave) != FALSE;
                }
                self->showFeedback(self->trackingLeave || self->press >= 0 ? i : -1);
            } else if (msg == WM_LBUTTONUP && self->press >= 0) {
                bool ok = i == self->press && GetCapture() == h;
                self->cancel();
                if (ok)
                    self->command(i);
            } else if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONUP) {
                if (i >= 0 && msg != WM_RBUTTONUP) {
                    if (self->allowedCommand(i)) {
                        SetForegroundWindow(self->root);
                        if (!self->valid() || self->bar != h || self->index(p) != i)
                            return 0;
                        SetCapture(h);
                        if (GetCapture() == h && !self->beginPress(i))
                            self->cancel();
                    }
                } else if (ClientToScreen(h, &p)) {
                    SendMessageW(self->root,
                                 msg == WM_RBUTTONUP       ? WM_NCRBUTTONUP
                                 : msg == WM_LBUTTONDBLCLK ? WM_NCLBUTTONDBLCLK
                                                           : WM_NCLBUTTONDOWN,
                                 HTCAPTION, MAKELPARAM(p.x, p.y));
                }
            }
            return 0;
        }
        return DefSubclassProc(h, msg, w, l);
    }
    HWND part(LPCWSTR label) {
        // Owned surfaces work for both redirected GDI and GPU no-redirection
        // frames. They have no taskbar entry, activation, topmost flag or loop.
        const DWORD pass = family == Family::SkinDots ? WS_EX_TRANSPARENT : 0;
        HWND h = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | pass, L"STATIC", label,
                                 WS_POPUP | SS_NOTIFY, 0, 0, 1, 1, root, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (h && !SetWindowSubclass(h, Part, Id, DWORD_PTR(this))) {
            DestroyWindow(h);
            return nullptr;
        }
        return h;
    }
    static DWORD mix(DWORD bg, DWORD ink, int alpha) {
        return 0xff000000 | light::Mix(bg, ink, alpha);
    }
    int lightHeight() const {
        return row.skinCount ? row.slot.cell : row.iconHeight ? row.iconHeight : row.slot.height();
    }
    void drawLights(Surface &lights, unsigned enabled) {
        const int extent = lights.w, height = lights.h;
        std::fill_n(buttons, 3, RECT{});
        // Zero alpha forwards empty space to the actual drag surface.
        const DWORD backdrop = row.iconHeight ? (0xff000000 | row.iconColor) : 0u;
        std::fill_n(lights.pixels, lights.w * lights.h, backdrop);
        const int cy = height / 2, cell = row.slot.cell;
        const bool focused = GetForegroundWindow() == root;
        if (row.skinCount)
            for (int yy = 0; yy < height; yy++)
                std::fill_n(lights.pixels + yy * extent, extent, row.skinRows[yy]);
        const int count = row.skinCount ? row.skinCount : row.visibleLamps(family);
        for (int i = 0; i < count; ++i) {
            const int cx = row.slot.center(i) + (row.skinCount ? row.slot.left : 0);
            buttons[i] = {cx - cell / 2, cy - cell / 2, cx + (cell + 1) / 2, cy + (cell + 1) / 2};
            if (row.slot.band) {
                buttons[i].top = 0;
                buttons[i].bottom = height;
            }
            const bool active = (enabled & (1u << i)) && abs(feedback) == i + 1;
            const light::Face face{unsigned(i), !!(enabled & (1u << i)), focused, active, active && feedback < 0};
            for (int yy = buttons[i].top; yy < buttons[i].bottom; ++yy)
                for (int x = buttons[i].left; x < buttons[i].right; ++x) {
                    if (yy < 0 || yy >= height || x < 0 || x >= extent)
                        continue;
                    const double d = std::hypot(x + .5 - cx, yy + .5 - cy);
                    const double radius = std::min(6. * row.dpi / 96, (cell - 1) * .5);
                    const int alpha = std::clamp(int((radius + .5 - d) * 255), 0, 255);
                    const DWORD base = row.skinCount ? row.skinRows[yy] : backdrop;
                    const DWORD ink = face.ink(x + .5 - cx, yy + .5 - cy, radius);
                    lights.pixels[yy * extent + x] =
                        base ? mix(base, ink, alpha) : (DWORD(alpha) << 24) | (mix(0, ink, alpha) & 0xffffff);
                }
        }
        if (row.skinCount)
            for (int y = 0; y < height; ++y)
                std::fill_n(lights.pixels + y * extent, std::min(extent, row.dip(4)), 0u);
    }
    // Repaint only this existing layered control, never the host or moved strip.
    void showFeedback(int hit, bool held = false) {
        const int next = hit < 0 || hit >= 3 || !(paintedMask & (1u << hit)) ? 0 :
                         held ? -(hit + 1) : press < 0 ? hit + 1 : press == hit ? -(hit + 1) : 0;
        if (feedback == next)
            return;
        const int previousFeedback = feedback;
        feedback = next;
        if (!valid())
            return;
        RECT rect{};
        if (!GetWindowRect(bar, &rect) || rect.right - rect.left != width ||
            rect.bottom - rect.top != lightHeight())
            return;
        Surface dots(width, rect.bottom - rect.top);
        if (dots.old) {
            drawLights(dots, paintedMask);
            if (dots.show(bar, {rect.left, rect.top}))
                return;
        }
        feedback = previousFeedback;
    }
    // Modal owners and system menus can change commands without resizing.
    // Reuse the measured row. A state-only change needs no frame capture,
    // thumbnail update, host layout or new timer.
    bool refreshCommands(bool relabel = false) {
        const auto enabled = commandMask();
        const bool focused = GetForegroundWindow() == root;
        if (enabled == paintedMask && focused == paintedFocus) {
            if (relabel) syncPeers(false);
            return true;
        }
        if (press >= 0 && (!(enabled & (1u << press)) || !focused))
            cancel();
        if (enabled != paintedMask || focused != paintedFocus) {
            feedback = 0;
            RECT r{};
            if (!GetWindowRect(bar, &r) || r.right - r.left != width ||
                r.bottom - r.top != lightHeight())
                return false;
            Surface lights(width, r.bottom - r.top);
            if (!lights.old)
                return false;
            drawLights(lights, enabled);
            if (!lights.show(bar, {r.left, r.top}))
                return false;
            paintedMask = enabled;
        }
        paintedFocus = focused;
        syncPeers(false);
        return true;
    }
    int stripShift{};
    bool placeStrip(bool paint, POINT origin, RECT frame, int offset) {
        if (!row.advance) {
            releaseStrip();
            return true;
        }
        if (!strip) {
            strip = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, L"STATIC",
                                    L"WindowChanger.LivePrefix", WS_POPUP, 0, 0, 1, 1, root, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
            if (!strip)
                return false;
            if (!SetWindowSubclass(strip, Part, Id, DWORD_PTR(this))) {
                DestroyWindow(strip);
                strip = nullptr;
                return false;
            }
            // Neither system corners nor an accent border belong inside
            // an existing client row. Older compositors ignore these hints.
            const DWORD square = 1, none = 0xfffffffe;
            DwmSetWindowAttribute(strip, 33, &square, sizeof(square));
            DwmSetWindowAttribute(strip, 34, &none, sizeof(none));
            if (!(plate = part(L"WindowChanger.LeadingFill")) || FAILED(DwmRegisterThumbnail(strip, root, &thumbnail)))
                return false;
            paint = true;
        }
        RECT crop = row.source;
        if (offset)
            OffsetRect(&crop, 0, offset);
        if (row.wholeStrip)
            crop.right = previous.left - origin.x;
        const int w = crop.right - crop.left, height = crop.bottom - crop.top;
        if (w < 1 || height < 1 || origin.x + crop.right + row.advance > previous.right)
            return false;
        reserved = {origin.x + crop.left, origin.y + crop.top, origin.x + crop.left + row.advance,
                    origin.y + crop.bottom};
        if (paint || offset != stripShift || w != moved.right - moved.left || height != moved.bottom - moved.top) {
            SIZE sourceSize{};
            if (FAILED(DwmQueryThumbnailSourceSize(thumbnail, &sourceSize)))
                return false;
            // DWM reports the size of the visible frame, but rcSource
            // includes the invisible resize margins in window coordinates.
            // Subtracting those margins duplicates the accent border.
            RECT visual{};
            if ((sourceSize.cx != frame.right - frame.left || sourceSize.cy != frame.bottom - frame.top) &&
                (FAILED(DwmGetWindowAttribute(root, DWMWA_EXTENDED_FRAME_BOUNDS, &visual, sizeof(visual))) ||
                 sourceSize.cx != visual.right - visual.left || sourceSize.cy != visual.bottom - visual.top))
                return false;
            OffsetRect(&crop, origin.x - frame.left, origin.y - frame.top);
            if (crop.left < 0 || crop.top < 0 || crop.right > frame.right - frame.left ||
                crop.bottom > frame.bottom - frame.top)
                return false;
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
            props.rcDestination = {0, 0, w, height};
            props.rcSource = crop;
            props.opacity = 255;
            props.fVisible = TRUE;
            Surface bg(row.advance, height);
            if (!bg.old || FAILED(DwmUpdateThumbnailProperties(thumbnail, &props)))
                return false;
            // Only the vacated prefix is opaque. Preserve the top-left
            // corner of the original rounded frame.
            std::fill_n(bg.pixels, bg.w * bg.h, 0xff000000 | row.g.color);
            if (!bg.show(plate, {reserved.left, reserved.top}))
                return false;
            stripShift = offset;
        }
        // An isolated icon crosses interactive content without shifting
        // or covering any part of that content.
        const int destination = family == Family::SingleBridge
                                    ? previous.left + (row.g.pitch - w) / 2 : reserved.right;
        moved = {destination, reserved.top, destination + w, reserved.bottom};
        constexpr UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER;
        // Keep the lights above the fill and the crop above the right
        // cover. The live surface never handles mouse input itself.
        return SetWindowPos(plate, bar, reserved.left, reserved.top, 0, 0, flags | SWP_NOSIZE) &&
               SetWindowPos(strip, plate, moved.left, moved.top, w, height, flags) &&
               SetWindowPos(mask, strip, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE);
    }
    bool place(bool paint) {
        if (stopped || !bar || !mask)
            return false;
        if (!IsWindowVisible(root) || IsIconic(root) || hidden) {
            if (strip)
                ShowWindow(strip, SW_HIDE);
            if (plate)
                ShowWindow(plate, SW_HIDE);
            ShowWindow(bar, SW_HIDE);
            ShowWindow(mask, SW_HIDE);
            return true;
        }
        RECT frame{}, bounds{}, rc{};
        POINT origin{};
        if (!GetWindowRect(root, &frame) || !ClientToScreen(root, &origin) || !GetClientRect(root, &rc))
            return false;
        if (FAILED(DwmGetWindowAttribute(root, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            IsRectEmpty(&bounds) || bounds.left < frame.left || bounds.right > frame.right ||
            abs(bounds.right - bounds.left - rc.right) > row.dip(24)) {
            if (family == Family::ComposedFrame)
                return false;
            bounds = frame;
        }
        if (!row.slot)
            return false;
        if (row.dpi != int(GetDpiForWindow(root))) {
            dpiPending = true;
            // Keep the last painted surfaces with the owner until its
            // new frame arrives, including inside the modal move loop.
            if (paint)
                return false;
        }
        if (row.skinCount) {
            const int span = row.slot.left + row.skinCount * row.slot.cell;
            POINT at{origin.x, origin.y + row.slot.top};
            if (paint || width != span) {
                Surface dots(span, row.slot.cell);
                if (!dots.old)
                    return false;
                drawLights(dots, 7);
                paintedFocus = GetForegroundWindow() == root;
                paintedMask = 7;
                if (!dots.show(bar, at))
                    return false;
                width = span;
            }
            return SetWindowPos(bar, nullptr, at.x, at.y, 0, 0,
                                SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOOWNERZORDER) !=
                   FALSE;
        }
        const int extent = row.slot.width() - (3 - row.visibleLamps(family)) * row.slot.cell;
        const int height = row.iconHeight ? row.iconHeight : row.slot.height();
        POINT at{origin.x + row.slot.left, origin.y + row.slot.top};
        int shift = 0;
        // The shared frame may relocate its client before the next bitmap
        // is available. Rebase the measured slot once, including the input
        // surface and any live title crop. Keep the buttons' original pitch.
        int cropShift = 0;
        if (family == Family::ComposedFrame) {
            FrameInsets current{};
            if (!current.read(frame, bounds, origin, rc.right, row.dpi))
                return false;
            const POINT change = current.delta(row.insets);
            at.x += change.x;
            cropShift = change.y;
            if (!row.iconHeight) {
                shift = change.y;
                at.y += shift;
            }
        }
        if (row.iconHeight && family != Family::PicturePages) {
            const int top = std::clamp(int(bounds.top - origin.y), 0, row.dip(16));
            at.y += top;
            shift = top - row.visualTop;
        }
        POINT cover{frame.right - row.left, origin.y + row.resize + shift};
        previous = {cover.x, cover.y, frame.right - row.right, origin.y + row.bottom + shift};
        if (extent < 1 || height < 1 || at.y < frame.top || at.y + height > frame.bottom ||
            previous.left < at.x + extent || previous.right > frame.right || previous.bottom > frame.bottom)
            return false;
        if (paint || width != extent) {
            Surface lights(extent, height), blank(row.left - row.right + row.maskExtra, row.bottom - row.resize + row.maskRise);
            if (!lights.old || !blank.old)
                return false;
            const DWORD bg = 0xff000000 | row.g.color;
            // Preserve the separator between the title and toolbar even
            // when it lies inside the title's final hit-test scanline.
            std::fill_n(blank.pixels, blank.w * blank.h, bg);
            if (family == Family::ComposedFrame && !IsZoomed(root)) {
                // Leave the outside of the rounded corner to the compositor.
                const int radius = std::min({row.dip(8) - row.maskBorder, blank.h, blank.w});
                for (int j = 0; j < radius; ++j) {
                    for (int i = 0; i < radius; ++i) {
                        // Subpixel coverage of the inner arc. Layered
                        // windows require premultiplied color channels.
                        int samples = 0;
                        for (int sy = 1; sy < 8; sy += 2)
                            for (int sx = 1; sx < 8; sx += 2) {
                                const int x = 8 * (radius - i) - sx, y = 8 * (radius - j) - sy;
                                samples += x * x + y * y <= 64 * radius * radius;
                            }
                        auto channel = [&](DWORD c) { return ((c & 255) * samples + 8) / 16; };
                        blank.pixels[j * blank.w + blank.w - 1 - i] =
                            (channel(255) << 24) | (channel(bg >> 16) << 16) | (channel(bg >> 8) << 8) | channel(bg);
                    }
                }
            }
            if (family == Family::PageCaption) {
                // Native button hit cells include the frame and rounded
                // corners. The root retires that entire input region. Only
                // paint the interior around each verified command mark.
                std::fill_n(blank.pixels, blank.w * blank.h, 0u);
                for (const auto &mark : {row.g.minimize, row.g.zoom, row.g.close}) {
                    const int x = int(frame.left - cover.x) + mark.x;
                    const int y = mark.y - row.resize;
                    // Role rectangles have centers but no glyph dimensions.
                    const int rx = mark.width ? (mark.width + 1) / 2 + row.dip(2) : row.g.pitch / 4;
                    const int ry = mark.height ? (mark.height + 1) / 2 + row.dip(2) : blank.h / 3;
                    if (rx < 1 || ry < 1 || x - rx < 0 || x + rx >= blank.w || y - ry < 0 || y + ry >= blank.h)
                        return false;
                    for (int yy = y - ry; yy <= y + ry; ++yy)
                        std::fill_n(blank.pixels + yy * blank.w + x - rx, 2 * rx + 1, bg);
                }
            }
            if (family == Family::FlutterPanel) {
                // Preserve the panel border and curved corner. Only the
                // sampled glyph needs an opaque patch. Alpha 1 catches
                // input on the rest of the original cell.
                const auto &mark = row.g.close;
                const int rx = (mark.width + 1) / 2 + row.dip(1);
                const int ry = (mark.height + 1) / 2 + row.dip(1);
                for (int yy = 0; yy < blank.h; ++yy)
                    for (int xx = 0; xx < blank.w; ++xx)
                        if (abs(xx - blank.w / 2) > rx || abs(yy - blank.h / 2) > ry)
                            blank.pixels[yy * blank.w + xx] = 0x01000000;
            }
            if (family == Family::FixedViews) {
                // Only replace the glyph. Keep the host's gradient and the
                // compositor's rounded corner outside this small patch.
                for (int j = 0; j < blank.h; ++j)
                    for (int x = 0; x < blank.w; ++x)
                        blank.pixels[j * blank.w + x] =
                            abs(x + row.measuredWidth - row.left - row.g.close.x) <= row.g.close.width / 2 + row.dip(2) &&
                            abs(j - row.y) <= row.g.close.height / 2 + row.dip(2) ? row.coverRows[j] : 0x01000000u;
            }
            if (family == Family::OwnedClose)
                for (int yy = 0; yy < blank.h; ++yy)
                    std::fill_n(blank.pixels + yy * blank.w, blank.w, row.coverRows[yy]);
            if (family == Family::Views && blank.h > row.g.close.height + 2)
                std::fill_n(blank.pixels + blank.w * (blank.h - 1), blank.w, 0x01000000u);
            if (family == Family::SingleBridge)
                std::fill_n(blank.pixels, blank.w * blank.h, 0u);
            const unsigned enabled = commandMask();
            drawLights(lights, enabled);
            if (!blank.show(mask, {cover.x, cover.y - row.maskRise}) || !lights.show(bar, at))
                return false;
            paintedMask = enabled;
            paintedFocus = GetForegroundWindow() == root;
            syncPeers();
            width = extent;
        }
        constexpr UINT flags = SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOOWNERZORDER;
        return SetWindowPos(mask, nullptr, cover.x, cover.y - row.maskRise, 0, 0, flags) &&
               SetWindowPos(bar, nullptr, at.x, at.y, 0, 0, flags) && placeStrip(paint, origin, frame, cropShift);
    }
    bool secondFrame{}, awaiting{}, awaitActivation{};
    bool update(bool allowSettle = false) {
        if (stopped)
            return false;
        if (retiredPictures) {
            if (Candidate(root) != family || !picturesIntact() || !place(true))
                return false;
            dpiPending = false;
            return true;
        }
        Row next{};
        HWND cover{};
        auto kind = Candidate(root, &cover);
        if ((family == Family::SystemIsland || family == Family::IconicIsland) && kind == Family::CoveredIsland)
            return waitForModal(cover);
        releaseModal();
        const bool restoring = PendingRestore(family);
        if (restoring && kind == family) {
            if (allowSettle || GetPropW(root, chrome::OriginalTitleProperty))
                return false;
            awaiting = true;
            return true;
        }
        // Revalidate both the compositor and the actual command row. Do
        // not commit the family until the first usable frame is available.
        const bool matches = restoring ? RestoredFamily(family, kind) && IsWindowEnabled(root) && !IsIconic(root)
                                       : kind == family;
        if (family == Family::WebCaption && titleChild != FindWindowExW(root, nullptr, L"WebViewCaptionButton", nullptr))
            return false;
        if (family == Family::SingleBridge &&
            (titleChild != FindWindowExW(root, nullptr, L"InputNonClientPointerSource", nullptr) ||
             bridgeButtons != FindWindowExW(root, nullptr, L"ReunionWindowingCaptionControls", nullptr)))
            return false;
        if (family == Family::ComposedFrame && (!titleChild || titleChild != VisibleFrameTitle(root)))
            return false;
        if (family == Family::FlutterPanel && titleChild != FindWindowExW(root, nullptr, L"FLUTTERVIEW", nullptr))
            return false;
        if (!matches || !next.read(root, kind, shiftedSite ? &row : nullptr) || stopped) {
            // On initial attach leave all input and paint with the host.
            // A local activation or restore consumes the pending request.
            if (!allowSettle && next.unpainted && !stopped && !GetPropW(root, chrome::OriginalTitleProperty)) {
                awaiting = true;
                return true;
            }
            // The first redirected bitmap after a resize can be blank or
            // have the old width. Permit one more compositor frame only on
            // an existing binding. Never retry a failed layout mutation.
            if (allowSettle && !secondFrame && !stopped && IsWindow(root) &&
                (restoring || family == Family::Views || family == Family::ClientRow || family == Family::OwnedClose ||
                 family == Family::WebPair || family == Family::FixedViews || family == Family::FlutterPanel ||
                 family == Family::DialogBand ||
                 family == Family::SingleBridge || family == Family::WebCaption || family == Family::SystemIsland ||
                 family == Family::ComposedFrame || family == Family::PageCaption) &&
                SetTimer(bar, settle, 460, nullptr)) {
                queued = secondFrame = true;
                return true;
            }
            // A cold compositor can stay completely blank for the entire
            // background restore. Do not poll or accept that frame. Give
            // the first real activation a single opportunity to measure it.
            if (restoring && awaiting && secondFrame && next.unpainted && !stopped && !awaitActivation &&
                GetForegroundWindow() != root && IsOriginalTitlePending(root)) {
                awaitActivation = true;
                return true;
            }
            if (!secondFrame || stopped || family != Family::Views || !next.reflowJoined(root, row) || stopped)
                return false;
        }
        if (restoring)
            family = kind;
        secondFrame = false;
        if (!arrangeSite(next) || stopped)
            return false;
        row = std::move(next);
        if (family == Family::Views)
            viewsAccess.layout();
        if (!place(true) || stopped)
            return false;
        dpiPending = false;
        if (family == Family::SingleBridge && (!BridgeRenderer(root, bridgeButtons, true) || stopped))
            return false;
        if (family == Family::PicturePages && !retirePictures())
            return false;
        if (awaiting) {
            if (GetPropW(root, OwnerProperty) != owner || !IsOriginalTitlePending(root) ||
                !SetPropW(root, InlineProperty, HANDLE(Id)) || !SetPropW(root, InlineControlProperty, bar))
                return false;
            RemovePropW(root, chrome::OriginalTitleProperty);
            awaiting = false;
        }
        return true;
    }
    void schedule() {
        // A GPU frame can still represent the previous size during WM_SIZE.
        // Coalesce that transition on our private bar. The timer kills itself
        // before the first sample and is never active on a stable window.
        if (!busy && !stopped && (!sizing || dpiPending) && !IsIconic(root))
            queued = SetTimer(bar, settle, 145, nullptr) != 0 || PostMessageW(root, Refresh(), 0, 0) != FALSE;
    }
    LRESULT metric(Metric m, LPARAM i) const {
        if (m == Metric::AdapterMode)
            return Id;
        if (i < 0 || i > 2 || (row.skinCount && i >= row.skinCount) || i >= row.visibleLamps(family))
            return 0;
        RECT r{};
        if (!GetWindowRect(bar, &r))
            return 0;
        auto &b = buttons[i];
        if (m == Metric::ButtonCenterX)
            return r.left + (b.left + b.right) / 2;
        if (m == Metric::ButtonCenterY)
            return r.top + (b.top + b.bottom) / 2;
        if (row.skinCount || i >= Row::lampCount(family))
            return 0;
        if ((family == Family::FixedPages || family == Family::PicturePages) &&
            (m == Metric::OriginalButtonCenterX || m == Metric::OriginalButtonCenterY)) {
            if (i == 2)
                return 0;
            const auto &mark = i == 0 ? row.g.close : row.g.minimize;
            return m == Metric::OriginalButtonCenterX ? previous.left + mark.x - row.g.left
                                                      : previous.top + mark.y - row.resize;
        }
        if ((family == Family::DialogBand || family == Family::FixedViews) && i != 0)
            return 0;
        if (family == Family::DialogBand && m == Metric::OriginalButtonCenterY)
            return previous.top + row.g.close.y - row.resize;
        if (m == Metric::OriginalButtonCenterX)
            return previous.right + row.right - row.measuredWidth +
                   (i == 0   ? row.g.close.x
                    : i == 1 ? row.g.minimize.x
                             : row.g.zoom.x);
        if (m == Metric::OriginalButtonCenterY)
            return previous.top + row.y - row.resize;
        return 0;
    }
    static LRESULT CALLBACK Frame(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto self = reinterpret_cast<Binding *>(data)->shared_from_this();
        // Only a published replacement owns the system title. A pending
        // first paint still needs the original commands. Views can expose
        // a second set of buttons through a private client subtree.
        if (msg == WM_GETOBJECT && (LONG(l) == LONG(OBJID_CLIENT) || LONG(l) == UiaRootObjectId) &&
            self->family == Family::Views && h == self->root && !self->stopped && !self->awaiting &&
            !self->busy && !self->hidden && !self->dpiPending && !self->row.skinCount && self->bar &&
            GetPropW(h, InlineControlProperty) == self->bar && GetPropW(h, OwnerProperty) == self->owner) {
            views_access::Marks marks{};
            for (int i = 0; i < 3; ++i)
                marks[i] = {LONG(self->metric(Metric::OriginalButtonCenterX, i)),
                            LONG(self->metric(Metric::OriginalButtonCenterY, i))};
            if (auto result = self->viewsAccess.reply(h, w, l, marks))
                return result;
        }
        if (msg == WM_GETOBJECT && LONG(l) == OBJID_TITLEBAR && !self->stopped && !self->awaiting &&
            self->bar && GetPropW(self->root, InlineControlProperty) == self->bar &&
            (h == self->root || h == self->titleChild) && !self->row.skinCount) {
            if (auto result = HiddenCaption::Reply(w, self->hiddenTitle))
                return result;
        }
        if (h == self->root && self->stripContact &&
            (msg == WM_CANCELMODE || msg == WM_DPICHANGED ||
             (msg == WM_POINTERCAPTURECHANGED && GET_POINTERID_WPARAM(w) == self->stripContact)))
            self->stripContact = 0;
        if ((self->family == Family::SingleBridge || self->family == Family::WebCaption) && !self->busy && !self->stopped) {
            if (msg == WM_NCHITTEST) {
                const auto role = DefSubclassProc(h, msg, w, l);
                return caption_input::IsButton(role) ? HTCAPTION : role;
            }
            if (self->titleChild == h && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK)) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                if (ClientToScreen(h, &p) && PtInRect(&self->previous, p))
                    return 0;
            }
        }
        if (contact(msg) && !self->stopped && !self->awaiting) {
            // The DWM thumbnail moves the visible tabs. Map the screen
            // position to the source row just as for client mouse input.
            if (h == self->root && !self->dpiPending && self->row.advance && self->family != Family::SingleBridge &&
                self->family != Family::WebCaption && self->family != Family::DialogBand) {
                const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                const UINT32 id = GET_POINTERID_WPARAM(w);
                const bool over = PtInRect(&self->moved, p);
                if (msg == WM_POINTERDOWN && over && IS_POINTER_PRIMARY_WPARAM(w))
                    self->stripContact = id;
                const bool tracking = id && self->stripContact == id;
                if (tracking && (msg == WM_POINTERUP || IS_POINTER_CANCELED_WPARAM(w)))
                    self->stripContact = 0;
                if (over || tracking)
                    return DefSubclassProc(h, msg, w, MAKELPARAM(p.x - self->row.advance, p.y));
            }
            if (self->retiredContact(l))
                return 0;
        }
        if (h == self->titleChild) {
            if (msg == WM_NCDESTROY) {
                RemoveWindowSubclass(h, Frame, Id);
                self->titleChild = nullptr;
                self->stop();
            } else if (!self->busy && !self->stopped) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                if (msg == WM_NCHITTEST && PtInRect(&self->previous, p))
                    return HTCAPTION;
                if (self->family == Family::FlutterPanel &&
                    (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK) &&
                    ClientToScreen(h, &p) && PtInRect(&self->previous, p))
                    return 0;
                LRESULT result{};
                if (!self->row.skinCount && caption_input::RetiredMessage(h, msg, w, l, result))
                    return result;
            }
            return DefSubclassProc(h, msg, w, l);
        }
        if (msg == WM_NCDESTROY) {
            self->stop(true);
            return DefSubclassProc(h, msg, w, l);
        }
        if (msg == QueryMessage())
            return self->busy ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage())
            return self->awaiting || self->dpiPending ? 0 : self->metric(Metric(w), l);
        if (msg == DetachMessage()) {
            if (HWND(w) != self->owner || !self->watch.Matches(l))
                return 0;
            if (self->busy)
                return TransitionBusy;
            self->stop();
            return Acknowledged;
        }
        if (self->watch.Take(msg, w, l)) {
            if (self->busy)
                self->watch.Defer();
            else
                self->stop();
            return 0;
        }
        // A window can move back to its original position or hide and
        // reappear without a change in its final button rectangles.
        // Release only our own capture, including during nested layout.
        if (h == self->root && (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_EXITMENULOOP))
            self->zoomLoop.Observe(h, msg, w, &self->zoomState);
        if ((self->press >= 0 || self->feedback) && self->interruptsPress(msg, w, l))
            self->cancel();
        // Invalidate before the framework handles the suggested rectangle.
        // It can dispatch nested input and resize messages synchronously.
        if (msg == WM_DPICHANGED) {
            self->dpiPending = true;
            self->trackingStrip = false;
        }
        if (msg == Refresh()) {
            if (!self->queued || self->busy || self->stopped)
                return 0;
            self->queued = false;
            const auto peer = self->activatedPeer;
            self->activatedPeer = nullptr;
            self->presentPeer(peer);
            if (!self->hidden && (!self->sizing || self->dpiPending) && IsWindowVisible(h) && !IsIconic(h)) {
                self->busy = true;
                if (!self->update(true))
                    self->stop();
                self->busy = false;
                self->watch.Resume();
            }
            return 0;
        }
        if (self->busy || self->stopped)
            return DefSubclassProc(h, msg, w, l);
        if (self->awaiting) {
            const bool restored = PendingRestore(self->family)
                                      ? (w == SIZE_RESTORED || w == SIZE_MAXIMIZED)
                                      : (w == SIZE_RESTORED && GetForegroundWindow() == h);
            const bool wake = (msg == WM_ACTIVATE && LOWORD(w) != WA_INACTIVE) ||
                              (!self->awaitActivation && ((msg == WM_SHOWWINDOW && w) || (msg == WM_SIZE && restored)));
            const auto result = DefSubclassProc(h, msg, w, l);
            if (wake && !self->queued && self->awaiting && !self->stopped)
                self->schedule();
            return result;
        }
        if (self->dpiPending && (msg == WM_NCHITTEST ||
                                 (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST))) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (msg != WM_NCHITTEST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL)
                ClientToScreen(h, &p);
            RECT oldBar{};
            const bool stale = PtInRect(&self->previous, p) || PtInRect(&self->reserved, p) ||
                               PtInRect(&self->moved, p) || (GetWindowRect(self->bar, &oldBar) && PtInRect(&oldBar, p));
            if (msg == WM_NCHITTEST) {
                const auto hit = DefSubclassProc(h, msg, w, l);
                return caption_input::IsButton(hit) || (stale && hit == HTCLIENT) ? HTCAPTION : hit;
            }
            if (stale)
                return msg == WM_LBUTTONUP && GetCapture() == h ? DefSubclassProc(h, msg, w, MAKELPARAM(-1, -1)) : 0;
            return DefSubclassProc(h, msg, w, l);
        }
        if (self->row.skinCount && msg == WM_NCHITTEST) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (ScreenToClient(h, &p) && self->skinGap(p)) {
                const auto hit = DefSubclassProc(h, msg, w, l);
                return hit == HTCLIENT ? HTCAPTION : hit;
            }
        }
        // The skin still owns all commands. Route the moved glyph back
        // into its original button, including the outer edge of the first dot.
        if (self->row.skinCount && (msg == WM_MOUSELEAVE || msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE))
            self->showFeedback(-1);
        if (self->row.skinCount &&
            (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK)) {
            auto &r = self->row;
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            const int hit = self->index({p.x, p.y - r.slot.top});
            if (hit >= 0 && msg == WM_MOUSEMOVE) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, h};
                TrackMouseEvent(&track);
            }
            self->showFeedback(hit, msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK ||
                               (msg == WM_MOUSEMOVE && (w & MK_LBUTTON)));
            if (self->skinGap(p)) {
                // A release over the empty margin must cancel the old press.
                // Let the framework drop its capture without clicking Close.
                if (msg == WM_LBUTTONUP || msg == WM_MOUSEMOVE)
                    return DefSubclassProc(h, msg, w, MAKELPARAM(-1, -1));
                return 0;
            }
            if (hit >= 0 && hit < r.skinCount)
                return DefSubclassProc(h, msg, w, MAKELPARAM(r.skinMarks[hit].x, r.skinMarks[hit].y));
        }
        if (msg == WM_NCHITTEST && self->shiftedSite) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            const auto &tab = self->row.tabBounds;
            if (ScreenToClient(h, &p) && p.x >= self->row.tabStart && p.x < self->row.tabInset && p.y >= tab.top &&
                p.y < tab.bottom)
                return HTCAPTION;
        }
        if (self->row.advance && self->family != Family::SingleBridge &&
                self->family != Family::WebCaption && self->family != Family::DialogBand) {
            const bool client =
                msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL;
            const bool nc = msg == WM_NCHITTEST || (msg >= WM_NCMOUSEMOVE && msg <= WM_NCXBUTTONDBLCLK);
            if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE)
                self->trackingStrip = false;
            if (client || nc || msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                if (client)
                    ClientToScreen(h, &pt);
                const bool moved = PtInRect(&self->moved, pt);
                if (msg == WM_LBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_RBUTTONDOWN)
                    self->trackingStrip = moved;
                const bool captured = self->trackingStrip && client && GetCapture() == h;
                if (msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP)
                    self->trackingStrip = false;
                if (moved || captured) {
                    const auto mapped = MAKELPARAM(GET_X_LPARAM(l) - self->row.advance, GET_Y_LPARAM(l));
                    if (msg == WM_NCHITTEST) {
                        auto role = DefSubclassProc(h, msg, w, mapped);
                        return role == HTLEFT || role == HTTOPLEFT ? HTCAPTION : role;
                    }
                    if (nc && w == HTCAPTION)
                        return DefSubclassProc(h, msg, w, l);
                    return DefSubclassProc(h, msg, w, mapped);
                } else if (PtInRect(&self->reserved, pt)) {
                    if (msg == WM_NCHITTEST) {
                        auto role = DefSubclassProc(h, msg, w, l);
                        return role == HTTOP || role == HTTOPLEFT || role == HTLEFT ? role : HTCAPTION;
                    }
                    if (client)
                        return 0;
                }
            }
        }
        if (msg == WM_NCHITTEST) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (PtInRect(&self->previous, p))
                return HTCAPTION;
        }
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK) {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (ClientToScreen(h, &p) && PtInRect(&self->previous, p))
                return 0;
        }
        {
            LRESULT result{};
            if (!self->row.skinCount && caption_input::RetiredMessage(h, msg, w, l, result))
                return result;
        }
        if (msg == WM_ACTIVATE && h == self->root &&
            (self->family == Family::Views || self->family == Family::ClientRow ||
             self->family == Family::FixedViews || self->family == Family::WebPair ||
             PendingRestore(self->family) || self->islandPeer())) {
            auto next = LOWORD(w) == WA_INACTIVE ? reinterpret_cast<HWND>(l) : nullptr;
            // Independent input queues can receive WM_ACTIVATE with no
            // counterpart HWND. Snapshot only the foreground at transition,
            // never a later unrelated window during the deferred refresh.
            if (LOWORD(w) == WA_INACTIVE && !next && self->islandPeer()) {
                auto foreground = GetForegroundWindow();
                if (foreground && GetWindowThreadProcessId(foreground, nullptr) != GetCurrentThreadId())
                    next = foreground;
            }
            self->rememberPeer(next);
        }
        if (msg == WM_ENTERSIZEMOVE)
            self->sizing = true;
        if (msg == WM_EXITSIZEMOVE)
            self->sizing = false;
        if (msg == WM_SHOWWINDOW)
            self->hidden = !w;
        auto result = DefSubclassProc(h, msg, w, l);
        if (self->stopped)
            return result;
        if ((!self->row.skinCount || msg == WM_ACTIVATE) && !self->dpiPending && self->bar &&
            (msg == WM_ACTIVATE || msg == WM_ENABLE || msg == WM_INITMENUPOPUP || msg == WM_UNINITMENUPOPUP ||
             msg == WM_EXITMENULOOP || (msg == WM_STYLECHANGED && int(w) == GWL_STYLE) ||
             (msg == WM_SIZE && (w == SIZE_MAXIMIZED || w == SIZE_RESTORED)))) {
            self->busy = true;
            const bool ok = self->refreshCommands(msg == WM_SIZE);
            self->busy = false;
            self->watch.Resume();
            if (self->stopped)
                return result;
            if (!ok)
                self->schedule();
        }
        if (msg == WM_WINDOWPOSCHANGED || msg == WM_SHOWWINDOW || msg == WM_SIZE) {
            if (msg == WM_WINDOWPOSCHANGED && l) {
                const auto flags = reinterpret_cast<WINDOWPOS *>(l)->flags;
                if (flags & SWP_HIDEWINDOW)
                    self->hidden = true;
                if (flags & SWP_SHOWWINDOW)
                    self->hidden = false;
            }
            self->busy = true;
            bool ok = self->place(false);
            self->busy = false;
            self->watch.Resume();
            // A shared host can handle WM_WINDOWPOSCHANGED without passing
            // WM_SIZE on to the subclass. Coalesce the final raster check.
            const bool resized = self->family == Family::ComposedFrame && msg == WM_WINDOWPOSCHANGED && l &&
                                 !(reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_NOSIZE);
            if (!ok || ((resized || self->dpiPending) && !self->queued))
                self->schedule();
        }
        if ((msg == WM_PARENTNOTIFY && LOWORD(w) == WM_CREATE && self->family == Family::SystemIsland &&
             !self->queued) ||
            (msg == WM_SETTEXT && !self->queued &&
             (self->family == Family::Views || self->family == Family::ComposedFrame ||
              self->family == Family::PageCaption) && !self->row.wholeStrip) ||
            msg == WM_THEMECHANGED || TitleDisplayChanged(msg) ||
            msg == WM_DPICHANGED || msg == WM_SYSCOLORCHANGE || msg == WM_EXITSIZEMOVE ||
            (msg == WM_SIZE && w != SIZE_MINIMIZED) || (msg == WM_SHOWWINDOW && w) ||
            (msg == WM_STYLECHANGED && int(w) == GWL_STYLE) || msg == WM_ACTIVATE)
            self->schedule();
        return result;
    }
    bool start(HWND h, HWND host, Family type) {
        root = h;
        owner = host;
        if (GetWindowLongW(h, GWL_STYLE) & WS_SYSMENU)
            zoomState.Capture(h);
        family = type == Family::CoveredIsland ? Family::SystemIsland : type;
        if (type == Family::FlutterPanel) {
            titleChild = FindWindowExW(h, nullptr, L"FLUTTERVIEW", nullptr);
            if (!titleChild || GetWindowThreadProcessId(titleChild, nullptr) != GetCurrentThreadId())
                return false;
        }
        if (type == Family::WebCaption) {
            titleChild = FindWindowExW(h, nullptr, L"WebViewCaptionButton", nullptr);
            if (!titleChild || GetWindowThreadProcessId(titleChild, nullptr) != GetCurrentThreadId())
                return false;
        }
        if (type == Family::SingleBridge) {
            titleChild = FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
            bridgeButtons = FindWindowExW(h, nullptr, L"ReunionWindowingCaptionControls", nullptr);
            if (!titleChild || !bridgeButtons || GetWindowThreadProcessId(titleChild, nullptr) != GetCurrentThreadId())
                return false;
        }
        if (type == Family::ComposedFrame) {
            titleChild = VisibleFrameTitle(h);
            if (!titleChild || GetWindowThreadProcessId(titleChild, nullptr) != GetCurrentThreadId())
                return false;
        }
        busy = true;
        DWORD pid{};
        GetWindowThreadProcessId(host, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process || !Refresh() || !watch.Start(h, process, host, false) ||
            !SetWindowSubclass(h, Frame, Id, DWORD_PTR(this)) ||
            (titleChild && !SetWindowSubclass(titleChild, Frame, Id, DWORD_PTR(this))) ||
            !(bar = part(L"WindowChanger.TitleRow")) || !(mask = part(L"WindowChanger.CommandCover")) || !update() ||
            (type == Family::SingleBridge && (!(bridgeWatch = WatchBridge(h, bar, bridgeChanged)) || !bridgeFits())) ||
            stopped || watch.ReleaseRequested() || GetPropW(h, RequestProperty) != host || GetPropW(h, OwnerProperty) ||
            !SetPropW(h, OwnerProperty, host) || !SetPropW(h, AdapterProperty, HANDLE(Id)) ||
            (awaiting ? !SetPropW(h, chrome::OriginalTitleProperty, HANDLE(2))
                      : (!SetPropW(h, InlineProperty, HANDLE(Id)) || !SetPropW(h, InlineControlProperty, bar))) ||
            !SetPropW(h, AttachTimingProperty, HANDLE(2))) {
            stop();
            return false;
        }
        alive = shared_from_this();
        busy = false;
        if (awaiting && !modalSite && (PendingRestore(family) || GetForegroundWindow() == h))
            schedule();
        watch.Resume();
        return true;
    }
};
inline bool Attach(HWND h, HWND owner) noexcept {
    auto kind = Candidate(h);
    if (kind == Family::None || GetPropW(h, RequestProperty) != owner || GetPropW(h, OwnerProperty) ||
        GetPropW(h, InlineProperty) || GetPropW(h, OwnerLeaseProperty))
        return false;
    try {
        auto binding = std::make_shared<Binding>();
        if (binding->start(h, owner, kind))
            return true;
        if (kind == Family::SingleBridge && GetPropW(h, RequestProperty) == owner) {
            auto controller = static_cast<HWND>(GetPropW(owner, HostParentProperty));
            AwaitBridgeSpace(h, controller ? controller : owner);
        }
        return false;
    } catch (...) {
        return false;
    }
}
} // namespace styler::measured
