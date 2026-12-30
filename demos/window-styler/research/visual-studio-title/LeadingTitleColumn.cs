using System;
using System.ComponentModel;
using System.Linq;
using System.Windows;
using System.Windows.Controls;

namespace WindowChanger.VisualStudioResearch;

// The existing title grid owns the shared-size scope and the layered grids.
// Keep the layers in that scope and reserve space through its columns.
internal sealed class LeadingTitleColumn : IDisposable
{
    static readonly DependencyPropertyDescriptor Direction =
        DependencyPropertyDescriptor.FromProperty(FrameworkElement.FlowDirectionProperty, typeof(Grid));

    readonly Grid title;
    readonly FrameworkElement lights;
    Grid[] layers;
    readonly ColumnDefinition lightColumn = new ColumnDefinition { Width = GridLength.Auto };
    readonly ColumnDefinition contentColumn = new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) };
    bool disposed;
    int contentIndex;

    LeadingTitleColumn(Grid title, FrameworkElement lights, Grid[] layers)
    {
        this.title = title;
        this.lights = lights;
        this.layers = layers;
    }

    static bool IsImplicitLayer(UIElement layer) =>
        layer is Grid &&
        layer.ReadLocalValue(Grid.ColumnProperty) == DependencyProperty.UnsetValue &&
        layer.ReadLocalValue(Grid.ColumnSpanProperty) == DependencyProperty.UnsetValue &&
        Grid.GetColumn(layer) == 0 && Grid.GetColumnSpan(layer) == 1;

    internal static bool CanAttach(Grid title) =>
        Grid.GetIsSharedSizeScope(title) && title.ColumnDefinitions.Count == 0 &&
        title.Children.Count == 5 && title.Children.Cast<UIElement>().All(IsImplicitLayer);

    internal static LeadingTitleColumn? TryAttach(Grid title, FrameworkElement lights)
    {
        if (lights.Parent != null || !CanAttach(title))
            return null;
        var layers = title.Children.Cast<Grid>().ToArray();

        var lease = new LeadingTitleColumn(title, lights, layers);
        try
        {
            title.ColumnDefinitions.Add(lease.contentColumn);
            title.ColumnDefinitions.Add(lease.lightColumn);
            title.Children.Add(lights);
            lease.Align(null, EventArgs.Empty);
            Direction.AddValueChanged(title, lease.Align);
            return lease;
        }
        catch
        {
            lease.Dispose();
            throw;
        }
    }

    void Align(object? sender, EventArgs args)
    {
        int lightIndex = title.FlowDirection == FlowDirection.RightToLeft ? 1 : 0;
        if (title.ColumnDefinitions.IndexOf(lightColumn) != lightIndex)
        {
            title.ColumnDefinitions.Remove(lightColumn);
            title.ColumnDefinitions.Insert(lightIndex, lightColumn);
        }

        contentIndex = 1 - lightIndex;
        Grid.SetColumn(lights, lightIndex);
        foreach (var layer in layers)
            if (layer.Parent == title && (layer.ReadLocalValue(Grid.ColumnProperty) == DependencyProperty.UnsetValue ||
                                          DependencyPropertyHelper.GetValueSource(layer, Grid.ColumnProperty).IsCurrent))
                layer.SetCurrentValue(Grid.ColumnProperty, contentIndex);
    }

    void RestoreColumn(Grid layer)
    {
        // An application may already have reused this grid with its own
        // explicit column. Only clear the temporary value we provided.
        if (Grid.GetColumn(layer) == contentIndex &&
            DependencyPropertyHelper.GetValueSource(layer, Grid.ColumnProperty).IsCurrent)
            layer.ClearValue(Grid.ColumnProperty);
    }

    internal bool RefreshLayers()
    {
        if (disposed || title.Children.Count != layers.Length + 1 || lights.Parent != title ||
            title.ColumnDefinitions.Count != 2 || title.ColumnDefinitions[contentIndex] != contentColumn ||
            title.ColumnDefinitions[1 - contentIndex] != lightColumn)
            return false;

        // The existing layout callback runs for unrelated UI too. Only build a
        // new list when one of the original five grids has actually been removed.
        foreach (var layer in layers)
            if (layer.Parent != title)
            {
                if (!ReplaceLayers())
                    return false;
                break;
            }

        foreach (var layer in layers)
        {
            if (Grid.GetColumn(layer) == contentIndex)
                continue;
            if (!IsImplicitLayer(layer))
                return false;
            layer.SetCurrentValue(Grid.ColumnProperty, contentIndex);
        }
        if (Grid.GetColumn(lights) != 1 - contentIndex)
            Grid.SetColumn(lights, 1 - contentIndex);
        if (lights.Visibility != Visibility.Visible)
            lights.Visibility = Visibility.Visible;
        return true;
    }

    bool ReplaceLayers()
    {
        var next = title.Children.OfType<Grid>().ToArray();
        if (next.Length != layers.Length || next.Any(layer => !layers.Contains(layer) && !IsImplicitLayer(layer)))
            return false;

        foreach (var previous in layers)
            if (!next.Contains(previous))
                RestoreColumn(previous);
        layers = next;
        return true;
    }

    public void Dispose()
    {
        if (disposed)
            return;
        disposed = true;
        Direction.RemoveValueChanged(title, Align);
        title.Children.Remove(lights);
        lights.ClearValue(Grid.ColumnProperty);
        foreach (var layer in layers)
            RestoreColumn(layer);
        title.ColumnDefinitions.Remove(lightColumn);
        title.ColumnDefinitions.Remove(contentColumn);
    }
}
