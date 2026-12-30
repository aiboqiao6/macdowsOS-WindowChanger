#pragma once
#include "txgui-live-state.h"
#include "txgui-split-select.h"
#include <string_view>

namespace txsplit {
bool PrivateWindow(const styler::AdapterContextV1* c) {
    wchar_t name[128]{};
    DWORD bytes{};
    return styler::ValidContext(c) && c->adapterId == 300 &&
           GetWindowThreadProcessId(c->window, nullptr) == GetCurrentThreadId() &&
           GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), &bytes) &&
           std::wstring_view(name).starts_with(L"WindowChanger-StartupTest-Capture-") &&
           GetAncestor(c->window, GA_ROOT) == c->window && IsWindowVisible(c->window) &&
           IsWindowEnabled(c->window) && !IsIconic(c->window) && !IsZoomed(c->window) &&
           !(GetWindowLongW(c->window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) && !GetCapture() &&
           !GetPropW(c->window, styler::OwnerProperty);
}

// Test input and measurement only. These positions never enter any setter.
bool Sample(Owner& host, Node n, POINT* client = nullptr) {
    RECT r{};
    if (!Screen(n, r)) return false;
    POINT point{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    if (Hit(host.popup, point) != n) return false;
    if (!client) return true;
    *client = point;
    return ScreenToClient(host.window, client) != FALSE;
}

struct Input {
    Owner& host;
    Route route;
    bool down{};
    unsigned closeVetoes{};
    static constexpr UINT_PTR id = 0x53474649;
    explicit Input(Owner& h) : host(h), route(h) {
        host.receiver = this;
        host.listen = [](Owner& h, bool start) {
            return (start ? SetWindowSubclass(h.window, Messages, id, reinterpret_cast<DWORD_PTR>(h.receiver)) :
                            RemoveWindowSubclass(h.window, Messages, id)) != FALSE;
        };
    }
    ~Input() {
        route.Detach();
        if (host.input) host.RestoreInput(nullptr, nullptr);
    }
    static LRESULT CALLBACK Messages(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Input*>(data);
        if (m == WM_SYSCOMMAND && (w & 0xfff0) == SC_CLOSE) {
            ++self.closeVetoes;
            return 0; // Test-only veto. Do not enter the application's exit flow.
        }
        if (m == LayerFilter::Changed()) {
            if (self.down) self.route.CancelStalePress();
            return 0;
        }
        if (m == WM_CAPTURECHANGED || m == WM_CANCELMODE) self.down = false;
        if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || (m == WM_LBUTTONUP && self.down)) {
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto hit = ClientToScreen(h, &point) ? Hit(self.host.popup, point) : nullptr;
            if (m == WM_LBUTTONUP) {
                self.down = false;
                self.route.Up(hit);
                return 0;
            }
            if (hit && self.route.Down(hit)) {
                self.down = true;
                return 0;
            }
        }
        return DefSubclassProc(h, m, w, l);
    }
    bool CoverCycle(std::ostream& log) {
        // In the private job, briefly show the existing empty input layer.
        // The application has already dismissed its startup UI.
        if (host.layers.size() != 1) return false;
        auto layer = host.layers.front().frame.Get();
        OrderNode initial;
        if (!initial.Read(layer) || !initial.hidden || !initial.enabled) return false;
        POINT at{};
        auto h = host.window;
        auto red = host.lights[0].Get();
        if (!Sample(host, red, &at)) return false;
        const auto revision = host.InputRevision();
        const auto point = MAKELPARAM(at.x, at.y);
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, point);
        if (!down || GetCapture() != h) return false;
        const bool shown = SUCCEEDED(host.set(layer, L"hidden", L"false"));
        const bool intercepted = shown && !Sample(host, red) && IsWindowEnabled(h);
        const bool released = !GetCapture() && !down;
        const bool hidden = SUCCEEDED(host.set(layer, L"hidden", L"true"));
        SendMessageW(h, WM_LBUTTONUP, 0, point);
        const bool safe = !host.dispatches && !closeVetoes && !GetCapture() && !down;
        log << ",\"layerChanges\":" << host.InputRevision() - revision
            << ",\"intercepted\":" << intercepted << ",\"captureCancelled\":" << released
            << ",\"staleSuppressed\":" << safe;
        if (!hidden || !Sample(host, red) || !Sample(host, host.extra) || !host.Fits()) return false;
        for (auto n : host.originals) if (!host.Retired(n)) return false;
        // A non-title capture on this same window must remain untouched.
        SetCapture(h);
        bool other = GetCapture() == h;
        other &= SUCCEEDED(host.set(layer, L"hidden", L"false")) && GetCapture() == h;
        other &= SUCCEEDED(host.set(layer, L"hidden", L"true")) && GetCapture() == h;
        if (GetCapture() == h) ReleaseCapture();
        log << ",\"businessCaptureKept\":" << other;
        return intercepted && released && safe && other;
    }
    bool Click(Node light, bool cancel, bool rewriteSkin = false) {
        POINT at{};
        if (!Sample(host, light, &at)) return false;
        auto point = MAKELPARAM(at.x, at.y);
        auto h = host.window;
        SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, point);
        if (!down || GetCapture() != h) return false;
        if (cancel) route.Cancel();
        bool intact = true;
        if (rewriteSkin) {
            // No WM_THEMECHANGED or manual refresh. Exercise both property
            // orders during a held click, and check before the next setter.
            for (auto n : host.originals) {
                for (bool show : {n != host.originals[1], n == host.originals[1]}) {
                    intact &= SUCCEEDED(host.set(n, show ? L"hidden" : L"enable", show ? L"false" : L"true"));
                    intact &= host.Retired(n);
                }
            }
        }
        SendMessageW(h, WM_LBUTTONUP, 0, point);
        return intact && !down && !GetCapture();
    }
};

