#pragma once
// Windows.UI.Xaml host integration. Call on the island thread before showing
// a custom title. Rebind on template changes and release before closing the island.
#include <windows.h>
#include "native-zoom-menu.h"
#include "xaml-light.h"
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>
#pragma pop_macro("GetCurrentTime")
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace styler::island {
namespace x = winrt::Windows::UI::Xaml;
namespace c = x::Controls;
using XamlLight = styler::light::Xaml<x::Controls::Button, x::Controls::Primitives::ButtonBase,
                                    x::Controls::Grid, x::Shapes::Ellipse,
                                      x::Shapes::Rectangle, x::Media::SolidColorBrush, x::Media::RotateTransform>;

using Value = winrt::Windows::Foundation::IInspectable;

// A host identifies the actual window commands. Never infer them from text,
// glyphs or neighboring buttons. For event-driven caption groups the host
// must also relinquish any separate nonclient button handling synchronously.
// Returning false on acquisition means that routing has not changed.
struct CaptionEvents {
    std::function<void(c::Button const &)> invoke;
    std::function<bool(bool)> reserve;
    // Optional per-role permission for a native caption. RefreshCommands()
    // synchronizes style changes without remounting the row.
    std::function<bool(size_t)> enabled;
};

// For a host-confirmed title with its original caption controls outside XAML.
// The owning host must disable the original drawing, input and accessibility
// actions synchronously and signal any change of ownership with Refresh().
class Title;
// The frame owner retains Back, system commands and the drag presenter.
// Never infer control of another process from a CoreWindow child handle.
struct ApplicationFrameCaption {
    CaptionEvents commands;
    std::function<bool()> originalsSuppressed;
    std::function<bool()> acceptsInput;
};
struct NavigationCaption {
    enum class State {
        Absent,
        Disabled,
        Enabled
    };
    struct Action {
        winrt::hstring name;
        std::function<void()> invoke;
        std::function<State()> state;
    };
    Action close, minimize, maximizeRestore;
    std::function<bool(bool)> reserve;
    std::function<bool()> originalsSuppressed;
    // Desktop hosts provide the source for this exact root. A CoreWindow
    // host instead uses the current XAML window and its own input state.
    x::Hosting::DesktopWindowXamlSource island{nullptr};
    std::function<void(std::weak_ptr<Title>)> connected;
    // A hidden desktop bridge may already have its full title template.
    // Keep the event binding without taking the system caption yet.
    std::function<bool()> waitingForShow;
    c::Image captionIcon{nullptr};
};

class Title final : public std::enable_shared_from_this<Title> {
    friend class CorePresenterSession;
    struct Watch {
        x::DependencyObject object;
        x::DependencyProperty property;
        int64_t token;
    };
    using Action = x::Input::ICommand;
    // ButtonBase executes its command after Click. The host can rebuild the
    // caption during that callback without raising a property notification.
    struct Forward : winrt::implements<Forward, Action> {
        std::weak_ptr<Title> binding;
        uint64_t epoch;
        size_t slot;
        Action target;
        Forward(std::weak_ptr<Title> owner, uint64_t version, size_t index, Action const &action)
            : binding(owner), epoch(version), slot(index), target(action) {}
        winrt::event_token CanExecuteChanged(winrt::Windows::Foundation::EventHandler<Value> const &handler) {
            return target.CanExecuteChanged(handler);
        }
        void CanExecuteChanged(winrt::event_token token) {
            target.CanExecuteChanged(token);
        }
        bool CanExecute(Value const &parameter) {
            return target.CanExecute(parameter);
        }
        void Execute(Value const &parameter) {
            auto live = binding.lock();
            if (!live || live->generation != epoch || !live->suppressed || live->updating)
                return;
            Action self = *this;
            if (live->CurrentCommand(slot, self, target, parameter) && target.CanExecute(parameter) &&
                live->CurrentCommand(slot, self, target, parameter))
                target.Execute(parameter);
        }
    };
    struct Item {
        c::Button original;
        c::Button light;
        Value enabled, visibility;
        size_t role;
        bool changed{};
        Action target{nullptr}, forward{nullptr};
    };
    x::Hosting::DesktopWindowXamlSource source{nullptr};
    c::Grid row{nullptr};
    c::StackPanel start{nullptr}, end{nullptr}, group{nullptr}, owner{nullptr};
    std::vector<Item> items;
    std::vector<Watch> watches;
    size_t fixedWatchCount{};
    bool updating{}, suppressed{};
    CaptionEvents events;
    std::unique_ptr<NavigationCaption> navigation;
    x::XamlRoot navigationRoot{nullptr};
    std::function<bool()> frameSuppressed, frameInput;
    x::UIElement coreContent{nullptr};
    // A compact frame puts the drag surface and presenter in one Star
    // cell. Remember the original schema while our Auto column is mounted.
    bool compactFrame{};
    c::UserControl wrapper{nullptr};
    x::FrameworkElement insetTitle{nullptr};
    c::Button insetBack{nullptr};
    // A second branch can own the navigation command above its own
    // content. Only its dedicated first-row Grid may reserve lamp space.
    c::Grid navigationPane{nullptr}, backSlot{nullptr};
    double backInset{};
    c::Page page{nullptr};
    c::Frame pageFrame{nullptr};
    c::ContentDialog pageDialog{nullptr};
    winrt::event_token dialogOpened{}, dialogClosed{};
    bool dialogActive{};
    c::Frame modalFrame{nullptr};
    bool ModalActive() const {
        return dialogActive ||
               (modalFrame && modalFrame.Visibility() == x::Visibility::Visible && modalFrame.Content());
    }
    bool PageIconTitle() const {
        return page && navigation;
    }
    // These are the host's existing surfaces, not additional title bars.
    x::FrameworkElement grip{nullptr};
    c::UserControl floatingHost{nullptr};
    c::Button bandClose{nullptr};
    c::StackPanel inactiveSlots{nullptr};
    x::Thickness bandPadding{};
    bool BandSpacing() const {
        if (!inactiveSlots)
            return !row.ColumnSpacing() && Unpadded(row.Padding());
        // The host owns the gutters. Consume only the leading inset inside
        // our own auto column and yield if its layout contract changes.
        return row.Padding() == bandPadding && bandPadding.Left >= 0 && bandPadding.Left <= 8 &&
               bandPadding.Left == bandPadding.Right && bandPadding.Top == bandPadding.Bottom &&
               bandPadding.Top >= 0 && bandPadding.Top <= 8 && row.ColumnSpacing() >= 0 &&
               row.ColumnSpacing() <= 8;
    }
    x::FrameworkElement bandTip{nullptr};
    c::Grid gripOuter{nullptr}, gripPanel{nullptr}, gripContent{nullptr};
    x::FrameworkElement search{nullptr}, profile{nullptr};
    // A drag rectangle and an icon/text stack can occupy a Grid with
    // no explicit columns. Materialize its implicit star only while bound.
    x::Shapes::Rectangle iconDrag{nullptr};
    // A form may instead put the title over a scrolling body, inside
    // a full-width grid above a separate footer. The host owns the drag route.
    c::Grid form{nullptr};
    // Keep the WinUI TabView header, list, add button and footer in their original Grid.
    c::TextBlock tabCaption{nullptr};
    std::vector<x::FrameworkElement> tabPath;
    x::FrameworkElement tabStrip{nullptr};
    struct TabRow {
        x::FrameworkElement element;
        Value span;
    };
    std::vector<TabRow> tabRows;
    x::UIElement TrailingElement() const {
        if (tabCaption)
            return tabCaption;
        if (inactiveSlots)
            return inactiveSlots;
        if (filterRow && navigation)
            return navigation->captionIcon;
        return nullptr;
    }
    size_t GroupSize() const {
        return items.size() + (TrailingElement() ? 1 : 0);
    }
    bool IconRow() const {
        return iconDrag || form;
    }
    c::ColumnDefinition implicitStar{nullptr};
    bool filterRow{};
    bool ImplicitRow() const {
        return tabCaption || page || floatingHost || IconRow();
    }
    uint32_t ColumnCount() const {
        if (compactFrame)
            return 2u;
        return ImplicitRow() ? 1u : navigation && !insetTitle && !filterRow ? 4u : 3u;
    }
    x::FrameworkElement TitleElement() const {
        return insetTitle ? insetTitle : row.as<x::FrameworkElement>();
    }
    // Discovery and command-time checks must follow the same single chain.
    // Never descend into a navigation pane, a sibling page or a dialog.
    static c::Grid PresenterBody(x::UIElement content) {
        auto usable = [](auto const &parent) {
            return FullWidth(parent, true) && parent.IsHitTestVisible() &&
                   parent.Visibility() == x::Visibility::Visible && parent.Opacity() > 0 && !parent.Margin().Top &&
                   !parent.Padding().Top && Unpadded(parent.Padding()) && !parent.BorderThickness().Top &&
                   Unpadded(parent.BorderThickness());
        };
        for (unsigned depth = 0; content && depth < 12; ++depth) {
            if (auto grid = content.try_as<c::Grid>())
                return grid;
            if (auto border = content.try_as<c::Border>()) {
                if (!usable(border))
                    return nullptr;
                content = border.Child();
                continue;
            }
            auto control = content.try_as<c::Control>();
            if (!control || !control.IsEnabled() || !usable(control))
                return nullptr;
            if (auto frame = content.try_as<c::Frame>())
                content = frame.Content().try_as<x::UIElement>();
            else if (auto page = content.try_as<c::Page>())
                content = page.Content();
            else if (auto wrapper = content.try_as<c::UserControl>())
                content = wrapper.Content();
            else
                return nullptr;
        }
        return nullptr;
    }
    c::Grid Root() const {
        if (bandClose)
            return wrapper && source.Content() == wrapper && wrapper.Content() == row ? row : nullptr;
        if (tabCaption)
            return row;
        if (grip)
            return gripContent;
        if (page) {
            if (navigation) {
                if (!navigationRoot || row.XamlRoot() != navigationRoot)
                    return nullptr;
                auto top = navigationRoot.Content();
                if (pageFrame) {
                    if (top != pageFrame || pageFrame.Content() != page || !FullWidth(pageFrame, true) ||
                        !pageFrame.IsEnabled() || !pageFrame.IsHitTestVisible() || pageFrame.Opacity() <= 0 ||
                        pageFrame.Visibility() != x::Visibility::Visible || pageFrame.Margin().Top ||
                        !Unpadded(pageFrame.Padding()) || pageFrame.Padding().Top ||
                        !Unpadded(pageFrame.BorderThickness()) || pageFrame.BorderThickness().Top)
                        return nullptr;
                } else if (top != page)
                    return nullptr;
            } else if (source.Content() != page)
                return nullptr;
            if (!FullWidth(page, true) || !page.IsEnabled() || !page.IsHitTestVisible() ||
                page.Visibility() != x::Visibility::Visible || !Unpadded(page.Padding()) ||
                !Unpadded(page.BorderThickness()) || page.Padding().Top || page.BorderThickness().Top ||
                page.Margin().Top || page.Opacity() <= 0)
                return nullptr;
            auto content = page.Content();
            return content ? content.try_as<c::Grid>() : nullptr;
        }
        if (!navigation && !frameInput)
            return source.Content().try_as<c::Grid>();
        if (!navigationRoot || row.XamlRoot() != navigationRoot)
            return nullptr;
        // XamlRoot.Content may throw E_POINTER until the first CoreWindow
        // layout. Only use a tree we just assigned on this exact UI thread.
        auto content = coreContent ? coreContent : navigationRoot.Content();
        if (frameInput)
            return PresenterBody(content);
        if (wrapper) {
            if (wrapper != content || !FullWidth(wrapper, true) || !Unpadded(wrapper.Padding()) ||
                !Unpadded(wrapper.BorderThickness()) || !wrapper.IsHitTestVisible() ||
                wrapper.Visibility() != x::Visibility::Visible)
                return nullptr;
            return wrapper.Content().try_as<c::Grid>();
        }
        return content.try_as<c::Grid>();
    }
    uint64_t generation{};
    struct Cell {
        x::FrameworkElement element;
        int32_t column;
        int32_t span;
        Value local;
    };
    std::vector<Cell> cells;
    c::ColumnDefinition edgeColumn{nullptr}, filterSpacer{nullptr};
    bool shifted{}, reserved{};
    x::XamlRoot viewport{nullptr};
    winrt::event_token viewportChanged{}, titleSizeChanged{};
    float measuredLightHeight{};

    static bool Unpadded(x::Thickness const &t) {
        return t.Left == 0 && t.Right == 0;
    }

    bool AcceptsInput() const noexcept {
        try {
            if (frameInput) {
                auto check = frameInput;
                return row && navigationRoot && row.XamlRoot() == navigationRoot && check();
            }
            auto island = navigation ? navigation->island : source;
            if (!island) {
                auto host = x::Window::Current();
                if (!host || !navigationRoot || host.Content() != navigationRoot.Content())
                    return false;
                auto core = host.CoreWindow();
                return core && core.Visible() && core.IsInputEnabled();
            }
            if (!row || !row.XamlRoot() || island.Content() != row.XamlRoot().Content())
                return false;
            // GA_ROOT stops at an owned top-level dialog. GA_ROOTOWNER would
            // incorrectly reject the dialog while its owner is disabled.
            HWND bridge{};
            if (FAILED(island.as<IDesktopWindowXamlSourceNative>()->get_WindowHandle(&bridge)) || !bridge ||
                !IsWindowVisible(bridge) || !IsWindowEnabled(bridge))
                return false;
            auto host = GetAncestor(bridge, GA_ROOT);
            return host && IsWindowEnabled(host) && !IsIconic(host);
        } catch (...) {
            return false;
        }
    }
    static bool Untransformed(x::FrameworkElement const &e) {
        using namespace winrt::Windows::Foundation::Numerics;
        if (e.Scale() != float3{1, 1, 1} || e.Translation() != float3{0, 0, 0} || e.Rotation() ||
            e.TransformMatrix() != float4x4::identity())
            return false;
        if (auto transform = e.RenderTransform()) {
            auto matrix = transform.try_as<x::Media::MatrixTransform>();
            if (!matrix)
                return false;
            auto m = matrix.Matrix();
            if (m.M11 != 1 || m.M22 != 1 || m.M12 || m.M21 || m.OffsetX || m.OffsetY)
                return false;
        }
        return true;
    }
    static bool FullWidth(x::FrameworkElement const &e, bool hostRoot = false) {
        if (!Untransformed(e))
            return false;
        // An island host may explicitly size the root to its XAML viewport.
        bool fills = std::isnan(e.Width()) ||
                     (hostRoot && e.Width() > 0 && e.XamlRoot() && e.XamlRoot().Size().Width == e.Width());
        return e.HorizontalAlignment() == x::HorizontalAlignment::Stretch && fills && std::isinf(e.MaxWidth()) &&
               !e.Clip() && Unpadded(e.Margin());
    }
    static bool Edge(c::StackPanel const &panel) {
        return panel && panel.Orientation() == c::Orientation::Horizontal && FullWidth(panel) &&
               Unpadded(panel.Padding()) && Unpadded(panel.BorderThickness()) &&
               panel.Visibility() == x::Visibility::Visible && panel.IsHitTestVisible() &&
               c::Grid::GetColumnSpan(panel) == 1;
    }
    // The navigation search spans the first two columns, including the
    // back stack. Move the complete original grid together, never just
    // the back button. The host supplies the actual search/profile elements.
    bool NavigationCells() {
        auto children = row.Children();
        if (children.Size() != 4 || !search || !profile || search == profile)
            return false;
        bool drag{}, field{}, account{};
        for (auto const &element : children) {
            auto child = element.as<x::FrameworkElement>();
            auto col = c::Grid::GetColumn(child);
            auto span = c::Grid::GetColumnSpan(child);
            auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(local) || child.GetBindingExpression(c::Grid::ColumnProperty()) || c::Grid::GetRow(child) ||
                c::Grid::GetRowSpan(child) != 1)
                return false;
            if (child == search && !col && span == 2)
                field = true;
            else if (child == profile && col == 3 && span == 1)
                account = true;
            else if (!drag && !col && span == 4 && child.try_as<x::Shapes::Rectangle>())
                drag = true;
            else if (!start && !col && span == 1 && child.try_as<c::StackPanel>())
                start = child.as<c::StackPanel>();
            else
                return false;
            cells.push_back({child, col, span, local});
        }
        return drag && field && account && start;
    }
    // A UserControl with a single caption between the host's two inset
    // columns. Keep all three definitions, including their width bindings.
    // An inset row may be the grid itself or the sole content of a
    // UserControl. Never detach a template to manufacture a wrapper.
    static c::Grid InsetRow(x::FrameworkElement const &element) {
        if (!element || element.try_as<c::Page>())
            return nullptr;
        if (auto control = element.try_as<c::UserControl>()) {
            auto content = control.Content();
            return content ? content.try_as<c::Grid>() : nullptr;
        }
        return element.try_as<c::Grid>();
    }
    bool InsetHost() const {
        if (insetTitle == row)
            return true;
        auto control = insetTitle.try_as<c::UserControl>();
        return control && control.Content() == row && FullWidth(control) && control.IsEnabled() &&
               Unpadded(control.Padding()) && Unpadded(control.BorderThickness()) && !control.Padding().Top &&
               !control.BorderThickness().Top;
    }
    static bool NavigationBack(c::Button const &button) {
        return button && (button.Name() == L"NavigationViewBackButton" ||
                          x::Automation::AutomationProperties::GetAutomationId(button) == L"NavigationViewBackButton");
    }
    // NavigationView templates can own the back command in a separate
    // single-cell Grid. Shift that slot, never reparent its button.
    static c::Button BackInSlot(x::FrameworkElement const &slot) {
        if (auto button = slot.try_as<c::Button>())
            return button;
        auto grid = slot.try_as<c::Grid>();
        if (!grid || grid.Children().Size() != 1 || grid.RowDefinitions().Size() || grid.ColumnDefinitions().Size() ||
            !FullWidth(grid) || !grid.IsHitTestVisible() || grid.Visibility() != x::Visibility::Visible ||
            grid.Opacity() <= 0)
            return nullptr;
        auto button = grid.Children().GetAt(0).try_as<c::Button>();
        if (!button || c::Grid::GetColumn(button) || c::Grid::GetRow(button) || c::Grid::GetColumnSpan(button) != 1 ||
            c::Grid::GetRowSpan(button) != 1)
            return nullptr;
        return button;
    }
    bool ReadNavigationPane(c::Grid const &pane) {
        if (navigationPane || pane.RowDefinitions().Size() != 2 || pane.Children().Size() != 2)
            return false;
        auto slot = pane.Children().GetAt(0).try_as<c::Grid>();
        auto back = slot ? BackInSlot(slot) : nullptr;
        if (!NavigationBack(back))
            return false;
        navigationPane = pane;
        backSlot = slot;
        insetBack = back;
        return true;
    }
    bool CurrentNavigationPane(c::Grid const &root) const {
        if (!navigationPane)
            return true;
        uint32_t index{}, header{};
        auto pane = navigationPane;
        auto children = pane.Children();
        auto local = backSlot.ReadLocalValue(c::Grid::PaddingProperty());
        return root && root.Children().IndexOf(pane, index) && root.Children().IndexOf(insetTitle, header) &&
               index > header && c::Canvas::GetZIndex(pane) >= c::Canvas::GetZIndex(insetTitle) &&
               root.RowDefinitions().Size() == 2 && !c::Grid::GetRow(pane) && c::Grid::GetRowSpan(pane) == 2 &&
               SpansRoot(root, pane) && FullWidth(pane) && !pane.Background() && pane.Padding() == x::Thickness{} &&
               pane.BorderThickness() == x::Thickness{} && pane.Margin().Top == 0 && pane.IsHitTestVisible() &&
               pane.Visibility() == x::Visibility::Visible && pane.Opacity() > 0 && !pane.ColumnDefinitions().Size() &&
               pane.RowDefinitions().Size() == 2 &&
               pane.RowDefinitions().GetAt(0).Height().GridUnitType == x::GridUnitType::Auto && children.Size() == 2 &&
               children.GetAt(0) == backSlot && c::Grid::GetRow(children.GetAt(1).as<x::FrameworkElement>()) == 1 &&
               !c::Grid::GetRow(backSlot) && c::Grid::GetRowSpan(backSlot) == 1 && !backSlot.Background() &&
               backSlot.Margin().Top == 0 && backSlot.BorderThickness() == x::Thickness{} &&
               backSlot.FlowDirection() == x::FlowDirection::LeftToRight &&
               row.FlowDirection() == x::FlowDirection::LeftToRight &&
               !backSlot.GetBindingExpression(c::Grid::PaddingProperty()) &&
               (backInset ? Plain(local) : local == x::DependencyProperty::UnsetValue()) &&
               backSlot.Padding() == x::Thickness{backInset, 0, 0, 0} && BackInSlot(backSlot) == insetBack &&
               NavigationBack(insetBack) && Untransformed(insetBack) &&
               insetBack.HorizontalAlignment() == x::HorizontalAlignment::Left && insetBack.Margin().Left >= 0 &&
               insetBack.Margin().Right >= 0;
    }
    bool ReserveBackSlot() {
        if (!backSlot)
            return true;
        // XAML measures both branches in DIPs, including collapsed commands.
        constexpr auto infinity = std::numeric_limits<float>::infinity();
        group.Measure({infinity, infinity});
        insetBack.Measure({infinity, infinity});
        const double width = group.DesiredSize().Width;
        auto leading = row.ColumnDefinitions().GetAt(unsigned(shifted));
        if (!(width > 0) || !std::isfinite(width) || insetBack.DesiredSize().Width > leading.Width().Value ||
            leading.MaxWidth() < insetBack.DesiredSize().Width)
            return false;
        if (width != backInset) {
            backInset = width;
            backSlot.Padding({width, 0, 0, 0});
        }
        return CurrentNavigationPane(Root());
    }
    void ReleaseBackSlot() {
        if (!backInset)
            return;
        auto width = std::exchange(backInset, 0.);
        if (!backSlot.GetBindingExpression(c::Grid::PaddingProperty()) &&
            backSlot.Padding() == x::Thickness{width, 0, 0, 0})
            backSlot.ClearValue(c::Grid::PaddingProperty());
    }
    bool InsetCells() {
        auto children = row.Children();
        if (!children.Size() || children.Size() > 2 || (navigationPane && children.Size() != 1))
            return false;
        auto text = children.GetAt(0).try_as<c::TextBlock>();
        if (children.Size() == 2) {
            auto slot = children.GetAt(text ? 1 : 0).try_as<x::FrameworkElement>();
            if (!slot || !NavigationBack(insetBack = BackInSlot(slot)) || c::Grid::GetColumn(slot) ||
                c::Grid::GetColumnSpan(slot) != 1 || c::Grid::GetRow(slot) || c::Grid::GetRowSpan(slot) != 1 ||
                slot.GetBindingExpression(c::Grid::ColumnProperty()))
                return false;
            auto local = slot.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(local))
                return false;
            if (!text)
                text = children.GetAt(1).try_as<c::TextBlock>();
            cells.push_back({slot, 0, 1, local});
        }
        if (!text || c::Grid::GetColumn(text) != 1 || c::Grid::GetColumnSpan(text) != 1 || c::Grid::GetRow(text) ||
            c::Grid::GetRowSpan(text) != 1 || text.GetBindingExpression(c::Grid::ColumnProperty()))
            return false;
        auto local = text.ReadLocalValue(c::Grid::ColumnProperty());
        if (!Plain(local))
            return false;
        cells.push_back({text, 1, 1, local});
        return true;
    }
    bool InsetContent() const {
        auto const &text = cells.back().element;
        auto columns = row.ColumnDefinitions();
        auto offset = unsigned(shifted);
        auto center = columns.GetAt(offset + 1);
        auto leading = columns.GetAt(offset);
        if (cells.size() == 2) {
            auto back = BackInSlot(cells.front().element);
            if (back != insetBack || !NavigationBack(back) || !Untransformed(back) || back.Margin().Left < 0 ||
                back.Margin().Right < 0 || leading.Width().GridUnitType != x::GridUnitType::Auto ||
                !std::isinf(leading.MaxWidth()))
                return false;
        } else if (leading.Width().GridUnitType != x::GridUnitType::Pixel)
            return false;
        return columns.GetAt(offset + 2).Width().GridUnitType == x::GridUnitType::Pixel &&
               center.Width().GridUnitType == x::GridUnitType::Star && center.Width().Value > 0 &&
               std::isinf(center.MaxWidth()) && text.Visibility() == x::Visibility::Visible && text.Opacity() > 0 &&
               Untransformed(text) && text.Margin().Left >= 0 && text.Margin().Right >= 0;
    }
    bool IconCells() {
        auto children = row.Children();
        const auto index = iconDrag ? 1u : 0u;
        if (children.Size() != index + 1 || (iconDrag && children.GetAt(0) != iconDrag) ||
            !(start = children.GetAt(index).try_as<c::StackPanel>()))
            return false;
        for (auto const &child : std::array<x::FrameworkElement, 2>{iconDrag, start}) {
            if (!child)
                continue;
            auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(local) || child.GetBindingExpression(c::Grid::ColumnProperty()) || c::Grid::GetColumn(child) ||
                c::Grid::GetColumnSpan(child) != 1 || c::Grid::GetRow(child) || c::Grid::GetRowSpan(child) != 1)
                return false;
            cells.push_back({child, 0, 1, local});
        }
        return true;
    }
    bool IconContent() const {
        auto children = row.Children();
        if (iconDrag && (children.GetAt(0) != iconDrag || !FullWidth(iconDrag) || !iconDrag.IsHitTestVisible() ||
                         iconDrag.Visibility() != x::Visibility::Visible))
            return false;
        if (children.GetAt(iconDrag ? 1u : 0u) != start || !Untransformed(start) ||
            start.Visibility() != x::Visibility::Visible || start.Margin().Left < 0 || start.Margin().Right < 0 ||
            start.Orientation() != c::Orientation::Horizontal)
            return false;
        auto content = start.Children();
        if (content.Size() != 2 || !content.GetAt(0).try_as<c::Image>() || !content.GetAt(1).try_as<c::TextBlock>())
            return false;
        for (auto const &item : content) {
            auto element = item.as<x::FrameworkElement>();
            if (!Untransformed(element) || element.Margin().Left < 0 || element.Margin().Right < 0)
                return false;
        }
        return true;
    }
    // Only the host can identify the drag surface and the window action.
    // The drag span must move with the original cells, never over the light.
    bool SingleCloseCells() {
        auto children = row.Children();
        if (floatingHost) {
            // The original close declares column 1 even though the Grid
            // has no columns. Preserve that declaration unmodified.
            if (children.Size() != 2 || children.GetAt(0) != grip || !children.GetAt(1).try_as<c::Button>() ||
                grip.try_as<c::Primitives::ButtonBase>() || grip.try_as<c::TextBox>() ||
                grip.try_as<c::PasswordBox>() || grip.try_as<c::RichEditBox>())
                return false;
            for (int i = 0; i < 2; ++i) {
                auto child = children.GetAt(i).as<x::FrameworkElement>();
                auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
                if (!Plain(local) || child.GetBindingExpression(c::Grid::ColumnProperty()) ||
                    c::Grid::GetColumn(child) != i || c::Grid::GetColumnSpan(child) != 1 || c::Grid::GetRow(child) ||
                    c::Grid::GetRowSpan(child) != 1)
                    return false;
                cells.push_back({child, i, 1, local});
            }
            return true;
        }
        const unsigned label = grip ? 1 : 0;
        if (children.Size() != (grip ? 4u : 2u) || !children.GetAt(label).try_as<c::TextBlock>() ||
            !children.GetAt(children.Size() - 1).try_as<c::Button>())
            return false;
        if (grip && (!children.GetAt(0).try_as<c::FontIcon>() || children.GetAt(2) != grip ||
                     grip.try_as<c::Primitives::ButtonBase>() || grip.try_as<c::TextBox>() ||
                     grip.try_as<c::PasswordBox>() || grip.try_as<c::RichEditBox>()))
            return false;
        constexpr int columns[]{0, 1, 0, 2};
        for (uint32_t i = 0; i < children.Size(); ++i) {
            auto child = children.GetAt(i).as<x::FrameworkElement>();
            auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
            auto span = c::Grid::GetColumnSpan(child);
            auto column = grip ? columns[i] : 0;
            if (!Plain(local) || child.GetBindingExpression(c::Grid::ColumnProperty()) ||
                c::Grid::GetColumn(child) != column || (child == grip ? span != 2 && span != 3 : span != 1) ||
                c::Grid::GetRow(child) || c::Grid::GetRowSpan(child) != 1)
                return false;
            cells.push_back({child, column, span, local});
        }
        return true;
    }
    bool ContainsButton(c::Button const &button) const {
        if (bandClose)
            return bandClose == button;
        if (page || grip)
            return !cells.empty() && cells.back().element == button;
        uint32_t index{};
        return end && end.Children().IndexOf(button, index);
    }
    int32_t LayoutColumn(Cell const &cell) const {
        // In a grid with no definitions both 0 and 1 resolve to the same
        // implicit column. Preserve that relationship when mirroring the row.
        if (filterRow)
            return cell.column;
        if (implicitStar && PageIconTitle())
            return int32_t(shifted);
        return cell.column + int(shifted && (!floatingHost || cell.element == grip));
    }
    bool PageIconCells() {
        auto children = row.Children();
        if (children.Size() != 2 || !children.GetAt(0).try_as<c::Image>() || !children.GetAt(1).try_as<c::TextBlock>())
            return false;
        for (auto const &child : children) {
            auto element = child.as<x::FrameworkElement>();
            auto local = element.ReadLocalValue(c::Grid::ColumnProperty());
            auto col = c::Grid::GetColumn(element);
            if (col < 0 || col > 1 || (!cells.empty() && col != cells.front().column) || !Plain(local) ||
                element.GetBindingExpression(c::Grid::ColumnProperty()) || c::Grid::GetColumnSpan(element) != 1 ||
                c::Grid::GetRow(element) || c::Grid::GetRowSpan(element) != 1)
                return false;
            cells.push_back({element, col, 1, local});
        }
        return true;
    }
    // Keep the strip's private columns intact, even if its template centers
    // the entire strip. Only the first row shares space with the lights.
    bool TabCells() {
        auto children = row.Children();
        // A close prompt can leave a dormant ContentDialog in the body
        // after cancellation. It never owns a cell in the header.
        const auto required = uint32_t(tabRows.size() + 1);
        if (children.Size() < required)
            return false;
        for (auto i = required; i < children.Size(); ++i) {
            auto extra = children.GetAt(i);
            if (extra == group)
                continue;
            auto dialog = extra.try_as<c::ContentDialog>();
            if (required != 3 || !dialog || c::Grid::GetRow(dialog) != 2)
                return false;
        }
        if (children.GetAt(0) != tabStrip || tabStrip.Visibility() != x::Visibility::Visible ||
            !tabStrip.IsHitTestVisible() || tabStrip.Opacity() <= 0 || c::Grid::GetRow(tabStrip) ||
            c::Grid::GetRowSpan(tabStrip) != 1 || c::Grid::GetColumn(tabStrip) != int(shifted) ||
            c::Grid::GetColumnSpan(tabStrip) != 1 || tabStrip.GetBindingExpression(c::Grid::ColumnProperty()))
            return false;
        if (tabRows.size() == 1) {
            auto grid = tabStrip.as<c::Grid>();
            if (grid.RowDefinitions().Size() || grid.ColumnDefinitions().Size() != 4)
                return false;
        }
        uint32_t number = 0;
        for (auto &body : tabRows) {
            auto const &e = body.element;
            ++number;
            if (children.GetAt(number) != e || c::Grid::GetRow(e) != int(number) || c::Grid::GetRowSpan(e) != 1 ||
                c::Grid::GetColumn(e) || c::Grid::GetColumnSpan(e) != (implicitStar ? 2 : 1) ||
                e.GetBindingExpression(c::Grid::ColumnSpanProperty()))
                return false;
            if (!implicitStar) {
                body.span = e.ReadLocalValue(c::Grid::ColumnSpanProperty());
                if (!Plain(body.span))
                    return false;
            }
        }
        if (!implicitStar) {
            auto column = tabStrip.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(column))
                return false;
            cells = {{tabStrip, 0, 1, column}};
        }
        return true;
    }
    // One desktop island can contain the entire search band. The leading
    // spacer and the label's collapsed alternate button belong to the host.
    bool FilterCells() {
        auto children = row.Children();
        if (children.Size() != 3 || !children.GetAt(0).try_as<c::TextBlock>() || !children.GetAt(1).try_as<c::Grid>() ||
            !children.GetAt(2).try_as<c::Control>())
            return false;
        auto alternate = children.GetAt(1).as<c::Grid>().Children();
        if (alternate.Size() != 1 || !alternate.GetAt(0).try_as<c::Button>())
            return false;
        std::vector<Cell> entries;
        for (unsigned i = 0; i < 3; ++i) {
            auto e = children.GetAt(i).as<x::FrameworkElement>();
            auto local = e.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(local) || (c::Grid::GetColumn(e) < 1 || c::Grid::GetColumn(e) > 2) ||
                c::Grid::GetColumnSpan(e) != 1 || c::Grid::GetRow(e) || c::Grid::GetRowSpan(e) != 1)
                return false;
            entries.push_back({e, c::Grid::GetColumn(e), 1, local});
        }
        cells = std::move(entries);
        return true;
    }
    // A frame, a business command and a single close button share the
    // entire island row. A host-supplied popup anchor follows the frame.
    bool BandCells() {
        auto children = row.Children();
        const unsigned count = bandTip ? 4u : 3u;
        uint32_t position{};
        if (children.Size() != count + unsigned(group && children.IndexOf(group, position)) ||
            !children.GetAt(0).try_as<c::Frame>() || !children.GetAt(1).try_as<c::Button>() ||
            children.GetAt(2) != bandClose || (bandTip && children.GetAt(3) != bandTip))
            return false;
        std::vector<Cell> initial;
        for (unsigned i = 0; i < count; ++i) {
            auto child = children.GetAt(i).as<x::FrameworkElement>();
            int column = i == 3 ? 0 : int(i);
            if (c::Grid::GetColumn(child) != column + int(shifted) || c::Grid::GetColumnSpan(child) != 1 ||
                c::Grid::GetRow(child) || c::Grid::GetRowSpan(child) != 1 ||
                child.GetBindingExpression(c::Grid::ColumnProperty()))
                return false;
            if (i < 3 && (!Untransformed(child) || child.Margin().Left < 0 || child.Margin().Right < 0))
                return false;
            if (cells.empty()) {
                auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
                if (!Plain(local))
                    return false;
                initial.push_back({child, column, 1, local});
            } else if (cells[i].element != child)
                return false;
        }
        if (cells.empty())
            cells = std::move(initial);
        return true;
    }
    bool PresenterCells() {
        if (bandClose)
            return BandCells();
        if (tabCaption)
            return TabCells();
        auto children = row.Children();
        uint32_t index{};
        if (!cells.empty()) {
            if (children.Size() != cells.size() + (children.IndexOf(group, index) ? 1u : 0u))
                return false;
            for (auto const &cell : cells) {
                if (!children.IndexOf(cell.element, index) ||
                    ((navigation || page || grip || frameInput) &&
                     cell.element.GetBindingExpression(c::Grid::ColumnProperty())) ||
                    (filterRow ? (c::Grid::GetColumn(cell.element) < 1 || c::Grid::GetColumn(cell.element) > 2)
                               : c::Grid::GetColumn(cell.element) != LayoutColumn(cell)) ||
                    c::Grid::GetColumnSpan(cell.element) != cell.span || c::Grid::GetRow(cell.element) != 0 ||
                    c::Grid::GetRowSpan(cell.element) != 1)
                    return false;
            }
        } else {
            if (filterRow) {
                if (!FilterCells())
                    return false;
            } else if (PageIconTitle()) {
                if (!PageIconCells())
                    return false;
            } else if (page || grip) {
                if (!SingleCloseCells())
                    return false;
            } else if (insetTitle) {
                if (!InsetCells())
                    return false;
            } else if (IconRow()) {
                if (!IconCells())
                    return false;
            } else if (navigation) {
                if (!NavigationCells())
                    return false;
            } else if (!ReadPresenterCells())
                return false;
        }
        if (page || grip) {
            for (uint32_t i = 0; i < cells.size(); ++i)
                if (children.GetAt(i) != cells[i].element)
                    return false;
            if (PageIconTitle()) {
                for (auto const &cell : cells) {
                    auto e = cell.element;
                    if (!Untransformed(e) || e.Visibility() != x::Visibility::Visible || e.Opacity() <= 0 ||
                        e.Margin().Left < 0 || e.Margin().Right < 0)
                        return false;
                }
                auto label = cells.back().element.as<c::TextBlock>();
                return !label.IsTextSelectionEnabled() && !label.Text().empty();
            }
            if (grip) {
                auto icon = cells.front().element;
                if (!FullWidth(grip) || grip.VerticalAlignment() != x::VerticalAlignment::Stretch ||
                    !grip.IsHitTestVisible() || grip.Visibility() != x::Visibility::Visible || grip.Height() == 0 ||
                    grip.MaxHeight() <= 0 || grip.Opacity() <= 0 || icon.Margin().Left < 0 || icon.Margin().Right < 0 ||
                    !Untransformed(icon))
                    return false;
                if (auto control = grip.try_as<c::Control>(); control && !control.IsEnabled())
                    return false;
            }
            if (floatingHost) {
                auto b = cells.back().element.as<c::Button>();
                auto top = gripContent.RowDefinitions().GetAt(0);
                auto h = b.Height() + b.Margin().Top + b.Margin().Bottom;
                return b.HorizontalAlignment() == x::HorizontalAlignment::Right && b.IsHitTestVisible() &&
                       b.Opacity() > 0 && Untransformed(b) && b.Height() > 0 && b.MinHeight() <= b.Height() &&
                       b.MaxHeight() >= b.Height() && b.Margin().Top >= 0 && b.Margin().Bottom >= 0 &&
                       top.Height().Value >= h && top.MaxHeight() >= h && row.MaxHeight() >= h &&
                       (std::isnan(row.Height()) || row.Height() >= h);
            }
            auto text = cells[grip ? 1 : 0].element.as<c::TextBlock>();
            auto close = cells.back().element.as<c::Button>();
            return text.Visibility() == x::Visibility::Visible && !text.IsTextSelectionEnabled() &&
                   !text.Text().empty() && text.Opacity() > 0 && Untransformed(text) && text.Margin().Left >= 0 &&
                   text.Margin().Right >= 0 && close.HorizontalAlignment() == x::HorizontalAlignment::Right &&
                   close.IsHitTestVisible() && close.Opacity() > 0 && Untransformed(close) && close.Height() != 0 &&
                   close.MaxHeight() > 0;
        }
        if (filterRow)
            return true;
        if (insetTitle)
            return InsetContent();
        if (IconRow())
            return IconContent();
        if (navigation)
            return start && start.Orientation() == c::Orientation::Horizontal;
        return end.Orientation() == c::Orientation::Horizontal && end.IsHitTestVisible() &&
               end.Visibility() == x::Visibility::Visible && (items.empty() || end.Children().Size() == items.size());
    }
    // Check stacking again on refresh: templates may reorder existing cells
    // or change the z-order without rebuilding the Grid.
    bool CompactLayers() const {
        auto children = row.Children();
        c::ContentPresenter presenter{nullptr};
        c::Border drag{nullptr};
        for (auto const &cell : cells) {
            auto e = cell.element;
            if (!Untransformed(e) || e.Margin().Left < 0 || e.Margin().Right < 0)
                return false;
            if (auto border = e.try_as<c::Border>()) {
                if (border.Child())
                    return false;
                if (cell.span == 2) {
                    if (border.VerticalAlignment() != x::VerticalAlignment::Bottom || border.IsHitTestVisible())
                        return false;
                } else
                    drag = border;
            } else if (auto p = e.try_as<c::ContentPresenter>())
                presenter = p;
        }
        if (!presenter)
            return false;
        if (!drag)
            return true;
        const auto z = c::Canvas::GetZIndex(drag), front = c::Canvas::GetZIndex(presenter);
        uint32_t a{}, b{};
        return z < front || (z == front && children.IndexOf(drag, a) && children.IndexOf(presenter, b) && a < b);
    }
    bool ReadPresenterCells() {
        auto children = row.Children();
        bool presenter{}, drag{}, rule{};
        for (auto const &element : children) {
            auto child = element.as<x::FrameworkElement>();
            auto col = c::Grid::GetColumn(child);
            auto span = c::Grid::GetColumnSpan(child);
            auto local = child.ReadLocalValue(c::Grid::ColumnProperty());
            if (!Plain(local) || c::Grid::GetRow(child) || c::Grid::GetRowSpan(child) != 1 ||
                (frameInput && child.GetBindingExpression(c::Grid::ColumnProperty())))
                return false;
            const auto stretch = compactFrame ? 0 : 1;
            if (!presenter && !col && span == 1 && child.try_as<c::ContentPresenter>())
                presenter = true;
            else if (!drag && col == stretch && span == 1 && child.try_as<c::Border>()) {
                drag = true;
            } else if (!rule && col == stretch && span == 2 && child.try_as<c::Border>() &&
                       child.VerticalAlignment() == x::VerticalAlignment::Bottom && !child.as<c::Border>().Child())
                rule = true;
            else if (!end && col == stretch + 1 && span == 1 && child.try_as<c::StackPanel>())
                end = child.as<c::StackPanel>();
            else
                return false;
            cells.push_back({child, col, span, local});
        }
        return presenter && (drag || compactFrame) && end;
    }
    // A title spanning a split body still starts at the physical edge.
    // Fixed and Auto columns alone may leave unused space on either side.
    static bool SpansRoot(c::Grid const &root, x::FrameworkElement const &title) {
        auto columns = root.ColumnDefinitions();
        if (c::Grid::GetColumn(title) || c::Grid::GetColumnSpan(title) < int(columns.Size()))
            return false;
        if (!columns.Size())
            return true;
        for (auto const &column : columns) {
            auto width = column.Width();
            if (width.GridUnitType == x::GridUnitType::Star && width.Value > 0 && std::isinf(column.MaxWidth()))
                return true;
        }
        return false;
    }
    bool FitsAboveBody(c::Viewbox const &body) const {
        if (!body || c::Grid::GetRow(body) || !Untransformed(body))
            return false;
        // Use only the original layout's reserved space. Never resize the
        // title or move the body. An unmeasured auto row is not a safe fit.
        auto height = row.Height();
        if (std::isnan(height))
            height = row.ActualHeight();
        auto available = body.Margin().Top;
        return std::isfinite(height) && height > 0 && row.MinHeight() <= height && height <= available &&
               measuredLightHeight <= available;
    }
    // This contract is deliberately narrow. Do not descend through
    // arbitrary panels or infer a window action from either footer button.
    bool FormPath(c::Grid const &outer) const {
        if (!outer || !wrapper || !wrapper.IsEnabled() || wrapper.Padding().Top || wrapper.BorderThickness().Top ||
            !FullWidth(outer) || !FullWidth(form) || !Unpadded(outer.Padding()) || !Unpadded(outer.BorderThickness()) ||
            outer.Padding().Top || outer.BorderThickness().Top || row.RowDefinitions().Size() ||
            outer.Children().Size() != 2 || form.Children().Size() != 2 || outer.Children().GetAt(0) != form ||
            form.Children().GetAt(0) != row || !outer.Children().GetAt(1).try_as<c::Border>() ||
            !form.Children().GetAt(1).try_as<c::ScrollViewer>())
            return false;
        for (auto const &element : std::array<x::FrameworkElement, 4>{wrapper, outer, form, row}) {
            if (element.Margin().Top || element.Opacity() <= 0 || !element.IsHitTestVisible() ||
                element.Visibility() != x::Visibility::Visible)
                return false;
            // A vertically centered or height-limited form can be a panel
            // in the body, even when its horizontal alignment is Stretch.
            if (element != row && (element.VerticalAlignment() != x::VerticalAlignment::Stretch ||
                                   !std::isnan(element.Height()) || !std::isinf(element.MaxHeight())))
                return false;
        }
        for (auto const &grid : {outer, form}) {
            if (grid.ColumnDefinitions().Size() || grid.RowDefinitions().Size() != 2 || grid.RowSpacing() < 0)
                return false;
            const auto body = grid == outer ? 0u : 1u;
            const auto stretch = grid.RowDefinitions().GetAt(body).Height();
            if (stretch.GridUnitType != x::GridUnitType::Star || stretch.Value <= 0 ||
                grid.RowDefinitions().GetAt(1 - body).Height().GridUnitType != x::GridUnitType::Auto)
                return false;
            for (uint32_t i = 0; i < 2; ++i) {
                auto child = grid.Children().GetAt(i).as<x::FrameworkElement>();
                if (c::Grid::GetRow(child) != int(i) || c::Grid::GetRowSpan(child) != 1 || c::Grid::GetColumn(child) ||
                    c::Grid::GetColumnSpan(child) != 1 || (i && (child.Margin().Top < 0 || !Untransformed(child))))
                    return false;
            }
        }
        return true;
    }
    // Only a full-width, independently hosted surface qualifies. A floating
    // panel within a larger view, or an active sibling tip, keeps its controls.
    bool FloatingPath() const {
        if (source.Content() != floatingHost || floatingHost.Content() != gripOuter || !FullWidth(floatingHost, true) ||
            !floatingHost.IsEnabled() || floatingHost.Visibility() != x::Visibility::Visible ||
            !floatingHost.IsHitTestVisible() || floatingHost.Opacity() <= 0 || !Unpadded(floatingHost.Padding()) ||
            !Unpadded(floatingHost.BorderThickness()) || floatingHost.Margin().Top || floatingHost.Padding().Top ||
            floatingHost.BorderThickness().Top ||
            floatingHost.HorizontalContentAlignment() != x::HorizontalAlignment::Stretch ||
            floatingHost.VerticalContentAlignment() != x::VerticalAlignment::Stretch)
            return false;
        auto outer = gripOuter.Children();
        auto panel = gripPanel.Children();
        auto content = gripContent.Children();
        auto rows = gripContent.RowDefinitions();
        if (outer.Size() != 2 || outer.GetAt(0).Visibility() != x::Visibility::Collapsed ||
            outer.GetAt(1) != gripPanel || panel.Size() != 1 || panel.GetAt(0) != gripContent || content.Size() != 3 ||
            content.GetAt(1) != row || rows.Size() != 2 ||
            rows.GetAt(0).Height().GridUnitType != x::GridUnitType::Pixel ||
            rows.GetAt(1).Height().GridUnitType != x::GridUnitType::Star || rows.GetAt(1).Height().Value <= 0 ||
            gripContent.RowSpacing() < 0 || row.ColumnSpacing() || !FullWidth(gripOuter) || !gripContent.XamlRoot() ||
            gripContent.Width() != gripContent.XamlRoot().Size().Width ||
            !(gripContent.Height() > rows.GetAt(0).Height().Value) ||
            gripContent.Height() != gripContent.XamlRoot().Size().Height || !std::isnan(gripPanel.Height()) ||
            !std::isnan(gripOuter.Height()) || floatingHost.VerticalAlignment() != x::VerticalAlignment::Stretch ||
            (!std::isnan(floatingHost.Height()) && floatingHost.Height() != gripContent.Height()) ||
            floatingHost.MaxHeight() < gripContent.Height() || floatingHost.Margin().Bottom ||
            floatingHost.Padding().Bottom || floatingHost.BorderThickness().Bottom)
            return false;
        auto bg = content.GetAt(0).try_as<c::Border>();
        auto body = content.GetAt(2).try_as<x::FrameworkElement>();
        if (!bg || bg.Child() || c::Grid::GetRow(bg) || c::Grid::GetRowSpan(bg) != 2 ||
            c::Canvas::GetZIndex(bg) > c::Canvas::GetZIndex(row) || !body || c::Grid::GetRow(body) != 1 ||
            body.Margin().Top < 0 || !Untransformed(body))
            return false;
        for (auto const &grid : {gripOuter, gripPanel, gripContent, row}) {
            if (!Untransformed(grid) || grid.Clip() || !Unpadded(grid.Margin()) || grid.Margin().Top ||
                !Unpadded(grid.Padding()) || grid.Padding().Top || !Unpadded(grid.BorderThickness()) ||
                grid.BorderThickness().Top || !grid.IsHitTestVisible() || grid.Opacity() <= 0 ||
                grid.Visibility() != x::Visibility::Visible || !std::isinf(grid.MaxWidth()) || grid.Height() == 0 ||
                grid.Margin().Bottom || grid.Padding().Bottom || grid.BorderThickness().Bottom ||
                (grid != row && (grid.ColumnDefinitions().Size() || grid.MaxHeight() < gripContent.Height())) ||
                (grid != gripContent && grid.RowDefinitions().Size()))
                return false;
            if (grid == gripPanel || grid == gripContent) {
                if (grid.HorizontalAlignment() != x::HorizontalAlignment::Left ||
                    grid.VerticalAlignment() != x::VerticalAlignment::Top ||
                    (grid == gripPanel && !std::isnan(grid.Width())))
                    return false;
            } else if (grid.VerticalAlignment() != x::VerticalAlignment::Stretch)
                return false;
        }
        return true;
    }
    bool GripperPath() const {
        if (floatingHost)
            return FloatingPath();
        auto outer = gripOuter.Children();
        auto panel = gripPanel.Children();
        if (source.Content() != gripOuter || outer.Size() != 1 || outer.GetAt(0) != gripPanel || panel.Size() != 2 ||
            panel.GetAt(1) != gripContent)
            return false;
        auto background = panel.GetAt(0).try_as<c::Border>();
        if (!background || background.Child() || c::Canvas::GetZIndex(background) > c::Canvas::GetZIndex(gripContent))
            return false;
        for (auto const &grid : {gripOuter, gripPanel, gripContent, row}) {
            if (!FullWidth(grid, grid == gripOuter) || !grid.IsHitTestVisible() ||
                grid.Visibility() != x::Visibility::Visible || grid.Opacity() <= 0 || grid.Height() == 0 ||
                grid.MaxHeight() <= 0 || grid.Margin().Top || grid.Padding().Top || grid.BorderThickness().Top ||
                !Unpadded(grid.Padding()) || !Unpadded(grid.BorderThickness()) ||
                (grid.VerticalAlignment() != x::VerticalAlignment::Stretch &&
                 grid.VerticalAlignment() != x::VerticalAlignment::Top) ||
                (grid != row && grid.ColumnDefinitions().Size()) ||
                (grid != gripContent && grid.RowDefinitions().Size()))
                return false;
        }
        auto rows = gripContent.RowDefinitions();
        if (rows.Size() != 2 || rows.GetAt(0).Height().GridUnitType != x::GridUnitType::Auto ||
            rows.GetAt(0).MaxHeight() <= 0 || rows.GetAt(1).Height().GridUnitType != x::GridUnitType::Star ||
            rows.GetAt(1).Height().Value <= 0 || gripContent.RowSpacing() < 0 || row.ColumnSpacing() ||
            gripContent.Children().Size() < 2 || gripContent.Children().GetAt(0) != row)
            return false;
        for (auto const &child : gripContent.Children()) {
            if (child == row)
                continue;
            auto body = child.try_as<x::FrameworkElement>();
            if (!body || c::Grid::GetRow(body) != 1 || body.Margin().Top < 0 || !Untransformed(body))
                return false;
        }
        return true;
    }
    bool Identify() {
        if (grip && !GripperPath())
            return false;
        c::StackPanel first{nullptr}, last{nullptr};
        auto root = Root();
        if (form) {
            if (!FormPath(root))
                return false;
            root = form;
        }
        uint32_t index{};
        auto columns = row.ColumnDefinitions();
        bool mounted = edgeColumn && columns.IndexOf(edgeColumn, index);
        if (mounted &&
            (index != (shifted ? 0u : ColumnCount()) || edgeColumn.Width().GridUnitType != x::GridUnitType::Auto))
            return false;
        if (!mounted && shifted)
            return false;
        if (bandClose) {
            if (!root || columns.Size() != 3u + unsigned(mounted) || row.RowDefinitions().Size() ||
                !BandSpacing() || !FullWidth(wrapper, true) || !FullWidth(row) || !Unpadded(wrapper.Padding()) ||
                !Unpadded(wrapper.BorderThickness()) || !Unpadded(row.BorderThickness()) ||
                !wrapper.IsEnabled() || !wrapper.IsHitTestVisible() || !row.IsHitTestVisible() ||
                wrapper.Visibility() != x::Visibility::Visible || row.Visibility() != x::Visibility::Visible ||
                wrapper.Opacity() <= 0 || row.Opacity() <= 0 || !bandClose.IsHitTestVisible() ||
                bandClose.Opacity() <= 0 || bandClose.Height() == 0 || bandClose.MaxHeight() <= 0)
                return false;
            for (unsigned i = 0; i < 3; ++i) {
                auto column = columns.GetAt(i + unsigned(shifted));
                if (column.Width().GridUnitType != (i ? x::GridUnitType::Auto : x::GridUnitType::Star) ||
                    (!i && column.Width().Value <= 0) || !std::isinf(column.MaxWidth()))
                    return false;
            }
            return BandCells();
        }
        if (filterRow) {
            if (root != row || !wrapper || !wrapper.IsEnabled() || !FullWidth(row) || !row.IsHitTestVisible() ||
                row.Visibility() != x::Visibility::Visible || row.Opacity() <= 0 || row.RowDefinitions().Size() ||
                columns.Size() != 3u + unsigned(mounted && !shifted))
                return false;
            // The wide and compact layouts swap Auto/Star and move the
            // search proxy. Keep their indices stable throughout the change.
            using Unit = x::GridUnitType;
            const auto content = [](Unit u) { return u == Unit::Auto || u == Unit::Star; };
            return (shifted || columns.GetAt(0).Width().GridUnitType == Unit::Pixel) &&
                   content(columns.GetAt(1).Width().GridUnitType) && content(columns.GetAt(2).Width().GridUnitType) &&
                   PresenterCells();
        }
        if (tabCaption) {
            if (row.XamlRoot() != navigationRoot || navigationRoot.Content() != tabPath.front() ||
                columns.Size() != (mounted ? 2u : 0u) || row.RowDefinitions().Size() != tabRows.size() + 1 ||
                (mounted && columns.GetAt(unsigned(shifted)) != implicitStar))
                return false;
            auto top = row.RowDefinitions().GetAt(0);
            if (top.MaxHeight() <= 0 || (top.Height().GridUnitType != x::GridUnitType::Auto && top.Height().Value <= 0))
                return false;
            x::FrameworkElement child = tabStrip;
            for (auto it = tabPath.rbegin(); it != tabPath.rend(); ++it) {
                auto grid = it->try_as<c::Grid>();
                // Before first measure a Grid already owns its children but
                // VisualTreeHelper may not report their visual parent yet.
                if (grid ? !grid.Children().IndexOf(child, index) : x::Media::VisualTreeHelper::GetParent(child) != *it)
                    return false;
                if (it->Visibility() != x::Visibility::Visible || !it->IsHitTestVisible() || it->Opacity() <= 0 ||
                    c::Grid::GetRow(*it) || c::Grid::GetColumn(*it))
                    return false;
                // The desktop host sizes the island root independently of
                // XamlRoot. Their widths update in separate resize events.
                if (*it == tabPath.front()) {
                    if (it->HorizontalAlignment() != x::HorizontalAlignment::Stretch || !Unpadded(it->Margin()) ||
                        !Untransformed(*it) || it->Clip() || !std::isinf(it->MaxWidth()))
                        return false;
                } else if (!FullWidth(*it))
                    return false;
                if (grid && (!Unpadded(grid.Padding()) || !Unpadded(grid.BorderThickness())))
                    return false;
                child = *it;
            }
            return TabCells();
        }
        auto title = TitleElement();
        if (!root || (!floatingHost && !FullWidth(root, !!events.reserve)) || !FullWidth(row) ||
            !SpansRoot(root, title) || !Unpadded(root.BorderThickness()) || !Unpadded(row.BorderThickness()) ||
            !Unpadded(root.Padding()) || !Unpadded(row.Padding()) || !root.Children().IndexOf(title, index) ||
            c::Grid::GetRow(title) != 0 || c::Grid::GetRowSpan(title) != 1 || row.RowDefinitions().Size() > 1 ||
            columns.Size() != (ImplicitRow() && !mounted ? 0u : ColumnCount() + unsigned(mounted)) ||
            row.Visibility() != x::Visibility::Visible || !row.IsHitTestVisible())
            return false;
        // Grid clamps out-of-range rows to its last row. With no explicit
        // body row, even a sibling declaring Row=1 covers the title.
        const bool hasBodyRow = root.RowDefinitions().Size() > 1;
        if (modalFrame) {
            // Only the host's dedicated layer above this title can keep the
            // native handoff. A body moved into row zero is still a conflict.
            uint32_t layer{};
            if (root.RowDefinitions().Size() != 2 || !root.Children().IndexOf(modalFrame, layer) || layer <= index ||
                c::Canvas::GetZIndex(modalFrame) < c::Canvas::GetZIndex(title) || c::Grid::GetRow(modalFrame) ||
                c::Grid::GetRowSpan(modalFrame) != 2 || !SpansRoot(root, modalFrame) || !FullWidth(modalFrame))
                return false;
        }
        for (auto const &sibling : root.Children()) {
            if (sibling == title || sibling == pageDialog || sibling == modalFrame || sibling == navigationPane ||
                (floatingHost && sibling == root.Children().GetAt(0)))
                continue;
            auto element = sibling.try_as<x::FrameworkElement>();
            if (navigation && element && element.Visibility() == x::Visibility::Collapsed)
                continue;
            if (insetTitle && !group && element && !c::Grid::GetRow(element) && c::Grid::GetRowSpan(element) == 2) {
                if (auto pane = element.try_as<c::Grid>(); pane && ReadNavigationPane(pane))
                    continue;
            }
            if (iconDrag && element && FitsAboveBody(element.try_as<c::Viewbox>()))
                continue;
            if (!hasBodyRow || !element || c::Grid::GetRow(element) == 0)
                return false;
        }
        if (insetTitle) {
            if (!hasBodyRow || !CurrentNavigationPane(root) ||
                root.RowDefinitions().GetAt(0).Height().GridUnitType != x::GridUnitType::Auto || !InsetHost() ||
                row.Padding().Top || row.BorderThickness().Top || row.RowDefinitions().Size() || row.ColumnSpacing() ||
                (wrapper && !wrapper.IsEnabled()))
                return false;
            for (auto const &element : std::array<x::FrameworkElement, 4>{wrapper, root, title, row}) {
                if (element && (element.Margin().Top || element.Opacity() <= 0 || !element.IsHitTestVisible() ||
                                element.Visibility() != x::Visibility::Visible))
                    return false;
            }
            return PresenterCells();
        }
        if (ImplicitRow()) {
            if (page) {
                auto rows = root.RowDefinitions();
                const auto body = PageIconTitle() ? 1u : 2u;
                if (rows.Size() != body + 1 || root.ColumnDefinitions().Size() || row.RowDefinitions().Size())
                    return false;
                auto top = rows.GetAt(0).Height();
                if (top.GridUnitType != x::GridUnitType::Auto &&
                    !(PageIconTitle() && top.GridUnitType == x::GridUnitType::Pixel && top.Value > 0))
                    return false;
                if (rows.GetAt(0).MaxHeight() <= 0 ||
                    (!PageIconTitle() && rows.GetAt(1).Height().GridUnitType != x::GridUnitType::Auto) ||
                    rows.GetAt(body).Height().GridUnitType != x::GridUnitType::Star ||
                    rows.GetAt(body).Height().Value <= 0 || root.RowSpacing() < 0 || root.Opacity() <= 0 ||
                    row.Opacity() <= 0 || row.Height() == 0 || row.MaxHeight() <= 0 ||
                    row.VerticalAlignment() != x::VerticalAlignment::Stretch || row.ColumnSpacing())
                    return false;
            } else if (!floatingHost && row.VerticalAlignment() != x::VerticalAlignment::Top)
                return false;
            if (row.Margin().Top || row.Padding().Top || row.BorderThickness().Top || row.ColumnSpacing() < 0 ||
                root.Margin().Top || root.Padding().Top || root.BorderThickness().Top || !root.IsHitTestVisible() ||
                root.Visibility() != x::Visibility::Visible)
                return false;
            if (mounted && (columns.GetAt(unsigned(shifted)) != implicitStar ||
                            implicitStar.Width().GridUnitType != x::GridUnitType::Star ||
                            implicitStar.Width().Value <= 0 || !std::isinf(implicitStar.MaxWidth())))
                return false;
            return PresenterCells();
        }
        if (navigation) {
            const auto offset = unsigned(shifted);
            auto leading = columns.GetAt(offset);
            auto stretch = columns.GetAt(offset + 1);
            return leading.Width().GridUnitType == x::GridUnitType::Auto && std::isinf(leading.MaxWidth()) &&
                   stretch.Width().GridUnitType == x::GridUnitType::Star && stretch.Width().Value > 0 &&
                   std::isinf(stretch.MaxWidth()) &&
                   columns.GetAt(offset + 2).Width().GridUnitType == x::GridUnitType::Pixel &&
                   columns.GetAt(offset + 3).Width().GridUnitType == x::GridUnitType::Pixel && PresenterCells();
        }
        if (compactFrame) {
            const auto stretch = columns.GetAt(unsigned(shifted));
            const auto commands = columns.GetAt(unsigned(shifted) + 1);
            return stretch.Width().GridUnitType == x::GridUnitType::Star && stretch.Width().Value > 0 &&
                   std::isinf(stretch.MaxWidth()) && commands.Width().GridUnitType == x::GridUnitType::Auto &&
                   std::isinf(commands.MaxWidth()) && row.ColumnSpacing() == 0 && PresenterCells() && CompactLayers();
        }
        for (int i : {0, 2}) {
            auto column = columns.GetAt(i + int(shifted));
            if (column.Width().GridUnitType != x::GridUnitType::Auto || !std::isinf(column.MaxWidth()))
                return false;
        }
        auto middle = columns.GetAt(1 + int(shifted));
        auto width = middle.Width();
        if (width.GridUnitType != x::GridUnitType::Star || !(width.Value > 0) || !std::isinf(middle.MaxWidth()))
            return false;
        if (events.reserve)
            return PresenterCells();
        for (auto const &element : row.Children()) {
            auto child = element.as<x::FrameworkElement>();
            if (c::Grid::GetColumnSpan(child) != 1 || c::Grid::GetRow(child) != 0 || c::Grid::GetRowSpan(child) != 1)
                return false;
            auto col = c::Grid::GetColumn(child);
            if (col == 1)
                continue;
            if (col != 0 && col != 2)
                return false;
            auto &slot = col == 0 ? first : last;
            if (slot)
                return false;
            slot = child.try_as<c::StackPanel>();
            if (!Edge(slot))
                return false;
        }
        if (!first || !last)
            return false;
        if (start)
            return start == first && end == last;
        start = first;
        end = last;
        return true;
    }
    static bool Plain(Value const &local) {
        return local == x::DependencyProperty::UnsetValue() ||
               local.try_as<winrt::Windows::Foundation::IPropertyValue>() != nullptr;
    }
    static void Restore(x::DependencyObject const &object, x::DependencyProperty const &property, Value const &saved) {
        if (saved == x::DependencyProperty::UnsetValue())
            object.ClearValue(property);
        else
            object.SetValue(property, saved);
    }
    void Observe(x::DependencyObject const &object, x::DependencyProperty const &property,
                 size_t commandSlot = SIZE_MAX) {
        auto token = object.RegisterPropertyChangedCallback(
            property, [weak = weak_from_this(), epoch = generation, commandSlot](auto const &, auto const &) {
                if (auto self = weak.lock(); self && self->generation == epoch) {
                    if (commandSlot < self->items.size())
                        self->items[commandSlot].changed = true;
                    self->Update(false);
                }
            });
        try {
            watches.push_back({object, property, token});
        } catch (...) {
            object.UnregisterPropertyChangedCallback(property, token);
            throw;
        }
    }
    void ResetColumn() {
        if (!edgeColumn)
            return;
        auto columns = row.ColumnDefinitions();
        uint32_t index{};
        if (shifted || (implicitStar && PageIconTitle())) {
            for (auto const &cell : cells) {
                // A host change to a different column takes precedence.
                auto placed = LayoutColumn(cell);
                if (placed != cell.column && !cell.element.GetBindingExpression(c::Grid::ColumnProperty()) &&
                    c::Grid::GetColumn(cell.element) == placed)
                    Restore(cell.element, c::Grid::ColumnProperty(), cell.local);
            }
            shifted = false;
        }
        if (implicitStar)
            for (auto const &body : tabRows)
                if (!body.element.GetBindingExpression(c::Grid::ColumnSpanProperty()) &&
                    c::Grid::GetColumnSpan(body.element) == 2)
                    Restore(body.element, c::Grid::ColumnSpanProperty(), body.span);
        if (columns.IndexOf(edgeColumn, index)) {
            if (filterSpacer && index == 0)
                columns.SetAt(index, filterSpacer);
            else
                columns.RemoveAt(index);
        }
        filterSpacer = nullptr;
        if (implicitStar && columns.IndexOf(implicitStar, index))
            columns.RemoveAt(index);
        implicitStar = nullptr;
    }
    bool PlaceColumn() {
        uint32_t index{};
        auto columns = row.ColumnDefinitions();
        bool prepend = row.FlowDirection() == x::FlowDirection::LeftToRight;
        if (!columns.IndexOf(edgeColumn, index) || prepend != shifted) {
            ResetColumn();
            if (ImplicitRow()) {
                implicitStar = c::ColumnDefinition();
                columns.Append(implicitStar);
            }
            if (prepend && filterRow) {
                // Replace only the empty leading spacer, preserving the
                // original definition (including any bindings) on detach.
                filterSpacer = columns.GetAt(0);
                columns.SetAt(0, edgeColumn);
            } else
                columns.InsertAt(prepend ? 0 : ColumnCount(), edgeColumn);
            shifted = prepend;
            for (auto const &body : tabRows)
                c::Grid::SetColumnSpan(body.element, 2);
            for (auto const &cell : cells) {
                auto placed = LayoutColumn(cell);
                if (placed != cell.column)
                    c::Grid::SetColumn(cell.element, placed);
            }
        }
        const int slot = prepend ? 0 : int(ColumnCount());
        if (c::Grid::GetColumn(group) != slot)
            c::Grid::SetColumn(group, slot);
        auto children = row.Children();
        if (!children.IndexOf(group, index))
            children.Append(group);
        return children.IndexOf(group, index) && columns.IndexOf(edgeColumn, index) && index == unsigned(slot) &&
               group.Visibility() == x::Visibility::Visible && group.Children().Size() == GroupSize() &&
               PresenterCells();
    }
    void RemoveGroup() {
        if (edgeColumn) {
            uint32_t index{};
            if (row.Children().IndexOf(group, index))
                row.Children().RemoveAt(index);
            ResetColumn();
            return;
        }
        uint32_t index{};
        if (owner && owner.Children().IndexOf(group, index))
            owner.Children().RemoveAt(index);
        owner = nullptr;
    }
    bool Place() {
        if (edgeColumn)
            return PlaceColumn();
        auto panel = row.FlowDirection() == x::FlowDirection::LeftToRight ? start : end;
        if (!Edge(panel))
            return false;
        auto children = panel.Children();
        // StackPanel lays out its first item at logical start. The light
        // order itself stays LTR even when the rest of the row is mirrored.
        bool append = panel.FlowDirection() == x::FlowDirection::RightToLeft;
        uint32_t index{};
        if (owner != panel || !children.IndexOf(group, index) || index != (append ? children.Size() - 1 : 0)) {
            RemoveGroup();
            owner = panel;
            if (append)
                children.Append(group);
            else
                children.InsertAt(0, group);
        }
        return children.IndexOf(group, index) && index == (append ? children.Size() - 1 : 0) &&
               group.Children().Size() == items.size() && group.Visibility() == x::Visibility::Visible;
    }
    void Revert(bool releaseRouting = true) noexcept {
        if (suppressed && !navigation)
            for (auto const &item : items) {
                try {
                    Restore(item.original, c::Control::IsEnabledProperty(), item.enabled);
                } catch (...) {
                }
                try {
                    Restore(item.original, x::UIElement::VisibilityProperty(), item.visibility);
                } catch (...) {
                }
            }
        // A temporary withdrawal can end during Click, before ButtonBase
        // looks up its command. Retire the buttons, keeping the strip and
        // layout observers. Recreate them only when the title becomes valid.
        if (suppressed && releaseRouting)
            for (auto &item : items) {
                item.changed = true;
                try {
                    item.light.IsHitTestVisible(false);
                    item.light.IsEnabled(false);
                    item.light.ReleasePointerCaptures();
                } catch (...) {
                }
            }
        // A retained automation peer must not invoke the old host command.
        if (!navigation && !events.invoke)
            for (auto &item : items) {
                item.forward = nullptr;
                item.target = nullptr;
                try {
                    item.light.Command(nullptr);
                    item.light.CommandParameter(nullptr);
                } catch (...) {
                }
            }
        suppressed = false;
        try {
            ReleaseBackSlot();
        } catch (...) {
        }
        try {
            RemoveGroup();
        } catch (...) {
        }
        if (releaseRouting)
            ReleaseRouting();
    }
    void ReleaseRouting() noexcept {
        if (reserved) {
            reserved = false;
            try {
                auto release = events.reserve;
                release(false);
            } catch (...) {
            }
        }
    }
    bool WaitingForShow() const {
        return navigation && navigation->waitingForShow && navigation->waitingForShow();
    }
    // A frame can surrender its native buttons while the XAML originals
    // retain their own ICommand. Reservation and dispatch are independent.
    bool FrameCommands() const {
        return (frameInput || bandClose) && !navigation && !events.invoke;
    }
    bool OriginalAvailable(c::Button const &button) const {
        if (button.Visibility() != x::Visibility::Visible)
            return false;
        if (button.IsEnabled())
            return true;
        if (FrameCommands()) {
            auto target = button.Command();
            return target &&
                   button.ReadLocalValue(c::Control::IsEnabledProperty()) == x::DependencyProperty::UnsetValue() &&
                   !target.CanExecute(button.CommandParameter());
        }
        // Only a frame with a per-command permission callback may own an
        // explicitly disabled slot. Never rewrite a binding or infer a role
        // from the disabled state of an ancestor.
        return frameInput && events.enabled &&
               !winrt::unbox_value_or<bool>(button.ReadLocalValue(c::Control::IsEnabledProperty()), true);
    }
    bool Ready() {
        if (WaitingForShow())
            return false;
        if (frameSuppressed && reserved) {
            auto verify = frameSuppressed;
            auto epoch = generation;
            if (!verify() || !reserved || generation != epoch)
                return false;
        }
        if (!Identify())
            return false;
        if (navigation) {
            if (!reserved)
                return true;
            auto epoch = generation;
            auto verify = navigation->originalsSuppressed;
            return verify() && navigation && epoch == generation && reserved;
        }
        for (auto &item : items) {
            auto const &b = item.original;
            if (!ContainsButton(b) || bool(b.Command()) == bool(events.invoke))
                return false;
            if (!suppressed) {
                if (!OriginalAvailable(b))
                    return false;
                item.enabled = b.ReadLocalValue(c::Control::IsEnabledProperty());
                item.visibility = b.ReadLocalValue(x::UIElement::VisibilityProperty());
                if (!Plain(item.enabled) || !Plain(item.visibility))
                    return false;
            }
        }
        return true;
    }
    // Collection edits need not raise a property notification. Recheck
    // the presenter after the host callback and when a light is activated.
    bool CurrentPresenter() noexcept {
        try {
            if (!events.reserve || !reserved || !row || !edgeColumn || !group || !Ready() || !Untransformed(group))
                return false;
            const bool leftToRight = row.FlowDirection() == x::FlowDirection::LeftToRight;
            uint32_t index{};
            if (shifted != leftToRight || !row.ColumnDefinitions().IndexOf(edgeColumn, index) ||
                index != (leftToRight ? 0u : ColumnCount()) || c::Grid::GetColumn(group) != int(index) ||
                !row.Children().IndexOf(group, index) || group.Visibility() != x::Visibility::Visible ||
                !group.IsHitTestVisible() || group.FlowDirection() != x::FlowDirection::LeftToRight ||
                group.Orientation() != c::Orientation::Horizontal)
                return false;
            auto children = group.Children();
            auto trailing = TrailingElement();
            if (children.Size() != GroupSize() || (trailing && children.GetAt(uint32_t(items.size())) != trailing))
                return false;
            index = 0;
            for (auto const &item : items) {
                if (children.GetAt(index++) != item.light)
                    return false;
                if (navigation && (NavigationAction(item.role).state || ModalActive())) {
                    // Independently disabled window commands must not lock out
                    // the other lights. Each invocation rechecks its own state.
                    continue;
                }
                if ((!events.enabled && !FrameCommands() && !item.light.IsEnabled()) ||
                    item.light.Visibility() != x::Visibility::Visible)
                    return false;
                if (suppressed && !navigation &&
                    (item.original.IsEnabled() || item.original.Visibility() != x::Visibility::Collapsed))
                    return false;
            }
            return true;
        } catch (...) {
            return false;
        }
    }
    bool CurrentCommand(size_t slot, Action const &forward, Action const &target, Value const &parameter) noexcept {
        try {
            if (!suppressed || updating || !row || slot >= items.size() || !Ready() || !AcceptsInput() ||
                !Untransformed(group))
                return false;
            if (FrameCommands()) {
                if (!CurrentPresenter() || !suppressed || updating || slot >= items.size())
                    return false;
            } else {
                auto panel = row.FlowDirection() == x::FlowDirection::LeftToRight ? start : end;
                uint32_t index{};
                if (!panel || owner != panel || !panel.Children().IndexOf(group, index) ||
                    index !=
                        (panel.FlowDirection() == x::FlowDirection::RightToLeft ? panel.Children().Size() - 1 : 0) ||
                    !group.IsHitTestVisible() || group.Visibility() != x::Visibility::Visible ||
                    group.FlowDirection() != x::FlowDirection::LeftToRight ||
                    group.Orientation() != c::Orientation::Horizontal)
                    return false;
                auto children = group.Children();
                if (children.Size() != items.size())
                    return false;
                index = 0;
                for (auto const &item : items) {
                    if (children.GetAt(index++) != item.light || item.original.IsEnabled() ||
                        item.original.Visibility() != x::Visibility::Collapsed ||
                        item.light.Visibility() != x::Visibility::Visible)
                        return false;
                }
            }
            auto const &item = items[slot];
            return !item.changed && item.forward == forward && item.light.IsEnabled() &&
                   item.light.IsHitTestVisible() && item.light.Command() == forward &&
                   item.original.Command() == target && item.original.CommandParameter() == parameter &&
                   item.light.CommandParameter() == parameter;
        } catch (...) {
            return false;
        }
    }
    void ObserveLayout() {
        if (tabCaption) {
            for (auto const &body : tabRows) {
                Observe(body.element, c::Grid::ColumnProperty());
                Observe(body.element, c::Grid::ColumnSpanProperty());
                Observe(body.element, c::Grid::RowSpanProperty());
                Observe(body.element, c::Grid::RowProperty());
            }
            Observe(tabStrip, x::UIElement::OpacityProperty());
            Observe(tabStrip, x::UIElement::IsHitTestVisibleProperty());
        }
        for (auto const &element : tabPath) {
            Observe(element, x::UIElement::OpacityProperty());
            if (element == row)
                continue;
            Observe(element, x::FrameworkElement::HorizontalAlignmentProperty());
            Observe(element, x::FrameworkElement::MarginProperty());
            if (element != tabPath.front())
                Observe(element, x::FrameworkElement::WidthProperty());
            Observe(element, x::FrameworkElement::MaxWidthProperty());
            Observe(element, x::UIElement::RenderTransformProperty());
            Observe(element, x::UIElement::ClipProperty());
            if (auto grid = element.try_as<c::Grid>()) {
                Observe(grid, c::Grid::PaddingProperty());
                Observe(grid, c::Grid::BorderThicknessProperty());
            }
            Observe(element, x::UIElement::VisibilityProperty());
            Observe(element, x::UIElement::IsHitTestVisibleProperty());
            Observe(element, c::Grid::RowProperty());
            Observe(element, c::Grid::ColumnProperty());
        }
        if (modalFrame) {
            Observe(modalFrame, c::ContentControl::ContentProperty());
            Observe(modalFrame, c::Grid::RowSpanProperty());
            Observe(modalFrame, c::Grid::ColumnProperty());
            Observe(modalFrame, c::Grid::ColumnSpanProperty());
            Observe(modalFrame, c::Canvas::ZIndexProperty());
            Observe(row, c::Canvas::ZIndexProperty());
        }
        if (pageDialog) {
            // A dormant ContentDialog is Visible even before ShowAsync.
            // Keep the window frame in place while its modal layer owns input.
            auto modal = [weak = weak_from_this(), epoch = generation](bool active) {
                if (auto self = weak.lock(); self && self->generation == epoch) {
                    self->dialogActive = active;
                    self->Update(false);
                }
            };
            dialogOpened = pageDialog.Opened([modal](auto const &, auto const &) { modal(true); });
            dialogClosed = pageDialog.Closed([modal](auto const &, auto const &) { modal(false); });
        }
        if (pageFrame) {
            Observe(pageFrame, c::ContentControl::ContentProperty());
            Observe(pageFrame, c::Control::IsEnabledProperty());
            Observe(pageFrame, c::Control::PaddingProperty());
            Observe(pageFrame, c::Control::BorderThicknessProperty());
        }
        if (page) {
            Observe(page, c::Control::PaddingProperty());
            Observe(page, c::Control::BorderThicknessProperty());
            Observe(page, c::Control::IsEnabledProperty());
            Observe(page, c::UserControl::ContentProperty());
        }
        if (grip) {
            for (auto const &grid : {gripOuter, gripPanel}) {
                Observe(grid, c::Grid::PaddingProperty());
                Observe(grid, c::Grid::BorderThicknessProperty());
            }
            for (auto const &element : std::array<x::FrameworkElement, 4>{gripOuter, gripPanel, gripContent, grip}) {
                Observe(element, x::FrameworkElement::HeightProperty());
                Observe(element, x::FrameworkElement::MaxHeightProperty());
                Observe(element, x::FrameworkElement::VerticalAlignmentProperty());
            }
            if (auto control = grip.try_as<c::Control>())
                Observe(control, c::Control::IsEnabledProperty());
            Observe(gripContent, c::Canvas::ZIndexProperty());
        }
        if (page || grip) {
            Observe(row, x::FrameworkElement::HeightProperty());
            Observe(row, x::FrameworkElement::MaxHeightProperty());
            Observe(row, x::FrameworkElement::VerticalAlignmentProperty());
            Observe(row, c::Grid::ColumnSpacingProperty());
            Observe(Root(), c::Grid::RowSpacingProperty());
            if (floatingHost) {
                Observe(floatingHost, c::UserControl::ContentProperty());
                Observe(floatingHost, x::FrameworkElement::VerticalAlignmentProperty());
                Observe(floatingHost, x::FrameworkElement::HeightProperty());
                Observe(floatingHost, x::FrameworkElement::MaxHeightProperty());
                Observe(floatingHost, c::Control::PaddingProperty());
                Observe(floatingHost, c::Control::BorderThicknessProperty());
                Observe(floatingHost, c::Control::IsEnabledProperty());
                Observe(floatingHost, c::Control::HorizontalContentAlignmentProperty());
                Observe(floatingHost, c::Control::VerticalContentAlignmentProperty());
                Observe(row, c::Canvas::ZIndexProperty());
            } else {
                auto text = cells[(grip || PageIconTitle()) ? 1 : 0].element;
                Observe(text, c::TextBlock::TextProperty());
                Observe(text, c::TextBlock::IsTextSelectionEnabledProperty());
            }
        }
        if ((page && !navigation) || grip) {
            auto close = cells.back().element;
            if (grip) {
                Observe(close, x::FrameworkElement::MarginProperty());
                Observe(close, x::FrameworkElement::MinHeightProperty());
                Observe(close, c::Control::PaddingProperty());
                Observe(close, c::Control::BorderThicknessProperty());
                Observe(close, c::Control::FontSizeProperty());
            }
            Observe(close, x::FrameworkElement::MaxHeightProperty());
            Observe(close, x::FrameworkElement::HorizontalAlignmentProperty());
            Observe(close, x::UIElement::IsHitTestVisibleProperty());
            Observe(close, x::UIElement::OpacityProperty());
            Observe(close, x::UIElement::RenderTransformProperty());
        }
        if (wrapper) {
            Observe(wrapper, c::Control::PaddingProperty());
            Observe(wrapper, c::Control::BorderThicknessProperty());
        }
        if (bandClose) {
            Observe(wrapper, c::UserControl::ContentProperty());
            Observe(wrapper, c::Control::IsEnabledProperty());
            Observe(wrapper, c::Control::BorderThicknessProperty());
            Observe(wrapper, c::Control::PaddingProperty());
            Observe(wrapper, x::UIElement::OpacityProperty());
            Observe(row, x::UIElement::OpacityProperty());
            Observe(row, c::Grid::ColumnSpacingProperty());
            Observe(bandClose, x::UIElement::IsHitTestVisibleProperty());
            Observe(bandClose, x::UIElement::OpacityProperty());
            for (auto const &cell : cells) {
                Observe(cell.element, x::FrameworkElement::MarginProperty());
                Observe(cell.element, x::UIElement::RenderTransformProperty());
            }
        }
        if (insetTitle) {
            if (insetTitle != row) {
                Observe(insetTitle, c::UserControl::ContentProperty());
                Observe(insetTitle, c::Control::PaddingProperty());
                Observe(insetTitle, c::Control::BorderThicknessProperty());
                Observe(insetTitle, c::Control::IsEnabledProperty());
            }
            if (wrapper)
                Observe(wrapper, c::Control::IsEnabledProperty());
            Observe(row, c::Grid::ColumnSpacingProperty());
        }
        if (form) {
            Observe(wrapper, c::Control::IsEnabledProperty());
            Observe(form, c::Grid::PaddingProperty());
            Observe(form, c::Grid::BorderThicknessProperty());
            for (auto const &ancestor : std::array<x::FrameworkElement, 3>{wrapper, Root(), form}) {
                Observe(ancestor, x::FrameworkElement::VerticalAlignmentProperty());
                Observe(ancestor, x::FrameworkElement::HeightProperty());
                Observe(ancestor, x::FrameworkElement::MaxHeightProperty());
            }
            Observe(row, x::FrameworkElement::VerticalAlignmentProperty());
            Observe(row, c::Grid::ColumnSpacingProperty());
        }
        for (auto const &element : std::array<x::FrameworkElement, 16>{
                 tabCaption ? nullptr : Root(), form, row, start, end, wrapper,
                 insetTitle == row ? nullptr : insetTitle, page, pageFrame, modalFrame,
                 PageIconTitle() ? cells.back().element : nullptr, gripOuter, gripPanel, grip,
                 floatingHost ? floatingHost.as<x::FrameworkElement>() : (grip ? cells[1].element : nullptr),
                 (insetTitle || page || (grip && !floatingHost)) ? cells.front().element : nullptr}) {
            if (!element)
                continue;
            if (insetTitle || form || page || grip)
                Observe(element, x::UIElement::OpacityProperty());
            for (auto const &property :
                 {x::FrameworkElement::FlowDirectionProperty(), x::FrameworkElement::HorizontalAlignmentProperty(),
                  x::FrameworkElement::MarginProperty(), x::FrameworkElement::WidthProperty(),
                  x::FrameworkElement::MaxWidthProperty(), x::UIElement::RenderTransformProperty(),
                  x::UIElement::ClipProperty(), x::UIElement::IsHitTestVisibleProperty(),
                  x::UIElement::VisibilityProperty()})
                Observe(element, property);
        }
        for (auto const &panel : {start, end}) {
            if (!panel)
                continue;
            Observe(panel, c::StackPanel::OrientationProperty());
            Observe(panel, c::StackPanel::PaddingProperty());
            Observe(panel, c::StackPanel::BorderThicknessProperty());
            Observe(panel, c::Grid::ColumnProperty());
        }
        if (iconDrag) {
            titleSizeChanged = row.SizeChanged(
                [weak = weak_from_this(), epoch = generation](auto const &, x::SizeChangedEventArgs const &args) {
                    if (args.PreviousSize().Height == args.NewSize().Height)
                        return;
                    if (auto self = weak.lock(); self && self->generation == epoch && self->group) {
                        // Remember a light-induced overflow so detaching the group
                        // cannot cause a SizeChanged / reattach loop.
                        if (self->suppressed)
                            self->measuredLightHeight = self->group.DesiredSize().Height;
                        self->Update(false);
                    }
                });
            Observe(row, x::FrameworkElement::VerticalAlignmentProperty());
            Observe(row, x::FrameworkElement::HeightProperty());
            Observe(row, x::FrameworkElement::MinHeightProperty());
            Observe(row, c::Grid::ColumnSpacingProperty());
            for (auto const &property :
                 {x::UIElement::VisibilityProperty(), x::UIElement::IsHitTestVisibleProperty(),
                  x::UIElement::RenderTransformProperty(), x::UIElement::ClipProperty(),
                  x::FrameworkElement::HorizontalAlignmentProperty(), x::FrameworkElement::WidthProperty(),
                  x::FrameworkElement::MaxWidthProperty(), x::FrameworkElement::MarginProperty()})
                Observe(iconDrag, property);
        }
        auto root = Root();
        for (auto const &grid : {root, row}) {
            Observe(grid, c::Grid::PaddingProperty());
            Observe(grid, c::Grid::BorderThicknessProperty());
            if (root == row)
                break;
        }
        for (auto const &cell : cells) {
            if (cell.element != end)
                Observe(cell.element, c::Grid::ColumnProperty());
            Observe(cell.element, c::Grid::ColumnSpanProperty());
            Observe(cell.element, c::Grid::RowProperty());
            Observe(cell.element, c::Grid::RowSpanProperty());
        }
        auto title = TitleElement();
        Observe(title, c::Grid::RowProperty());
        Observe(title, c::Grid::ColumnProperty());
        Observe(title, c::Grid::RowSpanProperty());
        Observe(title, c::Grid::ColumnSpanProperty());
        if (events.reserve) {
            viewport = row.XamlRoot();
            if (viewport)
                viewportChanged = viewport.Changed([weak = weak_from_this()](auto const &, auto const &) {
                    if (auto self = weak.lock())
                        self->Update(false);
                });
        }
        fixedWatchCount = watches.size();
    }
    void UnwatchFrom(size_t first) noexcept {
        while (watches.size() > first) {
            auto const &w = watches.back();
            try {
                w.object.UnregisterPropertyChangedCallback(w.property, w.token);
            } catch (...) {
            }
            watches.pop_back();
        }
    }
    // XAML's ColumnDefinitionCollection only promises IVector. Renew
    // member subscriptions at the end of a host edit, including while
    // withdrawn. Ordinary property changes retain the same subscriptions.
    void ObserveMembers() {
        UnwatchFrom(fixedWatchCount);
        auto root = Root();
        if (!root)
            return;
        for (auto const &grid : {root, row}) {
            for (auto const &column : grid.ColumnDefinitions()) {
                if (column == edgeColumn || column == implicitStar)
                    continue;
                Observe(column, c::ColumnDefinition::WidthProperty());
                Observe(column, c::ColumnDefinition::MaxWidthProperty());
            }
        }
        if (filterRow || bandClose)
            return;
        if (tabCaption) {
            Observe(tabStrip, x::UIElement::VisibilityProperty());
            if (root.RowDefinitions().Size()) {
                auto top = root.RowDefinitions().GetAt(0);
                Observe(top, c::RowDefinition::HeightProperty());
                Observe(top, c::RowDefinition::MaxHeightProperty());
            }
            return;
        }
        if (page || grip) {
            for (auto def : root.RowDefinitions())
                Observe(def, c::RowDefinition::HeightProperty());
            if (root.RowDefinitions().Size())
                Observe(root.RowDefinitions().GetAt(0), c::RowDefinition::MaxHeightProperty());
        }
        if (floatingHost && gripOuter.Children().Size() && gripContent.Children().Size()) {
            Observe(gripOuter.Children().GetAt(0), x::UIElement::VisibilityProperty());
            auto background = gripContent.Children().GetAt(0);
            Observe(background, c::Canvas::ZIndexProperty());
            Observe(background, c::Grid::RowSpanProperty());
            // Border.Child has no public dependency property. Recheck on host Refresh().
        } else if (grip && gripPanel.Children().Size()) {
            auto background = gripPanel.Children().GetAt(0);
            Observe(background, c::Canvas::ZIndexProperty());
        }
        if (backSlot) {
            Observe(backSlot, c::Grid::PaddingProperty());
            Observe(backSlot, c::Panel::BackgroundProperty());
            Observe(navigationPane, c::Panel::BackgroundProperty());
            Observe(navigationPane, c::Grid::RowSpanProperty());
            Observe(insetBack, x::FrameworkElement::HorizontalAlignmentProperty());
        }
        if (insetTitle && (backSlot || cells.size() == 2)) {
            auto back = insetBack;
            if (back != cells.front().element) {
                Observe(back, x::FrameworkElement::MarginProperty());
                Observe(back, x::UIElement::RenderTransformProperty());
                Observe(back, c::Grid::ColumnProperty());
                Observe(back, c::Grid::RowProperty());
                Observe(back, c::Grid::ColumnSpanProperty());
                Observe(back, c::Grid::RowSpanProperty());
            }
            Observe(back, x::FrameworkElement::NameProperty());
            Observe(back, x::Automation::AutomationProperties::AutomationIdProperty());
            auto text = cells.back().element;
            Observe(text, x::FrameworkElement::MarginProperty());
            Observe(text, x::UIElement::RenderTransformProperty());
            Observe(text, x::UIElement::OpacityProperty());
            Observe(text, x::UIElement::VisibilityProperty());
        }
        if (insetTitle && root.RowDefinitions().Size())
            Observe(root.RowDefinitions().GetAt(0), c::RowDefinition::HeightProperty());
        auto title = TitleElement();
        if (form) {
            for (auto const &grid : {root, form}) {
                Observe(grid, c::Grid::RowSpacingProperty());
                for (auto const &def : grid.RowDefinitions())
                    Observe(def, c::RowDefinition::HeightProperty());
                for (auto const &child : grid.Children()) {
                    if (child == title)
                        continue;
                    Observe(child, c::Grid::RowProperty());
                    Observe(child, c::Grid::RowSpanProperty());
                    Observe(child, c::Grid::ColumnProperty());
                    Observe(child, c::Grid::ColumnSpanProperty());
                    if (child != form) {
                        Observe(child, x::FrameworkElement::MarginProperty());
                        Observe(child, x::UIElement::RenderTransformProperty());
                    }
                }
            }
        } else
            for (auto const &child : root.Children()) {
                if (child != title) {
                    Observe(child, c::Grid::RowProperty());
                    if (navigation && child != modalFrame)
                        Observe(child, x::UIElement::VisibilityProperty());
                    if (grip || (iconDrag && child.try_as<c::Viewbox>())) {
                        Observe(child, x::FrameworkElement::MarginProperty());
                        Observe(child, x::UIElement::RenderTransformProperty());
                    }
                }
            }
        if (IconRow() && start)
            for (auto const &child : start.Children()) {
                Observe(child, x::FrameworkElement::MarginProperty());
                Observe(child, x::UIElement::RenderTransformProperty());
            }
        if (!events.reserve)
            for (auto const &child : row.Children()) {
                if (child != start && child != end)
                    Observe(child, c::Grid::ColumnProperty());
                Observe(child, c::Grid::ColumnSpanProperty());
                Observe(child, c::Grid::RowProperty());
                Observe(child, c::Grid::RowSpanProperty());
            }
    }
    c::Button MakeLight(c::Button const &b, size_t role) const {
        auto name = x::Automation::AutomationProperties::GetName(b);
        // Some hosts expose a localized ToolTip instead of a UIA name.
        // Only use it for the label of an already identified window command.
        if (name.empty() && events.reserve) {
            auto value = c::ToolTipService::GetToolTip(b);
            if (auto tip = value.try_as<c::ToolTip>())
                value = tip.Content();
            if (auto text = value.try_as<c::TextBlock>())
                name = text.Text();
            else if (value)
                name = winrt::unbox_value_or<winrt::hstring>(value, L"");
        }
        return MakeLight(name, role);
    }
    static void PaintLight(c::Button const &button, size_t role) {
        XamlLight::Paint(button, unsigned(role));
    }
    static c::Button MakeLight(winrt::hstring const &name, size_t role) {
        c::Button light;
        light.MinWidth(0);
        light.MinHeight(0);
        light.Padding({4, 0, 4, 0});
        light.BorderThickness({});
        light.Background(x::Media::SolidColorBrush({0, 0, 0, 0}));
        XamlLight::Mount(light, unsigned(role));
        light.Width(20);
        light.HorizontalContentAlignment(x::HorizontalAlignment::Center);
        light.VerticalContentAlignment(x::VerticalAlignment::Center);
        if (name.empty())
            return nullptr;
        x::Automation::AutomationProperties::SetName(light, name);
        return light;
    }
    NavigationCaption::Action const &NavigationAction(size_t role) const {
        return role == 0 ? navigation->close : role == 1 ? navigation->minimize : navigation->maximizeRestore;
    }
    // XAML and native caption input share the same liveness, modal and
    // command checks. Neither path synthesizes a second click.
    void ActivateLight(Value const &sender, size_t slot, uint64_t epoch) {
        auto current = [&] {
            return generation == epoch && suppressed && !updating && !ModalActive() && slot < items.size() &&
                   items[slot].light == sender;
        };
        // A retained peer may refer to a previous button in this very
        // template. The host's suppression check can itself be reentrant.
        // Host permission callbacks can return an enabled command while
        // handing the frame back or replacing the navigation tree.
        auto dispatchable = [&] {
            if (!current() || !CurrentPresenter() || !AcceptsInput() || !current())
                return false;
            auto light = items[slot].light;
            return light.IsEnabled() && light.IsHitTestVisible() && light.Visibility() == x::Visibility::Visible;
        };
        if (!dispatchable())
            return;
        auto const &item = items[slot];
        if (navigation) {
            auto action = NavigationAction(item.role);
            if (action.state && action.state() != NavigationCaption::State::Enabled)
                return;
            if (!action.state || dispatchable())
                action.invoke();
        } else {
            auto invoke = events.invoke;
            auto original = item.original;
            auto enabled = events.enabled;
            if (enabled && !enabled(item.role))
                return;
            if (!enabled || dispatchable())
                invoke(original);
        }
    }
    void Listen(c::Button const &light, size_t slot) {
        if (filterRow)
            light.VerticalAlignment(x::VerticalAlignment::Stretch);
        light.Click([weak = weak_from_this(), epoch = generation, slot](Value const &sender, auto const &) {
            if (auto live = weak.lock())
                live->ActivateLight(sender, slot, epoch);
        });
    }
    // A skin can remove buttons while keeping the title and the strip.
    // Keep surviving buttons and retire the removed ones before forwarding
    // the latest command or handing an event back to the native host.
    bool RestoreChildren() {
        auto children = group.Children();
        if (children.Size() > GroupSize())
            return false;
        auto epoch = generation;
        for (uint32_t i = 0; i < items.size(); ++i) {
            auto &item = items[i];
            if (i < children.Size() && children.GetAt(i) == item.light)
                continue;
            uint32_t index{};
            if (children.IndexOf(item.light, index)) {
                // A reordered light keeps its identity and native command.
                auto existing = item.light;
                children.RemoveAt(index);
                if (generation != epoch)
                    return false;
                children.InsertAt(i, existing);
            } else {
                auto next = navigation ? MakeLight(NavigationAction(item.role).name, item.role)
                                       : MakeLight(item.original, item.role);
                if (!next)
                    return false;
                auto previous = item.light;
                if (navigation || events.invoke)
                    Listen(next, i);
                else {
                    previous.Command(nullptr);
                    previous.CommandParameter(nullptr);
                    if (generation != epoch)
                        return false;
                    item.forward = item.target = nullptr;
                }
                item.light = next;
                item.changed = false;
                children.InsertAt(i, next);
            }
            if (generation != epoch)
                return false;
        }
        auto trailing = TrailingElement();
        if (trailing && children.Size() == items.size())
            children.Append(trailing);
        return generation == epoch && children.Size() == GroupSize() &&
               (!trailing || children.GetAt(uint32_t(items.size())) == trailing);
    }
    bool RenewEvent(size_t i) {
        auto &item = items[i];
        auto children = group.Children();
        auto index = static_cast<uint32_t>(i);
        if (children.Size() != GroupSize() || children.GetAt(index) != item.light)
            return false;
        auto light =
            navigation ? MakeLight(NavigationAction(item.role).name, item.role) : MakeLight(item.original, item.role);
        if (!light)
            return false;
        Listen(light, i);
        auto epoch = generation;
        children.SetAt(index, light);
        if (generation != epoch)
            return false;
        item.light = light;
        item.changed = false;
        return true;
    }
    bool SyncCommand(size_t i) {
        auto &item = items[i];
        auto target = item.original.Command();
        auto parameter = item.original.CommandParameter();
        if (!target)
            return false;
        if (!item.changed && item.forward && item.target == target && item.light.Command() == item.forward &&
            item.light.CommandParameter() == parameter)
            return true;

        // ButtonBase reads its command *after* Click. A retained input peer
        // must never see a new action, even when the host switches A -> B -> A.
        bool replace = item.changed || bool(item.forward);
        item.changed = false;
        auto previous = item.light;
        auto light = replace ? MakeLight(item.original, item.role) : previous;
        if (!light)
            return false;
        const auto epoch = generation;
        auto forward = winrt::make<Forward>(weak_from_this(), epoch, i, target);
        light.CommandParameter(parameter);
        light.Command(forward);
        // ICommand.CanExecute can synchronously tear down this entire view.
        if (generation != epoch)
            return false;
        if (replace) {
            auto children = group.Children();
            auto index = static_cast<uint32_t>(i);
            if (children.Size() != items.size() || children.GetAt(index) != previous)
                return false;
            auto focus = previous.FocusState();
            previous.IsHitTestVisible(false);
            previous.IsEnabled(false);
            previous.ReleasePointerCaptures();
            previous.Command(nullptr);
            previous.CommandParameter(nullptr);
            if (children.Size() != items.size() || children.GetAt(index) != previous)
                return false;
            children.SetAt(index, light);
            if (generation != epoch)
                return false;
            item.light = light;
            if (focus != x::FocusState::Unfocused && light.IsEnabled())
                light.Focus(focus);
        }
        if (generation != epoch)
            return false;
        item.target = target;
        item.forward = forward;
        return true;
    }
    Title() = default;
    // The original close button can determine the Auto row's height.
    // Keep its vertical style on the replacement without carrying over
    // the trailing horizontal inset or measuring the window.
    static void MatchCloseStyle(c::Button const &light, c::Button const &original) {
        // Retain the line metrics of the original text button on Auto rows.
        if (auto dot = light.Content().try_as<c::Grid>(); dot && dot.Children().Size() == 3) {
            c::Grid cell;
            c::TextBlock line;
            line.Text(L"\x200B");
            line.IsHitTestVisible(false);
            line.Opacity(0);
            x::Automation::AutomationProperties::SetAccessibilityView(line,
                                                                      x::Automation::Peers::AccessibilityView::Raw);
            light.Content(nullptr);
            cell.Children().Append(line);
            cell.Children().Append(dot);
            light.Content(cell);
        }
        auto vertical = [](x::Thickness value, double side) {
            return x::Thickness{side, value.Top, side, value.Bottom};
        };
        auto margin = vertical(original.Margin(), 0);
        auto padding = vertical(original.Padding(), light.Padding().Left);
        auto border = vertical(original.BorderThickness(), 0);
        if (light.Margin() != margin)
            light.Margin(margin);
        if (light.Padding() != padding)
            light.Padding(padding);
        if (light.BorderThickness() != border) {
            light.BorderThickness(border);
            light.BorderBrush(x::Media::SolidColorBrush({0, 0, 0, 0}));
        }
        if (light.MinHeight() != original.MinHeight())
            light.MinHeight(original.MinHeight());
        if (light.MaxHeight() != original.MaxHeight())
            light.MaxHeight(original.MaxHeight());
        if (light.FontSize() != original.FontSize())
            light.FontSize(original.FontSize());
    }
    void Update(bool collectionEdit) noexcept {
        if (updating || !row)
            return;
        updating = true;
        try {
            if (collectionEdit)
                ObserveMembers();
            if (!Ready()) {
                Revert();
                updating = false;
                return;
            }
            if (!RestoreChildren()) {
                Close();
                return;
            }
            for (size_t i = 0; i < items.size(); ++i) {
                auto &item = items[i];
                if ((navigation || events.invoke) && item.changed && !RenewEvent(i)) {
                    Close();
                    return;
                }
                if (navigation) {
                    if (auto query = NavigationAction(item.role).state; query || pageDialog || modalFrame) {
                        auto epoch = generation;
                        auto light = item.light;
                        auto state = query ? query() : NavigationCaption::State::Enabled;
                        if (generation != epoch)
                            return;
                        bool enabled = !ModalActive() && state == NavigationCaption::State::Enabled;
                        auto visibility = state == NavigationCaption::State::Absent ? x::Visibility::Collapsed
                                                                                    : x::Visibility::Visible;
                        // A queued automation invocation must not survive a
                        // disabled -> enabled round trip on the same template.
                        if (suppressed && enabled && !light.IsEnabled()) {
                            if (!RenewEvent(i)) {
                                Close();
                                return;
                            }
                            light = items[i].light;
                        }
                        if (light.IsEnabled() != enabled)
                            light.IsEnabled(enabled);
                        if (generation != epoch)
                            return;
                        if (light.Visibility() != visibility)
                            light.Visibility(visibility);
                        if (generation != epoch)
                            return;
                    }
                    continue;
                }
                auto const &b = item.original;
                if (events.invoke) {
                    if (auto query = events.enabled) {
                        const auto epoch = generation;
                        const bool enabled = query(item.role);
                        if (generation != epoch)
                            return;
                        if (frameInput && !suppressed && enabled && !b.IsEnabled()) {
                            Close();
                            return;
                        }
                        // A queued Invoke from before a modal or style change
                        // may be delivered after the permission is restored.
                        if (suppressed && enabled && !item.light.IsEnabled() && !RenewEvent(i)) {
                            Close();
                            return;
                        }
                        if (item.light.IsEnabled() != enabled)
                            item.light.IsEnabled(enabled);
                        if (generation != epoch)
                            return;
                    }
                    if (grip)
                        MatchCloseStyle(item.light, b);
                    if (std::isfinite(b.Height())) {
                        if (item.light.Height() != b.Height())
                            item.light.Height(b.Height());
                    } else if (!std::isnan(item.light.Height()))
                        item.light.ClearValue(x::FrameworkElement::HeightProperty());
                    continue;
                }
                if (!SyncCommand(i)) {
                    Close();
                    return;
                }
            }
            // A host can change a parameter reentrantly in CanExecute. Allow
            // one settling pass and withdraw from a continuously changing host.
            if (!navigation && !events.invoke) {
                for (size_t i = 0; i < items.size(); ++i)
                    if (items[i].changed && !SyncCommand(i)) {
                        Close();
                        return;
                    }
                for (auto const &item : items)
                    if (item.changed) {
                        Close();
                        return;
                    }
            }
            // Detached XAML buttons need not send IsEnabledChanged before
            // the first layout. Set the initial fill on this same commit.
            for (auto const &item : items)
                PaintLight(item.light, item.role);
            if (!Place() || !ReserveBackSlot()) {
                Close();
                return;
            }
            if (events.reserve && !reserved) {
                // Synchronous host handlers can close the binding. Return
                // the acquired native routing even when Close cleared events.
                auto reserve = events.reserve;
                auto epoch = generation;
                if (!reserve(true)) {
                    Close();
                    return;
                }
                if (generation != epoch) {
                    reserve(false);
                    return;
                }
                reserved = true;
                if (!CurrentPresenter()) {
                    Close();
                    return;
                }
            }
            suppressed = true;
            if (!navigation)
                for (auto const &item : items) {
                    auto const &b = item.original;
                    if (b.Visibility() != x::Visibility::Collapsed)
                        b.Visibility(x::Visibility::Collapsed);
                    // A temporarily false CanExecute must not reactivate a hidden
                    // original when it turns true. Restore the saved local on exit.
                    if (b.IsEnabled() || (FrameCommands() && b.ReadLocalValue(c::Control::IsEnabledProperty()) ==
                                                                 x::DependencyProperty::UnsetValue()))
                        b.IsEnabled(false);
                }
        } catch (...) {
            Close();
        }
        updating = false;
    }
    void ResetTemplate() noexcept {
        ++generation;
        updating = true;
        UnwatchFrom(0);
        if (pageDialog) {
            if (dialogOpened.value)
                pageDialog.Opened(dialogOpened);
            if (dialogClosed.value)
                pageDialog.Closed(dialogClosed);
            dialogOpened = dialogClosed = {};
            pageDialog = nullptr;
            dialogActive = false;
        }
        if (viewport) {
            try {
                viewport.Changed(viewportChanged);
            } catch (...) {
            }
            viewport = nullptr;
        }
        if (row && titleSizeChanged.value) {
            try {
                row.SizeChanged(titleSizeChanged);
            } catch (...) {
            }
            titleSizeChanged = {};
        }
        measuredLightHeight = 0;
        Revert(false);
        edgeColumn = implicitStar = nullptr;
        iconDrag = nullptr;
        if (navigation)
            page = nullptr;
        pageFrame = nullptr;
        modalFrame = nullptr;
        grip = nullptr;
        floatingHost = nullptr;
        if (bandClose)
            wrapper = nullptr;
        bandClose = nullptr;
        inactiveSlots = nullptr;
        bandTip = nullptr;
        gripOuter = gripPanel = gripContent = nullptr;
        form = nullptr;
        insetTitle = nullptr;
        insetBack = nullptr;
        backSlot = navigationPane = nullptr;
        cells.clear();
        fixedWatchCount = 0;
        items.clear();
        group = nullptr;
        tabCaption = nullptr;
        tabPath.clear();
        tabStrip = nullptr;
        tabRows.clear();
        start = end = nullptr;
        row = nullptr;
    }
    void PrepareGroup() {
        group = c::StackPanel();
        if (events.reserve) {
            edgeColumn = c::ColumnDefinition();
            edgeColumn.Width({1, x::GridUnitType::Auto});
        }
        group.Orientation(c::Orientation::Horizontal);
        group.FlowDirection(x::FlowDirection::LeftToRight);
        // Include the leading inset in Auto sizing and the measured back slot.
        group.Padding({8, 0, 0, 0});
        // The layered drag surface can cover a search title. Reserve the
        // entire row height for input, keeping the glyph itself centered.
        group.VerticalAlignment(filterRow ? x::VerticalAlignment::Stretch : x::VerticalAlignment::Center);
        // Local layout notification only. Changing just the child collection
        // need not change the row size or notify any original button.
        group.SizeChanged([weak = weak_from_this(), epoch = generation](auto const &sender, auto const &) {
            auto self = weak.lock();
            if (!self || self->generation != epoch || self->updating || !self->suppressed || self->group != sender)
                return;
            if (self->group.Children().Size() != self->GroupSize() ||
                (self->backSlot && self->group.DesiredSize().Width != self->backInset))
                self->Update(false);
        });
    }
    bool BindNavigation(c::Grid const &title, x::FrameworkElement const &field, x::FrameworkElement const &account,
                        x::Shapes::Rectangle const &drag = nullptr, x::FrameworkElement const &inset = nullptr,
                        c::Grid const &content = nullptr, c::Page const &surface = nullptr) {
        if (!title || (!filterRow && !tabCaption && !drag && !inset && !content && !surface && (!field || !account)) ||
            !navigation || title.XamlRoot() != navigationRoot)
            return false;
        insetTitle = inset;
        iconDrag = drag;
        form = content;
        page = surface;
        auto top = coreContent ? coreContent : navigationRoot.Content();
        pageFrame = surface ? top.try_as<c::Frame>() : nullptr;
        wrapper = surface ? nullptr : top.try_as<c::UserControl>();
        row = title;
        search = field;
        profile = account;
        if (surface) {
            auto root = Root();
            if (!root)
                return false;
            for (auto const &child : root.Children()) {
                if (auto dialog = child.try_as<c::ContentDialog>(); dialog && !c::Grid::GetRow(dialog)) {
                    if (pageDialog)
                        return false;
                    pageDialog = dialog;
                }
            }
        }
        // A hidden search bridge can still have placeholder column widths.
        // Its show notification runs Ready() before any native handoff.
        if ((!Identify() && !(filterRow && WaitingForShow())) || (insetTitle == row && !insetBack))
            return false;
        PrepareGroup();
        std::array actions{&navigation->close, &navigation->minimize, &navigation->maximizeRestore};
        for (size_t i = 0; i < actions.size(); ++i) {
            auto const &action = *actions[i];
            if (!action.invoke)
                continue;
            auto light = MakeLight(action.name, i);
            if (!light)
                return false;
            Listen(light, items.size());
            group.Children().Append(light);
            items.push_back({nullptr, light, nullptr, nullptr, i});
        }
        if (auto trailing = TrailingElement())
            group.Children().Append(trailing);
        ObserveLayout();
        updating = false;
        Refresh();
        return suppressed || WaitingForShow();
    }
    bool BindFrameBand(c::Button const &close, x::FrameworkElement const &tip) {
        auto content = source.Content();
        if (!close || !content || !(wrapper = content.try_as<c::UserControl>()) || !wrapper.Content() ||
            content.try_as<c::Page>())
            return false;
        // A wide single-row desktop presenter may expose Close alone.
        // Keep the unavailable lights in a separate, non-command group.
        if (frameSuppressed) {
            bandPadding = wrapper.Content().as<c::Grid>().Padding();
            inactiveSlots = c::StackPanel();
            inactiveSlots.Orientation(c::Orientation::Horizontal);
            for (size_t role : {1u, 2u}) {
                auto slot = MakeLight(role == 1 ? L"Minimize" : L"Maximize", role);
                slot.IsEnabled(false);
                PaintLight(slot, role);
                slot.IsTabStop(false);
                inactiveSlots.Children().Append(slot);
            }
        }
        bandClose = close;
        bandTip = tip;
        return Bind(wrapper.Content().try_as<c::Grid>(), close, nullptr, nullptr);
    }
    bool BindGripper(c::Grid const &title, x::FrameworkElement const &drag, c::Button const &close) {
        auto content = source.Content();
        if (!title || !drag || !content)
            return false;
        if ((floatingHost = content.try_as<c::UserControl>())) {
            if (!floatingHost.Content() || !(gripOuter = floatingHost.Content().try_as<c::Grid>()) ||
                gripOuter.Children().Size() != 2 || !(gripPanel = gripOuter.Children().GetAt(1).try_as<c::Grid>()) ||
                gripPanel.Children().Size() != 1 || !(gripContent = gripPanel.Children().GetAt(0).try_as<c::Grid>()))
                return false;
        } else if (!(gripOuter = content.try_as<c::Grid>()) || gripOuter.Children().Size() != 1 ||
                   !(gripPanel = gripOuter.Children().GetAt(0).try_as<c::Grid>()) || gripPanel.Children().Size() != 2 ||
                   !(gripContent = gripPanel.Children().GetAt(1).try_as<c::Grid>()))
            return false;
        grip = drag;
        return Bind(title, close, nullptr, nullptr);
    }
    bool Bind(c::Grid const &title, c::Button const &close, c::Button const &minimize,
              c::Button const &maximizeRestore) {
        if (!title || !close)
            return false;
        row = title;
        if (!Identify())
            return false;
        PrepareGroup();
        std::array<c::Button, 3> buttons{close, minimize, maximizeRestore};
        watches.reserve(80);
        for (size_t i = 0; i < buttons.size(); ++i) {
            auto const &b = buttons[i];
            if (!b)
                continue;
            if (!ContainsButton(b) || bool(b.Command()) == bool(events.invoke) || !OriginalAvailable(b))
                return false;
            for (size_t j = 0; j < i; ++j)
                if (buttons[j] == b)
                    return false;
            auto light = MakeLight(b, i);
            if (!light)
                return false;
            group.Children().Append(light);
            items.push_back({b, light, nullptr, nullptr, i});
            auto slot = events.invoke ? SIZE_MAX : items.size() - 1;
            Observe(b, c::Control::IsEnabledProperty());
            Observe(b, x::UIElement::VisibilityProperty());
            Observe(b, c::Primitives::ButtonBase::CommandProperty(), slot);
            if (events.invoke) {
                Observe(b, x::FrameworkElement::HeightProperty());
                Listen(light, items.size() - 1);
            } else
                Observe(b, c::Primitives::ButtonBase::CommandParameterProperty(), slot);
        }
        ObserveLayout();
        updating = false;
        Refresh();
        return suppressed;
    }
    static std::shared_ptr<Title> AttachHostCaption(
        c::Grid const &title, x::FrameworkElement const &field, x::FrameworkElement const &account,
        x::Shapes::Rectangle const &drag, NavigationCaption commands, x::FrameworkElement const &inset = nullptr,
        c::Grid const &content = nullptr, c::Page const &surface = nullptr, c::Frame const &modal = nullptr,
        c::TextBlock const &caption = nullptr, std::vector<x::FrameworkElement> path = {},
        bool filter = false) noexcept {
        try {
            if (!title || !title.Dispatcher().HasThreadAccess() || !title.XamlRoot() || !commands.reserve ||
                !commands.originalsSuppressed || !commands.close.invoke)
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            self->filterRow = filter;
            self->navigationRoot = title.XamlRoot();
            self->modalFrame = modal;
            self->tabCaption = caption;
            self->tabPath = std::move(path);
            if (caption) {
                auto parts = title.Children();
                auto rows = title.RowDefinitions().Size();
                if (parts.Size() < rows || (rows != 2 && rows != 3))
                    return {};
                if (rows == 2 && !parts.GetAt(1).try_as<c::ContentPresenter>())
                    return {};
                self->tabStrip = parts.GetAt(0).as<x::FrameworkElement>();
                for (uint32_t i = 1; i < rows; ++i)
                    self->tabRows.push_back({parts.GetAt(i).as<x::FrameworkElement>(), nullptr});
            }
            if (commands.island) {
                if (commands.island.Content() != self->navigationRoot.Content())
                    return {};
            } else {
                auto host = x::Window::Current();
                if (!host || !host.CoreWindow() || host.Content() != self->navigationRoot.Content())
                    return {};
            }
            auto connected = std::move(commands.connected);
            self->events.reserve = std::move(commands.reserve);
            self->navigation = std::make_unique<NavigationCaption>(std::move(commands));
            if (!self->BindNavigation(title, field, account, drag, inset, content, surface))
                return {};
            if (connected)
                connected(self);
            return self;
        } catch (...) {
            return {};
        }
    }

  public:
    static std::shared_ptr<Title> AttachFilter(c::Grid const &row, NavigationCaption commands) noexcept {
        return AttachHostCaption(row, nullptr, nullptr, nullptr, std::move(commands), nullptr, nullptr, nullptr,
                                 nullptr, nullptr, {}, true);
    }
    // Native points are bridge client pixels. Convert once to the live
    // XAML root, independent of the automation provider's screen origin.
    c::Button NativeLightAt(winrt::Windows::Foundation::Point point) const noexcept {
        if ((!filterRow && !(source && events.enabled && !navigation)) || !suppressed || updating || !reserved)
            return nullptr;
        try {
            auto root = group.XamlRoot();
            if (!root || !group.IsHitTestVisible() || group.Visibility() != x::Visibility::Visible)
                return nullptr;
            const auto scale = root.RasterizationScale();
            if (!(scale > 0))
                return nullptr;
            const auto visual = root.Content();
            point.X /= float(scale);
            point.Y /= float(scale);
            for (const auto &item : items) {
                auto light = item.light;
                if (light.Visibility() != x::Visibility::Visible || !light.IsHitTestVisible() ||
                    light.XamlRoot() != root)
                    continue;
                const auto local = visual.TransformToVisual(light).TransformPoint(point);
                if (local.X >= 0 && local.Y >= 0 && local.X < light.ActualWidth() && local.Y < light.ActualHeight())
                    return light;
            }
        } catch (...) {
        }
        return nullptr;
    }
    void ActivateNativeLight(c::Button const &button) noexcept {
        if (!button || (!filterRow && !(source && events.enabled && !navigation)))
            return;
        try {
            for (size_t i = 0; i < items.size(); ++i)
                if (items[i].light == button)
                    return ActivateLight(button, i, generation);
        } catch (...) {
        }
    }
    static std::shared_ptr<Title> AttachTabStrip(c::Grid const &strip, std::vector<x::FrameworkElement> path,
                                                 c::TextBlock const &caption, NavigationCaption commands) noexcept {
        try {
            if (!caption || !strip || path.empty())
                return {};
            auto layout = path.back().as<c::Grid>();
            if (layout.Children().Size() != 2 || layout.Children().GetAt(0) != strip)
                return {};
            // When a dedicated first-row host wraps the TabView above
            // two body rows, share that row even while tabs are hidden.
            // No tab is made visible and neither body changes parent.
            if (path.size() >= 4) {
                auto outer = path[path.size() - 4].try_as<c::Grid>();
                auto host = path[path.size() - 3];
                auto view = path[path.size() - 2];
                if (outer && outer.RowDefinitions().Size() == 3 && !outer.ColumnDefinitions().Size() &&
                    outer.Children().Size() >= 3 && outer.Children().GetAt(0) == host &&
                    outer.Children().GetAt(1).try_as<c::StackPanel>() && outer.Children().GetAt(2).try_as<c::Grid>() &&
                    outer.RowDefinitions().GetAt(0).Height().GridUnitType == x::GridUnitType::Auto &&
                    winrt::get_class_name(view) == L"Microsoft.UI.Xaml.Controls.TabView" &&
                    x::Media::VisualTreeHelper::GetParent(view) == host) {
                    layout = outer;
                    path.erase(path.end() - 3, path.end());
                }
            }
            return AttachHostCaption(layout, nullptr, nullptr, nullptr, std::move(commands), nullptr, nullptr, nullptr,
                                     nullptr, caption, std::move(path));
        } catch (...) {
            return {};
        }
    }
    // Call once after a batch of host-owned row, column or child collection
    // edits. No global LayoutUpdated subscription or frame callback.
    void Refresh() noexcept {
        Update(true);
    }
    // The island origin may be inside the DWM frame. Keep the same Auto
    // column and back-button reservation by moving padding across the strip.
    void SetFrameInset(double inset) noexcept {
        try {
            if (!group || !(inset >= 0 && inset <= 8))
                return;
            if (inactiveSlots)
                inset = (std::min)(8., inset + bandPadding.Left);
            const x::Thickness padding{8 - inset, 0, inset, 0};
            if (group.Padding() != padding)
                group.Padding(padding);
        } catch (...) {
        }
    }
    // On-demand diagnostics only. CurrentPresenter checks the physical
    // leading column and the original controls or native frame handoff.
    bool MeasureActiveGroup(SIZE &extent) noexcept {
        try {
            if (!suppressed || updating || !CurrentPresenter() || !AcceptsInput() || group.Opacity() <= 0 ||
                items.empty())
                return false;
            auto close = items.front().light;
            if (close.Visibility() != x::Visibility::Visible || close.Opacity() <= 0 || close.ActualWidth() <= 0 ||
                close.ActualHeight() <= 0)
                return false;
            extent = {LONG(group.ActualWidth()), LONG(group.ActualHeight())};
            if (filterRow) {
                extent.cx = LONG(group.Padding().Left);
                for (auto const &item : items)
                    if (item.light.Visibility() == x::Visibility::Visible)
                        extent.cx += LONG(item.light.ActualWidth());
            }
            return extent.cx > 0 && extent.cy > 0;
        } catch (...) {
            return false;
        }
    }
    // Called after MeasureActiveGroup on the island thread. Use the actual
    // ellipse, including the line-metric wrapper used by compact templates.
    bool MeasureLightCenter(size_t role, POINT &point) const noexcept {
        try {
            auto root = group.XamlRoot();
            if (!root || !root.Content() || !(root.RasterizationScale() > 0))
                return false;
            c::Button light{nullptr};
            if (inactiveSlots && (role == 1 || role == 2))
                light = inactiveSlots.Children().GetAt(uint32_t(role - 1)).as<c::Button>();
            else
                for (auto const &item : items)
                    if (item.role == role)
                        light = item.light;
            if (light) {
                if (!light.IsLoaded() || light.XamlRoot() != root || light.Visibility() != x::Visibility::Visible ||
                    light.Opacity() <= 0 || light.ActualWidth() <= 0 || light.ActualHeight() <= 0)
                    return false;
                auto dot = XamlLight::Dot(light);
                if (!dot.IsLoaded() || dot.XamlRoot() != root || dot.Visibility() != x::Visibility::Visible ||
                    dot.Opacity() <= 0 || dot.ActualWidth() <= 0 || dot.ActualHeight() <= 0)
                    return false;
                auto center = dot.TransformToVisual(root.Content()).TransformPoint(
                    {float(dot.ActualWidth() / 2), float(dot.ActualHeight() / 2)});
                const auto scale = root.RasterizationScale();
                point = {std::lround(center.X * scale), std::lround(center.Y * scale)};
                return true;
            }
        } catch (...) {
        }
        return false;
    }
    // A native command update does not change the XAML collection subscriptions.
    void Activation(bool focused) noexcept {
        for (auto const &item : items)
            XamlLight::Paint(item.light, unsigned(item.role), focused);
    }
    void RefreshCommands() noexcept {
        if (navigation || events.enabled)
            Update(false);
    }
    // A native host can defer an action out of Click. A re-enabled command
    // has a different light even if the original button stayed in the tree.
    c::Button ActiveLight(c::Button const &original) noexcept {
        try {
            if (!suppressed || updating || (!events.enabled && !FrameCommands()) || !CurrentPresenter() ||
                !AcceptsInput())
                return nullptr;
            for (auto const &item : items)
                if (item.original == original && item.light.IsEnabled() && item.light.IsHitTestVisible())
                    return item.light;
        } catch (...) {
        }
        return nullptr;
    }
    Title(Title const &) = delete;
    Title &operator=(Title const &) = delete;
    ~Title() {
        Close();
    }
    void Close() noexcept {
        ResetTemplate();
        ReleaseRouting();
        events = {};
        navigation.reset();
        frameInput = frameSuppressed = {};
        coreContent = nullptr;
        navigationRoot = nullptr;
        wrapper = nullptr;
        search = profile = nullptr;
        page = nullptr;
        source = nullptr;
    }
    // Signal a completed template edit on the same island and UI thread.
    // The host's native routing lease belongs to the window, not the old
    // button objects. Keep it until the new layout succeeds or rolls back.
    bool Rebind(c::Grid const &title, c::Button const &close, c::Button const &minimize = nullptr,
                c::Button const &maximizeRestore = nullptr) noexcept {
        if (updating || (!source && !frameInput) || grip)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            if (page) {
                auto content = source.Content();
                if (!content || !(page = content.try_as<c::Page>())) {
                    Close();
                    return false;
                }
            }
            if (Bind(title, close, minimize, maximizeRestore))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // Reuse the exact placement checks without creating controls, observers
    // or a native reservation. A text-only inset needs an explicit host.
    static bool IsNavigationInset(x::Hosting::DesktopWindowXamlSource const &island, x::FrameworkElement const &title,
                                  c::Frame const &modal) {
        if (!island || !title || !title.Dispatcher().HasThreadAccess() || !title.XamlRoot() ||
            title.XamlRoot().Content() != island.Content())
            return false;
        Title preview;
        preview.row = InsetRow(title);
        if (!preview.row || !preview.row.Children().Size() || preview.row.Children().Size() > 2)
            return false;
        preview.insetTitle = title;
        preview.modalFrame = modal;
        preview.navigationRoot = title.XamlRoot();
        preview.wrapper = island.Content().try_as<c::UserControl>();
        preview.navigation = std::make_unique<NavigationCaption>();
        preview.navigation->island = island;
        return preview.Identify() && preview.insetBack;
    }
    // The host supplies the full-width title control itself and keeps its
    // drag handler outside the new buttons' input route.
    static std::shared_ptr<Title> AttachInsetTitle(x::FrameworkElement const &title, NavigationCaption commands,
                                                   c::Frame const &modal = nullptr) noexcept {
        try {
            if (!title || !title.Dispatcher().HasThreadAccess())
                return {};
            return AttachHostCaption(InsetRow(title), nullptr, nullptr, nullptr, std::move(commands), title, nullptr,
                                     nullptr, modal);
        } catch (...) {
            return {};
        }
    }
    bool RebindInsetTitle(x::FrameworkElement const &title, c::Frame const &modal = nullptr) noexcept {
        if (updating || !navigation || !title)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            modalFrame = modal;
            if (BindNavigation(InsetRow(title), nullptr, nullptr, nullptr, title))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // The host identifies its existing drag row on the current page.
    static std::shared_ptr<Title> AttachPageIconTitle(c::Page const &surface, c::Grid const &title,
                                                      NavigationCaption commands) noexcept {
        if (!surface)
            return {};
        return AttachHostCaption(title, nullptr, nullptr, nullptr, std::move(commands), nullptr, nullptr, surface);
    }
    bool RebindPageIconTitle(c::Page const &surface, c::Grid const &title) noexcept {
        if (updating || !navigation || !surface || !title)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            auto modal = dialogActive ? pageDialog : nullptr;
            ResetTemplate();
            if (BindNavigation(title, nullptr, nullptr, nullptr, nullptr, nullptr, surface)) {
                if (modal && pageDialog == modal) {
                    dialogActive = true;
                    Update(false);
                }
                return suppressed || WaitingForShow();
            }
        } catch (...) {
        }
        Close();
        return false;
    }
    // The host confirms that the original title in this form is the window
    // drag surface and excludes the active controls from dragging.
    static std::shared_ptr<Title> AttachFormTitle(c::Grid const &content, c::Grid const &title,
                                                  NavigationCaption commands) noexcept {
        if (!content)
            return {};
        return AttachHostCaption(title, nullptr, nullptr, nullptr, std::move(commands), nullptr, content);
    }
    bool RebindFormTitle(c::Grid const &content, c::Grid const &title) noexcept {
        if (updating || !navigation || !content || !title)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            if (BindNavigation(title, nullptr, nullptr, nullptr, nullptr, content))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // The supplied rectangle is the actual drag surface. The application
    // owns both the title image and text. Never reparent either of them.
    static std::shared_ptr<Title> AttachIconTitle(c::Grid const &title, x::Shapes::Rectangle const &drag,
                                                  NavigationCaption commands) noexcept {
        return AttachHostCaption(title, nullptr, nullptr, drag, std::move(commands));
    }
    bool RebindIconTitle(c::Grid const &title, x::Shapes::Rectangle const &drag) noexcept {
        if (updating || !navigation || !drag)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            if (BindNavigation(title, nullptr, nullptr, drag))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // Bind only the host-confirmed top-level navigation grid. The separate
    // native caption must be reversible, including accessibility and input.
    static std::shared_ptr<Title> AttachNavigation(c::Grid const &title, x::FrameworkElement const &field,
                                                   x::FrameworkElement const &account, NavigationCaption commands,
                                                   c::Frame const &modal = nullptr) noexcept {
        return AttachHostCaption(title, field, account, nullptr, std::move(commands), nullptr, nullptr, nullptr, modal);
    }
    bool RebindNavigation(c::Grid const &title, x::FrameworkElement const &field, x::FrameworkElement const &account,
                          c::Frame const &modal = nullptr) noexcept {
        if (updating || !navigation)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            modalFrame = modal;
            if (BindNavigation(title, field, account))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // The host identifies its original close command and optional teaching
    // tip. Do not infer a caption from button names or the frame's contents.
    static std::shared_ptr<Title> AttachFrameBand(x::Hosting::DesktopWindowXamlSource const &source,
                                                  c::Button const &close, CaptionEvents events,
                                                  x::FrameworkElement const &tip = nullptr,
                                                  std::function<bool()> verifyFrame = {}) noexcept {
        try {
            if (!source || !close || !close.Dispatcher().HasThreadAccess() || !events.reserve)
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            self->source = source;
            self->events = std::move(events);
            self->frameSuppressed = std::move(verifyFrame);
            return self->BindFrameBand(close, tip) ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
    bool RebindFrameBand(c::Button const &close, x::FrameworkElement const &tip = nullptr) noexcept {
        if (updating || !source || !bandClose)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            if (BindFrameBand(close, tip))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    // The host identifies an exclusive drag element. It must not start
    // drags on events routed through the entire title row.
    static std::shared_ptr<Title> AttachGripperTitle(x::Hosting::DesktopWindowXamlSource const &source,
                                                     c::Grid const &title, x::FrameworkElement const &drag,
                                                     c::Button const &close, CaptionEvents events) noexcept {
        try {
            if (!source || !title || !title.Dispatcher().HasThreadAccess() || !events.invoke || !events.reserve)
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            self->source = source;
            self->events = std::move(events);
            return self->BindGripper(title, drag, close) ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
    bool RebindGripperTitle(c::Grid const &title, x::FrameworkElement const &drag, c::Button const &close) noexcept {
        if (updating || !source || !grip)
            return false;
        try {
            if (!row.Dispatcher().HasThreadAccess())
                return false;
            ResetTemplate();
            if (BindGripper(title, drag, close))
                return true;
        } catch (...) {
        }
        Close();
        return false;
    }
    static std::shared_ptr<Title> AttachPageTitle(x::Hosting::DesktopWindowXamlSource const &source,
                                                  c::Grid const &title, c::Button const &close,
                                                  CaptionEvents events) noexcept {
        try {
            if (!source || !title || !close || !title.Dispatcher().HasThreadAccess() || !events.invoke ||
                !events.reserve)
                return {};
            auto content = source.Content();
            auto self = std::shared_ptr<Title>(new Title);
            if (!content || !(self->page = content.try_as<c::Page>()))
                return {};
            self->source = source;
            self->events = std::move(events);
            return self->Bind(title, close, nullptr, nullptr) ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
    // Called by the frame on the XAML UI thread, after materializing the
    // template and before revealing this view. The confirmed XamlRoot
    // cannot be silently replaced by another window during Rebind.
    static std::shared_ptr<Title> AttachFramePresenter(x::XamlRoot const &root, c::Grid const &title,
                                                       c::Button const &close, c::Button const &minimize,
                                                       c::Button const &maximizeRestore,
                                                       ApplicationFrameCaption frame) noexcept {
        return BindFrame(root, title, close, minimize, maximizeRestore, std::move(frame), nullptr);
    }

  private:
    static std::shared_ptr<Title> BindFrame(x::XamlRoot const &root, c::Grid const &title, c::Button const &close,
                                            c::Button const &minimize, c::Button const &maximizeRestore,
                                            ApplicationFrameCaption frame, x::UIElement const &content) noexcept {
        try {
            if (!root || !title || !close || !title.Dispatcher().HasThreadAccess() || root != title.XamlRoot() ||
                !frame.commands.reserve || (!frame.commands.invoke && frame.commands.enabled) ||
                !frame.originalsSuppressed || !frame.acceptsInput)
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            self->navigationRoot = root;
            self->coreContent = content;
            self->events = std::move(frame.commands);
            self->frameSuppressed = std::move(frame.originalsSuppressed);
            self->frameInput = std::move(frame.acceptsInput);
            self->compactFrame = title.ColumnDefinitions().Size() == 2;
            return self->Bind(title, close, minimize, maximizeRestore) ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
    // The desktop getter may stay null until activation. Share a single
    // first assignment guard across both kinds of CoreWindow caption.
    static bool AssignHidden(x::Window const &host, x::UIElement const &content) {
        using Core = winrt::Windows::UI::Core::CoreWindow;
        auto core = host.CoreWindow();
        if (!core || core != Core::GetForCurrentThread() || core.Visible() || host.Content() || !content ||
            content.XamlRoot())
            return false;
        static thread_local winrt::weak_ref<Core> assigned;
        if (assigned.get() == core)
            return false;
        assigned = winrt::make_weak(core);
        try {
            host.Content(content);
        } catch (...) {
            assigned = {};
            throw;
        }
        return true;
    }

  public:
    static std::shared_ptr<Title> AttachCorePresenter(c::Grid const &title, c::Button const &close,
                                                      c::Button const &minimize, c::Button const &maximizeRestore,
                                                      CaptionEvents events, std::function<bool()> suppressedByFrame,
                                                      x::UIElement const &initialContent = nullptr) noexcept {
        try {
            if (!title || !close || !title.Dispatcher().HasThreadAccess() || !suppressedByFrame ||
                (!events.invoke && events.enabled) || !events.reserve)
                return {};
            auto host = x::Window::Current();
            if (!host)
                return {};
            auto core = host.CoreWindow();
            if (!core || core != winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread())
                return {};
            // Optional initial commit replaces the host's own Window.Content
            // assignment. A desktop CoreWindow can return null from the getter
            // even after a successful assignment. Only accept a detached tree
            // that this call connected, never another island on this thread.
            if (initialContent) {
                if (title.XamlRoot() || !AssignHidden(host, initialContent))
                    return {};
            }
            auto root = title.XamlRoot();
            if (!root)
                return {};
            auto current = [root, core, initialContent] {
                auto window = x::Window::Current();
                if (!window || window.CoreWindow() != core)
                    return false;
                auto reported = window.Content();
                if (!initialContent)
                    return reported && reported == root.Content();
                if (initialContent.XamlRoot() != root || (reported && reported != initialContent))
                    return false;
                return !root.IsHostVisible() || root.Content() == initialContent;
            };
            if (!current())
                return {};
            return BindFrame(root, title, close, minimize, maximizeRestore,
                             {std::move(events),
                              [current, verify = std::move(suppressedByFrame)] { return current() && verify(); },
                              [current, core, root, initialContent] {
                                  return current() && core.Visible() && core.IsInputEnabled() &&
                                         (!initialContent || root.IsHostVisible());
                              }},
                             initialContent);
        } catch (...) {
            return {};
        }
    }
    static std::shared_ptr<Title> Attach(x::Hosting::DesktopWindowXamlSource const &source, c::Grid const &title,
                                         c::Button const &close, c::Button const &minimize = nullptr,
                                         c::Button const &maximizeRestore = nullptr,
                                         CaptionEvents events = {}) noexcept {
        try {
            if (!source || !title || !close || !title.Dispatcher().HasThreadAccess())
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            if (bool(events.invoke) != bool(events.reserve))
                return {};
            self->events = std::move(events);
            self->source = source;
            return self->Bind(title, close, minimize, maximizeRestore) ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
};
} // namespace styler::island
