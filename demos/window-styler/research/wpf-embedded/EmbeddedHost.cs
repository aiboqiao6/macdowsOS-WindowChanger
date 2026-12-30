using System;
using System.Linq;
using System.Reflection;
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
using System.Windows.Threading;

using Shell = Microsoft.VisualStudio.PlatformUI.Shell;
using Frames = Microsoft.VisualStudio.PlatformUI.Shell.Controls;

public sealed class SampleView : Shell.View { protected override bool IsExcludedFromSerialization() => true; }
internal static class EmbeddedHost
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern bool EnableWindow(IntPtr window, bool enabled);
    [StructLayout(LayoutKind.Sequential)]
    struct Bounds { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out Bounds rect);
    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static void SendKey(Button button, RoutedEvent kind)
    {
        button.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(button),
            Environment.TickCount, Key.Space) { RoutedEvent = kind });
    }
    static void Pump() => Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    static void Check(bool ok, string message)
    {
        Console.WriteLine((ok ? "PASS " : "FAIL ") + message);
        if (!ok) throw new InvalidOperationException(message);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Context { public uint Size, Abi; public IntPtr Window, Owner, Id; }
    delegate uint EntryPoint(ref Context context);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern bool SetProp(IntPtr hwnd,string key,IntPtr value);
    static IntPtr bridge;
    static bool Attach(IntPtr window, IntPtr owner)
    {
        var c = new Context { Size=(uint)Marshal.SizeOf<Context>(), Abi=0x10000, Window=window, Owner=owner, Id=new IntPtr(258) };
        foreach (string name in new[] { "MacdowsTitleLayoutProbeV1", "MacdowsTitleLayoutAttachV1" })
        {
            uint result=Marshal.GetDelegateForFunctionPointer<EntryPoint>(NativeLibrary.GetExport(bridge,name))(ref c);
            Console.WriteLine(name+"="+result);
            if (result!=0) return false;
        }
        return true;
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            bool first = args[0] == "--first";
            var token = first ? IntPtr.Zero : new WindowInteropHelper(new Window()).EnsureHandle();
            var shell = Assembly.Load("Microsoft.Performance.Shell");
            Type Role(string name) => shell.GetType("Microsoft.VisualStudio.PlatformUI.Shell." + name, true);
            var type = Role("Controls.FloatingWindow");
            var w = (Window)Activator.CreateInstance(type, true);
            var uri = new Uri("/" + shell.GetName().Name + ";component/ViewManager/Themes/Generic.xaml", UriKind.Relative);
            var resources = new ResourceDictionary { Source = uri };
            app.Resources.MergedDictionaries.Add(resources);
            w.Style = (Style)resources[type];
            w.Width = 520;
            w.Height = 260;
            w.Title = "Embedded view";
            object NewView() => Role("DockGroup").GetMethod("Create", BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public, null, Type.EmptyTypes, null).Invoke(null, null);
            object view = NewView();
            void Model(bool multiple) => w.DataContext = new { Child = view, HasMultipleOnScreenViews = multiple };
            Model(true);
            var editor = new TextBox { Text = "Keep editing" };
            var actionButton = new Button { Content = "View options" };
            int actions = 0;
            actionButton.Click += (_, _) => ++actions;
            var body = new DockPanel();
            body.Children.Add(actionButton);
            body.Children.Add(editor);
            w.Content = body;
            int hides = 0, toggles = 0;
            RoutedCommand Command(string name) => (RoutedCommand)Role("Controls.ViewCommands")
                .GetField(name, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static).GetValue(null);
            var hide = Command("HideViewCommand");
            var toggle = Command("MaximizeRestoreFloatingWindowCommand");
            object commandView = null;
            foreach (var action in new[] { hide, toggle })
                w.CommandBindings.Add(new CommandBinding(action, (_, e) => {
                    if (e.Parameter != (commandView ?? view)) throw new InvalidOperationException("stale parameter");
                    if (action == hide) ++hides;
                    else
                    {
                        ++toggles;
                        w.WindowState = w.WindowState == WindowState.Normal ? WindowState.Maximized : WindowState.Normal;
                    }
                    e.Handled = true;
                }, (_, e) => { e.CanExecute = e.Parameter == (commandView ?? view); e.Handled = true; }));
            ContentControl Header() => (ContentControl)w.Template.FindName("TitleBar", w);
            StackPanel Row() => (StackPanel)((Border)Header().Content).Child;
            Border Strip() => Row().Children.OfType<Border>().SingleOrDefault(b => b.Name == "MacdowsTitleLights");
            Button Light(int i) => (Button)((StackPanel)Strip().Child).Children[i == 0 ? 0 : 1];
            bool Centers(Border strip)
            {
                var buttons = ((StackPanel)strip.Child).Children.OfType<Button>().Where(b => b.IsVisible).ToArray();
                var centers = buttons.Select(b => b.TranslatePoint(new Point(b.ActualWidth / 2, 0), strip).X).ToArray();
                Console.WriteLine("centers DIP=" + string.Join(",", centers));
                return centers.Length == 2 && Math.Abs(centers[0] - 18) < 0.6 && Math.Abs(centers[1] - 38) < 0.6;
            }
            bool Ready()
            {
                var strip = Strip();
                if (strip == null || !strip.IsVisible || strip.ActualWidth <= 0) return false;
                var bounds = strip.TransformToAncestor(Header()).TransformBounds(new Rect(strip.RenderSize));
                double left = Header().FlowDirection == FlowDirection.RightToLeft ? Header().ActualWidth - bounds.Right : bounds.Left;
                Console.WriteLine($"slot={Header().ActualWidth}x{Header().ActualHeight} left={left} lights={bounds.Width}x{bounds.Height}");
                return Centers(strip) && Math.Abs(left) < 1 && Light(0).IsVisible && Light(0).IsEnabled &&
                    ((StackPanel)strip.Child).Children.Count == 2 && Light(2).IsVisible && Light(2).IsEnabled &&
                    Row().Children.OfType<ButtonBase>().Count(b => !b.IsEnabled && !b.IsHitTestVisible &&
                        b.Visibility == Visibility.Collapsed) == 2;
            }
            if (args.Length > 1 && args[1] == "single")
            {
                Shell.View Document(string title)
                {
                    var item = Shell.ViewElementFactory.Current.CreateView(typeof(SampleView));
                    item.Title = title;
                    return item;
                }
                var model = Document("Selected title");
                var frameHost = new Frames.ViewFrame { View = model, ContainingElement = model };
                w.Content = null;
                frameHost.Content = body;
                w.Content = frameHost;
                view = model;
                Model(false);
                Control current = frameHost;
                DockPanel Band()
                {
                    var tabs = current as Frames.TabGroupControl;
                    var head = tabs == null ?
                        (Control)((Border)((DockPanel)((Border)((Border)current.Template.FindName("ViewFrameBorder", current))
                            .Child).Child).Children[0]).Child :
                        (Control)tabs.Template.FindName("PART_Header", tabs);
                    var drag = (ContentControl)head.Template.FindName("DragHeader", head);
                    return (DockPanel)((Border)drag.Content).Child;
                }
                StackPanel Tools() => Band().Children.OfType<StackPanel>().Single();
                Border Inner() => Band().Children.OfType<Border>().SingleOrDefault(c => c.Name == "MacdowsTitleLights");
                Button Lamp(int i) => (Button)((StackPanel)Inner().Child).Children[i];
                double Left(FrameworkElement child)
                {
                    var panel = Band();
                    var bounds = child.TransformToAncestor(panel).TransformBounds(new Rect(child.RenderSize));
                    return panel.FlowDirection == FlowDirection.RightToLeft ? panel.ActualWidth - bounds.Right : bounds.Left;
                }
                bool InnerReady()
                {
                    var strip = Inner();
                    var tools = Tools();
                    if (strip == null || !strip.IsVisible || strip.ActualWidth <= 0) return false;
                    Console.WriteLine($"host={current.GetType().Name} left={Left(strip)} width={strip.ActualWidth} menu={Left(tools)} height={Band().ActualHeight}");
                    return Centers(strip) && Strip() == null && Header().Visibility == Visibility.Collapsed && Band().Children[0] == strip &&
                        Math.Abs(Left(strip)) < 1 && Left(tools) >= strip.ActualWidth - 1 &&
                        Lamp(0).IsEnabled && Lamp(1).IsEnabled && !Frames.ViewPresenter.GetCanActivateFromLeftClick(Lamp(0)) &&
                        Lamp(0).CommandParameter == (commandView ?? view) && Lamp(1).CommandParameter == (commandView ?? view) &&
                        tools.Children[0].IsVisible && tools.Children[0].IsEnabled && !tools.Children[1].IsVisible &&
                        tools.Children.Cast<UIElement>().Skip(2).All(x => !x.IsEnabled && !x.IsHitTestVisible && x.Visibility == Visibility.Collapsed);
                }
                if (first)
                {
                    EventHandler render = null;
                    render = (_, _) => {
                        if (!w.IsVisible) return;
                        CompositionTarget.Rendering -= render;
                        SetProp(new WindowInteropHelper(w).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(InnerReady() ? 2 : 3));
                    };
                    CompositionTarget.Rendering += render;
                    w.Closed += (_, _) => app.Shutdown();
                    return app.Run(w);
                }
                w.Show();
                Pump();
                var handle = new WindowInteropHelper(w).Handle;
                var tools = Tools();
                var menu = tools.Children[0];
                var band = Band();
                var baselineHeight = band.ActualHeight;
                bool policy = args.Length > 2 && args[2] == "policy";
                var permission = new CheckBox { IsChecked = true };
                if (policy)
                    BindingOperations.SetBinding(tools.Children[2], UIElement.IsEnabledProperty,
                        new Binding("IsChecked") { Source = permission, Mode = BindingMode.OneWay });
                bool prepared = true;
                int transitions = 0;
                foreach (UIElement key in tools.Children.Cast<UIElement>().Skip(2))
                    key.IsVisibleChanged += (_, e) => {
                        if ((bool)e.NewValue || !band.IsVisible) return;
                        ++transitions;
                        var inserted = band.Children[0] as Border;
                        prepared &= inserted != null && inserted.Child is StackPanel stack && stack.Children.Count == 2;
                    };
                bridge = NativeLibrary.Load(args[0]);
                Check(Attach(handle, token), "single-view bridge");
                Pump();
                Check(InnerReady() && baselineHeight == Band().ActualHeight && transitions == 2 && prepared,
                    "frame header mounted before old keys retire");
                int Hit(FrameworkElement f)
                {
                    var pt = f.PointToScreen(new Point(f.ActualWidth / 2, f.ActualHeight / 2));
                    return (int)SendMessage(handle, 0x84, IntPtr.Zero, new IntPtr(((int)pt.Y << 16) | ((int)pt.X & 0xffff)));
                }
                Check(Hit(Lamp(0)) == 1 && Hit(Lamp(1)) == 1 && Hit((FrameworkElement)menu) == 1 && Hit(Band()) == 2,
                    "lights, position menu and drag area");
                bool edge = args.Length > 2 && args[2] == "edge";
                double LeadingInset(FrameworkElement light)
                {
                    if (!GetWindowRect(handle, out var rect)) throw new InvalidOperationException("window bounds");
                    var a = light.PointToScreen(new Point(0, 0));
                    var b = light.PointToScreen(new Point(light.ActualWidth, 0));
                    return Math.Min(a.X, b.X) - rect.Left;
                }
                var baselineInset = LeadingInset(Inner());
                if (edge)
                {
                    double inset = baselineInset;
                    var strip = Inner();
                    var bandAlignment = band.HorizontalAlignment;
                    var limits = new Border { MaxWidth = double.PositiveInfinity };
                    var size = new Binding("MaxWidth") { Source = limits };
                    band.SetBinding(FrameworkElement.MaxWidthProperty, size);
                    var oldLamp = Lamp(0);
                    ((IInvokeProvider)new ButtonAutomationPeer(oldLamp).GetPattern(PatternInterface.Invoke)).Invoke();
                    limits.MaxWidth = 280;
                    Pump();
                    Console.WriteLine($"limited band before={inset} after={LeadingInset(Inner())} width={band.ActualWidth} hides={hides}");
                    Check(hides == 0 && InnerReady() && Inner() == strip && Math.Abs(LeadingInset(strip) - inset) < 1 &&
                          band.ActualWidth <= 280 && Hit((FrameworkElement)menu) == 1 && tools.Children[0] == menu,
                          "bounded view keeps window edge, menu and original size binding");
                    Check(Hit(Lamp(0)) == 1 && Hit(Lamp(1)) == 1 && Hit(band) == 2,
                          "limited header preserves client actions and caption drag");
                    limits.MaxWidth = double.PositiveInfinity;
                    Pump();
                    Check(band.HorizontalAlignment == bandAlignment && band.ActualWidth > 280 && InnerReady() &&
                          BindingOperations.GetBinding(band, FrameworkElement.MaxWidthProperty) == size && transitions == 2,
                          "restoring auto width releases alignment without exposing original commands");
                    var border = (Border)band.Parent;
                    var align = border.HorizontalAlignment;
                    border.Width = 300;
                    Pump();
                    Console.WriteLine($"limited border before={inset} after={LeadingInset(Inner())}");
                    Check(InnerReady() && Math.Abs(LeadingInset(strip) - inset) < 1 &&
                          border.Width == 300 && Hit((FrameworkElement)menu) == 1,
                          "bounded title border keeps both actions and the position menu");
                    border.ClearValue(FrameworkElement.WidthProperty);
                    Pump();
                    Check(InnerReady() && border.HorizontalAlignment == align && transitions == 2,
                          "title border returns to host alignment");
                    var parent = frameHost;
                    var oldBounds = parent.MaxWidth;
                    parent.MaxWidth = 360;
                    Pump();
                    Console.WriteLine($"constrained content mounted={Inner() != null} left={(Inner() == null ? -1 : LeadingInset(Inner()))}");
                    Check(Inner() == null && Tools().Children[3].IsVisible && Tools().Children[3].IsEnabled &&
                          parent.MaxWidth == 360 && Tools().Children[0] == menu, "do not realign an entire view to move the title");
                    parent.MaxWidth = oldBounds;
                    Pump();
                    Check(InnerReady() && Math.Abs(LeadingInset(Inner()) - inset) < 1, "resume when the view spans its window");
                }
                if (args.Length > 2 && args[2] == "transient")
                {
                    // A native modal owner may be disabled and enabled again
                    // before a queued automation operation gets its turn.
                    var queued = Lamp(0);
                    ((IInvokeProvider)new ButtonAutomationPeer(queued).GetPattern(PatternInterface.Invoke)).Invoke();
                    EnableWindow(handle, false);
                    EnableWindow(handle, true);
                    Pump();
                    bool modalSafe = hides == 0;
                    Console.WriteLine($"after native modal: hides={hides}");
                    EnableWindow(handle, false);
                    Pump();
                    Check(!Lamp(0).IsEnabled && !Lamp(1).IsEnabled && Lamp(0).IsVisible &&
                          Tools().Children[3].Visibility == Visibility.Collapsed, "disabled owner retains inert lights");
                    EnableWindow(handle, true);
                    Pump();
                    ((IInvokeProvider)new ButtonAutomationPeer(Lamp(0)).GetPattern(PatternInterface.Invoke)).Invoke();
                    tools.IsEnabled = false;
                    tools.IsEnabled = true;
                    Pump();
                    Console.WriteLine($"after policy change: hides={hides}");
                    modalSafe &= hides == 0;
                    var heldZoom = Lamp(1);
                    SendKey(heldZoom, Keyboard.KeyDownEvent);
                    Check(heldZoom.IsPressed, "green pressed before window state change");
                    w.WindowState = WindowState.Maximized;
                    Pump();
                    if (PresentationSource.FromVisual(heldZoom) != null)
                        SendKey(heldZoom, Keyboard.KeyUpEvent);
                    Pump();
                    bool zoomSafe = toggles == 0 && w.WindowState == WindowState.Maximized;
                    Console.WriteLine($"after green release: toggles={toggles} state={w.WindowState}");
                    w.WindowState = WindowState.Normal;
                    Pump();
                    Check(modalSafe && zoomSafe && InnerReady() && Tools().Children[0] == menu,
                          "retire pending input and retain menu through state and modal changes");
                }
                if (policy)
                {
                    // No effective change event when a local false replaces the
                    // suppressed value. A modal view can also restore just one
                    // bound command before a queued invocation is dispatched.
                    var red = Lamp(0);
                    var sibling = Lamp(1);
                    ((IInvokeProvider)new ButtonAutomationPeer(red).GetPattern(PatternInterface.Invoke)).Invoke();
                    tools.Children[3].IsEnabled = false;
                    Pump();
                    bool localSafe = hides == 0 && !Lamp(0).IsEnabled && Lamp(1).IsEnabled && sibling == Lamp(1);
                    Console.WriteLine($"local hide: calls={hides} enabled={Lamp(0).IsEnabled}");
                    tools.Children[3].IsEnabled = true;
                    Pump();
                    var green = Lamp(1);
                    sibling = Lamp(0);
                    ((IInvokeProvider)new ButtonAutomationPeer(green).GetPattern(PatternInterface.Invoke)).Invoke();
                    permission.IsChecked = false;
                    permission.IsChecked = true;
                    Pump();
                    Console.WriteLine($"bound maximize: calls={toggles} enabled={Lamp(1).IsEnabled}");
                    Check(localSafe && toggles == 0 && sibling == Lamp(0) && InnerReady() && Tools().Children[0] == menu,
                          "individual local and bound commands cancel pending input without replacing siblings");
                }
                var retained = Inner();
                var oldRed = Lamp(0);
                tools.IsEnabled = false;
                Pump();
                Check(!Lamp(0).IsEnabled && !Lamp(1).IsEnabled && Inner() == retained &&
                      oldRed.Command == null && !oldRed.IsEnabled, "disabled group retains strip and retires previous command");
                tools.IsEnabled = true;
                Pump();
                Check(Inner() == retained && Lamp(0).IsEnabled && Lamp(1).IsEnabled, "view group enabled");
                Invoke(Lamp(0));
                Invoke(actionButton);
                Invoke(Lamp(1));
                Check(hides == 1 && actions == 1 && toggles == 1 && w.WindowState == WindowState.Maximized && InnerReady(), "view action, content and maximize");
                Invoke(Lamp(1));
                w.FlowDirection = FlowDirection.RightToLeft;
                Pump();
                Check(toggles == 2 && w.WindowState == WindowState.Normal && InnerReady() && Tools().Children[0] == menu, "restore, mirror and original menu");
                var held = Lamp(0);
                SendKey(held, Keyboard.KeyDownEvent);
                Check(held.IsPressed, "hold view action");
                Model(true);
                Pump();
                Check(Inner() == null && Ready() && !held.IsEnabled && held.Command == null && tools.Children[3].IsVisible &&
                    tools.Children[3].IsHitTestVisible && !tools.Children[2].IsVisible, "handoff to outer title preserves per-view close");
                Model(false);
                Pump();
                Check(InnerReady() && hides == 1, "handoff back without dispatch");
                var tabs = new Frames.TabGroupControl();
                var tabGroup = Shell.ViewElementFactory.Current.CreateTabGroup();
                var other = Document("Another title");
                model.IsVisible = true;
                other.IsVisible = true;
                tabGroup.Children.Add(model);
                tabGroup.Children.Add(other);
                tabGroup.SelectedElement = model;
                tabs.DataContext = tabGroup;
                tabs.ItemsSource = tabGroup.VisibleChildren;
                current = tabs;
                commandView = model;
                view = tabGroup;
                bool wrapped = args.Length > 2 && args[2] == "wrapped";
                if (wrapped)
                {
                    // The installed tab host forwards its root through two
                    // data templates. Each presenter owns exactly one child.
                    var inner = new FrameworkElementFactory(typeof(ContentControl));
                    inner.SetBinding(ContentControl.ContentProperty, new Binding("Tabs"));
                    inner.SetValue(Control.HorizontalContentAlignmentProperty, HorizontalAlignment.Stretch);
                    var outer = new FrameworkElementFactory(typeof(ContentControl));
                    outer.SetBinding(ContentControl.ContentProperty, new Binding());
                    outer.SetValue(Control.HorizontalContentAlignmentProperty, HorizontalAlignment.Stretch);
                    outer.SetValue(ContentControl.ContentTemplateProperty, new DataTemplate { VisualTree = inner });
                    w.ContentTemplate = new DataTemplate { VisualTree = outer };
                    w.Content = new { Tabs = tabs };
                }
                else w.Content = tabs;
                Model(false);
                Pump();
                // GroupControl clears SelectedItem from its Loaded handler.
                // The workspace normally synchronizes its selection with the
                // group model. Bind the same property used by PART_Header.
                tabs.SetBinding(Selector.SelectedItemProperty, new Binding("SelectedElement") {
                    Source = tabGroup, Mode = BindingMode.TwoWay
                });
                Pump();
                Check(InnerReady() && band.Children.Count == 3 && tabs.Items.Count == 2, "tab header takes over and frame restored");
                if (wrapped)
                {
                    var panel = (ContentControl)VisualTreeHelper.GetParent(VisualTreeHelper.GetParent(tabs));
                    var nestedRed = Lamp(0);
                    var menuBefore = Tools().Children[0];
                    panel.MaxWidth = 310;
                    Pump();
                    Check(Inner() == null && Tools().Children[3].IsVisible && Tools().Children[3].IsEnabled &&
                          nestedRed.Command == null && Tools().Children[0] == menuBefore,
                          "limited nested tab presenter hands back its buttons");
                    panel.ClearValue(FrameworkElement.MaxWidthProperty);
                    Pump();
                    Check(InnerReady() && Tools().Children[0] == menuBefore,
                          "full-width nested tab presenter reclaims header without replacing menu");
                }
                var tabBand = Band();
                var tabAlignment = tabBand.HorizontalAlignment;
                var tabHeader = (Control)tabs.Template.FindName("PART_Header", tabs);
                var styleSource = new Border();
                var headerAlignment = new Binding("HorizontalAlignment") { Source = styleSource, Mode = BindingMode.TwoWay };
                if (edge)
                {
                    var left = LeadingInset(Inner());
                    tabHeader.SetBinding(FrameworkElement.HorizontalAlignmentProperty, headerAlignment);
                    tabHeader.MaxWidth = 320;
                    tabBand.Width = 265;
                    Pump();
                    Check(styleSource.HorizontalAlignment == HorizontalAlignment.Stretch,
                          "title alignment has not written back into the host style");
                    styleSource.HorizontalAlignment = HorizontalAlignment.Center;
                    Pump();
                    Console.WriteLine($"mirrored band before={left} after={LeadingInset(Inner())}");
                    Check(InnerReady() && Math.Abs(left - baselineInset) < 2 && Math.Abs(LeadingInset(Inner()) - left) < 1 &&
                          tabBand.Width == 265 && Hit((FrameworkElement)Tools().Children[0]) == 1,
                          "mirrored fixed-width header begins at same window edge");
                }
                var tabRed = Lamp(0);
                SendKey(tabRed, Keyboard.KeyDownEvent);
                commandView = other;
                tabs.SelectedIndex = 1;
                Pump();
                Check(InnerReady() && tabGroup.SelectedElement == other && !tabRed.IsEnabled && tabRed.Command == null, "selected view changed, old press retired");
                int routed = 0;
                CommandManager.AddPreviewExecutedHandler(w, (_, e) => {
                    if (e.Command == hide && e.Parameter == other) ++routed;
                });
                Console.WriteLine($"before hide selected={tabs.SelectedIndex} visible={other.IsVisible} previous={model.IsVisible} hides={hides}");
                Invoke(Lamp(0));
                Console.WriteLine($"after hide selected={tabs.SelectedIndex} visible={other.IsVisible} previous={model.IsVisible} hides={hides} routed={routed}");
                Check(routed == 1 && !other.IsVisible && model.IsVisible && tabs.Items.Count == 1 &&
                    tabs.Items[0] == model, "framework hid the selected view only");
                commandView = model;
                CommandManager.InvalidateRequerySuggested();
                Pump();
                Console.WriteLine($"model={tabGroup.SelectedElement} item={tabs.SelectedItem} red={Lamp(0).CommandParameter} green={Lamp(1).CommandParameter} redEnabled={Lamp(0).IsEnabled} greenEnabled={Lamp(1).IsEnabled} menu={Tools().Children[0].IsEnabled} original={((ButtonBase)Tools().Children[3]).CommandParameter}");
                Check(InnerReady() && tabGroup.SelectedElement == model && tabs.SelectedIndex == 0, "remaining tab owns title");
                var originalTools = Tools();
                Check((int)SendMessage(handle, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), token, IntPtr.Zero) == 0x4D414357, "detach single view");
                Pump();
                if (edge) Check(tabBand.HorizontalAlignment == tabAlignment && tabBand.Width == 265 &&
                                tabHeader.HorizontalAlignment == HorizontalAlignment.Center && tabHeader.MaxWidth == 320 &&
                                BindingOperations.GetBinding(tabHeader, FrameworkElement.HorizontalAlignmentProperty) == headerAlignment,
                                "leave host sizing and alignment at detach");
                Check(Inner() == null && originalTools.Children[2].IsVisible && originalTools.Children[3].IsVisible &&
                    originalTools.Children[2].IsEnabled && originalTools.Children[3].IsEnabled && originalTools.Children[0].IsVisible &&
                    !originalTools.Children[1].IsVisible && tabs.SelectedIndex == 0, "commands and tabs restored");
                w.Close();
                return 0;
            }
            if (first)
            {
                EventHandler render = null;
                render = (_, _) => {
                    if (!w.IsVisible) return;
                    CompositionTarget.Rendering -= render;
                    SetProp(new WindowInteropHelper(w).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Ready() ? 2 : 3));
                };
                CompositionTarget.Rendering += render;
                w.Closed += (_, _) => app.Shutdown();
                return app.Run(w);
            }
            w.Show();
            Pump();
            var hwnd = new WindowInteropHelper(w).Handle;
            var frame = GetWindowLongW(hwnd, -16) & 0xC00000;
            bool sized = args.Length > 1 && args[1] == "edge";
            var titleAlignment = Header().HorizontalAlignment;
            if (sized)
            {
                Header().Width = 320;
                Pump();
            }
            var height = Header().ActualHeight;
            var original = Row().Children.OfType<ButtonBase>().ToArray();
            Console.WriteLine($"runtime={Environment.Version} style={w.WindowStyle} frame={frame:X} title={Header().Visibility}");
            bridge = NativeLibrary.Load(args[0]);
            Check(Attach(hwnd, token), "bridge probe and attach");
            Pump();
            Check(Ready() && Header().ActualHeight == height, "two original commands at physical left, unchanged row height");
            if (sized)
            {
                double LeftInset()
                {
                    var red = Light(0);
                    var a = red.PointToScreen(new Point(0, 0));
                    var b = red.PointToScreen(new Point(red.ActualWidth, 0));
                    if (!GetWindowRect(hwnd, out var rect)) throw new InvalidOperationException("outer bounds");
                    return Math.Min(a.X, b.X) - rect.Left;
                }
                var inset = LeftInset();
                var title = Header();
                var before = Strip();
                Check(Math.Abs(inset) < 1 && title.Width == 320, "existing fixed outer header begins at window edge");
                w.FlowDirection = FlowDirection.RightToLeft;
                Pump();
                Console.WriteLine($"outer physical inset before={inset} mirrored={LeftInset()}");
                Check(Ready() && Math.Abs(LeftInset() - inset) < 1, "sized outer header mirrors at physical edge");
                title.ClearValue(FrameworkElement.WidthProperty);
                w.FlowDirection = FlowDirection.LeftToRight;
                Pump();
                Check(Ready() && title.HorizontalAlignment == titleAlignment && before == Strip(), "release original outer alignment");
            }
            foreach (var lamp in new[] { Light(0), Light(2) })
            {
                var point = new Point(lamp.ActualWidth / 2, lamp.ActualHeight / 2);
                var screen = lamp.PointToScreen(point);
                var hit = (int)SendMessage(hwnd, 0x84, IntPtr.Zero, new IntPtr(((int)screen.Y << 16) | ((int)screen.X & 0xffff)));
                var visual = w.InputHitTest(lamp.TranslatePoint(point, w)) as DependencyObject;
                Console.WriteLine($"hit={hit} input={visual}");
                Check(hit == 1 && (visual == lamp || lamp.IsAncestorOf(visual)), "client mouse target");
            }
            var drag = Header().PointToScreen(new Point(Header().ActualWidth / 2, Header().ActualHeight / 2));
            Check((int)SendMessage(hwnd, 0x84, IntPtr.Zero, new IntPtr(((int)drag.Y << 16) | ((int)drag.X & 0xffff))) == 2,
                "empty header remains draggable");
            Invoke(Light(0));
            Invoke(actionButton);
            Check(hides == 1 && actions == 1 && w.IsVisible && editor.Text == "Keep editing", "hide view and independent content");
            Invoke(Light(2));
            Check(toggles == 1 && w.WindowState == WindowState.Maximized && Ready(), "maximize");
            Invoke(Light(2));
            Check(toggles == 2 && w.WindowState == WindowState.Normal && Ready(), "restore");
            w.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(Ready(), "mirrored physical left");
            var old = Light(0);
            SendKey(old, Keyboard.KeyDownEvent);
            Check(old.IsPressed, "press captured");
            view = NewView();
            Model(true);
            Pump();
            Check(!old.IsEnabled && old.Command == null && !old.IsMouseCaptured && Ready(), "press cancelled on view replacement");
            SendKey(Light(0), Keyboard.KeyUpEvent);
            Invoke(Light(0));
            Check(hides == 2, "only new command dispatched");
            Model(false);
            Pump();
            Check(Strip() == null && Header().Visibility == Visibility.Collapsed &&
                original.All(b => b.Visibility == Visibility.Visible && b.IsHitTestVisible), "single-view header retired");
            Model(true);
            Pump();
            Check(Ready(), "multiple views restored");
            var oldRow = Row();
            var template = w.Template;
            w.Template = null;
            w.ApplyTemplate();
            w.Template = template;
            w.ApplyTemplate();
            Pump();
            Check(Row() != oldRow && !oldRow.Children.OfType<Border>().Any() && Ready(), "template replacement");
            var hideKey = Row().Children.OfType<ButtonBase>().Single(b => b.Command == hide);
            hideKey.SetCurrentValue(ButtonBase.CommandProperty, ApplicationCommands.Copy);
            Pump();
            Check(Strip() == null && hideKey.Visibility == Visibility.Visible && hideKey.IsHitTestVisible, "foreign command untouched");
            hideKey.SetCurrentValue(ButtonBase.CommandProperty, hide);
            Pump();
            Check(Ready(), "shell route restored");
            Check((int)SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), token, IntPtr.Zero)
                == 0x4D414357, "detach");
            Pump();
            Check(Strip() == null && Row().HorizontalAlignment == HorizontalAlignment.Right &&
                Row().Children.OfType<ButtonBase>().All(b => b.IsVisible && b.IsHitTestVisible && b.IsEnabled) &&
                (GetWindowLongW(hwnd, -16) & 0xC00000) == frame, "original buttons, alignment and frame restored");
            Model(false);
            Pump();
            Check(Attach(hwnd, token) && Strip() == null, "start in single-view mode without a title");
            Model(true);
            Pump();
            Check(Ready(), "late title");
            w.Close();
            return 0;
        }
        catch (Exception ex) { Console.WriteLine(ex); return 1; }
    }
}
