#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <array>
#include <cstdlib>

namespace styler::measured {
inline int Distance(DWORD a, DWORD b) noexcept {
    return std::max({abs(int(GetRValue(a)) - GetRValue(b)), abs(int(GetGValue(a)) - GetGValue(b)),
                     abs(int(GetBValue(a)) - GetBValue(b))});
}
struct Ink {
    int x{}, y{}, width{}, height{};
};
struct Geometry {
    Ink minimize{}, zoom{}, close{};
    int pitch{}, left{}, right{}, top{}, bottom{};
    DWORD color{};
    bool vacant{};
};
// Compare physical client origins with the visible frame in the same DPI
// context. A maximize/restore can move both edges without a DPI change.
struct FrameInsets {
    int left{}, top{};
    bool read(RECT frame, RECT bounds, POINT origin, int clientWidth, int dpi) {
        const int x = bounds.left - origin.x, y = bounds.top - origin.y;
        if (dpi <= 0 || clientWidth <= 0 || IsRectEmpty(&bounds) ||
            bounds.left < frame.left || bounds.top < frame.top || bounds.right > frame.right ||
            bounds.bottom > frame.bottom || origin.y < frame.top || origin.y >= bounds.bottom ||
            origin.x < frame.left || int64_t(origin.x) + clientWidth > frame.right ||
            origin.x - bounds.left > bounds.left - frame.left + 1 ||
            int64_t(bounds.right) - origin.x - clientWidth > frame.right - bounds.right + 1)
            return false;
        left = x;
        top = std::max(0, y);
        return true;
    }
    POINT delta(FrameInsets measured) const { return {left - measured.left, top - measured.top}; }
};
struct Slot {
    int left{}, top{}, cell{}, trim{}, band{};
    int height() const {
        return band ? band : cell;
    }
    // The outer margins may be transparent. Trim only those margins
    // before reducing the center spacing in a bounded system icon cell.
    int center(int i) const {
        return cell / 2 + i * cell - trim;
    }
    int width() const {
        return 3 * cell - 2 * trim;
    }
    explicit operator bool() const {
        return cell > 0;
    }
};
// Top-down BGRX, in the host's own DPI context. No window names, application
// text, or fixed screen coordinates. Search for three evenly spaced marks.
// The caller must also check the framework, command roles and hit-test row.
struct Scan {
    const DWORD *pixels;
    int width, height, dpi;
    int dip(int n) const {
        return MulDiv(n, dpi, 96);
    }
    // A WebView host may split the caption between an independent button
    // strip and transparent drag rectangles cut around a search field.
    // Never shift browser content, only the isolated noninteractive label.
    RECT webPrefix(int inset, int boundary, int shift, DWORD bg) const {
        if (!pixels || dpi < 72 || dpi > 576 || height <= 2 * dip(7) ||
            inset < 0 || boundary > width - inset || boundary < shift + dip(64))
            return {};
        const int mid = height / 2;
        const int cut = seam(inset, mid, height - dip(4), boundary, shift, [](int, int) { return true; });
        if (cut < dip(64))
            return {};
        int l = cut, r = 0, top = height, bottom = 0, text = 0;
        for (int x = dip(4); x < cut + shift; ++x)
            for (int j = dip(5); j < height - dip(5); ++j) {
                if (Distance(at(inset + x, j), bg) <= 3)
                    continue;
                if (x >= cut || j < dip(7) || j >= height - dip(7))
                    return {};
                if (r && x - r >= dip(5)) {
                    ++text;
                    continue;
                }
                l = std::min(l, x);
                r = x + 1;
                top = std::min(top, j);
                bottom = std::max(bottom, j + 1);
            }
        if (l < dip(8) || l > dip(28) || r - l < dip(14) || r - l > dip(34) ||
            abs(r - l - (bottom - top)) > dip(3) || abs(top + bottom - 2 * mid) > dip(4) || text < dip(10))
            return {};
        return {dip(4), dip(5), cut, height - dip(5)};
    }
    // Preserve the resize strip and an explicit gap before the first
    // interactive region. Reduce pitch only, never the lamp diameter.
    Slot bridgeSlot(int margin, int available, int y, int edge = 0) const {
        const int start = std::max(margin, dip(4));
        const int pitch = std::min(dip(20), (available - start - dip(2)) / 3);
        if (pitch < 14 * dpi / 96 || y < pitch / 2)
            return {};
        const int left = std::max(start, std::min(dip(8) + edge, available - 3 * pitch - dip(2)));
        return {left, y - pitch / 2, pitch};
    }
    int inkHalf() const {
        return (dip(12) + 1) / 2 + 1;
    }
    Slot fit(int left, int top, int available) const {
        for (int cell = dip(20); cell >= dip(10); --cell) {
            const int trim = std::max(0, (3 * cell - available + 1) / 2);
            if (!trim || cell / 2 - trim >= inkHalf())
                return {left, top, cell, trim};
        }
        return {};
    }
    DWORD at(int x, int y) const {
        // Sample only the captured surface, including on narrow windows.
        if (x < 0 || x >= width || y < 0 || y >= height)
            return 0;
        return pixels[y * width + x] & 0xffffff;
    }

