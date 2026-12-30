using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

namespace WindowChanger.VisualStudioResearch;

// PlatformUI floating views have a different template from the shared-size shell.
// The red action hides the view. Never substitute Window.Close.
internal abstract class FloatingTitle : IDisposable
{
    const string Controls = "Microsoft.VisualStudio.PlatformUI.Shell.Controls.";
    const string Library = "Microsoft.VisualStudio.Shell.ViewManager";
    readonly List<CaptionPropertySuppression> suppression = new();
    readonly DependencyPropertyDescriptor direction;
    readonly DependencyPropertyDescriptor[] actionProperties;
    DispatcherOperation? refresh;
    readonly DependencyProperty isTitle;
    ButtonBase[] sources = Array.Empty<ButtonBase>();
    ButtonBase[] lamps = Array.Empty<ButtonBase>();
    ICommand[] commands = Array.Empty<ICommand>();
    DependencyPropertyDescriptor? hitRole;
    int invalid;
    bool suspended;
    internal event EventHandler? OriginalChanged;
    readonly Panel panel;
    protected readonly ContentControl header;
    internal ButtonBase Original { get; }
    protected ButtonBase Light => lamps[0];
    internal FrameworkElement Lights { get; private set; } = null!;
    protected virtual ButtonBase? Zoom => null;
    protected virtual ButtonBase? Minimize => null;
    internal bool OriginalsVisible => Original.IsVisible || Zoom?.IsVisible == true || Minimize?.IsVisible == true;
    internal bool OriginalsInteractive => Original.IsEnabled || Original.IsHitTestVisible ||
        Zoom?.IsEnabled == true || Zoom?.IsHitTestVisible == true ||
        Minimize?.IsEnabled == true || Minimize?.IsHitTestVisible == true;
    bool mounted;

