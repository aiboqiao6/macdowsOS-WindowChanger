using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Runtime.InteropServices;

// Uses only WPF. The controller must discover the original frame on its own.
class FrameStartup : Window
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd,string name,IntPtr value);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd,int index);
    [DllImport("user32.dll")] static extern IntPtr CreateMenu();
    [DllImport("user32.dll")] static extern IntPtr CreatePopupMenu();
    [DllImport("user32.dll")] static extern bool SetMenu(IntPtr h,IntPtr menu);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr menu,int index);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool AppendMenu(IntPtr menu,uint flags,IntPtr id,string label);
    [StructLayout(LayoutKind.Sequential)] struct Bounds { public int Left,Top,Right,Bottom; }
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr h,IntPtr menu,int index,out Bounds rect);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h,ref PointPx point);
    [StructLayout(LayoutKind.Sequential)] struct PointPx { public int X,Y; }
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Bounds rect,int size);
    IntPtr popup;
    readonly TextBox editor = new TextBox { Text="retain content", MinWidth=220 };
    readonly int expected;
    readonly Frame navigation;
    int loads, unloads;
    bool observed, pinHeight, dataBody;
    public sealed class Model { public string Label { get; set; } }
    sealed class ViewSelector : DataTemplateSelector
    {
        public DataTemplate View;
        public override DataTemplate SelectTemplate(object item, DependencyObject container) { return View; }
    }
    static FrameworkElement Body(DependencyObject node, string text)
    {
        var label = node as TextBlock;
        if (label != null && label.Text == text) return label;
        var button = node as Button;
        if (button != null && object.Equals(button.Content, text)) return button;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(node); ++i)
        {
            var match = Body(VisualTreeHelper.GetChild(node, i), text);
            if (match != null) return match;
        }
        return null;
    }
    FrameStartup(string role)
    {
        bool tool = role == "--tool" || role == "--grip-tool";
        bool grip = role == "--grip" || role == "--grip-tool" || role == "--grip-3d";
        expected = tool ? 1 : role == "--resize" || grip ? 3 : 2;
        ResizeMode = grip ? ResizeMode.CanResizeWithGrip :
            expected == 3 ? ResizeMode.CanResize : ResizeMode.CanMinimize;
        WindowStyle = tool ? WindowStyle.ToolWindow : role == "--grip-3d" ?
            WindowStyle.ThreeDBorderWindow : WindowStyle.SingleBorderWindow;
        Width = 750; Height = 550;
        if (tool) SizeToContent = SizeToContent.WidthAndHeight;
        Title = "WPF default frame";
        Content = new Border { Child = new StackPanel { Children = { editor, new Button { Content="Body action" } } } };
        if (role == "--data" || role == "--selector" || role == "--text")
        {
            dataBody = true;
            if (role == "--text") Content = "first body";
            else
            {
                var view = new FrameworkElementFactory(typeof(Button));
                view.SetBinding(Button.ContentProperty, new System.Windows.Data.Binding("Label"));
                var template = new DataTemplate { VisualTree = view };
                if (role == "--selector") ContentTemplateSelector = new ViewSelector { View = template };
                else ContentTemplate = template;
                DataContext = new Model { Label = "first body" };
                SetBinding(ContentProperty, new System.Windows.Data.Binding());
            }
        }
        if (role == "--height" || role == "--both")
        {
            Width = role == "--height" ? 430 : double.NaN;
            Height = double.NaN;
            SizeToContent = role == "--height" ? SizeToContent.Height : SizeToContent.WidthAndHeight;
            var fields = (Border)Content;
            fields.Height = 72;
            pinHeight = true;
            Loaded += delegate { MinHeight = ActualHeight; };
        }
        if (role == "--auto-nav" || role == "--ready-nav")
        {
            Width = Height = double.NaN;
            SizeToContent = SizeToContent.WidthAndHeight;
            var fields = (Border)Content;
            Content = null;
            fields.Width = 800;
            fields.Height = 420;
            navigation = new Frame { NavigationUIVisibility = System.Windows.Navigation.NavigationUIVisibility.Hidden };
            Content = new Grid { Children = { navigation } };
            navigation.Navigate(new Page { Content = fields });
            if (role == "--ready-nav")
                Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, new Action(delegate {}));
            else
                editor.Loaded += delegate {
                    // A later page measure must still resize the source.
                    fields.Width += 60;
                    fields.Height += 40;
                };
        }
        editor.Loaded += delegate { ++loads; };
        editor.Unloaded += delegate { ++unloads; };
        if(role=="--menu") SourceInitialized+=delegate {
            var menu=CreateMenu();
            popup=CreatePopupMenu();
            if(!AppendMenu(popup,0,new IntPtr(701),"Check") || !AppendMenu(menu,16,popup,"&Inspect") ||
                !SetMenu(new WindowInteropHelper(this).Handle,menu)) throw new InvalidOperationException("native menu");
        };
        CompositionTarget.Rendering += First;
    }
    static Border Find(DependencyObject parent)
    {
        var edge = parent as Border;
        if (edge != null && edge.Name == "MacdowsTitleLights") return edge;
        for(int i=0; i<VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            var hit = Find(VisualTreeHelper.GetChild(parent,i));
            if (hit!=null) return hit;
        }
        return null;
    }
    void First(object sender,EventArgs args)
    {
        if (!IsVisible || observed) return;
        observed = true;
        CompositionTarget.Rendering -= First;
        var hwnd = new WindowInteropHelper(this).Handle;
        // Frame.Navigate may not have realized the Page on the first render.
        // Check the frame itself before the editor enters the visual tree.
        FrameworkElement content = navigation == null ? (FrameworkElement)editor : navigation;
        if (dataBody) content = Body(this, "first body");
        var edge = Find(this);
        if(popup!=IntPtr.Zero)
        {
            var menu=GetMenu(hwnd);
            var origin=new PointPx();
            Bounds red, business;
            bool native=edge==null && GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa1 &&
                GetMenuItemID(menu,2)==0xefa3 && GetSubMenu(menu,3)==popup && ClientToScreen(hwnd,ref origin) &&
                GetMenuItemRect(hwnd,menu,0,out red) && GetMenuItemRect(hwnd,menu,3,out business) &&
                red.Right>red.Left && Math.Abs(red.Left-origin.X)<=1 && red.Bottom==business.Top &&
                content.IsVisible && unloads==0 && loads<=1 && (GetWindowLongW(hwnd,-16)&0xc00000)==0x800000;
            SetProp(hwnd,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(native?2:3));
            return;
        }
        var row = edge == null ? null : edge.Parent as DockPanel;
        var strip = edge == null ? null : edge.Child as StackPanel;
        var buttons = strip==null ? null : strip.Children.OfType<Button>().Where(b=>b.IsVisible && b.IsEnabled).ToArray();
        Bounds visible;
        var dpi=HwndSource.FromHwnd(hwnd).CompositionTarget.TransformToDevice.M11;
        bool frameKnown=DwmGetWindowAttribute(hwnd,9,out visible,16)>=0 && visible.Right>visible.Left;
        var slots=strip==null ? new Button[0] : strip.Children.OfType<Button>().Where(b=>b.IsVisible).ToArray();
        var offsets=slots.Select(b=>b.PointToScreen(new Point(b.ActualWidth/2,0)).X-visible.Left).ToArray();
        bool aligned=frameKnown && offsets.Select((x,i)=>Math.Abs(x-(18+20*i)*dpi)<=1).All(ok=>ok);
        bool ready = content!=null && row!=null && buttons!=null && buttons.Length==expected &&
            slots.Length==(row.ActualWidth>=100 ? 3 : expected) &&
            row.IsArrangeValid && edge.IsArrangeValid && slots.All(b=>b.ActualWidth>0) &&
            row.Children[0]==edge && aligned &&
            row.PointToScreen(new Point(0,row.ActualHeight)).Y <= content.PointToScreen(new Point()).Y+0.6 &&
            content.IsVisible && unloads==0 && loads<=1 && (GetWindowLongW(hwnd,-16)&0xc00000)==0x800000;
        var record=string.Format("first frame={0} offsets={1} enabled={2} ready={3} row={4} edge={5} loads={6}/{7}",
            frameKnown,string.Join(",",offsets),buttons==null ? 0 : buttons.Length,ready,
            row!=null && row.IsArrangeValid,edge!=null && edge.IsArrangeValid,loads,unloads);
        var trace=Environment.GetEnvironmentVariable("WC_FRAME_STARTUP_LOG");
        if(!string.IsNullOrEmpty(trace)) System.IO.File.WriteAllText(trace,record);
        if (dataBody)
        {
            Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, new Action(delegate {
                bool text = Content is string;
                if (text) Content = "next body";
                else DataContext = new Model { Label = "next body" };
                Title = "Updated data";
                Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, new Action(delegate {
                    var next = Body(this, "next body");
                    bool intact = next != null && next.IsVisible && Find(this) == edge &&
                        Body(this, "first body") == null && (text || (Content == DataContext &&
                        System.Windows.Data.BindingOperations.IsDataBound(this, ContentProperty)));
                    SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(ready && intact ? 2 : 3));
                }));
            }));
            return;
        }
        if (pinHeight || navigation != null)
        {
            // Store the first-render result now. A later pass can only fail
            // the check, never turn a missing first title into a success.
            var firstReady = ready;
            Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, new Action(delegate {
                var source = HwndSource.FromHwnd(hwnd);
                bool measured = source != null && source.SizeToContent == SizeToContent &&
                    loads == 1 && unloads == 0 && editor.IsVisible;
                if (pinHeight)
                {
                    // A stale native caption would add its height a second time.
                    var body = (Border)Content;
                    measured &= body.ActualHeight == body.Height && MinHeight > body.Height &&
                        Math.Abs(ActualHeight - MinHeight) < 1 &&
                        ActualHeight < body.Height + 2 * SystemParameters.CaptionHeight;
                }
                else
                {
                    measured &= SizeToContent == SizeToContent.WidthAndHeight &&
                        navigation.ActualWidth >= ((Border)((Page)navigation.Content).Content).Width - 1 &&
                        navigation.ActualHeight >= ((Border)((Page)navigation.Content).Content).Height - 1;
                }
                SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(firstReady && measured ? 2 : 3));
            }));
            return;
        }
        SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(ready?2:3));
    }
    internal static int Run(string role)
    {
        if (role == "--domain-tool")
        {
            new FrameStartup("--tool").ShowDialog();
            return 0;
        }
        var app = new Application();
        var w = new FrameStartup(role);
        return app.Run(w);
    }
}

class FrameLauncher
{
    static void Tool() { Environment.ExitCode = FrameStartup.Run("--domain-tool"); }
    [STAThread] static int Main(string[] args)
    {
        var role = args.Length==1 ? args[0] : "--main";
        if (role != "--domain-tool") return FrameStartup.Run(role);
        var domain = AppDomain.CreateDomain("Secondary UI");
        domain.DoCallBack(Tool);
        return Environment.ExitCode;
    }
}
