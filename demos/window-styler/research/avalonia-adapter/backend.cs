using System.Collections.Specialized;
using System.Reflection;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Controls.Templates;
using Avalonia.Data;
using Avalonia.Layout;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace Macdows.AvaloniaInline;

public static class Entry
{
    const string CaptionActive = "Macdows.Avalonia.TitleLayoutActive";
    const string CaptionType = "FluentAvalonia.UI.Windowing.MinMaxCloseControl";
    const string NavigationType = "FluentAvalonia.UI.Controls.NavigationView";
    const string NavigationTitleInset = "NavigationViewContentMargin";
    [ThreadStatic] static Dictionary<Window, Lease>? leases;
    static Dictionary<Window, Lease> Leases => leases ??= new();
    static readonly string[] Originals = { "CloseButton", "MinimizeButton", "MaxRestoreButton" };

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool SetProp(IntPtr window, string name, IntPtr value);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr RemoveProp(IntPtr window, string name);
    [DllImport("user32.dll", EntryPoint = "SendMessageW")]
    static extern IntPtr SendMessage(IntPtr hwnd, uint message, IntPtr w, IntPtr l);

    abstract record Title(Control Caption, Button[] Original, Control? Navigation);
    sealed record ContentTitle(UserControl Host, Grid Row, Control Caption, Button[] Original,
        Control? Navigation, int? EditorColumn, Control? EditorRowEdge) : Title(Caption, Original, Navigation);
    sealed record DefaultTitle(Panel Root, Panel Bar, Control Caption, Button[] Original)
        : Title(Caption, Original, null);

    sealed record FrameMode(AvaloniaObject Settings, StyledProperty<bool> DefaultTitleVisible)
    {
        public bool Supports(Window window) =>
            window.WindowState != WindowState.FullScreen;
        public bool BuiltIn => Settings.GetValue(DefaultTitleVisible);
    }

    static FrameMode? FindFrameMode(Window window)
    {
        // FluentAvalonia 2.5 changes this template property when the app
        // switches between its content title and the built-in title.
        if (window.GetType().GetProperty("TemplateSettings")?.GetValue(window) is not AvaloniaObject settings ||
            settings.GetType().FullName != "FluentAvalonia.UI.Windowing.AppWindowTemplateSettings" ||
            settings.GetType().Assembly.GetName().Version != new Version(2, 5, 0, 0) ||
            AvaloniaPropertyRegistry.Instance.FindRegistered(settings, "IsTitleBarContentVisible") is not StyledProperty<bool> visible)
            return null;
        return new FrameMode(settings, visible);
    }

    static Grid? Shell(Window window) =>
        (window.Content is UserControl view ? view.Content : window.Content) as Grid;

    static Avalonia.Controls.Primitives.TemplatedControl? Caption(Window window, FrameMode mode)
    {
        var appWindow = mode.Settings.GetType().Assembly.GetType("FluentAvalonia.UI.Windowing.AppWindow");
        if (appWindow == null || !appWindow.IsInstanceOfType(window)) return null;
        return appWindow.GetProperty("SystemCaptionControl", BindingFlags.Instance | BindingFlags.NonPublic)
            ?.GetValue(window) as Avalonia.Controls.Primitives.TemplatedControl;
    }

    static bool Flush(Thickness space) => space.Left == 0 && space.Top == 0 && space.Right == 0;

    // Check the host's declared constraints, including collapsed Auto rows.
    // No layout measurement or position is needed to make this decision.
    const double LightDiameter = 12;
    static bool Fits(double limit) => double.IsNaN(limit) || limit >= LightDiameter;
    static bool Fits(Layoutable slot) => Fits(slot.Height) && Fits(slot.MaxHeight);
    static bool Fits(GridLength height) => height.IsAuto || (height.IsStar ? height.Value > 0 : Fits(height.Value));
    static bool Fits(RowDefinition row) => Fits(row.MaxHeight) && Fits(row.Height);
    static bool FitsEditorRow(Grid grid) => Fits(grid) &&
        (grid.RowDefinitions.Count == 0 || (grid.RowDefinitions.Count == 1 && Fits(grid.RowDefinitions[0])));

    static bool FullSlot(Control part) =>
        Fits(part) && part.HorizontalAlignment == HorizontalAlignment.Stretch && double.IsNaN(part.Width) &&
        double.IsPositiveInfinity(part.MaxWidth) && Flush(part.Margin) &&
        part.RenderTransform == null && part.Clip == null && part.IsHitTestVisible &&
        (part is not UserControl host || (host.HorizontalContentAlignment == HorizontalAlignment.Stretch &&
            Flush(host.Padding) && Flush(host.BorderThickness)));

    static bool ValidNavigationInset(object? value) =>
        value is Thickness inset && inset.Left == 0 && inset.Right == 0 && inset.Bottom == 0 &&
        double.IsFinite(inset.Top) && inset.Top >= 0;

    static bool ShellDefinitions(Grid shell) =>
        shell.ColumnDefinitions.Count <= 1 &&
        (shell.ColumnDefinitions.Count == 0 || (shell.ColumnDefinitions[0].Width.IsStar &&
            shell.ColumnDefinitions[0].Width.Value > 0 && double.IsPositiveInfinity(shell.ColumnDefinitions[0].MaxWidth))) &&
        shell.RowDefinitions.Count == 2 && shell.RowDefinitions[0].Height.IsAuto &&
        Fits(shell.RowDefinitions[0]) && shell.RowDefinitions[1].Height.IsStar;

