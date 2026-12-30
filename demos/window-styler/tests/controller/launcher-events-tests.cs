// Compile with title-launch.cs and /main:LauncherEventsTests on .NET Framework 4.
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Forms;

static class LauncherEventsTests {
    [DllImport("user32")]
    static extern void NotifyWinEvent(uint code, IntPtr h, int obj, int child);

    [STAThread] static int Main(string[] args) {
        if (args.Length != 0) {
            using (var target = new Form())
            using (var other = new Form()) {
                Console.WriteLine(target.Handle.ToInt64());
                if (Console.ReadLine() != "other") return 1;
                NotifyWinEvent(0x800c, other.Handle, 0, 0);
                Console.WriteLine("sent");
                if (Console.ReadLine() != "target") return 2;
                NotifyWinEvent(0x800c, target.Handle, 0, 0);
                Console.ReadLine();
            }
            return 0;
        }
        var info = new ProcessStartInfo(Application.ExecutablePath, "child") {
            UseShellExecute = false, RedirectStandardInput = true,
            RedirectStandardOutput = true, CreateNoWindow = true
        };
        using (var child = Process.Start(info)) {
            try {
                var target = new IntPtr(long.Parse(child.StandardOutput.ReadLine()));
                using (var events = new TitleLaunch.WindowEvents(target)) {
                    child.StandardInput.WriteLine("other");
                    if (child.StandardOutput.ReadLine() != "sent") return 3;
                    var timer = Stopwatch.StartNew();
                    if (events.Next(160) || timer.ElapsedMilliseconds < 140) return 4;
                    Console.WriteLine("PASS unrelated events and timeout do not request a lookup");
                    child.StandardInput.WriteLine("target");
                    if (!events.Next(1800)) return 5;
                    Console.WriteLine("PASS target event wakes the launcher");
                }
            } finally {
                child.StandardInput.Close();
                child.WaitForExit(2000);
            }
            return child.ExitCode;
        }
    }
}