void Rectangles(Owner& host, std::ostream& log) {
    log << ",\"bounds\":[";
    bool first = true;
    for (Node n : {host.root, host.title, host.leading.Get(), host.lights[0].Get(), host.lights[1].Get(),
                   host.lights[2].Get(), host.header, host.content, host.commands, host.extra}) {
        if (!first) log << ',';
        first = false;
        RECT r{};
        Screen(n, r);
        log << '[' << r.left << ',' << r.top << ',' << r.right << ',' << r.bottom << ']';
    }
    log << ']';
}

bool Exercise(HWND hwnd, Node popup, std::ostream& log) {
    OrderTree before, after;
    Owner host;
    host.window = hwnd;
    host.popup = popup;
    Parts parts;
    if (!ReadOrderTree(popup, before)) { log << ",\"stop\":\"read tree\""; return false; }
    log << ",\"nodes\":" << before.size();
    if (!Selector{}.Select(host, parts) || !host.ReadItems(host.content, host.navigation) ||
        !Sample(host, host.extra) || !std::all_of(host.originals.begin(), host.originals.end(),
            [&](Node n) { return Sample(host, n); }) || !host.Prepare()) {
        log << ",\"stop\":\"" << host.stage << '"';
        return false;
    }
    std::vector<Node> originalHits;
    for (auto& item : host.navigation) {
        auto& n = before.at(reinterpret_cast<uintptr_t>(item.Get()));
        if (n.visible && n.enabled && n.button && Sample(host, item.Get())) originalHits.push_back(item.Get());
    }
    WINDOWPLACEMENT placement{sizeof(placement)};
    if (!GetWindowPlacement(hwnd, &placement)) return false;
    parts.anchors = Owner::Align;
    Input input(host);
    Row row{host.leading.Get(), host.commands};
    for (unsigned i = 0; i < 3; ++i) row.buttons[i] = {host.originals[i], host.lights[i].Get()};
    host.stage = "move original stacks";
    const bool mounted = input.route.Mount(hwnd, parts, row);
    log << ",\"mounted\":" << mounted << ",\"stage\":\"" << host.stage << '"';
    Rectangles(host, log);
    bool retired = mounted, hit = mounted, preserved{}, paint = mounted, cancelled{}, refreshed{};
    bool maximized{}, normal{}, minimized{}, returned{}, vetoed{};
    unsigned kept{};
    if (mounted) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        log << ",\"paints\":[";
        for (unsigned i = 0; i < 3; ++i) {
            auto& glyph = host.glyphs[i];
            retired &= host.Retired(host.originals[i]);
            POINT client{};
            hit &= Sample(host, host.lights[i].Get(), &client) && ClientToScreen(hwnd, &client) &&
                   SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(client.x, client.y)) == HTCLIENT;
            paint &= glyph->paints && !glyph->rejected;
            if (i) log << ',';
            log << '[' << glyph->paints << ',' << glyph->rejected << ']';
        }
        log << ']';
        txstack::Snapshot now;
        std::vector<Ptr> items;
        RECT current{};
        preserved = host.stacks.Capture(host.commands, now) && now.Same(host.actions) &&
                    host.ReadItems(host.content, items) && items == host.navigation &&
                    Screen(host.extra, current) && EqualRect(&before.at(reinterpret_cast<uintptr_t>(host.extra)).screen,
                                                           &current) && Sample(host, host.extra);
        for (auto item : originalHits) kept += Sample(host, item);
        preserved &= kept == originalHits.size();
        if (host.column) {
            auto lower = parts.afterHeader;
            auto& original = before.at(reinterpret_cast<uintptr_t>(lower));
            OrderNode observed;
            observed.parent = reinterpret_cast<uintptr_t>(host.sidebar);
            bool intact = Parent(lower, host.sidebar) && observed.Read(lower) && original.SameState(observed) &&
                          host.StackSequence(host.sidebar, {host.reservedRow.Get(), lower});
            log << ",\"secondRowIntact\":" << intact;
            preserved &= intact;
        }
        cancelled = hit && input.Click(host.lights[0].Get(), true) && !host.dispatches;
        log << ",\"upperLayers\":" << host.layers.size();
        bool covered = cancelled && input.CoverCycle(log);
        log << ",\"coverCycle\":" << covered;
        auto revision = host.InputRevision();
        bool skin = covered && input.Click(host.lights[0].Get(), false, true) &&
                    !host.dispatches && !input.closeVetoes && host.Fits() && Sample(host, host.extra);
        log << ",\"skinWhileHeld\":" << skin << ",\"attributeRepairs\":" << host.InputRevision() - revision;
        refreshed = skin && input.route.Refresh() && input.route.Refresh(true) && host.Fits();
        auto working = [&] {
            return input.route.Refresh() && host.Fits() && Sample(host, host.extra) &&
                std::all_of(row.buttons.begin(), row.buttons.end(), [&](const auto& pair) {
                    return host.Retired(pair.original) && Sample(host, pair.light);
                });
        };
        if (preserved && refreshed) {
            const auto style = GetWindowLongW(hwnd, GWL_EXSTYLE);
            SetWindowLongW(hwnd, GWL_EXSTYLE, style | WS_EX_LAYOUTRTL);
            const bool mirrored = host.reflected && working();
            const auto mirroredHits = std::count_if(originalHits.begin(), originalHits.end(),
                [&](Node item) { return Sample(host, item); });
            std::vector<Ptr> mirroredItems;
            const bool actions = host.stacks.Capture(host.commands, now) && now.Same(host.actions) &&
                                 host.ReadItems(host.content, mirroredItems) && mirroredItems == host.navigation &&
                                 Sample(host, host.extra);
            SetWindowLongW(hwnd, GWL_EXSTYLE, GetWindowLongW(hwnd, GWL_EXSTYLE) & ~WS_EX_LAYOUTRTL);
            const bool directionRestored = !host.reflected && working() && Screen(host.extra, current) &&
                EqualRect(&before.at(reinterpret_cast<uintptr_t>(host.extra)).screen, &current);
            log << ",\"mirrored\":" << mirrored << ",\"mirroredActions\":" << actions
                << ",\"mirroredNavigationHits\":" << mirroredHits << ",\"directionRestored\":" << directionRestored;
            preserved &= mirrored && actions && size_t(mirroredHits) == originalHits.size() && directionRestored;
        }
        if (retired && hit && paint && preserved && cancelled && refreshed) {
            vetoed = input.Click(host.lights[0].Get(), false) && input.closeVetoes == 1 && working();
            maximized = input.Click(host.lights[2].Get(), false) && IsZoomed(hwnd) && working();
            normal = maximized && input.Click(host.lights[2].Get(), false) &&
                     !IsZoomed(hwnd) && !IsIconic(hwnd) && working();
            minimized = normal && input.Click(host.lights[1].Get(), false) && IsIconic(hwnd);
            if (IsIconic(hwnd) || IsZoomed(hwnd)) SendMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
            if (IsIconic(hwnd) || IsZoomed(hwnd)) SetWindowPlacement(hwnd, &placement);
            returned = minimized && !IsIconic(hwnd) && !IsZoomed(hwnd) && working() && host.dispatches == 4;
        }
    }
    log << ",\"retired\":" << retired << ",\"lightHits\":" << hit << ",\"business\":" << preserved
        << ",\"pressCancelled\":" << cancelled << ",\"refresh\":" << refreshed;
    log << ",\"navigationHits\":[" << kept << ',' << originalHits.size() << ']'
        << ",\"closeVetoed\":" << vetoed << ",\"maximize\":" << maximized << ",\"restore\":" << normal << ",\"minimize\":" << minimized
        << ",\"afterMinimize\":" << returned << ",\"windowCommands\":" << host.dispatches;
    bool detached = input.route.Detach() && host.Clean();
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    const bool read = ReadOrderTree(popup, after);
    const bool sameTree = read && SameOrderTree(before, after);
    log << ",\"detached\":" << detached << ",\"afterNodes\":" << after.size()
        << ",\"sameWholeTree\":" << sameTree << ",\"titleChanges\":[";
    // Resizing can materialize body pages in the installed application.
    // Compare every parent, member, order and original action we touched.
    // Keep the independent whole-tree result in the report as well.
    bool sameTitle = true;
    auto verify = [&](Node n, const char* part) {
        auto id = reinterpret_cast<uintptr_t>(n);
        const auto& old = before.at(id);
        if (after.count(id) && old.SameState(after.at(id)) && old.children == after.at(id).children) return;
        if (!sameTitle) log << ',';
        sameTitle = false;
        log << '"' << part << '"';
    };
    for (auto& layer : host.layers) verify(layer.frame.Get(), "input layer");
    verify(host.root, "root");
    verify(host.title, "title");
    verify(host.sidebar, "side");
    if (host.column) {
        verify(host.column, "column");
        verify(parts.afterHeader, "second row");
    }
    verify(host.header, "header");
    verify(host.content, "content");
    verify(host.commands, "commands");
    verify(host.extra, "business");
    for (auto& n : host.navigation) verify(n.Get(), "navigation");
    for (auto n : host.originals) verify(n, "original");
    txorder::Snapshot o;
    txstack::Snapshot m;
    auto chains = [&](const txorder::Snapshot& saved) {
        return host.order.Capture(saved.parent.Get(), o) &&
               saved.elements.Same(o.elements) && saved.frames.Same(o.frames);
    };
    std::vector<Ptr> items;
    bool orders = chains(host.originalSide) && chains(host.originalTitle) &&
                  host.stacks.Capture(host.commands, m) && host.actions.Same(m) &&
                  host.ReadItems(host.content, items) && items == host.navigation;
    if (host.column)
        orders &= host.stacks.Capture(host.sidebar, m) && host.originalRows.Same(m) &&
                  host.Unparented(host.reservedRow.Get());
    bool oldHits = std::all_of(host.originals.begin(), host.originals.end(),
        [&](Node n) { return host.Ready(n) && Sample(host, n); });
    bool restored = read && detached && sameTitle && orders && oldHits && Sample(host, host.extra) &&
        host.Unparented(host.leading.Get()) && host.StackSequence(host.leading.Get(), {}) && !GetCapture();
    log << "],\"ordersRestored\":" << orders << ",\"originalHits\":" << oldHits
        << ",\"restored\":" << restored;
    return mounted && retired && hit && paint && preserved && cancelled && refreshed && vetoed && returned && restored;
}
} // namespace txsplit

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1* c) {
    if (!txsplit::PrivateWindow(c)) return ERROR_NOT_SUPPORTED;
    ComPtr<IUnknown> popup;
    return SUCCEEDED(FindPopup(c->window, popup)) && VerifiedHit() ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
}

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1* c) try {
    if (!txsplit::PrivateWindow(c)) return ERROR_NOT_SUPPORTED;
    ComPtr<IUnknown> popup;
    if (FAILED(FindPopup(c->window, popup))) return ERROR_NOT_SUPPORTED;
    HMODULE self{};
    wchar_t module[32768]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
         reinterpret_cast<LPCWSTR>(&MacdowsTitleLayoutAttachV1), &self) ||
        !GetModuleFileNameW(self, module, 32768)) return ERROR_NOT_SUPPORTED;
    auto path = std::filesystem::path(module).parent_path() /
                (L"txgui-split-" + std::to_wstring(GetCurrentProcessId()) + L".json");
    std::ofstream log(path, std::ios::trunc);
    if (!log) return ERROR_WRITE_FAULT;
    log << std::boolalpha << std::unitbuf << "{\"pid\":" << GetCurrentProcessId();
    const bool ok = txsplit::Exercise(c->window, popup.Get(), log);
    log << ",\"passed\":" << ok << "}\n";
    return ERROR_NOT_SUPPORTED; // Never leave this experimental adapter attached.
} catch (...) {
    return ERROR_UNHANDLED_EXCEPTION;
}
