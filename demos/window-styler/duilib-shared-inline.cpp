#include "adapter-api.h"
#include "adapter-owner-watch.h"
#include "adapter-window-role.h"
#include "startup-hook.h"
#include "duilib-shared.h"
#include "caption-surface.h"
#include "native-display-events.h"
#include <commctrl.h>
#include <windowsx.h>
#include <new>

namespace {
using namespace styler;
using namespace styler::dui;
constexpr UINT_PTR profile = 299;

struct Title : Kit {
    HWND hwnd{};
    P host{}, tree{}, row{}, icon{}, original{}, lamp{};
    enum class Kind {
        Standard,
        Horizontal,
        Indented,
        Page,
        Nested,
        Spaced,
        Paired,
        Navigation,
        Single
    };
    P header{}, closeSlot{}, pageColumn{};
    P splitTabs{}, pressedPage{};
    LONG headerGap{}, remainingGap{};
    Kind kind{Kind::Standard};
    bool horizontalRow() const {
        return kind == Kind::Horizontal || kind == Kind::Page || kind == Kind::Spaced || kind == Kind::Paired ||
               kind == Kind::Single;
    }
    LONG margin{}, trailing{};
    LPCWSTR closeRole{L"btnClose"};
    P column{}, pageHost{};
    int columnWidth{}, columnMinimum{}, pageWidth{}, pageMinimum{};
    bool mirrored{};
    bool rtl() const {
        return (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    }
    P failedRow{}, failedTree{}, stretch{};
    bool waitingForClose{};
    bool armed{}, lampPress{}, handover{}, pendingClick{}, hot{};
    light::SlotImage image;
    void face(bool hover, bool focused) {
        hot = hover;
        if (!current()) return;
        const RECT area = bounds(lamp);
        if (!image.update(area, scale(resources, host, 12), {0, true, focused, hot, hot && armed})) {
            failedTree = tree;
            failedRow = row;
            withdraw();
        }
    }

    // GetFixed* and GetPadding return scaled values. Setters, caption
    // metadata and a new control's initial size use skin units. Resolve
    // these through the owning manager, including after a DPI change.
    P resources{};
    int declared(P m, int value) const {
        if (value <= 0)
            return value;
        int units = restoreScale(resources, m, value);
        // RestoreScale rounds up. A rounded-up forward conversion can
        // otherwise grow a margin on every detach (e.g. 30 -> 38 -> 31).
        if (units > 0 && scale(resources, m, units) > value)
            --units;
        return units;
    }
    RECT declaredGap(P item) const {
        const auto pad = gap(item);
        const auto m = manager(item);
        return {declared(m, pad.left), declared(m, pad.top), declared(m, pad.right), declared(m, pad.bottom)};
    }

    bool frame() const {
        const auto style = GetWindowLongW(hwnd, GWL_STYLE);
        return (style & WS_POPUP) && !(style & (WS_CHILD | WS_CAPTION | WS_MAXIMIZEBOX | WS_MINIMIZEBOX)) &&
               !GetMenu(hwnd);
    }
    bool plain(P part, P layout, bool padded = false) const {
        if (!is(part, layout) || !visible(part) || !enabled(part) || floating(part) || !children(part) ||
            align(part) != UINT(lamp && mirrored && part == row ? DT_RIGHT : DT_LEFT) || spacing(part))
            return false;
        RECT inside{};
        inset(part, &inside);
        const auto outside = gap(part);
        return !inside.left && !inside.top && !inside.right &&
               (padded || (!outside.left && !outside.top && !outside.right));
    }
    bool match(P m, P rootControl) {
        if (!m || !rootControl || !frame() || manager(rootControl) != m)
            return false;
        splitTabs = nullptr;
        if (!lamp)
            mirrored = rtl();
        if (caption(m).bottom <= 0)
            return is(rootControl, horizontal) ? choice(m, rootControl) : paired(m, rootControl);
        if (is(rootControl, tabs)) {
            if (!plain(rootControl, tabs) || width(rootControl))
                return false;
            const int active = selected(rootControl);
            return active >= 0 && active < count(rootControl) && form(m, rootControl, child(rootControl, active), true);
        }
        if (is(rootControl, vertical))
            return notice(m, rootControl) || form(m, rootControl, rootControl, false) || prompt(m, rootControl) ||
                   flexible(m, rootControl) || dialog(m, rootControl);
        return split(m, rootControl) || navigation(m, rootControl);
    }
    // The row contains one title command. In a mirrored manager a
    // non-interactive stretch item must still precede the original key.
    P singleKey(P m, P line) const {
        if (count(line) != (lamp ? (mirrored ? 3 : 2) : 1))
            return nullptr;
        if (lamp && mirrored &&
            (child(line, 0) != stretch || !is(stretch, spacer) || tag(stretch) != UINT_PTR(this) || width(stretch) ||
             mouse(stretch) || !visible(stretch)))
            return nullptr;
        auto close = child(line, lamp ? 1 : 0);
        if (!is(close, button) || manager(close) != m || parent(close) != line || floating(close) || !mouse(close) ||
            width(close) <= 0 || width(close) != height(close))
            return nullptr;
        const auto edge = gap(close);
        if (edge.left <= width(close) || edge.top || edge.bottom || edge.right < 0)
            return nullptr;
        return close;
    }
    // A flexible first row receives the space left by one fixed-height
    // body. Require a complete button-sized band, never position the lamp
    // from the declared padding of the retired trailing key.
    bool flexible(P m, P shell) {
        auto cap = caption(m);
        if (count(shell) != 2 || cap.left || cap.top || cap.right || cap.bottom <= 0 ||
            !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) || !plain(shell, vertical) || width(shell) ||
            height(shell))
            return false;
        auto line = child(shell, 0), body = child(shell, 1);
        if (!plain(line, horizontal) || !owned(line) || manager(line) != m || width(line) || height(line) || !body ||
            manager(body) != m || floating(body) || !visible(body) || height(body) <= 0)
            return false;
        auto close = singleKey(m, line);
        if (!close || cap.bottom > declared(m, height(close)))
            return false;
        RECT client{}, inside{};
        const auto pad = gap(body);
        inset(shell, &inside);
        if (!GetClientRect(hwnd, &client) || width(body) != client.right || width(close) > client.right ||
            INT64(height(body)) + height(close) != client.bottom || inside.bottom || gap(shell).bottom ||
            gap(line).bottom || pad.left || pad.top || pad.right || pad.bottom)
            return false;
        return command(m, shell, line, nullptr, close, nullptr, nullptr, L"btn_close", Kind::Single);
    }
    // A prompt can expose its only title command after the first paint.
    // Recognize the dormant row at attach, but never promote the footer's
    // OK or Cancel to a window action. Only a live command can mount.
    bool prompt(P m, P shell) {
        const auto cap = caption(m);
        if (cap.left || cap.top || cap.right || cap.bottom <= 0 || !plain(shell, vertical) || count(shell) != 3 ||
            width(shell) ||
            (GetWindowLongW(hwnd, GWL_EXSTYLE) &
             (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)))
            return false;
        auto line = child(shell, 0), body = child(shell, 1), footer = child(shell, 2);
        if (!plain(line, horizontal, true) || !owned(line) || manager(line) != m ||
            declared(m, height(line)) != cap.bottom || !is(body, horizontal) || width(body) != width(line) ||
            count(body) != 3 || !is(child(body, 1), vertical) || !is(footer, horizontal) || count(footer) != 4 ||
            !is(child(footer, 1), button) || !is(child(footer, 2), button))
            return false;
        RECT client{};
        const auto pad = gap(line);
        if (!GetClientRect(hwnd, &client) || width(line) != client.right || pad.left || pad.top || pad.bottom ||
            pad.right < 0 || pad.right >= height(line))
            return false;
        auto close = singleKey(m, line);
        if (!close || height(close) > height(line))
            return false;
        constexpr auto role = L"authentication_close_button";
        return command(m, shell, line, nullptr, close, nullptr, nullptr, role, Kind::Single);
    }
    // A layered choice dialog can omit a drag caption. Its only column
    // stretches inside the shadow. Keep the pair of footer actions separate
    // from the single close key above the two explanatory text blocks.
    bool choice(P m, P shell) {
        auto cap = caption(m);
        if (cap.left || cap.top || cap.right || cap.bottom || !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) ||
            !plain(shell, horizontal) || count(shell) != 1 || width(shell) <= 0 || height(shell) <= 0)
            return false;
        auto body = child(shell, 0);
        if (!plain(body, vertical, true) || width(body) || count(body) != 8 || manager(body) != m ||
            !is(child(body, 2), text) || !is(child(body, 4), text))
            return false;
        auto edge = gap(body);
        if (edge.left <= 0 || edge.top <= 0 || edge.left != edge.right || edge.top != edge.bottom)
            return false;
        auto footer = child(body, 6);
        if (!is(footer, horizontal) || count(footer) != 2 || !is(child(footer, 0), button) ||
            !is(child(footer, 1), button))
            return false;
        auto line = child(body, 0);
        if (!plain(line, horizontal) || !owned(line) || manager(line) != m || width(line) || height(line) <= 0 ||
            count(line) != (lamp ? 3 : 2))
            return false;
        const int skip = lamp && !mirrored ? 1 : 0;
        auto fill = child(line, skip), close = child(line, skip + 1);
        if (!is(fill, spacer) || width(fill) || floating(fill) || !visible(fill) || !is(close, button) ||
            height(close) != height(line) || width(close) <= height(close))
            return false;
        auto pad = gap(close);
        if (pad.left || pad.top || pad.right || pad.bottom)
            return false;
        return command(m, shell, line, nullptr, close, nullptr, nullptr, L"oobe_dlg_close", Kind::Horizontal);
    }
    // A layered status dialog can have no drag caption at all. Require
    // the paired, full-width title rows, including the inactive counterpart.
    // The intervening progress and error pages do not own a close command.
    bool paired(P m, P shell) {
        auto cap = caption(m);
        if (cap.left || cap.top || cap.right || cap.bottom || !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) ||
            !plain(shell, vertical) || count(shell) != 3 || width(shell) <= 0 || height(shell) <= 0)
            return false;
        auto only = [&](P group, int index) {
            for (int i = 0; i < count(group); ++i) {
                auto part = child(group, i);
                if (!is(part, vertical) || visible(part) != (i == index) || manager(part) != m)
                    return false;
            }
            return true;
        };
        if (!only(shell, 0))
            return false;
        auto body = child(shell, 0);
        if (!plain(body, vertical, true) || width(body) || count(body) != 4)
            return false;
        auto edge = gap(body);
        if (edge.left <= 0 || edge.top <= 0 || edge.left != edge.right || edge.top != edge.bottom)
            return false;
        int active = visible(child(body, 0)) ? 0 : 3;
        if (!only(body, active))
            return false;
        P line{}, key{};
        for (int i : {0, 3}) {
            auto page = child(body, i);
            if (count(page) < 2 || width(page) || floating(page))
                return false;
            auto band = child(page, 0);
            if (!is(band, horizontal) || width(band) || height(band) <= 0 || manager(band) != m)
                return false;
            const int n = i ? 2 : 3;
            const bool attached = lamp && band == row;
            if (count(band) != n + int(attached))
                return false;
            const int skip = attached && !mirrored ? 1 : 0;
            auto first = child(band, skip), close = child(band, skip + n - 1);
            if (!is(first, i ? text : spacer) || floating(first) || !is(close, button) ||
                height(close) != height(band) || width(close) <= height(close) || width(first) <= width(close) ||
                findUnder(m, band, L"btn_close") != close || floating(close))
                return false;
            if (!i) {
                auto fill = child(band, skip + 1);
                if (!is(fill, spacer) || width(fill) || floating(fill))
                    return false;
            }
            auto pad = gap(close);
            if (pad.left || pad.top || pad.right || pad.bottom)
                return false;
            if (i == active) {
                if (!plain(page, vertical) || !plain(band, horizontal) || !owned(band) || !visible(first))
                    return false;
                line = band;
                key = close;
            }
        }
        return command(m, shell, line, nullptr, key, nullptr, nullptr, L"btn_close", Kind::Paired);
    }
    // Borderless dialogs can put the only caption command in a full-width
    // first row, without a shadow shell. Two sibling pages are mutually
    // exclusive. Never resolve duplicate command names through the manager.
    bool dialog(P m, P shell) {
        const auto cap = caption(m);
        if ((GetWindowLongW(hwnd, GWL_EXSTYLE) & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) ||
            cap.left || cap.top || cap.right || !plain(shell, vertical) || width(shell) || count(shell) < 2 ||
            manager(shell) != m)
            return false;
        auto page = shell;
        if (count(shell) == 2) {
            auto a = child(shell, 0), b = child(shell, 1);
            if (!is(a, vertical) || !is(b, vertical) || visible(a) == visible(b))
                return false;
            page = visible(a) ? a : b;
            if (!plain(page, vertical) || width(page) || count(page) < 3 || manager(page) != m)
                return false;
        }
        auto line = child(page, 0);
        if (!plain(line, horizontal, true) || manager(line) != m || height(line) <= 0 ||
            !is(child(page, 1), horizontal))
            return false;
        if (width(line)) {
            RECT client{};
            if (!GetClientRect(hwnd, &client) || width(line) != client.right)
                return false;
        }
        const auto pad = declaredGap(line);
        if (pad.left || pad.right || pad.bottom || pad.top < 0 || cap.bottom < declared(m, height(line)) ||
            cap.bottom > pad.top + declared(m, height(line)))
            return false;
        P slot = line, close{};
        Kind mode = Kind::Spaced;
        if (count(line) == 1) {
            slot = child(line, 0);
            if (pad.top || !plain(slot, vertical, true) || manager(slot) != m || width(slot) || height(slot) <= 0 ||
                height(slot) > height(line) || count(slot) != (lamp ? 2 : 1))
                return false;
            auto edge = gap(slot);
            if (edge.top || edge.bottom || edge.right < 0 || (!lamp && edge.left <= height(slot)))
                return false;
            close = child(slot, lamp && !mirrored ? 1 : 0);
            if (!is(close, button))
                return false;
            // A compact glyph can be surrounded by equal native padding.
            // Use the original slot height for the whole square hit target.
            auto key = declaredGap(close);
            if (key.left < 0 || key.left != key.top || key.left != key.right || key.left != key.bottom ||
                declared(m, height(close)) + 2LL * key.top != declared(m, height(slot)))
                return false;
            mode = Kind::Nested;
        } else {
            if (page != shell || count(line) != (lamp ? 4 : 3))
                return false;
            const int skip = lamp && !mirrored ? 1 : 0;
            auto leading = child(line, skip), tail = child(line, skip + 2);
            close = child(line, skip + 1);
            if (!is(leading, spacer) || !is(tail, spacer) || !is(close, button) || !visible(leading) ||
                !visible(tail) || floating(leading) || floating(tail) || width(leading) <= height(line) ||
                width(tail) <= 0 || width(tail) >= height(line) || height(close) != height(line))
                return false;
            auto key = gap(close);
            if (key.left || key.top || key.right || key.bottom)
                return false;
        }
        if (!owned(slot) || parent(close) != slot || width(close) != height(close))
            return false;
        if (lamp || handover)
            return command(m, shell, slot, nullptr, close, nullptr, nullptr, closeRole, mode);
        static constexpr LPCWSTR roles[]{L"btnClose",
                                         L"btn_close",
                                         L"closebtn",
                                         L"close_button",
                                         L"account_close_button",
                                         L"choice_close_button",
                                         L"msg_MultiFactorVerification_close"};
        for (auto role : roles)
            if (findUnder(m, slot, role) == close)
                return command(m, shell, slot, nullptr, close, nullptr, nullptr, role, mode);
        return false;
    }
    // A fixed tab shell, page, row or caption can keep the trailing
    // lamp outside a narrower mirrored window. Only relax these original
    // layout constraints. Never change the width of an action or editor.
    struct FormSpan {
        P node{};
        int fixed{}, minimum{};
    };
    struct FormWidths {
        FormSpan shell, page, line, title;
        int shadow{};
    } formWidths{};
    int skinWidth(P node, const FormSpan &span) const {
        return lamp && span.node == node && span.fixed ? scale(resources, host, span.fixed) : width(node);
    }
    bool formCommand(P m, P rootControl, P shell, P page, P line, P close, LPCWSTR role, Kind mode,
                     bool insetKey = false) {
        auto first = child(line, 0);
        auto title = mode == Kind::Horizontal && (is(first, label) || is(first, text)) ? first : nullptr;
        FormWidths next{};
        auto prepare = [&](P node, FormSpan &dest, const FormSpan &saved) {
            if (!mirrored)
                return true;
            if (!node)
                return !lamp || !saved.node;
            if (lamp)
                return node == saved.node && !width(node) && !minWidth(node);
            const int fixed = width(node), minimum = minWidth(node);
            if (minimum && minimum != fixed)
                return false;
            dest = {node, declared(m, fixed), declared(m, minimum)};
            return true;
        };
        if (!prepare(shell, next.shell, formWidths.shell) || !prepare(page, next.page, formWidths.page) ||
            !prepare(line, next.line, formWidths.line) || !prepare(title, next.title, formWidths.title) ||
            !command(m, rootControl, line, nullptr, close, nullptr, nullptr, role, mode, insetKey))
            return false;
        if (!lamp) {
            // Some pages declare only the leading shadow. Their original
            // fixed width left the same space at the other end implicitly.
            if (mirrored && mode == Kind::Standard) {
                const auto pad = declaredGap(page);
                if (!pad.right && next.page.fixed + 2LL * pad.left == declared(m, width(rootControl)))
                    next.shadow = pad.left;
            }
            formWidths = next;
        }
        return true;
    }
    void restoreFormWidths() {
        // Follow live parents, including a now inactive tab. Stop at any
        // replaced container without touching the stale descendants.
        auto owner = tree;
        for (auto part : {formWidths.shell, formWidths.page, formWidths.line, formWidths.title}) {
            if (!part.node)
                continue;
            int i = 0;
            while (i < count(owner) && child(owner, i) != part.node)
                ++i;
            if (i == count(owner))
                return;
            owner = part.node;
            restoreWidth(owner, part.fixed, part.minimum);
            if (owner == formWidths.page.node && formWidths.shadow) {
                auto pad = declaredGap(owner);
                if (pad.right == formWidths.shadow) {
                    pad.right = 0;
                    setRowPad(owner, pad);
                }
            }
        }
    }
    // A shadow surrounds one page. Its dedicated caption slot is the
    // original first row, with the action aligned by the row's own margin.
    bool notice(P m, P shell) {
        if (!plain(shell, vertical) || (count(shell) != 1 && count(shell) != 2))
            return false;
        // A floating body hint is outside the title flow. Never claim a
        // second content page or an additional command as decoration.
        if (count(shell) == 2) {
            auto hint = child(shell, 1);
            if (!is(hint, label) || !floating(hint))
                return false;
        }
        auto page = child(shell, 0);
        if (!plain(page, vertical, true) || count(page) < 3)
            return false;
        const auto bodyWidth = skinWidth(page, formWidths.page);
        if (bodyWidth <= 0)
            return false;
        const auto edge = declaredGap(page);
        const auto cap = caption(m);
        if (edge.left <= 0 || cap.bottom <= cap.top)
            return false;
        auto slot = child(page, 0);
        if (!plain(slot, vertical, true) || !owned(slot) || height(slot) <= 0 || count(slot) != (lamp ? 2 : 1))
            return false;
        auto close = child(slot, lamp && !mirrored ? 1 : 0);
        if (!is(close, button) || height(close) != height(slot))
            return false;
        const auto inner = gap(close);
        const auto outer = declaredGap(slot);
        // Some shadowed forms put the trailing alignment entirely on
        // the native button. Keep that padding on the retired control.
        if (const int slotWidth = skinWidth(slot, formWidths.line)) {
            if (slotWidth != bodyWidth || bodyWidth >= width(shell) || edge.top <= 0 || edge.left != edge.right ||
                edge.top != edge.bottom || cap.left <= 0 || cap.top <= 0 || cap.right || outer.left || outer.top ||
                outer.right || outer.bottom || inner.left <= width(close) || inner.right || inner.top || inner.bottom ||
                width(close) <= height(close) || !is(child(page, 1), horizontal) ||
                !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED))
                return false;
            return formCommand(m, shell, nullptr, page, slot, close, L"btn_close", Kind::Standard, true);
        }
        if (count(shell) != 1 || cap.left != edge.left)
            return false;
        if (inner.left || inner.top || inner.right || inner.bottom || outer.bottom ||
            (!lamp && outer.left <= declared(m, width(close))))
            return false;
        if (width(close) == height(close)) {
            if (edge.left != edge.right || edge.top != edge.bottom || cap.top != edge.top || cap.right != edge.right ||
                !is(child(page, 1), vertical) || !is(child(page, count(page) - 1), vertical) || outer.top <= 0 ||
                outer.top != (lamp && mirrored ? trailing : outer.right))
                return false;
            return formCommand(m, shell, nullptr, page, slot, close, L"btnClose", Kind::Standard);
        }
        // A layered form can have a wide close-only row above its fields.
        // Its fixed page may declare the shadow on all sides or only at
        // the leading edges. The row itself has no vertical or trailing gap.
        const auto trailingShadow = lamp && formWidths.shadow ? formWidths.shadow : 0;
        if (width(close) < height(close) || width(shell) <= bodyWidth || edge.top <= 0 ||
            !((edge.left == edge.right && edge.top == edge.bottom) || (edge.right == trailingShadow && !edge.bottom)) ||
            cap.right || cap.top < edge.top || outer.top || outer.right || !is(child(page, 1), horizontal) ||
            !(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED))
            return false;
        // Match explicit close roles in this dedicated slot only. Never
        // infer a command from a button's location, image or suffix.
        static constexpr LPCWSTR roles[]{
            L"btnClose",         L"btn_close",     L"btn_account_close",   L"btn_setpwd_close",
            L"btn_ctf_rn_close", L"btn_ctf_close", L"btn_sdk_ctfing_close"};
        if (lamp || handover)
            return formCommand(m, shell, nullptr, page, slot, close, closeRole, Kind::Standard);
        for (auto role : roles)
            if (find(m, role) == close)
                return formCommand(m, shell, nullptr, page, slot, close, role, Kind::Standard);
        return false;
    }
    // The visible page owns its own title, even when inactive pages use
    // identical button names. Follow the framework selection, never the
    // first matching name in the manager's global name table.
    bool form(P m, P rootControl, P shell, bool paged) {
        if (!(GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) || !plain(shell, vertical) || count(shell) != 1)
            return false;
        const int shellWidth = skinWidth(shell, formWidths.shell);
        if (shellWidth <= 0)
            return false;
        auto page = child(shell, 0);
        if (!plain(page, vertical, true) || count(page) < 3)
            return false;
        const auto edge = declaredGap(page), cap = caption(m);
        if (edge.left <= 0 || edge.top <= 0 || edge.left != edge.right || edge.top != edge.bottom || cap.left <= 0 ||
            cap.left > edge.left || cap.top < edge.top || cap.right || cap.bottom <= cap.top)
            return false;
        auto line = child(page, 0);
        const bool linear = is(line, horizontal);
        if (!plain(line, linear ? horizontal : vertical, true) || !owned(line) || height(line) <= 0)
            return false;
        // Some skins give the body the full outer width but declare the
        // title separately. Match the skin declaration even while the
        // original containers are stretching with the window.
        const int bodyWidth = skinWidth(page, formWidths.page), lineWidth = skinWidth(line, formWidths.line);
        auto full = [&](int span) {
            return span > 0 && INT64(declared(m, span)) + edge.left + edge.right == declared(m, shellWidth);
        };
        if (bodyWidth == shellWidth) {
            if (!linear || !full(lineWidth))
                return false;
        } else if ((bodyWidth && !full(bodyWidth)) || (lineWidth && !full(lineWidth)))
            return false;
        const int n = count(line) - (lamp ? 1 : 0);
        const int skip = lamp && !mirrored ? 1 : 0;
        if (linear ? (n != 2 && n != 3) : (n != 1 || paged || !lineWidth))
            return false;
        auto close = child(line, skip + n - 1);
        if (!is(close, button) || parent(close) != line || width(close) <= height(close))
            return false;
        const auto pad = gap(line), key = gap(close);
        if (pad.left < 0 || pad.top || pad.right || pad.bottom || key.top || key.right || key.bottom)
            return false;
        Kind mode = Kind::Horizontal;
        if (!linear) {
            // The indent belongs to the old button, not to its container.
            // It disappears with the button. Leave the original padding intact.
            if (key.left <= width(close) || pad.left || height(close) != height(line))
                return false;
            mode = Kind::Indented;
        } else {
            auto first = child(line, skip);
            if (!first || floating(first) || !visible(first) || manager(first) != m)
                return false;
            if (n == 3) {
                auto fill = child(line, skip + 1);
                if (!is(fill, spacer) || floating(fill) || !visible(fill))
                    return false;
            }
            if (paged) {
                // An independent leading action, stretch item, and close.
                if (n != 3 || !is(first, button) || width(child(line, skip + 1)) || key.left <= 0 || pad.left ||
                    height(close) >= height(line) || height(first) > height(line))
                    return false;
                mode = Kind::Page;
            } else if (key.left || cap.left != edge.left || height(close) != height(line) ||
                       !(is(first, label) || is(first, text) || (n == 2 && is(first, spacer) && !width(first))))
                return false;
        }
        // Resolve a known close command only in this exact dedicated row.
        static constexpr LPCWSTR roles[]{L"btnClose", L"btn_close", L"btn_account_close", L"account_close_button",
                                         L"verify_password_close_button"};
        if (lamp || handover)
            return formCommand(m, rootControl, paged ? shell : nullptr, page, line, close, closeRole, mode);
        for (auto role : roles)
            if (findUnder(m, line, role) == close)
                return formCommand(m, rootControl, paged ? shell : nullptr, page, line, close, role, mode);
        return false;
    }
    // A navigation column reserves top padding for the caption. Each
    // content page has its own trailing command, sometimes with identical
    // names. Keep the command scoped to the one visible page.
    bool navigation(P m, P shell) {
        const auto cap = caption(m);
        if (!plain(shell, horizontal) || count(shell) != 3 || cap.left || cap.top || cap.right)
            return false;
        auto nav = child(shell, 0), body = child(shell, 1), cover = child(shell, 2);
        const int skip = lamp && !mirrored ? 1 : 0;
        if (!plain(nav, vertical) || !owned(nav) || width(nav) <= 0 || count(nav) != 2 + skip ||
            !plain(body, vertical) || width(body) || !is(cover, spacer) || !floating(cover) || visible(cover) ||
            count(body) < 1)
            return false;
        auto head = child(nav, skip);
        if (!plain(head, horizontal, true) || width(head) != width(nav) || count(head) != 4 ||
            !is(child(head, 0), spacer) || !is(child(head, 1), label) || !is(child(head, 2), vertical) ||
            !is(child(head, 3), spacer) || !is(child(nav, skip + 1), vertical))
            return false;
        P page{};
        for (int i = 0; i < count(body); ++i) {
            auto item = child(body, i);
            if (!is(item, vertical))
                return false;
            if (visible(item)) {
                if (page)
                    return false;
                page = item;
            }
        }
        // In RTL the page owns the physical leading edge. Let its original
        // vertical layout fill the flexible column for the duration of the lease.
        const bool stretched = lamp && mirrored;
        if (!plain(page, vertical) || count(page) < 2 ||
            (stretched ? width(page) != 0 || minWidth(page) != 0 || !pageWidth : width(page) <= 0))
            return false;
        if (mirrored && !stretched && minWidth(page) && minWidth(page) != width(page))
            return false;
        auto slot = child(page, 0);
        if (!plain(slot, vertical, true) || !owned(slot) || width(slot) || count(slot) != (lamp && mirrored ? 2 : 1))
            return false;
        auto key = child(slot, 0);
        if (!is(key, button) || height(key) != height(slot) || width(key) <= height(key) ||
            declared(m, height(key)) < cap.bottom || parent(key) != slot)
            return false;
        const auto space = declaredGap(head), pad = declaredGap(slot), inner = gap(key);
        if (space.left || space.right || space.bottom || pad.top || pad.right || pad.bottom || inner.left ||
            inner.right || inner.top || inner.bottom || width(nav) < width(key) ||
            INT64(stretched ? margin : pad.left) + declared(m, width(key)) !=
                (stretched ? pageWidth : declared(m, width(page))))
            return false;
        if (lamp) {
            if (body != pageColumn || head != header || slot != closeSlot || page != pageHost || nav != column ||
                space.top != (mirrored ? headerGap : remainingGap))
                return false;
        } else {
            if (space.top < declared(m, height(key)))
                return false;
            pageColumn = body;
            header = head;
            closeSlot = slot;
            headerGap = space.top;
            remainingGap = space.top - declared(m, height(key));
        }
        return command(m, shell, mirrored ? slot : nav, nullptr, key, nav, page, L"btn_account_close",
                       Kind::Navigation);
    }
    // A fixed navigation column with an icon and title in its first row.
    // The other column owns one caption command above a separate tab body.
    bool split(P m, P rootControl) {
        if (!plain(rootControl, horizontal) || count(rootControl) != 2)
            return false;
        P left = child(rootControl, 0), right = child(rootControl, 1);
        if (!plain(left, vertical) || !plain(right, vertical) || width(left) <= 0 || count(left) < 2 ||
            count(right) != 1)
            return false;
        P line = child(left, 0), page = child(right, 0);
        if (!plain(line, horizontal) || !owned(line) || width(line) || height(line) <= 0 || !plain(page, vertical) ||
            count(page) != 2 || !is(child(page, 1), tabs))
            return false;
        P slot = child(page, 0);
        if (!is(slot, vertical) || !visible(slot) || !enabled(slot) || floating(slot) || !children(slot) ||
            height(slot) <= 0 || count(slot) != (lamp && mirrored ? 2 : 1))
            return false;
        P close = child(slot, 0);
        const int skip = lamp && !mirrored ? 1 : 0;
        if (count(line) != 2 + skip)
            return false;
        P logo = child(line, skip), title = child(line, skip + 1);
        if (!is(logo, label) || !is(title, text) || !visible(logo) || !visible(title) || floating(logo) ||
            floating(title) || manager(logo) != m || manager(title) != m)
            return false;
        splitTabs = child(page, 1);
        if (!mirrored)
            return command(m, rootControl, line, logo, close);
        // In an RTL client the trailing column is physically leftmost.
        // Its title can stretch independently of a fixed floating tab page.
        auto body = splitTabs;
        if (!plain(slot, vertical, true) || !owned(slot) || width(slot) || !is(close, button) ||
            height(close) != height(slot) || !floating(body) || width(body) <= 0 || height(body) <= 0)
            return false;
        auto pad = gap(close);
        if (pad.left || pad.right || pad.top || pad.bottom)
            return false;
        // Both XML containers can inherit the original fixed width as
        // their minimum. A distinct skin constraint is not ours to relax.
        for (auto part : {right, page}) {
            const auto minimum = minWidth(part);
            if (minimum && (lamp || minimum != width(part)))
                return false;
        }
        return command(m, rootControl, slot, nullptr, close, right, page);
    }
    bool command(P m, P rootControl, P line, P logo, P close, P side = nullptr, P content = nullptr,
                 LPCWSTR role = L"btnClose", Kind mode = Kind::Standard, bool buttonInset = false) {
        if (!is(close, button) || manager(close) != m ||
            (mode == Kind::Standard ? find(m, role)
                                    : findUnder(m, mode == Kind::Navigation ? closeSlot : line, role)) != close ||
            !mouse(close) || floating(close) || height(close) <= 0 || width(close) <= 0)
            return false;
        auto pad = gap(logo ? logo : line);
        if (lamp) {
            return kind == mode && host == m && tree == rootControl && row == line && original == close &&
                   icon == logo && column == side && pageHost == content &&
                   (mode == Kind::Navigation || !side || (!width(side) && !width(content))) &&
                   (!mirrored || (!pad.right && align(line) == DT_RIGHT)) &&
                   child(line, mirrored ? count(line) - 1 : 0) == lamp && is(lamp, button) &&
                   tag(lamp) == UINT_PTR(this) && visible(lamp) && enabled(lamp) && mouse(lamp) && pad.left == 0 &&
                   height(lamp) == (mode == Kind::Nested ? height(line) : height(close)) &&
                   width(lamp) == (mode == Kind::Nested ? height(line)
                                   : logo               ? scale(resources, m, margin)
                                                        : width(close)) &&
                   !visible(close) && !enabled(close);
        }
        if (mode == Kind::Standard && !buttonInset && pad.left <= 0)
            return false;
        if (handover) {
            if (host != m || tree != rootControl || close != original || enabled(close) || visible(close))
                return false;
        } else if (!enabled(close) || !visible(close)) {
            // The shape and scoped command are known. Observe this HWND
            // without changing the row or retaining a dormant button.
            waitingForClose = true;
            return false;
        }
        waitingForClose = false;
        formWidths = {};
        host = m;
        tree = rootControl;
        row = line;
        icon = logo;
        original = close;
        closeRole = role;
        kind = mode;
        margin = declared(m, pad.left);
        trailing = declared(m, pad.right);
        column = side;
        pageHost = content;
        columnWidth = side && mode != Kind::Navigation ? declared(m, width(side)) : 0;
        columnMinimum = columnWidth ? declared(m, minWidth(side)) : 0;
        pageWidth = content && mirrored ? declared(m, width(content)) : 0;
        pageMinimum = pageWidth ? declared(m, minWidth(content)) : 0;
        return true;
    }
    bool inspect(const AdapterContextV1 *c) {
        if (!ValidContext(c) || c->adapterId != profile || GetPropW(c->window, OwnerProperty) ||
            GetPropW(c->window, OwnerLeaseProperty) || GetAncestor(c->window, GA_ROOT) != c->window)
            return false;
        hwnd = c->window;
        if (!frame() || !load() || !(resources = resourceManager()))
            return false;
        auto m = lookup(hwnd);
        if (!m)
            return false;
        // Only initial attachment accepts a dormant command. Refresh
        // must match the live tree again before mounting a lamp.
        return match(m, root(m)) || waitingForClose;
    }
    void cancel() {
        pendingClick = false;
        if (!armed)
            return;
        armed = false;
        if (GetCapture() == hwnd)
            ReleaseCapture();
    }
    // Layered managers maintain a dirty region separate from USER32.
    // Request one coalescible paint for a handover, never a paint loop.
    void repaint(bool flush = false, P managerToPaint = nullptr) {
        if (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) {
            invalidate(managerToPaint ? managerToPaint : host);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | (flush ? RDW_UPDATENOW : 0));
        }
    }
    P liveFormRow() const {
        // The old page can be hidden or re-ordered. Only follow references
        // reached from a live container, even during a failed handover.
        if (kind == Kind::Nested || kind == Kind::Spaced || kind == Kind::Single) {
            if (!is(tree, vertical))
                return nullptr;
            // Reacquire even when the old page has been hidden or reordered.
            auto hasRow = [&](P line) {
                if (!is(line, horizontal))
                    return false;
                if (kind != Kind::Nested)
                    return line == row;
                for (int j = 0; j < count(line); ++j)
                    if (child(line, j) == row && is(row, vertical))
                        return true;
                return false;
            };
            for (int i = 0; i < count(tree); ++i) {
                auto page = child(tree, i);
                if (hasRow(page))
                    return row;
                if (is(page, vertical))
                    for (int j = 0; j < count(page); ++j)
                        if (hasRow(child(page, j)))
                            return row;
            }
            return nullptr;
        }
        // Tabs and paired status views both have an extra container.
        // A skin can insert siblings above the body or the title. Only
        // mounting requires a first row, withdrawal follows the old row.
        const bool grouped = kind == Kind::Page || kind == Kind::Paired;
        const auto container = kind == Kind::Horizontal && is(tree, horizontal) ? horizontal : vertical;
        if (!is(tree, kind == Kind::Page ? tabs : container))
            return nullptr;
        for (int i = 0, n = grouped ? count(tree) : 1; i < n; ++i) {
            auto shell = grouped ? child(tree, i) : tree;
            if (!is(shell, container))
                continue;
            for (int j = 0; j < count(shell); ++j) {
                auto page = child(shell, j);
                if (!is(page, vertical))
                    continue;
                for (int k = 0; k < count(page); ++k) {
                    auto line = child(page, k);
                    if (line == row && is(line, horizontalRow() ? horizontal : vertical))
                        return line;
                }
            }
        }
        return nullptr;
    }
    P liveColumn(P target) const {
        if (is(tree, horizontal))
            for (int i = 0; i < count(tree); ++i)
                if (child(tree, i) == target && is(target, vertical))
                    return target;
        return nullptr;
    }
    P livePage() const {
        auto body = liveColumn(pageColumn);
        if (!is(body, vertical))
            return nullptr;
        for (int i = 0; i < count(body); ++i) {
            auto page = child(body, i);
            if (page == pageHost && is(page, vertical))
                return page;
        }
        return nullptr;
    }
    P liveSlot() const {
        if (auto page = livePage())
            for (int j = 0; j < count(page); ++j)
                if (child(page, j) == closeSlot && is(closeSlot, vertical))
                    return closeSlot;
        return nullptr;
    }
    void restoreClose() {
        auto m = lookup(hwnd);
        if (!m || m != host || root(m) != tree)
            return;
        if (kind == Kind::Standard) {
            if (find(m, closeRole) != original)
                return;
        } else {
            auto line = kind == Kind::Navigation ? liveSlot() : liveFormRow();
            if (!line || findUnder(m, line, closeRole) != original)
                return;
        }
        if (is(original, button)) {
            enable(original, true);
            show(original, true);
        }
    }
    void restoreRow(P line) {
        if (line != row || !is(line, (icon || horizontalRow()) ? horizontal : vertical))
            return;
        if (!icon) {
            auto pad = declaredGap(line);
            if (!pad.left)
                pad.left = margin;
            if (mirrored && !pad.right)
                pad.right = trailing;
            setRowPad(line, pad);
            if (mirrored && align(line) == DT_RIGHT)
                setAlign(line, DT_LEFT);
        }
        bool attached = false, hasStretch = false;
        for (int k = 0; k < count(line); ++k) {
            auto item = child(line, k);
            if (item == icon && is(item, label)) {
                auto pad = declaredGap(item);
                if (!pad.left) {
                    pad.left = margin;
                    setPad(item, pad);
                }
            }
            if (kind != Kind::Standard && !handover && item == original && is(item, button) && manager(item) == host) {
                enable(item, true);
                show(item, true);
            }
            if (item == stretch && is(item, spacer) && tag(item) == UINT_PTR(this))
                hasStretch = true;
            if (item == lamp && is(item, button) && tag(item) == UINT_PTR(this))
                attached = true;
        }
        if (attached)
            remove(line, lamp);
        if (hasStretch)
            remove(line, stretch);
    }
    void restoreWidth(P part, int fixed, int minimum) {
        if (fixed && !width(part))
            setColumnWidth(part, fixed);
        if (minimum && !minWidth(part))
            setMinWidth(part, minimum);
    }
    // Reacquire each object through its live parent. A skin can delete
    // any part of the original title before it sends the next paint.
    void withdraw(bool redraw = true, bool flush = false) {
        cancel();
        image.clear();
        hot = false;
        if (!lamp)
            return;
        auto m = lookup(hwnd);
        if (formWidths.page.node && m && m == host && root(m) == tree)
            restoreFormWidths();
        formWidths = {};
        if (m && m == host && root(m) == tree && kind == Kind::Navigation) {
            if (mirrored) {
                if (auto slot = liveSlot())
                    restoreRow(slot);
                // The skin may have removed the slot or set a new width.
                if (auto page = livePage())
                    restoreWidth(page, pageWidth, pageMinimum);
            } else {
                if (!handover)
                    restoreClose();
                if (liveColumn(column)) {
                    for (int i = 0; i < count(column); ++i) {
                        if (child(column, i) != header || !is(header, horizontal))
                            continue;
                        auto pad = declaredGap(header);
                        if (pad.top == remainingGap) {
                            pad.top = headerGap;
                            setRowPad(header, pad);
                        }
                        break;
                    }
                    restoreRow(column);
                }
            }
            if (redraw)
                repaint(flush);
        } else if (m && m == host && root(m) == tree && kind != Kind::Standard) {
            if (auto line = liveFormRow())
                restoreRow(line);
            if (redraw)
                repaint(flush);
        } else if (m && m == host && root(m) == tree && is(tree, icon || column ? horizontal : vertical)) {
            if (!handover)
                restoreClose();
            for (int i = 0; i < count(tree); ++i) {
                auto side = child(tree, i);
                if (!is(side, vertical))
                    continue;
                for (int j = 0; j < count(side); ++j) {
                    auto line = child(side, j);
                    if (!column)
                        restoreRow(line);
                    else if (side == column && line == pageHost && is(line, vertical)) {
                        for (int k = 0; k < count(line); ++k)
                            restoreRow(child(line, k));
                        restoreWidth(line, pageWidth, pageMinimum);
                    }
                }
                if (side == column)
                    restoreWidth(side, columnWidth, columnMinimum);
            }
            if (redraw)
                repaint(flush);
        }
        lamp = stretch = nullptr;
    }
    bool mount() {
        auto fresh = factory();
        if (!fresh)
            return false;
        setTag(fresh, UINT_PTR(this));
        const auto slotSize = kind == Kind::Nested ? declared(host, height(row)) : 0;
        setWidth(fresh, slotSize ? slotSize : icon ? margin : declared(host, width(original)));
        setHeight(fresh, slotSize ? slotSize : declared(host, height(original)));
        hot = false;
        if (!image.create(hwnd)) {
            cleanup(host, fresh);
            return false;
        }
        keyboard(fresh, false);
        // Keep the original space between the new first item and the text.
        if (horizontalRow() && margin)
            setPad(fresh, mirrored ? RECT{margin, 0, 0, 0} : RECT{0, 0, margin, 0});
        const int index = mirrored ? count(row) : 0;
        if (!insert(row, fresh, index)) {
            image.clear();
            cleanup(host, fresh);
            return false;
        }
        lamp = fresh;
        // The horizontal manager ignores child alignment for a lone key.
        // A non-interactive, auto-width control takes the remaining space
        // before the mirrored lamp, leaving native caption dragging intact.
        if (kind == Kind::Single && mirrored) {
            auto fill = makeSpacer();
            if (!fill) {
                withdraw();
                return false;
            }
            setMouse(fill, false);
            keyboard(fill, false);
            setTag(fill, UINT_PTR(this));
            if (!insert(row, fill, 0)) {
                cleanup(host, fill);
                withdraw();
                return false;
            }
            stretch = fill;
        }
        if (kind == Kind::Navigation && !mirrored) {
            auto space = declaredGap(header);
            space.top = remainingGap;
            setRowPad(header, space);
        }
        auto pad = declaredGap(icon ? icon : row);
        pad.left = 0;
        if (mirrored) {
            pad.right = 0;
            setAlign(row, DT_RIGHT);
            for (auto part : {formWidths.shell, formWidths.page, formWidths.line, formWidths.title}) {
                if (part.fixed)
                    setColumnWidth(part.node, 0);
                if (part.minimum)
                    setMinWidth(part.node, 0);
            }
            if (formWidths.shadow) {
                auto edge = declaredGap(formWidths.page.node);
                edge.right = formWidths.shadow;
                setRowPad(formWidths.page.node, edge);
            }
            if (columnWidth)
                setColumnWidth(column, 0);
            if (columnMinimum)
                setMinWidth(column, 0);
            if (pageWidth)
                setColumnWidth(pageHost, 0);
            if (pageMinimum)
                setMinWidth(pageHost, 0);
        }
        if (icon)
            setPad(icon, pad);
        else
            setRowPad(row, pad);
        if (child(row, index + (stretch ? 1 : 0)) != lamp || manager(lamp) != host || parent(lamp) != row ||
            !visible(lamp) || !enabled(lamp) || !width(lamp) || !height(lamp)) {
            withdraw();
            return false;
        }
        if (!handover) {
            enable(original, false);
            show(original, false);
        }
        if (!match(host, tree)) {
            withdraw();
            return false;
        }
        face(false, GetForegroundWindow() == hwnd);
        if (!lamp) return false;
        repaint();
        return true;
    }
    bool current() {
        if (!lamp || mirrored != rtl())
            return false;
        auto m = lookup(hwnd);
        return m == host && root(m) == tree && match(m, tree);
    }
    // The split title stays in the same row when only its tab body changes.
    // Read the live selection after current() validated the tree. A previous
    // page is an identity only and may have been destroyed by the host.
    P splitPage() const {
        if (!splitTabs)
            return nullptr;
        const int index = selected(splitTabs);
        return index >= 0 && index < count(splitTabs) ? child(splitTabs, index) : nullptr;
    }
    void refresh(UINT message) {
        if (current()) {
            if ((armed || pendingClick) && pressedPage != splitPage())
                cancel();
            return;
        }
        auto m = lookup(hwnd);
        // On a pure direction change keep the original suppressed across
        // both layouts. No paint, click or native close is forwarded midway.
        if (lamp && mirrored != rtl() && m == host && root(m) == tree && match(m, tree)) {
            handover = true;
            withdraw(false);
            const bool moved = match(m, tree) && mount();
            handover = false;
            if (!moved) {
                restoreClose();
                repaint();
            } else
                failedTree = failedRow = nullptr;
            return;
        }
        withdraw();
        m = lookup(hwnd);
        if (message != WM_PAINT && message != WM_PRINTCLIENT)
            failedTree = failedRow = nullptr;
        if (!m || !match(m, root(m)) || (tree == failedTree && row == failedRow))
            return;
        if (!mount()) {
            // A failed insertion can invalidate the row. Retry only for a
            // different tree/row or an explicit window or skin change.
            failedTree = tree;
            failedRow = row;
        } else
            failedTree = failedRow = nullptr;
    }
    bool interactive() const {
        return IsWindowVisible(hwnd) && IsWindowEnabled(hwnd) && !IsIconic(hwnd);
    }
    bool over(POINT pt) {
        return current() && hit(host, pt) == lamp;
    }
    LRESULT metric(WPARAM w, LPARAM l) {
        const auto key = static_cast<Metric>(w);
        if (key == Metric::AdapterMode)
            return profile;
        if (!current())
            return 0;
        const RECT r = bounds(lamp);
        switch (key) {
        case Metric::InlineKind: {
            // Diagnostics only. The split title spans the root. A form's
            // row can be narrower than its body, which includes the shadow.
            const auto area = (icon || column || kind == Kind::Nested || kind == Kind::Spaced || kind == Kind::Single)
                                  ? tree
                              : kind == Kind::Standard ? parent(row)
                                                       : row;
            if (!area || IsRectEmpty(&r))
                return 0;
            const auto &band = bounds(area);
            if (IsRectEmpty(&band))
                return 0;
            const auto delta = mirrored ? r.right - band.right : r.left - band.left;
            // Independent rounding of the page and its two insets can
            // differ by one device pixel. Split titles have no shadow.
            return !delta || (area != tree && delta >= -1 && delta <= 1) ? profile : 0;
        }
        case Metric::InlineLeft:
            return r.left;
        case Metric::InlineTop:
            return r.top;
        case Metric::InlineWidth:
            return r.right - r.left;
        case Metric::InlineHeight:
            return r.bottom - r.top;
        case Metric::InlineOriginalButtonsEnabled:
            return enabled(original);
        case Metric::InlineOriginalButtonsVisible:
            return visible(original);
        case Metric::ButtonCenterX:
        case Metric::ButtonCenterY: {
            if (l || IsRectEmpty(&r))
                return 0;
            POINT pt{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            MapWindowPoints(hwnd, nullptr, &pt, 1);
            return key == Metric::ButtonCenterX ? pt.x : pt.y;
        }
        default:
            return 0;
        }
    }
};
class Binding final : public Title {
    HWND owner{};
    HANDLE process{};
    AdapterOwnerWatch watch;
    bool changing{true}, closing{};
    unsigned depth{};

