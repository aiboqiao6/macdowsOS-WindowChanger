using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Runs only on IsolatedDesktopRunner's inactive desktop, with a real shell
// launch and two distinct HWNDs owned by the same fixture process.
internal static class LaunchFrames {
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr mode);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern bool GetUserObjectInformation(IntPtr h, int index, StringBuilder data, int size, out int needed);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr h,IntPtr menu,uint index,out Rect rect);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu,int pos);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h,out Rect r);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,uint attribute,out Rect r,int cb);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int l,t,r,b;}
    static readonly string root=AppDomain.CurrentDomain.BaseDirectory;
    static readonly Stopwatch watch=Stopwatch.StartNew();
    static readonly string log=Path.Combine(root,"frames.log");
    static void Write(string line) { File.AppendAllText(log,watch.ElapsedMilliseconds+" "+line+Environment.NewLine); }
    static long Adapter(IntPtr h) {return GetProp(h,"Macdows.WindowStyler.Adapter.v1").ToInt64();}
    static void Sample(Form f,string stage) {
        IntPtr h=f.Handle;
        Rect bounds;
        GetWindowRect(h,out bounds);
        Rect visible;
        int hr=DwmGetWindowAttribute(h,9,out visible,Marshal.SizeOf(typeof(Rect)));
        string edge=hr==0 ? visible.l+","+visible.t+","+visible.r+","+visible.b : "unavailable";
        var menu=GetMenu(h);
        Write(stage+" hwnd="+h+" adapter="+Adapter(h)+" lease="+
              (GetProp(h,"Macdows.WindowStyler.OwnerLease.v1")!=IntPtr.Zero)+
              " dpi="+GetDpiForWindow(h)+" outer="+bounds.l+","+bounds.t+","+bounds.r+","+bounds.b+
              " client="+f.ClientSize.Width+","+f.ClientSize.Height+" menu="+GetMenuItemCount(menu)+
              " visible="+edge+" foreground="+GetForegroundWindow());
        for (int i=0;i<GetMenuItemCount(menu) && i<8;i++) {
            Rect r;
            if (GetMenuItemRect(h,menu,(uint)i,out r)) Write("cell="+i+" cmd="+GetMenuItemID(menu,i)+
                " bounds="+r.l+","+r.t+","+r.r+","+r.b);
        }
    }
    sealed class BackgroundFrame : Form {
        protected override bool ShowWithoutActivation { get { return true; } }
    }
    [STAThread] static int Main(string[] args) {
        var name=new StringBuilder(256);int needed;
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,name,512,out needed) ||
            !name.ToString().StartsWith("WindowChanger-StartupTest-")) return 11;
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        Application.EnableVisualStyles();
        bool reuse=File.Exists(Path.Combine(root,"reuse.flag"));
        string signal=Path.Combine(root,"request.flag");
        if (reuse && args.Length==0) {
            File.WriteAllText(signal,"new window");
            return 0;
        }
        if (reuse) watch.Restart();
        var splash=reuse ? new Form { Text="Previous main frame",Width=640,Height=320 } : new Form {Text="Title launch fixture",Width=420,Height=180,FormBorderStyle=FormBorderStyle.None};
        Form main=reuse ? new BackgroundFrame() : new Form();
        main.Text="Native title and menu";
        main.Width=1000;
        main.Height=550;
        if (File.Exists(Path.Combine(root,"mirror.flag"))) {
            main.RightToLeft=RightToLeft.Yes;
            main.RightToLeftLayout=true;
        }
        main.Menu=new MainMenu(new MenuItem[] {
            new MenuItem("&File",new MenuItem[]{new MenuItem("Close test")}),
            new MenuItem("&View",new MenuItem[]{new MenuItem("Sample")})});
        if (reuse) splash.Menu=new MainMenu(new MenuItem[] {new MenuItem("&Previous")});
        splash.Show();
        Sample(splash,"splash");
        var timer=new Timer {Interval=100};
        bool shown=false, attached=false;
        timer.Tick+=delegate {
            if(!shown && (reuse ? File.Exists(signal) : watch.ElapsedMilliseconds>2100)) {
                Sample(splash,"declined");
                if (!reuse) splash.Close();
                main.Show();
                Sample(main,"presented");
                shown=true;
            }
            if(shown && !attached && Adapter(main.Handle)!=0) {
                attached=true;
                Sample(main,"attached");
            }
            if((attached && watch.ElapsedMilliseconds>5600) || watch.ElapsedMilliseconds>12000) {
                timer.Stop();
                if (reuse) {Sample(splash,"previous");splash.Close();}
                Sample(main,"last");main.Close();Application.ExitThread();
            }
        };
        timer.Start();
        Application.Run();
        Write("finished");
        return attached?0:1;
    }
}
