using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Serialization;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;

// The installed designer's empty lists only need an event publisher.
// Do not create a design server, connect to Visual Studio, or load a project.
sealed class EmptySessions : IServiceProvider {
    readonly Type type;
    readonly object events;
    public EmptySessions(Assembly module) {
        type = module.GetType("Microsoft.DotNet.DesignTools.Sessions.SessionManager", true);
        events = FormatterServices.GetUninitializedObject(type);
    }
    public object GetService(Type service) { return service == type ? events : null; }
}

static class ServerWindowCheck {
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr hwnd, string key);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr hwnd, int message, int w, int l);
    static StreamWriter log;
    static int Metric(Form f, string name) {
        return GetPropW(f.Handle, "Macdows.WindowStyler." + name + ".v1").ToInt32();
    }
    static void Check(bool valid, string name) {
        log.WriteLine((valid ? "PASS " : "FAIL ") + name);
        if (!valid) throw new InvalidOperationException(name);
    }
    static bool Leading(Form f, ToolStrip strip) {
        if (strip == null || Metric(f, "Adapter") != 283 ||
            (GetWindowLongW(f.Handle, -16) & 0xc00000) != 0x800000) return false;
        var lamps = strip.Items.OfType<ToolStripButton>().Where(b => b.Available && b.Enabled).ToArray();
        return lamps.Length == 3 && lamps[0].Name == "MacdowsTitleLight0" &&
            strip.RectangleToScreen(lamps[0].Bounds).Left == f.RectangleToScreen(f.DisplayRectangle).Left;
    }
    [STAThread] static int Main(string[] args) {
        if (args.Length != 3 || !args[1].StartsWith("recreate-") || args[2] != "first") return 2;
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        using (log = new StreamWriter(File.Open(args[0], FileMode.CreateNew)))
        try {
            log.AutoFlush = true;
            string path = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
                @"Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\Windows.Forms\FxDesignToolsServer\Common\Microsoft.DotNet.DesignTools.Server.dll");
            using (var stream = File.OpenRead(path))
            using (var sha = SHA256.Create())
                Check(BitConverter.ToString(sha.ComputeHash(stream)).Replace("-", "") ==
                    "64E574BF309C4F7735265607DAA6C064DE713C96F8295B806A8AB1511F34DE8A", "original Fx designer");
            var module = Assembly.LoadFrom(path);
            var type = module.GetType("Microsoft.DotNet.DesignTools.Server.Window.ServerWindow", true);
            var provider = new EmptySessions(module);
            int handles = 0;
            Func<bool,Form> create = hidden => (Form)Activator.CreateInstance(type, provider, hidden,
                new Action(delegate { ++handles; }));
            using (var hidden = create(true)) {
                IntPtr h = hidden.Handle;
                Check(handles == 1 && !hidden.Visible && hidden.Controls.Count == 0 &&
                    (GetWindowLongW(h, -20) & 0x8000000) != 0 && Metric(hidden, "Adapter") == 0,
                    "hidden no-activate server remains empty");
            }
            using (var f = create(false)) {
                var split = f.Controls.OfType<SplitContainer>().Single();
                var status = f.Controls.OfType<StatusStrip>().Single();
                var refresh = (ToolStripButton)type.GetField("tbRefreshLiveObjects",
                    BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.Instance).GetValue(f);
                var toolbar = refresh.Owner;
                bool painted = false;
                f.Shown += delegate {
                    log.WriteLine("shown state={0} adapter={1} timing={2}", f.WindowState, Metric(f, "Adapter"), Metric(f, "AttachTiming"));
                    Check(f.WindowState == FormWindowState.Minimized, "designer starts minimized");
                    f.WindowState = FormWindowState.Normal;
                };
                split.Paint += delegate {
                    if (painted || f.WindowState == FormWindowState.Minimized) return;
                    painted = true;
                    var bar = f.Controls.OfType<ToolStrip>().SingleOrDefault(t => t.Name == "MacdowsTitleLights");
                    log.WriteLine("adapter={0} timing={1}", Metric(f, "Adapter"), Metric(f, "AttachTiming"));
                    Check(Leading(f, bar) && Metric(f, "AttachTiming") == 1, "leading lamps at first split paint");
                    f.BeginInvoke(new Action(delegate {
                        int clicks = 0;
                        refresh.Click += delegate { ++clicks; };
                        refresh.PerformClick();
                        SendMessageW(f.Handle, 0x31a, 0, 0);
                        split.Panel2Collapsed = true;
                        split.Panel2Collapsed = false;
                        f.PerformLayout();
                        Check(Leading(f, bar) && refresh.Owner == toolbar && refresh.Available &&
                            clicks == 1 && split.Parent == f && status.Parent == f && split.Top >= bar.Bottom,
                            "original refresh click, palette and split return");
                        using (var ready = EventWaitHandle.OpenExisting(args[1])) ready.Set();
                        var resume = EventWaitHandle.OpenExisting(args[1] + "-resume");
                        ThreadPool.QueueUserWorkItem(delegate {
                            using (resume) if (resume.WaitOne(4500)) f.BeginInvoke(new Action(f.Close));
                        });
                    }));
                };
                f.FormClosing += delegate {
                    Check(painted && Metric(f,"Adapter") == 0 && (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 &&
                        split.Parent == f && status.Parent == f && refresh.Owner == toolbar, "system caption restored");
                };
                Application.Run(f);
            }
            log.WriteLine("complete");
            return 0;
        } catch(Exception e) { log.WriteLine(e); return 1; }
    }
}
