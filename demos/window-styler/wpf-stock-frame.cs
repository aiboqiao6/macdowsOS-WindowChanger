using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Documents;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shell;

namespace Macdows.WpfInline
{
    public static partial class Entry
    {
        // Use USER32 above a native menu on first show, or when adding
        // a WPF parent would unload an already visible document.
#if NET6_0_OR_GREATER
        [UnmanagedCallersOnly] public static int CoreProbeLoadedFrame(IntPtr value, int length)
        {
            return ProbeLoadedFrame(Marshal.PtrToStringUni(value, length));
        }
#endif
        public static int ProbeLoadedFrame(string value)
        {
            try
            {
                var source = Source(value);
                if (source == null || source.IsDisposed || !source.Dispatcher.CheckAccess()) return Unsupported;
                var target = source.RootVisual as Window;
                if (target == null) return Unsupported;
                if (!IsWindowVisible(source.Handle))
                {
                    // The native bridge checks the pending request and HMENU.
                    // Keep all custom WPF titles on their existing path.
                    var title = FindTitle(target, FindRow(target));
                    return title != null && title.Stock ? 0 : Unsupported;
                }
                return StockFrame.LoadedFrame(target, source.Handle) ? 0 : Unsupported;
            }
            catch { return Unsupported; }
        }

        // Leave Window.Content and its logical tree alone. Reuse the grid
        // from the default grip template, or dock above the presenter before
        // its initial load in the simple default template.
        sealed class StockFrame
        {
            const int Caption = 0xc00000, BorderStyle = 0x800000, SystemMenu = 0x80000;
            const int ThickFrame = 0x40000, MaxBox = 0x10000, MinBox = 0x20000;
            const int Tool = 0x80, Help = 0x400, Modal = 1;
            [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr window, int index);
            [DllImport("user32.dll")] internal static extern IntPtr GetSystemMenu(IntPtr window, bool revert);
            [DllImport("user32.dll")] internal static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
            [DllImport("user32.dll")] static extern int GetSystemMetricsForDpi(int index, uint dpi);
            [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr window);
            [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr window, IntPtr after,
                int x, int y, int width, int height, uint flags);

            // A title must never set the width of a SizeToContent dialog.
            sealed class CaptionText : Decorator
            {
                protected override Size MeasureOverride(Size available)
                {
                    var desired = base.MeasureOverride(available);
                    return new Size(0, desired.Height);
                }
            }

            readonly Window window;
            readonly IntPtr handle;
            readonly AdornerDecorator slot;
            readonly ContentPresenter content;
            // Removing this passive dock while the template is live would
            // unload the host's entire content tree. A returned dock has only
            // the original presenter and no subscription, command or padding.
            sealed class FrameDock : DockPanel { }
            readonly FrameDock frame;
            readonly Grid grid;
            readonly ResizeGrip grip;
            readonly RowDefinition titleRow, bodyRow;
            readonly Image icon = new Image { Style = null, Stretch = Stretch.Uniform };
            readonly TextBlock label = new TextBlock { Style = null, VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis, IsHitTestVisible = false };
            readonly Border lights;
            internal readonly DockPanel Row = new DockPanel { Style = null, FlowDirection = FlowDirection.LeftToRight };
            bool tool;

            internal static bool Candidate(Window target)
            {
                if (target == null || target.AllowsTransparency || WindowChrome.GetWindowChrome(target) != null)
                    return false;
                // The default ContentPresenter owns the realized view. Keep its
                // bindings and template intact when the content is a data item.
                var body = target.Content;
                if (!(body is FrameworkElement) && !(body is string) &&
                    (body == null || body is UIElement || body is ContentElement ||
                     (target.ContentTemplate == null && target.ContentTemplateSelector == null))) return false;
                var source = DependencyPropertyHelper.GetValueSource(target, Control.TemplateProperty).BaseValueSource;
                return (target.WindowStyle == WindowStyle.SingleBorderWindow || target.WindowStyle == WindowStyle.ThreeDBorderWindow ||
                        target.WindowStyle == WindowStyle.ToolWindow) &&
                    source == (target.ResizeMode == ResizeMode.CanResizeWithGrip ?
                        BaseValueSource.DefaultStyleTrigger : BaseValueSource.DefaultStyle);
            }

