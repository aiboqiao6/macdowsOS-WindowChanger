using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

class ThemedHost
{
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd,string name);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr a,IntPtr b);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd,string name,IntPtr value);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr hwnd,int index);
    [DllImport("user32")] static extern int SetWindowLongW(IntPtr hwnd,int index,int value);
    [DllImport("user32")] static extern IntPtr GetSystemMenu(IntPtr hwnd,bool reset);
    static void Check(bool ok,string what)
    {
        if (!ok) throw new InvalidOperationException(what);
        Console.WriteLine("PASS "+what);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{})); }
    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static void Space(Button button,RoutedEvent kind)
    {
        button.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice,PresentationSource.FromVisual(button),
            Environment.TickCount,Key.Space){RoutedEvent=kind});
    }
    static Button Original(Window w) { return (Button)w.Template.FindName("PART_CloseButton",w); }
    static Grid Row(Window w) { return (Grid)VisualTreeHelper.GetParent(Original(w)); }
    static Border Strip(Grid grid) { return grid.Children.OfType<Border>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights"); }
    static Button Light(Window w) { return (Button)((StackPanel)Strip(Row(w)).Child).Children[0]; }
    static bool Ready(Window w)
    {
        var row=Row(w);
        var strip=Strip(row);
        if(strip==null) return false;
        var close=Original(w);
        var drag=row.Children.OfType<Border>().Single(b=>b!=strip);
        var edge=strip.TransformToAncestor(w).TransformBounds(new Rect(strip.RenderSize));
        int slot=Grid.GetColumn(close);
        Console.WriteLine("left="+edge.Left+" width="+edge.Width+" drag="+drag.ActualWidth+
            " close="+row.ColumnDefinitions[slot].ActualWidth+" row="+row.ActualWidth);
        return Math.Abs(edge.Left)<0.1 && edge.Width>0 && drag.IsHitTestVisible && drag.IsVisible &&
            Math.Abs(row.ActualWidth-drag.ActualWidth-edge.Width)<1 &&
            row.ColumnDefinitions[slot].ActualWidth==0 && !close.IsEnabled && !close.IsHitTestVisible &&
            close.Visibility==Visibility.Collapsed && Light(w).IsVisible && Light(w).IsEnabled &&
            ((StackPanel)strip.Child).Children.Cast<Button>().Skip(1).All(b=>!b.IsVisible && !b.IsEnabled);
    }
    static bool Restored(Window w)
    {
        var row=Row(w);
        var close=Original(w);
        return Strip(row)==null && row.ColumnDefinitions.Count==3 && Grid.GetColumn(close)==2 &&
            row.ColumnDefinitions[2].Width.IsAbsolute && row.ColumnDefinitions[2].Width.Value==46 &&
            close.IsHitTestVisible && close.IsVisible && close.IsEnabled;
    }
    static void Exercise(Window owner, Window w, Button action, ComboBox choices, Uri resource)
    {
        int actions=0,closes=0;
        bool running=false;
        Exception failure=null;
        action.Click+=(s,e)=>actions++;
        w.Closing+=(s,e)=>closes++;
        w.ContentRendered+=delegate {
            if (running) return;
            running=true;
            try {
                var hwnd=new WindowInteropHelper(w).Handle;
                var handle=new WindowInteropHelper(owner).Handle;
                var request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
                Check(w.Owner==owner && Restored(w),"original owned template");
                Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"probe and attach");
                Pump();
                Check(Ready(w),"physical left, drag area and disabled original");
                const int caption=0x00C00000;
                var menu=GetSystemMenu(hwnd,false);
                int style=GetWindowLongW(hwnd,-16);
                Check(menu!=IntPtr.Zero && SetWindowLongW(hwnd,-16,style|caption)!=0,"host requested a full system title");
                Pump();
                Check((GetWindowLongW(hwnd,-16)&caption)!=caption && GetSystemMenu(hwnd,false)==menu && Ready(w),
                    "filter refreshed caption and retain system menu");
                var red=Light(w);
                var pt=red.PointToScreen(new Point(red.ActualWidth/2,red.ActualHeight/2));
                var hit=SendMessage(hwnd,0x84,IntPtr.Zero,new IntPtr(((int)pt.X&65535)|((int)pt.Y<<16)));
                Check(hit.ToInt32()==1,"client hit on red");
                var row=Row(w);
                var strip=Strip(row);
                var close=Original(w);
                int exposed=0;
                close.IsEnabledChanged+=(s,e)=>{if((bool)e.NewValue) exposed++;};
                row.FlowDirection=FlowDirection.RightToLeft;
                Pump();
                Check(Ready(w) && strip==Strip(row) && exposed==0,"mirror in place");
                Invoke(action);
                Check(actions==1 && closes==0,"body command");
                var light=Light(w);
                Space(light,Keyboard.KeyDownEvent);
                Check(light.IsPressed,"armed before opening the list");
                int opened=0;
                choices.DropDownOpened+=(s,e)=>opened++;
                choices.IsDropDownOpen=true;
                choices.IsDropDownOpen=false;
                Pump();
                Check(opened==1 && !choices.IsDropDownOpen && !light.IsPressed,
                    "opening the list cancels the held red");
                Space(light,Keyboard.KeyUpEvent);
                Pump();
                Check(closes==0 && w.IsVisible && Ready(w) && choices.SelectedIndex==0,
                    "stale release retains dialog and selection");
                Space(light,Keyboard.KeyDownEvent);
                Check(light.IsPressed,"armed");
                var release=new KeyEventArgs(Keyboard.PrimaryDevice,PresentationSource.FromVisual(light),
                    Environment.TickCount,Key.Space){RoutedEvent=Keyboard.KeyUpEvent};
                var fresh=(ResourceDictionary)Application.LoadComponent(resource);
                w.Template=(ControlTemplate)fresh["ThemedWindowControlTemplate"];
                light.RaiseEvent(release);
                Pump();
                Check(closes==0 && Row(w)!=row && Strip(row)==null && Ready(w),"template rebuild invalidates old press");
                var current=Original(w);
                current.Command=ApplicationCommands.Save;
                Pump();
                Check(Strip(Row(w))==null && current.Visibility==Visibility.Visible && current.IsHitTestVisible,
                    "business command released");
                current.Command=null;
                Pump();
                Check(Ready(w),"title recovered");
                Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),handle,IntPtr.Zero)
                    .ToInt32()==0x4D414357,"detach");
                Pump();
                Check(Restored(w) && (GetWindowLongW(hwnd,-16)&caption)==caption && GetSystemMenu(hwnd,false)==menu,
                    "original column, glyph and latest frame restored");
                Check(Entry.Attach(request)==0,"reattach");
                Pump();
                var active=Light(w);
                Space(active,Keyboard.KeyDownEvent);
                Check(active.IsPressed,"fresh red armed");
                Space(active,Keyboard.KeyUpEvent);
                Pump();
                Check(!w.IsVisible && closes==1 && owner.IsVisible,"original modal close");
            } catch(Exception ex){failure=ex;if(w.IsVisible) w.Close();}
        };
        var result=w.ShowDialog();
        if(failure!=null) throw failure;
        Check(closes==1 && actions==1 && result==false,"owner isolation and modal result");
    }

    [STAThread] static int Main(string[] args)
    {
        if (args.Length!=2) return 2;
        bool first=args[0]=="--first";
        if(first) args[0]=Path.GetFullPath(Path.Combine(Path.GetDirectoryName(args[1]),@"..\..\.."));
        AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{
            var name=new AssemblyName(e.Name).Name+".dll";
            foreach(var dir in new[]{args[0],Path.Combine(args[0],"PublicAssemblies"),Path.Combine(args[0],"PrivateAssemblies"),Path.GetDirectoryName(args[1])}){
                var path=Path.Combine(dir,name);
                if(File.Exists(path)) return Assembly.LoadFrom(path);
            }
            return null;
        };
        try {
            var app=new Application();
            var owner=new Window {Title="Owner"};
            if(first) new WindowInteropHelper(owner).EnsureHandle(); else owner.Show();
            var dll=Assembly.LoadFrom(args[1]);
            var type=dll.GetType("Microsoft.VisualStudio.AppxPackage.Controls.ThemedWindow",true);
            Console.WriteLine("type="+type+" base="+type.BaseType+" abstract="+type.IsAbstract);
            var w=(Window)Activator.CreateInstance(type,true);
            Console.WriteLine("created style="+w.WindowStyle+" template="+w.Template);
            var resource=new Uri("/"+dll.GetName().Name+";component/Themes/ThemedWindow.xaml",UriKind.Relative);
            var dict=(ResourceDictionary)Application.LoadComponent(resource);
            w.Style=(Style)dict["ThemedWindowStyle"];
            var action=new Button { Content="Confirm",Width=410,Height=210 };
            var choices=new ComboBox { ItemsSource=new[]{"One","Two"}, SelectedIndex=0 };
            if (first) w.Content=action;
            else w.Content=new StackPanel { Children={choices,action} };
            if(first)
            {
                var record=new StringWriter();
                Console.SetOut(record);
                Action<string> snapshot=phase=>{
                    var hwnd=new WindowInteropHelper(w).Handle;
                    var old=w.Template==null || VisualTreeHelper.GetChildrenCount(w)==0 ? null : Original(w);
                    const string prefix="Macdows.WindowStyler.";
                    Console.WriteLine(phase+" native="+IsWindowVisible(hwnd)+" visible="+w.IsVisible+" style="+w.WindowStyle+
                        " loaded="+w.IsLoaded+" pending="+GetProp(hwnd,prefix+"PendingShow.v1")+" request="+GetProp(hwnd,prefix+"Request.v1")+
                        " adapter="+GetProp(hwnd,prefix+"Adapter.v1")+" original="+(old==null ? "none" : old.Visibility.ToString()));
                };
                w.SourceInitialized+=(s,e)=>snapshot("source");
                EventHandler layout=null;
                layout=(s,e)=>{w.LayoutUpdated-=layout;snapshot("layout");};
                w.LayoutUpdated+=layout;
                w.Loaded+=(s,e)=>snapshot("loaded");
                w.ContentRendered+=(s,e)=>snapshot("content");
                EventHandler paint=null;
                paint=(s,e)=>{
                    if(!w.IsVisible) return;
                    CompositionTarget.Rendering-=paint;
                    snapshot("first");
                    SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Ready(w)?2:3));
                };
                CompositionTarget.Rendering+=paint;
                w.Closed+=(s,e)=>owner.Close();
                int result=app.Run(w);
                File.WriteAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"first.log"),record.ToString());
                return result;
            }
            Exercise(owner,w,action,choices,resource);
            owner.Close();
            return 0;
        }
        catch(Exception ex){Console.WriteLine(ex);return 1;}
    }
}
