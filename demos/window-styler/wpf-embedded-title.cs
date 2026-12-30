using System;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;

namespace Macdows.WpfInline
{
    public static partial class Entry
    {
        // PlatformUI is sometimes compiled into the host's assembly. Identify
        // the two-command template by its own shell types and command objects.
        // Multi-view windows and a single floating view have different title owners.
        sealed class EmbeddedTitle
        {
            const string Controls = "Microsoft.VisualStudio.PlatformUI.Shell.Controls.";
            Window window;
            ContentControl header;
            DockPanel dock;
            Border frame;
            DependencyProperty title, multiple, view;
            RoutedCommand hide, toggle;
            public Type ClientButton;
            EmbeddedTitle outer;
            Control viewHeader;
            StackPanel actions;
            public DependencyProperty Activate;
            public Panel Row;
            public ButtonBase[] Buttons;

            public static bool Candidate(Window owner)
            {
                return owner != null && owner.GetType().FullName == Controls + "FloatingWindow";
            }

            static T Field<T>(Type type, string name) where T : class
            {
                var field = type == null ? null : type.GetField(name,
                    BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.FlattenHierarchy);
                return field == null ? null : field.GetValue(null) as T;
            }

            public static EmbeddedTitle Inspect(Window window, EmbeddedTitle known)
            {
                var root = Outer(window, known == null ? null : known.outer ?? known);
                if (root == null || !root.Dormant()) return root;
                return root.Inner(known) ?? root;
            }

            static EmbeddedTitle Outer(Window window, EmbeddedTitle known)
            {
                if (!Candidate(window) || window.Template == null) return null;
                var header = window.Template.FindName("TitleBar", window) as ContentControl;
                var dock = header == null ? null : header.Parent as DockPanel;
                var frame = header == null ? null : header.Content as Border;
                var row = frame == null ? null : frame.Child as StackPanel;
                if (row == null || dock == null || row.Children.Count != 2) return null;
                var maximize = row.Children[0] as ButtonBase;
                var close = row.Children[1] as ButtonBase;
                if (known != null && known.Row == row && known.frame == frame && known.dock == dock &&
                    known.header == header && known.Buttons[0] == close && known.Buttons[1] == maximize)
                    return known;
                var shell = window.GetType().Assembly;
                if (close == null || maximize == null || close.GetType() != maximize.GetType() ||
                    close.GetType().Assembly != shell || close.GetType().FullName != Controls + "WindowTitleBarButton" ||
                    header.GetType().Assembly != shell || header.GetType().FullName != Controls + "DragUndockHeader")
                    return null;
                var commands = shell.GetType(Controls + "ViewCommands");
                var path = new EmbeddedTitle {
                    window = window, header = header, dock = dock, frame = frame, Row = row,
                    Buttons = new[] { close, maximize },
                    ClientButton = shell.GetType(Controls + "GlyphButtonNCA"),
                    hide = Field<RoutedCommand>(commands, "HideViewCommand"),
                    toggle = Field<RoutedCommand>(commands, "MaximizeRestoreFloatingWindowCommand"),
                    multiple = Field<DependencyProperty>(window.GetType(), "HasMultipleOnScreenViewsProperty"),
                    title = Field<DependencyProperty>(header.GetType(), "IsWindowTitleBarProperty"),
                    view = Field<DependencyProperty>(header.GetType(), "ViewElementProperty")
                };
                return path.ClientButton != null && typeof(Button).IsAssignableFrom(path.ClientButton) &&
                    path.hide != null && path.toggle != null && path.multiple != null &&
                    path.title != null && path.view != null ? path : null;
            }

            static FrameworkElement OnlyChild(FrameworkElement host)
            {
                return host != null && VisualTreeHelper.GetChildrenCount(host) == 1 ?
                    VisualTreeHelper.GetChild(host, 0) as FrameworkElement : null;
            }

            // A title may be aligned independently. A constrained content
            // presenter must not drag the whole view over to the left with it.
            static bool FullWidth(FrameworkElement element)
            {
                return element != null && element.Visibility == Visibility.Visible &&
                    element.HorizontalAlignment == HorizontalAlignment.Stretch && double.IsNaN(element.Width) &&
                    double.IsPositiveInfinity(element.MaxWidth) && element.Margin.Left == element.Margin.Right;
            }

            bool ShellPart(FrameworkElement element, string role)
            {
                return FullWidth(element) && element.GetType().Assembly == window.GetType().Assembly &&
                    element.GetType().FullName == role;
            }