    protected FloatingTitle(ContentControl header, Panel panel, ButtonBase original, DependencyProperty isTitle)
    {
        this.header = header;
        this.panel = panel;
        this.isTitle = isTitle;
        Original = original;
        actionProperties = new[] {
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandProperty, original.GetType()),
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandParameterProperty, original.GetType()),
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandTargetProperty, original.GetType())
        };
        direction = DependencyPropertyDescriptor.FromProperty(FrameworkElement.FlowDirectionProperty, panel.GetType());
    }

    protected static bool Stock(object value, string name)
    {
        var type = value.GetType();
        return type.Name == name && type.Namespace == "Microsoft.VisualStudio.PlatformUI.Shell.Controls" &&
            type.Assembly.FullName!.StartsWith(Library + ",", StringComparison.Ordinal);
    }

    protected static bool Full(FrameworkElement item, bool maximizedFrame = false) =>
        item.HorizontalAlignment == HorizontalAlignment.Stretch && double.IsNaN(item.Width) &&
        double.IsPositiveInfinity(item.MaxWidth) && item.Visibility == Visibility.Visible &&
        item.IsHitTestVisible && item.Opacity > 0 &&
        ((item.Margin.Left == 0 && item.Margin.Right == 0) ||
         (maximizedFrame && item.Margin.Left == item.Margin.Right &&
          DependencyPropertyHelper.GetValueSource(item, FrameworkElement.MarginProperty).BaseValueSource ==
              BaseValueSource.ParentTemplateTrigger)) && item.RenderTransform.Value.IsIdentity &&
        item.LayoutTransform.Value.IsIdentity;

    protected static bool ViewAction(ButtonBase original, string field) =>
        original.Command is RoutedCommand action && action.OwnerType.FullName == Controls + "ViewCommands" &&
        action.OwnerType.Assembly == original.GetType().Assembly &&
        action.OwnerType.GetField(field)?.GetValue(null) == action;

    protected static bool HideAction(ButtonBase original) =>
        ViewAction(original, "HideViewCommand") &&
        CaptionButtons.CanSuppress(original) && original.Visibility == Visibility.Visible && original.IsHitTestVisible;

    internal static FloatingTitle? Find(Window window)
    {
        if (!Stock(window, "FloatingWindow") || window.WindowStyle != WindowStyle.None ||
            window.Template?.FindName("TitleBar", window) is not ContentControl title ||
            !Stock(title, "DragUndockHeader") ||
            title.GetType().GetField("IsWindowTitleBarProperty")?.GetValue(null) is not DependencyProperty flag)
            return null;
        if (title.Visibility == Visibility.Collapsed || title.Parent is DockPanel { Visibility: Visibility.Collapsed })
            return ViewTitle.Match(window, title, flag);
        return (FloatingTitle?)GroupTitle.Match(window, title, flag) ?? ShellTitle.Match(window, title, flag);
    }

    protected static bool Root(Window window, ContentControl title) =>
        title.TemplatedParent == window && title.Parent is DockPanel panel &&
        // The stock maximized template owns symmetric resize-frame insets.
        Full(panel, window.WindowState == WindowState.Maximized) &&
        panel.Children.Count == 2 && panel.Children[0] == title && DockPanel.GetDock(title) == Dock.Top &&
        panel.Parent is Grid root && root.TemplatedParent == window && Full(root) &&
        root.ColumnDefinitions.Count == 0 && root.RowDefinitions.Count == 0;

    protected static Border? ShellContent(Window window, ContentControl outer, Visibility visibility)
    {
        if (outer.TemplatedParent != window || outer.Parent is not DockPanel container || container.Name != "TitleBarContainer" ||
            container.TemplatedParent != window || container.Visibility != visibility ||
            (visibility == Visibility.Visible && !Full(container)) || DockPanel.GetDock(outer) != Dock.Top ||
            container.Children.Count != 1 || container.Children[0] != outer || DockPanel.GetDock(container) != Dock.Top ||
            container.Parent is not DockPanel root || root.Name != "RootDockPanel" || root.TemplatedParent != window ||
            !Full(root, window.WindowState == WindowState.Maximized) || !root.LastChildFill ||
            root.Parent is not Grid layout || layout.TemplatedParent != window || !Full(layout) ||
            layout.ColumnDefinitions.Count != 0 || layout.RowDefinitions.Count != 0 ||
            root.Children.Count != 2 || root.Children[0] != container ||
            root.Children[1] is not Border content || content.Name != "ContentBorder" ||
            content.TemplatedParent != window || !Full(content)) return null;
        return content;
    }

    protected abstract void Arrange();
    protected abstract void Insert();
    protected abstract void Restore();
    protected abstract bool Intact(Window window);

    internal FrameworkElement? Lamp(int index) =>
        index >= 0 && index < lamps.Length ? lamps[index] : null;

    void Align(object? sender, EventArgs args)
    {
        SetLeadingMargin(Light);
        Arrange();
    }

    void SetLeadingMargin(ButtonBase button)
    {
        // A single light follows its parent. Multi-button strips are always LTR.
        bool mirror = Zoom == null && panel.FlowDirection == FlowDirection.RightToLeft;
        var saved = button.Margin;
        button.Margin = new Thickness(mirror ? 0 : 8, saved.Top, mirror ? 8 : 0, saved.Bottom);
    }

    static ButtonBase Create(ButtonBase source, string label, Color color)
    {
        var button = (ButtonBase)Activator.CreateInstance(source.GetType())!;
        CaptionButtons.ConfigureLight(button, color);
        AutomationProperties.SetName(button, label);
        CaptionButtons.SnapshotCommand(button, source);
        return button;
    }

    ButtonBase CreateAction(ButtonBase source)
    {
        if (source == Original) return CreateHide();
        bool minimize = source == Minimize;
        var button = minimize
            ? Create(source, "Minimize window", WpfLight.Yellow)
            : Create(source, "Maximize or restore window", WpfLight.Green);
        SizeAction(button, source);
        if (minimize)
            button.SetBinding(UIElement.VisibilityProperty, new Binding("Visibility") { Source = source, Mode = BindingMode.OneWay });
        if (hitRole != null) button.SetValue(hitRole.DependencyProperty, minimize ? 8 : 9);
        return button;
    }

    protected static bool Bound(ButtonBase light, ButtonBase source) =>
        light.Command == source.Command && light.Visibility == Visibility.Visible && light.IsHitTestVisible &&
        Equals(light.CommandParameter, source.CommandParameter) && light.CommandTarget == source.CommandTarget;

    protected void Suppress(FrameworkElement source, FrameworkElement replacement)
    {
        foreach (var property in CaptionPropertySuppression.Properties)
            suppression.Add(new CaptionPropertySuppression(source, property, trackEnabled: true));
        BindEnabled(source, replacement);
    }

    static void BindEnabled(FrameworkElement source, FrameworkElement replacement)
    {
        replacement.SetBinding(UIElement.IsEnabledProperty, new Binding {
            Source = source, Mode = BindingMode.OneWay,
            Path = new PropertyPath(CaptionPropertySuppression.RequestedEnabledProperty)
        });
    }

    protected static void SizeAction(ButtonBase button, ButtonBase source)
    {
        // Preserve the host's vertical styling, including square-button styles.
        if (source.Style != null)
            button.SetBinding(FrameworkElement.StyleProperty, new Binding("Style") { Source = source, Mode = BindingMode.OneWay });
    }

    protected virtual void SuppressActions()
    {
        Suppress(Original, Light);
        if (Zoom != null) Suppress(Zoom, lamps[lamps.Length - 1]);
    }

    protected virtual void PrepareHide(ButtonBase button) { }

    ButtonBase CreateHide()
    {
        var button = Create(Original, "Hide view", WpfLight.Red);
        if (Zoom != null) SizeAction(button, Original);
        else
        {
            button.SetBinding(FrameworkElement.HeightProperty, new Binding("Height") { Source = Original, Mode = BindingMode.OneWay });
        }
        PrepareHide(button);
        SetLeadingMargin(button);
        return button;
    }

    bool Ready(int index)
    {
        var source = sources[index];
        var lamp = lamps[index];
        if (source == Minimize && source.Visibility != Visibility.Visible)
            return lamp.Visibility == source.Visibility;
        return Bound(lamp, source);
    }

    bool RolesIntact()
    {
        for (int i = 0; i < sources.Length; ++i)
        {
            var source = sources[i];
            if (source.Command != commands[i]) return false;
            if (hitRole != null && (int)source.GetValue(hitRole.DependencyProperty) !=
                (source == Original ? 20 : source == Minimize ? 8 : 9)) return false;
        }
        return true;
    }

    internal Action? WaitForRoles(EventHandler retry)
    {
        if (!mounted || RolesIntact() || Array.Exists(sources, b => !b.IsLoaded)) return null;
        return CaptionButtons.ObserveRoles(sources, actionProperties[0], hitRole, retry);
    }

    // Keep the layout slot while the native owner is disabled. A queued
    // automation peer must never get its command back on re-enable.
    internal void InvalidateActions(bool disabled)
    {
        suspended = disabled;
        foreach (var source in sources) ActionChanged(source, EventArgs.Empty);
        if (!suspended && invalid != 0) ScheduleRefresh();
    }

    void ActionChanged(object? sender, EventArgs args)
    {
        if (!mounted || sender is not ButtonBase source) return;
        int i = Array.IndexOf(sources, source);
        if (i < 0 || (invalid & (1 << i)) != 0) return;
        // A queued automation action must never acquire a new route, even if
        // the source switches back before the dispatcher processes input.
        invalid |= 1 << i;
        if (!suspended) ScheduleRefresh();
        CaptionButtons.Retire(lamps[i]);
    }

    void ScheduleRefresh()
    {
        refresh ??= Original.Dispatcher.BeginInvoke(DispatcherPriority.DataBind, new Action(ReplaceActions));
    }

    void ReplaceActions()
    {
        refresh = null;
        if (!mounted || suspended) return;
        try
        {
            if (!RolesIntact() || Lights.Parent != panel)
            {
                OriginalChanged?.Invoke(this, EventArgs.Empty);
                if (mounted) Dispose();
                return;
            }
            var host = Lights as StackPanel ?? panel;
            for (int i = 0; i < sources.Length && mounted; ++i)
            {
                int bit = 1 << i;
                if ((invalid & bit) == 0) continue;
                invalid &= ~bit;
                var previous = lamps[i];
                int index = host.Children.IndexOf(previous);
                if (index < 0) { Dispose(); return; }
                var next = CreateAction(sources[i]);
                if (host is Grid) Grid.SetColumn(next, Grid.GetColumn(previous));
                if (host is DockPanel) DockPanel.SetDock(next, DockPanel.GetDock(previous));
                // ShellTitle suppresses the whole group, with one shared enabled binding.
                if (Minimize == null) BindEnabled(sources[i], next);
                host.Children.RemoveAt(index);
                lamps[i] = next;
                if (Lights == previous) Lights = next;
                host.Children.Insert(index, next);
                BindingOperations.ClearAllBindings(previous);
                if ((invalid & bit) != 0) CaptionButtons.Retire(next);
                else if (!Ready(i)) { Dispose(); return; }
            }
        }
        catch { Dispose(); }
    }

    internal void Mount()
    {
        sources = Zoom is not ButtonBase zoom ? new[] { Original } :
            Minimize is ButtonBase min ? new[] { Original, min, zoom } : new[] { Original, zoom };
        if (Minimize != null)
        {
            var type = Original.GetType();
            hitRole = DependencyPropertyDescriptor.FromName("HitTestResult", type, type) ??
                throw new InvalidOperationException("Missing floating caption role");
        }
        commands = Array.ConvertAll(sources, b => b.Command);
        lamps = Array.ConvertAll(sources, CreateAction);
        if (lamps.Length == 1) Lights = Light;
        else
        {
            var strip = new StackPanel { Orientation = Orientation.Horizontal, FlowDirection = FlowDirection.LeftToRight };
            foreach (var lamp in lamps) strip.Children.Add(lamp);
            Lights = strip;
        }
        mounted = true;
        try
        {
            Arrange();
            Insert();
            if (Lights.Parent != panel || !RolesIntact())
                throw new InvalidOperationException("Floating title actions unavailable");
            for (int i = 0; i < sources.Length; ++i)
            {
                if (!Ready(i)) throw new InvalidOperationException("Floating action unavailable");
                foreach (var property in actionProperties) property.AddValueChanged(sources[i], ActionChanged);
                hitRole?.AddValueChanged(sources[i], ActionChanged);
            }
            SuppressActions();
            if (OriginalsVisible || OriginalsInteractive)
                throw new InvalidOperationException("Floating title originals still active");
            direction.AddValueChanged(panel, Align);
        }
        catch { Dispose(); throw; }
    }

    internal bool Valid(Window window) =>
        mounted && window.WindowStyle == WindowStyle.None && (bool)header.GetValue(isTitle) &&
        RolesIntact() && Lights.Parent == panel && Full(header) && Full(panel) && Intact(window);

    public void Dispose()
    {
        if (!mounted) return;
        mounted = false;
        OriginalChanged = null;
        foreach (var source in sources)
        {
            foreach (var property in actionProperties) property.RemoveValueChanged(source, ActionChanged);
            hitRole?.RemoveValueChanged(source, ActionChanged);
        }
        refresh?.Abort();
        refresh = null;
        foreach (var lamp in lamps) CaptionButtons.Retire(lamp);
        direction.RemoveValueChanged(panel, Align);
        panel.Children.Remove(Lights);
        if (Lights is StackPanel group)
        {
            foreach (UIElement action in group.Children) BindingOperations.ClearAllBindings(action);
        }
        BindingOperations.ClearAllBindings(Lights);
        Restore();
        foreach (var property in suppression) property.Restore();
        suppression.Clear();
    }
}

