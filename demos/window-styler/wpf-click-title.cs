using System;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Shell;
using System.Windows.Media;

namespace Macdows.WpfInline
{
    public static partial class Entry
    {
        // This owned, borderless search window has one window command. Its
        // editor, split search action, advanced action and result line all
        // share the same Grid. Never shift a result span or reparent a menu.
        sealed class SearchTitle
        {
            readonly Window owner;
            readonly Grid grid;
            readonly StackPanel actions;
            readonly Button find, advanced, close;
            ColumnDefinition borrowed, separator, trailing;
            GridLength trailingWidth;
            int edge;

            public static bool Candidate(Window window)
            {
                var page = window.Content as Grid;
                if (page == null || page.RowDefinitions.Count != 3 || page.ColumnDefinitions.Count != 9 ||
                    page.Children.Count != 6 || !(page.Children[0] is TextBox)) return false;
                var tools = page.Children[1] as StackPanel;
                return tools != null && tools.Children.Count == 2 && tools.Children[0] is Button &&
                    tools.Children[1] is Menu && page.Children[2] is Button && page.Children[3] is Button &&
                    page.Children[4] is ProgressBar && page.Children[5] is TextBlock;
            }

            public SearchTitle(Window window, Grid page)
            {
                owner = window;
                grid = page;
                actions = (StackPanel)page.Children[1];
                find = (Button)actions.Children[0];
                advanced = (Button)page.Children[2];
                close = (Button)page.Children[3];
            }

            public bool SameParts(Grid page, int start)
            {
                return grid == page && page.Children.Count == start + 6 && page.Children[start] is TextBox &&
                    page.Children[start + 1] == actions && actions.Children.Count == 2 &&
                    actions.Children[0] == find && actions.Children[1] is Menu &&
                    page.Children[start + 2] == advanced && page.Children[start + 3] == close &&
                    page.Children[start + 4] is ProgressBar && page.Children[start + 5] is TextBlock;
            }

            public void Watch(Action<DependencyObject, DependencyProperty> watch)
            {
                watch(owner, FrameworkElement.DataContextProperty);
                watch(grid, FrameworkElement.HorizontalAlignmentProperty);
                watch(actions, StackPanel.OrientationProperty);
                foreach (var button in new[] { find, advanced })
                {
                    watch(button, ButtonBase.CommandProperty);
                    watch(button, ButtonBase.CommandParameterProperty);
                }
            }

            static bool At(UIElement element, int column, int row = 0, int span = 1)
            {
                return Grid.GetColumn(element) == column && Grid.GetColumnSpan(element) == span &&
                    Grid.GetRow(element) == row && Grid.GetRowSpan(element) == 1;
            }

            static bool Spacer(ColumnDefinition column)
            {
                var source = DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty);
                return column.Width.IsAbsolute && !source.IsExpression && !source.IsAnimated && !source.IsCurrent &&
                    column.MinWidth == 0 && double.IsPositiveInfinity(column.MaxWidth) && column.SharedSizeGroup == null;
            }

            int LeftEdge { get { return grid.FlowDirection == FlowDirection.LeftToRight ? 0 : grid.ColumnDefinitions.Count - 1; } }

            static bool OwnsWidth(ColumnDefinition column, GridLength width)
            {
                return column != null && column.Width == width &&
                    DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty).IsCurrent;
            }

            static void ReturnWidth(ColumnDefinition column, GridLength width)
            {
                if (OwnsWidth(column, width)) column.InvalidateProperty(ColumnDefinition.WidthProperty);
            }

            // SizeToContent may render inside Show while the bindings are
            // still queued. Reserve the cell from the declared roles, but
            // forward input only once all three bindings have actual commands.
            static bool Role(Button button, object model, string path)
            {
                var expression = button.GetBindingExpression(ButtonBase.CommandProperty);
                if (expression == null || button.DataContext != model ||
                    ViewTitle.ContextPath(expression.ParentBinding) != path) return false;
                if (expression.Status == BindingStatus.Unattached) return button.Command == null;
                return expression.Status == BindingStatus.Active && expression.DataItem == model && button.Command != null;
            }

            public bool Ready()
            {
                return close.Command != null && find.Command != null && advanced.Command != null;
            }

            public bool Current(Border strip, bool beforeMirror = false)
            {
                int start = strip == null ? 0 : 1;
                var columns = grid.ColumnDefinitions;
                var model = owner.DataContext;
                if (owner.Content != grid || owner.Owner == null || owner.WindowStyle != WindowStyle.None ||
                    columns.Count != 9 || grid.RowDefinitions.Count != 3 || !grid.RowDefinitions[0].Height.IsAuto ||
                    grid.RowDefinitions[0].MaxHeight <= 0 || !SameParts(grid, start) ||
                    grid.HorizontalAlignment != HorizontalAlignment.Stretch || !TitleSlot(owner, grid) ||
                    grid.Visibility != Visibility.Visible || !grid.IsHitTestVisible ||
                    actions.Orientation != Orientation.Horizontal || !CanFill(columns[1]) ||
                    !columns[3].Width.IsAuto || !columns[5].Width.IsAuto || !columns[7].Width.IsAuto ||
                    !At(grid.Children[start], 1) || !At(actions, 3) || !At(advanced, 5) || !At(close, 7) ||
                    !At(grid.Children[start + 4], 1, 2, 6) || !At(grid.Children[start + 5], 1, 2, 6)) return false;

                if (strip == null)
                {
                    if (!Spacer(columns[0]) || !Spacer(columns[6]) || !Spacer(columns[8])) return false;
                }
                else if (grid.Children[0] != strip || strip.Visibility != Visibility.Visible ||
                    (!beforeMirror && edge != LeftEdge) || !At(strip, edge) || columns[edge] != borrowed ||
                    !OwnsWidth(borrowed, GridLength.Auto) || borrowed.MinWidth != 0 ||
                    !double.IsPositiveInfinity(borrowed.MaxWidth) || borrowed.SharedSizeGroup != null ||
                    columns[6] != separator || !OwnsWidth(separator, GridLength.Auto) ||
                    (trailing == null ? !Spacer(columns[8 - edge]) :
                        columns[8 - edge] != trailing || !OwnsWidth(trailing, trailingWidth))) return false;

                var command = close.Command;
                return model != null && !(command is System.Windows.Input.RoutedCommand) &&
                    (command == null || (find.Command != command && advanced.Command != command)) &&
                    advanced.CommandParameter == owner &&
                    close.CommandParameter == owner && close.CommandTarget == null &&
                    close.ClickMode == ClickMode.Release && !close.IsDefault && !close.IsCancel &&
                    Role(find, model, "SearchCommand") && Role(advanced, model, "OpenAdvancedSearchCommand") &&
                    Role(close, model, "CloseWindowCommand");
            }

            // The separator before the retired close column is empty too.
            // Reuse it and the wider outside gap so a compact search editor
            // keeps its available space. The Grid still measures the light.
            public void Place(Border strip)
            {
                Release();
                edge = LeftEdge;
                var columns = grid.ColumnDefinitions;
                borrowed = columns[edge];
                separator = columns[6];
                separator.SetCurrentValue(ColumnDefinition.WidthProperty, GridLength.Auto);
                if (columns[8 - edge].Width.Value > borrowed.Width.Value)
                {
                    trailing = columns[8 - edge];
                    trailingWidth = borrowed.Width;
                    trailing.SetCurrentValue(ColumnDefinition.WidthProperty, trailingWidth);
                }
                borrowed.SetCurrentValue(ColumnDefinition.WidthProperty, GridLength.Auto);
                Grid.SetColumn(strip, edge);
            }