            // Follow only the root presenter of this floating window. A
            // document or docked tool further down the tree has its own keys.
            Control TopHeader()
            {
                var presenter = dock.Children[1] as ContentPresenter;
                if (!FullWidth(presenter) || presenter.TemplatedParent != window) return null;
                var host = OnlyChild(presenter) as Control;
                // The shell forwards a root view through one data template.
                // A tab group can add another presenter for the group itself.
                // Never search descendants of a docked view for a title.
                int forwards = 0;
                while (forwards < 2 && host != null && host.GetType() == typeof(ContentControl) &&
                       host.TemplatedParent == presenter)
                {
                    presenter = OnlyChild(host) as ContentPresenter;
                    if (!FullWidth(host) || !FullWidth(presenter) || presenter.TemplatedParent != host) return null;
                    host = OnlyChild(presenter) as Control;
                    ++forwards;
                }
                if (forwards == 2 && !ShellPart(host, Controls + "TabGroupControl")) return null;
                var edge = OnlyChild(host) as Border;
                if (!FullWidth(edge)) return null;
                Border target = null;
                if (ShellPart(host, Controls + "ViewFrame"))
                {
                    var inside = edge.Child as Border;
                    if (!ShellPart(inside, Controls + "DockTarget")) return null;
                    var content = inside.Child as DockPanel;
                    if (!FullWidth(content) || content.Children.Count != 2 || DockPanel.GetDock(content.Children[0]) != Dock.Top)
                        return null;
                    target = content.Children[0] as Border;
                }
                else if (ShellPart(host, Controls + "TabGroupControl") && ShellPart(edge, Controls + "DockTarget"))
                {
                    var grid = edge.Child as Grid;
                    if (!FullWidth(grid) || grid.RowDefinitions.Count != 3 || grid.ColumnDefinitions.Count != 0 ||
                        !grid.RowDefinitions[0].Height.IsAuto || grid.Children.Count != 3 ||
                        Grid.GetRow(grid.Children[0]) != 0) return null;
                    var band = grid.Children[0] as Border;
                    if (FullWidth(band)) target = band.Child as Border;
                }
                if (!ShellPart(target, Controls + "DockTarget")) return null;
                var head = target.Child as Control;
                return head != null && head.GetType().Assembly == window.GetType().Assembly &&
                    head.GetType().FullName == Controls + "ViewHeader" && head.TemplatedParent == host &&
                    head.Visibility == Visibility.Visible ? head : null;
            }

            EmbeddedTitle Inner(EmbeddedTitle known)
            {
                var head = TopHeader();
                if (head == null) return null;
                var drag = OnlyChild(head) as ContentControl;
                if (drag == null || drag.GetType() != header.GetType() || drag.TemplatedParent != head) return null;
                var border = drag.Content as Border;
                var row = border == null ? null : border.Child as DockPanel;
                if (row == null || row.Children.Count != 3) return null;
                var tools = row.Children[0] as StackPanel;
                if (tools == null || tools.Children.Count != 4) return null;
                var close = tools.Children[3] as ButtonBase;
                var zoom = tools.Children[2] as ButtonBase;
                if (known != null && known.outer == this && known.viewHeader == head && known.header == drag &&
                    known.frame == border && known.Row == row && known.actions == tools &&
                    known.Buttons[0] == close && known.Buttons[1] == zoom) return known;
                if (close == null || zoom == null || close.GetType() != ClientButton || zoom.GetType() != ClientButton ||
                    !(tools.Children[0] is ButtonBase) || tools.Children[0].GetType().FullName != Controls + "DropDownButtonNCA" ||
                    tools.Children[1].GetType() != ClientButton || ((FrameworkElement)tools.Children[1]).Name != "AutoHideButton")
                    return null;
                var activate = Field<DependencyProperty>(ClientButton.Assembly.GetType(Controls + "ViewPresenter"),
                    "CanActivateFromLeftClickProperty");
                var selected = Field<DependencyProperty>(head.GetType(), "ViewProperty");
                if (activate == null || selected == null) return null;
                return new EmbeddedTitle {
                    outer = this, window = window, dock = dock, header = drag, viewHeader = head,
                    Row = row, actions = tools, frame = border, Activate = activate, ClientButton = ClientButton,
                    title = title, multiple = multiple, view = selected, hide = hide, toggle = toggle,
                    Buttons = new[] { close, zoom }
                };
            }

