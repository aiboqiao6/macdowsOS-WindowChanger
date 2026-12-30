using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Shell;

namespace Macdows.WpfInline
{
    // The Ribbon owns the title DockPanel. A RibbonWindow may have either
    // system glass buttons or four WPF commands in its outer template.
    internal sealed class RibbonTitle
    {
        readonly Window window;
        readonly Panel root;
        readonly Panel iconParent;
        readonly Button[] captions;
        List<CaptionPropertySuppression> suppressed;
        static readonly string[] Parts = { "PART_CloseWindowButton", "PART_MinimizeWindowButton",
            "PART_MaximizeWindowButton", "PART_RestoreWindowButton" };
        static readonly System.Windows.Input.RoutedCommand[] Commands = { SystemCommands.CloseWindowCommand,
            SystemCommands.MinimizeWindowCommand, SystemCommands.MaximizeWindowCommand, SystemCommands.RestoreWindowCommand };
        readonly Control ribbon;
        readonly ContentControl buttonSpace, iconSpace;
        readonly FrameworkElement title;
        readonly Image icon;
        readonly int iconIndex;
        readonly WindowChrome original;
        WindowChrome replacement;
        Border strip;
        CaptionAccess access;
        public readonly DockPanel Dock;

        // RibbonAutomationPeer explicitly lists its own children, omitting
        // the DockPanel where the original icon and caption now live. Leave
        // a non-drawing peer in the vacated icon slot in the outer template.
        // Its children are the real peers, with their own bounds and commands.
        sealed class CaptionAccess : FrameworkElement
        {
            public RibbonTitle Title;
            public CaptionAccess(RibbonTitle title)
            {
                Title = title;
                Style = null;
                IsHitTestVisible = false;
                Focusable = false;
                HorizontalAlignment = HorizontalAlignment.Left;
                VerticalAlignment = VerticalAlignment.Top;
            }
            protected override AutomationPeer OnCreateAutomationPeer() { return new AccessPeer(this); }

            sealed class AccessPeer : FrameworkElementAutomationPeer
            {
                public AccessPeer(CaptionAccess element) : base(element) {}
                protected override bool IsControlElementCore() { return false; }
                protected override bool IsContentElementCore() { return false; }
                protected override List<AutomationPeer> GetChildrenCore()
                {
                    var title = ((CaptionAccess)Owner).Title;
                    if (title == null || title.strip == null || title.strip.Parent != title.Dock ||
                        title.icon.Parent != title.Dock) return null;
                    var panel = title.strip.Child as StackPanel;
                    if (panel == null) return null;
                    var peers = new List<AutomationPeer>();
                    foreach (UIElement element in panel.Children)
                    {
                        var button = element as Button;
                        if (button == null) continue;
                        var peer = UIElementAutomationPeer.CreatePeerForElement(button);
                        if (peer != null) peers.Add(peer);
                    }
                    var image = UIElementAutomationPeer.CreatePeerForElement(title.icon);
                    if (image != null) peers.Add(image);
                    return peers;
                }
            }
        }

        static bool FrameworkType(DependencyObject element, string name)
        {
            if (element == null) return false;
            for (var t = element.GetType(); t != null; t = t.BaseType)
                if (t.Name == name && t.Namespace == "System.Windows.Controls.Ribbon" &&
                    t.Assembly.GetName().Name == "System.Windows.Controls.Ribbon")
                    return true;
            return false;
        }

        public static bool IsRibbon(DependencyObject item) { return FrameworkType(item, "Ribbon"); }
        public static bool IsWindow(Window item) { return FrameworkType(item, "RibbonWindow"); }

        static bool Fits(RowDefinition line)
        {
            if (line == null) return true;
            var height = line.Height;
            return line.MaxHeight >= Entry.LightDiameter && (height.IsAuto ||
                (height.IsStar ? height.Value > 0 : height.Value >= Entry.LightDiameter));
        }

        static RowDefinition First(Grid grid)
        {
            return grid == null || grid.RowDefinitions.Count == 0 ? null : grid.RowDefinitions[0];
        }

