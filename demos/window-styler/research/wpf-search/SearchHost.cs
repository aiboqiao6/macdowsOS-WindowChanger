using System;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;

internal static class SearchHost
{
    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static void Pump() => Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
    static void Check(bool ok, string message)
    {
        Console.WriteLine((ok ? "PASS " : "FAIL ") + message);
        if (!ok) throw new InvalidOperationException(message);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Context { public uint Size, Abi; public IntPtr Window, Owner, Id; }
    delegate uint EntryPoint(ref Context context);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string key, IntPtr value);
    static IntPtr bridge;
    static bool Attach(IntPtr window, IntPtr owner)
    {
        var c = new Context { Size=(uint)Marshal.SizeOf<Context>(), Abi=0x10000, Window=window, Owner=owner, Id=new IntPtr(258) };
        foreach (string name in new[] { "MacdowsTitleLayoutProbeV1", "MacdowsTitleLayoutAttachV1" })
        {
            uint result=Marshal.GetDelegateForFunctionPointer<EntryPoint>(NativeLibrary.GetExport(bridge,name))(ref c);
            Console.WriteLine(name+"="+result);
            if (result!=0) return false;
        }
        return true;
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };

            var owner = new Window { Width=360, Height=160, Title="Search owner" };
            bool firstPaint = args[0] == "--first";
            if (firstPaint) new WindowInteropHelper(owner).EnsureHandle();
            else owner.Show();
            Assembly.Load("Microsoft.Performance.Windows").GetType("Microsoft.Performance.AppModel.AppModelTree")
                .GetMethod("InitializeForThisThread").Invoke(null, new object[] { new Func<Window>(() => owner) });
            var ui = Assembly.Load("Microsoft.Performance.UI");
            object Create(string role, params object[] values) => Activator.CreateInstance(ui.GetType("Microsoft.Performance.UI." + role, true), values);
            var model = Create("QuickSearch.QuickSearchViewModel");
            var item = Create("Graphing.GraphTreeItemView");
            var w = (Window)Create("QuickSearch.QuickSearchWindow", owner, model, item, null);
            var grid = (Grid)w.Content;
            var items = grid.Children.Cast<FrameworkElement>().ToArray();
            var editor = (TextBox)items[0];
            var actions = (StackPanel)items[1];
            var find = (Button)actions.Children[0];
            var menu = (Menu)actions.Children[1];
            var advanced = (Button)items[2];
            var close = (Button)items[3];
            var originalWidths = grid.ColumnDefinitions.Select(c => c.Width).ToArray();
            bool OriginalColumns() => originalWidths.SequenceEqual(grid.ColumnDefinitions.Select(c => c.Width));
            var first = grid.ColumnDefinitions[0].Width;
            var last = grid.ColumnDefinitions[^1].Width;
            var command = (ICommand)model.GetType().GetProperty("CloseWindowCommand").GetValue(model);
            var closeParameter = BindingOperations.GetBinding(close, ButtonBase.CommandParameterProperty);
            Border Strip() => grid.Children.OfType<Border>().SingleOrDefault();
            Button Red() => ((StackPanel)Strip().Child).Children.OfType<Button>().Single(b => b.Visibility == Visibility.Visible);
            bool Ready() => Strip() != null && Red().Command == command && Red().CommandParameter == w &&
                !close.IsHitTestVisible && !close.IsEnabled && close.Visibility == Visibility.Collapsed;
            bool HandedBack() => Strip() == null && close.IsHitTestVisible && close.IsEnabled && close.IsVisible;
            bool Hit(FrameworkElement target)
            {
                var p=target.TranslatePoint(new Point(target.ActualWidth / 2, target.ActualHeight / 2), w);
                var hit=w.InputHitTest(p) as DependencyObject;
                return hit == target || (hit != null && target.IsAncestorOf(hit));
            }
            bool Left()
            {
                var light = Red();
                var bounds = light.TransformToAncestor(grid).TransformBounds(new Rect(light.RenderSize));
                double x = grid.FlowDirection == FlowDirection.RightToLeft ? grid.ActualWidth - bounds.Right : bounds.Left;
                Console.WriteLine($"direction={grid.FlowDirection} left={x} editor={editor.ActualWidth} height={w.ActualHeight}");
                return Math.Abs(x + light.ActualWidth / 2 - 18) < 0.6 && Hit(light);
            }
            if (firstPaint)
            {
                w.Title = "Search window";
                EventHandler render = null;
                render = (_, _) => {
                    if (!w.IsVisible) return;
                    CompositionTarget.Rendering -= render;
                    bool ready = Strip() != null && Grid.GetColumn(Strip()) == 0 && Red().ActualWidth > 0 &&
                        Red().Command == close.Command && close.Visibility == Visibility.Collapsed &&
                        !close.IsEnabled && !close.IsHitTestVisible && editor.IsVisible &&
                        find.IsVisible && menu.IsVisible && advanced.IsVisible;
                    SetProp(new WindowInteropHelper(w).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(ready ? 2 : 3));
                };
                CompositionTarget.Rendering += render;
                w.Closed += (_, _) => app.Shutdown();
                return app.Run(w);
            }
            w.Show();
            Pump();
            var handle = new WindowInteropHelper(w).Handle;
            var token = new WindowInteropHelper(owner).Handle;
            var findAction = find.Command;
            var advancedAction = advanced.Command;
            editor.Text = "keep query";
            Pump();
            editor.Select(2,3);
            var height = w.ActualHeight;
            var width = editor.ActualWidth;
            bool prepared = false;
            close.IsVisibleChanged += (_, e) => { if (!(bool)e.NewValue && grid.IsVisible) prepared = Strip() != null; };
            bridge = NativeLibrary.Load(args[0]);
            Check(Attach(handle,token), "probe and attach original search window");
            Pump();
            Check(prepared && Ready() && Left(), "one red light mounted before original close retires");
            Console.WriteLine($"before editor={width} height={height} now selection=[{editor.SelectedText}]");
            Check(editor.ActualWidth >= width && height == w.ActualHeight && items.SequenceEqual(grid.Children.Cast<FrameworkElement>().Skip(1)) &&
                editor.Text == "keep query" && editor.SelectedText == "ep ", "preserve original row, edit selection and available width");
            Check(Hit(editor) && Hit(find) && Hit(menu) && Hit(advanced) && find.Command == findAction && advanced.Command == advancedAction &&
                advanced.CommandParameter == w, "editor, search, mode menu and advanced action still reachable");
            var strip = Strip();
            grid.FlowDirection = FlowDirection.RightToLeft;
            Pump();
            Check(Ready() && Strip() == strip && Left() && editor.ActualWidth >= width && grid.ColumnDefinitions[0].Width == first, "mirror keeps physical left and returns first spacer");
            grid.FlowDirection = FlowDirection.LeftToRight;
            w.Hide();
            Pump();
            w.Show();
            Pump();
            Check(Ready() && Strip() == strip && Left() && editor.Text == "keep query", "hide, reopen and undo mirror");
            int calls = 0, closing = 0;
            bool veto = true, redirect = false;
            w.Closing += (_, e) => { ++closing; e.Cancel = veto; };
            close.Click += (_, _) => {
                ++calls;
                if (redirect) {
                    close.SetCurrentValue(ButtonBase.CommandParameterProperty, owner);
                    close.SetCurrentValue(ButtonBase.CommandParameterProperty, w);
                }
            };
            redirect = true;
            Invoke(Red());
            redirect = false;
            Check(calls == 1 && closing == 0 && Ready(), "transient change inside Click invalidates the previous command");
            close.CommandParameter = owner;
            Pump();
            Check(HandedBack() && OriginalColumns() && grid.ColumnDefinitions[0].Width == first, "foreign target releases the entire row");
            close.SetBinding(ButtonBase.CommandParameterProperty, closeParameter);
            Pump();
            Check(Ready(), "original window binding remounts");
            var chrome = WindowChrome.GetWindowChrome(w);
            chrome.CaptionHeight = 15;
            Pump();
            Check(HandedBack(), "separate caption releases shared row");
            chrome.CaptionHeight = 0;
            Pump();
            Check(Ready(), "same chrome returns to shared search row");
            int detached = (int)SendMessage(handle, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), token, IntPtr.Zero);
            Pump();
            Check(detached == 0x4D414357 && HandedBack() && OriginalColumns() && grid.ColumnDefinitions[0].Width == first &&
                grid.ColumnDefinitions[^1].Width == last && grid.Children.Cast<FrameworkElement>().SequenceEqual(items) &&
                BindingOperations.GetBinding(close, ButtonBase.CommandParameterProperty) == closeParameter,
                "detach restores spacers, children and owner binding");
            Check(Attach(handle,token), "reattach for original command");
            Pump();
            // Use a cancellable fixture instead of starting a real data query.
            using var pending = new System.Threading.CancellationTokenSource();
            model.GetType().GetField("searchingCancellationTokenSource", BindingFlags.NonPublic|BindingFlags.Instance).SetValue(model,pending);
            var searching = model.GetType().GetProperty("IsSearching");
            searching.SetValue(model,true);
            Pump();
            Invoke(Red());
            Check(pending.IsCancellationRequested && !(bool)searching.GetValue(model) && closing == 1 && calls == 2 &&
                w.IsVisible && Ready(), "real close command cancels pending search and honors veto");
            veto = false;
            Invoke(Red());
            Check(!w.IsVisible && owner.IsVisible && closing == 2 && calls == 3, "close only the search window, exactly once");
            owner.Close();
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { if (!Dispatcher.CurrentDispatcher.HasShutdownStarted) Dispatcher.CurrentDispatcher.InvokeShutdown(); }
    }
}
