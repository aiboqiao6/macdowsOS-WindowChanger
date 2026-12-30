#pragma once
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <span>
#include <new>
#include <vector>
#include "caption-geometry.h"
#include "protocol.h"

namespace styler::chrome {
inline constexpr unsigned FullCaptionRoles = 0b111;
inline constexpr int CaptionButtonDiameter = 12;
inline constexpr int CaptionButtonSpacing = 20;
inline constexpr int CaptionButtonLeadingInset = 12;

inline RECT CaptionButtonBounds(const RECT &slot, UINT dpi, int ordinal) {
    const int diameter = MulDiv(CaptionButtonDiameter, dpi, 96);
    const LONG x = slot.left + MulDiv(CaptionButtonLeadingInset + ordinal * CaptionButtonSpacing, dpi, 96);
    const LONG y = slot.top + (slot.bottom - slot.top - diameter) / 2;
    return {x, y, x + diameter, y + diameter};
}

// Window coordinates, inferred only from public HWND geometry and the host's
// own hit tests. No executable names, framework classes or private ABIs.
struct OriginalTitleLayout {
    RECT applicationButtonArea{};
    unsigned applicationRoles{};
};
// Geometry discovery runs on the owning GUI thread. Call the current public
// WndProc through USER32 (including ANSI thunks and the full subclass chain),
// rather than routing every read-only pixel probe through thread message hooks.
// Never cache a procedure across callbacks: an application may subclass or
// destroy its HWND from inside the hit-test handler.
inline LRESULT ProbeOriginalTitle(HWND window, POINT point) {
    const auto procedure = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window, GWLP_WNDPROC));
    return procedure ? CallWindowProcW(procedure, window, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y)) : HTERROR;
}

// An explicit window region can clip an otherwise full-client child out of
// the caption. Only rely on same-thread geometry observed by the title hook.
inline bool ChildRegionExcludesCaption(HWND child, HWND root, const RECT &rect, const RECT &outer,
                                       std::span<const RECT> strips) {
    const auto context = GetWindowDpiAwarenessContext(root);
    if (!context || !AreDpiAwarenessContextsEqual(context, GetWindowDpiAwarenessContext(child)) ||
        !AreDpiAwarenessContextsEqual(context, GetThreadDpiAwarenessContext()) ||
        GetWindowThreadProcessId(root, nullptr) != GetCurrentThreadId() ||
        GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() ||
        (GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_LAYOUTRTL))
        return false;

    const auto region = CreateRectRgn(0, 0, 0, 0);
    if (!region)
        return false;
    const bool excluded =
        GetWindowRgn(child, region) != ERROR && std::none_of(strips.begin(), strips.end(), [&](RECT strip) {
            OffsetRect(&strip, outer.left - rect.left, outer.top - rect.top);
            return RectInRegion(region, &strip) != FALSE;
        });
    DeleteObject(region);
    return excluded;
}

// Ignore the root's visibility during preparation. Intermediate parents
// constrain a descendant to their client rectangles, even on other threads.
inline bool TitleAncestorsExcludeArea(HWND child, HWND root, HWND preparingChild, RECT area) {
    bool excluded{};
    const auto context = GetWindowDpiAwarenessContext(root);
    auto ancestor = GetAncestor(child, GA_PARENT);
    if (ancestor == root)
        return false;
    constexpr LONG_PTR independentlyComposed = WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP;
    const auto thread = GetCurrentThreadId();
    const auto hasOrdinaryClip = [&](HWND member) {
        return member != preparingChild && GetWindowThreadProcessId(member, nullptr) == thread &&
               !(GetWindowLongPtrW(member, GWL_EXSTYLE) & (independentlyComposed | WS_EX_LAYOUTRTL));
    };
    bool canUseRegion =
        context && AreDpiAwarenessContextsEqual(context, GetWindowDpiAwarenessContext(child)) && hasOrdinaryClip(child);
    for (unsigned depth = 0; ancestor && depth < 64; ++depth, ancestor = GetAncestor(ancestor, GA_PARENT)) {
        if (ancestor == root)
            return excluded;
        const auto style = GetWindowLongPtrW(ancestor, GWL_STYLE);
        if (!(style & WS_CHILD))
            return false;
        if (ancestor != preparingChild && !(style & WS_VISIBLE))
            excluded = true;
        if (excluded)
            continue;
        if (ancestor == preparingChild || !context ||
            !AreDpiAwarenessContextsEqual(context, GetWindowDpiAwarenessContext(ancestor))) {
            canUseRegion = false;
            continue;
        }
        RECT client{};
        if (GetScreenClientRect(ancestor, client) && !IntersectRect(&area, &area, &client)) {
            excluded = true;
            continue;
        }
        // An ordinary child is clipped by its ancestor's window region as well
        // as its client rectangle. Recheck the region on each layout scan.
        canUseRegion = canUseRegion && hasOrdinaryClip(ancestor);
        RECT bounds{};
        if (canUseRegion && GetWindowRect(ancestor, &bounds) &&
            ChildRegionExcludesCaption(ancestor, root, bounds, {}, {&area, 1}))
            excluded = true;
    }
    return false;
}