        static bool Stretched(FrameworkElement element)
        {
            return element.Visibility == Visibility.Visible && element.MaxHeight >= Entry.LightDiameter &&
                (double.IsNaN(element.Height) || element.Height >= Entry.LightDiameter) &&
                element.HorizontalAlignment == HorizontalAlignment.Stretch && double.IsNaN(element.Width) &&
                double.IsPositiveInfinity(element.MaxWidth) && element.Margin.Left == 0 && element.Margin.Right == 0 &&
                element.RenderTransform.Value.IsIdentity && element.LayoutTransform.Value.IsIdentity;
        }

        static bool FirstRow(Grid grid, FrameworkElement child)
        {
            return Grid.GetRow(child) == 0 && Grid.GetColumn(child) == 0 &&
                Grid.GetColumnSpan(child) >= grid.ColumnDefinitions.Count &&
                Fits(First(grid)) && Stretched(grid) && Stretched(child);
        }

        static bool TopSlot(Panel root, Control ribbon)
        {
            var grid = root as Grid;
            if (grid != null)
                return grid.RowDefinitions.Count >= 2 && grid.RowDefinitions[0].Height.IsAuto &&
                    FirstRow(grid, ribbon);
            return FirstRibbon(root) == ribbon && Stretched(root) && Stretched(ribbon);
        }

        static bool Slot(Panel root, Control ribbon, DockPanel dock)
        {
            var body = VisualTreeHelper.GetParent(dock) as Grid;
            return ribbon.Parent == root && TopSlot(root, ribbon) && body != null &&
                VisualTreeHelper.GetParent(body) == ribbon && FirstRow(body, dock) && dock.LastChildFill &&
                dock.IsHitTestVisible;
        }

        // A host can repurpose a caption without invalidating layout. Keep
        // observing the template even while its commands belong to the host.
        public static void WatchCommands(Window window, Action<DependencyObject, DependencyProperty> watch)
        {
            var template = window.Template;
            if (template == null) return;
            foreach (var name in Parts)
            {
                var button = template.FindName(name, window) as Button;
                if (button == null || button.TemplatedParent != window) continue;
                watch(button, Button.CommandProperty);
                watch(button, Button.CommandTargetProperty);
                watch(button, Button.CommandParameterProperty);
                watch(button, WindowChrome.IsHitTestVisibleInChromeProperty);
            }
        }

        static bool Matches(Button button, Window window, int index)
        {
            return button != null && button.TemplatedParent == window &&
                button.Command == Commands[index] && button.CommandParameter == null &&
                (button.CommandTarget == null || button.CommandTarget == window) &&
                WindowChrome.GetIsHitTestVisibleInChrome(button);
        }

        static Button[] ReadCaptions(Window window, Panel icons, RibbonTitle mounted)
        {
            var template = window.Template;
            var basic = template.FindName("TitleGrid", window) as Grid;
            var generic = template.FindName("ButtonPanel", window) as Grid;
            if (basic == null && generic == null)
            {
                foreach (var part in Parts)
                    if (template.FindName(part, window) != null) return null;
                return icons is Grid ? Array.Empty<Button>() : null;
            }
            if (basic != null && generic != null) return null;
            var owner = basic ?? generic;
            if (owner.TemplatedParent != window || (generic != null ? icons != generic :
                !(icons is StackPanel) || icons.Parent != basic)) return null;
            var array = new Button[Parts.Length];
            for (int i = 0; i < array.Length; ++i)
            {
                var button = template.FindName(Parts[i], window) as Button;
                if (!Matches(button, window, i) || !owner.IsAncestorOf(button) ||
                    (mounted != null && (mounted.captions.Length != array.Length || mounted.captions[i] != button)))
                    return null;
                array[i] = button;
            }
            return array;
        }