            public void Mirror(Border strip)
            {
                if (edge != LeftEdge && Current(strip, true)) Place(strip);
            }

            public void Release()
            {
                ReturnWidth(borrowed, GridLength.Auto);
                ReturnWidth(separator, GridLength.Auto);
                ReturnWidth(trailing, trailingWidth);
                borrowed = separator = trailing = null;
            }
        }

        // WindowChrome or the original header owns dragging. The original
        // Click handler decides whether the dialog commits or cancels.
        sealed class ClickTitle
        {
            static readonly string[] Keys = { "CloseButtonStyle", "MinimizeButtonStyle", "MaximizeButtonStyle" };
            readonly Window window;
            readonly Panel root;
            // A dialog Grid can own its own drag handler even with a zero
            // WindowChrome caption. Both vertical hosts put it before the body.
            public readonly bool DialogBar;
            // Some docked dialogs register Escape on the title close button.
            // Other layouts leave that shortcut on a business button below it.
            public readonly bool DockedCancel;
            public bool UsesNativeCaption { get { return DialogBar || DockedCancel || pair != null; } }
            public readonly SearchTitle Search;
            public bool UsesColumns { get { return ArtClose == null && Search == null && Row is Grid; } }
            bool TwoColumns { get { return slots.Length == 2; } }
            // Preserve the natural row height when the glyph sets it.
            public Visibility Suppressed { get { return TwoColumns || frame != null ? Visibility.Hidden : Visibility.Collapsed; } }
            readonly TextBlock label;
            readonly WindowChrome chrome;
            readonly ColumnDefinition[] slots;
            readonly Border frame;
            readonly Border templateFrame, drag;
            readonly ControlTemplate template;
            public bool TemplateCaption { get { return template != null; } }
            readonly Label caption;
            public readonly Panel Row;
            public readonly ButtonBase[] Buttons;

            public static bool IsDialogBar(DependencyObject item)
            {
                return item is Grid && item.GetType().Name == "DialogTitleBar";
            }

            public static bool Candidate(DependencyObject item)
            {
                var grid = item as Grid;
                if (grid == null) return false;
                if (IsDialogBar(grid))
                    return grid.ColumnDefinitions.Count == 2 && grid.Children.Count == 2 &&
                        grid.Children[0] is TextBlock && grid.Children[1] is Button;
                if (grid.Parent is DockPanel && DockPanel.GetDock(grid) == Dock.Top)
                    return grid.ColumnDefinitions.Count == 2 && grid.Children.Count == 2 &&
                        grid.Children[1] is Button && ((Button)grid.Children[1]).Name == "dialogCloseButton";
                return grid.Name == "titleBar" && Grid.GetRow(grid) == 0 &&
                    (grid.ColumnDefinitions.Count == 3 || grid.ColumnDefinitions.Count == 5);
            }

            ClickTitle(Window owner, Panel page, Grid row, WindowChrome frame)
            {
                window = owner;
                root = page;
                Row = row;
                chrome = frame;
                label = row.Children[0] as TextBlock;
                slots = new ColumnDefinition[row.ColumnDefinitions.Count];
                row.ColumnDefinitions.CopyTo(slots, 0);
                DialogBar = IsDialogBar(row);
                Buttons = new ButtonBase[TwoColumns ? 1 : slots.Length - 2];
                Buttons[0] = row.Children[Buttons.Length] as Button;
                DockedCancel = TwoColumns && !DialogBar && ((Button)Buttons[0]).IsCancel;
                if (Buttons.Length == 3)
                {
                    Buttons[1] = row.Children[1] as Button;
                    Buttons[2] = row.Children[2] as ToggleButton;
                }
            }

            ClickTitle(Window owner, Border border, Grid page, DockPanel row, Label title, Button close)
            {
                window = owner;
                frame = border;
                root = page;
                Row = row;
                chrome = WindowChrome.GetWindowChrome(owner);
                DialogBar = true;
                caption = title;
                slots = Array.Empty<ColumnDefinition>();
                Buttons = new ButtonBase[] { close };
            }

            // A Border handles dragging while the first DockPanel carries
            // the title. Never treat buttons in the two presenters as chrome.
            public static ClickTitle InspectBorder(Window window, ClickTitle previous)
            {
                var border = window.Content as Border;
                var page = border == null ? null : border.Child as Grid;
                if (page == null || page.Children.Count != 3 || !(page.Children[1] is ContentControl) ||
                    !(page.Children[2] is ContentControl)) return null;
                var row = page.Children[0] as DockPanel;
                if (row == null || row.Children.Count != 2) return null;
                var title = row.Children[0] as Label;
                var close = row.Children[1] as Button;
                if (title == null || close == null || close.GetType().Name != "GlyphButton") return null;
                if (previous != null && previous.frame == border && previous.root == page && previous.Row == row &&
                    previous.caption == title && previous.Buttons[0] == close &&
                    previous.chrome == WindowChrome.GetWindowChrome(window)) return previous;
                return new ClickTitle(window, border, page, row, title, close);
            }

            // CustomChromeWindow supplies the caption in the Window template,
            // independent of the document or UserControl assigned to Content.
            public static bool CustomFrame(Window owner)
            {
                for (var type = owner.GetType(); type != null && type != typeof(Window); type = type.BaseType)
                    if (type.FullName == "Microsoft.VisualStudio.PlatformUI.Shell.Controls.CustomChromeWindow") return true;
                return false;
            }

            // Fixed client templates can contain artwork spanning the title
            // and body. Reuse the actual cancel button so its command, focus,
            // access key, visibility binding and command target stay intact.
            public readonly Button ArtClose;
            readonly UIElement state;
            readonly object closeCommand;
            static readonly DependencyProperty[] moved = {
                Grid.ColumnProperty, FrameworkElement.HorizontalAlignmentProperty,
                FrameworkElement.MarginProperty, Control.TemplateProperty
            };
            object[] applied;
            bool Mirrored { get { return Row.FlowDirection == FlowDirection.RightToLeft; } }
            Thickness CloseMargin(double inset)
            {
                return Mirrored ? new Thickness(0, ArtClose.Margin.Top, inset, 0) :
                    new Thickness(inset, ArtClose.Margin.Top, 0, 0);
            }
            ClickTitle(Window owner, Grid grid, Button close)
            {
                window = owner;
                template = owner.Template;
                Row = grid;
                state = grid.Children[0];
                ArtClose = close;
                var commandField = owner.GetType().GetField("CloseCommand", System.Reflection.BindingFlags.Public |
                    System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.FlattenHierarchy);
                if (commandField != null && commandField.IsInitOnly) closeCommand = commandField.GetValue(null);
                Buttons = new ButtonBase[] { close };
                slots = new ColumnDefinition[0];
            }

            static ClickTitle Artwork(Window owner, ClickTitle previous)
            {
                if (VisualTreeHelper.GetChildrenCount(owner) != 1) return null;
                var outer = VisualTreeHelper.GetChild(owner, 0);
                if (VisualTreeHelper.GetChildrenCount(outer) == 0) return null;
                var border = VisualTreeHelper.GetChild(outer, 0) as Border;
                var grid = border == null ? null : border.Child as Grid;
                if (grid == null || grid.TemplatedParent != owner || grid.Children.Count != 6) return null;
                var close = grid.Children[4] as Button;
                if (close == null || close.TemplatedParent != owner || close.Name != "CloseButton" ||
                    close.GetType().Name != "GlyphButton") return null;
                if (previous != null && previous.ArtClose == close && previous.Row == grid &&
                    previous.state == grid.Children[0] && previous.template == owner.Template) return previous;
                return new ClickTitle(owner, grid, close);
            }

            bool Owns(int i)
            {
                return applied != null && applied[i] != null && Equals(ArtClose.GetValue(moved[i]), applied[i]) &&
                    DependencyPropertyHelper.GetValueSource(ArtClose, moved[i]).IsCurrent;
            }

            bool ArtCurrent(bool mounted)
            {
                var grid = (Grid)Row;
                var close = ArtClose;
                var command = close.Command;
                if (window.Template != template || window.WindowStyle != WindowStyle.None ||
                    window.ResizeMode != ResizeMode.NoResize || !window.IsAncestorOf(grid) ||
                    close.FlowDirection != grid.FlowDirection || grid.RowDefinitions.Count != 3 ||
                    grid.ColumnDefinitions.Count != 6 || grid.Children.Count != 6 || grid.Children[0] != state ||
                    !(state is StackPanel) || state.Visibility == Visibility.Visible ||
                    !(grid.Children[1] is Image) || Grid.GetColumn(grid.Children[1]) != 0 ||
                    Grid.GetColumnSpan(grid.Children[1]) != 3 || Grid.GetRowSpan(grid.Children[1]) < 3 ||
                    !(grid.Children[2] is StackPanel) || Grid.GetColumn(grid.Children[2]) != 1 ||
                    Grid.GetRow(grid.Children[2]) != 1 || !(grid.Children[3] is System.Windows.Shapes.Rectangle) ||
                    Grid.GetColumn(grid.Children[3]) != 3 || grid.Children[4] != close ||
                    !(grid.Children[5] is StackPanel) || Grid.GetColumn(grid.Children[5]) != 4 ||
                    grid.ColumnDefinitions[Mirrored ? 5 : 0].ActualWidth < 18 + close.ActualWidth / 2 ||
                    Grid.GetColumnSpan(grid.Children[5]) != 1 || Grid.GetColumnSpan(grid.Children[2]) != 1 ||
                    !grid.RenderTransform.Value.IsIdentity || !close.RenderTransform.Value.IsIdentity ||
                    !grid.LayoutTransform.Value.IsIdentity || !close.LayoutTransform.Value.IsIdentity || grid.RowDefinitions[0].ActualHeight < WpfLight.Diameter ||
                    !grid.IsHitTestVisible || close.Name != "CloseButton" || !close.IsCancel || close.IsDefault ||
                    close.ClickMode != ClickMode.Release || close.VerticalAlignment != VerticalAlignment.Top ||
                    Grid.GetRow(close) != 0 || Grid.GetRowSpan(close) != 1 || Grid.GetColumnSpan(close) != 1 ||
                    !(close.Content is System.Windows.Shapes.Path) || !close.IsHitTestVisible ||
                    close.Visibility != Visibility.Visible || command == null || close.CommandParameter != null ||
                    close.CommandTarget != null || close.Style == null || close.Style != close.TryFindResource("CloseButtonStyle"))
                    return false;
                if (!ReferenceEquals(command, closeCommand)) return false;
                if (mounted && (Grid.GetColumn(close) != (Mirrored ? 5 : 0) ||
                    close.HorizontalAlignment != (Mirrored ? HorizontalAlignment.Right : HorizontalAlignment.Left))) return false;
                for (int i = 0; i < moved.Length; ++i)
                {
                    if (mounted)
                    {
                        if (applied[i] != null && !Owns(i)) return false;
                    }
                    else
                    {
                        var source = DependencyPropertyHelper.GetValueSource(close, moved[i]);
                        if (source.IsAnimated || source.IsCurrent || source.IsCoerced ||
                            (source.IsExpression && (BindingOperations.IsDataBound(close, moved[i]) ||
                                source.BaseValueSource == BaseValueSource.Local))) return false;
                    }
                }
                if (!mounted && (Grid.GetColumn(close) != 4 ||
                    close.HorizontalAlignment != HorizontalAlignment.Right)) return false;
                // A live width binding or a row resize can clip an already
                // mounted command. Leave the original control in charge until
                // both its hit box and the physical inset are usable again.
                if (close.ActualWidth < WpfLight.Diameter || close.ActualHeight < WpfLight.Diameter ||
                    close.Margin.Top < 0 ||
                    close.Margin.Top + close.ActualHeight > grid.RowDefinitions[0].ActualHeight + 1) return false;
                if (mounted && (!grid.IsArrangeValid || !grid.IsVisible || window.WindowState == WindowState.Minimized))
                    return true;
                artInset = Lease.ArtInset(grid, close.ActualWidth);
                return artInset >= 0;
            }

            double artInset;
            public void MoveClose()
            {
                double inset = Lease.ArtInset(Row, ArtClose.ActualWidth);
                if (inset < 0) throw new InvalidOperationException("Caption edge changed");
                // The original glyph may supply the style-bound desired size.
                // Keep its hit box even when the dot is smaller than the glyph.
                var face = WpfLight.Template(WpfLight.Red);
                face.VisualTree.SetValue(FrameworkElement.MinWidthProperty, ArtClose.ActualWidth);
                face.VisualTree.SetValue(FrameworkElement.MinHeightProperty, ArtClose.ActualHeight);
                applied = new object[] { Mirrored ? 5 : 0,
                    Mirrored ? null : (object)HorizontalAlignment.Left, CloseMargin(inset), face };
                for (int i = 0; i < moved.Length; ++i)
                    if (applied[i] != null) ArtClose.SetCurrentValue(moved[i], applied[i]);
            }

            public void AlignClose()
            {
                if (applied == null || !Owns(2) || !Row.IsArrangeValid || !Row.IsVisible) return;
                if (window.WindowState == WindowState.Minimized || artInset < 0 ||
                    Math.Abs((Mirrored ? ArtClose.Margin.Right : ArtClose.Margin.Left) - artInset) < .01) return;
                applied[2] = CloseMargin(artInset);
                ArtClose.SetCurrentValue(FrameworkElement.MarginProperty, applied[2]);
            }

            public void ReturnClose()
            {
                if (applied == null) return;
                for (int i = moved.Length - 1; i >= 0; --i)
                    if (Owns(i)) ArtClose.InvalidateProperty(moved[i]);
                applied = null;
            }


            static ClickTitle TemplateTitle(Window owner, ClickTitle previous)
            {
                var template = owner.Template;
                if (template == null || VisualTreeHelper.GetChildrenCount(owner) == 0) return null;
                var close = template.FindName("PART_CloseButton", owner) as Button;
                if (close == null) return Artwork(owner, previous);
                if (close.TemplatedParent != owner || close.GetType().Name != "GlyphButton") return null;
                var row = VisualTreeHelper.GetParent(close) as Grid;
                if (row == null || row.ColumnDefinitions.Count != 3 || row.Children.Count != 2 ||
                    row.Children[1] != close || !(row.Children[0] is Border)) return null;
                var page = VisualTreeHelper.GetParent(row) as Grid;
                var border = page == null ? null : VisualTreeHelper.GetParent(page) as Border;
                if (border == null || border.TemplatedParent != owner || !(VisualTreeHelper.GetParent(border)
                    is System.Windows.Documents.AdornerDecorator)) return null;
                if (previous != null && previous.template == template && previous.templateFrame == border &&
                    previous.root == page && previous.Row == row && previous.drag == row.Children[0] &&
                    previous.Buttons[0] == close && previous.slots[0] == row.ColumnDefinitions[0] &&
                    previous.slots[1] == row.ColumnDefinitions[1] && previous.slots[2] == row.ColumnDefinitions[2])
                    return previous;
                return new ClickTitle(owner, border, page, row, close);
            }

            ClickTitle(Window owner, Border border, Grid page, Grid row, Button close)
            {
                window = owner;
                template = owner.Template;
                templateFrame = border;
                root = page;
                Row = row;
                drag = (Border)row.Children[0];
                slots = new ColumnDefinition[3];
                row.ColumnDefinitions.CopyTo(slots, 0);
                Buttons = new ButtonBase[] { close };
            }

            ClickTitle(Window owner, Grid page)
            {
                window = owner;
                root = Row = page;
                chrome = WindowChrome.GetWindowChrome(owner);
                slots = Array.Empty<ColumnDefinition>();
                Buttons = new ButtonBase[] { (Button)page.Children[3] };
                Search = new SearchTitle(owner, page);
            }

            // Some WindowChrome views use typed Click buttons rather than
            // ICommand. The enum is the role contract. Never infer a role
            // from the position of an arbitrary action or its localized text.
            readonly StackPanel pair, identity;
            public Panel ButtonPanel { get { return pair ?? Row; } }
            readonly DependencyProperty buttonType;
            readonly object minimizeRole, closeRole;

            public static bool PairCandidate(Window owner)
            {
                var page = owner.Content as Grid;
                if (page == null || page.Children.Count < 2 || page.RowDefinitions.Count < 2) return false;
                var grid = page.Children[0] as Grid;
                return grid != null && grid.Children.Count == 2 && grid.ColumnDefinitions.Count == 2 &&
                    grid.Children[0] is StackPanel && grid.Children[1] is StackPanel &&
                    string.Equals(grid.Name, "TitleBar", StringComparison.OrdinalIgnoreCase);
            }

            ClickTitle(Window owner, Grid page, Grid grid, StackPanel actions, DependencyProperty role)
            {
                window = owner;
                chrome = WindowChrome.GetWindowChrome(owner);
                root = page;
                Row = grid;
                slots = new[] { grid.ColumnDefinitions[0], grid.ColumnDefinitions[1] };
                identity = (StackPanel)grid.Children[0];
                pair = actions;
                buttonType = role;
                minimizeRole = Enum.Parse(role.PropertyType, "Minimize");
                closeRole = Enum.Parse(role.PropertyType, "Close");
                Buttons = new ButtonBase[] { (Button)pair.Children[1], (Button)pair.Children[0] };
            }

            static ClickTitle InspectPair(Window owner, ClickTitle old)
            {
                var page = (Grid)owner.Content;
                var grid = (Grid)page.Children[0];
                var actions = (StackPanel)grid.Children[1];
                if (actions.Children.Count != 2 || !(actions.Children[0] is Button) ||
                    !(actions.Children[1] is Button)) return null;
                var type = actions.Children[0].GetType();
                if (type != actions.Children[1].GetType() || type.Name != "TitleBarButton") return null;
                if (old != null && old.pair == actions && old.identity == grid.Children[0] &&
                    old.root == page && old.Row == grid && old.chrome == WindowChrome.GetWindowChrome(owner) &&
                    old.Buttons[0] == actions.Children[1] && old.Buttons[1] == actions.Children[0] &&
                    old.slots[0] == grid.ColumnDefinitions[0] && old.slots[1] == grid.ColumnDefinitions[1]) return old;
                var descriptor = System.ComponentModel.DependencyPropertyDescriptor.FromName("ButtonType", type, type);
                if (descriptor == null || !descriptor.PropertyType.IsEnum ||
                    !Enum.IsDefined(descriptor.PropertyType, "Minimize") ||
                    !Enum.IsDefined(descriptor.PropertyType, "Close")) return null;
                return new ClickTitle(owner, page, grid, actions, descriptor.DependencyProperty);
            }

            bool PairCurrent(Border strip, int first, int child)
            {
                var page = (Grid)root;
                var grid = (Grid)Row;
                if (window.Content != page || page.Children.Count < 2 || page.Children[0] != grid ||
                    page.RowDefinitions.Count < 2 || !page.RowDefinitions[0].Height.IsAuto ||
                    window.WindowStyle != WindowStyle.SingleBorderWindow ||
                    chrome == null || chrome != WindowChrome.GetWindowChrome(window) || chrome.CaptionHeight <= 0 ||
                    !string.Equals(grid.Name, "TitleBar", StringComparison.OrdinalIgnoreCase) ||
                    !TitleSlot(window, grid) || grid.HorizontalAlignment != HorizontalAlignment.Stretch ||
                    grid.Visibility != Visibility.Visible || !grid.IsHitTestVisible || Grid.GetRowSpan(grid) != 1 ||
                    grid.RowDefinitions.Count != 0 || grid.ColumnDefinitions.Count != 2 + child ||
                    grid.ColumnDefinitions[first] != slots[0] || grid.ColumnDefinitions[first+1] != slots[1] ||
                    !CanFill(slots[0]) || !slots[1].Width.IsAuto ||
                    grid.Children.Count != 2 + child || grid.Children[child] != identity || grid.Children[child+1] != pair ||
                    (strip != null && (grid.Children[0] != strip || strip.Visibility != Visibility.Visible)) ||
                    identity.Orientation != Orientation.Horizontal || identity.Children.Count != 2 ||
                    !(identity.Children[0] is Image) || !(identity.Children[1] is TextBlock) ||
                    Grid.GetColumn(identity) != first || Grid.GetColumnSpan(identity) != 1 ||
                    pair.Orientation != Orientation.Horizontal || Grid.GetColumn(pair) != first+1 ||
                    Grid.GetColumnSpan(pair) != 1 || pair.Visibility != Visibility.Visible || !pair.IsHitTestVisible ||
                    pair.Children.Count != 2) return false;
                for (int i = 0; i < 2; i++)
                {
                    var b = (Button)Buttons[i];
                    var role = i == 0 ? closeRole : minimizeRole;
                    if (pair.Children[1-i] != b || !Equals(b.GetValue(buttonType), role) ||
                        b.Command != null || b.CommandTarget != null ||
                        (b.CommandParameter != null && !Equals(b.CommandParameter, role)) ||
                        b.IsDefault || b.IsCancel || b.ClickMode != ClickMode.Release ||
                        !WindowChrome.GetIsHitTestVisibleInChrome(b) || !ButtonReady(b, strip != null)) return false;
                }
                return true;
            }

            public static ClickTitle Inspect(Window window, ClickTitle previous)
            {
                if (PairCandidate(window)) return InspectPair(window, previous);
                if (SearchTitle.Candidate(window))
                {
                    var grid = (Grid)window.Content;
                    if (previous != null && previous.Search != null && previous.Search.SameParts(grid, 0) &&
                        previous.chrome == WindowChrome.GetWindowChrome(window)) return previous;
                    return new ClickTitle(window, grid);
                }
                if (CustomFrame(window))
                {
                    var header = TemplateTitle(window, previous);
                    if (header != null) return header;
                }
                if (window.Content is Border) return InspectBorder(window, previous);
                var page = window.Content as Panel;
                if (page == null || page.Children.Count < 2) return null;
                var row = page.Children[0] as Grid;
                bool dialogBar = IsDialogBar(row);
                if (dialogBar ? !(page is DockPanel || page is StackPanel) :
                    !(page is Grid || page is DockPanel)) return null;
                // A skin may change just the name or resource, without a layout
                // notification. Retain the path while those roles are paused.
                if (row == null || (!Candidate(row) && (previous == null || previous.Row != row))) return null;
                var frame = WindowChrome.GetWindowChrome(window);
                int count = row.ColumnDefinitions.Count;
                int close = page is Grid ? count - 2 : 1;
                if ((!(page is Grid) ? count != 2 : count != 3 && count != 5) ||
                    row.Children.Count != close + 1 || !(row.Children[0] is TextBlock) || !(row.Children[close] is Button) ||
                    (count == 5 && (!(row.Children[1] is Button) || !(row.Children[2] is ToggleButton)))) return null;
                if (previous != null && previous.frame == null && previous.root == page && previous.Row == row && previous.chrome == frame &&
                    previous.slots.Length == count && previous.label == row.Children[0] &&
                    previous.Buttons[0] == row.Children[close] &&
                    previous.DockedCancel == (count == 2 && !dialogBar && ((Button)row.Children[close]).IsCancel) &&
                    (count != 5 || (previous.Buttons[1] == row.Children[1] && previous.Buttons[2] == row.Children[2])))
                {
                    int i = 0;
                    while (i < count && previous.slots[i] == row.ColumnDefinitions[i]) ++i;
                    if (i == count) return previous;
                }
                return new ClickTitle(window, page, row, frame);
            }

            public static ClickTitle Read(Window window)
            {
                var candidate = Inspect(window, null);
                return candidate != null && candidate.CanMount() ? candidate : null;
            }

            public bool CanMount() { return Current(null) && (!UsesColumns || TitleColumns.Supports((Grid)Row, null)); }

            public void Watch(Action<DependencyObject, DependencyProperty> watch)
            {
                watch(window, WindowChrome.WindowChromeProperty);
                if (chrome != null && !chrome.IsFrozen) watch(chrome, WindowChrome.CaptionHeightProperty);
                if (ArtClose != null)
                {
                    watch(window, Control.TemplateProperty);
                    watch(state, UIElement.VisibilityProperty);
                    watch(ArtClose, UIElement.VisibilityProperty);
                    watch(ArtClose, ContentControl.ContentProperty);
                    watch(ArtClose, UIElement.IsHitTestVisibleProperty);
                    watch(ArtClose, FrameworkElement.NameProperty);
                }
                else if (template != null)
                {
                    watch(window, Control.TemplateProperty);
                    watch(window, Control.PaddingProperty);
                    watch(Buttons[0], FrameworkElement.NameProperty);
                    watch(drag, UIElement.VisibilityProperty);
                    watch(drag, UIElement.IsHitTestVisibleProperty);
                    watch(drag, Grid.ColumnSpanProperty);
                }
                if (TwoColumns || frame != null) watch(Buttons[0], FrameworkElement.NameProperty);
                if (root is DockPanel) watch(root, DockPanel.LastChildFillProperty);
                if (frame != null)
                {
                    watch(Row, DockPanel.LastChildFillProperty);
                    watch(caption, DockPanel.DockProperty);
                    watch(caption, FrameworkElement.DataContextProperty);
                    watch(window, FrameworkElement.DataContextProperty);
                    watch(Buttons[0], DockPanel.DockProperty);
                    watch(Buttons[0], ContentControl.ContentProperty);
                    watch(Buttons[0], FrameworkElement.HorizontalAlignmentProperty);
                }
                else if (DialogBar)
                {
                    watch(Row, FrameworkElement.DataContextProperty);
                    watch(label, FrameworkElement.DataContextProperty);
                    watch(label, UIElement.IsHitTestVisibleProperty);
                    watch(Buttons[0], ContentControl.ContentProperty);
                    if (root is StackPanel) watch(Row, DockPanel.DockProperty);
                }
                if (pair != null)
                {
                    watch(pair, UIElement.VisibilityProperty);
                    watch(pair, UIElement.IsHitTestVisibleProperty);
                    foreach (var button in Buttons)
                    {
                        watch(button, buttonType);
                        watch(button, WindowChrome.IsHitTestVisibleInChromeProperty);
                    }
                }
                if (Search != null) Search.Watch(watch);
                watch(Row, UIElement.IsHitTestVisibleProperty);
                foreach (var button in Buttons)
                {
                    watch(button, FrameworkElement.StyleProperty);
                    watch(button, ButtonBase.CommandProperty);
                    watch(button, ButtonBase.CommandParameterProperty);
                    watch(button, ButtonBase.CommandTargetProperty);
                    watch(button, ButtonBase.ClickModeProperty);
                    if (button is ToggleButton) watch(button, ToggleButton.IsThreeStateProperty);
                    else
                    {
                        watch(button, Button.IsDefaultProperty);
                        watch(button, Button.IsCancelProperty);
                    }
                }
            }

            bool CaptionBound()
            {
                var expression = BindingOperations.GetBindingExpression(chrome, WindowChrome.CaptionHeightProperty);
                return expression != null && expression.ParentBinding.ElementName == Row.Name &&
                    expression.ParentBinding.Path != null && expression.ParentBinding.Path.Path == "ActualHeight" &&
                    expression.DataItem == Row;
            }

            bool Header()
            {
                if (TwoColumns)
                {
                    var dock = root as DockPanel;
                    if (DockPanel.GetDock(Row) != Dock.Top || (dock != null && !dock.LastChildFill)) return false;
                    if (!DialogBar) return Buttons[0].Name == "dialogCloseButton" && chrome.CaptionHeight > 0;
                    return chrome.CaptionHeight == 0 && Row.DataContext == window && !label.IsHitTestVisible &&
                        DialogTitleBound() && Buttons[0].Name == "closeButton" &&
                        Buttons[0].GetType().Name == "GlyphButton" && Buttons[0].Content is System.Windows.Shapes.Path;
                }
                var grid = (Grid)root;
                return grid.ColumnDefinitions.Count == 0 && grid.RowDefinitions.Count >= 2 &&
                    !grid.RowDefinitions[0].Height.IsStar && Row.Name == "titleBar" && CaptionBound();
            }

            bool DialogTitleBound()
            {
                var binding = label.GetBindingExpression(TextBlock.TextProperty);
                if (binding == null || binding.ParentBinding.Path == null ||
                    binding.ParentBinding.Path.Path != "Title") return false;
                if (binding.DataItem == window) return true;
                // A size-to-content modal can render inside SourceInitialized.
                // Its inherited Window is already known before WPF resolves
                // the plain Title binding. Never infer an explicit source.
                var path = binding.ParentBinding;
                if (binding.Status != BindingStatus.Unattached || label.DataContext != window ||
                    path.Source != null || path.RelativeSource != null || path.ElementName != null)
                    return false;
                var handle = new System.Windows.Interop.WindowInteropHelper(window).Handle;
                return handle != IntPtr.Zero && !IsWindowVisible(handle);
            }

            static bool BindsTitle(DependencyObject source, DependencyProperty property, object context)
            {
                var binding = BindingOperations.GetBindingExpression(source, property);
                return context != null && binding != null && binding.DataItem == context &&
                    binding.ParentBinding.Path != null && binding.ParentBinding.Path.Path == "Title";
            }

            public Dock Edge { get { return Row.FlowDirection == FlowDirection.LeftToRight ? Dock.Left : Dock.Right; } }

            bool DockLayout(Border strip, int child)
            {
                var page = (Grid)root;
                var close = Buttons[0];
                return window.Content == frame && frame.Child == page && chrome.CaptionHeight == 0 &&
                    page.Children.Count == 3 && page.RowDefinitions.Count == 3 && page.RowDefinitions[0].Height.IsAuto &&
                    page.ColumnDefinitions.Count == 0 && page.Children[1] is ContentControl && page.Children[2] is ContentControl &&
                    Grid.GetRow(page.Children[1]) == 1 && Grid.GetRow(page.Children[2]) == 2 &&
                    ((DockPanel)Row).LastChildFill && Row.Children[child] == caption &&
                    DockPanel.GetDock(caption) == Dock.Left && DockPanel.GetDock(close) == Dock.Right &&
                    close.Name == "CloseButton" && close.HorizontalAlignment == HorizontalAlignment.Right &&
                    close.Content is System.Windows.Shapes.Path && (strip == null || DockPanel.GetDock(strip) == Edge) &&
                    BindsTitle(window, AutomationProperties.NameProperty, window.DataContext) &&
                    BindsTitle(caption, ContentControl.ContentProperty, window.DataContext);
            }

            bool TemplateLayout(Grid grid, int child, int first)
            {
                var page = (Grid)root;
                var close = Buttons[0];
                return window.Template == template && window.WindowStyle == WindowStyle.None &&
                    templateFrame.Child == page && page.TemplatedParent == window && grid.TemplatedParent == window &&
                    page.Children.Count == 2 && page.Children[1] is Grid && Grid.GetRow(page.Children[1]) == 1 &&
                    page.RowDefinitions.Count == 2 && page.RowDefinitions[0].Height.IsAuto &&
                    grid.RowDefinitions.Count == 1 && grid.RowDefinitions[0].Height.IsAbsolute &&
                    grid.RowDefinitions[0].Height.Value >= LightDiameter && Row.Children[child] == drag &&
                    drag.TemplatedParent == window && drag.GetType().Name == "CaptionBorder" &&
                    drag.Visibility == Visibility.Visible && drag.IsHitTestVisible &&
                    Grid.GetColumn(drag) == first && Grid.GetColumnSpan(drag) == 2 &&
                    close.Name == "PART_CloseButton" && close.TemplatedParent == window &&
                    template.FindName("PART_CloseButton", window) == close;
            }

            bool GridLayout(bool attached, int child, int first, int text)
            {
                var grid = (Grid)Row;
                if (grid.ColumnDefinitions.Count != slots.Length + child) return false;
                if (template != null)
                {
                    if (!TemplateLayout(grid, child, first)) return false;
                }
                else if (window.Content != root || grid.RowDefinitions.Count != 0 || !Header() || label == null ||
                    Row.Children[child] != label || Grid.GetColumn(label) != first + text ||
                    Grid.GetColumnSpan(label) > Buttons.Length + 1 ||
                    ((TwoColumns || Buttons.Length == 3) && Grid.GetColumnSpan(label) != 1)) return false;
                for (int i = 0; i < slots.Length; ++i)
                {
                    var column = slots[i];
                    if (grid.ColumnDefinitions[first + i] != column || column.MinWidth != 0 ||
                        !double.IsPositiveInfinity(column.MaxWidth) || column.SharedSizeGroup != null) return false;
                    if (i == text) { if (!CanFill(column)) return false; continue; }
                    if (TwoColumns) { if (!column.Width.IsAuto) return false; continue; }
                    if (attached && i >= 2)
                    {
                        if (!column.Width.IsAuto ||
                            !DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty).IsCurrent)
                            return false;
                    }
                    else if (!column.Width.IsAbsolute || column.Width.Value <= 0 ||
                        DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty).IsExpression ||
                        DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty).IsAnimated)
                        return false;
                }
                return true;
            }

            public bool Current(Border strip, FlowDirection? mountedDirection = null)
            {
                bool attached = strip != null;
                if (ArtClose != null) return ArtCurrent(attached);
                if (Search != null)
                    return chrome != null && WindowChrome.GetWindowChrome(window) == chrome && chrome.CaptionHeight == 0 &&
                        Search.Current(strip) && ButtonReady(Buttons[0], attached);
                int first = attached && (mountedDirection ?? Row.FlowDirection) == FlowDirection.LeftToRight ? 1 : 0;
                int child = attached ? 1 : 0;
                if (pair != null) return PairCurrent(strip, first, child);
                int text = TwoColumns ? 0 : 1;
                if ((window.WindowStyle != WindowStyle.None && !(UsesNativeCaption && window.WindowStyle == WindowStyle.SingleBorderWindow &&
                        (!DockedCancel || window.ResizeMode == ResizeMode.NoResize))) ||
                    root.Children.Count < 2 || root.Children[0] != Row || Row.HorizontalAlignment != HorizontalAlignment.Stretch ||
                    Grid.GetRowSpan(Row) != 1 || !TitleSlot(window, Row, templateFrame ?? frame) || Row.Visibility != Visibility.Visible || !Row.IsHitTestVisible ||
                    (template == null && chrome == null) || WindowChrome.GetWindowChrome(window) != chrome ||
                    Row.Children.Count != Buttons.Length + 1 + child ||
                    (attached && (Row.Children[0] != strip || strip.Visibility != Visibility.Visible || strip.Parent != Row)) ||
                    !(frame == null ? GridLayout(attached, child, first, text) : DockLayout(strip, child))) return false;
                for (int i = 0; i < Buttons.Length; ++i)
                {
                    var b = Buttons[i];
                    int index = i == 0 ? Buttons.Length : i;
                    if (b == null || Row.Children[index + child] != b ||
                        (!DialogBar && template == null && b.GetType() != (i == 2 ? typeof(ToggleButton) : typeof(Button))) ||
                        (frame == null && (Grid.GetColumn(b) != first + index + text || Grid.GetColumnSpan(b) != 1)) ||
                        b.Command != null || b.CommandTarget != null || b.CommandParameter != null ||
                        b.ClickMode != ClickMode.Release ||
                        (!DialogBar && template == null && (!WindowChrome.GetIsHitTestVisibleInChrome(b) || b.Style == null ||
                            b.TryFindResource(TwoColumns ? "TitleBarCloseButtonStyle" : Keys[i]) != b.Style)) ||
                        (i == 2 && ((ToggleButton)b).IsThreeState) ||
                        (i != 2 && (((Button)b).IsDefault || ((Button)b).IsCancel != DockedCancel))) return false;
                    if (!ButtonReady(b, attached)) return false;
                }
                return true;
            }

            bool ButtonReady(ButtonBase b, bool attached)
            {
                if (attached) return b.Visibility == Suppressed && !b.IsEnabled && !b.IsHitTestVisible;
                if (b.Visibility != Visibility.Visible || !b.IsHitTestVisible) return false;
                foreach (var property in CaptionPropertySuppression.Properties)
                    if (DependencyPropertyHelper.GetValueSource(b, property).IsExpression &&
                        BindingOperations.GetBindingBase(b, property) == null) return false;
                return true;
            }

            // Collapsed controls must not leave their fixed-width cells in
            // the title. Invalidate only our temporary values on handback.
            public void Compact(bool active)
            {
                for (int i = 2; i < slots.Length; ++i)
                {
                    var column = slots[i];
                    if (active) column.SetCurrentValue(ColumnDefinition.WidthProperty, GridLength.Auto);
                    else if (column.Width.IsAuto &&
                        DependencyPropertyHelper.GetValueSource(column, ColumnDefinition.WidthProperty).IsCurrent)
                        column.InvalidateProperty(ColumnDefinition.WidthProperty);
                }
            }
        }
    }
}