    // A popup with no HWND title is invisible to the general startup bridge.
    // Share one local show notification among the active owners on this UI
    // thread. Other messages only execute the message-number comparison.
    inline static thread_local Binding *owners{};
    inline static thread_local HHOOK showHook{};
    inline static thread_local bool dispatching{};
    Binding *next{};
    WINEVENTPROC route{};
    static void beforeShow(HWND window) {
        if (dispatching || IsWindowVisible(window) || GetPropW(window, OwnerProperty) ||
            GetPropW(window, RequestProperty) ||
            !HasPopupTitleOwner(window, GetWindowLongPtrW(window, GWL_STYLE), GetWindowLongPtrW(window, GWL_EXSTYLE)))
            return;
        auto parent = GetWindow(window, GW_OWNER);
        for (auto item = owners; item; item = item->next) {
            if (item->hwnd != parent || item->closing || item->changing || item->watch.ReleaseRequested() ||
                GetPropW(parent, OwnerProperty) != item->owner || !item->lookup(window))
                continue;
            auto hook = HWINEVENTHOOK(GetPropW(item->owner, StartupHookProperty(EVENT_OBJECT_CREATE)));
            if (!hook)
                return;
            dispatching = true;
            // No Binding reference is used after dispatch. The child can
            // synchronously close either window while its title is attached.
            try {
                item->route(hook, EVENT_OBJECT_CREATE, window, OBJID_WINDOW, CHILDID_SELF, GetCurrentThreadId(),
                            GetTickCount());
            } catch (...) {
            }
            dispatching = false;
            return;
        }
    }
    static LRESULT CALLBACK onShow(int code, WPARAM w, LPARAM l) {
        if (code >= 0 && l) {
            const auto &event = *reinterpret_cast<CWPSTRUCT *>(l);
            if (event.message == WM_WINDOWPOSCHANGING && event.lParam &&
                (reinterpret_cast<WINDOWPOS *>(event.lParam)->flags & SWP_SHOWWINDOW)) {
                const auto error = GetLastError();
                beforeShow(event.hwnd);
                SetLastError(error);
            }
        }
        return CallNextHookEx(nullptr, code, w, l);
    }
    void observeOwned(WINEVENTPROC startup) {
        if (!startup || !GetPropW(owner, StartupHookProperty(EVENT_OBJECT_CREATE)) ||
            !SetPropW(hwnd, PopupTitleLeaseProperty, GetPropW(hwnd, OwnerLeaseProperty)))
            return;
        if (!showHook)
            showHook = SetWindowsHookExW(WH_CALLWNDPROC, onShow, nullptr, GetCurrentThreadId());
        if (!showHook) {
            RemovePropW(hwnd, PopupTitleLeaseProperty);
            return;
        }
        route = startup;
        next = owners;
        owners = this;
    }
    void stopOwned() {
        if (!route)
            return;
        auto link = &owners;
        while (*link && *link != this)
            link = &(*link)->next;
        if (*link)
            *link = next;
        if (!owners && showHook) {
            UnhookWindowsHookEx(showHook);
            showHook = nullptr;
        }
        if (const auto lease = GetPropW(hwnd, PopupTitleLeaseProperty); lease && watch.Matches(LPARAM(lease)))
            RemovePropW(hwnd, PopupTitleLeaseProperty);
        route = nullptr;
    }

