// Run only the installed dialog views on a private desktop. The confirmation
// view uses the library's own design-time model. No repository is opened.
using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Shell;
using System.Windows.Threading;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Interop;
using System.Windows.Input;
using System.Windows.Media;
using System.Runtime.InteropServices;
using Macdows.WpfInline;

static class DockedHost {
    const string Prefix="Microsoft.TeamFoundation.Git.Controls.";
    static object Create(Assembly dll,string name,params object[] args) {
        var t=dll.GetType(Prefix+name,true);
        var constructor=t.GetConstructors(BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.Instance).Single();
        Console.WriteLine("construct "+constructor.DeclaringType+" "+constructor);
        return constructor.Invoke(args);
    }
    static Window Dialog(Assembly dll,Window owner,bool confirm) {
        if(!confirm) {
            var w=(Window)Create(dll,"Push.PushFailedIntegrateRemoteChangesDialog",true,true,true,true);
            w.Owner=owner;
            return w;
        }
        var model=Create(dll,"Common.DesignTimeConfirmActionDialogViewModel");
        return (Window)Create(dll,"Common.ConfirmActionDialogView",new WindowInteropHelper(owner).Handle,model);
    }
    static Grid Row(Window w) {return (Grid)((DockPanel)w.Content).Children[0];}
    static void Describe(Window w) {
        var row=Row(w);
        var button=(Button)w.FindName("dialogCloseButton");
        Console.WriteLine("name={0} style={1} resize={2} title={3} chrome={4} row={5} horz={6} visible={7} hit={8} styleKey={9} cancel={10}",
            w.Name,w.WindowStyle,w.ResizeMode,w.Title,WindowChrome.GetWindowChrome(w).CaptionHeight,row.ActualHeight,
            row.HorizontalAlignment,button.Visibility,WindowChrome.GetIsHitTestVisibleInChrome(button),
            button.Style==button.TryFindResource("TitleBarCloseButtonStyle"),button.IsCancel);
    }
    static void Setup(string ide,string component) {
        AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{
            var file=new AssemblyName(e.Name).Name+".dll";
            foreach(var dir in new[]{ide,Path.Combine(ide,"PublicAssemblies"),Path.Combine(ide,"PrivateAssemblies"),Path.GetDirectoryName(component)}) {
                var path=Path.Combine(dir,file);
                if(File.Exists(path)) return Assembly.LoadFrom(path);
            }
            return null;
        };
    }
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessage(IntPtr hwnd,uint message,IntPtr w,IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd,string name,IntPtr value);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    static void Snapshot(Window w,string phase) {
        var h=new WindowInteropHelper(w).Handle;
        var row=Row(w);
        var close=(Button)w.FindName("dialogCloseButton");
        const string prefix="Macdows.WindowStyler.";
        Console.WriteLine("{0} visible={1}/{2} loaded={3} pending={4} adapter={5} row={6} original={7} enabled={8} lights={9}",
            phase,w.IsVisible,IsWindowVisible(h),w.IsLoaded,GetProp(h,prefix+"PendingShow.v1"),GetProp(h,prefix+"Adapter.v1"),
            row.RenderSize,close.Visibility,close.IsEnabled,row.Children.OfType<Border>().Count());
    }
    static void Pump() {Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{}));}
    static void Check(bool ok,string what) {
        if(!ok) throw new InvalidOperationException(what);
        Console.WriteLine("PASS "+what);
    }
    static Button Light(Window w) {
        var strip=Row(w).Children.OfType<Border>().SingleOrDefault();
        if(strip==null) return null;
        return ((StackPanel)strip.Child).Children.OfType<Button>().SingleOrDefault(b=>b.IsVisible);
    }
    static bool Ready(Window w) {
        var row=Row(w);
        var light=Light(w);
        var close=(Button)w.FindName("dialogCloseButton");
        if(light==null || !light.IsEnabled || !light.IsHitTestVisible || light.IsCancel!=close.IsCancel ||
           close.IsVisible || close.IsEnabled || close.IsHitTestVisible) return false;
        // The row itself may be mirrored. Compare both bounds in the
        // window's physical direction, excluding its original border.
        var rect=light.TransformToAncestor(w).TransformBounds(new Rect(light.RenderSize));
        var band=row.TransformToAncestor(w).TransformBounds(new Rect(row.RenderSize));
        Console.WriteLine("red={0} row={1} escape={2}",rect,band,light.IsCancel);
        return Math.Abs(rect.Left-band.Left)<0.1 && band.Left<=1 && rect.Width>0 && rect.Height>0;
    }
    static void Exercise(Window owner,Window w,bool confirm) {
        Exception error=null;
        int originalClicks=0,bodyClicks=0;
        var oh=new WindowInteropHelper(owner).Handle;
        var close=(Button)w.FindName("dialogCloseButton");
        var cancel=(Button)w.FindName("cancelButton");
        var action=(Button)w.FindName(confirm?"confirmButton":"pullButton");
        close.Click+=(s,e)=>{if(e.OriginalSource==close) originalClicks++;};
        cancel.Click+=(s,e)=>bodyClicks++;
        action.Click+=(s,e)=>bodyClicks++;
        bool started=false;
        w.ContentRendered+=delegate {
            if(started) return;
            started=true;
            try {
                Describe(w);
                var row=Row(w);
                var hwnd=new WindowInteropHelper(w).Handle;
                string request=hwnd.ToInt64()+"|"+oh.ToInt64()+"|258";
                double height=row.ActualHeight;
                var command=action.Command;
                Check(close.IsCancel==confirm && cancel.IsCancel!=confirm && cancel.IsVisible &&
                    action.IsVisible && action.IsEnabled,"original dialog actions and Escape owner");
                Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"attach original docked view");
                Pump();
                Check(Ready(w) && height==row.ActualHeight,"physical leading red and original height");
                row.FlowDirection=FlowDirection.RightToLeft;
                SendMessage(hwnd,0x31a,IntPtr.Zero,IntPtr.Zero);
                Pump();
                Check(Ready(w) && action.Command==command && action.IsEnabled && cancel.IsCancel!=confirm,
                    "mirror and theme retain body commands");
                if(confirm) {
                    var prior=Light(w);
                    close.IsCancel=false;
                    Pump();
                    Check(Light(w)==null && !prior.IsCancel && close.IsVisible && close.IsEnabled,
                        "return frame when title loses cancel role");
                    close.IsCancel=true;
                    Pump();
                    Check(Ready(w),"recover title cancel role");
                }
                var held=Light(w);
                Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),oh,IntPtr.Zero)
                    .ToInt32()==0x4d414357,"detach");
                Pump();
                Check(Light(w)==null && !held.IsCancel && close.IsCancel==confirm && close.IsEnabled &&
                    close.IsVisible && close.IsHitTestVisible && row.ColumnDefinitions.Count==2,
                    "return original title and shortcut");
                row.FlowDirection=FlowDirection.LeftToRight;
                Check(Entry.Attach(request)==0,"reattach");
                Pump();
                if(confirm) {
                    var scope=PresentationSource.FromVisual(w);
                    const string escape="\u001b";
                    Check(AccessKeyManager.IsKeyRegistered(scope,escape),"Escape still registered");
                    AccessKeyManager.ProcessKey(scope,escape,false);
                } else {
                    ((IInvokeProvider)new ButtonAutomationPeer(Light(w)).GetPattern(PatternInterface.Invoke)).Invoke();
                }
                Pump();
                Check(!w.IsVisible && originalClicks==1 && bodyClicks==0 && owner.IsVisible,
                    confirm?"Escape follows the original title Click":"red follows the original title Click");
            } catch(Exception ex) {error=ex;if(w.IsVisible) w.Close();}
        };
        var result=w.ShowDialog();
        if(error!=null) throw error;
        Check(started && result==false && owner.IsVisible,"modal result and live owner");
    }

    [STAThread] static int Main(string[] args) {
        if(args.Length!=2) return 2;
        bool first=args[0]=="--first";
        var ide=first ? Path.GetFullPath(Path.Combine(Path.GetDirectoryName(args[1]),@"..\..\..\..")) : args[0];
        Setup(ide,args[1]);
        try {
            var app=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
            var owner=new Window {Title="Sample owner"};
            var dll=Assembly.LoadFrom(args[1]);
            if(first) {
                var record=new StringWriter();
                Console.SetOut(record);
                new WindowInteropHelper(owner).EnsureHandle();
#if NATURAL_HEIGHT
                var w=Dialog(dll,owner,false);
#else
                var w=Dialog(dll,owner,true);
#endif
                w.SourceInitialized+=delegate {Snapshot(w,"source");};
                w.Loaded+=delegate {Snapshot(w,"loaded");};
                w.ContentRendered+=delegate {Snapshot(w,"content");};
                EventHandler layout=null;
                layout=(s,e)=>{w.LayoutUpdated-=layout;Snapshot(w,"layout");};
                w.LayoutUpdated+=layout;
                EventHandler paint=null;
                paint=(s,e)=>{
                    if(!w.IsVisible) return;
                    CompositionTarget.Rendering-=paint;
                    Snapshot(w,"first");
                    SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Ready(w)?2:3));
                };
                CompositionTarget.Rendering+=paint;
                w.ShowDialog();
                File.WriteAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"first.log"),record.ToString());
            } else {
                owner.Show();
                foreach(bool confirm in new[]{true,false}) Exercise(owner,Dialog(dll,owner,confirm),confirm);
            }
            owner.Close();
            app.Shutdown();
            return 0;
        } catch(Exception ex) {Console.WriteLine(ex);return 1;}
    }
}
