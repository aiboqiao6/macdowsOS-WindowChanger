#pragma once
#include "txgui-title.h"
#include "caption-light.h"
#include <windows.h>
#include <commctrl.h>
#include <utility>

// UI-thread integration for a host which already owns a GF title.
// Forward the original toolkit's hit-tested control, never pointer positions.
// The host pins the nodes until Detach succeeds. Its Dispatch implements the
// same actions as the original controls, including any close veto.
namespace styler::txgui {
// GF supplies a translated native canvas. Keep all drawing inside the
// arranged slot, including at fractional scale and after a skin resize.
template <class Fill> void PaintLight(RECT slot, light::Face face, Fill fill) {
    const auto side = (std::min)(slot.right - slot.left, slot.bottom - slot.top);
    const auto d = side - 2 * LightInset(side);
    if (d <= 0) return;
    const auto left = slot.left + (slot.right - slot.left - d) / 2;
    const auto top = slot.top + (slot.bottom - slot.top - d) / 2;
    const RECT circle{left, top, left + d, top + d};
    const auto color = face.fill();
    fill(0xff000000u | color, circle, SIZE{d / 2, d / 2});
    if (!face.enabled || (!face.hot && !face.pressed)) return;
    // Coalesce consecutive samples with identical coverage into one fill.
    const double radius = d * .5;
    for (LONG y = top; y < circle.bottom; ++y) {
        const auto ink = [&](LONG x) {
            return face.ink(x + .5 - left - radius, y + .5 - top - radius, radius);
        };
        for (LONG x = left; x < circle.right;) {
            const LONG start = x;
            const auto mark = ink(x);
            while (++x < circle.right && ink(x) == mark) {}
            if (mark != color) fill(0xff000000u | mark, RECT{start, y, x, y + 1}, SIZE{});
        }
    }
}

template <class Host, class Layout = StandardTitle<Host>> class StandardWindow {
  public:
    using Node = typename Layout::Node;
    using Parts = typename Layout::Parts;
    using Buttons = typename Layout::Buttons;

  private:
    Layout layout;
    HWND frame{};
    Node pressed{};
    unsigned long long generation{};
    bool releasing{}, changing{}, covered{};
    static constexpr UINT_PTR id = 0x47465357;

    bool Mirrored() const {
        return frame && (GetWindowLongW(frame, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) != 0;
    }
    bool Enabled() const {
        return frame && !covered && !changing && GetWindowThreadProcessId(frame, nullptr) == GetCurrentThreadId() &&
               layout.Mirrored() == Mirrored() && IsWindowEnabled(frame) && IsWindowVisible(frame) && !IsIconic(frame);
    }
    static LRESULT CALLBACK Control(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<StandardWindow *>(data);
        switch (msg) {
        case WM_NCDESTROY:
            RemoveWindowSubclass(h, Control, id);
            self.frame = nullptr;
            self.Cancel();
            self.layout.Detach();
            break;
        case WM_CAPTURECHANGED:
            if (!self.releasing) {
                self.pressed = {};
                ++self.generation;
            }
            break;
        case WM_SETTINGCHANGE:
            if (w != SPI_SETHIGHCONTRAST && w != SPI_SETNONCLIENTMETRICS)
                break;
            [[fallthrough]];
        // A monitor change can rebuild a GF title even at the same DPI.
        // Discard capture before the host starts replacing its objects.
        case WM_DISPLAYCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:
        case WM_DWMCOMPOSITIONCHANGED:
        case WM_DPICHANGED:
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED: {
            self.Cancel();
            // The original handler can reapply both the anchor and the
            // SysButton mask, or destroy the whole window while doing so.
            auto result = DefSubclassProc(h, msg, w, l);
            DWORD_PTR live{};
            if (GetWindowSubclass(h, Control, id, &live) && live == data)
                self.Refresh(true);
            return result;
        }
        case WM_STYLECHANGED:
            if (w == WPARAM(GWL_EXSTYLE) && !self.changing && self.layout.Mirrored() != self.Mirrored())
                self.Refresh();
            break;
        case WM_WINDOWPOSCHANGED:
            // Programmatic moves need not enter a move loop. A GF host
            // can consume this notification without forwarding WM_MOVE.
            // Keep capture on a pure Z-order or activation update.
            if (l) {
                constexpr UINT stationary = SWP_NOMOVE | SWP_NOSIZE;
                const auto flags = reinterpret_cast<const WINDOWPOS *>(l)->flags;
                if ((flags & stationary) != stationary || (flags & (SWP_HIDEWINDOW | SWP_SHOWWINDOW)))
                    self.Cancel();
            }
            break;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE)
                self.Cancel();
            break;
        case WM_ACTIVATEAPP:
            if (!w)
                self.Cancel();
            break;
        // A nested menu or move loop may return to the same hit target
        // without first delivering WM_CANCELMODE or changing focus.
        case WM_ENTERMENULOOP:
        case WM_ENTERSIZEMOVE:
        case WM_CANCELMODE:
        case WM_KILLFOCUS:
        case WM_ENABLE:
        case WM_SHOWWINDOW:
        case WM_STYLECHANGING:
        case WM_SIZE:
            self.Cancel();
            break;
        }
        return DefSubclassProc(h, msg, w, l);
    }
    bool ReleasePress() {
        // During the synchronous capture notification no nested title
        // activation is valid, including when the press was cancelled.
        releasing = true;
        const bool released = !!ReleaseCapture();
        releasing = false;
        return released;
    }
    void Unsubscribe() {
        if (auto h = std::exchange(frame, nullptr))
            RemoveWindowSubclass(h, Control, id);
    }
    template <class Edit> bool Update(Edit edit) {
        if (!frame || changing)
            return false;
        changing = true;
        Cancel();
        const bool ok = frame && edit() && frame && layout.Mirrored() == Mirrored();
        if (!ok && layout.Detach())
            Unsubscribe();
        changing = false;
        return ok;
    }

  public:
    explicit StandardWindow(Host &host) : layout(host) {}
    StandardWindow(StandardWindow const &) = delete;
    StandardWindow &operator=(StandardWindow const &) = delete;
    ~StandardWindow() {
        Detach();
        Unsubscribe();
    }

    bool Mount(HWND h, Parts const &parts, Buttons const &buttons) {
        DWORD_PTR data{};
        if (!h || frame || changing || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId() ||
            GetAncestor(h, GA_ROOT) != h || GetWindowSubclass(h, Control, id, &data) ||
            !SetWindowSubclass(h, Control, id, reinterpret_cast<DWORD_PTR>(this)))
            return false;
        frame = h;
        changing = true;
        const bool ok = layout.Mount(parts, buttons, Mirrored()) && frame == h && layout.Mirrored() == Mirrored();
        if (!ok && layout.Detach())
            Unsubscribe();
        changing = false;
        return ok;
    }
    // Call once inside a completed template or skin edit, before rendering.
    bool Refresh(bool skinChanged = false) {
        return Update([&] { return layout.Refresh(skinChanged, Mirrored()); });
    }
    bool UpdateCommands(Buttons const &next) {
        return Update([&] { return layout.UpdateCommands(next); });
    }
    bool Detach() {
        if (changing)
            return false;
        changing = true;
        Cancel();
        const bool ok = layout.Detach();
        if (ok)
            Unsubscribe();
        changing = false;
        return ok;
    }
    // GF overlays need not disable the HWND. Supply the initial state
    // before Mount and update it on changes to the input-blocking layer.
    void SetCovered(bool value) {
        if (covered == value)
            return;
        covered = value;
        Cancel();
    }
    void Cancel() {
        ++generation;
        if (std::exchange(pressed, Node{}) && frame && GetCapture() == frame)
            ReleasePress();
    }
    bool Held(Node hit) const {
        return hit && hit == pressed && frame && GetCapture() == frame;
    }
    bool Down(Node light) {
        if (pressed || releasing || !Enabled() || GetCapture() || !layout.Accepts(light))
            return false;
        const auto epoch = generation;
        pressed = light;
        SetCapture(frame);
        if (generation == epoch && Enabled() && GetCapture() == frame && layout.Accepts(light))
            return true;
        Cancel();
        return false;
    }
    bool Up(Node hit) {
        auto original = std::exchange(pressed, Node{});
        if (!original || !frame || GetCapture() != frame)
            return false;
        // ReleaseCapture synchronously notifies the owner. Its callback can
        // replace a template, open a modal child or change the window state.
        const auto epoch = generation;
        return ReleasePress() && original == hit && generation == epoch && !GetCapture() && Enabled() &&
               layout.Invoke(original);
    }
    // A complete keyboard or accessibility activation from the host.
    bool Invoke(Node light) {
        return !pressed && !releasing && Enabled() && layout.Invoke(light);
    }
};

template <class Host> using SplitPaneWindow = StandardWindow<Host, SplitPaneTitle<Host>>;
} // namespace styler::txgui
