using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Shell;

namespace Macdows.WpfInline
{
    public static partial class Entry
    {
        // A WindowChrome header may consist solely of the window commands,
        // or place the same UserControl after a system menu and a title.
        // Only follow the first Auto row. Never descend into document tabs.
        sealed class GroupTitle
        {
            Window window;
            Border frame;
            ContentControl presenter;
            Grid root, wrapper;
            UserControl host;
            StackPanel panel;
            WrapPanel leading, trailing;
            public bool Dialog { get { return frame == null && leading == null; } }
            public bool Paired { get { return leading != null; } }
            readonly Border[] wrappers = new Border[2];
            WindowChrome chrome, replacement;
            public bool Native { get { return Paired && Buttons.Length == 0; } }

            // A navigation-only header leaves the window commands to DWM.
            // Override only this window, never the shared theme resource.
            public void MountChrome()
            {
                if (!Native) return;
                replacement = (WindowChrome)chrome.CloneCurrentValue();
                replacement.UseAeroCaptionButtons = false;
                replacement.GlassFrameThickness = new Thickness();
                window.SetCurrentValue(WindowChrome.WindowChromeProperty, replacement);
            }

            public void RestoreChrome()
            {
                if (replacement != null && WindowChrome.GetWindowChrome(window) == replacement &&
                    DependencyPropertyHelper.GetValueSource(window, WindowChrome.WindowChromeProperty).IsCurrent)
                    window.InvalidateProperty(WindowChrome.WindowChromeProperty);
                replacement = null;
            }
            TextBlock caption;
            public Grid Row;
            public ButtonBase Menu;
            public ButtonBase[] Buttons;

            public bool Available(ButtonBase button)
            {
                var parent = button.Parent as FrameworkElement;
                return (Dialog || Paired || panel.IsEnabled) && parent != null && parent.IsEnabled && parent.Visibility == Visibility.Visible;
            }
            public void Watch(Action<DependencyObject, DependencyProperty> watch)
            {
                if (chrome != null && !chrome.IsFrozen)
                {
                    watch(chrome, WindowChrome.UseAeroCaptionButtonsProperty);
                    watch(chrome, WindowChrome.CaptionHeightProperty);
                }
                watch(host, ContentControl.ContentProperty);
                watch(host, UIElement.VisibilityProperty);
                if (Dialog) return;
                if (Paired)
                {
                    watch(presenter, ContentControl.ContentProperty);
                    watch(trailing, UIElement.IsEnabledProperty);
                    watch(trailing, UIElement.VisibilityProperty);
                    watch(leading, UIElement.VisibilityProperty);
                    return;
                }
                watch(panel, UIElement.IsEnabledProperty);
                watch(panel, UIElement.VisibilityProperty);
                foreach (var border in wrappers)
                {
                    watch(border, UIElement.IsEnabledProperty);
                    watch(border, UIElement.VisibilityProperty);
                }
            }
            public bool Solo { get { return wrapper == null && frame != null; } }
            public HorizontalAlignment Alignment
            {
                get { return !Solo ? HorizontalAlignment.Stretch :
                    Row.FlowDirection == FlowDirection.RightToLeft ? HorizontalAlignment.Right : HorizontalAlignment.Left; }
            }

            static ButtonBase Wrapped(UIElement item)
            {
                var border = item as Border;
                return border == null ? null : border.Child as ButtonBase;
            }