    static bool EdgeDefinition(Grid row, int column) =>
        column >= 0 && column < row.ColumnDefinitions.Count &&
        column == (row.FlowDirection == FlowDirection.RightToLeft ? row.ColumnDefinitions.Count - 1 : 0) &&
        row.ColumnDefinitions[column].Width.IsAuto && double.IsPositiveInfinity(row.ColumnDefinitions[column].MaxWidth);

    static Title? Find(Window window, FrameMode mode, Control? heldCaption = null)
    {
        if (!mode.Supports(window) ||
            typeof(Window).Assembly.GetName().Version != new Version(11, 3, 12, 0))
            return null;

        // Resolve the same caption part used by AppWindow's own hit testing.
        // The navigation page can contain an arbitrarily large visual tree.
        var assembly = mode.Settings.GetType().Assembly;
        if (Caption(window, mode) is not { } caption ||
            caption.Name != "SystemCaptionButtons" || caption.GetType().FullName != CaptionType ||
            caption.GetType().Assembly != assembly || caption.TemplatedParent != window ||
            (caption != heldCaption && !caption.IsEffectivelyVisible) || !caption.IsAttachedToVisualTree())
            return null;

        var controls = caption.GetVisualDescendants().OfType<Button>().ToArray();
        var buttons = Originals.Select(name => controls.FirstOrDefault(button => button.Name == name)).ToArray();
        if (controls.Length != Originals.Length || buttons.Any(button => button == null))
            return null;

        if (mode.BuiltIn)
        {
            // The template owns a top-aligned panel beside the content presenter.
            // Keep the icon, text, bindings and reserved body space together.
            if (caption.GetVisualParent() is not Panel root || root.TemplatedParent != window ||
                root.GetType() != typeof(Panel) || !FullSlot(root) ||
                root.Children.OfType<Panel>().SingleOrDefault(p => p.Name == "DefaultTitleBar") is not { } bar ||
                bar.TemplatedParent != window || !bar.IsEffectivelyVisible || !FullSlot(bar) ||
                bar.VerticalAlignment != VerticalAlignment.Top || !double.IsFinite(bar.Height) ||
                bar.Children.Count != 2 || !bar.Children.Any(c => c is Image { Name: "Icon" }) ||
                !bar.Children.Any(c => c is TextBlock { Name: "TitleText" }))
                return null;
            return new DefaultTitle(root, bar, caption, buttons!);
        }

        // Match the AppWindow template and its title slot, independent of the
        // application assembly or view subclass. Reject ambiguous shell rows.
        var shell = Shell(window);
        if (shell == null || shell.Children.Count != 2 || !ShellDefinitions(shell) ||
            !FullSlot(shell) || (window.Content is UserControl view && !FullSlot(view)))
            return null;

        var host = shell.Children.OfType<UserControl>().FirstOrDefault(control =>
            control.Name is "TitleBarHost" or "PART_TitleBar" && Grid.GetRow(control) == 0);
        if (host == null || !host.IsEffectivelyVisible || !host.IsAttachedToVisualTree() ||
            !FullSlot(host) || Grid.GetRowSpan(host) != 1 ||
            host.Content is not Grid row || !row.IsVisible || row.ColumnDefinitions.Count == 0 ||
            row.RowDefinitions.Count > 1 || row.HorizontalAlignment != HorizontalAlignment.Stretch)
            return null;

        int? editorColumn = null;
        Control? edge = null;
        if (row.GetVisualDescendants().Any(item => item is AutoCompleteBox or TextBox))
        {
            // An editor row must have a distinct, unambiguous edge cell.
            // Reject it before touching the grid or any caption property.
            int column = row.FlowDirection == FlowDirection.RightToLeft ? row.ColumnDefinitions.Count - 1 : 0;
            editorColumn = column;
            if (!FitsEditorRow(row) || !EdgeDefinition(row, column) ||
                !double.IsNaN(row.Width) || !double.IsPositiveInfinity(row.MaxWidth) ||
                row.Margin.Left != 0 || row.Margin.Top != 0 || row.RenderTransform != null ||
                row.Clip != null || !row.IsHitTestVisible) return null;
            foreach (var item in row.Children)
            {
                // Grid clamps out-of-range children into the last cell.
                if (Grid.GetColumn(item) >= row.ColumnDefinitions.Count) return null;
                if (Grid.GetColumn(item) > column || Grid.GetColumnSpan(item) <= column - Grid.GetColumn(item))
                    continue;
                if (edge != null || Grid.GetColumnSpan(item) != 1 || item is AutoCompleteBox or TextBox ||
                    item.GetVisualDescendants().Any(child => child is AutoCompleteBox or TextBox))
                    return null;
                edge = item;
            }
        }

        var content = shell.Children.Single(child => child != host);
        if (Grid.GetRow(content) == 1 && Grid.GetRowSpan(content) == 1)
            return new ContentTitle(host, row, caption, buttons!, null, editorColumn, edge);

        // Only a known NavigationView spanning the title may share this row.
        if (content.GetType().FullName != NavigationType ||
            content.GetType().Assembly != assembly || Grid.GetRow(content) != 0 || Grid.GetRowSpan(content) != 2 ||
            !content.Resources.TryGetValue(NavigationTitleInset, out var resource) ||
            !ValidNavigationInset(resource))
            return null;

        return new ContentTitle(host, row, caption, buttons!, content, editorColumn, edge);
    }