        internal static Control FirstRibbon(Panel root)
        {
            var panel = root as DockPanel;
            if (panel != null)
            {
                // Bottom docks consume height without moving either top corner.
                // The final fill child has no dock edge of its own.
                if (!panel.LastChildFill) return null;
                for (int i = 0; i < panel.Children.Count - 1; ++i)
                {
                    var child = panel.Children[i];
                    if (child.Visibility == Visibility.Collapsed) continue;
                    var side = DockPanel.GetDock(child);
                    if (side == System.Windows.Controls.Dock.Bottom) continue;
                    return side == System.Windows.Controls.Dock.Top && IsRibbon(child) ? (Control)child : null;
                }
                return null;
            }
            if (!(root is Grid)) return null;
            Control result = null;
            foreach (UIElement child in root.Children)
            {
                if (Grid.GetRow(child) != 0 || child.Visibility == Visibility.Collapsed) continue;
                if (result != null || !IsRibbon(child)) return null;
                result = (Control)child;
            }
            return result;
        }

        public static RibbonTitle Read(Window window, RibbonTitle mounted = null, Action<DockPanel> blocked = null)
        {
            var root = window.Content as Panel;
            var chrome = WindowChrome.GetWindowChrome(window);
            if (mounted != null)
            {
                if (mounted.replacement != chrome || chrome == null || chrome.UseAeroCaptionButtons ||
                    chrome.GlassFrameThickness != new Thickness()) return null;
                chrome = mounted.original;
            }
            if (root == null || window.Template == null || window.WindowStyle == WindowStyle.None ||
                chrome == null || chrome.CaptionHeight <= 0 ||
                (mounted == null && DependencyPropertyHelper.GetValueSource(window, WindowChrome.WindowChromeProperty).IsCurrent))
                return null;
            var ribbon = FirstRibbon(root);
            if (ribbon == null || ribbon.Template == null) return null;
            var title = ribbon.Template.FindName("PART_TitlePanel", ribbon) as FrameworkElement;
            var dock = title == null ? null : VisualTreeHelper.GetParent(title) as DockPanel;
            // Hit testing may return without a new measure or arrange pass.
            if (dock != null && !dock.IsHitTestVisible && dock.TemplatedParent == ribbon && blocked != null)
                blocked(dock);
            var buttons = ribbon.Template.FindName("windowButtonPlaceHolder", ribbon) as ContentControl;
            var padding = ribbon.Template.FindName("windowIconPadding", ribbon) as ContentControl;
            // The outer template and the Ribbon can change independently.
            var icon = window.Template.FindName("PART_Icon", window) as Image;
            var icons = icon == null ? null : VisualTreeHelper.GetParent(icon) as Panel;
            var sameDock = mounted != null && dock == mounted.Dock;
            var sameWindowParts = mounted != null && icon != null && icon == mounted.icon;
            if (sameWindowParts)
            {
                if (icon.Parent != mounted.Dock || sameDock) return null;
                icons = mounted.iconParent;
            }
            if (sameDock && (buttons != mounted.buttonSpace || padding != mounted.iconSpace ||
                dock.Children.Count != 5 || dock.Children[0] != mounted.strip || dock.Children[1] != mounted.icon))
                return null;
            // WPF can reset both current visibility values to the base
            // template defaults while reconnecting this same title dock.
            // Both placeholders start collapsed before RibbonWindow loads.
            // Only admit that pair while preparing this specific hidden root.
            if (dock == null || icon == null || icons == null || buttons == null || padding == null ||
                !Slot(root, ribbon, dock) || dock.Children.Count != (sameDock ? 5 : 3) ||
                dock.Children[dock.Children.Count - 1] != title ||
                buttons.Parent != dock || padding.Parent != dock || buttons.Content != null || padding.Content != null ||
                buttons.IsHitTestVisible || padding.IsHitTestVisible || icon.TemplatedParent != window ||
                !WindowChrome.GetIsHitTestVisibleInChrome(icon) || !window.IsAncestorOf(icons) ||
                (!sameDock && !(Entry.PreparingRibbon == window && window.IsAncestorOf(dock) &&
                    buttons.Visibility == Visibility.Collapsed && padding.Visibility == Visibility.Collapsed) &&
                    (buttons.Visibility != Visibility.Visible || padding.Visibility != Visibility.Visible)) ||
                buttons.Visibility == Visibility.Hidden || padding.Visibility == Visibility.Hidden ||
                dock.TemplatedParent != ribbon || title.TemplatedParent != ribbon)
                return null;
            var commands = ReadCaptions(window, icons, sameWindowParts ? mounted : null);
            if (commands == null || (commands.Length == 0 && (!SystemParameters.IsGlassEnabled ||
                !chrome.UseAeroCaptionButtons || chrome.GlassFrameThickness.Top == 0))) return null;
            return new RibbonTitle(window, root, ribbon, dock, title, buttons, padding, icon, icons, commands, chrome,
                sameWindowParts ? mounted.iconIndex : icons.Children.IndexOf(icon));
        }

