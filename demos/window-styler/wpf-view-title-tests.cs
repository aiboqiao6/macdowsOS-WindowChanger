using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
#if !SYSTEM_MENU_HOST
using Macdows.WpfInline;
#endif

static class ViewTitleTests
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);

#if SYSTEM_MENU_HOST
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetModuleHandle(string name);

    [STAThread]
    public static int Main(string[] args)
    {
        bool stock = args.Contains("--system-menu-stock");
        if (!stock && !args.Contains("--system-menu-show")) return 2;
        return SystemMenu(!stock, stock);
    }
#else
    sealed class ActionCommand : ICommand
    {
        public bool Enabled = true;
        public int Count;
        public object Last;
        public Action OnQuery;
        public bool CanExecute(object value)
        {
            var once = OnQuery;
            OnQuery = null;
            if (once != null) once();
            return Enabled;
        }
        public void Execute(object value) { Count++; Last = value; }
        public event EventHandler CanExecuteChanged;
        public void SetEnabled(bool value)
        {
            Enabled = value;
            var changed = CanExecuteChanged;
            if (changed != null) changed(this, EventArgs.Empty);
        }
    }

    sealed class Model
    {
        public string Title { get { return "Test"; } }
        public ActionCommand CloseCommand { get; private set; }
        public ActionCommand MinimizeCommand { get; private set; }
        public ActionCommand MaximizeOrRestoreCommand { get; private set; }
        public ActionCommand ToggleThemeCommand { get; private set; }
        public Model()
        {
            CloseCommand = new ActionCommand();
            MinimizeCommand = new ActionCommand();
            MaximizeOrRestoreCommand = new ActionCommand();
            ToggleThemeCommand = new ActionCommand();
        }
    }

    sealed class Header
    {
        public readonly Grid Row = new Grid();
        public readonly StackPanel Actions = new StackPanel { Orientation = Orientation.Horizontal,
            HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Top };
        public readonly Button Theme, Feedback, Close, Min, Max;
        public int FeedbackCalls;
        public Header()
        {
            Row.ColumnDefinitions.Add(new ColumnDefinition());
            Row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var label = new TextBlock();
            label.SetBinding(TextBlock.TextProperty, "Title");
            Row.Children.Add(label);
            Grid.SetColumn(Actions, 1);
            WindowChrome.SetIsHitTestVisibleInChrome(Actions, true);
            Row.Children.Add(Actions);
            Theme = Add("ToggleThemeCommand");
            Feedback = Add(null);
            Feedback.Click += (s, e) => FeedbackCalls++;
            Min = Add("MinimizeCommand");
            Max = Add("MaximizeOrRestoreCommand");
            Close = Add("CloseCommand");
        }
        public Button Add(string path)
        {
            var b = new Button { Height = 32, Width = 46, CommandParameter = path };
            if (path != null) b.SetBinding(Button.CommandProperty, path);
            Actions.Children.Add(b);
            return b;
        }
        public Border Strip { get { return Row.Children.OfType<Border>().SingleOrDefault(); } }
        public Button Light(int i) { return (Button)((StackPanel)Strip.Child).Children[i]; }
        public bool Ready(Grid root)
        {
            return Strip != null && Strip.ActualWidth > 0 && Math.Abs(Strip.TranslatePoint(new Point(), root).X) < 1 &&
                new[] {Close, Min, Max}.All(b => !b.IsEnabled && !b.IsHitTestVisible && b.Visibility == Visibility.Collapsed) &&
                Theme.IsEnabled && Feedback.IsEnabled && Feedback.Visibility == Visibility.Visible &&
                Theme.Parent == Actions && Feedback.Parent == Actions && Grid.GetColumn(Actions) != Grid.GetColumn(Strip);
        }
        public bool Original()
        {
            return Strip == null && Row.ColumnDefinitions.Count == 2 && Grid.GetColumn(Actions) == 1 &&
                new[] {Close, Min, Max}.All(b => b.IsEnabled && b.IsHitTestVisible && b.Visibility == Visibility.Visible);
        }
    }

    static void Check(bool ok, string name)
    {
        if (!ok) throw new InvalidOperationException(name);
        Console.WriteLine("PASS " + name);
    }

    static void Pump()
    {
        Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => { }));
    }

    static void Click(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }

    [DllImport("user32.dll")] static extern IntPtr SetActiveWindow(IntPtr hwnd);
    [DllImport("user32.dll")] static extern IntPtr GetSystemMenu(IntPtr hwnd, bool reset);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);

    // The fixture's original routed command opens the OS menu on its own
    // window. Queue cancellation so USER32 can finish entering the menu
    // loop and exit normally before the next template opens a menu.
    static void OpenNativeMenu(Window window)
    {
        var hwnd = new WindowInteropHelper(window).Handle;
        var source = HwndSource.FromHwnd(hwnd);
        var menu = GetSystemMenu(hwnd, false);
        int entered = 0, shown = 0, exited = 0;
        HwndSourceHook hook = delegate(IntPtr h, int msg, IntPtr w, IntPtr l, ref bool handled)
        {
            if (h != hwnd) return IntPtr.Zero;
            if (msg == 0x211) ++entered; // WM_ENTERMENULOOP
            if (msg == 0x117) // WM_INITMENUPOPUP
            {
                if (menu != IntPtr.Zero && w == menu && (l.ToInt64() & 0xFFFF0000L) != 0) ++shown;
                PostMessage(hwnd, 0x001F, IntPtr.Zero, IntPtr.Zero); // WM_CANCELMODE
            }
            if (msg == 0x212) ++exited; // WM_EXITMENULOOP
            return IntPtr.Zero;
        };
        source.AddHook(hook);
        try
        {
            // On an inactive desktop, closing the owned dialog can leave
            // this test thread without an active recipient for SC_KEYMENU.
            SetActiveWindow(hwnd);
            // WM_SYSCOMMAND / SC_KEYMENU / Space uses the native menu route.
            SendMessage(hwnd, 0x112, new IntPtr(0xF100), new IntPtr(0x20));
            Console.WriteLine("popup enter={0} system={1} exit={2}", entered, shown, exited);
            Check(entered == 1 && shown == 1 && exited == 1, "original command opens one system popup for " +
                (window.Owner == null ? "owner" : "child"));
        }
        finally { source.RemoveHook(hook); }
    }

