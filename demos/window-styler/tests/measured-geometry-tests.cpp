#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../measured-geometry.h"
#include "../embedded-frame.h"
#include <cstdio>
#include <vector>

using namespace styler::measured;

int main() {
    int checks = 0;
    for (int dpi : {96, 120, 144, 168, 192, 240, 288}) {
        auto scale = [=](int n) { return MulDiv(n, dpi, 96); };
        const LONG needed = scale(styler::EmbeddedInset) + GetSystemMetricsForDpi(SM_CXDRAG, dpi);
        for (LONG height : {1L, 10L, 19L, 20L, 44L, 45L, 46L, 101L, 280L}) {
            RECT exact{0, 0, needed, height};
            RECT shortRow{0, 0, needed - 1, height};
            if (!styler::EmbeddedRowFits(exact, dpi) || styler::EmbeddedRowFits(shortRow, dpi) ||
                styler::EmbeddedRowFits(exact, 0) || styler::EmbeddedRowFits({}, dpi))
                return 2;
            ++checks;
        }
        // Title height and available space vary independently. A tall
        // baseline must be usable, but a hidden tool cannot become a lamp.
        for (const int row : {42, 53, 72, 96, 131}) {
            const int w = scale(69), h = scale(row), cy = h / 2;
            std::vector<DWORD> pixels(w * h, 0x203040);
            Scan band{pixels.data(), w, h, dpi};
            auto free = [&](int x, int y) { return x >= 0 && x < w && y >= 0 && y < h; };
            auto slot = band.leading(0, cy, free);
            if (!slot || slot.top + slot.height() / 2 != cy ||
                band.leading(0, cy, [](int x, int) { return x != 0 && x < 3; }) ||
                band.leading(w, cy, free) || band.leading(0, h, free)) return 112;
            checks += 4;
        }
        const int margin = scale(7), border = scale(1);
        const int width = scale(440), height = scale(46);
        FrameInsets normal{}, zoom{}, invalid{};
        const RECT work{-width, 0, 0, 900};
        const POINT start{-width + border, 0}, maximized{-width, -margin};
        const RECT outer{-width - margin, -margin, margin, 900 + margin};
        if (!normal.read(outer, work, start, width - 2 * border, dpi) ||
            !zoom.read(outer, work, maximized, width, dpi) ||
            invalid.read(outer, work, start, width / 2, dpi) ||
            invalid.read(outer, work, {-width, -scale(24)}, width, dpi) ||
            invalid.read(outer, {}, start, width, dpi) ||
            invalid.read(work, outer, start, width, dpi))
            return 1;
        for (const auto &from : {normal, zoom})
            for (const auto &to : {normal, zoom}) {
                POINT change = to.delta(from);
                for (int lamp : {18, 38, 58})
                    if (scale(lamp) + from.left + change.x - to.left != scale(lamp) ||
                        scale(16) + from.top + change.y - to.top != scale(16))
                        return 1;
                ++checks;
            }
        for (bool single : {false, true}) {
            const int cy = scale(14), pitch = scale(32), cx = width - pitch / 2;
            const int command = width - (single ? pitch : 3 * pitch);
            const int tool = command - (single ? scale(20) : pitch);
            const int split = single ? command - scale(3) : command;
            const int top = single ? 0 : scale(5), bottom = scale(28), edge = single ? width : width - scale(5);
            std::vector<DWORD> pixels(width * height, 0x202020);
            Scan scan{pixels.data(), width, height, dpi};
            auto ink = [&](int x, int j) { pixels[j * width + x] = 0xffffff; };
            for (int i = -scale(4); i <= scale(4); ++i) {
                ink(cx + i, cy + i);
                ink(cx + i, cy - i);
                ink((tool + split) / 2 + i, cy + i);
                if (!single) {
                    ink(cx - 2 * pitch + i, cy);
                    for (int k : {-scale(4), scale(4)}) {
                        ink(cx - pitch + i, cy + k);
                        ink(cx - pitch + k, cy + i);
                    }
                }
            }
            if (!single) {
                for (int j = 0; j < height; ++j)
                    std::fill_n(pixels.data() + j * width, scale(60), 0x303030);
                ink(scale(21), scale(20));
            }
            auto accepts = [&](bool conflict, bool missingTool) {
                Geometry g{};
                RECT group{};
                Slot lights{};
                if (!single && !scan.find(g)) return false;
                auto hit = [&](int x, int j) {
                    if (j < top) return HTTOP;
                    if (x >= edge) return HTTOPRIGHT;
                    if (conflict && x == scale(18)) return HTCLIENT;
                    if (j >= bottom) return HTCAPTION;
                    if (x >= command || (!missingTool && x >= tool && x < split)) return HTCLIENT;
                    return HTCAPTION;
                };
                return scan.compactViews(g, single, 0, 0, hit, group, lights) &&
                       group.left == command && group.right == edge && group.top == top && group.bottom == bottom &&
                       lights.left == scale(8) && lights.top >= top && lights.top + lights.height() <= bottom &&
                       (single || lights.top + lights.height() <= scale(20));
            };
            if (!accepts(false, false) || accepts(true, false) || accepts(false, true)) {
                std::printf("compact row dpi=%d single=%d failed\n", dpi, single);
                return 99;
            }
            if (!single) {
                const int inset = scale(7), outer = width + 2 * inset;
                std::vector<DWORD> padded(outer * height, 0x555555);
                for (int j = 0; j < height; ++j)
                    std::copy_n(pixels.data() + width * j, width, padded.data() + outer * j + inset);
                Scan zoom{padded.data(), outer, height, dpi};
                auto hit = [&](int x, int j) {
                    if (x < inset || x >= outer - inset) return HTRIGHT;
                    return j < bottom && x >= inset + tool ? HTCLIENT : HTCAPTION;
                };
                Geometry g{};
                RECT group{};
                Slot lights{};
                if (!zoom.find(g, inset) || !zoom.compactViews(g, false, inset, 0, hit, group, lights) ||
                    group.left != command + inset || group.right != outer - inset || group.top ||
                    lights.left != scale(8) || lights.top + lights.height() > scale(20)) return 101;
                ++checks;
            }
            ink(scale(21), cy);
            if (accepts(false, false)) return 100;
            checks += 4;
        }
        {
            const int edge = width - scale(68), cy = scale(16), cx = width - scale(17);
            std::vector<DWORD> pixels(width * height, 0x404a57);
            Scan scan{pixels.data(), width, height, dpi};
            for (int j = scale(10); j < scale(20); ++j) {
                std::fill_n(&pixels[j * width + scale(12)], scale(76), 0xf0f0f0);
                std::fill_n(&pixels[j * width + edge + scale(14)], scale(5), 0xf0f0f0);
            }
            for (int i = -scale(5); i <= scale(5); ++i) {
                pixels[(cy + i) * width + cx + i] = 0xffffff;
                pixels[(cy + i) * width + cx - i] = 0xffffff;
            }
            auto match = [&](int end) {
                Geometry g{};
                Slot lights{};
                RECT label{};
                int shift{};
                return scan.dialogBand([&](int x, int yy) {
                    return x < end && yy >= scale(1) && yy < scale(32) ? HTCAPTION : HTCLIENT;
                }, g, label, lights, shift) && label.right >= scale(88) && label.right + shift < edge &&
                       g.left > edge && lights.left == scale(8);
            };
            if (!match(edge) || match(width)) return 97;
            std::fill_n(pixels.data() + (cy - scale(5)) * width + cx - scale(6), scale(12), 0x404a57);
            for (int j = cy - scale(5); j <= cy + scale(5); ++j)
                std::fill_n(&pixels[j * width + cx - scale(6)], scale(12), 0x404a57);
            if (match(edge)) return 98;
            checks += 3;
        }
        {
            const int tall = scale(56);
            std::vector<DWORD> pixels(width * tall, 0x101010);
            Scan scan{pixels.data(), width, tall, dpi};
            auto mark = [&](int x, int y, int w, int h) {
                for (int i = scale(y); i < scale(y + h); ++i)
                    std::fill(pixels.begin() + i * width + scale(x), pixels.begin() + i * width + scale(x + w), 0xffffff);
            };
            auto crop = [&](int stop) { return scan.webPrefix(0, scale(stop), scale(72), 0x101010); };
            mark(20, 14, 28, 28);
            if (crop(300).right) return 93;
            mark(74, 19, 80, 14);
            mark(270, 10, 140, 36);
            auto prefix = crop(310);
            if (prefix.right < scale(154) || prefix.right + scale(72) >= scale(270)) return 94;
            if (crop(210).right) return 95;
            mark(198, 11, 72, 32);
            if (crop(310).right) return 96;
            checks += 4;
        }
        {
            Scan scan{nullptr, width, height, dpi};
            // The monitor edge can be either side of the client origin.
            for (int edge : {-scale(2), -1, scale(6)}) {
                auto wide = scan.bridgeSlot(scale(4), scale(116), scale(24), edge);
                auto compact = scan.bridgeSlot(scale(4), scale(48), scale(24), edge);
                if (!wide || wide.left - edge != scale(8) || wide.cell != scale(20) ||
                    !compact || compact.left < scale(4) || compact.left + compact.width() > scale(48) - scale(2))
                    return 97;
                ++checks;
            }
            for (int space : {36, 48, 56, 72, 116}) {
                const int margin = scale(4);
                auto slot = scan.bridgeSlot(margin, scale(space), scale(24));
                if (space == 36 ? bool(slot) :
                    !slot || slot.left < margin || slot.left + slot.width() > scale(space) - scale(2) ||
                    slot.cell < scale(12) + 1 || slot.cell > scale(20) ||
                    (space >= 72 && slot.left + slot.center(0) != scale(8) + scale(20) / 2))
                    return 92;
                ++checks;
            }
        }
        {
            std::vector<DWORD> row(width * height, 0x202020);
            Scan band{row.data(), width, height, dpi};
            const int baseline = scale(16), bottom = scale(32), shift = scale(72);
            auto mark = [&](int x, int y, int w, int h) {
                for (int i = scale(y); i < scale(y + h); ++i)
                    std::fill(row.begin() + i * width + scale(x), row.begin() + i * width + scale(x + w), 0xffffff);
            };
            auto prefix = [&](int stop) {
                return band.labelPrefix(0, baseline, bottom, width, shift, 0x202020,
                                        [&](int x, int y) { return x != stop && y == baseline; });
            };
            mark(19, 16, 17, 17);
            if (prefix(-1).right) return 81;
            mark(54, 20, 117, 9);
            mark(300, 8, 140, 32);
            auto crop = prefix(-1);
            if (crop.right < scale(171) || crop.right + shift >= scale(300) ||
                crop.bottom <= scale(33) || prefix(scale(20)).right) return 82;
            // The prefix must be identical when maximization puts a
            // non-visible band above it. Reject a truncated scan instead
            // of assuming the row below the logo has a uniform fill.
            const int hidden = zoom.top;
            std::vector<DWORD> shifted(width * (height + hidden), 0xababab);
            std::copy(row.begin(), row.end(), shifted.begin() + hidden * width);
            auto shiftedCrop = [&](int depth) {
                Scan visible{shifted.data() + hidden * width, width, depth - hidden, dpi};
                return visible.labelPrefix(0, baseline, bottom, width, shift, 0x202020,
                                           [&](int, int y) { return y == baseline; });
            };
            auto full = shiftedCrop(height + hidden);
            if (!EqualRect(&crop, &full) || shiftedCrop(hidden + bottom + scale(7) - 1).right ||
                (dpi == 144 && shiftedCrop(height).right))
                return 84;
            ++checks;
            mark(215, 9, 85, 30);
            if (prefix(-1).right) return 83;
            checks += 4;
        }
        {
            const int center = scale(16), bottom = scale(32), right = scale(182), child = scale(132);
            const int offset = scale(7), move = scale(72);
            std::vector<DWORD> pixels(width * height, 0x202020);
            Scan band{pixels.data(), width, height, dpi};
            auto mark = [&](int a, int b, int c, int d) {
                for (int y = scale(b); y < scale(d); ++y)
                    std::fill_n(pixels.begin() + y * width + offset + scale(a), scale(c) - scale(a), 0xfefefe);
            };
            auto check = [&](int title, int edge, int blockX = -1, int blockY = -1) {
                return band.centeredPrefix(offset, center, bottom, title, edge, move, 0x202020,
                                           [=](int x, int y) { return x != blockX || y != blockY; });
            };
            if (check(child, right).right) return 85;
            mark(20, 9, 31, 24);
            if (check(child, right).right) return 86;
            mark(48, 11, 84, 23);
            auto ok = check(child, right);
            if (ok.left != scale(4) || ok.top != scale(5) || ok.bottom != bottom - scale(3) ||
                ok.right < scale(84) || ok.right + move > right - scale(4) ||
                !check(width - scale(50), width - offset).right) return 87;
            if (check(child, scale(155)).right || check(child, right, child, center).right ||
                check(child, right, scale(50), scale(5)).right ||
                check(child, right, scale(40), bottom - scale(3) - 1).right ||
                check(scale(80), right).right) return 88;
            mark(120, 10, 142, 22);
            if (check(child, right).right) return 89;
            std::fill(pixels.begin(), pixels.end(), 0x202020);
            mark(20, 5, 31, 19);
            mark(48, 11, 84, 23);
            if (check(child, right).right) return 90;
            checks += 11;
        }
        const int pitch = scale(46), cy = scale(17), side = scale(10);
        const int x = width - pitch / 2;
        for (DWORD fill : {0x191919u, 0xfafafau}) {
            const int shadow = scale(28), top = scale(12), reach = scale(14);
            const int a = width - shadow - reach, b = top + reach;
            std::vector<DWORD> pixels(width * height);
            for (int y = top; y < height; ++y)
                std::fill_n(pixels.data() + y * width + shadow, width - 2 * shadow, fill);
            Scan scan{pixels.data(), width, height, dpi};
            Geometry result{};
            Slot slot{};
            if (scan.flutterPanel(result, slot)) return 71;
            DWORD ink = fill ^ 0xffffff;
            for (int i = -side/2; i <= side/2; ++i) {
                pixels[(b+i)*width + a+i] = ink;
                pixels[(b+i)*width + a-i] = ink;
            }
            if (!scan.flutterPanel(result, slot) || abs(result.close.x - a) > 1 ||
                slot.left != shadow + scale(8) || slot.cell != scale(20)) return 72;
            pixels[b*width + shadow + scale(18)] = ink;
            if (scan.flutterPanel(result, slot)) return 73;
            pixels[b*width + shadow + scale(18)] = fill;
            pixels[b*width + a - scale(24)] = ink;
            if (scan.flutterPanel(result, slot)) return 74;
            checks += 4;
            // Taller, non-layered Flutter header. Both controls and a
            // centered label must be present before replacing the close cell.
            for (int spacing : {26, 32, 49}) {
            const int h2 = scale(64), mx = width - shadow - scale(18), my = top + scale(30);
            const int tx = mx - scale(spacing), border = scale(6);
            std::vector<DWORD> toolbar(width * h2);
            for (int y = top; y < h2; ++y)
                std::fill_n(toolbar.data() + y * width + shadow, width - 2 * shadow, fill);
            Scan tools{toolbar.data(), width, h2, dpi};
            for (int i = -side / 2; i <= side / 2; ++i) {
                toolbar[(my+i)*width + mx+i] = ink;
                toolbar[(my+i)*width + mx-i] = ink;
            }
            if (tools.flutterPanel(result, slot, true)) return 101;
            for (int i = -border; i <= border; ++i) {
                toolbar[(my+i)*width + tx-border] = toolbar[(my+i)*width + tx+border] = ink;
                toolbar[(my-border)*width + tx+i] = toolbar[(my+border)*width + tx+i] = ink;
            }
            if (tools.flutterPanel(result, slot, true)) return 102;
            for (int y = my - border; y <= my + border; ++y)
                for (int x0 = width/2 - scale(24); x0 <= width/2 + scale(24); x0 += scale(6))
                    toolbar[y*width+x0] = ink;
            if (!tools.flutterPanel(result, slot, true) || result.close.x != mx || result.close.y != my ||
                result.left <= tx + border || result.right > width - shadow || slot.top + slot.cell/2 != my ||
                slot.left != shadow + scale(8) || result.color != fill) return 103;
            if (tools.flutterPanel(result, slot)) return 104;
            for (auto x0 : {shadow + scale(18), tx, mx - scale(12)}) {
                toolbar[my*width+x0] = ink;
                if (tools.flutterPanel(result, slot, true)) return 105;
                toolbar[my*width+x0] = fill;
            }
            Scan shortBand{toolbar.data(), width, scale(46), dpi};
            if (shortBand.flutterPanel(result, slot, true)) return 106;
            checks += 8;
            }
        }
        for (int count : {2, 3}) {
            std::vector<DWORD> skin(scale(80) * scale(60), 0x529ef8);
            Scan band{skin.data(), scale(80), scale(60), dpi};
            constexpr DWORD colors[]{0xff5f57, 0xfebc2e, 0x28c840};
            auto draw = [&](int radius) {
                std::fill(skin.begin(), skin.end(), 0x529ef8);
                for (int i = 0; i < count; i++)
                    for (int y = -radius; y <= radius; y++)
                        for (int x = -radius; x <= radius; x++)
                            if (x * x + y * y <= radius * radius)
                                skin[(scale(19) + y) * band.width + scale(10 + i * 22) + x] = colors[i];
            };
            std::array<Ink, 3> marks{};
            draw(scale(2));
            if (band.skinDots(marks) != count)
                return 61;
            skin[scale(19) * band.width + scale(20)] = 0x202020;
            if (band.skinDots(marks))
                return 62;
            for (int pitch : {17, 20, 24}) {
                std::fill(skin.begin(), skin.end(), 0x529ef8);
                for (int i = 0; i < count; ++i)
                    for (int y = -1; y <= 1; ++y)
                        for (int x = -1; x <= 1; ++x)
                            skin[(scale(28) + y) * band.width + scale(16 + i * pitch) + x] = colors[i];
                if (band.skinDots(marks) != count) return 113;
                ++checks;
            }
            draw(scale(6));
            if (band.skinDots(marks))
                return 63;
            draw(scale(2));
            skin[scale(12) * band.width + scale(18)] = colors[0];
            if (band.skinDots(marks))
                return 64;
            checks += 4;
        }
        for (DWORD base : {0x202020u, 0xf4f4f4u, 0x0078d4u}) {
            const DWORD ink = base == 0xf4f4f4 ? 0x101010 : 0xffffff;
            {
                const int rows = scale(54), y = scale(32), close = width - y, m = close - scale(38);
                const int t = y - scale(15), b = y + scale(15), l = m - scale(15), r = close + scale(15);
                std::vector<DWORD> pixels(width * rows, base);
                const Scan scan{pixels.data(), width, rows, dpi};
                auto hit = [&](int x, int yy) {
                    return x >= l && x < r && yy >= t && yy < b ? HTCLIENT : HTCAPTION;
                };
                for (int i = -scale(6); i <= scale(6); ++i) {
                    pixels[(y + i) * width + close + i] = ink;
                    pixels[(y + i) * width + close - i] = ink;
                    pixels[y * width + m + i] = ink;
                }
                Geometry g{};
                if (!scan.webPair(g, hit) || g.left != l || g.right != r || g.top != t || g.bottom != b ||
                    abs(g.close.x - close) > 1 || abs(g.minimize.x - m) > 1)
                    return 80;
                if (scan.webPair(g, [&](int x, int yy) { return x < l ? HTCLIENT : hit(x, yy); }) ||
                    scan.webPair(g, [&](int x, int yy) { return yy >= b ? HTCLIENT : hit(x, yy); }) ||
                    scan.webPair(g, [&](int x, int yy) { return abs(x - (m + close) / 2) < scale(3) ? HTCAPTION : hit(x, yy); }))
                    return 81;
                pixels[y * width + (m + close) / 2] = ink;
                if (scan.webPair(g, hit))
                    return 82;
                pixels[y * width + (m + close) / 2] = base;
                const int start = scale(10), stop = start + scale(16);
                auto clear = [&](int x, int yy) { return yy >= start && yy < stop && x < scale(50); };
                pixels[start * width + scale(8)] = ink;
                auto slot = scan.leading(0, y, clear, 2, 0, true, true);
                if (!slot || slot.left != scale(8) || slot.top != start || slot.cell != scale(20))
                    return 83;
                pixels[(start + scale(8)) * width + scale(18)] = ink;
                if (scan.leading(0, y, clear, 2, 0, true, true))
                    return 84;
                checks += 7;
            }
            {
                std::vector<DWORD> dib(width * height, base);
                const int inset = scale(7);
                const Scan scan{dib.data(), width, height, dpi};
                const auto drag = [](int, int) { return true; };
                const auto wide = scan.leading(inset, cy, drag);
                const auto framed = scan.leading(inset, cy, drag, 3, -scale(2));
                if (!framed || framed.left + scale(2) != wide.left || framed.cell != wide.cell)
                    return 98;
                {
                    // A split pane's logo starts immediately below the drag band.
                    const int top = scale(6), stop = top + scale(16);
                    auto thin = [&](int x, int y) { return x >= scale(6) && y >= top && y < stop; };
                    auto band = scan.leading(0, scale(32), thin, 3, 0, true, true);
                    if (!band || band.top != top || band.height() != scale(16) || band.cell != scale(20) ||
                        band.left != scale(8) || band.height() < 2 * scan.inkHalf() ||
                        scan.leading(0, scale(32), thin, 3, 0, true) ||
                        scan.leading(0, scale(32), [&](int x,int y){ return thin(x,y) && y > top; }, 3, 0, true, true))
                        return 78;
                    dib[(stop-1)*width + scale(20)] = ink;
                    if (scan.leading(0, scale(32), thin, 3, 0, true, true))
                        return 79;
                    dib[(stop-1)*width + scale(20)] = base;
                    checks += 4;
                }
                const auto narrow = scan.leading(inset, cy, [&](int x, int) { return x < scale(56); });
                const auto blocked = scan.leading(inset, cy, [&](int x, int) { return x < scale(47); });
                const auto edge = scan.leading(inset, cy, [&](int, int y) { return y >= scale(12); });
                if (!wide || wide.cell != scale(20) || wide.top + wide.cell / 2 != cy || !narrow ||
                    narrow.cell != scale(16) || blocked || edge)
                    return 2;
                const auto snug = scan.leading(inset, cy, [&](int x, int) { return x < scale(62); });
                if (!snug || !snug.trim || snug.cell != scale(20) || snug.left + snug.width() > scale(62) ||
                    snug.center(0) < scan.inkHalf() || snug.width() - snug.center(2) < scan.inkHalf() ||
                    wide.left + wide.center(0) != scale(8) + scale(20) / 2)
                    return 33;
                auto menu = [&](int x, int) { return x >= scale(118); };
                const int shift = scale(72), guard = scale(4), end = scale(34);
                const int boundary = scale(118) + 2 * guard + shift;
                if (scan.leading(inset, cy, menu) ||
                    scan.seam(inset, cy, end, boundary, shift, menu) != scale(118) + guard ||
                    scan.seam(inset, cy, end, boundary - 1, shift, menu) ||
                    scan.seam(inset, cy, end, width, shift, menu))
                    return 30;
                dib[width * cy + inset + scale(152)] = ink;
                if (scan.seam(inset, cy, end, boundary, shift, menu))
                    return 31;
                dib[width * cy + inset + scale(152)] = base;
                if (scan.seam(inset, cy, end, boundary, shift,
                              [&](int x, int y) { return menu(x, y) && x != scale(152); }))
                    return 32;
                checks += 13;
                for (int j = 0; j < height; ++j)
                    std::fill_n(dib.data() + width * j + inset, j < scale(22) ? scale(70) : scale(30), ink);
                const auto above = scan.leading(inset, scale(32), [&](int, int y) { return y >= scale(5); });
                if (!above || above.top + above.cell > scale(22) || above.cell != scale(16))
                    return 3;
                ++checks;
                for (int j = 0; j < height; ++j)
                    dib[width * j + inset + scale(16)] = base;
                if (scan.leading(inset, cy, drag) || scan.leading(-1, cy, drag))
                    return 4;
                checks += 2;
            }
            // Native icon in front of a live tab. The mask must fit before
            // the client boundary, preserve resizing, and reject an extra mark.
            {
                std::vector<DWORD> dib(width * height, base);
                const Scan scan{dib.data(), width, height, dpi};
                const int start = scale(6), end = scale(40), center = scale(24);
                auto hit = [&](int x, int) {
                    return x < start                           ? HTLEFT
                           : x >= end                          ? HTCLIENT
                           : (x >= scale(16) && x < scale(32)) ? HTSYSMENU
                                                               : HTCAPTION;
                };
                int box = 0;
                DWORD color = 0;
                auto test = [&] { return scan.iconCell(0, cy, end, true, hit, box, color); };
                if (test())
                    return 20;
                for (int y = scale(16); y < scale(32); ++y)
                    std::fill(dib.begin() + width * y + scale(17), dib.begin() + width * y + scale(31), ink);
                auto slot = test();
                if (!slot || slot.left < start || slot.left + slot.width() > end || box < scale(15) || color != base ||
                    slot.top > scale(16) || slot.top + box < scale(32))
                    return 21;
                if (scan.iconCell(
                        0, cy, end, true, [](int, int) { return HTCAPTION; }, box, color) ||
                    scan.iconCell(
                        0, cy, end, true, [&](int x, int y) { return x == center ? HTCLIENT : hit(x, y); }, box,
                        color) ||
                    scan.iconCell(0, cy, scale(28), true, hit, box, color))
                    return 22;
                dib[scale(10) * width + scale(10)] = ink;
                if (test())
                    return 23;
                dib[scale(10) * width + scale(10)] = base;
                const int available = 3 * scale(20) - 2 * (scale(20) / 2 - scan.inkHalf());
                auto compact = scan.iconCell(
                    0, cy, start + available, true, [&](int x, int y) { return x < end ? hit(x, y) : HTCAPTION; }, box,
                    color);
                if (!compact || compact.cell != scale(20) || compact.width() != available ||
                    compact.center(1) - compact.center(0) != scale(20) || compact.center(0) < scan.inkHalf())
                    return 36;
                checks += 7;
            }
            // Web captions with contiguous command cells need a real
            // drag-to-command boundary and a distinct content area below.
            {
                const int cell = scale(40), y = cell / 2, left = width - 3 * cell;
                Geometry g{};
                g.left = left;
                g.right = width;
                g.pitch = cell;
                g.minimize.x = left + y;
                g.zoom.x = g.minimize.x + cell;
                g.close.x = g.zoom.x + cell;
                const Scan scan{nullptr, width, height, dpi};
                for (int variant = 0; variant < 5; ++variant) {
                    RECT r{};
                    auto hit = [&](int x, int yy) {
                        if (yy < scale(5))
                            return HTTOP;
                        if (x >= width - scale(5))
                            return HTRIGHT;
                        if (x < left && (yy < cell || variant == 1) && variant != 2)
                            return HTCAPTION;
                        if (variant == 3 && x >= g.zoom.x - scale(5) && x < g.zoom.x + scale(5))
                            return HTMAXBUTTON;
                        if (variant == 4 && x == left && yy == y)
                            return HTCAPTION;
                        return HTCLIENT;
                    };
                    bool found = scan.contiguous(g, 0, y, hit, r);
                    if (found != (variant == 0) || (found && (r.left != left || r.top != scale(5) ||
                                                              r.right != width - scale(5) || r.bottom != cell)))
                        return 7;
                    ++checks;
                }
            }
            // A single X in the upper corner with no space for three
            // buttons must still fit in the original row. Reject a slash.
            for (bool complete : {false, true}) {
                std::vector<DWORD> dib(width * height, base);
                int y = scale(20), x0 = width - y;
                for (int j = 0; j < side; ++j) {
                    auto row = (y + j - side / 2) * width + x0 - side / 2;
                    dib[row + j] = ink;
                    if (complete)
                        dib[row + side - j - 1] = ink;
                }
                const Scan scan{dib.data(), width, height, dpi};
                Geometry g{};
                if (scan.closeOnly(g) != complete)
                    return 5;
                auto leading = [&](int xx, int) { return xx < scale(32); };
                if (scan.leading(0, y, leading) || !scan.leading(0, y, leading, 1))
                    return 6;
                checks += 2;
            }
            // The optional tray action is shorter than minimize. A missing
            // tray mark or two identical dashes is ambiguous and must fail.
            for (int spacing : {22, 33, 56, 72})
                for (int sample = 0; sample < 3; ++sample) {
                    const int narrow = scale(255);
                    std::vector<DWORD> dib(narrow * height, base);
                    const int right = narrow - (spacing == 33 ? scale(19) : scale(spacing) / 2);
                    const int mid = right - scale(spacing), tray = mid - scale(spacing == 33 ? 30 : spacing);
                    const int y = scale(14), baseLine = y + scale(4);
                    for (int j = 0; j < side; ++j) {
                        int d = j - side / 2;
                        dib[(y + d) * narrow + right + d] = ink;
                        dib[(y + d) * narrow + right + side - 1 - j - side / 2] = ink;
                        dib[baseLine * narrow + mid + d] = ink;
                        if (sample == 2 || (sample == 0 && j < scale(5)))
                            dib[baseLine * narrow + tray + j - scale(5) / 2] = ink;
                    }
                    Geometry measured{};
                    bool detected = Scan{dib.data(), narrow, height, dpi}.fixedPair(measured);
                    if (detected != (sample == 0) ||
                        (detected &&
                         (measured.left <= tray + scale(3) || measured.left >= mid - side / 2 || measured.color != base))) {
                        std::printf("Fixed pair failed dpi %d sample %d detected %d\n", dpi, sample, detected);
                        return 1;
                    }
                    ++checks;
                }
            for (int example = 0; example != 8; ++example) {
                std::vector<DWORD> dib(width * height, base);

                if (example == 1)
                    for (int y = 0; y < scale(34); ++y)
                        std::fill_n(&dib[y * width + width - pitch], pitch, 0xe81123);
                if (example == 2)
                    dib[cy * width + scale(20)] = ink;
                for (int i = 0; i < side; ++i) {
                    const int dx = i - side / 2;
                    const int a = x + dx, b = a - pitch, c = b - pitch;
                    const int top = cy - side / 2;
                    if (example != 3)
                        dib[cy * width + c] = ink;
                    if (example != 4) {
                        dib[top * width + b] = dib[(top + side - 1) * width + b] = ink;
                        dib[(top + i) * width + x - pitch - side / 2] = ink;
                        dib[(top + i) * width + x - pitch - side / 2 + side - 1] = ink;
                    }
                    if (example != 5) {
                        dib[(top + i) * width + a] = ink;
                        if (example != 6)
                            dib[(top + side - i - 1) * width + a] = ink;
                    }
                    if (example == 7 && i % 3 != 0)
                        dib[cy * width + c] = base;
                }
                Geometry result{};
                bool found = Scan{dib.data(), width, height, dpi}.find(result);
                if (found != (example < 3) || (found && (result.vacant != (example != 2) || result.color != base ||
                                                         abs(result.pitch - pitch) > 1))) {
                    std::printf("Failed dpi %d base %lx example %d found %d\n", dpi, base, example, found);
                    std::printf("vacant %d color %lx pitch %d vs %d centers %d,%d,%d\n", result.vacant, result.color,
                                result.pitch, pitch, result.minimize.x, result.zoom.x, result.close.x);
                    return 1;
                }
                ++checks;
            }
        }
    }
    std::printf("Passed %d layout checks\n", checks);
}
