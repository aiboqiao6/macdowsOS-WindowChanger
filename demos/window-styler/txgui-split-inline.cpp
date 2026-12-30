#include "adapter-api.h"
#include "adapter-owner-watch.h"
#include "client-caption.h"
#include "research/framework-probe/txgui-split-select.h"
#include <windowsx.h>
#include <memory>

namespace {
using namespace styler;
using namespace txsplit;
constexpr UINT_PTR Profile = 300;

bool Eligible(HWND h) {
    const auto style = GetWindowLongW(h, GWL_STYLE);
    return (style & (WS_SYSMENU | WS_CHILD)) == WS_SYSMENU && GetAncestor(h, GA_ROOT) == h;
}

bool Resolve(const AdapterContextV1 *c, Ptr &window) {
    wchar_t cls[64]{};
    return ValidContext(c) && c->adapterId == Profile &&
           GetWindowThreadProcessId(c->window, nullptr) == GetCurrentThreadId() &&
           !GetPropW(c->window, OwnerProperty) && Eligible(c->window) && GetClassNameW(c->window, cls, 64) &&
           !wcscmp(cls, L"TXGuiFoundation") && SUCCEEDED(FindPopup(c->window, window)) && VerifiedHit();
}

struct Title {
    Owner host;
    Parts parts{};
    Route route{host};

    bool select(HWND h, Node popup) {
        host.window = h;
        host.popup = popup;
        if (!Selector{}.Select(host, parts))
            return false;
        parts.anchors = Owner::Align;
        return true;
    }
    bool mount() {
        if (!host.Prepare())
            return false;
        Row row{host.leading.Get(), host.commands};
        for (unsigned i = 0; i < 3; ++i)
            row.buttons[i] = {host.originals[i], host.lights[i].Get()};
        return route.Mount(host.window, parts, row);
    }
    bool usable() const {
        if (!host.input)
            return false;
        for (auto &glyph : host.glyphs)
            if (!glyph || glyph->rejected)
                return false;
        return true;
    }
    LRESULT metric(Metric what, LPARAM index) const {
        if (what == Metric::AdapterMode)
            return Profile;
        if (!usable())
            return 0;
        if (what == Metric::CaptionPaints) {
            unsigned total{};
            for (auto &glyph : host.glyphs)
                total += glyph->paints;
            return total;
        }
        if (what == Metric::InlineOriginalButtonsVisible || what == Metric::InlineOriginalButtonsEnabled) {
            using Get = HRESULT(STDMETHODCALLTYPE *)(Node, BOOL *);
            for (auto item : host.originals) {
                BOOL value{};
                auto get = Slot<Get>(item, (what == Metric::InlineOriginalButtonsVisible ? 0x160 : 0x168) / 4);
                if (!get || FAILED(get(item, &value)) || value)
                    return 1;
            }
            return 0;
        }
        if (index < 0 || index >= 3)
            return 0;
        RECT lamp{}, root{};
        if (!Screen(host.lights[index].Get(), lamp) || !Screen(host.root, root))
            return 0;
        switch (what) {
        case Metric::ButtonCenterX:
            return (lamp.left + lamp.right) / 2;
        case Metric::ButtonCenterY:
            return (lamp.top + lamp.bottom) / 2;
        case Metric::InlineLeft:
            return lamp.left - root.left;
        case Metric::InlineTop:
            return lamp.top - root.top;
        case Metric::InlineWidth:
            return lamp.right - lamp.left;
        case Metric::InlineHeight:
            return lamp.bottom - lamp.top;
        default:
            return 0;
        }
    }
};

class Binding {
    HWND window{}, owner{};
    HANDLE process{};
    AdapterOwnerWatch watch;
    std::unique_ptr<Title> title;
    ClientCaption caption;
    UINT_PTR subscription{};
    unsigned depth{};
    bool changing{true}, closing{}, pressed{}, refreshPending{}, skinPending{}, beforePaint{};