            // The default resize trigger wraps the presenter and its grip in
            // one Grid. Keep the grip in the template, outside our top dock.
            internal static ResizeGrip Grip(Window target)
            {
                if (target.ResizeMode != ResizeMode.CanResizeWithGrip || VisualTreeHelper.GetChildrenCount(target) != 1)
                    return null;
                var border = VisualTreeHelper.GetChild(target, 0) as Border;
                var grid = border == null ? null : border.Child as Grid;
                if (grid == null || grid.Children.Count != 2) return null;
                return TemplateGrip(target, grid, grid.Children[0] as AdornerDecorator);
            }

            static bool UnassignedRow(UIElement item)
            {
                return DependencyPropertyHelper.GetValueSource(item, Grid.RowProperty).BaseValueSource ==
                    BaseValueSource.Default;
            }

            static AdornerDecorator Slot(Window target, StockFrame active = null)
            {
                if (VisualTreeHelper.GetChildrenCount(target) != 1) return null;
                var border = VisualTreeHelper.GetChild(target, 0) as Border;
                if (border == null || border.TemplatedParent != target || border.Padding != new Thickness() ||
                    border.Margin != new Thickness()) return null;
                // A thin, uniform Window border surrounds the whole default
                // presenter. Keep it outside both the caption and the body.
                var edge = border.BorderThickness;
                if (edge != new Thickness() && (edge != target.BorderThickness || edge.Left > 1 ||
                    edge != new Thickness(edge.Left) ||
                    DependencyPropertyHelper.GetValueSource(border, Border.BorderThicknessProperty).BaseValueSource !=
                        BaseValueSource.ParentTemplate)) return null;
                var host = border.Child as AdornerDecorator;
                if (target.ResizeMode == ResizeMode.CanResizeWithGrip)
                {
                    var grid = border.Child as Grid;
                    if (grid == null || !Unobstructed(grid) || grid.HorizontalAlignment != HorizontalAlignment.Stretch ||
                        !double.IsNaN(grid.Width) || !double.IsPositiveInfinity(grid.MaxWidth)) return null;
                    if (active != null)
                    {
                        if (grid != active.grid || !active.GripCurrent()) return null;
                    }
                    else
                    {
                        var grip = Grip(target);
                        if (!DefaultGrip(target, grip) || !UnassignedRow(grid.Children[0]) || !UnassignedRow(grip))
                            return null;
                    }
                    host = grid.Children[0] as AdornerDecorator;
                }
                return host != null && host.TemplatedParent == target && host.Margin == new Thickness() ? host : null;
            }

            static ContentPresenter Presenter(AdornerDecorator host)
            {
                if (host == null) return null;
                var reusable = host.Child as FrameDock;
                if (reusable != null && reusable.LastChildFill && reusable.Children.Count == 1)
                    return reusable.Children[0] as ContentPresenter;
                // Inserting a parent above an already loaded presenter would
                // raise Unloaded even when the body itself never changed.
                var original = host.Child as ContentPresenter;
                // In the grip template the grid owns both children. Adding a
                // title row leaves the loaded presenter in its original parent.
                return original != null && (!original.IsLoaded || VisualTreeHelper.GetParent(host) is Grid)
                    ? original : null;
            }

            internal static bool LoadedFrame(Window target, IntPtr hwnd)
            {
                if (!Candidate(target) || !target.IsLoaded || !target.IsVisible || !IsWindowVisible(hwnd) ||
                    target.ResizeMode == ResizeMode.CanResizeWithGrip || GetProp(hwnd, Owner) != IntPtr.Zero)
                    return false;
                var slot = Slot(target);
                var presenter = slot == null ? null : slot.Child as ContentPresenter;
                return presenter != null && presenter.IsLoaded && presenter.TemplatedParent == target &&
                    presenter.Content == target.Content && Compatible(target, hwnd, false);
            }