    // Match only the legacy font dots. A new PNG lamp is 12 DIP across
    // and must not be drawn twice. Reject extra marks, menu art and text.
    int skinDots(std::array<Ink, 3> &marks) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 0)
            return 0;
        constexpr DWORD palette[]{0xff5f57, 0xffbd2e, 0x28c840};
        int n = 0;
        for (int i = 0; i < 3; i++) {
            int l = width, t = height, r = -1, b = -1, count = 0;
            for (int y = 0; y < height; y++)
                for (int x = 0; x < std::min(width, dip(72)); x++)
                    if (Distance(at(x, y), palette[i]) <= 6) {
                        ++count;
                        l = std::min(l, x);
                        t = std::min(t, y);
                        r = std::max(r, x);
                        b = std::max(b, y);
                    }
            if (!count && i == 2)
                break;
            if (count < 4 || r - l < 1 || b - t < 1 || r - l >= dip(7) || b - t >= dip(7) ||
                abs(r - l - b + t) > dip(3))
                return 0;
            marks[i] = {(l + r + 1) / 2, (t + b + 1) / 2, r - l + 1, b - t + 1};
            auto m = marks[i];
            // All old ink must be hidden by its corresponding new cell.
            const int start = dip(8) + i * dip(20);
            if (m.y < dip(10) || m.y + dip(10) > height || l < start - (i ? 0 : dip(4)) ||
                r >= start + dip(20) || (i && (abs(m.y - marks[0].y) > dip(1) ||
                    l <= marks[i - 1].x + marks[i - 1].width / 2 ||
                    abs(m.width - marks[0].width) > dip(1) || abs(m.height - marks[0].height) > dip(1))) ||
                (i == 2 && abs(m.x - 2 * marks[1].x + marks[0].x) > dip(2)))
                return 0;
            ++n;
        }
        if (width < dip(8 + 20 * n))
            return 0;
        // Preserve vertical gradients. There must be no unrelated ink
        // anywhere inside the new footprints or between the old ones.
        for (int y = marks[0].y - dip(9); y <= marks[0].y + dip(9); ++y) {
            auto base = at(dip(3), y);
            for (int x = dip(4); x < dip(8 + 20 * n); ++x) {
                bool old = false;
                for (int i = 0; i < n; i++)
                    old |= abs(x - marks[i].x) <= dip(4) && abs(y - marks[i].y) <= dip(4);
                if (!old && Distance(at(x, y), base) > 10)
                    return 0;
            }
        }
        return n;
    }

    // Prefer the original baseline. On a tall caption a blank area above
    // an icon may be available. Do not cross a resize edge or a command.
    template <class IsDrag> Slot leading(int inset, int baseline, IsDrag drag, int lamps = 3,
                                         int edge = 0, bool canReflow = false, bool tallRow = false) const {
        if (lamps < 1 || lamps > 3 || !pixels || dpi < 72 || dpi > 576 || inset < 0 || inset >= width ||
            baseline < 0 || baseline >= height)
            return {};
        // Keep the normal leading inset on wide rows. When space is
        // tight, give up only the transparent pixels on either side.
        // A movable menu can make room for the normal pitch. Never
        // squeeze its lamps into a smaller gap before trying that layout.
        // A tall split pane can have a logo just below a thin drag band.
        // Trim only vertical padding, never the glyph or horizontal pitch.
        const bool aboveLogo = canReflow && tallRow;
        for (int pass = 0; pass < (canReflow ? (aboveLogo ? 2 : 1) : 3); ++pass) {
            if (lamps == 1 && pass == 1)
                continue;
            const int cell = dip(pass == 2 ? 16 : 20);
            const int h = aboveLogo && pass == 1 ? std::max(dip(16), 2 * inkHalf()) : cell;
            const int trim = !aboveLogo && pass == 1 ? std::max(0, cell / 2 - inkHalf()) : 0;
            const int left = edge + (pass == 0 || aboveLogo ? dip(8) : dip(6));
            const int last = left + lamps * cell - 2 * trim;
            if (left < 0 || last > width - inset)
                continue;
            for (int cy = baseline; cy >= h / 2; --cy) {
                const int top = cy - h / 2;
                if (top + h > height)
                    continue;
                // A rounded corner may clip transparent padding above the
                // logo. Check the full ink bounds and keep all drag probes.
                const int pad = lamps == 2 && aboveLogo && pass == 1 ? std::max(0, cell / 2 - inkHalf()) : 0;
                const DWORD local = at(inset + left + pad, top);
                bool clear = true;
                for (int yy = top; yy < top + h && clear; ++yy)
                    for (int x = left + pad; x < last; ++x)
                        if (Distance(at(inset + x, yy), local) > 10) {
                            clear = false;
                            break;
                        }
                if (!clear)
                    continue;
                for (int yy : {cy, top, top + h - 1}) {
                    if (!drag(left, yy) || !drag(last - 1, yy)) {
                        clear = false;
                        break;
                    }
                    for (int x = left + 1; x < last - 1; x += std::max(1, dip(2)))
                        if (!drag(x, yy)) {
                            clear = false;
                            break;
                        }
                    if (!clear)
                        break;
                }
                if (clear)
                    return {left, top, cell, trim, h == cell ? 0 : h};
            }
        }
        return {};
    }
    // An absent command can have a disabled lamp only in unused space.
    // Reuse the measured slot and captured row without moving the active
    // buttons or reducing their pitch to fit decorative controls.
    template <class Free> bool spareCells(const Slot &slot, int count, int inset, Free freeCell) const {
        if (!pixels || !slot || count < 1 || count > 2 || slot.trim || slot.cell != dip(20) ||
            slot.left < 0 || inset < 0 || slot.top < 0 || slot.height() < 1 ||
            slot.top + slot.height() > height || slot.left + slot.width() > width - inset)
            return false;
        const int first = slot.left + count * slot.cell, last = slot.left + slot.width();
        const int mid = slot.top + slot.height() / 2;
        const DWORD bg = at(inset + first - 1, mid);
        for (int y = slot.top; y < slot.top + slot.height(); ++y)
            for (int x = first; x < last; ++x)
                if (Distance(bg, at(inset + x, y)) > 8)
                    return false;
        for (int y : {slot.top, mid, slot.top + slot.height() - 1}) {
            for (int x = first; x < last; x += std::max(1, dip(2)))
                if (!freeCell(x, y))
                    return false;
            if (!freeCell(last - 1, y))
                return false;
        }
        return true;
    }
    // Find a seam where a live prefix can move right without covering
    // the next tool. This is never a candidate position for the lights.
    template <class IsDrag> int seam(int inset, int baseline, int bottom, int boundary, int shift, IsDrag drag) const {
        if (!pixels || dpi < 72 || dpi > 576 || inset < 0 || inset >= width || boundary > width - inset ||
            bottom > height || baseline < dip(8) || baseline >= bottom || shift < dip(60))
            return 0;
        const int guard = dip(4);
        int run = 0;
        DWORD bg = 0;
        for (int x = dip(4); x < boundary; ++x) {
            const auto c = at(inset + x, baseline);
            if (!run || Distance(c, bg) > 8) {
                bg = c;
                run = 0;
            }
            bool clear = true;
            for (int yy = dip(5); yy < bottom - 1; ++yy)
                if (Distance(at(inset + x, yy), bg) > 10) {
                    clear = false;
                    break;
                }
            if (!clear || !drag(x, baseline)) {
                run = 0;
                continue;
            }
            if (++run >= shift + 2 * guard && x + 1 - shift - guard >= dip(10))
                return x + 1 - shift - guard;
        }
        return 0;
    }
    // A right-aligned system title can be shorter than the decorative
    // logo on the left. Require a separate square mark, a label and a
    // continuous background below both before moving the live prefix.
    template <class IsDrag>
    RECT labelPrefix(int inset, int baseline, int bottom, int boundary, int shift, DWORD bg, IsDrag drag) const {
        if (!pixels || dpi < 72 || dpi > 576 || inset < 0 || boundary > width - inset ||
            boundary < shift + dip(64) || baseline < dip(12) || baseline >= bottom ||
            bottom > height - dip(7))
            return {};
        const int top = dip(5), end = bottom + dip(6);
        const int cut = seam(inset, baseline, end, boundary, shift, drag);
        if (cut < dip(54))
            return {};
        int l = cut, r = 0, t = end, b = 0, label = 0;
        for (int x = dip(4); x < cut; ++x) {
            if (!drag(x, baseline))
                return {};
            for (int y = top; y < end; ++y) {
                if (Distance(at(inset + x, y), bg) <= 10)
                    continue;
                if (y == top || y >= end - dip(2))
                    return {};
                if (r && x - r >= dip(4)) {
                    if (y >= bottom)
                        return {};
                    ++label;
                    continue;
                }
                l = std::min(l, x);
                r = x + 1;
                t = std::min(t, y);
                b = std::max(b, y + 1);
            }
        }
        if (l < dip(8) || l > dip(24) || r - l < dip(12) || r - l > dip(22) ||
            abs(r - l - (b - t)) > dip(2) || b < bottom - dip(3) || b > bottom + dip(4) ||
            label < dip(12))
            return {};
        return {dip(4), top, cut, std::max(bottom, b + 1)};
    }
    // A title may have a centered icon and label entirely inside its
    // drag band. The input child can start before the first command.
    // Its leading margin is usable only if the entire destination is
    // clear and the child agrees with the root about caption input.
    template <class IsDrag>
    RECT centeredPrefix(int inset, int baseline, int bottom, int child, int edge, int shift, DWORD bg,
                        IsDrag drag) const {
        if (!pixels || dpi < 72 || dpi > 576 || inset < 0 || inset >= width || edge > width - inset ||
            child <= 0 || child > edge || shift <= 0 || shift > edge ||
            bottom > height || baseline <= 0 || baseline >= bottom || abs(2 * baseline - bottom) > dip(4))
            return {};
        const int top = dip(5), end = bottom - dip(3);
        const int cut = seam(inset, baseline, end, edge, shift, drag);
        if (cut < dip(48) || cut > child || cut + shift + dip(4) > edge)
            return {};
        RECT icon{cut, end, 0, 0}, text = icon;
        int strokes = 0;
        for (int x = dip(4); x < cut + shift; ++x) {
            if (!drag(x, top) || !drag(x, baseline) || !drag(x, end - 1))
                return {};
            for (int y = top; y < end; ++y) {
                if (Distance(at(inset + x, y), bg) <= 10)
                    continue;
                if (x >= cut || y == top || y == end - 1)
                    return {};
                const bool label = text.right || (icon.right && x - icon.right >= dip(5));
                auto &r = label ? text : icon;
                if (label) {
                    if (text.right && x - text.right >= dip(10))
                        return {};
                    ++strokes;
                }
                r.left = std::min<LONG>(r.left, x);
                r.right = x + 1;
                r.top = std::min<LONG>(r.top, y);
                r.bottom = std::max<LONG>(r.bottom, y + 1);
            }
        }
        const int w = icon.right - icon.left, h = icon.bottom - icon.top;
        if (icon.left < dip(8) || icon.left > dip(24) || w < dip(9) || w > dip(20) ||
            h < dip(11) || h > dip(20) || 3 * w < 2 * h || w > h + dip(2) ||
            abs(icon.top + icon.bottom - 2 * baseline) > dip(4) ||
            text.left - icon.right > dip(24) || text.right - text.left < dip(12) ||
            text.bottom - text.top < dip(6) || text.bottom - text.top > dip(17) ||
            abs(text.top + text.bottom - 2 * baseline) > dip(4) || strokes < dip(16))
            return {};
        return {dip(4), top, cut, end};
    }
    // Use only the existing icon cell. Find one compact mark surrounded by
    // uniform background, stopping before the first tab or the title text.
    template <class Hit>
    Slot iconCell(int inset, int baseline, int limit, bool requireMenu, Hit hit, int &extent, DWORD &fill) const {
        if (!pixels || dpi < 72 || dpi > 576 || inset < 0 || limit > width || inset >= limit ||
            baseline < 0 || baseline >= height)
            return {};
        int start = inset;
        while (start < limit && (hit(start, baseline) == HTLEFT || hit(start, baseline) == HTTOPLEFT))
            ++start;
        if (!fit(start - inset, 0, limit - start) || hit(start, baseline) != HTCAPTION)
            return {};
        const int top = dip(5), end = std::min(height - 1, 2 * baseline + dip(7));
        const DWORD bg = at(start, baseline);
        int l = limit, r = start, t = end, b = top, gap = 0, x = start;
        for (; x < limit; ++x) {
            bool marked = false;
            for (int yy = top; yy < end; ++yy) {
                if (Distance(at(x, yy), bg) <= 10)
                    continue;
                l = std::min(l, x);
                r = x + 1;
                t = std::min(t, yy);
                b = std::max(b, yy + 1);
                marked = true;
            }
            if (marked)
                gap = 0;
            else if (r > start && ++gap >= dip(4))
                break;
        }
        if (l - start < dip(2) || l - start > dip(24) || r - l < dip(7) || r - l > dip(22) || b - t < dip(8) ||
            b - t > dip(22) || t <= top || b >= end || limit - r < dip(2) ||
            (requireMenu && hit((l + r) / 2, (t + b) / 2) != HTSYSMENU))
            return {};
        int right = std::min(limit, r + std::max(1, gap));
        while (right < limit && right - start < 3 * dip(20)) {
            bool empty = true;
            for (int yy = t - 1; yy <= b; ++yy)
                if (Distance(at(right, yy), bg) > 10) {
                    empty = false;
                    break;
                }
            if (!empty)
                break;
            ++right;
        }
        auto slot = fit(start - inset, 0, right - start);
        if (!slot || start + slot.width() < r || b - t > slot.width())
            return {};
        int box = std::max(slot.cell, b - t + 2), y0 = (t + b - box) / 2;
        if (y0 < top || y0 + box > end)
            return {};
        for (int yy = y0; yy < y0 + box; ++yy)
            for (int xx = start; xx < start + slot.width(); ++xx)
                if ((xx < l || xx >= r || yy < t || yy >= b) && Distance(at(xx, yy), bg) > 10)
                    return {};
        for (int yy : {y0, (t + b) / 2, y0 + box - 1}) {
            for (int xx = start; xx < start + slot.width(); ++xx) {
                auto role = hit(xx, yy);
                if (role != HTCAPTION && role != HTSYSMENU)
                    return {};
            }
        }
        extent = box;
        fill = bg;
        slot.top = y0;
        return slot;
    }
    // Scan overlapping cells right to left. A uniform column range
    // only needs to be visited once for each horizontal search band.
    bool detail(int x, int y, int radius, int &flatEnd) const {
        const int left = x - radius, right = x + radius;
        const DWORD bg = at(left, y);
        int limit = std::min(right + 1, flatEnd);
        if (limit <= right && at(limit, y) != bg)
            limit = right + 1;
        for (int column = left; column < limit; ++column)
            for (int row = y - radius; row <= y + radius; ++row)
                if (at(column, row) != bg) {
                    flatEnd = width;
                    return true;
                }
        flatEnd = left;
        return false;
    }
    bool glyph(int center, int cy, int radius, DWORD background, Ink &out, int which) const {
        int left = width, right = -1, top = height, bottom = -1, count = 0;
        if (center - radius < 0 || center + radius >= width || cy - radius < 0 || cy + radius >= height)
            return false;
        const int maximum = dip(15);
        auto ink = [&](int x, int y) { return Distance(at(x, y), background) > 27; };
        for (int y = cy - radius; y <= cy + radius; ++y)
            for (int x = center - radius; x <= center + radius; ++x) {
                if (!ink(x, y))
                    continue;
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
                if (right - left + 1 > maximum || bottom - top + 1 > maximum)
                    return false;
                ++count;
            }
        int w = right - left + 1, h = bottom - top + 1;
        if (w < dip(6) || w > dip(15) || h < 1 || h > dip(15))
            return false;
        out = {(left + right + 1) / 2, (top + bottom + 1) / 2, w, h};
        if (!which)
            return h <= dip(3) && count >= w * 3 / 4;
        if (abs(w - h) > dip(3) || count > w * h * 3 / 4 || count < w)
            return false;
        // Reject a chevron, ellipsis, star, hamburger, search or profile
        // avatar even if they occupy identical command cells.
        int forward{}, back{}, stray{}, edge[4]{};
        const int tolerance = std::max(1, dip(2));
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (!ink(x + left, y + top))
                    continue;
                const bool a = abs(x - y) <= tolerance, b = abs(x + y + 1 - w) <= tolerance;
                forward += a;
                back += b;
                stray += !a && !b;
                edge[0] += x < tolerance;
                edge[1] += x >= w - tolerance;
                edge[2] += y < tolerance;
                edge[3] += y >= h - tolerance;
            }
        if (which == 2)
            return forward >= w * 3 / 4 && back >= w * 3 / 4 && stray <= w / 3;
        return *std::min_element(edge, edge + 4) >= w / 2 && stray >= w / 2;
    }
    // Client-painted dialogs can expose three fictitious USER32 roles.
    // Trust the measured drag strip, its two trailing client cells and a
    // verified close glyph. The adjacent tool is never moved or covered.
    template <class Hit>
    bool dialogBand(Hit hit, Geometry &g, RECT &crop, Slot &lights, int &shift) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 0)
            return false;
        const int probe = width / 2;
        int t = 0;
        while (t < height && hit(probe, t) == HTCLIENT)
            ++t;
        int b = t;
        while (b < height && hit(probe, b) == HTCAPTION)
            ++b;
        if (b - t < dip(20) || b >= height || hit(probe, b) != HTCLIENT)
            return false;
        const int y = (t + b) / 2;
        int right = width;
        while (right > probe && hit(right - 1, y) == HTCLIENT)
            --right;
        const int pitch = (width - right) / 2;
        if (pitch <= 2 * dip(2) || right <= probe || hit(right - 1, y) != HTCAPTION)
            return false;
        const DWORD bg = at(probe, y);
        const int cx = width - pitch / 2;
        Ink close{};
        if (!glyph(cx, y, std::min({pitch / 2 - dip(2), y - t - 1, b - y - 1}), bg, close, 2) ||
            abs(close.x - cx) > dip(5) || abs(close.y - y) > dip(6))
            return false;
        int tool = 0;
        for (int j = t + dip(2); j < b - dip(2); ++j)
            for (int x = right; x < width - dip(4); ++x) {
                if (Distance(at(x, j), bg) <= 12)
                    continue;
                if (x < width - pitch) {
                    if (abs(x - right - pitch / 2) > pitch / 3)
                        return false;
                    ++tool;
                } else if (abs(x - close.x) > close.width / 2 + dip(2) ||
                           abs(j - close.y) > close.height / 2 + dip(2))
                    return false;
            }
        if (tool < dip(6) || tool > pitch * pitch / 3)
            return false;
        shift = dip(72);
        auto drag = [&](int x, int yy) { return hit(x, yy) == HTCAPTION; };
        int cut = seam(0, y, b, right, shift, drag);
        if (cut < dip(36) || cut + shift >= right)
            return false;
        int text = 0;
        for (int x = dip(4); x < cut + shift; ++x) {
            if (!drag(x, y))
                return false;
            for (int j = t + dip(2); j < b - dip(2); ++j)
                if (Distance(at(x, j), bg) > 8) {
                    if (x < dip(6) || x >= cut || j < t + dip(4) || j >= b - dip(4))
                        return false;
                    ++text;
                }
        }
        if (text < dip(16) || hit(cx, close.y) != HTCLIENT || hit(right + pitch / 2, close.y) != HTCLIENT)
            return false;
        g.close = close;
        g.color = bg;
        g.left = width - pitch;
        g.right = width - dip(3);
        g.top = t;
        g.bottom = b;
        g.pitch = pitch;
        lights = {dip(8), y - dip(20) / 2, dip(20)};
        crop = {dip(4), t + dip(2), cut, b - dip(2)};
        return true;
    }
    // Contiguous web command cells have no draggable gaps between icons.
    // Require the whole row to be bounded by a draggable area on the left,
    // the frame on the right and a measured toolbar transition below.
    template <class Hit> bool contiguous(const Geometry &g, int inset, int baseline, Hit hit, RECT &rect) const {
        if (dpi < 72 || dpi > 576 || inset < 0 || inset >= width || baseline <= 0 || baseline >= height ||
            g.left < dip(70) || g.right > width || g.pitch <= 0 ||
            abs(width - inset - g.right) > dip(3))
            return false;
        int a = g.minimize.x, b = g.close.x + 1;
        while (a > g.left - dip(4) && hit(a - 1, baseline) == HTCLIENT)
            --a;
        while (b < width - inset && hit(b, baseline) == HTCLIENT)
            ++b;
        if (abs(a - g.left) > dip(2) || abs(b - g.right) > dip(7) || hit(a - 1, baseline) != HTCAPTION ||
            (b < width - inset && hit(b, baseline) != HTRIGHT))
            return false;
        int t = baseline, end = baseline;
        const int gap = a - dip(4);
        while (t > 0 && hit(g.zoom.x, t - 1) == HTCLIENT)
            --t;
        while (end < height && hit(gap, end) == HTCAPTION)
            ++end;
        if (end >= height || end <= baseline + 1 || (t && hit(g.zoom.x, t - 1) != HTTOP) ||
            hit(gap, end) != HTCLIENT || hit(gap, t) != HTCAPTION)
            return false;
        for (int yy : {t + 1, baseline, end - 2}) {
            if (hit(a - 1, yy) != HTCAPTION)
                return false;
            for (int x = a; x < b; x += std::max(1, dip(3)))
                if (hit(x, yy) != HTCLIENT)
                    return false;
        }
        rect = {a, t, b, end};
        return true;
    }
    // A taller header has a centered label and a separate tool before
    // close. Measure both islands of ink, leaving their gap and the entire
    // neighboring command outside the opaque patch.
    bool flutterTools(Geometry &g, Slot &slot, int l, int r, int top, DWORD bg) const {
        const int t = top, b = height;
        if (b <= t || r <= l) return false;
        auto bounds = [&](int first, int last, Ink &ink) {
            int x0 = last, x1 = first, y0 = b, y1 = t;
            for (int y = t; y < b; ++y)
                for (int x = first; x < last; ++x)
                    if (Distance(at(x, y), bg) > 27) {
                        x0 = std::min(x0, x);
                        x1 = std::max(x1, x + 1);
                        y0 = std::min(y0, y);
                        y1 = std::max(y1, y + 1);
                    }
            if (x0 <= first || x1 >= last || y0 <= t || y1 >= b || x0 >= x1 || y0 >= y1)
                return false;
            ink = {(x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0};
            return true;
        };
        Ink close{}, tool{}, mark{}, label{};
        const int mid = (l + r) / 2;
        // Locate the two rightmost ink runs. Their measured gap, rather
        // than the toolkit version or a nominal button pitch, separates them.
        int cursor = r;
        auto previous = [&](Ink &ink) {
            auto marked = [&](int x) {
                for (int y = t; y < b; ++y)
                    if (Distance(at(x, y), bg) > 27) return true;
                return false;
            };
            while (cursor > mid && !marked(cursor - 1)) --cursor;
            const int end = cursor;
            while (cursor > mid && marked(cursor - 1)) --cursor;
            return cursor > mid && end < r && cursor < end && bounds(cursor - 1, end + 1, ink);
        };
        if (!previous(close) || !glyph(close.x, close.y, dip(9), bg, mark, 2) ||
            mark.width != close.width || mark.height != close.height || !previous(tool) ||
            abs(tool.y - mark.y) > dip(2) || tool.width < dip(9) || tool.width > dip(18) ||
            abs(tool.width - tool.height) > dip(2) || Distance(at(tool.x, tool.y), bg) > 8 ||
            !bounds(l + dip(28), cursor - 1, label) || label.width < dip(16) ||
            label.height < dip(9) || abs(label.x - mid) > dip(4) || abs(label.y - mark.y) > dip(4))
            return false;
        const int half = std::min({(mark.x - tool.x) / 2, r - mark.x, mark.y - top, height - mark.y});
        if (half < dip(9) || mark.x - half <= tool.x + tool.width / 2) return false;
        const int cell = dip(20), x0 = l + dip(8), y0 = mark.y - cell / 2;
        if (x0 + cell > tool.x - half || y0 < 0 || y0 + cell > height) return false;
        for (int y = mark.y - half; y < mark.y + half; ++y) {
            for (int x = x0; x < x0 + cell; ++x)
                if (Distance(at(x, y), bg) > 8) return false;
            for (int x = mark.x - half; x < mark.x + half; ++x)
                if ((abs(x - mark.x) > dip(9) || abs(y - mark.y) > dip(9)) && Distance(at(x, y), bg) > 8)
                    return false;
        }
        g = {};
        g.close = mark;
        g.color = bg;
        g.left = mark.x - half;
        g.right = mark.x + half;
        g.top = mark.y - half;
        g.bottom = mark.y + half;
        slot = {x0, y0, cell};
        return true;
    }
    // Recover the visible panel inside its compositor shadow. A centered
    // close glyph, equal top/right reach and a clear leading cell are all
    // required. The outer HWND is deliberately not a layout origin.
    bool flutterPanel(Geometry &g, Slot &slot, bool toolbar = false) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 0)
            return false;
        const int center = width / 2;
        const DWORD shadow = at(center, 0);
        int top = 0;
        while (top < height && Distance(at(center, top), shadow) < 12) ++top;
        if (!top || top + dip(16) >= height) return false;
        const int line = top + dip(16);
        const DWORD bg = at(center, line);
        if (Distance(bg, shadow) < 16) return false;
        int l = 0, r = width;
        while (l < center && Distance(at(l, line), shadow) < 12) ++l;
        while (r > center && Distance(at(r - 1, line), shadow) < 12) --r;
        if (r - l <= 2 * dip(3) || !l || abs(width - r - l) > 1 ||
            Distance(at(l + dip(3), line), bg) > 5 || Distance(at(r - dip(3), line), bg) > 5)
            return false;
        if (toolbar) return flutterTools(g, slot, l, r, top, bg);
        const int radius = dip(9);
        Ink mark{};
        bool found = false;
        for (int half = radius; half <= (height - top) / 2 && half < r - l; ++half) {
            if (!glyph(r - half, top + half, radius, bg, mark, 2) ||
                !glyph(mark.x, mark.y, radius, bg, mark, 2))
                continue;
            found = true;
            break;
        }
        if (!found || abs((r - mark.x) - (mark.y - top)) > dip(1) ||
            mark.y - top < radius || mark.y + radius >= height)
            return false;
        const int cell = dip(20), x0 = l + dip(8), y0 = mark.y - cell / 2;
        if (x0 + cell > mark.x - radius || y0 < 0 || y0 + cell > height) return false;
        // The side rail may start with a rounded border. Accept only a
        // smooth, low contrast transition there, never a logo or text.
        for (int y = y0; y < y0 + cell; ++y) {
            for (int x = x0; x < x0 + cell; ++x)
                if (Distance(at(x, y), bg) > 46) return false;
            for (int x = mark.x - dip(48); x < mark.x - radius; ++x)
                if (Distance(at(x, y), bg) > 8) return false;
        }
        for (int x = center; x < mark.x - radius; x += std::max(1, dip(3)))
            if (Distance(at(x, mark.y), bg) > 8) return false;
        const int half = std::min(r - mark.x, mark.y - top);
        if (mark.y + half > height) return false;
        g = {};
        g.color = bg;
        g.close = mark;
        g.left = mark.x - half;
        g.right = mark.x + half;
        g.top = mark.y - half;
        g.bottom = mark.y + half;
        slot = {x0, y0, cell};
        return true;
    }
    // Chromium can join one application tool to the three system actions.
    // A fixed panel instead separates its one close action with a short
    // draggable gap. Keep both the tool and the outer resize pixels live.
    template <class Hit>
    bool compactViews(Geometry &g, bool single, int inset, int edge, Hit hit, RECT &group, Slot &lights) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 0 ||
            inset < 0 || inset >= width || edge < 0 || edge >= width - inset)
            return false;
        if (single && (inset || !closeOnly(g)))
            return false;
        const int end = width - inset, cx = g.close.x, cy = g.close.y;
        if (cy <= 0 || cy >= height || cx <= inset || cx >= end ||
            hit(cx, cy) != HTCLIENT)
            return false;
        int a = cx, b = cx + 1, t = cy, bottom = cy + 1;
        while (a > inset && hit(a - 1, cy) == HTCLIENT)
            --a;
        while (b < end && hit(b, cy) == HTCLIENT)
            ++b;
        while (t && hit(cx, t - 1) == HTCLIENT)
            --t;
        while (bottom < height && hit(cx, bottom) == HTCLIENT)
            ++bottom;
        if (a <= inset || bottom == height || hit(cx, bottom) != HTCAPTION || hit(a - 1, cy) != HTCAPTION ||
            (b != end && hit(b, cy) != HTRIGHT && hit(b, cy) != HTTOPRIGHT) ||
            (t && hit(cx, t - 1) != HTTOPRIGHT && hit(cx, t - 1) != HTTOP))
            return false;
        if (single) {
            if (t || b != end || abs(a + b - 2 * cx) > dip(2))
                return false;
            int gap = a - 1;
            while (gap > inset && hit(gap - 1, cy) == HTCAPTION)
                --gap;
            if (hit(gap - 1, cy) != HTCLIENT)
                return false;
            int tool = gap;
            while (tool > inset && hit(tool - 1, cy) == HTCLIENT)
                --tool;
            if (tool <= inset || gap <= tool || hit(tool - 1, cy) != HTCAPTION)
                return false;
            Ink other{};
            if (glyph((tool + gap) / 2, cy, dip(9), at(tool - 1, cy), other, 0))
                return false;
        } else {
            if (g.pitch <= 0 || abs(g.right - end) > dip(2) ||
                abs(g.left - a - g.pitch) > dip(3) || g.minimize.x < g.left || g.zoom.x <= g.minimize.x)
                return false;
            // The fourth cell must contain ink, with a clear seam before Minimize.
            int ink = 0;
            for (int j = t; j < bottom; ++j)
                for (int i = a; i < g.left; ++i)
                    if (Distance(at(i, j), g.color) > 24) {
                        if (i >= g.left - dip(2)) return false;
                        ++ink;
                    }
            if (ink < dip(6)) return false;
            a = g.left;
        }
        for (int j : {t + 1, cy, bottom - 1})
            for (int i = a; i < b; i += std::max(1, dip(3)))
                if (hit(i, j) != HTCLIENT)
                    return false;
        // A sidebar seam is harmless. Reject a control, label or icon
        // intersecting the lights, even if the host calls it draggable.
        const int left = edge + dip(8), cell = dip(20), span = 3 * cell;
        const int first = inset + left;
        if (first + span > a)
            return false;
        int top = std::max(t, cy - cell / 2);
        while (top < cy && hit(first, top) != HTCAPTION) ++top;
        int stop = std::min(bottom, top + cell);
        for (int x = first; x < first + span; ++x) {
            if (hit(x, top) != HTCAPTION || hit(x, cy) != HTCAPTION)
                return false;
            for (int j = top + 1; j < stop; ++j)
                if (Distance(at(x, j), at(x, top)) > 8) {
                    stop = j;
                    break;
                }
        }
        const int band = std::min({cell, stop - top, 2 * (cy - top)});
        if (band < dip(14)) return false;
        for (int x = first; x < first + span; ++x)
            if (hit(x, top + band - 1) != HTCAPTION)
                return false;
        lights = {left, top, cell, 0, band};
        group = {a, t, b, bottom};
        return true;
    }
    bool closeOnly(Geometry &g) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 2 * dip(9))
            return false;
        const int radius = dip(9), step = std::max(1, dip(3));
        Ink close{};
        for (int y = radius; y + radius < height; y += step)
            for (int x = width - radius - 1; x >= radius && width - x <= y + radius; x -= step) {
                DWORD color = at(x - radius, y);
                if (glyph(x, y, radius, color, close, 2) && glyph(close.x, close.y, radius, color, close, 2) &&
                    abs(width - close.x - close.y) <= dip(5)) {
                    g = {};
                    g.close = close;
                    g.color = color;
                    return true;
                }
            }
        return false;
    }
    // Two contiguous controls inside a drag band. The glyphs identify
    // their functions, while the host supplies all four input boundaries.
    template <class Hit> bool webPair(Geometry &g, Hit hit) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 2 * dip(9))
            return false;
        const int radius = dip(9), step = std::max(1, dip(2));
        Ink c{}, m{};
        for (int y = radius; y + radius < height; y += step) {
            for (int x = width - radius - 1; x >= radius && width - x <= y + radius; x -= step) {
                const DWORD bg = at(x - radius, y);
                if (!glyph(x, y, radius, bg, c, 2) || !glyph(c.x, c.y, radius, bg, c, 2) ||
                    abs(width - c.x - c.y) > dip(5) || hit(c.x, c.y) != HTCLIENT)
                    continue;
                int l = c.x, r = c.x + 1, t = c.y, b = c.y + 1;
                while (l > 0 && hit(l - 1, c.y) == HTCLIENT)
                    --l;
                while (r < width - 1 && hit(r, c.y) == HTCLIENT)
                    ++r;
                while (t > 1 && hit(c.x, t - 1) == HTCLIENT)
                    --t;
                while (b < height - 1 && hit(c.x, b) == HTCLIENT)
                    ++b;
                const int cell = b - t;
                if (!l || cell < 2 * radius || abs(t + b - 2 * c.y) > dip(3) ||
                    abs(2 * (r - c.x) - cell) > dip(4) || r - l < 2 * cell - dip(4) || r - l > 3 * cell ||
                    !glyph(l + cell / 2, c.y, radius, bg, m, 0) || !glyph(m.x, m.y, radius, bg, m, 0) ||
                    abs(m.y - c.y) > dip(2) || abs(2 * (m.x - l) - cell) > dip(4) ||
                    abs(m.width - c.width) > dip(5) || c.x - m.x < 2 * radius)
                    continue;
                for (int xx : {l, m.x, (m.x + c.x) / 2, c.x, r - 1})
                    if (hit(xx, t - 1) != HTCAPTION || hit(xx, b) != HTCAPTION)
                        return false;
                for (int yy : {t, c.y, b - 1}) {
                    if (hit(l - 1, yy) != HTCAPTION || hit(r, yy) != HTCAPTION)
                        return false;
                    for (int xx = l; xx < r; xx += std::max(1, dip(2)))
                        if (hit(xx, yy) != HTCLIENT)
                            return false;
                }
                // Never mask another icon, separator or rounded corner.
                for (int yy = t; yy < b; ++yy)
                    for (int xx = l; xx < r; ++xx)
                        if ((abs(yy - c.y) > radius || (abs(xx - c.x) > radius && abs(xx - m.x) > radius)) &&
                            Distance(at(xx, yy), bg) > 10)
                            return false;
                g = {m, {}, c, c.x - m.x, l, r, t, b, bg, false};
                return true;
            }
        }
        return false;
    }
    // Match a two-action caption with a separate, shorter tray dash.
    // Leave that auxiliary command entirely outside the mask.
    bool fixedPair(Geometry &g) const {
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 2 * dip(9))
            return false;
        const int radius = dip(9), step = std::max(2, dip(3));
        Ink close, minimize;
        for (int cy = radius; cy + radius < height; cy += step) {
            int flatEnd = width;
            for (int x = width - radius - 1; x >= radius; x -= step) {
                if (!detail(x, cy, radius, flatEnd))
                    continue;
                const DWORD bg = at(x - radius, cy);
                if (!glyph(x, cy, radius, bg, close, 2) || !glyph(close.x, close.y, radius, bg, close, 2))
                    continue;
                // The measured outer half-cell predicts the next glyph. Bound the
                // search by the available pixels for both dashes, not a theme pitch.
                const int expected = 2 * (width - close.x);
                const int limit = std::min((close.x - radius) / 2, expected + 2 * radius);
                for (int p = std::max(2 * radius, expected - 2 * radius); p <= limit; p += step) {
                    if (!glyph(close.x - p, close.y, radius, bg, minimize, 0) ||
                        !glyph(minimize.x, close.y, radius, bg, minimize, 0))
                        continue;
                    int pitch = close.x - minimize.x;
                    if (pitch < 2 * radius || minimize.x - pitch <= dip(12) || abs(expected - pitch) > 2 * radius ||
                        abs(minimize.y - close.y) > dip(6))
                        continue;
                    int start = width, end = 0;
                    for (int xx = minimize.x - pitch - dip(12); xx <= minimize.x - pitch + dip(12); ++xx)
                        if (Distance(at(xx, minimize.y), bg) > 27) {
                            start = std::min(start, xx);
                            end = xx + 1;
                        }
                    if (end - start < dip(3) || Distance(at(start - 1, minimize.y), bg) > 27 ||
                        Distance(at(end, minimize.y), bg) > 27 || (end - start) * 3 > minimize.width * 2 ||
                        abs((start + end) / 2 + pitch - minimize.x) > dip(5))
                        continue;
                    const int left = (minimize.x + (start + end) / 2) / 2;
                    const int right = std::min(width - 1, close.x + (pitch + 1) / 2);
                    if (left <= end || right <= close.x || close.y < dip(9) || close.y + radius >= height)
                        continue;
                    bool clear = true;
                    for (int yy = close.y - radius; yy <= close.y + radius && clear; ++yy)
                        for (int xx = left; xx < right; ++xx)
                            if (abs(xx - close.x) > radius && abs(xx - minimize.x) > radius &&
                                Distance(at(xx, yy), bg) > 14) {
                                clear = false;
                                break;
                            }
                    if (!clear)
                        continue;
                    g = {minimize, {}, close, pitch, left, right, close.y - radius, close.y + radius, bg, false};
                    return true;
                }
            }
        }
        return false;
    }
    bool find(Geometry &g, int inset = 0, bool separateFill = false) const {
        if (inset < 0 || inset >= width)
            return false;
        if (!pixels || dpi < 72 || dpi > 576 || width <= 0 || height <= 2 * dip(9))
            return false;
        // For the first mark, try a small set of overlapping search cells.
        // The other two are inferred from its measured center and pitch.
        const int step = std::max(2, dip(4)), radius = dip(9);
        Ink close, min, zoom;
        for (int cy = radius; cy + radius < height; cy += step) {
            int flatEnd = width;
            for (int x = width - inset - radius - 1; x >= dip(70) + 4 * radius; x -= step) {
                if (!detail(x, cy, radius, flatEnd))
                    continue;
                DWORD closeBg = at(x - radius, cy);
                if (!glyph(x, cy, radius, closeBg, close, 2) || !glyph(close.x, close.y, radius, closeBg, close, 2))
                    continue;
                const int estimate = 2 * (width - inset - close.x);
                const int limit = std::min((close.x - dip(70)) / 2, estimate + 2 * dip(16));
                for (int p = std::max(2 * radius, estimate - 2 * dip(16)); p <= limit; p += step) {
                    const DWORD zoomBg = at(close.x - p - radius, close.y);
                    if (!glyph(close.x - p, close.y, radius, zoomBg, zoom, 1))
                        continue;
                    if (!glyph(zoom.x, close.y, radius, zoomBg, zoom, 1))
                        continue;
                    const int pitch = close.x - zoom.x;
                    const DWORD minBg = at(2 * zoom.x - close.x - radius, close.y);
                    if (pitch < 2 * radius || abs(zoom.y - close.y) > dip(3) ||
                        !glyph(2 * zoom.x - close.x, close.y, radius, minBg, min, 0) ||
                        abs(zoom.x - min.x - pitch) > dip(2) || abs(min.y - close.y) > dip(4) ||
                        abs(width - inset - close.x - pitch / 2) > dip(16))
                        continue;
                    const int left = min.x - pitch / 2, right = std::min(width, close.x + (pitch + 1) / 2);
                    const int top = std::max(0, close.y - dip(10)), bottom = close.y + dip(10);
                    if (left < dip(70) || bottom >= height || right <= left)
                        continue;
                    // A hovered command can have a solid fill of its own.
                    // Require two agreeing cells and sample the adjacent gap.
                    DWORD bg = at(left - dip(2), close.y);
                    const int matching = (Distance(bg, closeBg) <= 12) + (Distance(bg, zoomBg) <= 12) +
                                         (Distance(bg, minBg) <= 12);
                    // A shared frame can paint all three commands in a
                    // single accent color. Keep the adjacent caption fill.
                    if (matching < 2 && (!separateFill || Distance(closeBg, zoomBg) > 12 ||
                                         Distance(closeBg, minBg) > 12 || Distance(bg, at(left - dip(4), close.y)) > 8))
                        continue;
                    bool clear = true;
                    for (int y = top; y < bottom && clear; ++y)
                        for (int xx = left + dip(3); xx < right - dip(3); ++xx) {
                            if (abs(xx - min.x) <= radius || abs(xx - zoom.x) <= radius || abs(xx - close.x) <= radius)
                                continue;
                            const int a = (min.x + zoom.x) / 2, b = (zoom.x + close.x) / 2;
                            if (abs(xx - a) <= dip(3) || abs(xx - b) <= dip(3))
                                continue;
                            if (Distance(at(xx, y), xx < a ? minBg : xx < b ? zoomBg : closeBg) > 14) {
                                clear = false;
                                break;
                            }
                        }
                    if (!clear)
                        continue;
                    g = {min, zoom, close, pitch, left, right, top, bottom, bg, true};
                    for (int y = top; y < bottom && g.vacant; ++y)
                        for (int xx = dip(6); xx < dip(70); ++xx)
                            if (Distance(at(xx, y), bg) > 10) {
                                g.vacant = false;
                                break;
                            }
                    return true;
                }
            }
        }
        return false;
    }
};
} // namespace styler::measured
