#pragma once
// Included inside the WinUI adapter's implementation namespace.
#include "winui3-caption-buttons.h"

struct StandardTitle;
bool LiveTitle(HWND hwnd, StandardTitle const *title);
void EndPositioning(HWND hwnd, StandardTitle const *title);
void RestoreBoundToolbar(HWND hwnd, StandardTitle const *title) noexcept;

// Keep the native TitleBar's own passthrough and drag handling. Its left
// header is a real template slot, but normally follows Back and PaneToggle.
struct StandardTitle {
    c::TitleBar control{nullptr};
    c::Grid panel{nullptr};
    c::ContentPresenter header{nullptr};
    // Use an empty slot for 1.8 or for a standalone LeftHeader action.
    // Only 1.8 needs to publish a new group to update the input regions.
    // Prefer Content. If it already carries an action, the stock right
    // presenter can be moved without borrowing either application's binding.
    enum class SlotKind {
        Left,
        Content,
        Right,
        Unavailable
    };
    SlotKind destination{SlotKind::Left};
    bool Alternate() const {
        return destination == SlotKind::Content || destination == SlotKind::Right;
    }
    c::Grid contentGrid{nullptr};
    // When all three slots belong to the host, the stock presenter
    // can arrange the original button alongside the strip. Its Content
    // remains template-bound to LeftHeader, including future replacements.
    bool presented{}, hostTemplate{};
    c::ContentPresenter source{nullptr}, inner{nullptr};
    x::DataTemplate presentation{nullptr};
    c::DataTemplateSelector hostSelector{nullptr};
    bool legacy{}, pendingSlot{}, actionResized{}, titleResized{};
    bool AfterArrange() const {
        return legacy || Alternate() || presented;
    }
    c::StackPanel current{nullptr};
    x::IFrameworkElement::Loaded_revoker onFocus;
    // Shared headers always retain the application's original binding.
    c::Panel row{nullptr};
    c::ColumnDefinition extra{nullptr};
    winrt::Windows::Foundation::IInspectable savedHeader{nullptr};
    struct Move {
        x::FrameworkElement item;
        int32_t from, to;
    };
    std::vector<Move> moves;
    NativeCaptionButtons buttons;
    w::TitleBarHeightOption height{};
    bool mounted{}, collapsed{}, mirrored{}, waiting{}, positioning{};
    struct Watch {
        x::DependencyProperty property{nullptr};
        int64_t token{};
    };
    std::array<Watch, 9> watches{};
    size_t watchCount{};
    x::IFrameworkElement::Loaded_revoker onLoad;
    x::IFrameworkElement::LayoutUpdated_revoker activeIconLayout, outgoingLayout;
    c::Viewbox leavingIcon{nullptr};
    winrt::com_array<winrt::Windows::Graphics::RectInt32> frameworkIcon;
    x::IFrameworkElement::SizeChanged_revoker onRightSize, onContentSize, onTitleSize;
    x::IFrameworkElement::SizeChanged_revoker onRowSize;

