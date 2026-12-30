using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

// Run only on the runner's private desktop. A recreated HWND is expected to
// expire; the fixture records that generation's real Paint before it goes away.
partial class CheckRecreation
{
    delegate bool Visitor(IntPtr w, IntPtr context);
    [DllImport("user32")] static extern bool EnumWindows(Visitor fn, IntPtr ctx);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr w, string key);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32")] static extern IntPtr SendMessageTimeoutW(IntPtr w, uint message, IntPtr arg, IntPtr data,
        uint flags, uint timeout, out IntPtr value);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(IntPtr h,
        int index, StringBuilder data, int size, out int required);

    static readonly uint Test = RegisterWindowMessageW("Macdows.WindowChanger.Test.v3");
    const string Owner = "Macdows.WindowStyler.Owner.v1";
    static IntPtr Find(Process process, string key)
    {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr w, IntPtr unused) {
            int pid;
            if (GetWindowThreadProcessId(w, out pid) != 0 && pid == process.Id && GetPropW(w, key) != IntPtr.Zero)
                result = w;
            return result == IntPtr.Zero;
        }, IntPtr.Zero);
        return result;
    }
    static long Send(Process process, IntPtr window, uint msg, int param)
    {
        IntPtr reply;
        int pid;
        if (process.HasExited || window == IntPtr.Zero || GetWindowThreadProcessId(window, out pid) == 0 ||
            pid != process.Id || SendMessageTimeoutW(window, msg, new IntPtr(param), IntPtr.Zero,
                2, 4000, out reply) == IntPtr.Zero) return -1;
        return reply.ToInt64();
    }
    static Process Start(string file, string args)
    {
        return Process.Start(new ProcessStartInfo(file,args) {
            UseShellExecute=false, CreateNoWindow=true, WindowStyle=ProcessWindowStyle.Hidden
        });
    }
    static void Check(bool valid, string text)
    {
        Console.WriteLine((valid ? "PASS " : "FAIL ") + text);
        if (!valid) throw new InvalidOperationException(text);
    }
    sealed class WaitHandleForProcess : WaitHandle
    {
        public WaitHandleForProcess(Process process)
        {
            SafeWaitHandle = new Microsoft.Win32.SafeHandles.SafeWaitHandle(process.Handle, false);
        }
    }
    static Process StartAfterCreation(EventWaitHandle created, string path, string args)
    {
        if (created != null) Check(created.WaitOne(5000), "fixture open before discovery");
        return Start(path, args);
    }
    static int Main(string[] args)
    {
        int length;
        var desktop = new StringBuilder(255);
        bool queued = args.Length == 4 && args[3] == "--queued";
        bool page = args.Length == 4 && (args[3] == "--page" || args[3] == "--page-existing");
        bool ribbon = args.Length == 4 && (args[3] == "--ribbon" || args[3] == "--ribbon-existing");
        bool notice = args.Length == 4 && args[3] == "--notice";
        bool list = args.Length == 4 && args[3] == "--manual-list";
        bool templates = notice || list || args.Length == 4 && args[3] == "--owned-templates";
        bool both = args.Length == 4 && args[3] == "--floating-both";
        bool first = both || templates || (page && args[3] == "--page") || (ribbon && args[3] == "--ribbon") || (args.Length == 4 && args[3] == "--floating-first");
        bool floating = page || ribbon || first || (args.Length == 4 && args[3] == "--floating");
        if ((!queued && !floating && args.Length != 3) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), 2, desktop,
            510, out length) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-") ||
            File.Exists(args[2])) return 2;
        string token = "recreate-" + Guid.NewGuid().ToString("N");
        IntPtr control = IntPtr.Zero;
        using (var ready = new EventWaitHandle(false, EventResetMode.ManualReset, token))
        using (var created = floating && !first ? new EventWaitHandle(false, EventResetMode.ManualReset, token + "-created") : null)
        using (var existing = floating && !first ? Start(args[1], "\"" + args[2] + "\" " + token) : null)
        using (var controller = StartAfterCreation(created, args[0], "--background --desktop-startup --test-mode " + token))
        try
        {
            for (int i = 0; i < 100 && !controller.HasExited; ++i)
            {
                control = Find(controller, "Macdows.WindowChanger.Primary.v3");
                if (Send(controller,control,Test,22)==1 || (floating && control != IntPtr.Zero && Send(controller,control,Test,25)>0)) break;
                Thread.Sleep(40);
            }
            if (floating)
                Console.WriteLine((page ? "PageHeader" : templates ? "owner and modal forms" : ribbon ? "Ribbon main frame" : first ? "first floating show" : "existing window discovery") +
                    ", startup watch error=" + Send(controller,control,Test,25));
            else
                Check(Send(controller,control,Test,22)==1, "isolated before-show watch");
            if (floating)
            {
                using (var resume = new EventWaitHandle(false, EventResetMode.ManualReset, token + "-resume"))
                using (var tools = first ? Start(args[1], "\"" + args[2] + "\" " + token + (list ? " manual" : both ? " both" : " first")) : existing)
                using (var exited = new WaitHandleForProcess(tools))
                {
                    int result = WaitHandle.WaitAny(new WaitHandle[]{ready, exited}, 9000);
                    Check(result == 0, page ? "PageHeader checks returned" : list ? "list checks returned" : templates ? "modal checks returned" : "Infragistics title completed native interaction checks");
                    var window = Find(tools, Owner);
                    Check(window != IntPtr.Zero && GetPropW(window, "Macdows.WindowStyler.Adapter.v1").ToInt64()==(notice || list ? 301 : 283) &&
                        Send(controller,control,Test,8)==(both?2:1), both?"owner and replacement toolbar tracked":"one managed title is tracked");
                    Check(Send(controller,control,0x111,105)==0 && GetPropW(window, Owner)==IntPtr.Zero,
                        page ? "controller restores PageHeader" : templates ? "controller restores owner" : "controller restores Infragistics title");
                    resume.Set();
                    Check(tools.WaitForExit(3500) && tools.ExitCode==0, "original close available after release");
                    return 0;
                }
            }
            using (var form = Start(args[1], "--show --recreate \"" + args[2] + "\" " + token +
                (queued ? " " + control.ToInt64() : "")))
            {
                Check(ready.WaitOne(6000), "completed both handle changes");
                var window = Find(form, Owner);
                Check(window != IntPtr.Zero && GetPropW(window, "Macdows.WindowStyler.Adapter.v1").ToInt64()==283 &&
                    Send(controller,control,Test,8)==1, "controller tracks the one live title");
                long attempts = Send(controller,control,Test,11);
                TimeSpan cpu = controller.TotalProcessorTime;
                Thread.Sleep(1500);
                controller.Refresh();
                Console.WriteLine("idle controller CPU ms=" + (controller.TotalProcessorTime-cpu).TotalMilliseconds +
                    " attempts=" + (Send(controller,control,Test,11)-attempts));
                bool requested = queued ? Send(form,window,RegisterWindowMessageW(token),0)==1 :
                    Send(controller,control,0x111,105)==0;
                Check(requested && GetPropW(window, Owner)==IntPtr.Zero &&
                    GetPropW(window,"Macdows.WindowStyler.OwnerLease.v1")==IntPtr.Zero &&
                    Send(controller,control,Test,8)==0, "restore the replacement handle");
                Check(Send(form,window,0x10,0)==0 && form.WaitForExit(3500) && form.ExitCode==0, "fixture closed");
            }
            var lines = File.ReadAllLines(args[2]);
            foreach (string line in lines) Console.WriteLine(line);
            var paints = lines.Where(s=>s.StartsWith("paint ")).ToArray();
            Check(paints.Length==3 && paints.All(s=>s.EndsWith("valid=True")) &&
                paints[0].Contains("mirror=False") && paints[1].Contains("mirror=True") &&
                paints[2].Contains("mirror=False"), "three physical edges, no original re-exposure, one group");
            Check(lines.Contains("complete paints=3 bad=0 stale=0 clicks=1 menu=1 text=kept"), "generation-safe commands and editor");
            Check(lines.Contains("closing restored=True count=5 visible=1 enabled=1"), "original controls restored exactly once");
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally
        {
            if (!controller.HasExited)
            {
                Send(controller,control,Test,9);
                Check(controller.WaitForExit(4000), "controller exit");
            }
        }
    }
}