// A client renderer can advertise caption commands through WM_NCHITTEST.
// An incomplete or ambiguous group still owns its original title position.
struct ApplicationCaptionGroup {
    RECT bounds{};
    bool reported{};
    unsigned roles{};
    std::vector<RECT> mask;
    bool composed{};
    HWND child{};
};

inline bool AddCaptionMaskRow(std::span<RECT> strips, size_t &count, RECT &bounds, const RECT &row) {
    const auto end = strips.begin() + count;
    const auto match = std::find_if(strips.begin(), end, [&row](const RECT &strip) {
        return strip.bottom == row.top && strip.left == row.left && strip.right == row.right;
    });
    if (match != end)
        match->bottom = row.bottom;
    else {
        if (count == strips.size())
            return false;
        strips[count++] = row;
    }
    UnionRect(&bounds, &bounds, &row);
    return true;
}

inline unsigned ExpectedApplicationCaptionRoles(LONG_PTR style) {
    constexpr auto bothBoxes = WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    if (!(style & WS_SYSMENU) && (style & bothBoxes) != bothBoxes)
        return 0;
    return 1u | ((style & WS_MINIMIZEBOX) ? 0b010u : 0u) | ((style & WS_MAXIMIZEBOX) ? 0b100u : 0u);
}

// A disabled layered composition child with mouse pass-through does not
// own the hit regions its parent reports. Descendants are still enumerated.
inline bool IsPassiveCaptionRenderer(LONG_PTR style, LONG_PTR extended) {
    constexpr auto base = WS_CHILD | WS_DISABLED;
    constexpr auto layered = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP;
    return (style & base) == base && (extended & layered) == layered;
}

inline int CaptionCommandIndex(LRESULT hit) {
    switch (hit) {
    case HTCLOSE:
        return 0;
    case HTMINBUTTON:
        return 1;
    case HTMAXBUTTON:
        return 2;
    default:
        return -1;
    }
}

