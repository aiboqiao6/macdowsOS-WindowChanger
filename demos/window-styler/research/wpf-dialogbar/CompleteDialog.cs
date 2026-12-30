using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

// Load the original compiled dialogs with no repository model or IDE session.
partial class CompleteDialog {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,uint id,IntPtr w,IntPtr l);
    static void Check(bool condition,string name) {
        if(!condition) throw new InvalidOperationException(name);
        Console.WriteLine("PASS "+name);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{})); }

    // Only this standalone process needs a substitute for the IDE's cached
    // read-only DPI preferences. Return the framework's own fallback values.
    static void DefaultDpi(string ide) {
        var shell=Assembly.LoadFrom(Path.Combine(ide,@"PublicAssemblies\Microsoft.VisualStudio.Shell.15.0.dll"));
        var helper=shell.GetType("Microsoft.VisualStudio.PlatformUI.DpiHelper",true);
        var instance=helper.GetProperty("Instance",BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.Static).GetValue(null);
        var field=instance.GetType().GetField("_settingsStore",BindingFlags.Instance|BindingFlags.NonPublic);
        if(field.GetValue(instance)!=null) throw new InvalidOperationException("Unexpected IDE settings");
        var assembly=AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("TestDpiPreferences"),AssemblyBuilderAccess.Run);
        var builder=assembly.DefineDynamicModule("Test").DefineType("Defaults",TypeAttributes.Public,field.FieldType);
        foreach(var method in field.FieldType.GetMethods().Where(m=>m.IsAbstract)) {
            var args=method.GetParameters().Select(p=>p.ParameterType).ToArray();
            var fn=builder.DefineMethod(method.Name,MethodAttributes.Public|MethodAttributes.Virtual,method.ReturnType,args);
            var il=fn.GetILGenerator();
            if((method.Name=="GetInt32" || method.Name=="GetBoolean") && args.Length==3 && args[2]==method.ReturnType) {
                il.Emit(OpCodes.Ldarg_3);
                il.Emit(OpCodes.Ret);
            } else {
                il.Emit(OpCodes.Newobj,typeof(NotSupportedException).GetConstructor(Type.EmptyTypes));
                il.Emit(OpCodes.Throw);
            }
            builder.DefineMethodOverride(fn,method);
        }
        field.SetValue(instance,Activator.CreateInstance(builder.CreateType()));
    }

    static void Test(Window owner,Type type) {
        Console.WriteLine("original "+type);
        var w=(Window)Activator.CreateInstance(type,new object[]{null});
        w.Owner=owner;
        var panel=(Panel)w.Content;
        var row=(Grid)panel.Children[0];
        var close=row.Children.OfType<Button>().Single();
        var actions=panel.Children.OfType<WrapPanel>().Single().Children.OfType<Button>().ToArray();
        Check(WindowChrome.GetWindowChrome(w).CaptionHeight==0 && row.GetType().Name=="DialogTitleBar","original title "+panel.GetType().Name);
        Exception error=null;
        int closes=0, glyphClicks=0, bodyClicks=0;
        w.Closing+=(s,e)=>closes++;
        close.Click+=(s,e)=>glyphClicks++;
        foreach(var button in actions) button.Click+=(s,e)=>bodyClicks++;
        w.ContentRendered+=delegate {
            try {
                var hwnd=new WindowInteropHelper(w).Handle;
                var controller=new WindowInteropHelper(owner).Handle;
                var request=hwnd.ToInt64()+"|"+controller.ToInt64()+"|258";
                var height=row.ActualHeight;
                var originalRow=row.TransformToAncestor(w).TransformBounds(new Rect(row.RenderSize));
                Console.WriteLine("style="+w.WindowStyle+" width="+w.ActualWidth+" titleWidth="+row.ActualWidth+" height="+height+" titleLeft="+row.TranslatePoint(new Point(),w).X+" original="+close.IsVisible+" body="+actions.Length);
                var probe=Entry.Probe(request);
                Console.WriteLine("probe="+probe);
                Check(probe==0 && Entry.Attach(request)==0,"original dialog attach");
                Pump();
                var strip=row.Children.OfType<Border>().Single();
                var red=((StackPanel)strip.Child).Children.Cast<Button>().Single(b=>b.IsVisible);
                foreach(var direction in new[]{FlowDirection.LeftToRight,FlowDirection.RightToLeft}) {
                    row.FlowDirection=direction;
                    w.Title="Offline "+direction;
                    if(direction==FlowDirection.RightToLeft) SendMessage(hwnd,0x31a,IntPtr.Zero,IntPtr.Zero);
                    Pump();
                    var bounds=strip.TransformToAncestor(w).TransformBounds(new Rect(strip.RenderSize));
                    Console.WriteLine("lamp left="+bounds.Left+" originalLeft="+originalRow.Left+" width="+bounds.Width+" height="+row.ActualHeight+" glyphVisible="+close.IsVisible+" enabled="+close.IsEnabled+" hit="+close.IsHitTestVisible);
                    Check(Math.Abs(bounds.Left-originalRow.Left)<0.1 && bounds.Width>0 && row.ActualHeight==height &&
                          red.IsEnabled && !close.IsVisible && !close.IsEnabled && !close.IsHitTestVisible,"left red and retired glyph "+direction);
                    Check(actions.SequenceEqual(panel.Children.OfType<WrapPanel>().Single().Children.OfType<Button>()) &&
                        row.Children.OfType<TextBlock>().Single().Text==w.Title,"title binding and original actions");
                }
                var detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
                Pump();
                Check(!row.Children.Contains(strip) && close.IsVisible && close.IsEnabled && close.IsHitTestVisible,"glyph restored");
                Check(Entry.Attach(request)==0,"reattach");
                Pump();
                red=((StackPanel)row.Children.OfType<Border>().Single().Child).Children.Cast<Button>().Single(b=>b.IsVisible);
                ((IInvokeProvider)new ButtonAutomationPeer(red).GetPattern(PatternInterface.Invoke)).Invoke();
                Pump();
                Check(!w.IsVisible && closes==1 && glyphClicks==1 && bodyClicks==0 && owner.IsVisible,
                    "red routes once through the original glyph, no body click");
            } catch(Exception e) { error=e; if(w.IsVisible) w.Close(); }
        };
        var result=w.ShowDialog();
        if(error!=null) throw error;
        Check(result==false && owner.IsVisible,"cancel result");
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern bool SetProp(IntPtr window,string name,IntPtr value);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    static void First(Window owner,Assembly dll) {
#if STACKED
        const string name="Trust.UntrustedRepositoriesDialogView";
#else
        const string name="Checkout.CheckoutDetachedCommitsDialog";
#endif
        new WindowInteropHelper(owner).EnsureHandle();
        var type=dll.GetType("Microsoft.TeamFoundation.Git.Provider."+name,true);
        var w=(Window)Activator.CreateInstance(type,new object[]{null});
        w.Owner=owner;
        var panel=(Panel)w.Content;
        var row=(Grid)panel.Children[0];
        var close=row.Children.OfType<Button>().Single();
        var buttons=panel.Children.OfType<WrapPanel>().Single().Children.OfType<Button>().ToArray();
        Action<string> snapshot=phase=>{
            var h=new WindowInteropHelper(w).Handle;
            const string prefix="Macdows.WindowStyler.";
            var title=row.Children.OfType<TextBlock>().Single();
            var binding=title.GetBindingExpression(TextBlock.TextProperty);
            Console.WriteLine("title "+phase+" source="+(binding==null?"none":binding.Status+" "+binding.ParentBinding.Path+" owner="+(binding.DataItem==w))+
                " titleHit="+title.IsHitTestVisible+" context="+(title.DataContext==w)+" glyph="+close.Content+" name="+close.Name+
                " dock="+DockPanel.GetDock(row)+" height="+WindowChrome.GetWindowChrome(w).CaptionHeight);
            Console.WriteLine("{0} loaded={1} native={2} pending={3} adapter={4} row={5} owner={6} glyph={7} strips={8} root={9}",
                phase,w.IsLoaded,IsWindowVisible(h),GetProp(h,prefix+"PendingShow.v1"),GetProp(h,prefix+"Adapter.v1"),
                row.RenderSize,row.DataContext==w,close.Visibility,row.Children.OfType<Border>().Count(),
                HwndSource.FromHwnd(h)!=null && HwndSource.FromHwnd(h).RootVisual==w);
        };
        w.SourceInitialized+=(s,e)=>snapshot("source");
        w.Loaded+=(s,e)=>snapshot("loaded");
        w.ContentRendered+=(s,e)=>snapshot("content");
        SizeChangedEventHandler sized=null;
        sized=(s,e)=>{row.SizeChanged-=sized; snapshot("row-sized");};
        row.SizeChanged+=sized;
        EventHandler layout=null;
        layout=(s,e)=>{w.LayoutUpdated-=layout; snapshot("layout");};
        w.LayoutUpdated+=layout;
        EventHandler paint=null;
        paint=(s,e)=>{
            if(!w.IsVisible) return;
            System.Windows.Media.CompositionTarget.Rendering-=paint;
            snapshot("rendering");
            var strip=row.Children.OfType<Border>().SingleOrDefault();
            var red=strip==null?null:((StackPanel)strip.Child).Children.Cast<Button>().SingleOrDefault(b=>b.IsVisible);
            var left=row.TransformToAncestor(w).TransformBounds(new Rect(row.RenderSize)).Left;
            var lamp=strip==null?double.NaN:strip.TransformToAncestor(w).TransformBounds(new Rect(strip.RenderSize)).Left;
            bool ready=red!=null && red.IsEnabled && red.ActualWidth>0 && Math.Abs(left-lamp)<0.1 &&
                !close.IsVisible && !close.IsEnabled && !close.IsHitTestVisible &&
                buttons.Count(b=>b.IsCancel && b.IsVisible)==1 && buttons.Count(b=>b.IsDefault && b.IsVisible)==1;
            Console.WriteLine("first "+name+" left="+left+" lamp="+lamp+" visible="+close.IsVisible+
                " enabled="+close.IsEnabled+" hit="+close.IsHitTestVisible+" body="+buttons.Length+" ready="+ready);
            SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        };
        System.Windows.Media.CompositionTarget.Rendering+=paint;
        w.ShowDialog();
    }

    [STAThread] static int Main(string[] args) {
        if(args.Length!=2) return 2;
        bool first=args[0]=="--first";
        if(first) {
            args[0]=Path.GetFullPath(Path.Combine(Path.GetDirectoryName(args[1]),@"..\..\..\.."));
            var log=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"first.log"));
            log.AutoFlush=true;
            Console.SetOut(log);
            Console.SetError(log);
        } else Console.OutputEncoding=System.Text.Encoding.UTF8;
        AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{
            var name=new AssemblyName(e.Name).Name+".dll";
            foreach(var dir in new[]{args[0],Path.Combine(args[0],"PublicAssemblies"),Path.Combine(args[0],"PrivateAssemblies"),Path.GetDirectoryName(args[1])}) {
                var path=Path.Combine(dir,name);
                if(File.Exists(path)) return Assembly.LoadFrom(path);
            }
            return null;
        };
        try {
            var app=new Application {ShutdownMode=ShutdownMode.OnExplicitShutdown};
            DefaultDpi(args[0]);
            var utilities=Assembly.LoadFrom(Path.Combine(args[0],"Microsoft.VisualStudio.Utilities.dll"));
            app.Resources["BrushToColorConverter"]=Activator.CreateInstance(
                utilities.GetType("Microsoft.VisualStudio.PlatformUI.BrushToColorConverter",true));
            var dll=Assembly.LoadFrom(args[1]);
            var owner=new Window { Title="Owner" };
#if BORDER_DIALOG
            BorderDialog(owner,dll,first);
#else
            if(first) First(owner,dll);
            else {
                owner.Show();
                foreach(var name in new[]{"Checkout.CheckoutDetachedCommitsDialog","Trust.UntrustedRepositoriesDialogView"})
                    Test(owner,dll.GetType("Microsoft.TeamFoundation.Git.Provider."+name,true));
            }
#endif
            owner.Close();
            app.Shutdown();
            return 0;
        } catch(Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