    static bool Exposed(x::UIElement const &e) {
        return e.Visibility() == x::Visibility::Visible && e.IsHitTestVisible() && !e.Clip() &&
               e.ReadLocalValue(x::UIElement::RenderTransformProperty()) == x::DependencyProperty::UnsetValue();
    }
    static bool Natural(x::FrameworkElement const &e) {
        auto margin = e.Margin();
        return Exposed(e) && std::isnan(e.Width()) && std::isinf(e.MaxWidth()) && !margin.Left && !margin.Right &&
               !margin.Top;
    }
    static bool Full(x::FrameworkElement const &e) {
        // The strip inherits the entire content path. Frame, Page and
        // intermediate Grids can move without changing the title's size.
        return e.HorizontalAlignment() == x::HorizontalAlignment::Stretch && Natural(e) && Untransformed(e);
    }
    // Only unwrap the framework's full-width content chain. A nested Frame
    // within a page's body is not a window title host.
    // A suspended title must still be identifiable when its host stops
    // accepting input. Identity checks alone never authorize a mount.
    static c::Grid Page(x::UIElement const &root, c::Frame *owner = nullptr, c::Control *wrapper = nullptr,
                        bool identityOnly = false) {
        if (!root)
            return nullptr;
        x::UIElement content = root;
        if (winrt::get_class_name(content) == L"Microsoft.UI.Xaml.WindowChrome") {
            auto value = content.as<c::ContentControl>().Content();
            if (!value || !(content = value.try_as<x::UIElement>()))
                return nullptr;
        }
        if (auto frame = content.try_as<c::Frame>()) {
            if (!identityOnly &&
                (!Full(frame) || frame.Padding().Left || frame.Padding().Right || frame.Padding().Top ||
                 frame.BorderThickness().Left || frame.BorderThickness().Right || frame.BorderThickness().Top))
                return nullptr;
            if (owner)
                *owner = frame;
            auto value = frame.Content();
            if (!value || !(content = value.try_as<x::UIElement>()))
                return nullptr;
        }
        if (auto page = content.try_as<c::Page>()) {
            if (!identityOnly && (!Full(page) || page.Padding().Left || page.Padding().Right || page.Padding().Top))
                return nullptr;
            if (wrapper)
                *wrapper = page;
            content = page.Content();
        } else if (auto view = content.try_as<c::UserControl>()) {
            if (!identityOnly && (!Full(view) || view.Padding().Left || view.Padding().Right || view.Padding().Top))
                return nullptr;
            if (wrapper)
                *wrapper = view;
            content = view.Content();
        }
        return content ? content.try_as<c::Grid>() : nullptr;
    }
    // These composition properties can change without a RenderTransform
    // local value or a size notification. Do not derive a screen position.
    static bool Untransformed(x::FrameworkElement const &element) {
        using namespace winrt::Windows::Foundation::Numerics;
        return element.Scale() == float3{1, 1, 1} && element.Translation() == float3{0, 0, 0} && !element.Rotation() &&
               element.TransformMatrix() == float4x4::identity();
    }
    static bool NaturalStack(c::StackPanel const &actions) {
        return actions && Full(actions) && !actions.Padding().Left && !actions.Padding().Right &&
               !actions.BorderThickness().Left && !actions.BorderThickness().Right && actions.Opacity() > 0;
    }
    static bool CanShare(c::StackPanel const &actions) {
        return NaturalStack(actions) && actions.Orientation() == c::Orientation::Horizontal;
    }
    // When Content owns the lamps, the native LeftHeader presenter keeps
    // the application's action and its binding. Never insert into a button.
    static c::Primitives::ButtonBase DirectAction(winrt::Windows::Foundation::IInspectable const &item) {
        if (auto button = item.try_as<c::Button>())
            return button;
        // The link retains its own navigation target and command binding.
        if (auto link = item.try_as<c::HyperlinkButton>())
            return link;
        return item.try_as<c::Primitives::ToggleButton>();
    }
    static bool CanKeepHeader(x::UIElement const &element) {
        if (!element)
            return false;
        if (auto row = element.try_as<c::StackPanel>())
            return CanShare(row);
        return SafeButton(DirectAction(element));
    }
    static bool SafeButton(c::Primitives::ButtonBase const &button) {
        if (!button || !button.Content() || button.Visibility() != x::Visibility::Visible ||
            !button.IsHitTestVisible() || button.Opacity() <= 0)
            return false;
        return ButtonInFlow(button);
    }
    static bool ButtonInFlow(x::FrameworkElement const &button) {
        if (!Untransformed(button) || button.Clip())
            return false;
        auto margin = button.Margin();
        return margin.Left >= 0 && margin.Right >= 0 && margin.Top >= 0 && margin.Bottom >= 0 &&
               button.ReadLocalValue(x::UIElement::RenderTransformProperty()) == x::DependencyProperty::UnsetValue();
    }
    static bool FullGrid(c::Grid const &grid) {
        if (!grid || !Full(grid))
            return false;
        auto padding = grid.Padding();
        auto border = grid.BorderThickness();
        if (padding.Left || padding.Right || padding.Top || border.Left || border.Right || border.Top)
            return false;
        auto columns = grid.ColumnDefinitions();
        if (!columns.Size())
            return true;
        for (auto column : columns) {
            auto width = column.Width();
            if (width.GridUnitType == x::GridUnitType::Star && width.Value > 0 && std::isinf(column.MaxWidth()))
                return true;
        }
        return false;
    }
    static bool SpansFirstRow(c::Grid const &page, x::FrameworkElement const &item) {
        return !c::Grid::GetRow(item) && c::Grid::GetRowSpan(item) == 1 && !c::Grid::GetColumn(item) &&
               c::Grid::GetColumnSpan(item) >= int(page.ColumnDefinitions().Size());
    }
    static bool NaturalWidthAvailable(c::TitleBar const &title) {
        auto property = x::FrameworkElement::HorizontalAlignmentProperty();
        auto value = title.ReadLocalValue(property);
        return title.HorizontalAlignment() == x::HorizontalAlignment::Stretch &&
               !title.GetBindingExpression(property) &&
               (value == x::DependencyProperty::UnsetValue() ||
                value.try_as<winrt::Windows::Foundation::IReference<x::HorizontalAlignment>>());
    }
    static SlotKind FreeAlternate(c::TitleBar const &title) {
        if (!NaturalWidthAvailable(title) || !CanKeepHeader(title.LeftHeader()))
            return SlotKind::Unavailable;
        auto center = title.Content();
        if (!center && !title.GetBindingExpression(c::TitleBar::ContentProperty()))
            return SlotKind::Content;
        if (CanKeepHeader(center) && !title.RightHeader() &&
            !title.GetBindingExpression(c::TitleBar::RightHeaderProperty()))
            return SlotKind::Right;
        return SlotKind::Unavailable;
    }
    static bool NeedsAlternate(c::TitleBar const &bar) {
        auto left = bar.LeftHeader();
        return left && (!bar.try_as<c::ITitleBar2>() || DirectAction(left));
    }
    // The stock presenter need not stretch. Its exclusive Auto column
    // takes its natural width. A minimum or an inset could offset the lamps.
    static bool NaturalPresenter(c::ContentPresenter const &owner) {
        return Natural(owner) && !owner.MinWidth() && Untransformed(owner) && owner.Padding() == x::Thickness{} &&
               owner.BorderThickness() == x::Thickness{};
    }
    // 1.8 recomputes passthrough on a TitleBar property change. The
    // settings object has a single value, IconElement. An equivalent
    // transient object must expose the very same visual throughout.
    static bool DirectIcon(c::TitleBarTemplateSettings const &settings) {
        auto local = settings.ReadLocalValue(c::TitleBarTemplateSettings::IconElementProperty());
        auto icon = settings.IconElement();
        return local == icon || (!icon && local == x::DependencyProperty::UnsetValue());
    }
    static bool LocalBitmap(c::BitmapIconSource const &source) {
        auto uri = source.UriSource();
        if (!uri)
            return false;
        const auto scheme = uri.SchemeName();
        return scheme == L"ms-appx" || scheme == L"ms-appdata" || (scheme == L"file" && uri.Host().empty());
    }
    static bool MatchesBitmap(c::TitleBar const &bar, c::BitmapIconSource const &source, c::BitmapIcon const &icon) {
        if (!icon || !LocalBitmap(source) || source.ShowAsMonochrome() != icon.ShowAsMonochrome() ||
            !icon.UriSource() || !source.UriSource().Equals(icon.UriSource()))
            return false;
        // Before Loaded this only reserves a pending request. Finish checks
        // the realized visual again before suppressing native controls.
        if (!bar.IsLoaded())
            return true;
        if (!icon.IsLoaded() || icon.XamlRoot() != bar.XamlRoot())
            return false;
        // The stock 1.8 template creates the Image before its pixels. Input
        // belongs to the presenter even while the local URI is decoding.
        using Tree = x::Media::VisualTreeHelper;
        x::DependencyObject child = icon;
        for (unsigned depth = 0; depth < 4 && Tree::GetChildrenCount(child) == 1; ++depth) {
            child = Tree::GetChild(child, 0);
            if (auto image = child.try_as<c::Image>()) {
                if (!image.IsLoaded() || image.XamlRoot() != bar.XamlRoot())
                    return false;
                auto data = image.Source();
                if (!data)
                    return !image.GetBindingExpression(c::Image::SourceProperty());
                auto pixels = data.try_as<x::Media::Imaging::WriteableBitmap>();
                return pixels && pixels.PixelWidth() > 0 && pixels.PixelHeight() > 0;
            }
        }
        return false;
    }
    static bool CanRefreshLegacy(c::TitleBar const &bar) {
        auto prop = c::TitleBar::TemplateSettingsProperty();
        auto settings = bar.TemplateSettings();
        if (!settings || !DirectIcon(settings) || bar.GetBindingExpression(prop) ||
            bar.ReadLocalValue(prop) != settings)
            return false;
        // Keep the exact framework visual and its source. Never assign image
        // data, issue a load or exchange settings for an animated icon.
        auto source = bar.IconSource();
        auto icon = settings.IconElement();
        if (!source)
            return !icon;
        if (auto bitmap = source.try_as<c::BitmapIconSource>())
            return MatchesBitmap(bar, bitmap, icon.try_as<c::BitmapIcon>());
        if (auto path = source.try_as<c::PathIconSource>()) {
            // WinUI 1.8 may create a second icon during OnApplyTemplate.
            // Do not assign Data, clone geometry or force a template load.
            auto element = icon.try_as<c::PathIcon>();
            auto geometry = path.Data();
            if (!element || !geometry)
                return false;
            if (!bar.IsLoaded()) {
                // Only reserve a request for an unparented placeholder that
                // has released its geometry. Finish checks the generated
                // element again before handing over the native controls.
                return !element.IsLoaded() && !element.XamlRoot() && !element.Data() &&
                       !x::Media::VisualTreeHelper::GetParent(element) &&
                       !element.GetBindingExpression(c::PathIcon::DataProperty()) &&
                       !bar.GetBindingExpression(c::TitleBar::IconSourceProperty());
            }
            return element.IsLoaded() && element.XamlRoot() == bar.XamlRoot() && element.Data() == geometry;
        }
        return (source.try_as<c::FontIconSource>() && icon.try_as<c::FontIcon>()) ||
               (source.try_as<c::SymbolIconSource>() && icon.try_as<c::SymbolIcon>());
    }
    static void RefreshLegacy(c::TitleBar const &bar) {
        if (!bar.IsLoaded() || !CanRefreshLegacy(bar))
            winrt::throw_hresult(E_NOTIMPL);
        auto prop = c::TitleBar::TemplateSettingsProperty();
        auto prior = bar.TemplateSettings();
        auto source = bar.IconSource();
        auto icon = prior.IconElement();
        c::TitleBarTemplateSettings equivalent;
        if (icon)
            equivalent.IconElement(icon);
        auto restore = [&] {
            // Do not undo an application change made by a synchronous
            // observer, including binding the icon on the new settings.
            if (bar.TemplateSettings() == equivalent && bar.IconSource() == source &&
                equivalent.IconElement() == icon && !bar.GetBindingExpression(prop) && DirectIcon(equivalent))
                bar.SetValue(prop, prior);
        };
        try {
            bar.SetValue(prop, equivalent);
        } catch (...) {
            restore();
            throw;
        }
        restore();
        if (bar.TemplateSettings() != prior)
            winrt::throw_hresult(E_CHANGED_STATE);
    }
    static bool EditorInFlow(x::FrameworkElement const &field) {
        return Untransformed(field) && field.Margin().Left >= 0 && field.Margin().Right >= 0 &&
               field.ReadLocalValue(x::UIElement::RenderTransformProperty()) == x::DependencyProperty::UnsetValue();
    }
    // The centered content presenter already owns the search field. Its
    // component may add noninteractive decoration in the same single row.
    // Keep the binding, popup and all of its visual children untouched.
    static bool SearchContent(x::UIElement const &content) {
        if (!content)
            return false;
        auto field = content.try_as<c::AutoSuggestBox>();
        if (!field) {
            auto wrapper = content.try_as<c::UserControl>();
            if (!wrapper || !EditorInFlow(wrapper) || !wrapper.IsHitTestVisible() ||
                wrapper.Visibility() != x::Visibility::Visible || wrapper.Opacity() <= 0)
                return false;
            auto grid = wrapper.Content().try_as<c::Grid>();
            if (!FullGrid(grid) || grid.RowDefinitions().Size() > 1)
                return false;
            for (auto child : grid.Children()) {
                if (auto search = child.try_as<c::AutoSuggestBox>()) {
                    if (field || !SpansFirstRow(grid, search))
                        return false;
                    field = search;
                } else if (child.IsHitTestVisible())
                    return false;
            }
        }
        return field && EditorInFlow(field) && field.IsHitTestVisible() && field.Opacity() > 0 &&
               field.Visibility() == x::Visibility::Visible;
    }
    // Only the outer panel owns the strip. Follow horizontal action groups
    // in the header, never control templates, button content or page children.
    // Bound recursion on the layout and command paths for pathological trees.
    static bool ActionRow(c::Panel const &group, c::StackPanel const &lights, unsigned depth = 0) {
        if (depth > 8)
            return false;
        // Only the direct header may lend a column to the strip. Nested
        // grids keep their original cells, including shared status cells.
        c::Grid grid{nullptr};
        enum class Slot : unsigned char {
            Empty,
            Image,
            Ring,
            Reserved
        };
        std::vector<Slot> occupied;
        if (auto stack = group.try_as<c::StackPanel>()) {
            // Only the insertion row must run horizontally. Nested stacks
            // stay in their own cell, even when the host changes orientation.
            if (!(depth ? NaturalStack(stack) : CanShare(stack)) || stack.MinWidth() || stack.Spacing() < 0)
                return false;
        } else {
            grid = group.try_as<c::Grid>();
            if (!ToolbarColumns::Suitable(grid))
                return false;
            auto columns = grid.ColumnDefinitions();
            occupied.resize(columns.Size());
        }
        bool hasAction = false;
        for (auto item : group.Children()) {
            if (!depth && item == lights)
                continue;
            if (grid) {
                auto cell = item.try_as<x::FrameworkElement>();
                if (!cell || !ToolbarColumns::SingleCell(cell))
                    return false;
                const auto index = uint32_t(c::Grid::GetColumn(cell));
                if (index >= occupied.size() || !ToolbarColumns::NaturalColumn(grid.ColumnDefinitions().GetAt(index)))
                    return false;
                // A status icon and spinner can trade visibility in one cell.
                // Reserve the pair even while one of its members is collapsed.
                auto &slot = occupied[index];
                const auto kind = item.try_as<c::Image>()          ? Slot::Image
                                  : item.try_as<c::ProgressRing>() ? Slot::Ring
                                                                   : Slot::Reserved;
                if (slot == Slot::Empty)
                    slot = kind;
                else if (depth &&
                         ((slot == Slot::Image && kind == Slot::Ring) || (slot == Slot::Ring && kind == Slot::Image)))
                    slot = Slot::Reserved;
                else
                    return false;
            }
            hasAction = true;
            // A collapsed sibling has neither layout nor input. Keep its
            // Grid cell reserved and validate the subtree again on reveal.
            if (item.Visibility() == x::Visibility::Collapsed)
                continue;
            // The Border owns the cell. Check its declared child like a
            // direct sibling, without entering any control templates.
            unsigned childDepth = depth;
            while (auto frame = item.try_as<c::Border>()) {
                const auto inset = frame.Padding();
                if (++childDepth > 8 || !EditorInFlow(frame) || inset.Left < 0 || inset.Right < 0)
                    return false;
                item = frame.Child();
                if (!item)
                    return false;
                if (item.Visibility() == x::Visibility::Collapsed)
                    break;
            }
            if (childDepth != depth && item.Visibility() == x::Visibility::Collapsed)
                continue;
            if (auto nested = item.try_as<c::Panel>()) {
                if (!ActionRow(nested, nullptr, childDepth + 1))
                    return false;
            } else if (item.try_as<c::MenuBar>() || item.try_as<c::BreadcrumbBar>() || item.try_as<c::TabView>()) {
                // Navigation controls own their item containers, selection,
                // overflow and popups. Only the surrounding panel lends space.
                if (!EditorInFlow(item.as<x::FrameworkElement>()))
                    return false;
            } else if (auto commands = item.try_as<c::CommandBar>()) {
                // Only the inline application bar is a layout child. Preserve
                // its original command vectors, overflow popup and input site.
                if (!EditorInFlow(commands) || commands.ClosedDisplayMode() != c::AppBarClosedDisplayMode::Compact)
                    return false;
            } else if (item.try_as<c::ComboBox>() || item.try_as<c::TextBox>() || item.try_as<c::AutoSuggestBox>() ||
                       item.try_as<c::NumberBox>() || item.try_as<c::Slider>() || item.try_as<c::ToggleSwitch>() ||
                       item.try_as<c::CalendarDatePicker>() || item.try_as<c::DatePicker>() ||
                       item.try_as<c::TimePicker>() || (grid && item.try_as<c::Image>()) ||
                       item.try_as<c::TextBlock>() || item.try_as<c::ProgressBar>() || item.try_as<c::ProgressRing>()) {
                // Keep inline status and editor templates in place, including
                // their bindings, text input and popups.
                if (!EditorInFlow(item.as<x::FrameworkElement>()))
                    return false;
            } else {
                // A sibling can fade or suspend hit testing without changing
                // the strip's layout. Only the shared row must stay interactive.
                // Recheck geometry when a collapsed command returns.
                // SplitButton (including ToggleSplitButton) owns both commands
                // and the flyout. Validate only the outer control in the row.
                if (!DirectAction(item) && !item.try_as<c::SplitButton>())
                    return false;
                if (!ButtonInFlow(item.as<x::FrameworkElement>()))
                    return false;
            }
        }
        return hasAction;
    }
    // A bound left header can decorate its toolbar without owning another
    // layout slot. Leave the Border, its binding and the focused row mounted.
    static bool PlainPresenter(c::ContentPresenter const &owner) {
        return NaturalPresenter(owner) && !owner.ContentTemplate() && !owner.ContentTemplateSelector() &&
               !owner.GetBindingExpression(c::ContentPresenter::ContentTemplateProperty()) &&
               !owner.GetBindingExpression(c::ContentPresenter::ContentTemplateSelectorProperty());
    }
    // Skins compose transparent containers around a bound toolbar. Follow
    // only a single unambiguous content path. At handoff every declared
    // edge must also be the live visual parent, including presenter content.
    static c::Panel HeaderPanel(x::UIElement item, bool live = false) {
        for (unsigned depth = 0; item && depth <= 8; ++depth) {
            x::UIElement child{nullptr};
            if (auto slot = item.try_as<c::ContentPresenter>()) {
                if (!PlainPresenter(slot) || slot.Opacity() <= 0 ||
                    slot.HorizontalAlignment() != x::HorizontalAlignment::Stretch ||
                    slot.HorizontalContentAlignment() != x::HorizontalAlignment::Stretch)
                    return nullptr;
                child = slot.Content().try_as<x::UIElement>();
            } else if (auto shell = item.try_as<c::Grid>(); shell && !shell.ColumnDefinitions().Size()) {
                auto children = shell.Children();
                if (children.Size() != 1 || shell.RowDefinitions().Size() || !Full(shell) || shell.MinWidth() ||
                    shell.Opacity() <= 0 || shell.Padding() != x::Thickness{} ||
                    shell.BorderThickness() != x::Thickness{})
                    return nullptr;
                auto cell = children.GetAt(0).try_as<x::FrameworkElement>();
                if (!cell || c::Grid::GetColumn(cell) || !ToolbarColumns::SingleCell(cell))
                    return nullptr;
                child = cell;
            } else if (auto frame = item.try_as<c::Border>()) {
                if (!Full(frame) || frame.MinWidth() || frame.Opacity() <= 0 || frame.Padding() != x::Thickness{} ||
                    frame.BorderThickness() != x::Thickness{})
                    return nullptr;
                child = frame.Child();
            } else
                return item.try_as<c::Panel>();
            if (!child || (live && x::Media::VisualTreeHelper::GetParent(child) != item))
                return nullptr;
            item = child;
        }
        return nullptr;
    }
    static bool CanPresent(c::TitleBar const &bar, c::StackPanel const &lights = nullptr) {
        auto left = bar.LeftHeader();
        // A bound Grid can itself be the stock 1.8 left presenter content.
        // Keep that binding and its editors mounted like a direct StackPanel.
        const auto group = HeaderPanel(left);
        if ((!group && !CanKeepHeader(left)) || !CanKeepHeader(bar.RightHeader()))
            return false;
        auto center = bar.Content();
        if (!CanKeepHeader(center) && !SearchContent(center))
            return false;
        if (bar.try_as<c::ITitleBar2>())
            return bool(DirectAction(left));
        if (!CanRefreshLegacy(bar))
            return false;
        if (group)
            return ActionRow(group, lights);
        return true;
    }
    // ActualHeight is zero before the first measure. Use the host's layout
    // constraints, including a zero-weight star, without sampling bounds.
    static bool PathUsable(c::Grid const &grid, c::Frame const &frame, c::Control const &wrapper) {
        auto available = [](c::Control const &host) {
            return !host || (host.Opacity() > 0 && host.IsEnabled() && Exposed(host));
        };
        return grid && grid.Opacity() > 0 && Exposed(grid) && available(frame) && available(wrapper);
    }
    static bool Usable(c::RowDefinition const &row, c::Control const &bar = nullptr) {
        const auto length = row.Height();
        // An Auto row can retain its children's requested height even
        // with a zero limit. A fixed row is clipped by its MaxHeight.
        if (length.GridUnitType != x::GridUnitType::Auto && length.Value <= 0)
            return false;
        if (length.GridUnitType == x::GridUnitType::Pixel && row.MaxHeight() <= 0)
            return false;
        return !bar || (bar.Height() != 0 && bar.MaxHeight() > 0 && bar.Opacity() > 0 &&
                        bar.Visibility() == x::Visibility::Visible && bar.IsHitTestVisible() && bar.IsEnabled());
    }
    static c::TitleBar Find(c::Grid const &page, x::UIElement const &expected = nullptr) {
        if (!FullGrid(page) || page.RowDefinitions().Size() < 2)
            return nullptr;
        c::TitleBar bar{nullptr};
        for (auto child : page.Children()) {
            auto element = child.try_as<x::FrameworkElement>();
            if (!element)
                return nullptr;
            if (c::Grid::GetRow(element) != 0)
                continue;
            if (bar || !(bar = element.try_as<c::TitleBar>()) || !Full(bar) || !SpansFirstRow(page, bar) ||
                !Usable(page.RowDefinitions().GetAt(0), bar))
                return nullptr;
            auto content = bar.LeftHeader();
            if (content != expected && NeedsAlternate(bar)) {
                if (expected) {
                    if ((bar.Content() != expected && bar.RightHeader() != expected) || !NaturalWidthAvailable(bar))
                        return nullptr;
                } else if (FreeAlternate(bar) == SlotKind::Unavailable && !CanPresent(bar))
                    return nullptr;
            } else if (expected) {
                if (content != expected)
                    return nullptr;
            } else if (content) {
                if (!CanShare(content.try_as<c::StackPanel>()))
                    return nullptr;
            } else if (bar.GetBindingExpression(c::TitleBar::LeftHeaderProperty()))
                return nullptr;
        }
        return bar;
    }
    static bool Collapsed(w::AppWindowTitleBar const &bar) {
        return bar.ExtendsContentIntoTitleBar() && bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed &&
               !bar.Height() && !bar.LeftInset() && !bar.RightInset();
    }
    bool Hidden(w::AppWindowTitleBar const &bar) const {
        return !waiting && Collapsed(bar) && buttons.Hidden();
    }
    void Suppress(w::AppWindowTitleBar const &bar) {
        const auto option = bar.PreferredHeightOption();
        if (option != w::TitleBarHeightOption::Collapsed) {
            height = option;
            collapsed = true;
            bar.PreferredHeightOption(w::TitleBarHeightOption::Collapsed);
        }
        if (!Collapsed(bar))
            winrt::throw_hresult(E_NOTIMPL);
        if (!buttons.Hidden())
            buttons.Suppress();
        buttons.RetireProxy();
    }
    c::Grid Template() const {
        if (x::Media::VisualTreeHelper::GetChildrenCount(control) != 1)
            return nullptr;
        return x::Media::VisualTreeHelper::GetChild(control, 0).try_as<c::Grid>();
    }
    void RestoreColumns(bool keepGap = false) {
        for (auto const &move : moves) {
            if (c::Grid::GetColumn(move.item) == move.to && !move.item.GetBindingExpression(c::Grid::ColumnProperty()))
                c::Grid::SetColumn(move.item, move.from);
        }
        moves.clear();
        if (contentGrid && !keepGap) {
            if (destination == SlotKind::Content && contentGrid.Padding() == SlotPadding() &&
                !contentGrid.GetBindingExpression(c::Grid::PaddingProperty()))
                contentGrid.ClearValue(c::Grid::PaddingProperty());
            contentGrid = nullptr;
        }
        uint32_t index{};
        if (panel && extra && panel.ColumnDefinitions().IndexOf(extra, index))
            panel.ColumnDefinitions().RemoveAt(index);
        extra = nullptr;
        header = nullptr;
        panel = nullptr;
    }
    x::UIElement Slot(c::StackPanel const &lights) const {
        if (presented)
            return control.LeftHeader();
        if (row)
            return row;
        return lights;
    }
    x::DependencyProperty SlotProperty() const {
        if (destination == SlotKind::Right)
            return c::TitleBar::RightHeaderProperty();
        if (destination == SlotKind::Content)
            return c::TitleBar::ContentProperty();
        return c::TitleBar::LeftHeaderProperty();
    }
    x::UIElement SlotValue() const {
        if (destination == SlotKind::Right)
            return control.RightHeader();
        if (destination == SlotKind::Content)
            return control.Content();
        return control.LeftHeader();
    }
    bool OwnsSlot(c::StackPanel const &lights) const {
        if (!mounted || !control)
            return false;
        if (presented)
            return CanPresent(control, lights);
        return SlotValue() == Slot(lights);
    }
    bool DirectRow(c::ContentPresenter const &owner, c::Panel const &group) const {
        const auto left = control.LeftHeader();
        if (!owner || !group || owner.Content() != left || HeaderPanel(left, true) != group)
            return false;
        return PlainPresenter(owner) && x::Media::VisualTreeHelper::GetParent(left) == owner;
    }
    // A template can arrange its actions in Auto columns instead of a
    // StackPanel. Keep every application element in its original Grid and
    // save the local value, including an implicit first column.
    struct ToolbarColumns {
        struct Cell {
            x::FrameworkElement item{nullptr};
            winrt::Windows::Foundation::IInspectable local{nullptr};
            int64_t token{};
        };
        c::Grid grid;
        c::ColumnDefinition edge;
        // One entry per original column. A spacer has no local value,
        // control or listener. Its width and binding stay with the host.
        std::vector<Cell> cells;
        uint32_t childCount{};
        bool rtl{}, retired{};
        size_t watched{};
        void Watch(HWND hwnd, StandardTitle const *title) {
            // LayoutUpdated can be too late to refresh the title's input
            // regions. Observe just the columns we borrowed, after insertion.
            for (auto &cell : cells) {
                if (cell.item)
                    cell.token = cell.item.RegisterPropertyChangedCallback(
                        c::Grid::ColumnProperty(),
                        [hwnd, title](auto const &, auto const &) { RestoreBoundToolbar(hwnd, title); });
                ++watched;
            }
        }
        void Unwatch() noexcept {
            while (watched) {
                auto const &cell = cells[--watched];
                if (!cell.item)
                    continue;
                try {
                    cell.item.UnregisterPropertyChangedCallback(c::Grid::ColumnProperty(), cell.token);
                } catch (...) {
                }
            }
        }
        ~ToolbarColumns() {
            Unwatch();
        }
        static bool Suitable(c::Grid const &grid) {
            if (!grid || !Full(grid) || grid.Opacity() <= 0 || grid.MinWidth() || grid.Padding() != x::Thickness{} ||
                grid.BorderThickness() != x::Thickness{} || grid.RowDefinitions().Size() > 1 ||
                grid.ColumnSpacing() < 0)
                return false;
            auto columns = grid.ColumnDefinitions();
            // Empty columns may use Auto or a host-defined gap, never a
            // proportional width that could displace the title actions.
            for (auto column : columns)
                if (column.Width().GridUnitType == x::GridUnitType::Star)
                    return false;
            return columns.Size() > 0;
        }
        static bool SingleCell(x::FrameworkElement const &item) {
            return !c::Grid::GetRow(item) && c::Grid::GetRowSpan(item) == 1 && c::Grid::GetColumnSpan(item) == 1 &&
                   !item.GetBindingExpression(c::Grid::ColumnProperty());
        }
        static bool NaturalColumn(c::ColumnDefinition const &col) {
            return col.Width().GridUnitType == x::GridUnitType::Auto && !col.MinWidth() && std::isinf(col.MaxWidth());
        }
        explicit ToolbarColumns(c::Grid const &host) : grid(host) {
            auto defs = grid.ColumnDefinitions();
            childCount = grid.Children().Size();
            if (!Suitable(grid) || !childCount || defs.Size() < childCount)
                winrt::throw_hresult(E_NOTIMPL);
            cells.resize(defs.Size());
            for (auto child : grid.Children()) {
                auto item = child.as<x::FrameworkElement>();
                auto col = uint32_t(c::Grid::GetColumn(item));
                if (col >= cells.size() || cells[col].item || !SingleCell(item) || !NaturalColumn(defs.GetAt(col)))
                    winrt::throw_hresult(E_NOTIMPL);
                auto local = item.ReadLocalValue(c::Grid::ColumnProperty());
                if (local != x::DependencyProperty::UnsetValue() &&
                    !local.try_as<winrt::Windows::Foundation::IReference<int32_t>>())
                    winrt::throw_hresult(E_NOTIMPL);
                cells[col] = {item, local};
            }
            rtl = grid.FlowDirection() == x::FlowDirection::RightToLeft;
            edge.Width({1, x::GridUnitType::Auto});
        }
        bool Valid(c::StackPanel const &lights) const {
            auto defs = grid.ColumnDefinitions();
            if (retired || !Suitable(grid) || rtl != (grid.FlowDirection() == x::FlowDirection::RightToLeft) ||
                defs.Size() != cells.size() + 1 || grid.Children().Size() != childCount + 1 ||
                defs.GetAt(rtl ? defs.Size() - 1 : 0) != edge || !NaturalColumn(edge) ||
                x::Media::VisualTreeHelper::GetParent(lights) != grid ||
                c::Grid::GetColumn(lights) != (rtl ? int32_t(cells.size()) : 0))
                return false;
            int32_t index = rtl ? 0 : 1;
            for (auto const &cell : cells) {
                if (cell.item && (!SingleCell(cell.item) || x::Media::VisualTreeHelper::GetParent(cell.item) != grid ||
                                  c::Grid::GetColumn(cell.item) != index || !NaturalColumn(defs.GetAt(index))))
                    return false;
                ++index;
            }
            return true;
        }
        void Insert(c::StackPanel const &lights) {
            auto defs = grid.ColumnDefinitions();
            defs.InsertAt(rtl ? defs.Size() : 0, edge);
            if (!rtl)
                for (int32_t i = 0; i < int32_t(cells.size()); ++i) {
                    if (retired)
                        winrt::throw_hresult(RO_E_CLOSED);
                    if (cells[i].item)
                        c::Grid::SetColumn(cells[i].item, i + 1);
                }
            if (retired)
                winrt::throw_hresult(RO_E_CLOSED);
            c::Grid::SetColumn(lights, rtl ? int32_t(cells.size()) : 0);
            if (retired)
                winrt::throw_hresult(RO_E_CLOSED);
            grid.Children().Append(lights);
            if (!Valid(lights))
                winrt::throw_hresult(E_CHANGED_STATE);
        }
        void Restore(c::StackPanel const &lights) noexcept {
            if (std::exchange(retired, true))
                return;
            Unwatch();
            uint32_t index{};
            try {
                if (grid.Children().IndexOf(lights, index))
                    grid.Children().RemoveAt(index);
                lights.ClearValue(c::Grid::ColumnProperty());
            } catch (...) {
            }
            if (!rtl)
                for (int32_t i = 0; i < int32_t(cells.size()); ++i) {
                    auto const &cell = cells[i];
                    if (!cell.item)
                        continue;
                    try {
                        auto parent = x::Media::VisualTreeHelper::GetParent(cell.item);
                        if ((!parent || parent == grid) && c::Grid::GetColumn(cell.item) == i + 1 &&
                            !cell.item.GetBindingExpression(c::Grid::ColumnProperty()))
                            RestoreValue(cell.item, c::Grid::ColumnProperty(), cell.local);
                    } catch (...) {
                    }
                }
            try {
                if (grid.ColumnDefinitions().IndexOf(edge, index))
                    grid.ColumnDefinitions().RemoveAt(index);
            } catch (...) {
            }
        }
    };
    std::shared_ptr<ToolbarColumns> toolbarColumns;