    public static int Call(object target, string argument)
    {
        Lease? created = null;
        try
        {
            if (target is not Window window || !window.CheckAccess())
                return 50;
            var parts = argument.Split('|');
            Leases.TryGetValue(window, out var current);
            switch (parts[3])
            {
                case "probe":
                    return FindFrameMode(window) is { } probeMode && Find(window, probeMode) != null ? 0 : 50;
                case "attach":
                    if (current != null)
                        return 183;
                    var mode = FindFrameMode(window);
                    if (mode == null)
                        return 50;
                    var title = Find(window, mode);
                    if (title == null)
                        return 50;
                    // Only the native bridge supplies a registered notification.
                    // The layout-only harness has no HWND subclass.
                    uint notify = parts.Length > 4 ? uint.Parse(parts[4]) : 0;
                    if (notify != 0 && (notify < 0xC000 || notify > 0xFFFF)) return 50;
                    created = new Lease(window, new IntPtr(long.Parse(parts[0])), mode, notify);
                    Leases.Add(window, created);
                    created.Start(title);
                    return 0;
                case "detach":
                    current?.Stop();
                    return 0;
                case "metric":
                    return current?.Metric(int.Parse(parts[4]), int.Parse(parts[5])) ?? 0;
            }
        }
        catch (Exception error)
        {
            created?.Stop();
            var directory = System.IO.Path.GetDirectoryName(typeof(Entry).Assembly.Location)!;
            if (File.Exists(System.IO.Path.Combine(directory, "layout-diagnostics.enabled")))
                File.WriteAllText(System.IO.Path.Combine(directory, "avalonia-error.txt"), error.ToString());
        }
        return 50;
    }

    [DllImport("user32.dll")]
    static extern bool IsWindowEnabled(IntPtr hwnd);

    // Space and pointer releases both go through Button.OnClick, but
    // Avalonia clears IsPressed at different times for these input paths.
    // Keep the normal Button behavior for Enter and accessibility activation.
    sealed class TitleButton : Button
    {
        readonly Window window;
        object? press, releasing;
        IDisposable? modal;

        static readonly IBrush Disabled = Brush.Parse("#969696");
        readonly IBrush color;
        static readonly IBrush Inactive = Brush.Parse("#B5B5B5");
        readonly int role;
        Ellipse? face;
        Avalonia.Controls.Shapes.Path? mark;
        public void Paint()
        {
            if (face == null || mark == null) return;
            face.Fill = !IsEffectivelyEnabled ? Disabled : window.IsActive ? color : Inactive;
            face.Opacity = IsPressed ? .72 : 1;
            mark.IsVisible = IsEffectivelyEnabled && (IsPointerOver || IsPressed);
        }

        public TitleButton(Window window, IBrush color, int role)
        {
            this.window = window;
            this.color = color;
            this.role = role;
            Width = MinWidth = MaxWidth = 20;
            MinHeight = 0;
            Margin = Padding = new Thickness(0);
            Opacity = 1;
            VerticalAlignment = VerticalAlignment.Stretch;
            Focusable = true;
            Template = new FuncControlTemplate<Button>((control, _) =>
            {
                face = new Ellipse { Width = LightDiameter, Height = LightDiameter,
                    Fill = IsEffectivelyEnabled ? this.color : Disabled,
                    HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center, IsHitTestVisible = false };
                mark = new Avalonia.Controls.Shapes.Path {
                    Data = Geometry.Parse(this.role == 0 ? "M3,3 L9,9 M3,9 L9,3" :
                        this.role == 1 ? "M3,6 L9,6" : "M3,6 L9,6 M6,3 L6,9"),
                    Stroke = Brush.Parse("#4C3F31"), StrokeThickness = 1.35,
                    Width = 12, Height = 12, HorizontalAlignment = HorizontalAlignment.Center,
                    VerticalAlignment = VerticalAlignment.Center, IsHitTestVisible = false };
                Paint();
                return new Grid { Background = Brushes.Transparent, Children = { face, mark } };
            });
        }

        protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
        {
            base.OnPropertyChanged(change);
            if (change.Property == IsEffectivelyEnabledProperty && !IsEffectivelyEnabled) CancelPress();
            if (change.Property == IsEffectivelyEnabledProperty || change.Property == IsPressedProperty ||
                change.Property == IsPointerOverProperty) Paint();
        }

        protected override Type StyleKeyOverride => typeof(Button);

        void Arm(object source)
        {
            CancelPress();
            press = source;
            // A modal round trip can leave the managed owner enabled and
            // focused throughout. Observe only while this press is pending.
            modal = Window.WindowOpenedEvent.AddClassHandler<Window>((opened, _) => {
                if (opened.IsDialog && opened.Owner == window) CancelPress();
            }, RoutingStrategies.Direct, true);
        }