internal sealed class GroupTitle : FloatingTitle
{
    readonly Grid row;
    readonly TextBlock label;
    readonly ColumnDefinition textColumn, buttonColumn;
    readonly ColumnDefinition leading = new() { Width = GridLength.Auto };
    readonly object savedColumn;

    internal static GroupTitle? Match(Window window, ContentControl header, DependencyProperty flag)
    {
        if (!(bool)header.GetValue(flag) || !Root(window, header) || !Full(header) ||
            header.Content is not Grid row || !Full(row) || row.RowDefinitions.Count != 0 ||
            row.ColumnDefinitions.Count != 2 || !row.ColumnDefinitions[0].Width.IsStar ||
            !row.ColumnDefinitions[1].Width.IsAuto || row.Children.Count != 2 ||
            row.Children[0] is not TextBlock label || Grid.GetColumn(label) != 0 || Grid.GetColumnSpan(label) != 1 ||
            BindingOperations.IsDataBound(label, Grid.ColumnProperty) ||
            row.Children[1] is not ButtonBase original || !Stock(original, "WindowTitleBarButton") ||
            Grid.GetColumn(original) != 1 || Grid.GetColumnSpan(original) != 1 || !HideAction(original) ||
            original.GetType().GetProperty("HitTestResult")?.GetValue(original) is not 1) return null;
        return new GroupTitle(header, row, label, original, flag);
    }