template <class HitTest>
bool CaptionChildrenMatch(HWND window, const RECT &outer, const RECT &bounds, std::span<const RECT> strips,
                          HWND preparingChild, HitTest &parentHit, unsigned &probes) {
    struct ValidatedChild {
        HWND window, parent;
        RECT rect;
        LONG_PTR style, extended;
    };
    struct ChildCheck {
        RECT screenBounds, outer;
        HWND root, preparing;
        DWORD thread;
        std::span<const RECT> strips;
        HitTest &parentHit;
        unsigned &probes;
        unsigned visited{};
        bool blocked{};
        std::array<ValidatedChild, 512> validated;
        size_t count{};

        bool CoversStrip(const RECT &rect) const {
            return std::any_of(strips.begin(), strips.end(), [&](RECT strip) {
                OffsetRect(&strip, outer.left, outer.top);
                RECT overlap{};
                return IntersectRect(&overlap, &strip, &rect) != FALSE;
            });
        }

        bool ReadRelevant(HWND child, ValidatedChild &current) {
            current.window = child;
            current.style = GetWindowLongPtrW(child, GWL_STYLE);
            if (child != preparing && !(current.style & WS_VISIBLE))
                return false;
            current.extended = GetWindowLongPtrW(child, GWL_EXSTYLE);
            if (IsPassiveCaptionRenderer(current.style, current.extended))
                return false;
            if (!GetWindowRect(child, &current.rect)) {
                blocked = true;
                return false;
            }
            RECT overlap{};
            if (!IntersectRect(&overlap, &current.rect, &screenBounds) || !CoversStrip(current.rect) ||
                TitleAncestorsExcludeArea(child, root, preparing, overlap) ||
                (child != preparing && ChildRegionExcludesCaption(child, root, current.rect, outer, strips)))
                return false;
            current.parent = GetParent(child);
            return true;
        }
    } check{bounds, outer,     window, preparingChild, GetWindowThreadProcessId(window, nullptr),
            strips, parentHit, probes};
    OffsetRect(&check.screenBounds, outer.left, outer.top);
    EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            auto &check = *reinterpret_cast<ChildCheck *>(parameter);
            const auto block = [&]() -> BOOL {
                check.blocked = true;
                return FALSE;
            };
            if (++check.visited > 512)
                return block();
            ValidatedChild current{};
            if (!check.ReadRelevant(child, current))
                return !check.blocked;
            if (!(current.extended & WS_EX_TRANSPARENT) || (current.extended & WS_EX_LAYERED) ||
                check.thread != GetCurrentThreadId() || GetWindowThreadProcessId(child, nullptr) != check.thread)
                return block();

            // A pass-through child can mirror the original root hit. Validate
            // all pixels that the proposed surface would intercept.
            for (auto strip : check.strips) {
                OffsetRect(&strip, check.outer.left, check.outer.top);
                RECT joint{};
                if (!IntersectRect(&joint, &strip, &current.rect))
                    continue;
                for (LONG y = joint.top; y < joint.bottom; ++y)
                    for (LONG x = joint.left; x < joint.right; ++x) {
                        if (check.probes > 65534)
                            return block();
                        check.probes += 2;
                        const POINT point{x, y};
                        const auto expected = check.parentHit(point);
                        if (expected == HTERROR || !IsWindow(child))
                            return block();
                        const auto hit = ProbeOriginalTitle(child, point);
                        if (hit != HTTRANSPARENT && hit != expected)
                            return block();
                    }
            }
            RECT after{};
            if (!GetWindowRect(child, &after) || !EqualRect(&current.rect, &after) ||
                GetParent(child) != current.parent || GetWindowLongPtrW(child, GWL_STYLE) != current.style ||
                GetWindowLongPtrW(child, GWL_EXSTYLE) != current.extended)
                return block();
            check.validated[check.count++] = current;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&check));
    if (check.blocked || !check.count)
        return !check.blocked;
    // Original hit callbacks can expose any sibling or add a new one. Scan
    // the resulting layout without calling application hit handlers again.
    check.visited = 0;
    EnumChildWindows(
        window,
        [](HWND child, LPARAM parameter) -> BOOL {
            auto &check = *reinterpret_cast<ChildCheck *>(parameter);
            if (++check.visited > 512) {
                check.blocked = true;
                return FALSE;
            }
            ValidatedChild current{};
            if (!check.ReadRelevant(child, current))
                return !check.blocked;
            const auto validated = std::span(check.validated).first(check.count);
            check.blocked = std::none_of(validated.begin(), validated.end(), [&](const ValidatedChild &before) {
                return before.window == current.window && before.parent == current.parent &&
                       EqualRect(&before.rect, &current.rect) && before.style == current.style &&
                       before.extended == current.extended && GetWindowThreadProcessId(child, nullptr) == check.thread;
            });
            return !check.blocked;
        },
        reinterpret_cast<LPARAM>(&check));
    return !check.blocked;
}

// DWM provides this rectangle in the window's own frame coordinates.
// With a DPI-unaware HWND the compositor can scale that frame separately.
// Callers read the outer rectangle in the target's DPI context.
inline bool ReadComposedCaptionScreenBounds(HWND window, const RECT &outer, RECT &bounds) {
    RECT reported{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_CAPTION_BUTTON_BOUNDS, &reported, sizeof(reported))) ||
        IsRectEmpty(&reported))
        return false;
    OffsetRect(&reported, outer.left, outer.top);
    return IntersectRect(&bounds, &reported, &outer) != FALSE;
}

