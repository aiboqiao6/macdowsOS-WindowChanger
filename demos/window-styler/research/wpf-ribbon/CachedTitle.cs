// Test only. The parent keeps the actual system providers obtained before
// takeover. It can address only the window published by its own child.
using System;
using System.Diagnostics;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Ribbon;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

static class CachedTitle
{
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr hwnd);
    [DllImport("user32.dll")] static extern uint InSendMessageEx(IntPtr reserved);
    [DllImport("user32.dll")] static extern void NotifyWinEvent(uint kind, IntPtr hwnd, int id, int child);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible title);

    static void Require(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
    }

    static void Fixture()
    {
        var app = new Application();
        var owner = new Window();
        var handle = new WindowInteropHelper(owner).EnsureHandle();
        var ribbon = new Ribbon { Title = "Test", QuickAccessToolBar = new RibbonQuickAccessToolBar(),
            ApplicationMenu = new RibbonApplicationMenu() };
        ribbon.QuickAccessToolBar.Items.Add(new RibbonButton { Label = "Keep" });
        ribbon.Items.Add(new RibbonTab { Header = "Tools" });
        var grid = new Grid();
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.RowDefinitions.Add(new RowDefinition());
        grid.Children.Add(ribbon);
        var window = new RibbonWindow { Width=920, Height=510, Title="Test caption", Owner=owner, Content=grid };
        window.Show();
        var hwnd = new WindowInteropHelper(window).Handle;
        var request = hwnd.ToInt64() + "|" + handle.ToInt64() + "|258";
        int commands = 0;
        string message = "-";
        bool notified = false;
        HwndSource.FromHwnd(hwnd).AddHook(delegate(IntPtr h, int m, IntPtr w, IntPtr l, ref bool handled) {
            if (m == 0x112 && (w.ToInt64() & 0xfff0) == 0xf030)
            {
                ++commands;
                message = String.Format("{0:X}/{1:X}/{2:X}/{3:X}", m, w.ToInt64(), l.ToInt64(), InSendMessageEx(IntPtr.Zero));
            }
            return IntPtr.Zero;
        });
        var input = new Thread(delegate() {
            string line;
            while ((line = Console.ReadLine()) != null && line != "exit")
            {
                string cmd = line;
                window.Dispatcher.Invoke(new Action(delegate {
                    if (cmd == "attach") Require(Entry.Attach(request) == 0, "attach");
                    if (cmd == "detach")
                        Require(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                            handle, IntPtr.Zero).ToInt32() == 0x4D414357, "detach");
                    if (cmd == "reset") window.WindowState = WindowState.Normal;
                    // A separate experiment on this fixture's title object only.
                    if (cmd == "notify")
                    {
                        NotifyWinEvent(0x8003, hwnd, -2, 0); // hide
                        NotifyWinEvent(0x8001, hwnd, -2, 0); // destroy
                        notified = true;
                    }
                    if (cmd == "detach" && notified)
                    {
                        NotifyWinEvent(0x8000, hwnd, -2, 0); // create
                        NotifyWinEvent(0x8002, hwnd, -2, 0); // show
                        notified = false;
                    }
                }));
                window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(delegate {
                    var title = ribbon.Template.FindName("PART_TitlePanel", ribbon) as FrameworkElement;
                    var dock = VisualTreeHelper.GetParent(title) as DockPanel;
                    var mounted = dock != null && dock.Children.OfType<Border>().Any(b =>
                        b.Name == "MacdowsTitleLights" && b.IsVisible && b.ActualWidth > 0);
                    Console.WriteLine("{0} {1} {2} {3} {4}", cmd, mounted ? 1 : 0, IsZoomed(hwnd) ? 1 : 0, commands, message);
                    message = "-";
                    commands = 0;
                }));
            }
            window.Dispatcher.BeginInvoke(new Action(delegate { app.Shutdown(); }));
        });
        input.IsBackground = true;
        window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, new Action(delegate {
            Console.WriteLine(hwnd.ToInt64());
            input.Start();
        }));
        app.Run();
    }

    static Accessibility.IAccessible Title(IntPtr hwnd)
    {
        var iid = typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        Require(AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title) == 0 && title != null,
                "native provider");
        return title;
    }
    static AutomationElementCollection TitleBars(IntPtr hwnd)
    {
        return AutomationElement.FromHandle(hwnd).FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
    }
    static InvokePattern Maximize(IntPtr hwnd)
    {
        var bars = TitleBars(hwnd);
        Require(bars.Count == 1, "title bar");
        var buttons = bars[0].FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button));
        var peers = buttons.Cast<AutomationElement>().Where(b =>
            b.Current.Name == "Maximize" || b.Current.Name == "最大化" || b.Current.AutomationId == "Maximize").ToList();
        Console.WriteLine("native buttons={0} identifiedMaximize={1}", buttons.Count, peers.Count);
        Require(buttons.Count == 3 && peers.Count == 1 && peers[0].Current.IsEnabled, "maximize identity");
        return (InvokePattern)peers[0].GetCurrentPattern(InvokePattern.Pattern);
    }
    static string[] State(Process target, string verb, bool mounted)
    {
        target.StandardInput.WriteLine(verb);
        var line = target.StandardOutput.ReadLine();
        Require(line != null, "lost fixture");
        var parts = line.Split(' ');
        Require(parts.Length == 5 && parts[0] == verb && parts[1] == (mounted ? "1" : "0"), "state " + line);
        return parts;
    }
    static bool TryAction(Process target, IntPtr hwnd, string label, Action action, bool attached, bool lamp = false)
    {
        int pid;
        Require(GetWindowThreadProcessId(hwnd, out pid) != 0 && pid == target.Id && !target.HasExited, "fixture pid");
        Require(State(target, "reset", attached)[2] == "0", "precondition");
        string result = "returned";
        try { action(); }
        catch (COMException e) { result = e.ErrorCode.ToString("X"); }
        catch (ElementNotAvailableException) { result = "unavailable"; }
        catch (ElementNotEnabledException) { result = "disabled"; }
        catch (InvalidOperationException) { result = "invalid"; }
        // One bounded settling interval for the external asynchronous provider.
        Thread.Sleep(320);
        var state = State(target, "sample", attached);
        Console.WriteLine("{0} result={1} mounted={2} zoomed={3} maxCommands={4} msg/wp/lp/send={5}",
            label, result, state[1], state[2], state[3], state[4]);
        if (lamp) return state[2] == "1";
        return attached ? state[2] == "0" && state[3] == "0" : state[2] == "1";
    }
    static int Observe()
    {
        var options = new ProcessStartInfo(typeof(CachedTitle).Assembly.Location, "--fixture") {
            UseShellExecute=false, RedirectStandardInput=true, RedirectStandardOutput=true, CreateNoWindow=true
        };
        using (var child = Process.Start(options))
        {
            try
            {
                var hwnd = new IntPtr(long.Parse(child.StandardOutput.ReadLine()));
                int pid;
                Require(GetWindowThreadProcessId(hwnd, out pid) != 0 && pid == child.Id, "not a fixture");
                var msaa = Title(hwnd);
                Require(msaa.accChildCount == 5 && !String.IsNullOrEmpty(msaa.get_accDefaultAction(3)), "MSAA source");
                var uia = Maximize(hwnd);
                bool baseline = TryAction(child, hwnd, "MSAA before", () => msaa.accDoDefaultAction(3), false);
                baseline &= TryAction(child, hwnd, "UIA before", uia.Invoke, false);
                State(child, "reset", false);
                State(child, "attach", true);
                var current = Title(hwnd);
                int bars = TitleBars(hwnd).Count;
                Console.WriteLine("fresh MSAA children={0} UIA titleBars={1}", current.accChildCount, bars);
                Require(current.accChildCount == 0 && bars == 0, "fresh providers");
                bool held = TryAction(child, hwnd, "MSAA cached", () => msaa.accDoDefaultAction(3), true);
                held &= TryAction(child, hwnd, "UIA cached", uia.Invoke, true);
                State(child, "reset", true);
                var green = AutomationElement.FromHandle(hwnd).FindFirst(TreeScope.Descendants,
                    new AndCondition(new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button),
                        new PropertyCondition(AutomationElement.NameProperty, "Maximize or restore window")));
                Require(green != null && green.Current.FrameworkId == "WPF", "registered green lamp");
                var lamp = (InvokePattern)green.GetCurrentPattern(InvokePattern.Pattern);
                bool normal = TryAction(child, hwnd, "UIA green", lamp.Invoke, true, true);
                State(child, "reset", true);
                State(child, "notify", true);
                Thread.Sleep(210);
                bool retiredWithEvent = TryAction(child, hwnd, "UIA cached after title events", uia.Invoke, true);
                State(child, "reset", true);
                State(child, "detach", false);
                bool returned = TryAction(child, hwnd, "MSAA restored", () => Title(hwnd).accDoDefaultAction(3), false);
                State(child, "reset", false);
                returned &= TryAction(child, hwnd, "UIA restored", Maximize(hwnd).Invoke, false);
                Console.WriteLine("green={0} retiredWithEvent={1}", normal, retiredWithEvent);
                Console.WriteLine("baseline={0} retired={1} restored={2}", baseline, held, returned);
                return baseline && held && normal && returned ? 0 : 1;
            }
            finally
            {
                if (!child.HasExited) child.StandardInput.Close();
                Require(child.WaitForExit(3000) && child.ExitCode == 0, "child exit");
            }
        }
    }
    [STAThread] static int Main(string[] args)
    {
        try
        {
            if (args.Length == 1 && args[0] == "--fixture") { Fixture(); return 0; }
            return Observe();
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 2; }
    }
}
