using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Diagnostics;
using System.Security.Principal;
using System.IO;

class PanelMotion : Form {
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr dpi);
    [DllImport("user32")] static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string s);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr GetWindowDC(IntPtr h);
    [DllImport("user32")] static extern int ReleaseDC(IntPtr h,IntPtr dc);
    [DllImport("gdi32")] static extern uint GetPixel(IntPtr dc,int x,int y);
    [DllImport("dwmapi")] static extern int DwmFlush();
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int attr,out Box b,int len);
    [StructLayout(LayoutKind.Sequential)] struct Box { public int l,t,r,b; }
    static readonly string log=Path.ChangeExtension(Application.ExecutablePath,"log");
    static void Write(string msg){File.AppendAllText(log,msg+Environment.NewLine);}
    static void Test(bool ok,string msg){Write((ok?"PASS ":"FAIL ")+msg);if(!ok)throw new Exception(msg);}
    readonly Timer timer=new Timer{Interval=200};
    readonly Panel pane=new Panel{Bounds=new Rectangle(16,48,600,210)};
    readonly Button action=new Button{Text="Action",Bounds=new Rectangle(6,8,150,40)};
    readonly Label label=new Label{Text="Content",Location=new Point(8,58)};
    readonly Stopwatch elapsed=new Stopwatch();
    long Prop(string n){return GetProp(Handle,"Macdows.WindowStyler."+n+".v1").ToInt64();}
    int Metric(int k,int i){return (int)SendMessageW(Handle,RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1"),(IntPtr)k,(IntPtr)i);}
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetSystemMenu(IntPtr h,bool reset);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    void State(string tag){
        var m=GetSystemMenu(Handle,false);var bar=GetMenu(Handle);
        Write(tag+" style="+GetWindowLongW(Handle,-16).ToString("X")+" sys="+m+" max="+GetMenuState(m,0xf030,0)+" restore="+GetMenuState(m,0xf120,0)+" green="+GetMenuState(bar,0xefa2,0));
    }
    [DllImport("user32")] static extern uint EnableMenuItem(IntPtr menu,uint id,uint flags);
    readonly bool isolated=Path.GetFileNameWithoutExtension(Application.ExecutablePath)=="IsolatedMotion";
    long lease;
    Rectangle outer,client,body;
    int stage,clicks;
    bool done;
    Point center;
    IntPtr Pack(Point p){return (IntPtr)((p.X&65535)|(p.Y<<16));}
    int Hit(Point p){return (int)SendMessageW(Handle,132,IntPtr.Zero,Pack(p));}
    void Probe(string state){
        DwmFlush();State(state);
        Box b;
        Test(DwmGetWindowAttribute(Handle,9,out b,16)==0 && lease!=0 && Prop("OwnerLease")==lease && Prop("Adapter")==283,state+" lease");
        Test(Metric(13,0)==23 && Metric(12,0)==0 && Metric(15,0)==0,state+" stock delegated menu");
        var menu=GetMenu(Handle);
        Test((GetMenuState(menu,0xefa2,0)&3)==0,state+" green available");
        var dc=GetWindowDC(Handle);
        int[] expected={0x575fff,0x2ebdff,0x40c828};
        try{
            for(int i=0;i<3;i++){
                int x=Metric(16,i),y=Metric(17,i);
                int offset=(int)(((18+20*i)*GetDpiForWindow(Handle)+48)/96);
                uint rgb=GetPixel(dc,x-Left,y-Top);
                Write(state+" lamp="+i+" at="+(x-b.l)+","+(y-b.t)+" BGR="+rgb.ToString("X6"));
                Test(Math.Abs(x-b.l-offset)<=1 && y>=b.t && y<PointToScreen(Point.Empty).Y,state+" position "+i);
                if(!isolated)Test(rgb==expected[i],state+" color "+i);
                center=new Point((b.l+b.r)/2,y);
            }
        }finally{ReleaseDC(Handle,dc);}
        Test(Hit(center)==2,state+" drag target");
        Test(Controls.Count==1 && pane.Bounds==body && action.Visible && label.Visible,state+" body");
        action.PerformClick();Test(clicks==stage+1,state+" action");
    }
    void Toggle(){SendMessageW(Handle,0xa3,(IntPtr)2,Pack(center));}
    void Tick(object sender,EventArgs e){
        timer.Stop();
        try{
            if(stage==0){
                if(Prop("OwnerLease")==0 && elapsed.ElapsedMilliseconds<9500){timer.Start();return;}
                lease=Prop("OwnerLease");
                Test(outer==Bounds && client==RectangleToScreen(ClientRectangle),"unchanged origin");
                Probe("initial");
                Bounds=new Rectangle(Left-50,Top-25,Width+120,Height+60);
            } else if(stage==1){
                Test(RectangleToScreen(ClientRectangle)==new Rectangle(client.Left-50,client.Top-25,client.Width+120,client.Height+60),"client after resize");
                Probe("moved"); Toggle();
            } else if(stage==2){
                Test(WindowState==FormWindowState.Maximized,"double click zoom");
                Probe("zoom");Toggle();
            } else if(stage==3){
                Test(WindowState==FormWindowState.Normal,"double click restore");
                Probe("normal");Bounds=outer;
                WindowState=FormWindowState.Minimized;
            } else if(stage==4){
                Test(WindowState==FormWindowState.Minimized,"minimize");
                WindowState=FormWindowState.Normal;
                stage++;timer.Start();return;
            } else {
                Test(Bounds==outer && client==RectangleToScreen(ClientRectangle),"restored after minimize");
                stage--;
                Probe("restored");
                var menu=GetMenu(Handle);
                Test(EnableMenuItem(menu,0xefa2,1)!=uint.MaxValue,"host grays green");
                Width+=20;
                Test((GetMenuState(GetMenu(Handle),0xefa2,0)&3)!=0,"host disable survives resize");
                Test(EnableMenuItem(GetMenu(Handle),0xefa2,0)!=uint.MaxValue,"host enables green");
                Width-=20;
                Test((GetMenuState(GetMenu(Handle),0xefa2,0)&3)==0,"host enable survives resize");
                Write("PASS complete");done=true;
                if(!isolated)Close();
                else {timer.Tick-=Tick;timer.Tick+=delegate{Close();};timer.Interval=8500;timer.Start();}
                return;
            }
            stage++;timer.Interval=isolated?280:500;timer.Start();
        }catch(Exception ex){Write("ERROR "+ex.Message);Environment.ExitCode=1;done=true;Close();}
    }
    protected override void OnShown(EventArgs e){
        base.OnShown(e);outer=Bounds;client=RectangleToScreen(ClientRectangle);body=pane.Bounds;
        Write("pid="+Process.GetCurrentProcess().Id+" hwnd="+Handle+" dpi="+GetDpiForWindow(Handle)+" client="+client);
        timer.Tick+=Tick;timer.Interval=isolated?650:2700;elapsed.Start();timer.Start();
    }
    PanelMotion(){
        Text="Action panel transition test";ClientSize=new Size(940,475);StartPosition=FormStartPosition.CenterScreen;
        Controls.Add(pane);pane.Controls.Add(action);pane.Controls.Add(label);
        action.Click+=delegate{clicks++;};
    }
    [STAThread] static int Main(){
        if(new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator))return 1;
        if(!SetProcessDpiAwarenessContext((IntPtr)(-4)))return 2;
        File.WriteAllText(log,"ordinary x64"+Environment.NewLine);
        Application.EnableVisualStyles();
        using(var f=new PanelMotion()){Application.Run(f);return f.done?Environment.ExitCode:3;}
    }
}
