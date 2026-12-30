using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace Macdows.WpfInline
{
    // Borderless dialog with a shadow around a single framed page. Keep the
    // original Button as the sender of its Click event. Body actions and the
    // drag handler on the outer Border never move or change parents.
    internal sealed class ImageTitle
    {
        readonly Window window;
        readonly Grid root, page;
        internal Grid Root { get { return root; } }
        readonly Border surface;
        readonly StackPanel top;
        public readonly Image Icon;
        ImageSource resource;
        readonly bool closeGlyph;
        readonly TextBlock text;
        public readonly Panel Row;
        public readonly Button Close;
        public bool SharedGrid { get { return Row == page; } }

        ImageTitle(Window window, Grid root, Border surface, Grid page, StackPanel top,
                   Panel row, TextBlock text, Button button, Image icon)
        {
            this.window = window;
            this.root = root;
            this.surface = surface;
            this.page = page;
            this.top = top;
            Row = row;
            Icon = icon;
            resource = icon.Source;
            closeGlyph = CloseImage(resource, SharedGrid);
            this.text = text;
            Close = button;
        }

        public static bool Candidate(DependencyObject item)
        {
            var shared = item as Grid;
            if (shared != null && shared.RowDefinitions.Count == 0 && shared.ColumnDefinitions.Count == 0 &&
                shared.Children.Count >= 4 && shared.Children[0] is Label && shared.Children[1] is Button &&
                ((Button)shared.Children[1]).Content is Image && shared.Children[2] is Image) return true;
            var border = item as Border;
            var page = border == null ? null : border.Child as Grid;
            return page != null && page.RowDefinitions.Count >= 2 && page.ColumnDefinitions.Count == 0 &&
                page.Children.Count >= 2 && page.Children[0] is StackPanel &&
                Grid.GetRow(page.Children[0]) == 0 && border.CornerRadius.TopLeft > 0;
        }

        static bool Full(FrameworkElement item, bool shadow = false)
        {
            var margin = item.Margin;
            return item.Clip == null && item.HorizontalAlignment == HorizontalAlignment.Stretch &&
                double.IsNaN(item.Width) && double.IsPositiveInfinity(item.MaxWidth) &&
                (shadow ? margin.Left == margin.Right && margin.Left >= 0 : margin.Left == 0 &&
                    margin.Right == 0 && margin.Top == 0) &&
                item.RenderTransform.Value.IsIdentity && item.LayoutTransform.Value.IsIdentity;
        }

        static bool CloseImage(ImageSource image, bool direct)
        {
            if (!(image is BitmapSource)) return false;
            var bitmap = image as BitmapImage;
            var uri = bitmap != null ? bitmap.UriSource : null;
            string name = uri != null ? uri.OriginalString : image.ToString();
            if (string.IsNullOrEmpty(name) || name.IndexOfAny(new[] { '?', '#' }) >= 0) return false;
            name = name.Substring(Math.Max(name.LastIndexOf('/'), name.LastIndexOf('\\')) + 1);
            if (!name.EndsWith(".png", StringComparison.OrdinalIgnoreCase)) return false;
            if (direct && (name.Equals("closewhite.png", StringComparison.OrdinalIgnoreCase) ||
                name.Equals("closeblack.png", StringComparison.OrdinalIgnoreCase))) return true;
            var parts = name.Substring(0, name.Length - 4).Split('_', '-', ' ');
            foreach (var part in parts)
                if (part.Equals("close", StringComparison.OrdinalIgnoreCase)) return true;
            return false;
        }

        // The button name alone is insufficient. A plain Cancel action is
        // common at the bottom of an unrelated dialog.
        static bool Role(Button b, bool direct = false)
        {
            return b != null && b.GetType() == typeof(Button) &&
                (b.Name == "Close" || b.Name == "Cancel" || b.Name == "CloseButton" || b.Name == "PART_CloseButton") &&
                b.Command == null && b.CommandTarget == null && b.CommandParameter == null &&
                !BindingOperations.IsDataBound(b, ButtonBase.CommandProperty) &&
                !b.IsDefault && !b.IsCancel && b.ClickMode == ClickMode.Release &&
                (direct ? b.Content is Image && b.Name != "Cancel" && b.VerticalAlignment == VerticalAlignment.Top :
                    b.Content == null && b.HorizontalAlignment == HorizontalAlignment.Right) &&
                b.Width > 0 && b.Height > 0 &&
                b.Template != null && !b.IsKeyboardFocusWithin;
        }

        static Image Glyph(Button button)
        {
            if (VisualTreeHelper.GetChildrenCount(button) != 1) return null;
            var border = VisualTreeHelper.GetChild(button, 0) as Border;
            var image = border == null ? null : border.Child as Image;
            return image != null && image.TemplatedParent == button ? image : null;
        }

        public static ImageTitle Read(Window window)
        {
            var path = Inspect(window, null);
            return path != null && path.CanMount() ? path : null;
        }

        // Retain the path when only a style or a command changed. Such
        // changes need not schedule layout when the host restores them.
        public static ImageTitle Inspect(Window window, ImageTitle previous)
        {
            if (window.WindowStyle != WindowStyle.None || !window.AllowsTransparency) return null;
            var root = window.Content as Grid;
            if (root != null && root.Children.Count == 2 && root.Children[0] is Border &&
                root.Children[1] is Grid && Candidate(root.Children[1])) {
                var panel = (Grid)root.Children[1];
                var close = (Button)panel.Children[1];
                var glyph = (Image)close.Content;
                if (previous != null && previous.root == root && previous.surface == root.Children[0] &&
                    previous.page == panel && previous.Close == close && previous.Icon == glyph &&
                    previous.resource == glyph.Source) return previous;
                return new ImageTitle(window, root, (Border)root.Children[0], panel, null, panel, null, close, glyph);
            }
            if (root == null || root.Children.Count != 1 || !(root.Children[0] is Border) || !Candidate(root.Children[0])) return null;
            var surface = (Border)root.Children[0];
            var page = (Grid)surface.Child;
            var top = (StackPanel)page.Children[0];
            if (top.Children.Count != 1) return null;
            var grid = top.Children[0] as Grid;
            var row = (Panel)grid ?? top;
            TextBlock text = null;
            if (grid != null)
            {
                if (grid.ColumnDefinitions.Count != 0 || grid.RowDefinitions.Count != 0 ||
                    grid.Children.Count != 2 || (text = grid.Children[0] as TextBlock) == null ||
                    text.HorizontalAlignment != HorizontalAlignment.Left) return null;
            }
            var button = row.Children[row.Children.Count - 1] as Button;
            if (button == null || button.GetType() != typeof(Button)) return null;
            var icon = Glyph(button);
            if (icon == null) return null;
            if (previous != null && previous.root == root && previous.surface == surface &&
                previous.page == page && previous.top == top && previous.Row == row &&
                previous.text == text && previous.Close == button && previous.Icon == icon &&
                previous.resource == icon.Source) return previous;
            return new ImageTitle(window, root, surface, page, top, row, text, button, icon);
        }

        public void Watch(Action<FrameworkElement, DependencyProperty> watch)
        {
            foreach (var item in new FrameworkElement[] { surface, page, top, text == null ? null : Row })
            {
                if (item == null) continue;
                watch(item, UIElement.ClipProperty);
                watch(item, UIElement.RenderTransformProperty);
            }
            watch(Icon, Image.SourceProperty);
            if (SharedGrid) watch(Close, ContentControl.ContentProperty);
            watch(Close, Control.TemplateProperty);
            watch(Close, ButtonBase.CommandProperty);
            watch(Close, ButtonBase.CommandTargetProperty);
            watch(Close, ButtonBase.CommandParameterProperty);
            watch(Close, ButtonBase.ClickModeProperty);
            watch(Close, Button.IsDefaultProperty);
            watch(Close, Button.IsCancelProperty);
            watch(Close, FrameworkElement.NameProperty);
            watch(Close, UIElement.IsHitTestVisibleProperty);
        }

        public bool CanMount()
        {
            if (!Current(null) || Close.Visibility != Visibility.Visible || !Close.IsHitTestVisible)
                return false;
            if (text != null)
                foreach (UIElement item in Row.Children)
                    if (Grid.GetColumn(item) != 0 || Grid.GetColumnSpan(item) != 1 ||
                        item.ReadLocalValue(Grid.ColumnProperty) != DependencyProperty.UnsetValue ||
                        DependencyPropertyHelper.GetValueSource(item, Grid.ColumnProperty).IsAnimated)
                        return false;
            foreach (var property in CaptionPropertySuppression.Properties)
                if (DependencyPropertyHelper.GetValueSource(Close, property).IsExpression &&
                    BindingOperations.GetBindingBase(Close, property) == null) return false;
            return true;
        }

        // The title label and icon share a fixed grid with a full-page body.
        // Promote only the title to an Auto row. Leave the body in its original
        // full-page slot, including any independent popup. No child is reparented.
        Label label;
        UIElement[] body;
        RowDefinition head, rest;
        ColumnDefinition leading, trailing;
        static bool PlainCell(UIElement child)
        {
            return Grid.GetRow(child) == 0 && Grid.GetColumn(child) == 0 &&
                Grid.GetColumnSpan(child) == 1 && Grid.GetRowSpan(child) == 1 &&
                DependencyPropertyHelper.GetValueSource(child, Grid.ColumnProperty).BaseValueSource == BaseValueSource.Default &&
                DependencyPropertyHelper.GetValueSource(child, Grid.RowSpanProperty).BaseValueSource == BaseValueSource.Default &&
                DependencyPropertyHelper.GetValueSource(child, Grid.ColumnSpanProperty).BaseValueSource == BaseValueSource.Default;
        }

        public void MountGrid(Border lights)
        {
            if (!SharedGrid) return;
            label = (Label)page.Children[0];
            body = new UIElement[page.Children.Count - 2];
            for (int i = 0; i < body.Length; ++i) body[i] = page.Children[i + 2];
            head = new RowDefinition { Style = null, Height = GridLength.Auto };
            rest = new RowDefinition { Style = null };
            leading = new ColumnDefinition { Style = null };
            trailing = new ColumnDefinition { Style = null };
            page.RowDefinitions.Add(head);
            page.RowDefinitions.Add(rest);
            page.ColumnDefinitions.Add(leading);
            page.ColumnDefinitions.Add(trailing);
            foreach (var child in body) {
                Grid.SetColumnSpan(child, 2);
                Grid.SetRowSpan(child, 2);
            }
            AlignGrid(lights);
        }

        public void AlignGrid(Border lights)
        {
            if (body == null) return;
            bool rtl = page.FlowDirection == FlowDirection.RightToLeft;
            var remaining = new GridLength(1, GridUnitType.Star);
            leading.Width = rtl ? remaining : GridLength.Auto;
            trailing.Width = rtl ? GridLength.Auto : remaining;
            Grid.SetColumn(lights, rtl ? 1 : 0);
            Grid.SetColumn(label, rtl ? 0 : 1);
        }

        public void RestoreGrid(Border lights)
        {
            if (body == null) return;
            foreach (var child in body) {
                if (object.Equals(child.ReadLocalValue(Grid.ColumnSpanProperty), 2)) child.ClearValue(Grid.ColumnSpanProperty);
                if (object.Equals(child.ReadLocalValue(Grid.RowSpanProperty), 2)) child.ClearValue(Grid.RowSpanProperty);
            }
            if (object.Equals(label.ReadLocalValue(Grid.ColumnProperty), Grid.GetColumn(lights) == 0 ? 1 : 0))
                label.ClearValue(Grid.ColumnProperty);
            lights.ClearValue(Grid.ColumnProperty);
            if (page.RowDefinitions.Contains(head)) page.RowDefinitions.Remove(head);
            if (page.RowDefinitions.Contains(rest)) page.RowDefinitions.Remove(rest);
            if (page.ColumnDefinitions.Contains(leading)) page.ColumnDefinitions.Remove(leading);
            if (page.ColumnDefinitions.Contains(trailing)) page.ColumnDefinitions.Remove(trailing);
            body = null;
            label = null;
        }

        // A theme may change only the bitmap on the same button. Its source
        // watcher has already invalidated the gesture. Keep the original row.
        public void RefreshGlyph()
        {
            if (SharedGrid && closeGlyph && resource != Icon.Source && CloseImage(Icon.Source, true))
                resource = Icon.Source;
        }

        // Validate the original structure and the exclusive title space.
        bool SharedCurrent(Border lights)
        {
            if (window.ResizeMode != ResizeMode.NoResize || root.Children.Count != 2 ||
                root.Children[0] != surface || root.Children[1] != page || surface.Child != null ||
                surface.CornerRadius.TopLeft <= 0 || !Full(surface, true) ||
                !(page.Width > 0 && page.Height > 0) || page.Margin != new Thickness() || page.Clip != null ||
                page.HorizontalAlignment != HorizontalAlignment.Stretch ||
                !page.RenderTransform.Value.IsIdentity || !page.LayoutTransform.Value.IsIdentity ||
                !Role(Close, true) || Close.Content != Icon || Icon.Source != resource) return false;
            int first = lights == null ? 0 : 1;
            if (page.Children.Count < first + 4 || page.Children[first + 1] != Close ||
                !(page.Children[first + 2] is Image)) return false;
            var title = page.Children[first] as Label;
            if (title == null || title.Focusable || title.VerticalAlignment != VerticalAlignment.Top ||
                title.Content == null || title.Margin.Top != Close.Margin.Top || !PlainCell(Close)) return false;
            if (lights == null) {
                if (!PlainCell(title) || page.RowDefinitions.Count != 0 || page.ColumnDefinitions.Count != 0) return false;
            } else {
                bool rtl = page.FlowDirection == FlowDirection.RightToLeft;
                if (body == null || page.Children.Count != body.Length + 3 || label != title ||
                    page.RowDefinitions.Count != 2 || page.RowDefinitions[0] != head || page.RowDefinitions[1] != rest ||
                    !head.Height.IsAuto || !rest.Height.IsStar || page.ColumnDefinitions.Count != 2 ||
                    page.ColumnDefinitions[0] != leading || page.ColumnDefinitions[1] != trailing ||
                    !(rtl ? trailing : leading).Width.IsAuto || !(rtl ? leading : trailing).Width.IsStar ||
                    Grid.GetColumn(lights) != (rtl ? 1 : 0) || Grid.GetColumn(title) != (rtl ? 0 : 1) ||
                    Grid.GetRow(title) != 0 || Grid.GetColumnSpan(title) != 1 || Grid.GetRowSpan(title) != 1 ||
                    page.Children[0] != lights || lights.Visibility != Visibility.Visible ||
                    Close.Visibility != Visibility.Collapsed || Close.IsEnabled || Close.IsHitTestVisible) return false;
            }
            bool actions = false;
            for (int i = first + 2; i < page.Children.Count; ++i) {
                var item = page.Children[i] as FrameworkElement;
                if (item == null || (lights == null ? !PlainCell(item) :
                    body[i - 3] != item || Grid.GetRow(item) != 0 || Grid.GetColumn(item) != 0 ||
                    Grid.GetRowSpan(item) != 2 || Grid.GetColumnSpan(item) != 2)) return false;
                if (item is Popup) continue;
                if (item.Margin.Top <= title.Margin.Top || item.Clip != null ||
                    !item.LayoutTransform.Value.IsIdentity || !item.RenderTransform.Value.IsIdentity) return false;
                if (item is Button) actions = true;
                else if (!(item is Image || item is TextBlock || item is Border)) return false;
            }
            return actions;
        }

        public bool Current(Border lights)
        {
            if (!closeGlyph || window.WindowStyle != WindowStyle.None || !window.AllowsTransparency ||
                window.Content != root || surface.Parent != root ||
                root.ColumnDefinitions.Count != 0 || root.RowDefinitions.Count != 0 ||
                !Full(root) || !Entry.TitleSlot(window, root)) return false;
            if (SharedGrid) return SharedCurrent(lights);
            if (root.Children.Count != 1 || !Full(surface, true) || surface.Child != page ||
                surface.Padding != new Thickness() || !Full(page) || !Candidate(surface) ||
                page.Children[0] != top || Grid.GetRowSpan(top) != 1 || !Full(top) ||
                top.Orientation != Orientation.Vertical || page.RowDefinitions[0].Height.IsStar ||
                !Role(Close) || Close.Parent != Row || Glyph(Close) != Icon || Icon.Source != resource)
                return false;
            for (int i = 1; i < page.Children.Count; ++i)
                if (Grid.GetRow(page.Children[i]) == 0) return false;
            if (text != null && (top.Children.Count != 1 || top.Children[0] != Row || !Full(Row) ||
                Grid.GetColumnSpan(text) != 1 || Grid.GetColumnSpan(Close) != 1 ||
                text.Parent != Row || text.HorizontalAlignment != HorizontalAlignment.Left)) return false;
            if (Row.Children.Count != (text == null ? 1 : 2) + (lights == null ? 0 : 1)) return false;
            return lights == null || (lights.Parent == Row && lights.Visibility == Visibility.Visible &&
                Close.Visibility == Visibility.Collapsed && !Close.IsEnabled && !Close.IsHitTestVisible);
        }
    }
}
