using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// Local adapter ABI test for an ordinary, resizable WinForms body.
// Use IsolatedDesktopRunner --inactive and pass the absolute menu DLL path.
class SizingBody : Form {
    [StructLayout(LayoutKind.Sequential)]
    struct Context { public int size, abi; public IntPtr window, owner, id; }
    delegate uint Attach(ref Context context);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr RemoveProp(IntPtr h,string key);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr value);
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string file,IntPtr handle,uint flags);
    [DllImport("kernel32",CharSet=CharSet.Ansi,ExactSpelling=true)] static extern IntPtr GetProcAddress(IntPtr lib,string name);
    static void Require(bool ok,string name) {
        if(!ok) throw new Exception(name);
        Console.WriteLine("PASS "+name);
    }
    Rectangle Body() { return RectangleToScreen(ClientRectangle); }
    int Hit(Point pt) {
        return (int)SendMessageW(Handle,132,IntPtr.Zero,(IntPtr)((pt.X&65535)|(pt.Y<<16)));
    }
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr bar,uint pos,uint flags);
    void Check(IntPtr owner,Attach attach,int variant=0) {
        var h=Handle;
        var rect=Bounds;
        var before=Body();
        var label=Controls[0].PointToScreen(Point.Empty);
        var old=new System.Collections.Generic.Dictionary<int,Point>();
        for(int x=rect.Right-1;x>=rect.Left;x--) {
            var pt=new Point(x,(rect.Top+before.Top)/2);
            int code=Hit(pt);
            if(code==8 || code==9 || code==20) old[code]=pt;
        }
        var ctx=new Context {size=Marshal.SizeOf(typeof(Context)),abi=65536,window=h,owner=owner,id=(IntPtr)301};
        const string key="Macdows.WindowStyler.Request.v1";
        Require(SetProp(h,key,owner),"request");
        uint result;
        try { result=attach(ref ctx); } finally { RemoveProp(h,key); }
        if(variant>1) {
            Require(result==50 && rect==Bounds && before==Body() && GetMenu(h)==IntPtr.Zero,"reject ambiguous group "+variant+" status "+result);
            return;
        }
        Require(result==0,"attach "+result);
        Application.DoEvents();
        Console.WriteLine("before={0} after={1} hits={2}",before,Body(),old.Count);
        Require(rect==Bounds && before==Body() && Controls[0].PointToScreen(Point.Empty)==label,"body and control origin");
        Require(old.Count==(variant==0?3:1) && old.ContainsKey(20),"original controls");
        if(variant==1) {
            var bar=GetMenu(h);
            for(uint i=0;i<3;i++) {
                uint state=GetMenuState(bar,i,1024);
                Require(state!=uint.MaxValue && ((state&3)==0)==(i==0),"only close enabled "+i);
            }
        }
        foreach(var pt in old.Values) {
            int hit=Hit(pt);
            Require(hit!=8 && hit!=9 && hit!=20,"retired original position");
        }
        Width+=80; Height+=40; Application.DoEvents();
        Require(Body()==new Rectangle(before.Location,new Size(before.Width+80,before.Height+40)),"resize");
        Bounds=rect; Application.DoEvents();
        Require(before==Body(),"return to initial size");
        var reply=SendMessageW(h,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,IntPtr.Zero);
        Application.DoEvents();
        Require(reply==(IntPtr)0x4D414357 && before==Body() && rect==Bounds,"detach");
    }
    [STAThread] static int Main(string[] args) {
        try {
            if(args.Length>1 && args[1]=="pm") Require(SetProcessDpiAwarenessContext((IntPtr)(-4)),"per-monitor DPI");
            var lib=LoadLibraryEx(args[0],IntPtr.Zero,0x1100);
            var attach=(Attach)Marshal.GetDelegateForFunctionPointer(GetProcAddress(lib,IntPtr.Size==4 ? "_MacdowsTitleLayoutAttachV1@4" : "MacdowsTitleLayoutAttachV1"),typeof(Attach));
            using(var controller=new Form())
            using(var f=new SizingBody { Text="Sizing body",Width=620,Height=340 }) {
                f.Controls.Add(new Label {Text="Options",Left=20,Top=20});
                f.Controls.Add(new Button {Text="Apply",Left=20,Top=70});
                f.Show(); Application.DoEvents();
                f.Check(controller.Handle,attach);
            }
            // A field group with illustrations is eligible only when the
            // rest of the form is labels and the group has a single editor.
            using(var controller=new Form())
            for(int variant=1;variant<=5;variant++)
            using(var f=new SizingBody { Text="Group",Width=400,Height=280,MinimizeBox=false,MaximizeBox=false }) {
                var group=new GroupBox {Left=8,Top=8,Width=260,Height=156};
                group.Controls.Add(new PictureBox {Left=8,Top=18,Width=30,Height=20,TabStop=variant==2});
                group.Controls.Add(new TextBox {Left=40,Top=18});
                group.Controls.Add(new Button {Left=40,Top=54,Text="Edit"});
                if(variant!=5) group.Controls.Add(new Button {Left=40,Top=90,Text="Reset"});
                if(variant==3) group.Controls.Add(new TextBox {Left=150,Top=18});
                if(variant==4) f.Controls.Add(new TextBox {Left=8,Top=192});
                f.Controls.Add(group);
                f.Controls.Add(new LinkLabel {Text="Details",Left=8,Top=166});
                f.Show(); Application.DoEvents();
                f.Check(controller.Handle,attach,variant);
            }
            return 0;
        } catch(Exception e) { Console.WriteLine(e); return 1; }
    }
}
