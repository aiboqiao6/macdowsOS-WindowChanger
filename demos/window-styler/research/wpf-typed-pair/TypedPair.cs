using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

enum CaptionKind { Unknown, Minimize, Close }
class TitleBarButton : Button
{
    public static readonly DependencyProperty ButtonTypeProperty =
        DependencyProperty.Register("ButtonType", typeof(CaptionKind), typeof(TitleBarButton));
    public CaptionKind ButtonType {
        get { return (CaptionKind)GetValue(ButtonTypeProperty); }
        set { SetValue(ButtonTypeProperty, value); }
    }
    public TitleBarButton() {
        Width=46; Height=32; Focusable=false;
        WindowChrome.SetIsHitTestVisibleInChrome(this,true);
    }
}

class TypedPair
{
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string name,IntPtr value);
    static void Check(bool ok,string name) {
        if (!ok) throw new InvalidOperationException(name);
        Console.WriteLine("PASS "+name);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{})); }
    static void Invoke(Button button) {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static Border Strip(Grid row) { return row.Children.OfType<Border>().SingleOrDefault(); }
    static Button Lamp(Grid row,int role) { return (Button)((StackPanel)Strip(row).Child).Children[role]; }
    static bool Ready(Window w, Grid row) {
        var strip=Strip(row);
        if(strip==null) return false;
        var box=strip.TransformToAncestor(w).TransformBounds(new Rect(strip.RenderSize));
        Console.WriteLine("strip="+box+" row="+row.ActualHeight);
        return Math.Abs(box.Left)<0.1 && box.Width>0 && Lamp(row,0).IsVisible &&
            Lamp(row,1).IsVisible && !Lamp(row,2).IsVisible &&
            row.Children.OfType<StackPanel>().Last().Children.OfType<Button>().All(
                b=>!b.IsEnabled && !b.IsHitTestVisible && b.Visibility==Visibility.Hidden);
    }
    [STAThread] static int Main(string[] args) {
        try {
            var app=new Application();
            var window=new Window { Title="WindowChrome pair",SizeToContent=SizeToContent.Width,
                ResizeMode=ResizeMode.NoResize,Height=296,WindowStyle=WindowStyle.SingleBorderWindow };
            var page=new Grid();
            page.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
            page.RowDefinitions.Add(new RowDefinition());
            var row=new Grid {Name="Titlebar"};
            row.ColumnDefinitions.Add(new ColumnDefinition());
            row.ColumnDefinitions.Add(new ColumnDefinition {Width=GridLength.Auto});
            var identity=new StackPanel {Orientation=Orientation.Horizontal,Margin=new Thickness(0,13,0,0)};
            identity.Children.Add(new Image {Height=18,Width=18,Margin=new Thickness(21,0,0,8)});
            identity.Children.Add(new TextBlock {Text="Title"});
            var actions=new StackPanel {Orientation=Orientation.Horizontal,VerticalAlignment=VerticalAlignment.Top};
            var min=new TitleBarButton {ButtonType=CaptionKind.Minimize};
            var close=new TitleBarButton {ButtonType=CaptionKind.Close};
            int red=0,yellow=0,body=0;
            close.Click+=(s,e)=>red++;
            min.Click+=(s,e)=>yellow++;
            actions.Children.Add(min); actions.Children.Add(close);
            Grid.SetColumn(actions,1);
            row.Children.Add(identity); row.Children.Add(actions);
            page.Children.Add(row);
            var next=new Button {Content="Continue",Width=440,IsDefault=true};
            next.Click+=(s,e)=>body++;
            Grid.SetRow(next,1); page.Children.Add(next);
            window.Content=page;
            WindowChrome.SetWindowChrome(window,new WindowChrome {CaptionHeight=43});
            if(args.Length>0 && args[0]=="--first") {
                EventHandler first=null;
                first=(s,e)=>{
                    if(!window.IsVisible) return;
                    CompositionTarget.Rendering-=first;
                    SetProp(new WindowInteropHelper(window).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Ready(window,row)?2:3));
                };
                CompositionTarget.Rendering+=first;
                return app.Run(window);
            }
            var owner=new Window {Title="Owner"};
            owner.Show(); window.Owner=owner; window.Show(); Pump();
            var handle=new WindowInteropHelper(window).Handle;
            var controller=new WindowInteropHelper(owner).Handle;
            string request=handle.ToInt64()+"|"+controller.ToInt64()+"|258";
            double height=row.ActualHeight;
            int probe=Entry.Probe(request);
            int attach=Entry.Attach(request);
            Console.WriteLine("probe="+probe+" attach="+attach);
            Check(probe==0 && attach==0,"owned pair attached");
            Pump();
            Check(Ready(window,row) && row.ActualHeight==height,"physical left, original height and suppression");
            Invoke(Lamp(row,0)); Invoke(Lamp(row,1)); Invoke(next);
            Check(red==1 && yellow==1 && body==1 && next.IsDefault,"original click handlers and default action");
            var strip=Strip(row);
            window.FlowDirection=FlowDirection.RightToLeft;
            Pump();
            Check(Ready(window,row) && strip==Strip(row),"mirror without remount");
            close.ButtonType=CaptionKind.Unknown;
            Pump();
            Check(Strip(row)==null && close.IsVisible && min.IsEnabled,"withdraw on business role");
            close.ButtonType=CaptionKind.Close;
            Pump();
            Check(Ready(window,row),"recover on role change");
            WindowChrome.SetIsHitTestVisibleInChrome(min,false); Pump();
            Check(Strip(row)==null && close.IsEnabled,"release when chrome loses input");
            WindowChrome.SetIsHitTestVisibleInChrome(min,true); Pump();
            Check(Ready(window,row),"reconnect without layout change");
            actions.Children.Remove(close);
            var replacement=new TitleBarButton {ButtonType=CaptionKind.Close};
            replacement.Click+=(s,e)=>red+=10;
            actions.Children.Add(replacement); Pump();
            Check(Ready(window,row) && close.Visibility==Visibility.Visible && close.IsEnabled,"restore replaced sender");
            Invoke(Lamp(row,0));
            Check(red==11,"only replacement notified");
            window.WindowStyle=WindowStyle.None; Pump();
            Check(Strip(row)==null && replacement.IsVisible,"style handback");
            window.WindowStyle=WindowStyle.SingleBorderWindow; Pump();
            Check(Ready(window,row),"style return");
            Check(SendMessage(handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),controller,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
            Pump();
            Check(Strip(row)==null && replacement.IsEnabled && replacement.IsVisible && min.IsHitTestVisible &&
                row.ColumnDefinitions.Count==2 && Grid.GetColumn(identity)==0 && Grid.GetColumn(actions)==1,"original layout restored");
            window.Close(); owner.Close();
            return 0;
        } catch(Exception ex) {Console.Error.WriteLine(ex);return 1;}
    }
}
