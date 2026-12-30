#pragma once
#include "../../netui-file-page.h"
#include <array>
#include <algorithm>
#include <commctrl.h>
#include <string_view>

// A single reversible operation on the test desktop's blank document.
// Use the framework's own AppFrameHelper, collection and layout policies.
// No absolute layoutposition, padding, left/top, or outer window resize.
namespace {
bool OfficeFlowAllowed() {
    wchar_t name[128]{};
    DWORD needed{};
    return GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), &needed) &&
           std::wstring_view(name).starts_with(L"WindowChanger-Capture-");
}
// In the editor the outer frame normally reports HTCAPTION over each
// AppFrameHelper. Its old icon slot would report HTSYSMENU over the new red
// light. Forward the existing hit-test message unchanged to NetUI. Leave
// every other system-menu hit and the whole ribbon to their original owners.
struct CaptionRoute {
    HWND frame{}, root{};
    bool nested{};
    static constexpr UINT_PTR id = 0x4e554946;
    static LRESULT CALLBACK Proc(HWND h, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<CaptionRoute*>(data);
        if (message == WM_NCDESTROY) {
            self.Reset();
            return DefSubclassProc(h, message, w, l);
        }
        if (message != WM_NCHITTEST || self.nested) return DefSubclassProc(h, message, w, l);
        self.nested = true;
        const auto native = DefSubclassProc(h, message, w, l);
        const bool lamp = native == HTSYSMENU && self.frame == h && IsChild(h, self.root) &&
                          SendMessageW(self.root, message, w, l) == HTCLOSE;
        self.nested = false;
        return lamp ? HTCAPTION : native;
    }
    bool Mount(HWND window, HWND pane) {
        DWORD_PTR data{};
        if (GetWindowSubclass(window, Proc, id, &data) ||
            !SetWindowSubclass(window, Proc, id, reinterpret_cast<DWORD_PTR>(this))) return false;
        frame = window;
        root = pane;
        return true;
    }
    void Reset() {
        if (frame) RemoveWindowSubclass(frame, Proc, id);
        frame = root = nullptr;
    }
    ~CaptionRoute() { Reset(); }
};

// Sample native hits only after layout. None of these points are
// inputs to element creation, insertion, sizing or command selection.
struct Observation {
    HWND frame{}, root{};
    struct Source { uintptr_t id{}; POINT point{}; };
    Source sources[3]{};
    bool complete{};
    void Original(std::ostream& report, const CaptionSelection& group) {
        auto file = OfficeReportPath(L"office-input-");
        std::ifstream input(file.replace_extension(L".txt"));
        complete = true;
        Source sample;
        while (input >> sample.id >> sample.point.x >> sample.point.y) {
            auto it = std::find(std::begin(group.buttons), std::end(group.buttons),
                                reinterpret_cast<Item>(sample.id));
            if (it == std::end(group.buttons)) continue; // A file page has a fourth non-system button.
            sources[it - std::begin(group.buttons)] = sample;
        }
        for (auto& source : sources) complete &= source.id != 0;
        SystemHits(report, "systemBefore");
    }
    void SystemHits(std::ostream& report, const char* name) const {
        report << '"' << name << "\":[";
        if (complete) {
            for (auto& source : sources) {
                if (&source != sources) report << ',';
                auto pos = MAKELPARAM(source.point.x,source.point.y);
                report << '[' << SendMessageW(frame, WM_NCHITTEST, 0, pos) << ','
                       << SendMessageW(root, WM_NCHITTEST, 0, pos) << ']';
            }
        }
        report << "],";
    }
    void Mounted(std::ostream& report, const std::array<Item,3>& lamps, const COLORREF (&colors)[3]) const {
        SystemHits(report, "systemDuring");
        report << "\"lampHits\":[";
        for (auto lamp : lamps) {
            auto cell = Measured(lamp);
            POINT point{cell.x + cell.w/2, cell.y + cell.h/2};
            ClientToScreen(root, &point);
            if (lamp != lamps[0]) report << ',';
            auto pos = MAKELPARAM(point.x, point.y);
            report << '[' << SendMessageW(frame, WM_NCHITTEST, 0, pos) << ','
                   << SendMessageW(root, WM_NCHITTEST, 0, pos) << ']';
        }
        report << "],";
        RECT r{};
        GetClientRect(root, &r);
        auto dc = GetDC(root);
        auto memory = CreateCompatibleDC(dc);
        auto bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
        if (memory && bitmap) {
            auto saved = SelectObject(memory, bitmap);
            const auto printed = PrintWindow(root, memory, PW_CLIENTONLY);
            report << "\"printed\":" << printed << ",\"colors\":[";
            for (unsigned i = 0; i < lamps.size(); ++i) {
                const auto cell = Measured(lamps[i]);
                unsigned pixels{};
                for (auto y=cell.y; y<cell.y+cell.h; ++y)
                    for (auto x=cell.x; x<cell.x+cell.w; ++x)
                        if (GetPixel(memory, x, y) == colors[i]) ++pixels;
                if (i) report << ',';
                report << pixels;
            }
            report << "],";
            SelectObject(memory, saved);
        }
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        ReleaseDC(root, dc);
    }
};