            public void BindGroup(Border lights)
            {
                // The two view lights are siblings of the menu group, so they
                // must inherit its input policy even while the menu stays put.
                if (actions == null) return;
                lights.SetBinding(UIElement.IsEnabledProperty, new Binding("IsEnabled") { Source = actions, Mode = BindingMode.OneWay });
                lights.SetBinding(UIElement.IsHitTestVisibleProperty, new Binding("IsHitTestVisible") { Source = actions, Mode = BindingMode.OneWay });
            }

            public Dock Edge { get { return Row.FlowDirection == FlowDirection.RightToLeft ? Dock.Right : Dock.Left; } }

            // WPF centers a width-constrained Stretch element. Align each
            // bounded part in its own parent without changing any size binding.
            static HorizontalAlignment Placement(FrameworkElement part)
            {
                if (!(part is StackPanel) && double.IsNaN(part.Width) && double.IsPositiveInfinity(part.MaxWidth))
                    return HorizontalAlignment.Stretch;
                var parent = VisualTreeHelper.GetParent(part) as FrameworkElement;
                return parent != null && parent.FlowDirection == FlowDirection.RightToLeft ?
                    HorizontalAlignment.Right : HorizontalAlignment.Left;
            }

            CaptionPropertySuppression frameAlignment, headerAlignment, viewAlignment;

            static void AlignPart(FrameworkElement part, ref CaptionPropertySuppression saved)
            {
                var desired = Placement(part);
                if (saved != null && part.HorizontalAlignment == desired) return;
                if (saved != null) { saved.Restore(); saved = null; }
                if (part.HorizontalAlignment != desired)
                    saved = new CaptionPropertySuppression(part, FrameworkElement.HorizontalAlignmentProperty,
                        alignment: desired);
            }

            public void Align(Border lights, ref CaptionPropertySuppression rowAlignment)
            {
                if (Row is DockPanel) DockPanel.SetDock(lights, Edge);
                if (viewHeader != null) AlignPart(viewHeader, ref viewAlignment);
                AlignPart(header, ref headerAlignment);
                AlignPart(frame, ref frameAlignment);
                AlignPart(Row, ref rowAlignment);
            }

            public void ReleaseAlignment()
            {
                if (frameAlignment != null) { frameAlignment.Restore(); frameAlignment = null; }
                if (headerAlignment != null) { headerAlignment.Restore(); headerAlignment = null; }
                if (viewAlignment != null) { viewAlignment.Restore(); viewAlignment = null; }
            }

            bool Layout()
            {
                if (outer != null)
                {
                    var band = (DockPanel)Row;
                    return outer.Dormant() && outer.TopHeader() == viewHeader && OnlyChild(viewHeader) == header &&
                        header.Content == frame && frame.Child == band && band.LastChildFill &&
                        band.Margin.Left == band.Margin.Right &&
                        actions.Parent == band && DockPanel.GetDock(actions) == Dock.Right &&
                        actions.Orientation == Orientation.Horizontal && actions.Visibility == Visibility.Visible &&
                        actions.Children.Count == 4 && actions.Children[2] == Buttons[1] && actions.Children[3] == Buttons[0] &&
                        Buttons[0].Command == hide && Buttons[1].Command == toggle;
                }
                return header.TemplatedParent == window && dock.TemplatedParent == window &&
                    dock.Children.Count >= 2 && dock.Children[0] == header && DockPanel.GetDock(header) == Dock.Top &&
                    header.Content == frame && frame.Child == Row && window.IsAncestorOf(header) &&
                    ((StackPanel)Row).Orientation == Orientation.Horizontal && double.IsNaN(Row.Width) &&
                    Row.Margin == new Thickness() && Buttons[0].Parent == Row && Buttons[1].Parent == Row &&
                    Buttons[0].Command == hide && Buttons[1].Command == toggle;
            }

            // When no view has claimed the title yet, a split or a content
            // replacement can supply it without recreating the window.
            public bool Dormant()
            {
                return outer == null && Layout() && !(bool)window.GetValue(multiple) && !(bool)header.GetValue(title) &&
                    header.Visibility == Visibility.Collapsed;
            }