    GroupTitle(ContentControl header, Grid row, TextBlock label, ButtonBase original, DependencyProperty flag)
        : base(header, row, original, flag)
    {
        this.row = row;
        this.label = label;
        textColumn = row.ColumnDefinitions[0];
        buttonColumn = row.ColumnDefinitions[1];
        savedColumn = label.ReadLocalValue(Grid.ColumnProperty);
    }

    protected override void Insert() => row.Children.Add(Light);

    protected override void Restore()
    {
        if (row.ColumnDefinitions.Contains(leading)) row.ColumnDefinitions.Remove(leading);
        RestoreText();
    }

    void RestoreText()
    {
        if (Grid.GetColumn(label) != 1 || !DependencyPropertyHelper.GetValueSource(label, Grid.ColumnProperty).IsCurrent)
            return;
        if (savedColumn == DependencyProperty.UnsetValue) label.ClearValue(Grid.ColumnProperty);
        else label.SetValue(Grid.ColumnProperty, savedColumn);
    }

    protected override void Arrange()
    {
        // Mirroring already puts the template's Auto column at the left.
        // In LTR keep both original definitions and add one Auto column.
        if (row.FlowDirection == FlowDirection.RightToLeft)
        {
            Restore();
            Grid.SetColumn(Light, 1);
        }
        else if (!row.ColumnDefinitions.Contains(leading))
        {
            row.ColumnDefinitions.Insert(0, leading);
            label.SetCurrentValue(Grid.ColumnProperty, 1);
            Grid.SetColumn(Light, 0);
        }
    }

    protected override bool Intact(Window window)
    {
        var offset = row.FlowDirection == FlowDirection.RightToLeft ? 0 : 1;
        var columns = row.ColumnDefinitions;
        return Root(window, header) && header.Content == row && row.RowDefinitions.Count == 0 &&
            row.Children.Count == 3 && row.Children[0] == label && row.Children[1] == Original && row.Children[2] == Light &&
            columns.Count == 2 + offset && (offset == 0 || columns[0] == leading) &&
            columns[offset] == textColumn && columns[offset + 1] == buttonColumn &&
            textColumn.Width.IsStar && buttonColumn.Width.IsAuto && Grid.GetColumnSpan(label) == 1 &&
            Grid.GetColumn(Light) == 1 - offset && Grid.GetColumn(label) == offset &&
            Grid.GetColumn(Original) == 1 && Grid.GetColumnSpan(Original) == 1;
    }
}

// In a single floating ViewFrame or tab group the outer bar is collapsed. Follow
// the template's first dock target, never a docked tab or an editor subtree.
internal sealed class ViewTitle : FloatingTitle
{
    readonly ContentControl outer;
    readonly DockPanel row;
    readonly DependencyProperty activate;

