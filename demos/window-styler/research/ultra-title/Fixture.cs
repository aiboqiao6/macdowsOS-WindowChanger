using System;
using System.Drawing;
using System.Windows.Forms;
using System.Threading;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;
using Infragistics.Win;
using Infragistics.Win.UltraWinToolbars;

class Fixture : IUIElementCreationFilter, IUIElementDrawFilter {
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
    Control lastDraw;
    int firstDraws;
    bool badFirst;
    public DrawPhase GetPhasesToFilter(ref UIElementDrawParams p) {
        return p.Element is FloatingToolbarCaptionAreaUIElement ? DrawPhase.BeforeDrawElement : DrawPhase.None;
    }
    public bool DrawElement(DrawPhase phase, ref UIElementDrawParams p) {
        var caption = p.Element as FloatingToolbarCaptionAreaUIElement;
        if (caption==null || caption.Control==lastDraw) return false;
        lastDraw=caption.Control;
        firstDraws++;
        var lamp=caption.ChildElements.Count==0?null:caption.ChildElements[0] as ButtonUIElement;
        bool good=lamp!=null && lamp.Enabled && lamp!=source && source!=null && !source.Enabled &&
            !caption.ChildElements.Contains(source) && AtEdge(caption.Control,lamp.Rect,0);
        badFirst|=!good;
        Console.WriteLine("first caption draw #{0} left={1} owner={2} adapter={3}",firstDraws,good,
            GetPropW(lastDraw.Handle,"Macdows.WindowStyler.Owner.v1"),GetPropW(lastDraw.Handle,"Macdows.WindowStyler.Adapter.v1"));
        return false;
    }
    FloatingToolbarCaptionAreaUIElement found;
    FloatingToolbarCloseButtonUIElement source;
    TextUIElement title;
    QuickCustomizeToolUIElement customize;
    FloatingToolbarWindowBase Window { get { return (FloatingToolbarWindowBase)found.Control; } }
    ButtonUIElement Lamp { get { return found.ChildElements[0] as ButtonUIElement; } }
    static int checks;
    static void Check(bool value, string message) {
        if(!value) throw new InvalidOperationException(message);
        Console.WriteLine("PASS "+message);
        ++checks;
    }
    public bool BeforeCreateChildElements(UIElement parent) { return false; }
    public void AfterCreateChildElements(UIElement parent) {
        if(!(parent is FloatingToolbarCaptionAreaUIElement)) return;
        found=(FloatingToolbarCaptionAreaUIElement)parent;
        title=null;source=null;customize=null;
        foreach(UIElement item in parent.ChildElements) {
            if(item is FloatingToolbarCloseButtonUIElement) source=(FloatingToolbarCloseButtonUIElement)item;
            if(item is TextUIElement) title=(TextUIElement)item;
            if(item is QuickCustomizeToolUIElement) customize=(QuickCustomizeToolUIElement)item;
        }
    }
    static Point Center(UIElement element) {
        var r=element.Rect;
        return new Point(r.Left+r.Width/2,r.Top+r.Height/2);
    }
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr w,int message,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")] static extern bool GetKeyboardState([Out] byte[] state);
    [DllImport("user32.dll")] static extern bool SetKeyboardState(byte[] state);
    static void Mouse(Control window,int message,Point p) {
        // Match the native left key bit in the fixture UI thread's queue.
        if(message==513 || message==514) {
            var state=new byte[256];
            if(!GetKeyboardState(state)) throw new InvalidOperationException("input state unavailable");
            state[1]=(byte)(message==513?128:0);
            if(!SetKeyboardState(state)) throw new InvalidOperationException("test queue unavailable");
        }
        SendMessage(window.Handle,message,new IntPtr(message==513?1:0),new IntPtr((p.Y<<16)|(p.X&65535)));
    }
    static void Click(UIElement item) {
        var p=Center(item);
        var w=item.Control;
        Mouse(w,512,p);Mouse(w,513,p);Mouse(w,514,p);
        Application.DoEvents();
    }
#if CONTROLLER
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int RegisterWindowMessageW(string name);
    static readonly int diagnostics=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
    int Metric(int key) { return SendMessage(Window.Handle,diagnostics,new IntPtr(key),IntPtr.Zero).ToInt32(); }
#endif
    void Verify(string label) {
        var lamp=Lamp;
        Console.WriteLine("{0} caption={1} lamp={2} text={3} customize={4}",label,found.Rect,
            lamp==null ? Rectangle.Empty : lamp.Rect,title.Rect,customize==null?Rectangle.Empty:customize.Rect);
        Check(lamp!=null && lamp!=source && lamp.Enabled && !source.Enabled &&
            !found.ChildElements.Contains(source) && AtEdge(found.Control,lamp.Rect,0) &&
            lamp.Rect.Width==(20*found.Control.DeviceDpi+48)/96 &&
            title.Rect.Left>=lamp.Rect.Right && title.Parent==found && title.Text==Window.Toolbar.Text &&
            found.ElementFromPoint(Center(lamp))==lamp,"native leftmost lamp, original retired and caption preserved");
#if CONTROLLER
        Check(Metric(9)==lamp.Rect.Width && Metric(10)==lamp.Rect.Height && Metric(12)==0 && Metric(15)==0,
            "controller reports current floating lamp and retired original");
#endif
        if(customize!=null) {
            var hit=found.ElementFromPoint(Center(customize));
            Check(customize.Enabled && (hit==customize || hit.Parent==customize) &&
                customize.Rect.Left>=title.Rect.Right,"quick customize remains in original caption and hittable");
        }
    }
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr w,string key);
    [DllImport("user32.dll")] static extern uint GetWindowLongW(IntPtr w,int index);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr w,uint type);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w,StringBuilder name,int bytes);
    static void Trace(Control w) {
        var name=new StringBuilder(255);
        GetClassNameW(w.Handle,name,255);
        Console.WriteLine("hwnd={0} class={1} style={2:x8} extended={3:x8} owner={4} adapter={5} synchronous={6} label={7}",
            w.Handle,name,GetWindowLongW(w.Handle,-16),GetWindowLongW(w.Handle,-20),GetWindow(w.Handle,4),
            GetPropW(w.Handle,"Macdows.WindowStyler.Adapter.v1"),GetPropW(w.Handle,"Macdows.WindowStyler.Startup.Synchronous.v1"),w.Text);
    }

    // Edge-only layout on a derived host leaves its own client drawing
    // unclaimed. A plain Form also qualifies for the standard docked title.
    sealed class CustomHost : Form {}
    [STAThread] static int Main(string[] args) {
#if CONTROLLER
        bool both=args.Length==3 && args[2]=="both";
        bool fresh=both || (args.Length==3 && args[2]=="first");
        if((args.Length!=2 && !fresh) || File.Exists(args[0]))return 7;
        Console.SetOut(new StreamWriter(args[0]) {AutoFlush=true});
#endif
        try {
            Application.EnableVisualStyles();
#if CONTROLLER
            using (Form owner = both ? new Form() : new CustomHost())
#else
            using (Form owner = new Form())
#endif
            using (var manager = new UltraToolbarsManager()) {
                owner.Text="Floating tools";
                owner.Size=new Size(700,450);
                manager.DockWithinContainer=owner;
                var observe=new Fixture();
                manager.CreationFilter=observe;
                manager.DrawFilter=observe;
                foreach(DockedPosition style in new[]{DockedPosition.Left,DockedPosition.Right,DockedPosition.Top,DockedPosition.Bottom}) {
                    var area=new UltraToolbarsDockArea();
                    area.DockedPosition=style;
                    area.ToolbarsManager=manager;
                    owner.Controls.Add(area);
                }
                var strip=new UltraToolbar("Floating");
                strip.Text="Edit";
                manager.Toolbars.Add(strip);
                foreach (string key in new[]{"Open","Copy","Undo","Help","More"}) {
                    var tool = new ButtonTool(key);
                    tool.SharedProps.Caption=key;
                    tool.SharedProps.DisplayStyle=ToolDisplayStyle.TextOnlyAlways;
                    manager.Tools.Add(tool);
                    strip.Tools.AddTool(key);
                }
#if !CONTROLLER
                var binding = new Macdows.WinFormsInline.UltraFloatingTitle(manager);
#endif
                owner.Show();
                // Float in the same callback as Show, without an intervening message pump.
                strip.DockedPosition=DockedPosition.Floating;
                strip.Visible=true;
                Application.DoEvents();
#if CONTROLLER
                if(!fresh) using (var created=EventWaitHandle.OpenExisting(args[1]+"-created")) created.Set();
                var timeout=System.Diagnostics.Stopwatch.StartNew();
                while (!fresh && GetPropW(observe.Window.Handle,"Macdows.WindowStyler.Adapter.v1").ToInt64()!=283 &&
                        timeout.ElapsedMilliseconds < 4500) {
                    Application.DoEvents();
                    Thread.Sleep(10);
                }
#endif
                Trace(owner);
                Trace(observe.Window);
#if CONTROLLER
                if(fresh) Check(GetPropW(owner.Handle,"Macdows.WindowStyler.Forms.Tools.v1")!=IntPtr.Zero,
                    "dock manager owns the synchronous creation callback");
                var host=GetPropW(owner.Handle,"Macdows.WindowStyler.Owner.v1");
                Check(GetPropW(observe.Window.Handle,"Macdows.WindowStyler.Adapter.v1").ToInt32()==283 &&
                    (both ? host!=IntPtr.Zero && host==GetPropW(observe.Window.Handle,"Macdows.WindowStyler.Owner.v1") &&
                        GetPropW(owner.Handle,"Macdows.WindowStyler.Adapter.v1").ToInt32()==283 : host==IntPtr.Zero),
                    both ? "owner and floating title share controller 283" : "only floating title is claimed by controller 283");
#endif
                observe.Verify("initial");
                var first=observe.Lamp;
                var stale=first.AccessibilityInstance;
                var point=Center(first);
                var frame=observe.Window;
                Mouse(frame,512,point);Mouse(frame,513,point);
                Check(first.IsMouseDown && frame.Capture,"framework received the original press");
                strip.Text="Modified";
                manager.Style=ToolbarStyle.Office2010;
                frame.Refresh();Application.DoEvents();
                Mouse(frame,514,point);Application.DoEvents();
                stale.DoDefaultAction();
                Check(strip.Visible && observe.Lamp!=first,"stale release and accessible action cannot close after style refresh");
                observe.Verify("new style");
                strip.Settings.AllowHiding=DefaultableBoolean.False;
                frame.Refresh();Application.DoEvents();
                Check(observe.source==null && strip.Visible && observe.found.ChildElements.Count<=2,
                    "withdrawing close removes the lamp and keeps the toolbar");
                strip.Settings.AllowHiding=DefaultableBoolean.True;
                frame.Refresh();Application.DoEvents();
                observe.Verify("restored policy");
                var light=observe.Lamp;
                var original=observe.source;
                bool fired=false;
                original.ElementClick+=delegate {fired=true;};
                int received=0;
                light.ElementClick+=delegate {received++;};
                Click(light);
                Check(received==1 && fired && !strip.Visible && owner.Visible,
                    "native red click fires the original close event once and only hides floating toolbar");
                Check(frame.IsDisposed && !frame.IsHandleCreated,"closing destroys this floating form");
                strip.Visible=true;Application.DoEvents();
                Check(observe.Window!=frame,"the same toolbar created a replacement form");
                Trace(observe.Window);
                observe.Window.Refresh();Application.DoEvents();
                observe.Verify("reopened");
#if CONTROLLER
                if(fresh) Check(observe.firstDraws==2 && !observe.badFirst,"both first caption draws already use the left lamp");
#else
                Check(observe.firstDraws==2 && !observe.badFirst,"both embedded first draws already use the left lamp");
#endif
                var old=observe.Lamp.AccessibilityInstance;
#if CONTROLLER
                using (var ready=EventWaitHandle.OpenExisting(args[1]))
                using (var resume=EventWaitHandle.OpenExisting(args[1]+"-resume")) {
                    ready.Set();
                    var until=System.Diagnostics.Stopwatch.StartNew();
                    while (!resume.WaitOne(10)) {
                        if(until.ElapsedMilliseconds>5000) throw new TimeoutException("restore");
                        Application.DoEvents();
                    }
                }
#else
                binding.Dispose();
#endif
                observe.Window.Refresh();Application.DoEvents();
                old.DoDefaultAction();
                Check(manager.CreationFilter==observe && observe.source.Enabled && observe.found.ChildElements.Contains(observe.source)
                    && strip.Visible,"detach restores original filter and close, old sender invalidated");
                Click(observe.source);
                Check(!strip.Visible && owner.Visible,"original close works after detach");
#if CONTROLLER
                strip.Visible=true;
                Application.DoEvents();
                Check(GetPropW(owner.Handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero &&
                    GetPropW(owner.Handle,"Macdows.WindowStyler.OwnerLease.v1")==IntPtr.Zero &&
                    GetPropW(owner.Handle,"Macdows.WindowStyler.Adapter.v1")==IntPtr.Zero &&
                    (GetWindowLongW(owner.Handle,-16)&0xc00000)==0xc00000,
                    "owner receives detach and restores its own native title");
                Check(manager.CreationFilter==observe && observe.source.Enabled &&
                    observe.found.ChildElements.Contains(observe.source) &&
                    GetPropW(owner.Handle,"Macdows.WindowStyler.Forms.Tools.v1")==IntPtr.Zero &&
                    GetPropW(observe.Window.Handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero,
                    "pause releases manager and leaves subsequent floating windows untouched");
#endif
                owner.Close();
                Console.WriteLine("checks="+checks);
                return 0;
            }
        } catch (Exception ex){ Console.WriteLine(ex); return 3; }
    }
}
