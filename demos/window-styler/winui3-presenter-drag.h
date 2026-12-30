#pragma once
// Host-only. Call on the UI thread when a change to the presentation moves
// the existing drag element without resizing it. The host owns SetTitleBar.
#include <windows.h>
#include "winui3-tab-route.h"
#include <unknwn.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <memory>
#include <utility>
#include <vector>
#pragma pop_macro("GetCurrentTime")

namespace styler {
inline bool RefreshPresenterDrag(winrt::Microsoft::UI::Xaml::Window const &window,
                                 winrt::Microsoft::UI::Xaml::FrameworkElement const &drag) {
    if (!window || !drag || !drag.IsLoaded() || !window.Content() || !window.ExtendsContentIntoTitleBar() ||
        drag.XamlRoot() != window.Content().XamlRoot())
        return false;
    drag.UpdateLayout();
    if (!drag.IsLoaded() || !window.Content() || drag.XamlRoot() != window.Content().XamlRoot() ||
        drag.Visibility() != winrt::Microsoft::UI::Xaml::Visibility::Visible || !window.ExtendsContentIntoTitleBar())
        return false;
    window.SetTitleBar(drag);
    return true;
}

// Some inset headers originally put a blank two-column Grid underneath
// their actions. SetTitleBar must never use that span as-is. Prepare the
// native title before assigning its drag route, independently of the lamps.
// Keep this object until the title is retired and its route has been replaced.
class InsetTitleLayout {
    using Grid = winrt::Microsoft::UI::Xaml::Controls::Grid;
    using Stack = winrt::Microsoft::UI::Xaml::Controls::StackPanel;
    using Column = winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition;
    using Value = winrt::Windows::Foundation::IInspectable;
    Grid panel{nullptr}, drag{nullptr};
    Stack end{nullptr};
    Column tail{nullptr};
    Value dragColumn{nullptr}, dragSpan{nullptr}, endColumn{nullptr};
    InsetTitleLayout() = default;