            internal static bool CanMount(Window target, bool retained)
            {
                if (!Candidate(target)) return false;
                var slot = Slot(target);
                var presenter = Presenter(slot);
                if (presenter == null || presenter.TemplatedParent != target || presenter.Content != target.Content)
                    return false;
                var hwnd = new WindowInteropHelper(target).Handle;
                if (hwnd == IntPtr.Zero) return false;
                return Compatible(target, hwnd, retained);
            }

            static bool Compatible(Window target, IntPtr hwnd, bool retained)
            {
                int style = GetWindowLongW(hwnd, -16), ext = GetWindowLongW(hwnd, -20);
                int capabilities = CommandAvailable(target.ResizeMode, 2) ? ThickFrame | MinBox | MaxBox :
                    target.ResizeMode == ResizeMode.CanMinimize ? MinBox : 0;
                return (style & (Caption | SystemMenu | ThickFrame | MaxBox | MinBox | 0x40000000)) ==
                           ((retained ? BorderStyle : Caption) | SystemMenu | capabilities) &&
                    (ext & (Tool | Help | Modal)) == (target.WindowStyle == WindowStyle.ToolWindow ? Tool : 0) &&
                    GetSystemMenu(hwnd, false) != IntPtr.Zero;
            }

            internal StockFrame(Window target, IntPtr hwnd, Border strip)
            {
                window = target;
                handle = hwnd;
                lights = strip;
                slot = Slot(target);
                content = Presenter(slot);
                grid = VisualTreeHelper.GetParent(slot) as Grid;
                if (grid != null)
                {
                    grip = (ResizeGrip)grid.Children[1];
                    titleRow = new RowDefinition { Height = GridLength.Auto };
                    bodyRow = new RowDefinition();
                }
                else
                {
                    frame = slot.Child as FrameDock ?? new FrameDock { Style = null };
                    DockPanel.SetDock(Row, Dock.Top);
                }
                DockPanel.SetDock(lights, Dock.Left);
                DockPanel.SetDock(icon, Dock.Left);
                Row.Children.Add(lights);
                Row.Children.Add(icon);
                Row.Children.Add(new CaptionText { Style = null, Child = label });
                label.SetBinding(TextBlock.TextProperty, new Binding("Title") { Source = window });
                label.SetBinding(FrameworkElement.FlowDirectionProperty, new Binding("FlowDirection") { Source = window });
                Row.SetResourceReference(Panel.BackgroundProperty, SystemColors.WindowBrushKey);
                Refresh();
            }

            internal void Mount()
            {
                if (grid != null)
                {
                    grid.RowDefinitions.Add(titleRow);
                    grid.RowDefinitions.Add(bodyRow);
                    Grid.SetRow(slot, 1);
                    Grid.SetRow(grip, 1);
                    grid.Children.Add(Row);
                }
                else
                {
                    if (slot.Child == content)
                    {
                        slot.Child = null;
                        frame.Children.Add(content);
                        slot.Child = frame;
                    }
                    frame.Children.Insert(0, Row);
                }
                if (!Current()) throw new InvalidOperationException("WPF frame changed during title exchange");
            }

            bool GripCurrent()
            {
                return grid.Children.Count == 3 && grid.Children[0] == slot && grid.Children[1] == grip &&
                    grid.Children[2] == Row && slot.Child == content && grid.RowDefinitions.Count == 2 &&
                    grid.RowDefinitions[0] == titleRow && grid.RowDefinitions[1] == bodyRow &&
                    grid.ColumnDefinitions.Count == 0 && Grid.GetRow(slot) == 1 && Grid.GetRow(grip) == 1 &&
                    Grid.GetRow(Row) == 0 && DefaultGrip(window, grip);
            }

            internal bool Current()
            {
                return Candidate(window) && Slot(window, this) == slot &&
                    (grid != null || (slot.Child == frame && frame.Children.Count == 2 &&
                     frame.Children[0] == Row && frame.Children[1] == content)) &&
                    lights.Parent == Row && Row.Children.Count == 3 && Row.Children[0] == lights && window.IsAncestorOf(Row);
            }

            internal bool Mounted()
            {
                return Current() && Compatible(window, handle, true);
            }

