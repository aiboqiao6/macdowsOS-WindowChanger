#pragma once
// The host has already separated its blank drag surface from its actions.
// The adapter owns just the edge column. Restoring the native caption must
// never expand the drag surface over a command, even for one input event.
struct InsetActions {
    using Value = winrt::Windows::Foundation::IInspectable;
    c::Grid surface{nullptr};
    c::StackPanel left{nullptr}, right{nullptr};
    // A host-owned panel lays out both command groups and an editable
    // center. Shift the panel as one unit, never its individual children.
    c::Panel spanning{nullptr};
    // An icon may precede a complete viewer, or share a five-column
    // header with search layers. Only move the outer grid's direct children.
    struct OuterCell {
        x::FrameworkElement item;
        int column, span;
        Value saved{nullptr};
    };
    std::vector<OuterCell> outer;
    std::shared_ptr<InsetActions> viewer;
    unsigned Columns() const {
        if (!outer.empty())
            return viewer ? 2u : 5u;
        return spanning ? 3u : 4u + unsigned(bool(right));
    }
    c::ColumnDefinition leading{nullptr}, actions{nullptr}, center{nullptr}, trailing{nullptr}, tail{nullptr};
    Value originalSurface{nullptr}, originalLeft{nullptr}, originalRight{nullptr};