            // A first-row ContentControl can host two opposite WrapPanels.
            // Keep the navigation and system menu in their original groups.
            static GroupTitle InspectPair(Window window, Grid root, GroupTitle previous)
            {
                if (root.RowDefinitions.Count < 2) return null;
                var chrome = WindowChrome.GetWindowChrome(window);
                if (chrome == null || chrome.CaptionHeight <= 0) return null;
                foreach (UIElement child in root.Children)
                {
                    var presenter = child as ContentControl;
                    if (presenter == null || Grid.GetRow(child) != 0 || child.Visibility != Visibility.Visible) continue;
                    var host = presenter.Content as UserControl;
                    var grid = host == null ? null : host.Content as Grid;
                    if (grid == null) continue;
                    bool native = grid.Children.Count == 2;
                    if (!native && (grid.Children.Count != 3 || !(grid.Children[0] is Border))) continue;
                    var left = grid.Children[native ? 0 : 1] as WrapPanel;
                    var right = grid.Children[native ? 1 : 2] as WrapPanel;
                    if (left == null || right == null || left.Children.Count != 3 || right.Children.Count != (native ? 1 : 4)) continue;
                    var menu = left.Children[1] as Button;
                    if (menu == null || !(left.Children[0] is Border) || !(left.Children[2] is TextBlock) ||
                        !(right.Children[0] is Button) || !native && (!(right.Children[1] is Button) ||
                        !(right.Children[2] is Button) || !(right.Children[3] is Button))) continue;
                    if (previous != null && previous.leading == left && previous.trailing == right &&
                        previous.root == root && previous.presenter == presenter && previous.host == host &&
                        previous.Row == grid && previous.chrome == chrome && previous.Menu == menu &&
                        previous.SamePair()) return previous;
                    return new GroupTitle { window = window, root = root, presenter = presenter, host = host,
                        Row = grid, chrome = chrome, leading = left, trailing = right, Menu = menu,
                        Buttons = native ? Array.Empty<ButtonBase>() : new ButtonBase[] { (Button)right.Children[3], (Button)right.Children[1],
                                                     (Button)right.Children[2] } };
                }
                return null;
            }

            bool SamePair()
            {
                var items = trailing.Children;
                return Native ? items.Count == 1 : items.Count == 4 && items[1] == Buttons[1] && items[2] == Buttons[2] && items[3] == Buttons[0];
            }

            bool PairCurrent(Border strip)
            {
                if (Native && (window.WindowStyle != WindowStyle.SingleBorderWindow || !chrome.UseAeroCaptionButtons ||
                    (strip == null ? DependencyPropertyHelper.GetValueSource(window, WindowChrome.WindowChromeProperty).IsCurrent :
                        replacement == null || replacement.UseAeroCaptionButtons || replacement.CaptionHeight != chrome.CaptionHeight ||
                        replacement.GlassFrameThickness != new Thickness()))) return false;
                if (window.Content != root || root.RowDefinitions.Count < 2 || (replacement ?? chrome) != WindowChrome.GetWindowChrome(window) ||
                    chrome.CaptionHeight <= 0 || root.RowDefinitions[0].Height.Value != chrome.CaptionHeight ||
                    !root.RowDefinitions[0].Height.IsAbsolute || presenter.Parent != root || presenter.Content != host ||
                    Grid.GetRow(presenter) != 0 || Grid.GetRowSpan(presenter) != 1 || Grid.GetColumn(presenter) != 0 ||
                    Grid.GetColumnSpan(presenter) < root.ColumnDefinitions.Count || host.Content != Row ||
                    !Flush(presenter) || !Flush(host) || !Flush(Row) || presenter.Padding != new Thickness() ||
                    host.Padding != new Thickness() || presenter.Visibility != Visibility.Visible ||
                    host.Visibility != Visibility.Visible || Row.Visibility != Visibility.Visible ||
                    Row.RowDefinitions.Count != 0 || Row.ColumnDefinitions.Count != (strip == null ? 0 : 2) ||
                    Row.Children.Count != (Native ? 2 : 3) + (strip == null ? 0 : 1) || leading.Parent != Row || trailing.Parent != Row ||
                    leading.Orientation != Orientation.Horizontal || trailing.Orientation != Orientation.Horizontal ||
                    leading.HorizontalAlignment != HorizontalAlignment.Left || trailing.HorizontalAlignment != HorizontalAlignment.Right ||
                    leading.Visibility != Visibility.Visible || trailing.Visibility != Visibility.Visible ||
                    leading.Children.Count != 3 || leading.Children[1] != Menu || !SamePair() ||
                    !Route(Menu, SystemCommands.ShowSystemMenuCommand) ||
                    !(trailing.Children[0] is Button) || ((Button)trailing.Children[0]).Command != NavigationCommands.GoToPage ||
                    (strip != null && (strip.Parent != Row || strip.Visibility != Visibility.Visible))) return false;
                foreach (UIElement child in root.Children)
                    if (child != presenter && Grid.GetRow(child) == 0 && child.Visibility == Visibility.Visible &&
                        !(child is ContentControl && Grid.GetRowSpan(child) >= root.RowDefinitions.Count &&
                          root.Children.IndexOf(child) < root.Children.IndexOf(presenter))) return false;
                for (int i = 0; i < Buttons.Length; ++i)
                {
                    var b = Buttons[i];
                    if (!Route(b, Commands[i]) && !(i == 2 && Route(b, SystemCommands.RestoreWindowCommand))) return false;
                    if (strip != null && (b.Visibility != Visibility.Collapsed || b.IsEnabled || b.IsHitTestVisible)) return false;
                }
                return strip != null || TitleColumns.Supports(Row, null);
            }

