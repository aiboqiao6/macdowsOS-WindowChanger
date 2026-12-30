// Native document title binding. The ordering of native layout items
// places the lights. The installed host still owns its complete title tree.
#include "netui-file-page.h"
#include "caption-light.h"
#include "adapter-owner-watch.h"
#include "netui-floating.h"
#include "native-frame-link.h"
#include "client-caption.h"
#include "native-zoom-menu.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <memory>
#include <new>
#ifdef NETUI_SESSION_TRACE
#include "research/framework-probe/office-page-trace.h"
#endif

namespace {
using namespace styler;
constexpr UINT_PTR profile = 297;
constexpr int hits[]{HTCLOSE, HTMINBUTTON, HTMAXBUTTON};
constexpr COLORREF NativeColor(unsigned rgb) {
    return RGB(rgb >> 16, rgb >> 8, rgb);
}

bool FrameSupported(HWND frame) {
    constexpr LONG style = WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    return GetWindowThreadProcessId(frame, nullptr) == GetCurrentThreadId() && GetAncestor(frame, GA_ROOT) == frame &&
           !IsIconic(frame) && (GetWindowLongW(frame, GWL_STYLE) & style) == style;
}

bool FileHost(HWND frame, HWND host) {
    wchar_t name[64]{};
    return host && GetParent(host) == frame && GetWindowThreadProcessId(host, nullptr) == GetCurrentThreadId() &&
           GetClassNameW(host, name, ARRAYSIZE(name)) && !wcscmp(name, L"FullpageUIHost");
}

bool SystemCandidate(HWND frame) {
    return IsWindowVisible(frame) && FrameSupported(frame) && !GetMenu(frame) &&
           (GetWindowLongW(frame, GWL_STYLE) & WS_CAPTION) == WS_CAPTION &&
           IsWindowVisible(FindWindowExW(frame, nullptr, L"MDIClient", nullptr));
}

struct Candidate {
    bool activeSystem{};
    HWND activePage{}, activeReading{};
    CaptionSelection match{};
    DocumentRow row{};
    bool Find(const AdapterContextV1 *context) {
        if (!ValidContext(context) || context->adapterId != profile || !FrameSupported(context->window) ||
            GetPropW(context->window, OwnerProperty) || GetPropW(context->window, OwnerLeaseProperty) || !Runtime() ||
            !NetUI{modules[0].base}.Known())
            return false;
        CaptionSelection hidden{}, dormant{};
        auto frame = context->window;
        match = FindOfficeCaption(frame, nullptr, nullptr, &hidden, false, &dormant);
        // A second document view can show the frame before showing its
        // command dock. Its native row is already arranged and unique.
        // A visible frame can have a dormant document underneath a
        // separate reading title whose original helpers omit HitTest.
        if (!match.parent) {
            if (!hidden.parent || !row.Match(hidden))
                return false;
            if (IsWindowVisible(frame)) {
                auto active = FindOfficeCaption(frame, nullptr, nullptr, nullptr, true);
                DocumentRow alternate;
                if (active.parent) {
                    if (!alternate.MatchReading(active))
                        return false;
                    activeReading = active.root;
                } else {
                    if (!SystemCandidate(frame))
                        return false;
                    activeSystem = true;
                }
            }
            match = hidden;
            return true;
        }
        if (row.Match(match))
            return true;
        DocumentRow fileRow;
        if (hidden.parent && fileRow.MatchReading(match) && row.Match(hidden)) {
            activeReading = match.root;
            match = hidden;
            return true;
        }
        auto host = GetParent(match.root);
        if (!hidden.parent || !FileHost(frame, host) || !FileTitle(match, fileRow) || IsChild(host, hidden.root) ||
            !row.Match(hidden))
            return false;
        // File can cover both the document and an already docked reading
        // title. Returning to that title need not show the dock again.
        DocumentRow alternate;
        if (dormant.parent && !IsChild(host, dormant.root) && alternate.MatchReading(dormant))
            activeReading = dormant.root;
        activePage = host;
        match = hidden;
        return true;
    }
};

struct Binding;
struct Title {
    Binding *binding;
    HWND frame, pane;
    NetUI api;
    CaptionSelection match;
    DocumentRow row;
    OriginalGroup originals{api};
    FilePageOrder order{api};
    bool fullPage{}, mirrored{}, deferredRefresh{};
    std::array<Item, 3> lights{}, originalGlyphs{};
    Item paneRoot{};
    std::array<Item, 2> grips{};
    std::array<int, 2> gripWidths{};
    std::array<Item, 5> Strip() const {
        return {grips[0], grips[1], lights[0], lights[1], lights[2]};
    }
    // NetUI scales each integer width separately. Split the draggable
    // gutter to retain a half-DIP rounding step without moving any button.
    std::array<int, 2> GripWidths() const {
        const UINT dpi = GetDpiForWindow(pane);
        RECT bounds{}, client{};
        std::array<int, 2> best{4, 4};
        if (dpi < 96 || dpi > 768 || dpi != GetDpiForWindow(frame) || IsIconic(frame) ||
            !GetClientRect(pane, &client) || IsRectEmpty(&client) ||
            FAILED(DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
            IsRectEmpty(&bounds))
            return best;
        // Map both corners as a RECT. USER32 normalizes the physical edge
        // for mirrored panes, including a file page with its own direction.
        SetLastError(ERROR_SUCCESS);
        if (!MapWindowPoints(pane, nullptr, reinterpret_cast<POINT *>(&client), 2) && GetLastError())
            return best;
        const int edge = client.left - bounds.left;
        const int limit = MulDiv(4, dpi, 96);
        if (abs(edge) > limit || abs(client.right - bounds.right) > limit ||
            abs(client.top - bounds.top) > limit)
            return best;
        const int wanted = MulDiv(8, dpi, 96) - edge;
        auto pixels = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
        int error = abs(2 * pixels(4) - wanted);
        for (int i = 2; error && i <= 6; ++i)
            for (int j = i; error && j <= 7; ++j) {
                const int difference = abs(pixels(i) + pixels(j) - wanted);
                if (difference < error) {
                    best = {i, j};
                    error = difference;
                }
            }
        return best;
    }
    bool RefreshGrip() {
        const auto widths = GripWidths();
        if (widths == gripWidths)
            return true;
        for (size_t i = 0; i < grips.size(); ++i)
            if (widths[i] != gripWidths[i] &&
                (!Alive(grips[i]) || !api.Number(grips[i], 0x83f290, widths[i]) || quit || lostPane || lostFrame))
                return false;
        gripWidths = widths;
        MeasureRoot(pane, false);
        if (quit || lostPane || lostFrame)
            return false;
        InvalidateRect(pane, nullptr, FALSE);
        return true;
    }
    std::vector<Item> pins;
    int zoom{}, pressed{-1}, hover{-1};
    bool updatingFace{}, focused{};
    void Feedback(int index, bool active, bool force = false) {
        if (quit || changing || updatingFace || (!force && hover == index && focused == active) || !SameTree()) return;
        updatingFace = true;
        const auto old = hover;
        const bool all = force || focused != active;
        focused = active;
        hover = index;
        constexpr const wchar_t *marks[]{L"\xe8bb", L"\xe921", L"\xe710"};
        for (int i = 0; i < 3 && !quit; ++i) {
            if (!all && old != i && index != i) continue;
            const bool hot = index == i;
            const light::Face face{unsigned(i), true, active, hot, hot && pressed == i};
            if (Alive(lights[i])) api.Face(lights[i], hot ? marks[i] : L"\xe91f", NativeColor(face.fill()));
        }
        updatingFace = false;
        if (!quit && !lostPane) InvalidateRect(pane, nullptr, FALSE);
    }
    unsigned epoch{};
    std::vector<HWND> pressHosts;
    static bool Escape(UINT msg, WPARAM w) {
        return (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && w == VK_ESCAPE;
    }
    bool WatchPress();
    void EndPress();
    bool changing{true}, quit{}, lostPane{}, lostFrame{}, routing{}, releasing{}, inserted{};

    Title(Binding *session, HWND top, const Candidate &found, bool full = false)
        : binding(session), frame(top), pane(found.match.root), api{modules[0].base}, match(found.match),
          row(found.row), fullPage(full), zoom(found.match.zoomCommand) {}

    bool Pin(Item item) {
        if (!Alive(item))
            return false;
        auto value = api.Pin(item);
        if (!value)
            return false;
        pins.push_back(value);
        return true;
    }
    // Each NetUI surface has its own layout direction. File and the
    // document dock need not inherit the current frame's direction.
    bool MirrorPane() const {
        return (GetWindowLongW(pane, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    }
    Item LampParent() const {
        return mirrored ? match.parent : row.leading;
    }
    bool Place() {
        mirrored = MirrorPane();
        auto strip = Strip();
        if (!mirrored)
            return api.Insert(row.leading, strip, row.inset);
        // The last item of the terminal group is physically leftmost.
        std::reverse(strip.begin(), strip.end());
        return api.Insert(match.parent, strip, nullptr);
    }
    // A detached button or glyph can remain alive through our references.
    // Verify the actual editing row before accepting input or skipping paint.
    bool DocumentControlsIntact() const {
        if (fullPage || row.reading)
            return true;
        if (!Alive(match.parent) || ParentOf(ParentOf(match.parent)) != row.trailing)
            return false;
        for (size_t i = 0; i < originalGlyphs.size(); ++i) {
            const auto button = match.buttons[i], glyph = originalGlyphs[i];
            if (!Alive(button) || ParentOf(button) != match.parent || !Alive(glyph) || FirstIn(button) != glyph ||
                NextOf(glyph))
                return false;
        }
        return true;
    }
    bool SameTree(bool repairing = false) const {
        if (lostPane || lostFrame || !IsChild(frame, pane) || !Alive(row.leading) || !Alive(row.line) ||
            !Alive(row.trailing) || !Alive(row.inset) || !Alive(row.toolbar) || !Alive(match.parent))
            return false;
        const auto strip = Strip();
        auto hostItem = [&](Item node) {
            if (repairing) {
                for (size_t i = 0; i < strip.size() && node; ++i) {
                    if (std::find(strip.begin(), strip.end(), node) == strip.end())
                        break;
                    node = NextOf(node);
                }
            }
            return node;
        };
        if (fullPage) {
            if (!order.Attached() || !Alive(row.caption) || FirstIn(row.inset) != row.caption ||
                FirstIn(row.toolbar) != match.parent || ParentOf(match.parent) != row.toolbar ||
                ParentOf(row.toolbar) != row.line)
                return false;
        } else if (row.reading) {
            if (hostItem(NextOf(row.toolbar)) != row.trailing || hostItem(NextOf(row.trailing)) ||
                FirstIn(row.toolbar) != row.caption || !Alive(row.caption) || ParentOf(match.parent) != row.trailing ||
                !Kind(hostItem(FirstIn(match.parent)), "StickyButton"))
                return false;
        } else {
            // Opening or closing another view replaces the document label.
            // The caption is host-owned. Validate its current role while
            // retaining the exact row, toolbar and command identities.
            auto caption = FirstIn(FirstIn(FirstIn(row.trailing)));
            if (ParentOf(row.trailing) != row.line || ParentOf(ParentOf(row.leading)) != row.line ||
                !DocumentControlsIntact() || !Alive(caption) || !Kind(caption, "OfficeCaption"))
                return false;
        }
        // A replaced title may remain alive through our pins. Its buttons
        // must never dispatch commands on behalf of the new tree.
        if (reinterpret_cast<Item>(GetWindowLongPtrW(pane, 0)) != paneRoot || !Alive(paneRoot))
            return false;
        auto ancestor = row.line;
        for (int i = 0; ancestor && ancestor != paneRoot && i < 64; ++i)
            ancestor = ParentOf(ancestor);
        if (ancestor != paneRoot)
            return false;
        auto cursor = FirstIn(row.leading);
        if (repairing) {
            // Ignore only our own pinned helpers when checking the host row.
            // A skin may append a lamp after the inset or reorder the group.
            for (auto lamp : Strip()) {
                if (!Alive(lamp))
                    return false;
                auto parent = ParentOf(lamp);
                if (parent && parent != LampParent())
                    return false;
            }
        } else if (mirrored) {
            Item next{};
            for (auto lamp : Strip()) {
                if (!Alive(lamp))
                    return false;
                const auto parent = ParentOf(lamp);
                if (parent != match.parent || NextOf(lamp) != next)
                    return false;
                next = lamp;
            }
        } else {
            for (auto lamp : Strip()) {
                if (!Alive(lamp))
                    return false;
                const auto parent = ParentOf(lamp);
                if (cursor != lamp || parent != row.leading)
                    return false;
                cursor = NextOf(lamp);
            }
        }
        if (hostItem(cursor) != row.inset || hostItem(NextOf(row.inset)) != row.toolbar ||
            (!row.reading && hostItem(NextOf(row.toolbar))))
            return false;
        if (fullPage || row.reading)
            for (auto button : match.buttons)
                if (!Alive(button) || ParentOf(button) != match.parent)
                    return false;
        return true;
    }
    bool Leading() const {
        if (!SameTree())
            return false;
        // Verify the completed allocation without repositioning any host item.
        if (Measured(row.line).x)
            return false;
        LONG end{};
        if (mirrored) {
            auto edge = Measured(match.parent).w;
            for (auto light : Strip()) {
                auto cell = Measured(light);
                if (cell.w <= 0 || cell.h <= 0 || cell.x < 0 || cell.x + cell.w != edge)
                    return false;
                edge = cell.x;
            }
            for (auto node = match.parent; node != row.line; node = ParentOf(node)) {
                const auto box = Measured(node);
                if (box.x + box.w != Measured(ParentOf(node)).w)
                    return false;
            }
        } else {
            if (Measured(grips[0]).x)
                return false;
            for (auto light : Strip()) {
                auto cell = Measured(light);
                if (cell.w <= 0 || cell.h <= 0 || cell.x < end)
                    return false;
                end = cell.x + cell.w;
            }
        }
        const auto bar = Measured(row.toolbar);
        if (fullPage) {
            if (!order.Arranged())
                return false;
            for (auto p = row.line; p && p != paneRoot; p = ParentOf(p))
                if (Measured(p).x)
                    return false;
            auto caption = Measured(row.inset);
            return caption.x >= end && caption.w > 0 && caption.x + caption.w <= bar.x && bar.w > 0;
        }
        return bar.x >= end && bar.w > 0 && Measured(row.trailing).x >= bar.x + bar.w;
    }
    int Command(int index) const {
        return index == 0 ? SC_CLOSE : index == 1 ? SC_MINIMIZE : (IsZoomed(frame) ? SC_RESTORE : SC_MAXIMIZE);
    }
    bool Build() {
        paneRoot = reinterpret_cast<Item>(GetWindowLongPtrW(pane, 0));
        for (auto item : {paneRoot, row.line, row.leading, row.inset, row.toolbar, row.trailing, match.parent})
            if (!Pin(item))
                return false;
        if ((fullPage || row.reading) && !Pin(row.caption))
            return false;
        for (int i = 0; i < 3; ++i) {
            if (!Pin(match.buttons[i]))
                return false;
            originalGlyphs[i] = FirstIn(match.buttons[i]);
            if (!Pin(originalGlyphs[i]) || !api.Create(lights[i]) || !Pin(lights[i]) ||
                !api.Style(lights[i], Command(i), hits[i], NativeColor(light::Face{
                    unsigned(i), true, focused = GetForegroundWindow() == frame, false, false}.fill())))
                return false;
        }
        gripWidths = GripWidths();
        for (size_t i = 0; i < grips.size(); ++i)
            if (!api.Create(grips[i]) || !Pin(grips[i]) || !api.StyleInset(grips[i], gripWidths[i]))
                return false;
        if (fullPage &&
            (!order.Identify(row) || !Pin(order.surface) || !Pin(order.columns) || !Pin(order.stack) ||
             !Pin(order.body) || !Pin(order.heading) || !Pin(order.rail) || !Pin(order.background) || !order.Expand()))
            return false;
        if (!Place())
            return false;
        inserted = true;
        MeasureRoot(pane, false);
        if (!Leading() || quit || !originals.Save(match) || !originals.Retire())
            return false;
        MeasureRoot(pane, false);
        if (quit || !Leading() || !originals.Retired())
            return false;
        auto now = FindOfficeCaption(frame, pane);
        return now.parent == LampParent() && std::equal(lights.begin(), lights.end(), now.buttons);
    }
    bool NeedsRepair() const {
        if (reinterpret_cast<Item>(GetWindowLongPtrW(pane, 0)) != paneRoot || !Alive(row.line) || !ParentOf(row.line) ||
            !DocumentControlsIntact())
            return true;
        const auto strip = Strip();
        Item next = mirrored ? nullptr : row.inset;
        for (size_t i = 0; i < strip.size(); ++i) {
            auto helper = strip[mirrored ? i : strip.size() - 1 - i];
            if (!Alive(helper) || ParentOf(helper) != LampParent() || NextOf(helper) != next)
                return true;
            next = helper;
        }
        if (!mirrored && FirstIn(row.leading) != next)
            return true;
        return !originals.Unchanged();
    }
    // Restore the native sibling chain from its fixed end. Keep correctly
    // linked helpers and all host controls in place, including navigation.
    bool RepairLights() {
        if (routing || releasing || !SameTree(true))
            return false;
        Cancel();
        Item before = mirrored ? nullptr : row.inset;
        const auto strip = Strip();
        for (size_t i = 0; i < strip.size(); ++i) {
            auto lamp = strip[mirrored ? i : strip.size() - i - 1];
            if (quit || lostPane || lostFrame || !Alive(lamp))
                return false;
            if (auto parent = ParentOf(lamp)) {
                if (parent != LampParent())
                    return false;
                if (NextOf(lamp) != before &&
                    (!api.Remove(parent, lamp) || !Alive(lamp) || ParentOf(lamp) || quit || lostPane || lostFrame))
                    return false;
            }
            if (!ParentOf(lamp)) {
                std::array<Item, 1> missing{lamp};
                if (!api.Insert(LampParent(), missing, before) || quit || lostPane || lostFrame)
                    return false;
            }
            before = lamp;
        }
        MeasureRoot(pane, false);
        return !quit && SameTree();
    }
    // A document skin may discard the inserted children or replace the
    // complete row inside the same pane. Re-discover only that pane after
    // returning any surviving nodes, before allowing the paint to proceed.
    bool RebuildDocument() {
        if (fullPage || row.reading || routing || releasing || !changing)
            return false;
        Cancel();
        if (!ClearNodes() || quit || lostPane || lostFrame || !FrameSupported(frame))
            return false;
        auto next = FindOfficeCaption(frame, pane);
        DocumentRow replacement;
        if (!next.parent || !replacement.Match(next))
            return false;
        row = replacement;
        match = next;
        zoom = next.zoomCommand;
        return Build();
    }
    bool Refresh(bool showingFrame = false) {
        if (quit || lostFrame || lostPane)
            return false;
        deferredRefresh = IsIconic(frame) || (!showingFrame && !VisibleWithinRoot(pane, frame));
        if (deferredRefresh)
            return true;
        if (!FrameSupported(frame))
            return false;
        if (!SameTree() && !RepairLights())
            return RebuildDocument();
        if (mirrored != MirrorPane()) {
            Cancel();
            const auto old = LampParent();
            for (auto lamp : Strip())
                if (!api.Remove(old, lamp) || !Alive(lamp) || ParentOf(lamp))
                    return false;
            if (!Place())
                return false;
            MeasureRoot(pane, false);
            if (quit)
                return false;
            InvalidateRect(pane, nullptr, FALSE);
        }
        if (!RefreshGrip())
            return false;
        const int command = Command(2);
        if (command != zoom) {
            if (!api.Number(lights[2], 0x8371a0, command))
                return false;
            zoom = command;
        }
        return originals.Retire() && originals.Retired() && Leading();
    }

    // Ask the actual pane to resolve the pointer. Frame and pane use
    // different client origins. This only translates an input event.
    int Pick(LPARAM screen) {
        if (routing || quit || changing || lostPane || lostFrame || IsIconic(frame) || !IsWindowEnabled(frame) ||
            !IsWindowVisible(pane))
            return -1;
        routing = true;
        const auto hit = SendMessageW(pane, WM_NCHITTEST, 0, screen);
        routing = false;
        if (!quit)
            for (int i = 0; i < 3; ++i)
                if (hit == hits[i])
                    return i;
        return -1;
    }
    bool CommandEnabled(UINT command) const;
    bool CanRun(int i) const {
        if (i < 0 || i >= 3 || quit || changing || !SameTree() || !originals.Retired() || !IsWindowEnabled(frame) ||
            !IsWindowEnabled(pane) || !IsWindowVisible(pane) || IsIconic(frame))
            return false;
        // WS_DISABLED is local to each HWND, even within a nested command dock.
        const auto host = GetParent(pane);
        if (fullPage && (!host || GetParent(host) != frame))
            return false;
        for (auto h = host; h != frame; h = GetParent(h))
            if (!h || !IsWindowEnabled(h))
                return false;
        const auto command = Command(i);
        if (i == 2 && command != zoom)
            return false;
        return CommandEnabled(command);
    }
    void Cancel() {
        ++epoch;
        if (pressed < 0)
            return;
        // ReleaseCapture can synchronously change a dock host. Stop accepting
        // button-up now, but keep its observers until those callbacks return.
        pressed = -1;
        if (GetCapture() == pane) {
            releasing = true;
            ReleaseCapture();
            releasing = false;
        }
        EndPress();
    }
    bool Pointer(HWND source, UINT msg, LPARAM l) {
        const bool client = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK;
        const bool up = msg == WM_NCLBUTTONUP || msg == WM_LBUTTONUP;
        if (up && pressed < 0)
            return false;
        const auto xy = MAKEPOINTS(l);
        POINT point{xy.x, xy.y};
        if (client && !ClientToScreen(source, &point))
            return false;
        auto index = Pick(MAKELPARAM(point.x, point.y));
        if (!up) {
            if (index < 0)
                return false;
            if (pressed >= 0 || releasing || GetCapture() || !CanRun(index))
                return true;
            pressed = index;
            if (!WatchPress()) {
                EndPress();
                return true;
            }
            SetCapture(pane);
            Feedback(index, GetForegroundWindow() == frame, true);
            if (GetCapture() != pane || quit)
                Cancel();
            return true;
        }
        const int was = pressed;
        const bool held = GetCapture() == pane;
        const auto previous = epoch;
        Cancel();
        if (held && was == index && previous + 1 == epoch && !GetCapture() && CanRun(index))
            SendMessageW(frame, WM_SYSCOMMAND, Command(index), 0);
        return true;
    }

    bool ClearNodes() {
        bool ok = originals.Restore();
        for (auto lamp : Strip()) {
            if (!Alive(lamp))
                continue;
            auto parent = ParentOf(lamp);
            if ((parent == row.leading || parent == match.parent) && Alive(parent))
                ok &= api.Remove(parent, lamp);
            if (Alive(lamp) && !ParentOf(lamp))
                api.Destroy(lamp);
            else if (Alive(lamp))
                ok = false;
        }
        const bool arranged = inserted || order.touched;
        ok &= order.Restore();
        if (arranged && !lostFrame && !lostPane && IsChild(frame, pane) && !IsIconic(frame)) {
            MeasureRoot(pane, false);
            InvalidateRect(pane, nullptr, FALSE);
        }
        for (auto p : pins)
            api.Release(p);
        pins.clear();
        grips = {};
        gripWidths = {};
        lights = {};
        originalGlyphs = {};
        inserted = false;
        return ok;
    }
    bool Restore() {
        changing = quit = true;
        Cancel();
        return ClearNodes();
    }
};

struct Binding : Title {
    // Document, reading and File views share the same frame and menu.
    InitialZoomMenu initialMenu;
    SystemZoomMenu zoomMenu;
    HWND owner, pageHost{};
    bool pendingPage{}; // consumed by the first frame layout after creation
    AdapterOwnerWatch watch;
    HANDLE process{};
    unsigned depth{};
    std::unique_ptr<Title> page, reading;
    std::vector<HWND> docks;
    OpenNativeFrameV1 openFrame{};
    NativeFrameLinkV1 system{};
    ClientCaption caption;
    bool sawDocument{};
    void SyncClient() {
        if (system.binding || changing || quit || lostFrame)
            return;
        auto active = [this](Title *t) {
            return t && t->inserted && !t->quit && !t->lostPane && VisibleWithinRoot(t->pane, frame);
        };
        Title *visibleTitle = active(page.get()) ? page.get() : active(reading.get()) ? reading.get() : active(this) ? this : nullptr;
        if (bool(visibleTitle) == caption.state.retired)
            return;
        changing = true;
        if (!visibleTitle)
            caption.Drop(frame);
        else if (visibleTitle->originals.Retired()) {
            caption.Mount(frame);
            // Mount can change the nonclient rim while nested layout is suppressed.
            if (!quit && !visibleTitle->quit && !visibleTitle->lostPane && !lostFrame &&
                !visibleTitle->RefreshGrip())
                visibleTitle->quit = true;
        }
        changing = false;
    }
    bool SystemBusy() const {
        return system.binding && system.busy(system.binding);
    }

    void DropSystem() {
        if (!system.binding)
            return;
        system.release(system.binding);
        if (GetPropW(frame, InlineProperty) == HANDLE(301))
            RemovePropW(frame, InlineProperty);
        if (IsOriginalTitlePending(frame))
            RemovePropW(frame, chrome::OriginalTitleProperty);
    }

    // Some document views hide the entire command dock and give USER32
    // the nonclient area. The menu adapter verifies the actual frame layout
    // before changing anything. Never replace a File or client reading row.
    void SyncSystem() {
        if (!openFrame || changing || quit || lostPane || lostFrame || SystemBusy())
            return;
        const bool client =
            VisibleWithinRoot(pane, frame) || page || reading || (pageHost && IsWindowVisible(pageHost));
        if (system.binding) {
            if (client) {
                changing = true;
                DropSystem();
                changing = false;
            }
            return;
        }
        // Restore WS_CAPTION before 301 verifies a system-owned MDI view.
        if (!client && caption.state.retired) {
            changing = true;
            caption.Drop(frame);
            changing = false;
        }
        if (!sawDocument || client || !SystemCandidate(frame))
            return;
        changing = true;
        Cancel();
        AdapterContextV1 ctx;
        ctx.window = frame;
        ctx.owner = owner;
        ctx.adapterId = profile;
        system.host = this;
        system.resume = [](void *data) { static_cast<Binding *>(data)->watch.Resume(); };
        openFrame(&ctx, &system);
        changing = false;
    }
    static constexpr UINT_PTR dockId = profile + 1;
#ifdef NETUI_SESSION_TRACE
    PageTrace trace{frame, pane};
#endif

    Binding(const AdapterContextV1 &context, const Candidate &found)
        : Title(this, context.window, found), owner(context.owner), pageHost(found.activePage) {}

    void ObserveDocks() {
        HWND dock{};
        while ((dock = FindWindowExW(frame, dock, L"MsoCommandBarDock", nullptr))) {
            if (SetWindowSubclass(dock, Control, dockId, reinterpret_cast<DWORD_PTR>(this)))
                docks.push_back(dock);
        }
    }
    bool MountReading(HWND child) {
        const bool wasChanging = changing;
        Candidate found;
        found.match = FindOfficeCaption(frame, child, nullptr, nullptr, true);
        if (!found.match.parent || !found.row.MatchReading(found.match))
            return false;
        changing = true;
        Cancel();
        reading.reset(new (std::nothrow) Title(this, frame, found));
        if (reading && (!SetWindowSubclass(child, Control, profile, reinterpret_cast<DWORD_PTR>(this)) ||
                        !reading->Build() || reading->quit || quit))
            DropSurface(reading);
        if (reading)
            InvalidateRect(child, nullptr, FALSE);
#ifdef NETUI_SESSION_TRACE
        trace.log << "reading-bound " << child << " mounted " << !!reading << " visible " << !!IsWindowVisible(child)
                  << std::endl;
#endif
        changing = wasChanging;
        if (reading)
            reading->changing = false;
        return !!reading;
    }
    void DockMessage(HWND h, UINT msg, LPARAM l) {
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, Control, dockId);
            docks.erase(std::remove(docks.begin(), docks.end(), h), docks.end());
            return;
        }
        if (changing || quit || reading || msg != WM_WINDOWPOSCHANGING || !l ||
            !(reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW) || IsWindowVisible(pane) ||
            !FrameSupported(frame))
            return;
        // Before the dock shows, NetUI has arranged the new title in a
        // temporary work pane. It transfers that pane into the bar next.
        HWND work{};
        while (!quit && (work = FindWindowExW(frame, work, L"MsoWorkPane", nullptr))) {
            auto host = FindWindowExW(work, nullptr, L"NUIPane", nullptr);
            auto child = host ? FindWindowExW(host, nullptr, L"NetUIHWND", nullptr) : nullptr;
            if (child && child != pane && MountReading(child))
                break;
        }
    }
    void Observe(HWND host) {
        if (pageHost || !FileHost(frame, host))
            return;
        pageHost = host;
        pendingPage = true;
    }
    void PreparePage() {
        if (!pageHost || page || !FrameSupported(frame))
            return;
        auto child = FindWindowExW(pageHost, nullptr, L"NetUIHWND", nullptr);
        if (!child || !IsOfficeNetUIWindow(child))
            return;
        Candidate found;
        auto root = reinterpret_cast<Item>(GetWindowLongPtrW(child, 0));
        if (!Kind(root, "FullpageUIWindow"))
            return;
        // While the parent is hidden NetUI can still be deferring the initial
        // layout. Commit its own pending measure before resolving the group.
        const bool wasChanging = changing;
        if (!IsWindowVisible(pageHost)) {
            changing = true;
            MeasureRoot(child, false);
            changing = wasChanging;
            if (quit || GetParent(child) != pageHost || !pageHost)
                return;
        }
        found.match = FindOfficeCaption(frame, child);
        if (!found.match.parent || !FileTitle(found.match, found.row))
            return;
        Cancel();
        if (reading)
            reading->Cancel();
        page.reset(new (std::nothrow) Title(this, frame, found, true));
        if (!page)
            return;
        changing = true;
        if (!SetWindowSubclass(child, Control, profile, reinterpret_cast<DWORD_PTR>(this)) || !page->Build() ||
            page->quit || quit) {
            DropSurface(page);
        } else {
            page->changing = false;
#ifdef NETUI_SESSION_TRACE
            trace.log << "file-bound " << child << " visible " << !!IsWindowVisible(child) << std::endl;
#endif
            InvalidateRect(child, nullptr, FALSE);
        }
        changing = wasChanging;
    }
    bool AttachOpenPage() {
        if (!pageHost)
            return true;
        if (!FileHost(frame, pageHost) || !VisibleWithinRoot(pageHost, frame) ||
            !SetWindowSubclass(pageHost, Control, profile, reinterpret_cast<DWORD_PTR>(this)))
            return false;
        PreparePage();
        return page && !page->quit && VisibleWithinRoot(page->pane, frame);
    }
    bool DropSurface(std::unique_ptr<Title> &surface) {
        if (!surface)
            return true;
        auto retiring = std::move(surface);
        if (!retiring->lostPane)
            RemoveWindowSubclass(retiring->pane, Control, profile);
        retiring->lostFrame = lostFrame;
        return retiring->Restore();
    }

    LRESULT OnMessage(HWND h, UINT msg, WPARAM w, LPARAM l) {
        const bool top = h == frame;
        if (top && (msg == WM_ENTERMENULOOP || msg == WM_INITMENU || msg == WM_INITMENUPOPUP || msg == WM_EXITMENULOOP))
            zoomMenu.Observe(h, msg, w);
        if (msg == WM_NCDESTROY) {
            if (top) {
                lostFrame = true;
                quit = true;
            }
            if (h == pane) {
                lostPane = true;
                quit = true;
            }
            if (h == pageHost) {
                pageHost = nullptr;
                pendingPage = false;
                if (page)
                    page->quit = true;
            }
            if (reading && h == reading->pane) {
                reading->lostPane = true;
                reading->quit = true;
            }
            if (page && h == page->pane) {
                page->lostPane = true;
                page->quit = true;
            }
            RemoveWindowSubclass(h, Control, profile);
            return DefSubclassProc(h, msg, w, l);
        }
        if (changing || quit)
            return DefSubclassProc(h, msg, w, l);
        // A second view can expose a temporary hidden dock before its
        // first paint. Do not treat initial construction as a mode switch.
        if (!sawDocument && msg == WM_PAINT && (top || h == pane) && IsWindowVisible(pane))
            sawDocument = true;
        if ((top && (msg == WM_NCPAINT || (msg == WM_WINDOWPOSCHANGED && l &&
                                           (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_FRAMECHANGED)))) ||
            (system.binding && h == pane && (msg == WM_SHOWWINDOW || msg == WM_PAINT)))
            SyncSystem();
#ifdef NETUI_SESSION_TRACE
        auto *test = h == pane                       ? static_cast<Title *>(this)
                     : page && h == page->pane       ? page.get()
                     : reading && h == reading->pane ? reading.get()
                                                     : nullptr;
        if (test && trace.hook && msg == RegisterWindowMessageW(L"WindowChanger.NetUI.SkinTest")) {
            changing = true;
            const auto lamps = test->lights;
            bool ok = true;
            if (w == 1) {
                for (auto &p : test->originals.properties)
                    ok &= api.Set(p.node, p.id, p.saved);
                ok &= !test->originals.Retired();
            } else if (w == 2 || w == 3) {
                for (size_t i = 0; i < lamps.size(); ++i)
                    if (w == 3 || i == 1)
                        ok &= api.Remove(test->LampParent(), lamps[i]);
                ok &= !test->SameTree();
            } else if (w == 4 || w == 5) {
                std::array<Item, 1> moved{lamps[1]};
                auto parent = test->LampParent();
                ok = api.Remove(parent, lamps[1]) && api.Insert(parent, moved, w == 5 ? FirstIn(parent) : nullptr) &&
                     !test->SameTree();
            } else if (w == 6 && test == this) {
                // Exchange only the host's glyphs. Retained values, the row,
                // the buttons and all three lamps are otherwise untouched.
                const auto a = match.buttons[0], b = match.buttons[1];
                std::array<Item, 1> left{FirstIn(a)}, right{FirstIn(b)};
                ok = api.Remove(a, left[0]) && api.Remove(b, right[0]) && api.Insert(a, right, nullptr) &&
                     api.Insert(b, left, nullptr) && !SameTree();
            } else
                ok = false;
            changing = false;
            if (!ok || !RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW))
                return 0;
            return !test->quit && (w == 6 || lamps == test->lights) && test->originals.Retired() && test->Leading() &&
                   test->pressed < 0;
        }
#endif
        // The frame receives modal transitions even when an inner title
        // owns capture. Invalidate a release in progress on any cached row.
        if (Escape(msg, w) || msg == WM_ENTERMENULOOP || msg == WM_ENTERSIZEMOVE || (msg == WM_ACTIVATEAPP && !w)) {
            Cancel();
            if (reading)
                reading->Cancel();
            if (page)
                page->Cancel();
        }
        if (top && msg == WM_PARENTNOTIFY) {
            const auto child = reinterpret_cast<HWND>(l);
            if (LOWORD(w) == WM_CREATE)
                Observe(child);
            if (LOWORD(w) == WM_DESTROY && child == pageHost) {
                pendingPage = false;
                RemoveWindowSubclass(pageHost, Control, profile);
                pageHost = nullptr;
                if (page)
                    page->quit = true;
            }
        }
        // The host installs its own window procedure after WM_PARENTNOTIFY.
        // At the next frame layout its hidden NetUI child is already built.
        if (top && pendingPage && msg == WM_WINDOWPOSCHANGING && pageHost) {
            pendingPage = false;
            if (GetParent(pageHost) == frame)
                SetWindowSubclass(pageHost, Control, profile, reinterpret_cast<DWORD_PTR>(this));
        }
        if (msg == WM_WINDOWPOSCHANGING && (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_SHOWWINDOW)) {
            if (h == pageHost)
                PreparePage();
            // A cached frame can reset both the zoom state and the old
            // buttons while its command dock is hidden. Reconcile the
            // existing row before Windows shows the frame again.
            if ((top && !page && !IsWindowVisible(frame)) ||
                (h == pane && !IsWindowVisible(pane) && mirrored != MirrorPane())) {
                changing = true;
                Cancel();
                if (!Refresh(true))
                    quit = true;
                changing = false;
            }
        }
        if (page && h == pageHost && msg == WM_WINDOWPOSCHANGED &&
            (reinterpret_cast<WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW))
            page->quit = true;
        auto &title = page && (h == page->pane || h == pageHost || (top && IsWindowVisible(page->pane))) ? *page
                      : reading && (h == reading->pane || (top && IsWindowVisible(reading->pane)))
                          ? *reading
                          : static_cast<Title &>(*this);
        // Full screen may hide the command dock, leaving its pane with
        // no show notification when the dock returns. Finish the skipped
        // refresh once, before painting or accepting input on that row.
        const bool painting = h == title.pane && msg == WM_PAINT;
        if ((title.deferredRefresh &&
             (painting || msg == WM_NCHITTEST || msg == WM_LBUTTONDOWN || msg == WM_NCLBUTTONDOWN)) ||
            (painting && !title.quit && IsWindowVisible(h) && title.NeedsRepair())) {
            changing = true;
            title.Cancel();
            if (!title.Refresh())
                title.quit = true;
            changing = false;
            if (title.quit)
                return DefSubclassProc(h, msg, w, l);
        }
        LRESULT reply{};
        if (top && !system.binding && caption.Handle(frame, msg, w, l, reply))
            return reply;
        switch (msg) {
        case WM_WINDOWPOSCHANGED:
            // Programmatic moves can return a frame or its caption to the
            // same hit target without a sizing loop or a capture change.
            if (l) {
                const auto flags = reinterpret_cast<const WINDOWPOS *>(l)->flags;
                if (!(flags & SWP_NOMOVE) || (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))
                    title.Cancel();
            }
            break;
        case WM_CAPTURECHANGED:
            if (!title.releasing && h == title.pane) {
                title.EndPress();
                ++title.epoch;
            }
            break;
        case WM_MOUSEMOVE:
        case WM_NCMOUSEMOVE: {
            if (h != title.pane && !top) break;
            const auto xy = MAKEPOINTS(l);
            POINT pt{xy.x, xy.y};
            if (msg == WM_MOUSEMOVE && !ClientToScreen(h, &pt)) break;
            const auto index = title.Pick(MAKELPARAM(pt.x, pt.y));
            if (index >= 0) {
                TRACKMOUSEEVENT t{sizeof(t), DWORD(TME_LEAVE | (msg == WM_NCMOUSEMOVE ? TME_NONCLIENT : 0)), h};
                TrackMouseEvent(&t);
            }
            title.Feedback(index, GetForegroundWindow() == frame);
            break;
        }
        case WM_MOUSELEAVE:
        case WM_NCMOUSELEAVE:
            title.Feedback(-1, GetForegroundWindow() == frame);
            break;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE)
                title.Cancel();
            title.Feedback(-1, LOWORD(w) != WA_INACTIVE);
            break;
        case WM_ENABLE:
        case WM_CANCELMODE:
        case WM_KILLFOCUS:
        case WM_SHOWWINDOW:
            title.Cancel();
            break;
        case WM_NCHITTEST:
            if (top) {
                auto result = DefSubclassProc(h, msg, w, l);
                if ((result == HTSYSMENU || result == HTCAPTION) && title.Pick(l) >= 0)
                    return HTCLIENT;
                return quit || system.binding ? result : caption.Hit(frame, w, l, result);
            }
            break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONUP:
        case WM_NCLBUTTONDBLCLK:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            if (title.Pointer(h, msg, l))
                return 0;
            break;
        case WM_SIZE:
        case WM_STYLECHANGED:
        case WM_THEMECHANGED:
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
        case WM_DWMCOMPOSITIONCHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE: {
            title.Cancel();
            auto result = DefSubclassProc(h, msg, w, l);
            if (!quit && !changing) {
                changing = true;
                if (!title.Refresh())
                    title.quit = true;
                changing = false;
            }
            return result;
        }
        }
        return DefSubclassProc(h, msg, w, l);
    }

