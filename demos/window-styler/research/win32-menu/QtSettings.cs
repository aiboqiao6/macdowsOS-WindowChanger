using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;

// Only the private desktop and the test process launched here. No credentials,
// maintenance operation or settings change. Leave the reopened dialog for the
// outer controller's restoration snapshots.
static class QtSettings {
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32", CharSet=CharSet.Unicode)]
    static extern bool GetUserObjectInformationW(IntPtr desk,int index,StringBuilder value,int size,out int count);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,int cmd);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowExW(IntPtr parent,IntPtr after,string cls,string name);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string key);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,int msg,int wp,IntPtr lp);
    static void Log(string s) { File.AppendAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"driver.log"),s+"\r\n"); }
    static int Metric(IntPtr h,string key) { return GetPropW(h,"Macdows.WindowStyler."+key+".v1").ToInt32(); }
    static void Check(bool valid,string name) {
        if(!valid) throw new InvalidOperationException(name);
        Log("PASS "+name);
    }
    static IntPtr Title(IntPtr h) {
        var menu=GetMenu(h);
        Check(Metric(h,"Adapter")==301 && Metric(h,"AttachTiming")==1 && GetMenuItemCount(menu)==2 &&
              GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa3,"301 synchronous red then title "+h);
        return menu;
    }
    static IntPtr Open(int pid,IntPtr owner,int tab) {
        var root=AutomationElement.FromHandle(owner);
        Check(root.Current.ProcessId==pid && root.Current.ClassName=="MaintenanceGui","Qt wizard");
        var items=root.FindAll(TreeScope.Descendants,new PropertyCondition(AutomationElement.ClassNameProperty,"QPushButton"));
        AutomationElement button=null;
        foreach(AutomationElement item in items) {
            var info=item.Current;
            if(info.ProcessId!=pid || !info.IsEnabled || info.IsOffscreen) continue;
            var name=info.Name.Replace("&","").Trim().TrimEnd('.','…').Trim();
            Log("wizard button "+name);
            if(name=="Settings" || name=="设置" || name=="设置(S)") {
                if(button!=null) throw new InvalidOperationException("ambiguous settings");
                button=item;
            }
        }
        Check(button!=null,"settings action");
        ((InvokePattern)button.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        for(int step=0;step<65;step++) {
            IntPtr h=IntPtr.Zero;
            while((h=FindWindowExW(IntPtr.Zero,h,null,null))!=IntPtr.Zero) {
                int actual;
                if(GetWindowThreadProcessId(h,out actual)==0 || actual!=pid || h==owner || GetWindow(h,4)!=IntPtr.Zero ||
                   !IsWindowVisible(h) || !IsWindowEnabled(h) || IsWindowEnabled(owner) || Metric(h,"Adapter")!=301) continue;
                var dlg=AutomationElement.FromHandle(h);
                Log("independent "+dlg.Current.ClassName+" hwnd="+h+" wizard="+owner);
                if(dlg.Current.FrameworkId!="Qt" || dlg.Current.ClassName!="SettingsDialog") continue;
                var tabs=dlg.FindAll(TreeScope.Descendants,new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TabItem));
                Log("tab items "+tabs.Count);
                Check(tabs.Count>tab,"multiple pages");
                var item=(SelectionItemPattern)tabs[tab].GetCurrentPattern(SelectionItemPattern.Pattern);
                item.Select();
                Thread.Sleep(120);
                Check(item.Current.IsSelected,"settings page "+(tab+1));
                Title(h);
                return h;
            }
            Thread.Sleep(40);
        }
        throw new InvalidOperationException("missing independent settings dialog");
    }
    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,int msg,int wp,IntPtr lp);
    static void CloseSettings(IntPtr child,IntPtr owner,IntPtr mainMenu) {
        var menu=GetMenu(child);
        SendMessageW(child,0x211,0,IntPtr.Zero);
        SendMessageW(child,0x11f,unchecked((int)0x8000efa0),menu);
        SendMessageW(child,0x11f,unchecked((int)0xffff0000),IntPtr.Zero);
        SendMessageW(child,0x212,0,IntPtr.Zero);
        SendMessageW(child,0x111,0xefa0,IntPtr.Zero);
        for(int i=0;i<50 && (IsWindowVisible(child) || !IsWindowEnabled(owner));i++) Thread.Sleep(40);
        Check(!IsWindowVisible(child) && IsWindowEnabled(owner) && Title(owner)==mainMenu,"red returns to same wizard");
    }
    [MTAThread] static int Main(string[] args) {
        var desk=new StringBuilder(256);
        int n;
        if((args.Length!=1 && (args.Length!=2 || args[1]!="--exit-prompt")) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desk,512,out n) ||
           !desk.ToString().StartsWith("WindowChanger-StartupTest-installed-")) return 1;
        // The maintenance launcher can exit before its UI process starts.
        // Resolve the visible top-level on this private desktop by image.
        using(var launcher=Process.Start(new ProcessStartInfo(args[0]) {UseShellExecute=false})) {
            int pid=0;
            IntPtr owner=IntPtr.Zero;
            try {
                for(int i=0;i<80 && owner==IntPtr.Zero;i++) {
                    Thread.Sleep(50);
                    IntPtr h=IntPtr.Zero;
                    while((h=FindWindowExW(IntPtr.Zero,h,null,null))!=IntPtr.Zero) {
                        if(!IsWindowVisible(h) || GetWindow(h,4)!=IntPtr.Zero ||
                           GetWindowThreadProcessId(h,out pid)==0 || Metric(h,"Adapter")!=301) continue;
                        using(var ui=Process.GetProcessById(pid)) {
                            Log("window process "+pid+" "+ui.MainModule.FileName);
                            if(!String.Equals(ui.MainModule.FileName,args[0],StringComparison.OrdinalIgnoreCase)) continue;
                        }
                        owner=h;
                        break;
                    }
                }
                Check(owner!=IntPtr.Zero,"original UI process");
                Thread.Sleep(350);
                var mainMenu=Title(owner);
                var child=Open(pid,owner,1);
                var menu=GetMenu(child);
                SendMessageW(owner,0x31a,0,IntPtr.Zero);
                SendMessageW(child,0x31a,0,IntPtr.Zero);
                Check(Title(child)==menu && Title(owner)==mainMenu && !IsWindowEnabled(owner),"theme keeps both menus and wizard disabled");
                CloseSettings(child,owner,mainMenu);
                if(args.Length==2) {
                    PostMessageW(owner,0x10,0,IntPtr.Zero);
                    for(int i=0;i<50;i++) {
                        Thread.Sleep(40);
                        IntPtr next=IntPtr.Zero;
                        while((next=FindWindowExW(IntPtr.Zero,next,null,null))!=IntPtr.Zero) {
                            int actual;
                            if(next==owner || !IsWindowVisible(next) ||
                               GetWindowThreadProcessId(next,out actual)==0 || actual!=pid) continue;
                            var extra=AutomationElement.FromHandle(next);
                            if(extra.Current.FrameworkId!="Qt") continue;
                            Log("exit prompt "+next+" "+extra.Current.ClassName+" native owner="+GetWindow(next,4)+" adapter="+Metric(next,"Adapter"));
                            foreach(AutomationElement key in extra.FindAll(TreeScope.Descendants,new PropertyCondition(AutomationElement.ClassNameProperty,"QPushButton")))
                                Log("exit action "+key.Current.Name);
                            i=50;
                            break;
                        }
                    }
                } else {
                    Open(pid,owner,2);
                    Log("PASS settings reopened");
                }
            } catch(Exception e) { Log(e.ToString()); return 3; }
            using(var ui=Process.GetProcessById(pid)) {
                ui.WaitForExit();
                Log("wizard exit "+ui.ExitCode);
            }
            return 0;
        }
    }
}