            internal void Restore()
            {
                Row.Children.Remove(lights);
                if (grid != null)
                {
                    grid.Children.Remove(Row);
                    if (Equals(slot.ReadLocalValue(Grid.RowProperty), 1)) slot.ClearValue(Grid.RowProperty);
                    if (Equals(grip.ReadLocalValue(Grid.RowProperty), 1)) grip.ClearValue(Grid.RowProperty);
                    grid.RowDefinitions.Remove(bodyRow);
                    grid.RowDefinitions.Remove(titleRow);
                    return;
                }
                frame.Children.Remove(Row);
                frame.ClearValue(FrameworkElement.MarginProperty);
                if (slot.Child == null && content.Parent == null) slot.Child = content;
            }

            internal static void UpdateFrame(IntPtr hwnd)
            {
                // SWP_FRAMECHANGED only. USER32 owns position and size.
                SetWindowPos(hwnd, IntPtr.Zero, 0, 0, 0, 0, 0x0037);
            }

            internal void Refresh()
            {
                tool = window.WindowStyle == WindowStyle.ToolWindow;
                uint dpi = GetDpiForWindow(handle);
                if (dpi == 0) return;
                double unit = 96.0 / dpi;
                // SM_CYCAPTION / SM_CYSMCAPTION. The remaining thin frame
                // replaces the fixed frame, so preserve its original padding.
                double height = GetSystemMetricsForDpi(tool ? 51 : 4, dpi) * unit;
                Thickness overhang = new Thickness();
                // A sizing frame keeps all four resize edges.
                if (frame != null)
                {
                    if (CommandAvailable(window.ResizeMode, 2)) frame.ClearValue(FrameworkElement.MarginProperty);
                    else
                    {
                        double x = (GetSystemMetricsForDpi(7, dpi) - GetSystemMetricsForDpi(5, dpi)) * unit;
                        double y = (GetSystemMetricsForDpi(8, dpi) - GetSystemMetricsForDpi(6, dpi)) * unit;
                        frame.Margin = new Thickness(x, y, x, y);
                        // The restored frame margin belongs to the presenter.
                        // Fill the old caption edge without moving its body.
                        overhang = new Thickness(-x, -y, -x, 0);
                        height += y;
                    }
                }
                Row.Margin = overhang;
                Row.Height = height;
                label.SetResourceReference(TextBlock.FontFamilyProperty, tool ? SystemFonts.SmallCaptionFontFamilyKey : SystemFonts.CaptionFontFamilyKey);
                label.SetResourceReference(TextBlock.FontSizeProperty, tool ? SystemFonts.SmallCaptionFontSizeKey : SystemFonts.CaptionFontSizeKey);
                label.SetResourceReference(TextBlock.ForegroundProperty, window.IsActive ? SystemColors.WindowTextBrushKey : SystemColors.GrayTextBrushKey);
                if (!tool)
                {
                    icon.Width = GetSystemMetricsForDpi(49, dpi) * unit;
                    icon.Height = GetSystemMetricsForDpi(50, dpi) * unit;
                    icon.Source = window.Icon;
                    if (icon.Source == null)
                    {
                        var image = SendMessage(handle, 0x007F, new IntPtr(2), IntPtr.Zero); // WM_GETICON, ICON_SMALL2
                        if (image != IntPtr.Zero)
                            icon.Source = Imaging.CreateBitmapSourceFromHIcon(image, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
                    }
                }
                icon.Visibility = tool || icon.Source == null ? Visibility.Collapsed : Visibility.Visible;
            }

            internal bool HasRole(int role)
            {
                if (role == 0) return true;
                return !tool && CommandAvailable(window.ResizeMode, role);
            }

            // Only interpret an incoming native hit query. DockPanel performs
            // all placement, including the physical left edge under RTL.
            internal int Hit(IntPtr location)
            {
                int pos = unchecked((int)location.ToInt64());
                var screen = new Point(unchecked((short)pos), (short)(pos >> 16));
                var item = Row.InputHitTest(Row.PointFromScreen(screen));
                return item == icon ? 3 : item == Row ? 2 : 0; // HTSYSMENU, HTCAPTION
            }
        }