#endif

    sealed class SystemHeader
    {
        public readonly Grid Row = new Grid { Height = 32 };
        public readonly StackPanel Actions = new StackPanel { Orientation = Orientation.Horizontal };
        public readonly Button Menu, Close, Min, Max, Restore;
        public SystemHeader(Window window, bool single)
        {
            Row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            Row.ColumnDefinitions.Add(new ColumnDefinition());
            Row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            // Establish the host route before WPF's initial CanExecute query.
            Menu = new Button { Content = "Menu", CommandParameter = "menu", CommandTarget = window,
                Command = SystemCommands.ShowSystemMenuCommand, Width = 54 };
            WindowChrome.SetIsHitTestVisibleInChrome(Menu, true);
            Row.Children.Add(Menu);
            var text = new TextBlock { Text = "Window title" };
            Grid.SetColumn(text, 1);
            Row.Children.Add(text);
            Grid.SetColumn(Actions, 2);
            WindowChrome.SetIsHitTestVisibleInChrome(Actions, true);
            Row.Children.Add(Actions);
            if (!single)
            {
                Min = Add(SystemCommands.MinimizeWindowCommand, "min");
                Max = Add(SystemCommands.MaximizeWindowCommand, "max");
                Restore = Add(SystemCommands.RestoreWindowCommand, "restore");
                Restore.Visibility = Visibility.Collapsed;
            }
            Close = Add(SystemCommands.CloseWindowCommand, "close");
            Close.CommandTarget = window;
        }
        Button Add(RoutedCommand command, string id)
        {
            var button = new Button { Width = 40, Command = command, CommandParameter = id };
            Actions.Children.Add(button);
            return button;
        }
        public Border Strip { get { return Row.Children.OfType<Border>().SingleOrDefault(); } }
        public Button Key(int i) { return (Button)((StackPanel)Strip.Child).Children[i]; }
        public bool Mounted(Grid root)
        {
            return Strip != null && Strip.ActualWidth > 0 && Math.Abs(Strip.TranslatePoint(new Point(), root).X) < 1 &&
                Menu.Parent == Row && Menu.IsEnabled && Menu.IsHitTestVisible && Menu.Visibility == Visibility.Visible &&
                Menu.ActualWidth > 0 && Actions.Children.Cast<Button>().All(b => b.Visibility == Visibility.Collapsed &&
                    !b.IsHitTestVisible && !b.IsEnabled) && Key(0).IsEnabled &&
                Key(1).IsVisible == Key(2).IsVisible && (Min == null || Key(1).IsVisible) &&
                (Min != null || (!Key(1).IsEnabled && !Key(2).IsEnabled &&
                    Key(1).Command == null && Key(2).Command == null));
        }
        public bool Restored()
        {
            return Strip == null && Row.ColumnDefinitions.Count == 3 && Grid.GetColumn(Menu) == 0 &&
                Grid.GetColumn(Actions) == 2 && Actions.Children.Cast<Button>().All(b => b.IsHitTestVisible &&
                    b.Visibility == (b == Restore ? Visibility.Collapsed : Visibility.Visible));
        }
    }

    public static int SystemMenu(bool show, bool stock)
    {
        var app = new Application();
        var host = new Window { Width = 810, Height = 440, Title = "System menu title" };
        var root = new Grid();
        host.Content = root;
        root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        root.RowDefinitions.Add(new RowDefinition());
        var chrome = new WindowChrome { UseAeroCaptionButtons = false, CaptionHeight = 32 };
        WindowChrome.SetWindowChrome(host, chrome);
        int menus = 0, veto = 0, min = 0, max = 0, restore = 0;
        bool cancel = true;
        host.Closing += (s,e) => { if (cancel) { ++veto; e.Cancel = true; } };
        host.CommandBindings.Add(new CommandBinding(SystemCommands.ShowSystemMenuCommand, (s,e) => {
            if (Equals(e.Parameter, "menu"))
            {
                ++menus;
#if !SYSTEM_MENU_HOST
                if (!show && !stock) OpenNativeMenu(host);
#endif
            }
            e.Handled = true;
        }));
        host.CommandBindings.Add(new CommandBinding(SystemCommands.CloseWindowCommand, (s,e) => {
            if (Equals(e.Parameter, "close")) host.Close();
            e.Handled = true;
        }));
        host.CommandBindings.Add(new CommandBinding(SystemCommands.MinimizeWindowCommand, (s,e) => {
            if (Equals(e.Parameter, "min")) { ++min; host.WindowState = WindowState.Minimized; }
            e.Handled = true;
        }, (s,e) => {
            e.CanExecute = host.WindowState != WindowState.Minimized;
            e.Handled = true;
        }));
        host.CommandBindings.Add(new CommandBinding(SystemCommands.MaximizeWindowCommand, (s,e) => {
            if (Equals(e.Parameter, "max")) { ++max; host.WindowState = WindowState.Maximized; }
            e.Handled = true;
        }));
        host.CommandBindings.Add(new CommandBinding(SystemCommands.RestoreWindowCommand, (s,e) => {
            if (Equals(e.Parameter, "restore")) { ++restore; host.WindowState = WindowState.Normal; }
            e.Handled = true;
        }));
        // Publish the host bindings before constructing the menu. Otherwise
        // WPF's first CanExecute query precedes its own handler registration.
        var head = new SystemHeader(host, false);
        var bar = new UserControl { Focusable = false, Content = head.Row };
        var editor = new TextBox { Text = "original" };
        Grid.SetRow(editor, 1);
        root.Children.Add(bar);
        root.Children.Add(editor);
        if (show || stock)
        {
            cancel = false;
            var report = new System.Collections.Generic.List<string>();
#if SYSTEM_MENU_HOST
            report.Add("runtime=" + Environment.Version + " bundled=" +
                !System.IO.File.Exists(System.IO.Path.ChangeExtension(Environment.ProcessPath, ".runtimeconfig.json")) +
                " hostfxr=" + (GetModuleHandle("hostfxr.dll") != IntPtr.Zero));
#endif
            Action<string> sample = name => {
                var strip = head.Strip;
                report.Add(name + " menu=" + head.Menu.IsEnabled + " menuWidth=" + head.Menu.ActualWidth +
                    " old=" + head.Close.Visibility + "/" + head.Close.IsEnabled + "/" + head.Close.IsHitTestVisible +
                    " oldMin=" + head.Min.Visibility + " original=" + head.Restored() +
                    (strip == null ? " strip=absent" : " strip=" + strip.ActualWidth + " x=" +
                        strip.TranslatePoint(new Point(), root).X + " redEnabled=" + head.Key(0).IsEnabled +
                        " yellowVisible=" + head.Key(1).IsVisible + " greenVisible=" + head.Key(2).IsVisible +
                        " ready=" + head.Mounted(root)));
            };
            EventHandler first = null;
            first = (s,e) => {
                if (!host.IsVisible) return;
                CompositionTarget.Rendering -= first;
                sample("first");
                SetProp(new WindowInteropHelper(host).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                    new IntPtr(head.Mounted(root) ? 2 : 3));
                host.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, new Action(() => {
                    sample("idle");
                    System.IO.File.WriteAllLines("system-menu.log", report);
                    if (stock) host.Close();
                }));
            };
            CompositionTarget.Rendering += first;
            return app.Run(host);
        }
