using System;
using System.Diagnostics;
using System.Windows.Automation;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

class CheckInstalled
{
    delegate bool Visitor(IntPtr h,IntPtr data);
    [DllImport("user32")] static extern bool EnumWindows(Visitor fn,IntPtr data);
    [DllImport("user32")] static extern bool EnumChildWindows(IntPtr h,Visitor fn,IntPtr data);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h,StringBuilder text,int length);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] static extern bool IsZoomed(IntPtr h);
    [DllImport("user32")] static extern bool IsIconic(IntPtr h);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int id);
    [DllImport("user32")] static extern IntPtr GetParent(IntPtr h);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h,out Bounds rect);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string key);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32")] static extern IntPtr SendMessageTimeoutW(IntPtr w,uint msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr result);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(IntPtr h,
        int index,StringBuilder data,int size,out int required);
    [StructLayout(LayoutKind.Sequential)] struct Bounds {public int left,top,right,bottom;}
    static readonly IntPtr Zero=IntPtr.Zero;
    static readonly uint Test=RegisterWindowMessageW("Macdows.WindowChanger.Test.v3");
    static readonly uint Diag=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
    const string Prop="Macdows.WindowStyler.";
    static bool Own(Process p, IntPtr h)
    {
        int pid;
        return h!=Zero && !p.HasExited && GetWindowThreadProcessId(h,out pid)!=0 && pid==p.Id;
    }
    static string TypeOf(IntPtr h)
    {
        var text=new StringBuilder(256);
        GetClassNameW(h,text,text.Capacity);
        return text.ToString();
    }
    static long Send(Process p,IntPtr h,uint msg,int a,int b)
    {
        IntPtr reply;
        if (!Own(p,h) || SendMessageTimeoutW(h,msg,(IntPtr)a,(IntPtr)b,2,2500,out reply)==Zero) return -1;
        return reply.ToInt64();
    }
    static void Check(bool ok,string text)
    {
        Console.WriteLine((ok?"PASS ":"FAIL ")+text);
        if(!ok) throw new InvalidOperationException(text);
    }
    static bool Until(Func<bool> predicate)
    {
        var clock=Stopwatch.StartNew();
        do {if(predicate()) return true;Thread.Sleep(40);} while(clock.ElapsedMilliseconds<12000);
        return false;
    }
    static IntPtr Find(Process p,IntPtr parent,Func<IntPtr,bool> match)
    {
        IntPtr found=Zero;
        Visitor visit=delegate(IntPtr h,IntPtr data) {
            if (Own(p,h) && match(h)) {found=h;return false;}
            return true;
        };
        if(parent==Zero)EnumWindows(visit,Zero);else EnumChildWindows(parent,visit,Zero);
        return found;
    }
    static void Print(IntPtr h)
    {
        Bounds b;
        GetWindowRect(h,out b);
        Console.WriteLine("{0:X} {1} parent={2:X} zoom={3} bounds={4},{5},{6},{7} style={8:X} ex={9:X}",
            h.ToInt64(),TypeOf(h),GetParent(h).ToInt64(),IsZoomed(h),b.left,b.top,b.right,b.bottom,
            GetWindowLongW(h,-16),GetWindowLongW(h,-20));
    }
    static Process Start(string file,string args)
    {
        return Process.Start(new ProcessStartInfo(file,args) {UseShellExecute=false,CreateNoWindow=true});
    }
    static AutomationElement[] Keys(IntPtr h)
    {
        var items=AutomationElement.FromHandle(h).FindAll(TreeScope.Descendants,
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button));
        var result=new AutomationElement[items.Count];
        items.CopyTo(result,0);
        foreach(var item in result)
            Console.WriteLine("key={0} id={1} enabled={2} rect={3}",item.Current.Name,item.Current.AutomationId,
                item.Current.IsEnabled,item.Current.BoundingRectangle);
        return result;
    }
    static void TestWindow(Process p, IntPtr main, Process controller,IntPtr control)
    {
        Print(main);
        foreach(ProcessModule m in p.Modules)
            if (m.ModuleName=="coreclr.dll" || m.ModuleName=="hostfxr.dll" || m.ModuleName.StartsWith("Macdows"))
                Console.WriteLine(m.ModuleName+" "+m.FileVersionInfo.FileVersion);
        if(controller!=null) {
            Console.WriteLine("adapter={0} timing={1} sync={2} width={3} height={4} shown={5} hit={6}",
                GetPropW(main,Prop+"Adapter.v1"),GetPropW(main,Prop+"AttachTiming.v1"),
                GetPropW(main,Prop+"Startup.Synchronous.v1"),Send(p,main,Diag,9,0),Send(p,main,Diag,10,0),
                Send(p,main,Diag,12,0),Send(p,main,Diag,15,0));
        }
        Keys(main);
    }
    static int Main(string[] args)
    {
        var desktop=new StringBuilder(255);
        int required;
        if ((args.Length!=2 && args.Length!=3) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desktop,
            desktop.Capacity*2,out required) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-"))
            return 2;
        string token="wpf-group-"+Guid.NewGuid().ToString("N");
        IntPtr control=Zero;
        using(var controller=args[1]=="--inspect"?null:Start(args[1],"--background --desktop-startup --test-mode "+token))
        try
        {
            if(controller!=null)
                Check(Until(delegate {
                    control=Find(controller,Zero,h=>GetPropW(h,"Macdows.WindowChanger.Primary.v3")!=Zero);
                    return control!=Zero && Send(controller,control,Test,22,0)==1;
                }),"private controller ready");
            bool fixture=args.Length==3;
            using(var p=Start(args[0],fixture?"--first \""+args[2]+"\"":""))
            {
                IntPtr main=Zero;
                try {
                    Check(Until(delegate {
                        main=Find(p,Zero,h=>IsWindowVisible(h) && TypeOf(h).StartsWith("HwndWrapper["));
                        return main!=Zero;
                    }),fixture?"WPF control host":"installed WPF window");
                    if (!fixture) p.WaitForInputIdle(3000);
                    if (fixture)
                        Check(Until(()=>GetPropW(main,Prop+"Sample.FirstVisiblePaint")!=Zero),"first render observed");
                    TestWindow(p,main,controller,control);
                    // Inspect the component's own peers without starting an adapter.
                    if (fixture && controller!=null)
                    {
                        Check(GetPropW(main,Prop+"Sample.FirstVisiblePaint").ToInt32()==2,"first render at left edge");
                        Check(GetPropW(main,Prop+"Adapter.v1").ToInt32()==258 && Send(p,main,Diag,9,0)>0 &&
                              Send(p,main,Diag,10,0)>0 && Send(p,main,Diag,12,0)==0 && Send(p,main,Diag,15,0)==0,
                              "automatic adapter and originals suppressed");
                    }
                    return 0;
                } finally {
                    if(Own(p,main)) Send(p,main,0x10,0,0);
                    if(!p.WaitForExit(3000)) { p.Kill(); throw new Exception("Installed window did not exit"); }
                    Check(p.ExitCode==0,"window exit="+p.ExitCode);
                }
            }
        } catch(Exception error) {
            Console.WriteLine(error);
            return 1;
        } finally {
            if(controller!=null){
                if(Own(controller,control)) Send(controller,control,Test,9,0);
                if(!controller.WaitForExit(3000))controller.Kill();
                else Console.WriteLine("controller exit="+controller.ExitCode);
                Microsoft.Win32.Registry.CurrentUser.DeleteSubKey(@"Software\macdowsOS\WindowChanger\Tests\"+token,false);
            }
        }
    }
}
