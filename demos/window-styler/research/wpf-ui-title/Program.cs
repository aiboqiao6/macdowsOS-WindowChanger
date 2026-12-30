using System;
using System.Linq;
using System.Reflection;
using System.IO;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Wpf.Ui.Controls;
using TextBox = System.Windows.Controls.TextBox;
using Button = System.Windows.Controls.Button;

partial class Sample
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);

    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);

    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);

    static int TitleChildren(IntPtr hwnd, Window window)
    {
        Guid iid = typeof(Accessibility.IAccessible).GUID;
        int hr = AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out var title);
        Check(hr == 0 && title != null, "native title provider");
        Console.WriteLine($"WindowStyle={window.WindowStyle} native children={title.accChildCount} state={title.get_accState(0):X}");
        return title.accChildCount;
    }

    static void Check(bool ok, string reason)
    {
        if (!ok) throw new InvalidOperationException(reason);
    }

    static Grid Row(TitleBar bar) => bar.Template?.FindName("PART_MainGrid", bar) as Grid;
    static ButtonBase Part(TitleBar bar, string name) => (ButtonBase)bar.Template.FindName(name, bar);
    static ButtonBase[] Originals(TitleBar bar) =>
        new[] { "PART_CloseButton", "ButtonMinimize", "PART_MaximizeButton", "PART_RestoreButton" }
            .Select(name => Part(bar, name)).ToArray();
    static Border Lights(TitleBar bar) => Row(bar)?.Children.OfType<Border>().SingleOrDefault(b => b.Name == "MacdowsTitleLights");
    static bool Prepared(TitleBar bar)
    {
        var lights = Lights(bar);
        return lights != null && lights.ActualWidth > 0 &&
            Math.Abs(lights.TranslatePoint(new Point(), (Grid)bar.Parent).X) < 1 &&
            Originals(bar).All(b => !b.IsHitTestVisible && !b.IsEnabled && b.Visibility == Visibility.Collapsed) &&
            Part(bar, "ButtonHelp").Visibility == Visibility.Visible && Part(bar, "ButtonHelp").IsEnabled;
    }

    static string State(TitleBar bar)
    {
        var lights = Lights(bar);
        var buttons = (lights?.Child as StackPanel)?.Children.OfType<Button>() ?? Enumerable.Empty<Button>();
        var win = Window.GetWindow(bar);
        var hw = new WindowInteropHelper(win).Handle;
        return $"nativeVisible={IsWindowVisible(hw)} pending={GetProp(hw, "Macdows.WindowStyler.PendingShow.v1")} " +
            $"owner={GetProp(hw, "Macdows.WindowStyler.Owner.v1")} resize={win.ResizeMode} " +
            $"prepared={Prepared(bar)} width={lights?.ActualWidth} left={lights?.TranslatePoint(new Point(), (Grid)bar.Parent).X} " +
            $"max={bar.CanMaximize}/{bar.ShowMaximize} help={Part(bar, "ButtonHelp").Visibility} " +
            "lights=" + string.Join(",", buttons.Select(b => $"{b.CommandParameter}/{b.IsEnabled}/{b.Command?.CanExecute(b.CommandParameter)}")) +
            " originals=" + string.Join(",", Originals(bar).Select(b => $"{b.Visibility}/{b.IsEnabled}/{b.IsHitTestVisible}"));
    }

    static async void Exercise(Window window, TitleBar bar, TextBox input, Button extra, string output)
    {
        try
        {
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            var lights = Lights(bar);
            Check(Prepared(bar), "title not prepared at first render");
            if (extra != null)
            {
                var parent = (Grid)bar.Parent;
                var originalColumns = parent.ColumnDefinitions.Cast<ColumnDefinition>().ToArray();
                var probe = new Point(extra.ActualWidth / 2, extra.ActualHeight / 2);
                var hit = parent.InputHitTest(extra.TranslatePoint(probe, parent)) as DependencyObject;
                Check(hit == extra || (hit != null && extra.IsAncestorOf(hit)), "sibling command hit");
                int actions = 0;
                extra.Click += (_, _) => ++actions;
                ((IInvokeProvider)new ButtonAutomationPeer(extra)).Invoke();
                await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
                Check(actions == 1 && Prepared(bar), "sibling command");
                Grid.SetColumnSpan(bar, 3);
                Grid.SetColumn(bar, 1);
                await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
                Check(Lights(bar) == null && Originals(bar).Any(b => b.IsEnabled && b.IsHitTestVisible &&
                    b.Visibility == Visibility.Visible), "partial span restoration");
                Grid.SetColumn(bar, 0);
                Grid.SetColumnSpan(bar, 4);
                await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
                Check(Prepared(bar) && input.Text == "Kept" && extra.IsEnabled &&
                    parent.ColumnDefinitions.Cast<ColumnDefinition>().SequenceEqual(originalColumns),
                    "spanning title recovery");
                lights = Lights(bar);
                File.AppendAllText(output, "PASS four columns, sibling hit, partial span and recovery" + Environment.NewLine);
            }
            var buttons = ((StackPanel)lights.Child).Children.OfType<Button>().ToArray();
            Action<int> invoke = index => ((IInvokeProvider)new ButtonAutomationPeer(buttons[index])).Invoke();
            int help = 0;
            bar.HelpClicked += (_, _) => ++help;
            ((IInvokeProvider)new ButtonAutomationPeer((Button)Part(bar, "ButtonHelp"))).Invoke();
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            Check(help == 1 && input.Text == "Kept", "help and input");
            invoke(2);
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            Check(window.WindowState == WindowState.Maximized && Prepared(bar) &&
                Equals(buttons[2].CommandParameter, "restore"), "maximize");
            File.AppendAllText(output, "maximized " + State(bar) + Environment.NewLine);
            invoke(2);
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            Check(window.WindowState == WindowState.Normal && Prepared(bar), "restore");
            invoke(1);
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            Check(window.WindowState == WindowState.Minimized, "minimize");
            window.WindowState = WindowState.Normal;
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            int cancelled = 0;
            System.ComponentModel.CancelEventHandler cancel = (_, e) => { ++cancelled; e.Cancel = true; };
            window.Closing += cancel;
            invoke(0);
            await window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle);
            window.Closing -= cancel;
            Check(cancelled == 1 && window.IsVisible && Prepared(bar), "cancel close");
            File.AppendAllText(output, "Help, input, maximize, restore, minimize and cancel close passed.");
        }
        catch (Exception e) { File.AppendAllText(output, e.ToString()); }
    }

    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int value);
    static void CheckTool(IntPtr hwnd, bool attached = false) {
        int style = GetWindowLongW(hwnd,-16), ex = GetWindowLongW(hwnd,-20);
        Console.WriteLine($"owned tool style={style:X8} ex={ex:X8}");
        Check((style & 0x00cf0000) == (attached ? 0x00870000 : 0x00c70000) && (ex & 0x40080) == 0x80, "tool without system menu");
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            app.Resources.MergedDictionaries.Add(new Wpf.Ui.Markup.ThemesDictionary());
            app.Resources.MergedDictionaries.Add(new Wpf.Ui.Markup.ControlsDictionary());
            if (args.Contains("--show-message")) return ShowMessage();
            if (args.Contains("--message-title")) return MessageTitle(args[0]);
            if (args.Contains("--resource-title")) return ResourceTitle(args[0], args.Contains("--maximized"));
            var window = new UiWindow { Width = 840, Height = 530, ExtendsContentIntoTitleBar = true, Title = "Wpf.Ui header" };
            bool tool = args.Contains("--owned-tool");
            if (tool)
            {
                if (args.Contains("--reveal") == args.Contains("--show") || args.Contains("--shown"))
                    throw new ArgumentException("Use --owned-tool with --show or --reveal on an isolated desktop");
                window.ShowInTaskbar = false;
                window.WindowStyle = WindowStyle.ToolWindow;
            }
            var grid = new Grid();
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            grid.RowDefinitions.Add(new RowDefinition());
            var input = new TextBox { Text = "Kept" };
            var bar = new TitleBar { Title = "Title", Header = input, ShowHelp = true };
            bool headerRoles = args.Contains("--header-roles");
            if (headerRoles && (!args.Contains("--shown") || args.Contains("--show") || args.Contains("--reveal")))
                throw new ArgumentException("Use --header-roles with --shown on the isolated desktop.");
            bool spanning = args.Contains("--spanning") || headerRoles;
            Button extra = null;
            if (spanning)
            {
                foreach (int weight in new[] {448, 39, 13, 40})
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(weight, GridUnitType.Star) });
                var navigation = new Grid();
                Grid.SetRow(navigation, 1);
                Grid.SetColumnSpan(navigation, 4);
                grid.Children.Add(navigation);
                Grid.SetColumnSpan(bar, 4);
                bar.UseSnapLayout = true;
                bar.VerticalAlignment = VerticalAlignment.Center;
            }
            grid.Children.Add(bar);
            if (headerRoles)
            {
                var header = new StackPanel { Orientation = Orientation.Horizontal,
                    HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
                foreach (var label in new[] { "Download", "Settings", "Home" })
                    header.Children.Add(new Button { Content = label, Margin = new Thickness(0,0,9,0) });
                bar.Header = header;
                grid.Children.Add(input);
                Grid.SetRow(input, 1);
            }
            else if (spanning)
            {
                extra = new Button { Content = "More", HorizontalAlignment = HorizontalAlignment.Right,
                    VerticalAlignment = VerticalAlignment.Center };
                System.Windows.Shell.WindowChrome.SetIsHitTestVisibleInChrome(extra, true);
                grid.Children.Add(extra);
            }
            window.Content = grid;
            if (args.Contains("--show"))
            {
                if (tool)
                {
                    var parentWindow = new Window();
                    new WindowInteropHelper(parentWindow).EnsureHandle();
                    window.Owner = parentWindow;
                    window.Title = "";
                    window.SourceInitialized += (_, _) => {
                        var handle = new WindowInteropHelper(window).Handle;
                        SetWindowLongW(handle,-16,GetWindowLongW(handle,-16) & ~0x80000);
                        CheckTool(handle, (GetWindowLongW(handle, -16) & 0xc00000) == 0x800000);
                    };
                }
                window.Closed += (_, _) => app.Shutdown();
                EventHandler render = null;
                render = (_, _) => {
                    if (!window.IsVisible) return;
                    CompositionTarget.Rendering -= render;
                    SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Prepared(bar) ? 2 : 3));
                    if (args.Length >= 2 && !args[1].StartsWith("--"))
                    {
                        File.WriteAllText(args[1], "first " + State(bar) + Environment.NewLine);
                        if (tool) CheckTool(new WindowInteropHelper(window).Handle, true);
                        Exercise(window, bar, input, extra, args[1]);
                    }
                };
                CompositionTarget.Rendering += render;
                return app.Run(window);
            }
            var owner = new Window();
            var ownerHandle = new WindowInteropHelper(owner).EnsureHandle();
            window.Owner = owner;
            var hwnd = new WindowInteropHelper(window).EnsureHandle();
            if (tool)
            {
                SetWindowLongW(hwnd,-16,GetWindowLongW(hwnd,-16) & ~0x80000);
                CheckTool(hwnd);
            }
            HwndSource.FromHwnd(hwnd).RootVisual = window;
            if (args.Contains("--shown")) window.Show();
            window.ApplyTemplate();
            bar.ApplyTemplate();
            Action layout = () => {
                window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
                grid.Measure(new Size(840, 530));
                grid.Arrange(new Rect(0, 0, 840, 530));
                grid.UpdateLayout();
            };
            layout();
            var adapter = Assembly.LoadFrom(args[0]).GetType("Macdows.WpfInline.Entry");
            int Call(string method) => (int)adapter.GetMethod(method).Invoke(null, new object[] { $"{hwnd}|{ownerHandle}|258" });
            var before = Originals(bar);
            var originalFlags = before.Select(b => (b.Visibility,b.IsHitTestVisible,b.IsEnabled)).ToArray();
            if (headerRoles)
            {
                bar.ShowMinimize = bar.ShowMaximize = false;
                layout();
                Console.WriteLine("stock close only: " + string.Join(",", before.Select(b => b.Visibility)));
                Check(before[0].IsVisible && before.Skip(1).All(b => b.Visibility == Visibility.Collapsed),
                    "stock template removes unused slots");
                bar.ShowMaximize = bar.ShowMinimize = true;
                layout();
            }
            int probe = Call("Probe");
            if (probe != 0)
            {
                for (FrameworkElement node = Row(bar); node != null; node = VisualTreeHelper.GetParent(node) as FrameworkElement)
                {
                    Console.Error.WriteLine($"{node.GetType().Name} margin={node.Margin} clip={node.Clip != null} " +
                        $"render={node.RenderTransform} layout={node.LayoutTransform} " +
                        $"padding={(node as Control)?.Padding ?? (node as Border)?.Padding} " +
                        $"border={(node as Control)?.BorderThickness ?? (node as Border)?.BorderThickness} " +
                        $"alignment={node.HorizontalAlignment} size={node.Width}/{node.MaxWidth} name={node.Name}");
                }
            }
            Check(probe == 0, "toolkit title probe");
            int originalChildren = TitleChildren(hwnd, window);
            Check(Call("Attach") == 0, "toolkit title attach");
            layout();
            Check(Prepared(bar), "leftmost slot and original suppression");
            if (args.Contains("--reveal"))
            {
                var originalStrip = Lights(bar);
                var originals = Originals(bar);
                int exposed = 0;
                EventHandler changed = (_, _) => {
                    if (originals.Any(b => b.Visibility == Visibility.Visible || b.IsEnabled || b.IsHitTestVisible))
                        ++exposed;
                };
                var properties = new[] { UIElement.VisibilityProperty, UIElement.IsEnabledProperty,
                    UIElement.IsHitTestVisibleProperty }.Select(p =>
                    System.ComponentModel.DependencyPropertyDescriptor.FromProperty(p, typeof(ButtonBase))).ToArray();
                foreach (var original in originals)
                    foreach (var property in properties) property.AddValueChanged(original, changed);
                bool first = false;
                EventHandler render = null;
                render = (_, _) => {
                    if (!window.IsVisible) return;
                    CompositionTarget.Rendering -= render;
                    var current = Lights(bar);
                    var left = current == null ? double.NaN : current.TranslatePoint(new Point(), window).X;
                    first = current == originalStrip && Prepared(bar) && Math.Abs(left) < 1 &&
                        originals.SequenceEqual(Originals(bar)) && (!spanning || extra.IsEnabled && extra.IsVisible);
                    Console.WriteLine($"first render bits={IntPtr.Size * 8} left={left} retained={current == originalStrip} " +
                        $"exposed={exposed} ready={first}");
                };
                CompositionTarget.Rendering += render;
                window.Show();
                layout();
                CompositionTarget.Rendering -= render;
                foreach (var original in originals)
                    foreach (var property in properties) property.RemoveValueChanged(original, changed);
                Check(first && exposed == 0, "hidden-to-visible title handoff");
            }
            Check(TitleChildren(hwnd, window) == 0, "native title suppressed");
            var light = ((StackPanel)Lights(bar).Child).Children.OfType<Button>().ToArray();
            Check(Math.Abs(light[0].TranslatePoint(new Point(), grid).X) < 1, "physical left for first hit target");
            Check(light.Length == 3 && light.All(b => b.Command == bar.TemplateButtonCommand) &&
                light.Select(b => (string)b.CommandParameter).SequenceEqual(new[]{"close","minimize","maximize"}), "routes");
            if (tool)
            {
                CheckTool(hwnd, true);
                if (!SystemParameters.HighContrast && OperatingSystem.IsWindowsVersionAtLeast(10,0,22000))
                {
                    Check(GetProp(hwnd, "Macdows.WindowStyler.Caption.Border.v1") != IntPtr.Zero, "tool DWM ownership");
                    Console.WriteLine("PASS native tool border retired");
                }
                for (int n = 1; n <= 3; ++n)
                {
                    bar.ShowMinimize = n >= 2;
                    bar.ShowMaximize = n == 3;
                    layout();
                    Check(Prepared(bar) && light.Count(b => b.IsVisible) == n, "tool role change");
                    foreach (var button in light.Where(b => b.IsVisible))
                    {
                        var dot = (FrameworkElement)button.Template.FindName("Dot",button);
                        Check(button.ActualWidth == 20 && dot.ActualWidth == 12 && dot.ActualHeight == 12, "tool dimensions");
                    }
                }
                int veto = 0;
                System.ComponentModel.CancelEventHandler cancel = (_, e) => { ++veto; e.Cancel = true; };
                window.Closing += cancel;
                ((IInvokeProvider)new ButtonAutomationPeer(light[0])).Invoke();
                layout();
                window.Closing -= cancel;
                Check(veto == 1 && window.IsVisible && Prepared(bar), "tool close veto");
                Console.WriteLine("PASS tool one/two/three keys, 20 DIP slots, 12 DIP dots and close veto");
            }
            if (headerRoles)
            {
                var header = (StackPanel)bar.Header;
                var actions = header.Children.OfType<Button>().ToArray();
                int commands = 0;
                foreach (var button in actions) button.Click += (_, _) => ++commands;
                var strip = Lights(bar);
                void Verify(int mask)
                {
                    layout();
                    string roles = string.Join(",", light.Where(b => b.IsVisible).Select(b => b.CommandParameter));
                    Console.WriteLine($"mask={mask} roles={roles} width={strip.ActualWidth}");
                    Check(strip == Lights(bar) && Originals(bar).SequenceEqual(before) &&
                        before.All(b => !b.IsEnabled && !b.IsHitTestVisible && b.Visibility == Visibility.Collapsed),
                        "original controls remain retired");
                    Check(light.Select((b, i) => b.IsVisible == ((mask & (1 << i)) != 0)).All(ok => ok),
                        "visible lights follow requested caption roles");
                    var first = light.FirstOrDefault(b => b.IsVisible);
                    Check(first == null ? strip.ActualWidth == 0 :
                        Math.Abs(first.TranslatePoint(new Point(), grid).X) < 1, "remaining role starts at physical left");
                    foreach (var button in actions.Where(b => b.IsVisible))
                    {
                        var point = button.TranslatePoint(new Point(button.ActualWidth/2,button.ActualHeight/2),grid);
                        var target = grid.InputHitTest(point) as DependencyObject;
                        Check(target == button || (target != null && button.IsAncestorOf(target)), "header navigation hit");
                    }
                }
                Verify(7);
                bar.ShowMinimize = bar.ShowMaximize = false;
                Verify(1);
                actions[0].Visibility = Visibility.Collapsed;
                bar.ShowClose = false;
                Verify(0);
                bar.ShowMinimize = true;
                Verify(2);
                bar.FlowDirection = FlowDirection.RightToLeft;
                bar.ShowMaximize = true;
                Verify(6);
                bar.ShowClose = true;
                bar.FlowDirection = FlowDirection.LeftToRight;
                actions[0].Visibility = Visibility.Visible;
                Verify(7);
                var originalGroup = (Grid)before[0].Parent;
                originalGroup.Visibility = Visibility.Collapsed;
                layout();
                Check(light.All(b => !b.IsVisible), "visibility follows restored group");
                originalGroup.ClearValue(UIElement.VisibilityProperty);
                layout();
                Check(light.All(b => b.IsVisible && b.IsEnabled), "restored group enables all roles");
                foreach (var button in actions) ((IInvokeProvider)new ButtonAutomationPeer(button)).Invoke();
                layout();
                Check(commands == 3 && actions.SequenceEqual(header.Children.OfType<Button>()), "header navigation commands");
                Console.WriteLine("PASS original group collapse and recovery, header commands=" + commands);
            }
            if (args.Contains("--handoff"))
            {
                var yellow = light[1];
                int events = 0, help = 0;
                yellow.Click += (_, _) => ++events;
                bar.HelpClicked += (_, _) => ++help;
                var activate = yellow.GetType().GetMethod("OnClick", BindingFlags.Instance | BindingFlags.NonPublic);
                var original = before[1];
                var parameter = original.CommandParameter;
                original.SetCurrentValue(ButtonBase.CommandParameterProperty, Part(bar, "ButtonHelp").CommandParameter);
                activate.Invoke(yellow, null);
                Console.WriteLine($"pending Wpf.Ui role {yellow.CommandParameter} click={events} help={help}");
                original.SetCurrentValue(ButtonBase.CommandParameterProperty, parameter);
                layout();
                Check(events == 0 && help == 0 && yellow.IsEnabled && Prepared(bar), "pending help parameter");
                bar.ShowMinimize = false;
                activate.Invoke(yellow, null);
                Console.WriteLine($"pending Wpf.Ui capability click={events}");
                Check(events == 0, "hidden capability cannot invoke");
                bar.ShowMinimize = true;
                layout();
            }
            bar.ShowMinimize = false;
            layout();
            Check(!light[1].IsEnabled && !before[1].IsEnabled, "capability changed");
            bar.ShowMinimize = true;
            layout();
            Check(light[1].IsEnabled && Prepared(bar), "capability restored");
            bar.FlowDirection = FlowDirection.RightToLeft;
            layout();
            Check(Prepared(bar), "mirrored title, light column " + Grid.GetColumn(Lights(bar)) +
                " of " + Row(bar).ColumnDefinitions.Count);
            bar.FlowDirection = FlowDirection.LeftToRight;
            var template = bar.Template;
            bar.Template = null;
            layout();
            // Detached controls lose the template triggers that formerly
            // decided visibility. Verify removal of the adapter overrides.
            Check(before.All(b => b.IsEnabled && b.IsHitTestVisible &&
                !DependencyPropertyHelper.GetValueSource(b, UIElement.VisibilityProperty).IsCurrent),
                "old template restoration " + string.Join(", ", before.Select(b =>
                    b.Visibility + "/" + b.IsEnabled + "/" + b.IsHitTestVisible)));
            bar.Template = template;
            bar.ApplyTemplate();
            layout();
            Check(Prepared(bar) && input.Text == "Kept", "rebuilt title");
            Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), ownerHandle,
                IntPtr.Zero).ToInt32() == 0x4D414357, "detach");
            layout();
            Check(Lights(bar) == null && Row(bar).ColumnDefinitions.Count == 0 && input.Text == "Kept" &&
                Originals(bar).Select(b => (b.Visibility,b.IsHitTestVisible,b.IsEnabled)).SequenceEqual(originalFlags),
                "restored original title");
            Check(TitleChildren(hwnd, window) == originalChildren, "native title restored");
            if (tool)
            {
                CheckTool(hwnd);
                Check(GetProp(hwnd, "Macdows.WindowStyler.Caption.Border.v1") == IntPtr.Zero, "tool border released");
            }
            window.Close();
            owner.Close();
            Console.WriteLine("Wpf.Ui 2.1 title layout, commands, help, RTL, template refresh and restoration passed");
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
