using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

static class ClickTitleTests
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);

    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string key, IntPtr value);
    [StructLayout(LayoutKind.Sequential)]
    struct FrameBounds { public int Left, Top, Right, Bottom; }
    [DllImport("dwmapi.dll")]
    static extern int DwmGetWindowAttribute(IntPtr hwnd, int key, out FrameBounds bounds, int size);

    static bool AtVisibleInset(Window window, FrameworkElement first)
    {
        FrameBounds frame;
        if (DwmGetWindowAttribute(new WindowInteropHelper(window).Handle, 9, out frame, 16) < 0)
            return false;
        double scale = PresentationSource.FromVisual(first).CompositionTarget.TransformToDevice.M11;
        double center = first.PointToScreen(new Point(first.ActualWidth / 2, first.ActualHeight / 2)).X - frame.Left;
        Console.WriteLine("first visible center={0} expected={1}", center, 18 * scale);
        return Math.Abs(center - 18 * scale) <= .51;
    }

    public static int Show(bool multiple)
    {
        var application = new Application();
        var sample = new Window { Width=540, Height=310, WindowStyle=WindowStyle.None, Title="Click title" };
        var page = new Page(sample,multiple);
        EventHandler first = null;
        first = (sender,e) => {
            if (!sample.IsVisible) return;
            CompositionTarget.Rendering -= first;
            SetProp(new WindowInteropHelper(sample).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                new IntPtr(page.Ready() ? 2 : 3));
        };
        CompositionTarget.Rendering += first;
        return application.Run(sample);
    }

    static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
        Console.WriteLine("PASS " + message);
    }

    static void Pump()
    {
        Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    }

    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }

    // Deliver a real WPF key sequence to ButtonBase, without desktop input.
    static void Space(Button button, RoutedEvent kind)
    {
        var args = new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(button),
            Environment.TickCount, Key.Space) { RoutedEvent = kind };
        button.RaiseEvent(args);
    }

    static int HeldClose(Page page, string reason, Action change)
    {
        var red = page.Light(0);
        int prior = page.Closing;
        Space(red, Keyboard.KeyDownEvent);
        Check(red.IsPressed, "space armed before " + reason);
        change();
        bool stillPressed = red.IsPressed;
        Space(red, Keyboard.KeyUpEvent);
        int delivered = page.Closing - prior;
        Console.WriteLine("held " + reason + " stillPressed=" + stillPressed + " fired=" + delivered);
        return delivered;
    }

    static Style Skin(Type kind)
    {
        var style = new Style(kind);
        style.Setters.Add(new Setter(WindowChrome.IsHitTestVisibleInChromeProperty, true));
        return style;
    }

    sealed class Page
    {
        public readonly Grid Root = new Grid(), Row = new Grid { Name = "titleBar", Background = Brushes.White };
        public readonly Button Close = new Button(), Min = new Button();
        public readonly ToggleButton Zoom = new ToggleButton();
        public readonly TextBox Body = new TextBox { Text = "preserve" };
        public readonly WindowChrome Chrome = new WindowChrome { GlassFrameThickness = new Thickness() };
        public int Closing, ZoomClicks, MinClicks;
        public bool Cancel = true;
        readonly Window window;
        readonly bool full;
        public Border Lights { get { return Row.Children.OfType<Border>().SingleOrDefault(); } }
        public Button Light(int index) { return (Button)((StackPanel)Lights.Child).Children[index]; }

        void Add(ButtonBase button, string role, int column)
        {
            string key = role + "ButtonStyle";
            Row.Resources[key] = Skin(button.GetType());
            button.SetResourceReference(FrameworkElement.StyleProperty, key);
            Grid.SetColumn(button,column);
            Row.Children.Add(button);
        }

        public Page(Window target, bool multiple)
        {
            window = target;
            full = multiple;
            Root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(32) });
            Root.RowDefinitions.Add(new RowDefinition());
            Root.Children.Add(Row);
            Grid.SetRow(Body,1);
            Root.Children.Add(Body);
            Row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(20) });
            Row.ColumnDefinitions.Add(new ColumnDefinition());
            for (int i=0; i<(full?3:1); ++i)
                Row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(46) });
            var title = new TextBlock { Text = "Document", VerticalAlignment = VerticalAlignment.Center };
            Grid.SetColumn(title,1);
            if (!full) Grid.SetColumnSpan(title,2);
            Row.Children.Add(title);
            if (full)
            {
                Add(Min,"Minimize",2);
                Add(Zoom,"Maximize",3);
                Zoom.Click += (s,e) => {
                    if (e.OriginalSource != Zoom) throw new Exception("wrong zoom source");
                    ++ZoomClicks;
                    window.WindowState = Zoom.IsChecked == true ? WindowState.Maximized : WindowState.Normal;
                };
                Min.Click += (s,e) => { ++MinClicks; window.WindowState = WindowState.Minimized; };
            }
            Add(Close,"Close",full?4:2);
            Close.Click += (s,e) => {
                if (s != Close || e.OriginalSource != Close) throw new Exception("wrong close source");
                ++Closing;
                if (!Cancel) window.Close();
            };
            window.ResizeMode = full ? ResizeMode.CanResize : ResizeMode.CanMinimize;
            window.Content = Root;
            NameScope.SetNameScope(window,new NameScope());
            window.RegisterName("titleBar",Row);
            WindowChrome.SetWindowChrome(window,Chrome);
            BindingOperations.SetBinding(Chrome,WindowChrome.CaptionHeightProperty,
                new Binding("ActualHeight") { ElementName="titleBar" });
        }

        public bool Ready()
        {
            if (Lights==null || Row.Children[0]!=Lights || !Light(0).IsVisible || !Light(0).IsEnabled ||
                !Light(1).IsVisible || !Light(2).IsVisible ||
                (!full && (Light(1).IsEnabled || Light(2).IsEnabled ||
                    Light(1).Command != null || Light(2).Command != null))) return false;
            var red = Light(0);
            // The title can be mirrored independently from its content root.
            var pos = red.TransformToAncestor(Root).TransformBounds(new Rect(red.RenderSize));
            var outer = Lights.TransformToAncestor(Root).TransformBounds(new Rect(Lights.RenderSize));
            if (Math.Abs(outer.Left)>0.01 || !AtVisibleInset(window, red) ||
                Math.Abs(pos.Width - 20)>0.6 || Chrome.CaptionHeight!=Row.ActualHeight) return false;
            var center=red.PointToScreen(new Point(red.ActualWidth/2,red.ActualHeight/2));
            int hit=SendMessage(new WindowInteropHelper(window).Handle,0x84,IntPtr.Zero,
                new IntPtr(((int)center.X & 65535) | ((int)center.Y << 16))).ToInt32();
            Console.WriteLine("left="+pos.Left+" hit="+hit+" roles="+(full?3:1));
            return hit==1 && Row.Children.OfType<ButtonBase>().All(b =>
                !b.IsEnabled && !b.IsHitTestVisible && b.Visibility==Visibility.Collapsed) &&
                Row.ColumnDefinitions.Count(c => c.ActualWidth==0)==(full?3:1);
        }

        public bool Restored()
        {
            return Lights==null && Row.ColumnDefinitions.Count==(full?5:3) &&
                Row.ColumnDefinitions.Skip(2).All(c => c.Width==new GridLength(46)) &&
                Row.Children.OfType<ButtonBase>().All(b => b.IsEnabled && b.IsHitTestVisible && b.IsVisible) &&
                Grid.GetColumn(Close)==(full?4:2);
        }
    }

