using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace WindowChanger.VisualStudioResearch;

internal static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            if (args.Length == 2 && args[0] == "--floating")
                return VendorInputFixture.Run(args[1], floating: true);
            if (args.Length == 1)
                return VendorInputFixture.Run(args[0]);
            if (args.Length == 3 && args[0] == "--refresh-commands")
                return VendorInputFixture.Run(args[1], commandBridge: args[2]);
            if (args.Length == 2 && args[0] == "--refresh-policy")
                return VendorInputFixture.Run(args[1], refreshOnly: true);
            if (args.Length == 2 && args[0] == "--refresh-layers")
                return VendorInputFixture.Run(args[1], layersOnly: true);

            var root = new Border { Width = 700, Height = 40 };
            var title = new Grid();
            Grid.SetIsSharedSizeScope(title, true);
            root.Child = title;

            var layers = Enumerable.Range(0, 5).Select(_ => new Grid()).ToArray();
            foreach (var layer in layers)
                title.Children.Add(layer);
            var menu = new Button { Content = "Original menu", Width = 120 };
            var caption = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
            caption.Children.Add(new Button { Content = "Original caption control" });
            layers[0].Children.Add(menu);
            layers[4].Children.Add(caption);

            var lights = new StackPanel { Orientation = Orientation.Horizontal };
            foreach (var color in new[] { Brushes.IndianRed, Brushes.Goldenrod, Brushes.SeaGreen })
                lights.Children.Add(new Border { Width = 22, Height = 20, Background = color });

            Layout(root);
            var originalWidth = layers[0].ActualWidth;
            var lease = LeadingTitleColumn.TryAttach(title, lights) ?? throw new InvalidOperationException("Topology rejected");
            foreach (var direction in new[] { FlowDirection.LeftToRight, FlowDirection.RightToLeft, FlowDirection.LeftToRight })
            {
                title.FlowDirection = direction;
                Layout(root);
                Assert(Math.Abs(PhysicalLeft(lights, root)) < 0.01, $"Lights must occupy the physical left edge in {direction}");
                Assert(layers.All(layer => layer.Parent == title && Math.Abs(PhysicalLeft(layer, root) - lights.ActualWidth) < 0.01),
                    "All original layers must use the rest of the same title grid.");
                Assert(menu.Parent == layers[0] && menu.IsEnabled && caption.Parent == layers[4] && Grid.GetIsSharedSizeScope(title),
                    "The menu, caption group and shared-size scope must be retained.");
                Console.WriteLine($"PASS {direction}: physical leading column and intact original controls");
            }

            // The old layer can be reused by the application with an
            // explicit column equal to the temporary one.
            var reused = layers[2];
            title.Children.Remove(reused);
            Grid.SetColumn(reused, 1);
            layers[2] = new Grid();
            title.Children.Insert(2, layers[2]);
            Assert(lease.RefreshLayers() && Equals(reused.ReadLocalValue(Grid.ColumnProperty), 1),
                "A menu layer reused elsewhere must keep the application's explicit column.");
            Console.WriteLine("PASS replacing a layer preserves the old grid's explicit column");

            lease.Dispose();
            Layout(root);
            Assert(title.ColumnDefinitions.Count == 0 && lights.Parent == null &&
                layers.All(layer => layer.ReadLocalValue(Grid.ColumnProperty) == DependencyProperty.UnsetValue &&
                    Math.Abs(layer.ActualWidth - originalWidth) < 0.01), "Detach must restore the original layout.");
            Console.WriteLine("PASS detach restores the original implicit grid");

            Grid.SetColumn(layers[0], 1);
            Assert(LeadingTitleColumn.TryAttach(title, lights) == null && title.ColumnDefinitions.Count == 0,
                "A changed layer contract must leave the title untouched.");
            Console.WriteLine("PASS mismatched layer contract leaves the title unchanged");
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error);
            return 1;
        }
    }

    static void Layout(FrameworkElement root)
    {
        root.Measure(new Size(root.Width, root.Height));
        root.Arrange(new Rect(0, 0, root.Width, root.Height));
        root.UpdateLayout();
    }

    static double PhysicalLeft(FrameworkElement element, Visual root) =>
        element.TransformToAncestor(root).TransformBounds(new Rect(element.RenderSize)).Left;

    static void Assert(bool condition, string message)
    {
        if (!condition)
            throw new InvalidOperationException(message);
    }
}
