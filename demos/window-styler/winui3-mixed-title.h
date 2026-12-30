#pragma once
// WinUI 3 host integration for a custom caption whose trailing Grid mixes
// window commands with view actions. The host provides the two command
// identities, their original handlers and any separate input reservation.
#include <windows.h>
#include <unknwn.h>
#pragma push_macro("GetCurrentTime")
#undef GetCurrentTime
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Data.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include "xaml-light.h"
#pragma pop_macro("GetCurrentTime")
#include "native-caption-access.h"
#include "native-composed-frame.h"
#include <commctrl.h>
#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "oleacc.lib")
#endif
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

namespace styler::mixed_title {
namespace x = winrt::Microsoft::UI::Xaml;
namespace c = x::Controls;
namespace w = winrt::Microsoft::UI::Windowing;
using Value = winrt::Windows::Foundation::IInspectable;

struct Handlers {
    std::function<void(c::Button const &)> invoke;
    // Acquire only after insertion. On refusal keep existing routing intact.
    std::function<bool(bool)> reserve;
};

class Title final : public std::enable_shared_from_this<Title> {
    struct Watch {
        x::DependencyObject object;
        x::DependencyProperty property;
        int64_t token;
    };
    using Action = x::Input::ICommand;
    struct Forward : winrt::implements<Forward, Action> {
        std::weak_ptr<Title> owner;
        unsigned index;
        Action target;
        std::function<void()> repaint;
        Forward(std::weak_ptr<Title> self, unsigned i, Action const &action, std::function<void()> refresh)
            : owner(self), index(i), target(action), repaint(std::move(refresh)) {}
        winrt::event_token CanExecuteChanged(winrt::Windows::Foundation::EventHandler<Value> const &handler) {
            // WinUI can delay IsEnabledChanged for a command-coerced value.
            // Read the effective state after the original handler, without a
            // second CanExecute call or a strong reference to the button.
            return target.CanExecuteChanged([handler, refresh = repaint](auto const &from, auto const &args) {
                handler(from, args);
                refresh();
            });
        }
        void CanExecuteChanged(winrt::event_token token) {
            target.CanExecuteChanged(token);
        }
        bool CanExecute(Value const &parameter) {
            return target.CanExecute(parameter);
        }
        void Execute(Value const &parameter) {
            auto live = owner.lock();
            Action self = *this;
            auto valid = [&] {
                return live && live->Ready() && live->commands[index].forward == self &&
                       live->commands[index].light.IsEnabled() &&
                       live->commands[index].source.CommandParameter() == parameter;
            };
            if (valid() && target.CanExecute(parameter) && valid())
                target.Execute(parameter);
        }
    };
    struct Command {
        Action target{nullptr}, forward{nullptr};
        c::Button source{nullptr}, light{nullptr};
        Value enabled{nullptr}, visible{nullptr};
    };
    x::Window window{nullptr};
    c::UserControl view{nullptr};
    std::vector<c::Grid> path;
    c::Grid row{nullptr}, content{nullptr}, actions{nullptr};
    c::Border drag{nullptr};
    c::StackPanel lights{nullptr};
    c::ColumnDefinition first{nullptr}, last{nullptr};
    Value oldColumn{nullptr};
    std::array<Command, 2> commands;
    std::vector<Watch> watches;
    w::AppWindow presenterSource{nullptr};
    winrt::event_token presentation{}, closed{};
    Handlers handlers;
    c::ControlTemplate keyStyle{nullptr};
    bool useCommands{};
    bool editing{}, placed{}, acquired{}, suppressed{};
    int32_t contentColumn{};
    Title() = default;

    // HasTitleBar=false still permits a separate Win32 caption provider.
    // The host retains its own input reservation and command handlers.
    HWND captionWindow{};
    ComposedCaptionFrame frame;
    winrt::com_ptr<IAccessible> hiddenCaption;

