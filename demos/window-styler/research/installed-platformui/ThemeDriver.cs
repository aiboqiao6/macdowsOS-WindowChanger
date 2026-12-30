using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Themes = Microsoft.Internal.VisualStudio.Shell.Interop;

namespace System.Runtime.CompilerServices
{
    [AttributeUsage(AttributeTargets.Method)]
    internal sealed class ModuleInitializerAttribute : Attribute { }
}

// Kept outside the shipped bridge. Applying a theme through the remote COM
// proxy can hold VS's subscriber lock on a worker while the UI thread needs it.
internal static class ThemeDriver
{
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr w, uint msg, IntPtr arg, IntPtr data);
    [StructLayout(LayoutKind.Sequential)] struct Bounds { public int Left, Top, Right, Bottom; }
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr hwnd, out Bounds bounds);
    static uint request;
    static string log = "";
    static readonly Guid Blue = new("a4d6a176-b948-4b29-8c66-53c97a1ed7d0");
    static readonly Guid Dark = new("1ded0138-47ce-435e-84ef-9ec1f439b749");

    [ModuleInitializer]
    internal static void Initialize()
    {
        if (!Guid.TryParse(Environment.GetEnvironmentVariable("WINDOWCHANGER_LAB_THEME"), out var token) ||
            !Environment.GetCommandLineArgs().Contains("WindowChangerLayoutLab")) return;
        var path = Environment.GetEnvironmentVariable("MACDOWS_VS_TITLE_RESEARCH_LOG");
        if (string.IsNullOrEmpty(path)) return;
        log = Path.Combine(Path.GetDirectoryName(path), "theme-frames.log");
        if (Environment.GetEnvironmentVariable("WINDOWCHANGER_LAB_RIBBON") is "1" or "2") {
            request = RegisterWindowMessage("WindowChanger.Test.Ribbon." + token);
            var app = Application.Current;
            if (app == null || request == 0) return;
            app.Dispatcher.BeginInvoke(new Action(() => {
                EventManager.RegisterClassHandler(typeof(Window), FrameworkElement.LoadedEvent,
                    new RoutedEventHandler(ObserveMain));
                if (app.MainWindow != null) ObserveMain(app.MainWindow, new RoutedEventArgs());
            }));
            return;
        }
        request = RegisterWindowMessage("WindowChanger.Test.Theme." + token);
        if (request != 0)
            EventManager.RegisterClassHandler(typeof(Window), FrameworkElement.LoadedEvent, new RoutedEventHandler(Loaded));
    }

    static void Record(string text) => File.AppendAllText(log, text + Environment.NewLine);

    [DllImport("RibbonObjects.dll", CharSet=CharSet.Unicode, ExactSpelling=true)]
    static extern int DescribeRibbon(IntPtr main,IntPtr ribbon,int action,System.Text.StringBuilder report,int count);

    static void ObserveMain(object sender,RoutedEventArgs args)
    {
        if (sender is not Window window || window != Application.Current?.MainWindow ||
            PresentationSource.FromVisual(window) is not HwndSource source) return;
        source.RemoveHook(RibbonQuery);
        source.AddHook(RibbonQuery);
        Record($"watch main {source.Handle}");
    }

    static IntPtr RibbonQuery(IntPtr main,int message,IntPtr ribbon,IntPtr data,ref bool handled)
    {
        if ((uint)message != request || data.ToInt64() is < 0 or > 3 ||
            (data != IntPtr.Zero && Environment.GetEnvironmentVariable("WINDOWCHANGER_LAB_RIBBON") != "2"))
            return IntPtr.Zero;
        handled = true;
        try {
            var report = new System.Text.StringBuilder(1024);
            int result = DescribeRibbon(main,ribbon,data.ToInt32(),report,report.Capacity);
            Record($"ribbon lookup result={result} {report}");
            return (IntPtr)result;
        } catch (Exception e) { Record("FAIL ribbon lookup " + e); return IntPtr.Zero; }
    }

    static void Loaded(object sender, RoutedEventArgs args)
    {
        if (sender is not Window window || window.GetType().Name != "FloatingWindow" ||
            PresentationSource.FromVisual(window) is not HwndSource source) return;
        source.RemoveHook(Command);
        source.AddHook(Command);
        Record($"watch {source.Handle}");
        if (Environment.GetEnvironmentVariable("WINDOWCHANGER_LAB_TABS") == "1") ObserveHeaders(window,source);
    }

    // Observe the first composition callback for each distinct tool header.
    // Follow the host button, so a missing adapter match is also observable.
    static void ObserveHeaders(Window window, HwndSource source)
    {
        ButtonBase? last = null;
        object? parameter = null;
        EventHandler? first = null;
        void Layout(object? sender, EventArgs args) {
            if (!window.IsVisible || source.IsDisposed) return;
            var hide = Buttons(window).FirstOrDefault(b=>b.Name=="HideButton" &&
                b.TemplatedParent is Control {IsVisible:true} header && header.GetType().Name=="ViewHeader");
            if (hide == null || (last==hide && parameter==hide.CommandParameter)) return;
            last=hide;
            parameter=hide.CommandParameter;
            if (first!=null) return;
            first = (_,_) => {
                CompositionTarget.Rendering -= first;
                first = null;
                if (source.IsDisposed || !window.IsVisible || last?.TemplatedParent is not Control { IsVisible:true } header) return;
                try { CheckFrame(window,source.Handle,header.TemplatedParent.GetType().Name); }
                catch (Exception e) { Record("FAIL header " + e); }
            };
            CompositionTarget.Rendering += first;
        }
        window.LayoutUpdated += Layout;
        window.Closed += (_,_) => {
            window.LayoutUpdated -= Layout;
            if (first!=null) CompositionTarget.Rendering -= first;
        };
        Layout(null,EventArgs.Empty);
    }

    static void TraceTitle(Window window, IntPtr hwnd)
    {
        var path = Path.Combine(Path.GetDirectoryName(log),"title-structure.log");
        using var trace = new StreamWriter(path,true);
        trace.WriteLine($"floating {hwnd}");
        var outer=window.Template?.FindName("TitleBar",window) as ContentControl;
        var inner=outer==null?null:WindowChanger.VisualStudioResearch.ViewTitle.Header(window,outer);
        trace.WriteLine($"outer={outer?.Visibility} header={inner?.Name}");
        foreach (var button in Buttons(window).Where(b=>b.Name=="HideButton")) {
            for (DependencyObject? d=button;d is FrameworkElement el;d=VisualTreeHelper.GetParent(el)) {
                var children = Enumerable.Range(0,VisualTreeHelper.GetChildrenCount(d))
                    .Select(k=>VisualTreeHelper.GetChild(d,k)).OfType<FrameworkElement>();
                var mark=d.GetType().GetField("IsWindowTitleBarProperty")?.GetValue(null) as DependencyProperty;
                trace.WriteLine($"{d.GetType().Name} {el.Name} {el.Visibility} hit={el.IsHitTestVisible} margin={el.Margin} align={el.HorizontalAlignment} width={el.Width} max={el.MaxWidth} template={el.TemplatedParent?.GetType().Name} source={DependencyPropertyHelper.GetValueSource(el,UIElement.VisibilityProperty).BaseValueSource} title={(mark!=null?el.GetValue(mark):null)}");
                if(el is Grid grid) trace.WriteLine("rows="+string.Join(",",grid.RowDefinitions.Select(r=>r.Height))+" columns="+string.Join(",",grid.ColumnDefinitions.Select(c=>c.Width)));
                trace.WriteLine(string.Join(", ",children.Take(10).Select(c=>$"{c.GetType().Name} {c.Name} r{Grid.GetRow(c)} c{Grid.GetColumn(c)} {c.Visibility}")));
            }
        }
    }

    static IntPtr Command(IntPtr hwnd, int id, IntPtr arg, IntPtr data, ref bool handled)
    {
        if (unchecked((uint)id) != request || arg.ToInt64() is < 1 or > 7 ||
            HwndSource.FromHwnd(hwnd)?.RootVisual is not Window window) return IntPtr.Zero;
        handled = true;
        if (arg.ToInt64()==7) {
            try { TraceTitle(window,hwnd); } catch(Exception e) { Record("FAIL trace " + e); }
            return new IntPtr(1);
        }
        window.Dispatcher.BeginInvoke(DispatcherPriority.Normal, new Action(() => {
            if (arg.ToInt64() <= 2) Apply(window, hwnd, arg.ToInt64() == 1 ? Blue : Dark);
            else Mirror(window, hwnd, arg.ToInt64() % 2 == 1 ? FlowDirection.RightToLeft : FlowDirection.LeftToRight, arg.ToInt64() >= 5);
        }));
        return new IntPtr(1);
    }

    // Only the test observer reads geometry. Production placement uses Grid columns.
    static double Left(FrameworkElement child, FrameworkElement root)
    {
        var bounds = child.TransformToAncestor(root).TransformBounds(new Rect(child.RenderSize));
        return root.FlowDirection == FlowDirection.RightToLeft ? root.ActualWidth - bounds.Right : bounds.Left;
    }

    static void CheckFrame(Window window, IntPtr hwnd, string phase)
    {
        var metric = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
        long Read(int key) => SendMessage(hwnd,metric,new IntPtr(key),IntPtr.Zero).ToInt64();
        var buttons = Buttons(window).Where(b => b.IsVisible && b.IsEnabled && b.IsHitTestVisible).ToArray();
        var red = buttons.Single(b => AutomationProperties.GetName(b) == "Hide view");
        var green = buttons.Single(b => AutomationProperties.GetName(b) == "Maximize or restore window");
        var menu = buttons.Single(b => b.Name=="DropDownMenuButton");
        var row = (Grid)((FrameworkElement)red.Parent).Parent;
        if (!GetWindowRect(hwnd,out var bounds)) throw new InvalidOperationException("Missing test window");
        Rect Screen(FrameworkElement element) => new Rect(element.PointToScreen(new Point()),
            element.PointToScreen(new Point(element.ActualWidth,element.ActualHeight)));
        bool Hit(ButtonBase button) {
            var point = button.TranslatePoint(new Point(button.ActualWidth/2,button.ActualHeight/2),window);
            var target = window.InputHitTest(point) as DependencyObject;
            return target != null && (target==button || button.IsAncestorOf(target));
        }
        var hideBox = Screen(red);
        var zoomBox = Screen(green);
        var menuBox = Screen(menu);
        double gap = hideBox.Left - bounds.Left, cell = Left(red,row);
        bool ready = gap >= 0 && gap < hideBox.Width && cell>=-1 && cell<1 &&
            hideBox.Right <= zoomBox.Left && zoomBox.Width > 0 && menuBox.Left >= zoomBox.Right &&
            row.FlowDirection == window.FlowDirection && Hit(red) && Hit(green) && Hit(menu) &&
            Read(9)>0 && Read(10)>0 && Read(12)==0 && Read(15)==0;
        Record($"frame {hwnd} {phase} gap={gap} rowLeft={cell} width={hideBox.Width} zoom={zoomBox.Left-bounds.Left} menu={menuBox.Left-bounds.Left} hits={Hit(red)},{Hit(green)},{Hit(menu)} row={row.FlowDirection} ready={ready}");
    }

    // The installed document uses the three-command outer shell, not the
    // dropdown menu inside a tool view. Inspect its actual title row.
    static void CheckDocumentFrame(Window window, IntPtr hwnd, FlowDirection direction, bool detached)
    {
        var header = (ContentControl)window.Template.FindName("TitleBar", window);
        var row = (Grid)header.Content;
        var menu = (FrameworkElement)row.Children[0];
        var originals = (StackPanel)row.Children[2];
        var source = originals.Children.OfType<ButtonBase>().ToArray();
        var phase = (detached ? "detached-" : "") + direction;
        bool Hit(FrameworkElement item) {
            if (item.ActualWidth <= 0 || item.ActualHeight <= 0) return false;
            var point = item.TranslatePoint(new Point(item.ActualWidth/2,item.ActualHeight/2),window);
            var target = window.InputHitTest(point) as DependencyObject;
            return target != null && (target == item || item.IsAncestorOf(target));
        }
        bool menuReady = menu.GetType().Name=="SystemMenu" && menu.IsVisible && menu.IsEnabled && Hit(menu);
        bool ready = row.FlowDirection==direction && source.Length==3 && menuReady;
        string detail;
        if (detached)
        {
            ready &= row.Children.Count==3 && row.ColumnDefinitions.Count==3 &&
                source.All(b=>b.IsVisible && b.IsEnabled && b.IsHitTestVisible && Hit(b));
            detail = "originals=" + source.Count(b=>b.IsVisible && b.IsEnabled && b.IsHitTestVisible);
        }
        else
        {
            var strip = (StackPanel)row.Children[3];
            var controls = strip.Children.OfType<ButtonBase>().ToArray();
            var cell = Left(controls[0],row);
            var expected = new[]{ "Hide view", "Minimize window", "Maximize or restore window" };
            bool edge = Grid.GetColumn(strip)==(direction==FlowDirection.RightToLeft ? 3 : 0) &&
                row.ColumnDefinitions.Count==4 && Math.Abs(cell)<1;
            bool ordered = controls.Length==3 && controls.Select(b=>AutomationProperties.GetName(b)).SequenceEqual(expected) &&
                Left(controls[0],row) + controls[0].ActualWidth <= Left(controls[1],row)+0.5 &&
                Left(controls[1],row) + controls[1].ActualWidth <= Left(controls[2],row)+0.5;
            bool hits = controls.All(b=>b.IsVisible && b.IsEnabled && b.IsHitTestVisible && Hit(b));
            bool suppressed = source.All(b=>!b.IsVisible && !b.IsEnabled && !b.IsHitTestVisible);
            ready &= edge && ordered && hits && suppressed;
            detail = $"column={Grid.GetColumn(strip)} rowLeft={cell} ordered={ordered} hits={hits} suppressed={suppressed}";
        }
        Record($"frame {hwnd} {phase} {detail} menu={menuReady} menuLeft={Left(menu,row)} ready={ready}");
    }

    static void Mirror(Window window, IntPtr hwnd, FlowDirection direction, bool detached)
    {
        EventHandler? render = null;
        try {
            window.Dispatcher.VerifyAccess();
            if (window.FlowDirection == direction) throw new InvalidOperationException("Direction already active");
            render = (_, _) => {
                CompositionTarget.Rendering -= render;
                try {
                    if (window.FlowDirection != direction) throw new InvalidOperationException("Direction reverted");
                    if (Environment.GetEnvironmentVariable("WINDOWCHANGER_LAB_DOCUMENT") == "1")
                        CheckDocumentFrame(window, hwnd, direction, detached);
                    else if (!detached) CheckFrame(window,hwnd,direction.ToString());
                    else {
                        var originals = Buttons(window).Where(b => b.IsVisible && b.IsEnabled && b.IsHitTestVisible).ToArray();
                        bool ready = new[] { "HideButton", "MaximizeRestoreButton", "DropDownMenuButton" }
                            .All(name => originals.Any(b => b.Name==name)) &&
                            !originals.Any(b => AutomationProperties.GetName(b)=="Hide view");
                        Record($"frame {hwnd} detached-{direction} ready={ready}");
                    }
                } catch (Exception e) { Record("FAIL frame " + e); }
            };
            CompositionTarget.Rendering += render;
            window.SetCurrentValue(FrameworkElement.FlowDirectionProperty,direction);
        } catch (Exception e) {
            if (render != null) CompositionTarget.Rendering -= render;
            Record("FAIL mirror " + e);
        }
    }

    static void Apply(Window window, IntPtr hwnd, Guid goal)
    {
        EventHandler? render = null;
        try {
            window.Dispatcher.VerifyAccess();
            var manager = AppDomain.CurrentDomain.GetAssemblies().Single(a =>
                a.GetName().Name == "Microsoft.VisualStudio.Platform.WindowManagement");
            var type = manager.GetType("Microsoft.VisualStudio.Platform.WindowManagement.ColorThemeService", true);
            var service = (Themes.IVsColorThemeService)type.GetProperty("Instance",
                BindingFlags.Public | BindingFlags.Static)!.GetValue(null);
            var previous = service.CurrentTheme.ThemeId;
            if (previous == goal || (previous != Dark && previous != Blue))
                throw new InvalidOperationException("Unexpected starting theme " + previous);
            var next = service.Themes.GetThemeFromId(goal);
            if (!next.IsUserVisible || next.ThemeId != goal) throw new InvalidOperationException("Unknown theme");
            render = (_, _) => {
                try {
                    if (service.CurrentTheme.ThemeId != goal) return;
                    CompositionTarget.Rendering -= render;
                    CheckFrame(window, hwnd, goal.ToString());
                } catch (Exception e) {
                    CompositionTarget.Rendering -= render;
                    Record("FAIL frame " + e);
                }
            };
            Record($"apply {hwnd} {previous} -> {goal} ui={window.Dispatcher.CheckAccess()}");
            CompositionTarget.Rendering += render;
            next.Apply();
        } catch (Exception e) {
            if (render != null) CompositionTarget.Rendering -= render;
            Record("FAIL apply " + e);
        }
    }

    static System.Collections.Generic.IEnumerable<ButtonBase> Buttons(DependencyObject parent)
    {
        for (int i=0; i<VisualTreeHelper.GetChildrenCount(parent); ++i) {
            var item=VisualTreeHelper.GetChild(parent,i);
            if (item is ButtonBase button) yield return button;
            else if (item is Visual)
                foreach (var child in Buttons(item)) yield return child;
        }
    }
}