        RibbonTitle(Window window, Panel root, Control ribbon, DockPanel dock, FrameworkElement title,
                    ContentControl buttons, ContentControl padding, Image icon, Panel icons, Button[] commands, WindowChrome chrome, int index)
        {
            this.window = window;
            this.root = root;
            this.ribbon = ribbon;
            Dock = dock;
            this.title = title;
            buttonSpace = buttons;
            iconSpace = padding;
            this.icon = icon;
            iconParent = icons;
            captions = commands;
            iconIndex = index;
            original = chrome;
        }

        Grid watchedBody;
        RowDefinition outer, inner;

        UIElement[] precedingDocks;

        bool SameDocks()
        {
            var panel = root as DockPanel;
            if (panel == null) return true;
            if (precedingDocks == null || panel.Children.Count <= precedingDocks.Length + 1) return false;
            for (int i = 0; i < precedingDocks.Length; ++i)
                if (panel.Children[i] != precedingDocks[i]) return false;
            return panel.Children[precedingDocks.Length] == ribbon && FirstRibbon(panel) == ribbon;
        }

        public bool SameRows()
        {
            return watchedBody == VisualTreeHelper.GetParent(Dock) && watchedBody != null &&
                First(root as Grid) == outer && First(watchedBody) == inner &&
                SameDocks();
        }

        public void WatchHeights(Action<DependencyObject, DependencyProperty> watch)
        {
            watchedBody = (Grid)VisualTreeHelper.GetParent(Dock);
            outer = First(root as Grid);
            var panel = root as DockPanel;
            if (panel != null)
            {
                int count = panel.Children.IndexOf(ribbon);
                precedingDocks = new UIElement[Math.Max(count, 0)];
                for (int i = 0; i < count; ++i)
                {
                    var child = precedingDocks[i] = panel.Children[i];
                    watch(child, DockPanel.DockProperty);
                    watch(child, UIElement.VisibilityProperty);
                }
                watch(root, DockPanel.LastChildFillProperty);
                watch(ribbon, DockPanel.DockProperty);
            }
            inner = First(watchedBody);
            foreach (var part in new FrameworkElement[] { root, ribbon, watchedBody, Dock })
            {
                watch(part, FrameworkElement.HeightProperty);
                watch(part, FrameworkElement.MaxHeightProperty);
            }
            foreach (var line in new[] { outer, inner })
            {
                if (line == null) continue;
                watch(line, RowDefinition.HeightProperty);
                watch(line, RowDefinition.MaxHeightProperty);
            }
        }

        sealed class Permission : IMultiValueConverter
        {
            public object Convert(object[] values, Type type, object parameter, System.Globalization.CultureInfo culture)
            {
                if (type == typeof(Visibility))
                    return Equals(values[0], Visibility.Visible) && Equals(values[1], Visibility.Visible)
                        ? Visibility.Visible : Visibility.Collapsed;
                return Equals(values[0], true) && Equals(values[1], true) && Equals(values[2], Visibility.Visible);
            }
            public object[] ConvertBack(object value, Type[] types, object parameter, System.Globalization.CultureInfo culture)
            {
                throw new NotSupportedException();
            }
        }
        static readonly Permission permission = new Permission();
        public static bool AllowsInput(UIElement source)
        {
            // A direct Collapsed write can replace our identical value without
            // notifying WPF. Retire the light before dispatching a cached click.
            var requested = CaptionPropertySuppression.RequestedVisibilityProperty;
            if (Equals(source.ReadLocalValue(UIElement.VisibilityProperty), Visibility.Collapsed) &&
                !DependencyPropertyHelper.GetValueSource(source, UIElement.VisibilityProperty).IsCurrent)
                source.SetValue(requested, Visibility.Collapsed);
            return Equals(source.GetValue(requested), Visibility.Visible);
        }