    static LRESULT CALLBACK CaptionProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref) {
        auto self = reinterpret_cast<Title *>(ref)->weak_from_this().lock();
        if (!self || self->captionWindow != h)
            return DefSubclassProc(h, msg, wParam, lParam);
        if (msg == WM_ACTIVATE)
            for (unsigned i = 0; i < self->commands.size(); ++i)
                styler::winui_light::XamlLight::Paint(self->commands[i].light, i, LOWORD(wParam) != WA_INACTIVE);
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(h, CaptionProc, id);
            self->captionWindow = nullptr;
            self->frame.border.Forget(h);
            self->frame = {};
        } else if (msg == WM_GETMINMAXINFO && lParam) {
            return self->frame.AfterLimits(h, wParam, lParam, CaptionProc, id, ref);
        } else if (msg == WM_STYLECHANGING && wParam == WPARAM(GWL_STYLE) && lParam) {
            return NativeCaptionFrame::AfterStyle(h, wParam, lParam, CaptionProc, id, ref,
                                                  [&self](STYLESTRUCT &style) { self->frame.GuardRefresh(style); });
        } else if (msg == WM_GETOBJECT && static_cast<LONG>(lParam) == OBJID_TITLEBAR && self->suppressed &&
                   self->acquired && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_CONTEXTHELP) && self->Current()) {
            if (const auto result = styler::HiddenCaption::Reply(wParam, self->hiddenCaption))
                return result;
        }
        return self->frame.Route(
            h, msg, wParam, lParam, [&] { return DefSubclassProc(h, msg, wParam, lParam); },
            [&] { return self->captionWindow == h; });
    }
    bool RetireNative() {
        if (!captionWindow) {
            auto h = reinterpret_cast<HWND>(window.AppWindow().Id().Value);
            if (!h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
                return false;
            // Start watching even a borderless host. It may acquire a
            // native caption while its original action row stays hidden.
            if (!SetWindowSubclass(h, CaptionProc, UINT_PTR(this), DWORD_PTR(this)))
                return false;
            captionWindow = h;
        }
        return frame.RetireProxy(captionWindow) && captionWindow;
    }
    void RestoreNative() noexcept {
        if (!captionWindow)
            return;
        auto h = captionWindow;
        captionWindow = nullptr;
        RemoveWindowSubclass(h, CaptionProc, UINT_PTR(this));
        frame.Restore(h);
    }

    static bool Flat(x::Thickness const &value) {
        return !value.Left && !value.Right && !value.Top;
    }
    // Direct composition changes need not invalidate measure or set a local
    // RenderTransform. Check the title path at handoff and at command time.
    static bool Untransformed(x::FrameworkElement const &element) {
        using namespace winrt::Windows::Foundation::Numerics;
        return element.Scale() == float3{1, 1, 1} && element.Translation() == float3{0, 0, 0} && !element.Rotation() &&
               element.TransformMatrix() == float4x4::identity() &&
               element.ReadLocalValue(x::UIElement::RenderTransformProperty()) == x::DependencyProperty::UnsetValue();
    }
    static bool Full(c::Grid const &grid) {
        return grid.Visibility() == x::Visibility::Visible && grid.IsHitTestVisible() &&
               grid.HorizontalAlignment() == x::HorizontalAlignment::Stretch && std::isnan(grid.Width()) &&
               std::isinf(grid.MaxWidth()) && !grid.Clip() && Untransformed(grid) && Flat(grid.Margin()) &&
               Flat(grid.Padding()) && Flat(grid.BorderThickness());
    }
    // Follow only a single, full-width first row of the actual window.
    bool ReadPath() {
        auto root = window.Content();
        if (!root)
            return false;
        if ((view = root.try_as<c::UserControl>()))
            root = view.Content();
        auto grid = root ? root.try_as<c::Grid>() : nullptr;
        while (grid && grid != row && path.size() < 6) {
            path.push_back(grid);
            grid = FirstRow(grid);
        }
        return grid == row && !path.empty();
    }
    static c::Grid FirstRow(c::Grid const &grid) {
        if (!Full(grid) || grid.ColumnDefinitions().Size())
            return nullptr;
        c::Grid firstRow{nullptr};
        const bool hasBodyRow = grid.RowDefinitions().Size() > 1;
        for (auto const &element : grid.Children()) {
            auto child = element.try_as<x::FrameworkElement>();
            if (!child)
                return nullptr;
            if (c::Grid::GetRow(child)) {
                // Out-of-range rows share the last row, including an implicit one.
                if (!hasBodyRow)
                    return nullptr;
                continue;
            }
            if (firstRow || c::Grid::GetColumn(child) || c::Grid::GetRowSpan(child) != 1 ||
                c::Grid::GetColumnSpan(child) != 1 || !(firstRow = child.try_as<c::Grid>()))
                return nullptr;
        }
        return firstRow;
    }
    static bool ThreeColumns(c::Grid const &grid, bool centerStretches) {
        auto columns = grid.ColumnDefinitions();
        if (columns.Size() != 3 || grid.RowDefinitions().Size())
            return false;
        for (unsigned i = 0; i < 3; ++i) {
            auto col = columns.GetAt(i);
            auto width = col.Width();
            if (i == 1 && centerStretches) {
                if (width.GridUnitType != x::GridUnitType::Star || width.Value <= 0 || !std::isinf(col.MaxWidth()))
                    return false;
            } else if (width.GridUnitType != x::GridUnitType::Auto)
                return false;
        }
        return true;
    }
    static bool In(c::Grid const &grid, x::FrameworkElement const &item, int col) {
        uint32_t index{};
        return grid.Children().IndexOf(item, index) && c::Grid::GetColumn(item) == col &&
               c::Grid::GetColumnSpan(item) == 1 && !c::Grid::GetRow(item) && c::Grid::GetRowSpan(item) == 1;
    }
    bool Eligible() const {
        auto caption = window.AppWindow();
        auto presenter = caption.Presenter().try_as<w::OverlappedPresenter>();
        if (!presenter || presenter.HasTitleBar() || !window.ExtendsContentIntoTitleBar())
            return false;
        if (view) {
            if (window.Content() != view || view.Content() != path.front() || !Flat(view.Margin()) ||
                !Flat(view.Padding()) || !Flat(view.BorderThickness()) || !view.IsHitTestVisible() ||
                !view.IsEnabled() || view.Visibility() != x::Visibility::Visible || view.Clip() ||
                !Untransformed(view) || view.HorizontalAlignment() != x::HorizontalAlignment::Stretch ||
                !std::isnan(view.Width()) || !std::isinf(view.MaxWidth()))
                return false;
        } else if (window.Content() != path.front())
            return false;
        for (size_t i = 0; i < path.size(); ++i)
            if (FirstRow(path[i]) != (i + 1 == path.size() ? row : path[i + 1]))
                return false;
        if (!Full(row) || !Full(content) || row.ColumnSpacing() || row.RowDefinitions().Size() ||
            !In(row, content, contentColumn) || content.GetBindingExpression(c::Grid::ColumnProperty()) ||
            !ThreeColumns(content, true) || !ThreeColumns(actions, false) || !In(content, drag, 1) ||
            !In(content, actions, 2) || drag.Child() || drag.Visibility() != x::Visibility::Visible ||
            actions.Visibility() != x::Visibility::Visible || !actions.IsHitTestVisible() ||
            !In(actions, commands[0].source, 2) || !In(actions, commands[1].source, 1))
            return false;
        auto defs = row.ColumnDefinitions();
        if (placed) {
            if (defs.Size() != 2 || defs.GetAt(0) != first || defs.GetAt(1) != last || row.Children().Size() != 2 ||
                !In(row, lights, 1 - contentColumn))
                return false;
        } else if (defs.Size() || row.Children().Size() != 1)
            return false;
        for (auto const &cmd : commands) {
            auto const &button = cmd.source;
            if (!button.IsHitTestVisible() ||
                (useCommands ? !button.Command()
                             : (button.Command() ||
                                button.GetBindingExpression(c::Primitives::ButtonBase::CommandProperty()))) ||
                button.GetBindingExpression(c::Control::IsEnabledProperty()) ||
                button.GetBindingExpression(x::UIElement::VisibilityProperty()))
                return false;
            if (!suppressed) {
                if (button.Visibility() != x::Visibility::Visible)
                    return false;
                // WinUI applies CanExecute before the first layout. A disabled
                // command need not disqualify the other key. Let WinUI evaluate
                // the proxy too, then require agreement before reserving input.
                if (!button.IsEnabled()) {
                    if (!useCommands || (cmd.forward && cmd.light.IsEnabled()))
                        return false;
                    auto local = button.ReadLocalValue(c::Control::IsEnabledProperty());
                    if (local != x::DependencyProperty::UnsetValue() && !winrt::unbox_value_or<bool>(local, false))
                        return false;
                }
            }
        }
        return true;
    }
    // A reservation callback may replace the original buttons, and collection
    // edits need not raise a property notification before an automation click.
    bool Current() const noexcept {
        try {
            if (!window || !placed || !Eligible() ||
                contentColumn != (row.FlowDirection() == x::FlowDirection::RightToLeft ? 0 : 1) ||
                first.Width().GridUnitType != (contentColumn ? x::GridUnitType::Auto : x::GridUnitType::Star) ||
                last.Width().GridUnitType != (contentColumn ? x::GridUnitType::Star : x::GridUnitType::Auto) ||
                !Untransformed(lights) || !Flat(lights.Margin()) || lights.Padding() != x::Thickness{8, 0, 8, 0} ||
                lights.FlowDirection() != x::FlowDirection::LeftToRight ||
                lights.Orientation() != c::Orientation::Horizontal || !lights.IsHitTestVisible() ||
                lights.Visibility() != x::Visibility::Visible || lights.Children().Size() != commands.size())
                return false;
            unsigned index{};
            for (auto const &cmd : commands) {
                if (lights.Children().GetAt(index++) != cmd.light || (!useCommands && !cmd.light.IsEnabled()) ||
                    !Untransformed(cmd.light) || !cmd.light.IsHitTestVisible() ||
                    cmd.light.Visibility() != x::Visibility::Visible || cmd.light.Command() != cmd.forward)
                    return false;
                if (useCommands && (!cmd.forward || cmd.target != cmd.source.Command() ||
                                    cmd.light.CommandParameter() != cmd.source.CommandParameter()))
                    return false;
                if (suppressed && (cmd.source.IsEnabled() || cmd.source.Visibility() != x::Visibility::Collapsed))
                    return false;
            }
            return true;
        } catch (...) {
            return false;
        }
    }
    static void Restore(x::FrameworkElement const &item, x::DependencyProperty const &property, Value const &value) {
        if (item.GetBindingExpression(property))
            return;
        if (value == x::DependencyProperty::UnsetValue())
            item.ClearValue(property);
        else
            item.SetValue(property, value);
    }
    void Place() {
        const int next = row.FlowDirection() == x::FlowDirection::RightToLeft ? 0 : 1;
        if (placed && next == contentColumn)
            return;
        const x::GridLength automatic{1, x::GridUnitType::Auto}, remaining{1, x::GridUnitType::Star};
        first.Width(next ? automatic : remaining);
        last.Width(next ? remaining : automatic);
        if (!placed) {
            oldColumn = content.ReadLocalValue(c::Grid::ColumnProperty());
            placed = true;
            row.ColumnDefinitions().Append(first);
            row.ColumnDefinitions().Append(last);
            row.Children().Append(lights);
        }
        contentColumn = next;
        c::Grid::SetColumn(content, next);
        c::Grid::SetColumn(lights, 1 - next);
    }
    bool Ready() const noexcept {
        return acquired && suppressed && !editing && Current() && captionWindow && IsWindowEnabled(captionWindow) &&
               IsWindowVisible(captionWindow) && !IsIconic(captionWindow);
    }
    static void RetireKey(c::Button const &key) noexcept {
        try {
            key.IsHitTestVisible(false);
            key.IsEnabled(false);
            key.ReleasePointerCaptures();
            key.Command(nullptr);
            key.CommandParameter(nullptr);
        } catch (...) {
        }
    }
    void Revert() noexcept {
        if (useCommands)
            for (auto &cmd : commands) {
                cmd.forward = cmd.target = nullptr;
                if (cmd.light)
                    RetireKey(cmd.light);
            }
        RestoreNative();
        if (suppressed) {
            suppressed = false;
            for (auto const &cmd : commands) {
                try {
                    Restore(cmd.source, c::Control::IsEnabledProperty(), cmd.enabled);
                } catch (...) {
                }
                try {
                    Restore(cmd.source, x::UIElement::VisibilityProperty(), cmd.visible);
                } catch (...) {
                }
            }
        }
        if (placed) {
            placed = false;
            uint32_t index{};
            try {
                if (row.Children().IndexOf(lights, index))
                    row.Children().RemoveAt(index);
            } catch (...) {
            }
            try {
                if (c::Grid::GetColumn(content) == contentColumn)
                    Restore(content, c::Grid::ColumnProperty(), oldColumn);
            } catch (...) {
            }
            contentColumn = 0;
            for (auto const &col : {first, last})
                try {
                    auto defs = row.ColumnDefinitions();
                    if (defs.IndexOf(col, index))
                        defs.RemoveAt(index);
                } catch (...) {
                }
        }
        if (acquired) {
            acquired = false;
            try {
                handlers.reserve(false);
            } catch (...) {
            }
        }
    }
    void WatchProperty(x::DependencyObject const &obj, x::DependencyProperty const &dp) {
        auto id = obj.RegisterPropertyChangedCallback(dp, [weak = weak_from_this()](auto const &, auto const &) {
            if (auto self = weak.lock())
                self->Refresh();
        });
        try {
            watches.push_back({obj, dp, id});
        } catch (...) {
            obj.UnregisterPropertyChangedCallback(dp, id);
            throw;
        }
    }
    void Observe() {
        auto watchWidth = [&](x::FrameworkElement const &element) {
            for (auto const &dp :
                 {x::FrameworkElement::MarginProperty(), x::FrameworkElement::WidthProperty(),
                  x::FrameworkElement::MaxWidthProperty(), x::FrameworkElement::HorizontalAlignmentProperty(),
                  x::UIElement::VisibilityProperty(), x::UIElement::IsHitTestVisibleProperty(),
                  x::UIElement::ClipProperty(), x::UIElement::RenderTransformProperty()})
                WatchProperty(element, dp);
        };
        auto watchGrid = [&](c::Grid const &grid) {
            watchWidth(grid);
            WatchProperty(grid, c::Grid::PaddingProperty());
            WatchProperty(grid, c::Grid::BorderThicknessProperty());
            WatchProperty(grid, c::Grid::RowProperty());
            WatchProperty(grid, c::Grid::ColumnProperty());
            WatchProperty(grid, c::Grid::ColumnSpanProperty());
            WatchProperty(grid, c::Grid::RowSpanProperty());
        };
        for (size_t i = 0; i < path.size(); ++i) {
            auto const &grid = path[i];
            watchGrid(grid);
            auto const &branch = i + 1 == path.size() ? row : path[i + 1];
            for (auto const &child : grid.Children())
                if (child != branch)
                    WatchProperty(child, c::Grid::RowProperty());
        }
        if (view) {
            watchWidth(view);
            WatchProperty(view, c::Control::IsEnabledProperty());
            WatchProperty(view, c::Control::PaddingProperty());
            WatchProperty(view, c::Control::BorderThicknessProperty());
        }
        watchGrid(row);
        watchGrid(content);
        WatchProperty(row, x::FrameworkElement::FlowDirectionProperty());
        WatchProperty(row, c::Grid::ColumnSpacingProperty());
        for (auto const &item : {drag.as<x::FrameworkElement>(), actions.as<x::FrameworkElement>()}) {
            WatchProperty(item, x::UIElement::VisibilityProperty());
            WatchProperty(item, c::Grid::ColumnProperty());
        }
        WatchProperty(actions, x::UIElement::IsHitTestVisibleProperty());
        for (auto const &cmd : commands)
            for (auto const &dp :
                 {c::Control::IsEnabledProperty(), x::UIElement::VisibilityProperty(),
                  c::Primitives::ButtonBase::CommandProperty(), c::Primitives::ButtonBase::CommandParameterProperty(),
                  c::Grid::ColumnProperty(), x::UIElement::IsHitTestVisibleProperty()})
                WatchProperty(cmd.source, dp);
        for (auto const &grid : {content, actions})
            for (auto const &col : grid.ColumnDefinitions()) {
                WatchProperty(col, c::ColumnDefinition::WidthProperty());
                WatchProperty(col, c::ColumnDefinition::MaxWidthProperty());
            }
        // Explicit tokens also support event sources that cannot be held
        // by an auto-revoker's WinRT weak reference.
        presenterSource = window.AppWindow();
        presentation = presenterSource.Changed([weak = weak_from_this()](auto const &, auto const &change) {
            if (change && change.DidPresenterChange()) {
                if (auto self = weak.lock())
                    self->Refresh();
            }
        });
        closed = window.Closed([weak = weak_from_this()](auto const &, auto const &) {
            if (auto self = weak.lock())
                self->Close();
        });
    }
    void MakeLights() {
        lights = c::StackPanel();
        lights.Orientation(c::Orientation::Horizontal);
        lights.FlowDirection(x::FlowDirection::LeftToRight);
        lights.VerticalAlignment(x::VerticalAlignment::Center);
        lights.Padding({8, 0, 8, 0});
        first = c::ColumnDefinition();
        last = c::ColumnDefinition();
        keyStyle = x::Markup::XamlReader::Load(
                       L"<ControlTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" "
                       L"TargetType=\"Button\"><ContentPresenter Content=\"{TemplateBinding Content}\" "
                       L"HorizontalContentAlignment=\"Center\" VerticalContentAlignment=\"Center\" "
                       L"Background=\"Transparent\"/></ControlTemplate>")
                       .as<c::ControlTemplate>();
        if (!useCommands)
            SyncKeys();
    }
    void SyncKeys() {
        for (unsigned i = 0; i < commands.size(); ++i) {
            auto &cmd = commands[i];
            auto action = cmd.source.Command();
            auto parameter = cmd.source.CommandParameter();
            if (cmd.light &&
                (!useCommands || (cmd.forward && cmd.target == action && cmd.light.CommandParameter() == parameter)))
                continue;
            c::Button key;
            key.Template(keyStyle);
            auto name = x::Automation::AutomationProperties::GetName(commands[i].source);
            if (name.empty())
                name = i ? L"Minimize" : L"Close";
            x::Automation::AutomationProperties::SetName(key, name);
            auto repaint = styler::winui_light::XamlLight::Configure(key, i);
            Action proxy{nullptr};
            if (useCommands) {
                proxy = winrt::make<Forward>(weak_from_this(), i, action, repaint);
                key.CommandParameter(parameter);
                key.Command(proxy);
                repaint();
            } else
                key.Click([weak = weak_from_this(), i](auto const &, auto const &) {
                    auto live = weak.lock();
                    // EnableWindow on a modal owner does not disable its XAML tree.
                    // Keep the reservation while blocked, without changing host controls.
                    if (live && live->Ready()) {
                        auto call = live->handlers.invoke;
                        auto source = live->commands[i].source;
                        call(source);
                    }
                });
            // A press on the old button must never execute a replacement command.
            if (cmd.light) {
                lights.Children().SetAt(i, key);
                RetireKey(cmd.light);
            } else
                lights.Children().Append(key);
            cmd.light = key;
            cmd.target = action;
            cmd.forward = proxy;
        }
    }

  public:
    Title(Title const &) = delete;
    Title &operator=(Title const &) = delete;
    ~Title() {
        Close();
    }
    void Close() noexcept {
        if (!window)
            return;
        editing = true;
        if (presentation.value && presenterSource)
            presenterSource.Changed(presentation);
        if (closed.value)
            window.Closed(closed);
        presenterSource = nullptr;
        for (auto const &w : watches)
            try {
                w.object.UnregisterPropertyChangedCallback(w.property, w.token);
            } catch (...) {
            }
        watches.clear();
        Revert();
        handlers = {};
        window = nullptr;
    }
    bool Refresh() noexcept {
        if (!window || editing)
            return suppressed;
        editing = true;
        try {
            if (!Eligible())
                Revert();
            else {
                if (useCommands)
                    SyncKeys();
                Place();
                if (!Eligible())
                    winrt::throw_hresult(E_FAIL);
                if (!acquired) {
                    if (!handlers.reserve(true)) {
                        Revert();
                        editing = false;
                        return false;
                    }
                    acquired = true;
                    if (!Current()) {
                        Revert();
                        editing = false;
                        return false;
                    }
                }
                if (!suppressed)
                    for (auto &cmd : commands) {
                        cmd.enabled = cmd.source.ReadLocalValue(c::Control::IsEnabledProperty());
                        cmd.visible = cmd.source.ReadLocalValue(x::UIElement::VisibilityProperty());
                    }
                const bool acquiring = !suppressed;
                suppressed = true;
                for (auto const &cmd : commands) {
                    if (cmd.source.Visibility() != x::Visibility::Collapsed)
                        cmd.source.Visibility(x::Visibility::Collapsed);
                    // A temporarily unavailable command can wake up later.
                    // Set the local override even if its effective value is false.
                    if (acquiring || cmd.source.IsEnabled())
                        cmd.source.IsEnabled(false);
                }
                if (!Current() || !RetireNative())
                    Revert();
            }
        } catch (...) {
            Revert();
        }
        editing = false;
        return suppressed;
    }
    // Only for hosts where the supplied Border is already the entire drag
    // reservation (SetTitleBar), unless a separate reservation is handed off.
    static std::shared_ptr<Title> AttachCommands(x::Window const &host, c::Grid const &title, c::Border const &dragArea,
                                                 c::Grid const &actionGrid, c::Button const &close,
                                                 c::Button const &minimize,
                                                 std::function<bool(bool)> reserve = {}) noexcept {
        if (!reserve)
            reserve = [](bool) { return true; };
        return Bind(host, title, dragArea, actionGrid, close, minimize, {{}, std::move(reserve)}, true);
    }
    static std::shared_ptr<Title> Attach(x::Window const &host, c::Grid const &title, c::Border const &dragArea,
                                         c::Grid const &actionGrid, c::Button const &close, c::Button const &minimize,
                                         Handlers callbacks) noexcept {
        return Bind(host, title, dragArea, actionGrid, close, minimize, std::move(callbacks), false);
    }

  private:
    static std::shared_ptr<Title> Bind(x::Window const &host, c::Grid const &title, c::Border const &dragArea,
                                       c::Grid const &actionGrid, c::Button const &close, c::Button const &minimize,
                                       Handlers callbacks, bool useCommands) noexcept {
        try {
            if (!host || !title || !dragArea || !actionGrid || !close || !minimize ||
                (!useCommands && !callbacks.invoke) || !callbacks.reserve ||
                !title.DispatcherQueue().HasThreadAccess() || title.Children().Size() != 1)
                return {};
            auto self = std::shared_ptr<Title>(new Title);
            self->useCommands = useCommands;
            self->window = host;
            self->row = title;
            self->drag = dragArea;
            self->content = title.Children().GetAt(0).try_as<c::Grid>();
            self->actions = actionGrid;
            self->commands[0].source = close;
            self->commands[1].source = minimize;
            self->handlers = std::move(callbacks);
            if (!self->content || !self->ReadPath() || !self->Eligible())
                return {};
            self->MakeLights();
            self->Observe();
            return self->Refresh() ? self : nullptr;
        } catch (...) {
            return {};
        }
    }
};
} // namespace styler::mixed_title