void TestOfficeFlow(HWND frame) {
    std::ofstream report(OfficeReportPath(L"office-flow-"));
    if (!report) return;
    auto match = FindOfficeCaption(frame, nullptr);
    NetUI api{modules[0].base};
    DocumentRow row;
    const bool filePage = match.parent && FileTitle(match, row);
    if (!match.parent || (GetWindowLongW(frame, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ||
        !api.Known() || (!filePage && !row.Match(match))) {
        report << "{\"matched\":false,\"api\":" << api.Known() << ",\"commands\":" << !!match.parent << "}";
        return;
    }
    report << "{\"matched\":true,\"filePage\":" << filePage << ",\"leading\":" << uintptr_t(row.leading) << ",\"caption\":" << uintptr_t(row.caption)
           << ",\"toolbar\":" << uintptr_t(row.toolbar) << ",\"original\":["
           << uintptr_t(match.buttons[0]) << ',' << uintptr_t(match.buttons[1]) << ',' << uintptr_t(match.buttons[2])
           << "]," << std::flush;
    if (filePage) {
        // Compare the title branch to the page and navigation branches.
        // Report allocations only, do not feed them to the native layout.
        report << "\"branches\":[";
        auto root = reinterpret_cast<Item>(GetWindowLongPtrW(match.root, 0));
        auto content = FirstIn(NextOf(FirstIn(FirstIn(root))));
        auto emit = [&](Item node, auto&& walk, int limit) -> void {
            if (!node || limit < 0) return;
            std::string name;
            ClassName(node, name);
            auto value = Measured(node);
            report << '[' << uintptr_t(node) << ',' << uintptr_t(ParentOf(node)) << ",\"" << name << "\","
                   << value.x << ',' << value.y << ',' << value.w << ',' << value.h << "],";
            if (name == "ScrollViewer" || name == "OfficeCaption") return;
            for (auto child : ChildrenOf(node)) walk(child, walk, limit-1);
        };
        emit(content, emit, 9);
        report << "null],";
    }
    Observation observation{frame, match.root};
    observation.Original(report, match);
    const auto previous = ChildrenOf(row.leading);
    const auto commands = ChildrenOf(match.parent);
    const auto oldBar = Measured(row.toolbar);
    std::vector<Item> pins;
    auto pin = [&](Item node) {
        if (!node) return false;
        if (auto value = api.Pin(node)) { pins.push_back(value); return true; }
        return false;
    };
    auto live = [](Item node) { return node && (Value<BYTE>(node + 0x64) & 0xc) < 8; };
    bool ok = pin(row.leading) && pin(row.toolbar) && pin(row.inset) && pin(row.line) &&
              pin(row.trailing) && pin(row.caption) && pin(match.parent);
    const int actions[]{SC_CLOSE,SC_MINIMIZE,match.zoomCommand};
    constexpr int hits[]{HTCLOSE,HTMINBUTTON,HTMAXBUTTON};
    constexpr COLORREF colors[]{RGB(255,95,87), RGB(255,189,46), RGB(40,200,64)};
    std::array<Item,3> lamps{};
    for (int i=0; ok && i<3; ++i) {
        ok = pin(match.buttons[i]) && api.Create(lamps[i]) && pin(lamps[i]) &&
             api.Style(lamps[i], actions[i], hits[i], colors[i]);
    }
    report << "\"created\":" << ok << ',' << std::flush;
    FilePageOrder order{api};
    if (ok && filePage) ok = order.Identify(row) && pin(order.surface) && pin(order.columns) &&
        pin(order.stack) && pin(order.body) && pin(order.heading) && pin(order.rail) && order.Expand();
    report << "\"prepared\":" << ok << ',' << std::flush;
    const bool inserted = ok && api.Insert(row.leading, lamps, row.inset);
    report << "\"inserted\":" << inserted << ',' << std::flush;
    if (inserted) MeasureRoot(match.root, false);
    const bool expanded = !filePage || (inserted && order.Arranged());
    if (filePage && inserted) {
        report << "\"expandedLayout\":[";
        for (auto node : {order.surface, order.stack, order.heading, order.columns, order.rail, order.body}) {
            const auto c = Measured(node);
            if (node != order.surface) report << ',';
            report << '[' << c.x << ',' << c.y << ',' << c.w << ',' << c.h << ']';
        }
        report << "],";
    }
    auto children = ChildrenOf(row.leading);
    bool ordered = inserted && children == std::vector<Item>{lamps[0], lamps[1], lamps[2], row.inset, row.toolbar};
    report << "\"ordered\":" << ordered << ",\"layout\":[";
    for (auto child : children) {
        auto c = Measured(child);
        if (child != children.front()) report << ',';
        report << '[' << c.x << ',' << c.y << ',' << c.w << ',' << c.h << ']';
    }
    auto bar = Measured(row.toolbar);
    bool physicalLeft = true;
    if (filePage) {
        const auto root = reinterpret_cast<Item>(GetWindowLongPtrW(match.root, 0));
        for (auto parent = row.line; parent && parent != root; parent = ParentOf(parent))
            physicalLeft &= Measured(parent).x == 0;
    }
    bool flow = expanded && physicalLeft && ordered && Measured(lamps[0]).x == 0 && bar.w == oldBar.w &&
                (filePage ? bar.x + bar.w == Measured(row.line).w : bar.x > oldBar.x && Measured(row.trailing).x >= bar.x + bar.w);
    LONG end = 0;
    if (flow) for (auto lamp : lamps) {
        auto cell = Measured(lamp);
        flow &= cell.x >= end && cell.w > 0 && cell.h > 0;
        end = cell.x + cell.w;
    }
    flow &= bar.x >= end;
    if (filePage) {
        const auto title = Measured(row.inset);
        flow &= title.x >= end && title.w > 0 && title.x + title.w <= bar.x;
    }
    report << "],\"flow\":" << flow << ",\"trailing\":" << Measured(row.trailing).x << ',' << std::flush;

    bool restored = true;
    OriginalGroup original{api};
    CaptionRoute route;
    bool handedOff{};
    if (flow && ChildrenOf(match.parent) == commands &&
        pin(FirstIn(match.buttons[0])) && pin(FirstIn(match.buttons[1])) && pin(FirstIn(match.buttons[2])) &&
        original.Save(match) && route.Mount(frame, match.root) && original.Retire()) {
        MeasureRoot(match.root);
        auto now = FindOfficeCaption(frame, nullptr);
        handedOff = original.Retired() && now.parent == row.leading &&
                    std::equal(lamps.begin(), lamps.end(), now.buttons) &&
                    ChildrenOf(row.leading) == children && ChildrenOf(match.parent) == commands;
    }
    report << "\"handedOff\":" << handedOff << ',' << std::flush;
    if (handedOff) observation.Mounted(report, lamps, colors);
    route.Reset();
    restored &= original.Restore();
    for (auto lamp : lamps) {
        if (!live(lamp)) continue;
        if (ParentOf(lamp) == row.leading) restored &= api.Remove(row.leading, lamp);
        if (live(lamp) && !ParentOf(lamp)) api.Destroy(lamp);
        else if (live(lamp)) restored = false;
    }
    restored &= order.Restore();
    if (inserted || order.touched) MeasureRoot(match.root);
    restored &= ChildrenOf(row.leading) == previous && ChildrenOf(match.parent) == commands &&
                Measured(row.toolbar).x == oldBar.x && Measured(row.toolbar).w == oldBar.w;
    observation.SystemHits(report, "systemAfter");
    for (auto pin : pins) api.Release(pin);
    report << "\"restored\":" << restored << "}\n";
}
} // namespace