namespace Macdows.WpfInline
{
    public static partial class Entry
    {
        // A transparent resize frame with two interchangeable navigation
        // layers and Border-based icons. Neither icon is a ButtonBase.
        sealed class IconTitle
        {
            readonly Window owner;
            readonly Grid page, main, inner;
            readonly FrameworkElement art;
            readonly Border[] sources;
            readonly System.Reflection.FieldInfo click;
            readonly System.Collections.Generic.List<CaptionPropertySuppression> saved =
                new System.Collections.Generic.List<CaptionPropertySuppression>();
            public readonly Grid Row;
            readonly ColumnDefinition strip = new ColumnDefinition { Width = GridLength.Auto };
            readonly ColumnDefinition body = new ColumnDefinition();
            Border holder;
            CaptionLight[] lamps;
            int leading;

            IconTitle(Window window, Grid parent, Grid row, Border close, Border minimize,
                      System.Reflection.FieldInfo field)
            {
                owner = window;
                page = parent;
                Row = row;
                art = (FrameworkElement)row.Children[0];
                main = (Grid)row.Children[3];
                inner = (Grid)row.Children[4];
                sources = new[] { close, minimize };
                click = field;
            }

            static bool FullRow(Grid row)
            {
                return row.HorizontalAlignment == HorizontalAlignment.Stretch && double.IsNaN(row.Width) &&
                    double.IsPositiveInfinity(row.MaxWidth) && row.Margin.Left == 0 && row.Margin.Right == 0 &&
                    row.LayoutTransform.Value.IsIdentity && row.RenderTransform.Value.IsIdentity;
            }

