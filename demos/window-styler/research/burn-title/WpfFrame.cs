using System;
using System.ComponentModel;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

// Standalone WPF counterpart to the frame declarations in burn-managed-layout.json.
// No bundle, engine, application callbacks or package data are executed.
class WpfFrame
{
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int style);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32.dll")] static extern IntPtr GetSystemMenu(IntPtr hwnd, bool reset);
    [DllImport("user32.dll")] static extern uint EnableMenuItem(IntPtr menu, uint item, uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);

    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32.dll")] static extern IntPtr SetActiveWindow(IntPtr hwnd);
    static void MenuCycle(IntPtr hwnd)
    {
        var source = HwndSource.FromHwnd(hwnd);
        var menu = GetSystemMenu(hwnd, false);
        bool shown = false, exited = false;
        HwndSourceHook hook = delegate(IntPtr h, int msg, IntPtr w, IntPtr l, ref bool handled)
        {
            if (msg==0x211 || msg==0x116 || msg==0x117 || msg==0x125 || msg==0x212)
                Console.WriteLine("menu {0:X} min={1} max={2} restore={3}", msg, GetMenuState(menu,0xf020,0), GetMenuState(menu,0xf030,0), GetMenuState(menu,0xf120,0));
            if (msg == 0x117) {
                shown = w == menu;
                PostMessageW(h, 0x1f, IntPtr.Zero, IntPtr.Zero);
            }
            if (msg == 0x212) exited = true;
            return IntPtr.Zero;
        };
        // Closing the owned dialog can leave no active window on a private
        // desktop. SC_KEYMENU needs an active owner on this UI thread.
        SetActiveWindow(hwnd);
        source.AddHook(hook);
        try { SendMessageW(hwnd, 0x112, new IntPtr(0xf100), new IntPtr(32)); }
        finally { source.RemoveHook(hook); }
        Check(shown && exited, "system menu opened and cancelled");
    }
    static int count;
    static IntPtr controller;
    static void Check(bool ok, string name)
    {
        if (!ok) throw new InvalidOperationException(name);
        Console.WriteLine("PASS " + name);
        count++;
    }
    static void Drain(Window w)
    {
        w.UpdateLayout();
        w.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(delegate {}));
    }
    static T Find<T>(DependencyObject root, string name) where T : FrameworkElement
    {
        var element = root as T;
        if (element != null && (name == null || name == element.Name)) return element;
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var value = Find<T>(VisualTreeHelper.GetChild(root, i), name);
            if (value != null) return value;
        }
        return null;
    }
    static void Click(Button button)
    {
        var peer = UIElementAutomationPeer.CreatePeerForElement(button);
        ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
    }
    static int Hit(IntPtr h, FrameworkElement item)
    {
        var p = item.PointToScreen(new Point(item.ActualWidth / 2, item.ActualHeight / 2));
        return SendMessageW(h, 0x84, IntPtr.Zero, new IntPtr(((int)p.Y << 16) | ((int)p.X & 0xffff))).ToInt32();
    }
    static bool Native(IntPtr hwnd, bool visible)
    {
        Accessibility.IAccessible title;
        Guid iid = typeof(Accessibility.IAccessible).GUID;
        return AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title) == 0 &&
            (GetWindowLongW(hwnd, -16) & 0xc00000) == (visible ? 0xc00000 : 0x800000) &&
            title != null && (visible ? title.accChildCount == 5 :
                (title.accChildCount == 0 && (Convert.ToInt32(title.get_accState(0)) & 0x8001) == 0x8001));
    }
    [StructLayout(LayoutKind.Sequential)]
    struct FrameRect { internal int Left, Top, Right, Bottom; }
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,int attr,out FrameRect bounds,int size);
    static Button[] Lights(Window w, int expected)
    {
        var edge = Find<Border>(w, "MacdowsTitleLights");
        var strip = edge == null ? null : edge.Child as StackPanel;
        if (strip == null) throw new InvalidOperationException("missing frame");
        var buttons = strip.Children.OfType<Button>().Where(b => b.IsVisible).ToArray();
        var row = (DockPanel)edge.Parent;
        var centers = buttons.Select(b => b.TranslatePoint(new Point(b.ActualWidth / 2, 0), row).X).ToArray();
        double left = edge.TranslatePoint(new Point(), row).X;
        Console.WriteLine("centers DIP={0}", string.Join(",", centers));
        var h = new WindowInteropHelper(w).Handle;
        FrameRect bounds;
        Check(DwmGetWindowAttribute(h,9,out bounds,16)>=0 && bounds.Right>bounds.Left,"visible frame");
        var scale=HwndSource.FromHwnd(h).CompositionTarget.TransformToDevice.M11;
        var physical=buttons.Select(b=>b.PointToScreen(new Point(b.ActualWidth/2,0)).X-bounds.Left).ToArray();
        Console.WriteLine("DWM centers={0} scale={1}",string.Join(",",physical),scale);
        Check(physical.Select((x,i)=>Math.Abs(x-(18+20*i)*scale)<=1.1).All(ok=>ok) &&
            centers.Select((x,i)=>Math.Abs(x-centers[0]-20*i)<0.6).All(ok=>ok) &&
            buttons.All(b => Math.Abs(b.ActualWidth - 20) < 0.6 && b.Template.FindName("Dot", b) is FrameworkElement &&
                Math.Abs(((FrameworkElement)b.Template.FindName("Dot", b)).ActualWidth - 12) < 0.6),
            "compact centers, slots and diameter");
        Console.WriteLine("row count={0} edge={1} width={2} height={3}", buttons.Length, left, row.ActualWidth, row.ActualHeight);
        var diagnostic = RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
        var handle = new WindowInteropHelper(w).Handle;
        Check(SendMessageW(handle,diagnostic,new IntPtr(18),IntPtr.Zero)==IntPtr.Zero &&
            SendMessageW(handle,diagnostic,new IntPtr(19),IntPtr.Zero)==IntPtr.Zero &&
            SendMessageW(handle,diagnostic,new IntPtr(28),IntPtr.Zero).ToInt32()==expected,
            "ready, no frame error, enabled count independent");
        int slots = row.ActualWidth < 100 ? expected : 3;
        Check(buttons.Length == slots && Math.Abs(left) < 0.6 && buttons.Take(expected).All(b => b.IsEnabled) &&
            buttons.Skip(expected).All(b => !b.IsEnabled && b.Command == null && b.CommandTarget == null),
            "physical first control and native roles");
        if (slots==3 && expected==1 && w.FlowDirection==FlowDirection.LeftToRight)
        {
            var bmp=new System.Windows.Media.Imaging.RenderTargetBitmap((int)Math.Ceiling(w.ActualWidth*scale),
                (int)Math.Ceiling(row.ActualHeight*scale)+4,96*scale,96*scale,PixelFormats.Pbgra32);
            bmp.Render(w);
            for(int i=0;i<3;++i)
            {
                var p=buttons[i].TranslatePoint(new Point(buttons[i].ActualWidth/2,buttons[i].ActualHeight/2),w);
                var pixel=new int[1];
                bmp.CopyPixels(new Int32Rect((int)(p.X*scale),(int)(p.Y*scale),1,1),pixel,4,0);
                Check((pixel[0]&0xffffff)==(i==0 ? 0xff5f57 : 0x969696),"rendered tool light color");
            }
        }
        return buttons;
    }
    static void Release(IntPtr hwnd)
    {
        Check(SendMessageW(hwnd, RegisterWindowMessageW("Macdows.WindowStyler.Detach.v1"),controller,
            IntPtr.Zero).ToInt32() == 0x4D414357, "release");
    }
    static void Run(Window w, bool main, bool extended)
    {
        var text = new TextBox { Text = "keep selection", MinWidth=210 };
        var business = new Button { Content = "Cancel operation" };
        var stack = new StackPanel { Children = { text, business } };
        FrameworkElement content = extended ? (FrameworkElement)new Grid { Children = { stack } } : new Border { Child = stack };
        int actions = 0, close = 0, unloaded = 0;
        business.Click += (s,e) => ++actions;
        CancelEventHandler veto = (s,e) => { ++close; e.Cancel = true; };
        w.Closing += veto;
        w.Content = content;
        content.Unloaded += (s,e) => ++unloaded;
        var hwnd = new WindowInteropHelper(w).EnsureHandle();
        var request = hwnd.ToInt64() + "|" + controller.ToInt64() + "|258";
        var body = new Point();
        var size = new Size();
        DependencyObject original = null;
        int result = -1, loads = 0;
        content.Loaded += (s,e) => ++loads;
        SizeChangedEventHandler early = null;
        early = (s,e) => {
            if (VisualTreeHelper.GetParent(content) == null) return;
            w.SizeChanged -= early;
            body = content.PointToScreen(new Point());
            size = content.RenderSize;
            original = VisualTreeHelper.GetParent(content);
            Console.WriteLine("original {0} style={1:X} mode={2} body={3} size={4}",w.Title,GetWindowLongW(hwnd,-16),w.SizeToContent,body,size);
            Check(!w.IsLoaded && !content.IsLoaded && Native(hwnd,true) && Entry.Probe(request) == 0, "default WPF frame before load");
            result = Entry.Attach(request);
        };
        w.SizeChanged += early;
        w.Show();
        Drain(w);
        Console.WriteLine("attach={0} loads={1} unloads={2}",result,loads,unloaded);
        Check(result == 0 && loads==1 && unloaded==0, "adapter 258 before sole load");
        text.Focus();
        text.Select(2,4);
        var lamps = Lights(w,main ? 2 : 1);
        if (!main && w.SizeToContent == SizeToContent.Manual)
        {
            double wide = w.Width;
            w.Width = 90;
            Drain(w);
            Check(Lights(w,1).Length == 1,"compact tool keeps only Close");
            w.Width = wide;
            Drain(w);
            var restored = Lights(w,1);
            Check(restored.Length == 3 && lamps[0] == restored[0],"tool returns to three slots");
        }
        var row = (DockPanel)Find<Border>(w, "MacdowsTitleLights").Parent;
        var label = Find<TextBlock>(row, null);
        var delta = content.PointToScreen(new Point()) - body;
        Console.WriteLine("mounted delta={0} size={1} unloads={2} style={3:X}",delta,content.RenderSize,unloaded,GetWindowLongW(hwnd,-16));
        Check(delta.Length <= 1.1 && Math.Abs(size.Width-content.ActualWidth)<1 && Math.Abs(size.Height-content.ActualHeight)<1 &&
            original == VisualTreeHelper.GetParent(content) && w.Content == content && unloaded == 0, "original content and bounds");
        Check(Native(hwnd,false) && Hit(hwnd,lamps[0]) == 1 && Hit(hwnd,label) == 2, "native providers retired, close and drag hits");
        w.Title += " updated";
        SendMessageW(hwnd,0x031a,IntPtr.Zero,IntPtr.Zero);
        SetWindowLongW(hwnd,-16,GetWindowLongW(hwnd,-16)|0xc00000);
        Drain(w);
        Check(label.Text == w.Title && Native(hwnd,false) && text.SelectedText == "ep s" && business.IsEnabled,
            "theme, caption refresh, title and editor");
        Click(business);
        Drain(w);
        Check(actions == 1 && close == 0, "body callback is independent");
        w.FlowDirection = FlowDirection.RightToLeft;
        Drain(w);
        Check(Lights(w,main ? 2 : 1)[0] == lamps[0], "same lights after mirror");
        w.FlowDirection = FlowDirection.LeftToRight;
        Drain(w);
        Click(lamps[0]); Drain(w);
        Check(close == 1 && w.IsVisible, "original closing veto");
        if (main)
        {
            w.ResizeMode = ResizeMode.NoResize;
            Drain(w);
            var fixedLights = Lights(w,1);
            Check(fixedLights.Length == 3 && !fixedLights[1].IsEnabled && !fixedLights[2].IsEnabled,
                "fixed wide frame reserves inert lights");
            w.ResizeMode = ResizeMode.CanMinimize;
            Drain(w);
            lamps = Lights(w,2);
            Check(lamps.Length == 3 && !lamps[2].IsEnabled, "disabled zoom stays gray");
            Click(lamps[1]); Drain(w);
            Check(w.WindowState == WindowState.Minimized, "system minimize");
            w.WindowState = WindowState.Normal; Drain(w);
            var menu = GetSystemMenu(hwnd,false);
            EnableMenuItem(menu,0xf060,1);
            Click(lamps[0]); Drain(w);
            Check(close == 1, "disabled system close rejected");
            EnableMenuItem(menu,0xf060,0);
            var child = new Window { Title="SourceResolutionDialog", ResizeMode=ResizeMode.CanMinimize,
                WindowStyle=WindowStyle.ToolWindow, Owner=w, Width=600, Height=400 };
            Run(child,false,true);
            Check(Native(hwnd,false) && w.IsVisible, "owner independent of tool window");
            w.ResizeMode = ResizeMode.CanResize;
            Drain(w);
            lamps = Lights(w,3);
            Check(Native(hwnd,false) && (GetWindowLongW(hwnd,-16)&0x70000)==0x70000, "resizing frame retained");
            MenuCycle(hwnd); Drain(w);
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Maximized && Native(hwnd,false) && lamps[2].IsEnabled, "maximize and offer restore");
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Normal && Native(hwnd,false) && unloaded==0, "green restores in place");
            Click(lamps[2]); Drain(w);
            MenuCycle(hwnd); Drain(w);
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Normal && lamps[2].IsEnabled, "maximize available after maximized system menu");
            EnableMenuItem(menu,0xf030,1);
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Normal, "disabled system maximize rejected");
            EnableMenuItem(menu,0xf030,0);
            w.ResizeMode = ResizeMode.CanMinimize;
            Drain(w);
            lamps = Lights(w,2);
            w.WindowStyle = WindowStyle.None;
            Drain(w);
            Check(Find<Border>(w,"MacdowsTitleLights")==null && !lamps[0].IsEnabled &&
                (GetWindowLongW(hwnd,-16)&0xc00000)==0, "borderless interval retires commands");
            w.WindowStyle = WindowStyle.SingleBorderWindow;
            Drain(w);
            lamps = Lights(w,2);
            Check(Native(hwnd,false) && unloaded==0, "caption recovered without unloading");
            SetProp(controller,"Macdows.WindowStyler.Host.Parent.v2",controller);
            SetProp(controller,"Macdows.WindowStyler.Wpf.AutomaticDialogs.v1",controller);
            var modal = new Window { Owner=w, Title="Modal", ResizeMode=ResizeMode.CanMinimize,
                WindowStyle=WindowStyle.ToolWindow, Content=new Border { Child=new Button { Content="Keep" } },
                SizeToContent=SizeToContent.WidthAndHeight, MinWidth=200 };
            bool registered=false;
            modal.ContentRendered += (s,e) => {
                var childHwnd=new WindowInteropHelper(modal).Handle;
                registered=GetProp(hwnd,"Macdows.WindowStyler.Wpf.OwnedDialog.v1")==childHwnd &&
                    GetProp(childHwnd,"Macdows.WindowStyler.Owner.v1")==controller &&
                    Native(childHwnd,false) && Find<Border>(modal,"MacdowsTitleLights")!=null;
                modal.Close();
            };
            modal.ShowDialog();
            Drain(w);
            Check(registered && GetProp(hwnd,"Macdows.WindowStyler.Wpf.OwnedDialog.v1")==IntPtr.Zero &&
                Native(hwnd,false), "automatic modal attachment and independent close");
            foreach (var sizing in new[] { SizeToContent.Height, SizeToContent.WidthAndHeight })
            {
                var heights = new double[2];
                var widths = new double[2];
                bool acquired = false, sync = false;
                for (int k=0;k<2;++k)
                {
                    if (k==0) SetProp(controller,"Macdows.WindowStyler.Wpf.AutomaticDialogs.v1",hwnd);
                    else SetProp(controller,"Macdows.WindowStyler.Wpf.AutomaticDialogs.v1",controller);
                    var sheet = new Window { Owner=w, SizeToContent=sizing,
                        WindowStartupLocation=WindowStartupLocation.CenterOwner, Content=new Border { Height=72, Width=350 } };
                    if (sizing == SizeToContent.Height) sheet.Width = 430;
                    sheet.Loaded += (s,e) => {
                        Console.WriteLine("loaded {0} height={1} sizing={2} source={3}", k, sheet.ActualHeight,
                            sheet.SizeToContent, HwndSource.FromHwnd(new WindowInteropHelper(sheet).Handle).SizeToContent);
                        sheet.MinHeight = sheet.ActualHeight;
                        if (sizing == SizeToContent.WidthAndHeight) sheet.MinWidth = sheet.ActualWidth;
                    };
                    sheet.ContentRendered += (s,e) => {
                        var h = new WindowInteropHelper(sheet).Handle;
                        heights[k] = sheet.ActualHeight;
                        widths[k] = sheet.ActualWidth;
                        acquired = GetProp(h,"Macdows.WindowStyler.Owner.v1")==controller;
                        sync = GetProp(h,"Macdows.WindowStyler.Startup.Synchronous.v1")==controller;
                        Console.WriteLine("auto-modal {0} height={1} window={2} source={3} acquired={4} sync={5}",
                            k,heights[k],sheet.SizeToContent,HwndSource.FromHwnd(h).SizeToContent,acquired,sync);
                        sheet.Close();
                    };
                    sheet.ShowDialog();
                    if (k == 0) Check(!acquired && heights[0] > 0, sizing + " reference uses native frame");
                    Drain(w);
                }
                Check(acquired && Math.Abs(heights[1]-heights[0])<=1 && Math.Abs(widths[1]-widths[0])<=1,
                    sizing + " modal keeps native size");
                Check(sync, sizing + " modal publishes hidden synchronous handoff");
            }
            var old = lamps[0];
            w.Template = new ControlTemplate(typeof(Window)) { VisualTree = new FrameworkElementFactory(typeof(ContentPresenter)) };
            Drain(w);
            Check(Native(hwnd,true) && Find<Border>(w,"MacdowsTitleLights")==null && !old.IsEnabled,
                "custom template returned to host");
            w.ClearValue(Control.TemplateProperty);
            Drain(w);
            lamps = Lights(w,2);
            Check(Native(hwnd,false) && w.Content==content && lamps[0].IsEnabled, "stock template restored");
        }
        int beforeRelease = unloaded;
        var layoutParent = VisualTreeHelper.GetParent(VisualTreeHelper.GetParent(content));
        Release(hwnd);
        Drain(w);
        Check(Native(hwnd,true) && !lamps[0].IsEnabled && Find<Border>(w,"MacdowsTitleLights")==null &&
            w.Content==content && w.IsVisible && close==1 && business.IsEnabled, "title returned, business controls intact");
        Check(unloaded == beforeRelease && layoutParent == VisualTreeHelper.GetParent(VisualTreeHelper.GetParent(content)),
            "release did not reload body");
        if (extended)
        {
            Check(Entry.Attach(request)==0, "reacquire running stock frame");
            Drain(w);
            Lights(w,1);
            Release(hwnd);
            Drain(w);
            Check(unloaded == beforeRelease && loads==1 && Native(hwnd,true), "same content after second release");
        }
        w.Closing -= veto;
        w.Close();
    }

    static void ChangeSizing(Window w, ResizeMode mode, int expected)
    {
        var source=(HwndSource)PresentationSource.FromVisual(w);
        int nativeCaptions=0;
        HwndSourceHook hook = delegate(IntPtr h, int msg, IntPtr wp, IntPtr lp, ref bool handled) {
            if(msg==0x7d && wp==new IntPtr(-16) && (Marshal.ReadInt32(lp,4)&0xc00000)==0xc00000)
                ++nativeCaptions;
            return IntPtr.Zero;
        };
        source.AddHook(hook);
        var frame=new DispatcherFrame();
        bool ready=false;
        EventHandler first=null;
        first=(sender,e) => {
            CompositionTarget.Rendering-=first;
            var edge=Find<Border>(w,"MacdowsTitleLights");
            var strip=edge==null ? null : edge.Child as StackPanel;
            ready=strip!=null && strip.IsArrangeValid && strip.Children.OfType<Button>().Count(b =>
                b.IsVisible && b.IsEnabled && b.ActualWidth>0)==expected && Native(source.Handle,false);
            frame.Continue=false;
        };
        CompositionTarget.Rendering+=first;
        w.ResizeMode=mode;
        Dispatcher.PushFrame(frame);
        source.RemoveHook(hook);
        Drain(w);
        Console.WriteLine("mode={0} first={1} nativeCaptions={2}",mode,ready,nativeCaptions);
        Check(ready && nativeCaptions==0,"template change has no intermediate native frame");
    }

    static void LoadedGrip()
    {
        var text = new TextBox { Text = "current document" };
        var w = new Window { Title = "Running document", Content = text, Width = 650, Height = 360,
            ResizeMode = ResizeMode.CanResizeWithGrip };
        int loads=0, unloads=0;
        text.Loaded += delegate { ++loads; };
        text.Unloaded += delegate { ++unloads; };
        w.Show();
        Drain(w);
        var hwnd = new WindowInteropHelper(w).Handle;
        var grip = Find<ResizeGrip>(w,null);
        var grid = (Grid)VisualTreeHelper.GetParent(grip);
        var original = grid.Children[0];
        var parent = VisualTreeHelper.GetParent(text);
        text.Focus();
        text.Select(8,8);
        var focus = System.Windows.Input.FocusManager.GetFocusedElement(w);
        Check(text.IsLoaded && loads==1 && Native(hwnd,true) && grid.RowDefinitions.Count==0 &&
            focus==text, "loaded document with original grip and focus");
        var request=hwnd.ToInt64()+"|"+controller.ToInt64()+"|258";
        var menu = GetSystemMenu(hwnd,false);
        EnableMenuItem(menu,0xf120,3);
        Check(Entry.Probe(request)==0 && Entry.Attach(request)==0, "attach to already loaded grip window");
        Drain(w);
        var lamps=Lights(w,3);
        var row=(DockPanel)Find<Border>(w,"MacdowsTitleLights").Parent;
        Check(VisualTreeHelper.GetParent(row)==grid && Grid.GetRow(row)==0 &&
            Grid.GetRow(original)==1 && Grid.GetRow(grip)==1 && Native(hwnd,false) &&
            Hit(hwnd,grip)==17 && Hit(hwnd,lamps[0])==1, "same template grid separates title from document and grip");
        Check(loads==1 && unloads==0 && VisualTreeHelper.GetParent(text)==parent &&
            text.SelectedText=="document" && System.Windows.Input.FocusManager.GetFocusedElement(w)==focus,
            "live attachment retained editor, selection and focus");
        Click(lamps[2]); Drain(w);
        Check(w.WindowState==WindowState.Maximized && lamps.All(b=>b.IsEnabled), "restore available after earlier system menu");
        Click(lamps[2]); Drain(w);
        Check(w.WindowState==WindowState.Normal, "restore with pre-attachment menu state");
        EnableMenuItem(menu,0xf120,0);
        Click(lamps[2]); Drain(w);
        EnableMenuItem(menu,0xf120,3);
        SendMessageW(hwnd,0x117,menu,IntPtr.Zero);
        Drain(w);
        Check(!lamps[2].IsEnabled && lamps[0].IsEnabled && lamps[1].IsEnabled,
            "later explicit restore restriction affects green only");
        EnableMenuItem(menu,0xf120,0);
        SendMessageW(hwnd,0x125,menu,IntPtr.Zero);
        Drain(w);
        Check(lamps[2].IsEnabled, "restore available after permission change");
        Click(lamps[2]); Drain(w);
        Check(w.WindowState==WindowState.Normal, "reenabled command restores");
        grid.MaxWidth=360;
        Drain(w);
        Check(grid.RowDefinitions.Count==0 && Native(hwnd,true) && !lamps[0].IsEnabled && unloads==0,
            "limited grid never centers the title");
        grid.ClearValue(FrameworkElement.MaxWidthProperty);
        Drain(w);
        Check(Lights(w,3)[0]==lamps[0] && Native(hwnd,false), "full width grid reacquired after layout change");
        Release(hwnd); Drain(w);
        Check(grid.Children.Count==2 && grid.Children[0]==original && grid.Children[1]==grip &&
            grid.RowDefinitions.Count==0 && original.ReadLocalValue(Grid.RowProperty)==DependencyProperty.UnsetValue &&
            grip.ReadLocalValue(Grid.RowProperty)==DependencyProperty.UnsetValue &&
            loads==1 && unloads==0 && Native(hwnd,true) && Hit(hwnd,grip)==17 && text.SelectedText=="document" &&
            System.Windows.Input.FocusManager.GetFocusedElement(w)==focus, "detach restores original grid without unloading");
        w.Close();
    }

    static void GripFrame(bool tool, Window owner)
    {
        var editor = new TextBox { Text = "preserve selection" };
        var action = new Button { Content = "Original action" };
        var body = new StackPanel { Children = { editor, action } };
        var w = new Window { Content = body, Title = "Standard grip", Width = 680, Height = 410,
            ResizeMode = ResizeMode.CanResizeWithGrip };
        int expected=tool ? 1 : 3;
        if(tool)
        {
            w.WindowStyle=WindowStyle.ToolWindow;
            w.Owner=owner;
        }
        int loads = 0, unloads = 0, actions = 0, closes = 0;
        editor.Loaded += delegate { ++loads; };
        editor.Unloaded += delegate { ++unloads; };
        action.Click += delegate { ++actions; };
        CancelEventHandler veto = (sender,e) => { ++closes; e.Cancel = true; };
        w.Closing += veto;
        var hwnd = new WindowInteropHelper(w).EnsureHandle();
        string request = hwnd.ToInt64() + "|" + controller.ToInt64() + "|258";
        ResizeGrip grip = null;
        DependencyObject parent = null;
        int result = -1;
        SizeChangedEventHandler early = null;
        early = (sender,e) => {
            if (VisualTreeHelper.GetParent(body) == null) return;
            w.SizeChanged -= early;
            grip = Find<ResizeGrip>(w,null);
            parent = grip == null ? null : VisualTreeHelper.GetParent(grip);
            Console.WriteLine("template={0} grip={1} parent={2} probe={3}",
                DependencyPropertyHelper.GetValueSource(w,Control.TemplateProperty).BaseValueSource,
                grip, parent, Entry.Probe(request));
            Console.WriteLine("native style={0:X} ex={1:X}", GetWindowLongW(hwnd,-16),GetWindowLongW(hwnd,-20));
            Check(grip != null && !body.IsLoaded && Native(hwnd,true), "framework grip in original template");
            result = Entry.Attach(request);
        };
        w.SizeChanged += early;
        w.Show();
        Drain(w);
        Check(result == 0 && Native(hwnd,false) && loads == 1 && unloads == 0, "grip frame before sole load");
        var lamps = Lights(w,expected);
        int gripHit = Hit(hwnd,grip);
        Console.WriteLine("grip hit=" + gripHit);
        Check(grip == Find<ResizeGrip>(w,null) && VisualTreeHelper.GetParent(grip) == parent &&
            grip.IsVisible && grip.IsEnabled && grip.IsHitTestVisible && gripHit==17, "original lower right resize hit");
        editor.Focus();
        editor.Select(0,8);
        w.FlowDirection = FlowDirection.RightToLeft;
        SendMessageW(hwnd,0x031a,IntPtr.Zero,IntPtr.Zero);
        Drain(w);
        Check(Lights(w,expected)[0] == lamps[0] && editor.SelectedText=="preserve" && Native(hwnd,false),
            "theme and mirror retain editor and physical left edge");
        w.FlowDirection = FlowDirection.LeftToRight;
        Drain(w);
        if(!tool)
        {
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Maximized && Native(hwnd,false), "green maximizes grip frame");
            Click(lamps[2]); Drain(w);
            Check(w.WindowState==WindowState.Normal && Hit(hwnd,grip)==17 && Native(hwnd,false), "restore retains grip hit");
        }
        grip.VerticalAlignment=VerticalAlignment.Top;
        Drain(w);
        Check(Find<Border>(w,"MacdowsTitleLights")==null && !lamps[0].IsEnabled && Native(hwnd,true),
            "conflicting grip returns native title");
        grip.ClearValue(FrameworkElement.VerticalAlignmentProperty);
        Drain(w);
        lamps=Lights(w,expected);
        Check(Native(hwnd,false) && Find<ResizeGrip>(w,null)==grip && unloads==0, "original grip resumes without reloading body");
        Click(action); Click(lamps[0]); Drain(w);
        Check(actions==1 && closes==1 && w.IsVisible, "business action and closing veto independent");
        ChangeSizing(w,ResizeMode.CanResize,expected);
        Check(Lights(w,expected)[0].IsEnabled && Find<ResizeGrip>(w,null)==null && Native(hwnd,false), "plain sizing template handoff");
        ChangeSizing(w,ResizeMode.CanResizeWithGrip,expected);
        grip=Find<ResizeGrip>(w,null);
        lamps=Lights(w,expected);
        Check(grip!=null && Hit(hwnd,grip)==17 && Native(hwnd,false) && editor.SelectedText=="preserve",
            "replacement grip and selection survive template return");
        if (!tool)
        {
            w.WindowStyle=WindowStyle.ThreeDBorderWindow;
            Drain(w);
            Check(Lights(w,3)[0]==lamps[0] && Hit(hwnd,grip)==17 && Native(hwnd,false) &&
                (GetWindowLongW(hwnd,-20)&0x200)!=0, "3D client edge retains grip and lights");
        }
        int before=unloads;
        Release(hwnd); Drain(w);
        Check(Native(hwnd,true) && !lamps[0].IsEnabled && Find<ResizeGrip>(w,null)==grip &&
            Hit(hwnd,grip)==17 && unloads==before && w.Content==body, "detach returns title and retains resize input");
        w.Closing -= veto;
        w.Close();
    }

    [STAThread] static int Main(string[] args)
    {
        try
        {
            var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            var host = new Window();
            controller = new WindowInteropHelper(host).EnsureHandle();
            if (args.Contains("--grip"))
            {
                LoadedGrip();
                GripFrame(false,host);
                GripFrame(true,host);
            }
            else
            {
                Run(new Window { Title="SetupWindow", ResizeMode=ResizeMode.CanMinimize, Width=750, Height=550 },true,false);
                Run(new Window { Title="ErrorDialog", WindowStyle=WindowStyle.ToolWindow, ResizeMode=ResizeMode.CanMinimize,
                    Width=350, Height=180 },false,false);
                Run(new Window { Title="HelpDialog", WindowStyle=WindowStyle.ToolWindow, ResizeMode=ResizeMode.CanMinimize,
                    SizeToContent=SizeToContent.WidthAndHeight, Width=700, Height=500 },false,false);
            }
            host.Close();
            Console.WriteLine("checks=" + count);
            return 0;
        }
        catch(Exception e) { Console.WriteLine("FAIL " + e); return 1; }
    }
}