#if SYSTEM_MENU_HOST
        return 2;
    }
#else
        var owner = new Window();
        var ownerHandle = new WindowInteropHelper(owner).EnsureHandle();
        try
        {
            host.Show();
            Pump();
            var hwnd = new WindowInteropHelper(host).Handle;
            var request = hwnd.ToInt64() + "|" + ownerHandle.ToInt64() + "|258";
            head.Close.CommandTarget = owner;
            Check(Entry.Probe(request) != 0, "foreign command target rejected");
            head.Close.CommandTarget = host;
            Check(Entry.Probe(request) == 0 && Entry.Attach(request) == 0, "routed title accepted");
            Pump();
            Check(head.Mounted(root), "first physical slot and disabled original commands");
            TitleGridTest.CheckTitleAccess(hwnd, true);
            editor.Focus();
            editor.Select(1, 3);
            Click(head.Menu);
            Click(head.Key(0));
            Check(menus == 1 && veto == 1 && host.IsVisible && editor.SelectedText == "rig", "system menu parameter and close veto");
            Click(head.Key(2));
            Check(max == 1 && host.WindowState == WindowState.Maximized && head.Mounted(root), "maximize route");
            Click(head.Key(2));
            Check(restore == 1 && host.WindowState == WindowState.Normal, "separate restore route");
            Click(head.Key(1));
            Check(min == 1 && host.WindowState == WindowState.Minimized, "minimize route");
            // A theme or focus update can requery commands while iconic.
            // Restore itself need not trigger another input event.
            CommandManager.InvalidateRequerySuggested();
            Pump();
            Check(!head.Key(1).IsEnabled, "minimize unavailable while iconic");
            host.WindowState = WindowState.Normal;
            Pump();
            Check(head.Key(1).IsEnabled && head.Mounted(root), "minimize route returns without further input");
            var prior = head.Strip;
            head.Row.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(head.Mounted(root) && head.Strip == prior && editor.SelectedText == "rig", "mirror retained strip and editor selection");
            var red = head.Key(0);
            RoutedEventHandler change = (s,e) => { head.Menu.CommandTarget = owner; };
            red.Click += change;
            Click(red);
            red.Click -= change;
            Check(head.Restored() && veto == 1, "menu handoff during click cancels old close");
            head.Menu.CommandTarget = host;
            Pump();
            Check(head.Mounted(root), "menu returns to original target");
            WindowChrome.SetIsHitTestVisibleInChrome(head.Menu, false);
            Pump();
            Check(head.Restored(), "loss of menu hit testing restores original row");
            TitleGridTest.CheckTitleAccess(hwnd, false);
            WindowChrome.SetIsHitTestVisibleInChrome(head.Menu, true);
            Pump();
            Check(head.Mounted(root), "menu input restores title");
            var old = head;
            head = new SystemHeader(host, false);
            bar.Content = head.Row;
            Pump();
            if (!old.Restored() || !head.Mounted(root))
                Console.WriteLine("skin old={0} count={1} new={2} size={3} menu={4} close={5} probe={6} owner={7}",
                    old.Restored(), old.Row.ColumnDefinitions.Count, head.Strip != null,
                    head.Strip == null ? 0 : head.Strip.ActualWidth, head.Menu.IsEnabled,
                    head.Close.Visibility, Entry.Probe(request), GetProp(hwnd, "Macdows.WindowStyler.Owner.v1"));
            Check(old.Restored() && head.Mounted(root), "new skin replaces whole title without retaining originals");
            Click(head.Menu);
            Check(menus == 2, "new skin receives menu command");
            head.Restore.Command = SystemCommands.MaximizeWindowCommand;
            Pump();
            Check(head.Restored(), "duplicate system command rejected");
            head.Restore.Command = SystemCommands.RestoreWindowCommand;
            Pump();
            Check(head.Mounted(root), "distinct command group recovers");
            var titleColumn = head.Row.ColumnDefinitions[Grid.GetColumn(head.Menu) + 1];
            titleColumn.Width = GridLength.Auto;
            Pump();
            Check(head.Restored() && head.Menu.IsEnabled, "skin removed stretching title column");
            titleColumn.Width = new GridLength(1, GridUnitType.Star);
            Pump();
            Check(head.Mounted(root), "restored star column returns lights");
            head.Row.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Grid.SetColumnSpan(head.Menu, 2);
            Pump();
            Check(head.Restored() && head.Menu.IsEnabled, "mirror rejects a menu spanning two columns");
            Grid.SetColumnSpan(head.Menu, 1);
            Pump();
            Check(head.Mounted(root), "mirrored menu slot recovers without changing children");

            var child = new Window { Owner = host, ResizeMode = ResizeMode.NoResize, Width = 410, Height = 210 };
            var page = new Grid();
            page.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            page.RowDefinitions.Add(new RowDefinition());
            var dialog = new SystemHeader(child, true);
            page.Children.Add(new UserControl { Content = dialog.Row });
            child.Content = page;
            WindowChrome.SetWindowChrome(child, new WindowChrome { UseAeroCaptionButtons = false, CaptionHeight = 32 });
            int closed = 0;
            child.CommandBindings.Add(new CommandBinding(SystemCommands.CloseWindowCommand, (s,e) => {
                if (Equals(e.Parameter, "close")) { ++closed; child.Close(); }
                e.Handled = true;
            }));
            int childMenus = 0;
            child.CommandBindings.Add(new CommandBinding(SystemCommands.ShowSystemMenuCommand, (s,e) => {
                if (Equals(e.Parameter, "menu")) { ++childMenus; OpenNativeMenu(child); }
                e.Handled = true;
            }));
            child.Show();
            Pump();
            var childHwnd = new WindowInteropHelper(child).Handle;
            Check(Entry.Attach(childHwnd.ToInt64() + "|" + ownerHandle.ToInt64() + "|258") == 0, "owned single close attachment");
            Pump();
            Check(dialog.Mounted(page) && head.Mounted(root), "only red enabled in wide system menu view");
            for (int i=0; i<3; ++i)
                Check(Math.Abs(dialog.Key(i).TranslatePoint(new Point(10,0),page).X - 18 - i*20) <= 1,
                    "system menu view leading center");
            var strip = dialog.Strip;
            child.Width = 143;
            Pump();
            Check(dialog.Mounted(page) && dialog.Strip == strip && !dialog.Key(1).IsVisible &&
                !dialog.Key(2).IsVisible, "narrow menu view preserves menu and close");
            child.Width = 410;
            Pump();
            Check(dialog.Mounted(page) && dialog.Strip == strip && dialog.Key(2).IsVisible &&
                dialog.Menu.TranslatePoint(new Point(),page).X >= strip.ActualWidth,
                "wide menu view restores inert pair without covering menu");
            TitleGridTest.CheckTitleAccess(childHwnd, true);
            Click(dialog.Menu);
            Check(childMenus == 1 && menus == 2 && dialog.Mounted(page) && head.Mounted(root),
                "child system menu leaves owner and both title rows intact");
            Click(dialog.Key(0));
            Check(closed == 1 && !child.IsVisible && host.IsVisible && veto == 1 && head.Mounted(root), "child close leaves owner alone");
            var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            Check(SendMessage(hwnd, detach, ownerHandle, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                head.Restored() && editor.SelectedText == "rig", "original grid and editor restored");
            Click(head.Menu);
            Check(menus == 3, "menu remains functional after release");
            TitleGridTest.CheckTitleAccess(hwnd, false);
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { cancel = false; host.Close(); owner.Close(); }
    }

    public static int Run(bool show)
    {
        var app = new Application();
        var model = new Model();
        var root = new Grid { DataContext = new { TitleBarViewModel = model } };
        root.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        root.RowDefinitions.Add(new RowDefinition());
        var head = new Header();
        var bar = new UserControl { Content = head.Row, Focusable = false };
        bar.SetBinding(FrameworkElement.DataContextProperty, "TitleBarViewModel");
        root.Children.Add(bar);
        root.Children.Add(new TextBlock { Visibility = Visibility.Collapsed });
        var editor = new TextBox { Text = "original" };
        Grid.SetRow(editor, 1);
        root.Children.Add(editor);
        var window = new Window { Width = 800, Height = 460, Content = root, Title = "View model grid" };
        WindowChrome.SetWindowChrome(window, new WindowChrome { CaptionHeight = 32, UseAeroCaptionButtons = false });
        if (show)
        {
            var log = new System.Collections.Generic.List<string>();
            Action<string> record = phase => {
                var hwnd = new WindowInteropHelper(window).Handle;
                log.Add(phase + " owner=" + GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") +
                    " pending=" + GetProp(hwnd, "Macdows.WindowStyler.PendingShow.v1") +
                    " request=" + GetProp(hwnd, "Macdows.WindowStyler.Request.v1") +
                    " strip=" + (head.Strip == null ? "-" : head.Strip.ActualWidth.ToString()) +
                    " bar=" + bar.ActualWidth + " title=" + head.Row.ActualWidth +
                    " cmd=" + (head.Close.Command != null) + " original=" + head.Close.Visibility +
                    " ready=" + head.Ready(root));
            };
            window.SourceInitialized += (s,e) => record("source");
            EventHandler layout = null;
            layout = (s,e) => {
                record("layout");
                if (log.Count >= 7) window.LayoutUpdated -= layout;
            };
            window.LayoutUpdated += layout;
            window.Loaded += (s,e) => record("loaded");
            EventHandler first = null;
            first = (s,e) => {
                if (!window.IsVisible) return;
                CompositionTarget.Rendering -= first;
                window.LayoutUpdated -= layout;
                SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                    new IntPtr(head.Ready(root) ? 2 : 3));
                record("render");
                System.IO.File.WriteAllLines(AppDomain.CurrentDomain.BaseDirectory + "view-first.log", log);
            };
            CompositionTarget.Rendering += first;
            return app.Run(window);
        }
        var owner = new Window();
        var ownerHandle = new WindowInteropHelper(owner).EnsureHandle();
        window.Owner = owner;
        try
        {
            window.Show();
            Pump();
            var hwnd = new WindowInteropHelper(window).Handle;
            var request = hwnd.ToInt64() + "|" + ownerHandle.ToInt64() + "|258";
            Check(Entry.Probe(request) == 0, "view-model supported");
            int attached = Entry.Attach(request);
            Check(attached == 0, "view-model attach " + attached);
            Pump();
            Check(head.Ready(root), "leftmost title insertion and original suppression");
            TitleGridTest.CheckTitleAccess(hwnd, true);
            Click(head.Light(0));
            Click(head.Light(1));
            Click(head.Light(2));
            Click(head.Theme);
            Click(head.Feedback);
            Check(model.CloseCommand.Count == 1 && model.MinimizeCommand.Count == 1 &&
                model.MaximizeOrRestoreCommand.Count == 1 && model.ToggleThemeCommand.Count == 1 &&
                head.FeedbackCalls == 1 && Equals(model.CloseCommand.Last, "CloseCommand"), "commands, theme and feedback");
            var next = new Model();
            var light = head.Light(0);
            RoutedEventHandler query = (s, e) => {
                model.CloseCommand.OnQuery = () => head.Row.DataContext = next;
            };
            light.Click += query;
            Click(light);
            light.Click -= query;
            Check(model.CloseCommand.OnQuery == null && model.CloseCommand.Count == 1 &&
                next.CloseCommand.Count == 0, "CanExecute changing the model cancels the pending close");
            head.Row.ClearValue(FrameworkElement.DataContextProperty);
            Pump();
            model.MinimizeCommand.SetEnabled(false);
            Check(!head.Light(1).IsEnabled && head.Light(0).IsEnabled, "command capability");
            model.MinimizeCommand.SetEnabled(true);
            editor.Select(1, 3);
            head.Row.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(head.Ready(root) && editor.SelectedText == "rig", "mirror and input selection");
            var previous = model;
            model = new Model();
            root.DataContext = new { TitleBarViewModel = model };
            Pump();
            Check(head.Ready(root), "context refreshed");
            Click(head.Light(2));
            Check(model.MaximizeOrRestoreCommand.Count == 1 && previous.MaximizeOrRestoreCommand.Count == 1, "new command identity");
            var extra = head.Add("CloseCommand");
            Pump();
            Check(head.Original() && extra.IsEnabled, "duplicate role rejection");
            head.Actions.Children.Remove(extra);
            Pump();
            Check(head.Ready(root), "group recovery");
            WindowChrome.SetIsHitTestVisibleInChrome(head.Actions, false);
            Pump();
            Check(head.Original(), "withdraw on style change");
            WindowChrome.SetIsHitTestVisibleInChrome(head.Actions, true);
            Pump();
            Check(head.Ready(root), "restore hit-enabled actions");
            var prior = head;
            head = new Header();
            bar.Content = head.Row;
            Pump();
            Check(prior.Original() && head.Ready(root), "whole title replacement");
            var detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            Check(SendMessage(hwnd, detach, ownerHandle, IntPtr.Zero).ToInt32() == 0x4D414357 &&
                head.Original() && editor.SelectedText == "rig", "release");
            return 0;
        }
        catch (Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { window.Close(); owner.Close(); }
    }
#endif
}
