using System;
using System.IO;
using System.ComponentModel;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;

// Use the installed WPF resource and its real closing handler. Do not run
// the tray application or let the dialog see the user's failure history.
class TrayDiagnostics {
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint m,IntPtr w,IntPtr l);
    static Border Find(DependencyObject root) {
        var b=root as Border;
        if(b!=null && b.Name=="MacdowsTitleLights") return b;
        for(int i=0;i<VisualTreeHelper.GetChildrenCount(root);i++) {
            var found=Find(VisualTreeHelper.GetChild(root,i));
            if(found!=null) return found;
        }
        return null;
    }
    [STAThread] static int Main(string[] args) {
        var dir=AppDomain.CurrentDomain.BaseDirectory;
        using(var log=new StreamWriter(File.Open(Path.Combine(dir,"dialog.log"),FileMode.CreateNew)))
        try {
            log.AutoFlush=true;
            var temp=Directory.CreateDirectory(Path.Combine(dir,"temp-"+Guid.NewGuid().ToString("N"))).FullName;
            Environment.SetEnvironmentVariable("TEMP",temp);
            Environment.SetEnvironmentVariable("TMP",temp);
            var file=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),@"IIS Express\iisexpresstray.dll");
            var expected=Environment.Is64BitProcess?"04F1337DD1884FBC13CD0CFE52BD6DDD36CC64B1C15E40ABA1E30F3C2789C370":
                "731304EBB461EF5BAE6401821B706DB6D7F1D07C2B546A16E3B9DBC0F9E945EF";
            using(var hash=SHA256.Create())
            using(var input=File.OpenRead(file))
                if(BitConverter.ToString(hash.ComputeHash(input)).Replace("-","")!=expected) return 2;
            var assembly=Assembly.LoadFrom(file);
            const string ns="Microsoft.IisExpress.SysTray.";
            var history=(string)assembly.GetType(ns+"IisExpressHelper",true).GetField("IisExpressTempFailureHistory").GetValue(null);
            if(history!=Path.Combine(temp,"iisexpress","failureslog.history") || File.Exists(history)) return 3;
            bool summary=args.Length==1 && args[0]=="summary";
            var type=assembly.GetType(ns+(summary?"AllRunningAppsWindow":"FailureNotification"),true);
            var window=(Window)Activator.CreateInstance(type,true);
            ComboBox grouping=null;
            if(summary) {
                // The pinned BAML connects these handlers before ShowDialog.
                // Leave the worker controller and user preferences untouched.
                window.Loaded-=(RoutedEventHandler)Delegate.CreateDelegate(typeof(RoutedEventHandler),window,"Window_Loaded");
                window.Closing-=(CancelEventHandler)Delegate.CreateDelegate(typeof(CancelEventHandler),window,"Window_Closing");
                grouping=(ComboBox)window.FindName("groupBySelectionComboBox");
                if(grouping==null || grouping.Items.Count!=3) return 6;
            }
            window.WindowStartupLocation=WindowStartupLocation.CenterScreen;
            window.ShowInTaskbar=true;
            var body=(FrameworkElement)window.Content;
            var action=(Button)window.FindName(summary?"ButtonClose":"button1");
            window.SizeChanged+=delegate {
                var outer=VisualTreeHelper.GetChild(window,0) as Border;
                if(outer!=null) log.WriteLine("outer={0} window={1} source={2}",outer.BorderThickness,window.BorderThickness,
                    DependencyPropertyHelper.GetValueSource(outer,Border.BorderThicknessProperty).BaseValueSource);
            };
            int loads=0,unloads=0;
            body.Loaded+=delegate { loads++; };
            body.Unloaded+=delegate { unloads++; };
            log.WriteLine("style={0} resize={1} size={2} body={3} button={4}",window.WindowStyle,window.ResizeMode,
                window.SizeToContent,body.GetType().Name,action!=null);
            var count=window.WindowStyle==WindowStyle.ToolWindow || window.ResizeMode==ResizeMode.NoResize ? 1 :
                window.ResizeMode==ResizeMode.CanMinimize ? 2 : 3;
            bool verified=false, restored=false;
            EventHandler first=null;
            first=delegate {
                if(!window.IsVisible) return;
                CompositionTarget.Rendering-=first;
                var h=new WindowInteropHelper(window).Handle;
                Func<bool> check=delegate {
                    var edge=Find(window);
                    var row=edge==null?null:edge.Parent as DockPanel;
                    var strip=edge==null?null:edge.Child as StackPanel;
                    var lights=strip==null?new Button[0]:strip.Children.OfType<Button>().Where(b=>b.IsVisible && b.IsEnabled).ToArray();
                    var left=row!=null && lights.Length>0?lights[0].TranslatePoint(new Point(),row).X:double.NaN;
                    log.WriteLine("lights={0} left={1} style={2:X} loads={3} unloads={4} body={5} action={6}",
                        lights.Length,left,GetWindowLongW(h,-16),loads,unloads,body.IsVisible,action!=null && action.IsVisible && action.IsEnabled);
                    if(lights.Length>0 && row!=null) log.WriteLine("row={0} bottom={1} body={2} margin={3} width={4}",row.TranslatePoint(new Point(),window),row.TranslatePoint(new Point(0,row.ActualHeight),window),body.TranslatePoint(new Point(),window),body.Margin,lights.First().ActualWidth);
                    return row!=null && row.Children[0]==edge && lights.Length==count && Math.Abs(left)<1 &&
                        row.TranslatePoint(new Point(),window).X<=body.TranslatePoint(new Point(),window).X+1 &&
                        row.TranslatePoint(new Point(0,row.ActualHeight),window).Y<=body.TranslatePoint(new Point(),window).Y+1 &&
                        lights.All(b=>b.ActualWidth>0) && (GetWindowLongW(h,-16)&0xc00000)==0x800000 &&
                        (!summary || (grouping.IsVisible && grouping.IsEnabled && grouping.Items.Count==3)) &&
                        body==window.Content && body.IsVisible && unloads==0 && action!=null && action.IsVisible && action.IsEnabled;
                };
                bool ready=check();
                window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle,new Action(delegate {
                    SendMessageW(h,0x31a,IntPtr.Zero,IntPtr.Zero);
                    window.UpdateLayout();
                    Action finish=delegate {
                        verified=check() && ready && loads==1;
                        SetProp(h,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(verified?2:3));
                    };
                    if(!summary) { finish(); return; }
                    var previous=Find(window);
                    var template=(Border)VisualTreeHelper.GetChild(window,0);
                    var original=window.BorderThickness;
                    window.SetCurrentValue(Control.BorderThicknessProperty,new Thickness(1));
                    window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle,new Action(delegate {
                        ready=ready && template.BorderThickness==new Thickness(1) && Find(window)==previous && check();
                        window.SetCurrentValue(Control.BorderThicknessProperty,original);
                        window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle,new Action(delegate {
                            ready=ready && template.BorderThickness==original && Find(window)==previous;
                            log.WriteLine("borderRoundTrip={0}",ready);
                            finish();
                        }));
                    }));
                }));
            };
            CompositionTarget.Rendering+=first;
            window.Closing+=delegate {
                var h=new WindowInteropHelper(window).Handle;
                restored=Find(window)==null && (GetWindowLongW(h,-16)&0xc00000)==0xc00000 && body==window.Content &&
                    action!=null && action.IsEnabled && action.IsVisible && unloads==0;
                log.WriteLine("restored={0}",restored);
            };
            window.ShowDialog();
            return verified && restored?0:4;
        } catch(Exception e) { log.WriteLine(e); return 5; }
    }
}