        public static void BindVisibility(Button light, Button source)
        {
            if (source == null)
            {
                light.ClearValue(UIElement.VisibilityProperty);
                return;
            }
            var binding = new MultiBinding { Mode = BindingMode.OneWay, Converter = permission };
            binding.Bindings.Add(new Binding { Source = source,
                Path = new PropertyPath(CaptionPropertySuppression.RequestedVisibilityProperty) });
            binding.Bindings.Add(new Binding { Source = source.Parent, Path = new PropertyPath(UIElement.VisibilityProperty) });
            light.SetBinding(UIElement.VisibilityProperty, binding);
        }

        public static void BindPermission(Button light, Button source)
        {
            var binding = new MultiBinding { Mode = BindingMode.OneWay, Converter = permission };
            binding.Bindings.Add(new Binding { Source = source,
                Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty) });
            binding.Bindings.Add(new Binding { Source = source.Parent,
                Path = new PropertyPath(UIElement.IsEnabledProperty) });
            binding.Bindings.Add(new Binding { Source = light, Path = new PropertyPath(UIElement.VisibilityProperty) });
            light.SetBinding(UIElement.IsEnabledProperty, binding);
        }

        public Button Caption(int role)
        {
            if (captions.Length == 0) return null; // System glass uses the window command.
            return captions[role == 2 && window.WindowState == WindowState.Maximized ? 3 : role];
        }

        public bool HasSlot() { return Slot(root, ribbon, Dock); }

        public Action RenewRows;
        public bool PrepareInput()
        {
            // WPF may omit LayoutUpdated for an equivalent row replacement.
            // Move the subscriptions before a Click handler can mutate it.
            if (SameRows()) return true;
            if (RenewRows == null || !Current()) return false;
            RenewRows();
            return SameRows();
        }

        // TemplateProperty can change before the new ContentPresenter
        // has reconnected the same page. LayoutUpdated finishes the handoff.
        public bool AwaitingTemplate()
        {
            if (window.Content != root || window.Template == null) return false;
            if (!window.IsMeasureValid && !window.IsAncestorOf(root)) return true;
            // A queued DataBind pass can see the new Ribbon before its first
            // measure. Keep the window chrome intact until LayoutUpdated.
            if (ribbon.Parent == root || root.IsMeasureValid || !root.IsVisible ||
                WindowChrome.GetWindowChrome(window) != replacement) return false;
            var next = FirstRibbon(root);
            return next != null && next.Template != null && !next.IsLoaded && !next.IsMeasureValid &&
                VisualTreeHelper.GetChildrenCount(next) == 0 && TopSlot(root, next);
        }

        public bool Current()
        {
            for (int i = 0; i < captions.Length; ++i)
            {
                var button = captions[i];
                if (!Matches(button, window, i) || !window.IsAncestorOf(button) ||
                    button.Visibility != Visibility.Collapsed || button.IsEnabled || button.IsHitTestVisible)
                    return false;
            }
            if (root is Grid && FirstRibbon(root) != ribbon) return false;
            return window.Content == root && ribbon.Parent == root && window.WindowStyle != WindowStyle.None &&
                WindowChrome.GetWindowChrome(window) == replacement && replacement != null &&
                !replacement.UseAeroCaptionButtons && replacement.GlassFrameThickness == new Thickness() &&
                Dock.Children.Count == 5 && Dock.Children[0] == strip && Dock.Children[1] == icon &&
                Dock.Children[4] == title && buttonSpace.Visibility == Visibility.Collapsed &&
                iconSpace.Visibility == Visibility.Collapsed && window.IsAncestorOf(Dock) &&
                access != null && access.Parent == iconParent && !access.IsHitTestVisible &&
                window.IsAncestorOf(iconParent) && Slot(root, ribbon, Dock);
        }

