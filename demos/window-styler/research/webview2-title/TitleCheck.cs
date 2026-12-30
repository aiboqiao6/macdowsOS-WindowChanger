using System;
using System.IO;
using System.Drawing;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

sealed class TitleCheck : Form {
    const string Page = "https://window.test/index.html";
    readonly WebView2 browser = new WebView2 { Dock = DockStyle.Fill };
    static string folder;
    static int result = 1;
    static int step;
    static readonly string[] expected = { "handoff", "first", "maximize", "restore", "retained-roles", "document-skin", "component-skin", "shadow-press", "dispatch", "short", "tall", "viewport", "projection", "shadow-layout", "help", "child", "handoff", "close-child", "dispose", "done" };
    static CoreWebView2Environment environment;

    TitleCheck() {
        FormBorderStyle = FormBorderStyle.None;
        ClientSize = new Size(780, 460);
        Controls.Add(browser);
        Shown += async delegate {
            try {
                await browser.EnsureCoreWebView2Async(environment);
                var core = browser.CoreWebView2;
                core.Settings.IsNonClientRegionSupportEnabled = true;
                core.Settings.AreDevToolsEnabled = false;
                core.SetVirtualHostNameToFolderMapping("window.test", Path.Combine(folder, "page"),
                    CoreWebView2HostResourceAccessKind.Deny);
                core.NavigationStarting += (s,e) => e.Cancel = e.Uri != Page && e.Uri != Page + "?child";
                core.NewWindowRequested += (s,e) => e.Handled = true;
                core.WebMessageReceived += Message;
                core.ProcessFailed += (s,e) => Fail(e.ProcessFailedKind.ToString());
                core.NavigationCompleted += (s,e) => { if (!e.IsSuccess) Fail(e.WebErrorStatus.ToString()); };
                core.Navigate(Owner == null ? Page : Page + "?child");
            } catch (Exception ex) { Fail(ex.ToString()); }
        };
    }

    void Message(object sender, CoreWebView2WebMessageReceivedEventArgs e) {
        try {
            if (e.Source != (Owner == null ? Page : Page + "?child")) throw new Exception("source");
            string action = e.TryGetWebMessageAsString();
            Log(action);
            if (action.StartsWith("handoff {", StringComparison.Ordinal)) action = "handoff";
            if (action.StartsWith("shadow-press {", StringComparison.Ordinal)) action = "shadow-press";
            if (action.StartsWith("dispatch {", StringComparison.Ordinal)) action = "dispatch";
            if (action.StartsWith("viewport {", StringComparison.Ordinal)) action = "viewport";
            if (step >= expected.Length || action != expected[step++]) throw new Exception("unexpected command");
            switch (action) {
                case "maximize": WindowState = FormWindowState.Maximized; break;
                case "restore": WindowState = FormWindowState.Normal; break;
                case "short": ClientSize = new Size(ClientSize.Width, 290); break;
                case "tall": ClientSize = new Size(ClientSize.Width, 460); break;
                case "child":
                    var child = new TitleCheck();
                    child.FormClosed += (s,args) => browser.CoreWebView2.PostWebMessageAsString("returned");
                    child.Show(this);
                    return;
                case "close-child":
                    if (Owner == null) throw new Exception("not owned");
                    Close();
                    return;
                case "done":
                    result = 0;
                    Close();
                    return;
            }
            browser.CoreWebView2.PostWebMessageAsString(action + "-" + WindowState);
        } catch (Exception ex) { Fail(ex.ToString()); }
    }
    static void Log(string text) { File.AppendAllText(Path.Combine(folder,"events.log"), text + Environment.NewLine); }
    static void Fail(string text) {
        Log("FAIL " + text);
        result = 1;
        Application.Exit();
    }
    [STAThread]
    public static int Main(string[] args) {
        folder = AppDomain.CurrentDomain.BaseDirectory;
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.ThreadException += (s,e) => Fail(e.Exception.ToString());
        var context = new ApplicationContext();
        EventHandler start = null;
        start = async (s,e) => {
            Application.Idle -= start;
            try {
                environment = await CoreWebView2Environment.CreateAsync(null, Path.Combine(folder, "profile"), null);
                Log(environment.BrowserVersionString);
                context.MainForm = new TitleCheck();
                context.MainForm.Show();
            } catch (Exception ex) { Fail(ex.ToString()); }
        };
        Application.Idle += start;
        Application.Run(context);
        return result;
    }
}