    static LRESULT CALLBACK Control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Binding *>(data);
        const bool busy = self.changing || self.depth || self.SystemBusy();
        if (h == self.frame) {
            if (msg == QueryMessage())
                return busy ? TransitionBusy : Acknowledged;
            if (msg == DiagnosticMessage())
                return w == static_cast<WPARAM>(Metric::AdapterMode) ? profile : 0;
            if (msg == DetachMessage()) {
                if (reinterpret_cast<HWND>(w) != self.owner || !self.watch.Matches(l))
                    return 0;
                if (busy)
                    return TransitionBusy;
                return self.Release() ? Acknowledged : 0;
            }
            if (self.watch.Take(msg, w, l)) {
                if (self.watch.ReleaseRequested() || !IsWindow(self.owner) ||
                    WaitForSingleObject(self.process, 0) == WAIT_OBJECT_0) {
                    if (busy)
                        self.watch.Defer();
                    else
                        self.Release();
                }
                return 0;
            }
        }
        ++self.depth;
        LRESULT result;
        if (id == profile) {
            result = self.OnMessage(h, msg, w, l);
        } else if (id == dockId) {
            self.DockMessage(h, msg, l);
            result = DefSubclassProc(h, msg, w, l);
        } else {
            // Only a held press observes intermediate hosts and the focused child.
            // Never route their own input or layout through the caption.
            auto &title = *reinterpret_cast<Title *>(id);
            // An ancestor can carry the whole pane away and back without
            // moving it locally. Ignore unrelated editor layout changes.
            if (msg == WM_WINDOWPOSCHANGED && l) {
                const auto flags = reinterpret_cast<const WINDOWPOS *>(l)->flags;
                constexpr UINT unchanged = SWP_NOMOVE | SWP_NOSIZE;
                if ((flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)) ||
                    ((flags & unchanged) != unchanged && IsChild(h, title.pane)))
                    title.Cancel();
            } else if (msg == WM_THEMECHANGED || msg == WM_DPICHANGED || win32_mdi::TitlePaletteChanged(msg, w)) {
                // A command dock can consume the update without forwarding
                // it to the caption. The focused editor is not a title host.
                if (IsChild(h, title.pane))
                    title.Cancel();
            } else if (Escape(msg, w) || msg == WM_KILLFOCUS || msg == WM_ENABLE || msg == WM_CANCELMODE ||
                       msg == WM_SHOWWINDOW || msg == WM_DESTROY || msg == WM_NCDESTROY || msg == WM_STYLECHANGED)
                title.Cancel();
            result = DefSubclassProc(h, msg, w, l);
        }
        if (!--self.depth && !self.changing) {
            if ((self.reading && self.reading->quit) || (self.page && self.page->quit)) {
                self.changing = true;
                if (self.reading && self.reading->quit)
                    self.DropSurface(self.reading);
                if (self.page && self.page->quit)
                    self.DropSurface(self.page);
                // Zoom can change while another title is in front.
                if (!self.quit && self.reading && !self.reading->Refresh())
                    self.DropSurface(self.reading);
                if (!self.quit && !self.Refresh())
                    self.quit = true;
                self.changing = false;
            }
            if (!self.quit && (msg == WM_SHOWWINDOW || msg == WM_WINDOWPOSCHANGED || msg == WM_NCDESTROY ||
                               msg == WM_NCPAINT || msg == WM_SIZE || msg == WM_STYLECHANGED ||
                               (msg == WM_PAINT && !self.caption.state.retired)))
                self.SyncClient();
            if (self.quit)
                self.Release();
            else
                self.watch.Resume();
        }
        return result;
    }
    bool Release() {
        quit = changing = true;
        Cancel();
        if (!lostFrame)
            caption.Drop(frame);
        DropSystem();
        if (pageHost)
            RemoveWindowSubclass(pageHost, Control, profile);
        for (auto dock : docks)
            RemoveWindowSubclass(dock, Control, dockId);
        bool ok = DropSurface(reading);
        ok &= DropSurface(page);
        ok &= Restore();
        if (!lostPane)
            RemoveWindowSubclass(pane, Control, profile);
        if (!lostFrame) {
            RemoveWindowSubclass(frame, Control, profile);
            if (GetPropW(frame, OwnerProperty) == owner)
                for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                    RemovePropW(frame, key);
        }
        watch.Stop();
        if (process)
            CloseHandle(process);
        delete this;
        return ok;
    }
    DWORD Attach(HWND activeReading, bool activeSystem) {
        initialMenu.Capture(frame);
        DWORD pid{};
        GetWindowThreadProcessId(owner, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!process || !watch.Start(frame, process, owner) ||
            !SetWindowSubclass(frame, Control, profile, reinterpret_cast<DWORD_PTR>(this)) ||
            !SetWindowSubclass(pane, Control, profile, reinterpret_cast<DWORD_PTR>(this)) || !Build() || quit ||
            !AttachOpenPage() || quit || (activeReading && !MountReading(activeReading)) || quit ||
            watch.ReleaseRequested() || GetPropW(frame, RequestProperty) != owner || GetPropW(frame, OwnerProperty) ||
            !SetPropW(frame, OwnerProperty, owner)) {
            Release();
            return ERROR_NOT_SUPPORTED;
        }
        ObserveDocks();
        changing = false;
        if (activeSystem) {
            // No editor paint precedes late attachment. Require the native
            // adapter to verify the active MDI child and take the row now.
            sawDocument = true;
            ++depth;
            SyncSystem();
            --depth;
            if (!system.binding || quit || watch.ReleaseRequested()) {
                Release();
                return ERROR_NOT_SUPPORTED;
            }
        }
        SyncClient();
        if (quit) {
            Release();
            return ERROR_NOT_SUPPORTED;
        }
        InvalidateRect(pane, nullptr, FALSE);
        watch.Resume();
        return ERROR_SUCCESS;
    }
};

