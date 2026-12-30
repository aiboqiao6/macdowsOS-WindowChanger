using System;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using Macdows.WinFormsInline;

class DockedFixture : Form
{
    [DllImport("user32.dll")] static extern int GetWindowLongW(nint h, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(nint h, int index, int style);
    [DllImport("user32.dll")] static extern nint SendMessageW(nint h, uint msg, nint w, nint l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint h, bool reset);
    [DllImport("user32.dll")] static extern uint EnableMenuItem(nint menu, uint command, uint flags);
    [DllImport("user32.dll")] static extern int GetDpiForWindow(nint h);
    static int count;
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern nint GetProp(nint h, string key);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(nint h, int attr, ref int value, int bytes);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(nint h, int attr, out FrameRect bounds, int bytes);
    [DllImport("user32.dll")] static extern bool LogicalToPhysicalPointForPerMonitorDPI(nint h, ref Point point);
    [StructLayout(LayoutKind.Sequential)]
    struct FrameRect { internal int Left,Top,Right,Bottom; }
    static bool borderSupported;
    static void Border(Form f, bool active)
    {
        active &= borderSupported;
        Check((GetProp(f.Handle,"Macdows.WindowStyler.Caption.Border.v1") != 0) == active,
            active ? "DWM border held" : "DWM border released");
    }

    static void Check(bool ok, string name)
    {
        if (!ok) throw new Exception(name);
        Console.WriteLine("PASS " + name);
        ++count;
    }

    static ToolStripButton[] Lights(Form f, int expected)
    {
        var bar = f.Controls.OfType<ToolStrip>().Single(b=>b.Name=="MacdowsTitleLights");
        var items = bar.Items.OfType<ToolStripButton>().Where(i=>i.Available).ToArray();
        var left = bar.RectangleToScreen(items[0].Bounds).Left - f.RectangleToScreen(f.DisplayRectangle).Left;
        Console.WriteLine($"buttons={items.Length} left={left} bar={bar.Bounds} frame={GetWindowLongW(f.Handle,-16):X}");
        bool three = (expected == 1 || expected == 2 && !f.MaximizeBox) && (f.FormBorderStyle is FormBorderStyle.FixedSingle or FormBorderStyle.FixedDialog or
            FormBorderStyle.FixedToolWindow or FormBorderStyle.SizableToolWindow) &&
            f.DisplayRectangle.Width >= (240 * GetDpiForWindow(f.Handle) + 48) / 96;
        Check(items.Length == (three ? 3 : expected) && left == 0 && items.All(i=>i.Visible) &&
            items.Count(i=>i.Enabled) == expected && items[0].Enabled &&
            (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000, "physical first item and retired frame");
        if (!f.IsMdiChild) Border(f,true);
        int dpi = GetDpiForWindow(bar.Handle);
        int slot = (20 * dpi + 48) / 96, inset = (8 * dpi + 48) / 96;
        int dot = (12 * dpi + 48) / 96;
        // A sizing border can put the strip a few pixels inside the visible
        // DWM edge. Validate the measured dot centres after that correction.
        if (!f.IsMdiChild && DwmGetWindowAttribute(f.Handle,9,out var rect,16)>=0 && rect.Right>rect.Left)
        {
            var start=bar.PointToScreen(Point.Empty);
            var end=bar.PointToScreen(new Point(bar.Width-1,0));
            Check(LogicalToPhysicalPointForPerMonitorDPI(f.Handle,ref start) &&
                LogicalToPhysicalPointForPerMonitorDPI(f.Handle,ref end) && end.X>start.X,"physical strip span");
            double scale=(double)(end.X-start.X)/(bar.Width-1);
            int offset=(int)Math.Round((start.X-rect.Left)/scale,MidpointRounding.AwayFromZero);
            Console.WriteLine($"frame={rect.Left},{rect.Right} strip={start.X},{end.X} gap={items[0].Padding.Left} offset={offset} dpi={dpi}");
            if (f.WindowState != FormWindowState.Minimized)
            {
                for(int n=0;n<items.Length;++n)
                {
                    var lamp=items[n];
                    var center=bar.PointToScreen(new Point(lamp.Bounds.Left+(lamp.Width+lamp.Padding.Left)/2,0));
                    Check(LogicalToPhysicalPointForPerMonitorDPI(f.Handle,ref center) &&
                        Math.Abs(center.X-rect.Left-(inset+slot/2+n*slot)*scale)<=1.1,"DWM leading centers");
                }
                Check(Math.Abs(items[0].Padding.Left+offset-inset)<=1,"inset tracks DWM");
                inset=items[0].Padding.Left;
            }
        }
        Check(items.Select((i,index) => i.Width == slot + (index==0 ? inset : 0) &&
            i.Padding.Left == (index==0 ? inset : 0) && i.Image?.Size == new Size(dot,dot) &&
            i.Bounds.Left == index * slot + (index==0 ? 0 : inset)).All(ok => ok), "uniform docked slots");
        return items;
    }

    static void Run(nint owner, Form? parent)
    {
        using var f = new DockedFixture { Width=640, Height=440, Text="Test & actions", Owner=parent };
        var editor = new TextBox { Dock=DockStyle.Fill, Multiline=true, Text="keep me" };
        var business = new Button { Text="Body action", Dock=DockStyle.Bottom };
        f.Controls.Add(editor);
        using var menu = new MenuStrip();
        var action = new ToolStripMenuItem("Keep menu");
        if (parent == null)
        {
            f.Controls.Add(business);
            menu.Items.Add(action);
            f.MainMenuStrip=menu;
            f.Controls.Add(menu);
        }
        else f.MinimizeBox=f.MaximizeBox=false;
        int actions=0, closes=0;
        business.Click += (_,_)=>++actions;
        action.Click += (_,_)=>++actions;
        f.FormClosing += (_,e)=>{ ++closes; e.Cancel=true; };
        f.Show();
        Application.DoEvents();
        string Request()=> $"{f.Handle.ToInt64()}|{(long)owner}|283";
        var bounds=editor.RectangleToScreen(editor.ClientRectangle);
        int style=GetWindowLongW(f.Handle,-16);
        Console.WriteLine($"form={f.LayoutEngine.GetType()} style={style:X} editor={bounds}");
        editor.Select(1,3);
        Check(Entry.Probe(Request())==0 && Entry.Attach(Request())==0,"attach");
        Application.DoEvents();
        var lights=Lights(f,parent==null?3:1);
        var bar=lights[0].Owner!;
        Console.WriteLine("editor after: "+editor.RectangleToScreen(editor.ClientRectangle));
        Check(bounds==editor.RectangleToScreen(editor.ClientRectangle) && editor.SelectedText=="eep","editor bounds and selection");
        var label=bar.Items[4];
        var p=bar.PointToScreen(new Point(label.Bounds.Left+1,label.Bounds.Top+2));
        var info = Marshal.AllocHGlobal(140);
        try
        {
            Marshal.Copy(new byte[140],0,info,140);
            Marshal.WriteInt32(info,140);
            SendMessageW(f.Handle,0x33f,0,info);
            foreach (var role in new[]{2,3,5})
                Check(Marshal.ReadInt32(info,20+role*4)==0x8001 &&
                    Enumerable.Range(0,4).All(i=>Marshal.ReadInt32(info,44+role*16+i*4)==0),
                    "retired title role "+role);
        }
        finally { Marshal.FreeHGlobal(info); }
        Check(SendMessageW(f.Handle,0xAB,0x10014,0)==1,"retired non-client X button");
        Check(SendMessageW(f.Handle,0x84,0,(p.Y<<16)|(p.X&65535))==2,"native title drag");
        lights[0].PerformClick();
        Check(closes==1 && f.Visible,"close veto");
        if (parent == null)
        {
            business.PerformClick();
            Check(actions==1,"bottom action");
            action.PerformClick();
            Check(actions==2 && bar.Bottom==menu.Top && menu.Bottom==editor.Top,"menu order and click");
            f.Text = new string('W',450);
            Lights(f,3);
            lights[2].PerformClick(); Application.DoEvents();
            Check(f.WindowState==FormWindowState.Maximized,"maximize");
            Lights(f,3)[2].PerformClick(); Application.DoEvents();
            Check(f.WindowState==FormWindowState.Normal,"restore");
            lights[1].PerformClick(); Application.DoEvents();
            Check(f.WindowState==FormWindowState.Minimized,"minimize");
            f.WindowState=FormWindowState.Normal;
            f.Text="Updated";
            SendMessageW(f.Handle,0x31a,0,0);
            SetWindowLongW(f.Handle,-16,GetWindowLongW(f.Handle,-16)|0xc00000);
            Check(Lights(f,3)[0]==lights[0] && label.Text=="Updated","theme, caption and title");
            EnableMenuItem(GetSystemMenu(f.Handle,false),0xf060,1);
            lights[0].PerformClick();
            Check(closes==1,"disabled system close");
            EnableMenuItem(GetSystemMenu(f.Handle,false),0xf060,0);
            f.MinimizeBox=false;
            Lights(f,2);
            f.MinimizeBox=true;
            void Direction(Action change)
            {
                var previous=f.Handle;
                change();
                if (previous!=f.Handle) Check(Entry.Attach(Request())==0,"resume recreated handle");
            }
            Direction(()=>f.RightToLeft=RightToLeft.Yes);
            Lights(f,3);
            Direction(()=>f.RightToLeftLayout=true);
            Application.DoEvents();
            Lights(f,3);
            Direction(()=>f.RightToLeftLayout=false);
            Direction(()=>f.RightToLeft=RightToLeft.No);
            Application.DoEvents();
            Lights(f,3);
            editor.Dock=DockStyle.None;
            Check(!bar.Visible && (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000,"release undocked layout");
            Border(f,false);
            editor.Dock=DockStyle.Fill;
            Lights(f,3);
            f.FormBorderStyle=FormBorderStyle.None;
            Application.DoEvents();
            Check(!bar.Visible && (GetWindowLongW(f.Handle,-16)&0xc00000)==0,"release borderless");
            Border(f,false);
            f.FormBorderStyle=FormBorderStyle.Sizable;
            Application.DoEvents();
            Lights(f,3);
            using (var split = new Form { ShowIcon=false, Text="No icon", WindowState=FormWindowState.Maximized })
            {
                var view=new SplitContainer { Dock=DockStyle.Fill };
                split.Controls.Add(view);
                split.Show();
                Application.DoEvents();
                var size=view.Size;
                var req=$"{split.Handle.ToInt64()}|{(long)owner}|283";
                Console.WriteLine($"maximized style={GetWindowLongW(split.Handle,-16):X} ex={GetWindowLongW(split.Handle,-20):X}");
                Check(Entry.Attach(req)==0,"maximized, hidden icon");
                Application.DoEvents();
                var group=Lights(split,3);
                Check(size==view.Size && !group[0].Owner!.Items[3].Available,"maximized body and hidden icon");
                group[2].PerformClick(); Application.DoEvents();
                Check(split.WindowState==FormWindowState.Normal,"restore from initial maximize");
                split.Close();
            }
#if NETFRAMEWORK
            using (var legacy = new Form())
            using (var native = new MainMenu(new[] {new MenuItem("Native")}))
            {
                legacy.Controls.Add(new Panel {Dock=DockStyle.Fill});
                legacy.Menu=native;
                legacy.Show();
                var req=$"{legacy.Handle.ToInt64()}|{(long)owner}|283";
                Check(Entry.Probe(req)==50 && !legacy.Controls.OfType<ToolStrip>().Any(),
                    "native non-client menu retains its frame");
                legacy.Close();
            }
#endif
            Run(owner,f);
            Lights(f,3);
        }
        Check(SendMessageW(f.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,0)==0x4D414357,"detach");
        Border(f,false);
        Application.DoEvents();
        Check(!f.Controls.OfType<ToolStrip>().Any(b=>b.Name=="MacdowsTitleLights") && (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 &&
            editor.Parent==f && closes==1 && f.Visible,"native caption and content restored");
    }

    static void Fixed(nint owner, FormBorderStyle kind, bool icon)
    {
        using var f=new Form { FormBorderStyle=kind, ShowIcon=icon, Text="Dialog", Width=470, Height=310 };
        bool tool = kind is FormBorderStyle.FixedToolWindow or FormBorderStyle.SizableToolWindow;
        bool dialog = kind == FormBorderStyle.FixedDialog;
        if (dialog)
        {
            f.MaximizeBox=f.MinimizeBox=f.ShowIcon=false;
            f.Padding=new Padding(9);
        }
        if (kind==FormBorderStyle.Fixed3D) f.Padding=new Padding(4,8,12,16);
        var reserved=f.Padding;
        if (kind==FormBorderStyle.Fixed3D)
        {
            f.RightToLeft=RightToLeft.Yes;
            f.RightToLeftLayout=true;
        }
        var body = new TableLayoutPanel { Dock=DockStyle.Fill };
        var action = new Button { Dock=DockStyle.Bottom, Text="Cancel" };
        int clicks=0;
        action.Click+=(_,_)=>++clicks;
        f.Controls.Add(body);
        f.Controls.Add(action);
        f.Show();
        Application.DoEvents();
        Rectangle ScreenBounds(Control c)=>c.RectangleToScreen(c.ClientRectangle);
        var edge=ScreenBounds(f).Left;
        var area=ScreenBounds(body);
        var bottom=ScreenBounds(action);
        bool measured=DwmGetWindowAttribute(f.Handle,9,out var originalFrame,16)>=0 && originalFrame.Right>originalFrame.Left;
        int ext=GetWindowLongW(f.Handle,-20);
        var req=$"{f.Handle.ToInt64()}|{(long)owner}|283";
        Console.WriteLine($"{kind} icon={icon} ex={ext:X} body={area}");
        Check(Entry.Attach(req)==0,"fixed or tool frame");
        Application.DoEvents();
        var lamps=Lights(f,tool || dialog ? 1 : 3);
        Console.WriteLine($"mounted body={ScreenBounds(body)} ex={GetWindowLongW(f.Handle,-20):X}");
        Check(area==ScreenBounds(body) && bottom==ScreenBounds(action),"exact body and footer bounds");
        if(measured)
        {
            Check(DwmGetWindowAttribute(f.Handle,9,out var currentFrame,16)>=0,"visible frame available");
            Console.WriteLine($"frame {originalFrame.Left},{originalFrame.Top},{originalFrame.Right},{originalFrame.Bottom} -> {currentFrame.Left},{currentFrame.Top},{currentFrame.Right},{currentFrame.Bottom}");
            Check(originalFrame.Equals(currentFrame),"fixed visible rim");
            if(kind!=FormBorderStyle.SizableToolWindow)
            {
                var corner=new Point(f.Left+1,f.Top+1);
                var hit=SendMessageW(f.Handle,0x84,0,(corner.Y<<16)|(corner.X&65535));
                Check((long)hit is <10 or >17,"fixed corner cannot size");
            }
        }
        Check(lamps[0].Owner!.RectangleToScreen(lamps[0].Bounds).Left==ScreenBounds(f).Left,"full caption leading edge");
        action.PerformClick();
        SendMessageW(f.Handle,0x31a,0,0);
        Check(clicks==1 && Lights(f,tool || dialog ? 1 : 3)[0]==lamps[0],"business command and theme refresh");
        if (dialog || tool)
        {
            int wide=f.Width;
            Check(lamps.Length==3 && !lamps[1].Enabled && !lamps[2].Enabled,"fixed disabled pair");
            var bar=lamps[0].Owner!;
            using(var pixels=new Bitmap(bar.Width,bar.Height))
            {
                bar.DrawToBitmap(pixels,bar.ClientRectangle);
                for(int n=0;n<3;++n)
                {
                    var lamp=lamps[n];
                    int x=lamp.Bounds.Left+(lamp.Width+lamp.Padding.Left)/2;
                    int y=lamp.Bounds.Top+lamp.Height/2;
                    Check((pixels.GetPixel(x,y).ToArgb()&0xffffff)==(n==0 ? 0xff5f57 : 0x969696),
                        "rendered light color");
                }
            }
            lamps[1].PerformClick(); lamps[2].PerformClick();
            Check(f.WindowState==FormWindowState.Normal && clicks==1,"gray slots do not dispatch");
            f.Width=190;
            Application.DoEvents();
            Check(Lights(f,1).Length==1 && ScreenBounds(body).Top==area.Top,"compact fixed title");
            f.Width=wide;
            Application.DoEvents();
            Check(Lights(f,1).Length==3 && ScreenBounds(body)==area,"restore fixed width");
        }
        if (dialog)
        {
            reserved=new Padding(12,10,8,6);
            f.Padding=reserved;
            Application.DoEvents();
            Check(ScreenBounds(body).Left==edge+reserved.Left && ScreenBounds(action).Right==area.Right+9-reserved.Right &&
                Lights(f,1)[0]==lamps[0],"changing body padding keeps the original caption edge");
            area=ScreenBounds(body);
            bottom=ScreenBounds(action);
        }
        if (kind==FormBorderStyle.Fixed3D)
        {
            using var side = new Button { Dock=DockStyle.Left, Text="Side action" };
            side.Click+=(_,_)=>++clicks;
            f.Controls.Add(side);
            side.PerformClick();
            Check(clicks==2 && side.Top==body.Top && side.Bottom==action.Bottom &&
                (side.Right==body.Left || body.Right==side.Left) && Lights(f,3)[0]==lamps[0],
                "mirrored side command below the same caption");
            f.Controls.Remove(side);
            Check(area==ScreenBounds(body) && bottom==ScreenBounds(action),"side bar removal");
        }
        if (kind==FormBorderStyle.FixedSingle && icon)
        {
            f.FormBorderStyle=FormBorderStyle.Sizable;
            Application.DoEvents();
            Lights(f,3);
            Check(f.Padding==Padding.Empty,"sizing frame releases temporary padding");
            f.FormBorderStyle=kind;
            Application.DoEvents();
            Lights(f,3);
            f.ShowIcon=false;
            Application.DoEvents();
            Lights(f,3);
            ext|=1;
        }
        Check(SendMessageW(f.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,0)==0x4D414357,
            "fixed detach");
        Border(f,false);
        Application.DoEvents();
        Check(f.Padding==reserved && f.Controls.Count==2 && GetWindowLongW(f.Handle,-20)==ext && (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 &&
            !f.Controls.OfType<ToolStrip>().Any() && body.Parent==f,"latest border and caption restored");
        if (dialog) Check(area==ScreenBounds(body) && bottom==ScreenBounds(action),"latest content padding restored");
    }

    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(nint context);

    static void TabFooter(nint owner)
    {
        using var f=new Form { FormBorderStyle=FormBorderStyle.FixedSingle, MaximizeBox=false,
            MinimizeBox=true, Text="Settings", ClientSize=new Size(784,392) };
        var tabs=new TabControl { Dock=DockStyle.Fill };
        tabs.TabPages.Add("Options"); tabs.TabPages.Add("Review");
        var footer=new Panel { Height=51, Dock=DockStyle.Bottom };
        var action=new Button { Text="Check" };
        footer.Controls.Add(action);
        f.Controls.Add(tabs); f.Controls.Add(footer);
        f.Show(); Application.DoEvents();
        var before=tabs.RectangleToScreen(tabs.ClientRectangle);
        var lower=footer.RectangleToScreen(footer.ClientRectangle);
        int ex=GetWindowLongW(f.Handle,-20);
        Check(DwmGetWindowAttribute(f.Handle,9,out var frame,16)>=0,"tab frame measured");
        Check(Entry.Attach($"{f.Handle.ToInt64()}|{(long)owner}|283")==0,"dock tab and footer");
        Application.DoEvents();
        var items=Lights(f,2);
        Check(items.Length==3 && items[1].Enabled && !items[2].Enabled,"preserve disabled zoom slot");
        items[2].PerformClick();
        tabs.SelectedIndex=1;
        SendMessageW(f.Handle,0x31a,0,0);
        Check(f.WindowState==FormWindowState.Normal && tabs.SelectedIndex==1 &&
            tabs.RectangleToScreen(tabs.ClientRectangle)==before && footer.RectangleToScreen(footer.ClientRectangle)==lower &&
            DwmGetWindowAttribute(f.Handle,9,out var current,16)>=0 && current.Equals(frame),"stable tabs and outer edge");
        var zoomBefore=f.Bounds;
        if ((GetWindowLongW(f.Handle,-16)&0x40000)!=0) SendMessageW(f.Handle,0x112,0xf002,0); // SC_SIZE + WMSZ_RIGHT
        Check(zoomBefore==f.Bounds && f.Controls.Count>=3,"fixed size command ignored");
        int width=f.Width; f.Width=190; Application.DoEvents();
        Check(Lights(f,2).Length==2,"compact two-command caption");
        f.Width=width; Application.DoEvents();
        Check(Lights(f,2).Length==3,"disabled zoom slot returns");
        Check(SendMessageW(f.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,0)==0x4D414357 &&
            GetWindowLongW(f.Handle,-20)==ex && f.Controls.Count==2 && tabs.SelectedIndex==1 &&
            DwmGetWindowAttribute(f.Handle,9,out var restored,16)>=0 && restored.Equals(frame),"restore frame and current tab");
    }

    int closeCommands;
    protected override void WndProc(ref Message m)
    {
        if(m.Msg==0x112 && ((int)m.WParam&0xfff0)==0xf060) ++closeCommands;
        base.WndProc(ref m);
    }

    static void Pressed(nint owner)
    {
        using var f=new DockedFixture { Text="Window actions", Width=480, Height=300 };
        f.Controls.Add(new Panel { Dock=DockStyle.Fill });
        int closes=0, errors=0;
        bool veto=true;
        f.FormClosing+=(_,e)=>{++closes; e.Cancel=veto;};
        f.Show();
        Application.DoEvents();
        // State left by a cancelled system menu before the title was attached.
        EnableMenuItem(GetSystemMenu(f.Handle,false),0xf120,3);
        Check(Entry.Attach($"{f.Handle.ToInt64()}|{(long)owner}|283")==0,"attach docked title");
        var red=Lights(f,3)[0];
        var strip=red.Owner!;
        void Mouse(bool down,ToolStripItem? item=null)
        {
            var bounds=(item??red).Bounds;
            int x=bounds.Left+bounds.Width/2, y=bounds.Top+bounds.Height/2;
            SendMessageW(strip.Handle,down?0x201u:0x202u,down?1:0,(y<<16)|x);
        }
        void Held(string phase,Action change,bool live=false)
        {
            int start=closes, commands=f.closeCommands;
            Mouse(true);
            Check(red.Pressed,"press "+phase);
            change();
            Mouse(false);
            Application.DoEvents();
            Console.WriteLine($"{phase} close requests={closes-start} commands={f.closeCommands-commands} expected={(live?1:0)}");
            if(closes-start!=(live?1:0) || f.closeCommands-commands!=(live?1:0)) ++errors;
        }
        void Permission(uint command,uint flags)
        {
            var menu=GetSystemMenu(f.Handle,false);
            EnableMenuItem(menu,command,flags);
            SendMessageW(f.Handle,flags!=0?0x117u:0x125u,menu,0);
        }
        foreach(var expected in new[]{FormWindowState.Maximized, FormWindowState.Normal}) {
            Mouse(true,strip.Items[2]);
            Mouse(false,strip.Items[2]);
            Application.DoEvents();
            Check(f.WindowState==expected && strip.Items[2].Enabled, "immediate zoom "+expected);
        }
        Held("first click",()=>{},true);
        Held("close disabled then enabled",()=>{ Permission(0xf060,1); Permission(0xf060,0); });
        Held("unrelated permission",()=>{ Permission(0xf020,1); Permission(0xf020,0); },true);
        Held("hide and show",()=>{f.Hide(); f.Show();});
        Held("cancel mode",()=>SendMessageW(f.Handle,0x1f,0,0));
        Held("menu",()=>{SendMessageW(f.Handle,0x211,1,0); SendMessageW(f.Handle,0x212,1,0);});
        Held("move",()=>{SendMessageW(f.Handle,0x231,0,0); SendMessageW(f.Handle,0x232,0,0);});
        Held("app switch",()=>{SendMessageW(f.Handle,0x1c,0,0); SendMessageW(f.Handle,0x1c,1,0);});
        Held("capture transferred",()=>{f.Capture=true; f.Capture=false;});
        Held("theme",()=>SendMessageW(f.Handle,0x31a,0,0));
        Held("palette",()=>SendMessageW(f.Handle,0x15,0,0));
        Held("display",()=>SendMessageW(f.Handle,0x7e,32,0));
        Held("composition",()=>SendMessageW(f.Handle,0x31e,0,0));
        Held("accent",()=>SendMessageW(f.Handle,0x320,0,0));
        Held("nonclient preference",()=>SendMessageW(f.Handle,0x1a,0x2a,0));
        Held("resize",()=>f.Width+=32,true);
        Held("new click",()=>{},true);
        Check(errors==0,"docked press lifetime");
        foreach(var role in new[]{2,2,1}) {
            var old=f.WindowState;
            Mouse(true,strip.Items[role]);
            Mouse(false,strip.Items[role]);
            Application.DoEvents();
            var next=role==1?FormWindowState.Minimized:old==FormWindowState.Normal?
                FormWindowState.Maximized:FormWindowState.Normal;
            Check(f.WindowState==next && !strip.Capture,"mouse command "+next);
        }
        f.WindowState=FormWindowState.Normal;
        Application.DoEvents();
        veto=false;
        Held("accepted close",()=>{},true);
        Check(errors==0 && f.IsDisposed,"accepted close destroys the form");

    }

    static void Rebuild(nint owner,Form? parent)
    {
        using var f=new DockedFixture { Owner=parent, Text="Original", Width=480, Height=300 };
        if(parent!=null) f.MinimizeBox=f.MaximizeBox=false;
        using var old=new Panel { Dock=DockStyle.Fill };
        f.Controls.Add(old);
        f.Show();
        Application.DoEvents();
        Check(Entry.Attach($"{f.Handle.ToInt64()}|{(long)owner}|283")==0,"attach before page change");
        int count=parent==null?3:1;
        var red=Lights(f,count)[0];
        var bar=red.Owner!;
        int closes=0,actions=0;
        f.FormClosing+=(_,e)=>{++closes; e.Cancel=true;};
        var bounds=red.Bounds;
        int point=((bounds.Top+bounds.Height/2)<<16)|(bounds.Left+bounds.Width/2);
        SendMessageW(bar.Handle,0x201,1,point);
        Check(red.Pressed,"pressed before page change");
        var editor=new TextBox { Dock=DockStyle.Fill, Multiline=true, Text="sample" };
        var action=new Button { Dock=DockStyle.Bottom, Text="Business" };
        action.Click+=(_,_)=>++actions;
        f.SuspendLayout();
        f.Controls.Clear();
        f.Controls.Add(editor);
        f.Controls.Add(action);
        f.ResumeLayout(true);
        Console.WriteLine($"after swap style={GetWindowLongW(f.Handle,-16):X} strip={bar.Parent==f} visible={bar.Visible}");
        Check(bar.Parent==f && bar.Visible && Lights(f,count)[0]==red && bar.Bottom==editor.Top &&
            editor.Bottom==action.Top,"recovered docked title before repaint");
        SendMessageW(bar.Handle,0x202,0,point);
        Check(closes==0 && !bar.Capture,"stale press discarded");
        editor.Select(1,3);
        action.PerformClick();
        red.PerformClick();
        Check(actions==1 && editor.SelectedText=="amp" && closes==1,"new action, selection and close veto");
        f.Controls.Clear();
        Check((GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 && bar.Parent==null,"unmatched layout restores native frame");
        f.Controls.Add(editor);
        Check(Lights(f,count)[0].Owner!.Bottom==editor.Top,"new fill reclaims title");
        f.SuspendLayout();
        f.Controls.Clear();
        bar.Dispose();
        f.Controls.Add(editor);
        f.ResumeLayout(true);
        var fresh=Lights(f,count)[0];
        Check(fresh!=red && fresh.Owner!.Bottom==editor.Top,"disposed strip regenerated in original dock layout");
        red.PerformClick();
        Check(closes==1,"discarded red cannot close replacement");
        fresh.PerformClick();
        Check(closes==2,"replacement red can request close");
        var rebuilt=fresh.Owner!;
        SendMessageW(rebuilt.Handle,0x201,1,point);
        Check(fresh.Pressed,"pressed before clearing toolbar items");
        rebuilt.Items.Clear();
        var extra=new ToolStripMenuItem("Business");
        extra.Click+=(_,_)=>++actions;
        rebuilt.Items.Add(extra);
        fresh.PerformClick();
        Check(closes==2,"removed red is immediately inert");
        rebuilt.Refresh(); // synchronous paint before posted callbacks
        Check(rebuilt.Items.Count==6,"title items restored on synchronous repainted strip");
        var next=Lights(f,count)[0];
        SendMessageW(rebuilt.Handle,0x202,0,point);
        Check(next!=fresh && closes==2 && !rebuilt.Capture,"clear cancels press without replacing strip");
        next.Dispose();
        Application.DoEvents();
        var last=Lights(f,count)[0];
        extra.PerformClick();
        Check(actions==2 && extra.Owner==rebuilt && extra.Available && extra.Enabled && rebuilt.Items[0]==last,
            "business command added during refresh survives both repairs");
        last.PerformClick();
        Check(closes==3 && last!=next && rebuilt.Items.Count==6 && editor.SelectedText=="amp",
            "single disposed light recovers and keeps body selection");
        action.Dispose();
        if(parent==null) Rebuild(owner,f);
        Check(SendMessageW(f.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,0)==0x4D414357 &&
            (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 && f.Controls.Count==1 && editor.Parent==f,
            "latest page survives detach");
    }

    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(nint h, string key, nint value);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern nint RemoveProp(nint h, string key);
    [DllImport("user32.dll")] static extern nint GetActiveWindow();
    [DllImport("user32.dll")] static extern nint SetActiveWindow(nint h);
    const string ReadyKey = "WindowChanger.DwmPresentation.Ready.v1";
    const string SentKey = "WindowChanger.DwmPresentation.Sent.v1";
    const string RequestKey = "Macdows.WindowStyler.Request.v1";

    sealed class PresentationReceiver : Form
    {
        readonly uint hint=RegisterWindowMessage("WindowChanger.DwmPresentation.v1");
        public int Count;
        public nint Last;
        protected override void WndProc(ref Message m)
        {
            if (m.Msg==hint) {Count++;Last=m.LParam;return;}
            base.WndProc(ref m);
        }
    }

    static void OwnedDialogs()
    {
        using var receiver = new PresentationReceiver();
        var controller=receiver.Handle;
        using var host=new Form();
        Check(SetProp(host.Handle,"Macdows.WindowStyler.Host.Parent.v2",controller),"controller parent");
        using var root=new Form {Text="Owner",ClientSize=new Size(540,300)};
        root.Controls.Add(new Panel {Dock=DockStyle.Fill});
        root.Show();
        Application.DoEvents();
        var h=root.Handle;
        Check(Entry.Attach($"{h.ToInt64()}|{host.Handle.ToInt64()}|283")==0,"dialog owner attached");
        var parentLease=GetProp(h,"Macdows.WindowStyler.OwnerLease.v1");
        // Inactive test desktops cannot use foreground activation.
        void ReturnFocus() {SetActiveWindow(h);Application.DoEvents();}
        void Transfer(Form next)
        {
            ReturnFocus();
            SetActiveWindow(next.Handle);
            Application.DoEvents();
            Check(GetActiveWindow()==next.Handle,"direct active window");
        }
        using var child=new Form {Text="Details",ClientSize=new Size(460,260),ShowInTaskbar=false};
        child.Controls.Add(new Panel {Dock=DockStyle.Fill});
        child.Show(root);Application.DoEvents();
        var c=child.Handle;
        Check(receiver.Count==0 && GetProp(c,SentKey)==0,"paused controller has no hint");
        Check(SetProp(controller,ReadyKey,controller),"enable presentation");
        using(var other=new Form {Text="Not owned"}) {
            ReturnFocus();other.Show();Application.DoEvents();
            Check(receiver.Count==0 && GetProp(other.Handle,SentKey)==0,"unrelated form ignored");
        }
        Check(SetProp(c,RequestKey,controller),"pending request fixture");
        Transfer(child);
        Check(receiver.Count==0 && GetProp(c,SentKey)==0,"direct request wins");
        RemoveProp(c,RequestKey);
        ReturnFocus();
        SetActiveWindow(c);SetActiveWindow(h);Application.DoEvents();
        Check(GetActiveWindow()==h && receiver.Count==0 && GetProp(c,SentKey)==0,"focus return cancels hint");
        Transfer(child);
        Check(receiver.Count==1 && receiver.Last==c && GetProp(c,SentKey)==controller,"one owned dialog hint");
        Transfer(child);
        Check(receiver.Count==1,"repeat activation is silent");
        RemoveProp(c,SentKey);
        ReturnFocus();
        SetActiveWindow(c);
        Check(SendMessageW(h,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),host.Handle,0)==0x4D414357,
              "detach before queued notification");
        Application.DoEvents();
        Check(parentLease!=0 && GetProp(h,"Macdows.WindowStyler.OwnerLease.v1")==0 && receiver.Count==1 &&
              GetProp(c,SentKey)==0,"detached owner cannot present child");
        RemoveProp(controller,ReadyKey);
    }

    static void SizedPanels(nint owner)
    {
        using var f=new DockedFixture { Text="Docked panels", ClientSize=new Size(660,420) };
        var head=new Panel { Dock=DockStyle.Top,Height=80 };
        var body=new Panel { Dock=DockStyle.Fill };
        body.Controls.Add(new TabControl { Dock=DockStyle.Fill });
        f.Controls.Add(body);
        f.Controls.Add(head);
        f.Show();
        Application.DoEvents();
        var original=f.Bounds;
        var header=head.RectangleToScreen(head.ClientRectangle);
        var content=body.RectangleToScreen(body.ClientRectangle);
        Check(Entry.Attach($"{f.Handle.ToInt64()}|{(long)owner}|283")==0,"panel attach");
        Application.DoEvents();
        var lamps=Lights(f,3);
        void Stable(string state)
        {
            Console.WriteLine($"panel {state} original={original} current={f.Bounds} restore={f.RestoreBounds}");
            Check(f.WindowState==FormWindowState.Normal && f.Bounds==original && f.RestoreBounds.Size==original.Size &&
                  head.RectangleToScreen(head.ClientRectangle)==header &&
                  body.RectangleToScreen(body.ClientRectangle)==content,state);
        }
        Stable("panels keep both original rows");
        lamps[2].PerformClick(); Application.DoEvents();
        Check(f.WindowState==FormWindowState.Maximized,"panel maximize");
        lamps[2].PerformClick(); Application.DoEvents();
        Stable("panel zoom restores client-sized window");
        lamps[1].PerformClick(); Application.DoEvents();
        Check(f.WindowState==FormWindowState.Minimized,"panel minimize");
        f.WindowState=FormWindowState.Normal; Application.DoEvents();
        Stable("panel minimize restores client-sized window");
        f.WindowState=FormWindowState.Maximized; Application.DoEvents();
        var custom=new Size(original.Width+19,original.Height+13);
        f.Size=custom;
        f.WindowState=FormWindowState.Normal; Application.DoEvents();
        Check(f.Size==custom && f.RestoreBounds.Size==custom,"maximized form accepts a new restore size");
        int requested=f.Height+lamps[0].Owner!.Height;
        f.Height=requested; Application.DoEvents();
        Check(f.Height==requested,"explicit title-height resize remains available");
        Check(SendMessageW(f.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,0)==0x4D414357 &&
              f.Height==requested && f.Controls.Count==2,"panel handback preserves requested size");
    }

    [STAThread] static int Main()
    {
        try
        {
            if (Environment.GetCommandLineArgs().Contains("--per-monitor"))
                Check(SetProcessDpiAwarenessContext(-4),"per-monitor DPI mode");
            Application.EnableVisualStyles();
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            using var controller=new Form();
            // .NET Framework may report an older OS version without a manifest.
            int color=-1;
            borderSupported=!SystemInformation.HighContrast && DwmSetWindowAttribute(controller.Handle,34,ref color,4)>=0;
            if (Environment.GetCommandLineArgs().Contains("--rebuild")) { Rebuild(controller.Handle,null); return 0; }
            if (Environment.GetCommandLineArgs().Contains("--pressed")) { Pressed(controller.Handle); return 0; }
            OwnedDialogs();
            if (Environment.GetCommandLineArgs().Contains("--dialogs")) return 0;
            SizedPanels(controller.Handle);
            foreach(var kind in new[] { FormBorderStyle.FixedSingle, FormBorderStyle.FixedDialog, FormBorderStyle.Fixed3D,
                FormBorderStyle.FixedToolWindow, FormBorderStyle.SizableToolWindow }) Fixed(controller.Handle,kind,true);
            Fixed(controller.Handle,FormBorderStyle.FixedSingle,false);
            TabFooter(controller.Handle);
            if (!Environment.GetCommandLineArgs().Contains("--frames")) Run(controller.Handle,null);
            Console.WriteLine("checks="+count);
            return 0;
        }
        catch(Exception e) { Console.WriteLine("FAIL "+e); return 1; }
    }
}