    static bool Plain(x::FrameworkElement const &element, x::DependencyProperty const &property) {
        auto v = element.ReadLocalValue(property);
        return !element.GetBindingExpression(property) &&
               (v == x::DependencyProperty::UnsetValue() || v.try_as<winrt::Windows::Foundation::IPropertyValue>());
    }
    static bool Cell(x::FrameworkElement const &e, int column, int span = 1) {
        return !c::Grid::GetRow(e) && c::Grid::GetRowSpan(e) == 1 && c::Grid::GetColumn(e) == column &&
               c::Grid::GetColumnSpan(e) == span && Plain(e, c::Grid::ColumnProperty()) &&
               Plain(e, c::Grid::ColumnSpanProperty());
    }
    static bool Stack(c::StackPanel const &group, x::HorizontalAlignment alignment) {
        return group && group.Orientation() == c::Orientation::Horizontal && group.HorizontalAlignment() == alignment &&
               StandardTitle::Untransformed(group) && group.Margin().Left >= 0 && group.Margin().Right >= 0 &&
               !group.Clip() &&
               group.ReadLocalValue(x::UIElement::RenderTransformProperty()) == x::DependencyProperty::UnsetValue();
    }
    bool OuterParts(c::Grid const &panel, c::StackPanel const &lights, unsigned offset) const {
        auto children = panel.Children();
        auto defs = panel.ColumnDefinitions();
        const auto count = unsigned(outer.size());
        if (defs.Size() != Columns() + unsigned(bool(lights)) || children.Size() < count + unsigned(bool(lights)) ||
            defs.GetAt(offset + (viewer ? 0 : 1)) != actions || actions.Width().GridUnitType != x::GridUnitType::Auto ||
            defs.GetAt(offset + (viewer ? 1 : 2)) != center || center.Width().GridUnitType != x::GridUnitType::Star ||
            center.Width().Value <= 0 || !std::isinf(center.MaxWidth()))
            return false;
        for (unsigned i = 0; i < count; ++i) {
            auto const &cell = outer[i];
            if (children.GetAt(i) != cell.item || !Cell(cell.item, cell.column + int(offset), cell.span))
                return false;
        }
        // A deferred teaching tip is a popup, not part of the title track.
        bool found = false, tip = false;
        for (unsigned i = count; i < children.Size(); ++i) {
            auto child = children.GetAt(i);
            if (lights && child == lights && !found)
                found = true;
            else if (!viewer && !tip && child.try_as<c::TeachingTip>())
                tip = true;
            else
                return false;
        }
        if (found != bool(lights))
            return false;
        if (viewer) {
            auto inner = outer[1].item.as<c::UserControl>();
            return StandardTitle::Full(inner) && inner.IsEnabled() && inner.Opacity() > 0 &&
                   StandardTitle::FullGrid(surface) && !surface.RowDefinitions().Size() &&
                   viewer->Parts(inner, surface, nullptr);
        }
        return defs.GetAt(offset) == leading && defs.GetAt(offset + 3) == tail && defs.GetAt(offset + 4) == trailing &&
               leading.Width().GridUnitType == x::GridUnitType::Pixel &&
               trailing.Width().GridUnitType == x::GridUnitType::Pixel &&
               tail.Width().GridUnitType == x::GridUnitType::Auto;
    }
    bool Parts(c::Control const &owner, c::Grid const &panel, c::StackPanel const &lights, bool rtl = false) const {
        auto host = owner.try_as<c::UserControl>();
        auto children = panel.Children();
        auto defs = panel.ColumnDefinitions();
        const auto offset = unsigned(lights && !rtl);
        if (!outer.empty())
            return host && host.Content() == panel && OuterParts(panel, lights, offset);
        if (spanning) {
            if (!host || host.Content() != panel || children.Size() != 2u + unsigned(bool(lights)) ||
                children.GetAt(0) != surface || children.GetAt(1) != spanning ||
                (lights && children.GetAt(2) != lights) || defs.Size() != Columns() + unsigned(bool(lights)) ||
                defs.GetAt(offset) != leading || defs.GetAt(offset + 1) != center ||
                defs.GetAt(offset + 2) != trailing || leading.Width().GridUnitType != x::GridUnitType::Pixel ||
                trailing.Width().GridUnitType != x::GridUnitType::Pixel ||
                center.Width().GridUnitType != x::GridUnitType::Star || center.Width().Value <= 0 ||
                !std::isinf(center.MaxWidth()) || !Cell(surface, 1 + int(offset)) ||
                !StandardTitle::FullGrid(surface) || surface.Children().Size() || surface.ColumnDefinitions().Size() ||
                surface.RowDefinitions().Size() || !Cell(spanning, int(offset), 3) || !StandardTitle::Full(spanning) ||
                spanning.Opacity() <= 0 || spanning.Children().Size() != 3)
                return false;
            auto middle = spanning.Children().GetAt(1).try_as<c::Grid>();
            return middle && middle.HorizontalAlignment() == x::HorizontalAlignment::Center &&
                   spanning.Children().GetAt(0).try_as<c::Grid>() && spanning.Children().GetAt(2).try_as<c::Grid>();
        }
        const auto extra = unsigned(bool(right));
        const auto count = 2u + unsigned(bool(right));
        if (!host || host.Content() != panel || !surface || !left ||
            children.Size() != count + unsigned(bool(lights)) || children.GetAt(0) != surface ||
            children.GetAt(1) != left || (right && children.GetAt(2) != right) ||
            (lights && children.GetAt(count) != lights) || defs.Size() != 4u + unsigned(bool(lights)) + extra ||
            defs.GetAt(offset) != leading || defs.GetAt(offset + 1) != actions || defs.GetAt(offset + 2) != center ||
            defs.GetAt(offset + 3 + extra) != trailing || leading.Width().GridUnitType != x::GridUnitType::Pixel ||
            trailing.Width().GridUnitType != x::GridUnitType::Pixel ||
            actions.Width().GridUnitType != x::GridUnitType::Auto ||
            center.Width().GridUnitType != x::GridUnitType::Star || center.Width().Value <= 0 ||
            !std::isinf(center.MaxWidth()) ||
            (extra && (defs.GetAt(offset + 3) != tail || tail.Width().GridUnitType != x::GridUnitType::Auto)) ||
            !StandardTitle::FullGrid(surface) || surface.Children().Size() || surface.ColumnDefinitions().Size() ||
            surface.RowDefinitions().Size() || surface.Height() == 0 || surface.MaxHeight() <= 0 ||
            surface.Opacity() <= 0 || surface.VerticalAlignment() != x::VerticalAlignment::Stretch ||
            !Cell(surface, 2 + int(offset)) || !Cell(left, 1 + int(offset)) ||
            !Stack(left, x::HorizontalAlignment::Left))
            return false;
        auto buttons = left.Children();
        if (!right) {
            if (!buttons.Size() || buttons.Size() > 2 || !buttons.GetAt(0).try_as<c::Button>())
                return false;
            if (buttons.Size() == 1)
                return true;
            // A navigation title may share the Auto slot with Back. The
            // empty Grid remains the only draggable part of this layout.
            auto label = buttons.GetAt(1).try_as<c::TextBlock>();
            return label && StandardTitle::Untransformed(label) && !label.Clip() && label.Margin().Left >= 0 &&
                   label.Margin().Right >= 0;
        }
        if (!Cell(right, 3 + int(offset)) || !Stack(right, x::HorizontalAlignment::Right) || buttons.Size() != 2 ||
            !buttons.GetAt(1).try_as<c::TextBlock>())
            return false;
        auto nested = buttons.GetAt(0).try_as<c::StackPanel>();
        return Stack(nested, x::HorizontalAlignment::Left) && nested.Children().Size() == 2 &&
               nested.Children().GetAt(0).try_as<c::Button>() && nested.Children().GetAt(1).try_as<c::Button>();
    }
    bool Read(c::Grid const &panel) {
        auto defs = panel.ColumnDefinitions();
        auto list = panel.Children();
        if (defs.Size() == 2 && list.Size() == 2) {
            auto icon = list.GetAt(0).try_as<c::Control>();
            auto inner = list.GetAt(1).try_as<c::UserControl>();
            if (!icon || !inner || !inner.Content())
                return false;
            surface = inner.Content().try_as<c::Grid>();
            if (!surface || surface.ColumnDefinitions().Size() != 3)
                return false;
            viewer = std::make_shared<InsetActions>();
            if (!viewer->Read(surface) || !viewer->spanning)
                return false;
            actions = defs.GetAt(0);
            center = defs.GetAt(1);
            outer = {{icon, 0, 1}, {inner, 1, 1}};
            return true;
        }
        if (defs.Size() == 5 && (list.Size() == 6 || list.Size() == 7)) {
            surface = list.GetAt(0).try_as<c::Grid>();
            auto padding = list.GetAt(1).try_as<c::Grid>();
            auto icon = list.GetAt(2).try_as<c::Control>();
            auto overlay = list.GetAt(3).try_as<x::Shapes::Rectangle>();
            auto search = list.GetAt(4).try_as<c::RelativePanel>();
            auto commands = list.GetAt(5).try_as<c::Control>();
            if (!surface || !padding || !icon || !overlay || !search || !commands)
                return false;
            leading = defs.GetAt(0);
            actions = defs.GetAt(1);
            center = defs.GetAt(2);
            tail = defs.GetAt(3);
            trailing = defs.GetAt(4);
            outer = {{surface, 1, 3}, {padding, 0, 1}, {icon, 1, 1}, {overlay, 0, 5}, {search, 0, 5}, {commands, 3, 1}};
            return true;
        }
        if (defs.Size() == 3 && list.Size() == 2) {
            leading = defs.GetAt(0);
            center = defs.GetAt(1);
            trailing = defs.GetAt(2);
            surface = list.GetAt(0).try_as<c::Grid>();
            spanning = list.GetAt(1).try_as<c::Panel>();
            return surface && spanning;
        }
        if ((list.Size() != 2 && list.Size() != 3) || defs.Size() != list.Size() + 2)
            return false;
        leading = defs.GetAt(0);
        actions = defs.GetAt(1);
        center = defs.GetAt(2);
        trailing = defs.GetAt(defs.Size() - 1);
        if (defs.Size() == 5)
            tail = defs.GetAt(3);
        surface = list.GetAt(0).try_as<c::Grid>();
        left = list.GetAt(1).try_as<c::StackPanel>();
        if (list.Size() == 3)
            right = list.GetAt(2).try_as<c::StackPanel>();
        return surface && left && (list.Size() == 2 || right);
    }
    void Prepare() {
        if (!outer.empty()) {
            for (auto &cell : outer)
                cell.saved = cell.item.ReadLocalValue(c::Grid::ColumnProperty());
            return;
        }
        originalSurface = surface.ReadLocalValue(c::Grid::ColumnProperty());
        originalLeft = spanning ? spanning.ReadLocalValue(c::Grid::ColumnProperty())
                                : left.ReadLocalValue(c::Grid::ColumnProperty());
        if (right)
            originalRight = right.ReadLocalValue(c::Grid::ColumnProperty());
    }
    void Arrange(bool rtl) {
        const int offset = !rtl;
        if (!outer.empty()) {
            for (auto const &cell : outer)
                c::Grid::SetColumn(cell.item, cell.column + offset);
            return;
        }
        if (spanning) {
            c::Grid::SetColumn(spanning, offset);
            c::Grid::SetColumn(surface, 1 + offset);
            return;
        }
        c::Grid::SetColumn(left, 1 + offset);
        if (right)
            c::Grid::SetColumn(right, 3 + offset);
        c::Grid::SetColumn(surface, 2 + offset);
    }
    void Restore(bool rtl) const {
        auto column = [&](x::FrameworkElement const &e, int position, Value const &saved) {
            if (saved && !e.GetBindingExpression(c::Grid::ColumnProperty()) &&
                c::Grid::GetColumn(e) == position + int(!rtl))
                RestoreValue(e, c::Grid::ColumnProperty(), saved);
        };
        if (!outer.empty()) {
            for (auto const &cell : outer)
                column(cell.item, cell.column, cell.saved);
            return;
        }
        if (spanning) {
            column(spanning, 0, originalLeft);
            column(surface, 1, originalSurface);
            return;
        }
        column(left, 1, originalLeft);
        if (right)
            column(right, 3, originalRight);
        column(surface, 2, originalSurface);
    }
};

