using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Interop;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using Microsoft.Win32.SafeHandles;

namespace Macdows.WpfInline
{
#if !NET6_0_OR_GREATER
    // HwndSource and Application are domain-local. Keep WPF objects and
    // callbacks in their creating domain, crossing only with strings and ints.
    public sealed class DomainEntry : MarshalByRefObject, System.Runtime.Remoting.IObjectHandle
    {
        public static int Invoke(string value)
        {
            try
            {
                var fields = value.Split(new[] { '|' }, 3);
                var pointer = new IntPtr(unchecked((long)ulong.Parse(fields[0])));
                var domain = (AppDomain)Marshal.GetObjectForIUnknown(pointer);
                // Use a framework interface. A LoadFrom proxy cannot always
                // be cast back to this assembly in the default domain.
                var type = typeof(DomainEntry);
                var target = (System.Runtime.Remoting.IObjectHandle)domain.CreateInstanceFromAndUnwrap(
                    type.Assembly.Location, type.FullName, false, System.Reflection.BindingFlags.Default,
                    null, new object[] { fields[1], fields[2] }, null, null);
                return (int)target.Unwrap();
            }
            catch { return 50; }
        }

        readonly string method, value;
        public DomainEntry(string method, string value) { this.method = method; this.value = value; }

        public object Unwrap()
        {
            try { return Dispatch(method, value); }
            finally { System.Runtime.Remoting.RemotingServices.Disconnect(this); }
        }

        static int Dispatch(string method, string value)
        {
            switch (method)
            {
                case "Probe": return Entry.Probe(value);
                case "Attach": return Entry.Attach(value);
                case "ProbeLoadedFrame": return Entry.ProbeLoadedFrame(value);
                default: return 50;
            }
        }
    }
#endif

    public static partial class Entry
    {
        internal const double LightDiameter = WpfLight.Diameter;
        const double LightButtonWidth = WpfLight.Slot;
        // Missing commands are decorative only. Reserve their slots after
        // accounting for the host's own controls and a draggable gap.
        static bool DialogRoom(Panel row, Border group, double width)
        {
            double needed = LeadingInset + 3 * LightButtonWidth + StripPadding.Right +
                            2 * SystemParameters.MinimumHorizontalDragDistance;
            foreach (UIElement item in row.Children)
            {
                if (item == group || item.Visibility == Visibility.Collapsed || item is Image ||
                    (item is Border && ((Border)item).Child == null)) continue;
                needed += item.DesiredSize.Width;
            }
            return width >= needed;
        }
        const double LeadingInset = 8;
        static readonly Thickness StripPadding = new Thickness(LeadingInset, 0, 16, 0);
        // Compact rows already separate the next control. Keep the same
        // physical start without borrowing trailing space from the editor.
        static readonly Thickness CompactPadding = new Thickness(LeadingInset, 0, 0, 0);
        const string Owner = "Macdows.WindowStyler.Owner.v1";
        const string HostParent = "Macdows.WindowStyler.Host.Parent.v2";
        const string AutomaticDialogs = "Macdows.WindowStyler.Wpf.AutomaticDialogs.v1";
        const string AwaitingDialog = "Macdows.WindowStyler.Wpf.AwaitingDialog.v1";
        const string OwnedDialog = "Macdows.WindowStyler.Wpf.OwnedDialog.v1";
        const string Request = "Macdows.WindowStyler.Request.v1";
        const string PendingShow = "Macdows.WindowStyler.PendingShow.v1";
        static readonly uint LayoutReady = RegisterWindowMessage("Macdows.WindowStyler.Wpf.LayoutReady.v1");
        [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint message, IntPtr w, IntPtr l);
        const string Inline = "Macdows.WindowStyler.Inline.v4";
        const string Adapter = "Macdows.WindowStyler.Adapter.v1";
        const string AttachTiming = "Macdows.WindowStyler.AttachTiming.v1";
        const string SynchronousStartup = "Macdows.WindowStyler.Startup.Synchronous.v1";
        const int Ack = 0x4D414357;
        const int Unsupported = 50;
        static readonly uint Query = RegisterWindowMessage("Macdows.WindowStyler.Query.v1");
        static readonly uint Detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
        static readonly uint Diagnostics = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
        static readonly RoutedCommand[] Commands = {
            SystemCommands.CloseWindowCommand, SystemCommands.MinimizeWindowCommand, SystemCommands.MaximizeWindowCommand
        };
        static readonly string[] Names = { "Close window", "Minimize window", "Maximize or restore window" };
        static readonly Color[] Colors = {
            WpfLight.Red, WpfLight.Yellow, WpfLight.Green
        };

        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr window, string name, IntPtr value);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr window, string name);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr RemoveProp(IntPtr window, string name);
        [DllImport("user32.dll")] static extern IntPtr GetActiveWindow();
        [DllImport("user32.dll")] static extern IntPtr DefWindowProcW(IntPtr hwnd, uint message, IntPtr w, IntPtr l);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
        [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr window);
        [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr window, uint command);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
        [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, uint pid);

#if NET6_0_OR_GREATER
        [UnmanagedCallersOnly] public static int CoreProbe(IntPtr value, int length) { return Probe(Marshal.PtrToStringUni(value, length)); }
        [UnmanagedCallersOnly] public static int CoreAttach(IntPtr value, int length) { return Attach(Marshal.PtrToStringUni(value, length)); }