        public void Align()
        {
            var side = Dock.FlowDirection == FlowDirection.RightToLeft
                ? System.Windows.Controls.Dock.Right : System.Windows.Controls.Dock.Left;
            if (DockPanel.GetDock(strip) != side) DockPanel.SetDock(strip, side);
        }

        public void Mount(Border lights)
        {
            strip = lights;
            Align();
            Dock.Children.Insert(0, strip);
            // Keep the original Image, its template name, source and handlers.
            iconParent.Children.Remove(icon);
            Dock.Children.Insert(1, icon);
            if (Dock.Children[0] != strip || Dock.Children[1] != icon ||
                window.Template.FindName("PART_Icon", window) != icon)
                throw new InvalidOperationException("Ribbon title changed during layout");
            access = new CaptionAccess(this);
            iconParent.Children.Insert(iconIndex, access);
            iconSpace.SetCurrentValue(UIElement.VisibilityProperty, Visibility.Collapsed);
            buttonSpace.SetCurrentValue(UIElement.VisibilityProperty, Visibility.Collapsed);
            // The Basic and Generic templates can switch Maximize and
            // Restore through triggers. Suppress each verified button alone.
            if (captions.Length != 0 && suppressed == null)
            {
                suppressed = new List<CaptionPropertySuppression>();
                foreach (var button in captions)
                    foreach (var property in CaptionPropertySuppression.Properties)
                        suppressed.Add(new CaptionPropertySuppression(button, property, trackEnabled: true,
                            trackVisibility: true, templateSelectsRole: button == captions[2] || button == captions[3]));
            }
            // Never modify a theme resource shared with a different window.
            if (replacement == null)
            {
                replacement = (WindowChrome)original.CloneCurrentValue();
                replacement.UseAeroCaptionButtons = false;
                replacement.GlassFrameThickness = new Thickness();
                window.SetCurrentValue(WindowChrome.WindowChromeProperty, replacement);
            }
            if (!Current()) throw new InvalidOperationException("Ribbon title rejected window chrome");
        }

        static void ReleaseSpace(ContentControl spacer)
        {
            if (DependencyPropertyHelper.GetValueSource(spacer, UIElement.VisibilityProperty).IsCurrent)
                spacer.InvalidateProperty(UIElement.VisibilityProperty);
        }

        public void Restore(RibbonTitle successor)
        {
            try
            {
                if (strip == null) return;
                if (access != null)
                {
                    access.Title = null;
                    if (access.Parent == iconParent) iconParent.Children.Remove(access);
                    access = null;
                }
                if (icon.Parent == Dock) Dock.Children.Remove(icon);
                if (icon.Parent == null && VisualTreeHelper.GetParent(icon) == null)
                    iconParent.Children.Insert(Math.Min(iconIndex, iconParent.Children.Count), icon);
                Dock.Children.Remove(strip);
                ReleaseSpace(iconSpace);
                ReleaseSpace(buttonSpace);
                // Hand the existing suppression to a compatible replacement
                // dock. No frame restoration or style write between templates.
                if (successor != null)
                {
                    if (successor.icon == icon)
                    {
                        successor.suppressed = suppressed;
                        suppressed = null;
                    }
                    successor.replacement = replacement;
                    replacement = null;
                }
            }
            finally
            {
                strip = null;
                if (suppressed != null)
                {
                    for (int i = suppressed.Count - 1; i >= 0; --i) suppressed[i].Restore();
                    suppressed = null;
                }
                if (replacement != null && WindowChrome.GetWindowChrome(window) == replacement &&
                    DependencyPropertyHelper.GetValueSource(window, WindowChrome.WindowChromeProperty).IsCurrent)
                    window.InvalidateProperty(WindowChrome.WindowChromeProperty);
                replacement = null;
            }
        }
    }
}
