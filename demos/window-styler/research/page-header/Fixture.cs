using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Threading;
using AntdUI;

class TestRow : PageHeader
{
    public int draws;
    public bool first;
    protected override void OnPaint(PaintEventArgs e)
    {
        if (draws++ == 0) first = !ShowButton && Controls.OfType<ToolStrip>().Any(x => x.Left == 0);
        base.OnPaint(e);
    }
    public Rectangle Role(string name)
    {
        return (Rectangle)typeof(PageHeader).GetField("rect_" + name, BindingFlags.Instance | BindingFlags.NonPublic).GetValue(this);
    }
    public void Press(Point p, int count)
    {
        var args = new MouseEventArgs(MouseButtons.Left, count, p.X, p.Y, 0);
        OnMouseMove(new MouseEventArgs(MouseButtons.None, 0, p.X, p.Y, 0));
        OnMouseDown(args);
        OnMouseUp(args);
        OnMouseClick(args);
    }
}

class TestPage
{
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern int GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h, string key);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int RegisterWindowMessageW(string key);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h,int code,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out Rectangle rect);
    [StructLayout(LayoutKind.Sequential)]
    struct Bounds { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Bounds rect);
    [DllImport("user32.dll")] static extern IntPtr GetSystemMenu(IntPtr h,bool reset);
    [DllImport("user32.dll")] static extern uint EnableMenuItem(IntPtr menu,uint item,uint flags);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr handle, int key, out Bounds bounds, int size);
    static void Geometry(Form f, Control body, string phase)
    {
        Rectangle rect;
        Bounds outer;
        GetClientRect(f.Handle,out rect); GetWindowRect(f.Handle,out outer);
        var origin=f.PointToScreen(Point.Empty);
        Console.WriteLine("{0} outer={1} origin={2} client={3} cached={4} body={5}",phase,Rectangle.FromLTRB(outer.Left,outer.Top,outer.Right,outer.Bottom),origin,rect,f.ClientSize,body.Bounds);
        if(f.WindowState==FormWindowState.Maximized)
        {
            var work=Screen.FromControl(f).WorkingArea;
            Check(origin==work.Location && rect.Size==work.Size,"maximized client matches monitor work area");
        }
        Check(f.ClientSize==rect.Size && body.Bottom==rect.Bottom && body.Width==rect.Width, phase+" native client and body agree");
    }
    static int checks;
    static void Check(bool ok, string claim)
    {
        Console.WriteLine((ok?"PASS ":"FAIL ")+claim);
        if(!ok) throw new InvalidOperationException(claim);
        checks++;
    }
    static Point Center(Rectangle r) {return new Point(r.Left+r.Width/2,r.Top+r.Height/2);}
    static void Pump(Form form) {form.Refresh(); Application.DoEvents();}
    static void Click(ToolStrip strip,int role)
    {
        var p = Center(strip.Items[role].Bounds);
        var pt = new IntPtr(p.X | (p.Y << 16));
        SendMessageW(strip.Handle,0x200,IntPtr.Zero,pt);
        SendMessageW(strip.Handle,0x201,new IntPtr(1),pt);
        SendMessageW(strip.Handle,0x202,IntPtr.Zero,pt);
        Application.DoEvents();
    }
    static void Run(string[] args)
    {
        bool existing=args.Length==2;
        var folder=Path.GetDirectoryName(args[0]);
        using(var form=new Window())
        {
            form.AutoHandDpi=false;
            form.Size=new Size(940,430);
            form.Text="Framework window";
            var row=new TestRow {Dock=DockStyle.Top, ShowButton=true, Text="Document preview", ShowIcon=true,
                ShowBack=true, DragMove=true, Height=54, BackColor=Color.FromArgb(36,50,65),
                ColorScheme=AntdUI.TAMode.Dark, ForeColor=Color.White, Padding=new Padding(6,1,4,1)};
            var body=new System.Windows.Forms.TextBox {Multiline=true,Dock=DockStyle.Fill,Text="unchanged"};
            form.Controls.Add(body);
#if !LATE_HEADER
            form.Controls.Add(row);
#endif
            var action=new System.Windows.Forms.Button {Dock=DockStyle.Right,Width=86,Text="Save"};
            row.Controls.Add(action);
            int back=0,closing=0,saves=0;
            action.Click+=delegate{saves++;};
            row.BackClick+=delegate{back++;};
            form.FormClosing+=delegate(object sender,FormClosingEventArgs e){closing++;e.Cancel=true;};
#if MINIMIZE_ONLY
            form.Size=new Size(1290,810);
            row.Height=49;
            form.MaximizeBox=false;
            row.MaximizeBox=false;
#elif LIMITED
            form.MaximizeBox=row.MaximizeBox=false;
            form.MinimizeBox=row.MinimizeBox=false;
#endif
            var initial=row.Padding;
            var handle=form.Handle;
            var diagnostic=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
            Func<int,int,int> metric=(k,i)=>SendMessageW(handle,diagnostic,new IntPtr(k),new IntPtr(i)).ToInt32();
            form.Show();Pump(form);
#if LATE_HEADER
            Console.WriteLine("before hwnd={0} style={1:x} ex={2:x} claim={3}",handle,GetWindowLongW(handle,-16),GetWindowLongW(handle,-20),GetPropW(handle,"Macdows.WindowStyler.Adapter.v1"));
            var age=Stopwatch.StartNew();
            while(age.ElapsedMilliseconds<2450){Application.DoEvents();Thread.Sleep(10);}
            Console.WriteLine("loading hwnd={0} style={1:x} ex={2:x} claim={3}",form.Handle,GetWindowLongW(handle,-16),GetWindowLongW(handle,-20),GetPropW(handle,"Macdows.WindowStyler.Adapter.v1"));
            form.Controls.Add(row);Pump(form);
            Check(form.Handle==handle,"unchanged delayed HWND");
            existing=true;
#endif
            Point[] old=null;
            var initialBody=body.Bounds;
            var initialRow=row.Bounds;
            if(existing)
            {
                Check(row.ShowButton && row.Controls.Count==1,"existing framework title before claim");
                old=new[]{"close","max","min"}.Select(k=>Center(row.Role(k))).ToArray();
#if MINIMIZE_ONLY
                old=new[]{old[0],old[2]};
                Check(old.Distinct().Count()==2 && old.All(p=>p.X>row.Width/2),"measured original close and minimize targets");
#elif !LIMITED
                Check(old.Distinct().Count()==3 && old.All(p=>p.X>row.Width/2),"measured three original framework targets");
#else
                old=new[]{old[0]};
#endif
                row.draws=0;
#if !LATE_HEADER
                using(var created=EventWaitHandle.OpenExisting(args[1]+"-created"))created.Set();
#endif
            }
            var elapsed=Stopwatch.StartNew();
            while(elapsed.ElapsedMilliseconds<6500 && GetPropW(handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero)
            {Application.DoEvents();Thread.Sleep(10);}
            Pump(form);
            Console.WriteLine("claim={0} adapter={1} dpi={2} row={3} client={4} style={5:x8} read={6} buttons={7} first={8} managed={9}",
                GetPropW(handle,"Macdows.WindowStyler.Owner.v1"),GetPropW(handle,"Macdows.WindowStyler.Adapter.v1"),row.DeviceDpi,row.Bounds,form.ClientSize,GetWindowLongW(handle,-16),row.ReadRectangle,row.ShowButton,row.first,
                AppDomain.CurrentDomain.GetAssemblies().Any(x=>x.GetName().Name.StartsWith("MacdowsFormsManaged")));
            Check(GetPropW(handle,"Macdows.WindowStyler.Adapter.v1").ToInt64()==283,"controller selected managed layout");
            var strip=row.Controls.OfType<ToolStrip>().Single();
            Console.WriteLine("user32 formDpi={0} stripDpi={1} winformsDpi={2}",GetDpiForWindow(handle),GetDpiForWindow(strip.Handle),strip.DeviceDpi);
            Check(!row.ShowButton && form.Controls.Count==2 && row.Controls.Count==2 && strip.Items.Count==3 &&
                strip.Parent==row && row.Parent==form && initialRow==row.Bounds && body.Bounds==initialBody &&
                body.Top==row.Bottom && row.Top==0, "one existing row, no body displacement");
            Check((GetWindowLongW(handle,-16)&0x400000)==0 && metric(12,0)==0 && metric(15,0)==0,"native and framework originals retired");
            var info=Marshal.AllocHGlobal(140);
            try
            {
                Marshal.WriteInt32(info,140);
                SendMessageW(handle,0x33f,IntPtr.Zero,info);
                Check(new[]{2,3,5}.All(i=>Marshal.ReadInt32(info,20+i*4)==0x8001 &&
                    Enumerable.Range(0,4).All(k=>Marshal.ReadInt32(info,44+i*16+4*k)==0)),"original roles invisible, unavailable and empty");
            }
            finally{Marshal.FreeHGlobal(info);}
            Action<string> geometry=delegate(string label){
                var origin=row.PointToScreen(Point.Empty);
                var x=Enumerable.Range(0,3).Select(i=>metric(16,i)-origin.X).ToArray();
                int dpi=GetDpiForWindow(handle),slot=(20*dpi+48)/96,gap=(8*dpi+48)/96;
                Console.WriteLine("{0} lights={1} group={2} read={3} back={4} available={5} stripDpi={6}",
                    label,string.Join(",",x),strip.Bounds,row.ReadRectangle,row.Role("back"),string.Join(",",strip.Items.Cast<ToolStripItem>().Select(i=>i.Enabled)),strip.DeviceDpi);
                Check((dpi!=144 || x.SequenceEqual(new[]{27,57,87})) && strip.Items.Cast<ToolStripItem>().All(i=>i.Image.Width==(12*dpi+48)/96) && strip.Left==0 && strip.Width==3*slot+gap && x.SequenceEqual(new[]{gap+slot/2,gap+slot+slot/2,gap+2*slot+slot/2}) &&
                    row.ReadRectangle.Left==initial.Left+strip.Width && row.Role("back").Left>=strip.Right &&
                    action.Left>=row.DisplayRectangle.Left && body.Top==row.Bottom,label+" physical left edge and preserved commands");
            };
            geometry("initial"); Geometry(form,body,"initial");
#if MINIMIZE_ONLY || LATE_HEADER
            Bounds visibleFrame;
            Check(DwmGetWindowAttribute(handle,9,out visibleFrame,16)>=0 && visibleFrame.Right>visibleFrame.Left,
                "DWM visible frame available");
            var offsets=Enumerable.Range(0,3).Select(i=>metric(16,i)-visibleFrame.Left).ToArray();
            var scale=GetDpiForWindow(handle)/96.0;
            Console.WriteLine("DWM offsets="+string.Join(",",offsets));
            Check(offsets.Select((x,i)=>Math.Abs(x-(18+i*20)*scale)<=1).All(ok=>ok),
                "three lamps at visible left");
#endif
#if MINIMIZE_ONLY
            Check(strip.Items[0].Enabled && strip.Items[1].Enabled && !strip.Items[2].Enabled,
                "only close and minimize enabled");
            Click(strip,2); Pump(form);
            Check(form.WindowState==FormWindowState.Normal && !row.IsMax,"disabled maximize inert");
#endif
            using(var bmp=new Bitmap(row.Width,row.Height))
            {
                row.DrawToBitmap(bmp,row.ClientRectangle);
                bmp.Save(Path.Combine(folder,"header.png"));
                var zero=row.PointToScreen(Point.Empty);
                var colors=new[]{Color.FromArgb(255,95,87),Color.FromArgb(255,189,46),Color.FromArgb(40,200,64)};
#if MINIMIZE_ONLY
                colors[2]=Color.FromArgb(150,150,150);
#elif LIMITED
                colors[1]=colors[2]=Color.FromArgb(150,150,150);
#endif
                for(int i=0;i<3;i++)
                {
                    var p=new Point(metric(16,i)-zero.X,metric(17,i)-zero.Y);
                    if(strip.Items[i].Enabled && form!=System.Windows.Forms.Form.ActiveForm) colors[i]=Color.FromArgb(181,181,181);
                    Console.WriteLine("pixel {0} {1} {2}",p,bmp.GetPixel(p.X,p.Y),bmp.GetPixel(1,p.Y));
                    Check(bmp.GetPixel(p.X,p.Y).ToArgb()==colors[i].ToArgb() && bmp.GetPixel(1,p.Y).ToArgb()==bmp.GetPixel(strip.Right+1,p.Y).ToArgb(),"painted face and continuous row fill "+i);
                }
            }
            // Keep the outer header and body fixed while the toolkit changes
            // the usable band. A width-based test would miss clipping here.
            var savedPadding=row.Padding;
            foreach(int band in new[]{16,10})
            {
            int inset=(row.Height-band)/2;
            row.Padding=new Padding(savedPadding.Left,inset,savedPadding.Right,row.Height-band-inset);
            Pump(form);
            var compact=row.ReadRectangle;
            var originCompact=row.PointToScreen(Point.Empty);
            int compactDiameter=Math.Min(band-4,(12*GetDpiForWindow(handle)+48)/96);
            Console.WriteLine("compact read={0} group={1} diameter={2} body={3}",compact,strip.Bounds,compactDiameter,body.Bounds);
            Check(!row.ShowButton && strip.Visible && strip.Left==0 && strip.Top==compact.Top &&
                strip.Height==band && row.Bounds==initialRow && body.Bounds==initialBody &&
                row.Role("back").Left>=strip.Right && action.Left>=row.DisplayRectangle.Left,
                "compact existing header with back and action intact");
            using(var bmp=new Bitmap(row.Width,row.Height))
            {
                row.DrawToBitmap(bmp,row.ClientRectangle);
                bmp.Save(Path.Combine(folder,band==16 ? "compact.png" : "narrow.png"));
                for(int i=0;i<3;i++)
                {
                    int x=metric(16,i)-originCompact.X, y=metric(17,i)-originCompact.Y;
                    var item=strip.Items[i];
                    var expected=!item.Enabled ? Color.FromArgb(150,150,150) : form==System.Windows.Forms.Form.ActiveForm ? item.ForeColor : Color.FromArgb(181,181,181);
                    Console.WriteLine("compact lamp {0} x={1} y={2} diameter={3} enabled={4}",i,x,y,item.Image.Width,item.Enabled);
                    Check(item.Image.Width==compactDiameter && item.Image.Height==compactDiameter &&
                        Math.Abs(x-(18+20*i)*GetDpiForWindow(handle)/96.0)<=1 && y==compact.Top+band/2 &&
                        bmp.GetPixel(x,y).ToArgb()==expected.ToArgb() &&
                        bmp.GetPixel(x,compact.Top).ToArgb()==row.BackColor.ToArgb() &&
                        bmp.GetPixel(x,compact.Bottom-1).ToArgb()==row.BackColor.ToArgb(),
                        "compact face and padding "+i);
                }
            }
            }
            row.Padding=savedPadding;Pump(form);
            geometry("expanded");
            Check(row.Bounds==initialRow && body.Bounds==initialBody && strip.Height==row.ReadRectangle.Height,
                "expanded header preserves body");
            // The row's own origin is still (0,0) in local coordinates
            // after another docked control takes the left side of the form.
            using(var side=new System.Windows.Forms.Panel{Dock=DockStyle.Left,Width=154})
            {
                form.Controls.Add(side); side.SendToBack(); Pump(form);
                Console.WriteLine("side={0} header={1} strip={2} buttons={3}",side.Bounds,row.Bounds,strip.Parent!=null,row.ShowButton);
                Check(row.Left==side.Right && row.Left>0 && row.ShowButton && strip.Parent==null &&
                    row.Padding.Left==initial.Left && metric(16,0)==0,"displaced header yields to original controls");
                side.Hide();Pump(form);
                Check(row.Bounds==initialRow && body.Bounds==initialBody && strip.Parent==row &&
                    !row.ShowButton && row.Padding==savedPadding,"sidebar hidden restores edge once");
                side.Dock=DockStyle.Top;side.Height=28;side.Show();Pump(form);
                Check(row.Top==side.Bottom && row.Top>0 && strip.Parent==null && row.ShowButton,
                    "second row cannot host lights");
                form.Controls.Remove(side);Pump(form);
            }
            geometry("undocked");
            row.Hide();Pump(form);
            Check(strip.Parent==null && row.ShowButton && body.Top==0,"hidden header releases layout");
            row.Show();Pump(form);
            Check(strip.Parent==row && !row.ShowButton && body.Bounds==initialBody,"visible header resumes");
            using(var overlay=new System.Windows.Forms.Button{Location=new Point(4,4),Size=new Size(66,28)})
            {
                form.Controls.Add(overlay);overlay.BringToFront();Pump(form);
                Check(strip.Parent==null && row.ShowButton && overlay.Visible,"front sibling reserves left controls");
                overlay.SendToBack();Pump(form);
                Check(strip.Parent==row && !row.ShowButton,"behind header no longer blocks");
                form.Controls.Remove(overlay);
                row.Controls.Add(overlay);overlay.BringToFront();Pump(form);
                Check(strip.Parent==null && row.ShowButton && overlay.Visible,"header child reserves left controls");
                row.Controls.Remove(overlay);Pump(form);
            }
            Check(row.Bounds==initialRow && body.Bounds==initialBody && row.Padding==savedPadding &&
                row.Controls.OfType<ToolStrip>().Single()==strip && !row.ShowButton,"original layout after occupied transitions");
            geometry("recovered");
            if(old!=null)
            {
                row.DragMove=false;
                foreach(var point in old) {row.Press(point,1);Pump(form);}
                row.DragMove=true;
                Check(closing==0 && form.WindowState==FormWindowState.Normal,"measured old locations inert: "+old.Length);
            }
            row.Press(Center(row.Role("back")),1);
            action.PerformClick();
            Check(back==1 && saves==1 && row.DragMove && row.ShowIcon && body.Text=="unchanged","back button, right action, icon, drag policy and body");
#if MINIMIZE_ONLY
            var menu=GetSystemMenu(handle,false);
            const uint close=0xf060;
            Check(menu!=IntPtr.Zero && EnableMenuItem(menu,close,1)!=uint.MaxValue,"host disables close");
            strip.Refresh();
            Check(!strip.Items[0].Enabled,"updated system menu reflected in red lamp");
            Click(strip,0);
            Check(closing==0 && form.Visible,"system menu restriction blocks close");
            Check(EnableMenuItem(menu,close,0)!=uint.MaxValue,"host permits close");
            strip.Refresh();
            Check(strip.Items[0].Enabled,"red lamp re-enabled without window resize");
#endif
            row.MinimizeBox=false;row.MaximizeBox=false;Pump(form);
            geometry("restricted");
            Click(strip,1);Click(strip,2);
            Check(strip.Items[0].Enabled && !strip.Items[1].Enabled && !strip.Items[2].Enabled &&
                form.WindowState==FormWindowState.Normal,"disabled roles retain inert slots");
#if !LIMITED
            row.MinimizeBox=true;Pump(form);
            Check(strip.Items[1].Enabled && !strip.Items[2].Enabled,"only minimize re-enabled");
            row.MaximizeBox=true;Pump(form);
#if MINIMIZE_ONLY
            Click(strip,2);Pump(form);
            Check(!strip.Items[2].Enabled && form.WindowState==FormWindowState.Normal,
                "header cannot override form maximize restriction");
            row.MaximizeBox=false;Pump(form);
#else
            Click(strip,2);Pump(form);
            Check(form.WindowState==FormWindowState.Maximized && row.IsMax,"framework maximize");
            geometry("maximized"); Geometry(form,body,"maximized");
            Click(strip,2);Pump(form);
            Check(form.WindowState==FormWindowState.Normal && !row.IsMax,"framework restore");
            row.Press(Center(row.DisplayRectangle),2);Pump(form);
            Check(form.WindowState==FormWindowState.Maximized,"framework double-click");
            row.Press(Center(row.DisplayRectangle),2);Pump(form);
            Check(form.WindowState==FormWindowState.Normal,"double-click restore");
#endif
            Click(strip,1);Pump(form);
            Check(form.WindowState==FormWindowState.Minimized,"framework minimize");
            form.WindowState=FormWindowState.Normal;Pump(form);
#endif
            Click(strip,0);Pump(form);
            Check(closing==1 && form.Visible && form.Handle==handle,"single close with veto");
            if(!existing)Check(row.first,"first paint includes left group");
#if MAXRELEASE
            Click(strip,2);Pump(form);
            Geometry(form,body,"before detach");
            initialBody=body.Bounds; initialRow=row.Bounds;
#endif
#if !LATE_HEADER
            using(var ready=EventWaitHandle.OpenExisting(args[1]))
            using(var resume=EventWaitHandle.OpenExisting(args[1]+"-resume"))
            {
                ready.Set();elapsed.Restart();
                while(!resume.WaitOne(10) && elapsed.ElapsedMilliseconds<7000)Application.DoEvents();
            }
            Pump(form);
            Console.WriteLine("release row={0} body={1} padding={2} style={3:x8}",row.Bounds,body.Bounds,row.Padding,GetWindowLongW(handle,-16));
            Check(form.Handle==handle && row.ShowButton && row.Padding==initial && row.Controls.Count==1 &&
                action.Parent==row && strip.IsDisposed && (GetWindowLongW(handle,-16)&0xc00000)==0xc00000 &&
                row.Bounds==initialRow && body.Bounds==initialBody,"detach restores original style, layout and commands");
#if MINIMIZE_ONLY
            Check(form.MinimizeBox && row.MinimizeBox && !form.MaximizeBox && !row.MaximizeBox,
                "original command restrictions retained");
#endif
            Geometry(form,body,"release"); row.Press(Center(row.Role("close")),1);Pump(form);
            Check(closing==2,"original close available after detach");
#endif
            Console.WriteLine("completed checks="+checks);
        }
    }

    [STAThread] static int Main(string[] args)
    {
#if LATE_HEADER
        args=new[]{Path.ChangeExtension(Application.ExecutablePath,"log")};
#endif
        Console.SetOut(new StreamWriter(args[0]){AutoFlush=true});
        try
        {
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException+=delegate(object sender,ThreadExceptionEventArgs e){Console.WriteLine(e.Exception);Environment.Exit(3);};
#if !UNAWARE
            SetProcessDpiAwarenessContext(new IntPtr(-4));
#endif
            Application.EnableVisualStyles();
            Run(args);
            return 0;
        }
        catch(Exception e){Console.WriteLine(e);return 1;}
    }
}