    static ContentPresenter? FramePresenter(Window window, ContentControl outer)
    {
        if (outer.TemplatedParent != window) return null;
        if (outer.Visibility == Visibility.Collapsed && Root(window, outer) &&
            window.Template.FindName("ContentPresenter", window) is ContentPresenter presenter &&
            presenter.Parent is AdornerDecorator owner && owner.Parent == outer.Parent)
            return presenter;

        // Shell.Styles collapses the entire title container, leaving TitleBar
        // itself Visible. Follow only the paired, full-width content branch.
        if (ShellContent(window, outer, Visibility.Collapsed) is not Border content ||
            content.Child is not AdornerDecorator decorator || decorator.TemplatedParent != window || !Full(decorator) ||
            decorator.Child is not ContentPresenter host || host.TemplatedParent != window || !Full(host) ||
            VisualTreeHelper.GetChildrenCount(host) != 1 ||
            VisualTreeHelper.GetChild(host, 0) is not ContentControl wrapper || wrapper.GetType() != typeof(ContentControl) ||
            wrapper.TemplatedParent != host || !Full(wrapper) || VisualTreeHelper.GetChildrenCount(wrapper) != 1 ||
            VisualTreeHelper.GetChild(wrapper, 0) is not ContentPresenter inner || inner.TemplatedParent != wrapper)
            return null;
        // A linked tool group with one visible member keeps its single
        // full-width content slot when the shell switches back to a ViewFrame.
        // Descend only through this extra template pair, never into a page.
        if (VisualTreeHelper.GetChildrenCount(inner) == 1 &&
            VisualTreeHelper.GetChild(inner, 0) is ContentControl { Name: "Content" } slot &&
            slot.GetType() == typeof(ContentControl) && slot.TemplatedParent == inner && Full(inner) &&
            Full(slot) && VisualTreeHelper.GetChildrenCount(slot) == 1 &&
            VisualTreeHelper.GetChild(slot, 0) is ContentPresenter nested && nested.TemplatedParent == slot)
            return nested;
        return inner;
    }

    internal static ContentControl? Header(Window window, ContentControl outer)
    {
        if (FramePresenter(window, outer) is not ContentPresenter presenter ||
            presenter.HorizontalAlignment != HorizontalAlignment.Stretch || !double.IsNaN(presenter.Width) ||
            !double.IsPositiveInfinity(presenter.MaxWidth) || presenter.Margin.Left != presenter.Margin.Right ||
            !presenter.RenderTransform.Value.IsIdentity || !presenter.LayoutTransform.Value.IsIdentity ||
            VisualTreeHelper.GetChildrenCount(presenter) != 1 ||
            VisualTreeHelper.GetChild(presenter, 0) is not Control frame || !Full(frame) ||
            VisualTreeHelper.GetChildrenCount(frame) != 1 ||
            VisualTreeHelper.GetChild(frame, 0) is not Border edge || !Full(edge)) return null;
        var sides = Stock(edge, "DockTarget") ? edge : edge.Child as Border;
        if (sides == null || !Stock(sides, "DockTarget") || !Full(sides) ||
            sides.Child is not Border inside || !Stock(inside, "DockTarget") || !Full(inside)) return null;
        Border? top;
        if (Stock(frame, "ViewFrame") && inside.Child is DockPanel dock && Full(dock) &&
            dock.Children.Count == 2 && DockPanel.GetDock(dock.Children[0]) == Dock.Top)
            top = dock.Children[0] as Border;
        else if (Stock(frame, "TabGroupControl") && inside.Child is Grid grid)
            top = TabTitle(grid);
        else return null;
        if (top == null || !Stock(top, "DockTarget") || !Full(top) ||
            top.Child is not Control view || !Stock(view, "ViewHeader") || !Full(view) ||
            view.TemplatedParent != frame) return null;
        return view.Template?.FindName("DragHeader", view) as ContentControl;
    }

