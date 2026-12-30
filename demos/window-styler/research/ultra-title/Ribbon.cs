using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using Infragistics.Win;
using Infragistics.Win.UltraWinToolbars;

class RibbonCheck : IUIElementCreationFilter, IUIElementDrawFilter
{
    RibbonCaptionAreaUIElement caption;
    readonly List<RibbonCaptionButtonUIElement> originals = new List<RibbonCaptionButtonUIElement>();
    UIElement system, quick, customize, help;
    int draws;
    bool firstLeft;
    static int checks;

    public bool BeforeCreateChildElements(UIElement parent) { return false; }
    public void AfterCreateChildElements(UIElement parent)
    {
        if (!(parent is RibbonCaptionAreaUIElement)) return;
        caption = (RibbonCaptionAreaUIElement)parent;
        originals.Clear();
        system = quick = customize = help = null;
        foreach (UIElement item in caption.ChildElements) {
            var button = item as RibbonCaptionButtonUIElement;
            if (button != null) {
                if (button.GetContext(typeof(Enum)).ToString() == "ContextHelp") help = button;
                else originals.Add(button);
            } else if (item is QatTopAreaUIElement) quick = item;
            else if (item is QatQuickCustomizeToolUIElement) customize = item;
            else if (item is PopupToolUIElement) system = item;
        }
    }
    public DrawPhase GetPhasesToFilter(ref UIElementDrawParams p)
    {
        return p.Element is RibbonCaptionAreaUIElement ? DrawPhase.BeforeDrawElement : DrawPhase.None;
    }
    public bool DrawElement(DrawPhase phase, ref UIElementDrawParams p)
    {
        if (p.Element == caption && draws++ == 0) firstLeft = Correct();
        return false;
    }
    ButtonUIElement Lamp(int slot) { return caption.ChildElements[slot] as ButtonUIElement; }
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr hwnd,int key,out Rectangle frame,int size);
    [DllImport("user32.dll")] static extern bool LogicalToPhysicalPointForPerMonitorDPI(IntPtr hwnd,ref Point pt);
    static bool AtEdge(Control owner, Rectangle bounds, int slot)
    {
        var top=owner.TopLevelControl;
        var screen=owner.RectangleToScreen(bounds);
        Point p=new Point(screen.Left+screen.Width/2,screen.Top+screen.Height/2);
        Point q=new Point(p.X+screen.Width,p.Y);
        Rectangle frame;
        if (DwmGetWindowAttribute(top.Handle,9,out frame,16)<0 ||
            !LogicalToPhysicalPointForPerMonitorDPI(top.Handle,ref p) ||
            !LogicalToPhysicalPointForPerMonitorDPI(top.Handle,ref q) || q.X<=p.X) return false;
        int delta=p.X-frame.Left;
        double expected=(q.X-p.X)*(.9+slot);
        Console.WriteLine("slot {0} DWM offset={1} expected={2}",slot,delta,expected);
        return Math.Abs(delta-expected)<=1;
    }
    bool Correct()
    {
        var lamp = Lamp(0);
        return lamp != null && lamp.Enabled && originals.Count > 0 &&
            originals.All(key => !key.Enabled && !caption.ChildElements.Contains(key)) &&
            AtEdge(caption.Control,lamp.Rect,0);
    }
    static void Check(bool yes, string text)
    {
        Console.WriteLine((yes ? "PASS " : "FAIL ") + text);
        if (!yes) throw new InvalidOperationException(text);
        checks++;
    }
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr w,int message,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")] static extern bool GetKeyboardState([Out] byte[] state);
    [DllImport("user32.dll")] static extern bool SetKeyboardState(byte[] state);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr w,string key);
#if CONTROLLER
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr window,int index);
    bool Measured(IntPtr h)
    {
        int msg=RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
        for(int i=0;i<3;++i) {
            var lamp=Lamp(i);
            if(lamp==null) return false;
            int x=SendMessage(h,msg,new IntPtr(16),new IntPtr(i)).ToInt32();
            int y=SendMessage(h,msg,new IntPtr(17),new IntPtr(i)).ToInt32();
            var box=caption.Control.RectangleToScreen(lamp.Rect);
            Console.WriteLine("slot {0} {1} center {2},{3}",i,box,x,y);
            if(x!=box.Left+box.Width/2 || y!=box.Top+box.Height/2) return false;
        }
        return true;
    }
    static bool Retired(IntPtr h)
    {
        if((GetWindowLongW(h,-16)&0x00400000)!=0)return false;
        var info=Marshal.AllocHGlobal(140);
        try {
            Marshal.WriteInt32(info,140);
            SendMessage(h,0x033f,IntPtr.Zero,info);
            foreach(int role in new[]{2,3,5}) {
                if(Marshal.ReadInt32(info,20+role*4)!=0x8001)return false;
                for(int n=0;n<16;n+=4) if(Marshal.ReadInt32(info,44+role*16+n)!=0)return false;
            }
            return true;
        } finally {Marshal.FreeHGlobal(info);}
    }