#endif

        sealed class Title
        {
            public Panel Row;
            public ButtonBase[] Buttons;
            public RibbonTitle Ribbon;
            public ImageTitle Image;
            public ClickTitle ClickRow;
            public IconTitle Icons;
            public GroupTitle Grouped;
            public EmbeddedTitle Embedded;
            public bool Stock;
        }

        // Wpf.Ui 2.x supplies a public templated title with one shared
        // command. The Help button shares that command, so identify all four
        // caption roles by both template part and parameter, never by index.
        static class UiTitle
        {
            static readonly string[] Parts = { "PART_CloseButton", "ButtonMinimize", "PART_MaximizeButton", "PART_RestoreButton" };
            static readonly string[] Parameters = { "close", "minimize", "maximize", "restore" };
            public static readonly string[] Flags = { "ShowClose", "ShowMinimize", "ShowMaximize", "CanMaximize" };

            public static bool IsBar(DependencyObject item)
            {
                var control = item as Control;
                if (control == null)
                    return false;
                var type = control.GetType();
                return type.FullName == "Wpf.Ui.Controls.TitleBar" && type.Assembly.GetName().Name == "Wpf.Ui";
            }

            public static bool CustomChrome(Window window)
            {
                var chrome = WindowChrome.GetWindowChrome(window);
                return chrome != null && !chrome.UseAeroCaptionButtons;
            }

            public static bool Message(Window window)
            {
                return window != null && window.GetType().FullName == "Wpf.Ui.Controls.MessageBox" &&
                    window.GetType().Assembly.GetName().Name == "Wpf.Ui";
            }

            // The message template puts its title text beside the TitleBar
            // in the same cell. Reserve the edge in their common grid so the
            // label cannot be painted under the light. Keep both lower rows full width.
            public static Control MessageBar(Grid grid)
            {
                var window = grid == null ? null : grid.TemplatedParent as Window;
                if (!Message(window) || grid.RowDefinitions.Count != 3 ||
                    !grid.RowDefinitions[0].Height.IsAuto || !grid.RowDefinitions[1].Height.IsStar ||
                    !grid.RowDefinitions[2].Height.IsAuto) return null;
                int start = grid.Children.Count - 4;
                if (start != 0 && (start != 1 || !(grid.Children[0] is Border) ||
                    ((Border)grid.Children[0]).Name != "MacdowsTitleLights")) return null;
                var text = grid.Children[start] as TextBlock;
                var bar = grid.Children[start + 1] as Control;
                var body = grid.Children[start + 2] as ContentPresenter;
                var footer = grid.Children[start + 3] as Grid;
                if (text == null || text.Name != "Title" || !IsBar(bar) || bar.Visibility != Visibility.Visible ||
                    body == null || body.Name != "ContentPresenter" || footer == null || footer.Name != "FooterGrid" ||
                    Grid.GetRow(text) != 0 || Grid.GetRow(bar) != 0 || Grid.GetRow(body) != 1 || Grid.GetRow(footer) != 2)
                    return null;
                for (int i = start; i < grid.Children.Count; ++i)
                {
                    var child = (FrameworkElement)grid.Children[i];
                    if (child.TemplatedParent != window || Grid.GetRowSpan(child) != 1 ||
                        (start == 0 && (Grid.GetColumn(child) != 0 || Grid.GetColumnSpan(child) != 1)) ||
                        DependencyPropertyHelper.GetValueSource(child, Grid.ColumnProperty).BaseValueSource != BaseValueSource.Default ||
                        DependencyPropertyHelper.GetValueSource(child, Grid.ColumnSpanProperty).BaseValueSource != BaseValueSource.Default)
                        return null;
                }
                return bar;
            }

            public static Control Host(Panel panel)
            {
                if (panel is Grid && Message(panel.TemplatedParent as Window)) return MessageBar((Grid)panel);
                return panel is Grid && panel.Name == "PART_MainGrid" && IsBar(panel.TemplatedParent)
                    ? (Control)panel.TemplatedParent : null;
            }

            public static Panel MainGrid(Control bar)
            {
                if (VisualTreeHelper.GetChildrenCount(bar) == 0)
                    bar.ApplyTemplate();
                if (bar.Template == null)
                    return null;
                var grid = bar.Template.FindName("PART_MainGrid", bar) as Grid;
                return grid != null && Host(grid) == bar && VisualTreeHelper.GetParent(grid) == bar ? grid : null;
            }

            public static ButtonBase[] Buttons(Control bar, Panel row)
            {
                if (bar.Template == null || (!bar.IsAncestorOf(row) && MessageBar(row as Grid) != bar))
                    return null;
                var property = bar.GetType().GetProperty("TemplateButtonCommand");
                var command = property == null ? null : property.GetValue(bar, null) as ICommand;
                if (command == null)
                    return null;
                Grid group = null;
                var items = new ButtonBase[Parts.Length];
                for (int i = 0; i < items.Length; ++i)
                {
                    var item = bar.Template.FindName(Parts[i], bar) as ButtonBase;
                    if (item == null || item.TemplatedParent != bar || item.Command != command ||
                        !Equals(item.CommandParameter, Parameters[i]) || !(item.Parent is Grid) ||
                        (group != null && group != item.Parent) || !row.IsAncestorOf(item))
                        return null;
                    group = (Grid)item.Parent;
                    items[i] = item;
                }
                return items;
            }

            // Wpf.Ui 2.1's native snap hook tests a cached size even when the
            // template button is collapsed. Invalidate only this template's
            // two snap targets. Do not replace the hook or the app's setting.
            public static Action SuspendSnap(Control bar, ButtonBase[] parts)
            {
                var type = bar.GetType();
                var version = type.Assembly.GetName().Version;
                if (version.Major != 2 || version.Minor != 1 || parts.Length != 4) return null;
                const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Instance |
                    System.Reflection.BindingFlags.NonPublic;
                var field = type.GetField("_snapLayout", flags);
                var snap = field == null ? null : field.GetValue(bar);
                if (snap == null || snap.GetType().FullName != "Wpf.Ui.TitleBar.SnapLayout") return null;
                var buttons = snap.GetType().GetField("_buttons", flags);
                var pair = buttons == null ? null : buttons.GetValue(snap) as object[];
                if (pair == null || pair.Length != 2 || pair[0] == null || pair[1] == null) return null;
                var target = pair[0].GetType();
                if (target.FullName != "Wpf.Ui.TitleBar.SnapLayoutButton" || target.Assembly != type.Assembly ||
                    pair[1].GetType() != target) return null;
                var visual = target.GetField("_visual", flags);
                var scale = target.GetMethod("UpdateScale", new[] { typeof(double) });
                var press = target.GetProperty("IsClickedDown");
                if (visual == null || scale == null || scale.IsStatic || scale.ReturnType != typeof(void) ||
                    press == null || !press.CanWrite || press.PropertyType != typeof(bool) ||
                    visual.GetValue(pair[0]) != parts[2] || visual.GetValue(pair[1]) != parts[3]) return null;

                var update = pair.Select(item => (Action<double>)Delegate.CreateDelegate(
                    typeof(Action<double>), item, scale)).ToArray();
                for (int i = 0; i < pair.Length; ++i)
                {
                    press.SetValue(pair[i], false, null);
                    update[i](0);
                }
                // A template loaded under suppression cached zero on Loaded.
                // Give the toolkit its current DPI once the stock row has
                // been arranged. A remount or template change wins the race.
                return () => bar.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => {
                    var source = PresentationSource.FromVisual(bar);
                    if (source == null || source.CompositionTarget == null || field.GetValue(bar) != snap) return;
                    for (int i = 0; i < pair.Length; ++i)
                        if (parts[i + 2].Visibility == Visibility.Visible && parts[i + 2].TemplatedParent == bar)
                            update[i](source.CompositionTarget.TransformToDevice.M11);
                }));
            }

            public static bool Allows(Control host, int index)
            {
                var property = host.GetType().GetProperty(Flags[index]);
                return property != null && Equals(property.GetValue(host, null), true);
            }
        }

        // A view-model title is a top-row UserControl. The title text and
        // three window commands must all consume its own data context. Other
        // actions can live beside them in the very same horizontal panel.
        static class ViewTitle
        {
            static readonly string[] Roles = { "CloseCommand", "MinimizeCommand", "MaximizeOrRestoreCommand" };

            static string PathOf(DependencyObject target, DependencyProperty property, object source)
            {
                var expression = BindingOperations.GetBindingExpression(target, property);
                if (expression == null || !ReferenceEquals(expression.DataItem, source))
                    return null;
                return ContextPath(expression.ParentBinding);
            }

            public static string ContextPath(Binding binding)
            {
                if (binding.Path == null || binding.Converter != null || binding.RelativeSource != null ||
                    !string.IsNullOrEmpty(binding.ElementName) || binding.Source != null ||
                    (binding.Mode != BindingMode.Default && binding.Mode != BindingMode.OneWay))
                    return null;
                return binding.Path.Path;
            }

            public static bool Candidate(DependencyObject item)
            {
                var bar = item as UserControl;
                if (bar == null || !(bar.Content is Grid))
                    return false;
                var binding = BindingOperations.GetBinding(bar, FrameworkElement.DataContextProperty);
                if (binding != null && binding.Path != null && binding.Path.Path == "TitleBarViewModel")
                    return true;
                // A routed-command title has no view-model contract. Keep a
                // candidate through a menu command replacement so the same
                // property notifications can re-establish the original row.
                var grid = (Grid)bar.Content;
                if (grid.Children.Count < 3 || grid.Children.Count > 4) return false;
                bool menu = false, close = false;
                for (int i = 0; i < grid.Children.Count; ++i)
                {
                    var child = grid.Children[i];
                    if (child is Button)
                    {
                        if (((Button)child).Command == SystemCommands.ShowSystemMenuCommand) return true;
                        menu = true;
                    }
                    var panel = child as StackPanel;
                    if (panel != null && panel.Children.Count <= 4)
                        for (int j = 0; j < panel.Children.Count; ++j)
                        {
                            var key = panel.Children[j] as Button;
                            if (key != null && key.Command == SystemCommands.CloseWindowCommand) close = true;
                        }
                }
                return menu && close;
            }

            public static UserControl Host(Panel row)
            {
                var bar = row == null ? null : row.Parent as UserControl;
                return bar != null && bar.Content == row && Candidate(bar) ? bar : null;
            }

            public static bool Slot(Window window, UserControl bar)
            {
                var root = window.Content as Grid;
                var chrome = WindowChrome.GetWindowChrome(window);
                var grid = bar.Content as Grid;
                if (root == null || grid == null || chrome == null || chrome.UseAeroCaptionButtons ||
                    !root.RenderTransform.Value.IsIdentity || !bar.RenderTransform.Value.IsIdentity ||
                    !grid.RenderTransform.Value.IsIdentity || root.Margin.Left != 0 || root.Margin.Right != 0 ||
                    chrome.CaptionHeight <= 0 || bar.Parent != root || Grid.GetRow(bar) != 0 ||
                    bar.Visibility != Visibility.Visible || Grid.GetRowSpan(bar) != 1 ||
                    root.RowDefinitions.Count < 2 || !root.RowDefinitions[0].Height.IsAuto ||
                    grid.HorizontalAlignment != HorizontalAlignment.Stretch ||
                    grid.Margin.Left != 0 || grid.Margin.Right != 0 ||
                    bar.Margin.Left != 0 || bar.Margin.Right != 0 ||
                    bar.Padding.Left != 0 || bar.Padding.Right != 0)
                    return false;
                foreach (UIElement sibling in root.Children)
                    if (sibling != bar && Grid.GetRow(sibling) == 0 && sibling.Visibility != Visibility.Collapsed)
                        return false;
                return true;
            }

            // WindowChrome may expose its own system menu, title text and
            // routed controls as three separate cells. The menu stays with
            // its original input, parameter, target and tab order.
            public static bool MenuCells(Grid grid, out Button menu, out StackPanel actions)
            {
                menu = null;
                actions = null;
                TextBlock text = null;
                Border strip = null;
                if (grid.Children.Count < 3 || grid.Children.Count > 4 || grid.RowDefinitions.Count > 1)
                    return false;
                for (int i = 0; i < grid.Children.Count; ++i)
                {
                    var child = grid.Children[i];
                    if (Grid.GetColumnSpan(child) != 1 || Grid.GetRow(child) != 0 || Grid.GetRowSpan(child) != 1)
                        return false;
                    if (menu == null && child is Button) menu = (Button)child;
                    else if (text == null && child is TextBlock) text = (TextBlock)child;
                    else if (actions == null && child is StackPanel) actions = (StackPanel)child;
                    else if (strip == null && child is Border && ((Border)child).Child is StackPanel)
                    {
                        strip = (Border)child;
                        var group = (StackPanel)strip.Child;
                        if (group.Children.Count != 3 || !(group.Children[0] is CaptionLight)) return false;
                    }
                    else return false;
                }
                if (menu == null || text == null || actions == null) return false;
                var cols = grid.ColumnDefinitions;
                int first = Grid.GetColumn(menu);
                return cols.Count == (strip == null ? 3 : 4) && first <= cols.Count - 3 &&
                    Grid.GetColumn(text) == first + 1 && Grid.GetColumn(actions) == first + 2 &&
                    cols[first].Width.IsAuto && CanFill(cols[first + 1]) && cols[first + 2].Width.IsAuto;
            }

            static ButtonBase[] RoutedButtons(Window window, Grid grid)
            {
                Button menu;
                StackPanel actions;
                if (!MenuCells(grid, out menu, out actions) ||
                    menu.Command != SystemCommands.ShowSystemMenuCommand ||
                    (menu.CommandTarget != null && menu.CommandTarget != window) ||
                    !WindowChrome.GetIsHitTestVisibleInChrome(menu) ||
                    !WindowChrome.GetIsHitTestVisibleInChrome(actions) ||
                    actions.Orientation != Orientation.Horizontal || actions.IsItemsHost)
                    return null;
                int count = actions.Children.Count;
                if (count != 4 && !(count == 1 && window.ResizeMode == ResizeMode.NoResize)) return null;
                var parts = new ButtonBase[count];
                foreach (UIElement child in actions.Children)
                {
                    var button = child as Button;
                    if (button == null || button.GetType() != typeof(Button) ||
                        (button.CommandTarget != null && button.CommandTarget != window)) return null;
                    int role = button.Command == SystemCommands.RestoreWindowCommand ? 3 :
                        Array.IndexOf(Commands, button.Command as RoutedCommand);
                    if (role < 0 || role >= count || parts[role] != null) return null;
                    foreach (var property in CaptionPropertySuppression.Properties)
                        if (DependencyPropertyHelper.GetValueSource(button, property).IsExpression &&
                            BindingOperations.GetBindingBase(button, property) == null)
                            return null;
                    parts[role] = button;
                }
                return parts;
            }

            public static ButtonBase[] Buttons(Window window, UserControl bar, Grid grid)
            {
                if (!Slot(window, bar)) return null;
                if (grid.Children.Count >= 3 && grid.Children.OfType<Button>().Any())
                    return RoutedButtons(window, grid);
                var context = bar.DataContext;
                if (context == null || !ReferenceEquals(grid.DataContext, context) ||
                    PathOf(bar, FrameworkElement.DataContextProperty, ((Grid)window.Content).DataContext) != "TitleBarViewModel")
                    return null;
                TextBlock label = null;
                StackPanel actions = null;
                Border strip = null;
                foreach (UIElement child in grid.Children)
                {
                    if (Grid.GetColumnSpan(child) != 1 || Grid.GetRow(child) != 0)
                        return null;
                    if (label == null && child is TextBlock)
                        label = (TextBlock)child;
                    else if (actions == null && child is StackPanel)
                        actions = (StackPanel)child;
                    else if (strip == null && child is Border && ((Border)child).Child is StackPanel &&
                             ((StackPanel)((Border)child).Child).Children.OfType<CaptionLight>().Any())
                        strip = (Border)child;
                    else return null;
                }
                if (label == null || actions == null || actions.Orientation != Orientation.Horizontal ||
                    !WindowChrome.GetIsHitTestVisibleInChrome(actions) ||
                    PathOf(label, TextBlock.TextProperty, context) != "Title")
                    return null;
                var first = Grid.GetColumn(label);
                var columns = grid.ColumnDefinitions;
                if (columns.Count != (strip == null ? 2 : 3) || first > columns.Count - 2 ||
                    Grid.GetColumn(actions) != first + 1 || !columns[first].Width.IsStar ||
                    !columns[first + 1].Width.IsAuto)
                    return null;
                var matches = new ButtonBase[Roles.Length];
                foreach (var button in actions.Children.OfType<ButtonBase>())
                {
                    var binding = BindingOperations.GetBinding(button, ButtonBase.CommandProperty);
                    if (binding == null || binding.Path == null)
                        continue;
                    int role = Array.IndexOf(Roles, binding.Path.Path);
                    if (role < 0)
                        continue;
                    if (matches[role] != null || button.GetType() != typeof(Button) ||
                        button.Command == null || button.Command is RoutedCommand || button.CommandTarget != null ||
                        PathOf(button, ButtonBase.CommandProperty, context) != Roles[role] ||
                        matches.Any(b => b != null && b.Command == button.Command))
                        return null;
                    foreach (var property in CaptionPropertySuppression.Properties)
                        if (DependencyPropertyHelper.GetValueSource(button, property).IsExpression &&
                            BindingOperations.GetBindingBase(button, property) == null)
                            return null;
                    matches[role] = button;
                }
                return matches.All(b => b != null) ? matches : null;
            }
        }

        static bool DeferredTitle(DependencyObject item)
        {
            return UiTitle.IsBar(item) || ViewTitle.Candidate(item) || RibbonTitle.IsRibbon(item) ||
                ImageTitle.Candidate(item) || ClickTitle.Candidate(item);
        }

        static bool Inset(Thickness spacing)
        {
            return spacing.Left != 0 || spacing.Right != 0 || spacing.Top != 0;
        }

        // Check the framework's layout contract, including transforms that
        // change the rendered origin without invalidating measure or arrange.
        static bool Unobstructed(FrameworkElement item, Window window = null, Border outerFrame = null)
        {
            // PlatformUI's frame uses Window.Padding as its margin. A
            // vertical system inset does not move the physical left edge.
            bool frameInset = item == outerFrame && window != null && item.TemplatedParent == window &&
                item.Margin == window.Padding && item.Margin.Left == 0 && item.Margin.Right == 0 && item.Margin.Top >= 0;
            if ((!frameInset && Inset(item.Margin)) || item.Clip != null ||
                (item.RenderTransform != null && !item.RenderTransform.Value.IsIdentity) ||
                (item.LayoutTransform != null && !item.LayoutTransform.Value.IsIdentity))
                return false;
            var border = item as Border;
            if (border != null && Inset(border.Padding) && !UiClientFrame(window, border))
                return false;
            // A WindowChrome frame surrounds the whole client area. Some
            // draggable dialogs put that border on their content root instead
            // of the window template. Inner wrappers stay strict.
            if (border != null && Inset(border.BorderThickness))
            {
                var edge = border.BorderThickness;
                if (window == null || WindowChrome.GetWindowChrome(window) == null ||
                    edge.Left != edge.Right || edge.Left != edge.Top || edge.Left != edge.Bottom)
                    return false;
                if (border == outerFrame && border == window.Content) return true;
                return border.TemplatedParent == window && VisualTreeHelper.GetParent(border) == window &&
                    DependencyPropertyHelper.GetValueSource(border, Border.BorderThicknessProperty).BaseValueSource ==
                        BaseValueSource.ParentTemplate &&
                    edge == window.BorderThickness;
            }
            // Control.Padding is a template input. Wpf.Ui declares padding
            // on TitleBar but its direct PART_MainGrid does not consume it.
            // Check the actual visual Border, not unused style values.
            return true;
        }

        // UiWindow compensates for the maximized non-client frame around
        // the entire presenter. Its padding is outside the title layout.
        static bool UiClientFrame(Window window, Border border)
        {
            if (window == null || window.WindowState != WindowState.Maximized ||
                border.TemplatedParent != window || !UiTitle.CustomChrome(window))
                return false;
            var edge = border.Padding;
            var presenter = border.Child as ContentPresenter;
            var outer = VisualTreeHelper.GetParent(border) as System.Windows.Documents.AdornerDecorator;
            return edge.Left >= 0 && edge.Left == edge.Right && edge.Left == edge.Top && edge.Left == edge.Bottom &&
                presenter != null && presenter.TemplatedParent == window && presenter.Content == window.Content &&
                outer != null && outer.TemplatedParent == window && VisualTreeHelper.GetParent(outer) == window &&
                border.GetType().FullName == "Wpf.Ui.Controls.ClientAreaBorder" &&
                border.GetType().Assembly.GetName().Name == "Wpf.Ui";
        }

        static bool CanFill(ColumnDefinition column)
        {
            return column.Width.IsStar && column.Width.Value > 0 &&
                double.IsPositiveInfinity(column.MaxWidth) && column.SharedSizeGroup == null;
        }

        static bool SpansGrid(Grid grid, FrameworkElement title)
        {
            var columns = grid.ColumnDefinitions;
            if (Grid.GetColumn(title) != 0 || Grid.GetColumnSpan(title) < columns.Count)
                return false;
            // In a mirrored parent, unused column space is on the physical
            // left. Do not resize the application's body columns to fill it.
            if (columns.Count == 0 || grid.FlowDirection == FlowDirection.LeftToRight)
                return true;
            for (int i = 0; i < columns.Count; ++i)
                if (CanFill(columns[i]))
                    return true;
            return false;
        }

        // CanResizeWithGrip uses a single-cell Grid around the entire
        // content presenter. Its stock bottom grip is not a title action.
        static ResizeGrip TemplateGrip(Window window, Grid grid, FrameworkElement content)
        {
            if (grid.TemplatedParent != window || grid.Children.Count != 2 ||
                grid.RowDefinitions.Count != 0 || grid.ColumnDefinitions.Count != 0 ||
                grid.Children[0] != content || !(content is System.Windows.Documents.AdornerDecorator) ||
                content.TemplatedParent != window)
                return null;
            var grip = grid.Children[1] as ResizeGrip;
            return grip != null && grip.GetType() == typeof(ResizeGrip) && grip.TemplatedParent == window ? grip : null;
        }

        static bool DefaultGrip(Window window, ResizeGrip grip)
        {
            return grip != null &&
                grip.VerticalAlignment == VerticalAlignment.Bottom && grip.HorizontalAlignment == HorizontalAlignment.Right &&
                grip.Margin == new Thickness() && double.IsNaN(grip.Height) && grip.Style == null &&
                DependencyPropertyHelper.GetValueSource(grip, Control.TemplateProperty).BaseValueSource ==
                    BaseValueSource.DefaultStyle &&
                DependencyPropertyHelper.GetValueSource(window, Control.TemplateProperty).BaseValueSource ==
                    BaseValueSource.DefaultStyleTrigger &&
                DependencyPropertyHelper.GetValueSource(grip, FrameworkElement.MinHeightProperty).BaseValueSource ==
                    BaseValueSource.DefaultStyle &&
                Unobstructed(grip);
        }

        static bool TitleRowsClear(Window window, Grid grid, FrameworkElement title)
        {
            var children = grid.Children;
            if (children.Count <= 1)
                return true;
            // Grid clamps out-of-range row indices to its last row, including
            // the single implicit row while a template rebuilds its definitions.
            int rows = Math.Max(1, grid.RowDefinitions.Count);
            int span = Grid.GetRowSpan(title);
            for (int i = 0; i < children.Count; ++i)
            {
                var other = children[i];
                if (other == title || other.Visibility == Visibility.Collapsed ||
                    Math.Min(Grid.GetRow(other), rows - 1) >= span)
                    continue;
                var grip = other as ResizeGrip;
                if (grip != null && TemplateGrip(window, grid, title) == grip &&
                    WindowChrome.GetWindowChrome(window) != null && window.ResizeMode == ResizeMode.CanResizeWithGrip &&
                    DefaultGrip(window, grip))
                    continue;
                // Wpf.Ui's split shell places an independent trailing action
                // over its spanning TitleBar. Keep this specific layout intact.
                var action = other as ButtonBase;
                if (action != null && UiTitle.IsBar(title) && grid.FlowDirection == FlowDirection.LeftToRight &&
                    grid.ColumnDefinitions.Count > 1 && action.HorizontalAlignment == HorizontalAlignment.Right &&
                    Unobstructed(action))
                    continue;
                return false;
            }
            return true;
        }

        internal static bool TitleSlot(Window window, Panel row, Border outerFrame = null)
        {
            if (!(row is DockPanel) && !(row is Grid) && !(row is StackPanel))
                return false;
            // A named title can be inside a centred wrapper, a side column
            // or a lower row. Check the layout contract up to the root, even
            // before measure/arrange. Never infer placement from screen bounds.
            FrameworkElement child = row;
            while (child != null && child != window)
            {
                if (!double.IsNaN(child.Width) || !double.IsPositiveInfinity(child.MaxWidth) ||
                    (child != row && child.HorizontalAlignment != HorizontalAlignment.Stretch) ||
                    !Unobstructed(child, window, outerFrame))
                    return false;
                // Window.Content can itself sit inside a centered presenter,
                // a translated Border, or one column of the window template.
                // A hidden window may not have created its presenter yet.
                var parent = VisualTreeHelper.GetParent(child) as FrameworkElement;
                if (parent == null && child == window.Content)
                    return !window.IsVisible && VisualTreeHelper.GetParent(child) == null;
                var grid = parent as Grid;
                var stack = parent as StackPanel;
                var dock = parent as DockPanel;
                if (grid != null)
                {
                    if (Grid.GetRow(child) != 0 || !SpansGrid(grid, child) || !TitleRowsClear(window, grid, child))
                        return false;
                }
                else if (stack != null)
                {
                    if (stack.Orientation != Orientation.Vertical || stack.Children.Count == 0 ||
                        stack.Children[0] != child)
                        return false;
                }
                else if (dock != null)
                {
                    if (dock.Children.Count == 0 || dock.Children[0] != child ||
                        (DockPanel.GetDock(child) != Dock.Top && !(dock.Children.Count == 1 && dock.LastChildFill)))
                        return false;
                }
                else if (parent != window && !(parent is Decorator) && !(parent is ContentPresenter) &&
                         !(child == row && parent != null && parent == UiTitle.Host(row)) &&
                         !(parent is UserControl && parent == ViewTitle.Host(row)))
                    return false;
                child = parent;
            }
            return child == window;
        }

        static Panel FindRow(Window window)
        {
            // Stay in the window template and top-level content. Never search
            // tabs, documents or the control templates of unrelated controls.
            if (window == null || (window.WindowStyle != WindowStyle.None && !UiTitle.CustomChrome(window)))
                return null;
            if (UiTitle.Message(window))
            {
                if (VisualTreeHelper.GetChildrenCount(window) == 0) window.ApplyTemplate();
                var text = window.Template == null ? null : window.Template.FindName("Title", window) as TextBlock;
                var grid = text == null ? null : VisualTreeHelper.GetParent(text) as Grid;
                var bar = UiTitle.MessageBar(grid);
                return bar != null && UiTitle.CustomChrome(window) && UiTitle.MainGrid(bar) != null &&
                    TitleSlot(window, grid) ? grid : null;
            }
            Panel row = null;
            if (window.WindowStyle == WindowStyle.None && window.Template != null && VisualTreeHelper.GetChildrenCount(window) != 0)
            {
                var part = window.Template.FindName("PART_TitleBar", window) as Panel;
                // A template namescope can register a part without a local Name value.
                if (part != null && part.TemplatedParent == window &&
                    (string.IsNullOrEmpty(part.Name) || part.Name == "PART_TitleBar") &&
                    window.IsAncestorOf(part) && TitleSlot(window, part))
                    row = part;
            }
            var root = window.Content as Panel;
            if (root == null)
                return row;
            foreach (UIElement child in root.Children)
            {
                Panel candidate = child as Panel;
                if (UiTitle.IsBar(child) && UiTitle.CustomChrome(window))
                    candidate = UiTitle.MainGrid((Control)child);
                else if (ViewTitle.Candidate(child) && ViewTitle.Slot(window, (UserControl)child))
                    candidate = ((UserControl)child).Content as Grid;
                else if (window.WindowStyle != WindowStyle.None || candidate == null || candidate.Name != "PART_TitleBar")
                    continue;
                if (candidate == null || !TitleSlot(window, candidate))
                    continue;
                if (row != null)
                    return null;
                row = candidate;
            }
            return row;
        }

        static bool CommandAvailable(ResizeMode mode, int command)
        {
            if (command == 1)
                return mode != ResizeMode.NoResize;
            if (command == 2)
                return mode == ResizeMode.CanResize || mode == ResizeMode.CanResizeWithGrip;
            return true;
        }

        // Only the named caption group is part of the title contract. Other
        // panels may contain unrelated controls using the same routed commands.
        static StackPanel CaptionGroup(UIElement element)
        {
            var panel = element as StackPanel;
            return panel != null && panel.Name == "PART_CaptionButtons" &&
                panel.Orientation == Orientation.Horizontal ? panel : null;
        }

        static IEnumerable<ButtonBase> TitleButtons(Panel row)
        {
            foreach (UIElement child in row.Children)
            {
                var direct = child as ButtonBase;
                if (direct != null)
                    yield return direct;
                var group = CaptionGroup(child);
                if (group != null)
                    foreach (var button in group.Children.OfType<ButtonBase>())
                        yield return button;
            }
        }

        static Title FindTitle(Window window, Panel row, TitleColumns current = null)
        {
            if (EmbeddedTitle.Candidate(window))
            {
                var path = EmbeddedTitle.Inspect(window, null);
                if (path != null && (path.Current(null) || path.Dormant()))
                    return new Title { Row = path.Row, Buttons = path.Buttons, Embedded = path };
            }
            if (row == null && RibbonTitle.IsWindow(window))
            {
                var ribbon = RibbonTitle.Read(window);
                return ribbon == null ? null : new Title { Row = ribbon.Dock, Ribbon = ribbon, Buttons = Array.Empty<ButtonBase>() };
            }
            if (row == null)
            {
                var icons = IconTitle.Read(window);
                if (icons != null) return new Title { Row = icons.Row, Icons = icons, Buttons = Array.Empty<ButtonBase>() };
                var grouped = GroupTitle.Read(window);
                if (grouped != null) return new Title { Row = grouped.Row, Buttons = grouped.Buttons, Grouped = grouped };
                var click = ClickTitle.Read(window);
                if (click != null) return new Title { Row = click.Row, Buttons = click.Buttons, ClickRow = click };
                var image = ImageTitle.Read(window);
                if (image != null) return new Title { Row = image.Row, Image = image, Buttons = new ButtonBase[] { image.Close } };
                return StockFrame.CanMount(window, false) ? new Title { Stock = true, Buttons = Array.Empty<ButtonBase>() } : null;
            }
            if (row.Children.Count == 0 || (row is DockPanel && !((DockPanel)row).LastChildFill) ||
                (row is StackPanel && ((StackPanel)row).Orientation != Orientation.Horizontal) ||
                (row is Grid && !TitleColumns.Supports((Grid)row, current)))
                return null;
            var horizontal = FrameworkElement.HorizontalAlignmentProperty;
            if (row.HorizontalAlignment != HorizontalAlignment.Stretch &&
                DependencyPropertyHelper.GetValueSource(row, horizontal).IsExpression &&
                BindingOperations.GetBindingBase(row, horizontal) == null)
                return null;
            var bar = UiTitle.Host(row);
            if (bar != null)
            {
                var buttons = UiTitle.Buttons(bar, row);
                return buttons == null ? null : new Title { Row = row, Buttons = buttons };
            }
            var view = ViewTitle.Host(row);
            if (view != null)
            {
                var bound = ViewTitle.Buttons(window, view, (Grid)row);
                return bound == null ? null : new Title { Row = row, Buttons = bound };
            }
            var originals = new List<ButtonBase>();
            var found = new bool[Commands.Length];
            foreach (var button in TitleButtons(row))
            {
                int index = button.Command == SystemCommands.RestoreWindowCommand ? 2 : Array.IndexOf(Commands, button.Command as RoutedCommand);
                if (index < 0)
                    continue;
                var target = button.CommandTarget as DependencyObject;
                if (target != null)
                {
                    var targetWindow = target as Window ?? Window.GetWindow(target);
                    if (targetWindow != null && targetWindow != window)
                        continue;
                }
                var container = button.Parent == row ? (UIElement)button : button.Parent as StackPanel;
                if (container == null || (row is DockPanel && container == row.Children[row.Children.Count - 1]))
                    return null;
                foreach (var property in CaptionPropertySuppression.Properties)
                    if (DependencyPropertyHelper.GetValueSource(button, property).IsExpression &&
                        BindingOperations.GetBindingBase(button, property) == null)
                        return null;
                originals.Add(button);
                found[index] = true;
            }
            for (int i = 0; i < found.Length; ++i)
                if (!found[i] && CommandAvailable(window.ResizeMode, i))
                    return null;
            return new Title { Row = row, Buttons = originals.ToArray() };
        }

        static HwndSource Source(string value)
        {
            return HwndSource.FromHwnd(new IntPtr(long.Parse(value.Split('|')[0])));
        }

        // UI templates may be measured and rendered synchronously inside
        // Show(), before the native show notification. Use one layout event
        // on the creating window. The native owner rechecks the pending policy.
        static bool DeferredWindow(Window window)
        {
            if (UiTitle.Message(window) || IconTitle.Read(window) != null || ClickTitle.CustomFrame(window) || EmbeddedTitle.Candidate(window) ||
                StockFrame.Candidate(window) || ClickTitle.PairCandidate(window) || SearchTitle.Candidate(window)) return true;
            var panel = window.Content as Panel;
            return panel != null ? panel.Children.Cast<UIElement>().Any(DeferredTitle) || GroupTitle.Inspect(window) != null :
                GroupTitle.Inspect(window) != null || ClickTitle.InspectBorder(window, null) != null;
        }

        static void NotifyReady(IntPtr hwnd, IntPtr owner, Window target)
        {
            try
            {
                if (GetProp(hwnd, PendingShow) != owner || GetProp(hwnd, Request) != owner ||
                    IsWindowVisible(hwnd) || new WindowInteropHelper(target).Handle != hwnd ||
                    !ReferenceEquals(HwndSource.FromHwnd(hwnd).RootVisual, target))
                    return;
                var row = FindRow(target);
                if ((UiTitle.Host(row) != null || ViewTitle.Host(row) != null || RibbonTitle.IsWindow(target) ||
                    target.AllowsTransparency || target.Content is Border || GroupTitle.Inspect(target) != null || StockFrame.Candidate(target) || ClickTitle.CustomFrame(target) || EmbeddedTitle.Candidate(target) ||
                    ClickTitle.PairCandidate(target) || SearchTitle.Candidate(target) ||
                    (target.Content is Panel && ((Panel)target.Content).Children.Cast<UIElement>().Any(ClickTitle.Candidate))) &&
                    FindTitle(target, row) != null)
                    SendMessage(hwnd, LayoutReady, owner, IntPtr.Zero);
            }
            catch { /* Native before-show fallback remains available. */ }
        }

        // A standalone ShowDialog may have no Application.Windows collection
        // and no HwndSource during CREATE. SizeChanged is a direct event.
        // Register once per domain without holding a window or a request.
        static readonly object standaloneLock = new object();
        static bool standaloneRegistered;
        static void ObserveStandalone()
        {
            lock (standaloneLock)
            {
                if (standaloneRegistered) return;
                EventManager.RegisterClassHandler(typeof(Window), FrameworkElement.SizeChangedEvent,
                    new SizeChangedEventHandler(StandaloneSized), true);
                standaloneRegistered = true;
            }
        }

        static void StandaloneSized(object sender, SizeChangedEventArgs args)
        {
            var window = sender as Window;
            if (window == null || window.IsLoaded) return;
            try
            {
                var app = Application.Current;
                if (app != null && app.Dispatcher.CheckAccess()) return;
                var hwnd = new WindowInteropHelper(window).Handle;
                if (hwnd == IntPtr.Zero) return;
                var owner = GetProp(hwnd, PendingShow);
                if (owner != IntPtr.Zero && StockFrame.Candidate(window)) NotifyReady(hwnd, owner, window);
            }
            catch { /* Native before-show fallback remains available. */ }
        }

        // EnsureHandle can leave RootVisual unset until Show. Only the
        // synchronous layout-ready call may resolve that exact hidden HWND.
        [ThreadStatic] internal static Window PreparingRibbon;
        static Window LayoutWindow(HwndSource source)
        {
            if (source == null) return null;
            var target = PreparingRibbon;
            if (source.RootVisual == null && target != null && new WindowInteropHelper(target).Handle == source.Handle)
                return target;
            return source.RootVisual as Window;
        }

        static void ConnectRibbon(DependencyObject part, Window target, Panel root)
        {
            var presenter = part as ContentPresenter;
            if (presenter != null && presenter.Content == root)
            {
                presenter.ApplyTemplate();
                return;
            }
            for (int i = 0; i < VisualTreeHelper.GetChildrenCount(part); ++i)
            {
                var child = VisualTreeHelper.GetChild(part, i) as FrameworkElement;
                if (child != null && child.TemplatedParent == target)
                    ConnectRibbon(child, target, root);
            }
        }

        static void PrepareRibbon(IntPtr hwnd, IntPtr owner, Window target)
        {
            try
            {
                var source = HwndSource.FromHwnd(hwnd);
                if (PreparingRibbon != null || source == null || source.RootVisual != null || target.IsLoaded || IsWindowVisible(hwnd) ||
                    new WindowInteropHelper(target).Handle != hwnd || GetProp(hwnd, PendingShow) != owner ||
                    GetProp(hwnd, Request) != owner) return;
                var root = target.Content as Panel;
                if (root == null) return;
                var ribbon = RibbonTitle.FirstRibbon(root);
                if (ribbon == null) return;
                // Leave the query hook in place while content is missing. Once
                // ready, disarm it before ApplyTemplate can reenter WM_GETOBJECT.
                EndRibbonQuery(hwnd, owner, false);
                target.ApplyTemplate();
                ConnectRibbon(target, target, root);
                if (!target.IsAncestorOf(root)) return;
                ribbon.ApplyTemplate();
                // Template callbacks can show, replace or close the window.
                if (source.IsDisposed || source.RootVisual != null || IsWindowVisible(hwnd) ||
                    target.Content != root || ribbon.Parent != root || !target.IsAncestorOf(ribbon) ||
                    GetProp(hwnd, PendingShow) != owner || GetProp(hwnd, Request) != owner) return;
                PreparingRibbon = target;
                try
                {
                    if (RibbonTitle.Read(target) != null)
                        SendMessage(hwnd, LayoutReady, owner, IntPtr.Zero);
                }
                finally { PreparingRibbon = null; }
            }
            catch { /* Loaded and the native show path still check the final template. */ }
        }

        // An earlier SourceInitialized handler can pump synchronous accessibility
        // calls without dispatching Loaded. Finish the pending layout before the
        // client can cache the default title provider for this hidden HWND.
        delegate IntPtr RibbonProc(IntPtr hwnd, uint message, IntPtr w, IntPtr l, IntPtr id, IntPtr data);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern bool SetWindowSubclass(IntPtr hwnd, RibbonProc proc, IntPtr id, IntPtr data);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern bool RemoveWindowSubclass(IntPtr hwnd, RibbonProc proc, IntPtr id);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern IntPtr DefSubclassProc(IntPtr hwnd, uint message, IntPtr w, IntPtr l);
        static readonly RibbonProc pendingRibbon = RibbonQuery;
        // A legacy UIA client also reads GetTitleBarInfo directly. Keep
        // only the saved frame bit for a queried hidden HWND awaiting its row.
        [ThreadStatic] static Dictionary<IntPtr, NativeCaptionAccess> emptyRibbons;
        static void EndRibbonQuery(IntPtr hwnd, IntPtr owner, bool destroying)
        {
            if (!RemoveWindowSubclass(hwnd, pendingRibbon, owner)) return;
            NativeCaptionAccess caption;
            if (emptyRibbons == null || !emptyRibbons.TryGetValue(hwnd, out caption)) return;
            emptyRibbons.Remove(hwnd);
            if (!destroying) caption.Sync(hwnd, false);
        }

        // A body may arrive before the Ribbon. Only reserve the original
        // layouts that can still accept a full first row without displacing
        // an existing header. Do not create a visual root or move the body.
        static bool WaitingForRibbon(object content)
        {
            if (content == null) return true;
            var grid = content as Grid;
            if (grid != null)
            {
                if (grid.RowDefinitions.Count < 2) return false;
                foreach (UIElement child in grid.Children)
                    if (Grid.GetRow(child) == 0 && child.Visibility != Visibility.Collapsed) return false;
                return true;
            }
            var dock = content as DockPanel;
            if (dock == null || !dock.LastChildFill || dock.Children.Count == 0) return false;
            for (int i = 0; i < dock.Children.Count - 1; ++i)
            {
                var child = dock.Children[i];
                if (child.Visibility != Visibility.Collapsed && DockPanel.GetDock(child) != Dock.Bottom)
                    return false;
            }
            return !RibbonTitle.IsRibbon(dock.Children[dock.Children.Count - 1]);
        }

        static IntPtr PendingRibbonQuery(IntPtr hwnd, IntPtr owner, IntPtr w, IntPtr l)
        {
            int id = unchecked((int)l.ToInt64());
            if (id != AutomationInteropProvider.RootObjectId && id != -2) return IntPtr.Zero;
            var source = HwndSource.FromHwnd(hwnd);
            if (source == null || source.IsDisposed || source.RootVisual != null) return IntPtr.Zero;

            if (emptyRibbons == null) emptyRibbons = new Dictionary<IntPtr, NativeCaptionAccess>();
            NativeCaptionAccess caption;
            if (!emptyRibbons.TryGetValue(hwnd, out caption))
            {
                // AttachAtShow was installed after discovery and consumes
                // Detach and LayoutReady. Restore the frame before it runs.
                if (!RemoveWindowSubclass(hwnd, pendingRibbon, owner) ||
                    !SetWindowSubclass(hwnd, pendingRibbon, owner, IntPtr.Zero)) return IntPtr.Zero;
                emptyRibbons.Add(hwnd, caption = new NativeCaptionAccess());
            }
            caption.Sync(hwnd, true);
            if (id == AutomationInteropProvider.RootObjectId) return Lease.HiddenRibbonRoot(hwnd, w, l);
            var title = caption.Respond(hwnd, w);
            return title.ToInt64() > 0 ? title : IntPtr.Zero;
        }

        static IntPtr RibbonQuery(IntPtr hwnd, uint message, IntPtr w, IntPtr l, IntPtr owner, IntPtr data)
        {
            // AttachAtShow consumes the pending properties on show or cancellation.
            // Don't keep a managed callback on the visible window.
            if (message == 0x0082 || (message == Detach && w == owner) ||
                (message == LayoutReady && w == owner) || (message == 0x0018 && w != IntPtr.Zero) ||
                (message == 0x0046 && l != IntPtr.Zero &&
                 (Marshal.ReadInt32(l, 2 * IntPtr.Size + 4 * sizeof(int)) & 0x40) != 0) ||
                ((message == 0x0047 || message == 0x003D) &&
                 (GetProp(hwnd, PendingShow) != owner || GetProp(hwnd, Request) != owner)))
                EndRibbonQuery(hwnd, owner, message == 0x0082);
            else if (message == 0x007C && emptyRibbons != null)
            {
                NativeCaptionAccess active;
                if (emptyRibbons.TryGetValue(hwnd, out active)) active.GuardRefresh(w, l);
            }
            else if (message == 0x003D)
            {
                try
                {
                    var app = Application.Current;
                    if (app != null && app.Dispatcher.CheckAccess())
                        foreach (Window candidate in app.Windows)
                        {
                            if (!candidate.Dispatcher.CheckAccess() || !RibbonTitle.IsWindow(candidate) ||
                                new WindowInteropHelper(candidate).Handle != hwnd) continue;
                            if (!WaitingForRibbon(candidate.Content)) PrepareRibbon(hwnd, owner, candidate);
                            else if (!candidate.IsLoaded && !IsWindowVisible(hwnd))
                            {
                                var result = PendingRibbonQuery(hwnd, owner, w, l);
                                if (result != IntPtr.Zero) return result;
                            }
                            break;
                        }
                }
                catch { /* SourceInitialized still checks the completed template. */ }
            }
            return DefSubclassProc(hwnd, message, w, l);
        }

        static void ObserveRibbonSources(IntPtr hwnd, IntPtr owner, List<Window> candidates)
        {
            EventHandler initialized = null;
            initialized = (sender, args) => {
                var window = (Window)sender;
                window.SourceInitialized -= initialized;
                if (new WindowInteropHelper(window).Handle == hwnd)
                    PrepareRibbon(hwnd, owner, window);
            };
            foreach (var candidate in candidates) candidate.SourceInitialized += initialized;
            // Drop all candidate references after one retry. A matching hidden
            // HWND may receive its first Ribbon after dispatcher idle. Keep only
            // its static query callback until preparation, show or destruction.
            candidates[0].Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => {
                foreach (var candidate in candidates) candidate.SourceInitialized -= initialized;
                foreach (var candidate in candidates)
                    if (new WindowInteropHelper(candidate).Handle == hwnd && !candidate.IsLoaded &&
                        !IsWindowVisible(hwnd) && GetProp(hwnd, PendingShow) == owner && GetProp(hwnd, Request) == owner)
                    {
                        PrepareRibbon(hwnd, owner, candidate);
                        return;
                    }
                EndRibbonQuery(hwnd, owner, false);
            }));
            SetWindowSubclass(hwnd, pendingRibbon, owner, IntPtr.Zero);
        }

        static void BeforeRender(string value, Window target)
        {
            var fields = value.Split('|');
            var hwnd = new IntPtr(long.Parse(fields[0]));
            var owner = new IntPtr(long.Parse(fields[1]));
            var app = Application.Current;
            if (LayoutReady == 0 || owner == IntPtr.Zero || GetProp(hwnd, Request) != owner ||
                IsWindowVisible(hwnd) || GetProp(hwnd, PendingShow) != IntPtr.Zero ||
                (target != null && !target.Dispatcher.CheckAccess()))
                return;
            List<Window> ribbons = null;
            if (target == null)
            {
                if (app == null || !app.Dispatcher.CheckAccess())
                {
                    ObserveStandalone();
                    return;
                }
                // A RibbonWindow can install its first row in SourceInitialized
                // or immediately after EnsureHandle. An empty ribbon window must
                // not make an unrelated, already-built WPF title ambiguous.
                bool ambiguous = false;
                foreach (Window candidate in app.Windows)
                {
                    if (!candidate.Dispatcher.CheckAccess() || candidate.IsLoaded) continue;
                    var handle = new WindowInteropHelper(candidate).Handle;
                    if (handle == hwnd)
                    {
                        target = candidate;
                        ribbons = null;
                        ambiguous = false;
                        break;
                    }
                    if (handle != IntPtr.Zero) continue;
                    if (RibbonTitle.IsWindow(candidate))
                    {
                        if (ribbons == null) ribbons = new List<Window>();
                        ribbons.Add(candidate);
                    }
                    if (!DeferredWindow(candidate)) continue;
                    if (target == null) target = candidate;
                    else ambiguous = true;
                }
                if (ribbons != null) ObserveRibbonSources(hwnd, owner, ribbons);
                if (ambiguous) return;
            }
            if (ribbons == null && target != null && !target.IsLoaded && RibbonTitle.IsWindow(target))
                ObserveRibbonSources(hwnd, owner, new List<Window> { target });
            if (target == null || target.IsLoaded || !DeferredWindow(target))
                return;

            Action ready = () => NotifyReady(hwnd, owner, target);
            // SizeToContent can deliver Loaded inside the first sizing pass,
            // before LayoutUpdated. Exchange the frame while the presenter's
            // initial load is still pending.
            if (StockFrame.Candidate(target))
            {
                SizeChangedEventHandler sized = null;
                sized = (sender, args) => { target.SizeChanged -= sized; ready(); };
                target.SizeChanged += sized;
                return;
            }
            // The first measure of a UserControl can precede inheritance of
            // the view model. Loaded runs after data binding, still before
            // the first visible render. Subscribe to one event per template.
            // The stock grip template can run its first layout before the
            // Click title has inherited its CaptionHeight binding. WPF can
            // render it inside SourceInitialized, before native show.
            var content = target.Content as Panel;
            var children = content == null ? Enumerable.Empty<UIElement>() : content.Children.Cast<UIElement>();
            // PlatformUI and size-to-content docked dialogs can render inside
            // SourceInitialized, before the first LayoutUpdated notification.
            if (IconTitle.Read(target) != null || RibbonTitle.IsWindow(target) || ClickTitle.CustomFrame(target) || EmbeddedTitle.Candidate(target) ||
                children.Any(ViewTitle.Candidate) || children.Any(ClickTitle.IsDialogBar) ||
                ClickTitle.PairCandidate(target) || SearchTitle.Candidate(target) || ClickTitle.InspectBorder(target, null) != null ||
                ((content is DockPanel || target.ResizeMode == ResizeMode.CanResizeWithGrip) && children.Any(ClickTitle.Candidate)))
            {
                RoutedEventHandler loaded = null;
                loaded = (sender, args) => { target.Loaded -= loaded; ready(); };
                target.Loaded += loaded;
            }
            else
            {
                EventHandler layout = null;
                layout = (sender, args) => { target.LayoutUpdated -= layout; ready(); };
                target.LayoutUpdated += layout;
            }
        }

        // A native WPF host can present a Page directly, with no Window
        // object. Only use an existing top drag surface and an unambiguous
        // window-close button. Leave navigation and body actions untouched.
        sealed class PageCaption
        {
            readonly HwndSource source;
            readonly IntPtr hwnd;
            readonly Page page;
            readonly Grid grid;
            readonly FrameworkElement drag;
            readonly Button close;
            readonly StackPanel strip = new StackPanel {
                Style = null, Orientation = Orientation.Horizontal, FlowDirection = FlowDirection.LeftToRight,
                VerticalAlignment = VerticalAlignment.Top, HorizontalAlignment = HorizontalAlignment.Left,
                Margin = new Thickness(LeadingInset, 0, 0, 0)
            };
            readonly List<CaptionPropertySuppression> saved = new List<CaptionPropertySuppression>();
            readonly ManagedRestore restore;
            OwnerProcess process;
            RegisteredWaitHandle wait;
            bool stopped, editing, published, waiting, paused;
            DispatcherOperation resume;
            readonly NativeCaptionAccess native = new NativeCaptionAccess();
            const string Original = "Macdows.WindowStyler.OriginalTitle.v1";
            const string LeaseKey = "Macdows.WindowStyler.OwnerLease.v1";
            IntPtr controller, identity, adapterId;
            uint ownerPid;
            DispatcherTimer deadline;

            [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr window, int index);
            [StructLayout(LayoutKind.Sequential)]
            struct Bounds { public int Left, Top, Right, Bottom; }
            [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int key, out Bounds r, int size);

            PageCaption(HwndSource host, Page target, Grid root, FrameworkElement handle, Button command)
            {
                source = host;
                hwnd = host.Handle;
                page = target;
                grid = root;
                drag = handle;
                close = command;
                restore = new ManagedRestore(Stop);
            }

            static bool Named(FrameworkElement element, string action)
            {
                string name = element.Name.Replace("_", "");
                return name.IndexOf("window" + action, StringComparison.OrdinalIgnoreCase) >= 0 ||
                    name.IndexOf(action + "window", StringComparison.OrdinalIgnoreCase) >= 0;
            }

            [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hwnd, out Bounds rect);
            [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out Bounds rect);
            [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr hwnd);

            static bool Bare(HwndSource host)
            {
                return BareFrame(host, false);
            }

            static bool BareFrame(HwndSource host, bool retired)
            {
                // A per-pixel HwndSource created as an overlapped window can carry
                // WS_CAPTION even though USER32 reserves no non-client row.
                IntPtr handle = host.Handle;
                const uint mask = 0xc0cf0000; // popup, child, caption and native command/frame bits
                uint style = (uint)GetWindowLongW(handle, -16) & mask;
                uint extended = (uint)GetWindowLongW(handle, -20);
                if ((extended & 0x08000020) != 0 || GetMenu(handle) != IntPtr.Zero) return false;
                if (style == 0x80000000) return !retired;
                if (style != (retired ? 0x00800000u : 0x00c00000u) ||
                    (extended & 0x80400) != 0x80000 || !host.UsesPerPixelOpacity)
                    return false;
                Bounds client, outer, buttons;
                if (!GetClientRect(handle, out client) || !GetWindowRect(handle, out outer) ||
                    client.Right <= 0 || client.Bottom <= 0 ||
                    client.Right != outer.Right - outer.Left || client.Bottom != outer.Bottom - outer.Top)
                    return false;
                // No system menu or native command styles. An actual DWM
                // button rectangle still takes precedence over the Page.
                return DwmGetWindowAttribute(handle, 5, out buttons, 16) < 0 ||
                    buttons.Right <= buttons.Left || buttons.Bottom <= buttons.Top;
            }

            public static PageCaption Read(HwndSource host, bool allowEarly = false)
            {
                var target = host == null ? null : host.RootVisual as Page;
                var root = target == null ? null : target.Content as Grid;
                if (root == null || (!target.IsLoaded && !allowEarly) || !Bare(host) ||
                    root.ColumnDefinitions.Count > 1 || root.Children.Count < 3) return null;
                Button command = null;
                FrameworkElement handle = null;
                foreach (UIElement child in root.Children)
                {
                    var button = child as Button;
                    if (button != null && Named(button, "close"))
                    {
                        if (command != null || button.Visibility != Visibility.Visible || !button.IsHitTestVisible ||
                            button.IsDefault || button.IsCancel || button.Command != null) return null;
                        command = button;
                    }
                    var rect = child as System.Windows.Shapes.Rectangle;
                    if (rect != null && (Named(rect, "move") || Named(rect, "drag")))
                    {
                        if (handle != null) return null;
                        handle = rect;
                    }
                }
                if (handle == null || command == null) return null;
                var result = new PageCaption(host, target, root, handle, command);
                if (!target.IsLoaded) return result;
                return command.IsVisible && result.Fits() ? result : null;
            }

            bool Fits(bool checkFrame = true)
            {
                if (stopped || source.IsDisposed || source.RootVisual != page || page.Content != grid ||
                    (checkFrame && !BareFrame(source, native.RetiredFrame)) || grid.ColumnDefinitions.Count > 1 ||
                    close.IsDefault || close.IsCancel ||
                    !grid.IsVisible ||
                    !drag.IsVisible || !drag.IsHitTestVisible || drag.Parent != grid || close.Parent != grid ||
                    !Named(close, "close") || !(Named(drag, "move") || Named(drag, "drag")) ||
                    close.Command != null || drag.ActualHeight < WpfLight.Diameter ||
                    drag.ActualWidth <= LeadingInset + 3 * LightButtonWidth + SystemParameters.MinimumHorizontalDragDistance ||
                    close.ActualWidth <= 0 || close.ActualHeight <= 0) return false;
                Point origin = drag.TranslatePoint(new Point(), grid);
                Point end = close.TranslatePoint(new Point(), grid);
                if (Math.Abs(origin.X) > 1 || Math.Abs(origin.Y) > 1 ||
                    end.X < drag.ActualWidth - 1 || end.Y < 0 || end.Y >= drag.ActualHeight ||
                    drag.ActualHeight > grid.ActualHeight || end.X + close.ActualWidth > grid.ActualWidth + 1 ||
                    grid.ActualWidth - end.X - close.ActualWidth > close.ActualWidth) return false;
                bool mirrored = grid.FlowDirection == FlowDirection.RightToLeft;
                var leading = new Point(mirrored ? grid.ActualWidth : 0, 0);
                Point offset = grid.TranslatePoint(leading, page);
                double edge = page.FlowDirection == FlowDirection.RightToLeft ? page.ActualWidth : 0;
                if (Math.Abs(offset.X - edge) > 1 || Math.Abs(offset.Y) > 1) return false;
                if (checkFrame)
                {
                    Bounds frame;
                    Point corner = grid.PointToScreen(leading);
                    if (DwmGetWindowAttribute(hwnd, 9, out frame, 16) < 0 ||
                        Math.Abs(corner.X - frame.Left) > 1 || Math.Abs(corner.Y - frame.Top) > 1) return false;
                }
                double width = LeadingInset + 3 * LightButtonWidth;
                var seats = new Rect(mirrored ? grid.ActualWidth - width : 0, 0, width, drag.ActualHeight);
                foreach (UIElement item in grid.Children)
                {
                    if (item == drag || item == close || item == strip || !item.IsVisible) continue;
                    var bounds = item.TransformToAncestor(grid).TransformBounds(new Rect(item.RenderSize));
                    bounds.Intersect(seats);
                    if (!bounds.IsEmpty && bounds.Width > 0 && bounds.Height > 0) return false;
                }
                return true;
            }

            public int Attach(IntPtr owner, IntPtr adapter)
            {
                if (GetProp(hwnd, Owner) != IntPtr.Zero) return 183;
                uint pid;
                if (GetWindowThreadProcessId(owner, out pid) == 0) return 5;
                IntPtr handle = OpenProcess(0x100000, false, pid);
                if (handle == IntPtr.Zero) return 5;
                process = new OwnerProcess(handle);
                editing = true;
                try
                {
                    source.Disposed += Disposed;
                    source.AddHook(Hook);
                    controller = owner;
                    ownerPid = pid;
                    adapterId = adapter;
                    waiting = !page.IsLoaded;
                    if (GetProp(hwnd, Original) != IntPtr.Zero || GetProp(hwnd, LeaseKey) != IntPtr.Zero)
                        return Unsupported;
                    if (!SetProp(hwnd, Owner, owner)) return 5;
                    published = true;
                    if (!SetProp(hwnd, Adapter, adapter) || !restore.Publish(hwnd, owner)) return 5;
                    identity = GetProp(hwnd, LeaseKey);
                    if (waiting)
                    {
                        // A visible HwndSource can receive its final request while the
                        // first Page is still being arranged. Leave the host untouched
                        // until its Loaded event and bound the lease even if it never fires.
                        if (!SetProp(hwnd, Original, new IntPtr(2))) return 5;
                        PresentationSource.AddSourceChangedHandler(page, ChangedSource);
                        page.Loaded += Ready;
                        deadline = new DispatcherTimer { Interval = TimeSpan.FromSeconds(2) };
                        deadline.Tick += Expire;
                        deadline.Start();
                    }
                    else if (!Install()) return Unsupported;
                    wait = ThreadPool.RegisterWaitForSingleObject(process, (state, timedOut) =>
                        source.Dispatcher.BeginInvoke(new Action(() => restore.Request(editing))), null, Timeout.Infinite, true);
                    return 0;
                }
                finally
                {
                    editing = false;
                    if (wait == null) Stop();
                    else restore.EndEdit();
                }
            }

            void CancelReady()
            {
                if (!waiting) return;
                PresentationSource.RemoveSourceChangedHandler(page, ChangedSource);
                page.Loaded -= Ready;
                if (deadline == null) return;
                deadline.Stop();
                deadline.Tick -= Expire;
                deadline = null;
            }

            void ChangedSource(object sender, SourceChangedEventArgs args)
            {
                if (waiting && args.NewSource != source) restore.Request(editing);
            }

            void Expire(object sender, EventArgs args)
            {
                if (waiting) restore.Request(editing);
            }

            bool Current()
            {
                uint pid;
                return !stopped && !source.IsDisposed && source.Handle == hwnd &&
                    GetProp(hwnd, Owner) == controller && GetProp(hwnd, Adapter) == adapterId &&
                    identity != IntPtr.Zero && GetProp(hwnd, LeaseKey) == identity &&
                    GetWindowThreadProcessId(controller, out pid) != 0 && pid == ownerPid && !process.WaitOne(0);
            }

            void Ready(object sender, RoutedEventArgs args)
            {
                if (!waiting || stopped || args.OriginalSource != page) return;
                CancelReady();
                if (editing) { restore.Request(true); return; }
                editing = true;
                bool installed = false;
                try
                {
                    if (!Current() || GetProp(hwnd, Original) != new IntPtr(2)) return;
                    var live = Read(source);
                    if (live == null || live.page != page || live.grid != grid ||
                        live.drag != drag || live.close != close || !Install()) return;
                    if (GetProp(hwnd, Original) != new IntPtr(2)) return;
                    RemoveProp(hwnd, Original);
                    waiting = false;
                    installed = true;
                }
                catch { }
                finally
                {
                    editing = false;
                    if (!installed) Stop();
                    else restore.EndEdit();
                }
            }

            bool Install()
            {
                if (!Current() || !page.IsLoaded || !Fits()) return false;
                // USER32 exposes virtual title buttons on per-pixel overlapped
                // surfaces even when the entire frame belongs to the Page.
                if ((GetWindowLongW(hwnd, -16) & 0xc00000) == 0xc00000)
                {
                    native.Sync(hwnd, true);
                    if (!native.RetiredFrame || !Fits()) return false;
                }
                strip.IsEnabled = IsWindowEnabled(hwnd);
                PlaceStrip();
                Grid.SetRowSpan(strip, Math.Max(1, grid.RowDefinitions.Count));
                Panel.SetZIndex(strip, int.MaxValue);
                for (int i = 0; i < 3; i++)
                {
                    var light = new Button { Style = null, Width = LightButtonWidth, Focusable = false,
                        Template = WpfLight.Template(Colors[i], true), IsEnabled = false };
                    light.SetValue(WpfLight.PageActiveProperty, GetActiveWindow() == hwnd);
                    AutomationProperties.SetName(light, Names[i]);
                    strip.Children.Add(light);
                }
                foreach (var property in CaptionPropertySuppression.Properties)
                    saved.Add(new CaptionPropertySuppression(close, property, true, Visibility.Hidden));
                var red = (Button)strip.Children[0];
                red.SetBinding(UIElement.IsEnabledProperty, new Binding {
                    Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty),
                    Source = close, Mode = BindingMode.OneWay });
                red.Click += Forward;
                grid.Children.Add(strip);
                grid.UpdateLayout();
                if (!Fits() || !strip.IsVisible || strip.Parent != grid || close.IsVisible ||
                    close.IsEnabled || close.IsHitTestVisible || !strip.IsArrangeValid) return false;
                if (!paused)
                {
                    page.Unloaded += Unloaded;
                    drag.Unloaded += Unloaded;
                    close.Unloaded += Unloaded;
                    WatchChildren();
                    drag.IsHitTestVisibleChanged += VisibilityChanged;
                    grid.LayoutUpdated += LayoutChanged;
                }
                strip.Unloaded += Unloaded;
                return Current() && SetProp(hwnd, Inline, new IntPtr(3));
            }

            void Forward(object sender, RoutedEventArgs args)
            {
                args.Handled = true;
                if (editing || stopped || paused || !IsWindowEnabled(hwnd) || strip.Parent != grid ||
                    strip.Children.Count != 3 || sender != strip.Children[0] ||
                    !((Button)sender).IsEnabled || !RequestedByHost(close)) return;
                if (!Fits()) { Stop(); return; }
                close.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent, close));
            }

            void PlaceStrip()
            {
                bool mirrored = grid.FlowDirection == FlowDirection.RightToLeft;
                strip.HorizontalAlignment = mirrored ? HorizontalAlignment.Right : HorizontalAlignment.Left;
                strip.Margin = mirrored ? new Thickness(0, 0, LeadingInset, 0) : new Thickness(LeadingInset, 0, 0, 0);
                strip.Height = drag.ActualHeight;
            }

            readonly HashSet<UIElement> watched = new HashSet<UIElement>();
            void WatchChildren()
            {
                // Hidden and Visible reserve the same layout slot. WPF need
                // not arrange the grid when a sibling switches between them.
                watched.RemoveWhere(Removed);
                foreach (UIElement item in grid.Children)
                    if (item != strip && watched.Add(item)) item.IsVisibleChanged += VisibilityChanged;
            }
            bool Removed(UIElement item)
            {
                if (VisualTreeHelper.GetParent(item) == grid) return false;
                item.IsVisibleChanged -= VisibilityChanged;
                return true;
            }
            void VisibilityChanged(object sender, DependencyPropertyChangedEventArgs args)
            {
                if (!editing && !stopped && !waiting) grid.InvalidateArrange();
            }

            // A sibling can move into the leading cells without changing the
            // drag handle's size. Only inspect the page after WPF arranges it.
            // No DWM calls on the ordinary layout path.
            void LayoutChanged(object sender, EventArgs args)
            {
                if (stopped || editing || waiting || !grid.IsArrangeValid) return;
                try
                {
                    WatchChildren();
                    bool available = Fits(false);
                    if (paused)
                    {
                        if (resume == null && available && close.IsVisible && close.IsHitTestVisible)
                            resume = grid.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(ResumePage));
                        return;
                    }
                    if (available)
                    {
                        if (strip.Height != drag.ActualHeight ||
                            (strip.HorizontalAlignment == HorizontalAlignment.Right) !=
                            (grid.FlowDirection == FlowDirection.RightToLeft)) PlaceStrip();
                        return;
                    }
                    if (!Current() || GetProp(hwnd, Original) != IntPtr.Zero ||
                        !SetProp(hwnd, Original, new IntPtr(2))) { Stop(); return; }
                    editing = paused = true;
                    try
                    {
                        RemoveProp(hwnd, Inline);
                        ReleaseRow();
                    }
                    finally { editing = false; restore.EndEdit(); }
                }
                catch { Stop(); }
            }

            void ResumePage()
            {
                resume = null;
                if (stopped || editing || !paused) return;
                try
                {
                    if (!Current() || GetProp(hwnd, Original) != new IntPtr(2)) { Stop(); return; }
                    if (!grid.IsArrangeValid || !Fits(false) || !close.IsVisible || !close.IsHitTestVisible) return;
                    var live = Read(source);
                    if (live == null || live.page != page || live.grid != grid ||
                        live.drag != drag || live.close != close) { Stop(); return; }
                    editing = true;
                    bool installed = false;
                    try
                    {
                        if (!Install() || GetProp(hwnd, Original) != new IntPtr(2)) return;
                        RemoveProp(hwnd, Original);
                        paused = false;
                        installed = true;
                    }
                    finally
                    {
                        editing = false;
                        if (!installed) Stop();
                        else restore.EndEdit();
                    }
                }
                catch { Stop(); }
            }
            void Disposed(object sender, EventArgs args) { restore.Request(editing); }
            void Unloaded(object sender, RoutedEventArgs args) { restore.Request(editing); }

            void Stop()
            {
                if (stopped) return;
                stopped = true;
                CancelReady();
                page.Unloaded -= Unloaded;
                drag.Unloaded -= Unloaded;
                close.Unloaded -= Unloaded;
                grid.LayoutUpdated -= LayoutChanged;
                drag.IsHitTestVisibleChanged -= VisibilityChanged;
                foreach (var item in watched) item.IsVisibleChanged -= VisibilityChanged;
                watched.Clear();
                if (resume != null) { resume.Abort(); resume = null; }
                source.Disposed -= Disposed;
                if (!source.IsDisposed) source.RemoveHook(Hook);
                if (wait != null) wait.Unregister(null);
                process.Dispose();
                if (published)
                {
                    bool ours = GetProp(hwnd, Owner) == controller && GetProp(hwnd, LeaseKey) == identity;
                    restore.Unpublish();
                    if (ours)
                    {
                        if ((waiting || paused) && GetProp(hwnd, Original) == new IntPtr(2)) RemoveProp(hwnd, Original);
                        foreach (string property in new[] { Owner, Inline, Adapter, AttachTiming, SynchronousStartup })
                            RemoveProp(hwnd, property);
                    }
                }
                ReleaseRow();
            }

            void ReleaseRow()
            {
                strip.Unloaded -= Unloaded;
                if (strip.Children.Count > 0)
                {
                    var red = (Button)strip.Children[0];
                    red.Click -= Forward;
                    BindingOperations.ClearBinding(red, UIElement.IsEnabledProperty);
                }
                if (strip.Parent == grid) grid.Children.Remove(strip);
                strip.Children.Clear();
                foreach (var property in saved) property.Restore();
                saved.Clear();
                if (native.RetiredFrame && !source.IsDisposed && source.Handle == hwnd)
                    native.Sync(hwnd, false);
            }

            IntPtr Hook(IntPtr h, int message, IntPtr w, IntPtr l, ref bool handled)
            {
                uint id = unchecked((uint)message);
                if (id == 0x007D && !BareFrame(source, native.RetiredFrame)) restore.Request(editing);
                if (stopped) return IntPtr.Zero;
                if (native.RetiredFrame && !editing && !waiting)
                {
                    if (id == 0x033F && l != IntPtr.Zero && Marshal.ReadInt32(l) == 140)
                    {
                        var result = DefWindowProcW(hwnd, id, w, l);
                        handled = true;
                        return native.AfterCaption(hwnd, id, w, l, result);
                    }
                    if (id == 0x003D && unchecked((int)l.ToInt64()) == -2)
                    {
                        try
                        {
                            var result = native.Respond(hwnd, w);
                            if (result.ToInt64() > 0) { handled = true; return result; }
                        }
                        catch (Exception) { }
                        return IntPtr.Zero;
                    }
                }
                if (id == 0x000A) strip.IsEnabled = w != IntPtr.Zero;
                if (id == 6 || id == 0x001F || (id == 0x000A && w == IntPtr.Zero))
                {
                    bool active = id == 6 && (w.ToInt64() & 0xffff) != 0;
                    foreach (Button lamp in strip.Children)
                    {
                        if (id == 6) lamp.SetValue(WpfLight.PageActiveProperty, active);
                        if (!active && lamp.IsMouseCaptured) lamp.ReleaseMouseCapture();
                    }
                }
                if (id != Query && id != Detach && id != ManagedRestore.Queued && id != Diagnostics)
                    return IntPtr.Zero;
                handled = true;
                if (id == Query) return new IntPtr(Ack);
                if (id != Diagnostics) return restore.Receive(id == ManagedRestore.Queued, w, l, editing);
                if (waiting || paused) return IntPtr.Zero;
                int key = unchecked((int)w.ToInt64()), index = unchecked((int)l.ToInt64());
                if (key == 13) return new IntPtr(3);
                if (key == 12) return new IntPtr(close.IsVisible ? 1 : 0);
                if (key == 15) return new IntPtr(close.IsEnabled || close.IsHitTestVisible ? 1 : 0);
                if (strip.IsVisible && strip.IsArrangeValid && strip.Children.Count == 3)
                {
                    if (key == 9 || key == 10)
                    {
                        var scale = source.CompositionTarget.TransformToDevice;
                        return new IntPtr((int)Math.Round(key == 9 ? strip.ActualWidth * scale.M11 :
                            strip.ActualHeight * scale.M22));
                    }
                    if (key == 28) return new IntPtr(strip.Children[0].IsEnabled ? 1 : 0);
                    if ((key == 16 || key == 17) && index >= 0 && index < 3)
                    {
                        var b = (Button)strip.Children[index];
                        var center = b.PointToScreen(new Point(b.ActualWidth / 2, b.ActualHeight / 2));
                        return new IntPtr((int)Math.Round(key == 16 ? center.X : center.Y));
                    }
                }
                return IntPtr.Zero;
            }
        }

        public static int Probe(string value)
        {
            try
            {
                var source = Source(value);
                if (source != null && !source.Dispatcher.CheckAccess())
                    return Unsupported;
                var window = LayoutWindow(source);
                if (window == null && PageCaption.Read(source) != null) return 0;
                if (window != null && FindTitle(window, FindRow(window)) != null)
                    return 0;
                BeforeRender(value, window);
            }
            catch { }
            return Unsupported;
        }

        sealed class OwnerProcess : WaitHandle
        {
            public OwnerProcess(IntPtr handle) { SafeWaitHandle = new SafeWaitHandle(handle, true); }
        }

        static bool RequestedByHost(UIElement original)
        {
            // A local false can replace the forced false without raising
            // IsEnabledChanged. Recheck at input, including automation, so
            // this can never dispatch the now-disabled command.
            var requested = CaptionPropertySuppression.RequestedEnabledProperty;
            var local = original.ReadLocalValue(UIElement.IsEnabledProperty);
            if (local is bool && !(bool)local &&
                !DependencyPropertyHelper.GetValueSource(original, UIElement.IsEnabledProperty).IsCurrent)
            {
                if (BindingOperations.IsDataBound(original, requested))
                    BindingOperations.ClearBinding(original, requested);
                original.SetValue(requested, false);
                return false;
            }
            return (bool)original.GetValue(requested);
        }

        // Hidden may reserve space in the application's own layout. In the
        // leading column only visible commands and their trailing gap count.
        sealed class VisibleCommands : IMultiValueConverter
        {
            static readonly VisibleCommands instance = new VisibleCommands();

            public static MultiBinding Bind(DependencyProperty property, params UIElement[] sources)
            {
                var binding = new MultiBinding { Mode = BindingMode.OneWay, Converter = instance };
                foreach (var source in sources)
                    binding.Bindings.Add(new Binding {
                        Path = new PropertyPath(property), Source = source, Mode = BindingMode.OneWay
                    });
                return binding;
            }

            public object Convert(object[] values, Type type, object parameter, System.Globalization.CultureInfo culture)
            {
                bool any = Array.IndexOf(values, Visibility.Visible) >= 0;
                if (type == typeof(Thickness)) return any ? parameter : new Thickness();
                return any ? Visibility.Visible : Visibility.Collapsed;
            }

            public object[] ConvertBack(object value, Type[] types, object parameter, System.Globalization.CultureInfo culture)
            {
                throw new NotSupportedException();
            }
        }

        sealed class CaptionLight : Button
        {
            public ButtonBase Original;
            public RibbonTitle Ribbon;
            public Panel Group, TitleRow;
            public ICommand SourceCommand;
            public int Role;
            public ImageTitle Image;
            public TitleColumns Columns;
            public ClickTitle ClickRow;
            public GroupTitle Grouped;
            public Lease StockOwner;
            public IconTitle Icons;

            Delegate iconPress;
            bool startingInput, releasingInput;

            // ButtonBase may clear IsPressed before OnClick. A release must
            // use the subscription present at press time. Enter and automation
            // activate immediately without a corresponding release.
            protected override void OnMouseLeftButtonDown(MouseButtonEventArgs e)
            {
                if (Icons != null && !IsMouseCaptured) iconPress = Icons.Route(Role);
                startingInput = true;
                try { base.OnMouseLeftButtonDown(e); }
                finally { startingInput = false; }
            }

            protected override void OnMouseLeftButtonUp(MouseButtonEventArgs e)
            {
                releasingInput = true;
                try { base.OnMouseLeftButtonUp(e); }
                finally { releasingInput = false; if (!IsPressed) iconPress = null; }
            }

            protected override void OnKeyDown(KeyEventArgs e)
            {
                if (Icons != null && e.Key == Key.Space && !e.IsRepeat) iconPress = Icons.Route(Role);
                startingInput = true;
                try { base.OnKeyDown(e); }
                finally { startingInput = false; }
            }

            protected override void OnKeyUp(KeyEventArgs e)
            {
                if (e.Key != Key.Space) { base.OnKeyUp(e); return; }
                releasingInput = true;
                try { base.OnKeyUp(e); }
                finally { releasingInput = false; if (!IsPressed) iconPress = null; }
            }

            // Equality at the end of a routed event misses a target which
            // changed and returned inside a Click or CanExecute handler.
            uint routeVersion;

            // A native popup can take capture during a Space press even
            // when WPF never assigned Mouse.Captured to this button.
            // Ignore ButtonBase acquiring capture on down or releasing
            // its own capture before a normal Click.
            public void CaptureChanged()
            {
                if (!startingInput && !releasingInput && IsPressed) CancelPress(false);
            }

            public void CancelPress(bool releaseCapture = true)
            {
                unchecked { ++routeVersion; }
                iconPress = null;
                if (IsPressed) IsPressed = false;
                if (releaseCapture && IsMouseCaptured) ReleaseMouseCapture();
            }

            protected override void OnPropertyChanged(DependencyPropertyChangedEventArgs e)
            {
                base.OnPropertyChanged(e);
                if (e.Property == CommandProperty || e.Property == CommandTargetProperty ||
                    e.Property == CommandParameterProperty ||
                    ((e.Property == IsVisibleProperty || e.Property == IsEnabledProperty ||
                      e.Property == IsHitTestVisibleProperty) && !(bool)e.NewValue))
                    CancelPress();
            }

            bool CurrentRoute()
            {
                // A role, its parent or the route target can change before
                // the queued DataBind pass. Never route to a former owner.
                if (Ribbon != null) return Original == Ribbon.Caption(Role);
                if (Grouped != null)
                {
                    var owner = Window.GetWindow(this);
                    var stack = Parent as StackPanel;
                    var slot = stack == null ? null : stack.Parent as Border;
                    if (owner == null || slot == null || !Grouped.Current(slot) ||
                        (!Grouped.Solo && (Columns == null || !Columns.Matches()))) return false;
                    int active = Role == 2 && !Grouped.Paired && owner.WindowState == WindowState.Maximized ? 3 : Role;
                    return active < Grouped.Buttons.Length && Original != null && Original == Grouped.Buttons[active] && Grouped.Available(Original) && Command == Original.Command &&
                        CommandTarget == (Original.CommandTarget ?? Original) && Equals(CommandParameter, Original.CommandParameter) &&
                        CommandAvailable(owner.ResizeMode, Role);
                }
                // A skin may replace a Grid column before LayoutUpdated,
                // including while Click or CanExecute is running.
                if (Image != null && Image.SharedGrid)
                {
                    var panel = Parent as StackPanel;
                    var header = panel == null ? null : panel.Parent as Border;
                    return header != null && Original == Image.Close && Image.Current(header);
                }
                if ((Image == null ? TitleRow : Image.Row) is Grid && (ClickRow == null || ClickRow.UsesColumns) &&
                    (Columns == null || !Columns.Matches())) return false;
                if (Image != null) return true;
                if (ClickRow != null)
                {
                    var strip = Parent as StackPanel;
                    var holder = strip == null ? null : strip.Parent as Border;
                    return holder != null && Role < ClickRow.Buttons.Length && Original == ClickRow.Buttons[Role] &&
                        (ClickRow.Search == null || (Command != null && Command == Original.Command &&
                            CommandParameter == Original.CommandParameter && ClickRow.Search.Ready())) &&
                        ClickRow.Current(holder);
                }
                var button = Original;
                if (button == null || TitleRow == null || button.Command != SourceCommand ||
                    button.Visibility != Visibility.Collapsed || button.IsEnabled || button.IsHitTestVisible ||
                    button.Parent != (Group ?? TitleRow) || !TitleRow.IsAncestorOf(button) ||
                    !TitleRow.IsAncestorOf(this) || CommandTarget != (button.CommandTarget ?? button) ||
                    !Equals(CommandParameter, button.CommandParameter)) return false;
                var window = Window.GetWindow(this);
                var target = CommandTarget as DependencyObject;
                if (window == null || FindRow(window) != TitleRow || target == null ||
                    (target != window && Window.GetWindow(target) != window)) return false;
                var bar = UiTitle.Host(TitleRow);
                if (bar != null)
                {
                    // Help and all four caption parts share one ICommand.
                    var parts = UiTitle.Buttons(bar, TitleRow);
                    int index = Role == 2 && window.WindowState == WindowState.Maximized ? 3 : Role;
                    return parts != null && parts[index] == button && UiTitle.Allows(bar, Role) &&
                        (Role != 2 || UiTitle.Allows(bar, 3));
                }
                if (!CommandAvailable(window.ResizeMode, Role)) return false;
                var view = ViewTitle.Host(TitleRow);
                if (view != null)
                {
                    var parts = ViewTitle.Buttons(window, view, (Grid)TitleRow);
                    int index = parts != null && parts.Length == 4 && Role == 2 &&
                        window.WindowState == WindowState.Maximized ? 3 : Role;
                    return parts != null && index < parts.Length && parts[index] == button;
                }
                return (Group == null || Group == TitleRow || CaptionGroup(Group) != null) &&
                    Command == (Role == 2 && window.WindowState == WindowState.Maximized
                        ? SystemCommands.RestoreWindowCommand : Commands[Role]);
            }

            bool CheckEnablement()
            {
                if (Ribbon != null)
                    return IsVisible && Ribbon.Current() && (Original == null || (RibbonTitle.AllowsInput(Original) && Original.Parent is UIElement &&
                        ((UIElement)Original.Parent).IsEnabled && RequestedByHost(Original)));
                if (Original == null || (Original.Parent is Panel && !((Panel)Original.Parent).IsEnabled))
                    return false;
                // A data context can switch before the queued layout rebind.
                // Do not deliver that click to the previous view model.
                if (!(Command is RoutedCommand) && (Command != Original.Command || Original.Parent != Group))
                    return false;
                return RequestedByHost(Original);
            }

            protected override void OnMouseEnter(MouseEventArgs e)
            {
                CheckEnablement();
                base.OnMouseEnter(e);
            }

            bool StillCurrent(ButtonBase original, RibbonTitle ribbon, TitleColumns slot, ICommand command,
                              IInputElement target, object parameter)
            {
                return IsEnabled && Original == original && Ribbon == ribbon && (ribbon == null || ribbon.SameRows()) &&
                    Columns == slot && Command == command &&
                    CommandTarget == target && ReferenceEquals(CommandParameter, parameter) &&
                    CurrentRoute() && CheckEnablement();
            }

            protected override void OnClick()
            {
                uint input = routeVersion;
                if (Icons != null) { if (IsEnabled) Icons.Invoke(Role, releasingInput, iconPress); return; }
                if (StockOwner != null) { StockOwner.StockClick(this); return; }
                if (Ribbon != null && !Ribbon.PrepareInput()) return;
                if (!IsEnabled || !CurrentRoute() || !CheckEnablement() || routeVersion != input) return;
                if (ClickRow != null && ClickRow.Search == null)
                {
                    var path = ClickRow;
                    var button = Original;
                    var toggle = button as ToggleButton;
                    if (toggle != null)
                    {
                        // ToggleButton changes its state before raising Click. A
                        // Checked handler can replace the title synchronously.
                        toggle.SetCurrentValue(ToggleButton.IsCheckedProperty, toggle.IsChecked != true);
                        if (ClickRow != path || Original != button || !CurrentRoute() || !CheckEnablement() ||
                            routeVersion != input) return;
                    }
                    button.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent, button));
                    return;
                }
                if (Image != null)
                {
                    var strip = Parent as StackPanel;
                    var holder = strip == null ? null : strip.Parent as Border;
                    if (holder != null && Image.Current(holder) && Original == Image.Close)
                        Original.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent, Original));
                    return;
                }
                // ButtonBase normally executes whatever command is bound AFTER
                // Click bubbles. Both Click and CanExecute may rebuild a title
                // synchronously. Keep the event, but never hand off its input.
                var original = Original;
                var ribbon = Ribbon;
                var slot = Columns;
                var command = Command;
                var target = CommandTarget;
                var parameter = CommandParameter;
                if (AutomationPeer.ListenerExists(AutomationEvents.InvokePatternOnInvoked))
                {
                    var peer = UIElementAutomationPeer.CreatePeerForElement(this);
                    if (peer != null) peer.RaiseAutomationEvent(AutomationEvents.InvokePatternOnInvoked);
                }
                if (routeVersion != input) return;
                var sender = ClickRow != null ? original : this;
                sender.RaiseEvent(new RoutedEventArgs(ClickEvent, sender));
                if (command == null || !StillCurrent(original, ribbon, slot, command, target, parameter) ||
                    routeVersion != input) return;
                var routed = command as RoutedCommand;
                bool allowed = routed == null ? command.CanExecute(parameter) : routed.CanExecute(parameter, target ?? this);
                if (!allowed || !StillCurrent(original, ribbon, slot, command, target, parameter) ||
                    routeVersion != input) return;
                if (routed == null) command.Execute(parameter);
                else routed.Execute(parameter, target ?? this);
            }
        }

        // A column shift must never feed back into an application's model.
        // Keep command targets, editors and menus under their original parent.
        sealed class TitleColumns
        {
            readonly Grid grid;
            readonly UIElement[] fullRows;
            readonly Border lights;
            // A global ColumnDefinition style can cap the new edge column
            // or turn the previously implicit star column into a fixed one.
            readonly ColumnDefinition light = new ColumnDefinition { Style = null, Width = GridLength.Auto };
            readonly ColumnDefinition implicitContent = new ColumnDefinition { Style = null };
            readonly Dictionary<UIElement, int> shifted = new Dictionary<UIElement, int>();
            readonly bool rtl;
            int count;

            // Keep the source binding on the same element and with the same
            // integer target type. The displayed column is a read-only view.
            // SetCurrentValue alone loses an update when its temporary value
            // equals the next value supplied by the binding.
            static readonly DependencyProperty SourceColumn = DependencyProperty.RegisterAttached(
                "SourceColumn", typeof(int), typeof(TitleColumns), new PropertyMetadata(0),
                value => (int)value >= 0);

            sealed class ColumnView : IValueConverter
            {
                internal static readonly ColumnView Instance = new ColumnView();
                public object Convert(object value, Type target, object parameter, System.Globalization.CultureInfo culture)
                {
                    int column = (int)value;
                    return column == int.MaxValue ? column : column + 1;
                }
                public object ConvertBack(object value, Type target, object parameter, System.Globalization.CultureInfo culture)
                {
                    return Binding.DoNothing;
                }
            }

            sealed class ColumnBinding
            {
                internal readonly BindingBase Original;
                internal readonly Binding View = new Binding
                {
                    RelativeSource = RelativeSource.Self, Path = new PropertyPath(SourceColumn),
                    Mode = BindingMode.OneWay, Converter = ColumnView.Instance
                };

                internal ColumnBinding(BindingBase binding) { Original = binding; }
            }
            readonly Dictionary<UIElement, ColumnBinding> bound = new Dictionary<UIElement, ColumnBinding>();

            // Grid.Column defaults to OneWay. Inspect every child, including
            // inactive fallback bindings, so a later source switch cannot turn
            // a temporary layout value into a write to the application model.
            static bool ReadOnlyMode(BindingMode mode)
            {
                return mode == BindingMode.Default || mode == BindingMode.OneWay || mode == BindingMode.OneTime;
            }

            static bool CanShift(BindingBase value)
            {
                var single = value as Binding;
                if (single != null)
                    return ReadOnlyMode(single.Mode);
                var multi = value as MultiBinding;
                if (multi != null)
                    return ReadOnlyMode(multi.Mode) && multi.Bindings.Count > 0 && multi.Bindings.All(CanShift);
                var priority = value as PriorityBinding;
                return priority != null && priority.Bindings.Count > 0 && priority.Bindings.All(CanShift);
            }

            // WPF clips excessive column indices and spans to the last cell.
            // Appending a column to an RTL grid changes that cell. Never let
            // an existing editor, menu or command expand into the new column.
            public static bool Fits(Grid grid, UIElement strip = null)
            {
                return grid.FlowDirection != FlowDirection.RightToLeft || FitsBeforeEdge(grid, strip);
            }

            static bool FitsBeforeEdge(Grid grid, UIElement strip)
            {
                int available = Math.Max(1, grid.ColumnDefinitions.Count - (strip == null ? 0 : 1));
                for (int i = 0; i < grid.Children.Count; ++i)
                {
                    var child = grid.Children[i];
                    if (child != strip && Grid.GetColumnSpan(child) > available - Grid.GetColumn(child) &&
                        !(strip != null && Grid.GetRow(child) > 0 && UiTitle.MessageBar(grid) != null))
                        return false;
                }
                return true;
            }

            // With only fixed, Auto or capped columns an RTL Grid can leave
            // free space after the last column. Give that space to the edge
            // cell, never to the hit target. Preserve any flexible editor.
            bool NeedsFlexibleEdge()
            {
                if (!rtl) return false;
                var definitions = grid.ColumnDefinitions;
                for (int i = 0; i < definitions.Count; ++i)
                {
                    var column = definitions[i];
                    if (column != light && CanFill(column))
                        return false;
                }
                return true;
            }

            // Keep writable expressions on their original properties. A skin
            // may wrap the navigation panel in Borders and single-row Grids.
            // Do not shift columns or reparent controls inside those wrappers.
            readonly ColumnDefinition existing;
            readonly Wrapper[] wrappers;
            readonly TitleColumns navigationColumns;
            readonly ColumnDefinition navigationFirst;
            public readonly Panel Host;

            static bool ClearEdge(FrameworkElement item)
            {
                return item.FlowDirection == FlowDirection.LeftToRight && item.Visibility == Visibility.Visible &&
                    item.IsEnabled && item.IsHitTestVisible && item.Opacity == 1 && item.OpacityMask == null &&
                    Unobstructed(item) && double.IsNaN(item.Width) && double.IsPositiveInfinity(item.MaxWidth) &&
                    double.IsNaN(item.Height) && double.IsPositiveInfinity(item.MaxHeight) &&
                    (item.HorizontalAlignment == HorizontalAlignment.Left ||
                     item.HorizontalAlignment == HorizontalAlignment.Stretch);
            }

            // A Grid can itself be the navigation row, without an inner
            // StackPanel. Project local read-only bindings through TitleColumns.
            // The title's writable bindings never leave their original owners.
            static bool ButtonRow(Grid panel, Border strip)
            {
                int first = strip != null && strip.Parent == panel ? 1 : 0;
                if (panel.ColumnDefinitions.Count <= first) return false;
                var edge = panel.ColumnDefinitions[first];
                if (!edge.Width.IsAuto || !double.IsPositiveInfinity(edge.MaxWidth) ||
                    edge.SharedSizeGroup != null) return false;
                bool leading = false;
                for (int i = 0; i < panel.Children.Count; ++i)
                {
                    var child = panel.Children[i];
                    if (child == strip) continue;
                    if (!(child is ButtonBase) || Grid.GetRow(child) != 0 || Grid.GetColumnSpan(child) != 1)
                        return false;
                    var value = DependencyPropertyHelper.GetValueSource(child, Grid.ColumnProperty);
                    int column = Grid.GetColumn(child);
                    if (value.IsAnimated || (first == 0 && value.IsCurrent) ||
                        column < first || column >= panel.ColumnDefinitions.Count)
                        return false;
                    // The local row uses the same projection as its outer Grid.
                    // A two-way or style-owned source must stay on the application property.
                    if (value.IsExpression && (value.BaseValueSource != BaseValueSource.Local ||
                        !CanShift(BindingOperations.GetBindingBase(child, Grid.ColumnProperty))))
                        return false;
                    if (column != first) continue;
                    if (leading) return false;
                    leading = true;
                }
                return leading;
            }

            public static Panel Navigation(UIElement item, bool validate, Border strip = null)
            {
                while (item != null)
                {
                    if (item.GetType() == typeof(Border))
                    {
                        var border = (Border)item;
                        if (validate && !ClearEdge(border)) return null;
                        item = border.Child;
                        continue;
                    }
                    if (item.GetType() != typeof(Grid)) break;
                    var nested = (Grid)item;
                    if (validate)
                    {
                        if (!ClearEdge(nested) || nested.IsItemsHost || nested.RowDefinitions.Count > 1 ||
                            nested.Name == "PART_CaptionButtons") return null;
                        if (nested.ColumnDefinitions.Count != 0)
                        {
                            var first = nested.ColumnDefinitions[0];
                            if (!first.Width.IsAuto || !double.IsPositiveInfinity(first.MaxWidth) ||
                                first.SharedSizeGroup != null) return null;
                        }
                    }
                    if (ButtonRow(nested, strip)) return nested;
                    // Implicit columns clamp every child into the first cell.
                    // Reject overlapping siblings, including spanning content.
                    item = null;
                    for (int i = 0; i < nested.Children.Count; ++i)
                    {
                        var child = nested.Children[i];
                        if (nested.ColumnDefinitions.Count > 1 && Grid.GetColumn(child) != 0) continue;
                        if (item != null || Grid.GetColumn(child) != 0 || Grid.GetColumnSpan(child) != 1)
                            return null;
                        item = child;
                    }
                }
                return item != null && (item.GetType() == typeof(StackPanel) || item.GetType() == typeof(DockPanel))
                    ? (Panel)item : null;
            }

            // A skin can keep the identical navigation panel but replace its
            // surrounding input route. Never dispatch through an obsolete row.
            public struct Wrapper
            {
                public readonly FrameworkElement Element;
                readonly ColumnDefinition first;

                static ColumnDefinition FirstColumn(FrameworkElement element)
                {
                    var nested = element as Grid;
                    return nested != null && nested.ColumnDefinitions.Count != 0 ? nested.ColumnDefinitions[0] : null;
                }

                public Wrapper(FrameworkElement element)
                {
                    Element = element;
                    first = FirstColumn(element);
                }

                public bool Current { get { return first == FirstColumn(Element); } }
            }

            public static Wrapper[] Wrappers(Panel panel, Panel row)
            {
                if (panel == null || panel.Parent == row) return Array.Empty<Wrapper>();
                var path = new List<Wrapper>();
                for (var p = panel.Parent as FrameworkElement; p != null && p != row; p = p.Parent as FrameworkElement)
                    path.Add(new Wrapper(p));
                return path.ToArray();
            }

            public static bool SameWrappers(Panel panel, Panel row, Wrapper[] path)
            {
                if (panel == null) return path.Length == 0;
                var parent = panel.Parent;
                foreach (var item in path)
                {
                    if (parent != item.Element || !item.Current) return false;
                    parent = item.Element.Parent;
                }
                return parent == row;
            }

            static Panel LeadingSlot(Grid grid, Border strip)
            {
                if (grid.FlowDirection != FlowDirection.LeftToRight || grid.ColumnDefinitions.Count < 2)
                    return null;
                var first = grid.ColumnDefinitions[0];
                if (first.SharedSizeGroup != null) return null;
                bool canGrow = first.Width.IsAuto && double.IsPositiveInfinity(first.MaxWidth);
                if (!canGrow)
                {
                    // Only reuse an empty reserved cell if its declarations can
                    // accommodate every role, even before the first measure.
                    // Star proportions alone promise no minimum on resize.
                    double needed = Commands.Length * LightButtonWidth + StripPadding.Left + StripPadding.Right;
                    if (first.MaxWidth < needed || (!first.Width.IsAuto && first.MinWidth < needed &&
                        (!first.Width.IsAbsolute || first.Width.Value < needed))) return null;
                }
                Panel slot = grid;
                for (int i = 0; i < grid.Children.Count; ++i)
                {
                    var item = grid.Children[i];
                    if (item == strip || Grid.GetColumn(item) != 0) continue;
                    // Navigation must retain room to grow with theme and text.
                    if (!canGrow || slot != grid || Grid.GetColumnSpan(item) != 1) return null;
                    var panel = Navigation(item, true, strip);
                    // A left-docked strip must never become the fill child.
                    if (panel == null || (panel is StackPanel && ((StackPanel)panel).Orientation != Orientation.Horizontal) ||
                        (panel is DockPanel && panel.Children.Count == (strip != null && strip.Parent == panel ? 1 : 0)) ||
                        panel.Name == "PART_CaptionButtons" || panel.IsItemsHost || !ClearEdge(panel))
                        return null;
                    slot = panel;
                }
                return slot;
            }

            static bool CanArrange(Grid grid, Border strip, out Panel slot)
            {
                slot = null;
                bool keepColumns = false;
                if (grid.RowDefinitions.Count > 1) return UiTitle.MessageBar(grid) != null &&
                    grid.ColumnDefinitions.Count == (strip == null || strip.Parent != grid ? 0 : 2);
                foreach (UIElement child in grid.Children)
                {
                    if (child == strip) continue;
                    var source = DependencyPropertyHelper.GetValueSource(child, Grid.ColumnProperty);
                    if (source.IsAnimated || Grid.GetColumn(child) == int.MaxValue) return false;
                    if (!source.IsExpression || grid.FlowDirection == FlowDirection.RightToLeft) continue;
                    var binding = BindingOperations.GetBindingBase(child, Grid.ColumnProperty);
                    if (binding == null) return false;
                    if (!CanShift(binding)) keepColumns = true;
                }
                if (!keepColumns) return true;
                slot = LeadingSlot(grid, strip);
                return slot != null;
            }

            public static bool Supports(Grid grid, TitleColumns current, Border inserted = null)
            {
                // On direction changes a synthetic column can temporarily
                // occupy the edge. Check again on the original definitions.
                Panel slot;
                return (current != null || Fits(grid)) &&
                    CanArrange(grid, current == null ? inserted : current.lights, out slot);
            }

            public TitleColumns(Grid grid, Border lights)
            {
                this.grid = grid;
                if (grid.RowDefinitions.Count > 1 && UiTitle.MessageBar(grid) != null)
                    fullRows = new[] { grid.Children[2], grid.Children[3] };
                this.lights = lights;
                rtl = grid.FlowDirection == FlowDirection.RightToLeft;
                Panel slot;
                if (!CanArrange(grid, lights, out slot))
                    throw new InvalidOperationException("Title no longer has a free leading slot");
                Host = slot ?? grid;
                if (slot != null) existing = grid.ColumnDefinitions[0];
                if (Host != grid)
                {
                    wrappers = Wrappers(Host, grid);
                    var buttons = Host as Grid;
                    if (buttons != null)
                    {
                        navigationFirst = buttons.ColumnDefinitions[0];
                        navigationColumns = new TitleColumns(buttons, lights);
                    }
                }
            }

            public void Insert()
            {
                var definitions = grid.ColumnDefinitions;
                if (existing != null)
                {
                    count = grid.Children.Count;
                    if (navigationColumns != null) navigationColumns.Insert();
                    if (!Matches()) throw new InvalidOperationException("Leading title slot changed during insertion");
                    return;
                }
                if (definitions.Count == 0)
                    definitions.Add(implicitContent);
                int edge = rtl ? definitions.Count : 0;
                if (NeedsFlexibleEdge())
                {
                    light.Width = new GridLength(1, GridUnitType.Star);
                    lights.HorizontalAlignment = HorizontalAlignment.Right;
                }
                definitions.Insert(edge, light);
                Grid.SetColumn(lights, edge);
                if (fullRows != null)
                    foreach (var item in fullRows) item.SetCurrentValue(Grid.ColumnSpanProperty, 2);
                count = grid.Children.Count;
                if (rtl)
                    return;
                foreach (UIElement item in grid.Children)
                {
                    if (item == lights || (fullRows != null && Grid.GetRow(item) != 0))
                        continue;
                    var binding = BindingOperations.GetBindingBase(item, Grid.ColumnProperty);
                    if (binding != null && !(binding is Binding && ((Binding)binding).Mode == BindingMode.OneTime) &&
                        DependencyPropertyHelper.GetValueSource(item, Grid.ColumnProperty).BaseValueSource == BaseValueSource.Local)
                    {
                        var slot = new ColumnBinding(binding);
                        bound.Add(item, slot);
                        BindingOperations.SetBinding(item, SourceColumn, slot.Original);
                        BindingOperations.SetBinding(item, Grid.ColumnProperty, slot.View);
                        continue;
                    }
                    int original = Grid.GetColumn(item);
                    shifted.Add(item, original);
                    item.SetCurrentValue(Grid.ColumnProperty, original + 1);
                }
            }

            public FlowDirection MountedDirection
            {
                get { return rtl ? FlowDirection.RightToLeft : FlowDirection.LeftToRight; }
            }

            public bool Matches()
            {
                return grid.FlowDirection == MountedDirection && LayoutIntact();
            }

            // Check the last installed slot independently of a pending mirror.
            public bool LayoutIntact()
            {
                var definitions = grid.ColumnDefinitions;
                int edge = rtl ? definitions.Count - 1 : 0;
                if (existing != null)
                    return grid.Children.Count == count && definitions.Count >= 2 && definitions[0] == existing &&
                        lights.Parent == Host && Host.Children.Count != 0 && Host.Children[0] == lights &&
                        (!(Host is DockPanel) || DockPanel.GetDock(lights) == Dock.Left) &&
                        Grid.GetColumn(lights) == 0 && LeadingSlot(grid, lights) == Host &&
                        (navigationColumns == null || (navigationColumns.Matches() &&
                            navigationColumns.grid.ColumnDefinitions[1] == navigationFirst)) &&
                        (Host == grid || SameWrappers(Host, grid, wrappers));
                if (grid.Children.Count != count || lights.Parent != grid ||
                    definitions.Count < 2 || definitions[edge] != light || Grid.GetColumn(lights) != edge ||
                    (rtl && !FitsBeforeEdge(grid, lights)) || (NeedsFlexibleEdge() ? !light.Width.IsStar : !light.Width.IsAuto))
                    return false;
                if (fullRows != null)
                {
                    if (UiTitle.MessageBar(grid) == null || definitions.Count != 2 ||
                        definitions[1 - edge] != implicitContent || !CanFill(implicitContent) ||
                        Grid.GetColumn(grid.Children[1]) != 1 - edge || Grid.GetColumn(grid.Children[2]) != 1 - edge ||
                        Grid.GetColumnSpan(grid.Children[1]) != 1 || Grid.GetColumnSpan(grid.Children[2]) != 1)
                        return false;
                    foreach (var item in fullRows)
                        if (VisualTreeHelper.GetParent(item) != grid || Grid.GetColumnSpan(item) != 2 ||
                            Grid.GetColumn(item) != 0) return false;
                }
                foreach (var entry in bound)
                    if (VisualTreeHelper.GetParent(entry.Key) != grid ||
                        BindingOperations.GetBinding(entry.Key, Grid.ColumnProperty) != entry.Value.View ||
                        BindingOperations.GetBindingBase(entry.Key, SourceColumn) != entry.Value.Original)
                        return false;
                foreach (var entry in shifted)
                    if (VisualTreeHelper.GetParent(entry.Key) != grid ||
                        Grid.GetColumn(entry.Key) != entry.Value + 1 ||
                        !DependencyPropertyHelper.GetValueSource(entry.Key, Grid.ColumnProperty).IsCurrent)
                        return false;
                return true;
            }

            public void Restore()
            {
                if (existing != null)
                {
                    if (navigationColumns != null) navigationColumns.Restore();
                    if (Host != grid && lights.Parent == Host) Host.Children.Remove(lights);
                    return;
                }
                // A host write can replace even an equal current value. Leave
                // such writes intact and discard only our own temporary value.
                foreach (var entry in bound)
                {
                    if (BindingOperations.GetBinding(entry.Key, Grid.ColumnProperty) == entry.Value.View)
                        BindingOperations.SetBinding(entry.Key, Grid.ColumnProperty, entry.Value.Original);
                    BindingOperations.ClearBinding(entry.Key, SourceColumn);
                }
                bound.Clear();
                foreach (var entry in shifted)
                    if (Grid.GetColumn(entry.Key) == entry.Value + 1 &&
                        DependencyPropertyHelper.GetValueSource(entry.Key, Grid.ColumnProperty).IsCurrent)
                        entry.Key.InvalidateProperty(Grid.ColumnProperty);
                if (fullRows != null)
                    foreach (var item in fullRows)
                        if (Grid.GetColumnSpan(item) == 2 &&
                            DependencyPropertyHelper.GetValueSource(item, Grid.ColumnSpanProperty).IsCurrent)
                            item.InvalidateProperty(Grid.ColumnSpanProperty);
                grid.ColumnDefinitions.Remove(light);
                grid.ColumnDefinitions.Remove(implicitContent);
                lights.ClearValue(Grid.ColumnProperty);
                if (rtl && light.Width.IsStar) lights.ClearValue(FrameworkElement.HorizontalAlignmentProperty);
            }
        }

        // A theme can clear the inner panel without replacing the title slot.
        // Observe only this private collection, never the whole visual tree.
        sealed class LightPanel : StackPanel
        {
            public Action Changed;

            protected override void OnVisualChildrenChanged(DependencyObject added, DependencyObject removed)
            {
                base.OnVisualChildrenChanged(added, removed);
                if (Changed != null) Changed();
            }
        }

        sealed partial class Lease
        {
            readonly HwndSource source;
            readonly Window window;
            readonly ManagedRestore restore;
            readonly IntPtr hwnd, owner;
            readonly OwnerProcess process;
            readonly Border lights;
            readonly LightPanel strip;
            bool repairStrip;
            readonly CaptionLight[] controls = new CaptionLight[Commands.Length];
            ButtonBase[] originals = Array.Empty<ButtonBase>();
            readonly Dictionary<ButtonBase, List<CaptionPropertySuppression>> saved = new Dictionary<ButtonBase, List<CaptionPropertySuppression>>();
            readonly DependencyPropertyDescriptor direction, windowStyle, resizeMode, windowContent, command, commandTarget, fill;
            readonly DependencyPropertyDescriptor lightDock, lightVisibility;
            readonly DependencyPropertyDescriptor parameter =
                DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandParameterProperty, typeof(ButtonBase));
            Control uiBar;
            Action restoreSnap;
            UserControl viewBar;
            bool ribbonWindow, imageWindow, iconWindow;
            IconTitle icons;

            void ChangeIcons(IconTitle next)
            {
                CancelTitlePress();
                if (icons != null) icons.Remove();
                icons = next;
                if (next != null) next.Mount(lights, controls);
            }
            ImageTitle image, imagePath;
            bool clickWindow, groupWindow;
            GroupTitle grouped, observedGroup;
            bool NativeGroup { get { return grouped != null && grouped.Native; } }
            ClickTitle clickRow, clickPath;
            RibbonTitle ribbon;
            readonly NativeCaptionAccess nativeCaption = new NativeCaptionAccess();
            // The .NET client-side provider builds a second caption directly
            // from GetTitleBarInfo, bypassing the window's MSAA object.
            void SyncNativeCaption()
            {
                bool custom = !stopped && !source.IsDisposed &&
                    (saved.Count != 0 || (clickRow != null && clickRow.ArtClose != null)) &&
                    (embedded != null || (clickRow != null && clickRow.TemplateCaption));
                bool system = !stopped && !source.IsDisposed && stock != null;
                bool mounted = custom || system || (!stopped && !source.IsDisposed && row != null &&
                    window.WindowStyle != WindowStyle.None && (ribbon != null || NativeGroup ||
                    ((viewBar != null || uiBar != null || grouped != null ||
                      (clickRow != null && clickRow.UsesNativeCaption)) && saved.Count != 0)));
                // Every retired system frame needs the post-host DWM path.
                // Keep the maximized client correction specific to custom chrome.
                if (mounted)
                {
                    var chrome = WindowChrome.GetWindowChrome(window);
                    bool paintsTitle = chrome != null && !chrome.UseAeroCaptionButtons && row != null;
                    if (!nativeCaption.WatchFrame(hwnd, custom, paintsTitle))
                        throw new InvalidOperationException("Cannot monitor the native caption");
                }
                else nativeCaption.UnwatchFrame(hwnd);
                if (!source.IsDisposed) nativeCaption.Sync(hwnd, mounted);
            }

            IntPtr NativeTitle(IntPtr wParam)
            {
                if (row == null) return IntPtr.Zero;
                if (stock != null) return stock.Current() && nativeCaption.RetiredFrame ? nativeCaption.Respond(hwnd, wParam) : IntPtr.Zero;
                // CustomChromeWindow can advertise an empty but actionable
                // system title despite WindowStyle.None and a client template.
                bool clientTemplate = embedded != null || (clickRow != null && clickRow.TemplateCaption);
                if (window.WindowStyle == WindowStyle.None && !clientTemplate) return IntPtr.Zero;
                if (embeddedWindow)
                {
                    if (embedded == null || !embedded.Current(lights)) return IntPtr.Zero;
                }
                else if (groupWindow)
                {
                    if (!GroupCurrent()) return IntPtr.Zero;
                }
                else if (clickWindow)
                {
                    if (clickRow == null || (!clickRow.UsesNativeCaption && !clientTemplate) || !ClickCurrent()) return IntPtr.Zero;
                }
                else if (ribbon != null)
                {
                    if (!ribbon.Current()) return IntPtr.Zero;
                }
                else
                {
                    if ((viewBar == null && uiBar == null) || saved.Count == 0 ||
                        columns == null || !columns.Matches() || lights.Parent != columns.Host ||
                        FindRow(window) != row) return IntPtr.Zero;
                    foreach (var button in saved.Keys)
                        if (button.Visibility != Visibility.Collapsed || button.IsEnabled ||
                            button.IsHitTestVisible || !row.IsAncestorOf(button)) return IntPtr.Zero;
                }
                return nativeCaption.Respond(hwnd, wParam);
            }

            Grid uiButtons;
            readonly DependencyPropertyDescriptor rowAlignment = DependencyPropertyDescriptor.FromProperty(
                FrameworkElement.HorizontalAlignmentProperty, typeof(Panel));
            CaptionPropertySuppression alignment;
            TitleColumns columns;
            bool blockedByColumns, hasMenu, menuCells;
            RegisteredWaitHandle ownerWait;
            List<Window> pendingDialogs;
            IntPtr modalParent;
            Panel row, observedPanel;
            UIElement[] children = Array.Empty<UIElement>();
            readonly Dictionary<StackPanel, UIElement[]> groups = new Dictionary<StackPanel, UIElement[]>();
            ButtonBase[] watchedButtons = Array.Empty<ButtonBase>();
            readonly DependencyPropertyDescriptor groupName =
                DependencyPropertyDescriptor.FromProperty(FrameworkElement.NameProperty, typeof(StackPanel));
            readonly DependencyPropertyDescriptor orientation =
                DependencyPropertyDescriptor.FromProperty(StackPanel.OrientationProperty, typeof(StackPanel));
            bool changing, queued, stopped, published;

            public Lease(HwndSource source, Window window, IntPtr owner, OwnerProcess process)
            {
                this.source = source;
                this.window = window;
                this.owner = owner;
            restore = new ManagedRestore(Stop);
                this.process = process;
                hwnd = source.Handle;
                // Local null styles opt just our elements out of host implicit
                // styles. Inherited resources and the original subtree stay live.
                strip = new LightPanel { Style = null, Orientation = Orientation.Horizontal };
                lights = new Border {
                    Style = null, Name = "MacdowsTitleLights", Child = strip, FlowDirection = FlowDirection.LeftToRight,
                    Padding = StripPadding
                };
                direction = DependencyPropertyDescriptor.FromProperty(FrameworkElement.FlowDirectionProperty, typeof(Panel));
                lightDock = DependencyPropertyDescriptor.FromProperty(DockPanel.DockProperty, typeof(Border));
                lightVisibility = DependencyPropertyDescriptor.FromProperty(UIElement.VisibilityProperty, typeof(Border));
                windowStyle = DependencyPropertyDescriptor.FromProperty(Window.WindowStyleProperty, typeof(Window));
                resizeMode = DependencyPropertyDescriptor.FromProperty(Window.ResizeModeProperty, typeof(Window));
                windowContent = DependencyPropertyDescriptor.FromProperty(ContentControl.ContentProperty, typeof(Window));
                command = DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandProperty, typeof(ButtonBase));
                commandTarget = DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandTargetProperty, typeof(ButtonBase));
                fill = DependencyPropertyDescriptor.FromProperty(DockPanel.LastChildFillProperty, typeof(DockPanel));
                for (var i = 0; i < Commands.Length; ++i)
                {
                    var control = new CaptionLight { Role = i, Style = null, Width = LightButtonWidth, ToolTip = Names[i], Template = WpfLight.Template(Colors[i]) };
                    AutomationProperties.SetName(control, Names[i]);
                    WindowChrome.SetIsHitTestVisibleInChrome(control, true);
                    controls[i] = control;
                    strip.Children.Add(control);
                }
            }

            void RefreshCommands()
            {
                if (embeddedWindow)
                {
                    if (embedded != null) BindEmbedded();
                    return;
                }
                if (imageWindow || clickWindow || iconWindow) return;
                if (NativeGroup && lights.Parent == row)
                {
                    foreach (var light in controls)
                    {
                        light.StockOwner = this;
                        bool present = CommandAvailable(window.ResizeMode, light.Role);
                        light.Visibility = present || ReserveSlots ? Visibility.Visible : Visibility.Collapsed;
                        light.IsEnabled = present && SystemAvailable(light.Role);
                    }
                    return;
                }
                bool templated = uiBar != null && originals.Length == 4;
                for (int i = 0; i < controls.Length; ++i)
                {
                    var control = controls[i];
                    var command = i == 2 && window.WindowState == WindowState.Maximized
                        ? SystemCommands.RestoreWindowCommand : Commands[i];
                    if (ribbonWindow)
                    {
                        var source = ribbon == null ? null : ribbon.Caption(i);
                        bool changed = control.Ribbon != ribbon || control.Original != source;
                        if (changed) control.CancelPress();
                        if (changed) RibbonTitle.BindVisibility(control, source);
                        control.Ribbon = ribbon;
                        control.Original = source;
                        control.CommandTarget = ribbon == null ? null : window;
                        control.Command = ribbon == null ? null : command;
                        // Maximize and Restore occupy one light but retain independent
                        // template permissions. Glass does not have WPF caption parts.
                        bool capable = ribbon != null && CommandAvailable(window.ResizeMode, i);
                        if (!capable || source == null)
                            control.IsEnabled = capable;
                        else if (changed || !BindingOperations.IsDataBound(control, UIElement.IsEnabledProperty))
                            RibbonTitle.BindPermission(control, source);
                        continue;
                    }
                    bool bound = viewBar != null && originals.Length == 3;
                    bool dialog = grouped != null && grouped.Dialog && originals.Length == 1;
                    var original = dialog ? (i == 0 ? originals[0] : null) : bound ? originals[i] : templated ? originals[i == 2 && window.WindowState == WindowState.Maximized ? 3 : i]
                                             : Array.Find(originals, button => button.Command == command);
                    if (original == null && i == 2)
                    {
                        // A single original button can supply the route for both directions.
                        var paired = command == SystemCommands.RestoreWindowCommand
                            ? SystemCommands.MaximizeWindowCommand : SystemCommands.RestoreWindowCommand;
                        original = Array.Find(originals, button => button.Command == paired);
                    }
                    ICommand routed = original == null ? null : (templated || bound || dialog) ? original.Command : command;
                    control.TitleRow = original == null ? null : row;
                    control.SourceCommand = original == null ? null : original.Command;
                    if (control.Original != original || control.Command != routed)
                    {
                        control.CancelPress();
                        control.Original = original;
                        control.Command = null;
                        BindingOperations.ClearBinding(control, ButtonBase.CommandTargetProperty);
                        BindingOperations.ClearBinding(control, ButtonBase.CommandParameterProperty);
                        BindingOperations.ClearBinding(control, UIElement.IsEnabledProperty);
                        if (original != null)
                        {
                            control.SetBinding(ButtonBase.CommandTargetProperty, new Binding { Path = new PropertyPath(ButtonBase.CommandTargetProperty),
                                Source = original, Mode = BindingMode.OneWay, TargetNullValue = original
                            });
                            control.SetBinding(ButtonBase.CommandParameterProperty, new Binding { Path = new PropertyPath(ButtonBase.CommandParameterProperty),
                                Source = original, Mode = BindingMode.OneWay
                            });
                            control.Command = routed;
                        }
                    }
                    // A missing Show* role leaves no slot. CanMaximize only
                    // controls enablement. Rebind to the group when a role returns.
                    bool shown = original != null && (!templated || UiTitle.Allows(uiBar, i));
                    // Missing command slots are decorative. A role hidden by
                    // the application or its caption group must stay hidden.
                    bool spare = i > 0 && original == null && ReserveSlots &&
                        (dialog || !CommandAvailable(window.ResizeMode, i));
                    var group = !shown ? null : (templated || dialog || (grouped != null && grouped.Paired)) ? original.Parent as Panel : original.Parent as StackPanel;
                    if (spare && !dialog)
                        group = viewBar != null ? originals[0].Parent as StackPanel :
                            CaptionGroup(originals[0].Parent as UIElement);
                    if (control.Group != group)
                    {
                        control.Group = group;
                        if (group == null)
                            BindingOperations.ClearBinding(control, UIElement.VisibilityProperty);
                        else
                            control.SetBinding(UIElement.VisibilityProperty,
                                VisibleCommands.Bind(UIElement.VisibilityProperty, group));
                    }
                    if (group == null)
                    {
                        var requested = shown || spare ? Visibility.Visible : Visibility.Collapsed;
                        if (control.Visibility != requested) control.Visibility = requested;
                    }
                    // Wpf.Ui temporarily sets ResizeMode.NoResize while
                    // maximized. The framework's own flags and command still
                    // allow restoring and minimizing that window.
                    bool available = templated
                        ? shown && (i != 2 || UiTitle.Allows(uiBar, 3))
                        : CommandAvailable(window.ResizeMode, i);
                    if (original == null || (group != null && !group.IsEnabled) || !available ||
                        (grouped != null && !grouped.Available(original)))
                    {
                        BindingOperations.ClearBinding(control, UIElement.IsEnabledProperty);
                        control.IsEnabled = false;
                    }
                    else if (!BindingOperations.IsDataBound(control, UIElement.IsEnabledProperty))
                    {
                        control.SetBinding(UIElement.IsEnabledProperty, new Binding {
                            Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty),
                            Source = original, Mode = BindingMode.OneWay
                        });
                    }
                }
                if (!BindingOperations.IsDataBound(lights, Border.PaddingProperty))
                {
                    var gap = VisibleCommands.Bind(UIElement.VisibilityProperty, controls);
                    gap.ConverterParameter = StripPadding;
                    lights.SetBinding(Border.PaddingProperty, gap);
                }
            }

            [StructLayout(LayoutKind.Sequential)]
            struct FrameBounds { public int Left, Top, Right, Bottom; }
            [DllImport("dwmapi.dll")]
            static extern int DwmGetWindowAttribute(IntPtr hwnd, int key, out FrameBounds value, int size);
            [DllImport("user32.dll")]
            static extern bool GetWindowRect(IntPtr hwnd, out FrameBounds value);

            public static double ArtInset(Panel row, double width)
            {
                var host = PresentationSource.FromVisual(row) as HwndSource;
                FrameBounds frame;
                if (host == null || host.CompositionTarget == null ||
                    (DwmGetWindowAttribute(host.Handle, 9, out frame, 16) < 0 && !GetWindowRect(host.Handle, out frame))) return -1;
                double scale = host.CompositionTarget.TransformToDevice.M11;
                var edge = new Point(row.FlowDirection == FlowDirection.LeftToRight ? 0 : row.ActualWidth, 0);
                double offset = (row.PointToScreen(edge).X - frame.Left) / scale;
                double inset = LeadingInset + (LightButtonWidth - width) * .5;
                return offset >= 0 && offset <= inset ? inset - offset : -1;
            }

            DispatcherOperation pendingInset;
            void StripLoaded(object sender, RoutedEventArgs args)
            {
                // SWP_FRAMECHANGED can run Loaded and render before Start
                // returns. Use the arranged row and committed client origin.
                if (stock != null && !stopped && !source.IsDisposed && strip.IsVisible)
                {
                    StockCommands();
                    AlignFrameInset();
                }
                QueueFrameInset();
            }

            void QueueFrameInset()
            {
                if (stopped || pendingInset != null || source.IsDisposed || source.Dispatcher.HasShutdownStarted) return;
                pendingInset = source.Dispatcher.BeginInvoke(DispatcherPriority.ContextIdle, new Action(() => {
                    pendingInset = null;
                    if (!stopped && !source.IsDisposed && !changing) AlignFrameInset();
                }));
            }

            // Preserve the Border's padding binding and the space taken from the
            // row. Only transfer existing empty pixels to the end of our panel.
            void AlignFrameInset()
            {
                if (clickRow != null && clickRow.ArtClose != null)
                {
                    if (ClickCurrent()) clickRow.AlignClose();
                    else QueueRebind();
                    return;
                }
                if (!strip.IsLoaded || !strip.IsVisible || !strip.IsArrangeValid || strip.ActualWidth <= 0 ||
                    lights.Padding.Left < LeadingInset || window.WindowState == WindowState.Minimized ||
                    source.CompositionTarget == null || PresentationSource.FromVisual(strip) != source) return;
                FrameBounds frame, raw;
                if (DwmGetWindowAttribute(hwnd, 9, out frame, 16) < 0 || !GetWindowRect(hwnd, out raw) ||
                    frame.Right <= frame.Left || frame.Left < raw.Left || frame.Right > raw.Right) return;
                double scale = source.CompositionTarget.TransformToDevice.M11;
                if (!(scale > 0)) return;
                // PointToScreen rounds a half-pixel WPF border to a whole
                // pixel. Transform the arranged inset before the screen round
                // so a 1 DIP frame at 150% does not shift the lamp by one.
                if (!window.IsAncestorOf(strip)) return;
                double local = strip.TranslatePoint(new Point(), window).X;
                double x = window.PointToScreen(new Point()).X - frame.Left +
                    (window.FlowDirection == FlowDirection.RightToLeft ? -local : local) * scale;
                double shift = strip.Margin.Left + LeadingInset - x / scale;
                if (shift < -4.5 || shift > lights.Padding.Right + .5 / scale) return;
                shift = Math.Min(shift, lights.Padding.Right);
                if (Math.Abs(shift - strip.Margin.Left) * scale >= .5)
                    strip.Margin = new Thickness(shift, 0, -shift, 0);
            }

            void WindowStateChanged(object sender, EventArgs e)
            {
                QueueFrameInset();
                // A Click or CanExecute callback can maximize and restore
                // before returning. All three gestures belong to the old state.
                // Embedded shell buttons own their routed commands directly,
                // unlike CaptionLight. Invalidate even an automation call
                // already queued on the old maximize/restore button.
                if (embeddedWindow) { WindowChanged(sender, e); return; }
                CancelTitlePress();
                if (stockWindow) StockCommands();
                else if (!clickWindow)
                {
                    // While iconic a theme refresh can cache CanExecute=false.
                    // Minimize, unlike Maximize/Restore, keeps the same command
                    // object. Requery just this route, preserving host bindings.
                    if (ribbon != null && window.WindowState != WindowState.Minimized &&
                        !controls[1].IsEnabled && controls[1].Command == Commands[1])
                        controls[1].Command = null;
                    RefreshCommands();
                }
            }

            void Align(object sender, EventArgs e)
            {
                bool docking = row is DockPanel || (columns != null && columns.Host is DockPanel);
                if (docking) CancelTitlePress();
                // Applications can restyle all existing title items without
                // changing the collection. Only maintain our own layout item.
                var dock = row.FlowDirection == FlowDirection.RightToLeft ? Dock.Right : Dock.Left;
                // A direction change can make a previously unshiftable grid eligible.
                if ((row is Grid || row is StackPanel) && !changing)
                    QueueRebind();
                if (docking && DockPanel.GetDock(lights) != dock)
                    DockPanel.SetDock(lights, dock);
                if (lights.Visibility != Visibility.Visible)
                    lights.Visibility = Visibility.Visible; // A hidden parent still hides the entire row.
            }

            readonly List<FrameworkElement> slotPath = new List<FrameworkElement>();
            readonly List<Action> slotCleanup = new List<Action>();

            void WatchSlotProperty(DependencyObject item, DependencyProperty property)
            {
                if (property == WindowChrome.IsHitTestVisibleInChromeProperty)
                {
                    var watcher = BindChrome((FrameworkElement)item);
                    slotCleanup.Add(watcher.Stop);
                    return;
                }
                var descriptor = DependencyPropertyDescriptor.FromProperty(property, item.GetType());
                descriptor.AddValueChanged(item, WindowChanged);
                slotCleanup.Add(() => descriptor.RemoveValueChanged(item, WindowChanged));
            }

            void WatchGrip(ResizeGrip grip)
            {
                WatchSlotProperty(grip, Control.TemplateProperty);
                WatchSlotProperty(grip, FrameworkElement.StyleProperty);
                WatchSlotProperty(grip, FrameworkElement.VerticalAlignmentProperty);
                WatchSlotProperty(grip, FrameworkElement.HorizontalAlignmentProperty);
                WatchSlotProperty(grip, FrameworkElement.MarginProperty);
                WatchSlotProperty(grip, FrameworkElement.HeightProperty);
                WatchSlotProperty(grip, FrameworkElement.MinHeightProperty);
                WatchSlotProperty(grip, FrameworkElement.LayoutTransformProperty);
                WatchSlotProperty(grip, UIElement.RenderTransformProperty);
                WatchSlotProperty(grip, UIElement.ClipProperty);
                WatchSlotProperty(grip, UIElement.VisibilityProperty);
            }

            void ObserveRole(Panel panel)
            {
                // Template wrappers can be realigned without a new layout
                // pass (e.g. during pre-show or while layout is suspended).
                if (panel != null && panel == observedPanel && SameSlotPath(panel))
                    return;
                foreach (var unsubscribe in slotCleanup)
                    unsubscribe();
                slotCleanup.Clear();
                slotPath.Clear();
                observedPanel = panel;
                if (panel == null)
                    return;
                WatchSlotProperty(panel, FrameworkElement.NameProperty);
                for (FrameworkElement item = panel; item != null && item != window;)
                {
                    slotPath.Add(item);
                    WatchSlotProperty(item, FrameworkElement.WidthProperty);
                    WatchSlotProperty(item, FrameworkElement.MaxWidthProperty);
                    WatchSlotProperty(item, FrameworkElement.MarginProperty);
                    WatchSlotProperty(item, FrameworkElement.LayoutTransformProperty);
                    WatchSlotProperty(item, UIElement.RenderTransformProperty);
                    WatchSlotProperty(item, UIElement.ClipProperty);
                    if (item is Border)
                    {
                        if (item.TemplatedParent == window && VisualTreeHelper.GetParent(item) == window)
                        {
                            WatchSlotProperty(window, Control.BorderThicknessProperty);
                            WatchSlotProperty(window, WindowChrome.WindowChromeProperty);
                        }
                        WatchSlotProperty(item, Border.PaddingProperty);
                        WatchSlotProperty(item, Border.BorderThicknessProperty);
                    }
                    if (item != panel)
                        WatchSlotProperty(item, FrameworkElement.HorizontalAlignmentProperty);
                    if (item is UserControl && ViewTitle.Candidate(item))
                    {
                        WatchSlotProperty(item, FrameworkElement.DataContextProperty);
                        WatchSlotProperty(item, Control.PaddingProperty);
                        WatchSlotProperty(item, ContentControl.ContentProperty);
                        WatchSlotProperty(window, WindowChrome.WindowChromeProperty);
                    }
                    var titleBar = UiTitle.IsBar(item) ? item : UiTitle.MessageBar(item as Grid);
                    if (titleBar != null)
                    {
                        WatchSlotProperty(titleBar, Control.TemplateProperty);
                        foreach (var flag in UiTitle.Flags)
                        {
                            var descriptor = DependencyPropertyDescriptor.FromName(flag, titleBar.GetType(), titleBar.GetType());
                            if (descriptor != null)
                                WatchSlotProperty(titleBar, descriptor.DependencyProperty);
                        }
                        WatchSlotProperty(window, WindowChrome.WindowChromeProperty);
                    }
                    var parent = VisualTreeHelper.GetParent(item) as FrameworkElement;
                    if (parent is Grid)
                    {
                        var grip = TemplateGrip(window, (Grid)parent, item);
                        if (grip != null) WatchGrip(grip);
                        WatchSlotProperty(item, Grid.RowProperty);
                        WatchSlotProperty(item, Grid.ColumnProperty);
                        WatchSlotProperty(item, Grid.ColumnSpanProperty);
                    }
                    else if (parent is DockPanel)
                        WatchSlotProperty(item, DockPanel.DockProperty);
                    else if (parent is StackPanel)
                        WatchSlotProperty(parent, StackPanel.OrientationProperty);
                    item = parent;
                }
            }

            bool SameSlotPath(Panel panel)
            {
                FrameworkElement item = panel;
                int index = 0;
                while (item != null && item != window)
                {
                    if (index == slotPath.Count || slotPath[index++] != item)
                        return false;
                    item = VisualTreeHelper.GetParent(item) as FrameworkElement;
                }
                return index == slotPath.Count;
            }

            void WatchRow(Panel panel)
            {
                ObserveRole(panel);
                row = panel;
                uiBar = UiTitle.Host(row);
                viewBar = ViewTitle.Host(row);
                Align(null, EventArgs.Empty);
                direction.AddValueChanged(row, Align);
                lightDock.AddValueChanged(lights, Align);
                lightVisibility.AddValueChanged(lights, Align);
                if (row is DockPanel)
                    fill.AddValueChanged(row, WindowChanged);
                if (row is StackPanel)
                    orientation.AddValueChanged(row, WindowChanged);
                rowAlignment.AddValueChanged(row, WindowChanged);
            }

            static bool Matches(Panel panel, UIElement[] snapshot)
            {
                if (panel.Children.Count != snapshot.Length)
                    return false;
                for (int i = 0; i < snapshot.Length; ++i)
                    if (panel.Children[i] != snapshot[i])
                        return false;
                return true;
            }

            bool SameChildren()
            {
                if ((columns != null && !columns.Matches()) || !Matches(row, children) ||
                    (blockedByColumns && (TitleColumns.Supports((Grid)row, null) ||
                        !SameLeading(BlockedNavigation()))))
                    return false;
                if (hasMenu)
                {
                    // A skin can change column sizing or span without
                    // replacing a single child. Check only this short row.
                    Button menu;
                    StackPanel actions;
                    if (menuCells != ViewTitle.MenuCells((Grid)row, out menu, out actions)) return false;
                }
                if (uiBar != null)
                {
                    if (uiButtons == null || !row.IsAncestorOf(uiButtons) || watchedButtons.Length != 4)
                        return false;
                    foreach (var button in watchedButtons)
                        if (button.Parent != uiButtons)
                            return false;
                }
                foreach (var entry in groups)
                {
                    bool active = viewBar != null || CaptionGroup(entry.Key) != null;
                    if (active != (entry.Value != null) || (active && !Matches(entry.Key, entry.Value)))
                        return false;
                }
                return true;
            }

            // Hit testing, clipping and opacity can change without a layout
            // pass. Observe only the candidate leading panel, including while
            // its current skin prevents it from being used.
            Panel leadingPanel;
            TitleColumns.Wrapper[] leadingWrappers = Array.Empty<TitleColumns.Wrapper>();
            static readonly DependencyPropertyDescriptor[] leadingProperties = new[] {
                UIElement.IsEnabledProperty, UIElement.IsHitTestVisibleProperty,
                UIElement.OpacityProperty, UIElement.OpacityMaskProperty,
                UIElement.ClipProperty, UIElement.RenderTransformProperty
            }.Select(p => DependencyPropertyDescriptor.FromProperty(p, typeof(FrameworkElement))).ToArray();

            Panel BlockedNavigation()
            {
                for (int i = 0; i < row.Children.Count; ++i)
                {
                    var child = row.Children[i];
                    if (child == lights || Grid.GetColumn(child) != 0) continue;
                    var candidate = TitleColumns.Navigation(child, false);
                    if (candidate != null) return candidate;
                }
                return null;
            }

            bool SameLeading(Panel panel)
            {
                return leadingPanel == panel && TitleColumns.SameWrappers(panel, row, leadingWrappers);
            }

            void WatchLeading(Panel panel)
            {
                if (SameLeading(panel)) return;
                var path = TitleColumns.Wrappers(panel, row);
                foreach (var property in leadingProperties)
                {
                    if (leadingPanel != null) property.RemoveValueChanged(leadingPanel, WindowChanged);
                    foreach (var old in leadingWrappers) property.RemoveValueChanged(old.Element, WindowChanged);
                    if (panel != null) property.AddValueChanged(panel, WindowChanged);
                    foreach (var current in path) property.AddValueChanged(current.Element, WindowChanged);
                }
                leadingPanel = panel;
                leadingWrappers = path;
            }

            void GroupEnabledChanged(object sender, DependencyPropertyChangedEventArgs args)
            {
                if (!changing && !stopped)
                    RefreshCommands();
            }

            void UnwatchChildren()
            {
                foreach (var button in watchedButtons)
                {
                    command.RemoveValueChanged(button, WindowChanged);
                    commandTarget.RemoveValueChanged(button, WindowChanged);
                    if (uiBar != null)
                        parameter.RemoveValueChanged(button, WindowChanged);
                }
                foreach (var entry in groups)
                {
                    groupName.RemoveValueChanged(entry.Key, WindowChanged);
                    if (viewBar != null)
                        orientation.RemoveValueChanged(entry.Key, WindowChanged);
                    if (entry.Value != null)
                        entry.Key.IsEnabledChanged -= GroupEnabledChanged;
                }
                if (uiButtons != null)
                {
                    uiButtons.IsEnabledChanged -= GroupEnabledChanged;
                    uiButtons = null;
                }
                foreach (var watcher in chromeWatches)
                    watcher.Stop();
                chromeWatches.Clear();
                groups.Clear();
                children = Array.Empty<UIElement>();
                hasMenu = menuCells = false;
                watchedButtons = Array.Empty<ButtonBase>();
            }

            // WindowChrome's attached hit-test flag has no StackPanel property
            // descriptor on desktop WPF. Observe it without writing to the panel.
            sealed class ChromeWatch : DependencyObject
            {
                public static readonly DependencyProperty ValueProperty = DependencyProperty.Register(
                    "Value", typeof(bool), typeof(ChromeWatch),
                    new PropertyMetadata(false, (d, e) => ((ChromeWatch)d).Notify()));
                public Action Changed;
                void Notify()
                {
                    if (Changed != null) Changed();
                }
                public void Stop()
                {
                    Changed = null;
                    BindingOperations.ClearBinding(this, ValueProperty);
                }
            }
            readonly List<ChromeWatch> chromeWatches = new List<ChromeWatch>();

            void WatchChrome(FrameworkElement element) { chromeWatches.Add(BindChrome(element)); }

            ChromeWatch BindChrome(FrameworkElement element)
            {
                // Replacing an equivalent title row renews these bindings during
                // Click. Only a change from the host invalidates that gesture.
                var watcher = new ChromeWatch();
                BindingOperations.SetBinding(watcher, ChromeWatch.ValueProperty, new Binding {
                    Path = new PropertyPath(WindowChrome.IsHitTestVisibleInChromeProperty),
                    Source = element, Mode = BindingMode.OneWay
                });
                watcher.Changed = QueueRebind;
                return watcher;
            }

            void WatchChildren()
            {
                var panelAtEdge = columns == null || columns.Host == row ? null : columns.Host;
                WatchLeading(blockedByColumns ? BlockedNavigation() : panelAtEdge);
                if (SameChildren())
                    return;
                UnwatchChildren();
                children = row.Children.Cast<UIElement>().ToArray();
                hasMenu = viewBar != null && children.OfType<Button>().Any();
                if (hasMenu)
                {
                    Button menu;
                    StackPanel actions;
                    menuCells = ViewTitle.MenuCells((Grid)row, out menu, out actions);
                }
                foreach (var panel in children.OfType<StackPanel>())
                {
                    groupName.AddValueChanged(panel, WindowChanged);
                    if (viewBar != null)
                    {
                        orientation.AddValueChanged(panel, WindowChanged);
                        WatchChrome(panel);
                    }
                    bool active = viewBar != null || CaptionGroup(panel) != null;
                    groups.Add(panel, active ? panel.Children.Cast<UIElement>().ToArray() : null);
                    if (active)
                        panel.IsEnabledChanged += GroupEnabledChanged;
                }
                watchedButtons = viewBar != null
                    ? groups.Keys.SelectMany(panel => panel.Children.OfType<ButtonBase>())
                        .Concat(children.OfType<ButtonBase>()).ToArray()
                    : uiBar == null ? TitleButtons(row).ToArray() : originals;
                if (uiBar != null && originals.Length != 0)
                {
                    uiButtons = (Grid)originals[0].Parent;
                    uiButtons.IsEnabledChanged += GroupEnabledChanged;
                }
                foreach (var button in watchedButtons)
                {
                    if (viewBar != null && button.Parent == row) WatchChrome(button);
                    command.AddValueChanged(button, WindowChanged);
                    commandTarget.AddValueChanged(button, WindowChanged);
                    if (uiBar != null)
                        parameter.AddValueChanged(button, WindowChanged);
                }
            }

            void RestoreButton(ButtonBase button)
            {
                foreach (var property in saved[button])
                    property.Restore();
                saved.Remove(button);
            }

            void UpdateButtons(Title next)
            {
                if (columns != null && (next == null || !columns.Matches()))
                {
                    foreach (var control in controls)
                    {
                        control.Columns = null;
                        control.CancelPress();
                    }
                    columns.Restore();
                    columns = null;
                }
                // Check with the original column count after direction changes
                // and after the application replaces the definitions in place.
                bool insertColumn = row is Grid && (grouped == null || !grouped.Solo) &&
                    (clickRow == null || clickRow.UsesColumns) && (image == null || !image.SharedGrid);
                blockedByColumns = columns == null && insertColumn && !TitleColumns.Supports((Grid)row, null, lights);
                if (blockedByColumns) next = null;
                if (next == null)
                {
                    row.Children.Remove(lights);
                    if (alignment != null)
                    {
                        alignment.Restore();
                        alignment = null;
                    }
                }
                else
                {
                    // Dock.Left is relative to the panel. A centered panel
                    // needs the full title slot while it owns the lights.
                    if (next.Embedded == null && alignment == null && row.HorizontalAlignment != HorizontalAlignment.Stretch)
                        alignment = new CaptionPropertySuppression(row, FrameworkElement.HorizontalAlignmentProperty);
                    bool append = row is StackPanel && row.FlowDirection == FlowDirection.RightToLeft;
                    bool addColumns = insertColumn && columns == null;
                    if (addColumns) columns = new TitleColumns((Grid)row, lights);
                    var host = columns == null ? row : columns.Host;
                    if (addColumns && host is DockPanel)
                        DockPanel.SetDock(lights, Dock.Left);
                    int index = host.Children.IndexOf(lights);
                    if (index < 0 || index != (append ? host.Children.Count - 1 : 0))
                    {
                        if (lights.Parent == row) row.Children.Remove(lights);
                        else if (lights.Parent == host) host.Children.Remove(lights);
                        host.Children.Insert(append ? host.Children.Count : 0, lights);
                    }
                    if (addColumns)
                    {
                        columns.Insert();
                        foreach (var control in controls) control.Columns = columns;
                    }
                    if ((groupWindow || imageWindow || clickWindow) && (lights.Parent != row || (columns != null && !columns.Matches()) ||
                        (row is StackPanel && (lights.HorizontalAlignment == HorizontalAlignment.Right) !=
                         (row.FlowDirection == FlowDirection.RightToLeft))))
                        throw new InvalidOperationException("Dialog title changed during layout");
                    foreach (var button in next.Buttons)
                    {
                        if (saved.ContainsKey(button))
                            continue;
                        var suppression = new List<CaptionPropertySuppression>();
                        saved.Add(button, suppression);
                        foreach (var property in CaptionPropertySuppression.Properties)
                            suppression.Add(new CaptionPropertySuppression(button, property, trackEnabled: true,
                                visibility: clickRow == null ? Visibility.Collapsed : clickRow.Suppressed));
                    }
                }
                foreach (var button in saved.Keys.ToArray())
                    if (next == null || !next.Buttons.Contains(button))
                        RestoreButton(button);
                if (uiBar != null && (next == null || !originals.SequenceEqual(next.Buttons)))
                {
                    if (restoreSnap != null) restoreSnap();
                    restoreSnap = next == null ? null : UiTitle.SuspendSnap(uiBar, next.Buttons);
                }
                originals = next == null ? Array.Empty<ButtonBase>() : next.Buttons;
                // Only watch the existing row while it lacks command slots.
                // Keep explicitly hidden template parts and search layouts intact.
                // A routed system-menu view may have a single Close
                // command. Its independent menu must stay available.
                bool closeOnlyView = viewBar != null && originals.Length == 1 &&
                    originals[0].Command == SystemCommands.CloseWindowCommand && window.ResizeMode == ResizeMode.NoResize;
                bool compact = next != null && (NativeGroup || closeOnlyView ||
                    (originals.Length > 0 && originals.Length < controls.Length &&
                     uiBar == null && viewBar == null && (clickRow == null || clickRow.Search == null)));
                WatchCompactRow(compact ? row : null);
                RefreshCommands();
            }

            bool GroupCurrent()
            {
                return grouped != null && grouped.Current(lights) &&
                    (grouped.Solo || (columns != null && columns.Matches()));
            }

            void ObserveGroup(GroupTitle next)
            {
                if (observedGroup == next) return;
                ObserveRole(null);
                UnwatchChildren();
                observedGroup = next;
                if (next == null) return;
                WatchSlotProperty(window, WindowChrome.WindowChromeProperty);
                ObserveRole(next.Row);
                next.Watch(WatchSlotProperty);
                WatchSlotProperty(next.Row, FrameworkElement.FlowDirectionProperty);
                if (next.Menu != null)
                {
                    WatchSlotProperty(next.Menu, ButtonBase.CommandProperty);
                    WatchSlotProperty(next.Menu, ButtonBase.CommandTargetProperty);
                    WatchChrome(next.Menu);
                }
                foreach (var button in next.Buttons)
                {
                    WatchSlotProperty(button, ButtonBase.CommandProperty);
                    WatchSlotProperty(button, ButtonBase.CommandTargetProperty);
                    WatchSlotProperty(button, ButtonBase.CommandParameterProperty);
                    WatchChrome(button);
                }
            }

            Panel compactRow;
            bool ReserveSlots { get { return compactRow != null && DialogRoom(compactRow, lights, compactRow.ActualWidth); } }

            void WatchCompactRow(Panel next)
            {
                if (compactRow == next) return;
                if (compactRow != null) compactRow.SizeChanged -= DialogWidthChanged;
                compactRow = next;
                if (compactRow != null) compactRow.SizeChanged += DialogWidthChanged;
            }

            void DialogWidthChanged(object sender, SizeChangedEventArgs e)
            {
                if (sender != compactRow || !e.WidthChanged || stopped ||
                    DialogRoom(compactRow, lights, e.PreviousSize.Width) == DialogRoom(compactRow, lights, e.NewSize.Width)) return;
                if (clickWindow || imageWindow) UpdateSpareLights();
                else QueueRebind();
            }

            void UpdateSpareLights()
            {
                // Click and image rows store their real commands in source
                // order. No event, command or default action belongs to a gap.
                for (int i = originals.Length; i < controls.Length; ++i)
                {
                    var light = controls[i];
                    light.IsEnabled = false;
                    light.Visibility = ReserveSlots ? Visibility.Visible : Visibility.Collapsed;
                }
            }

            void ChangeGroup(GroupTitle next)
            {
                if (grouped != null)
                {
                    CancelTitlePress();
                    foreach (var control in controls) { control.Grouped = null; control.StockOwner = null; }
                    try { UpdateButtons(null); }
                    finally { grouped.RestoreChrome(); }
                    row = null;
                    grouped = null;
                    lights.MinHeight = 0;
                    lights.HorizontalAlignment = HorizontalAlignment.Stretch;
                }
                if (next == null) return;
                grouped = next;
                row = next.Row;
                lights.MinHeight = next.Paired || next.Dialog ? 0 : next.Buttons[0].Height;
                lights.HorizontalAlignment = next.Alignment;
                foreach (var control in controls) control.Grouped = next;
                UpdateButtons(new Title { Row = row, Buttons = next.Buttons, Grouped = next });
                if (lights.Parent == row) next.MountChrome();
                if (!GroupCurrent()) ChangeGroup(null);
            }

            bool ClickCurrent()
            {
                return clickRow != null && (!clickRow.UsesColumns ||
                    (columns != null && columns.Matches())) && clickRow.Current(lights);
            }

            void ObserveClick(ClickTitle candidate)
            {
                if (candidate == clickPath && (candidate == null || SameSlotPath(candidate.Row))) return;
                ObserveRole(null);
                clickPath = candidate;
                if (candidate == null) return;
                ObserveRole(candidate.Row);
                candidate.Watch(WatchSlotProperty);
            }

            void ChangeClick(ClickTitle next)
            {
                if (clickRow != null)
                {
                    direction.RemoveValueChanged(row, AlignImage);
                    foreach (var light in controls)
                    {
                        light.CancelPress();
                        light.ClickRow = null;
                        if (light.IsCancel) light.IsCancel = false;
                        light.Command = null;
                        light.CommandParameter = null;
                        light.Group = null;
                        light.Original = null;
                        light.TitleRow = null;
                        BindingOperations.ClearBinding(light, UIElement.IsEnabledProperty);
                    }
                    if (clickRow.ArtClose != null) clickRow.ReturnClose();
                    else
                    {
                        clickRow.Compact(false);
                        UpdateButtons(null);
                    }
                    if (clickRow.Search != null)
                    {
                        clickRow.Search.Release();
                        lights.ClearValue(Grid.ColumnProperty);
                        BindingOperations.ClearBinding(lights, FrameworkElement.MarginProperty);
                        lights.Padding = StripPadding;
                    }
                    row = null;
                    clickRow = null;
                }
                if (next == null) return;
                clickRow = next;
                row = next.Row;
                direction.AddValueChanged(row, AlignImage);
                ObserveClick(next);
                if (next.ArtClose != null)
                {
                    next.MoveClose();
                    if (!ClickCurrent()) throw new InvalidOperationException("Template changed during handoff");
                    return;
                }
                if (row is DockPanel) DockPanel.SetDock(lights, next.Edge);
                if (next.Search != null)
                {
                    lights.Padding = CompactPadding;
                    lights.SetBinding(FrameworkElement.MarginProperty, new Binding("Margin") {
                        Source = next.Buttons[0], Mode = BindingMode.OneWay
                    });
                    next.Search.Place(lights);
                }
                UpdateButtons(new Title { Row = row, Buttons = next.Buttons, ClickRow = next });
                next.Compact(true);
                UpdateSpareLights();
                for (int i = 0; i < next.Buttons.Length; ++i)
                {
                    var light = controls[i];
                    light.Visibility = Visibility.Visible;
                    light.ClickRow = next;
                    light.Original = next.Buttons[i];
                    if (next.DockedCancel && i == 0) light.IsCancel = true;
                    light.TitleRow = row;
                    light.Group = next.ButtonPanel;
                    if (next.Search != null)
                    {
                        light.CommandParameter = light.Original.CommandParameter;
                        light.SetBinding(ButtonBase.CommandProperty, new Binding {
                            Path = new PropertyPath(ButtonBase.CommandProperty),
                            Source = light.Original, Mode = BindingMode.OneWay
                        });
                    }
                    light.SetBinding(UIElement.IsEnabledProperty, new Binding {
                        Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty),
                        Source = light.Original, Mode = BindingMode.OneWay
                    });
                }
                if (!ClickCurrent()) throw new InvalidOperationException("Click title changed during handoff");
            }

            void AlignImage(object sender, EventArgs args)
            {
                if (row == null) return;
                if (image != null && image.SharedGrid)
                {
                    CancelTitlePress();
                    image.AlignGrid(lights);
                }
                else if (row is StackPanel)
                {
                    CancelTitlePress();
                    lights.HorizontalAlignment = row.FlowDirection == FlowDirection.RightToLeft
                        ? HorizontalAlignment.Right : HorizontalAlignment.Left;
                }
                else if (!changing) QueueRebind();
            }

            void ObserveImage(ImageTitle path)
            {
                if (imagePath == path && (path == null || SameSlotPath(path.Root))) return;
                ObserveRole(null);
                imagePath = path;
                if (path == null) return;
                ObserveRole(path.Root);
                path.Watch(WatchSlotProperty);
            }

            void ChangeImage(ImageTitle next)
            {
                var red = controls[0];
                if (image != null)
                {
                    direction.RemoveValueChanged(row, AlignImage);
                    image.RestoreGrid(lights);
                    BindingOperations.ClearBinding(red, UIElement.IsEnabledProperty);
                    BindingOperations.ClearBinding(lights, FrameworkElement.HeightProperty);
                    red.CancelPress();
                    red.Image = null;
                    red.Group = null;
                    red.Original = null;
                    UpdateButtons(null);
                    image = null;
                    row = null;
                }
                if (next == null) return;
                ObserveImage(next);
                row = next.Row;
                image = next;
                var sourceButton = image.Close;
                red.Original = sourceButton;
                red.Image = image;
                red.Group = row;
                // A vertical close-only row would otherwise lose its height
                // when its only original child collapses.
                lights.HorizontalAlignment = HorizontalAlignment.Stretch;
                lights.VerticalAlignment = image.SharedGrid ? VerticalAlignment.Bottom : VerticalAlignment.Stretch;
                image.MountGrid(lights);
                if (row is StackPanel || image.SharedGrid)
                    lights.SetBinding(FrameworkElement.HeightProperty, new Binding("Height") {
                        Source = sourceButton, Mode = BindingMode.OneWay
                    });
                AlignImage(null, EventArgs.Empty);
                direction.AddValueChanged(row, AlignImage);
                UpdateButtons(new Title { Row = row, Buttons = new ButtonBase[] { sourceButton }, Image = next });
                UpdateSpareLights();
                red.SetBinding(UIElement.IsEnabledProperty, new Binding {
                    Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty),
                    Source = sourceButton, Mode = BindingMode.OneWay
                });
            }

            bool ImageCurrent()
            {
                return image != null && image.Current(lights) && (columns == null || columns.Matches());
            }

            DockPanel ribbonHitTarget;

            void WatchRibbonHit(DockPanel panel)
            {
                if (ribbonHitTarget == panel) return;
                if (ribbonHitTarget != null) ribbonHitTarget.IsHitTestVisibleChanged -= RibbonHitChanged;
                ribbonHitTarget = panel;
                if (panel != null) panel.IsHitTestVisibleChanged += RibbonHitChanged;
            }

            void RibbonHitChanged(object sender, DependencyPropertyChangedEventArgs args) { QueueRebind(); }

            void RibbonHeightChanged(object sender, EventArgs args)
            {
                // Even a collapse and reversal inside the same Click invalidates
                // the gesture. Ordinary resizing keeps the current command.
                if (!changing && !stopped && ribbon != null && !ribbon.HasSlot()) QueueRebind();
            }

            void WatchRibbonHeight(DependencyObject item, DependencyProperty property)
            {
                var descriptor = DependencyPropertyDescriptor.FromProperty(property, item.GetType());
                descriptor.AddValueChanged(item, RibbonHeightChanged);
                slotCleanup.Add(() => descriptor.RemoveValueChanged(item, RibbonHeightChanged));
            }

            DependencyObject observedRibbonRoot;

            DependencyObject RibbonRoot()
            {
                return VisualTreeHelper.GetChildrenCount(window) == 0 ? null : VisualTreeHelper.GetChild(window, 0);
            }

            void ObserveRibbon()
            {
                ObserveRole(null);
                WatchSlotProperty(window, WindowChrome.WindowChromeProperty);
                WatchSlotProperty(window, Control.TemplateProperty);
                observedRibbonRoot = RibbonRoot();
                if (observedRibbonRoot != null) RibbonTitle.WatchCommands(window, WatchSlotProperty);
                if (ribbon != null) ribbon.WatchHeights(WatchRibbonHeight);
            }

            void ChangeRibbon(RibbonTitle next)
            {
                if (ribbon != null)
                {
                    var prior = ribbon;
                    ribbon = null;
                    row = null;
                    if (next == null) SyncNativeCaption();
                    prior.RenewRows = null;
                    direction.RemoveValueChanged(prior.Dock, AlignRibbon);
                    prior.Restore(next);
                }
                ribbon = next;
                row = ribbon == null ? null : ribbon.Dock;
                RefreshCommands();
                if (ribbon != null)
                {
                    direction.AddValueChanged(row, AlignRibbon);
                    ribbon.Mount(lights);
                    ribbon.RenewRows = ObserveRibbon;
                }
                if (!stopped)
                {
                    WatchRibbonHit(ribbon == null ? null : ribbon.Dock);
                    ObserveRibbon();
                }
            }

            void AlignRibbon(object sender, EventArgs args)
            {
                if (!changing && !stopped && ribbon != null)
                {
                    CancelTitlePress();
                    ribbon.Align();
                }
            }

            void ClearRow()
            {
                if (iconWindow) { ChangeIcons(null); return; }
                if (stockWindow)
                {
                    UnmountStock();
                    if (!source.IsDisposed) StockFrame.UpdateFrame(hwnd);
                    return;
                }
                if (embeddedWindow)
                {
                    ObserveEmbedded(null);
                    ChangeEmbedded(null);
                    return;
                }
                if (groupWindow)
                {
                    ObserveGroup(null);
                    ChangeGroup(null);
                    return;
                }
                if (clickWindow)
                {
                    ChangeClick(null);
                    return;
                }
                if (imageWindow)
                {
                    ChangeImage(null);
                    return;
                }
                if (ribbonWindow)
                {
                    ChangeRibbon(null);
                    return;
                }
                if (row == null)
                    return;
                direction.RemoveValueChanged(row, Align);
                lightDock.RemoveValueChanged(lights, Align);
                lightVisibility.RemoveValueChanged(lights, Align);
                if (row is DockPanel)
                    fill.RemoveValueChanged(row, WindowChanged);
                if (row is StackPanel)
                    orientation.RemoveValueChanged(row, WindowChanged);
                rowAlignment.RemoveValueChanged(row, WindowChanged);
                WatchLeading(null);
                UnwatchChildren();
                UpdateButtons(null);
                blockedByColumns = false;
                uiBar = null;
                viewBar = null;
                row = null;
            }

            void TitleLayoutUpdated(object sender, EventArgs e)
            {
                if (iconWindow)
                {
                    if (!changing && !stopped && (icons == null ? IconTitle.Read(window) != null : !icons.Current()))
                        Rebind();
                    return;
                }
                if (stockWindow)
                {
                    window.LayoutUpdated -= TitleLayoutUpdated;
                    if (!changing && !stopped && (stock != null ? !stock.Current() : StockFrame.CanMount(window, false))) Rebind();
                    return;
                }
                if (embeddedWindow)
                {
                    if (changing || stopped || (embedded != null && embedded.Current(lights))) return;
                    if (embedded == null)
                    {
                        var path = EmbeddedTitle.Inspect(window, observedEmbedded);
                        if (path == observedEmbedded && (path == null || !path.Current(null))) return;
                    }
                    Rebind();
                    return;
                }
                if (groupWindow)
                {
                    if (changing || stopped || GroupCurrent()) return;
                    if (grouped == null)
                    {
                        var path = GroupTitle.Inspect(window, observedGroup);
                        if (path == observedGroup && (path == null || !path.Current(null))) return;
                    }
                    Rebind();
                    return;
                }
                if (!changing && !stopped && observedPanel != null && !SameSlotPath(observedPanel))
                {
                    // A template can replace the presenter without replacing
                    // the content or causing any change in its size.
                    if (clickWindow) ObserveClick(clickPath);
                    else if (imageWindow) ObserveImage(imagePath);
                    else ObserveRole(observedPanel);
                }
                if (clickWindow)
                {
                    if (changing || stopped) return;
                    if (ClickCurrent())
                    {
                        if (clickRow.ArtClose != null) clickRow.AlignClose();
                        return;
                    }
                    if (clickRow == null)
                    {
                        var path = ClickTitle.Inspect(window, clickPath);
                        if (path == clickPath && (path == null || !path.CanMount())) return;
                    }
                    Rebind();
                    return;
                }
                if (imageWindow)
                {
                    if (!changing && !stopped && !ImageCurrent()) Rebind();
                    return;
                }
                if (ribbonWindow)
                {
                    if (changing || stopped) return;
                    if (ribbon == null || !ribbon.Current()) Rebind();
                    else if (!ribbon.SameRows())
                    {
                        CancelTitlePress();
                        ObserveRibbon();
                    }
                    return;
                }
                // Compare cached identities without allocating on unrelated
                // layout passes. Only the title and its caption groups matter.
                if (changing || stopped || (row == null && window.WindowStyle != WindowStyle.None && !UiTitle.CustomChrome(window)))
                    return;
                if (row != null && (viewBar != null ? ViewTitle.Slot(window, viewBar) :
                        uiBar != null ? UiTitle.CustomChrome(window) : window.WindowStyle == WindowStyle.None) &&
                    TitleSlot(window, row) && BelongsToWindow(row) && SameChildren())
                    return;
                Rebind();
            }

            bool BelongsToWindow(Panel panel)
            {
                var bar = UiTitle.Host(panel);
                if (bar != null && UiTitle.Message(window))
                    return bar == uiBar && panel.TemplatedParent == window && window.IsAncestorOf(panel);
                if (bar != null)
                    return VisualTreeHelper.GetParent(bar) == window.Content && VisualTreeHelper.GetParent(panel) == bar;
                var view = ViewTitle.Host(panel);
                if (view != null)
                    return view.Parent == window.Content && view.IsAncestorOf(panel);
                if (panel.TemplatedParent == window)
                    return window.IsAncestorOf(panel);
                return window.Content != null && VisualTreeHelper.GetParent(panel) == window.Content;
            }

            // The original slot can disappear and return within one dispatcher
            // turn. Cancel the input immediately, even if layout work for a
            // previous change is already queued. No extra layout is needed.
            void CancelTitlePress()
            {
                foreach (var control in controls) control.CancelPress();
            }

            void StripChanged()
            {
                // Collection mutation is still in progress. Finish in the same
                // pre-render pass as any pending title or direction change.
                repairStrip = true;
                QueueRebind();
            }

            void RepairStrip()
            {
                repairStrip = false;
                strip.Changed = null;
                try
                {
                    for (int i = 0; i < controls.Length; ++i)
                    {
                        var light = controls[i];
                        if (i < strip.Children.Count && strip.Children[i] == light) continue;
                        if (light.Parent == strip) strip.Children.Remove(light);
                        else if (light.Parent != null || VisualTreeHelper.GetParent(light) != null)
                        {
                            // Never take a control back from another host.
                            Stop();
                            return;
                        }
                        strip.Children.Insert(i, light);
                    }
                }
                finally { if (!stopped) strip.Changed = StripChanged; }
            }

            void QueueRebind()
            {
                if (changing || stopped) return;
                CancelTitlePress();
                if (queued || stopped) return;
                queued = true;
                source.Dispatcher.BeginInvoke(DispatcherPriority.DataBind, new Action(Rebind));
            }

            // A mirror of the same dialog only moves the Grid column. Keep
            // the strip, the original controls and their suppression attached.
            // Revalidate the old placement first, then the newly arranged row.
            void MirrorDialog()
            {
                if (clickRow != null && clickRow.Search != null) clickRow.Search.Mirror(lights);
                if (clickRow != null && row is DockPanel && DockPanel.GetDock(lights) != clickRow.Edge)
                    DockPanel.SetDock(lights, clickRow.Edge);
                if (columns == null || row == null || row.FlowDirection == columns.MountedDirection ||
                    !columns.LayoutIntact()) return;
                if (clickRow != null ? !clickRow.Current(lights, columns.MountedDirection) :
                    image == null || !image.Current(lights)) return;
                UpdateButtons(new Title { Row = row, Buttons = originals, ClickRow = clickRow, Image = image });
            }

            void Rebind()
            {
                queued = false;
                if (changing || stopped)
                    return;
                changing = true;
                try
                {
                    if (repairStrip) RepairStrip();
                    if (stopped) return;
                    if (iconWindow)
                    {
                        if (icons == null || (!icons.Current() && !icons.Mirror()))
                        {
                            ChangeIcons(null);
                            var next = IconTitle.Read(window);
                            if (next != null) ChangeIcons(next);
                        }
                        return;
                    }
                    if (stockWindow) { RebindStock(); return; }
                    if (embeddedWindow)
                    {
                        RebindEmbedded();
                        return;
                    }
                    if (groupWindow)
                    {
                        if (grouped != null && grouped.Solo)
                            lights.HorizontalAlignment = grouped.Alignment;
                        else if (grouped != null && columns != null && columns.MountedDirection != row.FlowDirection &&
                            columns.LayoutIntact() && grouped.Current(lights, columns.MountedDirection))
                            UpdateButtons(new Title { Row = row, Buttons = originals, Grouped = grouped });
                        if (GroupCurrent()) RefreshCommands();
                        else
                        {
                            ChangeGroup(null);
                            var path = GroupTitle.Inspect(window, observedGroup);
                            ObserveGroup(path);
                            if (path != null && path.Current(null)) ChangeGroup(path);
                        }
                        return;
                    }
                    if (clickWindow || imageWindow) MirrorDialog();
                    if (clickWindow)
                    {
                        if (!ClickCurrent())
                        {
                            ChangeClick(null);
                            ObserveClick(ClickTitle.Inspect(window, clickPath));
                            if (clickPath != null && clickPath.CanMount()) ChangeClick(clickPath);
                        }
                        return;
                    }
                    if (imageWindow)
                    {
                        if (image != null) image.RefreshGlyph();
                        if (!ImageCurrent())
                        {
                            ChangeImage(null);
                            ObserveImage(ImageTitle.Inspect(window, imagePath));
                            if (imagePath != null && imagePath.CanMount()) ChangeImage(imagePath);
                        }
                        return;
                    }
                    if (ribbonWindow)
                    {
                        if (ribbon == null || !ribbon.Current())
                        {
                            if (ribbon != null && ribbon.AwaitingTemplate()) return;
                            if (ribbon == null && observedRibbonRoot != RibbonRoot()) ObserveRibbon();
                            if (ribbon == null && ribbonHitTarget != null && !window.IsAncestorOf(ribbonHitTarget))
                                WatchRibbonHit(null);
                            var next = RibbonTitle.Read(window, ribbon, WatchRibbonHit);
                            if (next != null) ChangeRibbon(next);
                            else if (ribbon != null)
                            {
                                ChangeRibbon(null);
                                next = RibbonTitle.Read(window, null, WatchRibbonHit);
                                if (next != null) ChangeRibbon(next);
                            }
                        }
                        else RefreshCommands();
                        return;
                    }
                    var nextRow = FindRow(window);
                    // A page can reuse the same panel as a toolbar. Keep
                    // its role and slot subscriptions until it leaves the root.
                    if (nextRow == null && observedPanel != null &&
                        (!BelongsToWindow(observedPanel) || (window.WindowStyle != WindowStyle.None && UiTitle.Host(observedPanel) == null && ViewTitle.Host(observedPanel) == null)))
                        ObserveRole(null);
                    if (nextRow != null)
                        ObserveRole(nextRow);
                    if (row != nextRow || (row != null && UiTitle.Message(window) && uiBar != UiTitle.Host(row)))
                    {
                        ClearRow();
                        if (nextRow != null)
                            WatchRow(nextRow);
                    }
                    if (row != null)
                    {
                        UpdateButtons(FindTitle(window, row, columns));
                        WatchChildren();
                    }
                }
                catch { Stop(); }
                finally
                {
                    try { SyncNativeCaption(); }
                    catch { Stop(); }
                    changing = false;
                    restore.EndEdit();
                }
            }

            public bool Start(Title initial, IntPtr adapter)
            {
                changing = true;
                try
                {
                    ribbonWindow = initial.Ribbon != null;
                    imageWindow = initial.Image != null;
                    clickWindow = initial.ClickRow != null;
                    groupWindow = initial.Grouped != null;
                    embeddedWindow = initial.Embedded != null;
                    stockWindow = initial.Stock;
                    if (stockWindow || (groupWindow && initial.Grouped.Native)) CaptureInitialZoomMenu();
                    iconWindow = initial.Icons != null;
                    if (iconWindow)
                    {
                        ((StackPanel)lights.Child).IsEnabled = IsWindowEnabled(hwnd);
                        ChangeIcons(initial.Icons);
                    }
                    else if (stockWindow)
                    {
                        strip.Loaded += StripLoaded;
                        RebindStock();
                        if (stock == null) return false;
                        stockTemplate.AddValueChanged(window, StockTemplateChanged);
                        stockChrome.AddValueChanged(window, WindowChanged);
                        direction.AddValueChanged(window, WindowChanged);
                    }
                    else if (embeddedWindow)
                    {
                        lights.Padding = CompactPadding;
                        ((StackPanel)lights.Child).Children.Clear();
                        ((StackPanel)lights.Child).IsEnabled = IsWindowEnabled(hwnd);
                        ObserveEmbedded(initial.Embedded);
                        if (!initial.Embedded.Dormant())
                        {
                            ChangeEmbedded(initial.Embedded);
                            if (embedded == null) return false;
                        }
                    }
                    else if (groupWindow)
                    {
                        ObserveGroup(initial.Grouped);
                        ChangeGroup(initial.Grouped);
                        if (grouped == null) return false;
                    }
                    else if (clickWindow)
                        ChangeClick(initial.ClickRow);
                    else if (imageWindow)
                        ChangeImage(initial.Image);
                    else if (ribbonWindow)
                        ChangeRibbon(initial.Ribbon);
                    else
                    {
                        WatchRow(initial.Row);
                        UpdateButtons(initial);
                        WatchChildren();
                    }
                    SyncNativeCaption();
                }
                finally { changing = false; }
                // Embedded titles manage a separate set of command buttons.
                if (!embeddedWindow) strip.Changed = StripChanged;
                if (!stockWindow) strip.Loaded += StripLoaded;
                QueueFrameInset();
                source.AddHook(Hook);
                source.Disposed += SourceDisposed;
                windowStyle.AddValueChanged(window, WindowChanged);
                resizeMode.AddValueChanged(window, WindowChanged);
                windowContent.AddValueChanged(window, WindowChanged);
                if (!stockWindow) window.LayoutUpdated += TitleLayoutUpdated;
                window.StateChanged += WindowStateChanged;
                published = true;
                if (!SetProp(hwnd, Owner, owner) || !SetProp(hwnd, Inline, new IntPtr(3)) || !SetProp(hwnd, Adapter, adapter) ||
                    !restore.Publish(hwnd, owner))
                    return false;
                ownerWait = ThreadPool.RegisterWaitForSingleObject(process, (state, timedOut) =>
                    source.Dispatcher.BeginInvoke(new Action(() => restore.Request(changing))), null, Timeout.Infinite, true);
                window.UpdateLayout();
                return true;
            }

            void WindowChanged(object sender, EventArgs e)
            {
                if (sender == window || sender is Border) QueueFrameInset();
                if (embedded != null && !changing && !stopped) RetireEmbedded();
                QueueRebind();
            }

            void SourceDisposed(object sender, EventArgs e) { Stop(); }

            public void Stop()
            {
                if (stopped)
                    return;
                stopped = true;
                strip.Loaded -= StripLoaded;
                if (pendingInset != null) pendingInset.Abort();
                pendingInset = null;
                strip.Changed = null;
                UnwatchDialogs();
                if (modalParent != IntPtr.Zero && GetProp(modalParent, OwnedDialog) == hwnd)
                    RemoveProp(modalParent, OwnedDialog);
                window.LayoutUpdated -= TitleLayoutUpdated;
                if (stockWindow)
                {
                    stockTemplate.RemoveValueChanged(window, StockTemplateChanged);
                    stockChrome.RemoveValueChanged(window, WindowChanged);
                    direction.RemoveValueChanged(window, WindowChanged);
                }
                WatchCompactRow(null);
                imagePath = null;
                clickPath = null;
                WatchRibbonHit(null);
                ObserveRole(null);
                window.StateChanged -= WindowStateChanged;
                source.Disposed -= SourceDisposed;
                windowStyle.RemoveValueChanged(window, WindowChanged);
                resizeMode.RemoveValueChanged(window, WindowChanged);
                windowContent.RemoveValueChanged(window, WindowChanged);
                if (!source.IsDisposed)
                    source.RemoveHook(Hook);
                if (ownerWait != null)
                    ownerWait.Unregister(null);
                // Restore the frame bit before WindowChrome recomputes its
                // original glass hit regions.
                bool restoreDialog = nativeCaption.RetiredFrame && grouped != null && grouped.Dialog;
                SyncNativeCaption();
                try
                {
                    ClearRow();
                    // Refresh USER32's close bounds after WindowChrome has restored
                    // its glass. Keep the current activation and suppress painting.
                    if (restoreDialog && !source.IsDisposed && GetActiveWindow() == hwnd)
                        source.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => {
                            if (!source.IsDisposed && source.Handle == hwnd && GetActiveWindow() == hwnd &&
                                GetProp(hwnd, Owner) == IntPtr.Zero)
                                DefWindowProcW(hwnd, 0x0086, new IntPtr(1), new IntPtr(-1));
                        }));
                }
                finally
                {
                    process.Dispose();
                    if (published)
                    {
                        restore.Unpublish();
                        RemoveProp(hwnd, Owner);
                        RemoveProp(hwnd, Inline);
                        RemoveProp(hwnd, Adapter);
                        RemoveProp(hwnd, AttachTiming);
                        RemoveProp(hwnd, SynchronousStartup);
                    }
                }
            }

            bool CanPrepareDialog()
            {
                if (stopped || changing || GetProp(hwnd, Owner) != owner || GetProp(hwnd, OwnedDialog) != IntPtr.Zero)
                    return false;
                var controller = GetProp(owner, HostParent);
                return controller != IntPtr.Zero && GetProp(controller, AutomaticDialogs) == controller;
            }

            void UnwatchDialogs()
            {
                if (pendingDialogs == null)
                    return;
                foreach (var dialog in pendingDialogs)
                {
                    dialog.SourceInitialized -= DialogInitialized;
                    dialog.SizeChanged -= StockDialogSized;
                }
                pendingDialogs = null;
                if (GetProp(hwnd, AwaitingDialog) == owner)
                    RemoveProp(hwnd, AwaitingDialog);
            }

            // ShowDialog disables its owner before creating the modal HWND.
            // Observe only its new, same-dispatcher windows with an original title row.
            void OwnerEnabled(bool enabled)
            {
                UnwatchDialogs();
                if (enabled || !CanPrepareDialog())
                    return;
                foreach (Window dialog in window.OwnedWindows)
                {
                    if (dialog.Dispatcher != window.Dispatcher || dialog.IsLoaded ||
                        new WindowInteropHelper(dialog).Handle != IntPtr.Zero ||
                        (!StockFrame.Candidate(dialog) && FindTitle(dialog, FindRow(dialog)) == null))
                        continue;
                    if (pendingDialogs == null)
                        pendingDialogs = new List<Window>();
                    pendingDialogs.Add(dialog);
                    if (StockFrame.Candidate(dialog)) dialog.SizeChanged += StockDialogSized;
                    else dialog.SourceInitialized += DialogInitialized;
                }
                if (pendingDialogs != null && !SetProp(hwnd, AwaitingDialog, owner))
                    UnwatchDialogs();
            }

            void DialogInitialized(object sender, EventArgs e)
            {
                var dialog = (Window)sender;
                dialog.SourceInitialized -= DialogInitialized;
                if (pendingDialogs != null)
                    pendingDialogs.Remove(dialog);
                try
                {
                    if (!CanPrepareDialog() || dialog.Owner != window || dialog.IsLoaded || IsWindowEnabled(hwnd))
                        return;
                    var child = new WindowInteropHelper(dialog).Handle;
                    // WPF can report IsVisible before the HWND is shown. Never
                    // change an already displayed title or compete with a request.
                    if (child == IntPtr.Zero || IsWindowVisible(child) || GetWindow(child, 4 /* GW_OWNER */) != hwnd ||
                        GetProp(child, Request) != IntPtr.Zero || GetProp(child, Owner) != IntPtr.Zero)
                        return;
                    var childSource = HwndSource.FromHwnd(child);
                    if (childSource != null && !childSource.IsDisposed && childSource.Dispatcher == source.Dispatcher)
                        AttachWindow(childSource, dialog, owner, GetProp(hwnd, Adapter), hwnd);
                }
                catch { /* Leave the application's ShowDialog path intact. */ }
                finally
                {
                    if (pendingDialogs != null && pendingDialogs.Count == 0)
                        UnwatchDialogs();
                }
            }

            public bool PublishDialog(IntPtr parent)
            {
                modalParent = parent;
                return GetProp(parent, Owner) == owner && GetProp(parent, AwaitingDialog) == owner &&
                       !IsWindowVisible(hwnd) && GetProp(hwnd, Owner) == owner &&
                       SetProp(hwnd, AttachTiming, new IntPtr(1)) && SetProp(hwnd, SynchronousStartup, owner) &&
                       SetProp(parent, OwnedDialog, hwnd);
            }

            // Without a WPF root a pre-show UIA query can cache the MSAA
            // fallback even after Show. Expose only the native host during
            // this gap. The peer retains no reference to the window or lease.
            [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
            sealed class HiddenRibbonProvider : IRawElementProviderSimple
            {
                public HiddenRibbonProvider(IntPtr hwnd)
                {
                    HostRawElementProvider = AutomationInteropProvider.HostProviderFromHandle(hwnd);
                }
                public ProviderOptions ProviderOptions { get { return ProviderOptions.ServerSideProvider; } }
                public IRawElementProviderSimple HostRawElementProvider { get; private set; }
                public object GetPatternProvider(int id) { return null; }
                public object GetPropertyValue(int id) { return null; }
            }

            internal static IntPtr HiddenRibbonRoot(IntPtr handle, IntPtr w, IntPtr l)
            {
                return AutomationInteropProvider.ReturnRawElementProvider(handle, w, l,
                    new HiddenRibbonProvider(handle));
            }

            // A move or a nested menu can end with the same title and bindings.
            // Retire input synchronously, including a Click still bubbling to its command.
            static bool InterruptsTitlePress(int message, IntPtr w, IntPtr l)
            {
                switch (message)
                {
                    case 0x0047: // WM_WINDOWPOSCHANGED
                        if (l == IntPtr.Zero) return false;
                        // WINDOWPOS.flags follows two handles and four INTs.
                        // Ignore stacking-only changes (SWP_NOSIZE | SWP_NOMOVE).
                        int flags = Marshal.ReadInt32(l, 2 * IntPtr.Size + 4 * sizeof(int));
                        return (flags & 3) != 3 || (flags & 0xC0) != 0; // show/hide
                    case 0x0006: // WM_ACTIVATE
                        return (w.ToInt64() & 0xffff) == 0;
                    case 0x0018: // WM_SHOWWINDOW
                    case 0x001C: // WM_ACTIVATEAPP
                        return w == IntPtr.Zero;
                    case 0x001A: // WM_SETTINGCHANGE: nonclient metrics or high contrast
                        return w.ToInt64() == 0x2A || w.ToInt64() == 0x43;
                    case 0x0015: // WM_SYSCOLORCHANGE
                    case 0x001F: // WM_CANCELMODE
                    case 0x0211: // WM_ENTERMENULOOP
                    case 0x0231: // WM_ENTERSIZEMOVE
                    case 0x02E0: // WM_DPICHANGED
                    case 0x007E: // WM_DISPLAYCHANGE
                    case 0x031E: // WM_DWMCOMPOSITIONCHANGED
                    case 0x0320: // WM_DWMCOLORIZATIONCOLORCHANGED
                    case 0x031A: // WM_THEMECHANGED
                        return true;
                    default:
                        return false;
                }
            }

            IntPtr Hook(IntPtr handle, int message, IntPtr w, IntPtr l, ref bool handled)
            {
                if (message == 0x02e0 || message == 0x031a || (message == 0x0018 && w != IntPtr.Zero) ||
                    (message == 0x0047 && l != IntPtr.Zero && (Marshal.ReadInt32(l, 2 * IntPtr.Size + 16) & 0x20) != 0))
                    QueueFrameInset();
                if (!stopped && !changing && message == 6 && (w.ToInt64() & 0xffff) == 0)
                {
                    var lease = restore.DialogLease(l);
                    if (lease != IntPtr.Zero)
                    {
                        var child = HwndSource.FromHwnd(l);
                        if (child != null && !child.IsDisposed && child.Dispatcher == source.Dispatcher)
                        {
                            source.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => {
                                if (!stopped && !changing && !child.IsDisposed && child.Handle == l &&
                                    child.RootVisual is Window)
                                    restore.PresentDialog(l, lease);
                            }));
                        }
                    }
                }
                if (!stopped && InterruptsTitlePress(message, w, l)) CancelTitlePress();
                if (!stopped && message == 0x0215) // WM_CAPTURECHANGED
                    foreach (var control in controls) control.CaptureChanged();
                if (stockWindow)
                {
                    IntPtr response;
                    try
                    {
                        StockMessage(message, w, l, ref handled, out response);
                        if (handled) return response;
                    }
                    catch { QueueRebind(); }
                }
                if ((message == 0x0211 || message == 0x0116 || message == 0x0117 ||
                     message == 0x0125 || message == 0x0212) && (stockWindow || NativeGroup) &&
                    nativeCaption.RetiredFrame && !stopped && !changing)
                    SystemPopupMessage(message, w);
                if (message == 0x007C && !stopped && !nativeCaption.WatchingFrame) nativeCaption.GuardRefresh(w, l);
                if (message == 0x0024 && !stopped && !nativeCaption.WatchingFrame) nativeCaption.PreserveWorkArea(l); // WM_GETMINMAXINFO
                if (message == 0x003D && unchecked((int)l.ToInt64()) == AutomationInteropProvider.RootObjectId &&
                    ribbon != null &&
                    !stopped && !changing && source.RootVisual == null && !IsWindowVisible(hwnd))
                {
                    try
                    {
                        var result = HiddenRibbonRoot(handle, w, l);
                        if (result != IntPtr.Zero) { handled = true; return result; }
                    }
                    catch { /* Preserve the default window provider. */ }
                }
                if (message == 0x003D && unchecked((int)l.ToInt64()) == -2 && // WM_GETOBJECT, OBJID_TITLEBAR
                    !stopped && !changing)
                {
                    try
                    {
                        var result = NativeTitle(w);
                        if (result.ToInt64() > 0) { handled = true; return result; }
                    }
                    catch (Exception) { } // Fall back to the window's own provider.
                    return IntPtr.Zero;
                }
                if (message == 0x000A) // WM_ENABLE
                {
                    // ShowDialog can run a nested dispatcher and return with
                    // the very same binding and title. Retire that input even
                    // when automatic dialog attachment is disabled.
                    if (!stopped && (embeddedWindow || iconWindow))
                    {
                        // Native modal loops can leave the WPF tree enabled.
                        // Keep the new buttons inert while their HWND is disabled.
                        ((StackPanel)lights.Child).IsEnabled = w != IntPtr.Zero;
                        if (w == IntPtr.Zero) WindowChanged(window, EventArgs.Empty);
                    }
                    else if (!stopped && w == IntPtr.Zero) CancelTitlePress();
                    try { OwnerEnabled(w != IntPtr.Zero); }
                    catch { UnwatchDialogs(); }
                    return IntPtr.Zero;
                }
                uint id = unchecked((uint)message);
                if (id == Query)
                {
                    handled = true;
                    return new IntPtr(Ack);
                }
                if (id == Detach || id == ManagedRestore.Queued)
                {
                    handled = true;
                    return restore.Receive(id == ManagedRestore.Queued, w, l, changing);
                }
                if (id == Diagnostics)
                {
                    handled = true;
                    return new IntPtr(Metric(w.ToInt32(), unchecked((int)l.ToInt64())));
                }
                return IntPtr.Zero;
            }

            int Metric(int id, int index)
            {
                if (id == 13)
                    return 3;
                if (clickRow != null && clickRow.ArtClose != null)
                {
                    var close = clickRow.ArtClose;
                    if (!close.IsLoaded || !close.IsVisible || !close.IsArrangeValid || !ClickCurrent()) return 0;
                    if (id == 28) return close.IsEnabled ? 1 : 0;
                    if (id == 9 || id == 10)
                        return (int)Math.Round((id == 9 ? close.ActualWidth : close.ActualHeight) *
                            source.CompositionTarget.TransformToDevice.M11);
                    if ((id == 16 || id == 17) && index == 0)
                    {
                        var point = close.PointToScreen(new Point(close.ActualWidth / 2, close.ActualHeight / 2));
                        return (int)Math.Round(id == 16 ? point.X : point.Y);
                    }
                    return 0;
                }
                if (!lights.IsLoaded) return 0;
                if (iconWindow)
                {
                    if (icons == null || !icons.Current() || !lights.IsVisible) return 0;
                    if (id == 12 || id == 15) return icons.OriginalCount(id == 12);
                }
                else if (row == null || (saved.Count == 0 && ribbon == null && stock == null && !NativeGroup))
                    return 0;
                if (id == 12 || id == 15)
                {
                    int count = 0;
                    foreach (var button in saved.Keys)
                        if (id == 12 ? button.IsVisible : button.IsEnabled || button.IsHitTestVisible)
                            ++count;
                    return count;
                }
                // Metric 18 and 19 are reserved for preparation and frame errors.
                if (id == 28) return controls.Count(c => c.IsVisible && c.IsEnabled);
                if (id == 29) return grouped != null && grouped.Dialog ? 1 : 0;
                if (id == 16 || id == 17)
                {
                    if (index < 0 || index >= controls.Length) return 0;
                    var button = controls[index];
                    if (!button.IsLoaded || !button.IsVisible || !button.IsArrangeValid) return 0;
                    var center = button.PointToScreen(new Point(button.ActualWidth / 2, button.ActualHeight / 2));
                    return (int)Math.Round(id == 16 ? center.X : center.Y);
                }
                var scale = source.CompositionTarget.TransformToDevice;
                switch (id)
                {
                    case 9: return (int)Math.Round(lights.ActualWidth * scale.M11);
                    case 10: return (int)Math.Round(lights.ActualHeight * scale.M22);
                    default: return 0;
                }
            }
        }

        public static int Attach(string value)
        {
            try
            {
                var fields = value.Split('|');
                var source = Source(value);
                if (source == null || !source.Dispatcher.CheckAccess())
                    return Unsupported;
                var page = PageCaption.Read(source, true);
                if (page != null)
                    return page.Attach(new IntPtr(long.Parse(fields[1])), new IntPtr(long.Parse(fields[2])));
                return AttachWindow(source, LayoutWindow(source), new IntPtr(long.Parse(fields[1])),
                                    new IntPtr(long.Parse(fields[2])), IntPtr.Zero);
            }
            catch { return Unsupported; }
        }

        static int AttachWindow(HwndSource source, Window window, IntPtr owner, IntPtr adapter, IntPtr parent)
        {
            Lease lease = null;
            OwnerProcess process = null;
            try
            {
                var title = window == null ? null : FindTitle(window, FindRow(window));
                if (title == null)
                    return Unsupported;
                if (GetProp(source.Handle, Owner) != IntPtr.Zero)
                    return 183;
                uint pid;
                if (GetWindowThreadProcessId(owner, out pid) == 0)
                    return 5;
                var handle = OpenProcess(0x100000, false, pid);
                if (handle == IntPtr.Zero)
                    return 5;
                process = new OwnerProcess(handle);
                lease = new Lease(source, window, owner, process);
                if (lease.Start(title, adapter) && (parent == IntPtr.Zero || lease.PublishDialog(parent)))
                    return 0;
                lease.Stop();
                return 5;
            }
            catch
            {
                try
                {
                    if (lease != null)
                        lease.Stop();
                    else if (process != null)
                        process.Dispose();
                }
                catch { }
                return Unsupported;
            }
        }
    }
}
