// Only opens the generated blank resource on the runner's private desktop.
using System;
using Accessibility;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Resources;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

partial class CheckDocument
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
    [DllImport("user32")] static extern bool GetClientRect(IntPtr h,out Bounds rect);
    [DllImport("user32")] static extern bool ClientToScreen(IntPtr h,ref Point point);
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
        do {if(predicate()) return true;Thread.Sleep(40);} while(clock.ElapsedMilliseconds<5500);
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
    static void Blank(string file)
    {
        using(var writer=new ResXResourceWriter(file)){
            writer.AddResource(">>$this.Name","BlankForm");
            writer.AddResource(">>$this.Type",typeof(Form).AssemblyQualifiedName);
            writer.AddResource("$this.Text","Blank form");
            writer.AddResource("$this.ClientSize",new Size(280,160));
        }
    }
    static Process Start(string file,string args)
    {
        return Process.Start(new ProcessStartInfo(file,args) {UseShellExecute=false,CreateNoWindow=true});
    }
    [DllImport("user32")] static extern bool ScreenToClient(IntPtr h,ref Point p);
    [DllImport("user32")] static extern IntPtr ChildWindowFromPointEx(IntPtr h,Point at,uint flags);
    static IntPtr Click(Process p,IntPtr main,int role)
    {
        var screen=new Point((int)Send(p,main,Diag,16,role),(int)Send(p,main,Diag,17,role));
        IntPtr next=main;
        for(int depth=0;depth<2;depth++){
            var pt=screen;
            Check(ScreenToClient(next,ref pt),"read native menu hit");
            next=ChildWindowFromPointEx(next,pt,7);
            Check(Own(p,next) && IsWindowVisible(next),"visible native child");
        }
        Bounds row,group;
        var local=screen;
        Check(GetParent(GetParent(next))==main && ScreenToClient(next,ref local) &&
            TypeOf(next).StartsWith("WindowsForms10.Window."),"hit the hosted ToolStrip");
        GetWindowRect(GetParent(next),out row);
        GetWindowRect(next,out group);
        Console.WriteLine("role={0} row={1},{2},{3},{4} group={5},{6},{7},{8} target={9},{10}",
            role,row.left,row.top,row.right,row.bottom,group.left,group.top,group.right,group.bottom,screen.X,screen.Y);
        Check(row.left==group.left && group.right<=row.right && group.top>=row.top && group.bottom<=row.bottom &&
            screen.X>=group.left && screen.X<group.right && screen.Y>=group.top && screen.Y<group.bottom,"physical left of original menu row");
        int point=local.X|(local.Y<<16);
        Send(p,next,0x200,0,point);
        Send(p,next,0x201,1,point);
        Send(p,next,0x202,0,point);
        return next;
    }
    static bool FillsClient(IntPtr client,IntPtr child)
    {
        Bounds a,b;
        Point origin=new Point(),body=new Point();
        return GetClientRect(client,out a) && GetClientRect(child,out b) &&
            ClientToScreen(client,ref origin) && ClientToScreen(child,ref body) &&
            origin==body && a.right==b.right && a.bottom==b.bottom;
    }
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr h,uint id,ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)]out IAccessible accessible);

    // Resolve the live, visible ToolStrip item in the target frame. Only
    // this private test reads the item's location to send mouse messages.
    static void ClickDocked(Process p,IntPtr frame,int role)
    {
        var expected=(GetWindowLongW(frame,-20)&0x40)!=0 && role==0?"Close document":
            new[]{"Close window","Minimize window","Maximize or restore window"}[role];
        var local=new Point();
        var target=Find(p,frame,delegate(IntPtr h) {
            if(GetParent(h)!=frame || !IsWindowVisible(h) || !TypeOf(h).StartsWith("WindowsForms10.Window.")) return false;
            IAccessible bar;
            var iid=typeof(IAccessible).GUID;
            if(AccessibleObjectFromWindow(h,0xfffffffc,ref iid,out bar)!=0 || bar==null ||
                Convert.ToInt32(bar.get_accRole(0))!=22 || bar.accChildCount<3) return false;
            var item=bar.get_accChild(role+1) as IAccessible;
            if(item==null || item.get_accName(0)!=expected || (Convert.ToInt32(item.get_accState(0))&0x18001)!=0) return false;
            int x,y,width,height;
            item.accLocation(out x,out y,out width,out height,0);
            local=new Point(x+width/2,y+height/2);
            var origin=new Point();
            if(!ClientToScreen(frame,ref origin) || !ScreenToClient(h,ref local)) return false;
            Console.WriteLine("command={0} left={1} ownerLeft={2}",expected,x,origin.X);
            return width>0 && height>0 && (role!=0 || x==origin.X) && ChildWindowFromPointEx(frame,
                new Point(x+width/2-origin.X,y+height/2-origin.Y),7)==h;
        });
        Check(target!=Zero && Own(p,frame) && GetParent(target)==frame,"live docked item "+expected);
        int point=local.X|(local.Y<<16);
        Send(p,target,0x200,0,point);
        Send(p,target,0x201,1,point);
        Send(p,target,0x202,0,point);
    }

    static void TestLights(Process p,IntPtr main,IntPtr child,Process controller,IntPtr control,bool docked)
    {
        Func<bool> frame=()=>GetPropW(main,Prop+"Adapter.v1").ToInt64()==283 &&
            GetPropW(main,Prop+"Owner.v1")!=Zero && GetPropW(main,Prop+"Inline.v4").ToInt64()==22 &&
            GetPropW(main,Prop+"OriginalTitle.v1")==Zero && (GetWindowLongW(main,-16)&0xc00000)==0x800000;
        Func<bool> active=()=>Send(p,main,Diag,16,0)!=Send(p,main,Diag,16,2) &&
            Send(p,main,Diag,9,0)>0 &&
            Send(p,main,Diag,10,0)>0 && Send(p,main,Diag,7,0)==0 &&
            Send(p,main,Diag,12,0)==0 && Send(p,main,Diag,15,0)==0;
        bool attached=Until(active);
        Console.WriteLine("adapter={0} timing={1} sync={2} frame={3} width={4} controller={5}",
            GetPropW(main,Prop+"Adapter.v1"),GetPropW(main,Prop+"AttachTiming.v1"),
            GetPropW(main,Prop+"Startup.Synchronous.v1"),GetPropW(main,Prop+"OriginalTitle.v1"),
            Send(p,main,Diag,9,0),Send(controller,control,Test,8,0));
        Print(main);
        Check(attached && frame(),"controller replaced the frame and merged document controls independently");
        int style=GetWindowLongW(main,-16);
        var client=GetParent(child);
        Check(TypeOf(client).StartsWith("WindowsForms10.MDICLIENT") && GetParent(client)==main,"framework MDI client");
        var group=Click(p,main,2);
        Check(Until(()=>Own(p,child) && !IsZoomed(child) && !IsIconic(child) && !active()),
            "green restores only the document");
        Print(child);
        Find(p,child,delegate(IntPtr c){if(GetParent(c)==child) Print(c);return false;});
        Check(frame() && (GetWindowLongW(child,-16)&0xc00000)==0x800000,
            "restored child replaces its own system caption");
        if(docked) {
            bool zoom=IsZoomed(main);
            ClickDocked(p,main,2);
            Check(Until(()=>IsZoomed(main)!=zoom && Own(p,child) && !IsZoomed(child)),"green changes only the main frame");
            ClickDocked(p,main,2);
            Check(Until(()=>IsZoomed(main)==zoom && !IsZoomed(child)),"main frame restored");
            ClickDocked(p,child,0);
            Check(Until(()=>!IsWindow(child) && Own(p,main) && frame()),"ordinary document closes alone");
            ClickDocked(p,main,0);
            Check(p.WaitForExit(3500) && p.ExitCode==0,"main red closes blank editor");
            return;
        }
        Send(p,client,0x225,child.ToInt32(),0);
        Check(Until(()=>IsZoomed(child) && active() && FillsClient(client,child)),
            "maximizing remounts document commands and fills the MDI client");
        group=Click(p,main,1);
        Check(Until(()=>Own(p,child) && IsIconic(child) && !IsIconic(main) && !active()),
            "yellow minimizes only the document");
        Send(p,client,0x225,child.ToInt32(),0);
        Check(Until(()=>IsZoomed(child) && active()),"document reactivated");
        Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetPropW(main,Prop+"Owner.v1")==Zero &&
            GetPropW(main,Prop+"OriginalTitle.v1")==Zero && GetPropW(main,Prop+"Inline.v4")==Zero &&
            GetWindowLongW(main,-16)==(style|0xc00000) && !IsWindowVisible(group) && IsZoomed(child)),
            "restore-all releases the original document row and frame caption");
        Check(Send(controller,control,0x111,108,0)==0 && Until(()=>frame() && active()),"visible-window automatic handover");
        Click(p,main,0);
        Check(Until(()=>!IsWindow(child) && Own(p,main) && !active()) &&
            frame() && Send(p,main,Diag,9,0)>0 && GetWindowLongW(main,-16)==style && !IsIconic(main),"red closes only the document and leaves the frame intact");
    }
    static int Main(string[] args)
    {
        var desktop=new StringBuilder(255);
        int required;
        bool docked=args.Length==4 && args[3]=="--docked";
        if ((!docked && args.Length!=3) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desktop,
            desktop.Capacity*2,out required) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-") ||
            File.Exists(args[1])) return 2;