    static Border? TabTitle(Grid grid)
    {
        // Both templates put all tabs below the content. The base template
        // gives the header its own row. Shell.Styles nests it in the first cell.
        if (grid.Name != "TabGroupControlPanel" || !Full(grid) || grid.ColumnDefinitions.Count != 0 ||
            grid.Children.Count < 2 || grid.Children[0] is not Border host || !Full(host) ||
            Grid.GetRow(host) != 0 || Grid.GetRowSpan(host) != 1 ||
            Grid.GetRow(grid.Children[1]) != 1) return null;
        var rows = grid.RowDefinitions;
        if (rows.Count == 3 && rows[0].Height.IsAuto && rows[1].Height.IsStar && rows[2].Height.IsAuto &&
            grid.Children.Count == 3 && Grid.GetRow(grid.Children[2]) == 2)
            return host.Child as Border;
        // Shell themes can give the bottom tabs a separate border texture.
        // It shares the last row with the drop target and never owns the title.
        bool decoratedTabs = grid.Children.Count == 3 &&
            grid.Children[1] is System.Windows.Shapes.Rectangle { Name: "ToolWindowBorder_TabPanelSpace" } space &&
            grid.Children[2] is Border { Name: "TabPanelTarget" } tabs && Stock(tabs, "DockTarget") &&
            Grid.GetRow(tabs) == 1 && Grid.GetRowSpan(tabs) == 1 && Grid.GetRowSpan(space) == 1 &&
            space.TemplatedParent == grid.TemplatedParent && tabs.TemplatedParent == grid.TemplatedParent;
        if (rows.Count != 2 || !rows[0].Height.IsStar || !rows[1].Height.IsAuto ||
            (grid.Children.Count != 2 && !decoratedTabs) || host.Name != "PART_ContentPanel" || host.Child is not Grid content || !Full(content) ||
            content.ColumnDefinitions.Count != 0 || content.RowDefinitions.Count != 2 ||
            !content.RowDefinitions[0].Height.IsAuto || !content.RowDefinitions[1].Height.IsStar ||
            content.Children.Count != 2 || Grid.GetRow(content.Children[0]) != 0 ||
            Grid.GetRowSpan(content.Children[0]) != 1 || Grid.GetRow(content.Children[1]) != 1) return null;
        return content.Children[0] as Border;
    }

    internal static FloatingTitle? Match(Window window, ContentControl outer, DependencyProperty flag)
    {
        var header = Header(window, outer);
        if (header == null || !Stock(header, "DragUndockHeader") || !Full(header) || !(bool)header.GetValue(flag) ||
            header.Content is not Border border || !Full(border)) return null;
        if (ThemedTitle.Row(header) is Grid grid)
            return ThemedTitle.TryCreate(outer, header, grid, flag);
        if (border.Child is not DockPanel row ||
            !Full(row) || !row.LastChildFill || row.Children.Count != 3 ||
            row.Children[0] is not ButtonBase original || !Stock(original, "GlyphButton") ||
            DockPanel.GetDock(original) != Dock.Right || !HideAction(original) ||
            row.Children[1] is not ButtonBase pin || pin.Name != "AutoHideButton" ||
            row.Children[2] is not ContentPresenter ||
            original.GetType().Assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.ViewPresenter")?
                .GetField("CanActivateFromLeftClickProperty")?.GetValue(null) is not DependencyProperty activate)
            return null;
        return new ViewTitle(outer, header, row, original, flag, activate);
    }

    ViewTitle(ContentControl outer, ContentControl header, DockPanel row, ButtonBase original,
              DependencyProperty flag, DependencyProperty activate) : base(header, row, original, flag)
    {
        this.outer = outer;
        this.row = row;
        this.activate = activate;
    }

    protected override void Arrange() => DockPanel.SetDock(Light,
        row.FlowDirection == FlowDirection.RightToLeft ? Dock.Right : Dock.Left);

    protected override void PrepareHide(ButtonBase button)
    {
        button.SetBinding(activate, new Binding { Source = Original, Path = new PropertyPath(activate), Mode = BindingMode.OneWay });
        button.Margin = new Thickness(0, Original.Margin.Top, 0, Original.Margin.Bottom);
    }

    protected override void Insert() => row.Children.Insert(0, Light);

    protected override void Restore() { }

    protected override bool Intact(Window window) =>
        Header(window, outer) == header && header.Content is Border border && Full(border) && border.Child == row &&
        row.LastChildFill && row.Children.Count == 4 && row.Children[0] == Light && row.Children[1] == Original &&
        row.Children[2] is ButtonBase pin && pin.Name == "AutoHideButton" && row.Children[3] is ContentPresenter &&
        DockPanel.GetDock(Original) == Dock.Right &&
        DockPanel.GetDock(Light) == (row.FlowDirection == FlowDirection.RightToLeft ? Dock.Right : Dock.Left);
}

// Both shell rows use their existing Auto and star columns. Preserve their
// identities and local values across mirroring, retemplating and detach.
internal abstract class ColumnTitle : FloatingTitle
{
    protected readonly Grid grid;
    readonly ColumnDefinition edge = new() { Width = GridLength.Auto };
    readonly (FrameworkElement Child, ColumnDefinition Column, object Value)[] cells;
    bool shifted;
    protected override ButtonBase Zoom { get; }

    protected ColumnTitle(ContentControl header, Grid grid, ButtonBase hide, ButtonBase zoom, DependencyProperty flag)
        : base(header, grid, hide, flag)
    {
        this.grid = grid;
        Zoom = zoom;
        cells = new (FrameworkElement, ColumnDefinition, object)[grid.Children.Count];
        for (var i = 0; i < cells.Length; ++i)
        {
            var child = (FrameworkElement)grid.Children[i];
            cells[i] = (child, grid.ColumnDefinitions[i], child.ReadLocalValue(Grid.ColumnProperty));
        }
    }