inline bool MatchesComposedCaptionBounds(HWND window, const RECT &outer, const RECT &bounds, unsigned confirmedRoles) {
    BOOL rendering{};
    RECT system{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_NCRENDERING_ENABLED, &rendering, sizeof(rendering))) || !rendering ||
        !ReadComposedCaptionScreenBounds(window, outer, system))
        return false;
    auto observed = bounds;
    OffsetRect(&observed, outer.left, outer.top);
    constexpr LONG rounding = 2;
    if (observed.left >= system.left - rounding && observed.top >= system.top - rounding &&
        observed.right <= system.right + rounding && observed.bottom <= system.bottom + rounding)
        return true;

    // The invisible maximized border can put the frame-relative DWM range
    // at a different origin from the actual caption hits. Require exact
    // screen bounds from USER32 and compositor confirmation of every role.
    if (!confirmedRoles || !IsZoomed(window))
        return false;
    TITLEBARINFOEX metadata{sizeof(metadata)};
    DefWindowProcW(window, WM_GETTITLEBARINFOEX, 0, reinterpret_cast<LPARAM>(&metadata));
    RECT commands{};
    constexpr int indices[]{5, 2, 3};
    for (size_t role = 0; role < std::size(indices); ++role) {
        if (!(confirmedRoles & (1u << role)))
            continue;
        const auto index = indices[role];
        if ((metadata.rgstate[index] & STATE_SYSTEM_INVISIBLE) || IsRectEmpty(&metadata.rgrect[index]))
            return false;
        UnionRect(&commands, &commands, &metadata.rgrect[index]);
    }
    return EqualRect(&commands, &observed) != FALSE;
}

struct CaptionCommandChild {
    HWND window{};
    RECT bounds{};
};

