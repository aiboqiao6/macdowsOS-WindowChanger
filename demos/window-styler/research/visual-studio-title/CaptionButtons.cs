using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

namespace WindowChanger.VisualStudioResearch;

internal sealed class CaptionButtons : IDisposable
{
    const string ButtonType = "Microsoft.VisualStudio.PlatformUI.Shell.Controls.WindowTitleBarButton";
    const string CommandOwner = "Microsoft.VisualStudio.PlatformUI.Shell.Controls.ViewCommands";

    static readonly (int Hit, string Command, string Label, Color Color)[] Roles = {
        (20, "CloseWindow", "Close window", WpfLight.Red),
        (8, "MinimizeWindow", "Minimize window", WpfLight.Yellow),
        (9, "ToggleMaximizeRestoreWindow", "Maximize or restore window", WpfLight.Green),
    };

    internal StackPanel OriginalGroup { get; }
    internal StackPanel Lights { get; }
    internal event EventHandler? OriginalChanged;
    readonly DependencyPropertyDescriptor[] actionProperties;
    readonly ButtonBase[] lightButtons;
    DispatcherOperation? refresh;
    int invalid;
    bool suspended;
    bool rolesRejected;
    readonly LeadingTitleColumn layout;
    readonly ButtonBase[] originalButtons;
    readonly List<CaptionPropertySuppression> suppression = new();
    bool disposed;

