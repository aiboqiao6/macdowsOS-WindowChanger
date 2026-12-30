using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Wpf.Ui.Controls;
using Button = System.Windows.Controls.Button;

partial class Sample
{
    public sealed class Navigation : ICommand
    {
        public Navigation ViewModel => this;
        public string ApplicationTitle => "Title layout test";
        public string Downloads => "Downloads";
        public bool IsDownloads { get; init; }
        public ICommand NavigateCommand => this;
        public readonly List<string> Calls = new();
        public bool CanExecute(object parameter) => true;
        public event EventHandler CanExecuteChanged { add {} remove {} }
        public void Execute(object parameter) => Calls.Add((string)parameter);
    }

    static int ResourceTitle(string adapterPath, bool maximized)
    {
        var window = (UiWindow)Application.LoadComponent(new Uri("/WpfUiSample;component/Title.xaml", UriKind.Relative));
        var grid = (Grid)window.Content;
        var bar = grid.Children.OfType<TitleBar>().Single();
        var actions = ((StackPanel)bar.Header).Children.Cast<Wpf.Ui.Controls.Button>().ToArray();
        var routes = new[] { "download", "support", "discord" };
        var first = new Navigation { IsDownloads = true };
        var second = new Navigation();
        window.DataContext = first;
        var owner = new Window();
        var parent = new WindowInteropHelper(owner).EnsureHandle();
        window.Owner = owner;
        var hwnd = new WindowInteropHelper(window).EnsureHandle();
        HwndSource.FromHwnd(hwnd).RootVisual = window;
        void Flush()
        {
            window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
            window.UpdateLayout();
        }
        Flush();
        int initialRestore = 0;
        if (maximized)
        {
            window.WindowState = WindowState.Maximized;
            window.Show();
            Flush();
            Check(window.WindowState == WindowState.Maximized && Originals(bar)[3].IsVisible, "stock maximized title");
            initialRestore = NativeHit(Originals(bar)[3]);
            Console.WriteLine($"stock restore before attach={initialRestore}");
        }
        var entry = Assembly.LoadFrom(adapterPath).GetType("Macdows.WpfInline.Entry");
        int Call(string method) => (int)entry.GetMethod(method).Invoke(null, new object[] { $"{hwnd}|{parent}|258" });
        Check(Call("Probe") == 0 && Call("Attach") == 0, "resource attach");
        // Grid coordinates are themselves mirrored. Compare physical
        // edges of the measured controls, excluding the outer system frame.
        double Left(FrameworkElement el) => Math.Min(el.PointToScreen(new Point()).X,
            el.PointToScreen(new Point(el.ActualWidth, 0)).X);
        bool Ready()
        {
            var red = (Lights(bar)?.Child as StackPanel)?.Children.OfType<Button>().FirstOrDefault();
            return red != null && red.IsVisible && Math.Abs(Left(red) - Left(grid)) < 1 &&
                Originals(bar).All(b => !b.IsEnabled && !b.IsHitTestVisible && b.Visibility == Visibility.Collapsed);
        }
        bool painted = false;
        void Render(object sender, EventArgs e)
        {
            if (!window.IsVisible) return;
            CompositionTarget.Rendering -= Render;
            painted = Ready();
        }
        CompositionTarget.Rendering += Render;
        if (!maximized) window.Show();
        Flush();
        Check(painted && Ready(), "resource first render");
        void Navigate(Navigation context)
        {
            Flush();
            context.Calls.Clear();
            Check(actions.Length == 3 && actions[0].IsVisible == context.IsDownloads, "download visibility");
            foreach (var button in actions.Where(b => b.IsVisible))
            {
                var hit = grid.InputHitTest(button.TranslatePoint(new Point(button.ActualWidth/2,button.ActualHeight/2),grid)) as DependencyObject;
                Check(hit == button || (hit != null && button.IsAncestorOf(hit)), "navigation hit");
                Check(button.Command == context, "stale command");
                ((IInvokeProvider)new ButtonAutomationPeer(button)).Invoke();
            }
            Flush();
            Check(context.Calls.SequenceEqual(routes.Skip(context.IsDownloads ? 0 : 1)), "navigation callbacks");
            Console.WriteLine($"attached={Lights(bar)!=null} commands={string.Join(",",context.Calls)}");
        }
        // Probe the native routing seen by the shell, using only the live
        // control bounds for test input. A WPF hit alone can miss HTCAPTION.
        int NativeHit(FrameworkElement element)
        {
            var p = element.PointToScreen(new Point(element.ActualWidth / 2, element.ActualHeight / 2));
            int xy = ((int)p.X & 65535) | ((int)p.Y << 16);
            return SendMessage(hwnd, 0x84, IntPtr.Zero, new IntPtr(xy)).ToInt32();
        }
        var mounted = Lights(bar);
        void CheckRouting(string phase, WindowState expected)
        {
            Flush();
            Check(window.WindowState == expected && bar.UseSnapLayout, "window state or snap setting");
            Check(Lights(bar) == mounted && Ready(), "lost title or exposed stock controls during " + phase);
            var keys = ((StackPanel)Lights(bar).Child).Children.OfType<Button>().ToArray();
            var hits = keys.Select(NativeHit).ToArray();
            var header = actions.Where(a => a.IsVisible).Select(NativeHit).ToArray();
            Console.WriteLine($"{phase} native={string.Join(",", hits)} header={string.Join(",", header)}");
            Check(hits.Length == 3 && hits.All(h => h == 1)
                  && header.Length > 0 && header.All(h => h == 1), "non-client routing intercepted a button");
            if (phase == "normal" || phase == "maximized")
                ((IInvokeProvider)new ButtonAutomationPeer(keys[2])).Invoke();
        }
        if (!maximized) CheckRouting("normal", WindowState.Normal);
        CheckRouting("maximized", WindowState.Maximized);
        CheckRouting("restored", WindowState.Normal);
        Navigate(first);
        window.DataContext = second;
        window.FlowDirection = FlowDirection.RightToLeft;
        Navigate(second);
        CheckRouting("mirror", WindowState.Normal);
        Check(Ready() && first.Calls.Count == 3, "mirror and command replacement");
        window.FlowDirection = FlowDirection.LeftToRight;
        window.DataContext = first;
        var template = bar.Template;
        bar.Template = null;
        Flush();
        bar.Template = template;
        Navigate(first);
        Check(Ready(), "resource template rebuilt");
        Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), parent,
            IntPtr.Zero).ToInt32() == 0x4D414357, "detach");
        Navigate(first);
        Check(Lights(bar) == null && Originals(bar).Take(3).All(b => b.IsVisible && b.IsEnabled && b.IsHitTestVisible), "stock title");
        int stockHit = NativeHit(Originals(bar)[2]);
        Console.WriteLine($"stock after template rebuild and detach={stockHit}");
        if (OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000))
            Check(stockHit == 9, "stock snap hit was not restored");
        if (maximized)
        {
            window.WindowState = WindowState.Maximized;
            Flush();
            int restoredHit = NativeHit(Originals(bar)[3]);
            Console.WriteLine($"stock restore after detach={restoredHit}");
            Check(Originals(bar)[3].IsVisible && restoredHit == initialRestore, "stock restore changed");
        }
        window.Close();
        owner.Close();
        Console.WriteLine("PASS resource first render, native routing, zoom, mirror, rebind, rebuilt template and detach");
        return 0;
    }
}
