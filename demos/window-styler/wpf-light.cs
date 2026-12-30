using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Shapes;

namespace Macdows.WpfInline
{
    // Grid, Ribbon and PlatformUI keep their own button types and command routing.
    internal static class WpfLight
    {
        internal const double Diameter = 12;
        internal const double Slot = 20;
        internal static readonly Color Red = Color.FromRgb(255, 95, 87);
        internal static readonly Color Yellow = Color.FromRgb(255, 189, 46);
        internal static readonly Color Green = Color.FromRgb(40, 200, 64);

        // Direct HwndSource pages have no Window ancestor to supply IsActive.
        internal static readonly DependencyProperty PageActiveProperty =
            DependencyProperty.RegisterAttached("PageActive", typeof(bool), typeof(WpfLight), new PropertyMetadata(true));

        internal static ControlTemplate Template(Color color, bool directPage = false)
        {
            var dot = new FrameworkElementFactory(typeof(Ellipse), "Dot");
            dot.SetValue(FrameworkElement.StyleProperty, null);
            dot.SetValue(FrameworkElement.WidthProperty, Diameter);
            dot.SetValue(FrameworkElement.HeightProperty, Diameter);
            dot.SetValue(FrameworkElement.HorizontalAlignmentProperty, HorizontalAlignment.Center);
            dot.SetValue(FrameworkElement.VerticalAlignmentProperty, VerticalAlignment.Center);
            dot.SetValue(Shape.FillProperty, new SolidColorBrush(color));
            // Keep the hit target and its desired size independent of feedback.
            // Hidden paths are measured once, so a hover cannot move a title.
            var mark = new FrameworkElementFactory(typeof(Path), "Mark");
            mark.SetValue(FrameworkElement.StyleProperty, null);
            mark.SetValue(FrameworkElement.WidthProperty, Diameter);
            mark.SetValue(FrameworkElement.HeightProperty, Diameter);
            mark.SetValue(FrameworkElement.HorizontalAlignmentProperty, HorizontalAlignment.Center);
            mark.SetValue(FrameworkElement.VerticalAlignmentProperty, VerticalAlignment.Center);
            mark.SetValue(UIElement.IsHitTestVisibleProperty, false);
            mark.SetValue(UIElement.VisibilityProperty, Visibility.Hidden);
            mark.SetValue(Shape.StretchProperty, Stretch.None);
            mark.SetValue(Shape.StrokeThicknessProperty, 1.32);
            mark.SetValue(Shape.StrokeProperty, new SolidColorBrush(Color.FromRgb(76, 63, 49)));
            var lines = Geometry.Parse(color == Red ? "M3,3 L9,9 M3,9 L9,3" :
                color == Yellow ? "M3,6 L9,6" : "M3,6 L9,6 M6,3 L6,9");
            lines.Freeze();
            mark.SetValue(Path.DataProperty, lines);
            var face = new FrameworkElementFactory(typeof(Grid));
            face.SetValue(FrameworkElement.StyleProperty, null);
            face.SetValue(Panel.BackgroundProperty, Brushes.Transparent);
            if (directPage)
            {
                // Scale the glyph and its circle together. The input cell
                // stays full height even on compact, mirrored title rows.
                var scale = new FrameworkElementFactory(typeof(Viewbox));
                scale.SetValue(FrameworkElement.StyleProperty, null);
                scale.SetValue(FrameworkElement.MarginProperty, new Thickness(0, 2, 0, 2));
                scale.SetValue(Viewbox.StretchDirectionProperty, StretchDirection.DownOnly);
                scale.SetValue(Viewbox.StretchProperty, Stretch.Uniform);
                var symbol = new FrameworkElementFactory(typeof(Grid));
                symbol.SetValue(FrameworkElement.StyleProperty, null);
                symbol.AppendChild(dot);
                symbol.AppendChild(mark);
                scale.AppendChild(symbol);
                face.AppendChild(scale);
            }
            else
            {
                face.AppendChild(dot);
                face.AppendChild(mark);
            }
            var template = new ControlTemplate(typeof(ButtonBase)) { VisualTree = face };
            var hover = new Trigger { Property = UIElement.IsMouseOverProperty, Value = true };
            hover.Setters.Add(new Setter(UIElement.VisibilityProperty, Visibility.Visible, "Mark"));
            template.Triggers.Add(hover);
            var pressed = new Trigger { Property = ButtonBase.IsPressedProperty, Value = true };
            var dark = Color.FromRgb((byte)(color.R * 197 / 255), (byte)(color.G * 197 / 255), (byte)(color.B * 197 / 255));
            pressed.Setters.Add(new Setter(Shape.FillProperty, new SolidColorBrush(dark), "Dot"));
            pressed.Setters.Add(new Setter(UIElement.VisibilityProperty, Visibility.Visible, "Mark"));
            template.Triggers.Add(pressed);
            var active = directPage
                ? new Binding { Path = new PropertyPath(PageActiveProperty), RelativeSource = RelativeSource.Self }
                : new Binding { Path = new PropertyPath(Window.IsActiveProperty),
                    RelativeSource = new RelativeSource(RelativeSourceMode.FindAncestor, typeof(Window), 1) };
            var inactive = new DataTrigger { Binding = active, Value = false };
            inactive.Setters.Add(new Setter(Shape.FillProperty, new SolidColorBrush(Color.FromRgb(181, 181, 181)), "Dot"));
            template.Triggers.Add(inactive);
            var inactivePress = new MultiDataTrigger();
            inactivePress.Conditions.Add(new Condition(active, false));
            inactivePress.Conditions.Add(new Condition(new Binding {
                Path = new PropertyPath(ButtonBase.IsPressedProperty), RelativeSource = RelativeSource.Self }, true));
            inactivePress.Setters.Add(new Setter(Shape.FillProperty, new SolidColorBrush(Color.FromRgb(140, 140, 140)), "Dot"));
            template.Triggers.Add(inactivePress);
            var disabled = new Trigger { Property = UIElement.IsEnabledProperty, Value = false };
            disabled.Setters.Add(new Setter(Shape.FillProperty, new SolidColorBrush(Color.FromRgb(150, 150, 150)), "Dot"));
            disabled.Setters.Add(new Setter(UIElement.VisibilityProperty, Visibility.Hidden, "Mark"));
            template.Triggers.Add(disabled);
            return template;
        }
    }
}
