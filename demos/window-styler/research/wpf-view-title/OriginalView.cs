using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

// Load only the signed title control, styles and their dependencies. No setup application or installer model.
class OriginalView
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string name,IntPtr value);
    sealed class Command : ICommand {
        public int Calls;
        public bool CanExecute(object value) { return true; }
        public void Execute(object value) { ++Calls; }
        public event EventHandler CanExecuteChanged { add {} remove {} }
    }
    sealed class Model {
        public string Title { get { return "Title sample"; } }
        public bool ShowTitle { get { return true; } }
        public bool ShouldShowToggleThemeButton { get { return true; } }
        public bool IsProvideFeedbackEnabled { get { return true; } }
        public bool IsMaximized { get { return false; } }
        public Command ToggleThemeCommand { get; private set; }
        public Command MinimizeCommand { get; private set; }
        public Command MaximizeOrRestoreCommand { get; private set; }
        public Command CloseCommand { get; private set; }
        public Model() {
            ToggleThemeCommand=new Command(); MinimizeCommand=new Command();
            MaximizeOrRestoreCommand=new Command(); CloseCommand=new Command();
        }
    }
    static void Check(bool pass,string label) {
        if (!pass) throw new InvalidOperationException(label);
        Console.WriteLine("PASS "+label);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{})); }
    static void Click(Button b) {
        ((IInvokeProvider)new ButtonAutomationPeer(b).GetPattern(PatternInterface.Invoke)).Invoke(); Pump();
    }
    static Grid row;
    static Button[] buttons;
    static Border Strip { get { return row.Children.OfType<Border>().SingleOrDefault(); } }
    static Button Lamp(int i) { return (Button)((StackPanel)Strip.Child).Children[i]; }
    static bool Ready(Grid root) {
        if (Strip==null || Strip.ActualWidth<=0) return false;
        double left=Math.Min(root.PointToScreen(new Point()).X, root.PointToScreen(new Point(root.ActualWidth,0)).X);
        double delta=Lamp(0).PointToScreen(new Point()).X-left;
        Console.WriteLine("direction="+root.FlowDirection+" left="+delta);
        return Math.Abs(delta)<1 &&
            buttons.Skip(2).All(b=>!b.IsEnabled && !b.IsHitTestVisible && b.Visibility==Visibility.Collapsed) &&
            buttons.Take(2).All(b=>b.IsEnabled && b.IsHitTestVisible && b.IsVisible) &&
            Enumerable.Range(0,3).All(i=>Lamp(i).IsVisible && Lamp(i).IsEnabled);
    }
    [STAThread] static int Main(string[] args) {
        try {
            string dir=Path.Combine(Path.GetDirectoryName(args[1]),@"resources\app\ServiceHub\Services\Microsoft.VisualStudio.Setup.Service");
            AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{
                string name=new AssemblyName(e.Name).Name;
                if (name!=Path.GetFileName(name)) return null;
                var path=Path.Combine(dir,name+".dll");
                return File.Exists(path)?Assembly.LoadFrom(path):null;
            };
            var source=Assembly.LoadFrom(args[1]);
            if(args[0]!="--first") Console.OutputEncoding=System.Text.Encoding.UTF8;
            var app=new Application();
            var type=source.GetType("Microsoft.VisualStudio.Setup.Installer.Views.TitleBar",true);
            var model=new Model();
            var bar=(UserControl)Activator.CreateInstance(type,true);
            row=(Grid)bar.Content;
            var group=row.Children.OfType<StackPanel>().Single();
            buttons=group.Children.OfType<Button>().ToArray();
            var root=new Grid {DataContext=new {TitleBarViewModel=model}};
            root.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
            root.RowDefinitions.Add(new RowDefinition());
            bar.SetBinding(FrameworkElement.DataContextProperty,"TitleBarViewModel");
            root.Children.Add(bar);
            var body=new TextBox {Text="original"};
            Grid.SetRow(body,1);
            root.Children.Add(body);
            var styles=(ResourceDictionary)Application.LoadComponent(new Uri("/setup;component/Styles/WindowStyles.xaml",UriKind.Relative));
            var window=new Window {Title="View title",Width=800,Height=420,Style=(Style)styles["ThemedWindowStyle"],Content=root};
            if (args[0]=="--first") {
                EventHandler first=null;
                first=(s,e)=>{
                    if (!window.IsVisible) return;
                    CompositionTarget.Rendering-=first;
                    SetProp(new WindowInteropHelper(window).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(Ready(root)?2:3));
                };
                CompositionTarget.Rendering+=first;
                return app.Run(window);
            }
            var owner=new Window {Title="Owner"};
            owner.Show(); window.Owner=owner; window.Show(); Pump();
            var h=new WindowInteropHelper(window).Handle;
            var controller=new WindowInteropHelper(owner).Handle;
            Check(buttons.Length==5 && buttons[1].ContextMenu!=null && buttons[2].Command==model.MinimizeCommand &&
                buttons[3].Command==model.MaximizeOrRestoreCommand && buttons[4].Command==model.CloseCommand &&
                buttons.All(b=>b.IsVisible && b.IsEnabled && b.Template!=null) &&
                !WindowChrome.GetWindowChrome(window).UseAeroCaptionButtons,"original chrome, five buttons and menu");
            var request=h.ToInt64()+"|"+controller.ToInt64()+"|258";
            int probe=Entry.Probe(request), attached=Entry.Attach(request);
            Check(probe==0 && attached==0,"attach "+probe+" "+attached);
            Pump(); body.Select(1,3);
            Check(Ready(root),"physical left and three originals disabled");
            Click(Lamp(0)); Click(Lamp(1)); Click(Lamp(2)); Click(buttons[0]);
            Check(model.CloseCommand.Calls==1 && model.MinimizeCommand.Calls==1 &&
                model.MaximizeOrRestoreCommand.Calls==1 && model.ToggleThemeCommand.Calls==1,"window and theme commands");
            var menu=buttons[1].ContextMenu;
            Click(buttons[1]);
            Check(menu.IsOpen && menu.Items.Count>=2,"original feedback popup");
            menu.IsOpen=false; Pump();
            var strip=Strip;
            window.FlowDirection=FlowDirection.RightToLeft; Pump();
            Check(Ready(root) && Strip==strip,"mirror reuses original lights");
            window.FlowDirection=FlowDirection.LeftToRight; Pump();
            var stylesBefore=buttons.Select(b=>b.Style).ToArray();
            var colorChange=(ResourceDictionary)Application.LoadComponent(
                new Uri("/setup;component/Styles/TitleBarStyles.xaml",UriKind.Relative));
            bar.Resources.MergedDictionaries[0]=colorChange;
            Pump();
            Check(Ready(root) && strip==Strip && buttons.Select((b,i)=>b.Style!=stylesBefore[i] && b.Template!=null).All(b=>b),
                "original styles reloaded without replacing lights");
            var opening=buttons[1].ContextMenu;
            Click(buttons[1]);
            Check(opening.IsOpen && opening.Items.Count>=2,"menu after resource refresh");
            opening.IsOpen=false; Pump();
            var next=new Model();
            root.DataContext=new {TitleBarViewModel=next}; Pump();
            Check(Ready(root) && buttons[1].ContextMenu==menu,"rebind and menu identity");
            Click(Lamp(0));
            Check(next.CloseCommand.Calls==1 && model.CloseCommand.Calls==1,"replacement model only");
            Check(SendMessage(h,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),controller,IntPtr.Zero).ToInt32()==0x4D414357 &&
                Strip==null && row.ColumnDefinitions.Count==2 && Grid.GetColumn(group)==1 &&
                buttons.All(b=>b.IsEnabled && b.Visibility==Visibility.Visible && b.IsHitTestVisible) &&
                body.SelectedText=="rig","release and editor selection");
            window.Close(); owner.Close();
            return 0;
        } catch(Exception e) { if(args[0]=="--first") File.WriteAllText(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"first-error.log"),e.ToString()); else Console.Error.WriteLine(e); return 1; }
    }
}
