// Run as the target's parent on InstalledWindowProbe's private desktop.
// The installed case only reads the first SHOW notification. The staged
// fixture also probes one cached maximize command on its own HWND.
using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Automation;
using System.Windows.Threading;

static class FirstTitle
{
    delegate void EventProc(IntPtr hook, uint kind, IntPtr hwnd, int obj, int part, uint thread, uint time);
    [DllImport("user32.dll")] static extern IntPtr SetWinEventHook(uint start, uint end, IntPtr module,
        EventProc handler, uint pid, uint thread, uint flags);
    [DllImport("user32.dll")] static extern bool UnhookWinEvent(IntPtr hook);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder name, int length);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr hwnd, int cmd);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint obj, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible title);
    [StructLayout(LayoutKind.Sequential)]
    struct TitleInfo
    {
        public int size, left, top, right, bottom;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] states;
    }
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr hwnd, ref TitleInfo info);

    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool QueryFullProcessImageName(IntPtr process, int flags, StringBuilder value, ref int length);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(
        IntPtr handle, int index, StringBuilder value, int length, out int needed);

    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr hwnd);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr hwnd, int command);
    static InvokePattern previousMaximize;
    static IntPtr hiddenWindow;
    static bool cachedSafe;
    static int pid;
    static string wrapper;
    static bool observed, passed;
    static readonly string output = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "show.log");
    static void Log(string line) { File.AppendAllText(output, line + Environment.NewLine); }
    static void Inspect(IntPtr hook, uint kind, IntPtr hwnd, int obj, int part, uint thread, uint time)
    {
        int candidate;
        if (observed || obj != 0 || part != 0 || !IsWindowVisible(hwnd) ||
            GetWindowThreadProcessId(hwnd, out candidate) == 0 || candidate != pid ||
            GetWindow(hwnd, 4) != IntPtr.Zero) return;
        var cls = new StringBuilder(180);
        if (GetClassName(hwnd, cls, cls.Capacity) == 0 ||
            !cls.ToString().StartsWith(wrapper, StringComparison.OrdinalIgnoreCase)) return;
        observed = true;
        try
        {
            string prefix = "Macdows.WindowStyler.";
            var owner = GetProp(hwnd, prefix + "Owner.v1");
            var synchronous = owner != IntPtr.Zero && owner == GetProp(hwnd, prefix + "Startup.Synchronous.v1");
            var adapter = GetProp(hwnd, prefix + "Adapter.v1").ToInt64();
            var first = GetProp(hwnd, prefix + "Sample.FirstVisiblePaint").ToInt64();
            var info = new TitleInfo { size=Marshal.SizeOf(typeof(TitleInfo)), states=new int[6] };
            if (!GetTitleBarInfo(hwnd, ref info)) throw new Exception("GetTitleBarInfo");
            Log(String.Format("show pid={0} hwnd={1} synchronous={2} adapter={3} paintAtNotification={4} state={5:X}",
                candidate, hwnd.ToInt64(), synchronous, adapter, first, info.states[0]));
            var id = typeof(Accessibility.IAccessible).GUID;
            Accessibility.IAccessible msaa;
            if (AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref id, out msaa) != 0 || msaa == null)
                throw new Exception("MSAA provider missing");
            var count = msaa.accChildCount;
            var root = AutomationElement.FromHandle(hwnd);
            var bars = root.FindAll(TreeScope.Children,
                new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
            var names = new[]{"Close window", "Minimize window", "Maximize or restore window"};
            var buttons = root.FindAll(TreeScope.Descendants, new AndCondition(
                new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button),
                new OrCondition(new PropertyCondition(AutomationElement.NameProperty, names[0]),
                    new PropertyCondition(AutomationElement.NameProperty, names[1]),
                    new PropertyCondition(AutomationElement.NameProperty, names[2]))));
            int[] found = new int[3];
            foreach (AutomationElement button in buttons)
            {
                object invoke;
                int i = Array.IndexOf(names, button.Current.Name);
                if (i < 0 || button.Current.ProcessId != pid || button.Current.FrameworkId != "WPF" ||
                    !button.Current.IsEnabled || button.Current.IsOffscreen ||
                    !button.TryGetCurrentPattern(InvokePattern.Pattern, out invoke))
                    throw new Exception("No usable WPF action " + i + " framework=" + button.Current.FrameworkId);
                ++found[i];
            }
            passed = synchronous && adapter == 258 && (info.states[0] & 0x8000) != 0 && count == 0 &&
                     bars.Count == 0 && root.Current.ProcessId == pid && found[0] == 1 && found[1] == 1 &&
                     found[2] == 1 && GetProp(hwnd, prefix + "Owner.v1") == owner;
            Log(String.Format("MSAA children={0} UIA titleBars={1} red={2} yellow={3} green={4} pass={5}",
                count, bars.Count, found[0], found[1], found[2], passed));
            if (passed && previousMaximize != null)
                ProbeCachedMaximize(hwnd, owner);
        }
        catch (Exception e) { Log(e.ToString()); }
    }
    static void ProbeCachedMaximize(IntPtr hwnd, IntPtr owner)
    {
        int actual;
        if (hiddenWindow != hwnd || GetWindowThreadProcessId(hwnd, out actual) == 0 ||
            actual != pid || IsZoomed(hwnd) || !IsWindowVisible(hwnd) ||
            GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") != owner) return;
        string reply = "returned";
        try { previousMaximize.Invoke(); }
        catch (ElementNotAvailableException) { reply = "unavailable"; }
        catch (ElementNotEnabledException) { reply = "disabled"; }
        catch (InvalidOperationException) { reply = "invalid"; }
        // The .NET system provider posts asynchronously to the other process.
        System.Threading.Thread.Sleep(360);
        if (GetWindowThreadProcessId(hwnd, out actual) == 0 || actual != pid ||
            GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") != owner) return;
        bool changed = IsZoomed(hwnd);
        if (changed)
        {
            ShowWindowAsync(hwnd, 9);
            System.Threading.Thread.Sleep(360);
        }
        bool normal = !IsZoomed(hwnd) && IsWindowVisible(hwnd) &&
            GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") == owner;
        Log(String.Format("cached hidden maximize result={0} changed={1} normalAfterProbe={2}", reply, changed, normal));
        cachedSafe = !changed && normal;
    }

    // The fixture waits inside SourceInitialized or just after EnsureHandle.
    static bool Hidden(Process child, bool inSource, bool afterHandle, bool beforeContent)
    {
        var hwnd = new IntPtr(long.Parse(child.StandardOutput.ReadLine()));
        var immediate = child.StandardOutput.ReadLine();
        Log((afterHandle ? "AfterHandle entry=" : inSource ? "SourceInitialized entry=" : "EnsureHandle adapter and caption bits=") + immediate);
        int candidate;
        if (GetWindowThreadProcessId(hwnd, out candidate) == 0 || candidate != pid ||
            child.HasExited || IsWindowVisible(hwnd)) throw new Exception("Not our hidden window");
        string prefix = "Macdows.WindowStyler.";
        var root = AutomationElement.FromHandle(hwnd);
        var bars = root.FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
        var id = typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        int hr = AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref id, out title);
        int children = hr == 0 && title != null ? title.accChildCount : -1;
        var owner = GetProp(hwnd, prefix + "Owner.v1");
        var adapter = GetProp(hwnd, prefix + "Adapter.v1").ToInt64();
        int available = 0;
        foreach (AutomationElement bar in bars)
        {
            var controls = bar.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button));
            foreach (AutomationElement button in controls)
            {
                object pattern;
                if (!button.Current.IsEnabled || !button.TryGetCurrentPattern(InvokePattern.Pattern, out pattern))
                    continue;
                ++available;
                if (button.Current.AutomationId == "Maximize" || button.Current.Name == "Maximize" ||
                    button.Current.Name == "最大化")
                {
                    if (previousMaximize != null) throw new Exception("Ambiguous maximize command");
                    previousMaximize = (InvokePattern)pattern;
                }
            }
        }
        if (root.Current.ProcessId != pid || IsWindowVisible(hwnd)) throw new Exception("Lost hidden window");
        Log(String.Format("hidden pid={0} hwnd={1} owned={2} adapter={3} MSAA hr={4:X} children={5} UIA titleBars={6} enabledInvoke={7}",
            pid, hwnd.ToInt64(), owner != IntPtr.Zero, adapter, hr, children, bars.Count, available));
        hiddenWindow = hwnd;
        if (bars.Count == 1 && available == 3 && previousMaximize != null) return true;
        previousMaximize = null;
        // The still-hidden RibbonWindow has no row to attach to yet.
        // The untouched frame is sampled before the first external query.
        // The query may retire the caption, but must not claim the window.
        bool expected = beforeContent ? immediate == "0 C00000" && owner == IntPtr.Zero && adapter == 0 :
            (inSource || immediate == "258 800000") && owner != IntPtr.Zero && adapter == 258;
        cachedSafe = expected && children == 0 && bars.Count == 0;
        return cachedSafe;
    }

    [STAThread] static int Main(string[] args)
    {
        bool installed = args.Length == 2 && args[1] == "--installed";
        bool beforeRibbon = args.Length == 2 && args[1] == "--before-ribbon";
        bool beforeContent = beforeRibbon || args.Length == 2 && args[1] == "--before-content";
        bool dockTop = args.Length == 2 && args[1] == "--dock-top";
        bool afterIdle = dockTop || beforeContent || args.Length == 2 && args[1] == "--after-idle";
        bool afterHandle = afterIdle || args.Length == 2 && args[1] == "--after-handle";
        bool lateContent = afterHandle || (args.Length == 2 && args[1] == "--late-content");
        bool inSource = lateContent || (args.Length == 2 && args[1] == "--in-source");
        bool hidden = inSource || (args.Length == 2 && args[1] == "--before-show");
        if ((!installed && ((!hidden && args.Length != 1) || Path.GetFileName(args[0]) != "WpfTitleGridTests.exe")) ||
            File.Exists(output)) return 2;
        if (installed)
        {
            int length;
            var desktop = new StringBuilder(256);
            if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()), 2, desktop, 510, out length) ||
                !desktop.ToString().StartsWith("WindowChanger-StartupTest-installed-", StringComparison.Ordinal) ||
                !Path.IsPathRooted(args[0]) || !File.Exists(args[0]) ||
                Process.GetProcessesByName(Path.GetFileNameWithoutExtension(args[0])).Length != 0) return 4;
        }
        wrapper = "HwndWrapper[" + Path.GetFileName(args[0]) + ";";
        var dispatcher = Dispatcher.CurrentDispatcher;
        EventProc observer = Inspect;
        var hook = SetWinEventHook(0x8002, 0x8002, IntPtr.Zero, observer, 0, 0, 2);
        if (hook == IntPtr.Zero) return 3;
        try
        {
            string mode = installed ? "" : hidden ? "--ribbon-show --hidden-probe" : "--ribbon-show";
            if (inSource) mode += " --in-source";
            if (lateContent) mode += " --late-content";
            if (afterHandle) mode += " --after-handle";
            if (afterIdle) mode += " --after-idle";
            if (dockTop) mode += " --dock-top";
            if (beforeContent) mode += " --before-content";
            if (beforeRibbon) mode += " --before-ribbon";
            using (var fixture = Process.Start(new ProcessStartInfo(args[0], mode) {
                UseShellExecute=false, CreateNoWindow=true,
                RedirectStandardInput=hidden, RedirectStandardOutput=hidden
            }))
            {
                pid = fixture.Id;
                if (installed)
                {
                    // The executable path is available on the new process
                    // handle before the managed module list has populated.
                    int length = 32768;
                    var image = new StringBuilder(length);
                    if (!QueryFullProcessImageName(fixture.Handle, 0, image, ref length) ||
                        !String.Equals(image.ToString(), args[0], StringComparison.OrdinalIgnoreCase))
                    {
                        Log("Target image mismatch or unavailable");
                        return 5;
                    }
                    Log("verified child pid=" + pid);
                }
                bool inspected = !hidden;
                if (hidden)
                {
                    try {
                        if (afterIdle) Log("Query after dispatcher idle");
                        if (dockTop) Log("Top-docked Ribbon after idle");
                        if (beforeRibbon) Log("Query with body before Ribbon row");
                        else if (beforeContent) Log("Query before Ribbon content");
                        inspected = Hidden(fixture, inSource, afterHandle, beforeContent);
                    }
                    catch (Exception e) { Log(e.ToString()); }
                    finally { fixture.StandardInput.WriteLine("show"); }
                }
                fixture.Exited += delegate { dispatcher.BeginInvokeShutdown(DispatcherPriority.Normal); };
                fixture.EnableRaisingEvents = true;
                Dispatcher.Run();
                if (beforeContent) Log(fixture.StandardOutput.ReadToEnd().Trim());
                Log(String.Format("observed={0} fixtureExit={1}", observed, fixture.ExitCode));
                bool retired = !hidden || (inspected && cachedSafe);
                if (hidden) Log("hiddenReferenceRetired=" + retired);
                return passed && retired && fixture.ExitCode == 0 ? 0 : 1;
            }
        }
        finally { UnhookWinEvent(hook); GC.KeepAlive(observer); }
    }
}