    static bool Listen(Owner &host, bool begin) {
        // Keep the outer subscription through a title rebuild so owner loss
        // and destruction cannot run between unloading and installing a row.
        if (!begin)
            return true;
        auto *self = static_cast<Binding *>(host.receiver);
        // Route installs its own subclass on each mount. Put Control above
        // it so a nested notification cannot retire an executing Route.
        const UINT_PTR next = self->subscription == Profile ? Profile + 1 : Profile;
        if (!SetWindowSubclass(host.window, Control, next, reinterpret_cast<DWORD_PTR>(self)))
            return false;
        if (self->subscription)
            RemoveWindowSubclass(host.window, Control, self->subscription);
        self->subscription = next;
        return true;
    }
    bool install(Node popup) {
        auto next = std::make_unique<Title>();
        if (!next->select(window, popup))
            return false;
        next->host.listen = Listen;
        next->host.receiver = this;
        if (!next->mount())
            return false;
        // Route::Mount has already taken the three GF controls. Verify
        // both state flags before retiring the separate USER32 proxy.
        for (auto n : next->host.originals)
            if (!next->host.Retired(n))
                return false;
        if (!next->usable() || !caption.Mount(window))
            return false;
        title = std::move(next);
        return true;
    }
    void unmount() {
        if (IsWindow(window))
            caption.Drop(window);
        title.reset();
    }
    void release() {
        changing = true;
        if (subscription)
            RemoveWindowSubclass(window, Control, subscription);
        unmount();
        watch.Stop();
        if (GetPropW(window, OwnerProperty) == owner) {
            for (auto key : {OwnerProperty, AdapterProperty, AttachTimingProperty, SynchronousStartupProperty})
                RemovePropW(window, key);
        }
        if (process)
            CloseHandle(process);
        if (!closing && IsWindowVisible(window))
            InvalidateRect(window, nullptr, FALSE);
        delete this;
    }
    void refresh(bool painting) {
        changing = true;
        refreshPending = beforePaint = false;
        const bool skin = std::exchange(skinPending, false);
        // A style or template may disappear without destroying the HWND.
        // Release GF nodes and capture, but keep the window's owner watch.
        if (!Eligible(window)) {
            unmount();
        } else {
            Ptr current;
            const bool found = SUCCEEDED(FindPopup(window, current)) && current;
            if (title) {
                auto &host = title->host;
                if (!found || current.Get() != host.popup || !host.input || !Parent(host.title, host.root) ||
                    !Parent(host.leading.Get(), host.title) || !Parent(host.header, host.leading.Get()) ||
                    !Parent(host.content, host.leading.Get()) || !Parent(host.commands, host.title) ||
                    !host.SyncCapabilities() || !title->route.Refresh(skin) || !title->usable())
                    unmount();
            }
            if (!title && !closing && found)
                install(current.Get());
            // GF may finish constructing the new tree after the notification.
            // Retry once before its next real paint, never on every frame.
            beforePaint = !painting && !title;
        }
        changing = false;
    }
    void face(Node hit, bool down, bool force = false) {
        auto &host = title->host;
        bool dirty = force;
        const bool group = host.IsLight(hit);
        for (unsigned i = 0; i < host.glyphs.size(); ++i) {
            auto g = host.glyphs[i].Get();
            if (!g) continue;
            const bool held = down && hit && hit == host.lights[i].Get();
            dirty |= group != g->hot || held != g->down;
            g->hot = group;
            g->down = held;
        }
        if (dirty) {
            if (group) {
                TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, window};
                TrackMouseEvent(&leave);
            }
            InvalidateRect(window, nullptr, FALSE);
        }
    }
    LRESULT dispatch(UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_DESTROY || msg == WM_NCDESTROY)
            closing = true;
        if (closing || changing)
            return DefSubclassProc(window, msg, w, l);
        LRESULT reply{};
        if (title && caption.Handle(window, msg, w, l, reply))
            return reply;
        if (title && depth == 1) {
            if (msg == WM_MOUSEMOVE) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                auto hit = ClientToScreen(window, &p) ? Hit(title->host.popup, p) : nullptr;
                face(hit, (w & MK_LBUTTON) && title->route.Held(hit));
            } else if (msg == WM_ACTIVATE || msg == WM_MOUSELEAVE || msg == WM_CANCELMODE ||
                       msg == WM_CAPTURECHANGED || msg == WM_KILLFOCUS) {
                face(nullptr, false, msg == WM_ACTIVATE);
            }
        }
        if (title && msg == WM_NCHITTEST) {
            const auto hit = DefSubclassProc(window, msg, w, l);
            return closing || !title ? hit : caption.Hit(window, w, l, hit);
        }
        if (msg >= 0xc000 && msg == LayerFilter::Changed()) {
            if (title && pressed)
                title->route.CancelStalePress();
            return 0;
        }
        if (msg == WM_SHOWWINDOW || msg == WM_SIZE || msg == WM_DPICHANGED || msg == WM_STYLECHANGED ||
            msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || msg == WM_DISPLAYCHANGE ||
            msg == WM_DWMCOLORIZATIONCOLORCHANGED || msg == WM_DWMCOMPOSITIONCHANGED || msg == WM_SETTINGCHANGE) {
            refreshPending = true;
            // The mounted route reapplies the skin on DPI, color and metric
            // changes. Still verify that the title tree survived the callback.
            skinPending |= msg == WM_SETTINGCHANGE && w != SPI_SETHIGHCONTRAST && w != SPI_SETNONCLIENTMETRICS;
        }
        if (depth == 1 && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || (msg == WM_LBUTTONUP && pressed))) {
            if (!title) {
                // Consume only the trailing up of our cancelled press.
                pressed = false;
                if (msg == WM_LBUTTONUP)
                    return 0;
                return DefSubclassProc(window, msg, w, l);
            }
            auto &host = title->host;
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            auto hit = ClientToScreen(window, &point) ? Hit(host.popup, point) : nullptr;
            if (msg == WM_LBUTTONUP) {
                pressed = false;
                face(hit, false);
                title->route.Up(hit);
                return 0;
            }
            // A cancelled press may lose the up message with the capture.
            // Always let the next real down establish its own target.
            pressed = host.IsLight(hit);
            if (pressed) {
                if (msg == WM_LBUTTONDOWN && title->route.Down(hit) && title && !closing)
                    face(hit, true);
                return 0;
            }
        }
        return DefSubclassProc(window, msg, w, l);
    }
    static LRESULT CALLBACK Control(HWND, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Binding *>(data);
        bool busy = self.depth || self.changing;
        if (msg == QueryMessage())
            return busy ? TransitionBusy : Acknowledged;
        if (msg == DiagnosticMessage())
            return busy || !self.title ? 0 : self.title->metric(Metric(w), l);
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
        LRESULT result{};
        bool retire{};
        try {
            if (!busy && !self.closing && msg == WM_PAINT && (self.beforePaint || self.refreshPending) &&
                !IsIconic(self.window) && IsWindowVisible(self.window))
                self.refresh(true);
            result = self.dispatch(msg, w, l);
            if (!busy && !self.closing && self.refreshPending && !IsIconic(self.window) && IsWindowVisible(self.window))
                self.refresh(false);
            if (!busy && !self.closing && msg == WM_PAINT && self.title && !self.title->usable()) {
                self.changing = true;
                self.unmount();
                self.changing = false;
            }
        } catch (...) {
            if (!busy) {
                self.changing = false;
                retire = true;
            }
        }
        if (!--self.depth && !self.changing) {
            if (self.closing || retire)
                self.release();
            else
                self.watch.Resume();
        }
        return result;
    }

  public:
    DWORD attach(const AdapterContextV1 *c, Node popup) {
        window = c->window;
        owner = c->owner;
        DWORD pid{};
        GetWindowThreadProcessId(owner, &pid);
        process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        try {
            if (process && watch.Start(window, process, owner) && install(popup) && !closing &&
                !watch.ReleaseRequested() && GetPropW(window, RequestProperty) == owner &&
                !GetPropW(window, OwnerProperty) && SetPropW(window, OwnerProperty, owner)) {
                changing = false;
                watch.Resume();
                InvalidateRect(window, nullptr, FALSE);
                return ERROR_SUCCESS;
            }
        } catch (...) {
        }
        release();
        return ERROR_NOT_SUPPORTED;
    }
};
} // namespace

extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *c) try {
    Ptr popup;
    if (!Resolve(c, popup))
        return ERROR_NOT_SUPPORTED;
    Title check;
    return check.select(c->window, popup.Get()) ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
} catch (...) {
    return ERROR_NOT_SUPPORTED;
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *c) {
    Ptr popup;
    if (!Resolve(c, popup) || GetPropW(c->window, styler::RequestProperty) != c->owner)
        return ERROR_NOT_SUPPORTED;
    auto *binding = new (std::nothrow) Binding;
    return binding ? binding->attach(c, popup.Get()) : ERROR_NOT_ENOUGH_MEMORY;
}
