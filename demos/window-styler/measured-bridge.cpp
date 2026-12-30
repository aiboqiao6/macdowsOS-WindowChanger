#include <windows.h>
#include <unknwn.h>
#include <algorithm>
#include <memory>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include "winui3-caption-buttons.h"
#include "adapter-owner-watch.h"
#include "dwm-presentation.h"

namespace styler::measured {
// A XAML row can publish its interactive regions after the HWND is shown.
// Listen only to this window and send no pointers across message boundaries.
std::shared_ptr<void> WatchBridge(HWND h, HWND bar, UINT message) noexcept {
    namespace input = winrt::Microsoft::UI::Input;
    try {
        auto source = input::InputNonClientPointerSource::GetForWindowId({reinterpret_cast<uint64_t>(h)});
        if (!source) return {};
        // Explicitly revoke on the subscribing UI thread. Older input
        // sources need not support a weak reference for auto_revoke.
        struct Subscription {
            input::InputNonClientPointerSource source;
            winrt::event_token token{};
            ~Subscription() { if (token.value) source.RegionsChanged(token); }
        };
        auto watch = std::make_shared<Subscription>(source);
        watch->token = source.RegionsChanged([bar, message](auto const &, auto const &) noexcept {
            PostMessageW(bar, message, 0, 0);
        });
        return watch;
    } catch (...) { return {}; }
}

static bool Room(const winrt::Microsoft::UI::Input::InputNonClientPointerSource &source,
                 int height, int edge, int &available) {
    using Kind = winrt::Microsoft::UI::Input::NonClientRegionKind;
    for (auto r : source.GetRegionRects(Kind::Icon))
        if (r.Width && r.Height)
            return false;
    available = edge;
    for (auto r : source.GetRegionRects(Kind::Passthrough)) {
        if (r.Y >= height || r.Height <= 0 || r.Width <= 0 || int64_t(r.Y) + r.Height <= 0)
            continue;
        if (r.X < 0 || int64_t(r.X) + r.Width > edge)
            return false;
        available = std::min(available, int(r.X));
    }
    return true;
}

bool BridgeRoom(HWND h, int height, int edge, int &available) noexcept {
    try {
        auto source = winrt::Microsoft::UI::Input::InputNonClientPointerSource::GetForWindowId(
            {reinterpret_cast<uint64_t>(h)});
        return source && Room(source, height, edge, available);
    } catch (...) { return false; }
}

// The input source describes the host's interactive content even when
// WM_NCHITTEST on the frame reports HTCAPTION over an entire XAML row.
// Neither private root enumeration nor a title height change is needed.
bool BridgeRegions(HWND h, int width, int height, int edge, int &available, RECT (&cells)[3]) noexcept {
    namespace input = winrt::Microsoft::UI::Input;
    namespace windowing = winrt::Microsoft::UI::Windowing;
    using Kind = input::NonClientRegionKind;
    try {
        if (!GetModuleHandleW(L"Microsoft.UI.Xaml.dll") || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return false;
        auto app = windowing::AppWindow::GetFromWindowId({reinterpret_cast<uint64_t>(h)});
        if (!app || app.Id().Value != reinterpret_cast<uint64_t>(h))
            return false;
        auto bar = app.TitleBar();
        auto presenter = app.Presenter();
        if (!bar || !presenter || presenter.Kind() != windowing::AppWindowPresenterKind::Overlapped ||
            !bar.ExtendsContentIntoTitleBar() || bar.Height() != height || bar.RightInset() != width - edge)
            return false;
        auto source = input::InputNonClientPointerSource::GetForWindowId(app.Id());
        if (!source)
            return false;
        if (edge <= 0 || width <= edge || height <= 0 || !Room(source, height, edge, available))
            return false;
        int end = edge, i = 0;
        for (auto kind : {Kind::Minimize, Kind::Maximize, Kind::Close}) {
            const auto areas = source.GetRegionRects(kind);
            if (areas.size() != 1)
                return false;
            const auto r = areas[0];
            if (r.X < end || r.Width <= 0 || int64_t(r.X) + r.Width > width ||
                r.Y < 0 || r.Y > height / 2 || int64_t(r.Y) + r.Height <= height / 2 ||
                int64_t(r.Y) + r.Height > height)
                return false;
            end = r.X + r.Width;
            cells[i++] = {r.X, r.Y, end, r.Y + r.Height};
        }
        // Only the uninterrupted leading drag area can host lights. The
        // caption may be split around search boxes or other XAML content.
        const auto areas = source.GetRegionRects(Kind::Caption);
        int prefix = 0;
        for (;;) {
            const int before = prefix;
            for (auto r : areas)
                if (r.X >= 0 && r.X <= prefix && r.Width > 0 && int64_t(r.X) + r.Width <= width &&
                    r.Y <= 0 && int64_t(r.Y) + r.Height >= height)
                    prefix = std::max(prefix, int(r.X + r.Width));
            if (prefix == before || prefix >= available)
                break;
        }
        available = std::min(available, prefix);
        return available > 0;
    } catch (...) {
        return false;
    }
}

// A transient XAML command can give the original row back after the
// outer frame appears. Wait for a real region change, never sample on a
// timer. The process wait expires once even if the source stays silent.
namespace {
struct RegionWait {
    HWND controller{};
    HANDLE process{};
    AdapterOwnerWatch exit;
    std::shared_ptr<void> subscription;
    ~RegionWait() {
        exit.Stop();
        if (process) CloseHandle(process);
    }
    static bool occupied(HWND h) noexcept {
        RECT band{}, commands{};
        int room{};
        const auto input = FindWindowExW(h, nullptr, L"InputNonClientPointerSource", nullptr);
        const auto buttons = FindWindowExW(h, nullptr, L"ReunionWindowingCaptionControls", nullptr);
        return input && buttons && GetWindowRect(input, &band) && GetWindowRect(buttons, &commands) &&
               BridgeRoom(h, band.bottom - band.top, commands.left - band.left, room) &&
               room < MulDiv(48, GetDpiForWindow(h), 96);
    }
    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto *self = reinterpret_cast<RegionWait *>(data);
        const bool region = msg == RegionWaitMessage();
        const auto controller = self->controller;
        const bool cancel = msg == WM_NCDESTROY || (msg == WM_SHOWWINDOW && !w) ||
                            (msg == WM_SIZE && w == SIZE_MINIMIZED) || self->exit.Take(msg, w, l) ||
                            (region && HWND(w) == controller);
        if (!region && !cancel) return DefSubclassProc(h, msg, w, l);
        const bool retry = !cancel && !GetPropW(h, OwnerProperty) &&
                           GetPropW(controller, presentation::readyKey) == controller;
        if (retry && occupied(h)) return 0;
        // A synchronous WinRT query can pump a nested destroy or release.
        DWORD_PTR current{};
        if (GetWindowSubclass(h, Proc, id, &current) && current == data && RemoveWindowSubclass(h, Proc, id)) {
            RemovePropW(h, RegionWaitProperty);
            delete self;
            if (retry && !GetPropW(h, OwnerProperty) && !GetPropW(h, RequestProperty)) {
                presentation::Rearm(h);
                presentation::Publish(h, true, controller);
            }
        }
        return region ? 0 : DefSubclassProc(h, msg, w, l);
    }
};
} // namespace

void AwaitBridgeSpace(HWND h, HWND controller) noexcept {
    if (!controller || GetPropW(controller, presentation::readyKey) != controller || !RegionWaitMessage() ||
        GetPropW(h, RegionWaitProperty) || GetPropW(h, OwnerProperty) || !IsWindowVisible(h) || IsIconic(h) ||
        !RegionWait::occupied(h)) return;
    DWORD pid{};
    if (!GetWindowThreadProcessId(controller, &pid)) return;
    auto self = std::unique_ptr<RegionWait>(new (std::nothrow) RegionWait);
    if (!self) return;
    self->controller = controller;
    self->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!self->process || !self->exit.Start(h, self->process, nullptr, false, 30000) ||
        !(self->subscription = WatchBridge(h, h, RegionWaitMessage())) ||
        GetPropW(h, RegionWaitProperty) || !SetPropW(h, RegionWaitProperty, controller))
        return;
    if (SetWindowSubclass(h, RegionWait::Proc, 1, DWORD_PTR(self.get())))
        self.release();
    else
        RemovePropW(h, RegionWaitProperty);
}

// Share WinUI's child guard. A failed or nested attachment restores only
// the dedicated renderer still owned by this particular parent.
bool BridgeRenderer(HWND parent, HWND child, bool suppress) noexcept {
    NativeCaptionButtons buttons{};
    buttons.parent = parent;
    DWORD_PTR saved{};
    if (!suppress) {
        buttons.RestoreOne(child);
        return true;
    }
    if (!child || GetParent(child) != parent || GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() ||
        FindWindowExW(parent, nullptr, NativeCaptionButtons::ClassName, nullptr) != child)
        return false;
    if (buttons.Owned(child, saved))
        return (GetWindowLongW(child, GWL_STYLE) & (WS_DISABLED | WS_VISIBLE)) == WS_DISABLED;
    if (!IsWindowEnabled(child) || !IsWindowVisible(child))
        return false;
    try {
        buttons.Suppress();
        return buttons.child == child && buttons.Hidden();
    } catch (...) {
        buttons.RestoreOne(child);
        return false;
    }
}
} // namespace styler::measured
