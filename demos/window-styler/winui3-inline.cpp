#include <unknwn.h>
#include "adapter-owner-watch.h"
#include "native-display-events.h"
#include "native-composed-frame.h"
// Windows App SDK titles use either the system frame or an extended XAML row.
// Private root discovery is limited to the exact verified runtime ABI; layout,
// controls and caption visibility use the framework's APIs.
#include "adapter-api.h"
#include "native-frame-link.h"
#include "winui3-tab-route.h"
#include "research/winui3-probe/title-roots.h"
#include <commctrl.h>
#include "native-caption-access.h"
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Input.h>
#include "xaml-light.h"
#include <vector>

#include <memory>
#include <utility>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace {
namespace x = winrt::Microsoft::UI::Xaml;
namespace c = x::Controls;
namespace w = winrt::Microsoft::UI::Windowing;
using styler::research::winui::Roots;
constexpr UINT_PTR SubclassId = 0x4d575833;
UINT CommandMessage() {
    static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.WinUI3.Command.v1");
    return message;
}
UINT ValidateMessage() {
    static const UINT message = RegisterWindowMessageW(L"Macdows.WindowStyler.WinUI3.Validate.v1");
    return message;
}
// Native island hosts can retire the AppWindow title before WM_NCDESTROY.
// A successful getter with a null result must follow the same path as a
// disconnected WinRT object, including in deferred validation callbacks.
w::AppWindowTitleBar RequireTitleBar(w::AppWindow const &app) {
    if (!app)
        throw winrt::hresult_error(RO_E_CLOSED);
    auto bar = app.TitleBar();
    if (!bar)
        throw winrt::hresult_error(RO_E_CLOSED);
    return bar;
}
// WinUI rejects a height change while extension is off. Keep only the
// previous enum on this HWND until its next frame change, never a reference
// to the controller, an AppWindow, or the retired XAML tree.
LRESULT CALLBACK ReturnTitleHeight(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR value) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, ReturnTitleHeight, id);
    if (msg == ValidateMessage()) {
        try {
            auto app = w::AppWindow::GetFromWindowId({reinterpret_cast<uint64_t>(h)});
            if (!app)
                return 0;
            auto bar = RequireTitleBar(app);
            if (!bar.ExtendsContentIntoTitleBar())
                return 0;
            // A height explicitly chosen by the host wins. Unsubscribe
            // before invoking a setter that can cause another frame pass.
            if (RemoveWindowSubclass(h, ReturnTitleHeight, id) &&
                bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
                bar.PreferredHeightOption(static_cast<w::TitleBarHeightOption>(value));
        } catch (...) {
        }
        return 0;
    }
    if ((msg == WM_WINDOWPOSCHANGED && lp && (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_FRAMECHANGED)) ||
        (msg == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE))
        PostMessageW(h, ValidateMessage(), 0, 0);
    return DefSubclassProc(h, msg, wp, lp);
}
bool PendingHeight(HWND h, DWORD_PTR &value) {
    return GetWindowSubclass(h, ReturnTitleHeight, SubclassId, &value) != FALSE;
}
void RestoreValue(const x::DependencyObject &object, const x::DependencyProperty &property,
                  const winrt::Windows::Foundation::IInspectable &value) {
    if (value == x::DependencyProperty::UnsetValue())
        object.ClearValue(property);
    else
        object.SetValue(property, value);
}
#include "winui3-titlebar.h"
#include "winui3-navigation.h"
// Roles are independent of child order. An owned tool can expose only
// Close, and a resizable dialog can omit Minimize without renumbering Maximize.
int CaptionRole(c::Button const &button) {
    const auto name = button.Name();
    if (name == L"CloseButton")
        return 0;
    if (name == L"MinimizeButton")
        return 1;
    if (name == L"MaximizeButton")
        return 2;
    return -1;
}
struct CustomAction {
    c::Button source{nullptr};
    winrt::Windows::Foundation::IInspectable enabled{nullptr};
    int64_t enabledToken{}, visibilityToken{};
    bool watchesEnabled{}, watchesVisibility{};
};
struct Layout {
    x::UIElement root{nullptr};
    c::Grid title{nullptr};
    x::FrameworkElement content{nullptr};
    w::AppWindow window{nullptr};
    w::OverlappedPresenter presenter{nullptr};
    c::StackPanel originals{nullptr};
    c::TitleBar standard{nullptr};
    NavigationTitle navigation;
    c::Frame standardFrame{nullptr};
    std::array<CustomAction, 3> actions{};
    c::Frame Frame() const {
        return standard ? standardFrame : navigation.frame;
    }
    bool Native() const {
        return standard || navigation.page;
    }
    c::RowDefinition FirstRow() const {
        if (navigation.AwaitingTemplate())
            return nullptr;
        auto rows = (navigation.tabs ? navigation.tabPanel : title).RowDefinitions();
        return rows.Size() >= 2 ? rows.GetAt(0) : nullptr;
    }
    x::FrameworkElement WatchTarget() const {
        return Native() ? root.as<x::FrameworkElement>() : title.as<x::FrameworkElement>();
    }
};
Layout NativeLayout(x::UIElement const &root, w::AppWindow const &window, w::OverlappedPresenter const &presenter,
                    bool host, HWND controller = nullptr) {
    if (!root || !window || !presenter || !presenter.HasTitleBar() ||
        !w::AppWindowTitleBar::IsCustomizationSupported() || !RequireTitleBar(window).ExtendsContentIntoTitleBar() ||
        RequireTitleBar(window).PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
        return {};
    c::Frame frame{nullptr};
    c::Control wrapper{nullptr};
    auto page = StandardTitle::Page(root, &frame, &wrapper);
    if (auto control = StandardTitle::Find(page)) {
        if (!StandardTitle::PathUsable(page, frame, wrapper))
            return {};
        return {root, page, control, window, presenter, nullptr, control, {}, frame};
    }
    auto navigation = NavigationTitle::Find(page, frame, host, controller, controller && !IsWindowVisible(controller));
    if (navigation.page)
        return {root, navigation.page, navigation.drag, window, presenter, nullptr, nullptr, navigation};
    return {};
}
// Follow only the unique full-width first row, never a similarly named
// toolbar in a side pane, nested document, or the body of a dialog.
c::Grid CustomTitle(x::UIElement const &root) {
    auto grid = StandardTitle::Page(root);
    for (int depth = 0; depth < 12 && StandardTitle::FullGrid(grid); ++depth) {
        if (grid.Name() == L"PART_TitleBar")
            return grid;
        c::Grid next{nullptr};
        const bool hasBodyRow = grid.RowDefinitions().Size() > 1;
        for (auto child : grid.Children()) {
            auto element = child.try_as<x::FrameworkElement>();
            if (!element)
                return nullptr;
            if (element.Visibility() == x::Visibility::Collapsed)
                continue;
            if (c::Grid::GetRow(element)) {
                if (!hasBodyRow)
                    return nullptr;
                continue;
            }
            if (next || !StandardTitle::SpansFirstRow(grid, element))
                return nullptr;
            next = element.try_as<c::Grid>();
            if (!next)
                return nullptr;
        }
        grid = next;
    }
    return nullptr;
}
Layout Find(HWND hwnd, x::Window const &host = nullptr, bool *systemFrame = nullptr, bool returning = false) {
    if (GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd)) != DPI_AWARENESS_PER_MONITOR_AWARE)
        return {};
    // A cooperating host can pass its own Window on the UI thread. This
    // path uses only public APIs and does not enumerate other window roots.
    if (host) {
        auto app = host.AppWindow();
        if (!app || app.Id().Value != reinterpret_cast<uint64_t>(hwnd))
            return {};
        return NativeLayout(host.Content(), app, app.Presenter().try_as<w::OverlappedPresenter>(), true);
    }
    Layout result;
    unsigned matches{};
    for (auto source : Roots()) {
        auto bridge = source.SiteBridge();
        if (!bridge || bridge.IsClosed())
            continue;
        if (auto root = source.Content()) {
            auto xamlRoot = root.XamlRoot();
            if (!xamlRoot)
                continue;
            auto id = xamlRoot.ContentIslandEnvironment().AppWindowId();
            // The verified ABI uses the root owner's HWND as its WindowId value. Never
            // select another window's root on a GUI thread hosting multiple windows.
            if (id.Value != reinterpret_cast<uint64_t>(hwnd))
                continue;
            auto window = w::AppWindow::GetFromWindowId(id);
            if (!window)
                continue;
            auto active = window.Presenter();
            if (!active)
                continue;
            auto presenter = active.try_as<w::OverlappedPresenter>();
            if (!presenter) {
                // Saved FullScreen sessions have no OverlappedPresenter yet.
                // Observe only an extended command header or its loading page.
                if (active.Kind() != w::AppWindowPresenterKind::FullScreen || GetMenu(hwnd) ||
                    !RequireTitleBar(window).ExtendsContentIntoTitleBar())
                    continue;
                c::Frame frame{nullptr};
                auto page = StandardTitle::Page(root, &frame);
                auto nav = NavigationTitle::Find(page, frame, false, hwnd);
                if (!nav.page || (!nav.pendingHeader && !nav.templated.commandPresenter))
                    continue;
                result = {root, page, nav.drag, window, nullptr, nullptr, nullptr, nav};
                ++matches;
                continue;
            }
            if (!RequireTitleBar(window).ExtendsContentIntoTitleBar()) {
                // Wait for the actual show. A new XAML Window can still
                // opt into an extended caption after constructing its HWND.
                if (systemFrame && (IsWindowVisible(hwnd) || GetPropW(hwnd, styler::PendingShowProperty)) &&
                    presenter.HasTitleBar() && presenter.HasBorder() &&
                    (returning ||
                     RequireTitleBar(window).PreferredHeightOption() != w::TitleBarHeightOption::Collapsed)) {
                    // All islands with this AppWindowId share the same system
                    // frame. Keep no island reference. Extended titles below
                    // still require exactly one matching layout across islands.
                    *systemFrame = true;
                    return {nullptr, nullptr, nullptr, window, presenter};
                }
                continue;
            }
            // A business HMENU is only handed over by the native frame path.
            if (GetMenu(hwnd))
                return {};
            // Multiple direct sites in an ordinary HWND may include both a tab
            // strip and a content island. Only share the OS frame above. A
            // XAML Window has its own extended-title handoff contract.
            constexpr auto site = L"Microsoft.UI.Content.DesktopChildSiteBridge";
            auto firstSite = FindWindowExW(hwnd, nullptr, site, nullptr);
            if (firstSite && FindWindowExW(hwnd, firstSite, site, nullptr)) {
                wchar_t name[64]{};
                if (!GetClassNameW(hwnd, name, ARRAYSIZE(name)) || wcscmp(name, L"WinUIDesktopWin32WindowClass"))
                    return {};
            }
            if (presenter.HasTitleBar()) {
                auto native = NativeLayout(root, window, presenter, false, hwnd);
                if (native.title) {
                    result = std::move(native);
                    ++matches;
                }
                continue;
            }
            auto title = CustomTitle(root);
            if (!title || (IsWindowVisible(hwnd) && !title.IsLoaded()))
                continue;
            x::FrameworkElement content{nullptr};
            unsigned dragSurfaces{};
            for (auto child : title.Children()) {
                auto element = child.try_as<x::FrameworkElement>();
                if (!element || element.Visibility() != x::Visibility::Visible)
                    continue;
                if (element.Name() == L"PART_CaptionDrag")
                    ++dragSurfaces;
                else if (!content && element.Name() != L"PART_WindowControls")
                    content = element;
            }
            c::StackPanel originals{nullptr};
            for (auto child : title.Children()) {
                auto panel = child.try_as<c::StackPanel>();
                if (!panel || panel.Name() != L"PART_WindowControls")
                    continue;
                if (originals) {
                    originals = nullptr;
                    break;
                }
                originals = panel;
            }
            if (!originals || !originals.Children().Size() || originals.Children().Size() > 3 ||
                originals.Orientation() != c::Orientation::Horizontal ||
                originals.Visibility() != x::Visibility::Visible ||
                originals.GetBindingExpression(x::UIElement::VisibilityProperty()))
                continue;
            std::array<CustomAction, 3> actions{};
            bool valid = true;
            for (auto child : originals.Children()) {
                auto button = child.try_as<c::Button>();
                const auto role = button ? CaptionRole(button) : -1;
                if (role < 0 || actions[role].source || !button.IsEnabled() ||
                    button.GetBindingExpression(c::Control::IsEnabledProperty()) || button.Command() ||
                    button.GetBindingExpression(c::Primitives::ButtonBase::CommandProperty())) {
                    valid = false;
                    break;
                }
                actions[role].source = button;
            }
            if (!valid || !actions[0].source || actions[0].source.Visibility() != x::Visibility::Visible)
                continue;
            bool boundColumns{};
            for (auto child : title.Children())
                if (auto element = child.try_as<x::FrameworkElement>();
                    element && element.GetBindingExpression(c::Grid::ColumnProperty()))
                    boundColumns = true;
            if (!content || boundColumns || dragSurfaces != 1)
                continue;
            result = {root, title, content, window, presenter, originals};
            result.actions = std::move(actions);
            ++matches;
        }
    }
    return matches == 1 ? result : Layout{};
}
struct ChildColumn {
    x::FrameworkElement element{nullptr};
    winrt::Windows::Foundation::IInspectable original{nullptr};
    int64_t token{};
    bool watching{}, enforcing{}, shifted{};
};
// The RowDefinition has no routed change event. Subscribe only to the
// active first row and its title elements, including while the caption is native.
struct RowWatch {
    c::RowDefinition row{nullptr};
    c::Control title{nullptr};
    struct Change {
        x::DependencyObject source{nullptr};
        x::DependencyProperty property{nullptr};
        int64_t token{};
    };
    // Standard row: 2 constraints + 8 control properties + 3 hosts x 5
    // input properties + 2 enabled states. Tab and custom paths use less.
    std::array<Change, 27> properties{};
    c::Grid surface{nullptr};
    c::Control wrapper{nullptr};
    bool Usable(Layout const &layout) const {
        if (layout.navigation.tabs)
            return layout.navigation.TabUsable();
        return StandardTitle::Usable(row, title) &&
               (!layout.standard || (StandardTitle::Exposed(layout.standard) &&
                                     StandardTitle::PathUsable(layout.title, layout.standardFrame, wrapper)));
    }
    x::IFrameworkElement::Loaded_revoker footerLoaded;
    size_t count{};
    bool usable{};
    void Clear() noexcept {
        footerLoaded.revoke();
        while (count) {
            auto &change = properties[--count];
            try {
                change.source.UnregisterPropertyChangedCallback(change.property, change.token);
            } catch (...) {
            }
            change = {};
        }
        row = nullptr;
        title = nullptr;
        surface = nullptr;
        wrapper = nullptr;
    }
};
struct ControllerLease {
    HWND window{};
    HANDLE process{};
    styler::AdapterOwnerWatch watch;
    NativeCaptionButtons previousButtons;
    bool collapsed{};
    w::TitleBarHeightOption height{};
    ~ControllerLease() {
        previousButtons.Restore();
        watch.Stop();
        if (collapsed && window && IsWindow(window))
            SetWindowSubclass(window, ReturnTitleHeight, SubclassId, static_cast<DWORD_PTR>(height));
        if (process)
            CloseHandle(process);
    }
};
// Collapsing the system caption also retires its non-client input site.
// Route gestures from the existing presenter, never from the whole window.
struct SearchGestures {
    c::ContentPresenter slot{nullptr};
    x::Media::SolidColorBrush clear{nullptr};
    x::UIElement::PointerPressed_revoker pressed;
    x::UIElement::DoubleTapped_revoker twice;
    x::UIElement::RightTapped_revoker menu;
    void Reset() noexcept {
        pressed.revoke();
        twice.revoke();
        menu.revoke();
        try {
            if (clear && slot && slot.Background() == clear &&
                !slot.GetBindingExpression(c::ContentPresenter::BackgroundProperty()))
                slot.ClearValue(c::ContentPresenter::BackgroundProperty());
        } catch (...) {
        }
        clear = nullptr;
        slot = nullptr;
    }
    void Connect(HWND hwnd, PresenterTitle const &title);
};
struct State {
    HWND hwnd{}, owner{};
    std::unique_ptr<ControllerLease> lease;
    styler::OpenNativeFrameV1 open{};
    styler::NativeFrameLinkV1 frame;
    bool system{};
    bool extendedTop{};
    UINT edgeDpi{};
    int edgeHeight{};
    std::array<HWND, 2> edgeSites{};
    UINT_PTR adapter{};
    Layout layout;
    StandardTitle standard;
    RowWatch watch;
    SearchGestures search;
    x::Media::CompositionTarget::Rendering_revoker templateDeadline;
    CaptionCreationEvents captionEvents;
    ComposedCaptionFrame customFrame;
    winrt::com_ptr<IAccessible> hiddenCaption;
    x::Window host{nullptr};
    c::StackPanel lights{nullptr};
    bool changing{}, layoutWatch{}, unloadWatch{}, changedWatch{}, pending{}, frameWatch{};
    int64_t frameToken{}, directionToken{};
    bool directionWatch{};
    unsigned commands{};
    // Only the latest outstanding lamp request belongs to this title.
    WPARAM request{};
    int role{};
    bool zoomed{}, fullscreen{};
    bool validationDeferred{};
    bool Busy() const {
        return commands || changing || standard.positioning || (frame.binding && frame.busy(frame.binding));
    }
    winrt::event_token layoutToken{}, unloadToken{}, changedToken{};
    c::ColumnDefinition spacer{nullptr}, implicitColumn{nullptr};
    std::vector<std::unique_ptr<ChildColumn>> columns;
    winrt::Windows::Foundation::IInspectable originalVisibility{nullptr};
    std::array<c::Button, 3> keys{nullptr, nullptr, nullptr};
    bool suppressed{}, rtl{}, visibilityWatch{}, awaitingLoad{};
    int64_t visibilityToken{};
};
LRESULT CALLBACK Subclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
State *Live(HWND h) {
    DWORD_PTR value{};
    return GetWindowSubclass(h, Subclass, SubclassId, &value) ? reinterpret_cast<State *>(value) : nullptr;
}
// The AppWindow renderer supplies HTTOP even though the extended client
// reaches the window edge. Record its actual boundary before retiring it.
void MeasureTop(State &s) {
    const auto h = s.hwnd;
    if (!s.extendedTop || !(GetWindowLongW(h, GWL_STYLE) & WS_THICKFRAME))
        return;
    RECT window{};
    s.edgeDpi = GetDpiForWindow(h);
    if (!s.edgeDpi || !GetWindowRect(h, &window) || IsRectEmpty(&window))
        return;
    const int frame = GetSystemMetricsForDpi(SM_CYSIZEFRAME, s.edgeDpi);
    if (IsZoomed(h) || !IsWindowVisible(h)) {
        // A maximized or not-yet-shown renderer cannot answer normal hit tests.
        s.edgeHeight = frame;
        return;
    }
    const int limit = frame + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, s.edgeDpi);
    const LONG mid = window.left + (window.right - window.left) / 2;
    for (int y = 0; y < limit; ++y) {
        if (SendMessageW(h, WM_NCHITTEST, 0, MAKELPARAM(mid, window.top + y)) != HTTOP)
            break;
        ++s.edgeHeight;
    }
}
bool TopGrip(State const *s, LPARAM point) {
    if (!s || !s->edgeHeight || !s->standard.collapsed || s->fullscreen || !s->layout.Native())
        return false;
    const auto h = s->hwnd;
    RECT outer{};
    if (!GetWindowRect(h, &outer))
        return false;
    const LONG dy = static_cast<short>(HIWORD(point)) - outer.top;
    if (dy < 0 || dy >= MulDiv(s->edgeHeight, GetDpiForWindow(h), s->edgeDpi))
        return false;
    const LONG x = static_cast<short>(LOWORD(point));
    return x >= outer.left && x < outer.right && !IsIconic(h) && !IsZoomed(h) &&
           (GetWindowLongW(h, GWL_STYLE) & WS_THICKFRAME);
}
LRESULT CALLBACK EdgeSite(HWND child, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR owner) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(child, EdgeSite, id);
    else if (msg == WM_NCHITTEST && GetParent(child) == HWND(owner)) {
        // Let the top-level frame handle the border. Do not turn an island
        // into a resizable child or synthesize pointer input.
        auto s = Live(HWND(owner));
        if (s && UINT_PTR(s) == id && TopGrip(s, l))
            return HTTRANSPARENT;
    }
    return DefSubclassProc(child, msg, w, l);
}
void ConnectEdgeSites(State *s) {
    if (!s->edgeHeight)
        return;
    constexpr const wchar_t *names[]{L"InputNonClientPointerSource", L"Microsoft.UI.Content.DesktopChildSiteBridge"};
    for (size_t i = 0; i < s->edgeSites.size(); ++i) {
        auto &previous = s->edgeSites[i];
        auto child = FindWindowExW(s->hwnd, nullptr, names[i], nullptr);
        if (child && FindWindowExW(s->hwnd, child, names[i], nullptr))
            child = nullptr;
        if (previous && previous != child) {
            RemoveWindowSubclass(previous, EdgeSite, UINT_PTR(s));
            previous = nullptr;
        }
        if (child && GetWindowThreadProcessId(child, nullptr) == GetCurrentThreadId() &&
            SetWindowSubclass(child, EdgeSite, UINT_PTR(s), DWORD_PTR(s->hwnd)))
            previous = child;
    }
}
bool LiveTitle(HWND hwnd, StandardTitle const *title) {
    auto *state = Live(hwnd);
    return state && &state->standard == title;
}
void Queue(State *s) {
    if (s->Busy()) {
        s->validationDeferred = true;
        return;
    }
    s->validationDeferred = false;
    if (!s->pending) {
        s->pending = PostMessageW(s->hwnd, ValidateMessage(), 0, 0) != FALSE;
    }
}
// The host may pump messages inside a command, a template change or a
// position callback. Coalesce any work until the last such scope exits.
void ResumeDeferred(State *s) {
    if (s->Busy())
        return;
    if (s->lease)
        s->lease->watch.Resume();
    if (s->validationDeferred)
        Queue(s);
}
void EndChange(State *s) {
    s->changing = false;
    ResumeDeferred(s);
}
void EndPositioning(HWND hwnd, StandardTitle const *title) {
    auto *s = Live(hwnd);
    if (!s || &s->standard != title)
        return;
    s->standard.positioning = false;
    ResumeDeferred(s);
}
void ShiftColumn(ChildColumn &column, bool shift) {
    if (column.shifted == shift)
        return;
    auto property = c::Grid::ColumnProperty();
    if (column.element.GetBindingExpression(property))
        winrt::throw_hresult(E_NOTIMPL);
    column.enforcing = true;
    try {
        if (shift) {
            column.original = column.element.ReadLocalValue(property);
            c::Grid::SetColumn(column.element, c::Grid::GetColumn(column.element) + 1);
        } else
            RestoreValue(column.element, property, column.original);
        column.shifted = shift;
        column.enforcing = false;
    } catch (...) {
        column.enforcing = false;
        throw;
    }
}
void MirrorCustom(State *s) {
    auto title = s->layout.title;
    const bool rtl = title.FlowDirection() == x::FlowDirection::RightToLeft;
    if (rtl == s->rtl || s->changing)
        return;
    s->changing = true;
    try {
        auto definitions = title.ColumnDefinitions();
        uint32_t index{};
        if (!definitions.IndexOf(s->spacer, index))
            winrt::throw_hresult(E_NOTIMPL);
        definitions.RemoveAt(index);
        const auto edge = rtl ? definitions.Size() : 0u;
        definitions.InsertAt(edge, s->spacer);
        for (auto const &column : s->columns)
            ShiftColumn(*column, !rtl);
        c::Grid::SetColumn(s->lights, edge);
        s->rtl = rtl;
    } catch (...) {
        Queue(s);
    }
    EndChange(s);
}
void ReserveColumns(State *s) {
    s->rtl = s->layout.title.FlowDirection() == x::FlowDirection::RightToLeft;
    for (auto child : s->layout.title.Children())
        if (auto element = child.try_as<x::FrameworkElement>(); element && element != s->lights) {
            auto saved = std::make_unique<ChildColumn>();
            saved->element = element;
            saved->original = element.ReadLocalValue(c::Grid::ColumnProperty());
            auto entry = saved.get();
            s->columns.push_back(std::move(saved));
            // The last logical column is physically leftmost under RTL.
            // Leave the application's column properties untouched in that case.
            ShiftColumn(*entry, !s->rtl);
            entry->token = element.RegisterPropertyChangedCallback(
                c::Grid::ColumnProperty(), [entry, s](auto const &, auto const &) {
                    if (entry->enforcing)
                        return;
                    entry->original = entry->element.ReadLocalValue(c::Grid::ColumnProperty());
                    if (entry->element.GetBindingExpression(c::Grid::ColumnProperty())) {
                        Queue(s);
                        return;
                    }
                    if (!entry->shifted)
                        return;
                    auto index = c::Grid::GetColumn(entry->element);
                    entry->enforcing = true;
                    try {
                        c::Grid::SetColumn(entry->element, index + 1);
                    } catch (...) {
                        entry->enforcing = false;
                        throw;
                    }
                    entry->enforcing = false;
                });
            entry->watching = true;
        }
    if (!s->layout.title.ColumnDefinitions().Size()) {
        s->implicitColumn = c::ColumnDefinition();
        s->layout.title.ColumnDefinitions().Append(s->implicitColumn);
    }
    s->spacer = c::ColumnDefinition();
    s->spacer.Width({1, x::GridUnitType::Auto});
    const auto edge = s->rtl ? s->layout.title.ColumnDefinitions().Size() : 0u;
    s->layout.title.ColumnDefinitions().InsertAt(edge, s->spacer);
    c::Grid::SetColumn(s->lights, edge);
}
bool Enabled(HWND h, int i) {
    auto style = GetWindowLongPtrW(h, GWL_STYLE);
    if (!IsWindowEnabled(h))
        return false;
    if (i == 1)
        return (style & WS_MINIMIZEBOX) != 0;
    if (i == 2)
        return (style & WS_MAXIMIZEBOX) != 0;
    auto menu = GetSystemMenu(h, FALSE);
    return !menu || !(GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) & (MF_DISABLED | MF_GRAYED));
}
bool SearchDragSource(HWND h, winrt::Windows::Foundation::IInspectable const &sender,
                      winrt::Windows::Foundation::IInspectable const &source) {
    auto *s = Live(h);
    if (!s || s->Busy() || !IsWindowEnabled(h) || s->standard.waiting || !s->layout.navigation.mounted ||
        !s->layout.navigation.templated.searchPresenter || !s->search.slot || s->search.slot != sender ||
        !s->search.slot.IsLoaded())
        return false;
    using Tree = x::Media::VisualTreeHelper;
    auto slot = s->search.slot;
    if (Tree::GetChildrenCount(slot) != 1)
        return false;
    auto view = Tree::GetChild(slot, 0).try_as<c::UserControl>();
    if (!view || !view.Content())
        return false;
    auto grid = view.Content().try_as<c::Grid>();
    if (s->layout.navigation.templated.commandPresenter) {
        if (!grid)
            return false;
        if (grid.ColumnDefinitions().Size() == 4)
            return PresenterTitle::BackTitleTemplate(grid) &&
                   (source == slot || source == view || source == grid || source == grid.Children().GetAt(0));
        if (!PresenterTitle::CommandTemplate(grid))
            return false;
        return source == slot || source == view || source == grid || source == grid.Children().GetAt(0) ||
               source == grid.Children().GetAt(1);
    }
    if (!PresenterTitle::SearchTemplate(grid))
        return false;
    auto cells = grid.Children();
    if (cells.GetAt(3).Visibility() == x::Visibility::Visible)
        return false;
    if (source == slot || source == view || source == grid || source == cells.GetAt(0) || source == cells.GetAt(1))
        return true;
    auto icon = cells.GetAt(2).as<c::UserControl>();
    return source == icon && icon.Content() && !icon.Content().IsHitTestVisible();
}
void SearchGestures::Connect(HWND h, PresenterTitle const &title) {
    if (!title.searchPresenter)
        return;
    slot = title.slot;
    auto property = c::ContentPresenter::BackgroundProperty();
    if (!slot.Background() && slot.ReadLocalValue(property) == x::DependencyProperty::UnsetValue() &&
        !slot.GetBindingExpression(property)) {
        clear = x::Media::SolidColorBrush({0, 0, 0, 0});
        slot.Background(clear);
    }
    pressed = slot.PointerPressed(winrt::auto_revoke,
                                  [h](auto const &sender, x::Input::PointerRoutedEventArgs const &e) noexcept {
                                      try {
                                          if (e.Handled() || !SearchDragSource(h, sender, e.OriginalSource()) ||
                                              !e.GetCurrentPoint(nullptr).Properties().IsLeftButtonPressed())
                                              return;
                                          // Forward USER32's original message position unchanged. XAML
                                          // owns all placement, sizing, direction and hit testing.
                                          auto pos = GetMessagePos();
                                          ReleaseCapture();
                                          if (Live(h))
                                              PostMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, pos);
                                      } catch (...) {
                                      }
                                  });
    twice = slot.DoubleTapped(
        winrt::auto_revoke, [h](auto const &sender, x::Input::DoubleTappedRoutedEventArgs const &e) noexcept {
            try {
                if (!e.Handled() && Enabled(h, 2) && SearchDragSource(h, sender, e.OriginalSource()) &&
                    PostMessageW(h, WM_NCLBUTTONDBLCLK, HTCAPTION, GetMessagePos()))
                    e.Handled(true);
            } catch (...) {
            }
        });
    menu = slot.RightTapped(winrt::auto_revoke,
                            [h](auto const &sender, x::Input::RightTappedRoutedEventArgs const &e) noexcept {
                                try {
                                    if (!e.Handled() && SearchDragSource(h, sender, e.OriginalSource()) &&
                                        PostMessageW(h, WM_NCRBUTTONUP, HTCAPTION, GetMessagePos()))
                                        e.Handled(true);
                                } catch (...) {
                                }
                            });
}
// With the native caption retired, a change to SC_CLOSE alone need not
// produce a style or paint notification. Check after the host handles a
// menu, and on the next interaction with a title that was changed silently.
void CheckClosePermission(State *s) noexcept {
    if (!s->keys[0])
        return;
    const auto h = s->hwnd;
    const bool allowed = Enabled(h, 0);
    if (Live(h) != s)
        return;
    if (!allowed && s->role == 0)
        s->request = 0;
    try {
        if (s->keys[0].IsEnabled() == allowed)
            return;
    } catch (...) {
    }
    if (Live(h) == s)
        Queue(s);
}
// A skin can bind a property to the very value we set. There need not
// be a change notification. Leave the live expression and its source intact.
void RestoreCustomControls(State *s) {
    auto enabled = c::Control::IsEnabledProperty();
    auto visible = x::UIElement::VisibilityProperty();
    for (auto const &action : s->layout.actions)
        if (action.source && !action.source.GetBindingExpression(enabled))
            RestoreValue(action.source, enabled, action.enabled);
    if (!s->layout.originals.GetBindingExpression(visible))
        RestoreValue(s->layout.originals, visible, s->originalVisibility);
}
void Release(State *s, bool destroyed = false, bool refresh = true) {
    s->templateDeadline.revoke();
    s->search.Reset();
    s->watch.Clear();
    s->captionEvents.Stop();
    for (auto child : s->edgeSites)
        if (child)
            RemoveWindowSubclass(child, EdgeSite, UINT_PTR(s));
    RemoveWindowSubclass(s->hwnd, Subclass, SubclassId);
    if (s->lease) {
        s->lease->watch.Stop();
        if (destroyed)
            s->lease->window = nullptr;
        else if (s->open && s->layout.Native() && s->standard.collapsed)
            try {
                // Detach can overtake the posted system-frame handoff.
                if (!RequireTitleBar(s->layout.window).ExtendsContentIntoTitleBar()) {
                    s->lease->height = s->standard.height;
                    s->lease->collapsed = true;
                }
            } catch (...) {
            }
    }
    if (s->frame.binding)
        s->frame.release(s->frame.binding);
    if (s->system && styler::IsOriginalTitlePending(s->hwnd))
        RemovePropW(s->hwnd, styler::chrome::OriginalTitleProperty);
    if (s->directionWatch)
        try {
            s->layout.title.UnregisterPropertyChangedCallback(x::FrameworkElement::FlowDirectionProperty(),
                                                              s->directionToken);
        } catch (...) {
        }
    if (s->visibilityWatch)
        try {
            s->layout.originals.UnregisterPropertyChangedCallback(x::UIElement::VisibilityProperty(),
                                                                  s->visibilityToken);
        } catch (...) {
        }
    for (auto const &action : s->layout.actions) {
        if (action.watchesEnabled)
            try {
                action.source.UnregisterPropertyChangedCallback(c::Control::IsEnabledProperty(), action.enabledToken);
            } catch (...) {
            }
        if (action.watchesVisibility)
            try {
                action.source.UnregisterPropertyChangedCallback(x::UIElement::VisibilityProperty(),
                                                                action.visibilityToken);
            } catch (...) {
            }
    }
    try {
        if (s->layoutWatch)
            s->layout.WatchTarget().LayoutUpdated(s->layoutToken);
    } catch (...) {
    }
    try {
        if (s->unloadWatch)
            s->layout.WatchTarget().Unloaded(s->unloadToken);
    } catch (...) {
    }
    try {
        if (s->changedWatch)
            s->layout.window.Changed(s->changedToken);
    } catch (...) {
    }
    for (auto const &column : s->columns)
        try {
            if (column->watching)
                column->element.UnregisterPropertyChangedCallback(c::Grid::ColumnProperty(), column->token);
        } catch (...) {
        }
    if (s->frameWatch) {
        try {
            s->layout.Frame().UnregisterPropertyChangedCallback(c::ContentControl::ContentProperty(), s->frameToken);
        } catch (...) {
        }
    }
    if (s->system) {
        if (!destroyed)
            s->standard.buttons.Restore();
    } else if (s->layout.Native()) {
        s->layout.navigation.Release(s->lights);
        // At WM_NCDESTROY WindowChrome can no longer service a header
        // change. A live page exchange still restores its retired slots.
        if (destroyed)
            s->standard.Unwatch();
        else
            s->standard.Release(s->lights, s->layout.window, false);
    } else
        try {
            uint32_t index{};
            if (s->lights && s->layout.title.Children().IndexOf(s->lights, index))
                s->layout.title.Children().RemoveAt(index);
            if (s->spacer && s->layout.title.ColumnDefinitions().IndexOf(s->spacer, index))
                s->layout.title.ColumnDefinitions().RemoveAt(index);
            if (s->implicitColumn && s->layout.title.ColumnDefinitions().IndexOf(s->implicitColumn, index))
                s->layout.title.ColumnDefinitions().RemoveAt(index);
            for (auto const &column : s->columns)
                if (column->shifted && !column->element.GetBindingExpression(c::Grid::ColumnProperty()))
                    RestoreValue(column->element, c::Grid::ColumnProperty(), column->original);
        } catch (...) {
        }
    if (s->suppressed) {
        if (!destroyed)
            s->customFrame.Restore(s->hwnd);
        try {
            RestoreCustomControls(s);
        } catch (...) {
        }
    }
    if (!destroyed && refresh && s->layout.root) {
        try {
            s->layout.root.UpdateLayout();
        } catch (...) {
        }
    }
    RemovePropW(s->hwnd, styler::InlineProperty);
    if (s->lease || s->host || destroyed || refresh) {
        RemovePropW(s->hwnd, styler::OwnerProperty);
        RemovePropW(s->hwnd, styler::AdapterProperty);
    }
    if (destroyed || refresh) {
        RemovePropW(s->hwnd, styler::AttachTimingProperty);
        RemovePropW(s->hwnd, styler::SynchronousStartupProperty);
    }
    delete s;
}
void RestoreBoundToolbar(HWND hwnd, StandardTitle const *title) noexcept {
    auto *s = Live(hwnd);
    if (!s || &s->standard != title || s->changing || title->positioning)
        return;
    try {
        if (!title->HostBoundColumn())
            return;
        if (s->commands)
            Queue(s);
        else
            Release(s);
    } catch (...) {
        if (Live(hwnd) == s)
            Queue(s);
    }
}
// A live strip already has an unambiguous title. Walk from it to the
// current page so a temporarily overlapping sibling cannot become a title.
// XAML clamps any row past the last definition to that last row.
bool CustomPath(Layout const &layout, bool &covered) {
    auto page = StandardTitle::Page(layout.root);
    auto grid = layout.title;
    if (!page || grid.Name() != L"PART_TitleBar")
        return false;
    for (int depth = 0; depth < 12 && StandardTitle::FullGrid(grid); ++depth) {
        if (grid == page)
            return true;
        auto parent = grid.Parent().try_as<c::Grid>();
        if (!parent || parent.Name() == L"PART_TitleBar" || !StandardTitle::SpansFirstRow(parent, grid))
            return false;
        if (!covered && parent.Children().Size() > 1) {
            const bool hasBodyRow = parent.RowDefinitions().Size() > 1;
            for (auto const &child : parent.Children()) {
                if (child == grid || child.Visibility() == x::Visibility::Collapsed)
                    continue;
                auto element = child.try_as<x::FrameworkElement>();
                if (!element || !hasBodyRow || !c::Grid::GetRow(element)) {
                    covered = true;
                    break;
                }
            }
        }
        grid = parent;
    }
    return false;
}
c::Button MakeLight(State *, int, c::ControlTemplate const &);

