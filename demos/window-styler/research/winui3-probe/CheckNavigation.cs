using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;
using System.Windows.Threading;

// The probe owns startup, detach and close. Exercise only the new test window.
// Only inspect the new PID it explicitly scoped on the isolated desktop.
static class CheckNavigation
{
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(
        IntPtr h, int index, StringBuilder data, int size, out int required);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w, out int processId);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w, StringBuilder name, int length);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string cls, string name);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr w);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);

    [StructLayout(LayoutKind.Sequential)]
    struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    struct Point { public int X, Y; }
    [DllImport("user32")] static extern bool ClientToScreen(IntPtr w, ref Point point);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr w, out Rect rect);
    [DllImport("user32")] static extern bool SetWindowPos(IntPtr w, IntPtr after, int x, int y, int width, int height, uint flags);
    [StructLayout(LayoutKind.Sequential)]
    struct MonitorInfo { public int Size; public Rect Screen, Work; public uint Flags; }
    [DllImport("user32")] static extern IntPtr MonitorFromWindow(IntPtr w, int flags);
    [DllImport("user32")] static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorInfo info);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr w, int key, out Rect rect, int bytes);
    static void CheckWorkArea(IntPtr w)
    {
        var info = new MonitorInfo { Size = Marshal.SizeOf(typeof(MonitorInfo)) };
        Rect visible;
        if (!GetMonitorInfoW(MonitorFromWindow(w, 0), ref info) ||
            DwmGetWindowAttribute(w, 9, out visible, Marshal.SizeOf(typeof(Rect))) != 0)
            throw new Exception("No visible frame or monitor");
        var work = info.Work;
        Console.WriteLine("state visible={0},{1},{2},{3} work={4},{5},{6},{7}",
            visible.Left, visible.Top, visible.Right, visible.Bottom, work.Left, work.Top, work.Right, work.Bottom);
        if (!visible.Equals(work)) throw new Exception("Maximized visible frame differs from monitor work area");
        Console.WriteLine("PASS maximized work area");
    }
    [DllImport("user32")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32")] static extern bool ShowWindowAsync(IntPtr w, int command);
    delegate void WinEvent(IntPtr hook, uint kind, IntPtr hwnd, int obj, int child, uint thread, uint time);
    [DllImport("user32")] static extern IntPtr SetWinEventHook(uint first, uint last, IntPtr module,
        WinEvent handler, int pid, uint thread, uint flags);
    [DllImport("user32")] static extern bool UnhookWinEvent(IntPtr hook);
    [DllImport("user32")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32")] static extern IntPtr SendMessageTimeoutW(IntPtr w, uint message, IntPtr arg, IntPtr data,
        uint flags, uint timeout, out IntPtr result);

    static int Hit(IntPtr w, int x, int y)
    {
        IntPtr result;
        if (SendMessageTimeoutW(w, 0x84, IntPtr.Zero, (IntPtr)((x & 65535) | (y << 16)), 2, 700, out result) == IntPtr.Zero)
            throw new Exception("No hit-test reply");
        return result.ToInt32();
    }

    static AutomationElement[] VisibleButtons(AutomationElement root, int pid)
    {
        var filter = new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button);
        return root.FindAll(TreeScope.Descendants, filter).Cast<AutomationElement>()
            .Where(b => b.Current.ProcessId == pid && !b.Current.IsOffscreen).ToArray();
    }

    static int VisibleItems(AutomationElement root)
    {
        return root.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty,
            ControlType.ListItem)).Cast<AutomationElement>().Count(e => !e.Current.IsOffscreen);
    }

    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr window, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);

    static void CheckNativeAccess(IntPtr window, AutomationElement root)
    {
        Guid iid = typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        int hr = AccessibleObjectFromWindow(window, unchecked((uint)-2), ref iid, out title);
        if (hr != 0 || title == null) throw new Exception("Native accessibility query failed " + hr);
        int state = Convert.ToInt32(title.get_accState(0));
        int count = title.accChildCount;
        var bars = root.FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.TitleBar));
        Console.WriteLine("native group accessibility children={0} state={1:X} UIA title bars={2}", count, state, bars.Count);
        if (count != 0 || (state & 0x8001) != 0x8001)
            throw new Exception("Old caption still exposed over MSAA");
        foreach (AutomationElement bar in bars) {
            var buttons = bar.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button));
            Console.WriteLine("native group UIA framework={0} class={1} id={2} enabled={3} offscreen={4} buttons={5}",
                bar.Current.FrameworkId, bar.Current.ClassName, bar.Current.AutomationId,
                bar.Current.IsEnabled, bar.Current.IsOffscreen, buttons.Count);
            bool active = false;
            foreach (AutomationElement button in buttons) {
                object invoke;
                bool callable = button.TryGetCurrentPattern(InvokePattern.Pattern, out invoke);
                Console.WriteLine("native group UIA button framework={0} class={1} id={2} enabled={3} offscreen={4} invoke={5}",
                    button.Current.FrameworkId, button.Current.ClassName, button.Current.AutomationId,
                    button.Current.IsEnabled, button.Current.IsOffscreen, callable);
                if (button.Current.IsEnabled && callable) active = true;
            }
            if (active) throw new Exception("Actionable title bar buttons require identification");
        }
    }

    static void CheckRow(IntPtr w, AutomationElement root, int id, bool compact, bool toggle = true, int disabledRole = -1)
    {
        var wait = Stopwatch.StartNew();
        AutomationElement[] buttons;
        do {
            buttons = VisibleButtons(root, id);
            if (buttons.Any(b => b.Current.Name == "Close window") &&
                buttons.Any(b => b.Current.AutomationId == "PaneToggleBtn") == compact) break;
            Thread.Sleep(85);
        } while (wait.ElapsedMilliseconds < 1600);
        string[] names = {"Close window", "Minimize window", "Maximize or restore window"};
        var actions = names.Select(name => buttons.Single(b => b.Current.Name == name)).ToArray();
        var pane = buttons.SingleOrDefault(b => b.Current.AutomationId == "PaneToggleBtn");
        var frame = root.Current.BoundingRectangle;
        var first = actions[0].Current.BoundingRectangle;
        Console.WriteLine("compact={0} frame={1} first={2} pane={3}", compact, frame, first, pane != null);
        var group = FindWindowExW(w, IntPtr.Zero, "ReunionWindowingCaptionControls", null);
        Rect rect;
        if (group != IntPtr.Zero) {
            if (!GetWindowRect(group, out rect)) throw new Exception("Cannot read native caption extent");
            Console.WriteLine("native group visible={0} enabled={1} size={2}x{3}", IsWindowVisible(group),
                IsWindowEnabled(group), rect.Right-rect.Left, rect.Bottom-rect.Top);
            if (IsWindowVisible(group) || IsWindowEnabled(group) || rect.Right > rect.Left || rect.Bottom > rect.Top)
                throw new Exception("Native caption still visible, enabled or occupying space");
        }
        CheckNativeAccess(w, root);
        // Exclude the system's invisible resize frame from the observation.
        var origin = new Point();
        if (!ClientToScreen(w, ref origin)) throw new Exception("Cannot inspect client edge");
        Console.WriteLine("action edgeOffset={0}", first.Left - origin.X);
        if (first.IsEmpty || Math.Abs(first.Left - origin.X) >= 1)
            throw new Exception("Leading caption action displaced from the client edge");
        double edge = first.Left;
        int y = (int)(first.Top + first.Height / 2);
        foreach (var b in pane == null ? actions : actions.Concat(new[]{pane})) {
            var r = b.Current.BoundingRectangle;
            object invoke;
            var hit = Hit(w, (int)(r.Left + r.Width/2), y);
            Console.WriteLine("action id={0} bounds={1} enabled={2} hit={3}", b.Current.AutomationId, r, b.Current.IsEnabled, hit);
            bool enabled = disabledRole < 0 || b.Current.Name != names[disabledRole];
            if (hit != 1 || r.IsEmpty || r.Left < edge - 1 || b.Current.IsEnabled != enabled ||
                !b.TryGetCurrentPattern(InvokePattern.Pattern, out invoke))
                throw new Exception("Action unavailable or out of order");
            edge = r.Right;
        }
        var old = Hit(w, (int)(frame.Right-first.Width), y);
        Console.WriteLine("original close hit={0}", old);
        if (old == 20 || old == 8 || old == 9) throw new Exception("Native caption target still active");
        if ((pane != null) != compact) throw new Exception("Unexpected pane toggle visibility");
        if (!compact || !toggle) return;
        var pattern = (InvokePattern)pane.GetCurrentPattern(InvokePattern.Pattern);
        var before = VisibleItems(root);
        int expanded;
        pattern.Invoke();
        try {
            Thread.Sleep(420);
            expanded = VisibleItems(root);
        } finally { pattern.Invoke(); }
        Thread.Sleep(420);
        var restored = VisibleItems(root);
        Console.WriteLine("pane items={0}/{1}/{2}", before, expanded, restored);
        if (expanded == before || restored != before) throw new Exception("Pane state change unconfirmed");
    }

    [DllImport("user32")] static extern int GetWindowLongW(IntPtr window, int index);
    [DllImport("user32", SetLastError=true)] static extern int SetWindowLongW(IntPtr window, int index, int style);

    // Simulate a host reapplying its complete caption style, changing one
    // capability at a time. No settings, theme selection or window position
    // are written. The runner owns this new PID on its non-input desktop.
    static void CheckStyles(IntPtr w, AutomationElement root, int id, bool narrow, Rect original)
    {
        const int styleIndex = -16, minimize = 0x20000, maximize = 0x10000;
        const int caption = 0xc00000, border = 0x800000, mask = caption | minimize | maximize;
        var saved = GetWindowLongW(w, styleIndex);
        if ((saved & mask) != (border | minimize | maximize) || !IsWindowEnabled(w))
            throw new Exception("Expected a guarded frame with both size actions");
        var names = new[]{"Close window", "Minimize window", "Maximize or restore window"};
        var buttons = VisibleButtons(root, id);
        var keys = names.Select(n => buttons.Single(b => b.Current.Name == n)).ToArray();
        var invoke = keys.Select(b => (InvokePattern)b.GetCurrentPattern(InvokePattern.Pattern)).ToArray();
        Action<int> refresh = bits => {
            int pid;
            if (GetWindowThreadProcessId(w, out pid) == 0 || pid != id)
                throw new Exception("No longer the test window");
            int prior = GetWindowLongW(w, styleIndex);
            int request = (prior & ~mask) | bits;
            if (SetWindowLongW(w, styleIndex, request) == 0)
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            int actual = GetWindowLongW(w, styleIndex);
            Console.WriteLine("style requested={0:X} effective={1:X}", request, actual);
            if (actual != ((request & ~caption) | border)) throw new Exception("Caption returned or size rights changed");
        };
        try {
            foreach (int off in new[]{2,1}) {
                refresh(caption | (off == 2 ? minimize : maximize));
                if (off == 1) {
                    IntPtr result;
                    if (SendMessageTimeoutW(w, 0x031A, IntPtr.Zero, IntPtr.Zero, 2, 1200, out result) == IntPtr.Zero)
                        throw new Exception("WM_THEMECHANGED did not complete");
                    Console.WriteLine("style theme refresh delivered");
                }
                Thread.Sleep(360);
                CheckRow(w, root, id, narrow, off == 1, off);
                for (int i = 0; i < keys.Length; ++i) {
                    if (keys[i].Current.IsEnabled != (off != i) || keys[i].Current.IsOffscreen)
                        throw new Exception("Saved key did not track its own role");
                }
                try { invoke[off].Invoke(); Console.WriteLine("style cached invoke returned role={0}", off); }
                catch (ElementNotEnabledException) { Console.WriteLine("style cached invoke rejected role={0}", off); }
                Thread.Sleep(300);
                Rect after;
                if (IsZoomed(w) || IsIconic(w) || !GetWindowRect(w, out after) || !after.Equals(original))
                    throw new Exception("Withdrawn role changed window placement");
            }
            refresh(caption | minimize | maximize);
        } finally {
            int pid;
            if (GetWindowThreadProcessId(w, out pid) != 0 && pid == id && (GetWindowLongW(w, styleIndex) & mask) != (saved & mask))
                refresh(saved & mask);
        }
        Thread.Sleep(360);
        if (GetWindowLongW(w, styleIndex) != saved || keys.Any(b => !b.Current.IsEnabled || b.Current.IsOffscreen))
            throw new Exception("Original frame or keys not restored");
        CheckRow(w, root, id, narrow, false);
        Console.WriteLine("style restored={0:X} same enabled actions=3", saved);
    }

    [DllImport("user32")] static extern IntPtr GetSystemMenu(IntPtr w, bool reset);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32")] static extern int EnableMenuItem(IntPtr menu, uint item, uint flags);

    // Simulate a host updating Close while initializing the system menu.
    // Do not open settings, dispatch a close command or alter the window style.
    static void CheckMenu(IntPtr w, AutomationElement root, int id, bool narrow, Rect original)
    {
        const uint close = 0xf060, disabled = 3;
        int pid;
        var menu = GetSystemMenu(w, false);
        uint state = GetMenuState(menu, close, 0);
        Console.WriteLine("menu initial={0:X} present={1}", state, menu != IntPtr.Zero);
        if (menu == IntPtr.Zero || (state & disabled) != 0 || GetWindowThreadProcessId(w, out pid) == 0 || pid != id)
            throw new Exception("Expected enabled system close in the new window");
        var names = new[]{"Close window", "Minimize window", "Maximize or restore window"};
        var buttons = VisibleButtons(root, id);
        var keys = names.Select(name => buttons.Single(b => b.Current.Name == name)).ToArray();
        var cached = (InvokePattern)keys[0].GetCurrentPattern(InvokePattern.Pattern);
        var style = GetWindowLongW(w, -16);
        Action<bool> update = off => {
            if (GetWindowThreadProcessId(w, out pid) == 0 || pid != id || GetSystemMenu(w, false) != menu ||
                EnableMenuItem(menu, close, off ? 1u : state & disabled) < 0)
                throw new Exception("System menu unavailable or replaced");
            IntPtr result;
            if (SendMessageTimeoutW(w, 0x117, menu, new IntPtr(1 << 16), 2, 700, out result) == IntPtr.Zero)
                throw new Exception("System menu initialization unavailable");
            try {
                Thread.Sleep(260);
                var flags = GetMenuState(menu, close, 0);
                Console.WriteLine("menu off={0} flags={1:X} enabled={2}/{3}/{4}", off, flags,
                    keys[0].Current.IsEnabled, keys[1].Current.IsEnabled, keys[2].Current.IsEnabled);
                if (flags == uint.MaxValue || ((flags & disabled) != 0) != off)
                    throw new Exception("Host did not keep the requested menu state");
            } finally {
                if (SendMessageTimeoutW(w, 0x125, menu, new IntPtr(0x2000 << 16), 2, 700, out result) == IntPtr.Zero)
                    throw new Exception("System menu completion unavailable");
            }
        };
        try {
            update(true);
            if (keys[0].Current.IsEnabled || keys.Skip(1).Any(k => !k.Current.IsEnabled))
                throw new Exception("The active lights did not follow the system Close state");
            CheckRow(w, root, id, narrow, false, 0);
            bool rejected = false;
            try { cached.Invoke(); }
            catch (ElementNotEnabledException) { rejected = true; }
            if (!rejected) throw new Exception("Cached red invocation was not refused");
            Console.WriteLine("menu cached close rejected");
        } finally {
            if (GetWindowThreadProcessId(w, out pid) != 0 && pid == id && GetSystemMenu(w, false) == menu)
                update(false);
        }
        Rect after;
        if (!GetWindowRect(w, out after) || !after.Equals(original) || GetWindowLongW(w, -16) != style ||
            GetMenuState(menu, close, 0) != state || keys.Any(k => !k.Current.IsEnabled || k.Current.IsOffscreen))
            throw new Exception("Frame, system menu or original lights did not recover");
        CheckRow(w, root, id, narrow);
    }

    // Keep the event pump separate from synchronous cross-process UIA calls.
    // Restrict the observation to the test process and the transition interval.
    static void CheckStates(IntPtr w, AutomationElement root, int id, bool narrow, Rect original, bool styles, bool menu = false)
    {
        var group = FindWindowExW(w, IntPtr.Zero, "ReunionWindowingCaptionControls", null);
        // With WS_CAPTION retired the runtime can destroy the entire
        // renderer. Watch for a replacement as well as shows of the old HWND.
        Console.WriteLine("native group at start={0}", group);
        int shows = 0, moves = 0;
        WinEvent notify = (hook, kind, hwnd, obj, child, thread, time) => {
            if (obj != 0 || child != 0) return;
            if (kind == 0x8002 && hwnd != IntPtr.Zero) {
                var cls = new StringBuilder(100);
                GetClassNameW(hwnd, cls, cls.Capacity);
                if (hwnd == group || cls.ToString() == "ReunionWindowingCaptionControls") ++shows;
            }
            if (kind == 0x800B && hwnd == w) ++moves;
        };
        Dispatcher dispatcher = null;
        var ready = new ManualResetEventSlim();
        var threadPump = new Thread(() => {
            var watcher = SetWinEventHook(0x8002, 0x800B, IntPtr.Zero, notify, id, 0, 0);
            if (watcher == IntPtr.Zero) { ready.Set(); return; }
            dispatcher = Dispatcher.CurrentDispatcher;
            ready.Set();
            try { Dispatcher.Run(); }
            finally { UnhookWinEvent(watcher); }
        });
        threadPump.IsBackground = true;
        threadPump.SetApartmentState(ApartmentState.STA);
        threadPump.Start();
        Action<string> invoke = name => {
            Console.WriteLine("state request={0}", name);
            var b = VisibleButtons(root, id).Single(item => item.Current.Name == name);
            ((InvokePattern)b.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
            Thread.Sleep(500);
            Console.WriteLine("state action={0} zoomed={1} minimized={2}", name, IsZoomed(w), IsIconic(w));
        };
        try {
            if (!ready.Wait(1500) || dispatcher == null) throw new Exception("WinEvent setup failed");
            CheckRow(w, root, id, narrow, false);
            if (menu) {
                CheckMenu(w, root, id, narrow, original);
                dispatcher.Invoke(DispatcherPriority.Background, new Action(() => {}));
                Console.WriteLine("menu events moves={0} nativeShows={1}", moves, shows);
                if (shows != 0) throw new Exception("Native controls reappeared");
                Console.WriteLine("PASS system menu close availability and recovery");
                return;
            }
            if (styles) {
                CheckStyles(w, root, id, narrow, original);
                dispatcher.Invoke(DispatcherPriority.Background, new Action(() => {}));
                Console.WriteLine("style events moves={0} nativeShows={1}", moves, shows);
                if (shows != 0) throw new Exception("Native controls reappeared");
                Console.WriteLine("PASS style refresh with independent size actions");
                return;
            }
            invoke("Maximize or restore window");
            if (!IsZoomed(w) || IsIconic(w)) throw new Exception("Maximize failed");
            CheckWorkArea(w);
            CheckRow(w, root, id, false, false);
            invoke("Maximize or restore window");
            if (IsZoomed(w) || IsIconic(w)) throw new Exception("Restore failed");
            invoke("Minimize window");
            if (!IsIconic(w) || (group != IntPtr.Zero && IsWindowEnabled(group))) throw new Exception("Minimize or suppression failed");
            ShowWindowAsync(w, 9);
            Thread.Sleep(500);
            Rect after;
            if (IsZoomed(w) || IsIconic(w) || !GetWindowRect(w, out after) || !after.Equals(original))
                throw new Exception("Original normal placement not restored");
            CheckRow(w, root, id, narrow, false);
            dispatcher.Invoke(DispatcherPriority.Background, new Action(() => {}));
            Console.WriteLine("state events moves={0} nativeShows={1}", moves, shows);
            if (moves == 0 || shows != 0 || group != FindWindowExW(w, IntPtr.Zero, "ReunionWindowingCaptionControls", null))
                throw new Exception("Caption watch missing or native group changed");
            Console.WriteLine("PASS window state actions and hidden caption");
        } finally {
            if (dispatcher != null) dispatcher.BeginInvokeShutdown(DispatcherPriority.Background);
            if (threadPump.Join(1500)) ready.Dispose();
            GC.KeepAlive(notify);
            int pid;
            if (GetWindowThreadProcessId(w, out pid) != 0 && pid == id && (IsIconic(w) || IsZoomed(w))) {
                ShowWindowAsync(w, 9);
                Thread.Sleep(500);
            }
        }
    }

    [DllImport("user32")] static extern bool EnableWindow(IntPtr w, bool enabled);

    // Exercise the owner disable interval without opening any settings page.
    static void CheckOwner(IntPtr w, AutomationElement root, int id, bool narrow, Rect original)
    {
        if (!IsWindowEnabled(w)) throw new Exception("Owner already disabled");
        CheckRow(w, root, id, narrow, false);
        string[] names = {"Close window", "Minimize window", "Maximize or restore window"};
        var buttons = VisibleButtons(root, id);
        var saved = names.Select(name => buttons.Single(b => b.Current.Name == name)).ToArray();
        var maximize = (InvokePattern)saved[2].GetCurrentPattern(InvokePattern.Pattern);
        int pid;
        try {
            EnableWindow(w, false);
            if (IsWindowEnabled(w)) throw new Exception("Owner disable failed");
            Thread.Sleep(350);
            CheckNativeAccess(w, root);
            foreach (var b in saved) {
                Console.WriteLine("owner disabled action={0} enabled={1}", b.Current.Name, b.Current.IsEnabled);
                if (b.Current.IsEnabled || b.Current.IsOffscreen) throw new Exception("Unexpected disabled action state");
            }
            try { maximize.Invoke(); Console.WriteLine("owner cached invoke returned"); }
            catch (ElementNotEnabledException) { Console.WriteLine("owner cached invoke rejected"); }
            Thread.Sleep(350);
            if (IsZoomed(w) || IsIconic(w) || IsWindowEnabled(w)) throw new Exception("Disabled command ran");
        } finally {
            if (GetWindowThreadProcessId(w, out pid) != 0 && pid == id) EnableWindow(w, true);
        }
        Thread.Sleep(420);
        Rect after;
        if (!IsWindowEnabled(w) || !GetWindowRect(w, out after) || !after.Equals(original) ||
            IsZoomed(w) || IsIconic(w) || saved.Any(b => !b.Current.IsEnabled || b.Current.IsOffscreen))
            throw new Exception("Owner or original lights did not recover");
        Console.WriteLine("PASS owner disable and cached action");
    }

    static void Inspect(int id, string target, bool states, bool owner, bool styles, bool menu, bool three)
    {
        using (var app = Process.GetProcessById(id)) {
            var time = Stopwatch.StartNew();
            IntPtr w = IntPtr.Zero;
            // A transient input-indicator window may be MainWindowHandle.
            // Resolve the visible framework root on our own desktop and PID.
            int pid;
            while (time.ElapsedMilliseconds < 5200 && !app.HasExited) {
                while ((w = FindWindowExW(IntPtr.Zero, w, "WinUIDesktopWin32WindowClass", null)) != IntPtr.Zero)
                    if (GetWindowThreadProcessId(w, out pid) != 0 && pid == id && IsWindowVisible(w)) break;
                if (w != IntPtr.Zero) break;
                Thread.Sleep(70);
            }
            if (w == IntPtr.Zero || GetWindowThreadProcessId(w, out pid) == 0 || pid != id)
                throw new Exception("No matching top-level window");
            app.Refresh();
            if (!String.Equals(app.MainModule.FileName, target, StringComparison.OrdinalIgnoreCase))
                throw new Exception("Unexpected process path");
            foreach (ProcessModule m in app.Modules)
                if (m.ModuleName.Equals("Microsoft.UI.Xaml.dll", StringComparison.OrdinalIgnoreCase))
                    Console.WriteLine("runtime " + m.FileName);
            var native = new StringBuilder(256);
            GetClassNameW(w, native, native.Capacity);
            var root = AutomationElement.FromHandle(w);
            Console.WriteLine("root hwnd={0} native={1} UIA={2}", w, native, root.Current.ClassName);
            if (root.Current.ProcessId != id || native.ToString() != "WinUIDesktopWin32WindowClass")
                throw new Exception("Unexpected native root");
            Rect original;
            if (IsZoomed(w) || !GetWindowRect(w, out original)) throw new Exception("No normal window to resize");
            var width = original.Right-original.Left;
            var height = original.Bottom-original.Top;
            var dpi = (int)GetDpiForWindow(w);
            bool narrow = width * 96 < dpi * 1007;
            if (three) {
                // Only inspect the footer. Never invoke setup or any page action.
                CheckRow(w, root, id, false, false);
                Func<string[]> footer = () => {
                    var links = root.FindAll(TreeScope.Descendants,
                        new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Hyperlink))
                        .Cast<AutomationElement>().Where(b => b.Current.ProcessId == id && !b.Current.IsOffscreen);
                    var items = links.Where(b => b.Current.BoundingRectangle.Top > root.Current.BoundingRectangle.Top +
                        root.Current.BoundingRectangle.Height / 2).ToArray();
                    foreach (var link in items) {
                        var r = link.Current.BoundingRectangle;
                        object invoke;
                        var hit = Hit(w, (int)(r.Left + r.Width / 2), (int)(r.Top + r.Height / 2));
                        Console.WriteLine("footer link={0} enabled={1} hit={2}", link.Current.AutomationId,
                            link.Current.IsEnabled, hit);
                        if (!link.Current.IsEnabled || hit != 1 || !link.TryGetCurrentPattern(InvokePattern.Pattern, out invoke))
                            throw new Exception("Footer action unavailable");
                    }
                    return items.Select(b => b.Current.AutomationId + "/" + b.Current.Name).ToArray();
                };
                // Record the visible page type independently of the caption.
                // A loading screen must not count as package details or failure.
                Action<string> page = phase => {
                    var controls = root.FindAll(TreeScope.Descendants, Condition.TrueCondition)
                        .Cast<AutomationElement>().Where(b => b.Current.ProcessId == id &&
                            !b.Current.IsOffscreen && !String.IsNullOrEmpty(b.Current.AutomationId))
                        .Select(b => b.Current.AutomationId).Distinct().Take(50);
                    Console.WriteLine("three-row page {0} controls={1}", phase, String.Join(",", controls));
                };
                page("start");
                var before = footer();
                if (before.Length == 0) throw new Exception("No visible footer link");
                IntPtr result;
                if (SendMessageTimeoutW(w, 0x031A, IntPtr.Zero, IntPtr.Zero, 2, 1200, out result) == IntPtr.Zero)
                    throw new Exception("Theme refresh timed out");
                Thread.Sleep(320);
                CheckStates(w, root, id, false, original, false);
                page("restored");
                var after = footer();
                Console.WriteLine("footer restored={0}", after.Length);
                if (!after.SequenceEqual(before))
                    throw new Exception("Original body/footer actions changed");
                Console.WriteLine("PASS three-row theme, window states and original footer");
                return;
            }
            if (states || ((styles || menu) && narrow)) { CheckStates(w, root, id, narrow, original, styles, menu); return; }
            if (owner) CheckOwner(w, root, id, narrow, original);
            if (!styles && !menu) CheckRow(w, root, id, narrow);
            // Keep the position, activation and Z order. Restore size before the probe exits.
            const uint flags = 0x0002 | 0x0004 | 0x0010;
            try {
                if (!SetWindowPos(w, IntPtr.Zero, 0, 0, (narrow ? 1200 : 800) * dpi / 96, height, flags))
                    throw new Exception("Resize failed");
                Thread.Sleep(420);
                if (styles || menu) {
                    Rect compact;
                    if (!GetWindowRect(w, out compact)) throw new Exception("Cannot confirm compact placement");
                    CheckStates(w, root, id, true, compact, styles, menu);
                } else CheckRow(w, root, id, !narrow);
            } finally {
                if (GetWindowThreadProcessId(w, out pid) == 0 || pid != id ||
                    !SetWindowPos(w, IntPtr.Zero, 0, 0, width, height, flags)) throw new Exception("Restore failed");
            }
            Thread.Sleep(420);
            if (!narrow) CheckRow(w, root, id, false);
            Console.WriteLine("PASS left actions and original pane toggle");
        }
    }

    static int Main(string[] args)
    {
        var desktop = new StringBuilder(256);
        int length;
        bool states = args.Length == 3 && args[2] == "--window-states";
        bool owner = args.Length == 3 && args[2] == "--owner-disable";
        bool styles = args.Length == 3 && args[2] == "--style-refresh";
        bool menu = args.Length == 3 && args[2] == "--menu-refresh";
        bool three = args.Length == 3 && args[2] == "--three-row";
        if ((!three && !states && !owner && !styles && !menu && args.Length != 2) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),
            2, desktop, 510, out length) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) return 2;
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        // The startup probe checks presentability at the end of its observation.
        // Leave time for UIA across processes and the explicit restore from minimized.
        var observation = three || states || owner || styles ? 15500 : 8500;
        var input = "";
        if (three) {
            var file = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "invalid.msix");
            using (var stream = File.Open(file, FileMode.CreateNew)) stream.WriteByte(0);
            input = "\\\"" + file + "\\\"";
        }
        var info = new ProcessStartInfo(Path.Combine(args[0], "InstalledWindowProbe.exe"),
            "\"" + Path.Combine(args[0], "ControllerTestHost.exe") + "\" --active-root --observe-ms " + observation + " " +
            "--idle-sample-ms 2000 --require-pre-show Navigation \"" + args[1] + "\" \"" + input + "\"") {
            RedirectStandardOutput = true, UseShellExecute = false
        };
        bool passed = false;
        using (var probe = Process.Start(info)) {
            for (string line; (line = probe.StandardOutput.ReadLine()) != null;) {
                Console.WriteLine(line);
                const string key = "root-scope-pid=";
                var start = line.IndexOf(key, StringComparison.Ordinal);
                if (start < 0) continue;
                try {
                    Inspect(Int32.Parse(line.Substring(start + key.Length)), args[1], states, owner, styles, menu, three);
                    passed = true;
                } catch (Exception ex) { Console.WriteLine("CHECK " + ex); }
            }
            probe.WaitForExit();
            return probe.ExitCode != 0 ? probe.ExitCode : passed ? 0 : 1;
        }
    }
}