    CaptionButtons(StackPanel originals, StackPanel lights, LeadingTitleColumn layout, ButtonBase[] originalButtons,
        DependencyPropertyDescriptor hitRole)
    {
        OriginalGroup = originals;
        Lights = lights;
        this.layout = layout;
        this.originalButtons = originalButtons;
        lightButtons = lights.Children.Cast<ButtonBase>().ToArray();
        var type = originalButtons[0].GetType();
        actionProperties = new[] {
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandProperty, type),
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandParameterProperty, type),
            DependencyPropertyDescriptor.FromProperty(ButtonBase.CommandTargetProperty, type),
            hitRole
        };
    }

    internal static bool CanSuppress(UIElement originals) =>
        CaptionPropertySuppression.Properties.All(property =>
        {
            // A template refresh can explicitly set the same values as the
            // original defaults. Preserve those local values across reattach.
            var source = DependencyPropertyHelper.GetValueSource(originals, property);
            if (source.IsAnimated || source.IsExpression || source.IsCurrent)
                return false;
            if (source.BaseValueSource == BaseValueSource.Default)
                return true;
            return source.BaseValueSource == BaseValueSource.Local &&
                Equals(originals.ReadLocalValue(property), property.DefaultMetadata.DefaultValue) &&
                Equals(originals.GetValue(property), property.DefaultMetadata.DefaultValue);
        });

    internal static bool CanAttach(Grid title, StackPanel originals) =>
        LeadingTitleColumn.CanAttach(title) && title.IsAncestorOf(originals) &&
        CanSuppress(originals) && FindCommands(originals) != null;

    static Dictionary<int, ButtonBase>? FindCommands(StackPanel originals)
    {
        if (originals.Name != "WindowTitleBarButtons" || originals.Orientation != Orientation.Horizontal ||
            originals.Children.Count != Roles.Length)
            return null;

        var commands = new Dictionary<int, ButtonBase>();
        PropertyInfo? hitTest = null;
        foreach (UIElement child in originals.Children)
        {
            if (child is not ButtonBase button || button.GetType().FullName != ButtonType ||
                button.GetType().Assembly.GetName().Name != "Microsoft.VisualStudio.Shell.ViewManager" ||
                button.Command is not RoutedCommand command || command.OwnerType.FullName != CommandOwner)
                return null;

            hitTest ??= button.GetType().GetProperty("HitTestResult");
            if (hitTest?.GetValue(button) is not int role ||
                !Roles.Any(expected => expected.Hit == role && expected.Command == command.Name) ||
                command.OwnerType != button.GetType().Assembly.GetType(CommandOwner) ||
                !ReferenceEquals(command.OwnerType.GetField(command.Name)?.GetValue(null), command) ||
                commands.ContainsKey(role))
                return null;
            commands.Add(role, button);
        }
        return commands;
    }

    internal static CaptionButtons? TryAttach(Grid title, StackPanel originals)
    {
        if (!title.IsAncestorOf(originals) || !CanSuppress(originals))
            return null;
        var commands = FindCommands(originals);
        if (commands == null)
            return null;

        var lights = new StackPanel { Orientation = Orientation.Horizontal, FlowDirection = FlowDirection.LeftToRight };
        var originalButtons = new ButtonBase[Roles.Length];
        for (int i = 0; i < Roles.Length; i++)
        {
            originalButtons[i] = commands[Roles[i].Hit];
            lights.Children.Add(CreateLight(i, originalButtons[i]));
        }

        var type = originalButtons[0].GetType();
        var hitRole = DependencyPropertyDescriptor.FromName("HitTestResult", type, type);
        if (hitRole == null) return null;
        var layout = LeadingTitleColumn.TryAttach(title, lights);
        if (layout == null)
            return null;

        var lease = new CaptionButtons(originals, lights, layout, originalButtons, hitRole);
        try
        {
            foreach (var original in originalButtons)
                lease.Watch(original);
            foreach (var property in CaptionPropertySuppression.Properties)
                lease.suppression.Add(new CaptionPropertySuppression(originals, property));
            return lease;
        }
        catch
        {
            lease.Dispose();
            throw;
        }
    }

    internal static void ConfigureLight(ButtonBase light, Color color)
    {
        // Ignore theme-specific horizontal metrics. The host still sizes the row.
        light.Width = light.MaxWidth = WpfLight.Slot;
        light.MinWidth = 0;
        light.Margin = new Thickness(0);
        light.Template = WpfLight.Template(color);
    }

    static ButtonBase CreateLight(int index, ButtonBase original)
    {
        var role = Roles[index];
        var light = (ButtonBase)Activator.CreateInstance(original.GetType())!;
        original.GetType().GetProperty("HitTestResult")!.SetValue(light, role.Hit);
        ConfigureLight(light, role.Color);
        if (index == 0)
            light.Margin = new Thickness(8, 0, 0, 0);
        AutomationProperties.SetName(light, role.Label);
        ToolTipService.SetToolTip(light, role.Label);
        // Automation peers can dispatch a click after the host changes the
        // route. Never put the next target on a previously published button.
        SnapshotCommand(light, original);
        return light;
    }

    void Watch(ButtonBase original)
    {
        original.Unloaded += OnOriginalUnloaded;
        foreach (var property in actionProperties) property.AddValueChanged(original, ActionChanged);
    }

    void Unwatch(ButtonBase original)
    {
        original.Unloaded -= OnOriginalUnloaded;
        foreach (var property in actionProperties) property.RemoveValueChanged(original, ActionChanged);
    }

    void OnOriginalUnloaded(object sender, RoutedEventArgs args) => OriginalChanged?.Invoke(this, EventArgs.Empty);

    // Keep the layout slot while the native owner is disabled. A queued
    // automation peer must never get its command back on re-enable.
    internal void InvalidateActions(bool disabled)
    {
        suspended = disabled;
        foreach (var source in originalButtons) ActionChanged(source, EventArgs.Empty);
        if (!suspended && invalid != 0) ScheduleRefresh();
    }

    void ActionChanged(object? sender, EventArgs args)
    {
        if (disposed || sender is not ButtonBase source) return;
        int index = Array.IndexOf(originalButtons, source);
        if (index < 0 || (invalid & (1 << index)) != 0) return;
        invalid |= 1 << index;
        if (!suspended) ScheduleRefresh();
        Retire(lightButtons[index]);
    }

    void ScheduleRefresh()
    {
        refresh ??= Lights.Dispatcher.BeginInvoke(DispatcherPriority.DataBind, new Action(() =>
        {
            refresh = null;
            if (!disposed && !suspended && invalid != 0) OriginalChanged?.Invoke(this, EventArgs.Empty);
        }));
    }

    internal static void Retire(ButtonBase button)
    {
        button.Command = null;
        button.CommandParameter = null;
        button.CommandTarget = null;
        button.IsHitTestVisible = false;
        button.IsEnabled = false;
        if (button.IsMouseCaptured) button.ReleaseMouseCapture();
    }

    internal bool RefreshOriginals()
    {
        var children = OriginalGroup.Children;
        if (disposed || children.Count != Roles.Length || Lights.Children.Count != Roles.Length || !layout.RefreshLayers())
            return false;
        bool same = invalid == 0;
        for (int i = 0; i < Roles.Length; ++i)
        {
            if (Lights.Children[i] != lightButtons[i]) return false;
            same &= children.Contains(originalButtons[i]);
        }
        if (same || suspended) return true;

        var commands = FindCommands(OriginalGroup);
        if (commands == null)
        {
            rolesRejected = true;
            return false;
        }
        for (int i = 0; i < Roles.Length; i++)
        {
            var original = commands[Roles[i].Hit];
            bool replaced = originalButtons[i] != original;
            if (!replaced && (invalid & (1 << i)) == 0) continue;
            invalid &= ~(1 << i);
            if (replaced)
            {
                Unwatch(originalButtons[i]);
                originalButtons[i] = original;
                Watch(original);
            }
            var previous = lightButtons[i];
            Retire(previous);
            lightButtons[i] = CreateLight(i, original);
            // A command can be replaced between two layout passes. Carry
            // only the measured inset into the first frame of its successor.
            if (i == 0)
                lightButtons[i].Margin = previous.Margin;
            Lights.Children.RemoveAt(i);
            Lights.Children.Insert(i, lightButtons[i]);
        }
        return true;
    }

    // A role can change back without affecting layout. While the host owns
    // the row, observe only the role and the command of the original buttons.
    internal Action? WaitForRoles(EventHandler retry)
    {
        if (!rolesRejected || originalButtons.Any(b => !OriginalGroup.Children.Contains(b))) return null;
        return ObserveRoles(originalButtons, actionProperties[0], actionProperties[3], retry);
    }

    internal static Action ObserveRoles(ButtonBase[] sources, DependencyPropertyDescriptor command,
        DependencyPropertyDescriptor? hit, EventHandler retry)
    {
        DispatcherOperation? pending = null;
        bool stopped = false;
        void Changed(object? sender, EventArgs args)
        {
            if (stopped || pending != null) return;
            pending = sources[0].Dispatcher.BeginInvoke(DispatcherPriority.DataBind, new Action(() =>
            {
                pending = null;
                if (!stopped) retry(sender, EventArgs.Empty);
            }));
        }
        void Unloaded(object sender, RoutedEventArgs args) => Stop();
        void Stop()
        {
            if (stopped) return;
            stopped = true;
            pending?.Abort();
            foreach (var source in sources)
            {
                command.RemoveValueChanged(source, Changed);
                hit?.RemoveValueChanged(source, Changed);
                source.Unloaded -= Unloaded;
            }
            sources = Array.Empty<ButtonBase>();
            pending = null;
        }
        foreach (var source in sources)
        {
            command.AddValueChanged(source, Changed);
            hit?.AddValueChanged(source, Changed);
            source.Unloaded += Unloaded;
        }
        return Stop;
    }

    internal static void SnapshotCommand(ButtonBase light, ButtonBase source)
    {
        light.CommandParameter = source.CommandParameter;
        light.CommandTarget = source.CommandTarget;
        light.Command = source.Command;
    }

    public void Dispose()
    {
        if (disposed)
            return;
        disposed = true;
        refresh?.Abort();
        refresh = null;
        OriginalChanged = null;
        foreach (var original in originalButtons) Unwatch(original);
        foreach (var light in lightButtons) Retire(light);
        layout.Dispose();
        foreach (var property in suppression)
            property.Restore();
        suppression.Clear();
    }
}