// The host can refresh a title in place, leaving the strip mounted but
// removing its children. Reject stale clicks even before LayoutUpdated.
bool LightsInOrder(State const *s) {
    auto children = s->lights.Children();
    const auto count = children.Size();
    uint32_t slot{};
    for (auto const &key : s->keys)
        if (key && (slot >= count || children.GetAt(slot++) != key))
            return false;
    return slot == count;
}
bool RestoreLights(State *s) {
    s->request = 0;
    auto children = s->lights.Children();
    // Do not remove or rearrange a host control that entered the strip.
    for (auto const &child : children)
        if (std::none_of(s->keys.begin(), s->keys.end(), [&](auto const &key) { return child == key; }))
            return false;
    const auto hwnd = s->hwnd;
    s->changing = true;
    try {
        uint32_t slot{};
        for (int i = 0; i < 3; ++i) {
            auto key = s->keys[i];
            if (!key)
                continue;
            uint32_t index{};
            if (!children.IndexOf(key, index)) {
                // A removed button may still have a live automation peer.
                key = MakeLight(s, i, key.Template());
                s->keys[i] = key;
            } else if (index == slot) {
                ++slot;
                continue;
            } else {
                children.RemoveAt(index);
                if (Live(hwnd) != s)
                    return false;
            }
            children.InsertAt(slot++, key);
            if (Live(hwnd) != s)
                return false;
        }
        EndChange(s);
        return LightsInOrder(s);
    } catch (...) {
        if (Live(hwnd) == s)
            EndChange(s);
        throw;
    }
}
bool ValidTree(State *s, bool &covered, bool repair = false) {
    if (s->host && s->host.Content() != s->layout.root)
        return false;
    if (!LightsInOrder(s) && (!repair || !RestoreLights(s)))
        return false;
    if (s->layout.Native()) {
        c::Frame frame{nullptr};
        if (StandardTitle::Page(s->layout.root, &frame) != s->layout.title || frame != s->layout.Frame() ||
            !RequireTitleBar(s->layout.window).ExtendsContentIntoTitleBar())
            return false;
        return s->layout.standard ? s->standard.Valid(s->layout.title, s->lights)
                                  : s->layout.navigation.Valid(s->lights);
    }
    auto definitions = s->layout.title.ColumnDefinitions();
    const auto edge = s->rtl && definitions.Size() ? definitions.Size() - 1 : 0u;
    // Before the first Loaded, Grid.Children already describes the title
    // while FrameworkElement.Parent may still be null. Verify the same
    // unique path from the root. Never reuse that exception after unload.
    if (s->layout.title.IsLoaded()) {
        s->awaitingLoad = false;
        if (!CustomPath(s->layout, covered))
            return false;
    } else if (!s->awaitingLoad || CustomTitle(s->layout.root) != s->layout.title) {
        return false;
    }
    uint32_t index{};
    if ((s->layout.title.FlowDirection() == x::FlowDirection::RightToLeft) != s->rtl ||
        !s->layout.title.Children().IndexOf(s->lights, index) ||
        !s->layout.title.Children().IndexOf(s->layout.originals, index) ||
        s->layout.originals.Children().Size() != s->lights.Children().Size() ||
        s->layout.originals.Orientation() != c::Orientation::Horizontal ||
        s->layout.originals.GetBindingExpression(x::UIElement::VisibilityProperty()) ||
        s->layout.root.XamlRoot().ContentIslandEnvironment().AppWindowId() != s->layout.window.Id() ||
        !definitions.Size() || definitions.GetAt(edge) != s->spacer ||
        c::Grid::GetColumn(s->lights) != static_cast<int32_t>(edge))
        return false;
    for (int role = 0; role < 3; ++role) {
        auto const &source = s->layout.actions[role].source;
        if (source &&
            (!s->layout.originals.Children().IndexOf(source, index) || CaptionRole(source) != role ||
             source.Command() || !s->keys[role] || source.GetBindingExpression(c::Control::IsEnabledProperty()) ||
             source.GetBindingExpression(c::Primitives::ButtonBase::CommandProperty()) ||
             s->keys[role].Visibility() != source.Visibility()))
            return false;
    }
    for (auto const &column : s->columns)
        if (column->element.GetBindingExpression(c::Grid::ColumnProperty()))
            return false;
    for (auto child : s->layout.title.Children())
        if (auto e = child.try_as<x::FrameworkElement>();
            e && e != s->lights && std::none_of(s->columns.begin(), s->columns.end(), [&](auto const &column) {
                return column->element == e;
            }))
            return false;
    return true;
}
bool CustomOriginalsHidden(State const *s) {
    if (!s->suppressed || s->layout.originals.Visibility() != x::Visibility::Collapsed)
        return false;
    for (auto const &action : s->layout.actions)
        if (action.source && action.source.IsEnabled())
            return false;
    return true;
}
void HandBackBoundControls(State *s) {
    if (s->changing || s->commands)
        Queue(s);
    else
        Release(s);
}
void SuppressCustom(State *s) {
    // HasTitleBar=false removes WinUI's renderer, but the HWND can still
    // publish system actions independently of the custom Grid.
    s->suppressed = true;
    if (s->layout.originals.GetBindingExpression(x::UIElement::VisibilityProperty()))
        winrt::throw_hresult(E_NOTIMPL);
    s->layout.originals.Visibility(x::Visibility::Collapsed);
    for (auto const &action : s->layout.actions) {
        if (!action.source)
            continue;
        if (action.source.GetBindingExpression(c::Control::IsEnabledProperty()))
            winrt::throw_hresult(E_NOTIMPL);
        action.source.IsEnabled(false);
    }
    if (!CustomOriginalsHidden(s) || !s->customFrame.RetireProxy(s->hwnd))
        winrt::throw_hresult(E_FAIL);
}
// Activation can arrive before LayoutUpdated, or while the host changes
// the title without changing its measured size. Never route a stale sender.
bool CurrentCommand(State *s, int role) noexcept {
    if (s->changing || s->standard.waiting || s->standard.positioning || s->standard.pendingSlot)
        return false;
    try {
        const auto &layout = s->layout;
        bool covered{};
        if (layout.Native() && layout.FirstRow() != s->watch.row)
            return false;
        if (layout.standard && !s->watch.Usable(layout))
            return false;
        if (!s->keys[role].IsEnabled() || s->keys[role].Visibility() != x::Visibility::Visible ||
            s->lights.Visibility() != x::Visibility::Visible || !s->lights.IsLoaded() ||
            layout.window.Presenter() != layout.presenter || layout.presenter.HasTitleBar() != layout.Native() ||
            !ValidTree(s, covered) || covered)
            return false;
        if (layout.Native())
            return s->standard.Hidden(RequireTitleBar(layout.window));
        return CustomOriginalsHidden(s);
    } catch (...) {
        return false;
    }
}
void MakeLights(State *, c::StackPanel &, std::array<c::Button, 3> &, c::ControlTemplate);
bool RefreshPage(State *);
void WatchRow(State *s, c::RowDefinition const &row) {
    auto &watch = s->watch;
    auto &nav = s->layout.navigation;
    c::Control control{nullptr};
    if (nav.tabs)
        control = nav.tabs;
    else if (nav.templated.inset.surface)
        control = nav.templated.owner;
    else if (s->layout.standard)
        control = s->layout.standard;
    auto footerValue = nav.tabs ? nav.tabs.TabStripFooter() : nullptr;
    auto surface = footerValue ? footerValue.try_as<c::Grid>() : nullptr;
    c::Control wrapper{nullptr};
    if (s->layout.standard)
        StandardTitle::Page(s->layout.root, nullptr, &wrapper, true);
    if (watch.row == row && watch.title == control && watch.surface == surface && watch.wrapper == wrapper)
        return;
    s->request = 0;
    watch.Clear();
    watch.row = row;
    watch.title = control;
    watch.surface = surface;
    watch.wrapper = wrapper;
    auto changed = [s, h = s->hwnd](auto const &sender, auto const &property) noexcept {
        if (Live(h) != s)
            return;
        auto &nav = s->layout.navigation;
        if (nav.templated.commandPresenter && sender == nav.templated.slot &&
            property == c::ContentPresenter::ContentProperty()) {
            // Do not deliver a queued action to a different command page.
            // Validate after layout, never halfway through the content swap.
            s->request = 0;
            return;
        }
        if (sender != s->watch.row && sender != s->watch.title &&
            (!s->layout.standard ||
             (sender != s->layout.title && sender != s->layout.standardFrame && sender != s->watch.wrapper)) &&
            (!nav.tabs || (sender != nav.drag && sender != nav.tabPanel && sender != s->watch.surface)))
            return;
        // A collapse and restore in the same Click invalidates the request
        // even when the intermediate state will never be rendered.
        bool usable{}, footer{};
        try {
            footer = nav.tabs && property == c::TabView::TabStripFooterProperty();
            if (footer) {
                // A new footer can be assigned before its presenter exists.
                // Keep the native caption until the same element is loaded.
                // Move the property subscriptions as soon as the footer is
                // assigned, including a direct replacement before Loaded.
                WatchRow(s, s->layout.FirstRow());
                s->watch.footerLoaded.revoke();
                auto nextSurface = s->watch.surface;
                if (nextSurface && !nextSurface.IsLoaded()) {
                    s->watch.footerLoaded =
                        nextSurface.Loaded(winrt::auto_revoke, [s, h](auto const &loaded, auto const &) noexcept {
                            if (Live(h) != s || !s->layout.navigation.tabs)
                                return;
                            try {
                                auto &active = s->layout.navigation;
                                if (active.tabs.TabStripFooter() != loaded)
                                    return;
                                s->watch.footerLoaded.revoke();
                                s->watch.usable = active.TabUsable();
                                if (s->watch.usable && s->standard.waiting && !s->Busy() && RefreshPage(s))
                                    return;
                            } catch (...) {
                            }
                            if (Live(h) == s)
                                Queue(s);
                        });
                }
            }
            usable = s->watch.Usable(s->layout);
        } catch (...) {
            s->request = 0;
        }
        if (!footer && s->watch.usable == usable)
            return;
        s->watch.usable = usable;
        s->request = 0;
        Queue(s);
    };
    auto listen = [&](x::DependencyObject const &source, x::DependencyProperty const &property) {
        auto &entry = watch.properties.at(watch.count);
        entry = {source, property, source.RegisterPropertyChangedCallback(property, changed)};
        ++watch.count;
    };
    listen(row, c::RowDefinition::HeightProperty());
    listen(row, c::RowDefinition::MaxHeightProperty());
    if (nav.templated.commandPresenter && nav.templated.slot)
        listen(nav.templated.slot, c::ContentPresenter::ContentProperty());
    if (!control) {
        watch.usable = StandardTitle::Usable(row);
        return;
    }
    listen(control, c::Control::IsEnabledProperty());
    if (nav.tabs)
        listen(control, c::TabView::TabStripFooterProperty());
    for (auto property : {x::FrameworkElement::HeightProperty(), x::FrameworkElement::MaxHeightProperty(),
                          x::UIElement::VisibilityProperty(), x::UIElement::OpacityProperty(),
                          x::UIElement::IsHitTestVisibleProperty()}) {
        listen(control, property);
        if (nav.tabs) {
            listen(nav.drag, property);
            listen(nav.tabPanel, property);
            if (surface)
                listen(surface, property);
        }
    }
    if (s->layout.standard) {
        // Page transitions can change effective input without resizing the
        // title. Watch only the original content chain, never body controls.
        listen(control, x::UIElement::ClipProperty());
        listen(control, x::UIElement::RenderTransformProperty());
        for (auto property : {x::UIElement::OpacityProperty(), x::UIElement::IsHitTestVisibleProperty(),
                              x::UIElement::VisibilityProperty(), x::UIElement::ClipProperty(),
                              x::UIElement::RenderTransformProperty()}) {
            listen(s->layout.title, property);
            if (wrapper)
                listen(wrapper, property);
            if (s->layout.standardFrame)
                listen(s->layout.standardFrame, property);
        }
        if (wrapper)
            listen(wrapper, c::Control::IsEnabledProperty());
        if (s->layout.standardFrame)
            listen(s->layout.standardFrame, c::Control::IsEnabledProperty());
    }
    watch.usable = watch.Usable(s->layout);
}
// Keep ownership and the page subscription, with the native caption fully
// restored. RefreshPage handles both a recovered row and a new page.
bool SuspendRow(State *s) {
    auto &layout = s->layout;
    auto &nav = layout.navigation;
    auto row = layout.FirstRow();
    if (!row)
        return false;
    WatchRow(s, row);
    if (s->watch.usable)
        return false;
    c::Frame frame{nullptr};
    uint32_t index{};
    if ((s->host && s->host.Content() != layout.root) ||
        StandardTitle::Page(layout.root, &frame, nullptr, bool(layout.standard)) != layout.title ||
        frame != layout.Frame() || !RequireTitleBar(layout.window).ExtendsContentIntoTitleBar())
        return false;
    if (nav.tabs) {
        using Tree = x::Media::VisualTreeHelper;
        if (!layout.title.Children().IndexOf(nav.tabs, index) || Tree::GetChildrenCount(nav.tabs) != 1 ||
            Tree::GetChild(nav.tabs, 0) != nav.tabPanel)
            return false;
    } else if (layout.standard) {
        if (!layout.title.Children().IndexOf(layout.standard, index) ||
            !StandardTitle::SpansFirstRow(layout.title, layout.standard))
            return false;
    } else {
        auto part =
            nav.templated.owner ? nav.templated.owner.as<x::FrameworkElement>() : nav.drag.as<x::FrameworkElement>();
        if (!layout.title.Children().IndexOf(part, index) || c::Grid::GetRow(part))
            return false;
    }
    auto &title = s->standard;
    if (title.waiting && !title.mounted)
        return true;
    if (s->Busy()) {
        Queue(s);
        return true;
    }
    const auto hwnd = s->hwnd;
    s->request = 0;
    s->changing = true;
    try {
        s->search.Reset();
        if (nav.page)
            nav.Release(s->lights);
        title.Release(s->lights, layout.window, false);
        if (Live(hwnd) != s)
            return true;
        title = StandardTitle{};
        title.buttons.parent = hwnd;
        title.BeginWait();
        EndChange(s);
        return true;
    } catch (...) {
        if (Live(hwnd) == s)
            EndChange(s);
        throw;
    }
}
// Keep the Auto column (zero width when the strip is collapsed) and
// the existing layout subscription during a temporary row conflict.
bool SyncTree(State *s) {
    auto &nav = s->layout.navigation;
    if (nav.pendingHeader) {
        // LayoutUpdated fires when the deferred control joins the original
        // Grid. Only then inspect the new presenter and its command groups.
        return StandardTitle::Page(s->layout.root) == nav.page && NavigationTitle::LoadingBody(nav.page) == nav.body;
    }
    if (nav.templated.deferredCommands) {
        // No visible change until this exact presenter has a usable view.
        return s->templateDeadline && !nav.templated.Parts(nullptr);
    }
    if (nav.AwaitingTabs()) {
        return nav.ConfirmedTabs(false) && !nav.ConfirmedTabs() && nav.page.Children().Size() == 1 &&
               nav.page.Children().GetAt(0) == nav.tabs && StandardTitle::Page(s->layout.root) == nav.page;
    }
    if (!nav.ConfirmedTabs())
        return false;
    if (nav.tabRoute)
        s->templateDeadline.revoke();
    if (s->layout.Native() && SuspendRow(s))
        return true;
    bool covered{};
    if (!ValidTree(s, covered, true))
        return false;
    if (s->layout.Native() || s->suppressed != covered)
        return true;
    s->request = 0;
    auto const &controls = s->layout.originals;
    s->changing = true;
    try {
        if (covered) {
            s->suppressed = false;
            s->customFrame.Restore(s->hwnd);
            s->lights.Visibility(x::Visibility::Collapsed);
            for (auto const &key : s->keys)
                if (key)
                    key.IsEnabled(false);
            RestoreCustomControls(s);
        } else {
            if (controls.Visibility() != x::Visibility::Visible ||
                controls.GetBindingExpression(x::UIElement::VisibilityProperty())) {
                EndChange(s);
                return false;
            }
            for (auto &action : s->layout.actions) {
                if (!action.source)
                    continue;
                if (!action.source.IsEnabled() || action.source.GetBindingExpression(c::Control::IsEnabledProperty())) {
                    EndChange(s);
                    return false;
                }
                action.enabled = action.source.ReadLocalValue(c::Control::IsEnabledProperty());
            }
            s->originalVisibility = controls.ReadLocalValue(x::UIElement::VisibilityProperty());
            for (int role = 0; role < 3; ++role)
                if (s->keys[role])
                    s->keys[role].IsEnabled(Enabled(s->hwnd, role));
            s->lights.Visibility(x::Visibility::Visible);
            SuppressCustom(s);
        }
        EndChange(s);
        return true;
    } catch (...) {
        EndChange(s);
        return false;
    }
}
// A Frame can replace the entire page before the next dispatcher turn.
// Move the existing strip on Content change, keeping the native caption
// collapsed throughout. No traversal of an unrelated page is needed.
bool RefreshPage(State *s) {
    const auto hwnd = s->hwnd;
    auto &layout = s->layout;
    if (!layout.Native() || s->changing || s->standard.positioning || IsIconic(s->hwnd) ||
        (s->host && s->host.Content() != layout.root) || layout.window.Presenter() != layout.presenter ||
        !layout.presenter.HasTitleBar() || !RequireTitleBar(layout.window).ExtendsContentIntoTitleBar())
        return false;
    c::Frame frame{nullptr};
    c::Control wrapper{nullptr};
    auto page = StandardTitle::Page(layout.root, &frame, &wrapper);
    if (!page || frame != layout.Frame())
        return false;
    uint32_t index{};
    if (layout.standard && page == layout.title && page.Children().IndexOf(layout.standard, index) &&
        s->standard.OwnsSlot(s->lights)) {
        if (s->standard.waiting || StandardTitle::Find(page, s->standard.Slot(s->lights)) != layout.standard)
            return false;
        // Back and pane buttons are created lazily by the stock template.
        // Reorder only those slots, never toggle the system caption for this.
        s->changing = true;
        try {
            s->standard.RestoreColumns();
            s->standard.Position(s->lights);
            s->standard.RefreshInput();
            if (Live(hwnd) == s)
                EndChange(s);
            return true;
        } catch (...) {
            if (Live(hwnd) != s)
                return true;
            EndChange(s);
            return false;
        }
    }
    // Validate both ends before retiring a page. Keep the root and Frame
    // subscriptions and the original caption lease across template changes.
    auto next = StandardTitle::Find(page);
    if (next && !StandardTitle::PathUsable(page, frame, wrapper))
        return false;
    NavigationTitle navigation;
    if (!next) {
        if (page == layout.navigation.page && !layout.navigation.templated.owner && page.ColumnDefinitions().Size()) {
            s->changing = true;
            try {
                const bool refreshed = layout.navigation.RefreshRows(s->lights);
                if (refreshed)
                    layout.content = layout.navigation.drag;
                EndChange(s);
                return refreshed;
            } catch (...) {
                EndChange(s);
                return false;
            }
        }
        const bool transferring = layout.navigation.tabRoute && layout.navigation.mounted && page == layout.title;
        navigation = NavigationTitle::Find(page, frame, bool(s->host), hwnd, transferring);
        if (!navigation.page)
            return false;
        if (navigation.AwaitingTabs()) {
            // The host has already identified the replacement, but WinUI
            // may dispatch posted validation before the new footer loads.
            // Never suppress a caption past the next frame on that promise.
            s->request = 0;
            if (!s->templateDeadline) {
                s->templateDeadline = x::Media::CompositionTarget::Rendering(
                    winrt::auto_revoke, [s, hwnd](auto const &, auto const &) noexcept {
                        if (Live(hwnd) != s || !s->templateDeadline)
                            return;
                        s->templateDeadline.revoke();
                        if (s->Busy())
                            Queue(s);
                        else
                            Release(s);
                    });
            }
            return true;
        }
    }
    s->templateDeadline.revoke();
    s->request = 0;
    s->changing = true;
    try {
        c::Viewbox outgoing{nullptr};
        if (layout.standard) {
            if (next && s->standard.legacy && layout.standard.IconSource())
                outgoing = s->standard.IconPart();
            const bool suspended = s->standard.waiting && !s->standard.mounted;
            s->standard.Release(s->lights, layout.window, true);
            if (Live(hwnd) != s)
                return true;
            if (suspended) {
                // A retained automation peer must not activate a later page.
                auto buttonTemplate = s->keys[0].Template();
                MakeLights(s, s->lights, s->keys, buttonTemplate);
            }
        } else {
            s->search.Reset();
            layout.navigation.Release(s->lights);
            if (s->standard.waiting) {
                s->standard.EndWait();
                if (!layout.navigation.AwaitingTemplate()) {
                    auto buttonTemplate = s->keys[0].Template();
                    MakeLights(s, s->lights, s->keys, buttonTemplate);
                }
            }
            s->lights.ClearValue(c::Grid::ColumnProperty());
        }
        s->watch.Clear();
        layout.title = page;
        layout.navigation = std::move(navigation);
        layout.standardFrame = next ? frame : nullptr;
        s->standard.control = layout.standard = next;
        WatchRow(s, layout.FirstRow());
        if (next) {
            layout.content = next;
            s->standard.leavingIcon = outgoing;
            s->standard.Mount(s->lights, layout.window, s->hwnd);
        } else {
            layout.content = layout.navigation.drag;
            layout.navigation.Mount(s->lights);
            s->search.Connect(hwnd, layout.navigation.templated);
            s->standard.Suppress(RequireTitleBar(layout.window));
        }
        if (Live(hwnd) != s)
            return true;
        if (!s->standard.waiting && !SetPropW(hwnd, styler::InlineProperty, reinterpret_cast<HANDLE>(UINT_PTR(4))))
            winrt::throw_hresult(E_OUTOFMEMORY);
        EndChange(s);
        return true;
    } catch (...) {
        if (Live(hwnd) != s)
            return true;
        EndChange(s);
        return false;
    }
}
DWORD Attach(styler::AdapterContextV1 const *context, x::Window const &host = nullptr,
             styler::OpenNativeFrameV1 open = nullptr, std::unique_ptr<ControllerLease> lease = {});

