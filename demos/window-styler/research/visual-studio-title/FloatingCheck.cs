using System;
using System.IO;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
using System.Windows.Markup;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;

namespace WindowChanger.VisualStudioResearch;

internal static class FloatingCheck
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr GetProp(IntPtr hwnd, string name);

    [DllImport("user32.dll")] static extern bool EnableWindow(IntPtr window, bool enabled);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int style);
    [StructLayout(LayoutKind.Sequential)]
    struct TitleInfo
    {
        public int Size, Left, Top, Right, Bottom;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] States;
    }
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr hwnd, ref TitleInfo info);
    static bool HiddenCaption(IntPtr hwnd)
    {
        var info = new TitleInfo { Size = Marshal.SizeOf<TitleInfo>(), States = new int[6] };
        if (!GetTitleBarInfo(hwnd, ref info)) throw new InvalidOperationException("No native title state");
        return (info.States[0] & 0x8000) != 0;
    }

    static void Pump() => Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    static double Left(FrameworkElement item, FrameworkElement parent)
    {
        var bounds = item.TransformToAncestor(parent).TransformBounds(new Rect(item.RenderSize));
        return parent.FlowDirection == FlowDirection.RightToLeft ? parent.ActualWidth - bounds.Right : bounds.Left;
    }
    internal static bool Painted(ButtonBase lamp, byte red, byte green, byte blue, bool leading = false, double reserved = 0) =>
        lamp.Template.FindName("Dot", lamp) is System.Windows.Shapes.Ellipse dot &&
        dot.Fill is SolidColorBrush brush && brush.Color == Color.FromRgb(red, green, blue) &&
        Math.Abs(lamp.ActualWidth - 20) < .01 && Math.Abs(dot.ActualWidth - 12) < .01 &&
        Math.Abs(dot.ActualHeight - 12) < .01 && reserved >= 0 && reserved <= 8 &&
        Math.Abs(lamp.Margin.Left + lamp.Margin.Right + reserved - (leading ? 8 : 0)) < .01;

    static int Hit(IntPtr hwnd, FrameworkElement item)
    {
        var center = item.PointToScreen(new Point(item.ActualWidth / 2, item.ActualHeight / 2));
        return (int)SendMessage(hwnd, 0x84, IntPtr.Zero, new IntPtr(((int)center.Y << 16) | ((int)center.X & 0xffff)));
    }
    static Grid Row(Window w) => (Grid)((ContentControl)w.Template.FindName("TitleBar", w)).Content;
    static DockPanel ViewRow(Window window)
    {
        var frame = (ContentControl)window.Content;
        var shell = (Border)frame.Template.FindName("ViewFrameBorder", frame);
        var body = (DockPanel)((Border)((Border)shell.Child).Child).Child;
        var viewHeader = (Control)((Border)body.Children[0]).Child;
        var drag = (ContentControl)viewHeader.Template.FindName("DragHeader", viewHeader);
        return (DockPanel)((Border)drag.Content).Child;
    }
    static bool ThemedReady(Window window)
    {
        var frame = (Control)window.Content;
        var head = (Control)frame.Template.FindName("PART_Header", frame);
        var title = (ContentControl)head.Template.FindName("DragHeader", head);
        var grid = (Grid)((Border)title.Content).Child;
        var actions = (StackPanel)grid.Children[1];
        bool Inactive(UIElement original) => original.Visibility == Visibility.Collapsed &&
            !original.IsEnabled && !original.IsHitTestVisible;
        return grid.Children.Count == 3 && grid.Children[2] is StackPanel strip && strip.Children.Count == 2 &&
            strip.IsVisible && strip.ActualWidth > 0 && strip.ActualHeight > 0 && Math.Abs(Left(strip, grid)) < 1 &&
            Inactive(actions.Children[3]) && Inactive(actions.Children[4]) && actions.Children[0].IsVisible &&
            Left(actions, grid) >= strip.ActualWidth - 1;
    }
    static bool ViewReady(Window window)
    {
        var row = ViewRow(window);
        return !Row(window).IsVisible && row.Children.Count == 4 && row.Children[0] is ButtonBase light &&
            row.Children[1] is ButtonBase original && !original.IsEnabled && !original.IsHitTestVisible &&
            original.Visibility == Visibility.Collapsed && light.IsVisible && light.IsEnabled &&
            light.ActualWidth > 0 && Math.Abs(Left(light, row) - 8) < 1 &&
            Left((ContentPresenter)row.Children[3], row) >= light.ActualWidth + 8 - 1;
    }
    static bool Ready(Window window)
    {
        var row = Row(window);
        return row.Children.Count == 3 && row.Children[1] is ButtonBase original &&
            original.Visibility == Visibility.Collapsed && !original.IsEnabled && !original.IsHitTestVisible &&
            row.Children[2] is ButtonBase light && light.IsVisible && light.IsEnabled &&
            light.ActualWidth > 0 && Math.Abs(Left(light, row) - 8) < 1 &&
            Left((TextBlock)row.Children[0], row) >= light.ActualWidth + 8 - 1 &&
            window.ActualWidth - row.ActualWidth < light.ActualWidth;
    }

    // Use the installed shell types and an independent document template.
    // No service lookup or writes to a live document or IDE are required.
    static void CheckShell(Window window, Assembly assembly, string bridge, TextWriter log, Action<bool,string> check)
    {
        Type Shell(string name) => assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls." + name, true)!;
        FrameworkElementFactory Node(Type type, string name, FrameworkElementFactory? parent = null)
        {
            var node = new FrameworkElementFactory(type, name);
            node.SetValue(FrameworkElement.NameProperty, name);
            parent?.AppendChild(node);
            return node;
        }
        var root = Node(typeof(Grid), "ShellLayout");
        var dock = Node(typeof(DockPanel), "RootDockPanel", root);
        var container = Node(typeof(DockPanel), "TitleBarContainer", dock);
        container.SetValue(DockPanel.DockProperty, Dock.Top);
        var titleType = Shell("DragUndockHeader");
        var title = Node(titleType, "TitleBar", container);
        title.SetValue(DockPanel.DockProperty, Dock.Top);
        title.SetValue((DependencyProperty)titleType.GetField("IsWindowTitleBarProperty")!.GetValue(null)!, true);
        title.SetValue(FrameworkElement.HeightProperty, 36d);
        var row = Node(typeof(Grid), "ShellRow", title);
        var content = Node(typeof(Border), "ContentBorder", dock);
        Node(typeof(TextBox), "PreservedEditor", content);
        window.Template = new ControlTemplate(typeof(Window)) { VisualTree = root };
        window.ApplyTemplate();
        var bar = Row(window);
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        bar.ColumnDefinitions.Add(new ColumnDefinition());
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var menu = (FrameworkElement)Activator.CreateInstance(Shell("SystemMenu"))!;
        var text = new TextBlock { Name = "WindowTitle", Text = "Keep title" };
        var controls = new StackPanel { Orientation = Orientation.Horizontal };
        Grid.SetColumn(text, 1);
        Grid.SetColumn(controls, 2);
        bar.Children.Add(menu);
        bar.Children.Add(text);
        bar.Children.Add(controls);
        var type = Shell("WindowTitleBarButton");
        var hit = type.GetProperty("HitTestResult")!;
        var commands = Shell("ViewCommands");
        int calls = 0;
        ButtonBase Add(string name, string role, int code)
        {
            var source = (ButtonBase)Activator.CreateInstance(type)!;
            source.Name = name;
            source.Width = 36;
            source.Command = (ICommand)commands.GetField(role)!.GetValue(null)!;
            source.CommandParameter = window;
            hit.SetValue(source, code);
            window.CommandBindings.Add(new CommandBinding(source.Command,
                (_,e) => { ++calls; e.Handled = true; }, (_,e) => { e.CanExecute = true; e.Handled = true; }));
            controls.Children.Add(source);
            return source;
        }
        var min = Add("MinimizeButton", "MinimizeWindow", 8);
        var zoom = Add("MaximizeRestoreButton", "ToggleMaximizeRestoreWindow", 9);
        var hide = Add("HideButton", "HideViewCommand", 20);
        var owner = new Window();
        var handle = new WindowInteropHelper(owner).EnsureHandle();
        window.Owner = owner;
        window.Show();
        Pump();
        var hwnd = new WindowInteropHelper(window).Handle;
        var api = AssemblyLoadContext.Default.LoadFromAssemblyPath(bridge).GetType("Macdows.WpfInline.Entry", true)!;
        log.WriteLine(bridge);
        var request = new object[] { $"{hwnd}|{handle}|282" };
        var status = (int)api.GetMethod("Attach")!.Invoke(null,request)!;
        if (status != 0)
        {
            log.WriteLine($"attach status={status} window={window.WindowStyle} stock={FloatingTitle.Find(window)?.GetType().Name}");
            for (FrameworkElement? part = bar; part != null; part = part.Parent as FrameworkElement)
                log.WriteLine($"{part.GetType().Name} {part.Name} template={part.TemplatedParent == window} {part.Visibility} {part.HorizontalAlignment} margin={part.Margin}");
            foreach (ButtonBase source in controls.Children)
                log.WriteLine($"{source.Name} command={((RoutedCommand)source.Command).Name} hit={hit.GetValue(source)} {source.Visibility}");
        }
        check(status == 0, "shell window attached");
        Pump();
        ButtonBase Lamp(int index) => (ButtonBase)((StackPanel)bar.Children[3]).Children[index];
        void Queue(ButtonBase lamp) =>
            ((IInvokeProvider)UIElementAutomationPeer.CreatePeerForElement(lamp).GetPattern(PatternInterface.Invoke)).Invoke();
        check(Painted(Lamp(0),255,95,87,true) && Painted(Lamp(1),255,189,46) && Painted(Lamp(2),40,200,64),
              "uniform 12 DIP dots and 20 DIP slots");
        var oldRed = Lamp(0);
        Queue(oldRed);
        EnableWindow(hwnd, false);
        Pump();
        check(Painted(Lamp(0),150,150,150,true) && Painted(Lamp(1),150,150,150) && Painted(Lamp(2),150,150,150),
              "modal owner uses inactive palette");
        check(!Lamp(0).IsEnabled && Lamp(0).Command == null && !controls.IsVisible,
              "modal owner keeps inactive lights in place");
        EnableWindow(hwnd, true);
        Pump();
        check(Painted(Lamp(0),255,95,87,true) && Painted(Lamp(1),255,189,46) && Painted(Lamp(2),40,200,64),
              "modal owner restores palette");
        int afterModal = calls;
        var oldGreen = Lamp(2);
        Queue(oldGreen);
        window.WindowState = WindowState.Maximized;
        window.WindowState = WindowState.Normal;
        Pump();
        log.WriteLine($"native modal delivered={afterModal} state delivered={calls-afterModal}");
        check(calls == 0 && oldRed.Command == null && oldGreen.Command == null &&
              Lamp(0).IsEnabled && Lamp(2).IsEnabled && !controls.IsVisible && menu.Parent == bar,
              "modal and state changes reject queued operations");
        var red = Lamp(0);
        var first = Lamp(1);
        var second = Lamp(2);
        check(first.IsEnabled && second.IsEnabled && !controls.IsVisible && !controls.IsHitTestVisible &&
            !controls.IsEnabled && Math.Abs(Left(red,bar) - 8) < 1, "left controls and original group suppressed");
        Queue(first);
        Queue(second);
        min.CommandParameter = text;
        zoom.CommandTarget = text;
        min.CommandParameter = window;
        zoom.CommandTarget = null;
        Pump();
        log.WriteLine($"stale commands={calls} yellow retired={first.Command == null} green retired={second.Command == null}");
        check(calls == 0 && first.Command == null && second.Command == null && first != Lamp(1) && second != Lamp(2) &&
            !first.IsEnabled && !second.IsEnabled && red == Lamp(0), "two stale actions retired independently");
        min.Visibility = Visibility.Collapsed;
        Pump();
        check(!Lamp(1).IsVisible && red == Lamp(0) && Lamp(2).IsEnabled, "yellow follows hidden minimize role");
        min.Visibility = Visibility.Visible;
        Pump();
        var yellow = Lamp(1);
        Queue(yellow);
        hit.SetValue(min, 1);
        Pump();
        check(calls == 0 && bar.Children.Count == 3 && controls.IsEnabled && controls.IsVisible &&
            !yellow.IsEnabled && yellow.Command == null, "invalid minimize role returns group");
        hit.SetValue(min, 8);
        Pump();
        check(bar.Children.Count == 4 && !controls.IsVisible && Lamp(1).IsEnabled &&
            (int)hit.GetValue(Lamp(1))! == 8 && (int)hit.GetValue(Lamp(2))! == 9, "restored native roles");
        Queue(Lamp(1));
        Pump();
        check(calls == 1 && text.Text == "Keep title" && menu.Parent == bar, "fresh minimize and menu retained");
        var end = Lamp(1);
        Queue(end);
        min.CommandTarget = text;
        check((int)SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), handle, IntPtr.Zero) ==
            0x4d414357, "detach during pending target change");
        Pump();
        check(calls == 1 && !end.IsEnabled && end.Command == null && controls.IsVisible && controls.IsEnabled &&
              hide.IsVisible && zoom.IsVisible && min.CommandTarget == text && bar.Children.Count == 3 &&
              bar.ColumnDefinitions.Count == 3, "shell commands and release");
        window.Close();
        owner.Close();
    }

    internal static int Run(Assembly assembly, Application app)
    {
        using var log = new StreamWriter("floating.log") { AutoFlush = true };
        void Check(bool ok, string name)
        {
            log.WriteLine((ok ? "PASS " : "FAIL ") + name);
            if (!ok) throw new InvalidOperationException(name);
        }
        try
        {
            var bridge = Environment.GetEnvironmentVariable("STYLER_CHECK_FLOATING");
            var mode = Environment.GetEnvironmentVariable("STYLER_VIEW_CHECK");
            bool themed = mode == "themed" || mode == "themed-tabs";
            if (themed)
            {
                app.Resources.MergedDictionaries.Add(new ResourceDictionary {
                    Source = new Uri("/Microsoft.VisualStudio.Shell.Styles;component/Styles/ViewFrameStyle.xaml", UriKind.Relative)
                });
                // Only parse the reviewed, locally extracted framework dictionary.
                var bytes = File.ReadAllBytes(Environment.GetEnvironmentVariable("STYLER_HEADER_XAML")!);
                Check(Convert.ToHexString(SHA256.HashData(bytes)) ==
                    "770C1D480741DA83B438B83A5BA489DA49FA8A486566E807600F2FD5BDD7D15E", "verified dictionary");
                if (mode == "themed-tabs")
                    app.Resources.MergedDictionaries.Add(new ResourceDictionary {
                        Source = new Uri("/Microsoft.VisualStudio.Shell.Styles;component/Styles/TabGroupControlStyle.xaml", UriKind.Relative)
                    });
                var xaml = System.Text.Encoding.UTF8.GetString(bytes);
                xaml = xaml.Replace("clr-namespace:Microsoft.VisualStudio.Shell.Styles\"", "clr-namespace:Microsoft.VisualStudio.Shell.Styles;assembly=Microsoft.VisualStudio.Shell.Styles\"");
                xaml = Regex.Replace(xaml, @"\{x:Static wm:(?:StringResources|WindowManagerResources)\.(\w+)\}", "$1");
                xaml = Regex.Replace(xaml, @"<styles:ClipConverter [^>]+/>|<UIElement\.Clip>[\s\S]*?</UIElement\.Clip>", "");
                app.Resources.MergedDictionaries.Add((ResourceDictionary)XamlReader.Parse(xaml));
            }
            var type = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.FloatingWindow", true)!;
            var window = (Window)Activator.CreateInstance(type)!;
            window.Width = 520;
            window.Height = 260;
            window.Title = "Floating title";
            if (mode == "shell" && bridge != null)
            {
                CheckShell(window, assembly, bridge, log, Check);
                return 0;
            }
            var child = new object();
            var cardinality = window.GetValue((DependencyProperty)type.GetField("OnScreenViewCardinalityProperty")!.GetValue(null)!);
            void Model(bool visible) => window.DataContext = new {
                HasDocumentGroupContainer = visible, Child = child, OnScreenViewCardinality = cardinality
            };
            Model(true);
            int hides = 0;
            var command = (RoutedCommand)assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.ViewCommands", true)!
                .GetField("HideViewCommand")!.GetValue(null)!;
            window.CommandBindings.Add(new CommandBinding(command,
                (_, e) => { if (e.Parameter == child) hides++; e.Handled = true; },
                (_, e) => { e.CanExecute = e.Parameter == child; e.Handled = true; }));
            var editor = new TextBox { Text = "Preserve input" };
            window.Content = editor;
            if (mode == "tabs" || mode == "themed-tabs")
            {
                var tabType = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.TabGroupControl", true)!;
                var tabs = (TabControl)Activator.CreateInstance(tabType)!;
                var modelType = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.TabGroup", true)!;
                var model = modelType.GetMethod("Create", Type.EmptyTypes)!.Invoke(null, null)!;
                var children = (System.Collections.IList)modelType.GetProperty("Children")!.GetValue(model)!;
                var viewType = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.View", true)!;
                foreach (var name in new[] { "First", "Second" })
                {
                    var view = viewType.GetMethod("Create", Type.EmptyTypes)!.Invoke(null,null)!;
                    viewType.GetProperty("Title")!.SetValue(view, name);
                    viewType.GetProperty("IsVisible")!.SetValue(view, true);
                    children.Add(view);
                }
                child = children[0]!;
                modelType.GetProperty("SelectedElement")!.SetValue(model, child);
                tabs.DataContext = model;
                tabs.ItemsSource = (System.Collections.IEnumerable)modelType.GetProperty("VisibleChildren")!.GetValue(model)!;
                Model(false);
                window.Content = tabs;
                Panel TabRow()
                {
                    var viewHead = (Control)tabs.Template.FindName("PART_Header", tabs);
                    var title = (ContentControl)viewHead.Template.FindName("DragHeader", viewHead);
                    return (Panel)((Border)title.Content).Child;
                }
                ButtonBase Red(Panel row) => themed
                    ? (ButtonBase)((StackPanel)row.Children[2]).Children[0] : (ButtonBase)row.Children[0];
                ButtonBase Hide(Panel row) => themed
                    ? (ButtonBase)((StackPanel)row.Children[1]).Children[4] : (ButtonBase)row.Children[row.Children.Count - 3];
                bool Leading(Panel row) => row.Children.Count == (themed ? 3 : 4) &&
                    Red(row).IsVisible && Red(row).ActualWidth > 0 && Math.Abs(Left(Red(row), row) - 8) < 1 &&
                    Hide(row).Visibility == Visibility.Collapsed && !Hide(row).IsEnabled && !Hide(row).IsHitTestVisible;
                if (string.IsNullOrEmpty(bridge))
                {
                    void OnRender(object? sender, EventArgs e)
                    {
                        if (!window.IsVisible) return;
                        CompositionTarget.Rendering -= OnRender;
                        bool ready = Leading(TabRow());
                        SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                            new IntPtr(ready ? 2 : 3));
                        log.WriteLine("first-visible-render=" + ready);
                    }
                    CompositionTarget.Rendering += OnRender;
                    return app.Run(window);
                }
                window.Show();
                Pump();
                tabs.SelectedIndex = 0;
                Pump();
                var headerRow = TabRow();
                var tabHide = Hide(headerRow);
                Check(tabs.Items.Count == 2 && tabHide.IsVisible && tabHide.CommandParameter == child, "two views and active header");
                using var tabLease = FloatingTitle.Find(window) ?? throw new InvalidOperationException("no tab template");
                tabLease.Mount();
                Pump();
                Check(tabLease.Valid(window) && Leading(headerRow) && Red(headerRow).CommandParameter == child, "first view");
                var firstRed = Red(headerRow);
                var host = (Panel)firstRed.Parent;
                var otherAction = themed ? host.Children[1] : headerRow.Children[2];
                int originalChanges = 0;
                void Changed(object sender, DependencyPropertyChangedEventArgs e) => originalChanges++;
                tabHide.IsVisibleChanged += Changed;
                tabHide.IsEnabledChanged += Changed;
                tabHide.IsHitTestVisibleChanged += Changed;
                bool pending = Environment.GetEnvironmentVariable("STYLER_PENDING_TAB") == "1";
                int pendingCalls = 0;
                if (pending)
                {
                    CommandManager.AddPreviewExecutedHandler(window, (_, e) =>
                    {
                        if (e.Command != command) return;
                        pendingCalls++;
                        log.WriteLine($"hide delivery first={e.Parameter == children[0]} second={e.Parameter == children[1]}");
                    });
                    var firstPeer = UIElementAutomationPeer.CreatePeerForElement(firstRed);
                    ((IInvokeProvider)firstPeer.GetPattern(PatternInterface.Invoke)).Invoke();
                    Check(pendingCalls == 0, "original invocation queued before selection changes");
                }
                child = children[1]!;
                tabs.SelectedIndex = 1;
                modelType.GetProperty("SelectedElement")!.SetValue(model, child);
                window.FlowDirection = FlowDirection.RightToLeft;
                Pump();
                if (pending)
                    Check(pendingCalls == 0 && tabs.Items.Count == 2 &&
                        (bool)viewType.GetProperty("IsVisible")!.GetValue(children[0])! &&
                        (bool)viewType.GetProperty("IsVisible")!.GetValue(children[1])!,
                        "queued action cannot hide either view after tab switch");
                var currentRed = Red(headerRow);
                Check(Painted(currentRed,255,95,87,true), "tab switch preserves hide light metrics");
                Check(TabRow() == headerRow && tabLease.Valid(window) && Leading(headerRow) &&
                    firstRed.Parent == null && firstRed.Command == null && !firstRed.IsEnabled && !firstRed.IsHitTestVisible &&
                    currentRed.Parent == host && currentRed.IsEnabled && currentRed.IsHitTestVisible &&
                    otherAction == (themed ? host.Children[1] : headerRow.Children[2]) && originalChanges == 0 &&
                    currentRed.CommandParameter == child && tabs.SelectedItem == child && tabHide.CommandParameter == child,
                    "selected view mirrored, only red replaced, original stayed suppressed");
                int routed = 0;
                CommandManager.AddPreviewExecutedHandler(window, (_, e) =>
                {
                    if (e.Command == command && e.Parameter == child) routed++;
                });
                ((IInvokeProvider)UIElementAutomationPeer.CreatePeerForElement(currentRed).GetPattern(PatternInterface.Invoke)).Invoke();
                Pump();
                Check(routed == 1 && window.IsVisible, "active view hide routed once");
                var remaining = modelType.GetProperty("SelectedElement")!.GetValue(model);
                Check(remaining == children[0] && currentRed.Command == null && currentRed.Parent == null &&
                    Red(headerRow).CommandParameter == remaining && Red(headerRow).IsEnabled &&
                    originalChanges == 0 && (!pending || pendingCalls == 1) && Leading(headerRow) &&
                    (bool)viewType.GetProperty("IsVisible")!.GetValue(children[0])! &&
                    !(bool)viewType.GetProperty("IsVisible")!.GetValue(child)!, "framework hid second view and returned to first");
                tabHide.IsVisibleChanged -= Changed;
                tabHide.IsEnabledChanged -= Changed;
                tabHide.IsHitTestVisibleChanged -= Changed;
                tabLease.Dispose();
                Pump();
                log.WriteLine($"restored visible={tabHide.IsVisible} hit={tabHide.IsHitTestVisible} enabled={tabHide.IsEnabled} parameter={tabHide.CommandParameter == remaining} children={headerRow.Children.Count} selected={tabs.SelectedIndex} visible views={tabs.Items.Count}");
                Check(tabHide.IsVisible && tabHide.IsHitTestVisible && tabHide.IsEnabled &&
                    tabHide.CommandParameter == remaining && headerRow.Children.Count == (themed ? 2 : 3),
                    "tab title restored");
                window.Close();
                return 0;
            }
            var single = Environment.GetEnvironmentVariable("STYLER_VIEW_CHECK") == "1";
            ContentControl MakeFrame()
            {
                var frameType = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.ViewFrame", true)!;
                var frame = (ContentControl)Activator.CreateInstance(frameType)!;
                var viewType = assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.View", true)!;
                child = viewType.GetMethod("Create", Type.EmptyTypes)!.Invoke(null, null)!;
                viewType.GetProperty("Title")!.SetValue(child, "View title");
                frameType.GetProperty("View")!.SetValue(frame, child);
                window.Content = frame;
                frame.Content = editor;
                Model(false);
                return frame;
            }
            if (themed && !string.IsNullOrEmpty(bridge))
            {
                var frameHost = MakeFrame();
                window.Show();
                Pump();
                var head = (Control)frameHost.Template.FindName("PART_Header", frameHost);
                var title = (ContentControl)head.Template.FindName("DragHeader",head);
                var bar = (Grid)((Border)title.Content).Child;
                var actions = (StackPanel)bar.Children[1];
                var menu = (ButtonBase)actions.Children[0];
                var collapse = (ButtonBase)actions.Children[2];
                var zoom = (ButtonBase)actions.Children[3];
                var hideView = (ButtonBase)actions.Children[4];
                var target = new WindowInteropHelper(window).Handle;
                int count = 0, hideRouted = 0;
                CommandManager.AddPreviewExecutedHandler(window, (_, e) =>
                {
                    if (e.Command == command && e.Parameter == child) hideRouted++;
                    log.WriteLine($"routed command={((RoutedCommand)e.Command).Name} view={e.Parameter == child} window={e.Parameter == window}");
                });

                // The standalone host has no IDE menu service or theme brush dictionary.
                var menuAction = new RoutedCommand("ShowMenu", typeof(FloatingCheck));
                menu.Background = Brushes.Transparent;
                menu.CommandBindings.Add(new CommandBinding(menuAction,
                    (_, args) => { count++; args.Handled = true; },
                    (_, args) => { args.CanExecute = true; args.Handled = true; }));
                menu.Command = menuAction;
                CommandManager.InvalidateRequerySuggested();
                Pump();
                log.WriteLine($"menu baseline enabled={menu.IsEnabled} hit={Hit(target,menu)}");
                if (Environment.GetEnvironmentVariable("STYLER_PENDING_ZOOM") == "1")
                {
                    var lab = new Window();
                    var labHwnd = new WindowInteropHelper(lab).EnsureHandle();
                    var api = AssemblyLoadContext.Default.LoadFromAssemblyPath(bridge).GetType("Macdows.WpfInline.Entry", true)!;
                    log.WriteLine(bridge);
                    var args = new object[] { $"{target}|{labHwnd}|282" };
                    Check((int)api.GetMethod("Attach")!.Invoke(null, args)! == 0, "themed floating adapter attached");
                    Pump();
                    var lights = (StackPanel)bar.Children[2];
                    var redBefore = lights.Children[0];
                    ButtonBase Green() => (ButtonBase)lights.Children[1];
                    void Queue(ButtonBase button)
                    {
                        var peer = UIElementAutomationPeer.CreatePeerForElement(button);
                        ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
                    }
                    int delivered = 0, businessCalls = 0;
                    var stock = zoom.Command;
                    var business = new RoutedCommand("Other", typeof(FloatingCheck));
                    window.CommandBindings.Add(new CommandBinding(business,
                        (_, e) => { ++businessCalls; e.Handled = true; },
                        (_, e) => { e.CanExecute = true; e.Handled = true; }));
                    CommandManager.AddPreviewExecutedHandler(window, (_, e) =>
                    {
                        if (e.Command == stock) { ++delivered; e.Handled = true; }
                    });
                    bool retired = true;
                    foreach (var property in new[] { ButtonBase.CommandParameterProperty, ButtonBase.CommandTargetProperty })
                    {
                        var previous = Green();
                        var value = zoom.GetValue(property);
                        Queue(previous);
                        zoom.SetCurrentValue(property, property == ButtonBase.CommandTargetProperty ?
                            (value == window ? editor : window) : new object());
                        zoom.SetCurrentValue(property, value);
                        Pump();
                        retired &= previous.Command == null && !previous.IsEnabled && !previous.IsHitTestVisible &&
                            Green() != previous && Green().IsEnabled && lights.Children[0] == redBefore;
                        log.WriteLine($"{property.Name} stale={delivered} replaced={Green() != previous} retired={retired}");
                    }
                    var oldZoom = Green();
                    Queue(oldZoom);
                    zoom.SetCurrentValue(ButtonBase.CommandProperty, business);
                    Pump();
                    bool released = bar.Children.Count == 2 && zoom.IsVisible && zoom.IsEnabled &&
                        zoom.IsHitTestVisible && hideView.IsVisible && oldZoom.Command == null;
                    log.WriteLine($"business stale={businessCalls} original restored={released}");
                    if (released) { Queue(zoom); Pump(); }
                    zoom.SetCurrentValue(ButtonBase.CommandProperty, stock);
                    Pump();
                    bool rebound = bar.Children.Count == 3 && !zoom.IsVisible && !hideView.IsVisible;
                    log.WriteLine($"business active={businessCalls} rebound={rebound} stale zoom={delivered}");
                    Check(released && rebound && retired && delivered == 0 && businessCalls == 1,
                        "no stale zoom or business action, command-only recovery");
                    lights = (StackPanel)bar.Children[2];
                    Queue(Green());
                    Queue(menu);
                    Pump();
                    Check(delivered == 1 && count == 1 && hideRouted == 0 && editor.Text == "Preserve input" &&
                        Left(lights,bar) < 1 && Left(lights,bar) >= -1, "new green, menu, text and left edge");
                    var pendingGreen = Green();
                    Queue(pendingGreen);
                    Check((int)SendMessage(target, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), labHwnd,
                        IntPtr.Zero) == 0x4d414357, "detach during queued zoom");
                    Pump();
                    Check(delivered == 1 && pendingGreen.Command == null && !pendingGreen.IsEnabled &&
                        !pendingGreen.IsHitTestVisible && bar.Children.Count == 2 && zoom.IsVisible && zoom.IsEnabled &&
                        menu.IsEnabled && count == 1 && businessCalls == 1, "floating zoom handoff and detach");
                    window.Close();
                    lab.Close();
                    return 0;
                }
                using var themedTitle = FloatingTitle.Find(window) ?? throw new InvalidOperationException("no themed title");
                themedTitle.Mount();
                Pump();
                var strip = (StackPanel)bar.Children[2];
                var redAction = (ButtonBase)strip.Children[0];
                var green = (ButtonBase)strip.Children[1];
                Check(Painted(redAction,255,95,87,true) && Painted(green,40,200,64), "themed pair shares slot and color");
                void Layout(string name)
                {
                    log.WriteLine($"{name} valid={themedTitle.Valid(window)} left={Left(strip,bar)} size={strip.RenderSize} menu={Left(menu,bar)} zoom={zoom.Visibility} hide={hideView.Visibility}");
                    log.WriteLine($"enabled={redAction.IsEnabled},{green.IsEnabled},{menu.IsEnabled} hits={Hit(target,redAction)},{Hit(target,green)},{Hit(target,menu)} parameters={redAction.CommandParameter==child},{green.CommandParameter==window} originals={themedTitle.OriginalsVisible},{themedTitle.OriginalsInteractive} pin={collapse.Visibility}");
                    Check(themedTitle.Valid(window) && Left(strip, bar) < 1 && Left(strip, bar) >= -1 &&
                        strip.ActualWidth > 0 && strip.ActualHeight > 0 && Left(menu,bar) >= strip.ActualWidth - 1 &&
                        !themedTitle.OriginalsVisible && !themedTitle.OriginalsInteractive &&
                        redAction.CommandParameter == child && green.CommandParameter == window &&
                        Hit(target, redAction) == 1 && Hit(target, green) == 1 && Hit(target, menu) == 1 &&
                        collapse.Visibility == Visibility.Collapsed && menu.IsEnabled && menu.IsVisible, name);
                }
                void Invoke(ButtonBase button)
                {
                    var provider = UIElementAutomationPeer.CreatePeerForElement(button).GetPattern(PatternInterface.Invoke);
                    ((IInvokeProvider)provider).Invoke();
                    Pump();
                }
                Layout("mixed actions");
                Invoke(menu);
                Invoke(redAction);
                log.WriteLine($"menu calls={count} hide routed={hideRouted} visible={window.IsVisible}");
                Check(count == 1 && hideRouted == 1 && window.IsVisible, "host menu and original hide route");
                Invoke(green);
                Check(window.WindowState == WindowState.Maximized, "maximize");
                Layout("maximized");
                Invoke(green);
                Check(window.WindowState == WindowState.Normal, "restore");
                window.FlowDirection = FlowDirection.RightToLeft;
                Pump();
                Layout("mirrored");
                window.FlowDirection = FlowDirection.LeftToRight;
                Pump();
                themedTitle.Dispose();
                Pump();
                Check(bar.Children.Count == 2 && bar.ColumnDefinitions.Count == 2 && Grid.GetColumn(actions) == 1 &&
                    Grid.GetColumn((UIElement)bar.Children[0]) == 0 && zoom.IsVisible && hideView.IsVisible &&
                    zoom.IsEnabled && hideView.IsEnabled && zoom.IsHitTestVisible && hideView.IsHitTestVisible &&
                    menu.Parent == actions && editor.Text == "Preserve input", "themed originals restored");
                window.Close();
                return 0;
            }
            if (single || themed) MakeFrame();
            if (string.IsNullOrEmpty(bridge))
            {
                void First(object? sender, EventArgs e)
                {
                    if (!window.IsVisible) return;
                    CompositionTarget.Rendering -= First;
                    bool ready = themed ? ThemedReady(window) : single ? ViewReady(window) : Ready(window);
                    SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                            new IntPtr(ready ? 2 : 3));
                    log.WriteLine("first-visible-render=" + ready);
                }
                CompositionTarget.Rendering += First;
                return app.Run(window);
            }

            var owner = new Window { Title = "Owner", Width = 450, Height = 230 };
            var handle = new WindowInteropHelper(owner).EnsureHandle();
            window.Owner = owner;
            window.Show();
            Pump();
            var hwnd = new WindowInteropHelper(window).Handle;
            var row = Row(window);
            var original = (ButtonBase)row.Children[1];
            var label = (TextBlock)row.Children[0];
            var oldColumn = label.ReadLocalValue(Grid.ColumnProperty);
            var oldStyle = window.WindowStyle;
            var oldWidth = row.ActualWidth;
            int hostStyle = GetWindowLongW(hwnd, -16);
            bool stockHidden = HiddenCaption(hwnd);
            const int captionBits = 0x00C00000, frameBit = 0x00400000;
            // FloatingWindow can add its own frame to a host style request.
            // Compare with the same window before installing the adapter.
            int before = SetWindowLongW(hwnd, -16, hostStyle & ~captionBits);
            int stockBare = GetWindowLongW(hwnd, -16);
            SetWindowLongW(hwnd, -16, hostStyle);
            log.WriteLine($"caption baseline requested={hostStyle & ~captionBits:X} result={stockBare:X}");
            Check(before == hostStyle && GetWindowLongW(hwnd, -16) == hostStyle &&
                HiddenCaption(hwnd) == stockHidden, "baseline frame and native title restored");
            var oldHit = Hit(hwnd, original);
            var oldDrag = Hit(hwnd, label);
            var entry = AssemblyLoadContext.Default.LoadFromAssemblyPath(bridge).GetType("Macdows.WpfInline.Entry", true)!;
            var request = new object[] { $"{hwnd}|{handle}|282" };
            log.WriteLine(bridge);
            Check((int)entry.GetMethod("Probe")!.Invoke(null, request)! == 0 && row.Children.Count == 2, "read-only probe");
            Check((int)entry.GetMethod("Attach")!.Invoke(null, request)! == 0, "owned attach");
            Pump();
            Check(Ready(window) && oldWidth == row.ActualWidth, "left edge, original hidden and disabled");
            var light = (ButtonBase)row.Children[2];
            Check(Painted(light,255,95,87,true), "owned hide light shares slot and color");
            int attachedStyle = GetWindowLongW(hwnd, -16);
            log.WriteLine($"caption styles stock={hostStyle:X} attached={attachedStyle:X} stockHidden={stockHidden}");
            Check(HiddenCaption(hwnd) && attachedStyle == (stockHidden ? hostStyle : hostStyle & ~frameBit),
                "stock command flags retained, proxy hidden");
            int bareStyle = attachedStyle & ~captionBits;
            var source = HwndSource.FromHwnd(hwnd)!;
            int restoredCount = 0, changes = 0;
            IntPtr ObserveFrame(IntPtr target, int message, IntPtr w, IntPtr l, ref bool handled)
            {
                if (target == hwnd && message == 0x007D && w == new IntPtr(-16) && l != IntPtr.Zero)
                {
                    int style = Marshal.ReadInt32(l, sizeof(int));
                    log.WriteLine($"caption transition old={Marshal.ReadInt32(l):X} new={style:X} hidden={HiddenCaption(hwnd)}");
                    ++changes;
                    if ((style & captionBits) == captionBits || !HiddenCaption(hwnd)) ++restoredCount;
                }
                return IntPtr.Zero;
            }
            source.AddHook(ObserveFrame);
            try
            {
                int previous = SetWindowLongW(hwnd, -16, bareStyle);
                int afterRemoval = GetWindowLongW(hwnd, -16);
                int baseline = (stockBare & captionBits) == captionBits ? stockBare & ~frameBit : stockBare;
                SetWindowLongW(hwnd, -16, hostStyle | captionBits);
                int afterRestore = GetWindowLongW(hwnd, -16);
                log.WriteLine($"caption refresh host removed={afterRemoval:X} returned={afterRestore:X} changes={changes} reappeared={restoredCount}");
                Check(previous == attachedStyle && afterRemoval == baseline &&
                    afterRestore == ((hostStyle | captionBits) & ~frameBit) && HiddenCaption(hwnd) &&
                    Ready(window) && row.Children[2] == light && editor.Text == "Preserve input",
                    "returning native caption stays hidden, same command and editor");
                Check(changes > 0 && restoredCount == 0, "no intermediate native caption");
                if (stockHidden) SetWindowLongW(hwnd, -16, hostStyle);
            }
            finally { source.RemoveHook(ObserveFrame); }
            log.WriteLine($"hit={Hit(hwnd, light)} original={oldHit} drag={Hit(hwnd, label)} baseline={oldDrag}");
            Check(Hit(hwnd, light) == oldHit && oldHit == 1 && Hit(hwnd, label) == oldDrag && oldDrag == 2,
                "native button and drag routes");
            child = new object();
            Model(true);
            window.Title = "Refreshed";
            window.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            var oldLight = light;
            light = (ButtonBase)row.Children[2];
            Check(oldLight.Command == null && oldLight.Parent == null && !oldLight.IsEnabled && light.IsEnabled,
                "group target changed, retired action detached");
            log.WriteLine($"rtl={row.FlowDirection} children={row.Children.Count} left={Left(light,row)} label={Left(label,row)} width={row.ActualWidth} text={label.Text} parameter={light.CommandParameter == child}");
            Check(Ready(window) && light.CommandParameter == child && label.Text == "Refreshed", "mirror and live parameter");
            var peer = UIElementAutomationPeer.CreatePeerForElement(light);
            ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
            Pump();
            Check(hides == 1 && window.IsVisible, "hide-view command once, no window close");
            window.FlowDirection = FlowDirection.LeftToRight;
            Model(false);
            Pump();
            Check(!row.IsVisible && row.Children.Count == 2 && original.Visibility == Visibility.Visible &&
                row.ColumnDefinitions.Count == 2, "collapsed group releases title");
            var frame = MakeFrame();
            Pump();
            var dock = ViewRow(window);
            Check(ViewReady(window), "view frame replaces group, outer caption stays collapsed");
            var red = (ButtonBase)dock.Children[0];
            var hide = (ButtonBase)dock.Children[1];
            var pin = (ButtonBase)dock.Children[2];
            var site = (ContentPresenter)dock.Children[3];
            Check(Hit(hwnd, red) == 1 && Hit(hwnd, site) == 2 &&
                  red.CommandParameter == child && pin.Visibility == Visibility.Collapsed, "view title input routes and pin");
            window.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(ViewReady(window) && red == dock.Children[0], "view header mirrored");
            ((IInvokeProvider)UIElementAutomationPeer.CreatePeerForElement(red).GetPattern(PatternInterface.Invoke)).Invoke();
            Pump();
            Check(hides == 2 && window.IsVisible, "single view command once");
            frame.Content = null;
            window.Content = editor;
            window.FlowDirection = FlowDirection.LeftToRight;
            Model(true);
            Pump();
            Check(dock.Children.Count == 3 && dock.Children[0] == hide && dock.Children[1] == pin &&
                hide.Visibility == Visibility.Visible && hide.IsHitTestVisible, "retired view restored");
            Check(Ready(window) && window.WindowStyle == oldStyle && editor.Text == "Preserve input", "group restored, input intact");
            var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            if (mode == "queued")
            {
                const string key = "Macdows.WindowStyler.OwnerLease.v1";
                var token = GetProp(hwnd, key);
                var queue = RegisterWindowMessage("Macdows.WindowStyler.QueuedDetach.v1");
                Check(token != IntPtr.Zero, "floating title registered");
                Model(false);
                Pump();
                bool busy = false, held = false;
                int requests = 0;
                var visibility = System.ComponentModel.DependencyPropertyDescriptor.FromProperty(
                    UIElement.VisibilityProperty, original.GetType());
                EventHandler receive = (_, _) => {
                    if (original.Visibility != Visibility.Collapsed || requests != 0) return;
                    ++requests;
                    busy = (int)SendMessage(hwnd, detach, handle, token) == 0x4d414358;
                    SendMessage(hwnd, queue, handle, token);
                    held = GetProp(hwnd, key) == token;
                };
                visibility.AddValueChanged(original, receive);
                Model(true);
                Pump();
                visibility.RemoveValueChanged(original, receive);
                log.WriteLine($"requests={requests} busy={busy} held={held} lease={GetProp(hwnd, key)}");
                Check(requests == 1 && busy && held && GetProp(hwnd, key) == IntPtr.Zero &&
                    GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") == IntPtr.Zero &&
                    editor.Text == "Preserve input" && hides == 2, "queued release at floating title remount");
            }
            else Check((int)SendMessage(hwnd, detach, handle, IntPtr.Zero) == 0x4d414357, "detach");
            Pump();
            Check(GetWindowLongW(hwnd, -16) == hostStyle && HiddenCaption(hwnd) == stockHidden,
                "original native frame and system title restored");
            Check(original.IsVisible && original.IsEnabled && original.IsHitTestVisible && original.CommandParameter == child &&
                row.Children.Count == 2 && row.ColumnDefinitions.Count == 2 && Grid.GetColumn(label) == 0 &&
                Equals(oldColumn, label.ReadLocalValue(Grid.ColumnProperty)) && Hit(hwnd, original) == oldHit, "original restored");
            window.Close();
            owner.Close();
            return 0;
        }
        catch (Exception error) { log.WriteLine(error); return 1; }
    }
}