            // The dialog's title and footer can share a parameterized command.
            // Only the right-aligned title button belongs to the window chrome.
            static GroupTitle InspectDialog(Window window, UserControl host, GroupTitle previous)
            {
                var root = host.Content as Grid;
                var chrome = WindowChrome.GetWindowChrome(window);
                if (chrome == null || root == null || root.RowDefinitions.Count < 2) return null;
                foreach (UIElement child in root.Children)
                {
                    var row = child as Grid;
                    if (row == null || Grid.GetRow(row) != 0 || row.Children.Count != 4 ||
                        !(row.Children[0] is Border) || !(row.Children[1] is Button) ||
                        !(row.Children[2] is TextBlock) || !(row.Children[3] is Button)) continue;
                    var close = (Button)row.Children[3];
                    if (previous != null && previous.Dialog && previous.host == host && previous.root == root &&
                        previous.chrome == chrome && previous.Row == row && previous.Buttons[0] == close) return previous;
                    return new GroupTitle { window = window, host = host, root = root, Row = row, chrome = chrome,
                        Buttons = new ButtonBase[] { close } };
                }
                return null;
            }

            bool DialogCurrent(Border strip)
            {
                var close = Buttons[0];
                var binding = BindingOperations.GetBinding(close, ButtonBase.CommandProperty);
                if (window.Content != host || host.Content != root || Row.Parent != root ||
                    chrome != WindowChrome.GetWindowChrome(window) || chrome.CaptionHeight <= 0 ||
                    root.RowDefinitions.Count < 2 || !root.RowDefinitions[0].Height.IsAbsolute ||
                    root.RowDefinitions[0].Height.Value != chrome.CaptionHeight || root.ColumnDefinitions.Count != 0 ||
                    Grid.GetRow(Row) != 0 || Grid.GetRowSpan(Row) != 1 || !Flush(host) || !Flush(root) || !Flush(Row) ||
                    host.Padding != new Thickness() || host.Visibility != Visibility.Visible || Row.Visibility != Visibility.Visible ||
                    Row.RowDefinitions.Count != 0 || Row.ColumnDefinitions.Count != (strip == null ? 3 : 4) ||
                    Row.Children.Count != (strip == null ? 4 : 5) || close.Parent != Row ||
                    close.HorizontalAlignment != HorizontalAlignment.Right || !WindowChrome.GetIsHitTestVisibleInChrome(close) ||
                    binding == null || binding.Path == null || binding.Path.Path != "CloseDialogCommand" ||
                    close.Command == null || close.Command is RoutedCommand || close.CommandTarget != null) return false;
                foreach (UIElement item in root.Children)
                    if (item != Row && Grid.GetRow(item) == 0 && item.Visibility == Visibility.Visible) return false;
                if (strip == null)
                    return Grid.GetColumn(close) == 2 && Grid.GetColumn(Row.Children[1]) == 0 &&
                        Grid.GetColumn(Row.Children[2]) == 1 && close.Visibility == Visibility.Visible &&
                        TitleColumns.Supports(Row, null);
                return strip.Parent == Row && strip.Visibility == Visibility.Visible &&
                    close.Visibility == Visibility.Collapsed && !close.IsEnabled && !close.IsHitTestVisible;
            }