// The same controller owns both representations. Keep its watch and
// pending detach token alive across the synchronous UI-thread exchange.
void Rebind(State *s) noexcept {
    auto h = s->hwnd;
    styler::AdapterContextV1 context;
    context.window = h;
    context.owner = s->owner;
    context.adapterId = s->adapter;
    auto host = s->host;
    auto open = s->open;
    auto lease = std::move(s->lease);
    auto app = s->layout.window;
    // Some runtimes retain the previous height option, but won't accept
    // a new one until extension is enabled again. Carry the renderer guard
    // through the handoff so it cannot reappear between the two layouts.
    if (lease && open && (s->system || s->layout.Native()))
        try {
            if (s->system || !RequireTitleBar(app).ExtendsContentIntoTitleBar()) {
                if (!s->system) {
                    lease->collapsed = s->standard.collapsed;
                    lease->height = s->standard.height;
                }
                lease->previousButtons = std::exchange(s->standard.buttons, NativeCaptionButtons{});
            }
        } catch (...) {
        }
    Release(s, false, false);
    // Restore after unregistering the outgoing subclass. The synchronous
    // style notification must not re-enter the page that is being retired.
    if (lease)
        lease->previousButtons.frame.Restore(h);
    if (lease && lease->collapsed)
        try {
            auto bar = RequireTitleBar(app);
            if (bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
                bar.PreferredHeightOption(lease->height);
            lease->collapsed = bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed;
        } catch (...) {
        }
    try {
        if (IsWindow(h) &&
            (!lease || (!lease->watch.ReleaseRequested() && GetPropW(h, styler::OwnerProperty) == context.owner)) &&
            Attach(&context, host, open, std::move(lease)) == ERROR_SUCCESS)
            return;
    } catch (...) {
    }
    if (GetPropW(h, styler::OwnerProperty) == context.owner && !Live(h)) {
        RemovePropW(h, styler::OwnerProperty);
        RemovePropW(h, styler::AdapterProperty);
    }
    RemovePropW(h, styler::AttachTimingProperty);
    RemovePropW(h, styler::SynchronousStartupProperty);
}

// FullScreen temporarily replaces the OverlappedPresenter. The window and
// its page remain live. Remove the whole column while the media toolbar is
// floating and keep caption suppression until the original row is ready.
bool FullscreenTransition(State *s) {
    auto &layout = s->layout;
    auto &nav = layout.navigation;
    if (!s->fullscreen && (!nav.templated.searchPresenter || nav.AwaitingTemplate()))
        return false;
    auto current = layout.window.Presenter();
    const bool full = current && current.Kind() == w::AppWindowPresenterKind::FullScreen;
    if (!full && !s->fullscreen)
        return false;
    if (s->Busy()) {
        Queue(s);
        return true;
    }
    if (full) {
        if (s->fullscreen)
            return true;
        s->request = 0;
        s->fullscreen = true;
        s->changing = true;
        const auto hwnd = s->hwnd;
        try {
            s->search.Reset();
            nav.Release(s->lights);
            if (Live(hwnd) != s)
                return true;
            if (!s->standard.waiting)
                s->standard.BeginWait();
            EndChange(s);
        } catch (...) {
            if (Live(hwnd) == s)
                EndChange(s);
            throw;
        }
        return true;
    }
    s->fullscreen = false;
    auto next = current ? current.try_as<w::OverlappedPresenter>() : nullptr;
    if (!next)
        return false;
    layout.presenter = next;
    // RefreshPage creates fresh command senders and rechecks both the
    // original body and any page that replaced it during fullscreen.
    return RefreshPage(s);
}

void CaptionCreated(HWND parent, HWND child) noexcept {
    auto *s = Live(parent);
    if (!s || s->standard.waiting || (!s->system && !s->layout.Native()) || !s->standard.buttons.IsReplacement(child))
        return;
    // Rebuilding the native renderer can itself be part of a layout change.
    // Do not finish the caller's update or settle its outstanding commands.
    const bool outer = !s->changing;
    s->changing = true;
    try {
        s->standard.buttons.Suppress(child);
    } catch (...) {
        if (Live(parent) == s)
            Queue(s);
    }
    if (outer && Live(parent) == s)
        EndChange(s);
}

LRESULT DispatchTitle(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
LRESULT CALLBACK Subclass(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto *s = reinterpret_cast<State *>(data);
    const auto frame = [s]() { return s->system || s->layout.Native() ? &s->standard.buttons.frame : &s->customFrame; };
    auto *before = frame();
    return before->Route(
        h, m, wp, lp, [&] { return DispatchTitle(h, m, wp, lp, id, data); },
        [&] { return Live(h) == s && frame() == before; });
}
LRESULT DispatchTitle(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto s = reinterpret_cast<State *>(data);
    if (m == WM_ACTIVATE && !s->changing)
        for (unsigned i = 0; i < 3; ++i)
            styler::winui_light::XamlLight::Paint(s->keys[i], i, LOWORD(wp) != WA_INACTIVE);
    const bool ownerMessage = s->lease && s->lease->watch.Take(m, wp, lp);
    if (s->system) {
        if (m == styler::QueryMessage())
            return s->Busy() ? styler::TransitionBusy : s->standard.buttons.Hidden() ? styler::Acknowledged : 0;
        if (m == ValidateMessage()) {
            s->pending = false;
            if (s->Busy())
                s->validationDeferred = true;
            else
                try {
                    auto bar = s->layout.window.TitleBar();
                    if (bar && bar.ExtendsContentIntoTitleBar() && Live(h) == s)
                        Rebind(s);
                } catch (...) {
                }
            return 0;
        }
        if (m == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE)
            CaptionCreated(h, reinterpret_cast<HWND>(lp));
        if (m != WM_NCDESTROY && m != styler::DetachMessage() && !ownerMessage) {
            auto result = DefSubclassProc(h, m, wp, lp);
            if ((m == WM_SIZE || m == WM_STYLECHANGED ||
                 (m == WM_PARENTNOTIFY && (LOWORD(wp) == WM_CREATE || LOWORD(wp) == WM_DESTROY)) ||
                 (m == WM_WINDOWPOSCHANGED && lp && (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_FRAMECHANGED))) &&
                Live(h) == s && !s->changing)
                Queue(s);
            return result;
        }
    }
    if (s->layout.navigation.tabRoute && m && m == styler::tab_route::Changed()) {
        s->request = 0;
        // Withdrawal can be part of one synchronous template replacement.
        // Coalesce it, but finish a confirmed Loaded before the first render.
        try {
            if (!s->Busy() && GetPropW(h, styler::tab_route::Ready) && (SyncTree(s) || RefreshPage(s)))
                return 0;
        } catch (...) {
        }
        if (Live(h) == s)
            Queue(s);
        return 0;
    }
    if (m && m == CommandMessage()) {
        if (!wp || s->request != wp)
            return 0;
        const int role = s->role;
        const bool zoomed = s->zoomed;
        const bool valid = !s->Busy() && !IsIconic(h) && IsWindowVisible(h) && !!IsZoomed(h) == zoomed &&
                           Enabled(h, role) && CurrentCommand(s, role);
        if (Live(h) != s || s->request != wp)
            return 0;
        s->request = 0;
        if (valid) {
            const WPARAM action = role == 0 ? SC_CLOSE : role == 1 ? SC_MINIMIZE : zoomed ? SC_RESTORE : SC_MAXIMIZE;
            // The host may destroy the window in this call.
            SendMessageW(h, WM_SYSCOMMAND, action, 0);
        }
        return 0;
    }
    if (s->request) {
        // A round trip through a modal dialog or a different presentation
        // invalidates a click even if dispatch sees the initial state again.
        // A theme or scale refresh can reuse the same XAML button instances.
        if (styler::TitleDisplayChanged(m) || m == WM_THEMECHANGED || m == WM_SYSCOLORCHANGE || m == WM_DPICHANGED ||
            (m == WM_SETTINGCHANGE && (wp == SPI_SETHIGHCONTRAST || wp == SPI_SETNONCLIENTMETRICS)) ||
            m == WM_CANCELMODE || m == WM_ENTERMENULOOP || m == WM_ENTERSIZEMOVE || m == WM_ENABLE ||
            (m == WM_SHOWWINDOW && !wp) ||
            (m == WM_SIZE && (wp == SIZE_MINIMIZED || (wp == SIZE_MAXIMIZED) != s->zoomed)) ||
            (m == WM_WINDOWPOSCHANGED && lp && (reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_HIDEWINDOW)))
            s->request = 0;
        if (m == WM_STYLECHANGED && wp == WPARAM(GWL_STYLE) && lp) {
            const auto &style = *reinterpret_cast<STYLESTRUCT *>(lp);
            if ((style.styleOld ^ style.styleNew) &
                (WS_DISABLED | WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZE | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX))
                s->request = 0;
        }
    }
    if (m == WM_NCHITTEST && TopGrip(s, lp)) {
        const auto hit = DefSubclassProc(h, m, wp, lp);
        return Live(h) == s && (hit == HTCLIENT || hit == HTCAPTION || hit == HTNOWHERE) ? HTTOP : hit;
    }
    if (m == WM_NCCALCSIZE && lp && s->extendedTop && s->layout.Native() && s->standard.collapsed &&
        !IsZoomed(h) && !IsIconic(h)) {
        // Collapsing AppWindow's renderer may restore the normal resize
        // inset on all four sides. Restore just the original extended top
        // in that case. Leave asymmetric host margins and work areas alone.
        auto &client = wp ? reinterpret_cast<NCCALCSIZE_PARAMS *>(lp)->rgrc[0] : *reinterpret_cast<RECT *>(lp);
        const RECT outer = client;
        const auto result = DefSubclassProc(h, m, wp, lp);
        const auto inset = client.top - outer.top;
        if (inset > 0 && inset == client.left - outer.left && inset == outer.right - client.right &&
            inset == outer.bottom - client.bottom && Live(h) == s && s->standard.collapsed &&
            !IsIconic(h) && !IsZoomed(h)) {
            client.top = outer.top;
            if (wp && (result & WVR_VALIDRECTS))
                return WVR_REDRAW;
        }
        return result;
    }
    if (m == WM_GETMINMAXINFO && lp) {
        auto &frame = s->layout.Native() ? s->standard.buttons.frame : s->customFrame;
        return frame.AfterLimits(h, wp, lp, Subclass, id, data);
    }
    if (m == WM_STYLECHANGING && wp == WPARAM(GWL_STYLE) && lp) {
        return NativeCaptionFrame::AfterStyle(h, wp, lp, Subclass, id, data, [s](STYLESTRUCT &style) {
            if (s->layout.Native())
                s->standard.buttons.GuardRefresh(style);
            else if (s->suppressed)
                s->customFrame.GuardRefresh(style);
        });
    }
    if (m == WM_GETOBJECT && static_cast<LONG>(lp) == OBJID_TITLEBAR && !s->changing && !s->standard.positioning &&
        !s->standard.waiting && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTEXTHELP)) {
        try {
            bool covered{};
            const bool hidden =
                s->layout.Native()
                    ? s->standard.buttons.Hidden() &&
                          (s->layout.navigation.mounted || (s->layout.standard && s->standard.AtEdge(s->lights)))
                    : CustomOriginalsHidden(s) && s->lights.Visibility() == x::Visibility::Visible &&
                          ValidTree(s, covered) && !covered;
            if (hidden) {
                if (const auto result = styler::HiddenCaption::Reply(wp, s->hiddenCaption))
                    return result;
            }
        } catch (...) {
        } // Let the framework answer if the layout is unavailable.
        return DefSubclassProc(h, m, wp, lp);
    }
    if (m == styler::QueryMessage())
        try {
            if (s->standard.waiting)
                return styler::TransitionBusy;
            if (s->layout.Native() && IsIconic(h))
                return s->standard.buttons.Hidden() &&
                               (s->layout.navigation.mounted || (s->layout.standard && s->standard.AtEdge(s->lights)))
                           ? styler::Acknowledged
                           : 0;
            bool covered{};
            return ValidTree(s, covered) && (s->layout.Native() ? s->standard.Hidden(RequireTitleBar(s->layout.window))
                                                                : !s->layout.presenter.HasTitleBar())
                       ? styler::Acknowledged
                       : 0;
        } catch (...) {
            return 0;
        }
    if (m == styler::DetachMessage()) {
        if (reinterpret_cast<HWND>(wp) != s->owner || (s->lease ? !s->lease->watch.Matches(lp) : lp != 0))
            return 0;
        if (s->Busy())
            return styler::TransitionBusy;
        Release(s);
        return styler::Acknowledged;
    }
    if (m == styler::DiagnosticMessage())
        try {
            if (s->standard.waiting)
                return 0;
            switch (static_cast<styler::Metric>(wp)) {
            case styler::Metric::ButtonCenterX:
            case styler::Metric::ButtonCenterY: {
                // Measure the arranged visual only on demand. Multiple islands
                // can share an AppWindow, so never guess the coordinate origin.
                if (lp < 0 || static_cast<size_t>(lp) >= s->keys.size() || IsIconic(h) || !IsWindowVisible(h))
                    return 0;
                auto key = s->keys[static_cast<size_t>(lp)];
                if (!key || !key.IsLoaded() || key.Visibility() != x::Visibility::Visible || !s->lights ||
                    s->lights.Visibility() != x::Visibility::Visible || !key.ActualWidth() || !key.ActualHeight())
                    return 0;
                auto root = key.XamlRoot();
                if (!root || !root.IsHostVisible() || !root.Content() ||
                    root.ContentIslandEnvironment().AppWindowId().Value != reinterpret_cast<uint64_t>(h))
                    return 0;
                constexpr auto site = L"Microsoft.UI.Content.DesktopChildSiteBridge";
                HWND island = FindWindowExW(h, nullptr, site, nullptr);
                RECT bounds{};
                if (!island || FindWindowExW(h, island, site, nullptr) || !IsWindowVisible(island) ||
                    !GetClientRect(island, &bounds))
                    return 0;
                const auto scale = root.RasterizationScale();
                const auto size = root.Size();
                if (!(scale > 0) || std::abs(size.Width * scale - bounds.right) > 1 ||
                    std::abs(size.Height * scale - bounds.bottom) > 1)
                    return 0;
                const auto center = key.TransformToVisual(root.Content()).TransformPoint(
                    {static_cast<float>(key.ActualWidth() / 2), static_cast<float>(key.ActualHeight() / 2)});
                const double px = center.X * scale, py = center.Y * scale;
                if (!(px >= 0 && py >= 0 && px < bounds.right && py < bounds.bottom))
                    return 0;
                POINT pt{std::lround(px), std::lround(py)};
                if (!ClientToScreen(island, &pt))
                    return 0;
                return static_cast<styler::Metric>(wp) == styler::Metric::ButtonCenterX ? pt.x : pt.y;
            }
            case styler::Metric::InlineWidth:
                return static_cast<LRESULT>(s->lights.ActualWidth());
            case styler::Metric::InlineHeight:
                return static_cast<LRESULT>(s->lights.ActualHeight());
            case styler::Metric::InlineOriginalButtonsEnabled:
                if (s->layout.Native())
                    return s->standard.Hidden(RequireTitleBar(s->layout.window)) ? 0 : 3;
                return std::count_if(s->layout.actions.begin(), s->layout.actions.end(),
                                     [](const auto &action) { return action.source && action.source.IsEnabled(); });
            case styler::Metric::InlineOriginalButtonsVisible:
                if (s->layout.Native())
                    return s->standard.Hidden(RequireTitleBar(s->layout.window)) ? 0 : 3;
                return s->layout.originals.Visibility() == x::Visibility::Visible
                           ? s->layout.originals.Children().Size()
                           : 0;
            case styler::Metric::InlineKind:
                return 4;
            default:
                return 0;
            }
        } catch (...) {
            return 0;
        }
    if (m == WM_NCDESTROY) {
        Release(s, true);
        return DefSubclassProc(h, m, wp, lp);
    }
    if (ownerMessage) {
        if (s->lease->watch.ReleaseRequested() || !IsWindow(s->owner) ||
            WaitForSingleObject(s->lease->process, 0) != WAIT_TIMEOUT) {
            if (s->Busy())
                s->lease->watch.Defer();
            else
                Release(s);
        }
        return 0;
    }
    if (m == ValidateMessage()) {
        s->pending = false;
        if (s->Busy()) {
            s->validationDeferred = true;
            return 0;
        }
        s->validationDeferred = false;
        // Minimized windows have no usable frame metrics. WinUI can report
        // negative insets during this transition. WM_SIZE will resume checks.
        if (s->layout.Native() && IsIconic(h))
            return 0;
        try {
            if (FullscreenTransition(s))
                return 0;
            if (s->open && s->layout.Native() && !RequireTitleBar(s->layout.window).ExtendsContentIntoTitleBar()) {
                Rebind(s);
                return 0;
            }
            if (!s->layout.presenter || s->layout.presenter.HasTitleBar() != s->layout.Native()) {
                Release(s);
                return 0;
            }
            if (s->layout.window.Presenter() != s->layout.presenter || (!SyncTree(s) && !RefreshPage(s))) {
                Rebind(s);
                return 0;
            }
            if (Live(h) != s)
                return 0;
            if (s->layout.Native()) {
                if (s->standard.waiting)
                    return 0;
                s->changing = true;
                s->standard.Suppress(RequireTitleBar(s->layout.window));
                EndChange(s);
            } else {
                if (!s->suppressed)
                    return 0;
                s->changing = true;
                SuppressCustom(s);
                EndChange(s);
            }
            for (int role = 0; role < 3; ++role)
                if (s->keys[role])
                    s->keys[role].IsEnabled(Enabled(h, role));
        } catch (...) {
            if (Live(h) == s)
                Release(s);
        }
        return 0;
    }
    if (m == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE) {
        ConnectEdgeSites(s);
        CaptionCreated(h, reinterpret_cast<HWND>(lp));
    }
    if (m == WM_SYSCOMMAND) {
        ++s->commands;
        auto r = DefSubclassProc(h, m, wp, lp);
        if (auto live = Live(h); live == s) {
            --live->commands;
            live->validationDeferred = true;
            ResumeDeferred(live);
        }
        return r;
    }
    auto r = DefSubclassProc(h, m, wp, lp);
    if ((m == WM_INITMENU || m == WM_INITMENUPOPUP || m == WM_UNINITMENUPOPUP || m == WM_EXITMENULOOP ||
         (m == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE)) &&
        Live(h) == s)
        CheckClosePermission(s);
    if ((m == WM_STYLECHANGED || m == WM_SIZE || m == WM_DPICHANGED || m == WM_THEMECHANGED ||
         (m == WM_PARENTNOTIFY && (LOWORD(wp) == WM_CREATE || LOWORD(wp) == WM_DESTROY) && Live(h) == s &&
          s->layout.Native()) ||
         m == WM_ENABLE ||
         (m == WM_WINDOWPOSCHANGED && lp &&
          (reinterpret_cast<WINDOWPOS *>(lp)->flags & (SWP_SHOWWINDOW | SWP_FRAMECHANGED)))) &&
        Live(h) == s && !s->changing)
        Queue(s);
    return r;
}
c::Button MakeLight(State *s, int i, c::ControlTemplate const &buttonTemplate) {
    const wchar_t *names[]{L"Close window", L"Minimize window", L"Maximize or restore window"};
    auto const &source = s->layout.actions[i].source;
    c::Button button;
    if (source)
        button.Visibility(source.Visibility());
    button.Template(buttonTemplate);
    styler::winui_light::XamlLight::Configure(button, i, s->hwnd);
    button.HorizontalAlignment(x::HorizontalAlignment::Left);
    button.VerticalAlignment(x::VerticalAlignment::Center);
    button.IsEnabled(Enabled(s->hwnd, i));
    x::Automation::AutomationProperties::SetName(button, names[i]);
    button.Click([h = s->hwnd, i](auto const &sender, auto const &) {
        auto *state = Live(h);
        if (!state || state->keys[i] != sender)
            return;
        if (!CurrentCommand(state, i)) {
            if (Live(h) == state)
                Queue(state);
            return;
        }
        if (!Enabled(h, i)) {
            if (!i && Live(h) == state)
                Queue(state);
            return;
        }
        if (IsIconic(h) || !IsWindowVisible(h) || Live(h) != state)
            return;
        // Tickets must survive HWND reuse and detach/reattach. Never post
        // a pointer, callback or irrevocable WM_SYSCOMMAND into the queue.
        static std::atomic<WPARAM> serial{};
        state->role = i;
        state->zoomed = !!IsZoomed(h);
        state->request = ++serial;
        if (!CommandMessage() || !PostMessageW(h, CommandMessage(), state->request, 0))
            state->request = 0;
    });
    return button;
}

void MakeLights(State *s, c::StackPanel &strip, std::array<c::Button, 3> &keys,
                c::ControlTemplate buttonTemplate = nullptr) {
    strip = c::StackPanel();
    auto entered = [h = s->hwnd](auto const &sender, auto const &) noexcept {
        if (auto state = Live(h); state && state->lights == sender)
            CheckClosePermission(state);
    };
    strip.PointerEntered(entered);
    strip.GotFocus(entered);
    strip.Orientation(c::Orientation::Horizontal);
    strip.FlowDirection(x::FlowDirection::LeftToRight);
    // Keep the existing slot width and drag boundary. The first 20-DIP
    // button starts 8 DIP inside the physical left edge of the title row.
    strip.Padding({8, 0, 16, 0});
    strip.HorizontalAlignment(x::HorizontalAlignment::Left);
    strip.Background(x::Media::SolidColorBrush({0, 0, 0, 0}));
    if (!s->layout.Native())
        c::Grid::SetRowSpan(strip, std::max(1u, s->layout.title.RowDefinitions().Size()));
    if (!buttonTemplate)
        buttonTemplate = x::Markup::XamlReader::Load(
                             L"<ControlTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" "
                             L"TargetType=\"Button\"><ContentPresenter Content=\"{TemplateBinding Content}\" "
                             L"HorizontalContentAlignment=\"Center\" VerticalContentAlignment=\"Center\" "
                             L"Background=\"Transparent\"/></ControlTemplate>")
                             .as<c::ControlTemplate>();
    for (int i = 0; i < 3; ++i) {
        if (!s->layout.Native() && !s->layout.actions[i].source)
            continue;
        keys[i] = MakeLight(s, i, buttonTemplate);
        strip.Children().Append(keys[i]);
    }
}

// Legacy TitleBar has no RecomputeDragRegions. Publish the finished
// replacement once, after the original presenters have been arranged.
// Never clear the slot, change a host button, or supply our own rectangles.
void PublishSlot(State *s) {
    auto &title = s->standard;
    if (!title.pendingSlot || title.waiting || title.positioning || s->changing || !title.header ||
        !title.control.IsLoaded() || !title.AtEdge(s->lights))
        return;
    const auto hwnd = s->hwnd;
    title.positioning = true;
    try {
        if (!title.legacy || title.presented) {
            // Shared presenters never publish into an application slot.
            title.pendingSlot = false;
            auto control = title.control;
            if (title.legacy)
                StandardTitle::RefreshLegacy(control);
            else
                control.RecomputeDragRegions();
            if (Live(hwnd) == s)
                EndPositioning(hwnd, &title);
            return;
        }
        c::StackPanel next{nullptr};
        std::array<c::Button, 3> keys{nullptr, nullptr, nullptr};
        MakeLights(s, next, keys, s->keys[0].Template());
        title.onFocus.revoke();
        for (int i = 0; i < 3; ++i) {
            auto focus = s->keys[i].FocusState();
            if (focus == x::FocusState::Unfocused)
                continue;
            title.onFocus =
                keys[i].Loaded(winrt::auto_revoke, [h = s->hwnd, i, focus](auto const &sender, auto const &) {
                    auto *live = Live(h);
                    if (!live || live->keys[i] != sender)
                        return;
                    live->standard.onFocus.revoke();
                    try {
                        live->keys[i].Focus(focus);
                    } catch (...) {
                    }
                });
            break;
        }
        title.pendingSlot = false;
        // The host can synchronously close its window from a header
        // observer. Keep the control alive, but never reuse retired state.
        auto control = title.control;
        control.SetValue(title.SlotProperty(), next);
        if (Live(hwnd) != s)
            return;
        s->lights = title.current = next;
        s->request = 0;
        s->keys = std::move(keys);
        if (!title.AtEdge(next))
            Queue(s);
    } catch (...) {
        if (Live(hwnd) != s)
            return;
        Queue(s);
    }
    EndPositioning(hwnd, &title);
}

DWORD Attach(styler::AdapterContextV1 const *context, x::Window const &host, styler::OpenNativeFrameV1 open,
             std::unique_ptr<ControllerLease> lease) {
    if (Live(context->window))
        return ERROR_ALREADY_EXISTS;
    auto state = std::make_unique<State>();
    state->hwnd = context->window;
    state->owner = context->owner;
    state->adapter = context->adapterId;
    state->host = host;
    bool systemFrame{};
    DWORD_PTR height{};
    const bool returning = open && !lease && PendingHeight(state->hwnd, height);
    state->layout = Find(state->hwnd, host, open ? &systemFrame : nullptr, returning || (lease && lease->collapsed));
    state->system = systemFrame;
    // Preserve only a real extended client edge. A normal AppWindow may
    // deliberately keep a top gutter, even with its own XAML title.
    if (!systemFrame && state->layout.Native() && !IsIconic(state->hwnd)) {
        RECT outer{};
        POINT origin{};
        if (GetWindowRect(state->hwnd, &outer) && ClientToScreen(state->hwnd, &origin)) {
            if (IsZoomed(state->hwnd)) {
                MONITORINFO screen{sizeof(screen)};
                state->extendedTop = GetMonitorInfoW(MonitorFromWindow(state->hwnd, MONITOR_DEFAULTTONULL), &screen) &&
                                     origin.y == screen.rcWork.top;
            } else {
                state->extendedTop = origin.y == outer.top;
            }
        }
    }
    MeasureTop(*state);
    if (!IsWindow(state->hwnd) || Live(state->hwnd))
        return ERROR_NOT_SUPPORTED;
    state->open = open;
    if (!systemFrame && !state->layout.title)
        return ERROR_NOT_SUPPORTED;
    // The in-process host and the target have identical lifetimes.
    const bool initial = !host && !lease;
    if (initial) {
        if (systemFrame && GetPropW(context->window, styler::RequestProperty) != context->owner)
            return ERROR_NOT_SUPPORTED;
        DWORD pid{};
        GetWindowThreadProcessId(state->owner, &pid);
        lease = std::make_unique<ControllerLease>();
        lease->window = state->hwnd;
        lease->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!lease->process)
            return ERROR_ACCESS_DENIED;
        // A new controller may arrive before the next extension. Transfer
        // the saved value back to the active session in that case.
        if (returning && RemoveWindowSubclass(state->hwnd, ReturnTitleHeight, SubclassId) && systemFrame) {
            lease->collapsed = true;
            lease->height = static_cast<w::TitleBarHeightOption>(height);
        }
    }
    state->lease = std::move(lease);
    auto s = state.release();
    const auto hwnd = s->hwnd;
    bool subscribed{};
    try {
        if (!SetWindowSubclass(s->hwnd, Subclass, SubclassId, reinterpret_cast<DWORD_PTR>(s)))
            winrt::throw_last_error();
        subscribed = true;
        ConnectEdgeSites(s);
        if (s->lease && s->lease->previousButtons.active && (systemFrame || s->layout.Native()))
            s->standard.buttons = std::exchange(s->lease->previousButtons, NativeCaptionButtons{});
        if (systemFrame) {
            s->changing = true;
            if ((initial && !s->lease->watch.Start(hwnd, s->lease->process, s->owner)) ||
                !SetPropW(hwnd, styler::OwnerProperty, s->owner) ||
                !SetPropW(hwnd, styler::AdapterProperty, reinterpret_cast<HANDLE>(s->adapter)))
                winrt::throw_last_error();
            s->frame.host = s;
            s->frame.resume = [](void *data) {
                auto self = static_cast<State *>(data);
                if (!self->changing)
                    ResumeDeferred(self);
            };
            if (open(context, &s->frame) != ERROR_SUCCESS)
                winrt::throw_hresult(E_NOTIMPL);
            if (Live(hwnd) != s)
                return ERROR_NOT_SUPPORTED;
            s->standard.buttons.parent = hwnd;
            s->captionEvents.Start(CaptionCreated);
            s->standard.buttons.Suppress();
            s->changedToken = s->layout.window.Changed([s, hwnd](auto const &, auto const &change) {
                if (Live(hwnd) == s && !s->changing && !change.DidPositionChange())
                    Queue(s);
            });
            s->changedWatch = true;
            EndChange(s);
            return ERROR_SUCCESS;
        }
        MakeLights(s, s->lights, s->keys);
        if (s->layout.Native()) {
            s->standard.buttons.parent = s->hwnd;
            s->captionEvents.Start(CaptionCreated);
            if (!s->layout.navigation.AwaitingTemplate())
                WatchRow(s, s->layout.FirstRow());
        }
        if (s->layout.Native() && !s->layout.presenter) {
            s->fullscreen = true;
            s->standard.BeginWait();
        } else if (s->layout.navigation.AwaitingTemplate()) {
            s->standard.BeginWait();
            if (s->layout.navigation.templated.deferredCommands) {
                s->templateDeadline = x::Media::CompositionTarget::Rendering(
                    winrt::auto_revoke, [s, hwnd](auto const &, auto const &) noexcept {
                        if (Live(hwnd) != s || !s->templateDeadline)
                            return;
                        s->templateDeadline.revoke();
                        if (s->Busy()) {
                            Queue(s);
                            return;
                        }
                        try {
                            if (RefreshPage(s))
                                return;
                        } catch (...) {
                        }
                        if (Live(hwnd) == s)
                            Release(s);
                    });
            }
        } else if (s->layout.navigation.page) {
            auto &nav = s->layout.navigation;
            nav.Mount(s->lights);
            s->search.Connect(hwnd, nav.templated);
            s->standard.Suppress(RequireTitleBar(s->layout.window));
        } else if (s->layout.standard) {
            s->standard.control = s->layout.standard;
            s->standard.Mount(s->lights, s->layout.window, s->hwnd);
        } else {
            ReserveColumns(s);
            s->layout.title.Children().Append(s->lights);
            uint32_t index{};
            if (!s->layout.title.Children().IndexOf(s->lights, index) ||
                !s->layout.title.ColumnDefinitions().IndexOf(s->spacer, index) ||
                int(index) != c::Grid::GetColumn(s->lights))
                winrt::throw_hresult(E_FAIL);
            s->directionToken = s->layout.title.RegisterPropertyChangedCallback(
                x::FrameworkElement::FlowDirectionProperty(), [s](auto const &, auto const &) {
                    try {
                        MirrorCustom(s);
                    } catch (...) {
                        Queue(s);
                    }
                });
            s->directionWatch = true;
            s->originalVisibility = s->layout.originals.ReadLocalValue(x::UIElement::VisibilityProperty());
            for (auto &action : s->layout.actions)
                if (action.source)
                    action.enabled = action.source.ReadLocalValue(c::Control::IsEnabledProperty());
            SuppressCustom(s);
            // Reassert suppression synchronously when an application restyles
            // caption controls without replacing its Grid or changing window style.
            s->visibilityToken = s->layout.originals.RegisterPropertyChangedCallback(
                x::UIElement::VisibilityProperty(), [s, hwnd](auto const &, auto const &property) {
                    if (Live(hwnd) != s || !s->suppressed)
                        return;
                    if (s->layout.originals.GetBindingExpression(property))
                        return HandBackBoundControls(s);
                    if (s->layout.originals.Visibility() == x::Visibility::Visible) {
                        s->originalVisibility = s->layout.originals.ReadLocalValue(x::UIElement::VisibilityProperty());
                        s->layout.originals.Visibility(x::Visibility::Collapsed);
                    }
                });
            s->visibilityWatch = true;
            for (int i = 0; i < 3; ++i) {
                auto &action = s->layout.actions[i];
                if (!action.source)
                    continue;
                action.enabledToken = action.source.RegisterPropertyChangedCallback(
                    c::Control::IsEnabledProperty(), [s, hwnd, i](auto const &, auto const &property) {
                        if (Live(hwnd) != s || !s->suppressed)
                            return;
                        auto &original = s->layout.actions[i];
                        if (original.source.GetBindingExpression(property))
                            return HandBackBoundControls(s);
                        if (original.source.IsEnabled()) {
                            original.enabled = original.source.ReadLocalValue(c::Control::IsEnabledProperty());
                            original.source.IsEnabled(false);
                        }
                    });
                action.watchesEnabled = true;
                // A collapsed parent does not necessarily receive a new layout
                // pass. Track the source's own visibility without touching its binding.
                action.visibilityToken = action.source.RegisterPropertyChangedCallback(
                    x::UIElement::VisibilityProperty(), [s, hwnd, i](auto const &, auto const &) {
                        if (Live(hwnd) != s)
                            return;
                        s->keys[i].Visibility(s->layout.actions[i].source.Visibility());
                    });
                action.watchesVisibility = true;
            }
        }
        s->awaitingLoad = !s->layout.title.IsLoaded();
        if (!s->awaitingLoad) {
            s->layout.root.UpdateLayout();
            if (s->layout.standard && s->standard.AfterArrange()) {
                s->standard.EndArrange();
                PublishSlot(s);
            }
        }
        if (auto frame = s->layout.Frame()) {
            s->frameToken = frame.RegisterPropertyChangedCallback(c::ContentControl::ContentProperty(),
                                                                  [s, h = s->hwnd](auto const &, auto const &) {
                                                                      if (Live(h) != s || s->changing)
                                                                          return;
                                                                      try {
                                                                          if (!RefreshPage(s))
                                                                              Queue(s);
                                                                      } catch (...) {
                                                                          Queue(s);
                                                                      }
                                                                  });
            s->frameWatch = true;
        }
        s->layoutToken = s->layout.WatchTarget().LayoutUpdated([s, h = s->hwnd](auto const &, auto const &) {
            if (Live(h) != s)
                return;
            if (s->changing || s->standard.positioning || (s->layout.Native() && IsIconic(s->hwnd)))
                return;
            try {
                if (FullscreenTransition(s))
                    return;
                // If extension ended during the host's current dispatcher
                // callback, a posted validation may follow the first render.
                if (s->open && s->layout.Native() && !RequireTitleBar(s->layout.window).ExtendsContentIntoTitleBar()) {
                    if (s->Busy())
                        Queue(s);
                    else
                        Rebind(s);
                    return;
                }
                if (s->layout.standard && s->standard.AfterArrange())
                    s->standard.EndArrange();
                if (auto &nav = s->layout.navigation;
                    nav.mounted && nav.mirrored != nav.Rtl() && nav.Valid(s->lights)) {
                    s->changing = true;
                    try {
                        nav.Arrange(s->lights);
                    } catch (...) {
                        Queue(s);
                    }
                    EndChange(s);
                }
                if (!SyncTree(s)) {
                    // If the host bound a live grid column, re-insertion would
                    // remove the strip and leave the caption suppressed until
                    // the posted validation. Hand both back before rendering.
                    if (s->layout.standard && s->standard.HostBoundColumn()) {
                        if (s->commands)
                            Queue(s);
                        else
                            Release(s);
                        return;
                    }
                    if (!RefreshPage(s))
                        Queue(s);
                } else if (s->layout.Native() && !s->standard.waiting) {
                    if (!s->standard.Hidden(RequireTitleBar(s->layout.window))) {
                        s->changing = true;
                        try {
                            s->standard.Suppress(RequireTitleBar(s->layout.window));
                        } catch (...) {
                            Queue(s);
                        }
                        EndChange(s);
                    }
                    if (s->standard.pendingSlot)
                        PublishSlot(s);
                }
            } catch (...) {
                if (Live(h) == s)
                    Queue(s);
            }
        });
        s->layoutWatch = true;
        s->unloadToken = s->layout.WatchTarget().Unloaded([s, h = s->hwnd](auto const &, auto const &) {
            if (Live(h) == s)
                Queue(s);
        });
        s->unloadWatch = true;
        s->changedToken = s->layout.window.Changed([s, h = s->hwnd](auto const &, auto const &change) {
            if (Live(h) != s)
                return;
            if (!s->changing && (!change.DidPositionChange() || change.DidSizeChange() || change.DidPresenterChange() ||
                                 change.DidVisibilityChange()))
                Queue(s);
        });
        s->changedWatch = true;
        if ((initial && !s->lease->watch.Start(s->hwnd, s->lease->process, s->owner)) ||
            !SetPropW(s->hwnd, styler::OwnerProperty, s->owner) ||
            !SetPropW(s->hwnd, styler::AdapterProperty, reinterpret_cast<HANDLE>(context->adapterId)) ||
            (!s->standard.waiting && !SetPropW(s->hwnd, styler::InlineProperty, reinterpret_cast<HANDLE>(UINT_PTR(4)))))
            winrt::throw_hresult(E_OUTOFMEMORY);
        return 0;
    } catch (...) {
        if (!subscribed || Live(hwnd) == s)
            Release(s);
        return ERROR_NOT_SUPPORTED;
    }
}
} // namespace
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutProbeV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context))
        return ERROR_INVALID_PARAMETER;
    try {
        return Find(context->window).title ? 0 : ERROR_NOT_SUPPORTED;
    } catch (...) {
        return ERROR_NOT_SUPPORTED;
    }
}
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutAttachV1(const styler::AdapterContextV1 *context) {
    if (!styler::ValidContext(context))
        return ERROR_INVALID_PARAMETER;
    try {
        return Attach(context);
    } catch (...) {
        return ERROR_NOT_SUPPORTED;
    }
}