            public bool Current(Border lights)
            {
                if (!Layout() || (bool)window.GetValue(multiple) != (outer == null) || !(bool)header.GetValue(title) ||
                    header.Visibility != Visibility.Visible || frame.Visibility != Visibility.Visible ||
                    Row.Visibility != Visibility.Visible || !header.IsAncestorOf(Row)) return false;
                var child = viewHeader == null ? header.GetValue(view) : viewHeader.GetValue(view);
                int first = lights == null ? 0 : 1;
                if (child == null || (lights != null && (lights.Parent != Row ||
                    (viewHeader != null && viewHeader.HorizontalAlignment != Placement(viewHeader)) ||
                    header.HorizontalAlignment != Placement(header) || frame.HorizontalAlignment != Placement(frame) ||
                    Row.HorizontalAlignment != Placement(Row)))) return false;
                if (outer != null)
                {
                    if (Row.Children.Count != first + 3 || Row.Children[first] != actions ||
                        !(Row.Children[first + 1] is ContentPresenter) ||
                        !(Row.Children[first + 2] is System.Windows.Shapes.Rectangle) ||
                        (lights != null && (Row.Children[0] != lights || DockPanel.GetDock(lights) != Edge))) return false;
                }
                else if (Row.Children.Count != first + 2)
                    return false;
                foreach (var button in Buttons)
                {
                    if (!ReferenceEquals(button.CommandParameter, child) ||
                        (button.CommandTarget != null && button.CommandTarget != window && button.CommandTarget != button))
                        return false;
                    if (lights == null ? button.Visibility != Visibility.Visible :
                        button.Visibility != Visibility.Collapsed || button.IsEnabled || button.IsHitTestVisible)
                        return false;
                }
                return true;
            }

            public void Watch(Action<DependencyObject, DependencyProperty> watch)
            {
                watch(window, multiple);
                watch(header, title);
                if (viewHeader != null)
                {
                    watch(viewHeader, view);
                    watch(viewHeader, Control.TemplateProperty);
                    watch(viewHeader, FrameworkElement.WidthProperty);
                    watch(viewHeader, FrameworkElement.MaxWidthProperty);
                    watch(actions, UIElement.VisibilityProperty);
                    watch(outer.header, UIElement.VisibilityProperty);
                    watch(Row, FrameworkElement.FlowDirectionProperty);
                }
                else watch(header, view);
                watch(Row, FrameworkElement.WidthProperty);
                watch(Row, FrameworkElement.MaxWidthProperty);
                watch(header, FrameworkElement.WidthProperty);
                watch(header, FrameworkElement.MaxWidthProperty);
                watch(frame, FrameworkElement.WidthProperty);
                watch(frame, FrameworkElement.MaxWidthProperty);
                watch(header, UIElement.VisibilityProperty);
                watch(header, ContentControl.ContentProperty);
                watch(frame, FrameworkElement.FlowDirectionProperty);
                watch(frame, UIElement.VisibilityProperty);
                watch(actions ?? Row, StackPanel.OrientationProperty);
                // A modal view can block its command group for only one
                // dispatcher turn, without changing the selected tab.
                watch(actions ?? Row, UIElement.IsEnabledProperty);
                watch(actions ?? Row, UIElement.IsHitTestVisibleProperty);
                watch(Row, UIElement.VisibilityProperty);
                foreach (var button in Buttons)
                {
                    watch(button, ButtonBase.CommandProperty);
                    watch(button, ButtonBase.CommandTargetProperty);
                    watch(button, ButtonBase.CommandParameterProperty);
                }
            }
        }

        sealed partial class Lease
        {
            bool embeddedWindow, embeddedRetired;
            EmbeddedTitle embedded, observedEmbedded;

            void ObserveEmbedded(EmbeddedTitle path)
            {
                if (observedEmbedded == path) return;
                ObserveRole(null);
                observedEmbedded = path;
                if (path == null) return;
                WatchSlotProperty(window, Control.TemplateProperty);
                path.Watch(WatchSlotProperty);
            }

            // DragUndockHeader classifies ordinary Button descendants as a
            // drag handle. The shell's own client button participates in its
            // hit testing and leaves the rest of the title draggable.
            void BindEmbedded(bool preparing = false)
            {
                var strip = (StackPanel)lights.Child;
                if (!preparing && !embedded.Current(lights)) return;
                if (embeddedRetired)
                {
                    strip.Children.Clear();
                    embeddedRetired = false;
                }
                for (int i = 0; i < embedded.Buttons.Length; i++)
                {
                    // A single command can be withdrawn while its sibling
                    // still owns focus, capture or a pending invocation.
                    if (i < strip.Children.Count && ((Button)strip.Children[i]).Command != null) continue;
                    var sourceButton = embedded.Buttons[i];
                    var light = (Button)Activator.CreateInstance(embedded.ClientButton);
                    var appearance = controls[i == 0 ? 0 : 2];
                    if (embedded.Activate != null)
                        light.SetValue(embedded.Activate, sourceButton.GetValue(embedded.Activate));
                    light.Style = null;
                    light.Template = appearance.Template;
                    light.Width = appearance.Width;
                    light.ToolTip = i == 0 ? "Hide view" : appearance.ToolTip;
                    AutomationProperties.SetName(light, (string)light.ToolTip);
                    light.SetBinding(UIElement.IsEnabledProperty, new Binding {
                        Source = sourceButton, Mode = BindingMode.OneWay,
                        Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty)
                    });
                    light.CommandParameter = sourceButton.CommandParameter;
                    light.CommandTarget = sourceButton.CommandTarget ?? sourceButton;
                    light.Command = sourceButton.Command;
                    light.Click += CheckEmbeddedClick;
                    light.IsEnabledChanged += EmbeddedEnabledChanged;
                    if (i < strip.Children.Count) strip.Children.RemoveAt(i);
                    strip.Children.Insert(i, light);
                }
            }

