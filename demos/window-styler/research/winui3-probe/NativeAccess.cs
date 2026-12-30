using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;

// Compare the desktop .NET UIA proxy with MSAA on our own isolated WinUI
// fixture. Only exercise the old maximize command, never a close action.
static class NativeAccess
{
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint id);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(
        IntPtr h, int index, StringBuilder text, int size, out int length);
    [DllImport("user32")] static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after,
        [MarshalAs(UnmanagedType.LPWStr)] string cls, IntPtr title);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int id);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32")] static extern bool IsZoomed(IntPtr hwnd);
    [DllImport("user32")] static extern bool ShowWindowAsync(IntPtr hwnd, int cmd);
    [DllImport("user32")] static extern IntPtr SendMessageTimeoutW(IntPtr hwnd, uint message, IntPtr arg,
        IntPtr data, uint flags, uint timeout, out IntPtr result);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);
    [StructLayout(LayoutKind.Sequential)]
    struct Info
    {
        public int size, left, top, right, bottom;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] states;
    }
    [DllImport("user32")] static extern bool GetTitleBarInfo(IntPtr hwnd, ref Info info);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32")] static extern IntPtr GetSystemMenu(IntPtr hwnd, bool reset);
    [StructLayout(LayoutKind.Sequential)]
    struct GuiInfo
    {
        public int size, flags;
        public IntPtr active, focus, capture, menuOwner, moveSize, caret;
        public int left, top, right, bottom;
    }
    [DllImport("user32")] static extern bool GetGUIThreadInfo(uint thread, ref GuiInfo state);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr hwnd, uint m, IntPtr w, IntPtr l);
    static bool Menu(IntPtr hwnd)
    {
        var state = new GuiInfo { size = Marshal.SizeOf(typeof(GuiInfo)) };
        int id;
        var thread = GetWindowThreadProcessId(hwnd, out id);
        PostMessageW(hwnd, 0x112, (IntPtr)0xf100, (IntPtr)32);
        Thread.Sleep(260);
        bool opened = GetGUIThreadInfo(thread, ref state) && state.menuOwner == hwnd && (state.flags & 8) != 0;
        Console.WriteLine("System menu open={0} flags={1:X}", opened, state.flags);
        PostMessageW(hwnd, 0x1f, IntPtr.Zero, IntPtr.Zero);
        Thread.Sleep(220);
        return opened;
    }
    static void Green(IntPtr hwnd)
    {
        var root = AutomationElement.FromHandle(hwnd);
        var green = root.FindFirst(TreeScope.Descendants, new PropertyCondition(AutomationElement.NameProperty, "Maximize or restore window"));
        if (green == null) throw new Exception("Cannot find green button");
        ((InvokePattern)green.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        Thread.Sleep(500);
        Console.WriteLine("After green zoomed={0} layout={1}", IsZoomed(hwnd), Send(hwnd, 0x8028, 13));
        Frame(hwnd);
    }
    static void Frame(IntPtr hwnd)
    {
        var info = new Info { size = Marshal.SizeOf(typeof(Info)), states = new int[6] };
        if (!GetTitleBarInfo(hwnd, ref info)) throw new Exception("Cannot inspect title");
        Console.WriteLine("Style={0:X} menu={1} title states={2}", GetWindowLongW(hwnd, -16),
            GetSystemMenu(hwnd, false) != IntPtr.Zero, string.Join(",", info.states.Select(i => i.ToString("X"))));
    }
    static bool Owns(IntPtr hwnd, Process app)
    {
        int id;
        return !app.HasExited && GetWindowThreadProcessId(hwnd, out id) != 0 && id == app.Id && IsWindowVisible(hwnd);
    }
    static long Send(IntPtr hwnd, uint message, int arg)
    {
        IntPtr result;
        if (SendMessageTimeoutW(hwnd, message, (IntPtr)arg, IntPtr.Zero, 2, 1500, out result) == IntPtr.Zero)
            throw new Exception("No reply from fixture");
        return result.ToInt64();
    }
    static int Main(string[] args)
    {
        var desktop = new StringBuilder(256);
        int length;
        bool noTitle = args.Length == 2 && args[1] == "--presenter";
        if ((!noTitle && args.Length != 1) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),
            2, desktop, 510, out length) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) return 2;
        var file = File.ReadAllLines(Path.Combine(args[0], "adapters.ini"))
            .Single(line => line.StartsWith("File=MacdowsWinUI3Inline-")).Substring(5);
        var start = new ProcessStartInfo(Path.Combine(args[0], "WinUI3InlineTarget.exe"),
            "--standard-title --host-standard --unmarked --runtime18" + (noTitle ? " --custom-controls" : "")) { UseShellExecute = false };
        start.EnvironmentVariables["MACDOWS_WINUI3_FIXTURE_DLL"] = Path.Combine(args[0], file);
        using (var app = Process.Start(start)) {
            IntPtr hwnd = IntPtr.Zero;
            try {
                var time = Stopwatch.StartNew();
                while (!app.HasExited && time.ElapsedMilliseconds < 5000) {
                    while ((hwnd = FindWindowExW(IntPtr.Zero, hwnd, "WinUIDesktopWin32WindowClass", IntPtr.Zero)) != IntPtr.Zero)
                        if (Owns(hwnd, app)) break;
                    if (hwnd != IntPtr.Zero) break;
                    Thread.Sleep(70);
                }
                if (!Owns(hwnd, app)) throw new Exception("Fixture missing");
                Frame(hwnd);
                if (noTitle) {
                    var client = AutomationElement.FromHandle(hwnd);
                    var titleBar = client.FindFirst(TreeScope.Children, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
                    Console.WriteLine("Presenter proxy title={0}", titleBar != null);
                    return 0;
                }
                if (Send(hwnd, 0x8028, 17) != 0) throw new Exception("Fixture attach failed");
                Thread.Sleep(550);
                if (!Owns(hwnd, app) || Send(hwnd, 0x8028, 13) != 7 || IsZoomed(hwnd)) throw new Exception("Layout not ready");
                Frame(hwnd);
                if (!Menu(hwnd)) throw new Exception("System menu unavailable");
                Green(hwnd);
                if (!IsZoomed(hwnd)) throw new Exception("Maximize failed");
                Green(hwnd);
                if (IsZoomed(hwnd) || Send(hwnd, 0x8028, 13) != 7) throw new Exception("Restore failed");
                Guid iid = typeof(Accessibility.IAccessible).GUID;
                Accessibility.IAccessible title;
                if (AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title) != 0 || title == null)
                    throw new Exception("No MSAA provider");
                Console.WriteLine("MSAA children={0} state={1:X}", title.accChildCount, title.get_accState(0));
                if (title.accChildCount != 0) return 1;
                var root = AutomationElement.FromHandle(hwnd);
                var bar = root.FindFirst(TreeScope.Children, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
                if (bar == null) { Console.WriteLine("No proxy title"); return 0; }
                var buttons = bar.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button))
                    .Cast<AutomationElement>().ToArray();
                foreach (var button in buttons)
                    Console.WriteLine("UIA {0} {1} enabled={2} offscreen={3}", button.Current.FrameworkId, button.Current.AutomationId,
                        button.Current.IsEnabled, button.Current.IsOffscreen);
                var max = buttons.SingleOrDefault(b => b.Current.FrameworkId == "Win32" && b.Current.AutomationId == "Maximize");
                object pattern;
                bool actionable = buttons.Any(b => b.Current.IsEnabled &&
                    b.GetSupportedPatterns().Contains(InvokePattern.Pattern));
                if (max == null || !max.Current.IsEnabled || !max.TryGetCurrentPattern(InvokePattern.Pattern, out pattern))
                    return actionable ? 1 : 0;
                if (!Owns(hwnd, app) || max.Current.ProcessId != app.Id || IsZoomed(hwnd)) return 1;
                try { ((InvokePattern)pattern).Invoke(); }
                catch (ElementNotEnabledException) { Console.WriteLine("Provider rejected action"); }
                Thread.Sleep(600);
                bool changed = IsZoomed(hwnd);
                Console.WriteLine("Legacy maximize changed={0}", changed);
                if (changed && Owns(hwnd, app)) { ShowWindowAsync(hwnd, 9); Thread.Sleep(420); }
                return actionable || changed || !Owns(hwnd, app) ? 1 : 0;
            }
            catch (Exception e) { Console.WriteLine(e); return 1; }
            finally {
                if (Owns(hwnd, app)) Send(hwnd, 0x10, 0);
                Console.WriteLine("Fixture exited={0}", app.WaitForExit(1800));
            }
        }
    }
}
