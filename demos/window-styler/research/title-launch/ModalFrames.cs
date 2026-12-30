using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Run under IsolatedDesktopRunner only. Dismiss only our own test prompt.
internal static class ModalFrames {
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint tid);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(IntPtr h,int key,StringBuilder s,int cb,out int needed);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string key);
    [DllImport("user32")] static extern IntPtr GetLastActivePopup(IntPtr h);
    [DllImport("user32")] static extern bool EnableWindow(IntPtr h,bool enable);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int id);
    [DllImport("user32")] static extern bool PostMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int key);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetSubMenu(IntPtr menu,int pos);
    [DllImport("user32")] static extern int GetMenuItemID(IntPtr menu,int pos);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint id,uint mode);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr h,IntPtr menu,int i,out Rect r);
    [DllImport("user32")] static extern int GetDpiForWindow(IntPtr h);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr mode);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Rect r,int size);
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int l,t,r,b;}
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    static readonly string log=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"frames.log");
    static void Record(string s) {File.AppendAllText(log,s+Environment.NewLine);}
    static long Adapter(IntPtr h) {return GetProp(h,"Macdows.WindowStyler.Adapter.v1").ToInt64();}
    [STAThread] static int Main() {
        var name=new StringBuilder(256);int need;
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,name,512,out need) ||
            !name.ToString().StartsWith("WindowChanger-StartupTest-")) return 11;
        int id=Process.GetCurrentProcess().Id;
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        Application.EnableVisualStyles();
        bool direct=File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"direct.flag"));
        bool mixed=File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"mixed.flag"));
        int clicks=0;
        var main=new Form {Text="Native menu owner",Width=900,Height=540};
        if (mixed) {
            main.RightToLeft=RightToLeft.Yes;
            main.RightToLeftLayout=true;
        }
        var first=direct ? new MenuItem("&Action",delegate {++clicks;}) :
            new MenuItem("&File",new MenuItem[]{new MenuItem("Close test")});
        var second=direct && !mixed ? new MenuItem("&Other",delegate {clicks+=100;}) :
            new MenuItem("&View",new MenuItem[]{new MenuItem("Sample")});
        main.Menu=new MainMenu(new MenuItem[]{first,second});
        main.Show();
        IntPtr h=main.Handle, original=GetMenu(h), sub=GetSubMenu(original,1);
        int cmd=GetMenuItemID(original,0);
        var originalSize=main.ClientSize;
        var watch=Stopwatch.StartNew();
        bool checkedRoles=false;
        bool managed=File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"form.flag"));
        Form dialog=null;
        var client=System.Drawing.Size.Empty;
        Rect outer=new Rect();
        if (managed) {
            bool single=File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"single.flag"));
            dialog=new Form {Text="Choose",Width=600,Height=320,MinimizeBox=false,MaximizeBox=false,
                             FormBorderStyle=single ? FormBorderStyle.FixedSingle : FormBorderStyle.FixedDialog,
                             ShowInTaskbar=false};
            dialog.Controls.Add(new Label {Text="Option",Left=12,Top=12});
            dialog.Controls.Add(new TextBox {Left=12,Top=40});
            var cancel=new Button {Text="Cancel",Top=100,Left=12,DialogResult=DialogResult.Cancel};
            dialog.Controls.Add(cancel);
            dialog.CancelButton=cancel;
            dialog.Shown+=delegate {
                client=dialog.ClientSize;
                DwmGetWindowAttribute(dialog.Handle,9,out outer,16);
            };
        }
        var timer=new Timer {Interval=80};
        timer.Tick+=delegate {
            var popup=GetLastActivePopup(h);
            int pid;
            if (popup==h || GetWindowThreadProcessId(popup,out pid)!=GetCurrentThreadId() || pid!=id) {
                if (watch.ElapsedMilliseconds>8500) Environment.Exit(12);
                return;
            }
            if (!checkedRoles) {
                Record("popup="+popup+" style="+GetWindowLongW(popup,-16).ToString("x")+" disabledOwner="+!IsWindowEnabled(h));
                bool valid=TitleLaunch.StartupDialog(h,id)==popup;
                bool pidCheck=TitleLaunch.StartupDialog(h,id+1)==IntPtr.Zero;
                EnableWindow(h,true);
                bool modeless=TitleLaunch.StartupDialog(h,id)==IntPtr.Zero;
                EnableWindow(h,false);
                EnableWindow(popup,false);
                bool inactive=TitleLaunch.StartupDialog(h,id)==IntPtr.Zero;
                EnableWindow(popup,true);
                bool siblings;
                using (var other=new NoActivate()) {
                    other.Show(main);
                    siblings=TitleLaunch.StartupDialog(h,id)==IntPtr.Zero;
                }
                Record("valid="+valid+" pid="+pidCheck+" modeless="+modeless+" inactive="+inactive+" ambiguous="+siblings);
                checkedRoles=true;
            }
            if (Adapter(popup)==0 && watch.ElapsedMilliseconds<8000) return;
            timer.Stop();
            Record("main="+Adapter(h)+" modal="+Adapter(popup)+" disabledOwner="+!IsWindowEnabled(h)+
                " modalLease="+(GetProp(popup,"Macdows.WindowStyler.OwnerLease.v1")!=IntPtr.Zero));
            if (managed) {
                Rect bounds, buttons;
                bool stable=DwmGetWindowAttribute(popup,9,out bounds,16)==0 && outer.Equals(bounds) &&
                            client==dialog.ClientSize && outer.r>outer.l && client.Width>0;
                bool retired=(GetWindowLongW(popup,-16)&0xc00000)==0x800000 &&
                    (DwmGetWindowAttribute(popup,5,out buttons,16)!=0 || buttons.r<=buttons.l);
                int dpi=GetDpiForWindow(popup);
                uint query=RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
                bool placed=true;
                for (int i=0;i<3;i++) {
                    long center=SendMessageW(popup,query,(IntPtr)16,(IntPtr)i).ToInt64()-bounds.l;
                    Record("modal lamp="+i+" offset="+center+" dpi="+dpi);
                    placed &= Math.Abs(center-(18+20*i)*dpi/96.0)<=1;
                }
                var menu=GetMenu(popup);
                bool gray=GetMenuItemCount(menu)==4 && GetMenuItemID(menu,1)==0xefa1 &&
                          GetMenuItemID(menu,2)==0xefa2 && (GetMenuState(menu,0xefa0,0)&3)==0 &&
                          (GetMenuState(menu,0xefa1,0)&3)!=0 && (GetMenuState(menu,0xefa2,0)&3)!=0;
                Record("modal bounds x="+outer.l+","+outer.t+","+outer.r+","+outer.b+" -> "+
                    bounds.l+","+bounds.t+","+bounds.r+","+bounds.b+" client="+client+" -> "+dialog.ClientSize);
                Record("modal gray="+gray);
                Record("modal stable="+stable+" retired="+retired+" leading="+placed+
                       " cancel="+(dialog.CancelButton!=null && dialog.Controls.Count==3));
            }
            PostMessage(popup,0x10,IntPtr.Zero,IntPtr.Zero);
        };
        timer.Start();
        var result=managed ? dialog.ShowDialog(main) : MessageBox.Show(main,"Test dialog","Existing caption",MessageBoxButtons.OKCancel);
        timer.Stop();
        Record("dismiss="+result+" restored="+IsWindowEnabled(h)+" retained="+Adapter(h));
        if (direct) {
            IntPtr active=GetMenu(h);
            bool preserved=active!=original && GetMenuItemCount(original)==2 && GetMenuItemID(original,0)==cmd &&
                GetMenuItemCount(active)==6 && GetMenuItemID(active,4)==cmd && cmd>0 &&
                GetSubMenu(active,1+4)==sub && (!mixed || sub!=IntPtr.Zero);
            Record("source="+preserved+" command="+cmd+" slots="+GetMenuItemCount(active));
            if (preserved)
                SendMessageW(h,0x111,(IntPtr)cmd,IntPtr.Zero);
            Rect bounds;
            bool placed=DwmGetWindowAttribute(h,9,out bounds,16)==0;
            int dpi=GetDpiForWindow(h);
            int seen=0;
            for (int i=0;i<4;i++) {
                Rect r;
                if (!GetMenuItemRect(h,active,i,out r)) {placed=false;continue;}
                double cell=(r.l+r.r)/2.0-bounds.l;
                int index=GetMenuItemID(active,i)-0xefa0;
                if (index==3) continue;
                // The first menu item includes the outer padding. Compare the
                // actual painter center against the trailing cell boundary.
                uint query=RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
                long center=SendMessageW(h,query,(IntPtr)16,(IntPtr)index).ToInt64()-bounds.l;
                double trailing=r.r-bounds.l-Math.Round(20*dpi/96.0)/2;
                placed &= Math.Abs(trailing-center)<=1;
                seen |= 1<<index;
                Record("lamp="+index+" offset="+center+" dpi="+dpi+" cell="+cell+" trailing="+trailing);
                placed &= index>=0 && index<3 && Math.Abs(center-(18+20*index)*dpi/96.0)<=1;
            }
            Record("clicks="+clicks+" leading="+(placed && seen==7)+" body="+(main.ClientSize.Width==originalSize.Width &&
                main.ClientSize.Height>=originalSize.Height));
        }
        if (managed) dialog.Dispose();
        main.Close();
        Record("finished");
        return 0;
    }
    sealed class NoActivate : Form {
        protected override bool ShowWithoutActivation {get{return true;}}
    }
}