        sealed partial class Lease
        {
            bool stockWindow;
            StockFrame stock;
            ResizeGrip stockGrip;
            Border stockBorder;
            static readonly DependencyPropertyDescriptor stockTemplate =
                DependencyPropertyDescriptor.FromProperty(Control.TemplateProperty, typeof(Window));
            static readonly DependencyPropertyDescriptor stockChrome =
                DependencyPropertyDescriptor.FromProperty(WindowChrome.WindowChromeProperty, typeof(Window));

            void StockDialogSized(object sender, SizeChangedEventArgs args)
            {
                ((Window)sender).SizeChanged -= StockDialogSized;
                DialogInitialized(sender, args);
            }

            void StockTemplateChanged(object sender, EventArgs args)
            {
                // A replacement template has no presenter until WPF builds it.
                // Only the first layout after that change needs inspection.
                if (stopped) return;
                window.LayoutUpdated -= TitleLayoutUpdated;
                window.LayoutUpdated += TitleLayoutUpdated;
                QueueRebind();
            }

            // A dismissed system menu can leave the inactive zoom entry gray
            // before this lease starts. Match only that exact menu and pair.
            // A later permission change permanently retires the exception.
            const uint MaximizeCommand = 0xf030u, RestoreCommand = 0xf120u;
            IntPtr initialZoomMenu;
            uint initialCommand, initialFlags;

            void CaptureInitialZoomMenu()
            {
                if (window.WindowState == WindowState.Minimized || !CommandAvailable(window.ResizeMode, 2)) return;
                var menu = StockFrame.GetSystemMenu(hwnd, false);
                if (menu == IntPtr.Zero) return;
                initialCommand = window.WindowState == WindowState.Maximized ? MaximizeCommand : RestoreCommand;
                initialFlags = StockFrame.GetMenuState(menu, initialCommand, 0);
                uint other = initialCommand == MaximizeCommand ? RestoreCommand : MaximizeCommand;
                if (initialFlags != uint.MaxValue && (initialFlags & 3) == 3 &&
                    (StockFrame.GetMenuState(menu, other, 0) & 3) == 0) initialZoomMenu = menu;
            }

            bool SystemAvailable(int role)
            {
                var menu = StockFrame.GetSystemMenu(hwnd, false);
                if (initialZoomMenu != IntPtr.Zero && (initialZoomMenu != menu ||
                    StockFrame.GetMenuState(menu, initialCommand, 0) != initialFlags ||
                    (StockFrame.GetMenuState(menu, initialCommand == MaximizeCommand ? RestoreCommand : MaximizeCommand, 0) & 3) != 0))
                    initialZoomMenu = IntPtr.Zero;
                if (menu == IntPtr.Zero) return false;
                uint command = role == 0 ? 0xf060u : role == 1 ? 0xf020u :
                    window.WindowState == WindowState.Maximized ? RestoreCommand : MaximizeCommand;
                return (StockFrame.GetMenuState(menu, command, 0) & 3) == 0 ||
                    (initialZoomMenu == menu && command == initialCommand && window.WindowState != WindowState.Minimized);
            }

            [DllImport("user32.dll")] static extern uint EnableMenuItem(IntPtr menu, uint command, uint flags);
            IntPtr systemPopup;
            uint inactiveCommand, beforePopup;
            bool systemInitialized, popupShown;

            // USER32 grays the currently redundant command between ENTERMENULOOP
            // and INITMENU, but leaves that snapshot in place after cancellation.
            // Undo only that transition, before a later state change needs it.
            void SystemPopupMessage(int message, IntPtr menu)
            {
                if (message == 0x0211) // WM_ENTERMENULOOP
                {
                    systemInitialized = popupShown = false;
                    systemPopup = StockFrame.GetSystemMenu(hwnd, false);
                    inactiveCommand = window.WindowState == WindowState.Maximized ? 0xf030u : 0xf120u;
                    if (systemPopup != IntPtr.Zero)
                    {
                        beforePopup = StockFrame.GetMenuState(systemPopup, inactiveCommand, 0);
                        if ((beforePopup & 3) != 0) systemPopup = IntPtr.Zero;
                    }
                }
                else if (systemPopup != IntPtr.Zero)
                {
                    if (message == 0x0116) // WM_INITMENU
                        systemInitialized = StockFrame.GetMenuState(systemPopup, inactiveCommand, 0) == (beforePopup | 3);
                    else if (message == 0x0117 && menu == systemPopup)
                        popupShown = systemInitialized;
                    else if (message == 0x0212) // WM_EXITMENULOOP
                    {
                        var original = systemPopup;
                        systemPopup = IntPtr.Zero;
                        if (popupShown && original == StockFrame.GetSystemMenu(hwnd, false) &&
                            StockFrame.GetMenuState(original, inactiveCommand, 0) == (beforePopup | 3))
                            EnableMenuItem(original, inactiveCommand, 0);
                    }
                }
                if (message == 0x0117 || message == 0x0125 || message == 0x0212)
                {
                    if (stockWindow) StockCommands();
                    else RefreshCommands();
                }
            }

