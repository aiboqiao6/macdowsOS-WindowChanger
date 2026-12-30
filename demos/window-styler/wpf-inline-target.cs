using System;
using System.Runtime.InteropServices;
using System.Linq;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;

public sealed class WpfInlineTarget : Window
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool SetProp(IntPtr h, string s, IntPtr v);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr GetProp(IntPtr h, string s);

    [StructLayout(LayoutKind.Sequential)]
    struct WindowPosition
    {
        public IntPtr Window, InsertAfter;
        public int X, Y, Width, Height;
        public uint Flags;
    }
    bool recordedShow;

    readonly Grid root = new Grid();
    readonly CheckBox captionPolicy = new CheckBox();
    DockPanel title;
    StackPanel captionGroup;
    Button[] controls;
    Button menu;
    Window otherCommandTarget;
    Border priorLights;
    int menuClicks, firstRender;
    bool commandSwapped, blockMaximize;
    int disabledCloseCheck;
    int menuTargetMode, pairedRestoreMode;
    int routedCommands;

    readonly bool closeOnly;

    WpfInlineTarget(bool closeOnly = false)
    {
        this.closeOnly = closeOnly;
        Title = closeOnly ? "WPF owned title dialog" : "WPF framework inline compatibility target";
        Width = closeOnly ? 520 : 920;
        Height = closeOnly ? 300 : 600;
        if (closeOnly)
        {
            ResizeMode = ResizeMode.NoResize;
            ShowInTaskbar = false;
            WindowStartupLocation = WindowStartupLocation.CenterOwner;
        }
        WindowStyle = WindowStyle.None;
        Background = new SolidColorBrush(Color.FromRgb(32, 32, 32));
        root.RowDefinitions.Add(new RowDefinition { Height = new GridLength(40) });
        root.RowDefinitions.Add(new RowDefinition());
        AddHeader();
        StateChanged += (sender, args) => UpdateGreenCommand();
        var body = new TextBlock {
            Text = "Original client content", Foreground = Brushes.White,
            Margin = new Thickness(24), FontSize = 22
        };
        Grid.SetRow(body, 1);
        root.Children.Add(body);
        Content = root;
        ObserveStartup(this);
    }

    void AddHeader()
    {
        title = new DockPanel {
            Name = "PART_TitleBar", Background = new SolidColorBrush(Color.FromRgb(45, 45, 45))
        };
        var commands = new[] {
            SystemCommands.CloseWindowCommand, SystemCommands.MaximizeWindowCommand, SystemCommands.MinimizeWindowCommand
        };
        var commandTarget = new TextBlock {
            Text = "Original WPF title content", Foreground = Brushes.White,
            VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(12, 0, 0, 0)
        };
        foreach (var command in commands.Concat(new[] { SystemCommands.RestoreWindowCommand }))
            commandTarget.CommandBindings.Add(new CommandBinding(command, ExecuteTitleCommand,
                (sender, args) => {
                    bool matchedParameter = args.Command == args.Parameter ||
                        (pairedRestoreMode == 2 && args.Command == SystemCommands.RestoreWindowCommand &&
                         args.Parameter == SystemCommands.MaximizeWindowCommand);
                    args.CanExecute = matchedParameter &&
                        (args.Command != SystemCommands.MaximizeWindowCommand || !blockMaximize);
                    args.Handled = true;
                }));

        string[] labels = { "×", "□", "_" };
        controls = new Button[closeOnly ? 1 : commands.Length];
        for (int i = 0; i < controls.Length; ++i)
        {
            controls[i] = new Button {
                Command = commands[i], CommandParameter = commands[i], CommandTarget = commandTarget,
                Content = labels[i], Width = 44
            };
            DockPanel.SetDock(controls[i], Dock.Right);
            title.Children.Add(controls[i]);
        }
        UpdateGreenCommand();
        menu = new Button {
            Content = "Menu", CommandTarget = commandTarget,
            CommandParameter = SystemCommands.CloseWindowCommand
        };
        menu.Click += (sender, args) => ++menuClicks;
        DockPanel.SetDock(menu, Dock.Right);
        title.Children.Add(menu);
        title.Children.Add(commandTarget);

        root.Children.Add(title);
    }

    void UpdateGreenCommand()
    {
        if (closeOnly)
            return;
        var command = WindowState == WindowState.Maximized && pairedRestoreMode == 0
            ? SystemCommands.RestoreWindowCommand : SystemCommands.MaximizeWindowCommand;
        controls[1].CommandParameter = command;
        controls[1].Command = command;
    }

    void ExecuteTitleCommand(object sender, ExecutedRoutedEventArgs args)
    {
        if (args.Command == SystemCommands.MaximizeWindowCommand)
        {
            routedCommands |= 1;
            SystemCommands.MaximizeWindow(this);
        }
        else if (args.Command == SystemCommands.RestoreWindowCommand)
        {
            routedCommands |= 2;
            SystemCommands.RestoreWindow(this);
        }
        else if (args.Command == SystemCommands.MinimizeWindowCommand)
        {
            routedCommands |= 4;
            SystemCommands.MinimizeWindow(this);
        }
        else
        {
            if (disabledCloseCheck != 0)
            {
                disabledCloseCheck = 3;
                return;
            }
            if (closeOnly && Owner != null && args.Command == SystemCommands.CloseWindowCommand &&
                args.Parameter == SystemCommands.CloseWindowCommand)
                SetProp(new WindowInteropHelper(Owner).Handle, "WindowChanger.WpfFixture.DialogCloseCommand",
                        new WindowInteropHelper(this).Handle);
            SystemCommands.CloseWindow(this);
        }
    }

    void CheckFirstRender(object sender, EventArgs e)
    {
        CompositionTarget.Rendering -= CheckFirstRender;
        var lights = title.Children[0] as Border;
        if (title.Name == "PageTools")
        {
            firstRender = !title.Children.OfType<Border>().Any(item => item.Name == "MacdowsTitleLights") &&
                          controls.All(item => item.IsVisible && item.IsEnabled && item.IsHitTestVisible) ? 1 : -1;
            priorLights = null;
            return;
        }
        bool originalsSuppressed = commandSwapped
            ? !menu.IsVisible && !menu.IsEnabled && !menu.IsHitTestVisible &&
              controls[0].IsVisible && controls[0].IsEnabled && controls[0].IsHitTestVisible &&
              !controls[1].IsVisible && !controls[2].IsVisible
            : !controls[0].IsVisible && !controls[0].IsEnabled &&
              (ResizeMode == ResizeMode.NoResize
                  ? controls.Length == 1 || (!title.Children.Contains(controls[1]) && !title.Children.Contains(controls[2]))
                  : !controls[1].IsVisible && !controls[1].IsEnabled && !controls[2].IsVisible && !controls[2].IsEnabled);
        var strip = lights == null ? null : lights.Child as StackPanel;
        bool restricted = captionGroup != null && !captionGroup.IsEnabled;
        bool availability = restricted ? strip != null && strip.Children.Cast<UIElement>().All(item => !item.IsEnabled)
            : strip != null && strip.Children.Count == 3 && strip.Children[0].IsEnabled &&
                            strip.Children[1].IsEnabled == (ResizeMode != ResizeMode.NoResize) &&
                            strip.Children[2].IsEnabled == (ResizeMode == ResizeMode.CanResize);
        // Read the arranged bounds in the unmirrored root only for verification.
        bool left = lights != null && lights.IsVisible && lights.IsArrangeValid &&
                    Math.Abs(lights.TransformToAncestor(root).TransformBounds(new Rect(lights.RenderSize)).Left) < 1;
        firstRender = left && lights.Name == "MacdowsTitleLights" &&
                      (priorLights == null || lights == priorLights) && lights.ActualWidth > 0 &&
                      originalsSuppressed && availability &&
                      (menuTargetMode == 0 || (menuTargetMode == 1
                          ? !menu.IsVisible && !menu.IsEnabled && !menu.IsHitTestVisible
                          : menu.IsVisible && menu.IsEnabled && menu.IsHitTestVisible)) ? 1 : -1;
        priorLights = null;
    }

    void ObserveNextRender()
    {
        firstRender = 0;
        CompositionTarget.Rendering -= CheckFirstRender;
        CompositionTarget.Rendering += CheckFirstRender;
    }

    void BindCaptionPolicy(DependencyProperty property)
    {
        controls[0].SetBinding(property, new Binding(property.Name) {
            Source = captionPolicy, Mode = BindingMode.TwoWay,
            UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged
        });
        menu.SetBinding(property, new Binding(property.Name) {
            Source = captionPolicy, Mode = BindingMode.OneWay
        });
    }

    StackPanel LightStrip()
    {
        var group = title.Children.OfType<Border>().FirstOrDefault(b => b.Name == "MacdowsTitleLights");
        return group == null ? null : group.Child as StackPanel;
    }

    bool InvokeCloseLight()
    {
        var strip = LightStrip();
        if (strip == null || strip.Children.Count != 3)
            return false;
        var button = strip.Children[0] as Button;
        if (button == null || !button.IsVisible || !button.IsEnabled)
            return false;
        var invoke = new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke) as IInvokeProvider;
        if (invoke == null)
            return false;
        invoke.Invoke();
        return true;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern uint RegisterWindowMessage(string name);
    static readonly uint GeometryMessage = RegisterWindowMessage("Macdows.Test.TitleGeometry.v1");

    int FixtureGeometry(int id, int index)
    {
        var strip = LightStrip();
        var lights = strip == null ? null : strip.Parent as Border;
        if (lights == null || !lights.IsVisible || !IsAncestorOf(lights))
            return -1;
        if (id == 16 || id == 17)
        {
            if (index < 0 || index >= strip.Children.Count)
                return -1;
            var button = (Button)strip.Children[index];
            var center = button.PointToScreen(new Point(button.ActualWidth / 2, button.ActualHeight / 2));
            return (int)Math.Round(id == 16 ? center.X : center.Y);
        }
        var scale = PresentationSource.FromVisual(this).CompositionTarget.TransformToDevice;
        var bounds = lights.TransformToAncestor(this).TransformBounds(new Rect(lights.RenderSize));
        if (id == 7) return (int)Math.Round(bounds.Left * scale.M11);
        if (id == 8) return (int)Math.Round(bounds.Top * scale.M22);
        if (id == 11) return (int)Math.Round(title.Children[title.Children.Count - 1].TranslatePoint(new Point(), this).X * scale.M11);
        return -1;
    }

    IntPtr FixtureMessage(IntPtr hwnd, int message, IntPtr w, IntPtr l, ref bool handled)
    {
        if (unchecked((uint)message) == GeometryMessage)
        {
            handled = true;
            return new IntPtr(FixtureGeometry(w.ToInt32(), l.ToInt32()));
        }
        switch (message)
        {
            case 0x0046: // WM_WINDOWPOSCHANGING
                if (!recordedShow && l != IntPtr.Zero &&
                    (((WindowPosition)Marshal.PtrToStructure(l, typeof(WindowPosition))).Flags & 0x0040) != 0)
                {
                    recordedShow = true;
                    bool prepared = GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") != IntPtr.Zero;
                    SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstShow", new IntPtr(prepared ? 2 : 3));
                    var request = GetProp(hwnd, "Macdows.WindowStyler.Request.v1");
                    if (request != IntPtr.Zero)
                        SetProp(hwnd, "WindowChanger.WpfFixture.RequestAtShow", request);
                }
                return IntPtr.Zero;
            case 0x8042:
                foreach (var button in controls)
                {
                    button.Visibility = w.ToInt64() == 2 ? Visibility.Collapsed : Visibility.Visible;
                    button.IsEnabled = w.ToInt64() != 2;
                    button.IsHitTestVisible = w.ToInt64() != 2;
                }
                break;
            case 0x8051:
                handled = true;
                return new IntPtr(closeOnly && InvokeCloseLight() ? 1 : 0);
            case 0x8050:
                if (closeOnly || OwnedWindows.Count != 0)
                    return IntPtr.Zero;
                Dispatcher.BeginInvoke(new Action(() => new WpfInlineTarget(true) { Owner = this }.ShowDialog()));
                break;
            case 0x8043:
                handled = true;
                if (w.ToInt32() == 2)
                    return new IntPtr(title.HorizontalAlignment == HorizontalAlignment.Center ? 1 : 0);
                if (w != IntPtr.Zero)
                    return new IntPtr(controls[0].IsVisible && controls[0].IsEnabled && controls[0].IsHitTestVisible &&
                        !title.Children.OfType<Border>().Any(b => b.Name == "MacdowsTitleLights") ? 1 : 0);
                return new IntPtr((controls[0].IsEnabled ? 1 : 0) | (controls[0].IsHitTestVisible ? 2 : 0));
            case 0x8044:
                root.Children.Remove(title);
                AddHeader();
                ObserveNextRender();
                break;
            case 0x8045:
                if (menu.IsVisible && menu.IsEnabled)
                    menu.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                handled = true;
                return new IntPtr(menuClicks);
            case 0x8046:
                title.FlowDirection = w.ToInt64() == 0 ? FlowDirection.LeftToRight : FlowDirection.RightToLeft;
                break;
            case 0x8047:
                handled = true;
                return new IntPtr(firstRender);
            case 0x8048:
                commandSwapped = w.ToInt64() != 0;
                controls[0].Command = commandSwapped ? null : SystemCommands.CloseWindowCommand;
                menu.Command = commandSwapped ? SystemCommands.CloseWindowCommand : null;
                ObserveNextRender();
                break;
            case 0x8049:
                priorLights = title.Children[0] as Border;
                if (w.ToInt64() == 1)
                {
                    ResizeMode = ResizeMode.NoResize;
                    title.Children.Remove(controls[1]);
                    title.Children.Remove(controls[2]);
                }
                else
                {
                    ResizeMode = ResizeMode.CanResize;
                    int close = title.Children.IndexOf(controls[0]);
                    title.Children.Insert(close + 1, controls[1]);
                    title.Children.Insert(close + 2, controls[2]);
                }
                ObserveNextRender();
                break;
            case 0x804A:
                blockMaximize = w != IntPtr.Zero;
                CommandManager.InvalidateRequerySuggested();
                break;
            case 0x804B:
                handled = true;
                return new IntPtr(routedCommands);
            case 0x804C:
                menuTargetMode = w.ToInt32();
                if (menuTargetMode == 1)
                    menu.Command = SystemCommands.CloseWindowCommand;
                else if (menuTargetMode == 2)
                {
                    otherCommandTarget = new Window();
                    otherCommandTarget.CommandBindings.Add(new CommandBinding(SystemCommands.CloseWindowCommand,
                        (sender, args) => otherCommandTarget.Close(), (sender, args) => {
                            args.CanExecute = true;
                            args.Handled = true;
                        }));
                    menu.CommandTarget = otherCommandTarget;
                }
                else
                {
                    menu.Command = null;
                    menu.CommandTarget = controls[0].CommandTarget;
                    if (otherCommandTarget != null)
                        otherCommandTarget.Close();
                    otherCommandTarget = null;
                }
                ObserveNextRender();
                break;
            case 0x804F:
                // Refresh the existing items in place, without changing child order.
                priorLights = title.Children[0] as Border;
                if (w.ToInt32() == 1)
                {
                    foreach (UIElement item in title.Children)
                        if (item != title.Children[title.Children.Count - 1])
                            DockPanel.SetDock(item, Dock.Right);
                }
                else if (w.ToInt32() == 2)
                {
                    title.FlowDirection = FlowDirection.RightToLeft;
                    foreach (var item in title.Children.OfType<Border>())
                        item.ClearValue(DockPanel.DockProperty);
                }
                else if (w.ToInt32() == 3)
                {
                    foreach (var item in title.Children.OfType<Border>())
                        item.Visibility = Visibility.Collapsed;
                }
                else if (w.ToInt32() == 6)
                {
                    captionGroup = new StackPanel { Name = "PART_CaptionButtons", Orientation = Orientation.Horizontal };
                    DockPanel.SetDock(captionGroup, Dock.Right);
                    foreach (var control in controls)
                    {
                        title.Children.Remove(control);
                        captionGroup.Children.Add(control);
                    }
                    title.Children.Insert(1, captionGroup);
                }
                else if (w.ToInt32() == 7 || w.ToInt32() == 8)
                {
                    captionGroup.IsEnabled = w.ToInt32() == 8;
                }
                else if (w.ToInt32() == 9)
                {
                    var old = controls[0];
                    controls[0] = new Button { Command = old.Command, CommandParameter = old.CommandParameter,
                        CommandTarget = old.CommandTarget, Content = old.Content, Width = old.Width };
                    captionGroup.Children.Remove(old);
                    captionGroup.Children.Insert(0, controls[0]);
                }
                else if (w.ToInt32() == 10)
                {
                    title.Children.Remove(captionGroup);
                    foreach (var control in controls)
                    {
                        captionGroup.Children.Remove(control);
                        title.Children.Insert(1, control);
                    }
                    captionGroup = null;
                }
                else if (w.ToInt32() == 11)
                {
                    title.HorizontalAlignment = HorizontalAlignment.Center;
                }
                else
                {
                    // Changing the panel's role alone need not trigger WPF layout.
                    title.Name = w.ToInt32() == 4 ? "PageTools" : "PART_TitleBar";
                }
                ObserveNextRender();
                break;
            case 0x804E:
                switch (w.ToInt32())
                {
                    case 1:
                        BindCaptionPolicy(IsEnabledProperty);
                        BindCaptionPolicy(VisibilityProperty);
                        break;
                    case 2:
                    case 3:
                        captionPolicy.IsEnabled = w.ToInt32() == 3;
                        break;
                    case 5:
                    {
                        handled = true;
                        var strip = LightStrip();
                        if (strip == null || strip.Children.Count != 3 || !strip.IsVisible ||
                            !strip.Children[1].IsEnabled || !strip.Children[2].IsEnabled)
                            return IntPtr.Zero;
                        return new IntPtr(strip.Children[0].IsEnabled ? 2 : 1);
                    }
                    case 6:
                    case 7:
                        disabledCloseCheck = 0;
                        controls[0].IsEnabled = w.ToInt32() == 7;
                        break;
                    case 8:
                        // The original already reads false under suppression, so
                        // this write need not produce an IsEnabledChanged event.
                        controls[0].IsEnabled = false;
                        disabledCloseCheck = 1;
                        InvokeCloseLight();
                        Dispatcher.BeginInvoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle,
                            new Action(() => { if (disabledCloseCheck == 1) disabledCloseCheck = 2; }));
                        break;
                    case 9:
                        handled = true;
                        return new IntPtr(disabledCloseCheck);
                    case 4:
                        foreach (var property in new[] { IsEnabledProperty, VisibilityProperty })
                        {
                            BindingOperations.ClearBinding(controls[0], property);
                            BindingOperations.ClearBinding(menu, property);
                        }
                        captionPolicy.IsEnabled = true;
                        captionPolicy.Visibility = Visibility.Visible;
                        break;
                    default:
                        handled = true;
                        return new IntPtr((captionPolicy.IsEnabled ? 1 : 0) | (menu.IsEnabled ? 2 : 0) |
                            (controls[0].IsEnabled ? 4 : 0) | (controls[0].Visibility == Visibility.Collapsed ? 8 : 0) |
                            (captionPolicy.Visibility == Visibility.Visible ? 16 : 0) |
                            (menu.Visibility == Visibility.Visible ? 32 : 0));
                }
                break;
            case 0x804D:
                pairedRestoreMode = w.ToInt32();
                if (pairedRestoreMode == 1)
                    routedCommands = 0;
                UpdateGreenCommand();
                CommandManager.InvalidateRequerySuggested();
                break;
            default:
                return IntPtr.Zero;
        }
        handled = true;
        return new IntPtr(1);
    }

    void RecordStartupTitle(object sender, EventArgs e)
    {
        if (!IsVisible)
            return;
        CompositionTarget.Rendering -= RecordStartupTitle;
        var hwnd = new WindowInteropHelper(this).Handle;
        var lights = title.Children[0] as Border;
        var group = lights == null ? null : lights.Child as StackPanel;
        bool ready = lights != null && lights.Name == "MacdowsTitleLights" && lights.IsVisible &&
            lights.IsArrangeValid && lights.ActualWidth > 0 && group != null && group.Children.Count == 3 &&
            (!closeOnly || (group.Children[0].IsEnabled && !group.Children[1].IsEnabled && !group.Children[2].IsEnabled)) &&
            Math.Abs(lights.TransformToAncestor(root).TransformBounds(new Rect(lights.RenderSize)).Left) < 1 &&
            controls.All(button => button.Visibility == Visibility.Collapsed && !button.IsEnabled &&
                                   !button.IsHitTestVisible) && menu.IsVisible && menu.IsEnabled && menu.IsHitTestVisible;
        // Preserve the first render's actual owner. A subsequent attach cannot
        // turn an original frame into a successful startup observation.
        var owner = GetProp(hwnd, "Macdows.WindowStyler.Owner.v1");
        if (owner != IntPtr.Zero)
            SetProp(hwnd, "WindowChanger.WpfFixture.FirstOwner", owner);
        SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(ready ? 2 : 3));
    }

    static void ObserveStartup(WpfInlineTarget window)
    {
        window.SourceInitialized += (s, e) =>
        {
            var hwnd = new WindowInteropHelper(window).Handle;
            if (window.Owner != null)
            {
                var parent = new WindowInteropHelper(window.Owner).Handle;
                var watch = GetProp(parent, "Macdows.WindowStyler.Wpf.AwaitingDialog.v1");
                if (watch != IntPtr.Zero)
                    SetProp(hwnd, "WindowChanger.WpfFixture.OwnerWatch", watch);
            }
            var pending = GetProp(hwnd, "Macdows.WindowStyler.PendingShow.v1") != IntPtr.Zero;
            var requested = GetProp(hwnd, "Macdows.WindowStyler.Request.v1") != IntPtr.Zero;
            SetProp(hwnd, "WindowChanger.WpfFixture.SourceState", new IntPtr(pending ? 3 : requested ? 2 : 1));
            HwndSource.FromHwnd(hwnd).AddHook(window.FixtureMessage);
            CompositionTarget.Rendering += window.RecordStartupTitle;
        };
        window.Loaded += (s, e) =>
        {
            var hwnd = new WindowInteropHelper(window).Handle;
            SetProp(hwnd, "Macdows.WindowStyler.Sample", new IntPtr(1));
            EventHandler rendered = null;
            rendered = (sender, args) =>
            {
                CompositionTarget.Rendering -= rendered;
                SetProp(hwnd, "Macdows.WindowStyler.Sample.PaintCount", new IntPtr(1));
            };
            CompositionTarget.Rendering += rendered;
        };
    }

    // Variants of the writable Grid contract. Exercise the published
    // adapter without linking it into the sample or calling Attach directly.
    static Window LeadingWindow(Window owner, string log, bool dock, bool decorated, bool nested)
    {
        bool child = owner != null;
        var window = new Window { WindowStyle = WindowStyle.None, Width = child ? 540 : 840,
            Height = child ? 240 : 500, ResizeMode = child ? ResizeMode.NoResize : ResizeMode.CanResize,
            Title = child ? "Leading column dialog" : "Leading navigation" };
        if (child) window.Owner = owner;
        var grid = new Grid();
        grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(40) });
        grid.RowDefinitions.Add(new RowDefinition());
        var row = new Grid { Name = "PART_TitleBar" };
        var edge = new ColumnDefinition { Width = GridLength.Auto };
        row.ColumnDefinitions.Add(edge);
        row.ColumnDefinitions.Add(new ColumnDefinition());
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Panel navigation = (decorated ? child : dock) ? (Panel)new DockPanel() :
            new StackPanel { Orientation = Orientation.Horizontal };
        var back = new Button { Content = "Back" };
        navigation.Children.Add(back);
        var inner = decorated ? new Border { Child = navigation } : null;
        var skin = decorated ? new Border { Child = inner } : null;
        var band = new Grid();
        var tools = new Button { Content = "Tools" };
        if (nested)
        {
            skin.Child = band;
            band.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            band.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            Grid.SetColumn(tools, 1);
            band.Children.Add(tools);
            band.Children.Add(inner);
        }
        if (decorated) row.Children.Add(skin);
        else if (!child || dock) row.Children.Add(navigation);
        var editor = new TextBox { Text = "Original editor" };
        grid.Tag = 1;
        var live = editor.SetBinding(Grid.ColumnProperty, new Binding("Tag") {
            Source = grid, Mode = BindingMode.TwoWay, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
        editor.Select(1, 3);
        row.Children.Add(editor);
        var commands = new StackPanel { Name = "PART_CaptionButtons", Orientation = Orientation.Horizontal };
        Grid.SetColumn(commands, 2);
        row.Children.Add(commands);
        foreach (var command in new[] { SystemCommands.CloseWindowCommand, SystemCommands.MinimizeWindowCommand,
                                       SystemCommands.MaximizeWindowCommand })
        {
            if (child && command != SystemCommands.CloseWindowCommand) continue;
            commands.Children.Add(new Button { Command = command, CommandTarget = window, Content = command.Name });
            window.CommandBindings.Add(new CommandBinding(command, (s,e) => e.Handled = true));
        }
        grid.Children.Add(row);
        window.Content = grid;
        Panel host = child && !dock && !decorated ? (Panel)row : navigation;
        int phase = 0;
        var kind = child ? "child" : "root";
        EventHandler frame = null;
        frame = (sender, args) => {
            if (!window.IsVisible) return;
            CompositionTarget.Rendering -= frame;
            var hwnd = new WindowInteropHelper(window).Handle;
            var holder = host.Children.Count == 0 ? null : host.Children[0] as Border;
            var lights = holder == null ? null : holder.Child as StackPanel;
            bool expected = phase != 1;
            bool intact = row.ColumnDefinitions.Count == 3 && row.ColumnDefinitions[0] == edge &&
                editor.GetBindingExpression(Grid.ColumnProperty) == live && editor.Parent == row &&
                editor.SelectionLength == 3 && Grid.GetColumn(editor) == 1 && (int)grid.Tag == 1 &&
                ((child && !dock && !decorated) || (back.Parent == navigation && back.IsEnabled)) &&
                (!decorated || (navigation.Parent == inner && skin.Parent == row && (nested ?
                    inner.Parent == band && band.Parent == skin && tools.Parent == band && tools.IsEnabled &&
                    Grid.GetColumn(tools) == 1 : inner.Parent == skin)));
            bool suppressed = commands.Children.Cast<Button>().All(b => !b.IsEnabled && !b.IsHitTestVisible &&
                b.Visibility == Visibility.Collapsed);
            bool restored = commands.Children.Cast<Button>().All(b => b.IsEnabled && b.IsHitTestVisible &&
                b.Visibility == Visibility.Visible);
            double left = lights == null ? -1 : lights.Children[0].TranslatePoint(new Point(), grid).X;
            bool ready = intact && GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") != IntPtr.Zero &&
                (expected ? suppressed && lights != null && lights.IsVisible && lights.IsArrangeValid &&
                    lights.Children[0].IsEnabled && Math.Abs(left) < 1 &&
                    lights.Children.Cast<UIElement>().All(x => x.IsVisible) &&
                    (!child || lights.Children.Cast<Button>().Skip(1).All(x => !x.IsEnabled && x.Command == null))
                    : restored && holder == null);
            if (decorated && expected && ready)
            {
                var red = (FrameworkElement)lights.Children[0];
                foreach (var item in nested ? new FrameworkElement[] { red, back, tools } : new FrameworkElement[] { red, back })
                {
                    var center = new Point(item.ActualWidth / 2, item.ActualHeight / 2);
                    var hit = grid.InputHitTest(item.TranslatePoint(center, grid)) as DependencyObject;
                    ready &= hit != null && (hit == item || item.IsAncestorOf(hit));
                }
            }
            int visible = lights == null ? 0 : lights.Children.Cast<UIElement>().Count(x => x.IsVisible);
            System.IO.File.AppendAllText(log, string.Format("{0} frame={1} left={2} suppressed={3} intact={4} lights={5} valid={6}\r\n",
                kind, phase, left, suppressed, intact, visible, ready));
            if (phase == 0) SetProp(hwnd, "Macdows.WindowStyler.Sample.FirstVisiblePaint", new IntPtr(ready ? 2 : 3));
            if (phase++ >= (decorated ? 3 : 2))
            {
                if (!child) window.Dispatcher.BeginInvoke(new Action(() => LeadingWindow(window, log, dock, decorated, nested).Show()));
                return;
            }
            window.Dispatcher.BeginInvoke(new Action(() => {
                CompositionTarget.Rendering += frame;
                if (nested && phase == 3)
                {
                    band.ColumnDefinitions.RemoveAt(0);
                    band.ColumnDefinitions.Insert(0, new ColumnDefinition { Width = GridLength.Auto });
                }
                else if (nested) band.Opacity = phase == 1 ? 0 : 1;
                else if (decorated && phase == 3)
                {
                    skin.Child = null;
                    inner.Child = null;
                    inner = new Border { Child = navigation };
                    skin.Child = inner;
                }
                else if (decorated && child) inner.Padding = new Thickness(phase == 1 ? 18 : 0, 0, 0, 0);
                else if (decorated) skin.Opacity = phase == 1 ? 0 : 1;
                else if (child) edge.MaxWidth = phase == 1 ? 10 : double.PositiveInfinity;
                else navigation.Opacity = phase == 1 ? 0 : 1;
            }));
        };
        window.SourceInitialized += (sender, args) => CompositionTarget.Rendering += frame;
        window.Closing += (sender, args) => {
            bool plain = row.ColumnDefinitions.Count == 3 && editor.GetBindingExpression(Grid.ColumnProperty) == live &&
                commands.Children.Cast<Button>().All(b => b.IsEnabled && b.IsHitTestVisible && b.Visibility == Visibility.Visible) &&
                !host.Children.OfType<Border>().Any(b => b.Name == "MacdowsTitleLights");
            System.IO.File.AppendAllText(log, kind + " restored=" + plain + Environment.NewLine);
        };
        return window;
    }

    [STAThread]
    public static void Main(string[] args)
    {
        var app = new Application();
        app.Run(args.Length == 2 && (args[0] == "--leading-write" || args[0] == "--leading-dock" ||
            args[0] == "--leading-border" || args[0] == "--leading-grid")
            ? LeadingWindow(null, args[1], args[0] == "--leading-dock", args[0] == "--leading-border" ||
                args[0] == "--leading-grid", args[0] == "--leading-grid")
            : new WpfInlineTarget());
    }
}