            public static GroupTitle Inspect(Window window, GroupTitle previous = null)
            {
                var dialog = window.Content as UserControl;
                if (dialog != null) return InspectDialog(window, dialog, previous);
                var region = window.Content as Grid;
                if (region != null) return InspectPair(window, region, previous);
                var frame = window.Content as Border;
                if (frame == null) return null;
                var presenter = frame.Child as ContentControl;
                if (presenter != null && presenter.GetType() != typeof(ContentControl)) return null;
                var root = (presenter == null ? frame.Child : presenter.Content) as Grid;
                if (root == null || root.RowDefinitions.Count < 2 || root.Children.Count == 0) return null;
                UIElement first = null;
                for (int i = 0; i < root.Children.Count; ++i)
                {
                    var item = root.Children[i];
                    if (Grid.GetRow(item) != 0) continue;
                    // The document header precedes the notification layers.
                    // Their row spans can still be binding during the probe.
                    first = item;
                    break;
                }
                var wrapper = first as Grid;
                var row = root;
                UserControl host = first as UserControl;
                ButtonBase menu = null;
                TextBlock caption = null;
                if (wrapper != null)
                {
                    row = wrapper.Children.Count == 1 ? wrapper.Children[0] as Grid : null;
                    if (row == null || row.Children.Count != 3 || row.ColumnDefinitions.Count != 3) return null;
                    menu = row.Children[0] as ButtonBase;
                    caption = row.Children[1] as TextBlock;
                    host = row.Children[2] as UserControl;
                    if (menu == null || caption == null) return null;
                }
                var panel = host == null ? null : host.Content as StackPanel;
                if (panel == null || panel.Children.Count != 4) return null;
                var children = panel.Children;
                // While a business command occupies the slot, unrelated layout
                // notifications need no new subscriptions or button arrays.
                var chrome = WindowChrome.GetWindowChrome(window);
                if (previous != null && previous.frame == frame && previous.presenter == presenter &&
                    previous.root == root && previous.wrapper == wrapper && previous.Row == row &&
                    previous.host == host && previous.panel == panel && previous.chrome == chrome &&
                    previous.Menu == menu && previous.caption == caption && previous.SameButtons()) return previous;
                var buttons = new[] { children[3] as ButtonBase, children[0] as ButtonBase,
                    Wrapped(children[1]), Wrapped(children[2]) };
                foreach (var button in buttons) if (!(button is Button)) return null;
                var path = new GroupTitle { window = window, chrome = chrome, frame = frame,
                    presenter = presenter, root = root,
                    wrapper = wrapper, Row = row, Menu = menu, caption = caption, host = host, panel = panel, Buttons = buttons };
                path.wrappers[0] = (Border)children[1];
                path.wrappers[1] = (Border)children[2];
                return path;
            }

            public static GroupTitle Read(Window window)
            {
                var path = Inspect(window);
                return path != null && path.Current(null) ? path : null;
            }

            bool SameButtons()
            {
                var children = panel.Children;
                return children.Count == 4 && children[0] == Buttons[1] && children[3] == Buttons[0] &&
                    children[1] == wrappers[0] && children[2] == wrappers[1] &&
                    wrappers[0].Child == Buttons[2] && wrappers[1].Child == Buttons[3];
            }

            static bool Flush(FrameworkElement item)
            {
                return item.HorizontalAlignment == HorizontalAlignment.Stretch &&
                    item.Margin == new Thickness() && double.IsNaN(item.Width) &&
                    double.IsPositiveInfinity(item.MaxWidth) && item.Clip == null &&
                    (item.RenderTransform == null || item.RenderTransform.Value.IsIdentity) &&
                    (item.LayoutTransform == null || item.LayoutTransform.Value.IsIdentity);
            }

            bool Route(ButtonBase button, ICommand command)
            {
                return button.Command == command && (button.CommandTarget == null || button.CommandTarget == window) &&
                    WindowChrome.GetIsHitTestVisibleInChrome(button);
            }