            // The host can switch navigation layers without rebuilding the
            // title or its CLR callbacks. A held action belongs to the old page.
            void NavigationChanged(object sender, DependencyPropertyChangedEventArgs e)
            {
                foreach (var lamp in lamps) lamp.CancelPress();
            }

            static bool Layer(Grid layer, Grid row)
            {
                if (layer == null || layer.HorizontalAlignment != HorizontalAlignment.Left ||
                    layer.ReadLocalValue(Grid.ColumnProperty) != DependencyProperty.UnsetValue ||
                    Grid.GetColumnSpan(layer) != 1) return false;
                var width = BindingOperations.GetBinding(layer, FrameworkElement.WidthProperty);
                return width != null && width.Mode == BindingMode.OneWay && width.Path != null &&
                    width.Path.Path == "ActualWidth" && width.ElementName == row.Name;
            }

            static bool Frame(Window w)
            {
                return w.AllowsTransparency && w.WindowStyle == WindowStyle.None &&
                    WindowChrome.GetWindowChrome(w) == null;
            }

            static bool WindowPair(Border close, Border min)
            {
                return (close.Name == "BtnTitleClose" && min.Name == "BtnTitleMin") ||
                    (close.Name == "PART_CloseButton" && min.Name == "PART_MinimizeButton");
            }