            // The title is arranged by WPF in DIPs. A narrow row keeps
            // only real commands. Recheck only when its capacity changes.
            const double FullStockWidth = 100;
            void StockWidthChanged(object sender, SizeChangedEventArgs args)
            {
                if (!stopped && stock != null && sender == stock.Row && args.WidthChanged &&
                    (args.PreviousSize.Width >= FullStockWidth) != (args.NewSize.Width >= FullStockWidth))
                    StockCommands();
            }

            void StockCommands()
            {
                if (stock == null) return;
                bool reserve = stock.Row.ActualWidth >= FullStockWidth;
                for (int i = 0; i < controls.Length; ++i)
                {
                    var button = controls[i];
                    bool present = stock.HasRole(i);
                    button.Visibility = (present || reserve) ? Visibility.Visible : Visibility.Collapsed;
                    button.IsEnabled = present && SystemAvailable(i);
                }
            }

            internal void StockClick(CaptionLight light)
            {
                if (stopped || changing || !nativeCaption.RetiredFrame || !light.IsVisible ||
                    !light.IsEnabled || !IsWindowEnabled(hwnd)) return;
                if (stock != null)
                {
                    if (!stock.Mounted() || !stock.HasRole(light.Role)) return;
                }
                else if (!NativeGroup || !GroupCurrent() || !CommandAvailable(window.ResizeMode, light.Role)) return;
                if (!SystemAvailable(light.Role)) return;
                if (light.Role == 0) SystemCommands.CloseWindow(window);
                else if (light.Role == 1) SystemCommands.MinimizeWindow(window);
                else if (window.WindowState == WindowState.Maximized) SystemCommands.RestoreWindow(window);
                else SystemCommands.MaximizeWindow(window);
            }

            void UnmountStock()
            {
                CancelTitlePress();
                foreach (var light in controls) { light.StockOwner = null; light.IsEnabled = false; }
                var old = stock;
                stock = null;
                row = null;
                if (old != null)
                {
                    old.Row.SizeChanged -= StockWidthChanged;
                    old.Restore();
                }
            }

            // Loaded can pin ActualHeight/Width as minimums. Keep auto-sizing
            // active and measure after USER32 commits the new insets, before
            // WPF can render an unarranged title during WM_SIZE. The normal
            // source hook is not installed yet on the first attachment.
            void LayoutAutoFrame()
            {
                bool pending = true;
                Exception failure = null;
                HwndSourceHook committed = delegate(IntPtr h, int message, IntPtr w, IntPtr l, ref bool handled)
                {
                    if (message == 0x0047 && pending && !stopped && !source.IsDisposed) // WM_WINDOWPOSCHANGED
                    {
                        pending = false;
                        try { window.UpdateLayout(); }
                        catch (Exception error) { failure = error; }
                    }
                    return IntPtr.Zero;
                };
                source.AddHook(committed);
                try { StockFrame.UpdateFrame(hwnd); }
                finally { if (!source.IsDisposed) source.RemoveHook(committed); }
                if (failure != null) throw new InvalidOperationException("WPF frame layout failed", failure);
                if (!stopped && !source.IsDisposed) window.UpdateLayout();
            }

