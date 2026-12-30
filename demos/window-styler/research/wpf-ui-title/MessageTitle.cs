using System;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Wpf.Ui.Controls;
using Button = System.Windows.Controls.Button;
using LabelText = System.Windows.Controls.TextBlock;

partial class Sample
{
    static int ShowMessage()
    {
        var owner = new Window();
        new WindowInteropHelper(owner).EnsureHandle();
        var box = new Wpf.Ui.Controls.MessageBox { ButtonLeftName="First", ButtonRightName="Second" };
        void Render(object sender, EventArgs args)
        {
            if (!box.IsVisible) return;
            CompositionTarget.Rendering -= Render;
            var text = (LabelText)box.Template.FindName("Title",box);
            var grid = (Grid)VisualTreeHelper.GetParent(text);
            var bar = grid.Children.OfType<TitleBar>().Single();
            var lights = grid.Children.OfType<Border>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights");
            var red = (lights?.Child as StackPanel)?.Children.OfType<Button>().SingleOrDefault(b=>b.IsVisible);
            var ok = red != null && red.IsEnabled && red.ActualWidth > 0 &&
                Math.Abs(red.TranslatePoint(new Point(),grid).X)<1 &&
                Originals(bar).All(b=>!b.IsEnabled && !b.IsHitTestVisible && b.Visibility==Visibility.Collapsed);
            SetProp(new WindowInteropHelper(box).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                new IntPtr(ok?2:3));
        }
        CompositionTarget.Rendering += Render;
        box.Show("Message title","Original body");
        if (box.IsVisible) {
            box.Closed += (_,_)=>Application.Current.Shutdown();
            return Application.Current.Run();
        }
        return 0;
    }

    static int MessageTitle(string adapterPath)
    {
        var owner=new Window();
        var parent=new WindowInteropHelper(owner).EnsureHandle();
        var box=new Wpf.Ui.Controls.MessageBox {
            Owner=owner, ButtonLeftName="First", ButtonRightName="Second", Title="Window title", Content="Original body"
        };
        int left=0,right=0,veto=0;
        box.ButtonLeftClick+=(_,_)=>left++;
        box.ButtonRightClick+=(_,_)=>right++;
        box.Closing+=(_,e)=>{ if(veto++==0) e.Cancel=true; };
        var hwnd=new WindowInteropHelper(box).EnsureHandle();
        HwndSource.FromHwnd(hwnd).RootVisual=box;
        void Flush() {
            box.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{}));
            box.UpdateLayout();
        }
        Flush();
        box.ApplyTemplate();
        Grid GridRoot()=> (Grid)VisualTreeHelper.GetParent((LabelText)box.Template.FindName("Title",box));
        TitleBar Bar()=>GridRoot().Children.OfType<TitleBar>().Single();
        var entry=Assembly.LoadFrom(adapterPath).GetType("Macdows.WpfInline.Entry");
        int Call(string method)=>(int)entry.GetMethod(method).Invoke(null,new object[]{$"{hwnd}|{parent}|258"});
        var grid=GridRoot();
        Console.WriteLine($"chrome={box.WindowStyle} size={box.ResizeMode} rows={grid.RowDefinitions.Count} children={grid.Children.Count} title={Bar().ShowClose}");
        var probe=Call("Probe");
        Console.WriteLine($"probe={probe}");
        Check(probe==0 && Call("Attach")==0,"message attach");
        Button Red() {
            var root=GridRoot();
            var lights=root.Children.OfType<Border>().Single(b=>b.Name=="MacdowsTitleLights");
            var red=((StackPanel)lights.Child).Children.OfType<Button>().Single(b=>b.IsVisible);
            double Edge(FrameworkElement e,bool end=false) {
                double a=e.PointToScreen(new Point()).X,b=e.PointToScreen(new Point(e.ActualWidth,0)).X;
                return end?Math.Max(a,b):Math.Min(a,b);
            }
            var title=(LabelText)box.Template.FindName("Title",box);
            var footer=(Grid)box.Template.FindName("FooterGrid",box);
            var body=(ContentPresenter)box.Template.FindName("ContentPresenter",box);
            Console.WriteLine($"edge={Edge(red)-Edge(root)} title={title.Text} footer={footer.ActualWidth}/{root.ActualWidth}");
            Check(red.IsEnabled && Math.Abs(Edge(red)-Edge(root))<1 && Edge(title)>=Edge(red,true)-1 &&
                title.Text==box.Title && footer.ActualWidth==root.ActualWidth && body.Content==box.Content &&
                Grid.GetColumnSpan(body)==2 && Originals(Bar()).All(b=>!b.IsEnabled && !b.IsHitTestVisible &&
                    b.Visibility==Visibility.Collapsed),"layout");
            return red;
        }
        bool first=false;
        void Render(object sender,EventArgs args) {
            if(!box.IsVisible) return;
            CompositionTarget.Rendering-=Render;
            first=Red()!=null;
        }
        CompositionTarget.Rendering+=Render;
        box.Show();
        Flush();
        Check(first,"first render");
        void Invoke(Button b) {
            ((IInvokeProvider)new ButtonAutomationPeer(b)).Invoke();
            Flush();
        }
        var actions=(Grid)box.Template.FindName("FooterButtonsGrid",box);
        foreach(var action in actions.Children.OfType<Button>()) Invoke(action);
        Check(left==1 && right==1,"footer actions");
        Invoke(Red());
        Check(veto==1 && box.IsVisible,"veto");
        box.Title="Updated";
        box.FlowDirection=FlowDirection.RightToLeft;
        Flush();
        Red();
        var template=box.Template;
        box.Template=null;
        box.Template=template;
        box.ApplyTemplate();
        Flush();
        Red();
        Check(grid.ColumnDefinitions.Count==0,"old template restored");
        Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),parent,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
        Flush();
        Check(GridRoot().ColumnDefinitions.Count==0 && GridRoot().Children.Count==4 &&
            GridRoot().Children.Cast<UIElement>().All(c=>Grid.GetColumn(c)==0 && Grid.GetColumnSpan(c)==1) &&
            Originals(Bar())[0].IsEnabled && Originals(Bar())[0].IsVisible,"original grid");
        box.Close();
        owner.Close();
        Console.WriteLine("PASS message first render, footer commands, close veto, mirror, template and restore");
        return 0;
    }
}