            static System.Reflection.FieldInfo ClickField(Type type, System.Reflection.EventInfo evt)
            {
                const System.Reflection.BindingFlags instance = System.Reflection.BindingFlags.Instance |
                    System.Reflection.BindingFlags.NonPublic;
                var field = type.GetField("ClickEvent", instance);
                if (field != null) return field;

                // Older controls can rename the backing field. Only infer a
                // unique pair declared here, never a second action with the
                // same delegate type (for example a right-click command).
                if (evt.DeclaringType != type || evt.GetAddMethod() == null ||
                    evt.GetRemoveMethod() == null || evt.GetAddMethod().IsStatic) return null;
                const System.Reflection.BindingFlags declared = instance | System.Reflection.BindingFlags.DeclaredOnly;
                foreach (var other in type.GetEvents(declared | System.Reflection.BindingFlags.Public))
                    if (other.Name != evt.Name && other.EventHandlerType == evt.EventHandlerType) return null;
                foreach (var candidate in type.GetFields(declared))
                {
                    if (candidate.FieldType != evt.EventHandlerType) continue;
                    if (field != null) return null;
                    field = candidate;
                }
                return field;
            }

            public static IconTitle Read(Window w)
            {
                if (!Frame(w)) return null;
                var root = w.Content as Grid;
                if (root == null) return null;
                IconTitle found = null;
                foreach (UIElement element in root.Children)
                {
                    var border = element as Border;
                    var parent = border == null ? null : border.Child as Grid;
                    if (parent == null || parent.RowDefinitions.Count != 2 ||
                        !parent.RowDefinitions[0].Height.IsAuto || parent.ColumnDefinitions.Count != 0) continue;
                    foreach (UIElement child in parent.Children)
                    {
                        var row = child as Grid;
                        if (row == null || String.IsNullOrEmpty(row.Name) || Grid.GetRow(row) != 0 ||
                            Grid.GetRowSpan(row) != 1 || row.Children.Count != 5 ||
                            !FullRow(row) ||
                            row.ColumnDefinitions.Count != 0 || row.RowDefinitions.Count != 0) continue;
                        var image = row.Children[0] as FrameworkElement;
                        var close = row.Children[1] as Border;
                        var min = row.Children[2] as Border;
                        var top = row.Children[3] as Grid;
                        var sub = row.Children[4] as Grid;
                        if (found != null || image == null || image.IsHitTestVisible ||
                            image.ReadLocalValue(Grid.ColumnSpanProperty) != DependencyProperty.UnsetValue ||
                            close == null || min == null || close.GetType() != min.GetType() ||
                            !WindowPair(close, min) || !close.IsHitTestVisible || !min.IsHitTestVisible ||
                            close.HorizontalAlignment != HorizontalAlignment.Right || min.HorizontalAlignment != HorizontalAlignment.Right ||
                            !Layer(top, row) || !Layer(sub, row) || top.ColumnDefinitions.Count != 3 ||
                            !top.ColumnDefinitions[1].Width.IsAuto || sub.Children.Count != 2 ||
                            sub.Children[0].GetType() != close.GetType() || !(sub.Children[1] is TextBlock)) return null;

                        // Require the real CLR click event and its window-owned
                        // subscription. Never infer a command from icon order.
                        var type = close.GetType();
                        var evt = type.GetEvent("Click");
                        if (evt == null) return null;
                        var field = ClickField(type, evt);
                        if (field == null || field.FieldType != evt.EventHandlerType) return null;
                        var invoke = field.FieldType.GetMethod("Invoke");
                        var args = invoke.GetParameters();
                        if (invoke.ReturnType != typeof(void) || args.Length != 2 ||
                            args[0].ParameterType != typeof(object) || args[1].ParameterType != typeof(EventArgs)) return null;
                        found = new IconTitle(w, parent, row, close, min, field);
                        if (found.Route(0) == null) return null;
                    }
                }
                return found;
            }

