using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Interop;
using System.Windows.Threading;
using System.Runtime.InteropServices;
using Macdows.WpfInline;

class TitleGridTest
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);

    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible accessible);

    [StructLayout(LayoutKind.Sequential)]
    struct TitleInfo
    {
        public int size, left, top, right, bottom;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] states;
    }
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr hwnd, ref TitleInfo info);
    internal static void CheckTitleAccess(IntPtr hwnd, bool attached)
    {
        Accessibility.IAccessible title;
        Guid iid = typeof(Accessibility.IAccessible).GUID;
        int hr = AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out title);
        Check(hr == 0 && title != null, "native title provider returned");
        var info = new TitleInfo { size = Marshal.SizeOf(typeof(TitleInfo)), states = new int[6] };
        Check(GetTitleBarInfo(hwnd, ref info), "system proxy title query");
        Console.WriteLine("proxy title attached={0} state={1:X}", attached, info.states[0]);
        Check(((info.states[0] & 0x8000) != 0) == attached, "proxy title follows ownership");
        int state = Convert.ToInt32(title.get_accState(0));
        Console.WriteLine("native title attached={0} children={1} state={2:X}", attached, title.accChildCount, state);
        Check(attached ? title.accChildCount == 0 && (state & 0x8001) == 0x8001 &&
            title.get_accDefaultAction(3) == null : title.accChildCount == 5,
            "system caption accessibility follows ownership");
    }

    static void Check(bool valid, string message)
    {
        if (!valid)
            throw new InvalidOperationException(message);
    }

    // The application's binding stays on this element; Grid.Column reads
    // a one-way projection until detach, then regains the original expression.
    static bool HasColumnSource(DependencyObject element, BindingBase original)
    {
        var values = element.GetLocalValueEnumerator();
        while (values.MoveNext())
        {
            var property = values.Current.Property;
            if (property.Name == "SourceColumn" && BindingOperations.GetBindingBase(element, property) == original)
                return BindingOperations.GetBinding(element, Grid.ColumnProperty).Mode == BindingMode.OneWay;
        }
        return false;
    }

    sealed class ColumnModel : System.ComponentModel.INotifyPropertyChanged
    {
        public event System.ComponentModel.PropertyChangedEventHandler PropertyChanged;
        int column;
        public int Writes;
        public int Column
        {
            get { return column; }
            set
            {
                ++Writes;
                column = value;
                if (PropertyChanged != null)
                    PropertyChanged(this, new System.ComponentModel.PropertyChangedEventArgs("Column"));
            }
        }
    }

    sealed class SumColumns : IMultiValueConverter
    {
        public object Convert(object[] values, Type type, object parameter, System.Globalization.CultureInfo culture)
        {
            return values.OfType<int>().Sum();
        }
        public object[] ConvertBack(object value, Type[] types, object parameter, System.Globalization.CultureInfo culture)
        {
            throw new InvalidOperationException("Layout must never update binding sources");
        }
    }

    [STAThread]
    static int Main(string[] args)
    {
        if (args.Contains("--icon-title")) return ClickTitleTests.RunIcons();
        if (args.Contains("--click-show")) return ClickTitleTests.Show(!args.Contains("--single"));
        if (args.Contains("--group-title")) return GroupTitleTests.Run();
        if (args.Contains("--dock-title")) return ClickTitleTests.RunDocked();
        if (args.Contains("--click-title")) return ClickTitleTests.Run();
        if (args.Contains("--image-slot")) return ImageTitleTests.Run(false, true, true);
        if (args.Contains("--image-title") || args.Contains("--image-show"))
            return ImageTitleTests.Run(args.Contains("--image-show"), args.Contains("--text"));
        if (args.Contains("--ribbon") || args.Contains("--ribbon-show"))
            return RibbonCheck.Run(args.Contains("--ribbon-show"), args.Contains("--basic") ? "aero2.normalcolor" :
                args.Contains("--generic") ? "generic" : null, args.Contains("--menu"), args.Contains("--interrupt"),
                args.Contains("--hidden-probe"), args.Contains("--in-source"), args.Contains("--late-content"),
                args.Contains("--after-handle"), args.Contains("--after-idle"), args.Contains("--before-content"), args.Contains("--before-ribbon"), args.Contains("--dock-top"));
        if (args.Contains("--system-menu-title") || args.Contains("--system-menu-show") || args.Contains("--system-menu-stock"))
            return ViewTitleTests.SystemMenu(args.Contains("--system-menu-show"), args.Contains("--system-menu-stock"));
        if (args.Contains("--view") || args.Contains("--view-show"))
            return ViewTitleTests.Run(args.Contains("--view-show"));
        var owner = new Window();
        var hwndOwner = new WindowInteropHelper(owner).EnsureHandle();
        var window = new Window { WindowStyle = WindowStyle.None, Owner = owner, Width = 800, Height = 480 };
        var root = new Grid();
        var title = new Grid { Name = "PART_TitleBar" };
        var menu = new Button { Content = "Menu" };
        var editor = new TextBox { Text = "Original" };
        var group = new StackPanel { Name = "PART_CaptionButtons", Orientation = Orientation.Horizontal };
        var commands = new[] { SystemCommands.CloseWindowCommand, SystemCommands.MinimizeWindowCommand,
            SystemCommands.MaximizeWindowCommand };
        int fired = 0;
        foreach (var command in commands)
        {
            group.Children.Add(new Button { Command = command, CommandTarget = window });
            window.CommandBindings.Add(new CommandBinding(command, (s, e) => { ++fired; e.Handled = true; }));
        }
        title.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        title.ColumnDefinitions.Add(new ColumnDefinition());
        title.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Grid.SetColumn(editor, 1);
        Grid.SetColumn(group, 2);
        title.Children.Add(menu);
        title.Children.Add(editor);
        title.Children.Add(group);
        root.Children.Add(title);
        window.Content = root;
        var hwnd = new WindowInteropHelper(window).EnsureHandle();
        HwndSource.FromHwnd(hwnd).RootVisual = window;
        var request = hwnd.ToInt64() + "|" + hwndOwner.ToInt64() + "|258";
        Action layout = () => {
            window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
            root.Measure(new Size(800, 480));
            root.Arrange(new Rect(0, 0, 800, 480));
            root.UpdateLayout();
        };
        try
        {
            if (args.Contains("--content-template"))
            {
                var outer = new FrameworkElementFactory(typeof(Border), "Outer");
                outer.AppendChild(new FrameworkElementFactory(typeof(ContentPresenter)));
                window.Template = new ControlTemplate(typeof(Window)) { VisualTree = outer };
                window.Show();
                Action pump = () => {
                    window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
                    window.UpdateLayout();
                };
                pump();
                var frame = (Border)window.Template.FindName("Outer", window);
                Func<Border> strip = () => title.Children.OfType<Border>().SingleOrDefault(b => b.Name == "MacdowsTitleLights");
                Func<bool> restored = () => strip() == null && group.Children.Cast<Button>().All(b =>
                    b.Visibility == Visibility.Visible && b.IsEnabled && b.IsHitTestVisible);
                Func<double> left = () => strip() == null ? -1 : strip().TranslatePoint(new Point(), window).X;
                Check(Entry.Attach(request) == 0, "attach inside window content presenter");
                pump();
                Check(strip() != null && Math.Abs(left()) < 1, "full template starts at physical left");
                editor.Select(1, 3);
                var button = (Button)((StackPanel)strip().Child).Children[0];
                var outerShift = new TranslateTransform();
                frame.RenderTransform = outerShift;
                pump();
                outerShift.X = 120;
                button.GetType().GetMethod("OnClick", System.Reflection.BindingFlags.NonPublic |
                    System.Reflection.BindingFlags.Instance).Invoke(button, null);
                pump();
                Console.WriteLine("outer transform left={0} stale={1} restored={2}", left(), fired, restored());
                Check(fired == 0 && restored(), "outer transform must disarm and release");
                outerShift.X = 0;
                pump();
                Check(strip() != null && Math.Abs(left()) < 1, "in-place transform reset");
                frame.HorizontalAlignment = HorizontalAlignment.Center;
                pump();
                Check(restored() && editor.SelectedText == "rig", "centered template keeps original controls");
                frame.HorizontalAlignment = HorizontalAlignment.Stretch;
                pump();
                Check(strip() != null && Math.Abs(left()) < 1, "stretch restores full title");
                window.Template = new ControlTemplate(typeof(Window)) {
                    VisualTree = new FrameworkElementFactory(typeof(ContentPresenter)) };
                pump();
                Check(strip() != null && Math.Abs(left()) < 1, "replacement template");
                frame.Padding = new Thickness(45);
                pump();
                Check(strip() != null && Math.Abs(left()) < 1 && editor.SelectedText == "rig", "old template released");
                var presenter = (ContentPresenter)VisualTreeHelper.GetParent(root);
                presenter.RenderTransform = new TranslateTransform(80, 0);
                pump();
                Check(restored(), "replacement presenter remains observed");
                presenter.ClearValue(UIElement.RenderTransformProperty);
                pump();
                Check(strip() != null && Math.Abs(left()) < 1, "replacement presenter recovers");
                Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && restored(), "detach from replacement");
                Console.WriteLine("PASS outer content template transform, centering, replacement, selection and detach");
                return 0;
            }
            if (args.Contains("--queued-restore"))
            {
                const string leaseKey = "Macdows.WindowStyler.OwnerLease.v1";
                const string ownerKey = "Macdows.WindowStyler.Owner.v1";
                uint release = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                uint queue = RegisterWindowMessage("Macdows.WindowStyler.QueuedDetach.v1");
                Check(Entry.Attach(request) == 0, "initial attach");
                layout();
                var prior = GetProp(hwnd, leaseKey);
                int detachReply = SendMessage(hwnd, release, hwndOwner, IntPtr.Zero).ToInt32();
                int reattached = Entry.Attach(request);
                Console.WriteLine("hidden template loaded={0} children={1} contentParent={2} detach={3:X} attach={4}",
                    window.IsLoaded, VisualTreeHelper.GetChildrenCount(window), VisualTreeHelper.GetParent(root),
                    detachReply, reattached);
                Check(detachReply == 0x4D414357 && reattached == 0, "same owner reattached");
                layout();
                var lease = GetProp(hwnd, leaseKey);
                if (prior != IntPtr.Zero) SendMessage(hwnd, release, hwndOwner, prior);
                SendMessage(hwnd, queue, hwndOwner, prior);
                SendMessage(hwnd, queue, hwnd, lease);
                SendMessage(hwnd, queue, hwndOwner, IntPtr.Zero);
                layout();
                Check(GetProp(hwnd, ownerKey) == hwndOwner, "reject stale, wrong and empty registrations");
                int seen = 0, reply = 0;
                bool retained = false;
                var nextClose = new Button { Command = commands[0], CommandTarget = window };
                var descriptor = System.ComponentModel.DependencyPropertyDescriptor.FromProperty(
                    UIElement.VisibilityProperty, typeof(Button));
                EventHandler onHidden = delegate {
                    if (nextClose.Visibility != Visibility.Collapsed || ++seen != 1) return;
                    reply = SendMessage(hwnd, release, hwndOwner, lease).ToInt32();
                    // Simulate queue delivery by a nested message loop during suppression.
                    if (lease != IntPtr.Zero) SendMessage(hwnd, queue, hwndOwner, lease);
                    retained = GetProp(hwnd, ownerKey) == hwndOwner;
                };
                descriptor.AddValueChanged(nextClose, onHidden);
                group.Children.RemoveAt(0);
                group.Children.Insert(0, nextClose);
                window.ResizeMode = ResizeMode.CanResizeWithGrip;
                layout();
                descriptor.RemoveValueChanged(nextClose, onHidden);
                bool restored = GetProp(hwnd, ownerKey) == IntPtr.Zero && GetProp(hwnd, leaseKey) == IntPtr.Zero &&
                    !title.Children.OfType<Border>().Any(b => b.Name == "MacdowsTitleLights") &&
                    nextClose.Visibility == Visibility.Visible && nextClose.IsEnabled && nextClose.IsHitTestVisible &&
                    Grid.GetColumn(menu) == 0 && editor.Text == "Original" && fired == 0;
                Console.WriteLine("WPF handoffs={0} busy={1} registered={2} retained={3} restored={4}",
                    seen, reply == 0x4D414358, lease != IntPtr.Zero && prior != lease, retained, restored);
                Check(seen == 1 && reply == 0x4D414358 && lease != IntPtr.Zero && prior != lease &&
                      retained && restored, "restore current WPF row once the edit ends");
                return 0;
            }
            if (args.Contains("--handoff") || args.Contains("--pending-slot"))
            {
                Check(Entry.Attach(request) == 0, "attach for pending input");
                layout();
                var holder = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var buttons = ((StackPanel)holder.Child).Children.Cast<Button>().ToArray();
                int events = 0;
                foreach (var button in buttons) button.Click += (s, e) => ++events;
                Action<int> click = index => buttons[index].GetType().GetMethod("OnClick",
                    System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance)
                    .Invoke(buttons[index], null);
                click(0);
                Check(fired == 1 && events == 1, "initial close");
                if (args.Contains("--pending-slot"))
                {
                    var slot = title.ColumnDefinitions[0];
                    Action replaceSlot = () => {
                        title.ColumnDefinitions.RemoveAt(0);
                        title.ColumnDefinitions.Insert(0, new ColumnDefinition { Width = slot.Width });
                    };
                    Action restore = () => {
                        title.ColumnDefinitions.RemoveAt(0);
                        title.ColumnDefinitions.Insert(0, slot);
                    };
                    replaceSlot();
                    click(0);
                    int slotStale = fired - 1, oldEvents = events - 1;
                    restore();
                    RoutedEventHandler change = (s, e) => replaceSlot();
                    buttons[0].Click += change;
                    click(0);
                    buttons[0].Click -= change;
                    int redirected = fired - 1 - slotStale;
                    restore();
                    layout();
                    int before = fired;
                    click(0);
                    Console.WriteLine("slot pending=" + slotStale + " stale-events=" + oldEvents +
                        " callback=" + redirected + " current=" + (fired - before) + " total-events=" + events);
                    Check(slotStale == 0 && oldEvents == 0 && redirected == 0 && fired == 2 && events == 3,
                        "title slot must remain current across Click");
                    Check(editor.Text == "Original" && title.Children.Contains(holder) &&
                        !group.Children[0].IsEnabled && !group.Children[0].IsHitTestVisible, "input intact and original suppressed");
                    var end = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                    Check(SendMessage(hwnd, end, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                        title.ColumnDefinitions.Count == 3 && group.Children[0].IsEnabled, "slot rollback");
                    Console.WriteLine("PASS WPF title slot, callback, current click and rollback");
                    return 0;
                }
                var first = (Button)group.Children[0];
                var second = (Button)group.Children[1];
                var initialTarget = first.CommandTarget;
                var pressed = typeof(Button).GetProperty("IsPressed").GetSetMethod(true);
                pressed.Invoke(buttons[0], new object[] { true });
                Check(buttons[0].IsPressed, "held before handoff");
                first.Command = commands[1];
                second.Command = commands[0];
                click(0);
                click(1);
                Console.WriteLine("pending roles fired={0} events={1}", fired - 1, events - 1);
                bool stale = fired != 1 || events != 1;
                layout();
                Check(!buttons[0].IsPressed, "release old press before rebinding");
                fired = events = 0;
                click(0);
                click(1);
                Check(fired == 2 && events == 2, "updated roles");
                group.Children.Remove(second);
                click(0);
                Console.WriteLine("removed role fired={0} events={1}", fired - 2, events - 2);
                stale |= fired != 2 || events != 2;
                group.Children.Insert(1, second);
                layout();
                fired = events = 0;
                owner.CommandBindings.Add(new CommandBinding(commands[0], (s,e) => { ++fired; e.Handled = true; }));
                second.CommandTarget = owner;
                click(0);
                Console.WriteLine("foreign window fired={0} events={1}", fired, events);
                stale |= fired != 0 || events != 0;
                second.CommandTarget = initialTarget;
                layout();
                fired = events = 0;
                // Click bubbles through the host before WPF executes the command.
                RoutedEventHandler retarget = (s, e) => second.CommandTarget = owner;
                title.AddHandler(Button.ClickEvent, retarget);
                click(0);
                title.RemoveHandler(Button.ClickEvent, retarget);
                Console.WriteLine("retarget during Click fired={0} events={1}", fired, events);
                stale |= fired != 0 || events != 1;
                second.CommandTarget = initialTarget;
                layout();
                fired = events = 0;
                RoutedEventHandler roundTrip = (s, e) => {
                    second.CommandTarget = owner;
                    second.CommandTarget = initialTarget;
                };
                title.AddHandler(Button.ClickEvent, roundTrip);
                click(0);
                title.RemoveHandler(Button.ClickEvent, roundTrip);
                Console.WriteLine("target round trip during Click fired={0} events={1}", fired, events);
                stale |= fired != 0 || events != 1;
                layout();
                fired = events = 0;
                RoutedEventHandler replace = (s, e) => {
                    second.Command = commands[1];
                    first.Command = commands[0];
                    layout();
                };
                title.AddHandler(Button.ClickEvent, replace);
                click(0);
                title.RemoveHandler(Button.ClickEvent, replace);
                Console.WriteLine("replace during Click fired={0} events={1}", fired, events);
                stale |= fired != 0 || events != 1;
                second.Command = commands[0];
                first.Command = commands[1];
                layout();
                fired = events = 0;
                title.Children.Remove(group);
                click(0);
                Console.WriteLine("removed group fired={0} events={1}", fired, events);
                stale |= fired != 0 || events != 0;
                title.Children.Add(group);
                layout();
                fired = events = 0;
                click(0);
                Check(fired == 1 && events == 1 && title.Children.Contains(holder) &&
                    !second.IsEnabled && !second.IsHitTestVisible && second.Visibility == Visibility.Collapsed &&
                    menu.IsEnabled && editor.Text == "Original", "replacement click, input and original suppression");
                Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && !title.Children.Contains(holder) &&
                    second.IsEnabled && second.IsHitTestVisible && second.Visibility == Visibility.Visible, "restore");
                Check(!stale, "stale command dispatched");
                Console.WriteLine("PASS WPF command handoff, child/group removal, owner isolation, restore");
                return 0;
            }
            if (args.Contains("--mirrored-parent"))
            {
                root.FlowDirection = FlowDirection.RightToLeft;
                root.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                var bodyColumn = new ColumnDefinition();
                root.ColumnDefinitions.Add(bodyColumn);
                Grid.SetColumnSpan(title, 2);
                Check(Entry.Attach(request) == 0, "attach in mirrored parent");
                layout();
                var strip = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var first = (Button)((StackPanel)strip.Child).Children[0];
                Func<double> edge = () => root.ActualWidth - first.TranslatePoint(new Point(), root).X;
                Console.WriteLine("Mirrored parent: flexible edge={0} root={1}, title={2}, button={3}", edge(), root.ActualWidth, title.ActualWidth, first.ActualWidth);
                Check(Math.Abs(edge() - 8) < 1, "flexible parent");
                bodyColumn.Width = GridLength.Auto;
                layout();
                Console.WriteLine("Intrinsic parent: strip mounted={0}, red edge={1}",
                    title.Children.Contains(strip), title.Children.Contains(strip) ? edge().ToString() : "released");
                Check(!title.Children.Contains(strip) && group.Children.Cast<Button>().All(b =>
                    b.Visibility == Visibility.Visible && b.IsEnabled && b.IsHitTestVisible), "intrinsic parent releases");
                bodyColumn.Width = new GridLength(1, GridUnitType.Star);
                bodyColumn.MaxWidth = 300;
                layout();
                Check(!title.Children.Contains(strip), "capped ancestor");
                bodyColumn.MaxWidth = double.PositiveInfinity;
                layout();
                Check(title.Children.Contains(strip) && Math.Abs(edge() - 8) < 1, "uncapped parent recovers");
                Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && !title.Children.Contains(strip), "detach");
                Console.WriteLine("WPF mirrored parent passed natural width, capped width, recovery and detach");
                return 0;
            }
            if (args.Contains("--grid-neighbors"))
            {
                root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(42) });
                root.RowDefinitions.Add(new RowDefinition());
                root.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(120) });
                root.ColumnDefinitions.Add(new ColumnDefinition());
                Grid.SetColumnSpan(title, 2);
                var sidebar = new Button { Content = "Navigation" };
                Grid.SetRow(sidebar, 1);
                root.Children.Add(sidebar);
                int clicks = 0;
                sidebar.Click += (s, e) => ++clicks;
                editor.Select(1, 3);
                Check(Entry.Attach(request) == 0, "attach above split body");
                layout();
                var strip = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var first = (Button)((StackPanel)strip.Child).Children[0];
                Func<bool> replaced = () => title.Children.Contains(strip) &&
                    Math.Abs(first.TranslatePoint(new Point(), root).X - 8) < 1 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                        !b.IsEnabled && !b.IsHitTestVisible);
                Func<bool> restored = () => !title.Children.Contains(strip) && title.ColumnDefinitions.Count == 3 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Visible &&
                        b.IsEnabled && b.IsHitTestVisible);
                Check(replaced(), "title starts at physical left");
                var center = first.TranslatePoint(new Point(first.ActualWidth / 2, first.ActualHeight / 2), root);
                Func<Visual, bool> hits = target => {
                    var result = VisualTreeHelper.HitTest(root, center);
                    return result != null && (target == result.VisualHit || target.IsAncestorOf(result.VisualHit));
                };
                Check(hits(first), "red receives hit before move");
                Grid.SetRow(sidebar, 0);
                layout();
                Console.WriteLine("Shared row: navigation hit={0}, strip mounted={1}, original close={2}",
                    hits(sidebar), title.Children.Contains(strip), group.Children[0].Visibility);
                Check(hits(sidebar) && restored(), "navigation owns shared row");
                sidebar.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                title.FlowDirection = FlowDirection.RightToLeft;
                Grid.SetRow(sidebar, 1);
                layout();
                Check(replaced() && hits(first), "mirrored recovery");
                Grid.SetRowSpan(title, 2);
                layout();
                Check(restored(), "title spans into sidebar");
                Grid.SetRowSpan(title, 1);
                layout();
                Check(replaced(), "separate rows again");
                root.RowDefinitions.RemoveAt(1);
                layout();
                Check(restored(), "row index clamped by Grid");
                root.RowDefinitions.Add(new RowDefinition());
                layout();
                Check(replaced() && hits(first) && clicks == 1 && menu.IsEnabled && editor.SelectionLength == 3,
                    "recovered after row reconstruction without losing input");
                Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && restored(), "detach");
                Console.WriteLine("WPF grid neighbors passed overlap, mirrored recovery, span, row rebuild, input and detach");
                return 0;
            }
            if (args.Contains("--leading-buttons") || args.Contains("--leading-write") || args.Contains("--leading-grid") || args.Contains("--leading-border") || args.Contains("--leading-sized"))
            {
                var firstSlot = title.ColumnDefinitions[0];
                if (args.Contains("--leading-sized")) firstSlot.Width = new GridLength(112);
                title.ColumnDefinitions.Insert(1, new ColumnDefinition { Width = GridLength.Auto });
                var originalColumns = title.ColumnDefinitions.Cast<ColumnDefinition>().ToArray();
                Grid.SetColumn(group, 3);
                var source = new ColumnModel { Column = 2 };
                var sink = new ColumnModel();
                var live = editor.SetBinding(Grid.ColumnProperty, new Binding("Column") {
                    Source = source, Mode = BindingMode.TwoWay, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
                var write = menu.SetBinding(Grid.ColumnProperty, new Binding("Column") {
                    Source = sink, Mode = BindingMode.OneWayToSource, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
                menu.SetCurrentValue(Grid.ColumnProperty, 1);
                editor.Select(1, 3);
                layout();
                int initial = source.Writes, sinkInitial = sink.Writes;
                Func<bool> intact = () => editor.GetBindingExpression(Grid.ColumnProperty) == live &&
                    menu.GetBindingExpression(Grid.ColumnProperty) == write && editor.SelectionLength == 3 &&
                    editor.Parent == title && menu.Parent == title && menu.IsEnabled && editor.Text == "Original" &&
                    Grid.GetColumn(editor) == source.Column && Grid.GetColumn(menu) == sink.Column;
                if (args.Contains("--leading-buttons"))
                {
                    var navGrid = new Grid();
                    var firstNav = new ColumnDefinition { Width = GridLength.Auto };
                    var lastNav = new ColumnDefinition { Width = GridLength.Auto };
                    navGrid.ColumnDefinitions.Add(firstNav);
                    navGrid.ColumnDefinitions.Add(lastNav);
                    var backButton = new Button { Content = "Back" };
                    var pinButton = new System.Windows.Controls.Primitives.ToggleButton { Content = "Pin" };
                    int backCount = 0;
                    backButton.Click += (s, e) => ++backCount;
                    Grid.SetColumn(pinButton, 1);
                    navGrid.Children.Add(backButton);
                    navGrid.Children.Add(pinButton);
                    var frame = new Border { Child = navGrid };
                    title.Children.Add(frame);
                    layout();
                    Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "direct navigation buttons attach");
                    layout();
                    var buttonStrip = navGrid.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                    var redButton = (Button)((StackPanel)buttonStrip.Child).Children[0];
                    Action invoke = () => redButton.GetType().GetMethod("OnClick",
                        System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance).Invoke(redButton, null);
                    Func<bool> preserved = () => intact() && initial == source.Writes && sinkInitial == sink.Writes &&
                        title.ColumnDefinitions.Cast<ColumnDefinition>().SequenceEqual(originalColumns) &&
                        navGrid.Parent == frame && backButton.Parent == navGrid && pinButton.Parent == navGrid &&
                        backButton.IsEnabled && pinButton.IsEnabled && pinButton.IsChecked == true;
                    Func<bool> inside = () => preserved() && navGrid.Children[0] == buttonStrip &&
                        navGrid.ColumnDefinitions.Count == 3 && navGrid.ColumnDefinitions[1] == firstNav &&
                        navGrid.ColumnDefinitions[2] == lastNav && Grid.GetColumn(backButton) == 1 &&
                        Grid.GetColumn(pinButton) == 2 && Math.Abs(redButton.TranslatePoint(new Point(), root).X - 8) < 1 &&
                        backButton.TranslatePoint(new Point(), root).X >= buttonStrip.ActualWidth &&
                        group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                            !b.IsEnabled && !b.IsHitTestVisible);
                    Func<bool> restoredNav = () => navGrid.ColumnDefinitions.Count == 2 &&
                        navGrid.ColumnDefinitions[0] == firstNav && navGrid.ColumnDefinitions[1] == lastNav &&
                        Grid.GetColumn(backButton) == 0 && Grid.GetColumn(pinButton) == 1 && navGrid.Children.Count == 2;
                    pinButton.IsChecked = true;
                    backButton.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, backButton));
                    Check(inside() && backCount == 1, "navigation actions, original columns and left edge");
                    firstNav.MaxWidth = 24;
                    invoke();
                    layout();
                    Check(fired == 0 && restoredNav() && buttonStrip.Parent == null && preserved() &&
                        group.Children.Cast<Button>().All(b => b.IsEnabled && b.Visibility == Visibility.Visible),
                        "conflicting navigation layout releases commands");
                    firstNav.ClearValue(ColumnDefinition.MaxWidthProperty);
                    layout();
                    Check(inside(), "navigation width recovered");
                    navGrid.ColumnDefinitions.Remove(firstNav);
                    firstNav = new ColumnDefinition { Width = GridLength.Auto };
                    navGrid.ColumnDefinitions.Insert(1, firstNav);
                    invoke();
                    layout();
                    Check(fired == 0 && inside(), "equivalent navigation column invalidates old click");
                    var pinSource = new ColumnModel { Column = 1 };
                    var pinBinding = pinButton.SetBinding(Grid.ColumnProperty, new Binding("Column") {
                        Source = pinSource, Mode = BindingMode.TwoWay });
                    int writes = pinSource.Writes;
                    invoke();
                    layout();
                    Check(fired == 0 && restoredNav() && buttonStrip.Parent == null && pinSource.Writes == writes &&
                        pinButton.GetBindingExpression(Grid.ColumnProperty) == pinBinding,
                        "skin replacing local index keeps its writable binding");
                    var readOnly = new Binding("Column") { Source = pinSource, Mode = BindingMode.OneWay };
                    // A template can change binding mode without changing the effective
                    // column. WPF delivers no column event until the next layout.
                    pinButton.SetBinding(Grid.ColumnProperty, readOnly);
                    navGrid.InvalidateMeasure();
                    layout();
                    Check(inside() && pinSource.Writes == writes, "read-only navigation column mounted");
                    pinSource.Column = 0;
                    invoke();
                    layout();
                    Check(fired == 0 && buttonStrip.Parent == null && Grid.GetColumn(pinButton) == 0 &&
                        BindingOperations.GetBinding(pinButton, Grid.ColumnProperty) == readOnly,
                        "colliding source update cancels click and restores the original binding");
                    pinSource.Column = 1;
                    layout();
                    Check(inside() && pinSource.Writes == writes + 2, "binding recovers without a write to the model");
                    var other = new Button { Content = "Help" };
                    Grid.SetColumn(other, 0);
                    navGrid.Children.Add(other);
                    invoke();
                    layout();
                    Check(fired == 0 && other.Parent == navGrid && Grid.GetColumn(other) == 0 && buttonStrip.Parent == null, "new sibling cancels stale input");
                    navGrid.Children.Remove(other);
                    layout();
                    Check(inside(), "removing extra action recovers");
                    title.FlowDirection = FlowDirection.RightToLeft;
                    layout();
                    Check(restoredNav() && buttonStrip.Parent == title && Math.Abs(redButton.TranslatePoint(new Point(), root).X - 8) < 1,
                        "mirrored title restores inner columns");
                    title.FlowDirection = FlowDirection.LeftToRight;
                    layout();
                    Check(inside(), "restore navigation after mirror");
                    invoke();
                    Check(fired == 1 && SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                        hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && restoredNav() && preserved() && buttonStrip.Parent == null,
                        "fresh close and original binding owners");
                    Check(BindingOperations.GetBinding(pinButton, Grid.ColumnProperty) == readOnly &&
                        pinSource.Writes == writes + 2, "same navigation binding after detach");
                    Console.WriteLine("PASS navigation Grid direct buttons, bound columns, mirror, stale input and detach");
                    return 0;
                }
                Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "unoccupied leading column");
                layout();
                var holder = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var close = ((StackPanel)holder.Child).Children[0];
                Action click = () => close.GetType().GetMethod("OnClick",
                    System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance).Invoke(close, null);
                Func<Panel, bool> active = host => intact() && holder.Parent == host && host.Children[0] == holder &&
                    title.ColumnDefinitions.Cast<ColumnDefinition>().SequenceEqual(originalColumns) &&
                    Math.Abs(close.TranslatePoint(new Point(), root).X - 8) < 1 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                        !b.IsEnabled && !b.IsHitTestVisible);
                Func<bool> released = () => intact() && holder.Parent == null && title.ColumnDefinitions.Count == 4 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Visible && b.IsEnabled && b.IsHitTestVisible);
                Check(active(title) && source.Writes == initial && sink.Writes == sinkInitial, "native column retained");
                if (args.Contains("--leading-sized"))
                {
                    Check(firstSlot.ActualWidth == 112 && holder.ActualWidth >= holder.DesiredSize.Width,
                        "fixed cell preserves its width and fits all roles");
                    firstSlot.Width = new GridLength(42);
                    click();
                    layout();
                    Check(released() && fired == 0, "narrow slot rejects old close");
                    firstSlot.Width = new GridLength(1, GridUnitType.Star);
                    layout();
                    Check(released(), "unbounded shrink is not a reservation");
                    firstSlot.MinWidth = 96;
                    layout();
                    Check(active(title), "star with minimum restores physical left edge");
                    var business = new DockPanel();
                    var back = new Button { Content = "Back" };
                    business.Children.Add(back);
                    title.Children.Add(business);
                    click();
                    layout();
                    Check(released() && fired == 0 && business.Children.Count == 1 && back.Parent == business,
                        "never squeeze navigation into a reserved cell");
                    title.Children.Remove(business);
                    layout();
                    Check(active(title), "business panel removal recovers");
                    firstSlot.MinWidth = 0;
                    firstSlot.Width = GridLength.Auto;
                    firstSlot.MaxWidth = 96;
                    layout();
                    Check(active(title) && holder.ActualWidth >= holder.DesiredSize.Width, "capped Auto fits");
                    title.FlowDirection = FlowDirection.RightToLeft;
                    layout();
                    Check(intact() && title.ColumnDefinitions.Count == 5 &&
                        Math.Abs(close.TranslatePoint(new Point(), root).X - 8) < 1, "mirror retains physical edge");
                    title.FlowDirection = FlowDirection.LeftToRight;
                    layout();
                    Check(active(title), "original reservation restored");
                    click();
                    Check(fired == 1 && SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                        hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && released() &&
                        firstSlot.Width.IsAuto && firstSlot.MaxWidth == 96 &&
                        source.Writes == initial && sink.Writes == sinkInitial, "latest size and bindings on detach");
                    Console.WriteLine("PASS fixed, minimum Star, capped Auto, shrink, panel conflict, mirror, selection, close and detach");
                    return 0;
                }
                if (args.Contains("--leading-grid"))
                {
                    var tray = new DockPanel();
                    var back = new Button { Content = "Back" };
                    var tools = new Button { Content = "Tools" };
                    int backs = 0, opens = 0;
                    back.Click += (s, e) => ++backs;
                    tools.Click += (s, e) => ++opens;
                    tray.Children.Add(back);
                    var navFrame = new Border { Child = tray };
                    var nest = new Grid();
                    var first = new ColumnDefinition { Width = GridLength.Auto };
                    nest.ColumnDefinitions.Add(first);
                    nest.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                    Grid.SetColumn(tools, 1);
                    nest.Children.Add(tools);
                    nest.Children.Add(navFrame);
                    var skin = new Grid();
                    skin.Children.Add(nest);
                    title.Children.Add(skin);
                    click();
                    layout();
                    Func<bool> mounted = () => active(tray) && tray.Children.Count == 2 &&
                        tray.Children[1] == back && navFrame.Parent == nest && tray.Parent == navFrame &&
                        skin.IsAncestorOf(nest) && tools.Parent == nest && tools.IsEnabled && Grid.GetColumn(tools) == 1;
                    Check(mounted() && fired == 0, "nested grid keeps navigation, tools and writable columns");
                    back.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, back));
                    tools.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, tools));
                    Grid.SetColumn(tools, 0);
                    click();
                    layout();
                    Check(released() && fired == 0 && tray.Children.Count == 1, "shared cell retires old close");
                    Grid.SetColumn(tools, 1);
                    layout();
                    Check(mounted(), "tools return to their own cell");
                    first.MaxWidth = 36;
                    click();
                    layout();
                    Check(released() && fired == 0, "capped navigation cannot grow");
                    first.ClearValue(ColumnDefinition.MaxWidthProperty);
                    layout();
                    Check(mounted(), "auto navigation recovers");
                    Action settle = () => window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
                    nest.Opacity = 0;
                    settle();
                    Check(released(), "render-only grid change");
                    nest.Opacity = 1;
                    settle();
                    layout();
                    Check(mounted(), "visible nested grid recovers");
                    nest.ColumnDefinitions.RemoveAt(0);
                    nest.ColumnDefinitions.Insert(0, new ColumnDefinition { Width = GridLength.Auto });
                    click();
                    layout();
                    Check(mounted() && fired == 0, "equal-width grid slot replacement cancels old click");
                    title.FlowDirection = FlowDirection.RightToLeft;
                    layout();
                    Check(intact() && holder.Parent == title && tray.Children.Count == 1 &&
                        Math.Abs(close.TranslatePoint(new Point(), root).X - 8) < 1, "mirror returns lamp to physical left of row");
                    title.FlowDirection = FlowDirection.LeftToRight;
                    layout();
                    Check(mounted(), "navigation retakes the first slot after mirror");
                    skin.Children.Remove(nest);
                    var intermediate = new Grid();
                    intermediate.Children.Add(nest);
                    skin.Children.Add(intermediate);
                    click();
                    layout();
                    Check(mounted() && fired == 0 && nest.Parent == intermediate, "same navigation with new grid invalidates old click");
                    click();
                    Check(fired == 1 && backs == 1 && opens == 1 && SendMessage(hwnd,
                        RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                        released() && tray.Children.Count == 1 && tray.Children[0] == back &&
                        source.Writes == initial && sink.Writes == sinkInitial, "detach keeps original columns and actions");
                    Console.WriteLine("PASS nested Grid and Border, tools, conflict, sizing, render change, skin, bindings, close and detach");
                    return 0;
                }
                if (args.Contains("--leading-border"))
                {
                    var tray = new DockPanel();
                    var back = new Button { Content = "Back" };
                    int backs = 0;
                    back.Click += (s, e) => ++backs;
                    tray.Children.Add(back);
                    var inner = new Border { Child = tray };
                    var skin = new Border { Child = inner };
                    title.Children.Add(skin);
                    click();
                    layout();
                    Func<bool> mounted = () => active(tray) && tray.Children.Count == 2 &&
                        tray.Children[1] == back && DockPanel.GetDock(holder) == Dock.Left &&
                        tray.Parent == inner && inner.Parent == skin && skin.Parent == title;
                    Check(mounted() && fired == 0, "skin retains nested navigation and both writable bindings");
                    back.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, back));
                    Action settle = () => window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
                    skin.Opacity = 0;
                    click();
                    settle();
                    Check(released() && fired == 0 && tray.Children.Count == 1, "outer opacity without layout");
                    // While blocked replace only the inner wrapper and keep it
                    // blocked until its own (render-only) property is cleared.
                    skin.Child = null;
                    inner.Child = null;
                    inner = new Border { Opacity = 0, Child = tray };
                    skin.Child = inner;
                    skin.Opacity = 1;
                    layout();
                    Check(released(), "replacement wrapper remains hidden");
                    inner.Opacity = 1;
                    settle();
                    layout();
                    Check(mounted(), "observe the new wrapper while blocked");
                    inner.Padding = new Thickness(18, 0, 0, 0);
                    click();
                    layout();
                    Check(released() && fired == 0, "decorator inset releases original controls");
                    inner.ClearValue(Border.PaddingProperty);
                    layout();
                    Check(mounted(), "decorator inset restored");
                    var move = new TranslateTransform();
                    skin.RenderTransform = move;
                    settle();
                    move.X = 24;
                    click();
                    settle();
                    Check(released() && fired == 0, "mutable outer transform retires the command");
                    move.X = 0;
                    settle();
                    layout();
                    Check(mounted(), "outer transform returned");
                    skin.Child = null;
                    inner.Child = null;
                    inner = new Border { Child = tray };
                    skin.Child = inner;
                    click();
                    layout();
                    Check(mounted() && fired == 0, "new wrapper around original panel invalidates old route");
                    var nextTray = new StackPanel { Orientation = Orientation.Horizontal };
                    tray.Children.Remove(back);
                    nextTray.Children.Add(back);
                    inner.Child = nextTray;
                    click();
                    layout();
                    Check(active(nextTray) && nextTray.Children[1] == back && fired == 0 &&
                        tray.Children.Count == 0, "navigation replaced inside the same skin");
                    back.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, back));
                    click();
                    Check(fired == 1 && backs == 2 && SendMessage(hwnd,
                        RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                        released() && nextTray.Children.Count == 1 && nextTray.Children[0] == back &&
                        nextTray.Parent == inner && inner.Parent == skin && skin.Parent == title &&
                        source.Writes == initial && sink.Writes == sinkInitial, "close, original parents, no binding writes on detach");
                    Console.WriteLine("PASS nested Border, DockPanel/StackPanel, render-only changes, wrapper and panel replacement, " +
                        "stale=0 back={0} close={1} selection={2} writes=0 detach=1", backs, fired, editor.SelectionLength);
                    return 0;
                }
                source.Column = 0;
                click();
                layout();
                Check(fired == 0 && released(), "model occupied the free slot");
                source.Column = 2;
                layout();
                Check(active(title), "model released the slot");
                firstSlot.MaxWidth = 12;
                click();
                layout();
                Check(fired == 0 && released(), "narrow column must not clip controls");
                firstSlot.ClearValue(ColumnDefinition.MaxWidthProperty);
                layout();
                Check(active(title), "original column width restored");
                var nav = new StackPanel { Orientation = Orientation.Horizontal };
                var action = new Button { Content = "Back" };
                int navClicks = 0;
                action.Click += (s, e) => ++navClicks;
                nav.Children.Add(action);
                title.Children.Add(nav);
                layout();
                Check(active(nav) && nav.Children[1] == action && action.Parent == nav, "use existing navigation group");
                action.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, action));
                menu.SetCurrentValue(Grid.ColumnProperty, 0);
                click();
                layout();
                Check(fired == 0 && released() && nav.Children.Count == 1 && navClicks == 1, "conflicting target write");
                menu.SetCurrentValue(Grid.ColumnProperty, 1);
                layout();
                Check(active(nav), "target write recovery");
                nav.HorizontalAlignment = HorizontalAlignment.Center;
                click();
                layout();
                Check(fired == 0 && released(), "centered group is not an edge");
                nav.HorizontalAlignment = HorizontalAlignment.Stretch;
                layout();
                Check(active(nav), "stretch recovery");
                nav.IsHitTestVisible = false;
                click();
                layout();
                Check(fired == 0 && released(), "noninteractive group released");
                nav.IsHitTestVisible = true;
                layout();
                Check(active(nav), "input recovery");
                Action dispatch = () => window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
                nav.Opacity = 0;
                click();
                dispatch();
                Check(fired == 0 && released(), "invisible skin released without arrange");
                nav.ClearValue(UIElement.OpacityProperty);
                dispatch();
                layout();
                Check(active(nav), "opacity recovery");
                var navShift = new TranslateTransform();
                nav.RenderTransform = navShift;
                dispatch();
                navShift.X = 70;
                click();
                dispatch();
                Check(fired == 0 && released(), "in-place transform blocks the old target");
                navShift.X = 0;
                dispatch();
                layout();
                Check(active(nav), "in-place transform recovery");
                title.FlowDirection = FlowDirection.RightToLeft;
                layout();
                Check(intact() && holder.Parent == title && title.ColumnDefinitions.Count == 5 &&
                    Math.Abs(close.TranslatePoint(new Point(), root).X - 8) < 1 && nav.Children.Count == 1,
                    "mirror to physical edge");
                title.FlowDirection = FlowDirection.LeftToRight;
                layout();
                Check(active(nav), "mirror back");
                title.ColumnDefinitions.RemoveAt(0);
                title.ColumnDefinitions.Insert(0, new ColumnDefinition { Width = GridLength.Auto });
                click();
                layout();
                Check(fired == 0 && holder.Parent == nav, "equal replacement blocked stale input");
                title.ColumnDefinitions.RemoveAt(0);
                title.ColumnDefinitions.Insert(0, firstSlot);
                layout();
                Check(active(nav), "restore original first column");
                var optional = group.Children.Cast<Button>().Skip(1).ToArray();
                var strip = (StackPanel)holder.Child;
                window.ResizeMode = ResizeMode.NoResize;
                foreach (var button in optional) group.Children.Remove(button);
                layout();
                Console.WriteLine("close only visible={0} enabled={1} editor={2}",
                    strip.Children.Cast<UIElement>().Count(b => b.Visibility == Visibility.Visible),
                    strip.Children.Cast<UIElement>().Count(b => b.IsEnabled), intact());
                Check(active(nav) && strip.Children[0].Visibility == Visibility.Visible &&
                    strip.Children.Cast<Button>().Skip(1).All(b => b.Visibility == Visibility.Visible && !b.IsEnabled &&
                        b.Command == null && b.CommandTarget == null),
                    "disabled gray pair before navigation");
                group.Visibility = Visibility.Collapsed;
                layout();
                Check(strip.Children.Cast<UIElement>().All(b => b.Visibility == Visibility.Collapsed), "hidden group hides its spare slots");
                group.Visibility = Visibility.Visible;
                layout();
                group.Children.Add(optional[0]);
                window.ResizeMode = ResizeMode.CanMinimize;
                layout();
                Check(active(nav) && strip.Children[1].Visibility == Visibility.Visible && strip.Children[1].IsEnabled &&
                    strip.Children[2].Visibility == Visibility.Visible && !strip.Children[2].IsEnabled &&
                    ((Button)strip.Children[2]).Command == null, "minimize returns on its own");
                group.Children.Add(optional[1]);
                window.ResizeMode = ResizeMode.CanResize;
                layout();
                Check(active(nav) && strip.Children.Cast<UIElement>().All(b => b.Visibility == Visibility.Visible &&
                    b.IsEnabled), "all actions return");
                // A skin swaps only the first cell. Neither writable column nor
                // the navigation and editor controls may be reparented.
                var dock = new DockPanel();
                var help = new Button { Content = "Help" };
                var extra = new Button { Content = "More" };
                int helpClicks = 0;
                help.Click += (sender, e) => ++helpClicks;
                DockPanel.SetDock(extra, Dock.Right);
                dock.Children.Add(extra);
                dock.Children.Add(help);
                title.Children.Remove(nav);
                title.Children.Add(dock);
                click();
                layout();
                Func<bool> docked = () => active(dock) && DockPanel.GetDock(holder) == Dock.Left &&
                    dock.Children.Count == 3 && dock.Children[1] == extra && dock.Children[2] == help &&
                    DockPanel.GetDock(extra) == Dock.Right && help.IsEnabled && extra.IsEnabled;
                Check(fired == 0 && docked(), "DockPanel takes the leading Auto cell after skin replacement");
                help.RaiseEvent(new RoutedEventArgs(Button.ClickEvent, help));
                dock.LastChildFill = false;
                layout();
                Check(docked() && helpClicks == 1, "business action and explicit docking retained");
                dock.Opacity = 0;
                click();
                dispatch();
                Check(fired == 0 && released() && dock.Children.Count == 2, "hidden dock releases the lights");
                dock.ClearValue(UIElement.OpacityProperty);
                dispatch();
                layout();
                Check(docked(), "dock recovers without replacing the bindings");
                dock.FlowDirection = FlowDirection.RightToLeft;
                click();
                layout();
                Check(fired == 0 && released(), "ambiguous inner direction returns original controls");
                dock.ClearValue(FrameworkElement.FlowDirectionProperty);
                layout();
                Check(docked(), "consistent left edge restored");
                Console.WriteLine("DockPanel red={0} help={1} stale={2} selection={3}",
                    close.TranslatePoint(new Point(), root).X, helpClicks, fired, editor.SelectionLength);
                click();
                Check(fired == 1 && SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && released() &&
                    dock.Children.Count == 2 && dock.Children[0] == extra && dock.Children[1] == help &&
                    nav.Children.Count == 1 && nav.Children[0] == action && source.Writes == initial + 2 &&
                    sink.Writes == sinkInitial + 2, "one close, original parents, no extra writes on detach");
                Console.WriteLine("PASS leading Auto and navigation, TwoWay and OneWayToSource, slot conflicts, " +
                    "skin, input, direction, equal replacement, editor, one close and detach");
                return 0;
            }
            if (args.Contains("--mirrored-write"))
            {
                var source = new ColumnModel { Column = 1 };
                var sink = new ColumnModel();
                var live = editor.SetBinding(Grid.ColumnProperty, new Binding("Column") {
                    Source = source, Mode = BindingMode.TwoWay, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
                var write = menu.SetBinding(Grid.ColumnProperty, new Binding("Column") {
                    Source = sink, Mode = BindingMode.OneWayToSource, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
                editor.Select(1, 3);
                layout();
                int initial = source.Writes, sinkInitial = sink.Writes;
                Func<bool> intact = () => editor.GetBindingExpression(Grid.ColumnProperty) == live &&
                    menu.GetBindingExpression(Grid.ColumnProperty) == write && editor.SelectionLength == 3 &&
                    editor.Parent == title && menu.Parent == title && menu.IsEnabled;
                Check(Entry.Probe(request) != 0 && intact(), "unsafe shift declined");
                title.FlowDirection = FlowDirection.RightToLeft;
                Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "mirrored writable attach");
                layout();
                var holder = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var close = ((StackPanel)holder.Child).Children[0];
                Action click = () => close.GetType().GetMethod("OnClick",
                    System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance).Invoke(close, null);
                Func<bool> mounted = () => intact() && title.Children.Contains(holder) &&
                    Math.Abs(close.TranslatePoint(new Point(), root).X - 8) < 1 && Grid.GetColumn(holder) == 3 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                        !b.IsEnabled && !b.IsHitTestVisible);
                Func<bool> original = () => intact() && !title.Children.Contains(holder) && title.ColumnDefinitions.Count == 3 &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Visible && b.IsEnabled && b.IsHitTestVisible);
                Check(mounted() && source.Writes == initial && sink.Writes == sinkInitial, "untouched bindings");
                source.Column = 3;
                click();
                layout();
                Check(fired == 0 && original() && Grid.GetColumn(editor) == 3, "conflict invalidates pending input");
                source.Column = 1;
                layout();
                Check(mounted() && Grid.GetColumn(editor) == 1, "source recovery");
                title.FlowDirection = FlowDirection.LeftToRight;
                click();
                layout();
                Check(fired == 0 && original() && source.Writes == initial + 2 && sink.Writes == sinkInitial,
                    "release without shifting or writing");
                title.FlowDirection = FlowDirection.RightToLeft;
                layout();
                Check(mounted(), "recover on direction change");
                editor.SetCurrentValue(Grid.ColumnProperty, 0);
                menu.SetCurrentValue(Grid.ColumnProperty, 1);
                layout();
                Check(mounted() && source.Column == 0 && sink.Column == 1 && source.Writes == initial + 3 &&
                    sink.Writes == sinkInitial + 1, "only host writes propagate to both models");
                click();
                Check(fired == 1 && SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 && original() &&
                    source.Writes == initial + 3 && sink.Writes == sinkInitial + 1, "current close and detach");
                Console.WriteLine("PASS RTL edge, TwoWay and OneWayToSource identities, no extra writes, " +
                    "conflict, stale input, direction recovery, selection, current close and detach");
                return 0;
            }
            if (args.Contains("--mirrored-columns"))
            {
                title.FlowDirection = FlowDirection.RightToLeft;
                title.ColumnDefinitions[1].Width = GridLength.Auto;
                Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "mirrored auto attach");
                layout();
                var lamps = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
                var hit = ((StackPanel)lamps.Child).Children[0];
                Func<double> edge = () => hit.TranslatePoint(new Point(), root).X;
                Console.WriteLine("All Auto edge={0} strip={1}", edge(), lamps.ActualWidth);
                bool startsLeft = Math.Abs(edge() - 8) < 1;
                title.ColumnDefinitions[1].Width = new GridLength(1, GridUnitType.Star);
                layout();
                Console.WriteLine("Restored Star edge={0}", edge());
                Check(Math.Abs(edge() - 8) < 1 && Grid.GetColumn(editor) == 1 && editor.ActualWidth > lamps.ActualWidth,
                    "a flexible editor retains remaining space");
                editor.Select(1, 3);
                root.Tag = 3;
                var span = new Binding("Tag") { Source = root, Mode = BindingMode.OneWay };
                editor.SetBinding(Grid.ColumnSpanProperty, span);
                layout();
                Console.WriteLine("Overspan lights present={0} original close visibility={1} editor width={2}",
                    title.Children.Contains(lamps), group.Children[0].Visibility, editor.ActualWidth);
                Check(!title.Children.Contains(lamps) && group.Children.Cast<Button>().All(b =>
                    b.Visibility == Visibility.Visible && b.IsEnabled && b.IsHitTestVisible) &&
                    BindingOperations.GetBinding(editor, Grid.ColumnSpanProperty) == span && (int)root.Tag == 3,
                    "spanning editor must not share the light column");
                root.Tag = 2;
                layout();
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1 && editor.SelectionLength == 3 &&
                    menu.IsEnabled && group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                    !b.IsEnabled && !b.IsHitTestVisible), "span recovery without replacing child objects");
                Grid.SetColumn(menu, 3);
                layout();
                Check(!title.Children.Contains(lamps) && Grid.GetColumn(menu) == 3, "out-of-range column preserved");
                Grid.SetColumn(menu, 0);
                layout();
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1, "column recovery");
                title.ColumnDefinitions[1].MaxWidth = 120;
                layout();
                Check(Math.Abs(edge() - 8) < 1 && lamps.ActualWidth == lamps.DesiredSize.Width,
                    "capped content column leaves free space outside light hit area");
                title.ColumnDefinitions[1].MaxWidth = double.PositiveInfinity;
                title.ColumnDefinitions[1].Width = new GridLength(120);
                layout();
                Check(startsLeft && Math.Abs(edge() - 8) < 1 && editor.SelectionLength == 3, "fixed and automatic RTL columns");
                title.FlowDirection = FlowDirection.LeftToRight;
                layout();
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1 && Grid.GetColumn(editor) == 2 &&
                    lamps.HorizontalAlignment == HorizontalAlignment.Stretch && title.ColumnDefinitions[0].Width.IsAuto,
                    "switch back to an automatic leading column");
                root.Tag = 3;
                layout();
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1, "LTR overspan stays outside leading column");
                title.FlowDirection = FlowDirection.RightToLeft;
                layout();
                Check(!title.Children.Contains(lamps) && Grid.GetColumn(editor) == 1 &&
                    title.ColumnDefinitions.Count == 3 && group.Children[0].Visibility == Visibility.Visible,
                    "mirror checks original indices after undoing the LTR shift");
                title.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                layout();
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1 && Grid.GetColumn(lamps) == 4,
                    "extra host column clears conflict without changing the binding");
                root.Tag = 2;
                title.ColumnDefinitions.RemoveAt(3);
                layout();
                Console.WriteLine("After column removal attached={0} col={1} selected={2} span={3} width={4} valid={5} edge={6}",
                    title.Children.Contains(lamps), Grid.GetColumn(lamps), editor.SelectionLength, Grid.GetColumnSpan(editor),
                    lamps.ActualWidth, title.IsArrangeValid, title.Children.Contains(lamps) ? edge() : -1);
                Check(title.Children.Contains(lamps) && Math.Abs(edge() - 8) < 1 && Grid.GetColumn(lamps) == 3 &&
                    editor.SelectionLength == 3, "removing a host column leaves selection and edge intact");
                Check(SendMessage(hwnd, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                    hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                    title.ColumnDefinitions.Count == 3 && Grid.GetColumnSpan(editor) == 2 &&
                    BindingOperations.GetBinding(editor, Grid.ColumnSpanProperty) == span &&
                    group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Visible && b.IsHitTestVisible),
                    "detach with original columns and binding intact");
                Check(Entry.Probe(request) == 0, "valid mirrored span probes");
                root.Tag = int.MaxValue;
                Check(Entry.Probe(request) != 0 && (int)root.Tag == int.MaxValue, "no overflow in probe");
                Console.WriteLine("Mirrored grid passed sizing, overspan, binding recovery, selection, suppression and detach");
                return 0;
            }
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "pre-show attach");
            layout();
            var lights = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
            var red = ((StackPanel)lights.Child).Children[0];
            Check(Math.Abs(red.TranslatePoint(new Point(), root).X - 8) < 1, "first hit target has an 8 DIP inset");
            for (int i = 0; i < 3; ++i)
            {
                var lamp = (FrameworkElement)((StackPanel)lights.Child).Children[i];
                Check(Math.Abs(lamp.TranslatePoint(new Point(lamp.ActualWidth / 2, 0), root).X - (18 + 20 * i)) < 1,
                    "physical lamp center " + i);
            }
            Check(title.ColumnDefinitions.Count == 4 && Grid.GetColumn(lights) == 0 &&
                Grid.GetColumn(menu) == 1 && Grid.GetColumn(editor) == 2 &&
                lights.TranslatePoint(new Point(), title).X == 0, "leading Grid column");
            Check(group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                !b.IsEnabled && !b.IsHitTestVisible) && menu.IsEnabled && editor.Text == "Original", "isolation");
            group.Visibility = Visibility.Hidden;
            layout();
            Console.WriteLine("Hidden caption group width={0} menu left={1}", lights.ActualWidth,
                menu.TranslatePoint(new Point(), root).X);
            Check(lights.ActualWidth == 0 && menu.TranslatePoint(new Point(), root).X == 0 &&
                menu.IsEnabled && editor.Text == "Original", "hidden group releases entire Auto column");
            group.ClearValue(UIElement.VisibilityProperty);
            layout();
            Check(red.Visibility == Visibility.Visible && lights.ActualWidth > 0 &&
                title.Children.Contains(lights), "same strip returns with group");
            title.FlowDirection = FlowDirection.RightToLeft;
            layout();
            Check(Grid.GetColumn(lights) == 3 && Grid.GetColumn(editor) == 1 && Grid.GetColumn(menu) == 0 &&
                Math.Abs(lights.TranslatePoint(new Point(), root).X) < 1 &&
                Math.Abs(red.TranslatePoint(new Point(), root).X - 8) < 1, "RTL physical left and first hit target");
            title.FlowDirection = FlowDirection.LeftToRight;
            layout();
            // A theme can replace implicit styles without changing the row.
            // Keep it effective on the application's own controls only.
            var decoration = new Style(typeof(Border));
            decoration.Setters.Add(new Setter(FrameworkElement.MarginProperty, new Thickness(48, 0, 0, 0)));
            var stackTheme = new Style(typeof(StackPanel));
            stackTheme.Setters.Add(new Setter(FrameworkElement.MarginProperty, new Thickness(16, 0, 0, 0)));
            var columnTheme = new Style(typeof(ColumnDefinition));
            columnTheme.Setters.Add(new Setter(ColumnDefinition.MaxWidthProperty, 30.0));
            title.Resources[typeof(Border)] = decoration;
            title.Resources[typeof(StackPanel)] = stackTheme;
            title.Resources[typeof(ColumnDefinition)] = columnTheme;
            layout();
            Console.WriteLine("theme host={0} group={1} light={2} columnLimit={3} redLeft={4}",
                group.Margin.Left, lights.Margin.Left, ((StackPanel)lights.Child).Margin.Left,
                title.ColumnDefinitions[0].MaxWidth, red.TranslatePoint(new Point(), root).X);
            Check(group.Style == stackTheme && group.Margin.Left == 16 &&
                lights.Margin.Left == 0 && ((StackPanel)lights.Child).Margin.Left == 0 &&
                double.IsPositiveInfinity(title.ColumnDefinitions[0].MaxWidth) &&
                Math.Abs(red.TranslatePoint(new Point(), root).X - 8) < 1 && editor.Text == "Original",
                "implicit theme reaches original group without moving or clipping lights");
            title.Resources.Clear();
            layout();
            Check(group.Margin.Left == 0 && title.Children.Contains(lights), "implicit theme removed");
            Grid.SetColumn(editor, 0);
            layout();
            Check(Grid.GetColumn(editor) == 1 && title.ColumnDefinitions.Count == 4, "host column change");
            title.ColumnDefinitions.Clear();
            layout();
            Check(title.ColumnDefinitions.Count == 2 && title.ColumnDefinitions[0].Width.IsAuto, "implicit grid");
            var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357, "detach");
            Check(title.ColumnDefinitions.Count == 0 && Grid.GetColumn(editor) == 0 &&
                Grid.GetColumn(group) == 2 && menu.ReadLocalValue(Grid.ColumnProperty) == DependencyProperty.UnsetValue &&
                group.Children.Cast<Button>().All(b => b.Visibility == Visibility.Visible && b.IsHitTestVisible),
                "restored columns and actions");
            // The close button can be in a separate group from minimize and maximize.
            var separate = new StackPanel { Name = "PART_CaptionButtons", Orientation = Orientation.Horizontal,
                Visibility = Visibility.Hidden };
            var closePart = group.Children[0];
            group.Children.RemoveAt(0);
            separate.Children.Add(closePart);
            title.Children.Add(separate);
            Check(Entry.Attach(request) == 0, "split caption groups attach");
            layout();
            var splitStrip = title.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
            var splitButtons = ((StackPanel)splitStrip.Child).Children;
            Check(splitButtons[0].Visibility == Visibility.Collapsed &&
                splitButtons[1].Visibility == Visibility.Visible &&
                Math.Abs(splitButtons[1].TranslatePoint(new Point(), root).X - 8) < 1,
                "first visible command keeps the same inset");
            separate.Visibility = Visibility.Visible;
            layout();
            Check(splitButtons[0].Visibility == Visibility.Visible &&
                closePart.Visibility == Visibility.Collapsed && !closePart.IsHitTestVisible,
                "returning group restores red only");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                closePart.Visibility == Visibility.Visible && closePart.IsHitTestVisible, "split group detach");
            title.Children.Remove(separate);
            separate.Children.Clear();
            group.Children.Insert(0, closePart);
            root.Tag = 0;
            var column = new Binding("Tag") { Source = root, Mode = BindingMode.OneWay };
            menu.SetBinding(Grid.ColumnProperty, column);
            layout();
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "one-way attach");
            layout();
            Check(Grid.GetColumn(menu) == 1 && (int)root.Tag == 0 &&
                HasColumnSource(menu, column), "binding preserved");
            root.Tag = 1;
            layout();
            Check(Grid.GetColumn(menu) == 2 && (int)root.Tag == 1, "equal shifted value still updates");
            root.Tag = 2;
            layout();
            Check(Grid.GetColumn(menu) == 3 && (int)root.Tag == 2, "new source value");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                Grid.GetColumn(menu) == 2 && BindingOperations.GetBinding(menu, Grid.ColumnProperty) == column,
                "restore live column");
            menu.SetBinding(Grid.ColumnProperty, new Binding("Tag") { Source = root, Mode = BindingMode.TwoWay });
            Check(Entry.Probe(request) != 0 && (int)root.Tag == 2, "no two-way writeback");

            title.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            title.ColumnDefinitions.Add(new ColumnDefinition());
            title.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            root.Tag = 0;
            editor.Tag = 1;
            var multi = new MultiBinding { Mode = BindingMode.OneWay, Converter = new SumColumns() };
            multi.Bindings.Add(new Binding("Tag") { Source = root });
            multi.Bindings.Add(new Binding("Tag") { Source = editor, Mode = BindingMode.OneWay });
            menu.SetBinding(Grid.ColumnProperty, multi);
            layout();
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "multi attach");
            layout();
            Check(Grid.GetColumn(menu) == 2 && (int)root.Tag == 0 && (int)editor.Tag == 1 &&
                HasColumnSource(menu, multi), "multi preserved");
            root.Tag = 1;
            layout();
            Check(Grid.GetColumn(menu) == 3 && (int)root.Tag == 1 && (int)editor.Tag == 1,
                "multi update");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                Grid.GetColumn(menu) == 2 && BindingOperations.GetMultiBinding(menu, Grid.ColumnProperty) == multi,
                "restore latest multi value");
            var priority = new PriorityBinding();
            priority.Bindings.Add(new Binding("Tag") { Source = root, Mode = BindingMode.OneWay });
            priority.Bindings.Add(new Binding("Tag") { Source = editor });
            menu.SetBinding(Grid.ColumnProperty, priority);
            layout();
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "priority attach");
            layout();
            Check(Grid.GetColumn(menu) == 2 && HasColumnSource(menu, priority), "priority preserved");
            root.Tag = 0;
            layout();
            Check(Grid.GetColumn(menu) == 1 && (int)root.Tag == 0, "priority update");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                Grid.GetColumn(menu) == 0 && BindingOperations.GetPriorityBinding(menu, Grid.ColumnProperty) == priority,
                "restore latest priority value");
            menu.SetBinding(Grid.ColumnProperty, multi);
            layout();
            Check(Entry.Attach(request) == 0, "replacement attach");
            layout();
            // The application can take its property back while mounted. It can
            // also publish the same effective column as the temporary view.
            editor.Tag = 2;
            var replacement = new Binding("Tag") { Source = editor, Mode = BindingMode.OneWay };
            menu.SetBinding(Grid.ColumnProperty, replacement);
            layout();
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                BindingOperations.GetBinding(menu, Grid.ColumnProperty) == replacement && Grid.GetColumn(menu) == 2,
                "do not replace the host's newer binding");
            editor.Tag = 1;
            var unsafeFallback = new PriorityBinding();
            unsafeFallback.Bindings.Add(new Binding("Tag") { Source = root, Mode = BindingMode.OneWay });
            unsafeFallback.Bindings.Add(new Binding("Tag") { Source = editor, Mode = BindingMode.TwoWay });
            menu.SetBinding(Grid.ColumnProperty, unsafeFallback);
            Check(Entry.Probe(request) != 0 && (int)root.Tag == 0 && (int)editor.Tag == 1,
                "inactive two-way fallback rejected");
            Console.WriteLine("WPF one-way MultiBinding and PriorityBinding, source updates and writeback rejection passed");
            BindingOperations.ClearBinding(menu, Grid.ColumnProperty);
            title.ColumnDefinitions.Clear();
            root.ColumnDefinitions.Add(new ColumnDefinition());
            root.ColumnDefinitions.Add(new ColumnDefinition());
            Grid.SetColumn(title, 1);
            Check(Entry.Probe(request) != 0, "reject middle column");
            Grid.SetColumn(title, 0);
            Grid.SetColumnSpan(title, 2);
            Grid.SetRow(title, 1);
            Check(Entry.Probe(request) != 0, "reject lower row");
            Grid.SetRow(title, 0);
            title.Width = 400;
            Check(Entry.Probe(request) != 0, "reject fixed width centred title");
            title.ClearValue(FrameworkElement.WidthProperty);
            Check(Entry.Probe(request) == 0, "full-width title spans columns");
            root.Margin = new Thickness(24, 0, 0, 0);
            Check(Entry.Probe(request) != 0, "reject inset content root before attachment");
            root.ClearValue(FrameworkElement.MarginProperty);
            title.LayoutTransform = new ScaleTransform(0.75, 1);
            Check(Entry.Probe(request) != 0, "reject scaled title before attachment");
            title.ClearValue(FrameworkElement.LayoutTransformProperty);
            root.Children.Remove(title);
            root.ColumnDefinitions.Clear();
            var templateRoot = new FrameworkElementFactory(typeof(Grid));
            var barFactory = new FrameworkElementFactory(typeof(StackPanel), "PART_TitleBar");
            barFactory.SetValue(StackPanel.OrientationProperty, Orientation.Horizontal);
            barFactory.AppendChild(new FrameworkElementFactory(typeof(TextBox), "Search"));
            foreach (var command in commands)
            {
                var button = new FrameworkElementFactory(typeof(Button));
                button.SetValue(Button.CommandProperty, command);
                barFactory.AppendChild(button);
            }
            var wrap = new FrameworkElementFactory(typeof(Border), "Wrapper");
            wrap.AppendChild(barFactory);
            templateRoot.AppendChild(wrap);
            window.Template = new ControlTemplate(typeof(Window)) { VisualTree = templateRoot };
            window.ApplyTemplate();
            var bar = (StackPanel)window.Template.FindName("PART_TitleBar", window);
            Action arrange = () => {
                window.Dispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
                window.Measure(new Size(800, 480));
                window.Arrange(new Rect(0, 0, 800, 480));
                window.UpdateLayout();
            };
            arrange();
            int probe = Entry.Probe(request);
            int attach = probe == 0 ? Entry.Attach(request) : -1;
            Check(probe == 0 && attach == 0, "window template probe=" + probe + " attach=" + attach +
                " name=" + bar.Name + " templated=" + (bar.TemplatedParent == window) +
                " linked=" + window.IsAncestorOf(bar) + " children=" + bar.Children.Count);
            arrange();
            lights = bar.Children.OfType<Border>().Single(b => b.Name == "MacdowsTitleLights");
            var search = (TextBox)window.Template.FindName("Search", window);
            search.Text = "Kept";
            Check(bar.Children[0] == lights && Math.Abs(lights.TranslatePoint(new Point(), window).X) < 1,
                "template first item");
            bar.FlowDirection = FlowDirection.RightToLeft;
            arrange();
            Check(bar.Children[bar.Children.Count - 1] == lights &&
                Math.Abs(lights.TranslatePoint(new Point(), window).X) < 1, "mirrored template");
            var wrapper = (Border)window.Template.FindName("Wrapper", window);
            wrapper.HorizontalAlignment = HorizontalAlignment.Center;
            arrange();
            Check(!bar.Children.Contains(lights) && bar.Children.OfType<Button>().All(b =>
                b.Visibility == Visibility.Visible && b.IsHitTestVisible), "centred ancestor released lights=" + bar.Children.Contains(lights) +
                " parent=" + (bar.Parent == wrapper) + " alignment=" + wrapper.HorizontalAlignment +
                " states=" + string.Join(",", bar.Children.OfType<Button>().Select(b => b.Visibility + "/" + b.IsHitTestVisible)));
            wrapper.HorizontalAlignment = HorizontalAlignment.Stretch;
            arrange();
            Check(bar.Children.Contains(lights) && search.Text == "Kept", "full-width ancestor restored");
            Action<string> originalRow = why => {
                arrange();
                Check(!bar.Children.Contains(lights) && bar.Children.OfType<Button>().All(b =>
                    b.Visibility == Visibility.Visible && b.IsHitTestVisible && b.IsEnabled) &&
                    search.Text == "Kept", why);
            };
            Action<string> resumed = why => {
                arrange();
                Check(bar.Children.Contains(lights) && Math.Abs(lights.TranslatePoint(new Point(), window).X) < 1 &&
                    bar.Children.OfType<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                    !b.IsEnabled && !b.IsHitTestVisible) && search.Text == "Kept", why);
            };
            wrapper.Padding = new Thickness(24, 0, 0, 0);
            originalRow("inset wrapper restores controls and input");
            wrapper.ClearValue(Border.PaddingProperty);
            resumed("wrapper padding cleared");
            wrapper.BorderThickness = new Thickness(12, 0, 0, 0);
            originalRow("left frame border withdraws lights");
            wrapper.ClearValue(Border.BorderThicknessProperty);
            resumed("frame border cleared");
            var shift = new TranslateTransform();
            wrapper.RenderTransform = shift;
            shift.X = 60;
            originalRow("in-place ancestor translation");
            shift.X = 0;
            resumed("translation reset without resizing");
            bar.Clip = Geometry.Empty;
            originalRow("clipped title releases controls");
            bar.ClearValue(UIElement.ClipProperty);
            resumed("clip cleared without resizing");
            bar.Margin = new Thickness(18, 0, 18, 0);
            originalRow("mirrored row with nonzero margins");
            bar.ClearValue(FrameworkElement.MarginProperty);
            resumed("mirrored row restored at physical left");
            bar.Orientation = Orientation.Vertical;
            arrange();
            Check(!bar.Children.Contains(lights) && bar.Children.OfType<Button>().All(b =>
                b.Visibility == Visibility.Visible), "vertical toolbar restored");
            bar.Orientation = Orientation.Horizontal;
            arrange();
            Check(bar.Children.Contains(lights) && search.Text == "Kept", "reused title");
            Check(SendMessage(hwnd, detach, hwndOwner, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                !bar.Children.Contains(lights) && search.Text == "Kept", "template detach");
            Console.WriteLine("WPF Grid and Window template passed with edge hit target, mirrored layout, theme replacement, margin, padding, border, transform, clip, restore and input");
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { window.Close(); owner.Close(); }
    }
}
