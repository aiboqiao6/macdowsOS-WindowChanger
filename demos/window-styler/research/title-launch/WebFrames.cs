using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

// Build together with title-launch.cs and run on a private test desktop.
internal static class WebFrames {
    const string Frame="Chrome_WidgetWin_0", Proxy="Chrome_RenderWidgetHostHWND";
    static readonly IntPtr None=IntPtr.Zero;
    delegate IntPtr Procedure(IntPtr h,uint msg,IntPtr w,IntPtr l);
    static readonly Procedure proc=Dispatch;
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct ClassInfo {
        public uint style;
        public Procedure callback;
        public int first,second;
        public IntPtr instance,icon,cursor,brush;
        public string menu,name;
    }
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr GetModuleHandle(string path);
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(IntPtr h,int n,StringBuilder text,int bytes,out int used);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern ushort RegisterClass(ref ClassInfo data);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr DefWindowProc(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr CreateWindowEx(uint ex,string cls,string title,uint style,int x,int y,int width,int height,IntPtr owner,IntPtr menu,IntPtr module,IntPtr data);
    [DllImport("user32")] static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32")] static extern bool EnableWindow(IntPtr h,bool enabled);
    static IntPtr Dispatch(IntPtr h,uint msg,IntPtr w,IntPtr l) {
        if (msg==0x83) return None;
        return DefWindowProc(h,msg,w,l);
    }
    static IntPtr Make(IntPtr parent,bool view=false,int width=400,uint ex=0) {
        uint style=view ? 0x50000000u : (parent==None ? 0x16c70000u : 0x94000000u);
        var h=CreateWindowEx(ex,view ? Proxy : Frame,"",style,0,0,width,320,parent,None,GetModuleHandle(null),None);
        if (h==None) throw new Exception("CreateWindowEx");
        return h;
    }
    static int id=Process.GetCurrentProcess().Id;
    static void Test(IntPtr main,IntPtr expected,string name) {
        if (TitleLaunch.StartupDialog(main,id)!=expected) throw new Exception(name);
        Console.WriteLine("PASS "+name);
    }
    static int Main() {
        var s=new StringBuilder(256);int used;
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,s,512,out used) ||
            !s.ToString().StartsWith("WindowChanger-StartupTest-")) return 6;
        foreach (string name in new[]{Frame,Proxy}) {
            var cls=new ClassInfo {name=name,callback=proc,instance=GetModuleHandle(null)};
            if (RegisterClass(ref cls)==0) return 7;
        }
        var main=Make(None);
        var other=Make(None);
        var child=Make(main);
        Make(other,true);
        Make(main,true);
        Test(main,None,"missing proxy");
        var partial=Make(child,true,310);
        Test(main,None,"partial proxy");
        DestroyWindow(partial);
        Make(child,true);
        Test(main,child,"unique full renderer");
        Test(other,None,"different owner");
        if (TitleLaunch.StartupDialog(main,id+1)!=None) return 8;
        Console.WriteLine("PASS different process");
        var proxy=Make(child,true);
        Test(main,None,"duplicate proxies");
        DestroyWindow(proxy);
        var sibling=Make(main);
        Make(sibling,true);
        Test(main,None,"ambiguous owned prompts");
        DestroyWindow(sibling);
        EnableWindow(child,false);
        Test(main,None,"disabled child");
        EnableWindow(child,true);
        Test(main,child,"reenabled child");
        DestroyWindow(child);
        var tool=Make(main,false,400,0x80);
        Make(tool,true);
        Test(main,None,"tool window");
        DestroyWindow(tool);
        using (var ready=new System.Threading.ManualResetEvent(false))
        using (var done=new System.Threading.ManualResetEvent(false)) {
            var worker=new System.Threading.Thread(delegate() {
                var remote=Make(main);
                Make(remote,true);
                ready.Set();
                done.WaitOne();
                DestroyWindow(remote);
            });
            worker.Start();
            while (!ready.WaitOne(10)) System.Windows.Forms.Application.DoEvents();
            try { Test(main,None,"different UI thread"); }
            finally { done.Set(); }
            while (!worker.Join(10)) System.Windows.Forms.Application.DoEvents();
        }
        DestroyWindow(main);
        DestroyWindow(other);
        return 0;
    }
}