            public void Mount(Border lights, CaptionLight[] buttons)
            {
                holder = lights;
                lamps = buttons;
                leading = Row.FlowDirection == FlowDirection.LeftToRight ? 0 : 1;
                Row.ColumnDefinitions.Add(body);
                Row.ColumnDefinitions.Insert(leading, strip);
                art.SetCurrentValue(Grid.ColumnSpanProperty, 2);
                foreach (var layer in new[] { main, inner })
                {
                    layer.IsVisibleChanged += NavigationChanged;
                    layer.SetCurrentValue(Grid.ColumnProperty, 1 - leading);
                    // Replace ActualWidth-of-the-entire-title with normal
                    // stretch in the remaining star column. No pixel offsets.
                    saved.Add(new CaptionPropertySuppression(layer, FrameworkElement.WidthProperty));
                    saved.Add(new CaptionPropertySuppression(layer, FrameworkElement.HorizontalAlignmentProperty));
                }
                Grid.SetColumn(holder, leading);
                lamps[2].IsEnabled = false;
                lamps[2].Visibility = Visibility.Collapsed;
                Row.Children.Add(holder);
                for (int i = 0; i < 2; ++i)
                {
                    lamps[i].Icons = this;
                    foreach (var dp in CaptionPropertySuppression.Properties)
                        saved.Add(new CaptionPropertySuppression(sources[i], dp, true, trackVisibility: true));
                    lamps[i].SetBinding(UIElement.VisibilityProperty, VisibleCommands.Bind(CaptionPropertySuppression.RequestedVisibilityProperty, sources[i]));
                    lamps[i].SetBinding(UIElement.IsEnabledProperty, new Binding {
                        Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty),
                        Source = sources[i], Mode = BindingMode.OneWay
                    });
                }
                holder.SetBinding(UIElement.VisibilityProperty, VisibleCommands.Bind(CaptionPropertySuppression.RequestedVisibilityProperty, sources));
                Row.SizeChanged += IconWidthChanged;
                lamps[0].IsVisibleChanged += IconVisibilityChanged;
                lamps[1].IsVisibleChanged += IconVisibilityChanged;
                UpdateIconSlot();
            }