  public:
    InsetTitleLayout(InsetTitleLayout const &) = delete;
    InsetTitleLayout &operator=(InsetTitleLayout const &) = delete;
    static std::unique_ptr<InsetTitleLayout> Prepare(Grid const &row, Grid const &surface,
                                                     Stack const &trailing = nullptr) noexcept {
        namespace x = winrt::Microsoft::UI::Xaml;
        try {
            if (!row || !surface || !row.DispatcherQueue().HasThreadAccess() || row.RowDefinitions().Size() ||
                row.ColumnSpacing() || row.ColumnDefinitions().Size() != 4 ||
                row.Children().Size() != (trailing ? 3u : 2u) || row.Children().GetAt(0) != surface ||
                surface.Children().Size() || surface.RowDefinitions().Size() || surface.ColumnDefinitions().Size() ||
                surface.HorizontalAlignment() != x::HorizontalAlignment::Stretch ||
                surface.VerticalAlignment() != x::VerticalAlignment::Stretch || !surface.IsHitTestVisible() ||
                surface.Visibility() != x::Visibility::Visible)
                return {};
            auto defs = row.ColumnDefinitions();
            if (defs.GetAt(0).Width().GridUnitType != x::GridUnitType::Pixel ||
                defs.GetAt(1).Width().GridUnitType != x::GridUnitType::Auto ||
                defs.GetAt(2).Width().GridUnitType != x::GridUnitType::Star || !(defs.GetAt(2).Width().Value > 0) ||
                defs.GetAt(3).Width().GridUnitType != x::GridUnitType::Pixel)
                return {};
            auto plain = [](x::FrameworkElement const &e, int column, int span) {
                if (!e || Grid::GetRow(e) || Grid::GetRowSpan(e) != 1 || Grid::GetColumn(e) != column ||
                    Grid::GetColumnSpan(e) != span)
                    return false;
                for (auto property : {Grid::ColumnProperty(), Grid::ColumnSpanProperty()}) {
                    auto v = e.ReadLocalValue(property);
                    if (e.GetBindingExpression(property) || (v != x::DependencyProperty::UnsetValue() &&
                                                             !v.try_as<winrt::Windows::Foundation::IPropertyValue>()))
                        return false;
                }
                return true;
            };
            auto left = row.Children().GetAt(1).try_as<Stack>();
            if (!plain(surface, 1, 2) || !plain(left, 1, 1) ||
                left.Orientation() != x::Controls::Orientation::Horizontal ||
                left.HorizontalAlignment() != x::HorizontalAlignment::Left ||
                (trailing && (row.Children().GetAt(2) != trailing || !plain(trailing, 2, 1) ||
                              trailing.Orientation() != x::Controls::Orientation::Horizontal ||
                              trailing.HorizontalAlignment() != x::HorizontalAlignment::Right)))
                return {};
            std::unique_ptr<InsetTitleLayout> self(new InsetTitleLayout);
            self->panel = row;
            self->drag = surface;
            self->dragColumn = surface.ReadLocalValue(Grid::ColumnProperty());
            self->dragSpan = surface.ReadLocalValue(Grid::ColumnSpanProperty());
            if (trailing) {
                self->end = trailing;
                self->endColumn = trailing.ReadLocalValue(Grid::ColumnProperty());
                self->tail = Column();
                self->tail.Width({1, x::GridUnitType::Auto});
                defs.InsertAt(3, self->tail);
                Grid::SetColumn(trailing, 3);
            }
            Grid::SetColumnSpan(surface, 1);
            Grid::SetColumn(surface, 2);
            if (!plain(surface, 2, 1) || (trailing && !plain(trailing, 3, 1)))
                return {};
            return self;
        } catch (...) {
            return {};
        }
    }
    ~InsetTitleLayout() {
        namespace x = winrt::Microsoft::UI::Xaml;
        // An independent change by the owner takes precedence.
        auto restore = [](x::FrameworkElement const &item, x::DependencyProperty const &property, int value,
                          Value const &old) noexcept {
            try {
                if (!item || !old || item.GetBindingExpression(property) ||
                    winrt::unbox_value<int32_t>(item.GetValue(property)) != value)
                    return;
                if (old == x::DependencyProperty::UnsetValue())
                    item.ClearValue(property);
                else
                    item.SetValue(property, old);
            } catch (...) {
            }
        };
        try {
            restore(drag, Grid::ColumnProperty(), 2, dragColumn);
            restore(drag, Grid::ColumnSpanProperty(), 1, dragSpan);
            restore(end, Grid::ColumnProperty(), 3, endColumn);
            uint32_t index{};
            if (tail && panel.ColumnDefinitions().IndexOf(tail, index))
                panel.ColumnDefinitions().RemoveAt(index);
        } catch (...) {
        }
    }
};

// Watch a host-confirmed drag element inside its own presenter. The host
// still chooses the route with SetTitleBar. Stop before assigning another
// route. All calls, including destruction, belong to the window's UI thread.
class PresenterDragBinding {
    using Element = winrt::Microsoft::UI::Xaml::FrameworkElement;
    using Window = winrt::Microsoft::UI::Xaml::Window;
    using Object = winrt::Microsoft::UI::Xaml::DependencyObject;
    using Property = winrt::Microsoft::UI::Xaml::DependencyProperty;
    struct Subscription {
        Object source;
        Property property;
        int64_t token;
    };
    struct State : std::enable_shared_from_this<State> {
        Window window{nullptr};
        Element title{nullptr}, drag{nullptr};
        std::vector<Subscription> properties;
        using Grid = winrt::Microsoft::UI::Xaml::Controls::Grid;
        using Column = winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition;
        struct Tracks {
            Grid grid;
            std::vector<Column> columns;
        };
        std::vector<Tracks> tracks;
        size_t columnStart{};
        winrt::Microsoft::UI::Xaml::IFrameworkElement::EffectiveViewportChanged_revoker viewport;
        winrt::event_token unloaded{};
        bool active{}, pending{}, watchingUnload{};
        unsigned updates{};
        HWND route{};
        HANDLE viewId{}, footerId{};
        winrt::Microsoft::UI::Xaml::IFrameworkElement::Loaded_revoker loaded;

        bool ActivateTabs() {
            loaded.revoke();
            if (!tab_route::Matches(route, viewId, footerId) ||
                title.as<winrt::Microsoft::UI::Xaml::Controls::TabView>().TabStripFooter() != drag ||
                !Start(window, title, drag) || !SetPropW(route, tab_route::Ready, footerId))
                return false;
            SendMessageW(route, tab_route::Changed(), 0, 0);
            return active;
        }