#if NET8_0_OR_GREATER
    [STAThread]
    public static int Main(string[] args)
    {
        if (args.Contains("--icon-show")) return ShowIcons();
        if (args.Contains("--icon-title")) return RunIcons();
        if (args.Contains("--click-show")) return Show(!args.Contains("--single"));
        using (var log = new StreamWriter(args[0]) { AutoFlush = true })
        {
            Console.SetOut(log);
            Console.SetError(log);
            return Run();
        }
    }
#endif

    public static int RunDocked()
    {
        var app=new Application();
        var owner=new Window();
        var handle=new WindowInteropHelper(owner).EnsureHandle();
        var dialog=new Window { WindowStyle=WindowStyle.None, ResizeMode=ResizeMode.NoResize,
            SizeToContent=SizeToContent.Height, Width=425 };
        var panel=new DockPanel();
        var row=new Grid();
        var page=new Grid { Margin=new Thickness(12) };
        var confirm=new Button { Content="Confirm", Height=32 };
        int actions=0, closed=0;
        confirm.Click+=(s,e)=>actions++;
        page.Children.Add(confirm);
        DockPanel.SetDock(row,Dock.Top);
        panel.Children.Add(row);
        panel.Children.Add(page);
        dialog.Content=panel;
        WindowChrome.SetWindowChrome(dialog,new WindowChrome { CaptionHeight=36 });
        row.ColumnDefinitions.Add(new ColumnDefinition());
        row.ColumnDefinitions.Add(new ColumnDefinition { Width=GridLength.Auto });
        row.Children.Add(new TextBlock { Text="Action", VerticalAlignment=VerticalAlignment.Center });
        var close=new Button { Name="dialogCloseButton", Width=32, Height=30 };
        close.Click+=(s,e)=> { if (e.OriginalSource==close) ++closed; };
        Grid.SetColumn(close,1);
        row.Children.Add(close);
        row.Resources["TitleBarCloseButtonStyle"]=Skin(typeof(Button));
        close.SetResourceReference(FrameworkElement.StyleProperty,"TitleBarCloseButtonStyle");
        Func<Border> strip=()=>row.Children.OfType<Border>().SingleOrDefault();
        Func<Button> red=()=>(Button)((StackPanel)strip().Child).Children[0];
        try
        {
            owner.Show();
            dialog.Owner=owner;
            dialog.Show();
            Pump();
            var hwnd=new WindowInteropHelper(dialog).Handle;
            string request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
            double height=row.ActualHeight;
            Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"owned docked command row");
            Pump();
            var lights=strip();
            Check(lights!=null && red().IsVisible && row.ActualHeight==height && !close.IsVisible &&
                !close.IsEnabled && !close.IsHitTestVisible && ((StackPanel)lights.Child).Children.Cast<Button>().Skip(1)
                    .All(b=>b.IsVisible && !b.IsEnabled && b.Command==null && !b.IsCancel) &&
                Math.Abs(lights.TransformToAncestor(dialog).TransformBounds(new Rect(lights.RenderSize)).Left)<0.1,
                "red plus disabled pair, natural height and physical left");
            dialog.Width=200;
            Pump();
            Check(strip()==lights && ((StackPanel)lights.Child).Children.Cast<Button>().All(b=>b.IsVisible),
                "a short caption still leaves space for the complete row");
            dialog.Width=104;
            Pump();
            Check(strip()==lights && red().IsVisible && ((StackPanel)lights.Child).Children.Cast<Button>()
                .Skip(1).All(b=>!b.IsVisible && !b.IsEnabled),"narrow click dialog");
            dialog.Width=425;
            Pump();
            Check(strip()==lights && ((StackPanel)lights.Child).Children.Cast<Button>().All(b=>b.IsVisible),
                "click dialog widened in place");
            int exposed=0;
            close.IsEnabledChanged+=(s,e)=> { if((bool)e.NewValue) ++exposed; };
            row.Height=33;
            row.Resources["TitleBarCloseButtonStyle"]=Skin(typeof(Button));
            row.FlowDirection=FlowDirection.RightToLeft;
            Pump();
            Check(strip()==lights && row.ActualHeight==33 && exposed==0 &&
                Math.Abs(lights.TransformToAncestor(dialog).TransformBounds(new Rect(lights.RenderSize)).Left)<0.1,
                "fixed height, theme and mirror without reopening close");
            Invoke(confirm);
            Invoke(red());
            Check(actions==1 && closed==1,"preserve original Click and independent confirmation");
            var held=red();
            Space(held,Keyboard.KeyDownEvent);
            Check(held.IsPressed,"held close");
            close.Name="businessButton";
            close.Name="dialogCloseButton";
            Space(held,Keyboard.KeyUpEvent);
            Pump();
            Check(closed==1,"cancel press on role round trip");
            DockPanel.SetDock(row,Dock.Bottom);
            Pump();
            Check(strip()==null && close.IsEnabled && close.IsVisible && close.IsHitTestVisible,"return lower row");
            DockPanel.SetDock(row,Dock.Top);
            Pump();
            Check(strip()!=null && !close.IsEnabled,"remount above content");
            var docked=dialog.Content;
            var full=new Page(dialog,true);
            Pump();
            Check(full.Ready() && full.Light(1).IsEnabled && full.Light(2).IsEnabled,"three roles after replacing single close");
            dialog.Content=docked;
            WindowChrome.SetWindowChrome(dialog,new WindowChrome { CaptionHeight=36 });
            Pump();
            Check(strip()!=null && ((StackPanel)strip().Child).Children.Cast<Button>().Skip(1).All(b=>!b.IsEnabled && b.IsVisible && b.Command==null),
                "unused roles disabled after switch back");
            Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),handle,IntPtr.Zero).ToInt32()==0x4D414357,
                "detach owned title");
            Pump();
            Check(strip()==null && row.ColumnDefinitions.Count==2 && close.IsEnabled && close.IsVisible &&
                close.IsHitTestVisible && Grid.GetColumn(close)==1,"restore docked title");
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { dialog.Close(); owner.Close(); }
    }

    class Icon : Border
    {
        EventHandler subscribers;
        public event EventHandler Click { add { subscribers += value; } remove { subscribers -= value; } }
        public void Run() { subscribers(this, EventArgs.Empty); }
    }

    sealed class AmbiguousIcon : Icon
    {
        EventHandler primary, secondary;
        public new event EventHandler Click { add { primary += value; } remove { primary -= value; } }
        public event EventHandler Alternate { add { secondary += value; } remove { secondary -= value; } }
    }

    sealed class IconWindow : Window
    {
        public int closed, minimized, back, refreshed;
        public void RefreshedClose(object sender, EventArgs e)
        {
            if (sender == close && ((RoutedEventArgs)e).Source == close) ++refreshed;
        }
        public Icon close, min, previous;
        public Grid title, main, inner;
        public TextBox input;
        public void CloseIcon(object sender, EventArgs e)
        {
            var routed = (RoutedEventArgs)e;
            if (sender == close && routed.Source == close && routed is MouseButtonEventArgs) ++closed;
        }
        public void MinIcon(object sender, EventArgs e) { if (sender == min) ++minimized; }
        void GoBack(object sender, EventArgs e) { ++back; }

        public void Skin()
        {
            var root = new Grid();
            var page = new Grid();
            root.Children.Add(new Border { Child = page });
            page.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            page.RowDefinitions.Add(new RowDefinition());
            title = new Grid { Name = "PanTitle", Height = 48 };
            page.Children.Add(title);
            input = new TextBox { Text = "kept" };
            Grid.SetRow(input, 1);
            page.Children.Add(input);
            title.Children.Add(new Image { IsHitTestVisible = false });
            close = new Icon { Name = "BtnTitleClose", HorizontalAlignment = HorizontalAlignment.Right };
            min = new Icon { Name = "BtnTitleMin", HorizontalAlignment = HorizontalAlignment.Right };
            close.Click += CloseIcon;
            min.Click += MinIcon;
            title.Children.Add(close);
            title.Children.Add(min);
            main = new Grid();
            inner = new Grid { Visibility = Visibility.Collapsed, Margin = new Thickness(-16,0,0,0) };
            NameScope.SetNameScope(root, new NameScope());
            root.RegisterName(title.Name, title);
            foreach (var layer in new[] { main, inner })
            {
                title.Children.Add(layer);
                layer.HorizontalAlignment = HorizontalAlignment.Left;
                layer.SetBinding(FrameworkElement.WidthProperty, new Binding("ActualWidth") {
                    ElementName = title.Name, Mode = BindingMode.OneWay });
            }
            main.ColumnDefinitions.Add(new ColumnDefinition());
            main.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            main.ColumnDefinitions.Add(new ColumnDefinition());
            var tabs = new StackPanel { Orientation = Orientation.Horizontal };
            Grid.SetColumn(tabs, 1);
            main.Children.Add(tabs);
            for (int n = 0; n < 5; ++n) tabs.Children.Add(new RadioButton());
            previous = new Icon { HorizontalAlignment = HorizontalAlignment.Left, Width = 28, Height = 28,
                Background = System.Windows.Media.Brushes.Transparent, Margin = new Thickness(12, 0, 0, 0) };
            previous.Click += GoBack;
            inner.Children.Add(previous);
            inner.Children.Add(new TextBlock { IsHitTestVisible = false });
            Content = root;
        }

        public Border Strip() { return title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights"); }
        public void CheckBack()
        {
            var strip = (StackPanel)Strip().Child;
            var bounds = strip.TransformToAncestor(this).TransformBounds(new Rect(strip.RenderSize));
            var nav = previous.TransformToAncestor(this).TransformBounds(new Rect(previous.RenderSize));
            var hit = InputHitTest(new Point(nav.Left + 1, nav.Top + nav.Height / 2));
            Console.WriteLine("back inset={0} hit={1}", nav.Left - bounds.Right, hit == previous);
            Check(nav.Left >= bounds.Right - 0.5 && hit == previous, "back area clear of window buttons");
        }

        public bool AtLeftEdge()
        {
            var bar = Strip();
            var bounds = bar.TransformToAncestor(this).TransformBounds(new Rect(bar.RenderSize));
            var frame = title.TransformToAncestor(this).TransformBounds(new Rect(title.RenderSize));
            return Math.Abs(bounds.Left - frame.Left) < 0.5 && bounds.Width > 0 &&
                title.ColumnDefinitions.Count == 2 && Grid.GetColumn(main) != Grid.GetColumn(bar) &&
                Grid.GetColumn(inner) == Grid.GetColumn(main);
        }
    }

    public static int ShowIcons()
    {
        var app = new Application();
        var w = new IconWindow { AllowsTransparency = true, WindowStyle = WindowStyle.None, Width = 850, Height = 500 };
        w.Skin();
        EventHandler first = null;
        first = (sender, args) => {
            if (!w.IsVisible) return;
            CompositionTarget.Rendering -= first;
            bool ready = w.title.Children.Count == 6 && w.AtLeftEdge() && !w.close.IsVisible &&
                !w.min.IsVisible && !w.close.IsEnabled && !w.min.IsHitTestVisible;
            SetProp(new WindowInteropHelper(w).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                new IntPtr(ready ? 2 : 3));
        };
        CompositionTarget.Rendering += first;
        return app.Run(w);
    }

    public static int RunIcons()
    {
        var app = new Application();
        var w = new IconWindow { AllowsTransparency = true, WindowStyle = WindowStyle.None, Width = 850, Height = 500 };
        var controller = new Window();
        var owner = new WindowInteropHelper(controller).EnsureHandle();
        try
        {
            w.Skin();
            w.Show();
            Pump();
            var hwnd = new WindowInteropHelper(w).Handle;
            var request = hwnd.ToInt64()+"|"+owner.ToInt64()+"|258";
            var policy = new Border();
            var rule = new Binding("Visibility") { Source = policy, Mode = BindingMode.TwoWay };
            w.close.SetBinding(UIElement.VisibilityProperty, rule);
            var ambiguousClose = new AmbiguousIcon { Name = w.close.Name, HorizontalAlignment = HorizontalAlignment.Right };
            var ambiguousMin = new AmbiguousIcon { Name = w.min.Name, HorizontalAlignment = HorizontalAlignment.Right };
            ambiguousClose.Click += w.CloseIcon;
            ambiguousMin.Click += w.MinIcon;
            w.title.Children.RemoveRange(1, 2);
            w.title.Children.Insert(1, ambiguousClose);
            w.title.Children.Insert(2, ambiguousMin);
            w.inner.Children.RemoveAt(0);
            w.inner.Children.Insert(0, new AmbiguousIcon());
            Pump();
            Check(Entry.Probe(request) != 0 && ambiguousClose.IsEnabled && ambiguousMin.IsVisible,
                "ambiguous icon actions left to host");
            w.title.Children.RemoveRange(1, 2);
            w.title.Children.Insert(1, w.close);
            w.title.Children.Insert(2, w.min);
            w.inner.Children.RemoveAt(0);
            w.inner.Children.Insert(0, w.previous);
            w.min.Name = "OtherAction";
            Check(Entry.Probe(request) != 0, "ordinary action rejected");
            w.min.Name = "BtnTitleMin";
            policy.Visibility = Visibility.Hidden;
            Pump();
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "attach with hidden close");
            Pump();
            var initial = ((StackPanel)w.Strip().Child).Children.OfType<Button>().ToArray();
            Check(w.AtLeftEdge() && initial[0].Visibility == Visibility.Collapsed && initial[1].IsVisible && !initial[2].IsVisible &&
                !w.min.IsEnabled && !w.close.IsHitTestVisible, "single yellow on initial attach");
            policy.Visibility = Visibility.Visible;
            Pump();
            var bar = w.Strip();
            var keys = ((StackPanel)bar.Child).Children.OfType<Button>().Where(b => b.IsVisible).ToArray();
            Check(w.AtLeftEdge() && keys.Length == 3 && !keys[2].IsEnabled && keys[2].Command == null && w.main.ActualWidth < w.title.ActualWidth &&
                new[] { w.min, w.close }.All(k => !k.IsVisible && !k.IsEnabled && !k.IsHitTestVisible),
                "auto leading column, two masked icons, navigation constrained to remaining width");
            Invoke(keys[0]);
            Invoke(keys[1]);
            Check(w.closed == 1 && w.minimized == 1, "original event senders and callbacks");
            double left = w.Left, width = w.Width;
            string[] reasons = { "move", "resize", "theme", "display", "composition", "accent", "menu", "cancel" };
            Action[] changes = {
                () => { w.Left += 32; w.Left = left; },
                () => { w.Width += 32; w.Width = width; },
                () => SendMessage(hwnd, 0x031A, IntPtr.Zero, IntPtr.Zero),
                () => SendMessage(hwnd, 0x007E, new IntPtr(32), IntPtr.Zero),
                () => SendMessage(hwnd, 0x031E, IntPtr.Zero, IntPtr.Zero),
                () => SendMessage(hwnd, 0x0320, IntPtr.Zero, IntPtr.Zero),
                () => { SendMessage(hwnd, 0x0211, IntPtr.Zero, IntPtr.Zero);
                        SendMessage(hwnd, 0x0212, IntPtr.Zero, IntPtr.Zero); },
                () => SendMessage(hwnd, 0x001F, IntPtr.Zero, IntPtr.Zero)
            };
            bool cancelled = true;
            for (int i = 0; i < changes.Length; ++i)
            {
                int before = w.closed;
                Space(keys[0], Keyboard.KeyDownEvent);
                Check(keys[0].IsPressed, "armed before " + reasons[i]);
                changes[i]();
                bool held = keys[0].IsPressed;
                cancelled &= !held;
                Space(keys[0], Keyboard.KeyUpEvent);
                Console.WriteLine("held {0} stillPressed={1} fired={2}", reasons[i], held, w.closed - before);
            }
            Check(cancelled && w.closed == 1 && w.Strip() == bar && !w.close.IsEnabled && !w.min.IsVisible,
                "interrupted input leaves original icons masked without remount");
            Space(keys[0], Keyboard.KeyDownEvent);
            Check(keys[0].IsPressed, "armed before callback replacement");
            w.close.Click -= w.CloseIcon;
            w.close.Click += w.RefreshedClose;
            Space(keys[0], Keyboard.KeyUpEvent);
            Check(w.closed == 1 && w.refreshed == 0, "replacement rejects old release");
            Invoke(keys[0]);
            Check(w.refreshed == 1 && w.closed == 1 && w.Strip() == bar && !w.close.IsEnabled,
                "fresh activation uses new owner callback without remount");
            w.close.Click += w.CloseIcon;
            Invoke(keys[0]);
            Check(w.refreshed == 1 && w.closed == 1, "ambiguous refreshed subscription rejected");
            w.close.Click -= w.CloseIcon;
            Space(keys[0], Keyboard.KeyDownEvent);
            Space(keys[0], Keyboard.KeyUpEvent);
            Check(w.refreshed == 2, "keyboard follows recovered callback");
            w.close.Click -= w.RefreshedClose;
            w.close.Click += w.CloseIcon;
            var priorRed = keys[0].TransformToAncestor(w).TransformBounds(new Rect(keys[0].RenderSize));
            Check(AtVisibleInset(w, keys[0]), "red uses the physical frame");
            Space(keys[0], Keyboard.KeyDownEvent);
            Check(keys[0].IsPressed, "armed before icon policy change");
            policy.Visibility = Visibility.Collapsed;
            Pump();
            Check(!keys[0].IsVisible && !keys[0].IsPressed && keys[1].IsVisible && !keys[2].IsVisible && !w.close.IsVisible &&
                policy.Visibility == Visibility.Collapsed, "host visibility withdraws red and cancels press");
            policy.Visibility = Visibility.Visible;
            Pump();
            Space(keys[0], Keyboard.KeyUpEvent);
            Check(keys[0].IsVisible && !w.close.IsVisible && w.closed == 1 && w.Strip() == bar,
                "same red returns without stale close");
            w.min.Visibility = Visibility.Collapsed;
            Invoke(keys[1]);
            Check(w.minimized == 1 && !keys[1].IsVisible, "silent local collapse blocks automation");
            w.min.Visibility = Visibility.Visible;
            Pump();
            Check(keys[1].IsVisible && !w.min.IsVisible, "local visibility restores yellow only");
            policy.Visibility = Visibility.Hidden;
            Pump();
            var yellow = keys[1].TransformToAncestor(w).TransformBounds(new Rect(keys[1].RenderSize));
            // A hidden red lamp must give its entire slot to yellow, keeping
            // the same inset. Hiding all lamps must release even that inset.
            Check(AtVisibleInset(w, keys[1]), "yellow takes the first physical slot");
            double gap = yellow.Left - priorRed.Left;
            w.min.Visibility = Visibility.Hidden;
            Pump();
            double space = w.title.ActualWidth - w.main.ActualWidth;
            Console.WriteLine("hidden red inset={0} all hidden reserved={1}", gap, space);
            Check(Math.Abs(gap) < .5 && Math.Abs(space) < .5, "hidden commands leave no leading slot");
            w.min.Visibility = Visibility.Visible;
            policy.Visibility = Visibility.Visible;
            Pump();
            Check(w.Strip() == bar && keys.All(k => k.IsVisible) && !w.min.IsEnabled &&
                !w.close.IsHitTestVisible, "same controls resume after both hidden");
            Space(keys[0], Keyboard.KeyDownEvent);
            Check(keys[0].IsPressed, "armed before navigation layer switch");
            w.main.Visibility = Visibility.Collapsed;
            w.inner.Visibility = Visibility.Visible;
            w.Width += 80;
            Pump();
            Space(keys[0], Keyboard.KeyUpEvent);
            bool stale = w.closed != 1;
            w.CheckBack();
            w.title.Width = 440;
            Pump();
            bool released = w.title.ColumnDefinitions.Count == 0 && w.close.IsVisible && w.min.IsEnabled;
            Console.WriteLine("old close={0} partial title released={1}", stale, released);
            Check(!stale && released, "navigation cancels press and partial title restores original icons");
            w.title.ClearValue(FrameworkElement.WidthProperty);
            Pump();
            bar = w.Strip();
            keys = ((StackPanel)bar.Child).Children.OfType<Button>().Where(b => b.IsVisible).ToArray();
            Check(keys.Length == 3 && !keys[2].IsEnabled && keys[2].Command == null && w.AtLeftEdge() && !w.close.IsVisible && !w.min.IsHitTestVisible,
                "full row automatically reclaims both commands");
            w.previous.Run();
            Check(w.Strip() == bar && w.back == 1 && w.input.Text == "kept" && w.previous.IsEnabled, "inner navigation and resize");
            w.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(w.AtLeftEdge() && w.inner.IsVisible && w.Strip() == bar, "physical left under mirror, same strip");
            Space(keys[0], Keyboard.KeyDownEvent);
            Check(keys[0].IsPressed, "armed before skin replacement");
            var old = w.close;
            var prior = w.title;
            w.Skin();
            Pump();
            Space(keys[0], Keyboard.KeyUpEvent);
            Check(w.closed == 1, "replacement does not inherit old press");
            Check(BindingOperations.GetBinding(old, UIElement.VisibilityProperty) == rule &&
                policy.Visibility == Visibility.Visible, "original two-way visibility binding returned");
            Check(w.AtLeftEdge() && old.IsEnabled && old.Visibility == Visibility.Visible && prior.ColumnDefinitions.Count == 0,
                "skin replaced and previous title returned");
            Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),owner,IntPtr.Zero).ToInt32()==0x4D414357, "detach");
            Pump();
            Check(w.title.ColumnDefinitions.Count == 0 && w.close.IsEnabled && w.min.IsHitTestVisible &&
                w.main.HorizontalAlignment == HorizontalAlignment.Left && w.main.Width == w.title.ActualWidth &&
                BindingOperations.GetBinding(w.main, FrameworkElement.WidthProperty).ElementName == "PanTitle" &&
                Grid.GetColumnSpan(w.title.Children[0]) == 1, "restore two navigation bindings, art, and icon state");
            return 0;
        }
        finally { w.Close(); controller.Close(); app.Shutdown(); }
    }

    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int value);

    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string key);

    static string PageRoles(IntPtr h, bool hidden)
    {
        IntPtr info = Marshal.AllocHGlobal(140);
        try
        {
            for (int i=0;i<140;i+=4) Marshal.WriteInt32(info,i,0);
            Marshal.WriteInt32(info,140);
            SendMessage(h,0x033f,IntPtr.Zero,info);
            string roles = "";
            foreach (int i in new[]{2,3,5})
            {
                int state = Marshal.ReadInt32(info,20+4*i);
                int width = Marshal.ReadInt32(info,52+16*i)-Marshal.ReadInt32(info,44+16*i);
                int height = Marshal.ReadInt32(info,56+16*i)-Marshal.ReadInt32(info,48+16*i);
                if (hidden) Check(state==0x8001 && width==0 && height==0,"retired page role "+i);
                roles += state+"/"+width+"/"+height+" ";
            }
            return roles;
        }
        finally { Marshal.FreeHGlobal(info); }
    }

    static void DirectPage(IntPtr controller, uint detach, bool layered, string early = null)
    {
        var root = new Grid();
        var page = new System.Windows.Controls.Page { Content = root };
        var body = new TextBox { Margin = new Thickness(0,26,0,0), Text = "Body" };
        var drag = new System.Windows.Shapes.Rectangle { Name = "WindowDragSurface", Height = 26,
            VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(0,0,44,0), Fill = Brushes.Transparent };
        var close = new Button { Name = "CloseWindow", Width = 32, Height = 24,
            HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Top };
        int clicks = 0;
        close.Click += (s,e) => { if (s == close && e.OriginalSource == close) clicks++; };
        root.Children.Add(body);
        root.Children.Add(drag);
        root.Children.Add(close);
        var args = new HwndSourceParameters("Hosted page", 750, 450) {
            WindowStyle = layered ? 0x16c00000 : unchecked((int)0x90000000),
            UsesPerPixelOpacity = layered
        };
        using (var host = new HwndSource(args))
        {
            host.RootVisual = page;
            var h = host.Handle;
            string req = h.ToInt64()+"|"+controller.ToInt64()+"|258";
            int initialStyle = GetWindowLongW(h,-16);
            if (early != null)
            {
                const string key = "Macdows.WindowStyler.";
                uint diag = RegisterWindowMessage(key+"Diagnostics.v1");
                Check(!page.IsLoaded && Entry.Probe(req)==50 && Entry.Attach(req)==0,"early page "+early);
                Check(GetProp(h,key+"OriginalTitle.v1")==new IntPtr(2) &&
                    GetProp(h,key+"Inline.v4")==IntPtr.Zero && root.Children.Count==3 &&
                    close.Visibility==Visibility.Visible && close.IsEnabled && close.IsHitTestVisible &&
                    SendMessage(h,diag,new IntPtr(13),IntPtr.Zero)==IntPtr.Zero,"no premature lamps");
                if (early=="cancel")
                    Check(SendMessage(h,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"cancel page");
                if (early=="swap") host.RootVisual = new Grid();
                if (early=="dispose") host.Dispose();
                if (early=="occupied") body.Margin = new Thickness(0);
                if (early=="rename") close.Name = "CloseDocument";
                Pump();
                if (early=="loaded")
                {
                    Check(GetProp(h,key+"OriginalTitle.v1")==IntPtr.Zero &&
                        GetProp(h,key+"Inline.v4")==new IntPtr(3) && root.Children.Count==4 &&
                        !close.IsEnabled && !close.IsVisible && !close.IsHitTestVisible &&
                        SendMessage(h,diag,new IntPtr(9),IntPtr.Zero).ToInt32()>0 &&
                        SendMessage(h,diag,new IntPtr(10),IntPtr.Zero).ToInt32()>0,"loaded page");
                    PageRoles(h,true);
                    Check(SendMessage(h,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"restore page");
                    Pump();
                }
                Check(root.Children.Count==3 && close.Visibility==Visibility.Visible && close.IsEnabled &&
                    close.IsHitTestVisible && GetProp(h,key+"Owner.v1")==IntPtr.Zero &&
                    GetProp(h,key+"OriginalTitle.v1")==IntPtr.Zero && GetProp(h,key+"OwnerLease.v1")==IntPtr.Zero &&
                    GetProp(h,key+"Inline.v4")==IntPtr.Zero && GetProp(h,key+"Adapter.v1")==IntPtr.Zero,
                    "page releases "+early);
                if (!host.IsDisposed) Check(GetWindowLongW(h,-16)==initialStyle,"page style "+early);
                return;
            }
            Pump();
            var pos = body.PointToScreen(new Point());
            var size = body.RenderSize;
            if (layered)
            {
                int style = GetWindowLongW(h, -16);
                Check((style & 0x00c00000)==0x00c00000 && (GetWindowLongW(h,-20)&0x80000)!=0,
                    "layered overlapped page retains caption style");
                SetWindowLongW(h, -16, style | 0x80000);
                Check(Entry.Probe(req)==50 && close.IsVisible, "page rejects system menu ownership");
                SetWindowLongW(h, -16, style);
                Pump();
            }
            close.Name = "CloseDocument";
            Check(Entry.Probe(req)==50 && root.Children.Count==3,"page rejects document action");
            close.Name = "CloseWindow";
            var tool = new Button { Width = 60, Height = 20, VerticalAlignment = VerticalAlignment.Top,
                HorizontalAlignment = HorizontalAlignment.Left };
            root.Children.Add(tool);
            Pump();
            Check(Entry.Probe(req)==50 && close.IsVisible,"page protects leading action");
            root.Children.Remove(tool);
            Pump();
            string roles = PageRoles(h,false);
            Check(Entry.Probe(req)==0 && Entry.Attach(req)==0,"attach direct page");
            Pump();
            if (layered) PageRoles(h,true);
            var strip = (StackPanel)root.Children[3];
            var red = (Button)strip.Children[0];
            if (layered)
            {
                var dot = (System.Windows.Shapes.Ellipse)red.Template.FindName("Dot",red);
                var mark = (System.Windows.Shapes.Path)red.Template.FindName("Mark",red);
                SendMessage(h,6,IntPtr.Zero,IntPtr.Zero);
                Pump();
                Check(((System.Windows.Media.SolidColorBrush)dot.Fill).Color == System.Windows.Media.Color.FromRgb(181,181,181) &&
                    red.IsEnabled && dot.ActualWidth==12 && dot.ActualHeight==12 &&
                    mark.Visibility==Visibility.Hidden,"inactive gray keeps the live command");
                SendMessage(h,6,new IntPtr(1),IntPtr.Zero);
                Pump();
                Check(((System.Windows.Media.SolidColorBrush)dot.Fill).Color == System.Windows.Media.Color.FromRgb(255,95,87) &&
                    red.IsEnabled && dot.ActualWidth==12 && dot.ActualHeight==12,"reactivate page");
                var center=close.TranslatePoint(new Point(close.ActualWidth/2,close.ActualHeight/2),page);
                var hit=page.InputHitTest(center) as DependencyObject;
                Check(hit!=close && (hit==null || !close.IsAncestorOf(hit)),"page old area inert");
                var lampHit=page.InputHitTest(red.TranslatePoint(new Point(10,13),page)) as DependencyObject;
                Check(lampHit==red || (lampHit!=null && red.IsAncestorOf(lampHit)),"page lamp hit");
            }
            Check(!close.IsVisible && !close.IsEnabled && !close.IsHitTestVisible &&
                body.PointToScreen(new Point())==pos && size==body.RenderSize,"page body and retired close");
            Check(red.IsEnabled && !strip.Children[1].IsEnabled && !strip.Children[2].IsEnabled &&
                page.InputHitTest(new Point(140,12))==drag,"page gray commands and drag");
            Invoke(red);
            Check(clicks==1 && root.Children.Contains(strip),"page routes original veto once");
            close.IsEnabled = false;
            red.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent,red));
            Check(clicks==1,"page honors late disable");
            close.IsEnabled = true;
            Pump();
            Invoke(red);
            Check(clicks==2,"page reenabled");
            Check(SendMessage(h,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"page handback");
            Pump();
            red.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent,red));
            Check(clicks==2 && close.IsEnabled && close.IsVisible && close.IsHitTestVisible &&
                root.Children.Count==3 && body.RenderSize==size,"stale page lamp inert");
            if (layered)
            {
                Check(GetWindowLongW(h,-16)==initialStyle && roles==PageRoles(h,false),"page restores native roles");
                Check(Entry.Attach(req)==0,"page remount before frame change");
                Pump();
                int style = GetWindowLongW(h, -16);
                SetWindowLongW(h, -16, style | 0x00040000);
                Pump();
                Check(root.Children.Count==3 && close.IsVisible && close.IsHitTestVisible && close.IsEnabled,
                    "page restores before resize frame takes over");
                Check(GetWindowLongW(h,-16)==(initialStyle|0x00040000),"preserve new resize style");
                SetWindowLongW(h, -16, initialStyle);
                Pump();
            }
            Check(Entry.Attach(req)==0,"page remount");
            Pump();
            const string pending = "Macdows.WindowStyler.OriginalTitle.v1";
            var previous = (StackPanel)root.Children[3];
            var former = (Button)previous.Children[0];
            root.Children.Add(tool);
            Pump();
            Check(root.Children.Count==4 && !root.Children.Contains(previous) && close.IsVisible &&
                close.IsHitTestVisible && close.IsEnabled && GetWindowLongW(h,-16)==initialStyle &&
                GetProp(h,pending)==new IntPtr(2) && GetProp(h,"Macdows.WindowStyler.Inline.v4")==IntPtr.Zero,
                "late leading control gets original row");
            former.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent,former));
            Check(clicks==2 && body.RenderSize==size && body.PointToScreen(new Point())==pos,
                "paused page keeps body and rejects stale command");
            if (layered) Check(roles==PageRoles(h,false),"paused native roles restored");
            tool.HorizontalAlignment = HorizontalAlignment.Center;
            Pump();
            var resumed = root.Children.OfType<StackPanel>().Single();
            Check(root.Children.Count==5 && !close.IsVisible && !close.IsEnabled && !close.IsHitTestVisible &&
                resumed.Children.Count==3 && GetProp(h,pending)==IntPtr.Zero &&
                GetProp(h,"Macdows.WindowStyler.Inline.v4")==new IntPtr(3),"reuse page after leading action moves");
            former.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent,former));
            Invoke((Button)resumed.Children[0]);
            Check(clicks==3,"resumed page forwards once");
            if (layered) PageRoles(h,true);
            tool.HorizontalAlignment = HorizontalAlignment.Left;
            Pump();
            Check(root.Children.Count==4 && close.IsVisible,"leading control returns");
            tool.Visibility = Visibility.Hidden;
            Pump();
            Check(root.Children.Count==5 && !close.IsVisible,"non-collapsed hidden action releases space");
            tool.Visibility = Visibility.Visible;
            Pump();
            Check(root.Children.Count==4 && close.IsVisible,"visible action reclaims its slot");
            tool.Visibility = Visibility.Collapsed;
            Pump();
            Check(root.Children.Count==5 && root.Children.OfType<StackPanel>().Count()==1 &&
                !close.IsVisible,"hidden leading action releases space");
            root.Children.Remove(tool);
            Pump();
            drag.Visibility = Visibility.Hidden;
            Pump();
            Check(root.Children.Count==3 && close.IsVisible && GetWindowLongW(h,-16)==initialStyle,
                "hidden drag row suspends lamps");
            drag.Visibility = Visibility.Visible;
            Pump();
            Check(root.Children.Count==4 && !close.IsVisible,"visible drag row reclaims once");
            root.Margin = new Thickness(6,0,0,0);
            Pump();
            Check(root.Children.Count==3 && close.IsVisible,"shifted grid releases physical edge");
            root.Margin = new Thickness();
            Pump();
            Check(root.Children.Count==4 && !close.IsVisible,"edge recovery mounts one strip");
            foreach(int height in new[]{14,12,11,16,26,52,72,26})
            {
                body.Margin = new Thickness(0,height,0,0);
                drag.Height = close.Height = height;
                var expectedBody = new Point(pos.X, pos.Y + (height - 26) * host.CompositionTarget.TransformToDevice.M22);
                Pump();
                if (height < 12)
                {
                    Check(root.Children.Count==3 && close.IsVisible,"too short to keep a command target");
                    continue;
                }
                var row = root.Children.OfType<StackPanel>().Single();
                var slot = (Button)row.Children[0];
                var face = (System.Windows.Shapes.Ellipse)slot.Template.FindName("Dot",slot);
                var bounds = face.TransformToAncestor(slot).TransformBounds(new Rect(face.RenderSize));
                Check(Math.Abs(bounds.Height-Math.Min(12,height-4))<0.1 &&
                    Math.Abs(bounds.Width-bounds.Height)<0.1 && Math.Abs(bounds.Y+bounds.Height/2-height/2.0)<0.1 &&
                    slot.ActualWidth==20 && slot.ActualHeight==height && (body.PointToScreen(new Point())-expectedBody).Length<=1,
                    "page compact row "+height);
            }
            close.Height = 24;
            foreach (var flow in new[]{FlowDirection.RightToLeft,FlowDirection.LeftToRight})
            {
                root.FlowDirection = flow;
                Pump();
                Check(!close.IsVisible && root.Children.Count==4,"page orientation "+flow);
                var row = root.Children.OfType<StackPanel>().Single();
                for (int i=0;i<3;i++)
                {
                    var seat = (Button)row.Children[i];
                    Point pt=seat.TranslatePoint(new Point(seat.ActualWidth/2,seat.ActualHeight/2),page);
                    Check(Math.Abs(pt.X-(18+i*20))<=0.5 && Math.Abs(pt.Y-13)<=0.5,
                        "physical page center "+flow+" "+i+" x="+pt.X);
                }
                if (flow==FlowDirection.RightToLeft)
                {
                    tool.HorizontalAlignment=HorizontalAlignment.Right;
                    tool.Visibility=Visibility.Visible;
                    root.Children.Add(tool);
                    Pump();
                    Check(close.IsVisible && root.Children.Count==4,"mirrored leading action keeps slot");
                    root.Children.Remove(tool);
                    Pump();
                    Check(!close.IsVisible && root.Children.Count==4,"mirrored page reclaims once");
                }
            }
            body.Margin = new Thickness(0);
            Pump();
            Check(root.Children.Count==3 && close.IsVisible,"body movement releases original row");
            Check(SendMessage(h,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"paused page handback");
            body.Margin = new Thickness(0,26,0,0);
            Pump();
            Check(GetProp(h,pending)==IntPtr.Zero && root.Children.Count==3 &&
                GetWindowLongW(h,-16)==initialStyle && close.IsVisible,"paused detach cancels remount");
            Check(Entry.Attach(req)==0,"page remount after pause");
            host.RootVisual = new Grid();
            Pump();
            Check(root.Children.Count==3 && close.Visibility==Visibility.Visible && close.IsEnabled &&
                close.IsHitTestVisible,"root replacement releases title");
        }
    }

    public static int Run()
    {
        var app = new Application();
        var owner = new Window { Width=520, Height=310, WindowStyle=WindowStyle.None };
        var child = new Window { Width=390, Height=250, WindowStyle=WindowStyle.None };
        var controller = new Window();
        var handle = new WindowInteropHelper(controller).EnsureHandle();
        Func<Window,IntPtr> hwnd = w => new WindowInteropHelper(w).Handle;
        Func<Window,string> request = w => hwnd(w).ToInt64()+"|"+handle.ToInt64()+"|258";
        var detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
        try
        {
            DirectPage(handle,detach,false);
            DirectPage(handle,detach,true);
            foreach (string scenario in new[] { "loaded", "cancel", "swap", "dispose", "occupied", "rename" })
                DirectPage(handle,detach,true,scenario);
            var main = new Page(owner,true);
            owner.ResizeMode = ResizeMode.CanResizeWithGrip;
            owner.Show();
            Pump();
            var style=main.Close.Style;
            main.Close.Style=Skin(typeof(Button));
            Check(Entry.Probe(request(owner))!=0 && main.Restored(),"unrelated styled action rejected");
            main.Close.SetResourceReference(FrameworkElement.StyleProperty,"CloseButtonStyle");
            Pump();
            Check(Entry.Probe(request(owner))==0 && Entry.Attach(request(owner))==0,"attach original chrome grid");
            Pump();
            Check(main.Ready(),"left edge, native client hit, three suppressed cells");
            var frameGrid = (Grid)((Border)VisualTreeHelper.GetChild(owner, 0)).Child;
            var grip = (ResizeGrip)frameGrid.Children[1];
            Check(grip.IsVisible && grip.IsEnabled && grip.IsHitTestVisible, "stock resize grip remains available");
            grip.VerticalAlignment = VerticalAlignment.Top;
            Pump();
            Check(main.Restored() && grip.IsVisible, "top grip cannot share the title");
            grip.ClearValue(FrameworkElement.VerticalAlignmentProperty);
            Pump();
            Check(main.Ready() && frameGrid.Children[1]==grip, "bottom grip restored without reparenting");
            grip.MinHeight = 120;
            Pump();
            Check(main.Restored(), "custom grip constraints withdraw the lights");
            grip.ClearValue(FrameworkElement.MinHeightProperty);
            Pump();
            Check(main.Ready(), "stock grip constraints resume the title");
            Invoke(main.Light(2));
            Check(main.Zoom.IsChecked==true && main.ZoomClicks==1 && owner.WindowState==WindowState.Maximized,"original maximize toggle");
            Invoke(main.Light(2));
            Check(main.Zoom.IsChecked==false && main.ZoomClicks==2 && owner.WindowState==WindowState.Normal,"restore via same toggle");
            Invoke(main.Light(1));
            Check(owner.WindowState==WindowState.Minimized && main.MinClicks==1,"original minimize");
            owner.WindowState=WindowState.Normal;
            Pump();
            main.Body.Select(2,3);
            var strip = main.Lights;
            int exposed=0, detached=0;
            DependencyPropertyChangedEventHandler reopened = (s,e) => { if ((bool)e.NewValue) ++exposed; };
            DependencyPropertyChangedEventHandler lost = (s,e) => { if (!(bool)e.NewValue) ++detached; };
            foreach (var b in main.Row.Children.OfType<ButtonBase>())
            {
                b.IsEnabledChanged += reopened;
                b.IsHitTestVisibleChanged += reopened;
                b.IsVisibleChanged += reopened;
            }
            strip.IsVisibleChanged += lost;
            main.Row.Resources["CloseButtonStyle"]=Skin(typeof(Button));
            main.Row.FlowDirection=FlowDirection.RightToLeft;
            Pump();
            Console.WriteLine("mirror strip=" + (main.Lights!=null) + " styleChanged=" +
                (main.Close.Style!=style) + " selected=" + main.Body.SelectedText);
            Check(main.Ready() && main.Close.Style!=style && main.Body.SelectedText=="ese","theme, mirror, editor selection");
            main.Row.FlowDirection=FlowDirection.LeftToRight;
            Pump();
            strip.IsVisibleChanged -= lost;
            foreach (var b in main.Row.Children.OfType<ButtonBase>())
            {
                b.IsEnabledChanged -= reopened;
                b.IsHitTestVisibleChanged -= reopened;
                b.IsVisibleChanged -= reopened;
            }
            Console.WriteLine("chrome mirror exposed=" + exposed + " detached=" + detached);
            Check(main.Ready() && strip==main.Lights && detached==0 && exposed==0 &&
                main.Body.SelectedText=="ese","mirror without detaching lights or exposing original buttons");
            child.BorderThickness = new Thickness(1);
            var dialog = new Page(child,false);
            child.Owner=owner;
            child.Show();
            Pump();
            var frame = (Border)VisualTreeHelper.GetChild(child,0);
            Check(frame.TemplatedParent==child && frame.BorderThickness==child.BorderThickness,
                "outer WindowChrome template frame");
            child.BorderThickness = new Thickness(10,1,1,1);
            Pump();
            Check(Entry.Probe(request(child))!=0 && dialog.Restored(),"reject asymmetric window frame");
            child.BorderThickness = new Thickness(1);
            frame.Padding = new Thickness(4);
            Pump();
            Check(Entry.Probe(request(child))!=0 && dialog.Restored(),"reject padded template frame");
            frame.ClearValue(Border.PaddingProperty);
            Pump();
            Check(Entry.Attach(request(child))==0,"attach owned close-only title");
            Pump();
            Check(dialog.Ready(),"one close despite CanMinimize");
            child.BorderThickness = new Thickness(2);
            Pump();
            Check(dialog.Ready(),"uniform frame refresh keeps original leftmost column");
            child.BorderThickness = new Thickness(6,2,2,2);
            Pump();
            Check(dialog.Restored() && main.Ready(),"asymmetric frame returns only the affected title");
            child.BorderThickness = new Thickness(1);
            Pump();
            Check(dialog.Ready(),"uniform frame restored without another attach");
            int invalid = HeldClose(dialog, "role round trip", () => {
                dialog.Row.Name="toolbar";
                dialog.Row.Name="titleBar";
            });
            invalid += HeldClose(dialog, "mirror round trip", () => {
                dialog.Row.FlowDirection=FlowDirection.RightToLeft;
                dialog.Row.FlowDirection=FlowDirection.LeftToRight;
            });
            invalid += HeldClose(dialog, "hidden title", () => {
                dialog.Row.Visibility=Visibility.Collapsed;
                dialog.Row.Visibility=Visibility.Visible;
            });
            invalid += HeldClose(dialog, "temporary business command", () => {
                dialog.Close.Command=ApplicationCommands.Save;
                dialog.Close.Command=null;
            });
            Pump();
            Check(invalid==0 && dialog.Ready() && main.Closing==0,"cancel obsolete gestures before rebind");
            Check(HeldClose(dialog, "editor change", () => dialog.Body.AppendText("d"))==1 &&
                dialog.Body.Text=="preserved","unrelated input keeps the current press");
            dialog.Closing=0;
            Invoke(dialog.Light(0));
            Check(dialog.Closing==1 && child.IsVisible && main.Closing==0,"original cancel and owner isolation");
            dialog.Cancel=false;
            Invoke(dialog.Light(0));
            Check(!child.IsVisible && owner.IsVisible,"only child closed");
            main.Zoom.Checked+=(s,e)=>main.Row.Name="toolbar";
            Invoke(main.Light(2));
            Check(main.ZoomClicks==2 && main.Restored(),"Checked replaces role before Click");
            main.Row.Name="titleBar";
            Pump();
            Check(main.Ready(),"title restored after role change");
            Check(SendMessage(hwnd(owner),detach,handle,IntPtr.Zero).ToInt32()==0x4D414357,"detach acknowledged");
            Pump();
            Check(main.Restored() && main.Body.Text=="preserve","original columns, controls and body restored");
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { if(child.IsVisible) child.Close(); owner.Close(); controller.Close(); }
    }
}
