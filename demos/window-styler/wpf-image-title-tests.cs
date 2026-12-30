using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Macdows.WpfInline;

static class ImageTitleTests
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);

    static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
        Console.WriteLine("PASS " + message);
    }
    static void Pump()
    {
        Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    }
    // Fixture resources have the same URI shapes as the two templates. No
    // application binary or image is loaded by this test.
    static BitmapSource Icon(string name)
    {
        var folder = Directory.CreateDirectory(Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString("N")));
        var path = Path.Combine(folder.FullName, name);
        try
        {
            var encoder = new PngBitmapEncoder();
            var pixels = new byte[16*16*4];
            for (int i=1; i<15; i++)
                pixels[4*(i*16+i)+3] = pixels[4*(i*16+15-i)+3] = 255;
            encoder.Frames.Add(BitmapFrame.Create(BitmapSource.Create(16,16,96,96,PixelFormats.Bgra32,null,pixels,64)));
            using (var file = File.Create(path)) encoder.Save(file);
            if (name.StartsWith("ic_",StringComparison.Ordinal))
                return BitmapFrame.Create(new Uri(path), BitmapCreateOptions.IgnoreImageCache, BitmapCacheOption.OnLoad);
            var source = new BitmapImage();
            source.BeginInit();
            source.CacheOption = BitmapCacheOption.OnLoad;
            source.UriSource = new Uri(path);
            source.EndInit();
            source.Freeze();
            return source;
        }
        finally { File.Delete(path); folder.Delete(); }
    }
    static ControlTemplate Template(string name)
    {
        var border = new FrameworkElementFactory(typeof(Border));
        border.SetValue(Border.BackgroundProperty,Brushes.Transparent);
        var icon = new FrameworkElementFactory(typeof(Image),"Image");
        icon.SetValue(Image.SourceProperty,Icon(name));
        border.AppendChild(icon);
        return new ControlTemplate(typeof(Button)) {VisualTree=border};
    }
    sealed class Page
    {
        public readonly Button Close, Action;
        public readonly TextBox Editor;
        public readonly Panel Row;
        public readonly Grid Root;
        public readonly Border Surface;
        public readonly TextBlock Title;
        public int Requests, Actions;
        public Page(Window window, bool text)
        {
            Root = new Grid();
            Surface = new Border {CornerRadius=new CornerRadius(text?16:8),Margin=new Thickness(10,5,10,15),Background=Brushes.White};
            Root.Children.Add(Surface);
            var page = new Grid();
            Surface.Child = page;
            page.RowDefinitions.Add(new RowDefinition { Height=text?new GridLength(32):GridLength.Auto });
            page.RowDefinitions.Add(new RowDefinition());
            page.RowDefinitions.Add(new RowDefinition { Height=new GridLength(36) });
            var top = new StackPanel();
            page.Children.Add(top);
            Row = top;
            if (text)
            {
                Row = new Grid {Name="title"};
                top.Children.Add(Row);
                Title = new TextBlock {Name="PromptTitle",Text="Prompt",Width=60,Height=20,
                    Margin=new Thickness(24,6,24,6),HorizontalAlignment=HorizontalAlignment.Left};
                Row.Children.Add(Title);
            }
            Close = new Button {Name="Cancel", Width=text?49.5:48,Height=text?33.5:32,
                HorizontalAlignment=HorizontalAlignment.Right, Margin=text?new Thickness(0,-1.5,-1.5,0):new Thickness(),
                Template=Template(text?"ic_close_round_16_blank 1_normal.png":"btn_close_normal@1.5x.png")};
            Row.Children.Add(Close);
            Action = new Button {Content="Keep working"};
            Editor = new TextBox { Text="preserve" };
            Grid.SetRow(Editor,1);
            Grid.SetRow(Action,2);
            page.Children.Add(Editor);
            page.Children.Add(Action);
            Action.Click += (s,e)=>++Actions;
            Close.Click += (s,e)=>{
                if (s != Close || e.OriginalSource != Close) throw new InvalidOperationException("wrong sender");
                ++Requests;
                window.Close();
            };
            Close.SetBinding(UIElement.IsEnabledProperty, new Binding("IsEnabled") { Source=Action, Mode=BindingMode.OneWay });
        }
        public Border Strip { get { return Row.Children.OfType<Border>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights"); } }
        public Button Red { get { return ((StackPanel)Strip.Child).Children.OfType<Button>().First(); } }
        public bool Ready(Window window)
        {
            var strip=Strip;
            if (strip == null || !strip.IsVisible || strip.ActualWidth <= 0 || strip.ActualHeight <= 0) return false;
            var bounds = Row.TransformToAncestor(window).TransformBounds(new Rect(Row.RenderSize));
            var left = strip.TransformToAncestor(window).TransformBounds(new Rect(strip.RenderSize)).Left;
            Console.WriteLine("direction={0} row={1} edge={2} left={3} height={4}",Row.FlowDirection,Row.GetType().Name,bounds.Left,left,bounds.Height);
            return Math.Abs(left-bounds.Left)<1 && Math.Abs(bounds.Height-32)<1 &&
                Close.Visibility==Visibility.Collapsed && !Close.IsEnabled && !Close.IsHitTestVisible &&
                Red.IsVisible && Red.IsEnabled && ((StackPanel)strip.Child).Children.Cast<Button>().Skip(1).All(b =>
                    b.IsVisible == (Row.ActualWidth >= 240) && !b.IsEnabled && b.Command == null) && (Title == null || (Title.IsVisible && Title.Parent==Row && Title.ActualWidth==60));
        }
        public bool Restored()
        {
            var grid=Row as Grid;
            return Strip==null && Close.Parent==Row && Close.Visibility==Visibility.Visible &&
                Close.IsEnabled && Close.IsHitTestVisible && BindingOperations.IsDataBound(Close,UIElement.IsEnabledProperty) &&
                (grid==null || (grid.ColumnDefinitions.Count==0 && Grid.GetColumn(Title)==0 && Grid.GetColumn(Close)==0));
        }
    }
    static void Invoke(Button button)
    {
        var window=Window.GetWindow(button);
        var center=button.TranslatePoint(new Point(button.ActualWidth/2,button.ActualHeight/2),window);
        var hit=window.InputHitTest(center) as DependencyObject;
        Check(button.IsVisible && button.IsEnabled && (hit==button || (hit!=null && button.IsAncestorOf(hit))),"input reaches button");
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    public static int Run(bool show, bool text, bool pendingSlot = false)
    {
        var app=new Application();
        var window=new Window { Width=420, Height=219, Title="Image title dialog", WindowStyle=WindowStyle.None,
            AllowsTransparency=true, Background=Brushes.Transparent };
        var page=new Page(window,text);
        window.Content=page.Root;
        if (show)
        {
            EventHandler render=null;
            render=(s,e)=>{
                if (!window.IsVisible) return;
                CompositionTarget.Rendering-=render;
                SetProp(new WindowInteropHelper(window).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                    new IntPtr(page.Ready(window)?2:3));
            };
            CompositionTarget.Rendering+=render;
            return app.Run(window);
        }
        var owner=new Window();
        var handle=new WindowInteropHelper(owner).EnsureHandle();
        window.Owner=owner;
        bool cancel=true;
        int closing=0;
        window.Closing+=(s,e)=> { ++closing; e.Cancel=cancel; };
        try
        {
            window.Show();
            Pump();
            var hwnd=new WindowInteropHelper(window).Handle;
            var request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
            var original=page.Close.Template;
            page.Close.Template=Template("save.png");
            Pump();
            Check(Entry.Probe(request)!=0 && page.Restored(),"ordinary cancel stays untouched");
            page.Close.Template=original;
            Pump();
            Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"attach on owned transparent dialog");
            Pump();
            if (pendingSlot)
            {
                var row = (Grid)page.Row;
                var red = page.Red;
                var slot = row.ColumnDefinitions[0];
                var click = red.GetType().GetMethod("OnClick",
                    System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance);
                row.ColumnDefinitions.RemoveAt(0);
                row.ColumnDefinitions.Insert(0, new ColumnDefinition { Width = slot.Width });
                click.Invoke(red, null);
                int stale = closing;
                row.ColumnDefinitions.RemoveAt(0);
                row.ColumnDefinitions.Insert(0, slot);
                Pump();
                Invoke(page.Red);
                Console.WriteLine("image slot pending=" + stale + " current=" + (closing - stale));
                Check(stale == 0 && closing == 1 && page.Requests == 1 && page.Ready(window) &&
                    window.IsVisible && page.Editor.Text == "preserve", "only the current image close reaches the window");
                var end = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,end,handle,IntPtr.Zero).ToInt32()==0x4D414357,"image slot detach");
                Pump();
                Check(page.Restored(),"image slot and original command restored");
                return 0;
            }
            for (int i=0;i<2;i++)
            {
                Check(page.Ready(window),"left edge and original row height");
                Invoke(page.Red);
                Check(closing==i+1 && page.Requests==1 && window.IsVisible,"original Click delivered once, closing can cancel");
                Invoke(page.Action);
                Check(page.Actions==1 && page.Editor.Text=="preserve","body action and input retained");
                page.Action.IsEnabled=false;
                Pump();
                Check(!page.Red.IsEnabled && !page.Close.IsEnabled,"bound disabled");
                page.Action.IsEnabled=true;
                var originalStrip=page.Strip;
                int exposed=0, detached=0;
                DependencyPropertyChangedEventHandler reopened = (s,e) => { if ((bool)e.NewValue) ++exposed; };
                DependencyPropertyChangedEventHandler lost = (s,e) => { if (!(bool)e.NewValue) ++detached; };
                page.Close.IsEnabledChanged += reopened;
                page.Close.IsHitTestVisibleChanged += reopened;
                page.Close.IsVisibleChanged += reopened;
                originalStrip.IsVisibleChanged += lost;
                window.FlowDirection=FlowDirection.RightToLeft;
                Pump();
                Check(page.Ready(window),"mirror retains physical left");
                window.FlowDirection=FlowDirection.LeftToRight;
                Pump();
                originalStrip.IsVisibleChanged -= lost;
                page.Close.IsEnabledChanged -= reopened;
                page.Close.IsHitTestVisibleChanged -= reopened;
                page.Close.IsVisibleChanged -= reopened;
                Console.WriteLine("image mirror exposed=" + exposed + " detached=" + detached);
                Check(page.Ready(window) && page.Strip==originalStrip && exposed==0 && detached==0,
                    "mirror without detaching lights or exposing the original close");
                var strip=page.Strip;
                page.Editor.Text="input still works";
                Pump();
                Check(page.Strip==strip,"unrelated body edit retains title");
                page.Surface.Clip=Geometry.Empty;
                Pump();
                Check(page.Restored(),"ancestor clip withdraws lights");
                page.Surface.ClearValue(UIElement.ClipProperty);
                Pump();
                Check(page.Ready(window),"clearing clip restores left edge");
                var scale=new ScaleTransform();
                page.Row.RenderTransform=scale;
                scale.ScaleX=0.5;
                Pump();
                Check(page.Restored(),"in-place render transform withdraws lights");
                scale.ScaleX=1;
                Pump();
                Check(page.Ready(window),"in-place transform reset restores title");
                page.Close.IsCancel=true;
                Pump();
                Check(page.Restored(),"dialog cancel role preserved");
                page.Close.IsCancel=false;
                Pump();
                Check(page.Ready(window) && page.Editor.Text=="input still works","role and input restored without resize");
                var template=page.Close.Template;
                var icon=(Image)template.FindName("Image",page.Close);
                var originalSource=icon.Source;
                icon.Source=Icon("save.png");
                Pump();
                Check(page.Restored(),"icon changed without replacing the template");
                icon.Source=originalSource;
                Pump();
                Check(page.Ready(window),"close role returns in the same template");
                page.Row.Children.Remove(page.Close);
                Pump();
                Check(page.Strip==null && page.Close.Visibility==Visibility.Visible &&
                    page.Close.IsEnabled && page.Close.IsHitTestVisible, "removed button releases the row");
                page.Row.Children.Add(page.Close);
                Pump();
                Check(page.Ready(window),"button reinserted");
                page.Close.Template=Template("save.png");
                Pump();
                Check(page.Restored(),"changed role releases title");
                page.Close.Template=template;
                Pump();
                Check(page.Ready(window),"template replacement recovers");
                if (i==0)
                {
                    var prior=page;
                    page=new Page(window,!text);
                    window.Content=page.Root;
                    Pump();
                    Check(prior.Restored(),"previous page restored");
                }
            }
            var detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            Check(SendMessage(hwnd,detach,handle,IntPtr.Zero).ToInt32()==0x4D414357,"detach acknowledged");
            Pump();
            Check(page.Restored(),"original layout and binding restored");
            Invoke(page.Close);
            Check(page.Requests==2 && closing==3 && window.IsVisible,"restored original Click");
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { cancel=false; window.Close(); owner.Close(); }
    }
}
