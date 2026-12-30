using System;
using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.IO;
using System.Linq;
using System.Security.Principal;

class FormEntry : Form {
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string key);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32")] static extern bool LogicalToPhysicalPointForPerMonitorDPI(IntPtr h,ref Point p);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Rectangle rect,int size);
    static string file=Path.ChangeExtension(Application.ExecutablePath,"log");
    static string mode=Path.GetFileNameWithoutExtension(file);
    readonly Stopwatch clock=new Stopwatch();
    readonly Timer timer=new Timer{Interval=100};
    readonly Panel body=new Panel{Bounds=new Rectangle(12,60,550,220)};
    readonly ToolStrip bar=new ToolStrip{Name="PART_TitleBar",Dock=DockStyle.Top,GripStyle=ToolStripGripStyle.Hidden,
        LayoutStyle=ToolStripLayoutStyle.HorizontalStackWithOverflow};
    readonly ToolStripButton menu=new ToolStripButton("Menu");
    readonly ToolStripButton[] orig=new[]{"PART_CloseButton","PART_MinimizeButton","PART_MaximizeRestoreButton"}
        .Select(n=>new ToolStripButton(n){Name=n,Alignment=ToolStripItemAlignment.Right}).ToArray();
    IntPtr original;
    Rectangle outer,client,content;
    int clicks,veto;
    bool done;
    bool native=mode=="Native" || mode=="Fields";
    [StructLayout(LayoutKind.Sequential)] struct Info {
        public int size;public Rectangle title;
        [MarshalAs(UnmanagedType.ByValArray,SizeConst=6)] public int[] states;
        [MarshalAs(UnmanagedType.ByValArray,SizeConst=6)] public Rectangle[] buttons;
    }
    [DllImport("user32",EntryPoint="SendMessageW")] static extern IntPtr Roles(IntPtr h,uint msg,IntPtr w,ref Info inf);
    void Log(string s){ File.AppendAllText(file,clock.ElapsedMilliseconds+" "+s+Environment.NewLine); }
    void Check(bool ok,string msg){Log((ok?"PASS ":"FAIL ")+msg);if(!ok)throw new Exception(msg);}
    long Prop(string name){return GetProp(Handle,"Macdows.WindowStyler."+name+".v1").ToInt64();}
    int Metric(int k,int i){return (int)SendMessageW(Handle,RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1"),(IntPtr)k,(IntPtr)i);}
    void Install(){
        orig[0].Click+=delegate{Close();};menu.Click+=delegate{clicks++;};
        bar.Items.Add(menu);
        bar.Items.Add(new ToolStripTextBox{Text="kept"});
        bar.Items.AddRange(orig);
        Controls.Add(bar);
        Log("row hwnd="+Handle+" child="+bar.Handle+" bounds="+bar.Bounds+" adapter="+Prop("Adapter"));
    }
    protected override void OnShown(EventArgs e){
        base.OnShown(e);
        original=Handle;outer=Bounds;client=RectangleToScreen(ClientRectangle);content=body.Bounds;
        Log("mode="+mode+" pid="+Process.GetCurrentProcess().Id+" hwnd="+Handle+" client="+client+" outer="+outer+" body="+content);
        clock.Start();timer.Tick+=Tick;timer.Start();
    }
    void Tick(object o,EventArgs e){
        timer.Stop();
        try{
            if(mode=="Late" && bar.Parent==null && clock.ElapsedMilliseconds>=2300)Install();
            if(clock.ElapsedMilliseconds<3600 || (Prop("Adapter")==0 && clock.ElapsedMilliseconds<10400)){timer.Start();return;}
            Log("bound="+Prop("Adapter")+" lease="+Prop("OwnerLease")+" hwnd="+Handle);
            Log("after hwnd="+Handle+" client="+RectangleToScreen(ClientRectangle)+" outer="+Bounds+" body="+body.Bounds);
            bool stable=original==Handle && outer==Bounds && client==RectangleToScreen(ClientRectangle) && body.Bounds==content;
            Check(Prop("Adapter")!=0 && Prop("OwnerLease")!=0 && Prop("OriginalTitle")!=2,"bound");
            Rectangle box;
            Check(DwmGetWindowAttribute(Handle,9,out box,16)==0,"DWM bounds");
            ToolStrip lights=null;
            if(!native){
                Check(bar.Items.Count==6 && bar.Items[0].Name=="MacdowsTitleLights" && bar.Items[0].Bounds.Left==0 &&
                    bar.Items[0].Bounds.Right<=menu.Bounds.Left && orig.All(x=>!x.Enabled && !x.Available),"leading group and retired buttons");
                lights=(ToolStrip)((ToolStripControlHost)bar.Items[0]).Control;
                menu.PerformClick();Check(clicks==1,"menu");
            }
            for(int i=0;i<3;i++){
                var p=new Point();
                if(native) p=new Point(Metric(16,i),Metric(17,i));
                else {var r=lights.Items[i].Bounds;p=lights.PointToScreen(new Point(r.Left+(r.Width+lights.Items[i].Padding.Left)/2,r.Top+r.Height/2));}
                if(!LogicalToPhysicalPointForPerMonitorDPI(Handle,ref p))throw new Exception("DPI");
                Check(Math.Abs(p.X-box.Left-(27+30*i))<=1 && p.Y>box.Top && p.Y-box.Top<50,"lamp placement "+i);
                Log("light "+i+" "+(p.X-box.Left)+","+(p.Y-box.Top));
            }
            if(native){
                var info=new Info{size=Marshal.SizeOf(typeof(Info)),states=new int[6],buttons=new Rectangle[6]};
                Roles(Handle,0x33F,IntPtr.Zero,ref info);
                foreach(int role in new[]{2,3,5}){
                    var b=info.buttons[role];
                    Check(b.X==b.Width && b.Y==b.Height && (info.states[role]&0x8001)==0x8001,"retired role "+role);
                }
                Check(Controls.Count==(mode=="Fields"?4:1),"no extra row");
                if(mode=="Fields")Check(Controls.OfType<CheckBox>().Single().Checked,"field state");
                SendMessageW(Handle,0x112,(IntPtr)0xf060,IntPtr.Zero);
            }
            else lights.Items[0].PerformClick();
            Application.DoEvents();
            Check(veto==1 && IsHandleCreated && Visible,"close veto");
            Check(stable,"stable frame and body");Log("PASS all");
        }catch(Exception ex){Log("ERROR "+ex.Message);Environment.ExitCode=1;}
        done=true;Close();
    }
    protected override void OnFormClosing(FormClosingEventArgs e){if(!done && !timer.Enabled){e.Cancel=true;veto++;}
        else if(!done){
            Log("external close, remaining adapter="+Prop("Adapter")+" lease="+Prop("OwnerLease"));
            Check(outer==Bounds && client==RectangleToScreen(ClientRectangle) && body.Bounds==content,"restored frame and body");
        }base.OnFormClosing(e);}
    FormEntry(){
        Text="Caption entry fixture";StartPosition=FormStartPosition.CenterScreen;
        if(!native)FormBorderStyle=FormBorderStyle.None;
        ClientSize=new Size(800,330);Controls.Add(body);body.Controls.Add(new Button{Text="Action"});
        if(mode=="Early")Install();
        if(mode=="Fields"){
            Controls.Add(new Label{Text="Mode",Location=new Point(16,20)});
            Controls.Add(new CheckBox{Text="Selected",Location=new Point(120,20),Checked=true});
            Controls.Add(new Panel{Bounds=new Rectangle(580,60,165,210)});
        }
    }
    [STAThread] static void Main(){
        if(new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator))return;
        File.WriteAllText(file,"medium x"+(IntPtr.Size*8)+Environment.NewLine);
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        Application.Run(new FormEntry());
    }
}