        bool Current() const {
            namespace x = winrt::Microsoft::UI::Xaml;
            if (!active || !drag.IsLoaded() || !title.IsLoaded() || !window.ExtendsContentIntoTitleBar() ||
                !window.Content() || !drag.XamlRoot() || drag.XamlRoot() != window.Content().XamlRoot() ||
                title.XamlRoot() != drag.XamlRoot())
                return false;
            for (x::DependencyObject part = drag; part; part = x::Media::VisualTreeHelper::GetParent(part)) {
                auto item = part.try_as<x::UIElement>();
                if (item && item.Visibility() != x::Visibility::Visible)
                    return false;
                if (part == title)
                    return true;
            }
            return false;
        }
        void Stop() noexcept {
            active = pending = false;
            loaded.revoke();
            viewport.revoke();
            tracks.clear();
            auto hwnd = std::exchange(route, nullptr);
            if (tab_route::Matches(hwnd, viewId, footerId)) {
                RemovePropW(hwnd, tab_route::Ready);
                RemovePropW(hwnd, tab_route::Footer);
                RemovePropW(hwnd, tab_route::View);
                SendMessageW(hwnd, tab_route::Changed(), 0, 0);
            }
            if (std::exchange(watchingUnload, false)) {
                try {
                    drag.Unloaded(unloaded);
                } catch (...) {
                }
            }
            for (const auto &sub : properties) {
                try {
                    sub.source.UnregisterPropertyChangedCallback(sub.property, sub.token);
                } catch (...) {
                }
            }
            properties.clear();
            drag = nullptr;
            title = nullptr;
            window = nullptr;
        }
        ~State() {
            Stop();
        }

        void Refresh() {
            if (!Current())
                return;
            auto surface = drag;
            surface.UpdateLayout();
            // Layout can unload this page or switch routes.
            if (!Current())
                return;
            auto host = window;
            host.SetTitleBar(surface);
            ++updates;
        }

        // Finish the property change first. LayoutUpdated can fire before
        // the final arrangement. Coalesce changes on the window UI queue.
        void Changed() noexcept {
            if (!active || pending)
                return;
            pending = true;
            try {
                using winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority;
                if (!drag.DispatcherQueue().TryEnqueue(DispatcherQueuePriority::High,
                                                       [weak = weak_from_this()]() noexcept {
                                                           auto self = weak.lock();
                                                           if (!self || !self->pending)
                                                               return;
                                                           try {
                                                               self->Refresh();
                                                           } catch (...) {
                                                               self->Stop();
                                                           }
                                                           self->pending = false;
                                                       }))
                    Stop();
            } catch (...) {
                Stop();
            }
        }
        void Listen(Object const &source, Property const &property) {
            const auto token = source.RegisterPropertyChangedCallback(
                property, [weak = weak_from_this()](auto const &, auto const &) noexcept {
                    if (auto self = weak.lock())
                        self->Changed();
                });
            try {
                properties.push_back({source, property, token});
            } catch (...) {
                source.UnregisterPropertyChangedCallback(property, token);
                throw;
            }
        }
        // ColumnDefinitionCollection is a plain IVector. SetAt can move the
        // drag element without changing its size or any watched property.
        // Check object identity only on a viewport change, never every frame.
        bool TracksChanged() const {
            for (auto const &track : tracks) {
                auto defs = track.grid.ColumnDefinitions();
                if (defs.Size() != track.columns.size())
                    return true;
                for (uint32_t i = 0; i < defs.Size(); ++i)
                    if (defs.GetAt(i) != track.columns[i])
                        return true;
            }
            return false;
        }
        void BindColumns() {
            while (properties.size() > columnStart) {
                auto const &old = properties.back();
                old.source.UnregisterPropertyChangedCallback(old.property, old.token);
                properties.pop_back();
            }
            for (auto &track : tracks) {
                track.columns.clear();
                for (auto const &column : track.grid.ColumnDefinitions()) {
                    track.columns.push_back(column);
                    Listen(column, Column::WidthProperty());
                    Listen(column, Column::MinWidthProperty());
                    Listen(column, Column::MaxWidthProperty());
                }
            }
        }
        void ViewportChanged() {
            if (!active || !TracksChanged())
                return;
            BindColumns();
            // Layout has already arranged the new tracks. Waiting for the
            // UI queue misses the first rendering callback after replacement.
            if (!pending && Current()) {
                window.SetTitleBar(drag);
                ++updates;
            }
        }
        bool Start(Window const &host, Element const &panel, Element const &surface) {
            namespace x = winrt::Microsoft::UI::Xaml;
            if (!host || !panel || !surface || panel == surface)
                return false;
            window = host;
            title = panel;
            drag = surface;
            active = true;
            if (!Current())
                return false;
            properties.reserve(8);
            Listen(title, Element::FlowDirectionProperty());
            Listen(title, x::UIElement::VisibilityProperty());
            Listen(drag, Element::FlowDirectionProperty());
            Listen(drag, Element::HorizontalAlignmentProperty());
            Listen(drag, Element::MarginProperty());
            Listen(drag, x::Controls::Grid::ColumnProperty());
            Listen(drag, x::Controls::Grid::ColumnSpanProperty());
            Listen(drag, x::UIElement::VisibilityProperty());
            // Redistributing the columns around an equally wide drag surface
            // does not raise SizeChanged. Only watch layout on its path, not
            // siblings, the adapter's title columns or TabView internals.
            if (!route) {
                using Tree = x::Media::VisualTreeHelper;
                for (auto part = Tree::GetParent(drag); part && part != title; part = Tree::GetParent(part)) {
                    auto grid = part.try_as<Grid>();
                    if (!grid)
                        continue;
                    Listen(grid, Grid::ColumnProperty());
                    Listen(grid, Grid::ColumnSpanProperty());
                    Listen(grid, Grid::ColumnSpacingProperty());
                    Listen(grid, Element::MarginProperty());
                    Listen(grid, Element::HorizontalAlignmentProperty());
                    Listen(grid, x::UIElement::VisibilityProperty());
                    tracks.push_back({grid, {}});
                }
                if (!tracks.empty()) {
                    columnStart = properties.size();
                    BindColumns();
                    viewport = drag.EffectiveViewportChanged(
                        winrt::auto_revoke, [weak = weak_from_this()](auto const &, auto const &) noexcept {
                            if (auto self = weak.lock()) {
                                try {
                                    self->ViewportChanged();
                                } catch (...) {
                                    self->Stop();
                                }
                            }
                        });
                }
            }
            unloaded = drag.Unloaded([weak = weak_from_this()](auto const &, auto const &) noexcept {
                if (auto self = weak.lock())
                    self->Stop();
            });
            watchingUnload = true;
            return true;
        }
    };
    std::shared_ptr<State> state;