#if !CONFIG_EDITOR
        Blank(args[1]);
#endif
        string token="forms-document-"+Guid.NewGuid().ToString("N");
        IntPtr control=Zero;
        using(var controller=args[2]=="--inspect"?null:Start(args[2],"--background --desktop-startup --test-mode "+token))
        try
        {
        if(controller!=null)
            Check(Until(delegate{
                control=Find(controller,Zero,h=>GetPropW(h,"Macdows.WindowChanger.Primary.v3")!=Zero);
                return control!=Zero && Send(controller,control,Test,22,0)==1;
            }),"isolated startup watcher ready");
#if CONFIG_EDITOR
        using(var p=Start(args[0],""))
#else
        using(var p=Start(args[0],"\""+args[1]+"\""))
#endif
        {
            IntPtr main=Zero,child=Zero;
            try {
#if CONFIG_EDITOR
                TestConfig(p,ref main,controller,control);
#else
                bool ready=Until(delegate{
                    main=Find(p,Zero,h=>IsWindowVisible(h) && TypeOf(h).StartsWith("WindowsForms10.Window."));
                    if(main==Zero) return false;
                    child=Find(p,main,h=>(GetWindowLongW(h,-20)&0x40)!=0 && IsWindowVisible(h));
                    return child!=Zero && IsZoomed(child);
                });
                if(controller==null || !ready) Find(p,Zero,delegate(IntPtr h){
                    if(IsWindowVisible(h)){
                        Print(h);
                        Find(p,h,delegate(IntPtr c){if(GetParent(c)==h || c==child) Print(c);return false;});
                    }
                    return false;
                });
                Check(ready,"installed editor opened a maximized MDI document");
#if CULTURE_DIALOG
                TestCulture(p,main,child,controller,control,args[1]);
#else
                if(controller!=null) TestLights(p,main,child,controller,control,docked);
#endif
#endif
                return 0;
            } finally {
                if (Own(p,main)) Send(p,main,0x10,0,0);
                if(!p.WaitForExit(2000)) p.Kill();
                else Console.WriteLine("editor exit="+p.ExitCode);
            }
        }
        } catch(Exception error) {
            Console.WriteLine(error.Message);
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