            // The document's outer Grid can also hold a status label and a
            // bottom-aligned notification list spanning all rows. Neither is
            // in the three-column title. Leave both in their original layers.
            bool HeaderCurrent(FrameworkElement header, Border strip)
            {
                var siblings = root.Children;
                bool found = false, label = false, list = false;
                for (int i = 0; i < siblings.Count; ++i)
                {
                    var item = siblings[i];
                    if (item == strip || Grid.GetRow(item) != 0) continue;
                    if (item == header) { found = true; continue; }
                    if (!found || Solo || Grid.GetColumn(item) != 0) return false;
                    var part = item as FrameworkElement;
                    if (part == null || part.HorizontalAlignment != HorizontalAlignment.Right) return false;
                    if (!label && part is TextBlock && !part.Focusable && Grid.GetRowSpan(part) == 1)
                        label = true;
                    else if (!list && part.GetType() == typeof(ItemsControl) &&
                        part.VerticalAlignment == VerticalAlignment.Bottom &&
                        Grid.GetRowSpan(part) == root.RowDefinitions.Count)
                        list = true;
                    else return false;
                }
                return found;
            }

            public bool Current(Border strip, FlowDirection? mounted = null)
            {
                if (Dialog) return DialogCurrent(strip);
                if (Paired) return PairCurrent(strip);
                var edge = frame.BorderThickness;
                if (edge.Left != edge.Right || edge.Left != edge.Top || edge.Left != edge.Bottom) return false;
                if (chrome != WindowChrome.GetWindowChrome(window)) return false;
                if (chrome == null || chrome.UseAeroCaptionButtons || chrome.CaptionHeight <= 0 ||
                    window.Content != frame || !Flush(frame) || frame.Padding != new Thickness() ||
                    (presenter == null ? frame.Child != root : frame.Child != presenter || presenter.Content != root ||
                        !Flush(presenter) || presenter.Padding != new Thickness()) ||
                    !Flush(root) || root.ColumnDefinitions.Count != 0 || root.RowDefinitions.Count < 2 ||
                    !root.RowDefinitions[0].Height.IsAuto || host.Parent != Row || host.Content != panel ||
                    host.HorizontalAlignment != HorizontalAlignment.Right || host.Visibility != Visibility.Visible ||
                    panel.Visibility != Visibility.Visible || panel.Orientation != Orientation.Horizontal || !SameButtons() ||
                    (strip != null && (strip.Parent != Row || strip.HorizontalAlignment != Alignment ||
                        strip.MinHeight != Buttons[0].Height || Grid.GetRow(strip) != 0))) return false;
                FrameworkElement header = Solo ? (FrameworkElement)host : wrapper;
                if (header.Parent != root || Grid.GetRow(header) != 0 || Grid.GetRowSpan(header) != 1) return false;
                if (!HeaderCurrent(header, strip)) return false;
                if (!Solo)
                {
                    int shift = strip != null && (mounted ?? Row.FlowDirection) == FlowDirection.LeftToRight ? 1 : 0;
                    var cols = Row.ColumnDefinitions;
                    if (!Flush(wrapper) || !Flush(Row) || wrapper.Children.Count != 1 || wrapper.Children[0] != Row ||
                        wrapper.ColumnDefinitions.Count != 0 || wrapper.RowDefinitions.Count > 1 ||
                        Row.Children.Count != (strip == null ? 3 : 4) || Row.RowDefinitions.Count > 1 ||
                        Menu.Parent != Row || caption.Parent != Row || !Route(Menu, SystemCommands.ShowSystemMenuCommand) ||
                        Grid.GetColumn(Menu) != shift || Grid.GetColumn(caption) != shift + 1 || Grid.GetColumn(host) != shift + 2 ||
                        cols.Count != (strip == null ? 3 : 4) || !cols[shift].Width.IsAuto ||
                        !cols[shift + 1].Width.IsStar || cols[shift + 1].Width.Value <= 0 ||
                        !double.IsPositiveInfinity(cols[shift + 1].MaxWidth) || !cols[shift + 2].Width.IsAuto ||
                        (strip == null && !TitleColumns.Supports(Row, null))) return false;
                }
                for (int i = 0; i < Buttons.Length; ++i)
                {
                    var button = Buttons[i];
                    if (!Route(button, i == 3 ? SystemCommands.RestoreWindowCommand : Commands[i]) ||
                        !(button.Height > 0) || button.Height != Buttons[0].Height ||
                        (strip != null && (button.Visibility != Visibility.Collapsed || button.IsEnabled ||
                            button.IsHitTestVisible))) return false;
                }
                return true;
            }
        }
    }
}
