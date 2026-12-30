using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Threading.Tasks;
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

internal static class VendorInputFixture
{
    const string ShellControls = "Microsoft.VisualStudio.PlatformUI.Shell.Controls.";

    [DllImport("user32.dll")]
    static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")]
    static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")]
    static extern void mouse_event(uint flags, int x, int y, uint data, UIntPtr extra);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    static void CheckReattach(Grid title, StackPanel originals)
    {
        using (CaptionButtons.TryAttach(title, originals) ??
               throw new InvalidOperationException("Initial vendor title rejected."))
        {
            originals.Visibility = Visibility.Visible;
            originals.IsEnabled = true;
            originals.IsHitTestVisible = true;
        }
        if (originals.Visibility != Visibility.Visible || !originals.IsEnabled || !originals.IsHitTestVisible)
            throw new InvalidOperationException("The refresh settings were lost on detach.");
        if (!CaptionButtons.CanAttach(title, originals))
            throw new InvalidOperationException("A refreshed title with ordinary local values cannot reattach.");
        using (var next = CaptionButtons.TryAttach(title, originals) ??
               throw new InvalidOperationException("Second attachment rejected."))
        {
            if (originals.Visibility != Visibility.Collapsed || originals.IsEnabled || originals.IsHitTestVisible ||
                !title.Children.Contains(next.Lights) || Grid.GetColumn(next.Lights) != 0)
                throw new InvalidOperationException("Reattachment did not restore the left column and suppress originals.");
        }
        if (!Equals(originals.ReadLocalValue(UIElement.VisibilityProperty), Visibility.Visible) ||
            !Equals(originals.ReadLocalValue(UIElement.IsEnabledProperty), true) ||
            !Equals(originals.ReadLocalValue(UIElement.IsHitTestVisibleProperty), true) ||
            title.ColumnDefinitions.Count != 0)
            throw new InvalidOperationException("Second detach lost the original caption values or title layout.");
        Console.WriteLine("PASS refreshed Visual Studio caption reattaches and retains explicit values after detach");

        originals.Visibility = Visibility.Hidden;
        if (CaptionButtons.CanAttach(title, originals))
            throw new InvalidOperationException("Hidden caption accepted.");
        originals.Visibility = Visibility.Visible;
        originals.IsEnabled = false;
        if (CaptionButtons.CanAttach(title, originals))
            throw new InvalidOperationException("Disabled caption accepted.");
        originals.IsEnabled = true;
        originals.IsHitTestVisible = false;
        if (CaptionButtons.CanAttach(title, originals))
            throw new InvalidOperationException("Non-interactive caption accepted.");
        Console.WriteLine("PASS hidden, disabled and non-interactive caption groups stay untouched");
    }