        public void CancelPress()
        {
            press = null;
            modal?.Dispose();
            modal = null;
        }

        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.Key == Key.Space && IsFocused && !IsPressed) Arm(this);
            base.OnKeyDown(e);
        }

        protected override void OnKeyUp(KeyEventArgs e)
        {
            if (e.Key != Key.Space) { base.OnKeyUp(e); return; }
            releasing = this;
            try { base.OnKeyUp(e); }
            finally { releasing = null; CancelPress(); }
        }

        protected override void OnPointerPressed(PointerPressedEventArgs e)
        {
            if (!IsPressed && e.GetCurrentPoint(this).Properties.PointerUpdateKind == PointerUpdateKind.LeftButtonPressed)
                Arm(e.Pointer);
            base.OnPointerPressed(e);
        }

        protected override void OnPointerReleased(PointerReleasedEventArgs e)
        {
            if (e.InitialPressMouseButton != MouseButton.Left) { base.OnPointerReleased(e); return; }
            releasing = e.Pointer;
            try { base.OnPointerReleased(e); }
            finally { releasing = null; CancelPress(); }
        }

        protected override void OnPointerCaptureLost(PointerCaptureLostEventArgs e)
        {
            CancelPress();
            base.OnPointerCaptureLost(e);
        }

        protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
        {
            CancelPress();
            base.OnDetachedFromVisualTree(e);
        }

        protected override void OnLostFocus(RoutedEventArgs e)
        {
            CancelPress();
            base.OnLostFocus(e);
        }

        protected override void OnClick()
        {
            if (releasing == null || releasing == press) base.OnClick();
        }
    }

    sealed class Lease
    {
        readonly Window window;
        readonly IntPtr hwnd;
        readonly FrameMode mode;
        readonly Border lights;
        readonly TitleButton[] buttons = new TitleButton[3];
        readonly DockPanel titleLayout = new();
        Control? edgeItem;
        readonly List<Action> unwatch = new();
        readonly List<(Grid Grid, ColumnDefinitions Columns, RowDefinitions Rows)> watchedGrids = new(2);
        bool reviewPending, insetOnly, writingInset, stopped;
        readonly List<IDisposable> values = new();
        // A template refresh may keep the same AppWindow caption. Its hidden
        // and input state must survive the release of the old content grid.
        readonly List<IDisposable> captionValues = new();
        Control? heldCaption;
        // Identity distinguishes our temporary zero from an explicit zero
        // written by a new skin. A dictionary may be reused after replacement.
        readonly object noInset = default(Thickness);
        IResourceDictionary? insetResources;
        object? originalInset;
        Title? title;
        bool changing;

        readonly uint captionChanged;
        bool NotifyCaption() => captionChanged == 0 ||
            SendMessage(hwnd, captionChanged, IntPtr.Zero, IntPtr.Zero) == new IntPtr(1);

        public Lease(Window window, IntPtr hwnd, FrameMode mode, uint notify)
        {
            this.window = window;
            this.hwnd = hwnd;
            this.mode = mode;
            captionChanged = notify;
            var stack = new StackPanel { Orientation = Orientation.Horizontal };
            lights = new Border { Name = "MacdowsTitleLights", Child = stack,
                FlowDirection = FlowDirection.LeftToRight, Padding = new Thickness(8, 0, 16, 0) };
            string[] names = { "关闭窗口", "最小化窗口", "最大化或还原窗口" };
            string[] colors = { "#FF5F57", "#FFBD2E", "#28C840" };
            for (int index = 0; index < buttons.Length; index++)
            {
                int action = index;
                var button = new TitleButton(window, Brush.Parse(colors[action]), action);
                AutomationProperties.SetName(button, names[index]);
                ToolTip.SetTip(button, names[index]);
                button.Click += (_, _) => Invoke(action);
                buttons[index] = button;
                stack.Children.Add(button);
            }
        }

        void Set<T>(AvaloniaObject target, StyledProperty<T> property, T value)
        {
            if (target.IsAnimating(property))
                throw new InvalidOperationException("Title property already animated");
            var storage = target == heldCaption ? captionValues : values;
            storage.Add(target.SetValue(property, value, BindingPriority.Animation) ??
                throw new InvalidOperationException("Title property cannot be restored"));
        }

        public void Start(Title initial)
        {
            Bind(initial);
            window.LayoutUpdated += ReviewLayout;
            mode.Settings.PropertyChanged += FrameModeChanged;
            WatchStructure();
            window.TemplateApplied += TemplateChanged;
            window.PropertyChanged += WindowChanged;
            window.Closed += Closed;
        }

        void AlignLights() => DockPanel.SetDock(lights,
            titleLayout.FlowDirection == FlowDirection.RightToLeft ? Dock.Right : Dock.Left);

        void LayoutDirectionChanged(object? sender, AvaloniaPropertyChangedEventArgs change)
        {
            if (change.Property == Visual.FlowDirectionProperty)
                AlignLights();
        }

        void InsertInSearchGrid(Grid row, int column, Control? current)
        {
            // Replacing Grid.ColumnDefinitions has no change notification.
            // Adding a column here would leave cached cell indices invalid
            // during the host's next measure. Share its existing Auto cell
            // instead. The editor and all its ancestors remain attached.
            bool rtl = row.FlowDirection == FlowDirection.RightToLeft;
            var inset = row.Margin;
            if (rtl && inset.Left != inset.Right)
                Set(row, Layoutable.MarginProperty, new Thickness(inset.Right, inset.Top, inset.Left, inset.Bottom));
            if (current == null)
            {
                // An empty Auto cell needs no wrapper or new column.
                Grid.SetColumn(lights, column);
                row.Children.Add(lights);
                if (lights.Parent != row)
                    throw new InvalidOperationException("Title cell changed during insertion");
                return;
            }
            var index = row.Children.IndexOf(current);
            Grid.SetColumn(titleLayout, column);
            edgeItem = current;
            titleLayout.Children.Add(lights);
            row.Children[index] = titleLayout;
            titleLayout.Children.Add(current);
            titleLayout.PropertyChanged += LayoutDirectionChanged;
            AlignLights();
            if (titleLayout.Parent != row || lights.Parent != titleLayout || current.Parent != titleLayout)
                throw new InvalidOperationException("Title edge changed during insertion");
        }

        InputElement? FocusedIn(Grid row)
        {
            var focused = window.FocusManager?.GetFocusedElement() as InputElement;
            return focused != null && row.IsVisualAncestorOf(focused) ? focused : null;
        }

        void RestoreFocus(Grid row, InputElement? focused)
        {
            if (focused == null || window.FocusManager?.GetFocusedElement() != null)
                return;
            void Restore()
            {
                if (window.FocusManager?.GetFocusedElement() == null &&
                    focused.GetVisualRoot() == window && row.IsVisualAncestorOf(focused) &&
                    focused.IsEffectivelyVisible && focused.IsEffectivelyEnabled)
                    focused.Focus();
            }
            if (focused.IsAttachedToVisualTree())
                Restore();
            else
                Dispatcher.UIThread.Post(Restore, DispatcherPriority.Loaded);
        }

        void Bind(Title next)
        {
            var appWindow = next.Caption.GetType().Assembly.GetType("FluentAvalonia.UI.Windowing.AppWindow");
            var allowInteraction = appWindow?.GetMethod("SetAllowInteractionInTitleBar",
                new[] { typeof(Control), typeof(bool) }) ??
                throw new InvalidOperationException("FluentAvalonia title input contract unavailable");
            foreach (var button in buttons)
                allowInteraction.Invoke(null, new object[] { button, true });
            title = next;
            InputElement? focused = null;
            if (next is DefaultTitle frame)
            {
                titleLayout.VerticalAlignment = VerticalAlignment.Top;
                titleLayout.Children.Add(lights);
                frame.Root.Children[frame.Root.Children.IndexOf(frame.Bar)] = titleLayout;
                titleLayout.Children.Add(frame.Bar);
                titleLayout.PropertyChanged += LayoutDirectionChanged;
                AlignLights();
                if (titleLayout.Parent != frame.Root || frame.Bar.Parent != titleLayout ||
                    lights.Parent != titleLayout)
                    throw new InvalidOperationException("Default title replaced during insertion");
            }
            else focused = BindContent((ContentTitle)next);
            if (heldCaption != next.Caption)
            {
                // The old template is retired in this same layout pass. Do
                // not revive the HWND caption between two compatible rows.
                ReleaseCaption(keepNative: true);
                heldCaption = next.Caption;
                Set(next.Caption, Visual.IsVisibleProperty, false);
                Set(next.Caption, InputElement.IsEnabledProperty, false);
                Set(next.Caption, InputElement.IsHitTestVisibleProperty, false);
            }
            if (next.Caption.IsVisible || next.Caption.IsEnabled || next.Caption.IsHitTestVisible ||
                !SetProp(hwnd, CaptionActive, new IntPtr(1)) || !NotifyCaption())
                throw new InvalidOperationException("Cannot publish active title layout");
            foreach (var original in next.Original)
            {
                original.PropertyChanged += OriginalButtonChanged;
                original.DetachedFromVisualTree += TreeChanged;
            }
            UpdateButtons();
            if (next is ContentTitle content) RestoreFocus(content.Row, focused);
        }

        InputElement? BindContent(ContentTitle next)
        {
            var focused = FocusedIn(next.Row);
            if (next.EditorColumn is int column)
            {
                InsertInSearchGrid(next.Row, column, next.EditorRowEdge);
            }
            else
            {
                Grid.SetColumn(lights, 0);
                // Keep the complete application Grid as the fill item. The app
                // can update its column properties and templates while attached.
                try
                {
                    next.Host.SetCurrentValue(ContentControl.ContentProperty, null);
                    if (next.Host.Content != null)
                        throw new InvalidOperationException("The app replaced its title content");
                    titleLayout.Children.Add(lights);
                    titleLayout.Children.Add(next.Row);
                    titleLayout.PropertyChanged += LayoutDirectionChanged;
                    next.Host.SetCurrentValue(ContentControl.ContentProperty, titleLayout);
                    if (!ReferenceEquals(next.Host.Content, titleLayout))
                        throw new InvalidOperationException("The app replaced its title content");
                    AlignLights();
                }
                catch
                {
                    if (titleLayout.Children.Contains(next.Row))
                        titleLayout.Children.Remove(next.Row);
                    if (next.Host.Content == null)
                        next.Host.SetCurrentValue(ContentControl.ContentProperty, next.Row);
                    throw;
                }
            }
            if (next.Navigation is { } navigation)
            {
                Set(navigation, Grid.RowSpanProperty, 1);
                Set(navigation, Grid.RowProperty, 1);
                // The original inset reserves title space only while the navigation spans both rows.
                if (!ApplyNavigationInset(navigation))
                    throw new InvalidOperationException("Navigation resources changed during title insertion");
            }
            return focused;
        }

        void RestoreNavigationInset()
        {
            var resources = insetResources;
            var saved = originalInset;
            insetResources = null;
            originalInset = null;
            if (resources != null && resources.TryGetValue(NavigationTitleInset, out var value) &&
                ReferenceEquals(value, noInset))
                resources[NavigationTitleInset] = saved;
        }

        bool ApplyNavigationInset(Control navigation)
        {
            var resources = navigation.Resources;
            // Detach notifies before StyledElement replaces its dictionary.
            // An incoming empty dictionary need not send a second event.
            if (resources.Owner != navigation) return false;
            if (resources != insetResources) RestoreNavigationInset();
            if (!resources.TryGetValue(NavigationTitleInset, out var value) || !ValidNavigationInset(value))
                return false;
            if (ReferenceEquals(value, noInset)) return true;
            insetResources = resources;
            originalInset = value;
            if ((Thickness)value! == default) return true;
            writingInset = true;
            try { resources[NavigationTitleInset] = noInset; }
            finally { writingInset = false; }
            return resources == navigation.Resources && resources.TryGetValue(NavigationTitleInset, out var written) &&
                ReferenceEquals(written, noInset);
        }

        void NavigationResourcesChanged(object? sender, ResourcesChangedEventArgs args)
        {
            if (stopped || changing || writingInset || reviewPending || sender is not Control navigation) return;
            if (title?.Navigation == navigation)
            {
                // Compatible skin changes affect only the resource. Preserve
                // the live title, input, focus and suppressed caption.
                if (!ApplyNavigationInset(navigation)) RequestReview(navigationOnly: true);
            }
            else if (title == null && navigation.Resources.TryGetValue(NavigationTitleInset, out var value) &&
                     ValidNavigationInset(value))
                RequestReview();
        }

        void ReleaseCaption(bool keepNative = false)
        {
            if (!keepNative && RemoveProp(hwnd, CaptionActive) != IntPtr.Zero) NotifyCaption();
            if (heldCaption == null) return;
            for (int i = captionValues.Count - 1; i >= 0; --i) captionValues[i].Dispose();
            captionValues.Clear();
            heldCaption = null;
        }

        void UnwatchStructure()
        {
            foreach (var remove in unwatch) remove();
            unwatch.Clear();
            watchedGrids.Clear();
        }

        void Clear(bool keepCaption = false)
        {
            UnwatchStructure();
            if (!keepCaption) ReleaseCaption();
            if (title == null)
                return;
            CancelInput();
            var previous = title;
            title = null;
            foreach (var original in previous.Original)
            {
                original.PropertyChanged -= OriginalButtonChanged;
                original.DetachedFromVisualTree -= TreeChanged;
            }
            if (previous is DefaultTitle frame)
            {
                titleLayout.PropertyChanged -= LayoutDirectionChanged;
                int index = frame.Root.Children.IndexOf(titleLayout);
                bool stillOwned = titleLayout.Children.Remove(frame.Bar);
                titleLayout.Children.Clear();
                titleLayout.ClearValue(Layoutable.VerticalAlignmentProperty);
                if (index >= 0 && stillOwned && frame.Bar.Parent == null &&
                    !frame.Root.Children.Any(c => c.Name == "DefaultTitleBar"))
                    frame.Root.Children[index] = frame.Bar;
                else if (index >= 0)
                    frame.Root.Children.RemoveAt(index);
                return;
            }
            ClearContent((ContentTitle)previous);
        }

        void ClearContent(ContentTitle previous)
        {
            if (edgeItem is { } edge)
            {
                edgeItem = null;
                int index = previous.Row.Children.IndexOf(titleLayout);
                bool stillOwned = titleLayout.Children.Remove(edge);
                // A skin may already have removed the old cell entirely.
                if (index >= 0 && stillOwned && edge.Parent == null)
                    previous.Row.Children[index] = edge;
                else if (index >= 0)
                    previous.Row.Children.RemoveAt(index);
                titleLayout.ClearValue(Grid.ColumnProperty);
            }
            else if (previous.EditorColumn != null)
            {
                previous.Row.Children.Remove(lights);
                lights.ClearValue(Grid.ColumnProperty);
            }
            titleLayout.PropertyChanged -= LayoutDirectionChanged;
            bool restoreContent = ReferenceEquals(previous.Host.Content, titleLayout);
            var focused = restoreContent ? FocusedIn(previous.Row) : null;
            if (restoreContent)
                previous.Host.SetCurrentValue(ContentControl.ContentProperty, null);
            titleLayout.Children.Clear();
            if (restoreContent && previous.Host.Content == null)
                previous.Host.SetCurrentValue(ContentControl.ContentProperty, previous.Row);
            for (int i = values.Count - 1; i >= 0; --i)
                values[i].Dispose();
            values.Clear();
            RestoreNavigationInset();
            RestoreFocus(previous.Row, focused);
        }

        // Watch only the title path. A partially rebuilt shell must be
        // able to publish its next part without scanning the page on layout.
        void WatchStructure()
        {
            if (stopped || !mode.Supports(window)) return;
            void WatchPart(Control item)
            {
                item.PropertyChanged += PartChanged;
                item.AttachedToVisualTree += TreeChanged;
                item.DetachedFromVisualTree += TreeChanged;
                unwatch.Add(() => {
                    item.PropertyChanged -= PartChanged;
                    item.AttachedToVisualTree -= TreeChanged;
                    item.DetachedFromVisualTree -= TreeChanged;
                });
            }
            void WatchItems(INotifyCollectionChanged list)
            {
                list.CollectionChanged += StructureChanged;
                unwatch.Add(() => list.CollectionChanged -= StructureChanged);
            }
            void WatchDefinitions(Grid grid)
            {
                var columns = grid.ColumnDefinitions;
                var rows = grid.RowDefinitions;
                watchedGrids.Add((grid, columns, rows));
                WatchItems(columns);
                WatchItems(rows);
                if (rows.Count > 0)
                {
                    // Only the title row can constrain the lights.
                    var top = rows[0];
                    top.PropertyChanged += PartChanged;
                    unwatch.Add(() => top.PropertyChanged -= PartChanged);
                }
                foreach (var column in columns)
                {
                    column.PropertyChanged += PartChanged;
                    unwatch.Add(() => column.PropertyChanged -= PartChanged);
                }
            }
            if (Caption(window, mode) is { } caption)
            {
                caption.TemplateApplied += TemplateChanged;
                caption.AttachedToVisualTree += TreeChanged;
                caption.DetachedFromVisualTree += TreeChanged;
                unwatch.Add(() => {
                    caption.TemplateApplied -= TemplateChanged;
                    caption.AttachedToVisualTree -= TreeChanged;
                    caption.DetachedFromVisualTree -= TreeChanged;
                });
            }
            if (mode.BuiltIn)
            {
                if (Caption(window, mode)?.GetVisualParent() is Panel parent)
                {
                    WatchPart(parent);
                    WatchItems(parent.Children);
                    if (title is DefaultTitle) WatchItems(titleLayout.Children);
                    var bar = (title as DefaultTitle)?.Bar ??
                        parent.Children.OfType<Panel>().FirstOrDefault(item => item.Name == "DefaultTitleBar");
                    if (bar != null)
                    {
                        WatchPart(bar);
                        WatchItems(bar.Children);
                    }
                }
                return;
            }
            if (window.Content is UserControl view) WatchPart(view);
            if (Shell(window) is not { } shell) return;
            WatchPart(shell);
            WatchItems(shell.Children);
            WatchDefinitions(shell);
            if (shell.RowDefinitions.Count == 2)
            {
                var body = shell.RowDefinitions[1];
                body.PropertyChanged += PartChanged;
                unwatch.Add(() => body.PropertyChanged -= PartChanged);
            }
            if (shell.Children.Count != 2) return;
            foreach (var item in shell.Children)
            {
                WatchPart(item);
                if (title?.Navigation == item || (title == null && Grid.GetRowSpan(item) == 2 &&
                    item.GetType().FullName == NavigationType && item.GetType().Assembly == mode.Settings.GetType().Assembly &&
                    (!item.Resources.TryGetValue(NavigationTitleInset, out var inset) || !ValidNavigationInset(inset))))
                {
                    item.ResourcesChanged += NavigationResourcesChanged;
                    unwatch.Add(() => item.ResourcesChanged -= NavigationResourcesChanged);
                }
                if (item is UserControl host && host.Name is "TitleBarHost" or "PART_TitleBar" &&
                    (title is ContentTitle content && content.Host == host ? content.Row : host.Content) is Grid row)
                {
                    // Input can arrive before the framework runs the pending layout.
                    host.PointerEntered += TitleInput;
                    host.GotFocus += TitleInput;
                    unwatch.Add(() => {
                        host.PointerEntered -= TitleInput;
                        host.GotFocus -= TitleInput;
                    });
                    WatchPart(row);
                    WatchDefinitions(row);
                    WatchItems(row.Children);
                    if (edgeItem != null) WatchItems(titleLayout.Children);
                    // Watch only direct title cells. If an overlapping
                    // command moves away the current title can resume.
                    foreach (var cell in row.Children)
                    {
                        var child = cell == titleLayout ? edgeItem : cell;
                        if (child == null) continue;
                        child.PropertyChanged += CellChanged;
                        unwatch.Add(() => child.PropertyChanged -= CellChanged);
                    }
                }
            }
        }

        void CellChanged(object? sender, AvaloniaPropertyChangedEventArgs change)
        {
            if (change.Property == Grid.ColumnProperty || change.Property == Grid.ColumnSpanProperty)
                RequestReview();
        }

        void PartChanged(object? sender, AvaloniaPropertyChangedEventArgs change)
        {
            var property = change.Property;
            if (property == RowDefinition.HeightProperty && change.OldValue is GridLength was &&
                change.NewValue is GridLength now && was.IsAuto == now.IsAuto && was.IsStar == now.IsStar &&
                Fits(was) == Fits(now)) return;
            if (property == Layoutable.HeightProperty || property == Layoutable.MaxHeightProperty ||
                property == RowDefinition.MaxHeightProperty)
            {
                // A height animation on the same side of the threshold must
                // not keep taking the title apart or invalidating input.
                if (change.OldValue is not double before || change.NewValue is not double after ||
                    Fits(before) != Fits(after) || (mode.BuiltIn && property == Layoutable.HeightProperty &&
                        double.IsFinite(before) != double.IsFinite(after))) RequestReview();
                return;
            }
            if ((property == ContentControl.ContentProperty && sender is UserControl) ||
                (property == Visual.FlowDirectionProperty && sender is Grid && (title == null || title is ContentTitle { EditorColumn: not null })) ||
                property == Visual.IsVisibleProperty ||
                (property == Layoutable.VerticalAlignmentProperty && mode.BuiltIn) ||
                property == Layoutable.HorizontalAlignmentProperty || property == ContentControl.HorizontalContentAlignmentProperty ||
                property == Grid.RowProperty || property == Grid.RowSpanProperty ||
                property == RowDefinition.HeightProperty || property == ColumnDefinition.WidthProperty ||
                property == ColumnDefinition.MaxWidthProperty || property == Layoutable.MaxWidthProperty ||
                property == Layoutable.WidthProperty || property == Layoutable.MarginProperty ||
                property == Visual.RenderTransformProperty || property == Visual.ClipProperty ||
                property == InputElement.IsHitTestVisibleProperty || property == UserControl.PaddingProperty ||
                property == UserControl.BorderThicknessProperty)
                RequestReview();
        }

        void TreeChanged(object? sender, VisualTreeAttachmentEventArgs e) => RequestReview();
        void TemplateChanged(object? sender, Avalonia.Controls.Primitives.TemplateAppliedEventArgs e) => RequestReview();
        void StructureChanged(object? sender, NotifyCollectionChangedEventArgs e) => RequestReview();

        void RequestReview(bool navigationOnly = false)
        {
            if (stopped || changing || !mode.Supports(window)) return;
            if (reviewPending)
            {
                if (!navigationOnly) insetOnly = false;
                return;
            }
            insetOnly = navigationOnly;
            // Wait for the template and its visual children to be attached.
            reviewPending = true;
            window.InvalidateMeasure();
        }

        void ReviewLayout(object? sender, EventArgs e)
        {
            if (stopped || changing) return;
            if (!reviewPending)
            {
                // Grid replaces prebuilt collections without property or size
                // notifications. It does invalidate measure. On an actual layout
                // pass compare only the two local grids, with no work queued.
                if (watchedGrids.Count != 0) CheckDefinitions(afterLayout: true);
                return;
            }
            reviewPending = false;
            if (!mode.Supports(window)) return;
            if (insetOnly && title?.Navigation is { } navigation && ApplyNavigationInset(navigation))
            {
                // A skin can replace row definitions and the inset together.
                CheckDefinitions(afterLayout: true);
                return;
            }
            Rebind();
        }

        void ModeChanged()
        {
            if (changing || stopped) return;
            if (mode.Supports(window)) RequestReview();
            else
            {
                reviewPending = false;
                Clear();
            }
        }

        void FrameModeChanged(object? sender, AvaloniaPropertyChangedEventArgs e)
        {
            if (e.Property == mode.DefaultTitleVisible) ModeChanged();
        }

        void CancelInput()
        {
            foreach (var button in buttons) button.CancelPress();
        }

        void WindowChanged(object? sender, AvaloniaPropertyChangedEventArgs e)
        {
            if (e.Property == Window.IsActiveProperty)
                foreach (var button in buttons) button.Paint();
            if (e.Property == Window.WindowStateProperty || e.Property == Visual.IsVisibleProperty ||
                (e.Property == Window.IsActiveProperty && !window.IsActive)) CancelInput();
            if (e.Property == Window.WindowStateProperty &&
                (window.WindowState == WindowState.FullScreen || e.OldValue is WindowState.FullScreen))
                ModeChanged();
            if ((e.Property == ContentControl.ContentProperty && !mode.BuiltIn) || e.Property == Visual.IsVisibleProperty)
                RequestReview();
            if (e.Property == Window.CanResizeProperty || e.Property == Window.CanMaximizeProperty ||
                e.Property == Window.CanMinimizeProperty || e.Property == InputElement.IsEnabledProperty)
                UpdateButtons();
        }

        void Rebind()
        {
            changing = true;
            try
            {
                Clear(keepCaption: true);
                var next = Find(window, mode, heldCaption);
                if (next != null) Bind(next);
                else ReleaseCaption();
            }
            catch
            {
                Clear();
            }
            finally
            {
                changing = false;
                WatchStructure();
            }
        }

        void OriginalButtonChanged(object? sender, AvaloniaPropertyChangedEventArgs change)
        {
            if (change.Property == Visual.IsVisibleProperty || change.Property == InputElement.IsEnabledProperty)
                UpdateButtons();
        }

        void UpdateButtons()
        {
            if (title is not { } current)
                return;

            UpdateButton(0, true);
            UpdateButton(1, window.CanMinimize);
            UpdateButton(2, window.CanMaximize && window.CanResize);

            void UpdateButton(int index, bool available)
            {
                var original = current.Original[index];
                // The hidden caption group changes effective visibility and
                // enabled state. The individual buttons retain the app's values.
                buttons[index].IsVisible = original.IsVisible;
                bool enabled = window.IsEnabled && available && original.IsVisible && original.IsEnabled;
                if (!enabled) buttons[index].CancelPress();
                buttons[index].IsEnabled = enabled;
            }
        }

        // Changing all definitions at once can leave every cell the same
        // size. On a compatible swap, move subscriptions to the new objects
        // without detaching the lights, editor or original actions.
        void TitleInput(object? sender, EventArgs args)
        {
            if (!stopped && !changing && !reviewPending) CheckDefinitions();
        }

        bool CheckDefinitions(bool afterLayout = false)
        {
            bool changed = false;
            foreach (var (grid, columns, rows) in watchedGrids)
                if (grid.ColumnDefinitions != columns || grid.RowDefinitions != rows) { changed = true; break; }
            if (!changed) return true;
            if (title is not ContentTitle current || Shell(window) is not { } shell || !ShellDefinitions(shell) ||
                current.Host.Parent != shell || current.Row.RowDefinitions.Count > 1 ||
                current.Row.ColumnDefinitions.Count == 0 ||
                (current.EditorColumn is int column && (!FitsEditorRow(current.Row) ||
                    !EdgeDefinition(current.Row, column) ||
                    current.Row.Children.Any(c => Grid.GetColumn(c) >= current.Row.ColumnDefinitions.Count))))
            {
                if (afterLayout) Rebind();
                else RequestReview();
                return false;
            }
            UnwatchStructure();
            WatchStructure();
            return true;
        }

        void Invoke(int action)
        {
            if (stopped || changing || reviewPending || title == null ||
                window.WindowState == WindowState.Minimized || !IsWindowEnabled(hwnd) ||
                !buttons[action].IsEffectivelyVisible || !buttons[action].IsEffectivelyEnabled ||
                !CheckDefinitions())
                return;
            if (action == 0)
                window.Close();
            else if (action == 1)
                window.WindowState = WindowState.Minimized;
            else if (window.WindowState == WindowState.Maximized)
                window.WindowState = WindowState.Normal;
            else if (window.WindowState == WindowState.Normal)
                window.WindowState = WindowState.Maximized;
        }

        public int Metric(int metric, int button)
        {
            if (title == null)
                return 0;
            return metric switch {
                // Report measured size on request only. No position is used for layout.
                9 => lights.IsEffectivelyVisible ? (int)lights.Bounds.Width : 0,
                10 => lights.IsEffectivelyVisible ? (int)lights.Bounds.Height : 0,
                12 => title.Caption.IsVisible ? 1 : 0, 13 => 21,
                15 => title.Caption.IsEnabled || title.Caption.IsHitTestVisible ? 1 : 0,
                _ => 0
            };
        }

        void Closed(object? sender, EventArgs e) => Stop();

        public void Stop()
        {
            if (stopped) return;
            stopped = true;
            window.LayoutUpdated -= ReviewLayout;
            mode.Settings.PropertyChanged -= FrameModeChanged;
            window.TemplateApplied -= TemplateChanged;
            window.PropertyChanged -= WindowChanged;
            window.Closed -= Closed;
            Clear();
            Leases.Remove(window);
        }
    }
}