bool Title::CommandEnabled(UINT command) const {
    return binding->initialMenu.Enabled(frame, command, true);
}

bool Title::WatchPress() {
    auto watch = [this](HWND h) {
        if (!h || !SetWindowSubclass(h, Binding::Control, reinterpret_cast<UINT_PTR>(this),
                                     reinterpret_cast<DWORD_PTR>(binding)))
            return false;
        pressHosts.push_back(h);
        return true;
    };
    // File pages already observe their sole host for the lifetime of the page.
    if (!fullPage)
        for (auto h = GetParent(pane); h != frame; h = GetParent(h))
            if (!watch(h))
                return false;

    // Capture routes the mouse to the pane, but Escape still goes to the
    // editor. Observe it only for this gesture, without moving keyboard focus.
    auto focus = GetFocus();
    if (focus && focus != pane && IsChild(frame, focus) &&
        GetWindowThreadProcessId(focus, nullptr) == GetCurrentThreadId() &&
        std::find(pressHosts.begin(), pressHosts.end(), focus) == pressHosts.end())
        return watch(focus);
    return true;
}

void Title::EndPress() {
    pressed = -1;
    for (auto h : pressHosts)
        RemoveWindowSubclass(h, Binding::Control, reinterpret_cast<UINT_PTR>(this));
    pressHosts.clear();
    Feedback(-1, GetForegroundWindow() == frame);
}
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    Candidate candidate;
    if (styler::netui::Floating::Eligible(context))
        return ERROR_SUCCESS;
    return candidate.Find(context) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}

static DWORD AttachDocument(const styler::AdapterContextV1 *context, styler::OpenNativeFrameV1 open) {
    Candidate candidate;
    if (styler::netui::Floating::Eligible(context))
        return styler::netui::Floating::Attach(*context);
    if (!candidate.Find(context) || (candidate.activeSystem && !open) ||
        GetPropW(context->window, styler::RequestProperty) != context->owner)
        return ERROR_NOT_SUPPORTED;
    auto binding = new (std::nothrow) Binding(*context, candidate);
    if (!binding)
        return ERROR_NOT_ENOUGH_MEMORY;
    binding->openFrame = open;
    return binding->Attach(candidate.activeReading, candidate.activeSystem);
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *context) {
    return AttachDocument(context, nullptr);
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *context,
                                                                            styler::OpenNativeFrameV1 open) {
    return open ? AttachDocument(context, open) : MacdowsTitleLayoutProbeV1(context);
}