// A template selector can replace the content of the title while its original
// presenter and drag target remain owned by the host. Use only the existing
// template Grid. Never treat the separate full-screen controls as a caption.
struct PresenterTitle {
    InsetActions inset;
    c::Control owner{nullptr};
    c::Grid panel{nullptr};
    c::ContentPresenter slot{nullptr};
    c::ColumnDefinition originalStar{nullptr}, originalAuto{nullptr};

    // Do not use FindName on a deferred control. The host releases this
    // layout before showing its separate full-screen commands. While dormant
    // their attached properties, including any bindings, stay untouched.
    bool Children(c::StackPanel const &lights) const {
        auto children = panel.Children();
        const auto required = lights ? 2u : 1u;
        if (children.Size() < required || children.Size() > required + 1)
            return false;
        uint32_t index{};
        if (!children.IndexOf(slot, index) || (lights && !children.IndexOf(lights, index)))
            return false;
        if (children.Size() == required)
            return bool(originalAuto);
        for (auto child : children) {
            if (child == slot || child == lights)
                continue;
            auto group = child.try_as<c::StackPanel>();
            return group && group.Name() == L"PartFullscreenSystemButtonsStackPanel" &&
                   group.Visibility() == x::Visibility::Collapsed && !c::Grid::GetRow(group) &&
                   c::Grid::GetRowSpan(group) == 1 && c::Grid::GetColumnSpan(group) == 1 &&
                   c::Grid::GetColumn(group) == int(bool(originalAuto)) &&
                   (!originalAuto || (group.Orientation() == c::Orientation::Horizontal &&
                                      group.HorizontalAlignment() == x::HorizontalAlignment::Right));
        }
        return false;
    }
    // Keep search, visual-state bindings and the original commands together.
    // Only the outer presenter changes column. The editor can stay centered
    // or expand across the full row without touching our Auto column.
    bool searchPresenter{};
    bool commandPresenter{}, deferredCommands{};
    // The centered command panel owns all three groups. Its parent reserves
    // system insets. Never reparent commands or adjust those inset widths.
    // Editing replaces the centered commands in the same presenter. Its
    // empty drag grid spans the back/title group and a trailing tool group.
    // The original presenter continues to own both system inset columns.
    static bool BackTitleTemplate(c::Grid const &grid) {
        using Unit = x::GridUnitType;
        if (!grid || !StandardTitle::FullGrid(grid) || grid.RowDefinitions().Size())
            return false;
        auto defs = grid.ColumnDefinitions();
        auto cells = grid.Children();
        if (defs.Size() != 4 || cells.Size() != 3 || defs.GetAt(0).Width().GridUnitType != Unit::Pixel ||
            defs.GetAt(1).Width().GridUnitType != Unit::Auto || defs.GetAt(2).Width().GridUnitType != Unit::Star ||
            defs.GetAt(2).Width().Value <= 0 || defs.GetAt(3).Width().GridUnitType != Unit::Pixel)
            return false;
        auto cell = [](x::FrameworkElement const &part, int column, int span) {
            return part && !c::Grid::GetRow(part) && c::Grid::GetRowSpan(part) == 1 &&
                   c::Grid::GetColumn(part) == column && c::Grid::GetColumnSpan(part) == span;
        };
        auto surface = cells.GetAt(0).try_as<c::Grid>();
        auto leading = cells.GetAt(1).try_as<c::StackPanel>();
        auto trailing = cells.GetAt(2).try_as<c::StackPanel>();
        if (!cell(surface, 1, 2) || surface.Children().Size() || !StandardTitle::FullGrid(surface) ||
            !cell(leading, 1, 1) || !cell(trailing, 2, 1) || leading.Children().Size() != 2 ||
            trailing.Children().Size() != 1 || !trailing.Children().GetAt(0).try_as<c::Control>() ||
            !leading.Children().GetAt(1).try_as<c::TextBlock>())
            return false;
        auto actions = leading.Children().GetAt(0).try_as<c::StackPanel>();
        return actions && actions.Children().Size() == 2 && actions.Children().GetAt(0).try_as<c::Button>() &&
               actions.Children().GetAt(1).try_as<c::Button>();
    }
    static bool CommandTemplate(c::Grid const &grid) {
        using Unit = x::GridUnitType;
        if (!StandardTitle::FullGrid(grid) || grid.RowDefinitions().Size())
            return false;
        auto defs = grid.ColumnDefinitions();
        auto cells = grid.Children();
        if (defs.Size() != 3 || cells.Size() != 2 || defs.GetAt(0).Width().GridUnitType != Unit::Pixel ||
            defs.GetAt(1).Width().GridUnitType != Unit::Star || defs.GetAt(1).Width().Value <= 0 ||
            defs.GetAt(2).Width().GridUnitType != Unit::Pixel)
            return false;
        auto surface = cells.GetAt(0).try_as<c::Grid>();
        auto groups = cells.GetAt(1).try_as<c::Panel>();
        if (!surface || !groups || surface.Children().Size() || !StandardTitle::FullGrid(surface) ||
            c::Grid::GetColumn(surface) != 1 || c::Grid::GetColumnSpan(surface) != 1 || c::Grid::GetColumn(groups) ||
            c::Grid::GetColumnSpan(groups) != 3 || !StandardTitle::Full(groups) || groups.Children().Size() != 3)
            return false;
        auto left = groups.Children().GetAt(0).try_as<c::Grid>();
        auto title = groups.Children().GetAt(1).try_as<c::Grid>();
        auto right = groups.Children().GetAt(2).try_as<c::Grid>();
        if (!left || !title || !right || left.Children().Size() != 3 || !title.Children().Size() ||
            !right.Children().Size())
            return false;
        auto commands = left.Children();
        return commands.GetAt(0).try_as<c::Button>() && commands.GetAt(1).try_as<c::CommandBar>() &&
               commands.GetAt(2).try_as<c::CommandBar>();
    }
    static bool SearchTemplate(c::Grid const &grid) {
        if (!StandardTitle::FullGrid(grid) || grid.RowDefinitions().Size())
            return false;
        auto defs = grid.ColumnDefinitions();
        auto cells = grid.Children();
        using Unit = x::GridUnitType;
        if (defs.Size() != 5 || (cells.Size() != 6 && cells.Size() != 7) ||
            defs.GetAt(0).Width().GridUnitType != Unit::Pixel || defs.GetAt(1).Width().GridUnitType != Unit::Auto ||
            defs.GetAt(2).Width().GridUnitType != Unit::Star || defs.GetAt(2).Width().Value <= 0 ||
            defs.GetAt(3).Width().GridUnitType != Unit::Auto || defs.GetAt(4).Width().GridUnitType != Unit::Pixel ||
            (cells.Size() == 7 && !cells.GetAt(6).try_as<c::TeachingTip>()))
            return false;
        auto surface = cells.GetAt(0).try_as<c::Grid>();
        auto padding = cells.GetAt(1).try_as<c::Grid>();
        auto icon = cells.GetAt(2).try_as<c::UserControl>();
        auto overlay = cells.GetAt(3).try_as<x::Shapes::Rectangle>();
        auto editor = cells.GetAt(4).try_as<c::RelativePanel>();
        auto commands = cells.GetAt(5).try_as<c::Control>();
        auto cell = [](x::FrameworkElement const &item, int col, int span = 1) {
            return item && c::Grid::GetColumn(item) == col && c::Grid::GetColumnSpan(item) == span &&
                   !c::Grid::GetRow(item) && c::Grid::GetRowSpan(item) == 1;
        };
        if (!cell(surface, 1, 3) || surface.Children().Size() || !StandardTitle::FullGrid(surface) ||
            !cell(padding, 0) || padding.Children().Size() || !cell(icon, 1) || !cell(overlay, 0, 5) ||
            !cell(commands, 3) || (!cell(editor, 2) && !cell(editor, 0, 5)) || editor.Children().Size() != 1)
            return false;
        auto component = editor.Children().GetAt(0).try_as<c::UserControl>();
        auto inner = component && component.Content() ? component.Content().try_as<c::Grid>() : nullptr;
        if (!inner)
            return false;
        for (auto item : inner.Children())
            if (item.try_as<c::AutoSuggestBox>())
                return true;
        return false;
    }
    bool HasTitleContent() const {
        auto value = slot.Content();
        if (!value)
            return false;
        auto element = value.try_as<x::FrameworkElement>();
        // A selector may supply a data object. Inspect only its existing root,
        // without instantiating the template or walking the rest of the page.
        using Tree = x::Media::VisualTreeHelper;
        if (!element && Tree::GetChildrenCount(slot) == 1)
            element = Tree::GetChild(slot, 0).try_as<x::FrameworkElement>();
        auto visible = [](x::FrameworkElement const &item) {
            return item && item.Visibility() == x::Visibility::Visible && item.Opacity() > 0 && item.Height() != 0 &&
                   item.MaxHeight() > 0 && item.Width() != 0 && item.MaxWidth() > 0;
        };
        if (!visible(element))
            return false;
        if (auto view = element.try_as<c::UserControl>()) {
            auto content = view.Content();
            if (!content)
                return false;
            element = content.try_as<x::FrameworkElement>();
            if (!visible(element))
                return false;
        }
        auto grid = element.try_as<c::Grid>();
        if (!grid)
            return false;
        if (searchPresenter) {
            if (!originalAuto)
                return false;
            if (!commandPresenter)
                return SearchTemplate(grid);
            return grid.ColumnDefinitions().Size() == 4 ? BackTitleTemplate(grid) : CommandTemplate(grid);
        }
        for (auto child : grid.Children()) {
            auto item = child.try_as<x::FrameworkElement>();
            if (!visible(item))
                continue;
            if (item.try_as<c::Primitives::ButtonBase>() || item.try_as<c::TextBox>())
                return true;
            // A search-only template may have an empty drag element beside
            // the editor. Preserve the component and its suggestion popup.
            if (StandardTitle::SearchContent(item))
                return true;
            if (auto text = item.try_as<c::TextBlock>(); text && !text.Text().empty())
                return true;
            if (auto image = item.try_as<c::Image>(); image && image.Source())
                return true;
            if (auto border = item.try_as<c::Border>(); border && (border.Child() || border.Background()))
                return true;
        }
        return false;
    }
    bool Parts(c::StackPanel const &lights, bool rtl = false) const {
        using Tree = x::Media::VisualTreeHelper;
        return owner && owner.IsEnabled() && StandardTitle::Full(owner) && owner.Opacity() > 0 &&
               !owner.Padding().Left && !owner.Padding().Right && !owner.Padding().Top &&
               !owner.BorderThickness().Left && !owner.BorderThickness().Right && !owner.BorderThickness().Top &&
               StandardTitle::FullGrid(panel) && panel.Opacity() > 0 && !panel.RowDefinitions().Size() &&
               !panel.ColumnSpacing() &&
               (inset.surface ? inset.Parts(owner, panel, lights, rtl)
                              : Tree::GetChildrenCount(owner) == 1 && Tree::GetChild(owner, 0) == panel &&
                                    Children(lights) && slot.Name() == L"PartTitleBarPresenter" &&
                                    StandardTitle::Full(slot) && HasTitleContent() && slot.Opacity() > 0 &&
                                    !slot.GetBindingExpression(c::Grid::ColumnProperty()) && !c::Grid::GetRow(slot) &&
                                    c::Grid::GetColumnSpan(slot) == 1 && c::Grid::GetRowSpan(slot) == 1);
    }
    bool Read(c::Control const &control, bool beforeShow = false) {
        using Tree = x::Media::VisualTreeHelper;
        if (!control)
            return false;
        owner = control;
        if (auto view = control.try_as<c::UserControl>(); !searchPresenter && view && view.Content()) {
            auto grid = view.Content().try_as<c::Grid>();
            if (grid && ((grid.ColumnDefinitions().Size() >= 3 && grid.ColumnDefinitions().Size() <= 5) ||
                         (grid.ColumnDefinitions().Size() == 2 && grid.Children().Size() == 2 &&
                          grid.Children().GetAt(1).try_as<c::UserControl>()))) {
                panel = grid;
                return inset.Read(panel) && Parts(nullptr);
            }
        }
        // On first show the page can already own the header while WinUI
        // has not yet materialized the control template. Apply only the
        // framework template, without instantiating deferred commands.
        if (beforeShow && searchPresenter && !Tree::GetChildrenCount(control))
            control.ApplyTemplate();
        if (Tree::GetChildrenCount(control) != 1)
            return false;
        panel = Tree::GetChild(control, 0).try_as<c::Grid>();
        if (!panel || panel.Children().Size() > 2)
            return false;
        auto columns = panel.ColumnDefinitions();
        if (columns.Size()) {
            if (columns.Size() != 2)
                return false;
            originalStar = columns.GetAt(0);
            originalAuto = columns.GetAt(1);
            if (originalStar.Width().GridUnitType != x::GridUnitType::Star ||
                originalAuto.Width().GridUnitType != x::GridUnitType::Auto)
                return false;
        }
        for (auto child : panel.Children())
            if (auto presenter = child.try_as<c::ContentPresenter>())
                slot = presenter;
        if (beforeShow && searchPresenter && originalAuto && slot && slot.Name() == L"PartTitleBarPresenter" &&
            slot.Content() && !Tree::GetChildrenCount(slot))
            slot.UpdateLayout();
        if (!slot || c::Grid::GetColumn(slot))
            return false;
        if (Parts(nullptr))
            return true;
        // A fixed row can receive its command view during the first layout.
        // Keep the native caption until the complete tree can be validated.
        if (!beforeShow || !commandPresenter || !originalAuto || slot.Name() != L"PartTitleBarPresenter" ||
            !Children(nullptr) || slot.GetBindingExpression(c::Grid::ColumnProperty()))
            return false;
        deferredCommands = true;
        return true;
    }
};

