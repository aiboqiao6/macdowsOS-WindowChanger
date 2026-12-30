// Optional one-shot launch companion for the local --dwm-only release.
// Only the two fixed Windows apps are accepted. Event subscriptions end with launch.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;

internal static class SystemTitleLaunch {
    const string Adapter = "Macdows.WindowStyler.Adapter.v1";
    static readonly IntPtr Zero = IntPtr.Zero;
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr prev, string cls, string title);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr w, string name);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32")] static extern bool IsIconic(IntPtr w);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr w, int key, out int value, int size);
    [DllImport("dwmapi")] static extern int DwmFlush();
    static bool FromImage(IntPtr window, string expected) {
        return TitleLaunch.Identity(TitleLaunch.Owner(window), expected) > 0;
    }
    static IntPtr VisibleWindow(bool settings) {
        var cls = settings ? "ApplicationFrameWindow" : "TaskManagerWindow";
        IntPtr window = Zero;
        for (int i = 0; i < 32; i++) {
            window = FindWindowEx(Zero, window, cls, null);
            if (window == Zero) break;
            int cloak;
            if (!IsWindowVisible(window) || IsIconic(window) ||
                DwmGetWindowAttribute(window, 14, out cloak, 4) != 0 || cloak != 0) continue;
            if (settings) {
                var core = FindWindowEx(window, Zero, "Windows.UI.Core.CoreWindow", null);
                if (core == Zero || !IsWindowVisible(core) ||
                    !FromImage(core, Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),
                        @"ImmersiveControlPanel\SystemSettings.exe"))) continue;
            }
            if (FromImage(window, Path.Combine(Environment.SystemDirectory,
                settings ? "ApplicationFrameHost.exe" : "Taskmgr.exe"))) return window;
        }
        return Zero;
    }
    // The shared launcher retries with only the original HWND, PID and creation time.
    // Never repeat shell activation or pick a replacement window after consent.
    internal static bool ParseRetry(string[] args, out IntPtr window, out int pid, out long born) {
        window = Zero;
        pid = 0;
        born = 0;
        long handle;
        if (args.Length != 4 || args[0] != "--apply" ||
            !long.TryParse(args[1], NumberStyles.None, CultureInfo.InvariantCulture, out handle) || handle <= 0 ||
            !int.TryParse(args[2], NumberStyles.None, CultureInfo.InvariantCulture, out pid) || pid <= 0 ||
            !long.TryParse(args[3], NumberStyles.None, CultureInfo.InvariantCulture, out born) || born <= 0) return false;
        window = new IntPtr(handle);
        return true;
    }
    internal static int Run(string[] args) {
        IntPtr window;
        int pid;
        long born;
        bool retry = ParseRetry(args, out window, out pid, out born);
        bool settings;
        if (retry) {
            if (TitleLaunch.Owner(window) != pid || TitleLaunch.Identity(pid, null) != born) return 2;
            settings = window == VisibleWindow(true);
            if (!settings && window != VisibleWindow(false)) return 2;
        } else {
            if (args.Length != 1 || (args[0] != "settings" && args[0] != "taskmgr")) return 1;
            settings = args[0] == "settings";
            string image = Path.Combine(Environment.SystemDirectory, "Taskmgr.exe");
            using (Process.Start(new ProcessStartInfo(settings ? "ms-settings:" : image) {UseShellExecute=true})) {}
            var timer = Stopwatch.StartNew();
            using (var events = new TitleLaunch.WindowEvents(Zero))
            do {
                window = VisibleWindow(settings);
                if (window != Zero) break;
            } while (events.Next(8000 - timer.ElapsedMilliseconds));
            if (window == Zero) return 2;
            pid = TitleLaunch.Owner(window);
            born = TitleLaunch.Identity(pid, settings ? Path.Combine(Environment.SystemDirectory, "ApplicationFrameHost.exe") : image);
            if (born <= 0) return 4;
            // The XAML content tree can finish later than the HWND.
            Thread.Sleep(650);
            DwmFlush();
        }
        if (VisibleWindow(settings) != window || TitleLaunch.Owner(window) != pid ||
            TitleLaunch.Identity(pid, null) != born) return 2;
        int status = TitleLaunch.Apply(window, pid, born, retry, Zero);
        if (status != 0) return status;
        return TitleLaunch.Owner(window) == pid && TitleLaunch.Identity(pid, null) == born &&
            TitleLaunch.Bound(window) && GetProp(window, Adapter).ToInt64() == (settings ? 263 : 296) ? 0 : 7;
    }
    [STAThread] static int Main(string[] args) {
        try {
            int status = Run(args);
            if (args.Length == 1 && status > 1 && status != 1223)
                MessageBox.Show("未接管该窗口。请检查窗口和同目录控制器。 (" + status + ")", "WindowChanger");
            return status;
        } catch (Win32Exception e) {
            if (args.Length == 1 && e.NativeErrorCode != 1223) MessageBox.Show(e.Message, "WindowChanger");
            return e.NativeErrorCode == 0 ? 8 : e.NativeErrorCode;
        } catch (Exception e) {
            if (args.Length == 1) MessageBox.Show(e.Message, "WindowChanger");
            return 8;
        }
    }
}