            void RebindStock()
            {
                CancelTitlePress();
                // A ResizeMode change replaces the default template. The
                // DataBind callback can run after WPF removed the old tree
                // but before measure created the new presenter. Materialize
                // only the matching framework template before releasing it.
                if (stock != null && nativeCaption.RetiredFrame && StockFrame.Candidate(window) &&
                    VisualTreeHelper.GetChildrenCount(window) == 0)
                {
                    window.ApplyTemplate();
                    if (stopped || source.IsDisposed) return;
                }
                if (stock != null && nativeCaption.RetiredFrame && stock.Mounted())
                {
                    stock.Refresh();
                    StockCommands();
                    return;
                }
                bool retained = nativeCaption.RetiredFrame;
                UnmountStock();
                var grip = StockFrame.Grip(window);
                var outer = VisualTreeHelper.GetChildrenCount(window) == 1 ?
                    VisualTreeHelper.GetChild(window, 0) as Border : null;
                if (grip != stockGrip || outer != stockBorder)
                {
                    ObserveRole(null);
                    stockGrip = grip;
                    stockBorder = outer;
                    if (outer != null && outer.TemplatedParent == window)
                    {
                        WatchSlotProperty(outer, Border.BorderThicknessProperty);
                        WatchSlotProperty(outer, Border.PaddingProperty);
                        WatchSlotProperty(outer, FrameworkElement.MarginProperty);
                    }
                    if (grip != null)
                    {
                        WatchGrip(grip);
                        var grid = (Grid)VisualTreeHelper.GetParent(grip);
                        WatchSlotProperty(grid.Children[0], Grid.RowProperty);
                        WatchSlotProperty(grip, Grid.RowProperty);
                        WatchSlotProperty(grid, FrameworkElement.HorizontalAlignmentProperty);
                        WatchSlotProperty(grid, FrameworkElement.WidthProperty);
                        WatchSlotProperty(grid, FrameworkElement.MaxWidthProperty);
                        WatchSlotProperty(grid, FrameworkElement.MarginProperty);
                        WatchSlotProperty(grid, FrameworkElement.LayoutTransformProperty);
                        WatchSlotProperty(grid, UIElement.RenderTransformProperty);
                        WatchSlotProperty(grid, UIElement.ClipProperty);
                    }
                }
                if (StockFrame.CanMount(window, retained))
                {
                    lights.Padding = CompactPadding;
                    stock = new StockFrame(window, hwnd, lights);
                    stock.Mount();
                    row = stock.Row;
                    stock.Row.SizeChanged += StockWidthChanged;
                    foreach (var light in controls) light.StockOwner = this;
                    SyncNativeCaption();
                    if (!nativeCaption.RetiredFrame) throw new InvalidOperationException("Missing WPF native frame");
                    StockCommands();
                    if (!retained)
                    {
                        if (source.SizeToContent != SizeToContent.Manual && !IsWindowVisible(hwnd))
                        {
                            LayoutAutoFrame();
                            return;
                        }
                        // Complete the first layout before SWP_FRAMECHANGED can render.
                        // The source still sees the old non-client insets until that
                        // message. Let it auto-size only after USER32 has updated them.
                        var sizing = source.SizeToContent;
                        if (sizing != SizeToContent.Manual) source.SizeToContent = SizeToContent.Manual;
                        try
                        {
                            window.UpdateLayout();
                            if (!stopped && !source.IsDisposed) StockFrame.UpdateFrame(hwnd);
                        }
                        finally
                        {
                            if (sizing != SizeToContent.Manual && !source.IsDisposed &&
                                source.SizeToContent == SizeToContent.Manual && window.SizeToContent == sizing)
                                source.SizeToContent = sizing;
                        }
                    }
                }
                else if (retained)
                {
                    SyncNativeCaption();
                    StockFrame.UpdateFrame(hwnd);
                }
            }

            void StockMessage(int message, IntPtr w, IntPtr l, ref bool handled, out IntPtr result)
            {
                result = IntPtr.Zero;
                if (changing || stopped) return;
                if (message == 0x0084 && stock != null && nativeCaption.RetiredFrame && stock.Current())
                {
                    int hit = stock.Hit(l);
                    if (hit != 0) { result = new IntPtr(hit); handled = true; }
                }
                else if (message == 0x007D || message == 0x031A || message == 0x02E0 || message == 0x001A ||
                         message == 0x0080 || message == 0x0006) QueueRebind();
            }
        }
    }
}