    static UINT firstLayout() {
        static const UINT msg = RegisterWindowMessageW(L"Macdows.WindowStyler.Dui.FirstLayout.v1");
        return msg;
    }

    void release() {
        changing = true;
        RemoveWindowSubclass(hwnd, control, profile);
        stopOwned();
        withdraw(!closing, true);
        watch.Stop();
        if (GetPropW(hwnd, OwnerProperty) == owner)
            for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(hwnd, key);
        if (process)
            CloseHandle(process);
        delete this;
    }
    LRESULT dispatch(UINT msg, WPARAM w, LPARAM l) {
        if (msg && msg == firstLayout()) {
            // A hidden layered HWND can discard its initial invalidation.
            // Retry the missing first layout once, after the show completes.
            if (!closing && !changing && depth == 1 && l && watch.Matches(l) && IsWindowVisible(hwnd)) {
                if (current() && IsRectEmpty(&bounds(lamp)))
                    repaint(true);
                else if (!lamp && waitingForClose) {
                    // No lamp yet. A discarded first layout also leaves the
                    // original fields and navigation without hit targets.
                    auto m = lookup(hwnd);
                    auto shell = m ? root(m) : nullptr;
                    if (shell && manager(shell) == m && IsRectEmpty(&bounds(shell)))
                        repaint(true, m);
                }
            }
            return 0;
        }
        if (msg == WM_DESTROY || msg == WM_NCDESTROY) {
            closing = true;
            withdraw(false);
        }
        // Palette and high-contrast updates need not send WM_THEMECHANGED.
        // Invalidate before the host can re-enter on a skin change.
        const bool skinChange = styler::TitleDisplayChanged(msg) || msg == WM_STYLECHANGED || msg == WM_THEMECHANGED ||
                                msg == WM_DPICHANGED || msg == WM_SYSCOLORCHANGE || msg == WM_SETTINGCHANGE;
        // A host can move, resize or reshow a popup without a user move loop.
        // Catch committed changes even if the host consumes WM_WINDOWPOSCHANGED
        // instead of forwarding it to DefWindowProc, including in ReleaseCapture.
        const auto position = msg == WM_WINDOWPOSCHANGED ? reinterpret_cast<const WINDOWPOS *>(l) : nullptr;
        constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
        if (!closing && !changing &&
            (msg == WM_ENABLE || msg == WM_CANCELMODE || msg == WM_SIZE || msg == WM_MOVE || msg == WM_ENTERMENULOOP ||
             msg == WM_ENTERSIZEMOVE || ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w == VK_ESCAPE) ||
             (position && ((position->flags & stationary) != stationary ||
                           (position->flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))) ||
             (msg == WM_CAPTURECHANGED && (!pendingClick || l)) || (msg == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
             skinChange || msg == WM_SHOWWINDOW || msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !w)))
            cancel();
        if (!closing && depth == 1 && !changing) {
            if (msg == WM_PAINT || msg == WM_PRINTCLIENT || msg == WM_SHOWWINDOW || skinChange)
                refresh(msg);
            if (msg == WM_MOUSEMOVE) {
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                const bool inside = over(pt);
                if (inside && !hot) {
                    TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, hwnd};
                    TrackMouseEvent(&leave);
                }
                if (inside != hot) face(inside, GetForegroundWindow() == hwnd);
            } else if (msg == WM_ACTIVATE || msg == WM_MOUSELEAVE || msg == WM_CANCELMODE ||
                       msg == WM_CAPTURECHANGED || msg == WM_KILLFOCUS || msg == WM_SHOWWINDOW)
                face(false, msg == WM_ACTIVATE ? LOWORD(w) != WA_INACTIVE : GetForegroundWindow() == hwnd);
            if (msg == WM_NCHITTEST) {
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                MapWindowPoints(nullptr, hwnd, &pt, 1);
                if (over(pt))
                    return HTCLIENT;
            }
            if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP) {
                POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                // A skin can replace the tree between down and up. Never
                // feed a leftover lamp release into the next native control.
                if (msg == WM_LBUTTONUP && lampPress) {
                    lampPress = false;
                    if (!armed || GetCapture() != hwnd || !interactive() || !over(pt) || pressedPage != splitPage()) {
                        cancel();
                        return 0;
                    }
                    // The normal release sends WM_CAPTURECHANGED with no new
                    // owner. Nested activation, skin or modal transitions can
                    // still cancel this click even if the HWND recovers.
                    armed = false;
                    pendingClick = true;
                    const bool released = !!ReleaseCapture();
                    const bool fire = released && pendingClick;
                    pendingClick = false;
                    if (!closing) face(over(pt), GetForegroundWindow() == hwnd);
                    if (fire && !closing && !GetCapture() && interactive() && over(pt) && pressedPage == splitPage())
                        notify(host, original, L"click", 0, 0, false);
                    return 0;
                }
                if (msg != WM_LBUTTONUP)
                    lampPress = over(pt);
                if (msg != WM_LBUTTONUP && lampPress) {
                    if (msg == WM_LBUTTONDOWN && interactive() && !GetCapture()) {
                        pressedPage = splitPage();
                        SetCapture(hwnd);
                        armed = GetCapture() == hwnd;
                        face(true, GetForegroundWindow() == hwnd);
                    }
                    return 0;
                }
            }
        }
        auto result = DefSubclassProc(hwnd, msg, w, l);
        // DuiLib commits the button rectangle during its own layout/paint.
        if (depth == 1 && !closing && !changing && lamp &&
            (msg == WM_PAINT || msg == WM_SIZE || msg == WM_PRINTCLIENT || skinChange))
            face(hot && !skinChange && msg != WM_SIZE, GetForegroundWindow() == hwnd);
        return result;
    }
    static LRESULT CALLBACK control(HWND, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Binding *>(data);
        const bool busy = self.changing || self.depth;
        if (msg == QueryMessage())
            return busy ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage())
            return busy ? 0 : self.metric(w, l);
        if (msg == DetachMessage()) {
            if (reinterpret_cast<HWND>(w) != self.owner || !self.watch.Matches(l))
                return 0;
            if (busy)
                return TransitionBusy;
            self.release();
            return Acknowledged;
        }
        if (self.watch.Take(msg, w, l)) {
            if (self.watch.ReleaseRequested() || !IsWindow(self.owner) ||
                WaitForSingleObject(self.process, 0) == WAIT_OBJECT_0) {
                if (busy)
                    self.watch.Defer();
                else
                    self.release();
            }
            return 0;
        }
        ++self.depth;
        auto result = self.dispatch(msg, w, l);
        if (!--self.depth && !self.changing) {
            if (self.closing)
                self.release();
            else
                self.watch.Resume();
        }
        return result;
    }

  public:
    DWORD attach(const AdapterContextV1 *c, WINEVENTPROC startup = nullptr) {
        if (!inspect(c) || GetPropW(hwnd, RequestProperty) != c->owner) {
            delete this;
            return ERROR_NOT_SUPPORTED;
        }
        owner = c->owner;
        DWORD pid{};
        GetWindowThreadProcessId(owner, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process || !watch.Start(hwnd, process, owner) ||
            !SetWindowSubclass(hwnd, control, profile, DWORD_PTR(this)) || (!waitingForClose && !mount()) || closing ||
            watch.ReleaseRequested() || GetPropW(hwnd, RequestProperty) != owner || GetPropW(hwnd, OwnerProperty) ||
            !SetPropW(hwnd, OwnerProperty, owner)) {
            release();
            return ERROR_NOT_SUPPORTED;
        }
        observeOwned(startup);
        changing = false;
        if ((GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) && firstLayout())
            PostMessageW(hwnd, firstLayout(), 0, LPARAM(GetPropW(hwnd, OwnerLeaseProperty)));
        watch.Resume();
        return ERROR_SUCCESS;
    }
};
} // namespace
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) {
    Title test{};
    return test.inspect(c) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithOwnedV1(const styler::AdapterContextV1 *c,
                                                                            WINEVENTPROC startup) {
    auto *binding = new (std::nothrow) Binding{};
    return binding ? binding->attach(c, startup) : ERROR_NOT_ENOUGH_MEMORY;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    return MacdowsTitleLayoutWithOwnedV1(c, nullptr);
}
