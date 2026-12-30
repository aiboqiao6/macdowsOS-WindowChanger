using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;

static class AnchoredList {
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu, int item);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr hwnd, string key);
    static StreamWriter log;
    static int Metric(Form f, string name) {
        return GetPropW(f.Handle, "Macdows.WindowStyler." + name + ".v1").ToInt32();
    }
    static void Check(bool valid, string name) {
        log.WriteLine((valid ? "PASS " : "FAIL ") + name);
        if (!valid) throw new InvalidOperationException(name);
    }
    static bool Leading(Form f) {
        var menu = GetMenu(f.Handle);
        return Metric(f,"Adapter") == 301 && (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000 &&
            GetMenuItemCount(menu)==4 && Enumerable.Range(0,4).All(i=>GetMenuItemID(menu,i)==0xefa0+i);
    }
    [STAThread] static int Main(string[] args) {
        // The reviewed Load handler skips enumeration only in manual mode.
        if (args.Length!=3 || !args[1].StartsWith("recreate-") || args[2]!="manual" ||
            !Environment.CommandLine.Contains("manual")) return 2;
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        using (log = new StreamWriter(File.Open(args[0], FileMode.CreateNew)))
        try {
            log.AutoFlush = true;
            var root = Environment.GetEnvironmentVariable("ProgramW6432") ?? Environment.GetEnvironmentVariable("ProgramFiles");
            var bytes = File.ReadAllBytes(Path.Combine(root, @"app\EnableLoopback.exe"));
            using (var sha = SHA256.Create())
                Check(BitConverter.ToString(sha.ComputeHash(bytes)).Replace("-", "") ==
                    "0CCF6F4B2F6E89DDB50B3075FD6B604EF7C0D6B13CE377781D898DCD8F9C91D7", "reviewed manual form");
            using (var f = (Form)Assembly.Load(bytes).CreateInstance("EnableLoopback.frmMain")) {
                var list = (ListView)f.Controls["lvAppContainers"];
                var menu = list.ContextMenuStrip;
                var status = f.Controls.OfType<StatusStrip>().Single();
                var controls = f.Controls.Cast<Control>().ToArray();
                Func<bool> intact = () => controls.Length==8 && controls.All(c=>c.Parent==f && c.Visible) &&
                    list.Items.Count==0 && list.Columns.Count==7 && list.CheckBoxes && menu!=null &&
                    list.ContextMenuStrip==menu && status.Dock==DockStyle.Bottom && status.Items.Count==1 &&
                    f.Controls["lblExplainText"].Dock==DockStyle.Top && f.Controls["lnkLearn"].Enabled &&
                    !f.Controls["btnSave"].Enabled && new[]{"btnRefresh","btnExemptAll","btnExemptNone"}.All(n=>f.Controls[n].Enabled);
                bool painted=false, vetoed=false;
                f.Paint += delegate {
                    if (painted || !f.Visible) return;
                    painted=true;
                    log.WriteLine("adapter={0} timing={1}", Metric(f,"Adapter"), Metric(f,"AttachTiming"));
                    Check(Leading(f) && Metric(f,"AttachTiming")==1,"first paint with leading lights");
                    Check(intact(),"original controls and empty list");
                    f.BeginInvoke(new Action(delegate {
                        int w=f.ClientSize.Width-list.Width, h=f.ClientSize.Height-list.Height;
                        var before=list.Size;
                        f.Size=new System.Drawing.Size(f.Width+60,f.Height+40);
                        SendMessageW(f.Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
                        Check(Leading(f) && intact() && list.Width>before.Width && list.Height>before.Height &&
                            w==f.ClientSize.Width-list.Width && h==f.ClientSize.Height-list.Height,"theme and resize");
                        foreach(var key in new[]{Keys.Home,Keys.Enter,Keys.Escape})
                            PostMessageW(f.Handle,0x100,(IntPtr)key,IntPtr.Zero);
                        SendMessageW(f.Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
                    }));
                };
                f.FormClosing += (sender,e) => {
                    if (vetoed) {
                        Check(intact() && Metric(f,"Adapter")==0 && GetMenu(f.Handle)==IntPtr.Zero &&
                            (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000,"caption restored");
                        return;
                    }
                    e.Cancel=vetoed=true;
                    f.BeginInvoke(new Action(delegate {
                        Check(Leading(f) && intact(),"red light veto");
                        var resume=EventWaitHandle.OpenExisting(args[1]+"-resume");
                        using(var ready=EventWaitHandle.OpenExisting(args[1])) ready.Set();
                        ThreadPool.QueueUserWorkItem(delegate {
                            using(resume) if(resume.WaitOne(4500)) f.BeginInvoke(new Action(f.Close));
                        });
                    }));
                };
                Application.Run(f);
            }
            log.WriteLine("complete");
            return 0;
        } catch(Exception e) { log.WriteLine(e); return 1; }
    }
}
