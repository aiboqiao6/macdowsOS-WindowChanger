using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Threading;
using Macdows.WpfInline;
#if TEXT_TITLE
[assembly:System.Reflection.AssemblyVersion("9.0.8.0")]
namespace Hw_OSD.F10PCManager {
public class F10PopWnd : Window, IComponentConnector {
    const string Page="/OSD_Daemon;component/f10pcmanager/f10popwnd.xaml";
#elif SHARED_GRID
[assembly:System.Reflection.AssemblyVersion("10.17.2603.3")]
// The resource-only host supplies the two inherited style flags, not the driver.
namespace FnHotkeyWidget.Utils {
public static class SystemParameterProperties {
    static DependencyProperty Flag(string name) {
        return DependencyProperty.RegisterAttached(name,typeof(bool),typeof(SystemParameterProperties),
            new FrameworkPropertyMetadata(false,FrameworkPropertyMetadataOptions.Inherits));
    }
    public static readonly DependencyProperty HighContrastProperty=Flag("HighContrast");
    public static readonly DependencyProperty DarkModeProperty=Flag("DarkMode");
    public static void SetHighContrast(DependencyObject o,bool value){o.SetValue(HighContrastProperty,value);}
    public static bool GetHighContrast(DependencyObject o){return (bool)o.GetValue(HighContrastProperty);}
    public static void SetDarkMode(DependencyObject o,bool value){o.SetValue(DarkModeProperty,value);}
    public static bool GetDarkMode(DependencyObject o){return (bool)o.GetValue(DarkModeProperty);}
}}
namespace FnHotkeyWidget {
public class MainWindow : Window, IComponentConnector {
    const string Page="/FnHotkeyWidget;component/mainwindow.xaml";
#else
[assembly:System.Reflection.AssemblyVersion("11.1.0.6")]
namespace Uninstall {
public class MainWindow : Window, IComponentConnector {
    const string Page="/uninst;component/mainwindow.xaml";
#endif
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string name,IntPtr value);
    readonly System.Collections.Generic.List<Button> controls=new System.Collections.Generic.List<Button>();
    public void InitializeComponent(){ Application.LoadComponent(this,new Uri(Page,UriKind.Relative)); }
    public void Connect(int id, object target){
        var button=target as Button;
        if(button!=null) controls.Add(button);
    }
    static void Require(bool ok,string what){if(!ok) throw new Exception(what);}
    void Pump(){Dispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{}));}
    void Click(Button button){
        var hit=InputHitTest(button.TranslatePoint(new Point(button.ActualWidth/2,button.ActualHeight/2),this)) as DependencyObject;
        Require(button.IsEnabled && button.IsVisible && (button==hit || (hit!=null && button.IsAncestorOf(hit))),"hit "+button.Name);
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    Rect Bounds(FrameworkElement e){return e.TransformToAncestor(this).TransformBounds(new Rect(e.RenderSize));}
    void Test(){
        #if ICON_TITLE
        Application.Current.Resources.MergedDictionaries.Add(new ResourceDictionary {Source=new Uri("/uninst;component/language/zh-cn.xaml",UriKind.Relative)});
        #endif
        InitializeComponent();
#if SHARED_GRID
        Require(controls.Count==6,"button count "+controls.Count);
        var close=controls.Single(c=>c.Name=="CloseButton");
#else
        Require(controls.Count==3,"button count "+controls.Count);
        var close=controls.Single(c=>c.Name=="Cancel");
#endif
        var row=(Panel)close.Parent;
        var body=controls.Where(c=>c!=close).ToArray();
        var parents=body.Select(c=>c.Parent).ToArray();
        int requests=0,veto=0;
        var actions=new int[body.Length];
        close.Click+=(s,e)=>{Require(s==close && e.OriginalSource==close,"sender");requests++;Close();};
        Closing+=(s,e)=>{veto++;e.Cancel=true;};
        foreach(var item in body)item.Click+=(s,e)=>actions[Array.IndexOf(body,(Button)s)]++;
        var owner=new Window();
        var handle=new WindowInteropHelper(owner).EnsureHandle(); Owner=owner;
        Show();
        Pump();
        double height=row.ActualHeight;
        var original=body.Select(Bounds).ToArray();
        var hwnd=new WindowInteropHelper(this).Handle;
        string request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
        int probe=Entry.Probe(request);
        Require(probe==0 && Entry.Attach(request)==0,"probe="+probe);
        Pump();
        Func<Border> strip=()=>row.Children.OfType<Border>().SingleOrDefault(x=>x.Name=="MacdowsTitleLights");
        var first=strip();
        foreach(var dir in new[]{FlowDirection.LeftToRight,FlowDirection.RightToLeft,FlowDirection.LeftToRight}){
            FlowDirection=dir;
            Pump();
            Require(first!=null && first==strip() && first.IsVisible && first.ActualWidth>0,"stable strip");
            Console.WriteLine("{0} {1} row={2} lights={3} originalHeight={4}",GetType(),dir,Bounds(row),Bounds(first),height);
            Require(Math.Abs(Bounds(row).Left-Bounds(first).Left)<1 && Math.Abs(height-row.ActualHeight)<1,"alignment");
            Require(!close.IsEnabled && !close.IsHitTestVisible && close.Visibility==Visibility.Collapsed,"close suppressed");
        }
#if SHARED_GRID
        Require(original.SequenceEqual(body.Select(Bounds)),"no body displacement");
        var content=(Image)close.Content;
        var saved=content.Source;
        Utils.SystemParameterProperties.SetDarkMode(this,true);
        content.Source=new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/closewhite.png"));
        Pump();
        Require(strip()==first && !close.IsEnabled && !close.IsVisible,"new theme close icon");
        var grid=(Grid)row;
        Require(grid.RowDefinitions[0].Height.IsAuto && grid.ColumnDefinitions[0].Width.IsAuto &&
            Bounds(first).Right<=Bounds((Label)row.Children[1]).Left,"auto title row and separate label");
        var popup=row.Children.OfType<System.Windows.Controls.Primitives.Popup>().Single();
        popup.IsOpen=true; Pump();
        Require(popup.IsOpen && strip()==first && !close.IsVisible,"popup without title replacement");
        popup.IsOpen=false; Pump();
        var prior=body[0].Margin;
        body[0].Margin=new Thickness();
        Pump();
        Require(strip()==null && close.IsEnabled && close.IsVisible,"business control needs first slot");
        body[0].Margin=prior;
        Pump();
        Require(strip()!=null && !close.IsEnabled,"reserved space restored");
        content.Source=null;
        Pump();
        Require(strip()==null && close.IsEnabled && close.IsVisible,"release on icon change");
        content.Source=saved;
        Utils.SystemParameterProperties.SetDarkMode(this,false);
#else
        Console.WriteLine("style={0} template={1}",DependencyPropertyHelper.GetValueSource(close,FrameworkElement.StyleProperty).BaseValueSource,DependencyPropertyHelper.GetValueSource(close,Control.TemplateProperty).BaseValueSource); var template=close.Template;
        close.Template=new ControlTemplate(typeof(Button));
        Pump();
        Console.WriteLine("strip={0} enabled={1} hit={2} vis={3}",strip()!=null,close.IsEnabled,close.IsHitTestVisible,close.Visibility);
        Require(strip()==null && close.IsEnabled && close.IsHitTestVisible && close.IsVisible,"release on template change");
        close.Template=template;
#endif
        Pump();
        Require(strip()!=null && !close.IsEnabled && !close.IsHitTestVisible && !close.IsVisible,"remount");
        Click(((StackPanel)strip().Child).Children.OfType<Button>().Single(x=>x.IsVisible));
        Require(requests==1 && veto==1 && IsVisible,"close veto");
        foreach(var item in body)Click(item);
        Require(actions.All(n=>n==1) && parents.SequenceEqual(body.Select(x=>x.Parent)),"body");
        Require(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),handle,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
        Pump();
        Require(strip()==null && close.IsEnabled && close.IsHitTestVisible && close.IsVisible && close.Parent==row && row.ActualHeight==height,"restore");
        Click(close);
        Require(requests==2 && veto==2,"original click");
        Console.WriteLine("PASS original resources, mirror, style, close veto, {0} body actions, detach",body.Length);
    }
    [STAThread] public static int Main(string[] args){
        System.Threading.Thread.CurrentThread.CurrentUICulture=System.Globalization.CultureInfo.InvariantCulture; var app=new Application();
        try{
#if TEXT_TITLE
            new F10PopWnd().Test();
#else
            if(args.Contains("--first")){
                var w=new MainWindow();
                w.InitializeComponent();
                var close=w.controls[0];
                var panel=(Panel)close.Parent;
                EventHandler first=null;
                first=(s,e)=>{
                    if(!w.IsVisible) return;
                    System.Windows.Media.CompositionTarget.Rendering-=first;
                    var lights=panel.Children.OfType<Border>().SingleOrDefault(x=>x.Name=="MacdowsTitleLights");
                    bool ok=lights!=null && lights.IsVisible && !close.IsVisible && !close.IsEnabled &&
                        !close.IsHitTestVisible && Math.Abs(w.Bounds(lights).Left-w.Bounds(panel).Left)<1;
                    SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ok?2:3));
                };
                System.Windows.Media.CompositionTarget.Rendering+=first;
                return app.Run(w);
            }
            new MainWindow().Test();
#endif
            return 0;
        }catch(Exception ex){Console.Error.WriteLine(ex);return 1;}
        finally{app.Shutdown();}
    }
}}