// The controller supplies the existing USER32 frame adapter. The
// ordinary XAML and host-only paths never synthesize a second title.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsTitleLayoutWithFrameV1(const styler::AdapterContextV1 *context,
                                                                            styler::OpenNativeFrameV1 open) {
    if (!styler::ValidContext(context) || context->adapterId != 266)
        return ERROR_INVALID_PARAMETER;
    try {
        if (open)
            return Attach(context, nullptr, open);
        bool systemFrame{};
        DWORD_PTR height{};
        auto layout = Find(context->window, nullptr, &systemFrame, PendingHeight(context->window, height));
        return layout.title || systemFrame ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
    } catch (...) {
        return ERROR_NOT_SUPPORTED;
    }
}

// Optional in-process host entry. The caller owns this Window and the loaded
// adapter for the entire binding, including restoration on the UI thread.
extern "C" __declspec(dllexport) DWORD WINAPI MacdowsWinUI3HostAttachV1(void *borrowedWindow) {
    if (!borrowedWindow)
        return ERROR_INVALID_PARAMETER;
    try {
        winrt::Windows::Foundation::IInspectable object{nullptr};
        winrt::copy_from_abi(object, borrowedWindow);
        auto window = object.as<x::Window>();
        auto h = reinterpret_cast<HWND>(window.AppWindow().Id().Value);
        if (!h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return ERROR_INVALID_WINDOW_HANDLE;
        styler::AdapterContextV1 context;
        context.window = context.owner = h;
        context.adapterId = 266;
        return Attach(&context, window);
    } catch (...) {
        return ERROR_NOT_SUPPORTED;
    }
}