    static async Task CheckLayerRefresh(Window window, Grid title, CaptionButtons lease)
    {
        var previous = (Grid)title.Children[0];
        var replacement = new Grid();
        var menu = new Button { Content = "Application menu", Width = 120, HorizontalAlignment = HorizontalAlignment.Left };
        replacement.Children.Add(menu);
        var sample = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        bool retained = true;
        EventHandler refresh = (_, _) => retained &= lease.RefreshOriginals();
        EventHandler render = (_, _) =>
        {
            if (sample.Task.IsCompleted)
                return;
            var lights = lease.Lights;
            var left = lights.TransformToAncestor(title).TransformBounds(new Rect(lights.RenderSize)).Left;
            var menuLeft = menu.TransformToAncestor(title).TransformBounds(new Rect(menu.RenderSize)).Left;
            Console.WriteLine($"First title render: lights={left}, width={lights.ActualWidth}, menu={menuLeft}, " +
                $"old column={Grid.GetColumn(previous)}, original group suppressed={!lease.OriginalGroup.IsVisible}, retained={retained}");
            var centers = lights.Children.Cast<FrameworkElement>().Select(b =>
                b.TransformToAncestor(lights).Transform(new Point(b.ActualWidth / 2, 0)).X).ToArray();
            Console.WriteLine("Lamp centers: " + string.Join(", ", centers));
            sample.TrySetResult(centers.Length == 3 && centers.Select((x, i) => Math.Abs(x - (18 + 20 * i)) < 1).All(ok => ok) &&
                retained && lights.IsVisible && Math.Abs(left) < 1 &&
                menu.IsVisible && menu.IsEnabled && menu.IsHitTestVisible && menuLeft >= left + lights.ActualWidth - 1 &&
                !lease.OriginalGroup.IsVisible && !lease.OriginalGroup.IsEnabled &&
                Grid.GetColumn(previous) == 0 &&
                previous.ReadLocalValue(Grid.ColumnProperty) == DependencyProperty.UnsetValue);
        };
        window.LayoutUpdated += refresh;
        CompositionTarget.Rendering += render;
        try
        {
            title.Children.Remove(previous);
            title.Children.Insert(0, replacement);
            if (await Task.WhenAny(sample.Task, Task.Delay(2000)) != sample.Task || !await sample.Task)
                throw new InvalidOperationException("A replaced menu layer overlaps the lights or lost its title state.");

            // Restyle the existing items without adding or removing a child.
            sample = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            replacement.ClearValue(Grid.ColumnProperty);
            lease.Lights.Visibility = Visibility.Collapsed;
            if (await Task.WhenAny(sample.Task, Task.Delay(2000)) != sample.Task || !await sample.Task)
                throw new InvalidOperationException("Restyling the same title items removed the lights or their column.");
        }
        finally
        {
            CompositionTarget.Rendering -= render;
            window.LayoutUpdated -= refresh;
        }
        lease.Dispose();
        if (menu.Parent != replacement || replacement.Parent != title || title.ColumnDefinitions.Count != 0 ||
            Grid.GetColumn(replacement) != 0 || replacement.ReadLocalValue(Grid.ColumnProperty) != DependencyProperty.UnsetValue ||
            !lease.OriginalGroup.IsVisible || !lease.OriginalGroup.IsEnabled)
            throw new InvalidOperationException("Detach did not restore the replacement title layer and caption group.");
        Console.WriteLine("PASS menu replacement preserves the left column through first render and restores on detach");
    }

    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);

    [StructLayout(LayoutKind.Sequential)]
    struct FrameRect { public int Left, Top, Right, Bottom; }
    [DllImport("dwmapi.dll")]
    static extern int DwmGetWindowAttribute(IntPtr hwnd, int key, out FrameRect frame, int bytes);

    [DllImport("user32.dll")] static extern bool EnableWindow(IntPtr hwnd, bool enabled);

    static async Task CheckCommands(string bridge, Window window, Grid sample, StackPanel buttons,
        Dictionary<int, object> parameters, List<int> results)
    {
        // Use a named template so the packaged adapter performs its own discovery,
        // change notifications, caption suppression and restoration.
        var host = new FrameworkElementFactory(sample.Parent.GetType(), "MainWindowTitleBar");
        host.SetValue(FrameworkElement.VerticalAlignmentProperty, VerticalAlignment.Top);
        host.SetValue(FrameworkElement.HeightProperty, 40d);
        var row = new FrameworkElementFactory(typeof(Grid), "Row");
        row.SetValue(Grid.IsSharedSizeScopeProperty, true);
        host.AppendChild(row);
        for (int i = 0; i < 5; ++i)
        {
            var layer = new FrameworkElementFactory(typeof(Grid));
            row.AppendChild(layer);
            if (i != 4) continue;
            var controls = new FrameworkElementFactory(typeof(StackPanel), "WindowTitleBarButtons");
            controls.SetValue(StackPanel.OrientationProperty, Orientation.Horizontal);
            controls.SetValue(FrameworkElement.HorizontalAlignmentProperty, HorizontalAlignment.Right);
            layer.AppendChild(controls);
        }
        window.Template = new ControlTemplate(typeof(Window)) { VisualTree = host };
        window.ApplyTemplate();
        var originals = (StackPanel)window.Template.FindName("WindowTitleBarButtons", window);
        originals.Name = "WindowTitleBarButtons";
        var title = (Grid)window.Template.FindName("Row", window);
        while (buttons.Children.Count != 0)
        {
            var original = buttons.Children[0];
            buttons.Children.RemoveAt(0);
            originals.Children.Add(original);
        }
        foreach (CommandBinding binding in sample.CommandBindings) title.CommandBindings.Add(binding);
        window.UpdateLayout();
        var assembly = AssemblyLoadContext.Default.LoadFromAssemblyPath(bridge);
        var entry = assembly.GetType("Macdows.WpfInline.Entry", true)!;
        var hwnd = new WindowInteropHelper(window).Handle;
        var owner = new Window();
        var handle = new WindowInteropHelper(owner).EnsureHandle();
        var rc = (int)entry.GetMethod("Attach")!.Invoke(null, new object[] { $"{hwnd}|{handle}|282" })!;
        if (rc != 0) throw new InvalidOperationException("Main title rejected " + rc);
        StackPanel Strip() => title.Children.OfType<StackPanel>().Single();
        var source = (ButtonBase)originals.Children[0];
        var command = (RoutedCommand)source.Command;
        var hit = source.GetType().GetProperty("HitTestResult")!;
        ButtonBase Red() => (ButtonBase)Strip().Children[0];
        static void Queue(ButtonBase button)
        {
            var peer = UIElementAutomationPeer.CreatePeerForElement(button);
            ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
        }
        Task Pump() => window.Dispatcher.InvokeAsync(() => {}, DispatcherPriority.ApplicationIdle).Task;
        await Pump();
        void CheckPosition()
        {
            window.UpdateLayout();
            if (DwmGetWindowAttribute(hwnd, 9, out var frame, Marshal.SizeOf<FrameRect>()) < 0)
                throw new InvalidOperationException("Cannot read visible frame");
            var scale = PresentationSource.FromVisual(title)!.CompositionTarget.TransformToDevice.M11;
            for (int i = 0; i < 3; ++i)
            {
                var light = (ButtonBase)Strip().Children[i];
                double center = light.PointToScreen(new Point(light.ActualWidth / 2, 0)).X - frame.Left;
                var point = light.PointToScreen(new Point(light.ActualWidth / 2, light.ActualHeight / 2));
                var packed = new IntPtr(((int)point.Y << 16) | ((int)point.X & 65535));
                var native = SendMessage(hwnd, 0x84, IntPtr.Zero, packed).ToInt32();
                Console.WriteLine($"visible slot {i} x={center} scale={scale} hit={native}");
                if (native != (i == 0 ? 20 : i == 1 ? 8 : 9))
                    throw new InvalidOperationException("Replacement native hit lost");
                if (Math.Abs(center - (18 + i * 20) * scale) > .51)
                    throw new InvalidOperationException("Visible title frame inset");
            }
        }
        CheckPosition();
        var border = (Border)title.Parent;
        var padding = border.Padding;
        var initial = Strip().ActualWidth + Strip().Margin.Right;
        var dpiScale = PresentationSource.FromVisual(title)!.CompositionTarget.TransformToDevice.M11;
        foreach (var offset in new[] { 2d, 0d })
        {
            border.Padding = new Thickness(padding.Left + offset / dpiScale, padding.Top, padding.Right, padding.Bottom);
            window.UpdateLayout();
            await Pump();
            CheckPosition();
            if (Math.Abs(Strip().ActualWidth + Strip().Margin.Right - initial) * dpiScale > .51 ||
                originals.IsVisible || originals.IsEnabled || originals.IsHitTestVisible)
                throw new InvalidOperationException("Caption reserve or suppression changed on frame update");
        }
        border.Padding = padding;
        Console.WriteLine("PASS late title inset and recovery preserve the business column");
        Console.WriteLine($"adapter={assembly.GetName().Name} hitDP={System.ComponentModel.DependencyPropertyDescriptor.FromName(hit.Name, source.GetType(), source.GetType()) != null}");
        int other = 0, delivered = 0;
        CommandManager.AddPreviewExecutedHandler(title, (_, e) =>
        {
            if (e.Command == command) ++delivered;
        });
        var business = new RoutedCommand("Other", typeof(VendorInputFixture));
        title.CommandBindings.Add(new CommandBinding(business, (_, e) => { ++other; e.Handled = true; }));
        var lights = Strip();
        if (!FloatingCheck.Painted(Red(),255,95,87,true,lights.Margin.Right) ||
            !FloatingCheck.Painted((ButtonBase)lights.Children[1],255,189,46) ||
            !FloatingCheck.Painted((ButtonBase)lights.Children[2],40,200,64))
            throw new InvalidOperationException("Main title light metrics or palette changed.");
        Console.WriteLine("PASS main title uses shared 20 DIP slots and 12 DIP dots");
        var queued = Red();
        Queue(queued);
        EnableWindow(hwnd, false);
        EnableWindow(hwnd, true);
        await Pump();
        Console.WriteLine($"modal delivered={delivered} retired={queued.Command == null} enabled={Red().IsEnabled} original={originals.IsVisible} retained={lights == Strip()}");
        if (delivered != 0 || queued.Command != null || !Red().IsEnabled || originals.IsVisible || lights != Strip())
            throw new InvalidOperationException("Rapid modal transition reused an old main title command.");
        Console.WriteLine("PASS main title keeps its column and rejects pre-modal automation");
        var yellow = lights.Children[1];
        var green = lights.Children[2];
        var first = Red();
        Queue(first);
        if (results.Count != 0) throw new InvalidOperationException("Invocation was synchronous");
        source.CommandParameter = new object();
        source.CommandParameter = parameters[20];
        await Pump();
        int parameter = results.Count;
        var second = Red();
        Queue(second);
        source.CommandTarget = title;
        source.CommandTarget = null;
        await Pump();
        int target = results.Count - parameter;
        bool intact = lights.Children[1] == yellow && lights.Children[2] == green &&
            !originals.IsVisible && !originals.IsEnabled && !originals.IsHitTestVisible && Grid.GetColumn(lights) == 0;
        var previous = Red();
        int oldCount = results.Count;
        Queue(previous);
        var replacement = (ButtonBase)Activator.CreateInstance(source.GetType())!;
        hit.SetValue(replacement, 20);
        replacement.CommandParameter = parameters[20] = new object();
        replacement.Command = command;
        originals.Children.RemoveAt(0);
        originals.Children.Insert(0, replacement);
        source = replacement;
        await Pump();
        CheckPosition();
        Console.WriteLine($"replaced stale={results.Count - oldCount} retired={previous.Command == null} target={Red().CommandParameter == parameters[20]}");
        if (delivered != 0 || results.Count != oldCount || previous.Command != null || previous.IsEnabled || previous.Parent != null ||
            Red().CommandParameter != parameters[20] || lights.Children[1] != yellow || lights.Children[2] != green)
            throw new InvalidOperationException("Replacement handed an old click to a new button");
        var third = Red();
        Queue(third);
        source.Command = business;
        await Pump();
        int wrong = other;
        bool accepted = !originals.IsVisible || !originals.IsEnabled || !originals.IsHitTestVisible ||
            title.ColumnDefinitions.Count != 0 || title.Children.Count != 5;
        if (!accepted)
        {
            Queue(source);
            await Pump();
            if (other != 1) throw new InvalidOperationException("Business command unavailable after handback");
        }
        source.Command = new RoutedCommand(command.Name, command.OwnerType);
        await Pump();
        if (!originals.IsVisible || title.ColumnDefinitions.Count != 0)
            throw new InvalidOperationException("Unrelated command with the same name was accepted");
        source.Command = command;
        await Pump();
        Queue(Red());
        hit.SetValue(source, 8);
        await Pump();
        bool returned = originals.IsVisible && originals.IsEnabled && originals.IsHitTestVisible &&
            title.ColumnDefinitions.Count == 0 && title.Children.Count == 5;
        hit.SetValue(source, 20);
        await Pump();
        Console.WriteLine($"hit role handback={returned} stale={results.Count - oldCount} reattached={!originals.IsVisible}");
        if (!returned || results.Count != oldCount || originals.IsVisible)
            throw new InvalidOperationException("Hit role change ignored");
        int before = results.Count;
        Queue(Red());
        await Pump();
        int fresh = results.Count - before;
        var prior = Red();
        Queue(prior);
        source.CommandParameter = new object();
        var end = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
        if (SendMessage(hwnd, end, handle, IntPtr.Zero).ToInt32() != 0x4D414357)
            throw new InvalidOperationException("Detach failed");
        await Pump();
        source.CommandParameter = parameters[20];
        await Pump();
        owner.Close();
        Console.WriteLine($"stale parameter={parameter} target={target} unrelated={wrong} accepted={accepted} fresh={fresh} other lights={intact} detached enabled={prior.IsEnabled} command={prior.Command != null}");
        if (parameter != 0 || target != 0 || wrong != 0 || accepted || fresh != 1 || delivered != 1 || !intact ||
            results.Count != before + 1 || prior.Command != null || prior.IsEnabled || prior.IsHitTestVisible ||
            !originals.IsVisible || !originals.IsEnabled || !originals.IsHitTestVisible)
            throw new InvalidOperationException("Invalid command handoff");
        Console.WriteLine("PASS main caption commands, parameter, target, siblings and release");
    }

    internal static int Run(string ide, bool refreshOnly = false, bool layersOnly = false, bool floating = false,
        string? commandBridge = null)
    {
        var dirs = new[] { ide, Path.Combine(ide, "PrivateAssemblies"), Path.Combine(ide, "PublicAssemblies") };
        AssemblyLoadContext.Default.Resolving += (context, name) => dirs
            .Select(dir => Path.Combine(dir, name.Name + ".dll"))
            .Where(File.Exists)
            .Select(context.LoadFromAssemblyPath)
            .FirstOrDefault();

        var assembly = AssemblyLoadContext.Default.LoadFromAssemblyPath(Path.Combine(ide, "Microsoft.VisualStudio.Shell.ViewManager.dll"));
        var buttonType = assembly.GetType(ShellControls + "WindowTitleBarButton", true)!;
        var commandType = assembly.GetType(ShellControls + "ViewCommands", true)!;
        var hitTest = buttonType.GetProperty("HitTestResult")!;
        var app = new Application();
        if (commandBridge != null) app.ShutdownMode = ShutdownMode.OnMainWindowClose;
        if (floating) return FloatingCheck.Run(assembly, app);
        var shell = AssemblyLoadContext.Default.LoadFromAssemblyPath(Path.Combine(ide, "Microsoft.VisualStudio.Shell.UI.Internal.dll"));
        var win = (Window)Activator.CreateInstance(assembly.GetType(ShellControls + "CustomChromeWindow", true)!)!;
        win.Title = "WindowChanger native command fixture";
        win.Width = 750;
        win.Height = 300;
        win.WindowStyle = WindowStyle.None;
        var body = new DockPanel();
        win.Content = body;

        var title = new Grid { Height = 40, Background = Brushes.White };
        Grid.SetIsSharedSizeScope(title, true);
        var titleHost = (Border)Activator.CreateInstance(shell.GetType("Microsoft.VisualStudio.PlatformUI.MainWindowTitleBar", true)!)!;
        titleHost.Child = title;
        DockPanel.SetDock(titleHost, Dock.Top);
        body.Children.Add(titleHost);
        body.Children.Add(new TextBlock { Text = "Owned test content", Margin = new Thickness(20) });

        var layers = Enumerable.Range(0, 5).Select(_ => new Grid()).ToArray();
        foreach (var layer in layers)
            title.Children.Add(layer);
        var originals = new StackPanel { Name = "WindowTitleBarButtons", Orientation = Orientation.Horizontal,
            HorizontalAlignment = HorizontalAlignment.Right };
        layers[4].Children.Add(originals);
        var results = new List<int>();
        var parameters = new Dictionary<int, object>();
        foreach (var role in new[] { (20, "CloseWindow"), (8, "MinimizeWindow"), (9, "ToggleMaximizeRestoreWindow") })
        {
            var command = (RoutedCommand)commandType.GetField(role.Item2)!.GetValue(null)!;
            parameters.Add(role.Item1, new object());
            var original = (ButtonBase)Activator.CreateInstance(buttonType)!;
            original.Command = command;
            original.CommandParameter = parameters[role.Item1];
            hitTest.SetValue(original, role.Item1);
            originals.Children.Add(original);
            title.CommandBindings.Add(new CommandBinding(command, (_, args) => {
                if (ReferenceEquals(args.Parameter, parameters[role.Item1]) && Equals(hitTest.GetValue(args.OriginalSource), role.Item1))
                    results.Add(role.Item1);
                args.Handled = true;
            }, (_, args) => {
                args.CanExecute = ReferenceEquals(args.Parameter, parameters[role.Item1]);
                args.Handled = true;
            }));
        }

        if (refreshOnly)
        {
            CheckReattach(title, originals);
            return 0;
        }

        if (layersOnly || commandBridge != null)
        {
            win.ShowInTaskbar = false;
            win.ShowActivated = false;
        }
        int exit = 1;
        win.ContentRendered += async (_, _) =>
        {
            try
            {
                if (commandBridge != null)
                {
                    await CheckCommands(commandBridge, win, title, originals, parameters, results);
                    exit = 0;
                    return;
                }
                using var lease = CaptionButtons.TryAttach(title, originals) ?? throw new InvalidOperationException("Vendor controls rejected.");
                win.UpdateLayout();
                if (originals.IsVisible || originals.IsEnabled || originals.IsHitTestVisible)
                    throw new InvalidOperationException("Original caption controls still accept input.");
                if (layersOnly)
                {
                    await CheckLayerRefresh(win, title, lease);
                    exit = 0;
                    return;
                }

                originals.Visibility = Visibility.Visible;
                originals.IsEnabled = true;
                originals.IsHitTestVisible = true;
                await win.Dispatcher.InvokeAsync(() => { }, DispatcherPriority.ApplicationIdle);
                if (originals.Visibility != Visibility.Collapsed || originals.IsVisible || originals.IsEnabled || originals.IsHitTestVisible)
                    throw new InvalidOperationException("The app reactivated its original caption group during refresh.");
                Console.WriteLine("PASS an app refresh cannot reactivate its original caption group");

                var group = title.Children.OfType<StackPanel>().Single();
                var hwnd = new WindowInteropHelper(win).Handle;
                SetForegroundWindow(hwnd);
                for (int index = 0; index < group.Children.Count; ++index)
                {
                    var button = (ButtonBase)group.Children[index];
                    int expected = (int)hitTest.GetValue(button)!;
                    if (expected == 9)
                    {
                        var previous = (ButtonBase)originals.Children[2];
                        var replacement = (ButtonBase)Activator.CreateInstance(buttonType)!;
                        replacement.Command = previous.Command;
                        replacement.CommandParameter = parameters[expected] = new object();
                        hitTest.SetValue(replacement, expected);
                        var rebound = new TaskCompletionSource<bool>();
                        EventHandler rebind = (_, _) => rebound.TrySetResult(lease.RefreshOriginals());
                        lease.OriginalChanged += rebind;
                        try
                        {
                            originals.Children.RemoveAt(2);
                            originals.Children.Insert(2, replacement);
                            var completed = await Task.WhenAny(rebound.Task, Task.Delay(1500));
                            if (completed != rebound.Task || !await rebound.Task)
                                throw new InvalidOperationException("The collapsed original group did not rebind after child replacement.");
                        }
                        finally { lease.OriginalChanged -= rebind; }

                        if (button.Command != null || button.IsEnabled || button.Parent != null)
                            throw new InvalidOperationException("Replaced button remains active.");
                        button = (ButtonBase)group.Children[index];
                        if (!ReferenceEquals(button.CommandParameter, replacement.CommandParameter) ||
                            !ReferenceEquals(group.Parent, title) || originals.IsVisible || replacement.IsEnabled)
                            throw new InvalidOperationException("Child replacement lost the lights, suppression or replacement command.");
                        Console.WriteLine("PASS child replacement retires the old light with the original group still suppressed");
                    }
                    var screen = button.PointToScreen(new Point(button.ActualWidth / 2, button.ActualHeight / 2));
                    var x = (int)screen.X;
                    var y = (int)screen.Y;
                    // Let the window process mouse messages while Windows moves the cursor.
                    if (!await Task.Run(() => SetCursorPos(x, y)).WaitAsync(TimeSpan.FromSeconds(2)))
                        throw new InvalidOperationException("Cannot move the isolated test cursor.");
                    Console.WriteLine($"Moved the isolated test cursor for caption command {expected}");
                    await Task.Delay(90);
                    Console.WriteLine($"Checking the native hit for caption command {expected}");
                    var hit = SendMessage(hwnd, 0x84, IntPtr.Zero, (IntPtr)((x & 0xffff) | ((y & 0xffff) << 16)));
                    if (hit.ToInt32() != expected)
                        throw new InvalidOperationException($"Native hit returned {hit} instead of {expected}.");
                    mouse_event(2, 0, 0, 0, UIntPtr.Zero);
                    await Task.Delay(60);
                    mouse_event(4, 0, 0, 0, UIntPtr.Zero);
                    await Task.Delay(120);
                    if (results.Count == 0 || results[^1] != expected)
                        throw new InvalidOperationException($"The actual mouse click did not deliver command {expected}.");
                    Console.WriteLine($"PASS native hit and routed command {expected}");
                }
                if (!results.SequenceEqual(new[] { 20, 8, 9 }))
                    throw new InvalidOperationException("Unexpected command order or duplicate delivery.");
                originals.Visibility = Visibility.Hidden;
                originals.IsEnabled = false;
                originals.IsHitTestVisible = false;
                lease.Dispose();
                if (originals.Visibility != Visibility.Hidden || originals.IsEnabled || originals.IsHitTestVisible)
                    throw new InvalidOperationException("Detach did not restore the app's latest caption policy.");
                Console.WriteLine("PASS detach restores the app's latest caption policy");
                exit = 0;
            }
            catch (Exception error)
            {
                Console.Error.WriteLine(error);
            }
            finally
            {
                win.Close();
            }
        };

        app.Run(win);
        return exit;
    }
}