    bool HostBoundColumn() const {
        // A template swap may retire the old row and its bindings together.
        // Only a binding on the current toolbar takes the column back.
        if (!toolbarColumns || !row)
            return false;
        if (hostTemplate) {
            if (!source || source != header || x::Media::VisualTreeHelper::GetParent(row) != source ||
                source.ContentTemplate() != presentation || source.ContentTemplateSelector() != hostSelector)
                return false;
        } else if (!DirectRow(header, row))
            return false;
        for (auto const &cell : toolbarColumns->cells)
            if (x::Media::VisualTreeHelper::GetParent(cell.item) == row &&
                cell.item.GetBindingExpression(c::Grid::ColumnProperty()))
                return true;
        return false;
    }
    void RemoveFromRow(c::StackPanel const &lights) {
        if (auto placement = std::exchange(toolbarColumns, {})) {
            placement->Restore(lights);
        } else {
            uint32_t index{};
            if (row && row.Children().IndexOf(lights, index))
                row.Children().RemoveAt(index);
        }
    }
    bool AtEdge(c::StackPanel const &lights) const {
        if (Alternate())
            return OwnsSlot(lights) && !control.GetBindingExpression(SlotProperty()) &&
                   CanKeepHeader(control.LeftHeader()) &&
                   (destination != SlotKind::Right || CanKeepHeader(control.Content()));
        if (presented) {
            if (!CanPresent(control, lights))
                return false;
            if (waiting && !source)
                return true;
            if (!source) {
                if (!DirectRow(header, row))
                    return false;
            } else if (!row || !inner || source.ContentTemplate() != presentation || !NaturalPresenter(source) ||
                       inner.Content() != control.LeftHeader() ||
                       (hostTemplate ? !HostRowValid(row, inner, lights) : row.Children().Size() != 2) ||
                       x::Media::VisualTreeHelper::GetParent(row) != source ||
                       x::Media::VisualTreeHelper::GetParent(inner) != row)
                return false;
        } else if (control.LeftHeader() != Slot(lights))
            return false;
        if (!row)
            return !control.GetBindingExpression(c::TitleBar::LeftHeaderProperty());
        uint32_t index{};
        if (toolbarColumns)
            return toolbarColumns->grid == row && toolbarColumns->Valid(lights);
        return CanShare(row.try_as<c::StackPanel>()) && row.Children().IndexOf(lights, index) &&
               index == (row.FlowDirection() == x::FlowDirection::RightToLeft ? row.Children().Size() - 1 : 0u);
    }
    // Changing a ContentTemplate briefly takes the same button out of
    // the visual tree. Restore only focus that belonged to that button
    // and only while it is still the current header in this window.
    static c::Primitives::ButtonBase HeaderAction(c::ContentPresenter const &owner) {
        auto content = owner.Content();
        if (auto group = content.try_as<c::StackPanel>()) {
            for (auto child : group.Children())
                if (auto button = DirectAction(child); button && button.FocusState() != x::FocusState::Unfocused)
                    return button;
        }
        return DirectAction(content);
    }
    static void RetainFocus(c::ContentPresenter const &owner, c::Primitives::ButtonBase const &action,
                            x::FocusState focus) {
        if (action && focus != x::FocusState::Unfocused &&
            (owner.Content() == action || owner.Content() == x::Media::VisualTreeHelper::GetParent(action)) &&
            action.FocusState() == x::FocusState::Unfocused && action.XamlRoot() &&
            action.XamlRoot() == owner.XamlRoot())
            action.Focus(focus);
    }
    // The application owns this DataTemplate and every binding in it.
    // Accept only a flat auto-width row, with the exact original control
    // and optional independent actions. Never unbind or reparent any of them.
    bool HostRowValid(c::Panel const &group, c::ContentPresenter const &slot, c::StackPanel const &lights) const {
        if (auto stack = group.try_as<c::StackPanel>()) {
            if (!CanShare(stack) || stack.Spacing() < 0 || stack.MinWidth())
                return false;
        } else if (!ToolbarColumns::Suitable(group.try_as<c::Grid>()))
            return false;
        if (!NaturalPresenter(slot) || slot.ContentTemplate() || slot.ContentTemplateSelector() ||
            slot.Content() != control.LeftHeader() ||
            x::Media::VisualTreeHelper::GetParent(control.LeftHeader()) != slot ||
            source.ContentTemplateSelector() != hostSelector)
            return false;
        bool found = false;
        for (auto item : group.Children()) {
            if (item == lights)
                continue;
            if (item == slot)
                found = true;
            else if (!SafeButton(DirectAction(item)))
                return false;
        }
        return found;
    }
    void ClearPresentation() noexcept {
        if (std::exchange(hostTemplate, false)) {
            hostSelector = nullptr;
            inner = nullptr;
            source = nullptr;
            presentation = nullptr;
            return;
        }
        try {
            auto action = source ? HeaderAction(source) : nullptr;
            auto focus = action ? action.FocusState() : x::FocusState::Unfocused;
            auto owner = std::exchange(source, nullptr);
            auto installed = std::exchange(presentation, nullptr);
            auto nested = std::exchange(inner, nullptr);
            if (nested)
                nested.ClearValue(c::ContentPresenter::ContentProperty());
            if (owner && installed && owner.ContentTemplate() == installed &&
                !owner.GetBindingExpression(c::ContentPresenter::ContentTemplateProperty())) {
                owner.ClearValue(c::ContentPresenter::ContentTemplateProperty());
                if (focus != x::FocusState::Unfocused) {
                    owner.UpdateLayout();
                    RetainFocus(owner, action, focus);
                }
            }
        } catch (...) {
        }
    }
    void Present(c::StackPanel const &lights) {
        if (!CanPresent(control, lights))
            winrt::throw_hresult(E_NOTIMPL);
        if (auto group = HeaderPanel(control.LeftHeader())) {
            // Do not replace a DataTemplate or redirect a binding while
            // editing. The stock presenter owns this row directly.
            if (source || !DirectRow(header, group))
                winrt::throw_hresult(E_NOTIMPL);
            if (row != group) {
                RemoveFromRow(lights);
                row = group;
            }
            return;
        }
        const bool replaced =
            hostTemplate && source == header &&
            (header.ContentTemplate() != presentation || header.ContentTemplateSelector() != hostSelector);
        if (source != header || replaced) {
            auto selector = c::ContentPresenter::ContentTemplateSelectorProperty();
            auto property = c::ContentPresenter::ContentTemplateProperty();
            auto existing = header.ContentTemplate();
            auto selected = header.ContentTemplateSelector();
            // Only inspect a template the host has already realized. Never
            // call the selector, replace its binding or occupy a reserved slot.
            if (!NaturalPresenter(header) || (existing && selected) ||
                (!existing && !selected &&
                 (header.ReadLocalValue(selector) != x::DependencyProperty::UnsetValue() ||
                  header.GetBindingExpression(selector) ||
                  header.ReadLocalValue(property) != x::DependencyProperty::UnsetValue() ||
                  header.GetBindingExpression(property))))
                winrt::throw_hresult(E_NOTIMPL);
            if (source) {
                // A fresh control template replaces the presenter even when
                // the TitleBar and all three application slots are unchanged.
                uint32_t index{};
                if (!replaced && panel.Children().IndexOf(source, index))
                    winrt::throw_hresult(E_NOTIMPL);
                RemoveFromRow(lights);
                row = nullptr;
                const auto hwnd = buttons.parent;
                ClearPresentation();
                if (!LiveTitle(hwnd, this))
                    winrt::throw_hresult(RO_E_CLOSED);
            }
            if (existing || selected) {
                hostTemplate = true;
                hostSelector = selected;
                source = header;
                presentation = existing;
            } else {
                presentation =
                    x::Markup::XamlReader::Load(
                        LR"(<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">)"
                        LR"(<StackPanel Orientation="Horizontal">)"
                        LR"(<ContentPresenter Content="{Binding Content, RelativeSource={RelativeSource TemplatedParent}}"/>)"
                        LR"(</StackPanel></DataTemplate>)")
                        .as<x::DataTemplate>();
                source = header;
                auto action = HeaderAction(source);
                auto focus = action ? action.FocusState() : x::FocusState::Unfocused;
                auto owner = source;
                const auto hwnd = buttons.parent;
                owner.ContentTemplate(presentation);
                owner.UpdateLayout();
                RetainFocus(owner, action, focus);
                if (!LiveTitle(hwnd, this))
                    winrt::throw_hresult(RO_E_CLOSED);
            }
        }
        if (source.ContentTemplate() != presentation || source.ContentTemplateSelector() != hostSelector ||
            x::Media::VisualTreeHelper::GetChildrenCount(source) != 1)
            winrt::throw_hresult(E_NOTIMPL);
        auto next = x::Media::VisualTreeHelper::GetChild(source, 0).as<c::Panel>();
        if (next == row) {
            if (hostTemplate && !HostRowValid(row, inner, lights))
                winrt::throw_hresult(E_NOTIMPL);
            return;
        }
        c::ContentPresenter presenter{nullptr};
        if (hostTemplate) {
            for (auto item : next.Children()) {
                if (auto candidate = item.try_as<c::ContentPresenter>()) {
                    if (presenter)
                        winrt::throw_hresult(E_NOTIMPL);
                    presenter = candidate;
                }
            }
            if (!presenter || !HostRowValid(next, presenter, lights))
                winrt::throw_hresult(E_NOTIMPL);
        } else {
            if (next.Children().Size() != 1)
                winrt::throw_hresult(E_NOTIMPL);
            presenter = next.Children().GetAt(0).as<c::ContentPresenter>();
        }
        if (presenter.Content() != control.LeftHeader())
            winrt::throw_hresult(E_NOTIMPL);
        RemoveFromRow(lights);
        inner = presenter;
        row = next;
        if (hostTemplate)
            WatchActions();
    }
    void PlaceInRow(c::StackPanel const &lights) {
        if (!row)
            return;
        if (presented) {
            if (auto grid = row.try_as<c::Grid>()) {
                if (toolbarColumns && toolbarColumns->Valid(lights))
                    return;
                const auto hwnd = buttons.parent;
                RemoveFromRow(lights);
                if (!LiveTitle(hwnd, this))
                    winrt::throw_hresult(RO_E_CLOSED);
                auto placement = std::make_shared<ToolbarColumns>(grid);
                toolbarColumns = placement;
                placement->Insert(lights);
                placement->Watch(hwnd, this);
                return;
            }
        }
        if ((!presented && control.LeftHeader() != row) || !CanShare(row.try_as<c::StackPanel>()))
            winrt::throw_hresult(E_NOTIMPL);
        auto children = row.Children();
        const bool reverse = row.FlowDirection() == x::FlowDirection::RightToLeft;
        uint32_t index{};
        if (children.IndexOf(lights, index)) {
            if (index == (reverse ? children.Size() - 1 : 0u))
                return;
            children.RemoveAt(index);
        }
        children.InsertAt(reverse ? children.Size() : 0, lights);
    }
    x::Thickness SlotPadding() const {
        // A trailing gap separates the actions and keeps the presenter
        // narrower than its grid. Equality triggers 1.8's Compact state.
        return mirrored ? x::Thickness{8, 0, 0, 0} : x::Thickness{0, 0, 8, 0};
    }
    void PositionAlternate(c::StackPanel const &lights) {
        auto defs = panel.ColumnDefinitions();
        const bool right = destination == SlotKind::Right;
        if (defs.GetAt(8).Width().GridUnitType != x::GridUnitType::Star ||
            (right && defs.GetAt(9).Width().GridUnitType != x::GridUnitType::Auto))
            winrt::throw_hresult(E_NOTIMPL);
        c::Grid grid{nullptr};
        // In LTR inserting a column shifts every realized presenter.
        // Reject unknown or repeated roles before touching the template.
        static constexpr wchar_t const *names[] = {nullptr,
                                                   L"PART_BackButton",
                                                   L"PART_PaneToggleButton",
                                                   L"PART_LeftHeaderPresenter",
                                                   nullptr,
                                                   L"PART_Icon",
                                                   L"PART_TitleText",
                                                   L"PART_SubtitleText",
                                                   L"PART_ContentPresenterGrid",
                                                   L"PART_RightHeaderPresenter"};
        bool seen[std::size(names)]{};
        for (auto child : panel.Children()) {
            auto part = child.as<x::FrameworkElement>();
            const auto col = c::Grid::GetColumn(part);
            if (col < 1 || col >= int(std::size(names)) || !names[col] || seen[col] || part.Name() != names[col] ||
                c::Grid::GetColumnSpan(part) != 1 || part.GetBindingExpression(c::Grid::ColumnProperty()))
                winrt::throw_hresult(E_NOTIMPL);
            seen[col] = true;
            if (col == 3 && part.as<c::ContentPresenter>().Content() != control.LeftHeader())
                winrt::throw_hresult(E_NOTIMPL);
            if (col == 8)
                grid = part.as<c::Grid>();
            if (right && col == 9)
                header = part.as<c::ContentPresenter>();
            if (col == (right ? 9 : 8))
                moves.push_back({part, col, mirrored ? 12 : 1});
            else if (!mirrored)
                moves.push_back({part, col, col + 1});
        }
        if (!grid || !seen[3] || grid.Children().Size() != 1 || !Full(grid) ||
            grid.ReadLocalValue(c::Grid::PaddingProperty()) != x::DependencyProperty::UnsetValue() ||
            grid.Padding() != x::Thickness{})
            winrt::throw_hresult(E_NOTIMPL);
        auto center = grid.Children().GetAt(0).as<c::ContentPresenter>();
        if (center.Name() != L"PART_ContentPresenter" || center.Content() != control.Content())
            winrt::throw_hresult(E_NOTIMPL);
        if (!right)
            header = center;
        if (!header || header.Content() != lights || header.Margin() != x::Thickness{})
            winrt::throw_hresult(E_NOTIMPL);
        contentGrid = grid;
        if (!right)
            grid.Padding(SlotPadding());
        extra = c::ColumnDefinition();
        extra.Width({1, x::GridUnitType::Auto});
        defs.InsertAt(mirrored ? defs.Size() : 1, extra);
        for (auto const &move : moves)
            c::Grid::SetColumn(move.item, move.to);
    }
    void Position(c::StackPanel const &lights) {
        panel = Template();
        if (!panel || panel.Name() != L"PART_LayoutRoot" || panel.ColumnDefinitions().Size() != 12)
            winrt::throw_hresult(E_NOTIMPL);
        mirrored = control.FlowDirection() == x::FlowDirection::RightToLeft;
        auto defs = panel.ColumnDefinitions();
        // Only the stock template has these three contiguous Auto slots.
        for (int i = 1; i <= 3; ++i)
            if (defs.GetAt(i).Width().GridUnitType != x::GridUnitType::Auto)
                winrt::throw_hresult(E_NOTIMPL);
        if (Alternate())
            return PositionAlternate(lights);
        for (auto child : panel.Children()) {
            auto element = child.as<x::FrameworkElement>();
            const auto col = c::Grid::GetColumn(element);
            if (col > 3)
                continue;
            if (element.GetBindingExpression(c::Grid::ColumnProperty()) || c::Grid::GetColumnSpan(element) != 1)
                winrt::throw_hresult(E_NOTIMPL);
            if (col == 3 && element.Name() == L"PART_LeftHeaderPresenter" && !header) {
                header = element.as<c::ContentPresenter>();
                moves.push_back({element, col, mirrored ? static_cast<int>(defs.Size()) : 1});
            } else if ((col == 1 && element.Name() == L"PART_BackButton") ||
                       (col == 2 && element.Name() == L"PART_PaneToggleButton")) {
                if (!mirrored)
                    moves.push_back({element, col, col + 1});
            } else
                winrt::throw_hresult(E_NOTIMPL);
        }
        if (!header || header.Content() != Slot(lights))
            winrt::throw_hresult(E_NOTIMPL);
        if (presented)
            Present(lights);
        PlaceInRow(lights);
        if (mirrored) {
            extra = c::ColumnDefinition();
            extra.Width({1, x::GridUnitType::Auto});
            defs.Append(extra);
        }
        for (auto const &move : moves)
            c::Grid::SetColumn(move.item, move.to);
    }
    void WatchActions() {
        onRightSize.revoke();
        onContentSize.revoke();
        auto observe = [this](x::UIElement const &element, auto &subscription) {
            if (auto action = element.try_as<x::FrameworkElement>())
                subscription = action.SizeChanged(winrt::auto_revoke,
                                                  [this](auto const &, auto const &) { actionResized = true; });
        };
        observe(destination == SlotKind::Right ? control.Content() : control.RightHeader(), onRightSize);
        observe(Alternate() ? control.LeftHeader() : control.Content(), onContentSize);
        if (presented) {
            onRowSize.revoke();
            observe(hostTemplate ? row.as<x::UIElement>() : control.LeftHeader(), onRowSize);
        }
    }
    void EndArrange() {
        frameworkIcon.clear();
        // The stock control already updates input on its own SizeChanged.
        // A label can also expand independently of the title's outer size.
        if (actionResized && (!titleResized || !legacy || presented))
            pendingSlot = true;
        actionResized = titleResized = false;
    }
    void RefreshInput() {
        if (AfterArrange())
            pendingSlot = true;
        else
            control.RecomputeDragRegions();
    }
    // The stock templates copy caption insets into their outer padding
    // columns on template creation and direction changes only. Collapsing
    // or restoring the caption does not notify those columns. Repeat the
    // stock assignment for this template only, using the native lengths.
    bool StockPadding(w::AppWindowTitleBar const &bar, bool restoring) const {
        auto grid = Template();
        if (!grid || grid.Name() != L"PART_LayoutRoot")
            return false;
        auto cols = grid.ColumnDefinitions();
        if (cols.Size() != (restoring || (!mirrored && !Alternate()) ? 12u : 13u))
            return false;
        auto matches = [restoring](c::ColumnDefinition const &column, int inset) {
            auto length = column.Width();
            return length.GridUnitType == x::GridUnitType::Pixel &&
                   (!length.Value || (!restoring && length.Value == inset)) &&
                   !column.ReadLocalValue(c::ColumnDefinition::WidthProperty())
                        .try_as<x::Data::BindingExpressionBase>();
        };
        bool rtl = control.FlowDirection() == x::FlowDirection::RightToLeft;
        return matches(cols.GetAt(0), rtl ? bar.RightInset() : bar.LeftInset()) &&
               matches(cols.GetAt(!restoring && Alternate() && !mirrored ? 12 : 11),
                       rtl ? bar.LeftInset() : bar.RightInset());
    }
    void SyncPadding(w::AppWindowTitleBar const &bar) {
        auto cols = Template().ColumnDefinitions();
        bool rtl = control.FlowDirection() == x::FlowDirection::RightToLeft;
        cols.GetAt(0).Width(x::GridLengthHelper::FromPixels(rtl ? bar.RightInset() : bar.LeftInset()));
        cols.GetAt(Alternate() && extra && !rtl ? 12 : 11)
            .Width(x::GridLengthHelper::FromPixels(rtl ? bar.LeftInset() : bar.RightInset()));
    }
    c::Viewbox IconPart() const {
        if (panel)
            for (auto child : panel.Children())
                if (auto part = child.try_as<c::Viewbox>(); part && part.Name() == L"PART_Icon")
                    return part;
        return nullptr;
    }
    void ClearIconHandoff() noexcept {
        activeIconLayout.revoke();
        outgoingLayout.revoke();
        leavingIcon = nullptr;
        frameworkIcon.clear();
    }
    // During Frame navigation both WinUI 1.8 TitleBars can publish the icon
    // menu for the same window. Each Viewbox runs its stock handler first.
    // Forward the live control's result verbatim if the departing one replaced
    // it in this layout pass. Never derive a hit region or touch passthrough.
    void WatchIconHandoff(w::AppWindow const &app) {
        auto old = std::exchange(leavingIcon, nullptr);
        if (!old || !legacy || !presented || !control.IconSource())
            return;
        auto currentIcon = IconPart();
        if (!currentIcon || currentIcon == old || old.XamlRoot() != control.XamlRoot())
            return;
        namespace input = winrt::Microsoft::UI::Input;
        auto inputSource = input::InputNonClientPointerSource::GetForWindowId(app.Id());
        auto hwnd = buttons.parent;
        // Unloaded can precede removal from the XamlRoot. WinUI still
        // publishes the retiring view's empty region in that interval.
        // Never retain a cached page or carry a region into a later pass.
        activeIconLayout = currentIcon.LayoutUpdated(
            winrt::auto_revoke, [this, hwnd, inputSource, prior = winrt::make_weak(old)](auto const &, auto const &) {
                if (!LiveTitle(hwnd, this))
                    return;
                frameworkIcon.clear();
                try {
                    auto outgoing = prior.get();
                    if (!outgoing || !control || !outgoing.XamlRoot() || outgoing.XamlRoot() != control.XamlRoot()) {
                        ClearIconHandoff();
                        return;
                    }
                    if (control.IsLoaded() && control.IconSource() && !positioning && !waiting)
                        frameworkIcon = inputSource.GetRegionRects(input::NonClientRegionKind::Icon);
                } catch (...) {
                    ClearIconHandoff();
                }
            });
        outgoingLayout = old.LayoutUpdated(winrt::auto_revoke, [this, hwnd, inputSource](auto const &, auto const &) {
            if (!LiveTitle(hwnd, this) || frameworkIcon.empty())
                return;
            auto active = std::move(frameworkIcon);
            try {
                if (positioning || waiting || !control || !control.IsLoaded() || !control.IconSource())
                    return;
                auto kind = input::NonClientRegionKind::Icon;
                auto last = inputSource.GetRegionRects(kind);
                if (!std::equal(active.begin(), active.end(), last.begin(), last.end()))
                    inputSource.SetRegionRects(kind, active);
            } catch (...) {
            }
        });
    }
    void Finish(c::StackPanel const &lights, w::AppWindow const &app) {
        control.ApplyTemplate();
        Position(lights);
        auto bar = RequireTitleBar(app);
        if (!AtEdge(lights) || !StockPadding(bar, false))
            winrt::throw_hresult(E_NOTIMPL);
        Suppress(bar);
        if (Template() == panel)
            SyncPadding(bar);
        WatchIconHandoff(app);
        if (presented || !legacy || control.ActualWidth() > 0)
            RefreshInput();
        if (waiting) {
            if (!SetPropW(buttons.parent, styler::InlineProperty, reinterpret_cast<HANDLE>(UINT_PTR(4))))
                winrt::throw_hresult(E_OUTOFMEMORY);
            EndWait();
        }
    }
    static void ArrangeHandoff(c::TitleBar title, c::Grid grid, x::Thickness gap, bool fromRight) {
        // In 1.8 the host setter has already collected the old presenters.
        // Ask XAML for the natural and stretched arrangements in one dispatch.
        // Restore only our own value, even on failure or a reentrant host write.
        auto property = x::FrameworkElement::HorizontalAlignmentProperty();
        auto prior = title.ReadLocalValue(property);
        bool clearGap = grid && !fromRight;
        if (NaturalWidthAvailable(title)) {
            // The app's centered action must stay in Expanded mode during
            // natural measurement too. A compact/expanded round trip leaves
            // WinUI 1.8's input on the transient left-aligned presenter.
            if (fromRight && grid && grid.Padding() == x::Thickness{} &&
                grid.ReadLocalValue(c::Grid::PaddingProperty()) == x::DependencyProperty::UnsetValue()) {
                grid.Padding(gap);
                clearGap = true;
            }
            title.HorizontalAlignment(x::HorizontalAlignment::Left);
            try {
                title.UpdateLayout();
            } catch (...) {
            }
            if (title.HorizontalAlignment() == x::HorizontalAlignment::Left && !title.GetBindingExpression(property))
                RestoreValue(title, property, prior);
        }
        // Keep the gap through natural measurement. Otherwise 1.8 goes
        // compact, then moves the new input again after SizeChanged.
        if (clearGap && grid.Padding() == gap && !grid.GetBindingExpression(c::Grid::PaddingProperty()))
            grid.ClearValue(c::Grid::PaddingProperty());
        title.UpdateLayout();
    }
    void Mount(c::StackPanel const &lights, w::AppWindow const &app, HWND hwnd) {
        legacy = !control.try_as<c::ITitleBar2>();
        current = lights;
        destination = NeedsAlternate(control) ? FreeAlternate(control) : SlotKind::Left;
        presented = destination == SlotKind::Unavailable && CanPresent(control);
        if (presented)
            destination = SlotKind::Left;
        if (destination == SlotKind::Unavailable)
            winrt::throw_hresult(E_NOTIMPL);
        auto content = SlotValue();
        if (Alternate() && content)
            winrt::throw_hresult(E_NOTIMPL);
        if (content && !presented) {
            row = content.as<c::StackPanel>();
            PlaceInRow(lights);
        } else if (!presented) {
            if (control.GetBindingExpression(SlotProperty()))
                winrt::throw_hresult(E_NOTIMPL);
            savedHeader = control.ReadLocalValue(SlotProperty());
        }
        mounted = true;
        waiting = false;
        if (!row && !presented)
            control.SetValue(SlotProperty(), lights);
        if (!presented && !AtEdge(lights))
            winrt::throw_hresult(E_NOTIMPL);
        // Recompute only when a shared header actually changes size. Its
        // actions can grow without changing the full width of the TitleBar.
        if (row)
            onRowSize = row.SizeChanged(winrt::auto_revoke, [this, hwnd](auto const &, auto const &) {
                if (!header || waiting || positioning || control.LeftHeader() != row)
                    return;
                positioning = true;
                try {
                    control.RecomputeDragRegions();
                } catch (...) {
                    PostMessageW(hwnd, ValidateMessage(), 0, 0);
                }
                EndPositioning(hwnd, this);
            });
        if (AfterArrange()) {
            WatchActions();
            onTitleSize =
                control.SizeChanged(winrt::auto_revoke, [this](auto const &, auto const &) { titleResized = true; });
            auto slot = SlotProperty();
            if (!presented) {
                auto changed =
                    control.RegisterPropertyChangedCallback(slot, [this, hwnd, app, slot](auto const &, auto const &) {
                        if (!LiveTitle(hwnd, this) || positioning || waiting || !header || OwnsSlot(current))
                            return;
                        // A compatible new action or group can use the other slot
                        // without showing the stock buttons between layouts.
                        if (!control.GetBindingExpression(slot) && !SlotValue())
                            return;
                        if (FreeAlternate(control) != SlotKind::Unavailable || CanPresent(control))
                            return;
                        // Restore the stock layout during the host write, before
                        // the next frame can display a command in the lamp column.
                        positioning = true;
                        try {
                            RestoreColumns(legacy);
                            auto bar = RequireTitleBar(app);
                            if (collapsed && bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
                                bar.PreferredHeightOption(height);
                            if (!LiveTitle(hwnd, this))
                                return;
                            auto title = control;
                            auto grid = contentGrid;
                            auto gap = SlotPadding();
                            auto native = buttons;
                            buttons = {};
                            buttons.parent = hwnd;
                            native.Restore();
                            if (!LiveTitle(hwnd, this))
                                return;
                            if (StockPadding(bar, true))
                                SyncPadding(bar);
                            if (!LiveTitle(hwnd, this))
                                return;
                            if (legacy)
                                ArrangeHandoff(title, grid, gap, destination == SlotKind::Right);
                            else {
                                title.UpdateLayout();
                                if (LiveTitle(hwnd, this))
                                    title.RecomputeDragRegions();
                            }
                        } catch (...) {
                        }
                        if (!LiveTitle(hwnd, this))
                            return;
                        EndPositioning(hwnd, this);
                        PostMessageW(hwnd, ValidateMessage(), 0, 0);
                    });
                watches[watchCount++] = {slot, changed};
            }
            for (auto property : {c::TitleBar::LeftHeaderProperty(), c::TitleBar::ContentProperty(),
                                  c::TitleBar::RightHeaderProperty()}) {
                if (!presented && property == slot)
                    continue;
                auto token =
                    control.RegisterPropertyChangedCallback(property, [this, hwnd](auto const &, auto const &) {
                        try {
                            WatchActions();
                            pendingSlot = true;
                        } catch (...) {
                            PostMessageW(hwnd, ValidateMessage(), 0, 0);
                        }
                    });
                watches[watchCount++] = {property, token};
            }
        }
        // Move lazy Back and PaneToggle buttons before their first arrange.
        auto watchPosition = [this, hwnd](x::DependencyProperty const &property) {
            auto token =
                control.RegisterPropertyChangedCallback(property, [this, hwnd](auto const &, auto const &changed) {
                    if (!LiveTitle(hwnd, this) || !header || waiting || positioning)
                        return;
                    // Only new lazy presenters need another column assignment.
                    // Updating an existing label does not move the actions.
                    if ((Alternate() || presented) &&
                        (changed == c::TitleBar::TitleProperty() || changed == c::TitleBar::SubtitleProperty() ||
                         changed == c::TitleBar::IconSourceProperty()) &&
                        (presented || mirrored || panel.Children().Size() == moves.size())) {
                        // The centered action can move when the title changes
                        // even if the action itself retains the same width.
                        if (presented || destination == SlotKind::Right)
                            pendingSlot = true;
                        return;
                    }
                    positioning = true;
                    try {
                        RestoreColumns();
                        Position(current);
                        RefreshInput();
                    } catch (...) {
                        PostMessageW(hwnd, ValidateMessage(), 0, 0);
                    }
                    EndPositioning(hwnd, this);
                });
            watches[watchCount++] = {property, token};
        };
        watchPosition(x::FrameworkElement::FlowDirectionProperty());
        watchPosition(c::TitleBar::IsBackButtonVisibleProperty());
        watchPosition(c::TitleBar::IsPaneToggleButtonVisibleProperty());
        if (Alternate() || presented) {
            watchPosition(c::TitleBar::TitleProperty());
            watchPosition(c::TitleBar::SubtitleProperty());
            watchPosition(c::TitleBar::IconSourceProperty());
        }
        if (control.IsLoaded())
            return Finish(lights, app);
        // WindowChrome has declared the control but not its lazy presenters.
        // Leave the native buttons intact until the actual slot exists.
        BeginWait();
        onLoad = control.Loaded(winrt::auto_revoke, [this, app, hwnd](auto const &, auto const &) {
            if (!waiting)
                return;
            auto lights = current;
            try {
                Finish(lights, app);
            } catch (...) {
                if (!LiveTitle(hwnd, this))
                    return;
                Release(lights, app, false);
                mounted = false;
                PostMessageW(hwnd, ValidateMessage(), 0, 0);
            }
        });
    }
    bool Valid(c::Grid const &page, c::StackPanel const &lights) const {
        uint32_t index{};
        if (!mounted || !AtEdge(lights))
            return false;
        if (waiting)
            return page.Children().IndexOf(control, index);
        if (Find(page, Slot(lights)) != control || !header || header.Content() != Slot(lights) ||
            mirrored != (control.FlowDirection() == x::FlowDirection::RightToLeft) || panel != Template())
            return false;
        if (destination == SlotKind::Content) {
            if (!contentGrid || !panel.Children().IndexOf(contentGrid, index) ||
                contentGrid.Padding() != SlotPadding() || !contentGrid.Children().IndexOf(header, index))
                return false;
        } else if (!panel.Children().IndexOf(header, index))
            return false;
        if (Alternate() && !mirrored && moves.size() != panel.Children().Size())
            return false;
        if (panel.ColumnDefinitions().Size() != (mirrored || Alternate() ? 13u : 12u))
            return false;
        if ((mirrored || Alternate()) &&
            (!panel.ColumnDefinitions().IndexOf(extra, index) || index != (mirrored ? 12u : 1u)))
            return false;
        for (auto const &move : moves)
            if (c::Grid::GetColumn(move.item) != move.to)
                return false;
        if (!mirrored && !Alternate()) {
            for (auto item : panel.Children()) {
                auto part = item.as<x::FrameworkElement>();
                if (part == header)
                    continue;
                if (c::Grid::GetColumn(part) <= 1 ||
                    (part.Name() == L"PART_PaneToggleButton" && c::Grid::GetColumn(part) != 3))
                    return false;
            }
        }
        return true;
    }
    void BeginWait() {
        auto hwnd = buttons.parent;
        if (GetPropW(hwnd, styler::chrome::OriginalTitleProperty) ||
            !SetPropW(hwnd, styler::chrome::OriginalTitleProperty, reinterpret_cast<HANDLE>(UINT_PTR(2))))
            winrt::throw_hresult(E_FAIL);
        RemovePropW(hwnd, styler::InlineProperty);
        waiting = true;
    }
    void EndWait() noexcept {
        if (waiting && styler::IsOriginalTitlePending(buttons.parent))
            RemovePropW(buttons.parent, styler::chrome::OriginalTitleProperty);
        waiting = false;
    }
    void Unwatch() noexcept {
        onRightSize.revoke();
        onContentSize.revoke();
        onTitleSize.revoke();
        actionResized = titleResized = false;
        ClearIconHandoff();
        onLoad.revoke();
        onFocus.revoke();
        pendingSlot = false;
        current = nullptr;
        EndWait();
        onRowSize.revoke();
        while (watchCount) {
            auto &watch = watches[--watchCount];
            try {
                control.UnregisterPropertyChangedCallback(watch.property, watch.token);
            } catch (...) {
            }
            watch = {};
        }
    }
    void Release(c::StackPanel const &lights, w::AppWindow const &app, bool destroyed) noexcept {
        Unwatch();
        try {
            RestoreColumns();
        } catch (...) {
        }
        // Restore the frame before asking WindowChrome for its insets.
        // While WS_DLGFRAME is retired, 2.7 can still report zero even
        // after restoring the height. Keep the renderer guarded until
        // the lamp slot is gone. 1.8 reads Back and Pane in its slot setter.
        if (!destroyed && mounted && collapsed)
            try {
                buttons.frame.Restore(buttons.parent);
                auto bar = RequireTitleBar(app);
                if (bar.ExtendsContentIntoTitleBar() &&
                    bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
                    bar.PreferredHeightOption(height);
                if (control.IsLoaded()) {
                    if (StockPadding(bar, true))
                        SyncPadding(bar);
                    if (legacy && AtEdge(lights)) {
                        lights.Visibility(x::Visibility::Collapsed);
                        control.UpdateLayout();
                    }
                }
            } catch (...) {
            }
        try {
            if (row) {
                RemoveFromRow(lights);
            } else if (!presented && mounted && OwnsSlot(lights) && !control.GetBindingExpression(SlotProperty()))
                RestoreValue(control, SlotProperty(), savedHeader);
        } catch (...) {
        }
        const bool refreshPresentation = presented;
        if (presented) {
            const auto hwnd = buttons.parent;
            const bool live = LiveTitle(hwnd, this);
            ClearPresentation();
            if (live && !LiveTitle(hwnd, this))
                return;
        }
        presented = false;
        row = nullptr;
        savedHeader = nullptr;
        // A compatible template replacement keeps the existing suppression.
        if (!destroyed)
            buttons.Restore();
        try {
            if (collapsed && !destroyed) {
                auto bar = RequireTitleBar(app);
                if (bar.ExtendsContentIntoTitleBar() &&
                    bar.PreferredHeightOption() == w::TitleBarHeightOption::Collapsed)
                    bar.PreferredHeightOption(height);
            }
            if (!destroyed && mounted && (!legacy || refreshPresentation) && control.IsLoaded()) {
                control.UpdateLayout();
                if (legacy)
                    RefreshLegacy(control);
                else
                    control.RecomputeDragRegions();
            }
        } catch (...) {
        }
        mounted = false;
        control = nullptr;
    }
};