    protected static bool RowContract(Grid grid, int count)
    {
        if (!Full(grid) || grid.RowDefinitions.Count != 0 || grid.ColumnDefinitions.Count != count ||
            grid.Children.Count != count) return false;
        for (var i = 0; i < count; ++i)
        {
            if (grid.Children[i] is not FrameworkElement child || Grid.GetColumn(child) != i ||
                Grid.GetColumnSpan(child) != 1 || BindingOperations.IsDataBound(child, Grid.ColumnProperty) ||
                (i == count - 2 ? !grid.ColumnDefinitions[i].Width.IsStar : !grid.ColumnDefinitions[i].Width.IsAuto))
                return false;
        }
        return true;
    }

    protected override void Restore()
    {
        if (grid.ColumnDefinitions.Contains(edge)) grid.ColumnDefinitions.Remove(edge);
        if (!shifted) return;
        shifted = false;
        for (int i = 0; i < cells.Length; ++i)
        {
            var cell = cells[i];
            if (Grid.GetColumn(cell.Child) != i + 1 ||
                !DependencyPropertyHelper.GetValueSource(cell.Child, Grid.ColumnProperty).IsCurrent)
                continue;
            if (cell.Value == DependencyProperty.UnsetValue) cell.Child.ClearValue(Grid.ColumnProperty);
            else cell.Child.SetValue(Grid.ColumnProperty, cell.Value);
        }
    }

    protected override void Arrange()
    {
        Restore();
        var index = grid.FlowDirection == FlowDirection.RightToLeft ? cells.Length : 0;
        grid.ColumnDefinitions.Insert(index, edge);
        Grid.SetColumn(Lights, index);
        shifted = index == 0;
        if (shifted)
            for (var i = 0; i < cells.Length; ++i)
                cells[i].Child.SetCurrentValue(Grid.ColumnProperty, i + 1);
    }

    protected bool RowIntact()
    {
        var index = grid.FlowDirection == FlowDirection.RightToLeft ? cells.Length : 0;
        var first = index == 0 ? 1 : 0;
        if (grid.RowDefinitions.Count != 0 ||
            grid.Children.Count != cells.Length + 1 || grid.Children[cells.Length] != Lights ||
            grid.ColumnDefinitions.Count != cells.Length + 1 || grid.ColumnDefinitions[index] != edge ||
            Grid.GetColumn(Lights) != index) return false;
        for (var i = 0; i < cells.Length; ++i)
        {
            var cell = cells[i];
            if (grid.Children[i] != cell.Child || grid.ColumnDefinitions[i + first] != cell.Column ||
                Grid.GetColumn(cell.Child) != i + first || Grid.GetColumnSpan(cell.Child) != 1 ||
                (i == cells.Length - 2 ? !cell.Column.Width.IsStar : !cell.Column.Width.IsAuto))
                return false;
        }
        return true;
    }
}

// A reopened tool can temporarily expose the outer system menu and window
// commands before the inner view becomes the active title. Only the command
// group is suppressed. The system menu and the view's own controls stay live.
internal sealed class ShellTitle : ColumnTitle
{
    readonly StackPanel actions;
    readonly ButtonBase minimize;
    protected override ButtonBase Minimize => minimize;

    internal static ShellTitle? Match(Window window, ContentControl title, DependencyProperty flag)
    {
        if (!(bool)title.GetValue(flag) || !Full(title) || ShellContent(window, title, Visibility.Visible) == null ||
            title.Content is not Grid row || row.TemplatedParent != window || !RowContract(row, 3) ||
            !Stock(row.Children[0], "SystemMenu") || row.Children[1] is not TextBlock { Name: "WindowTitle" } ||
            row.Children[2] is not StackPanel group || group.Orientation != Orientation.Horizontal ||
            !Full(group) || !CaptionButtons.CanSuppress(group) || group.Children.Count != 3 ||
            group.Children[0] is not ButtonBase min || min.Name != "MinimizeButton" || !Role(min, 8, "MinimizeWindow") ||
            group.Children[1] is not ButtonBase zoom || zoom.Name != "MaximizeRestoreButton" ||
            !Role(zoom, 9, "ToggleMaximizeRestoreWindow") || zoom.Visibility != Visibility.Visible ||
            group.Children[2] is not ButtonBase hide || !Role(hide, 20, "HideView") || !HideAction(hide))
            return null;
        return new ShellTitle(title, row, group, hide, min, zoom, flag);
    }

    static bool Role(ButtonBase button, int hit, string name) =>
        Stock(button, "WindowTitleBarButton") && button.GetType().GetProperty("HitTestResult")?.GetValue(button) is int value &&
        value == hit && button.Command is RoutedCommand command && command.Name == name &&
        ViewAction(button, hit == 20 ? "HideViewCommand" : name);

    ShellTitle(ContentControl title, Grid row, StackPanel actions, ButtonBase hide, ButtonBase min, ButtonBase zoom,
               DependencyProperty flag) : base(title, row, hide, zoom, flag)
    {
        this.actions = actions;
        minimize = min;
    }

