using System;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Load the two public entry points in the test process. This fixture only
// creates, paints and reads its own fixed form on an inactive desktop.
sealed class PrintRim : Form
{
    [StructLayout(LayoutKind.Sequential)]
    struct Context { public int size, abi; public IntPtr window, owner, id; }
    [StructLayout(LayoutKind.Sequential)]
    struct Rect { public int left, top, right, bottom; }
    delegate uint Attach(ref Context context);
    delegate int ColorWrite(IntPtr h, int attr, ref int value, int size);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr RemoveProp(IntPtr h,string key);
    [DllImport("gdi32")] static extern bool GdiFlush();
    [DllImport("dwmapi")] static extern int DwmFlush();
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
    [DllImport("user32")] static extern IntPtr GetWindowDC(IntPtr h);
    [DllImport("user32")] static extern int ReleaseDC(IntPtr h,IntPtr dc);
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(IntPtr h,int key,StringBuilder s,int size,out int n);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string file,IntPtr handle,uint flags);
    [DllImport("kernel32",CharSet=CharSet.Ansi,ExactSpelling=true)] static extern IntPtr GetProcAddress(IntPtr m,string name);
    [DllImport("gdi32")] static extern bool BitBlt(IntPtr d,int x,int y,int w,int h,IntPtr s,int sx,int sy,uint op);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Rect r,int size);
    [DllImport("dwmapi")] static extern int DwmSetWindowAttribute(IntPtr h,int key,ref int r,int size);
    static readonly uint palette=RegisterWindowMessage("WindowChanger.Caption.Palette.v1");
    static ColorWrite write;
    static Attach attach;
    int notices;
    protected override void WndProc(ref Message m) {
        if (m.Msg==palette) ++notices;
        base.WndProc(ref m);
    }
    static void Require(bool result,string label) {
        Console.WriteLine((result?"PASS ":"FAIL ")+label);
        if (!result) Environment.Exit(4);
    }
    void Set(int attr, int value) {
        Require(write(Handle,attr,ref value,4)==0,"DWM attribute "+attr+" value "+value.ToString("x"));
    }
    void Images(string stage) {
        Application.DoEvents();
        // The compositor animates immersive theme changes even on an inactive desktop.
        if (stage=="dark" || stage=="light") {
            System.Threading.Thread.Sleep(450);
            Application.DoEvents();
        }
        Refresh();
        // PrintWindow can return a pre-attach redirected surface. Publish
        // the completed GDI work before comparing DWM and WM_PRINT output.
        Require(GdiFlush() && DwmFlush()==0,"compositor fence");
        foreach (string mode in new[]{"direct","full","message"}) {
            using (var image=new Bitmap(Width,Height)) {
                using (var g=Graphics.FromImage(image)) {
                    g.Clear(Color.Magenta);
                    IntPtr dc=g.GetHdc();
                    try {
                        if (mode=="direct") {
                            var src=GetWindowDC(Handle);
                            try { Require(src!=IntPtr.Zero && BitBlt(dc,0,0,Width,Height,src,0,0,0xcc0020),"window DC"); }
                            finally { if (src!=IntPtr.Zero) ReleaseDC(Handle,src); }
                        } else if (mode=="full") Require(PrintWindow(Handle,dc,2),"full window");
                        else SendMessageW(Handle,0x317,dc,(IntPtr)0x1e);
                    } finally { g.ReleaseHdc(dc); }
                }
                image.Save(stage+"-"+mode+".png");
            }
        }
    }
    void Check(Form owner) {
        var h=Handle;
        var c=new Context {size=Marshal.SizeOf(typeof(Context)),abi=65536,window=h,owner=owner.Handle,id=(IntPtr)301};
        var ex=GetWindowLongW(h,-20);
        var client=ClientSize;
        Rect a,b;
        Require(DwmGetWindowAttribute(h,9,out a,16)==0 && a.right>a.left,"original visible frame");
        const string key="Macdows.WindowStyler.Request.v1";
        Require(SetProp(h,key,c.owner),"local request");
        var result=attach(ref c);
        RemoveProp(h,key);
        Require(result==0,"local attachment");
        Images("initial");
        Set(35,0x573520);
        Set(36,0x43edb0);
        Set(36,0x43edb0);
        Images("custom");
        Require(notices==1,"one notice for palette batch");
        Set(36,0x30a3fa);
        Images("text");
        Require(notices==2,"text-only update");
        Set(35,-1);
        Set(36,-1);
        Set(20,1);
        Images("dark");
        Require(notices==3,"single refresh for theme reset");
        Set(36,0x43edb0);
        Images("darktext");
        Require(notices==4,"custom foreground on default dark background");
        Set(36,-1);
        Set(20,0);
        Images("light");
        Set(20,0);
        Application.DoEvents();
        Require(notices==5,"unchanged light mode stays idle");
        Require(DwmGetWindowAttribute(h,9,out b,16)==0 && a.Equals(b) && client==ClientSize,"stable frame and client");
        var reply=SendMessageW(h,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),c.owner,IntPtr.Zero);
        Require(reply==(IntPtr)0x4D414357 && ex==GetWindowLongW(h,-20) && DwmGetWindowAttribute(h,9,out b,16)==0 &&
                a.Equals(b) && client==ClientSize,"restore style, frame and client");
        Close();
    }
    static IntPtr Method(string file,string symbol) {
        var module=LoadLibraryEx(Path.GetFullPath(file),IntPtr.Zero,0x1100);
        return GetProcAddress(module,symbol);
    }
    [STAThread] static int Main(string[] args) {
        int needed;
        var name=new StringBuilder(256);
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,name,512,out needed) ||
            !name.ToString().StartsWith("WindowChanger-StartupTest-")) return 11;
        SetProcessDpiAwarenessContext((IntPtr)(-4));
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        attach=(Attach)Marshal.GetDelegateForFunctionPointer(Method(args[0],"MacdowsTitleLayoutAttachV1"),typeof(Attach));
        write=(ColorWrite)Marshal.GetDelegateForFunctionPointer(Method(args[1],"CaptionSetWindowAttribute"),typeof(ColorWrite));
        using (var owner=new Form())
        using (var f=new PrintRim {Width=600,Height=320,Text="Existing title",FormBorderStyle=FormBorderStyle.FixedSingle,
                                   MaximizeBox=false,MinimizeBox=false,ShowInTaskbar=false}) {
            owner.Show();
            f.Controls.Add(new Label {Text="Options",Left=15,Top=15});
            f.Controls.Add(new Button {Text="Cancel",Left=15,Top=60});
            int on=1;
            DwmSetWindowAttribute(f.Handle,3,ref on,4);
            f.Set(35,0x91c8ed);
            f.Shown+=delegate { f.BeginInvoke(new Action(delegate { f.Check(owner); })); };
            f.ShowDialog(owner);
        }
        return 0;
    }
}