inline bool CaptionCommandChildUncovered(HWND root, const CaptionCommandChild &source, const RECT &mask) {
    unsigned visited{};
    for (auto child = GetWindow(root, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (++visited > 512)
            return false;
        if (child == source.window) {
            RECT current{};
            return GetParent(child) == root && GetWindowThreadProcessId(child, nullptr) == GetCurrentThreadId() &&
                   (GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) && GetWindowRect(child, &current) &&
                   EqualRect(&source.bounds, &current);
        }
        const auto style = GetWindowLongPtrW(child, GWL_STYLE);
        if (!(style & WS_VISIBLE) || IsPassiveCaptionRenderer(style, GetWindowLongPtrW(child, GWL_EXSTYLE)))
            continue;
        RECT rect{}, overlap{};
        if (!GetWindowRect(child, &rect) || IntersectRect(&overlap, &rect, &mask))
            return false;
    }
    return false;
}

template <class HitTest>
ApplicationCaptionGroup FindApplicationCaptionGroup(HWND window, const RECT &band, const OriginalTitleLayout &previous,
                                                    HitTest hitTest, HWND preparingChild = nullptr,
                                                    unsigned *stage = nullptr, bool allowComposed = false,
                                                    bool preparingPresentation = false,
                                                    const CaptionCommandChild *source = nullptr) {
    const auto report = [stage](unsigned value) {
        if (stage)
            *stage = value;
    };
    report(1);
    constexpr auto captionStyles = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE) & captionStyles;
    const auto expectedRoles = ExpectedApplicationCaptionRoles(style);
    RECT outer{}, client{};
    const auto dpi = GetDpiForWindow(window);
    if (!dpi || !GetWindowRect(window, &outer) || !GetScreenClientRect(window, client))
        return {};
    OffsetRect(&client, -outer.left, -outer.top);
    RECT area{};
    if (!IntersectRect(&area, &client, &band) || outer.left < std::numeric_limits<short>::min() ||
        outer.right - 1 > std::numeric_limits<short>::max() || outer.top < std::numeric_limits<short>::min() ||
        outer.bottom - 1 > std::numeric_limits<short>::max())
        return {};
    RECT childArea{};
    if (source) {
        childArea = source->bounds;
        OffsetRect(&childArea, -outer.left, -outer.top);
        if (!IntersectRect(&area, &area, &childArea))
            return {};
    } else {
        // Root commands can extend across the host's logical client inset.
        area.left = 0;
        area.right = outer.right - outer.left;
    }

    report(3);
    unsigned probes{};
    bool invalid{};
    const auto roleAt = [&](LONG x, LONG y) {
        if (invalid || probes == 65536) {
            invalid = true;
            return -1;
        }
        ++probes;
        const auto hit = hitTest(POINT{outer.left + x, outer.top + y});
        invalid = hit == HTERROR;
        return CaptionCommandIndex(hit);
    };

    const auto &previousBounds = previous.applicationButtonArea;
    const auto previousRoles = previous.applicationRoles;
    POINT anchor{previousBounds.left + (previousBounds.right - previousBounds.left) / 2,
                 previousBounds.top + (previousBounds.bottom - previousBounds.top) / 2};
    int role = previousRoles && PtInRect(&area, anchor) ? roleAt(anchor.x, anchor.y) : -1;
    const LONG height = area.bottom - area.top;
    const LONG step = std::max<LONG>(MulDiv(12, dpi, 96), (area.right - area.left + 127) / 128);
    for (LONG y : {area.top + height / 2, area.top + height / 4, area.bottom - 1 - height / 4}) {
        if (role >= 0 || invalid)
            break;
        for (LONG x = area.right - 1;; x = std::max(area.left, x - step)) {
            role = roleAt(x, y);
            if (role >= 0) {
                anchor = {x, y};
                break;
            }
            if (invalid || x == area.left)
                break;
        }
    }
    if (role < 0)
        return {};

    report(4);
    const ApplicationCaptionGroup partial{{}, true};
    // A command run can be wider than the system defaults. The probe
    // budget above bounds work even if the application never ends a run.
    const LONG searchLeft = area.left, searchRight = area.right;

    // Learn the order and geometry of the commands on the anchor row.
    // Other hits may separate commands, but each command must be one run.
    std::array<int, 3> rank{-1, -1, -1};
    std::array<RECT, 3> centers{};
    int nextRank = 0;
    unsigned roles{};
    LONG left = searchRight, right = searchLeft;
    for (LONG x = searchLeft; x < searchRight; ++x) {
        const int current = roleAt(x, anchor.y);
        if (invalid)
            return partial;
        if (current < 0)
            continue;
        auto &center = centers[current];
        if (rank[current] < 0) {
            rank[current] = nextRank++;
            roles |= 1u << current;
            center = {x, anchor.y, x, anchor.y + 1};
        }
        if (center.right != x)
            return partial;
        center.right = x + 1;
        left = std::min(left, x);
        right = x + 1;
    }
    if (!roles)
        return partial;
    // The title style corroborates a smaller group. Keep an existing full
    // group when the app still reports its disabled commands after a style change.
    if (roles != expectedRoles && !(roles == FullCaptionRoles && roles == previousRoles))
        return partial;
    const bool hasSystemCaption = !source && (style & (WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU);
    unsigned composedRoles{};
    if (hasSystemCaption) {
        for (int command = 0; command < 3; ++command) {
            if (rank[command] < 0)
                continue;
            const auto &run = centers[command];
            const LONG center = run.left + (run.right - run.left) / 2;
            LRESULT hit{};
            if (DwmDefWindowProc(window, WM_NCHITTEST, 0, MAKELPARAM(outer.left + center, outer.top + anchor.y),
                                 &hit) &&
                CaptionCommandIndex(hit) == command) {
                composedRoles |= 1u << command;
                if (!allowComposed)
                    break;
            }
        }
        if (composedRoles && (!allowComposed || composedRoles != roles)) {
            report(2);
            return {};
        }
    }

    report(5);
    const LONG fringe = MulDiv(12, dpi, 96);
    const LONG scanLeft = std::max(area.left, left - fringe);
    const LONG scanRight = std::min(area.right, right + fringe);
    std::array<RECT, 64> strips{};
    std::array<RECT, 3> lastRuns{};
    size_t count{};
    RECT bounds{};
    LONG scanBottom = area.bottom;
    const LONG bottomLimit = source ? childArea.bottom : client.bottom;
    for (LONG y = area.top; y < scanBottom; ++y) {
        std::array<RECT, 3> runs{};
        int lastRank = -1;
        for (LONG x = scanLeft; x < scanRight; ++x) {
            const int current = roleAt(x, y);
            if (invalid)
                return partial;
            if (current < 0)
                continue;
            if (rank[current] < 0 || lastRank > rank[current])
                return partial;
            auto &run = runs[rank[current]];
            if (rank[current] != lastRank)
                run = {x, y, x, y + 1};
            if (run.right != x)
                return partial;
            run.right = x + 1;
            lastRank = rank[current];
        }
        if (lastRank < 0)
            continue;
        RECT merged{};
        for (int index = 0; index <= lastRank; ++index) {
            const auto &run = runs[index];
            if (IsRectEmpty(&run))
                continue;
            auto &last = lastRuns[index];
            if ((!IsRectEmpty(&last) && (last.bottom != y || last.right <= run.left || last.left >= run.right)) ||
                (run.left == scanLeft && scanLeft > area.left && roleAt(scanLeft - 1, y) >= 0) ||
                (run.right == scanRight && scanRight < area.right && roleAt(scanRight, y) >= 0))
                return partial;
            last = run;
            // Keep gaps between commands transparent to both paint and input.
            if (IsRectEmpty(&merged))
                merged = run;
            else if (merged.right == run.left)
                merged.right = run.right;
            else {
                if (!AddCaptionMaskRow(strips, count, bounds, merged))
                    return partial;
                merged = run;
            }
        }
        if (!AddCaptionMaskRow(strips, count, bounds, merged))
            return partial;
        // Extend discovery only while commands still reach the provisional
        // bottom of the original title band.
        if (y + 1 == scanBottom && scanBottom < bottomLimit)
            ++scanBottom;
    }
    report(6);
    if (invalid || !count)
        return partial;
    for (LONG x = bounds.left; x < bounds.right; ++x)
        if ((bounds.top > 0 && roleAt(x, bounds.top - 1) >= 0) ||
            (bounds.bottom < outer.bottom - outer.top && roleAt(x, bounds.bottom) >= 0))
            return partial;
    if (invalid)
        return partial;

    report(7);
    // Once the compositor confirms these commands, child client content
    // behind the system button area cannot claim the same caption pixels.
    // During the startup cloak, the application's exact hit map must still
    // corroborate the compositor range before using it in that way.
    const bool pendingSystem = preparingPresentation && roles == expectedRoles && IsWindowVisible(window);
    const bool composed = hasSystemCaption && allowComposed && (composedRoles == roles || pendingSystem) &&
                          MatchesComposedCaptionBounds(window, outer, bounds, composedRoles == roles ? roles : 0);
    if (composedRoles && !composed) {
        report(2);
        return {};
    }

    report(8);
    const auto commandHit = [&](POINT point) -> LRESULT {
        const auto hit = hitTest(point);
        return CaptionCommandIndex(hit) >= 0 ? hit : HTERROR;
    };
    const auto inputOwner = source ? source->window : window;
    if (!composed &&
        !CaptionChildrenMatch(inputOwner, outer, bounds, {strips.data(), count}, preparingChild, commandHit, probes))
        return partial;
    if (source) {
        report(32);
        RECT visible = bounds;
        OffsetRect(&visible, outer.left, outer.top);
        if (!CaptionCommandChildUncovered(window, *source, visible))
            return partial;
    }

    report(9);
    RECT outerAfter{}, clientAfter{};
    if (!GetWindowRect(window, &outerAfter) || !EqualRect(&outer, &outerAfter) ||
        !GetScreenClientRect(window, clientAfter) || GetDpiForWindow(window) != dpi ||
        (GetWindowLongPtrW(window, GWL_STYLE) & captionStyles) != style)
        return partial;
    OffsetRect(&clientAfter, -outerAfter.left, -outerAfter.top);
    if (!EqualRect(&client, &clientAfter))
        return partial;
    ApplicationCaptionGroup result{bounds, true, roles, {}, composed, source ? source->window : nullptr};
    if (count > 1) {
        try {
            result.mask.assign(strips.begin(), strips.begin() + count);
        } catch (const std::bad_alloc &) {
            return partial;
        }
    }
    report(10);
    return result;
}

} // namespace styler::chrome