    protected override void PrepareHide(ButtonBase button) =>
        button.GetType().GetProperty("HitTestResult")!.SetValue(button, 20);

    protected override void Insert() => grid.Children.Add(Lights);

    protected override void SuppressActions() => Suppress(actions, Lights);

    protected override bool Intact(Window window) =>
        ShellContent(window, header, Visibility.Visible) != null && header.Content == grid && RowIntact() &&
        actions.Orientation == Orientation.Horizontal && actions.Children.Count == 3 &&
        actions.Children[0] == minimize && actions.Children[1] == Zoom && actions.Children[2] == Original;
}

// Shell.Styles has a shared menu strip. Only the two window actions follow
// the lights. The menu and pinned-view controls stay in their original row.
internal sealed class ThemedTitle : ColumnTitle
{
    readonly ContentControl outer;
    readonly StackPanel actions;
    readonly FrameworkElement caption;
    readonly DependencyProperty activate;

    // The live shell wraps its two-column title in a second border. Keep
    // the caption and drag texture together as one column throughout.
    internal static Grid? Row(ContentControl header)
    {
        if (header.Content is not Border border || !Full(border)) return null;
        if (border.Child is Grid direct) return direct;
        return border.Name == "ToolWindowBorder" && border.TemplatedParent == header.TemplatedParent &&
            border.Child is Border { Name: "Bd" } inset && Full(inset) &&
            inset.TemplatedParent == header.TemplatedParent && inset.Child is Grid grid &&
            grid.TemplatedParent == header.TemplatedParent ? grid : null;
    }

    static bool Caption(ContentControl header, FrameworkElement text)
    {
        if (header.Content is not Border border) return false;
        if (border.Child is Grid) return text is ContentPresenter;
        return text is DockPanel dock && Full(dock) && dock.TemplatedParent == header.TemplatedParent &&
            dock.Children.Count == 2 && dock.Children[0] is ContentPresenter { Name: "Content" } presenter &&
            presenter.TemplatedParent == header.TemplatedParent && DockPanel.GetDock(presenter) == Dock.Left &&
            dock.Children[1] is System.Windows.Shapes.Rectangle { Name: "DragHandleTexture" } texture &&
            texture.TemplatedParent == header.TemplatedParent && DockPanel.GetDock(texture) == Dock.Right;
    }

    static bool Active(ButtonBase button, string field) =>
        Stock(button, "GlyphButton") && button.Visibility == Visibility.Visible && button.IsHitTestVisible &&
        (button.Style != null || (button.Width > 0 && !double.IsInfinity(button.Width))) &&
        ViewAction(button, field) &&
        DependencyPropertyHelper.GetValueSource(button, UIElement.VisibilityProperty).BaseValueSource ==
            BaseValueSource.ParentTemplateTrigger;

    internal static ThemedTitle? TryCreate(ContentControl outer, ContentControl header, Grid grid, DependencyProperty flag)
    {
        if (!RowContract(grid, 2) || grid.Children[0] is not FrameworkElement text ||
            !Caption(header, text) || grid.Children[1] is not StackPanel buttons ||
            buttons.Orientation != Orientation.Horizontal || !Full(buttons) ||
            buttons.Children.Count != 5 || buttons.Children[0] is not ButtonBase menu || menu.Name != "DropDownMenuButton" ||
            buttons.Children[1] is not ButtonBase pin || pin.Name != "AutoHideButton" ||
            buttons.Children[2] is not ButtonBase collapse || collapse.Name != "CollapseButton" ||
            buttons.Children[3] is not ButtonBase zoom || !Active(zoom, "ToggleMaximizeRestoreWindow") ||
            buttons.Children[4] is not ButtonBase hide || !Active(hide, "HideViewCommand") ||
            hide.GetType().Assembly.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.ViewPresenter")?
                .GetField("CanActivateFromLeftClickProperty")?.GetValue(null) is not DependencyProperty activate)
            return null;
        return new ThemedTitle(outer, header, grid, text, buttons, hide, zoom, flag, activate);
    }

    ThemedTitle(ContentControl outer, ContentControl header, Grid grid, FrameworkElement caption,
                StackPanel actions, ButtonBase hide, ButtonBase zoom, DependencyProperty flag, DependencyProperty activate)
        : base(header, grid, hide, zoom, flag)
    {
        this.outer = outer;
        this.actions = actions;
        this.caption = caption;
        this.activate = activate;
    }

    protected override void PrepareHide(ButtonBase button) =>
        button.SetBinding(activate, new Binding { Source = Original, Path = new PropertyPath(activate), Mode = BindingMode.OneWay });

    protected override void Insert() => grid.Children.Add(Lights);

    protected override bool Intact(Window window) =>
        ViewTitle.Header(window, outer) == header && Row(header) == grid && Caption(header, caption) &&
        RowIntact() && Full(actions) && actions.Orientation == Orientation.Horizontal &&
        actions.Children.Count == 5 && actions.Children[3] == Zoom && actions.Children[4] == Original;
}
