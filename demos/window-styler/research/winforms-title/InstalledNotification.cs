using System;
using System.IO;
using System.Reflection;
using System.Linq;
using System.Threading;
using System.Runtime.InteropServices;
using System.Windows.Forms;

static class InstalledNotification
{
    static StreamWriter log;
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h, string name);
    static void Check(bool ok, string label)
    {
        log.WriteLine((ok ? "PASS " : "FAIL ") + label);
        if (!ok) throw new InvalidOperationException(label);
    }
    static Button Light(TableLayoutPanel t)
    {
        var red = t.Controls.OfType<Button>().Single(b => b.Name == "MacdowsTitleLight0");
        Check(red.Visible && red.Enabled && t.Controls.Cast<Control>().All(c => !c.Visible || c.Left >= red.Left),
            "physical left " + t.RightToLeft);
        return red;
    }
    static void Dump(Control c)
    {
        var p = c.Parent as TableLayoutPanel;
        log.WriteLine("{0} {1} dock={2} anchor={3} visible={4} enabled={5} rect={6} cell={7} acc={8}",
            c.GetType().Name, c.Name, c.Dock, c.Anchor, c.Visible, c.Enabled, c.Bounds,
            p == null ? "-" : p.GetCellPosition(c).ToString(), c.AccessibleName);
        foreach (Control child in c.Controls) Dump(child);
    }
    [STAThread]
    static int Main(string[] args)
    {
        using (log = new StreamWriter(args[0]) { AutoFlush = true })
        try
        {
            Application.EnableVisualStyles();
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            var source = File.ReadAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "source.txt"));
            AppDomain.CurrentDomain.AssemblyResolve += delegate(object sender, ResolveEventArgs e) {
                var name = new AssemblyName(e.Name).Name;
                if (Path.GetFileName(name) != name) return null;
                var path = Path.Combine(Path.GetDirectoryName(source), name + ".dll");
                return File.Exists(path) ? Assembly.LoadFrom(path) : null;
            };
            var type = Assembly.LoadFrom(source).GetType("Microsoft.TeamFoundation.Build.Notifications.DialogTrayNotification", true);
            using (var f = (Form)Activator.CreateInstance(type, true))
            using (var timer = new System.Timers.Timer(600000))
            {
                type.GetField("m_animationTimer", BindingFlags.Instance | BindingFlags.NonPublic).SetValue(f, timer);
                var old = (Button)f.Controls.Find("buttonClose", true).Single();
                var menu = (Button)f.Controls.Find("buttonMenu", true).Single();
                var table = (TableLayoutPanel)old.Parent;
                var page = table.Parent;
                // ShowNotifications subscribes this handler after loading service data.
                // Reuse the real handler without invoking the service or its animation loop.
                var flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
                var field = page.GetType().GetField("CloseButtonClicked", flags);
                var handler = Delegate.CreateDelegate(typeof(EventHandler), f,
                    type.GetMethod("notificationControl_CloseButtonClicked", flags));
                field.SetValue(page, Delegate.Combine((Delegate)field.GetValue(page), handler));
                int closes = 0, clicks = 0;
                old.Click += delegate { clicks++; };
                f.FormClosing += delegate(object sender, FormClosingEventArgs e) { e.Cancel = ++closes == 1; };
                f.Shown += delegate {
                    Dump(f);
                    Check(GetPropW(f.Handle, "Macdows.WindowStyler.Adapter.v1").ToInt64() == 283 &&
                          !old.Enabled && !old.Visible, "automatic at Shown");
                    var light = Light(table);
                    Check(menu.Enabled && menu.Visible && menu.Right <= table.ClientSize.Width &&
                          table.Controls.OfType<Button>().Count(b => b.Visible) == 4, "menu and navigation retained");
                    old.PerformClick();
                    Check(clicks == 0, "disabled original");
                    timer.Start();
                    light.PerformClick();
                    log.WriteLine("timer={0} clicks={1} closes={2}",timer.Enabled,clicks,closes);
                    Check(!timer.Enabled && clicks == 1 && closes == 1 && f.Visible, "original timer stop and veto");
                    table.RightToLeft = RightToLeft.Yes;
                    light.PerformClick();
                    Check(clicks == 1, "old input retired");
                    Light(table);
                    page.Controls.Remove(table);
                    Check(table.ColumnCount == 6 && old.Enabled, "release page");
                    page.Controls.Add(table);
                    Light(table);
                    Check(!old.Visible && !old.Enabled, "rebound page");
                    var retired = Light(table);
                    using (var replacement = new Button { Name = old.Name, Size = old.Size })
                    {
                        int commands = 0;
                        replacement.Click += delegate { commands++; };
                        table.SuspendLayout();
                        table.Controls.Remove(old);
                        table.Controls.Add(replacement, 5, 0);
                        table.ResumeLayout(true);
                        retired.PerformClick();
                        Check(retired.IsDisposed && clicks == 1 && commands == 0, "replacement retires old input");
                        Check(!replacement.Visible && !replacement.Enabled && table.ColumnCount == 7,
                            "replacement after cell assignment");
                        Light(table).PerformClick();
                        Check(commands == 1 && clicks == 1 && menu.Enabled, "replacement command only");
                        table.Controls.Remove(replacement);
                        table.Controls.Add(old, 5, 0);
                        Check(!old.Visible && !old.Enabled && table.ColumnCount == 7, "original rebound");
                    }
                    using (var ready = EventWaitHandle.OpenExisting(args[1])) ready.Set();
                    var resume = EventWaitHandle.OpenExisting(args[1]+"-resume");
                    ThreadPool.QueueUserWorkItem(delegate {
                        using(resume) if(resume.WaitOne(5000)) f.BeginInvoke(new Action(delegate {
                            Check(table.ColumnCount == 6 && old.Visible && old.Enabled && menu.Enabled, "restore");
                            timer.Start();
                            old.PerformClick();
                        }));
                    });
                };
                Application.Run(f);
                Check(!timer.Enabled && clicks == 2 && closes == 2, "single original close");
                log.WriteLine("complete");
            }
            return 0;
        }
        catch(Exception e) { log.WriteLine(e); return 1; }
    }
}


