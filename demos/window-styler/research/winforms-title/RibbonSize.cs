using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;

// Probe-owned process on a private desktop. Never submit either dialog.
// The outer probe restores the controls before closing the last dialog.
static class RibbonSize {
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern bool GetUserObjectInformationW(IntPtr desk,int item,StringBuilder value,int size,out int needed);
    static readonly string folder=AppDomain.CurrentDomain.BaseDirectory;
    static void Log(string message) { File.AppendAllText(Path.Combine(folder,"driver.log"),message+"\r\n"); }
    static AutomationElement Named(AutomationElement root,int pid,string name) {
        var matches=root.FindAll(TreeScope.Descendants,new AndCondition(
            new PropertyCondition(AutomationElement.NameProperty,name),
            new PropertyCondition(AutomationElement.ProcessIdProperty,pid)));
        foreach(AutomationElement item in matches) {
            var info=item.Current;
            Log(name+" "+info.ClassName+" "+info.AutomationId+" enabled="+info.IsEnabled+" hidden="+info.IsOffscreen);
            if(info.FrameworkId=="WPF" && !info.IsOffscreen && info.IsEnabled &&
               (info.ClassName.Contains("Ribbon") || info.ControlType==ControlType.MenuItem)) return item;
        }
        return null;
    }
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,int cmd);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowExW(IntPtr parent,IntPtr after,string cls,string name);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,int msg,int wp,IntPtr lp);
    static int Metric(IntPtr h,string key) { return GetPropW(h,"Macdows.WindowStyler."+key+".v1").ToInt32(); }
    static IntPtr Dialog(int pid,IntPtr owner,string title) {
        for(int step=0;step<50;step++) {
            var h=IntPtr.Zero;
            while((h=FindWindowExW(IntPtr.Zero,h,null,title))!=IntPtr.Zero) {
                int actual;
                if(GetWindowThreadProcessId(h,out actual)==0 || actual!=pid || GetWindow(h,4)!=owner ||
                   !IsWindowVisible(h) || !IsWindowEnabled(h) || IsWindowEnabled(owner)) continue;
                var menu=GetMenu(h);
                if(Metric(h,"Adapter")==301 && Metric(h,"AttachTiming")==1 && GetMenuItemCount(menu)==2 &&
                   GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa3) {
                    Log("PASS "+title+" hwnd="+h+" owner="+owner+" disabled; synchronous 301 red then title");
                    return h;
                }
            }
            Thread.Sleep(40);
        }
        throw new InvalidOperationException("missing managed dialog "+title);
    }
    static void CloseSize(IntPtr h,IntPtr owner) {
        var menu=GetMenu(h);
        SendMessageW(h,0x211,0,IntPtr.Zero);
        SendMessageW(h,0x11f,unchecked((int)0x8000efa0),menu);
        SendMessageW(h,0x11f,unchecked((int)0xffff0000),IntPtr.Zero);
        SendMessageW(h,0x212,0,IntPtr.Zero);
        SendMessageW(h,0x111,0xefa0,IntPtr.Zero);
        for(int step=0;step<40 && !IsWindowEnabled(owner);step++) Thread.Sleep(40);
        if(IsWindowVisible(h) || !IsWindowEnabled(owner) || Metric(owner,"Adapter")!=258)
            throw new InvalidOperationException("owner did not return");
        Log("PASS size red restored 258 owner");
    }
    static void Message(AutomationElement root,int pid,IntPtr owner) {
        // Never invoke the primary split-button action. Open its menu only.
        var split=root.FindFirst(TreeScope.Descendants,new AndCondition(
            new PropertyCondition(AutomationElement.AutomationIdProperty,"Block"),
            new PropertyCondition(AutomationElement.ProcessIdProperty,pid)));
        object action;
        if(split==null) throw new InvalidOperationException("missing split");
        Log("menu "+split.Current.ClassName+" enabled="+split.Current.IsEnabled);
        if(split.Current.FrameworkId!="WPF" || split.Current.IsOffscreen ||
           !split.Current.IsEnabled || !split.TryGetCurrentPattern(ExpandCollapsePattern.Pattern,out action))
            throw new InvalidOperationException("cannot expand split");
        ((ExpandCollapsePattern)action).Expand();
        Thread.Sleep(250);
        var message=Named(root,pid,"设置消息");
        if(message==null) message=Named(AutomationElement.RootElement,pid,"设置消息");
        if(message==null || message.Current.AutomationId!="SetBlockMessage" ||
           !message.TryGetCurrentPattern(InvokePattern.Pattern,out action))
            throw new InvalidOperationException("message editor unavailable");
        ((InvokePattern)action).Invoke();
        Dialog(pid,owner,"设置被阻止的用户消息");
    }
    [MTAThread] static int Main(string[] args) {
        var desk=new StringBuilder(256);
        int n;
        if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desk,512,out n) ||
           !desk.ToString().StartsWith("WindowChanger-StartupTest-installed-")) return 1;
        var exe=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),
            @"Windows MultiPoint Server\WmsDashboard.exe");
        var start=new ProcessStartInfo(exe) { UseShellExecute=false,WorkingDirectory=folder };
        start.EnvironmentVariables["TMP"]=start.EnvironmentVariables["TEMP"]=folder;
        bool failed=false;
        using(var process=Process.Start(start)) {
            try {
                process.WaitForInputIdle(4000);
                for(int i=0;i<35 && !process.HasExited && process.MainWindowHandle==IntPtr.Zero;i++) {
                    Thread.Sleep(80); process.Refresh();
                }
                Thread.Sleep(550);
                var root=AutomationElement.FromHandle(process.MainWindowHandle);
                if(root.Current.ProcessId!=process.Id) return 2;
                Log("dashboard="+process.Id);
                if(args.Length==1 && args[0]=="--message") Message(root,process.Id,process.MainWindowHandle);
                else {
                    object action;
                    var size=Named(root,process.Id,"更改大小");
                    if(size==null || size.Current.AutomationId!="ChangeThumbnailSize" ||
                       !size.TryGetCurrentPattern(InvokePattern.Pattern,out action))
                        throw new InvalidOperationException("size dialog unavailable");
                    ((InvokePattern)action).Invoke();
                    var dialog=Dialog(process.Id,process.MainWindowHandle,"更改桌面大小");
                    if(args.Length==1 && args[0]=="--red") CloseSize(dialog,process.MainWindowHandle);
                }
            } catch(Exception e) { Log(e.ToString()); failed=true; }
            process.WaitForExit();
            Log("exit="+process.ExitCode);
            return failed ? 3 : process.ExitCode;
        }
    }
}