  public:
    PresenterDragBinding() = default;
    PresenterDragBinding(PresenterDragBinding const &) = delete;
    PresenterDragBinding &operator=(PresenterDragBinding const &) = delete;
    ~PresenterDragBinding() {
        Stop();
    }
    // After SetTitleBar, declare the actual title before Activate or when
    // replacing the template. The desktop controller still owns attachment.
    bool PrepareTabs(Window const &host, winrt::Microsoft::UI::Xaml::Controls::TabView const &tabs,
                     winrt::Microsoft::UI::Xaml::Controls::Grid const &footer) noexcept {
        try {
            if (state && !state->active && !state->route)
                state.reset();
            if (state || !host || !tabs || !footer || !tabs.DispatcherQueue().HasThreadAccess() ||
                !host.ExtendsContentIntoTitleBar() || !host.Content() || tabs.TabStripFooter() != footer ||
                footer.Children().Size() || !tab_route::Changed())
                return false;
            auto hwnd = reinterpret_cast<HWND>(host.AppWindow().Id().Value);
            if (!hwnd || GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId() ||
                GetPropW(hwnd, tab_route::View) || GetPropW(hwnd, tab_route::Footer) ||
                GetPropW(hwnd, tab_route::Ready))
                return false;
            auto next = std::make_shared<State>();
            next->window = host;
            next->title = tabs;
            next->drag = footer;
            next->viewId = winrt::get_abi(tabs);
            next->footerId = winrt::get_abi(footer);
            if (!SetPropW(hwnd, tab_route::View, next->viewId))
                return false;
            if (!SetPropW(hwnd, tab_route::Footer, next->footerId)) {
                RemovePropW(hwnd, tab_route::View);
                return false;
            }
            next->route = hwnd;
            if (footer.IsLoaded()) {
                if (!next->ActivateTabs())
                    return false;
            } else {
                next->loaded = footer.Loaded(winrt::auto_revoke,
                                             [weak = next->weak_from_this()](auto const &, auto const &) noexcept {
                                                 if (auto self = weak.lock()) {
                                                     try {
                                                         if (self->ActivateTabs())
                                                             return;
                                                     } catch (...) {
                                                     }
                                                     self->Stop();
                                                 }
                                             });
            }
            state = std::move(next);
            return true;
        } catch (...) {
            return false;
        }
    }
    bool Watch(Window const &host, Element const &title, Element const &drag) noexcept {
        Stop();
        try {
            auto next = std::make_shared<State>();
            if (!next->Start(host, title, drag))
                return false;
            state = std::move(next);
            return true;
        } catch (...) {
            return false;
        }
    }
    void Stop() noexcept {
        if (auto old = std::exchange(state, {}))
            old->Stop();
    }
    bool Active() const noexcept {
        return state && state->active;
    }
    bool Pending() const noexcept {
        return state && state->pending;
    }
    unsigned Updates() const noexcept {
        return state ? state->updates : 0;
    }
};
} // namespace styler
