using System;
using System.IO;
using System.Diagnostics;

// Runs beside an inert placeholder, never executes the launch plan.
static class TitleStartTests {
    static void Check(bool ok,string label) {
        if(!ok)throw new InvalidOperationException(label);
        Console.WriteLine("PASS "+label);
    }
    static void Main() {
        string root=AppDomain.CurrentDomain.BaseDirectory;
        var path=Path.Combine(root,@"WindowChanger\WindowStyler.exe");
        Check(TitleLaunch.ControllerStart(null)==null,"missing path");
        Check(TitleLaunch.ControllerStart(@"WindowChanger\WindowStyler.exe")==null,"no relative launch");
        Check(TitleLaunch.ControllerStart(@"\\server\share\WindowStyler.exe")==null,"no remote launch");
        Check(TitleLaunch.ControllerStart(Process.GetCurrentProcess().MainModule.FileName)==null,"unrelated executable rejected");
        Check(TitleLaunch.ControllerStart(path+" --extra")==null,"no switch in path");
        var start=TitleLaunch.ControllerStart(path);
        Check(start!=null && start.UseShellExecute && start.Verb=="runas","administrator consent");
        Check(start.FileName==path && start.WorkingDirectory==Path.GetDirectoryName(path),"fixed local sibling");
        Check(start.Arguments=="--background --dwm-only" && start.WindowStyle==ProcessWindowStyle.Hidden,"fixed DWM arguments only");
    }
}