// Keep the original drag surface separate from the buttons. Body, loading
// view and footer continue to span the full width below the title row.
struct NavigationTitle {
    c::Grid page{nullptr}, drag{nullptr};
    c::Frame frame{nullptr};
    c::Button toggle{nullptr};
    PresenterTitle templated;
    c::TabView tabs{nullptr};
    HWND tabRoute{};
    bool pendingHeader{};
    bool AwaitingTemplate() const {
        return pendingHeader || templated.deferredCommands || AwaitingTabs();
    }
    // The declared body can precede creation of the title by a navigation
    // event. Never add a column or hide native buttons on the loading page.
    static c::Frame LoadingBody(c::Grid const &grid) {
        if (!grid || grid.Name() != L"ContentGrid" || !StandardTitle::FullGrid(grid) ||
            grid.RowDefinitions().Size() != 2 || grid.ColumnDefinitions().Size() || grid.Children().Size() != 1 ||
            grid.RowDefinitions().GetAt(1).Height().GridUnitType != x::GridUnitType::Star)
            return nullptr;
        auto body = grid.Children().GetAt(0).try_as<c::Frame>();
        return body && c::Grid::GetRow(body) == 1 && !c::Grid::GetColumn(body) && c::Grid::GetRowSpan(body) == 1 &&
                       c::Grid::GetColumnSpan(body) == 1
                   ? body
                   : nullptr;
    }
    bool AwaitingTabs() const {
        return tabs && !tabPanel;
    }
    bool ConfirmedTabs(bool ready = true) const {
        if (!tabRoute)
            return true; // Explicit host attach or a different template.
        auto value = tabs.TabStripFooter();
        auto surface = value ? value.try_as<c::Grid>() : nullptr;
        return surface && styler::tab_route::Matches(tabRoute, winrt::get_abi(tabs), winrt::get_abi(surface)) &&
               (!ready || GetPropW(tabRoute, styler::tab_route::Ready) == winrt::get_abi(surface));
    }
    c::Grid tabPanel{nullptr};
    c::ContentPresenter tabFooter{nullptr};
    c::Grid Row() const {
        return tabs ? tabPanel : templated.owner ? templated.panel : page;
    }
    x::FrameworkElement RowContent() const {
        return templated.owner ? templated.slot.as<x::FrameworkElement>() : drag.as<x::FrameworkElement>();
    }
    bool Rtl() const {
        return Row().FlowDirection() == x::FlowDirection::RightToLeft;
    }
    x::FrameworkElement body{nullptr}, loading{nullptr}, footer{nullptr};
    c::ColumnDefinition edge{nullptr}, content{nullptr};
    bool mirrored{}, mounted{};
    using Value = winrt::Windows::Foundation::IInspectable;
    Value dragColumn{nullptr}, buttonColumn{nullptr}, bodySpan{nullptr}, loadingSpan{nullptr}, footerSpan{nullptr};