            void IconWidthChanged(object sender, SizeChangedEventArgs e)
            {
                if (e.WidthChanged && DialogRoom(Row, holder, e.PreviousSize.Width) != DialogRoom(Row, holder, e.NewSize.Width))
                    UpdateIconSlot();
            }

            void IconVisibilityChanged(object sender, DependencyPropertyChangedEventArgs e) { UpdateIconSlot(); }

            void UpdateIconSlot()
            {
                // Explicitly withdrawn actions leave the leading space free.
                lamps[2].Visibility = lamps[0].IsVisible && lamps[1].IsVisible && DialogRoom(Row, holder, Row.ActualWidth)
                    ? Visibility.Visible : Visibility.Collapsed;
            }

            public int OriginalCount(bool visible)
            {
                int count = 0;
                foreach (var icon in sources)
                    if (visible ? icon.IsVisible : icon.IsEnabled || icon.IsHitTestVisible) ++count;
                return count;
            }

            public bool Mirror()
            {
                if (!Current(true)) return false;
                foreach (var lamp in lamps) lamp.CancelPress();
                Row.ColumnDefinitions.Remove(strip);
                leading = 1 - leading;
                Row.ColumnDefinitions.Insert(leading, strip);
                main.SetCurrentValue(Grid.ColumnProperty, 1 - leading);
                inner.SetCurrentValue(Grid.ColumnProperty, 1 - leading);
                Grid.SetColumn(holder, leading);
                return true;
            }

