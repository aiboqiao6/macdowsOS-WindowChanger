// Compile with title-launch.cs and system-title-launch.cs, /main:SystemRetryTests.
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Globalization;
using System.Windows.Forms;

static class SystemRetryTests {
    static void Check(bool ok, string name) {
        if (!ok) throw new InvalidOperationException(name);
        Console.WriteLine("PASS " + name);
    }
    static bool Accept(params string[] args) {
        IntPtr h; int pid; long born;
        return SystemTitleLaunch.ParseRetry(args, out h, out pid, out born);
    }
    [STAThread] static void Main() {
        Check(!Accept("taskmgr","--apply"), "no unbound retry");
        Check(!Accept("--apply","34","0","1"), "invalid PID");
        Check(!Accept("--apply","0","3","1"), "null HWND");
        Check(!Accept("--apply","-1","3","1"), "special HWND");
        Check(!Accept("--apply","1","3","-1"), "invalid creation time");
        Check(!Accept("--apply","1","3","2","taskmgr"), "no extra activation");
        Check(!Accept("--apply","1","3","9223372036854775808"), "timestamp overflow");
        using (var form = new Form()) {
            IntPtr h = form.Handle;
            int pid = Process.GetCurrentProcess().Id;
            long born = TitleLaunch.Identity(pid, Application.ExecutablePath);
            IntPtr got; int id; long time;
            var values = new[] {"--apply", h.ToInt64().ToString(CultureInfo.InvariantCulture),
                pid.ToString(CultureInfo.InvariantCulture),born.ToString(CultureInfo.InvariantCulture)};
            Check(born > 0 && SystemTitleLaunch.ParseRetry(values, out got, out id, out time) &&
                got == h && id == pid && time == born, "original HWND PID and file time");
            Check(SystemTitleLaunch.Run(values) == 2, "unrelated window rejected before apply");
            values[3] = (born + 1).ToString(CultureInfo.InvariantCulture);
            Check(SystemTitleLaunch.Run(values) == 2, "stale process rejected");
            Check(SystemTitleLaunch.Run(new[] {"taskmgr","--apply"}) == 1, "legacy retry cannot launch");
        }
    }
}
