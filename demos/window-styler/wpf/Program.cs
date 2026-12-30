using System;
using System.Threading;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;

internal static class Program
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool SetPropW(IntPtr window, string name, IntPtr value);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetPropW(IntPtr window, string name);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int cx, int cy, uint flags);

    private static void PresentationFixture(Application application, string[] args)
    {
        int kind = Array.IndexOf(args, "--presentation-fixture"), gate = Array.IndexOf(args, "--fixture-gate");
        if (kind < 0 || kind + 1 >= args.Length || gate < 0 || gate + 1 >= args.Length)
            throw new ArgumentException("Missing fixture kind or gate");
        string mode = args[kind + 1];
        if (mode != "wpf-native" && mode != "wpf-frameless")
            throw new ArgumentException("Unknown presentation fixture");
        string prefix = @"Local\Macdows.WindowStyler.Fixture." + args[gate + 1];
        using var ready = EventWaitHandle.OpenExisting(prefix + ".Ready");
        using var start = EventWaitHandle.OpenExisting(prefix + ".Start");
        ready.Set();
        if (!start.WaitOne(15000)) throw new TimeoutException("Creation gate was not released");
        var window = new Window
        {
            Title = "WPF client first-frame fixture",
            WindowStyle = mode == "wpf-native" ? WindowStyle.SingleBorderWindow : WindowStyle.None,
            ResizeMode = ResizeMode.CanResize,
            Width = 600, Height = 360, Topmost = true,
            Background = new SolidColorBrush(Color.FromRgb(63, 115, 208))
        };
        window.SourceInitialized += (_, _) =>
        {
            var handle = new WindowInteropHelper(window).Handle;
            SetPropW(handle, "Macdows.WindowStyler.Sample", (IntPtr)1);
            SetWindowPos(handle, new IntPtr(-1), 260, 220, 600, 360, 0x0010);
        };
        window.Show();
        application.Run();
    }

    [STAThread]
    private static void Main(string[] args)
    {
        var application = new Application { ShutdownMode = ShutdownMode.OnLastWindowClose };
        if (Array.IndexOf(args, "--presentation-fixture") >= 0)
        {
            PresentationFixture(application, args);
            return;
        }
        for (int i = 0; i < 2; ++i)
        {
            var panel = new StackPanel { Margin = new Thickness(28) };
            panel.Children.Add(new TextBlock { Text = "Actual WPF content", FontSize = 24, Margin = new Thickness(0, 0, 0, 24) });
            panel.Children.Add(new TextBox { Text = "This WPF text box remains in the original client area." });
            var window = new Window
            {
                Title = i == 0 ? "Actual WPF - Native" : "Actual WPF - Frameless",
                WindowStyle = i == 0 ? WindowStyle.SingleBorderWindow : WindowStyle.None,
                ResizeMode = ResizeMode.CanResize,
                Width = 600,
                Height = 360,
                Left = 160 + i * 80,
                Top = 120 + i * 60,
                Background = new SolidColorBrush(Color.FromRgb(247, 244, 238)),
                Content = panel
            };
            window.ContentRendered += (_, _) =>
            {
                IntPtr handle = new WindowInteropHelper(window).Handle;
                long count = GetPropW(handle, "Macdows.WindowStyler.Sample.PaintCount").ToInt64();
                SetPropW(handle, "Macdows.WindowStyler.Sample.PaintCount", (IntPtr)(count + 1));
            };
            window.SourceInitialized += (_, _) =>
            {
                IntPtr handle = new WindowInteropHelper(window).Handle;
                SetPropW(handle, "Macdows.WindowStyler.Sample", (IntPtr)1);
                HwndSource.FromHwnd(handle).AddHook((IntPtr hwnd, int message, IntPtr wParam, IntPtr lParam, ref bool handled) =>
                {
                    if (message == 0x000F)
                    {
                        long count = GetPropW(hwnd, "Macdows.WindowStyler.Sample.PaintCount").ToInt64();
                        SetPropW(hwnd, "Macdows.WindowStyler.Sample.PaintCount", (IntPtr)(count + 1));
                    }
                    return IntPtr.Zero;
                });
            };
            window.Show();
        }
        application.Run();
    }
}