            public bool Current(bool ignoreDirection = false)
            {
                return holder != null && Frame(owner) && WindowPair(sources[0], sources[1]) &&
                    page.RowDefinitions.Count == 2 && page.RowDefinitions[0].Height.IsAuto &&
                    page.ColumnDefinitions.Count == 0 && FullRow(Row) &&
                    !art.IsHitTestVisible && Grid.GetColumnSpan(art) == 2 && Row.Parent == page && owner.IsAncestorOf(page) &&
                    Grid.GetRow(Row) == 0 && Grid.GetRowSpan(Row) == 1 && Row.RowDefinitions.Count == 0 &&
                    Row.Children.Count == 6 && Row.Children[0] == art && Row.Children[1] == sources[0] &&
                    Row.Children[2] == sources[1] && Row.Children[3] == main && Row.Children[4] == inner &&
                    Row.Children[5] == holder && Row.ColumnDefinitions.Count == 2 &&
                    Row.ColumnDefinitions[leading] == strip && Row.ColumnDefinitions[1-leading] == body &&
                    strip.Width.IsAuto && body.Width.IsStar && Grid.GetColumn(holder) == leading &&
                    Grid.GetColumn(main) == 1-leading && Grid.GetColumn(inner) == 1-leading &&
                    (ignoreDirection || (Row.FlowDirection == FlowDirection.LeftToRight) == (leading == 0));
            }

            // CLR subscriptions can change without a layout event. Recheck
            // both roles only at discovery and input, never on a timer.
            public Delegate Route(int role)
            {
                if (role < 0 || role >= sources.Length) return null;
                var action = click.GetValue(sources[role]) as Delegate;
                var other = click.GetValue(sources[1 - role]) as Delegate;
                if (action == null || other == null || action.Target != owner || other.Target != owner ||
                    action.GetInvocationList().Length != 1 || other.GetInvocationList().Length != 1 ||
                    action.Equals(other)) return null;
                return action;
            }

            public void Invoke(int role, bool release, Delegate pressed)
            {
                if (!Current() || !owner.IsEnabled || !holder.IsVisible || role < 0 || role >= 2) return;
                var source = sources[role];
                // A direct write of Collapsed can replace our current value
                // without a change notification. Retire that lamp before dispatch.
                var requested = CaptionPropertySuppression.RequestedVisibilityProperty;
                if (Equals(source.ReadLocalValue(UIElement.VisibilityProperty), Visibility.Collapsed) &&
                    !DependencyPropertyHelper.GetValueSource(source, UIElement.VisibilityProperty).IsCurrent)
                {
                    source.SetValue(requested, Visibility.Collapsed);
                    return;
                }
                if (!lamps[role].IsVisible || (Visibility)source.GetValue(requested) != Visibility.Visible ||
                    source.Visibility != Visibility.Collapsed || source.IsEnabled || source.IsHitTestVisible ||
                    !RequestedByHost(source)) return;
                var route = Route(role);
                if (route == null || (release && !ReferenceEquals(route, pressed))) return;
                // The CLR event declares EventArgs, but the icon forwards
                // MouseUp. Relaxed delegate stubs can cast back to RoutedEventArgs.
                // Call only the original delegate, without routing a second click.
                var up = new System.Windows.Input.MouseButtonEventArgs(
                    System.Windows.Input.Mouse.PrimaryDevice, Environment.TickCount,
                    System.Windows.Input.MouseButton.Left) {
                        RoutedEvent = UIElement.MouseLeftButtonUpEvent, Source = source
                    };
                route.DynamicInvoke(source, up);
            }

            public void Remove()
            {
                Row.SizeChanged -= IconWidthChanged;
                lamps[0].IsVisibleChanged -= IconVisibilityChanged;
                lamps[1].IsVisibleChanged -= IconVisibilityChanged;
                main.IsVisibleChanged -= NavigationChanged;
                inner.IsVisibleChanged -= NavigationChanged;
                BindingOperations.ClearBinding(holder, UIElement.VisibilityProperty);
                foreach (var lamp in lamps)
                {
                    lamp.Icons = null;
                    BindingOperations.ClearBinding(lamp, UIElement.VisibilityProperty);
                    BindingOperations.ClearBinding(lamp, UIElement.IsEnabledProperty);
                }
                if (holder.Parent == Row) Row.Children.Remove(holder);
                holder = null;
                for (int i = saved.Count - 1; i >= 0; --i) saved[i].Restore();
                foreach (var layer in new[] { main, inner })
                    if (DependencyPropertyHelper.GetValueSource(layer, Grid.ColumnProperty).IsCurrent)
                        layer.ClearValue(Grid.ColumnProperty);
                if (DependencyPropertyHelper.GetValueSource(art, Grid.ColumnSpanProperty).IsCurrent)
                    art.ClearValue(Grid.ColumnSpanProperty);
                if (Row.ColumnDefinitions.Contains(strip)) Row.ColumnDefinitions.Remove(strip);
                if (Row.ColumnDefinitions.Contains(body)) Row.ColumnDefinitions.Remove(body);
            }
        }
    }
}