    static bool Shape(c::Grid const &grid, bool dialog, bool threeRows = false) {
        if (!grid || !StandardTitle::Full(grid) || grid.Padding().Left || grid.Padding().Right || grid.Padding().Top ||
            grid.RowDefinitions().Size() != (threeRows ? 3u : 2u) || grid.ColumnSpacing())
            return false;
        auto rows = grid.RowDefinitions();
        auto row = rows.GetAt(0);
        if (!StandardTitle::Usable(row))
            return false;
        auto first = row.Height();
        return (dialog ? first.GridUnitType == x::GridUnitType::Pixel && first.Value > 0
                       : first.GridUnitType == x::GridUnitType::Auto) &&
               rows.GetAt(1).Height().GridUnitType == x::GridUnitType::Star && rows.GetAt(1).Height().Value > 0 &&
               (!threeRows || rows.GetAt(2).Height().GridUnitType == x::GridUnitType::Auto) &&
               !grid.BorderThickness().Left && !grid.BorderThickness().Right && !grid.BorderThickness().Top;
    }
    // A TabView header is logical, so it lands on the system-button side
    // in RTL. Reserve a column in the template's original two-row Grid.
    // The list, add button, header and drag footer keep their own layout.
    bool TabUsable() const {
        auto rows = tabPanel.RowDefinitions();
        if (rows.Size() != 2 || !StandardTitle::Usable(rows.GetAt(0), tabs))
            return false;
        auto value = tabs.TabStripFooter();
        auto surface = value ? value.try_as<c::Grid>() : nullptr;
        if (!surface)
            return false;
        for (auto const &part : {tabPanel, drag, surface}) {
            if (!part || part.Height() == 0 || part.MaxHeight() == 0 || part.Opacity() <= 0 ||
                part.Visibility() != x::Visibility::Visible || !part.IsHitTestVisible())
                return false;
        }
        // A direct replacement first updates TabStripFooter, then its
        // presenter loads the new Grid. Keep the original column and
        // caption while the same presenter is completing that change.
        return surface.IsLoaded() ||
               (mounted && tabFooter && surface.Name() == L"DragRegion" && !surface.Children().Size());
    }
    bool TabParts(c::StackPanel const &lights = nullptr) const {
        using Tree = x::Media::VisualTreeHelper;
        if (!tabs || !tabPanel || !drag || !body || !ConfirmedTabs() || !StandardTitle::FullGrid(page) ||
            page.RowDefinitions().Size() || page.ColumnDefinitions().Size() || page.Children().Size() != 1 ||
            page.Children().GetAt(0) != tabs || !StandardTitle::Full(tabs) || !TabUsable() || tabs.Padding().Left ||
            tabs.Padding().Right || tabs.BorderThickness() != x::Thickness{} || Tree::GetChildrenCount(tabs) != 1 ||
            Tree::GetChild(tabs, 0) != tabPanel || !StandardTitle::FullGrid(tabPanel) ||
            tabPanel.RowDefinitions().Size() != 2 || tabPanel.ColumnSpacing() ||
            tabPanel.Children().Size() != (lights ? 3u : 2u) || drag.Name() != L"TabContainerGrid" ||
            body.Name() != L"TabContentPresenter" || drag.Parent() != tabPanel || body.Parent() != tabPanel ||
            !StandardTitle::Full(drag) || c::Grid::GetRow(drag) || c::Grid::GetRowSpan(drag) != 1 ||
            c::Grid::GetColumnSpan(drag) != 1 || c::Grid::GetRow(body) != 1 || c::Grid::GetColumn(body) ||
            c::Grid::GetRowSpan(body) != 1 || c::Grid::GetColumnSpan(body) != (lights ? 2 : 1) ||
            c::Grid::GetColumn(drag) != int(lights && !mirrored) ||
            drag.GetBindingExpression(c::Grid::ColumnProperty()) ||
            body.GetBindingExpression(c::Grid::ColumnSpanProperty()))
            return false;
        auto value = tabs.TabStripFooter();
        auto surface = value ? value.try_as<c::Grid>() : nullptr;
        if (!surface || surface.Name() != L"DragRegion" || surface.Children().Size() ||
            !StandardTitle::FullGrid(surface))
            return false;
        if (!tabFooter || tabFooter.Name() != L"RightContentPresenter" || Tree::GetParent(tabFooter) != drag ||
            c::Grid::GetColumn(tabFooter) != 3)
            return false;
        if (!surface.IsLoaded())
            return mounted && lights && tabFooter.Content() == surface;
        return Tree::GetParent(surface) == tabFooter && tabFooter.Content() == surface;
    }
    static NavigationTitle Find(c::Grid const &grid, c::Frame const &frame, bool host, HWND controller,
                                bool allowWait = false) {
        NavigationTitle result;
        result.frame = frame;
        if (!grid || grid.ColumnDefinitions().Size())
            return {};
        if (controller && !host && !frame && GetPropW(controller, styler::RequestProperty) &&
            (IsWindowVisible(controller) || GetPropW(controller, styler::PendingShowProperty)) &&
            grid.RowDefinitions().Size() == 2 &&
            grid.RowDefinitions().GetAt(0).Height().GridUnitType == x::GridUnitType::Star) {
            if (auto body = LoadingBody(grid)) {
                result.pendingHeader = true;
                result.body = body;
                result.page = grid;
                return result;
            }
        }
        if ((host || controller) && grid.Children().Size() == 1 && !grid.RowDefinitions().Size()) {
            using Tree = x::Media::VisualTreeHelper;
            auto view = grid.Children().GetAt(0).try_as<c::TabView>();
            if (!view)
                return {};
            result.tabs = view;
            result.page = grid;
            result.tabRoute = host ? nullptr : controller;
            if (!result.ConfirmedTabs(false))
                return {};
            if (!result.ConfirmedTabs()) {
                // Both native show and a page swap can precede template creation.
                // Reserve ownership only. Loaded will revalidate the entire tree.
                auto footer = view.TabStripFooter().as<c::Grid>();
                if (allowWait && !footer.IsLoaded() && StandardTitle::FullGrid(grid) && StandardTitle::Full(view) &&
                    footer.Name() == L"DragRegion" && !footer.Children().Size() && StandardTitle::FullGrid(footer))
                    return result;
                return {};
            }
            if (Tree::GetChildrenCount(view) != 1)
                return {};
            result.tabPanel = Tree::GetChild(view, 0).try_as<c::Grid>();
            if (!result.tabPanel || result.tabPanel.ColumnDefinitions().Size() ||
                result.tabPanel.Children().Size() != 2)
                return {};
            for (auto child : result.tabPanel.Children()) {
                if (auto row = child.try_as<c::Grid>())
                    result.drag = row;
                else if (auto content = child.try_as<c::ContentPresenter>())
                    result.body = content;
            }
            auto value = view.TabStripFooter();
            auto surface = value ? value.try_as<c::Grid>() : nullptr;
            if (!surface || !surface.IsLoaded())
                return {};
            auto owner = Tree::GetParent(surface);
            if (!owner)
                return {};
            result.tabFooter = owner.try_as<c::ContentPresenter>();
            return result.TabParts() ? result : NavigationTitle{};
        }
        // Standalone windows require a separate search or centered command template.
        // All other presenters still require an explicit host handoff.
        // Keep two-Grid fixed-height dialogs on their existing ReadRows path.
        const bool commands =
            !host && controller && grid.Children().Size() == 2 && Shape(grid, true) &&
            (grid.Children().GetAt(0).try_as<c::Frame>() || grid.Children().GetAt(1).try_as<c::Frame>());
        if ((host || controller) && grid.Children().Size() == 2 && (commands || Shape(grid, false))) {
            result.templated.commandPresenter = commands;
            result.templated.searchPresenter = !host;
            for (auto child : grid.Children()) {
                auto item = child.try_as<x::FrameworkElement>();
                if (!item || c::Grid::GetColumn(item) || c::Grid::GetRowSpan(item) != 1 ||
                    c::Grid::GetColumnSpan(item) != 1)
                    return {};
                if (!c::Grid::GetRow(item) && result.templated.Read(item.try_as<c::Control>(), allowWait))
                    result.drag = result.templated.panel;
                else if (c::Grid::GetRow(item) == 1 && (item.try_as<c::Frame>() || item.try_as<c::Grid>()))
                    result.body = item;
                else
                    return {};
            }
            if (!result.body || !result.drag || (commands && !result.body.try_as<c::Frame>()))
                return {};
            result.page = grid;
            return result;
        }
        return ReadRows(grid, frame);
    }
    static NavigationTitle ReadRows(c::Grid const &grid, c::Frame const &frame,
                                    NavigationTitle const *current = nullptr, c::StackPanel const &lights = nullptr) {
        NavigationTitle result;
        result.frame = frame;
        const bool threeRows = grid.RowDefinitions().Size() == 3;
        uint32_t index{};
        const auto count = grid.Children().Size() - (lights && grid.Children().IndexOf(lights, index));
        const bool dialog = !threeRows && count == 2;
        const bool navigation = !dialog && !threeRows;
        if ((threeRows && count != 3 && count != 4) || (navigation && count != 3) || !Shape(grid, dialog, threeRows))
            return {};
        for (auto child : grid.Children()) {
            if (lights && child == lights)
                continue;
            auto item = child.try_as<x::FrameworkElement>();
            if (!item || c::Grid::GetRowSpan(item) != 1 || item.GetBindingExpression(c::Grid::ColumnProperty()) ||
                item.GetBindingExpression(c::Grid::ColumnSpanProperty()))
                return {};
            const int row = c::Grid::GetRow(item);
            const bool titleItem = current && (item == current->drag || item == current->toggle);
            const bool spanning =
                current && (item == current->body || item == current->footer || item == current->loading);
            if ((titleItem && row) || (spanning && !row) ||
                c::Grid::GetColumn(item) != int(titleItem && !current->mirrored) ||
                c::Grid::GetColumnSpan(item) != (spanning ? 2 : 1))
                return {};
            if (row == 1) {
                if (threeRows && !result.loading && item.try_as<c::StackPanel>()) {
                    result.loading = item;
                } else if (!result.body &&
                           (navigation ? bool(item.try_as<c::NavigationView>()) : bool(item.try_as<c::Grid>()))) {
                    result.body = item;
                } else
                    return {};
            } else if (row == 2 && threeRows && !result.footer && item.try_as<c::Grid>()) {
                result.footer = item;
            } else if (!row && !result.drag && item.try_as<c::Grid>()) {
                result.drag = item.as<c::Grid>();
            } else if (!row && navigation && !result.toggle &&
                       item.HorizontalAlignment() == x::HorizontalAlignment::Left) {
                result.toggle = item.try_as<c::Button>();
            } else
                return {};
        }
        if ((current && (result.body == current->footer || result.footer == current->body)) || !result.body ||
            (navigation && !result.toggle) || (threeRows && !result.footer) || !result.drag || !result.TitleContent())
            return {};
        result.page = grid;
        return result;
    }
    bool TitleContent() const {
        if (!toggle) {
            if (drag.Name() != (footer ? L"CustomTitleBar" : L"TitleBarGrid") || !StandardTitle::FullGrid(drag) ||
                (footer && !(drag.Height() > 0)) || drag.ColumnDefinitions().Size() || drag.RowDefinitions().Size() ||
                drag.Children().Size() != 1)
                return false;
            auto caption = drag.Children().GetAt(0).try_as<c::TextBlock>();
            return caption && (footer || caption.Name() == L"CaptionTextBlock") && !caption.IsTextSelectionEnabled() &&
                   !c::Grid::GetColumn(caption) && !c::Grid::GetRow(caption) &&
                   caption.Visibility() == x::Visibility::Visible;
        }
        if (drag.Name() != L"AppTitleBar" || drag.Children().Size() != 2 ||
            drag.Visibility() != x::Visibility::Visible ||
            drag.HorizontalAlignment() != x::HorizontalAlignment::Stretch || !std::isnan(drag.Width()) ||
            !std::isinf(drag.MaxWidth()) || drag.ColumnDefinitions().Size() != 2 || !drag.IsHitTestVisible())
            return false;
        auto icon = drag.Children().GetAt(0).try_as<c::Image>();
        auto text = drag.Children().GetAt(1).try_as<c::TextBlock>();
        return icon && text && c::Grid::GetColumn(icon) == 0 && c::Grid::GetColumn(text) == 1 &&
               drag.ColumnDefinitions().GetAt(0).Width().GridUnitType == x::GridUnitType::Auto &&
               drag.ColumnDefinitions().GetAt(1).Width().GridUnitType == x::GridUnitType::Star;
    }
    unsigned EdgeColumn(bool rtl) const {
        if (templated.inset.surface)
            return rtl ? templated.inset.Columns() : 0u;
        return rtl ? (templated.originalAuto ? 2u : 1u) : 0u;
    }
    void Arrange(c::StackPanel const &lights) {
        auto defs = Row().ColumnDefinitions();
        const bool rtl = Rtl();
        uint32_t index{};
        if (defs.IndexOf(edge, index)) {
            if (index == EdgeColumn(rtl))
                return;
            defs.RemoveAt(index);
        }
        mirrored = rtl;
        defs.InsertAt(EdgeColumn(rtl), edge);
        c::Grid::SetColumn(lights, EdgeColumn(rtl));
        if (toggle)
            c::Grid::SetColumn(toggle, rtl ? 0 : 1);
        if (templated.inset.surface)
            templated.inset.Arrange(rtl);
        else
            c::Grid::SetColumn(RowContent(), rtl ? 0 : 1);
    }
    void Mount(c::StackPanel const &lights) {
        if (!templated.inset.surface)
            dragColumn = RowContent().ReadLocalValue(c::Grid::ColumnProperty());
        if (toggle)
            buttonColumn = toggle.ReadLocalValue(c::Grid::ColumnProperty());
        if (!templated.owner)
            bodySpan = body.ReadLocalValue(c::Grid::ColumnSpanProperty());
        if (loading)
            loadingSpan = loading.ReadLocalValue(c::Grid::ColumnSpanProperty());
        if (footer)
            footerSpan = footer.ReadLocalValue(c::Grid::ColumnSpanProperty());
        edge = c::ColumnDefinition();
        edge.Width({1, x::GridUnitType::Auto});
        mounted = true;
        if (templated.inset.surface) {
            templated.inset.Prepare();
        } else if (templated.originalStar) {
            content = templated.originalStar;
        } else {
            content = c::ColumnDefinition();
            content.Width({1, x::GridUnitType::Star});
            Row().ColumnDefinitions().Append(content);
        }
        if (!templated.owner)
            c::Grid::SetColumnSpan(body, 2);
        if (loading)
            c::Grid::SetColumnSpan(loading, 2);
        if (footer)
            c::Grid::SetColumnSpan(footer, 2);
        Arrange(lights);
        Row().Children().Append(lights);
        if (!Valid(lights))
            winrt::throw_hresult(E_NOTIMPL);
    }
    bool Valid(c::StackPanel const &lights) const {
        uint32_t index{};
        if (AwaitingTemplate())
            return false;
        auto defs = Row().ColumnDefinitions();
        auto items = Row().Children();
        if (templated.inset.surface) {
            return mounted && defs.IndexOf(edge, index) && index == EdgeColumn(mirrored) &&
                   edge.Width().GridUnitType == x::GridUnitType::Auto && c::Grid::GetColumn(lights) == int(index) &&
                   !c::Grid::GetRow(lights) && Shape(page, false) && !page.ColumnDefinitions().Size() &&
                   page.Children().Size() == 2 && page.Children().IndexOf(templated.owner, index) &&
                   page.Children().IndexOf(body, index) && c::Grid::GetRow(body) == 1 && body.Margin().Top >= 0 &&
                   StandardTitle::SpansFirstRow(page, templated.owner) &&
                   StandardTitle::Usable(page.RowDefinitions().GetAt(0), templated.owner) &&
                   templated.Parts(lights, mirrored);
        }
        if (!mounted || defs.Size() != (templated.originalAuto ? 3u : 2u) || defs.GetAt(EdgeColumn(mirrored)) != edge ||
            (templated.originalAuto && (defs.GetAt(mirrored ? 1 : 2) != templated.originalAuto ||
                                        templated.originalAuto.Width().GridUnitType != x::GridUnitType::Auto)) ||
            defs.GetAt(mirrored ? 0 : 1) != content || edge.Width().GridUnitType != x::GridUnitType::Auto ||
            content.Width().GridUnitType != x::GridUnitType::Star || !items.IndexOf(lights, index) ||
            c::Grid::GetRow(lights) || c::Grid::GetColumn(lights) != int(EdgeColumn(mirrored)))
            return false;
        if (tabs)
            return TabParts(lights);
        if (templated.owner) {
            return Shape(page, templated.commandPresenter) && !page.ColumnDefinitions().Size() &&
                   page.Children().Size() == 2 && page.Children().IndexOf(templated.owner, index) &&
                   page.Children().IndexOf(body, index) && StandardTitle::SpansFirstRow(page, templated.owner) &&
                   c::Grid::GetRow(body) == 1 && templated.Parts(lights) &&
                   c::Grid::GetColumn(templated.slot) == int(!mirrored);
        }
        if (toggle &&
            (!items.IndexOf(toggle, index) || c::Grid::GetRowSpan(toggle) != 1 || c::Grid::GetColumnSpan(toggle) != 1 ||
             c::Grid::GetRow(toggle) || toggle.HorizontalAlignment() != x::HorizontalAlignment::Left ||
             c::Grid::GetColumn(toggle) != int(!mirrored) || toggle.GetBindingExpression(c::Grid::ColumnProperty())))
            return false;
        auto spans = [&](x::FrameworkElement const &item, int row) {
            return items.IndexOf(item, index) && c::Grid::GetRow(item) == row && c::Grid::GetRowSpan(item) == 1 &&
                   !c::Grid::GetColumn(item) && c::Grid::GetColumnSpan(item) == 2 &&
                   !item.GetBindingExpression(c::Grid::ColumnSpanProperty());
        };
        if (!Shape(page, !toggle && !footer, bool(footer)) || !TitleContent() ||
            items.Size() != 3u + bool(toggle) + bool(footer) + bool(loading) || !spans(body, 1) ||
            (loading && !spans(loading, 1)) || (footer && !spans(footer, 2)) || c::Grid::GetRowSpan(drag) != 1 ||
            c::Grid::GetColumnSpan(drag) != 1 || !items.IndexOf(drag, index) || c::Grid::GetRow(drag) ||
            c::Grid::GetColumn(drag) != int(!mirrored) || drag.GetBindingExpression(c::Grid::ColumnProperty()))
            return false;
        return true;
    }
    void RestoreColumn(x::FrameworkElement const &item, Value const &original) const {
        if (item && !item.GetBindingExpression(c::Grid::ColumnProperty()) && c::Grid::GetColumn(item) == int(!mirrored))
            RestoreValue(item, c::Grid::ColumnProperty(), original);
    }
    static void RestoreSpan(x::FrameworkElement const &item, Value const &original) {
        if (item && !item.GetBindingExpression(c::Grid::ColumnSpanProperty()) && c::Grid::GetColumnSpan(item) == 2)
            RestoreValue(item, c::Grid::ColumnSpanProperty(), original);
    }
    // A refresh can replace the row contents without replacing the Frame or
    // page. Keep the live strip and both columns. Touch only changed roles.
    bool RefreshRows(c::StackPanel const &lights) {
        if (!mounted || templated.owner || tabs)
            return false;
        auto defs = page.ColumnDefinitions();
        if (defs.Size() != 2 || defs.GetAt(EdgeColumn(mirrored)) != edge || defs.GetAt(!mirrored) != content ||
            (lights.Parent() && lights.Parent() != page))
            return false;
        auto next = ReadRows(page, frame, this, lights);
        if (!next.page)
            return false;
        auto replaceColumn = [&](auto &item, auto const &replacement, Value &original) {
            if (item == replacement)
                return;
            RestoreColumn(item, original);
            item = replacement;
            if (item) {
                original = item.ReadLocalValue(c::Grid::ColumnProperty());
                c::Grid::SetColumn(item, !mirrored);
            } else
                original = nullptr;
        };
        auto replaceSpan = [&](auto &item, auto const &replacement, Value &original) {
            if (item == replacement)
                return;
            RestoreSpan(item, original);
            item = replacement;
            if (item) {
                original = item.ReadLocalValue(c::Grid::ColumnSpanProperty());
                c::Grid::SetColumnSpan(item, 2);
            } else
                original = nullptr;
        };
        replaceColumn(drag, next.drag, dragColumn);
        replaceColumn(toggle, next.toggle, buttonColumn);
        replaceSpan(body, next.body, bodySpan);
        replaceSpan(loading, next.loading, loadingSpan);
        replaceSpan(footer, next.footer, footerSpan);
        if (mirrored != Rtl())
            Arrange(lights);
        uint32_t index{};
        if (!page.Children().IndexOf(lights, index))
            page.Children().Append(lights);
        return Valid(lights);
    }
    void Release(c::StackPanel const &lights) noexcept {
        if (!mounted)
            return;
        mounted = false;
        try {
            uint32_t index{};
            auto panel = Row();
            if (panel.Children().IndexOf(lights, index))
                panel.Children().RemoveAt(index);
            auto defs = panel.ColumnDefinitions();
            if (defs.IndexOf(edge, index))
                defs.RemoveAt(index);
            if (!templated.originalStar && content && defs.IndexOf(content, index))
                defs.RemoveAt(index);
            if (templated.inset.surface)
                templated.inset.Restore(mirrored);
            else
                RestoreColumn(RowContent(), dragColumn);
            RestoreColumn(toggle, buttonColumn);
            if (!templated.owner)
                RestoreSpan(body, bodySpan);
            RestoreSpan(loading, loadingSpan);
            RestoreSpan(footer, footerSpan);
        } catch (...) {
        }
    }
};