#endif
    static Point Center(UIElement item)
    {
        var r=item.Rect;
        return new Point(r.Left+r.Width/2,r.Top+r.Height/2);
    }
    static void Mouse(Control window,int message,Point p)
    {
        var state=new byte[256];
        if(!GetKeyboardState(state)) throw new InvalidOperationException("input state unavailable");
        state[1]=(byte)(message==513?128:0);
        if(!SetKeyboardState(state)) throw new InvalidOperationException("test queue unavailable");
        SendMessage(window.Handle,message,new IntPtr(message==513?1:0),new IntPtr((p.Y<<16)|(p.X&65535)));
    }
    static void Click(UIElement item)
    {
        var p=Center(item);
        var w=item.Control;
        Mouse(w,512,p);Mouse(w,513,p);Mouse(w,514,p);
        Application.DoEvents();
    }
    static void Pump(Form form) { form.Refresh(); Application.DoEvents(); }
    void Run(string[] args)
    {
        using (var form = new Form()) using (var manager = new UltraToolbarsManager()) {
            form.Text="Ribbon commands";
            form.Size=new Size(810,480);
            form.RightToLeftLayout = args.Length==1;
            if (form.RightToLeftLayout) form.RightToLeft = RightToLeft.Yes;
            manager.DockWithinContainer=form;
            manager.CreationFilter=this;
            manager.DrawFilter=this;
            foreach (var edge in new[]{DockedPosition.Left,DockedPosition.Right,DockedPosition.Top,DockedPosition.Bottom}) {
                var area=new UltraToolbarsDockArea();
                area.DockedPosition=edge;
                area.ToolbarsManager=manager;
                form.Controls.Add(area);
            }
            manager.Style=Infragistics.Win.UltraWinToolbars.ToolbarStyle.Office2010;
#if STANDARD
            manager.FormDisplayStyle=FormDisplayStyle.Standard;
            bool glass=manager.IsGlassSupported;
#else
            manager.Office2007UICompatibility=false;
            manager.IsGlassSupported=false;
            manager.FormDisplayStyle=FormDisplayStyle.RoundedSizable;
#endif
            manager.Ribbon.FileMenuStyle=FileMenuStyle.None;
            manager.Ribbon.Tabs.Add("Home");
            var tool=new ButtonTool("Save");
            tool.SharedProps.Caption="Save";
            manager.Tools.Add(tool);
#if STANDARD
            manager.Ribbon.QuickAccessToolbar.Visible=false;
#else
            manager.Ribbon.QuickAccessToolbar.Visible=true;
            manager.Ribbon.QuickAccessToolbar.Tools.AddTool("Save");
#endif
            manager.Ribbon.Visible=true;
            int saved=0,closing=0,helps=0;
            form.HelpButtonClicked+=delegate(object sender,System.ComponentModel.CancelEventArgs e){helps++;e.Cancel=true;};
            manager.ToolClick+=delegate(object sender, ToolClickEventArgs e) { if(e.Tool.Key=="Save") saved++; };
            form.FormClosing+=delegate(object sender,FormClosingEventArgs e){closing++;e.Cancel=true;};
#if STANDARD
            var originalHandle=form.Handle;
            var client=form.ClientSize;
#if !CONTROLLER
            var session=(IDisposable)typeof(Macdows.WinFormsInline.UltraRibbonTitle)
                .GetMethod("Attach",System.Reflection.BindingFlags.Static|System.Reflection.BindingFlags.NonPublic)
                .Invoke(null,new object[]{form});
#endif
#elif !CONTROLLER
            var session=new Macdows.WinFormsInline.UltraRibbonTitle(manager);
#endif
#if MAXIMIZED
            var body=new Panel { Dock=DockStyle.Fill };
            form.Controls.Add(body);
            body.BringToFront();
            form.WindowState=FormWindowState.Maximized;
#endif
            form.Show(); Pump(form);
#if MAXIMIZED
            var prior=form.Controls.Cast<Control>().ToDictionary(c=>c,c=>c.Bounds);
            client=form.ClientSize;
#endif
#if CONTROLLER
#if STANDARD
            int visibilityChanges=0;
            if(args.Length==2) {
                Check(form.Visible && manager.FormDisplayStyle==FormDisplayStyle.Standard &&
                    GetPropW(form.Handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero,
                    "visible native Standard before controller");
                form.VisibleChanged+=delegate{visibilityChanges++;};
                draws=0;
                firstLeft=false;
            }
#endif
            if(args.Length==2) using(var created=EventWaitHandle.OpenExisting(args[1]+"-created")) created.Set();
            var wait=System.Diagnostics.Stopwatch.StartNew();
            while (wait.ElapsedMilliseconds<4000 && GetPropW(form.Handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero) {
                Application.DoEvents();Thread.Sleep(10);
            }
            Pump(form);
            Console.WriteLine("controller watch={0} claim={1} filter={2} managed={3} first={4}",
                GetPropW(form.Handle,"Macdows.WindowStyler.Forms.Tools.v1"),GetPropW(form.Handle,"Macdows.WindowStyler.Owner.v1"),
                manager.CreationFilter.GetType().Name,AppDomain.CurrentDomain.GetAssemblies().Any(a=>a.GetName().Name.StartsWith("MacdowsFormsManaged")),firstLeft);
            Check(GetPropW(form.Handle,"Macdows.WindowStyler.Adapter.v1").ToInt64()==283, "controller owns Ribbon");
#if STANDARD
            if (args.Length==2)
                Check(draws>0 && firstLeft && visibilityChanges==0,"first integrated draw left without hide/show");
#endif
            if (args.Length==3 && args[2]=="first") {
                Console.WriteLine("synchronous={0} timing={1}",
                    GetPropW(form.Handle,"Macdows.WindowStyler.Startup.Synchronous.v1"),
                    GetPropW(form.Handle,"Macdows.WindowStyler.AttachTiming.v1"));
                Check(draws>0 && firstLeft,"first native draw left and originals retired");
            }
#else
            Check(draws>0 && firstLeft,"first native draw left and originals retired");
#endif
            Console.WriteLine("formMirror={0} firstLeft={1} draws={2}",form.IsMirrored,firstLeft,draws);
            if (args.Length==1) Check(form.IsMirrored,"mirrored form");
            Check(AtEdge(caption.Control,Lamp(0).Rect,0) && AtEdge(caption.Control,Lamp(1).Rect,1) &&
                AtEdge(caption.Control,Lamp(2).Rect,2), "centers from physical left of DWM frame");
            Check(Correct() && originals.Count==3,"three original caption keys disabled and removed");
#if CONTROLLER
            Check(Measured(form.Handle),"centers match toolkit rectangles");
#if STANDARD
            Check(Retired(form.Handle),"integrated system commands retired");
#endif
#endif
#if MAXIMIZED
            Check(form.WindowState==FormWindowState.Maximized && originalHandle==form.Handle,
                "maximized integrated caption");
            var stale=Lamp(0).AccessibilityInstance;
#else
#if STANDARD
            Console.WriteLine("same={0} client={1}->{2} mode={3} glass={4} border={5} quick={6} policy={7}",
                originalHandle==form.Handle,client,form.ClientSize,manager.FormDisplayStyle,manager.IsGlassSupported,
                form.FormBorderStyle,quick!=null,manager.Ribbon.QuickAccessToolbar.Visible);
            Check(originalHandle==form.Handle && form.ClientSize==client &&
                manager.FormDisplayStyle==FormDisplayStyle.StandardWithRibbon && !manager.IsGlassSupported &&
                form.FormBorderStyle==FormBorderStyle.Sizable && !manager.Ribbon.QuickAccessToolbar.Visible,"single integrated row, same HWND, client size and QAT policy");
            manager.Ribbon.QuickAccessToolbar.Tools.AddTool("Save");
            Pump(form);
#endif
            Check(system!=null && quick!=null && customize!=null && caption.ChildElements.Contains(system) &&
                caption.ChildElements.Contains(quick) && caption.ChildElements.Contains(customize), "system menu, QAT and customize nodes retained");
            Console.WriteLine("inside={0} mirror={1} lamps={2} {3} {4} system={5} quick={6}",caption.RectInsideBorders,caption.Control.IsMirrored,
                Lamp(0).Rect,Lamp(1).Rect,Lamp(2).Rect,system.Rect,quick.Rect);
            int slot=(20*caption.Control.DeviceDpi+48)/96;
            Check(Lamp(0).Rect.Width==slot && Lamp(1).Rect.Width==slot && Lamp(2).Rect.Width==slot,
                "shared Ribbon slots");
            Check(caption.ElementFromPoint(Center(Lamp(0)))==Lamp(0) &&
                !Lamp(2).Rect.IntersectsWith(system.Rect), "native hit and separate system slot");
            Click(quick);
            Check(saved==1,"original quick access command");
            var old=Lamp(0);
            var oldAction=old.AccessibilityInstance;
            var dock=old.Control;
            var pos=Center(old);
            Mouse(dock,512,pos);Mouse(dock,513,pos);
            Check(old.IsMouseDown,"red armed");
#if STANDARD
            manager.Ribbon.QuickAccessToolbar.Tools.Clear();
#else
            manager.Ribbon.QuickAccessToolbar.Visible=false;
#endif
            Pump(form);
            Mouse(dock,514,pos);oldAction.DoDefaultAction();
            Check(closing==0 && Correct() && quick==null && Lamp(0)!=old,"QAT rebuild cancels stale input");
            Console.WriteLine("green name={0} enabled={1}",Lamp(2).AccessibilityInstance.Name,Lamp(2).Enabled);
            Click(Lamp(2)); Pump(form);
            Console.WriteLine("state={0} current={1}",form.WindowState,Correct());
            Check(form.WindowState==FormWindowState.Maximized && Correct(), "native maximize and relayout");
            Console.WriteLine("green name={0} enabled={1}",Lamp(2).AccessibilityInstance.Name,Lamp(2).Enabled);
            Click(Lamp(2)); Pump(form);
            Console.WriteLine("state={0} current={1}",form.WindowState,Correct());
            Check(form.WindowState==FormWindowState.Normal && Correct(),"native restore");
            Click(Lamp(1)); Pump(form);
            Check(form.WindowState==FormWindowState.Minimized,"native minimize");
            form.WindowState=FormWindowState.Normal; Pump(form);
#if !CONTROLLER && !STANDARD
            manager.FormDisplayStyle=FormDisplayStyle.Standard;
            Pump(form);
            Check(!session.Active && manager.FormDisplayStyle==FormDisplayStyle.Standard,"system title left with host");
            manager.FormDisplayStyle=FormDisplayStyle.RoundedFixed;
            Pump(form);
            Check(session.Active && Correct(),"rounded caption rebuilt after standard frame");
#endif
            form.MinimizeBox=false; form.MaximizeBox=false; form.HelpButton=true; Pump(form);
            Check(Correct() && originals.Count==1 && help!=null && help.Enabled &&
                caption.ChildElements.Contains(help),"single red plus original help");
            Click(help);
            Check(helps==1 && closing==0,"original context help command");
            Click(Lamp(0));
            Check(closing==1 && form.Visible,"original close veto");
            var stale=Lamp(0).AccessibilityInstance;
#endif
#if CONTROLLER
            using(var ready=EventWaitHandle.OpenExisting(args[1]))
            using(var resume=EventWaitHandle.OpenExisting(args[1]+"-resume")) {
                ready.Set();
                var until=System.Diagnostics.Stopwatch.StartNew();
                while(!resume.WaitOne(10) && until.ElapsedMilliseconds<7000) Application.DoEvents();
            }
#else
            session.Dispose();
#endif
            stale.DoDefaultAction();
#if STANDARD
            Pump(form);
#if CONTROLLER
            if(args.Length==2) Check(visibilityChanges==0 && form.Visible,"handoff kept window visible");
#endif
#if CONTROLLER
            Check((GetWindowLongW(form.Handle,-16)&0xc00000)==0xc00000,"native caption restored");
#endif
#if MAXIMIZED
            Check(client==form.ClientSize && prior.All(i=>i.Key.Bounds==i.Value), "maximized child geometry restored");
            int expectedClosing=0;
#else
            int expectedClosing=1;
#endif
            Check(closing==expectedClosing && originalHandle==form.Handle && manager.IsGlassSupported==glass &&
                manager.FormDisplayStyle==FormDisplayStyle.Standard && originals.Count==0 &&
                manager.CreationFilter==this,"restore host frame, glass, filter and disarm stale action");
#else
            Check(closing==1 && originals.All(k=>k.Enabled && caption.ChildElements.Contains(k)), "release restored current policy");
            Click(originals[0]);
            Check(closing==2,"original close available after release");
#if CONTROLLER
            Check(GetPropW(form.Handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero &&
                SendMessage(form.Handle,RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1"),
                    new IntPtr(13),IntPtr.Zero)==IntPtr.Zero, "released window has no title handler");
#endif
#endif
            Console.WriteLine("completed checks="+checks);
        }
    }
    [STAThread] static int Main(string[] args)
    {
#if CONTROLLER
        Console.SetOut(new StreamWriter(args[0]) {AutoFlush=true});
#endif
        try {
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += delegate(object sender, ThreadExceptionEventArgs e) {
                Console.WriteLine(e.Exception);
                Environment.Exit(3);
            };
            Application.EnableVisualStyles();
            new RibbonCheck().Run(args);
            return 0;
        } catch(Exception e) {Console.WriteLine(e);return 1;}
    }
}
