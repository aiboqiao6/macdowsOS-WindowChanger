using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Controls.Ribbon;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

static class RibbonCheck
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int style);

    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible title);

    static bool Painted(Button lamp, byte r, byte g, byte b)
    {
        var dot = lamp.Template.FindName("Dot", lamp) as System.Windows.Shapes.Ellipse;
        var brush = dot == null ? null : dot.Fill as SolidColorBrush;
        return brush != null && brush.Color == Color.FromRgb(r,g,b) &&
            Math.Abs(lamp.ActualWidth - 20) < .01 && Math.Abs(dot.ActualWidth - 12) < .01 &&
            Math.Abs(dot.ActualHeight - 12) < .01;
    }

    static void CancelPendingRibbon(RibbonWindow spare)
    {
        var hwnd = new WindowInteropHelper(spare).EnsureHandle();
        var owner = GetProp(hwnd, "Macdows.WindowStyler.PendingShow.v1");
        var style = GetWindowLongW(hwnd, -16);
        var iid = typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        Check(owner != IntPtr.Zero && (style & 0xC00000) == 0xC00000 &&
            AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title) == 0 &&
            title.accChildCount == 0 && GetWindowLongW(hwnd, -16) == (style & ~0x400000),
            "pending Ribbon hides only the queried caption");
        var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
        var ack = SendMessage(hwnd, detach, owner, IntPtr.Zero);
        var restored = GetWindowLongW(hwnd, -16);
        var pending = GetProp(hwnd, "Macdows.WindowStyler.PendingShow.v1");
        int hr = AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title);
        int count = hr == 0 && title != null ? title.accChildCount : -1;
        Console.WriteLine("cancel ack={0:X} pending={1} style={2:X}/{3:X} children={4}",
            ack.ToInt64(), pending, restored, style, count);
        Check(ack.ToInt32() == 0x4D414357 && pending == IntPtr.Zero && restored == style &&
            count == 5, "cancel restores pending Ribbon frame and title");
    }

    static void RefreshFrame(IntPtr hwnd)
    {
        const int Caption = 0x00C00000, Border = 0x00800000;
        int original = GetWindowLongW(hwnd, -16);
        int bare = original & ~Caption;
        Check((original & Caption) == Border, "only the dialog frame bit is retired");
        Check(SetWindowLongW(hwnd, -16, bare) == original && GetWindowLongW(hwnd, -16) == bare,
            "allow host removal of the entire frame");
        // Query before any subsequent layout event can hide a returned proxy.
        int old = SetWindowLongW(hwnd, -16, original | Caption);
        int restored = GetWindowLongW(hwnd, -16);
        Console.WriteLine("native caption refresh before={0:X} bare={1:X} after={2:X}", original, old, restored);
        TitleGridTest.CheckTitleAccess(hwnd, true);
        Check(old == bare && restored == original, "guard the returning caption in the original style write");
    }

    // Test-only: query original system button bounds before attachment,
    // then send read-only WM_NCHITTEST queries to the same points.
    [StructLayout(LayoutKind.Sequential)]
    struct RectI { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out RectI bounds);
    static RectI MaximizedBounds(RibbonWindow window)
    {
        RectI bounds;
        if (window.WindowState != WindowState.Maximized ||
            !GetWindowRect(new WindowInteropHelper(window).Handle, out bounds))
            throw new InvalidOperationException("Expected a maximized window");
        Console.WriteLine("maximized frame {0},{1} {2}x{3}", bounds.Left, bounds.Top,
            bounds.Right - bounds.Left, bounds.Bottom - bounds.Top);
        return bounds;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct TitleInfo
    {
        public int Size;
        public RectI Bounds;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] State;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public RectI[] Buttons;
    }
    [DllImport("user32.dll", EntryPoint="SendMessageW")]
    static extern IntPtr GetTitleInfo(IntPtr hwnd, uint id, IntPtr w, ref TitleInfo info);

    static IntPtr[] Locations(IntPtr hwnd)
    {
        var info = new TitleInfo {Size=Marshal.SizeOf(typeof(TitleInfo)), State=new int[6], Buttons=new RectI[6]};
        GetTitleInfo(hwnd,0x033F,IntPtr.Zero,ref info);
        return new[] {2,3,5}.Select(i => info.Buttons[i]).Where(r=>r.Right>r.Left && r.Bottom>r.Top)
            .Select(r=>new IntPtr(((r.Left + r.Right)/2 & 65535) | ((r.Bottom + r.Top)/2 << 16))).ToArray();
    }
    static int NativeHits(IntPtr hwnd, IntPtr[] points)
    {
        var hits = points.Select(pt => SendMessage(hwnd,0x84,IntPtr.Zero,pt).ToInt32()).ToArray();
        Console.WriteLine("original caption hit replies: " + string.Join(",",hits));
        return hits.Count(value => value == 8 || value == 9 || value == 20);
    }
    static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidOperationException(message);
        Console.WriteLine("PASS " + message);
    }
    static void Capture(Window window)
    {
        var file = Environment.GetEnvironmentVariable("WINDOWCHANGER_RIBBON_CAPTURE");
        if (string.IsNullOrEmpty(file)) return;
        var dpi = VisualTreeHelper.GetDpi(window);
        var image = new RenderTargetBitmap((int)Math.Ceiling(window.ActualWidth * dpi.DpiScaleX),
            (int)Math.Ceiling(window.ActualHeight * dpi.DpiScaleY), dpi.PixelsPerInchX,
            dpi.PixelsPerInchY, PixelFormats.Pbgra32);
        image.Render(window);
        var png = new PngBitmapEncoder();
        png.Frames.Add(BitmapFrame.Create(image));
        using (var output = System.IO.File.Create(file)) png.Save(output);
    }
    static void Pump()
    {
        Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    }
    static DockPanel TitleDock(Ribbon ribbon)
    {
        var title = ribbon.Template.FindName("PART_TitlePanel", ribbon) as FrameworkElement;
        return title == null ? null : VisualTreeHelper.GetParent(title) as DockPanel;
    }
    static Border Lights(DockPanel dock)
    {
        return dock.Children.OfType<Border>().SingleOrDefault(b => b.Name == "MacdowsTitleLights");
    }
    static readonly string[] CaptionParts = { "PART_CloseWindowButton", "PART_MinimizeWindowButton",
        "PART_MaximizeWindowButton", "PART_RestoreWindowButton" };
    static Button[] OriginalButtons(RibbonWindow window)
    {
        return CaptionParts.Select(name => window.Template.FindName(name, window) as Button)
            .Where(button => button != null).ToArray();
    }
    static bool Ready(RibbonWindow window, Ribbon ribbon)
    {
        var dock = TitleDock(ribbon);
        var strip = Lights(dock);
        var chrome = WindowChrome.GetWindowChrome(window);
        var icon = (Image)window.Template.FindName("PART_Icon",window);
        if (strip == null || strip.ActualWidth <= 0) return false;
        var bounds = dock.TransformToAncestor(window).TransformBounds(new Rect(dock.RenderSize));
        var left = strip.TransformToAncestor(window).TransformBounds(new Rect(strip.RenderSize)).Left;
        Console.WriteLine("direction={0} dock={1} left={2} edge={3}", dock.FlowDirection, DockPanel.GetDock(strip), left, bounds.Left);
        return dock.Children[0] == strip && Math.Abs(left - bounds.Left) < 1 &&
            chrome != null && !chrome.UseAeroCaptionButtons && chrome.GlassFrameThickness == new Thickness() &&
            icon.Parent == dock && icon.IsVisible && WindowChrome.GetIsHitTestVisibleInChrome(icon) &&
            ribbon.QuickAccessToolBar.IsVisible &&
            OriginalButtons(window).All(b=>b.Visibility == Visibility.Collapsed && !b.IsEnabled && !b.IsHitTestVisible);
    }
    static bool CaptionPeers(RibbonWindow window, Ribbon ribbon)
    {
        // Starting from the window is essential. Constructing a peer for a
        // button directly does not prove that an accessibility client can find it.
        var tree = UIElementAutomationPeer.CreatePeerForElement(window);
        var children = tree.GetChildren();
        var strip = Lights(TitleDock(ribbon));
        var entries = children.OfType<FrameworkElementAutomationPeer>()
            .Where(p => p.Owner.GetType().Name == "CaptionAccess").ToArray();
        if (strip == null) return entries.Length == 0;
        if (entries.Length != 1) return false;
        var entry = entries[0];
        if (entry.IsControlElement() || entry.Owner.IsHitTestVisible || entry.Owner.RenderSize != new Size()) return false;
        var peers = entry.GetChildren();
        var buttons = ((StackPanel)strip.Child).Children.Cast<Button>().ToArray();
        var icon = (Image)window.Template.FindName("PART_Icon",window);
        return peers != null && peers.Count == 4 && buttons.Length == 3 &&
            buttons.Select((b,i) => peers[i] == UIElementAutomationPeer.CreatePeerForElement(b) &&
                peers[i].GetPattern(PatternInterface.Invoke) != null).All(v => v) &&
            peers[3] == UIElementAutomationPeer.CreatePeerForElement(icon);
    }
    static Ribbon MakeRibbon(RibbonButton action)
    {
        var bar = new Ribbon { Title="Ribbon title", QuickAccessToolBar=new RibbonQuickAccessToolBar(),
            ApplicationMenu=new RibbonApplicationMenu() };
        bar.QuickAccessToolBar.Items.Add(action);
        bar.Items.Add(new RibbonTab {Header="Tools"});
        return bar;
    }
    static void Click(Ribbon ribbon, int index)
    {
        var strip = (StackPanel)Lights(TitleDock(ribbon)).Child;
        var button = (Button)strip.Children[index];
        Check(button.IsEnabled && button.IsHitTestVisible && WindowChrome.GetIsHitTestVisibleInChrome(button),
            "ribbon light can receive input " + index);
        Invoke(button);
    }
    static void Invoke(Button button)
    {
        var window = Window.GetWindow(button);
        var center = button.TranslatePoint(new Point(button.ActualWidth/2, button.ActualHeight/2), window);
        var hit = window.InputHitTest(center) as DependencyObject;
        Check(button.IsVisible && button.IsEnabled && (hit == button || hit != null && button.IsAncestorOf(hit)),
            "input reaches " + (button.Name.Length == 0 ? "light" : button.Name));
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    // Use the framework's real base template without changing the system
    // theme or asking DWM to switch composition off for the desktop.
    static void ApplyBase(RibbonWindow window, string name, bool templateOnly = false)
    {
        var theme=(ResourceDictionary)Application.LoadComponent(new Uri(
            "/System.Windows.Controls.Ribbon;component/themes/" + name + ".xaml", UriKind.Relative));
        if (!templateOnly) window.Resources.MergedDictionaries.Add(theme);
        var style=(Style)theme[new ComponentResourceKey(typeof(Ribbon),"RibbonWindowStyle")];
        foreach (Setter setter in style.Setters)
        {
            if (templateOnly && setter.Property != Control.TemplateProperty) continue;
            var reference=setter.Value as DynamicResourceExtension;
            if (reference != null) window.SetResourceReference(setter.Property, reference.ResourceKey);
            else window.SetValue(setter.Property, setter.Value);
        }
    }
    [DllImport("user32.dll")] static extern IntPtr GetSystemMenu(IntPtr window, bool reset);
    [DllImport("user32.dll")] static extern bool EndMenu();

    // Dispatch only the original icon event on the fixture's isolated desktop.
    // Observe the real system menu, dismissing it before any choice is made.
    static void CheckIcon(RibbonWindow window, Image icon, IntPtr hwnd)
    {
        var source = HwndSource.FromHwnd(hwnd);
        var menu = GetSystemMenu(hwnd, false);
        var point = icon.TranslatePoint(new Point(icon.ActualWidth/2,icon.ActualHeight/2),window);
        Check(icon.IsVisible && window.InputHitTest(point) == icon &&
            WindowChrome.GetIsHitTestVisibleInChrome(icon), "original icon receives input");
        int shown = 0;
        HwndSourceHook hook = delegate(IntPtr h,int msg,IntPtr w,IntPtr l,ref bool handled)
        {
            if (msg == 0x117 && h == hwnd)
            {
                Console.WriteLine("system popup handle={0} flag={1}", w == menu, l.ToInt64() >> 16);
                if (menu != IntPtr.Zero && (w == menu || (l.ToInt64() >> 16) != 0)) ++shown;
                EndMenu();
            }
            return IntPtr.Zero;
        };
        source.AddHook(hook);
        try
        {
            var click = new MouseButtonEventArgs(Mouse.PrimaryDevice, Environment.TickCount, MouseButton.Left)
                { RoutedEvent = UIElement.MouseLeftButtonDownEvent };
            icon.RaiseEvent(click);
            Pump();
            Check(shown == 1, "original icon opens exactly one native system menu");
        }
        finally { source.RemoveHook(hook); }
    }

    static void Interruptions(RibbonWindow window, Ribbon ribbon, TextBox editor, RibbonButton quick)
    {
        var strip = (StackPanel)Lights(TitleDock(ribbon)).Child;
        var red = (Button)strip.Children[0];
        int close = 0, stateChanges = 0, opened = 0;
        System.ComponentModel.CancelEventHandler veto = (s,e) => { ++close; e.Cancel=true; };
        EventHandler states = (s,e) => ++stateChanges;
        window.Closing += veto;
        window.StateChanged += states;
        try
        {
            RoutedEventHandler modal = (s,e) => {
                var child = new Window {Owner=window, Title="Confirm", Width=280, Height=140};
                child.Content = new TextBlock {Text="Confirmation"};
                child.Loaded += (sender,args) => child.Dispatcher.BeginInvoke(DispatcherPriority.Normal,
                    new Action(() => { if (child.IsVisible) ++opened; child.Close(); }));
                child.ShowDialog();
            };
            red.Click += modal;
            Click(ribbon, 0);
            red.Click -= modal;
            int afterModal = close;
            RoutedEventHandler zoom = (s,e) => {
                window.WindowState = WindowState.Maximized;
                window.WindowState = WindowState.Normal;
            };
            red.Click += zoom;
            Click(ribbon, 0);
            red.Click -= zoom;
            int afterZoom = close;
            var hwnd = new WindowInteropHelper(window).Handle;
            RoutedEventHandler theme = (s,e) => SendMessage(hwnd, 0x031A, IntPtr.Zero, IntPtr.Zero);
            red.Click += theme;
            Click(ribbon, 0);
            red.Click -= theme;
            Console.WriteLine("nested theme stale={0}", close - afterZoom);
            Check(close == afterZoom, "cancel red when theme changes inside Click");
            foreach (uint message in new uint[] { 0x007E, 0x031E, 0x0320 })
            {
                RoutedEventHandler change = (s,e) => SendMessage(hwnd, message, IntPtr.Zero, IntPtr.Zero);
                red.Click += change;
                Click(ribbon, 0);
                red.Click -= change;
                Check(close == afterZoom, "cancel nested display change " + message);
            }
            RoutedEventHandler rename = (s,e) => {
                SendMessage(hwnd, 0x001A, new IntPtr(0x000B), IntPtr.Zero); // unrelated setting
                ribbon.Title = "Changed title";
            };
            red.Click += rename;
            Click(ribbon, 0);
            red.Click -= rename;
            Console.WriteLine("modal={0} stale={1} state changes={2} stale={3} rename close={4}",
                opened, afterModal, stateChanges, afterZoom - afterModal, close - afterZoom);
            Check(opened == 1 && stateChanges == 2 && afterZoom == 0 && close == 1,
                "cancel interrupted red only");
            Check(window.IsVisible && Ready(window,ribbon) && Lights(TitleDock(ribbon)).Child == strip &&
                editor.SelectedText == "res" && quick.IsEnabled && quick.IsVisible,
                "retained title, selection and quick access after interruptions");
        }
        finally { window.Closing -= veto; window.StateChanged -= states; }
    }

    // WPF may create a new Freezable from the theme when invalidating the
    // current value. Check the restored base settings and native provider.
    static bool OriginalChrome(RibbonWindow window, WindowChrome before)
    {
        var now = WindowChrome.GetWindowChrome(window);
        return now != null && !DependencyPropertyHelper.GetValueSource(window,WindowChrome.WindowChromeProperty).IsCurrent &&
            now.UseAeroCaptionButtons == before.UseAeroCaptionButtons && now.GlassFrameThickness == before.GlassFrameThickness &&
            now.CaptionHeight == before.CaptionHeight && now.ResizeBorderThickness == before.ResizeBorderThickness;
    }

    // Observe one framework render without forcing a paint or running a timer.
    // The isolated desktop runner bounds the fixture lifetime.
    static bool FirstSlotRender(Action change, Func<bool> check)
    {
        bool result = false;
        var frame = new DispatcherFrame();
        EventHandler render = null;
        render = (s,e) => {
            CompositionTarget.Rendering -= render;
            result = check();
            frame.Continue = false;
        };
        CompositionTarget.Rendering += render;
        try
        {
            change();
            if (frame.Continue) Dispatcher.PushFrame(frame);
            return result;
        }
        finally { CompositionTarget.Rendering -= render; }
    }

    static void SlotCycle(RibbonWindow window, Ribbon ribbon, Panel layout, IntPtr hwnd,
                          TextBox editor, RibbonButton quick, WindowChrome before, DependencyObject parent)
    {
        var dock = TitleDock(ribbon);
        var strip = Lights(dock);
        var icon = (Image)window.Template.FindName("PART_Icon", window);
        var red = (Button)((StackPanel)strip.Child).Children[0];
        var root = layout as Grid;
        var panel = layout as DockPanel;
        int closes = 0, failures = 0;
        System.ComponentModel.CancelEventHandler veto = (s,e) => { ++closes; e.Cancel=true; };
        window.Closing += veto;
        try
        {
            Action<string,Action,Action> transition = (label, suspend, resume) => {
                bool firstRelease = FirstSlotRender(suspend, () => Lights(dock) == null &&
                    icon.Parent == parent && OriginalChrome(window,before));
                Pump();
                var keys = OriginalButtons(window);
                bool usable = keys.Length == 0 ? NativeHits(hwnd, Locations(hwnd)) == 3 :
                    keys.Length == 4 && keys.Count(b => b.IsVisible && b.IsEnabled && b.IsHitTestVisible) == 3;
                bool released = usable && Lights(dock) == null && icon.Parent == parent && dock.Children.Count == 3 &&
                    OriginalChrome(window,before);
                Console.WriteLine("slot-{0} released={1} collapse={2} dockVisible={3} hit={4} height={5} rootSlot={6}",
                    label, released, ribbon.IsCollapsed, dock.IsVisible, dock.IsHitTestVisible, dock.ActualHeight,
                    root == null ? ribbon.ActualHeight : root.RowDefinitions[0].ActualHeight);
                if (!released) ++failures;
                else TitleGridTest.CheckTitleAccess(hwnd, false);
                bool firstReturn = FirstSlotRender(resume, () => Ready(window,ribbon) &&
                    Lights(TitleDock(ribbon)) == strip && red.IsHitTestVisible && red.ActualHeight > 0);
                Pump();
                Console.WriteLine("slot-first {0} release={1} return={2}",label,firstRelease,firstReturn);
                Check(firstRelease && firstReturn && Ready(window,ribbon) && Lights(TitleDock(ribbon)) == strip &&
                    editor.SelectedText == "res",
                    "slot-return " + label);
                TitleGridTest.CheckTitleAccess(hwnd, true);
            };
            if (panel != null)
            {
                var status = panel.Children[0];
                transition("status-side", () => DockPanel.SetDock(status, Dock.Left),
                    () => DockPanel.SetDock(status, Dock.Bottom));
                status.Visibility = Visibility.Collapsed;
                DockPanel.SetDock(status, Dock.Top);
                Pump();
                Check(Lights(dock) == strip, "collapsed preceding header retains title");
                transition("status-top", () => status.Visibility = Visibility.Visible,
                    () => status.Visibility = Visibility.Collapsed);
                DockPanel.SetDock(status, Dock.Bottom);
                status.Visibility = Visibility.Visible;
                Pump();
                transition("dock-side", () => DockPanel.SetDock(ribbon, Dock.Bottom),
                    () => DockPanel.SetDock(ribbon, Dock.Top));
                transition("dock-fill", () => panel.LastChildFill = false, () => panel.LastChildFill = true);
                RoutedEventHandler flip = (s,e) => {
                    DockPanel.SetDock(status, Dock.Right);
                    DockPanel.SetDock(status, Dock.Bottom);
                };
                red.Click += flip;
                Click(ribbon, 0);
                red.Click -= flip;
                Check(closes == 0, "dock change cancels old close");
                Click(ribbon, 0);
                Check(failures == 0 && closes == 1 && editor.SelectedText == "res" &&
                    editor.Parent == panel && quick.IsVisible && quick.IsEnabled, "dock fresh close and retained editor");
                return;
            }
            ribbon.IsMinimized = true;
            Pump();
            Check(Ready(window,ribbon) && Lights(dock) == strip, "slot-minimized tabs keep the title");
            ribbon.IsMinimized = false;
            Pump();
            // The framework keeps its title dock while it collapses the tabs.
            ribbon.IsCollapsed = true;
            Pump();
            var center = red.TranslatePoint(new Point(red.ActualWidth/2, red.ActualHeight/2), window);
            var hit = window.InputHitTest(center) as DependencyObject;
            Check(ribbon.IsCollapsed && Lights(dock) == strip && red.IsVisible && red.IsEnabled &&
                (hit == red || hit != null && red.IsAncestorOf(hit)), "slot-collapsed tabs retain the usable title");
            ribbon.IsCollapsed = false;
            Pump();
            transition("hit-test", () => ribbon.IsHitTestVisible = false, () => ribbon.IsHitTestVisible = true);
            transition("outer-row", () => root.RowDefinitions[0].MaxHeight = 0,
                () => root.RowDefinitions[0].MaxHeight = double.PositiveInfinity);
            transition("title-height", () => dock.MaxHeight = 0, () => dock.MaxHeight = double.PositiveInfinity);
            var previous = root.RowDefinitions[0];
            root.RowDefinitions[0] = new RowDefinition { Height=GridLength.Auto };
            Pump();
            Check(Lights(dock) == strip && Ready(window,ribbon), "slot-compatible first row replacement");
            RoutedEventHandler retired = (s,e) => previous.MaxHeight = 0;
            red.Click += retired;
            Click(ribbon,0);
            red.Click -= retired;
            Check(closes == 1, "slot-retired row no longer cancels current commands");
            closes = 0;
            RoutedEventHandler shortChange = (s,e) => {
                root.RowDefinitions[0].MaxHeight = 0;
                root.RowDefinitions[0].MaxHeight = double.PositiveInfinity;
            };
            red.Click += shortChange;
            Click(ribbon, 0);
            red.Click -= shortChange;
            int stale = closes;
            Click(ribbon, 0);
            Console.WriteLine("slot-interrupted stale={0} fresh={1} missed={2}", stale, closes-stale, failures);
            Check(failures == 0 && stale == 0 && closes == 1 && editor.SelectedText == "res" &&
                  quick.IsVisible && quick.IsEnabled, "slot-command ownership");
        }
        finally { window.Closing -= veto; }
    }

    public static int Run(bool show, string theme, bool menu, bool interrupt, bool hiddenProbe, bool inSource, bool lateContent, bool afterHandle, bool afterIdle, bool beforeContent, bool beforeRibbon, bool dockTop)
    {
        var app = new Application();
        var window = new RibbonWindow {Width=980, Height=510, Title="Ribbon layout"};
        if (theme != null) ApplyBase(window, theme);
        var quick = new RibbonButton {Label="Quick access"};
        var ribbon = MakeRibbon(quick);
        var root = new Grid();
        root.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        root.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        root.RowDefinitions.Add(new RowDefinition());
        root.Children.Add(ribbon);
        var editor = new TextBox { Text="preserve" };
        Grid.SetRow(editor,2);
        root.Children.Add(editor);
        Panel layout = root;
        if (dockTop)
        {
            root.Children.Clear();
            DockPanel.SetDock(ribbon, Dock.Top);
            var status = new TextBlock { Text = "Ready" };
            DockPanel.SetDock(status, Dock.Bottom);
            layout = new DockPanel { Children = { status, ribbon, editor } };
        }
        if (beforeRibbon) root.Children.Remove(ribbon);
        if (!lateContent || beforeRibbon) window.Content=layout;
        if (show)
        {
            EventHandler render = null;
            render = (s,e) => {
                if (!window.IsVisible) return;
                CompositionTarget.Rendering -= render;
                SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                    new IntPtr(Ready(window,ribbon) ? 2 : 3));
            };
            CompositionTarget.Rendering += render;
            if (hiddenProbe)
            {
                // Publish only our own hidden HWND. Keep the UI thread free
                // while the parent queries the providers over the process boundary.
                // A second unshown RibbonWindow must not steal this HWND's request.
                var spareRoot = new Grid();
                spareRoot.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                spareRoot.RowDefinitions.Add(new RowDefinition());
                spareRoot.Children.Add(MakeRibbon(new RibbonButton { Label = "Other" }));
                var spare = new RibbonWindow { Content = lateContent ? null : spareRoot };
                if (beforeRibbon)
                {
                    var status = new TextBlock { Text = "Ready" };
                    DockPanel.SetDock(status, Dock.Bottom);
                    spare.Content = new DockPanel { Children = { status, new TextBlock { Text = "Loading" } } };
                }
                Action query = null;
                if (inSource)
                {
                    // Run before the adapter's handler or right after EnsureHandle.
                    // An STA wait allows incoming accessibility calls but does
                    // not drain the normal dispatcher queue.
                    query = delegate {
                        if (lateContent && !beforeContent) window.Content = layout;
                        var hwnd = new WindowInteropHelper(window).Handle;
                        Console.WriteLine(hwnd.ToInt64());
                        Console.WriteLine("{0} {1:X}", GetProp(hwnd, "Macdows.WindowStyler.Adapter.v1").ToInt64(),
                            GetWindowLongW(hwnd, -16) & 0x00c00000);
                        Console.Out.Flush();
                        var signal = System.Threading.Tasks.Task.Factory.StartNew(() => Console.ReadLine());
                        if (!signal.Wait(6000) || signal.Result != "show")
                            throw new TimeoutException("Source observer");
                        if (beforeRibbon)
                        {
                            Check(window.Content == root && root.Children.Count == 1 && root.Children[0] == editor,
                                "pending query preserves the original body");
                            root.Children.Insert(0, ribbon);
                        }
                        else if (beforeContent) window.Content = layout;
                    };
                    if (!afterHandle) window.SourceInitialized += delegate { query(); };
                }
                var hidden = new WindowInteropHelper(window).EnsureHandle();
                if (afterIdle)
                    window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(delegate {}));
                if (afterHandle) query();
                if (new WindowInteropHelper(spare).Handle != IntPtr.Zero || spare.IsLoaded)
                    throw new InvalidOperationException("Unrelated window initialized");
                if (inSource)
                {
                    if (beforeContent) CancelPendingRibbon(spare);
                    spare.Close();
                    return app.Run(window);
                }
                // Sample before any dispatcher operation or cross-process call.
                var immediateAdapter = GetProp(hidden, "Macdows.WindowStyler.Adapter.v1").ToInt64();
                var immediateStyle = GetWindowLongW(hidden, -16) & 0x00c00000;
                Console.WriteLine(hidden.ToInt64());
                Console.WriteLine("{0} {1:X}", immediateAdapter, immediateStyle);
                Console.Out.Flush();
                spare.Close();
                window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, new Action(delegate {
                    System.Threading.ThreadPool.QueueUserWorkItem(delegate {
                        var signal = Console.ReadLine();
                        window.Dispatcher.BeginInvoke(new Action(delegate {
                            if (signal == "show") window.Show();
                            else app.Shutdown(3);
                        }));
                    });
                }));
                return app.Run();
            }
            return app.Run(window);
        }
        var owner = new Window();
        var handle = new WindowInteropHelper(owner).EnsureHandle();
        window.Owner = owner;
        try
        {
            window.Show();
            Pump();
            var hwnd = new WindowInteropHelper(window).Handle;
            var request = hwnd.ToInt64() + "|" + handle.ToInt64() + "|258";
            var before = WindowChrome.GetWindowChrome(window);
            var icon = (Image)window.Template.FindName("PART_Icon",window);
            var parent = icon.Parent;
            var originalStyle = window.WindowStyle;
            var dock = TitleDock(ribbon);
            var commands = OriginalButtons(window);
            var states = commands.Select(b=>new {b.Visibility, b.IsEnabled, b.IsHitTestVisible, b.Command}).ToArray();
            bool native = before.UseAeroCaptionButtons;
            var thickness = before.GlassFrameThickness;
            Check((theme == null ? native && thickness.Top > 0 && commands.Length == 0 :
                commands.Length == 4 && commands[0].IsVisible && commands[0].IsEnabled && commands[0].IsHitTestVisible) &&
                dock.Children.Count == 3, "original ribbon " + (theme ?? "glass"));
            if (menu)
            {
                CheckIcon(window,icon,hwnd);
                Check(Entry.Attach(request) == 0, "attach for icon");
                Pump();
                Check(Ready(window,ribbon), "title ready for menu");
                CheckIcon(window,icon,hwnd);
                var release = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,release,handle,IntPtr.Zero).ToInt32() == 0x4D414357, "icon detach");
                Pump();
                Check(icon.Parent == parent, "original icon parent");
                CheckIcon(window,icon,hwnd);
                return 0;
            }
            var stock = new RectI();
            if (interrupt)
            {
                window.WindowState = WindowState.Maximized;
                Pump();
                stock = MaximizedBounds(window);
                window.WindowState = WindowState.Normal;
                Pump();
            }
            var points = Locations(hwnd);
            var beforeHits = NativeHits(hwnd,points);
            TitleGridTest.CheckTitleAccess(hwnd, false);
            bool policy = Environment.GetCommandLineArgs().Contains("--ribbon-policy");
            var rules = new Button[4];
            if (policy)
            {
                Check(commands.Length == 4, "policy requires four template commands");
                for (int i = 0; i < commands.Length; i++)
                {
                    rules[i] = new Button { IsEnabled = i != 0 };
                    commands[i].SetBinding(UIElement.IsEnabledProperty,
                        new Binding("IsEnabled") { Source = rules[i], Mode = BindingMode.OneWay });
                }
                commands[1].SetBinding(UIElement.VisibilityProperty,
                    new Binding("Visibility") { Source = rules[1], Mode = BindingMode.TwoWay });
                Pump();
            }
            var code = Entry.Probe(request);
            Check(code == 0, "original ribbon probe " + code);
            code = Entry.Attach(request);
            Check(code == 0, "attach " + code);
            Pump();
            Check(Ready(window,ribbon) && originalStyle == window.WindowStyle &&
                before.UseAeroCaptionButtons == native && before.GlassFrameThickness == thickness, "left, icon and isolated chrome");
            Capture(window);
            if (beforeHits > 0)
                Check(NativeHits(hwnd,points) == 0, "original native hit targets disabled");
            int count = 0;
            quick.Click += (s,e) => ++count;
            quick.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
            editor.Select(1,3);
            Check(count == 1 && quick.IsEnabled && quick.IsVisible, "quick access");
            if (Environment.GetCommandLineArgs().Contains("--ribbon-route"))
            {
                var sourceButton = commands[0];
                var properties = new[] { Button.CommandParameterProperty, Button.CommandTargetProperty,
                    Button.CommandProperty, WindowChrome.IsHitTestVisibleInChromeProperty };
                object[] other = { "custom", editor, SystemCommands.MinimizeWindowCommand, false };
                int attempts = 0, failures = 0;
                System.ComponentModel.CancelEventHandler routeVeto = (s,e) => { ++attempts; e.Cancel = true; };
                window.Closing += routeVeto;
                for (int i = 0; i < properties.Length; i++)
                {
                    var property = properties[i];
                    var value = sourceButton.GetValue(property);
                    var red = (Button)((StackPanel)Lights(dock).Child).Children[0];
                    RoutedEventHandler swap = (s,e) => {
                        sourceButton.SetCurrentValue(property, other[i]);
                        sourceButton.SetCurrentValue(property, value);
                    };
                    attempts = 0;
                    red.Click += swap;
                    Click(ribbon, 0);
                    red.Click -= swap;
                    int stale = attempts;
                    attempts = 0;
                    Click(ribbon, 0);
                    sourceButton.SetCurrentValue(property, other[i]);
                    Pump();
                    bool released = Lights(dock) == null && sourceButton.IsVisible && sourceButton.IsEnabled &&
                        sourceButton.IsHitTestVisible && Equals(sourceButton.GetValue(property), other[i]);
                    sourceButton.SetCurrentValue(property, value);
                    Pump();
                    bool resumed = Ready(window,ribbon) && !sourceButton.IsEnabled && !sourceButton.IsHitTestVisible && !sourceButton.IsVisible;
                    Console.WriteLine("{0} stale={1} fresh={2} released={3} resumed={4}",
                        property.Name, stale, attempts, released, resumed);
                    if (stale != 0 || attempts != 1 || !released || !resumed) failures++;
                    if (!resumed) break;
                }
                window.Closing -= routeVeto;
                Check(failures == 0 && editor.SelectedText == "res" && quick.IsVisible && quick.IsEnabled,
                    "command changes retire old input and preserve host actions");
                return 0;
            }
            if (policy)
            {
                var strip = (StackPanel)Lights(dock).Child;
                var red = (Button)strip.Children[0];
                var yellow = (Button)strip.Children[1];
                var green = (Button)strip.Children[2];
                Check(!red.IsEnabled && yellow.IsEnabled && green.IsEnabled, "host close policy before attach");
                Check(Painted(red,150,150,150) && Painted(yellow,255,189,46) && Painted(green,40,200,64),
                      "initial disabled light and shared metrics");
                Check(rules[1].Visibility == Visibility.Visible, "suppression preserves two-way visibility");
                var pendingMin = (IInvokeProvider)new ButtonAutomationPeer(yellow).GetPattern(PatternInterface.Invoke);
                pendingMin.Invoke();
                rules[1].Visibility = Visibility.Collapsed;
                Pump();
                Check(!yellow.IsVisible && window.WindowState == WindowState.Normal && red.IsVisible &&
                      green.IsVisible && Ready(window,ribbon), "hidden minimize cancels queued input");
                rules[1].Visibility = Visibility.Visible;
                Pump();
                Check(yellow.IsVisible && yellow.IsEnabled, "minimize visibility returns");
                var box = (UIElement)commands[2].Parent;
                box.Visibility = Visibility.Hidden;
                Pump();
                Check(!green.IsVisible && !green.IsEnabled && quick.IsVisible, "hidden parent withdraws command");
                box.ClearValue(UIElement.VisibilityProperty);
                box.IsEnabled = false;
                Pump();
                Check(!green.IsEnabled && quick.IsEnabled, "caption parent cannot disable quick access");
                box.ClearValue(UIElement.IsEnabledProperty);
                rules[0].IsEnabled = true;
                rules[1].IsEnabled = false;
                Pump();
                Check(red.IsEnabled && !yellow.IsEnabled && green.IsEnabled && Ready(window,ribbon),
                      "host can transfer restriction to minimize");
                Check(Painted(red,255,95,87) && Painted(yellow,150,150,150) && Painted(green,40,200,64),
                      "palette follows host changes");
                var invoke = (IInvokeProvider)new ButtonAutomationPeer(green).GetPattern(PatternInterface.Invoke);
                invoke.Invoke();
                rules[2].IsEnabled = false;
                Pump();
                Check(!green.IsEnabled && window.WindowState == WindowState.Normal, "queued maximize denied");
                rules[2].IsEnabled = true;
                rules[3].IsEnabled = false;
                Pump();
                Click(ribbon,2);
                Check(window.WindowState == WindowState.Maximized && !green.IsEnabled, "restore has independent policy");
                rules[3].IsEnabled = true;
                rules[2].IsEnabled = false;
                Pump();
                Click(ribbon,2);
                Check(window.WindowState == WindowState.Normal && !green.IsEnabled, "maximize policy returns");
                commands[0].Visibility = Visibility.Hidden;
                Pump();
                Check(!red.IsVisible && !red.IsEnabled && yellow.IsVisible, "late local visibility");
                commands[0].Visibility = Visibility.Visible;
                Pump();
                Check(red.IsVisible && red.IsEnabled, "late local visibility returns");
                commands[0].IsEnabled = false;
                int attempts = 0;
                System.ComponentModel.CancelEventHandler denied = (s,e) => { ++attempts; e.Cancel = true; };
                window.Closing += denied;
                if (red.IsEnabled) Invoke(red);
                window.Closing -= denied;
                Check(!red.IsEnabled && attempts == 0, "same-value close denial cancels input");
                Check(editor.SelectionLength == 3 && quick.IsEnabled, "editor and quick access retained");
                var release = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,release,handle,IntPtr.Zero).ToInt32() == 0x4D414357, "policy detach");
                Pump();
                Check(!commands[0].IsEnabled && !commands[1].IsEnabled && !commands[2].IsEnabled &&
                      !BindingOperations.IsDataBound(commands[0],UIElement.IsEnabledProperty) &&
                      BindingOperations.IsDataBound(commands[1],UIElement.IsEnabledProperty), "latest permissions restored");
                rules[1].Visibility = Visibility.Hidden;
                Pump();
                Check(commands[1].Visibility == Visibility.Hidden &&
                      BindingOperations.IsDataBound(commands[1],UIElement.VisibilityProperty), "visibility binding restored");
                rules[1].IsEnabled = rules[2].IsEnabled = true;
                Pump();
                Check(commands[1].IsEnabled && commands[2].IsEnabled && !commands[0].IsEnabled,
                      "restored bindings still follow host");
                return 0;
            }
            if (dockTop || Environment.GetCommandLineArgs().Contains("--slot-cycle"))
            {
                SlotCycle(window, ribbon, layout, hwnd, editor, quick, before, parent);
                quick.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                Check(count == 2, "slot-quick access exactly once after recovery");
                var release = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,release,handle,IntPtr.Zero).ToInt32() == 0x4D414357, "slot-detach");
                Pump();
                TitleGridTest.CheckTitleAccess(hwnd, false);
                Check(icon.Parent == parent && dock.Children.Count == 3 && OriginalChrome(window,before),
                    "slot-original title handed back");
                return 0;
            }
            if (interrupt)
            {
                Click(ribbon,2);
                Check(MaximizedBounds(window).Equals(stock) && Ready(window,ribbon), "original maximized work area");
                TitleGridTest.CheckTitleAccess(hwnd, true);
                Click(ribbon,2);
                Check(window.WindowState == WindowState.Normal, "restore before interrupted clicks");
                Interruptions(window, ribbon, editor, quick);
                quick.RaiseEvent(new RoutedEventArgs(ButtonBase.ClickEvent));
                Check(count == 2, "quick access still executes once");
                var endTest = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,endTest,handle,IntPtr.Zero).ToInt32() == 0x4D414357, "interrupt detach");
                Pump();
                TitleGridTest.CheckTitleAccess(hwnd, false);
                Check(icon.Parent == parent && dock.Children.Count == 3, "restored original row");
                return 0;
            }
            ribbon.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(Ready(window,ribbon), "physical left in RTL");
            RefreshFrame(hwnd);
            Check(Ready(window,ribbon) && editor.SelectionLength == 3 && quick.IsEnabled,
                "frame refresh keeps title layout, editor selection and quick access");
            Check(CaptionPeers(window,ribbon), "window exposes the actual three buttons and icon in RTL");
            ribbon.FlowDirection = FlowDirection.LeftToRight;
            Pump();
            Click(ribbon,2);
            Check(window.WindowState == WindowState.Maximized && Ready(window,ribbon), "maximize");
            Click(ribbon,2);
            Check(window.WindowState == WindowState.Normal && Ready(window,ribbon), "restore");
            Click(ribbon,1);
            Check(window.WindowState == WindowState.Minimized, "minimize");
            SendMessage(hwnd, 0x031A, IntPtr.Zero, IntPtr.Zero);
            Pump();
            window.WindowState = WindowState.Normal;
            Pump();
            var restoredStrip = (StackPanel)Lights(TitleDock(ribbon)).Child;
            Check(Ready(window, ribbon) && restoredStrip.Children[1].IsEnabled,
                  "minimize command available after iconic theme refresh");
            int close = 0;
            System.ComponentModel.CancelEventHandler veto = (s,e) => { ++close; e.Cancel=true; };
            window.Closing += veto;
            Click(ribbon,0);
            window.Closing -= veto;
            Check(close == 1 && window.IsVisible, "cancel close");
            var heldChrome = WindowChrome.GetWindowChrome(window);
            var prior = ribbon;
            ribbon = MakeRibbon(new RibbonButton {Label="Next"});
            root.Children.Remove(prior);
            root.Children.Insert(0,ribbon);
            Pump();
            Check(Ready(window,ribbon) && dock.Children.Count == 3 && editor.SelectedText == "res",
                "title rebuild, previous dock and input");
            Check(WindowChrome.GetWindowChrome(window) == heldChrome, "no glass reset during title replacement");
            Check(CaptionPeers(window,ribbon), "one accessible group after ribbon replacement");
            TitleGridTest.CheckTitleAccess(hwnd, true);
            dock = TitleDock(ribbon);
            if (theme == "aero2.normalcolor")
            {
                var held = Lights(dock);
                bool rendered = false, ready = false;
                EventHandler observe = null;
                observe = (sender, args) => {
                    CompositionTarget.Rendering -= observe;
                    rendered = true;
                    ready = Ready(window, ribbon) && OriginalButtons(window).Length == 4;
                };
                CompositionTarget.Rendering += observe;
                ApplyBase(window, "generic", true);
                Pump();
                Console.WriteLine("new template rendered={0} ready={1} strip={2} chrome={3}",
                    rendered,ready,Lights(TitleDock(ribbon)) == held,WindowChrome.GetWindowChrome(window) == heldChrome);
                Check(Ready(window, ribbon) && Lights(TitleDock(ribbon)) == held &&
                    WindowChrome.GetWindowChrome(window) == heldChrome && rendered && ready,
                    "window template swap without restoring system buttons");
                CompositionTarget.Rendering -= observe;
                commands = OriginalButtons(window);
                icon = (Image)window.Template.FindName("PART_Icon", window);
                parent = (Grid)window.Template.FindName("ButtonPanel", window);
                dock = TitleDock(ribbon);
                Check(commands.Length == 4 && parent != null, "new template owns command group and icon");
                Check(CaptionPeers(window,ribbon), "replacement template publishes current controls only");
                TitleGridTest.CheckTitleAccess(hwnd, true);
            }
            var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            Check(SendMessage(hwnd,detach,handle,IntPtr.Zero).ToInt32() == 0x4D414357, "detach");
            Pump();
            Check(CaptionPeers(window,ribbon), "accessibility entry removed on detach");
            TitleGridTest.CheckTitleAccess(hwnd, false);
            var after = WindowChrome.GetWindowChrome(window);
            if (beforeHits > 0)
                Check(NativeHits(hwnd,points) == beforeHits, "original native hits restored");
            for (int i = 0; i < commands.Length; ++i)
            {
                var b = commands[i];
                Console.WriteLine("{0} before={1} after={2} visibleCurrent={3} enabledCurrent={4} inputCurrent={5}",
                    b.Name, states[i], new { b.Visibility, b.IsEnabled, b.IsHitTestVisible, b.Command },
                    DependencyPropertyHelper.GetValueSource(b, UIElement.VisibilityProperty).IsCurrent,
                    DependencyPropertyHelper.GetValueSource(b, UIElement.IsEnabledProperty).IsCurrent,
                    DependencyPropertyHelper.GetValueSource(b, UIElement.IsHitTestVisibleProperty).IsCurrent);
            }
            if (commands.Length > 0)
            {
                // WPF may defer CanExecute while a template trigger keeps
                // Restore collapsed. Check its actual enabled state when shown.
                Check(OriginalButtons(window).SequenceEqual(commands) &&
                    commands.Select((b,i) => b.Command == states[i].Command && b.Visibility == states[i].Visibility &&
                        b.IsHitTestVisible == states[i].IsHitTestVisible &&
                        (b.Visibility == Visibility.Collapsed || b.IsEnabled == states[i].IsEnabled) &&
                        !DependencyPropertyHelper.GetValueSource(b,UIElement.IsEnabledProperty).IsCurrent).All(ok=>ok),
                    "button identity, command, visibility, input and visible enabled states restored");
                Invoke(commands[2]);
                Check(window.WindowState == WindowState.Maximized && commands[3].IsVisible &&
                    !commands[2].IsVisible,"original maximize and restore trigger");
                Invoke(commands[3]);
                Check(window.WindowState == WindowState.Normal && !commands[3].IsVisible &&
                    commands[2].IsVisible, "original restore and maximize trigger");
            }
            Check(after.UseAeroCaptionButtons == native && after.GlassFrameThickness == before.GlassFrameThickness &&
                window.WindowStyle == originalStyle && icon.Parent == parent && dock.Children.Count == 3 &&
                dock.Children.OfType<ContentControl>().All(c=>c.Visibility == Visibility.Visible),
                "original chrome, icon parent and placeholders");
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { window.Close(); owner.Close(); }
    }
}