            // The light reflects both the original binding and CanExecute.
            // A brief denial must invalidate queued input even if the policy
            // returns to true before the dispatcher next runs.
            void EmbeddedEnabledChanged(object sender, DependencyPropertyChangedEventArgs e)
            {
                if ((bool)e.NewValue || changing || stopped || embeddedRetired) return;
                DisconnectEmbedded((Button)sender);
                QueueRebind();
            }

            // ButtonBase raises Click before it dispatches the routed command.
            // A local false on an already suppressed original has no change
            // notification. Check it here, including queued automation clicks.
            void CheckEmbeddedClick(object sender, RoutedEventArgs e)
            {
                var light = (Button)sender;
                var index = ((StackPanel)lights.Child).Children.IndexOf(light);
                if (!stopped && !changing && embedded != null && !embeddedRetired &&
                    index >= 0 && index < embedded.Buttons.Length && light.IsEnabled &&
                    light.IsHitTestVisible && light.IsVisible && embedded.Current(lights) &&
                    RequestedByHost(embedded.Buttons[index])) return;
                e.Handled = true;
                DisconnectEmbedded(light);
                QueueRebind();
            }

            void DisconnectEmbedded(Button light)
            {
                light.IsEnabledChanged -= EmbeddedEnabledChanged;
                light.Click -= CheckEmbeddedClick;
                light.Command = null;
                light.IsHitTestVisible = false;
                light.IsEnabled = false;
                if (light.IsMouseCaptured) light.ReleaseMouseCapture();
                light.CommandTarget = null;
                light.CommandParameter = null;
            }

            // Do not rebind a pending keyboard, mouse or automation gesture
            // to a different view. Retire the old route synchronously.
            void RetireEmbedded(bool unmount = false)
            {
                // Leave the measured strip in place until the next bind.
                // Only disconnect its commands synchronously. Removing the
                // children during inherited property propagation is unsafe.
                var strip = (StackPanel)lights.Child;
                if (embeddedRetired && !unmount) return;
                embeddedRetired = !unmount;
                foreach (Button light in strip.Children) DisconnectEmbedded(light);
                if (unmount) strip.Children.Clear();
            }

            void ChangeEmbedded(EmbeddedTitle path)
            {
                if (embedded != null)
                {
                    CancelTitlePress();
                    RetireEmbedded(true);
                    embedded.ReleaseAlignment();
                    embedded = null;
                    UpdateButtons(null);
                    BindingOperations.ClearBinding(lights, UIElement.IsEnabledProperty);
                    BindingOperations.ClearBinding(lights, UIElement.IsHitTestVisibleProperty);
                    row = null;
                }
                if (path == null) return;
                row = path.Row;
                embedded = path;
                // Populate and validate the replacement before UpdateButtons
                // inserts it and suppresses either original command.
                path.BindGroup(lights);
                BindEmbedded(true);
                if (!path.Current(null)) { ChangeEmbedded(null); return; }
                path.Align(lights, ref alignment);
                UpdateButtons(new Title { Row = row, Buttons = path.Buttons, Embedded = path });
                if (!path.Current(lights)) ChangeEmbedded(null);
            }

            void RebindEmbedded()
            {
                if (embedded != null)
                {
                    embedded.Align(lights, ref alignment);
                    if (embedded.Current(lights)) { RefreshCommands(); return; }
                    ChangeEmbedded(null);
                }
                var path = EmbeddedTitle.Inspect(window, observedEmbedded);
                ObserveEmbedded(path);
                if (path != null && path.Current(null)) ChangeEmbedded(path);
            }
        }
    }
}
