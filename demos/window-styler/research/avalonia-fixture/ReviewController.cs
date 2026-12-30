using System.Diagnostics;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Media;
using Avalonia.Input;
using Avalonia.Threading;
using Avalonia.VisualTree;
using FluentAvalonia.UI.Windowing;

namespace OwnedAvaloniaFixture;

public sealed partial class FixtureWindow
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr GetProp(IntPtr window, string name);

    [StructLayout(LayoutKind.Sequential)]
    struct SystemTitle
    {
        public int Size, Left, Top, Right, Bottom;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst=6)] public int[] States;
    }
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr hwnd, ref SystemTitle info);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr hwnd, int index, int style);
    [ComImport, Guid("618736E0-3C3D-11CF-810C-00AA00389B71"), InterfaceType(ComInterfaceType.InterfaceIsDual)]
    interface ITitleAccessible
    {
        object Parent { [return: MarshalAs(UnmanagedType.IDispatch)] get; }
        int ChildCount { get; }
    }
    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out ITitleAccessible title);

    static bool CheckSystemControls(IntPtr hwnd, bool active)
    {
        var iid = typeof(ITitleAccessible).GUID;
        int hr = AccessibleObjectFromWindow(hwnd, unchecked((uint)-2), ref iid, out var title);
        int count = hr == 0 && title != null ? title.ChildCount : -1;
        File.AppendAllText(Path.Combine(Program.Output, "layout.log"),
            $"native caption attached={active} MSAA children={count} result={hr:X8}\n");
        return count == (active ? 0 : 5) && NativeCaption(hwnd, active ? "attached" : "restored") == active;
    }

    static bool NativeCaption(IntPtr hwnd, string phase)
    {
        var info = new SystemTitle { Size = Marshal.SizeOf<SystemTitle>(), States = new int[6] };
        if (!GetTitleBarInfo(hwnd, ref info)) throw new InvalidOperationException("Cannot query native title");
        bool hidden = (info.States[0] & 0x8000) != 0;
        File.AppendAllText(Path.Combine(Program.Output, "layout.log"),
            $"{phase} native caption style={GetWindowLongW(hwnd,-16):X8} hidden={hidden} states={string.Join(",", info.States.Select(x=>x.ToString("X")))}\n");
        return hidden;
    }

    readonly TaskCompletionSource<bool> firstTitle = new(TaskCreationOptions.RunContinuationsAsynchronously);

    void ExpectFirstTitle(string phase, TaskCompletionSource<bool> observation)
    {
        titleHost.ObserveNextRender = () =>
        {
            var hwnd = TryGetPlatformHandle()!.Handle;
            var adapter = GetProp(hwnd, "Macdows.WindowStyler.Adapter.v1").ToInt64();
            var timing = GetProp(hwnd, "Macdows.WindowStyler.AttachTiming.v1").ToInt64();
            var lights = TitleLights();
            var caption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().SingleOrDefault();
            var suppressed = caption is { IsVisible: false, IsHitTestVisible: false, IsEnabled: false };
            var left = titleHost.PointToScreen(titleHost.FlowDirection == FlowDirection.RightToLeft ?
                new Point(titleHost.Bounds.Width, 0) : default).X;
            var offset = lights?.PointToScreen(default).X - left;
            var red = lights?.GetVisualDescendants().OfType<Button>().FirstOrDefault();
            var hitOffset = red?.PointToScreen(default).X - left;
            bool nativeHidden = NativeCaption(hwnd, phase);
            bool valid = adapter == 280 && nativeHidden && suppressed && offset == 0 && hitOffset == (int)Math.Round(8 * RenderScaling) &&
                red is { IsEffectivelyVisible: true, IsHitTestVisible: true } && lights is { IsEffectivelyVisible: true } &&
                lights.Bounds.Width > 0 && GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") != IntPtr.Zero;
            File.AppendAllText(Path.Combine(Program.Output, "layout.log"),
                $"{phase} first render adapter={adapter} timing={timing} suppressed={suppressed} offset={offset} hitOffset={hitOffset} valid={valid}\n");
            observation.TrySetResult(valid);
        };
    }

    [StructLayout(LayoutKind.Sequential)]
    struct FrameBounds
    {
        public int Left, Top, Right, Bottom;
        public override string ToString() => $"{Left},{Top} {Right - Left}x{Bottom - Top}";
    }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out FrameBounds bounds);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr hwnd);

    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr hwnd, int attribute, out FrameBounds rect, int size);
    [StructLayout(LayoutKind.Sequential)]
    struct WindowPos
    {
        public IntPtr Window, After;
        public int X, Y, Width, Height;
        public uint Flags;
        public override string ToString() => $"{X},{Y} {Width}x{Height} flags={Flags:X4}";
    }
    delegate IntPtr PositionHook(IntPtr hwnd, uint msg, IntPtr w, IntPtr l, UIntPtr id, UIntPtr data);
    [DllImport("comctl32.dll")] static extern bool SetWindowSubclass(IntPtr hwnd, PositionHook hook, UIntPtr id, UIntPtr data);
    [DllImport("comctl32.dll")] static extern bool RemoveWindowSubclass(IntPtr hwnd, PositionHook hook, UIntPtr id);
    [DllImport("comctl32.dll")] static extern IntPtr DefSubclassProc(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);

    // Compare the actual title row and content. GetWindowRect also counts
    // the invisible device-dependent resize border on maximized windows.
    async Task<(FrameBounds Visible, FrameBounds Title, PixelPoint Body)> CheckMaximize(bool attached)
    {
        var hwnd = TryGetPlatformHandle()!.Handle;
        if (WindowState != WindowState.Normal || !GetWindowRect(hwnd, out var normal))
            throw new InvalidOperationException("Expected a restored frame");
        var trace = new List<string>();
        var commits = new List<FrameBounds>();
        IntPtr Observe(IntPtr h, uint msg, IntPtr w, IntPtr l, UIntPtr id, UIntPtr data)
        {
            if ((msg != 0x46 && msg != 0x47) || l == IntPtr.Zero) return DefSubclassProc(h, msg, w, l);
            var proposed = Marshal.PtrToStructure<WindowPos>(l);
            if (GetWindowRect(h, out var current) && msg == 0x47 && IsZoomed(h)) commits.Add(current);
            trace.Add($"msg={msg:X} zoom={IsZoomed(h)} current={current} request={proposed}");
            var result = DefSubclassProc(h, msg, w, l);
            var final = Marshal.PtrToStructure<WindowPos>(l);
            if (!proposed.Equals(final)) trace.Add($"msg={msg:X} final={final}");
            return result;
        }
        PositionHook hook = Observe;
        if (!SetWindowSubclass(hwnd, hook, 73, 0)) throw new InvalidOperationException("Missing position observation");
        try
        {
            WindowState = WindowState.Maximized;
            await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
        }
        finally
        {
            RemoveWindowSubclass(hwnd, hook, 73);
            File.AppendAllLines(Path.Combine(Program.Output, "layout.log"), trace);
            GC.KeepAlive(hook);
        }
        if (!IsZoomed(hwnd) || !GetWindowRect(hwnd, out var frame) ||
            (TitleLights() != null) != attached || !CheckSystemControls(hwnd, attached))
            throw new InvalidOperationException("Maximize changed title ownership");
        int hr = DwmGetWindowAttribute(hwnd, 9, out var visible, Marshal.SizeOf<FrameBounds>());
        var start = titleHost.PointToScreen(default);
        var end = titleHost.PointToScreen(new Point(titleHost.Bounds.Width, titleHost.Bounds.Height));
        var title = new FrameBounds { Left = start.X, Top = start.Y, Right = end.X, Bottom = end.Y };
        var body = bodyAction.PointToScreen(default);
        var red = TitleLights()?.GetVisualDescendants().OfType<Button>().First().PointToScreen(default);
        File.AppendAllText(Path.Combine(Program.Output, "layout.log"),
            $"maximized attached={attached} frame={frame} normal={normal} DWM={hr:X8} visible={visible} title={title} red={red} body={body} work={Screens.ScreenFromWindow(this)?.WorkingArea}\n");
        bool stable = commits.Count != 0 && commits.All(r => r.Equals(frame));
        File.AppendAllText(Path.Combine(Program.Output, "layout.log"),
            $"maximized commits={commits.Count} stable={stable}\n");
        if (!stable) throw new InvalidOperationException("Transient frame during maximize");
        if (attached && red?.X != start.X + (int)Math.Round(8 * RenderScaling)) throw new InvalidOperationException("Red no longer at title start");
        WindowState = WindowState.Normal;
        await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
        if (!GetWindowRect(hwnd, out var restored) || IsZoomed(hwnd) || !restored.Equals(normal))
            throw new InvalidOperationException($"Frame did not restore: {normal} -> {restored}");
        if (hr != 0) throw new InvalidOperationException("DWM visible bounds unavailable");
        return (visible, title, body);
    }

    async Task ReviewController()
    {
        var report = Path.Combine(Program.Output, "layout.log");
        int status = 1;
        FixtureWindow? child = null;
        try
        {
            using var stop = EventWaitHandle.OpenExisting(Environment.GetEnvironmentVariable("WC_DOCK_STOP")!);
            using var controller = Process.GetProcessById(int.Parse(Environment.GetEnvironmentVariable("WC_DOCK_PID")!));
            async Task<bool> Observed(TaskCompletionSource<bool> frame) =>
                await frame.Task.WaitAsync(TimeSpan.FromSeconds(4));
            var initial = await Observed(firstTitle);
            child = new FixtureWindow(Path.Combine(output, "owned"), directContent: true);
            bool vacant = Environment.GetEnvironmentVariable("WC_AVALONIA_VACANT") == "1";
            if (vacant) child.lane.Children.Remove(child.lane.Children.OfType<TextBlock>().Single());
            child.Show(this);
            var owned = await Observed(child.firstTitle);
            initial &= CheckSystemControls(TryGetPlatformHandle()!.Handle, true);
            owned &= CheckSystemControls(child.TryGetPlatformHandle()!.Handle, true);
            if (vacant)
            {
                var lights = child.TitleLights();
                bool direct = lights?.Parent == child.lane && Grid.GetColumn(lights) == 0;
                File.AppendAllText(report, $"vacant first cell={direct}\n");
                owned &= direct;
            }
            var editor = child.search!;
            var input = editor.GetVisualDescendants().OfType<TextBox>().Single();
            int detaches = 0;
            editor.DetachedFromVisualTree += (_, _) => ++detaches;
            var phase = "first input";
            editor.PropertyChanged += (_, e) => {
                if (e.Property == AutoCompleteBox.TextProperty)
                    File.AppendAllText(report, $"{phase} text={editor.Text} input={input.Text} detaches={detaches}\n");
            };
            // The first render can precede AutoCompleteBox synchronizing
            // its template editor. Deliver input to the real TextBox once
            // the pending initialization has completed.
            await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
            input.Focus();
            input.RaiseEvent(new TextInputEventArgs { RoutedEvent = InputElement.TextInputEvent, Text = "retain" });
            await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
            File.AppendAllText(report, $"before mirror: value={editor.Text} input={input.Text}\n");
            if (editor.Text != "retain" || input.Text != "retain")
                throw new InvalidOperationException("The template editor did not accept the test input");
            if (Environment.GetEnvironmentVariable("WC_AVALONIA_PENDING") == "1")
            {
                var group = child.TitleLights()!;
                var red = group.GetVisualDescendants().OfType<Button>().First();
                var caption = child.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                var columns = new ColumnDefinitions("Auto,*,Auto");
                int moves = 0;
                group.DetachedFromVisualTree += (_, _) => ++moves;
                child.lane.ColumnDefinitions = columns;
                var focused = red.Focus();
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                bool retained = focused && moves == 0 && group == child.TitleLights() && !caption.IsVisible;
                // This compatible collection was replaced without a size change.
                // An inactive upper limit also changes no widths, so only the
                // newly attached definition listener can trigger the fallback.
                columns[0].MaxWidth = 1600;
                child.UpdateLayout();
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                bool fallback = CheckSystemControls(child.TryGetPlatformHandle()!.Handle, false) &&
                    CheckSystemControls(TryGetPlatformHandle()!.Handle, true) &&
                    child.TitleLights() == null && caption.IsVisible && caption.IsEnabled &&
                    caption.IsHitTestVisible && child.closeRequests == 0 && TitleLights() != null;
                File.AppendAllText(report, $"focus swap retained={retained} focused={focused} fallback={fallback} detaches={detaches}\n");
                columns[0].MaxWidth = double.PositiveInfinity;
                child.UpdateLayout();
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                bool recovered = retained && fallback && CheckSystemControls(child.TryGetPlatformHandle()!.Handle, true) &&
                    child.TitleLights() == group && !caption.IsVisible &&
                    !caption.IsEnabled && !caption.IsHitTestVisible && detaches == 0 && editor.Text == "retain";
                File.AppendAllText(report, $"focus swap recovered={recovered}\n");
                if (!recovered) throw new InvalidOperationException("Focus did not transfer title subscriptions");
                input.Focus();

                var mainHwnd = TryGetPlatformHandle()!.Handle;
                var childHwnd = child.TryGetPlatformHandle()!.Handle;
                // The new limit is greater than the window width. No size
                // event or user input should be needed to hand back input.
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                // Build both skins before assigning either one. No title resource
                // or input event accompanies either collection replacement.
                var cachedColumns = new ColumnDefinitions("Auto,*,Auto");
                var limited = new ColumnDefinitions("Auto,*,Auto");
                limited[0].MaxWidth = 1600;
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                var batchRelease = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                child.titleHost.ObserveNextRender = () => batchRelease.TrySetResult(
                    child.TitleLights() == null && caption.IsVisible && caption.IsEnabled &&
                    caption.IsHitTestVisible && !NativeCaption(childHwnd, "new column limit"));
                child.lane.ColumnDefinitions = limited;
                child.titleHost.InvalidateVisual();
                bool gaveBack = await Observed(batchRelease) && CheckSystemControls(childHwnd, false) &&
                    CheckSystemControls(mainHwnd, true) && TitleLights() != null;
                var batchReturn = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                child.ExpectFirstTitle("cached automatic column", batchReturn);
                child.lane.ColumnDefinitions = cachedColumns;
                child.titleHost.InvalidateVisual();
                bool tookBack = await Observed(batchReturn) && CheckSystemControls(childHwnd, true) &&
                    child.TitleLights() == group && group.Bounds.Height > 0;
                bool unchanged = detaches == 0 && editor.Text == "retain" && input.Text == "retain" &&
                    editor.Parent == child.lane && input.IsFocused && child.closeRequests == 0;
                File.AppendAllText(report, $"cached definition first release={gaveBack} recover={tookBack} editor={unchanged} detaches={detaches}\n");
                if (!gaveBack || !tookBack || !unchanged)
                    throw new InvalidOperationException("Definition batch first-render handoff failed");

                // Shrink only the editor Grid so the original title host still
                // renders and can report the very first handoff in both directions.
                var releasedFrame = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                child.titleHost.ObserveNextRender = () => releasedFrame.TrySetResult(
                    child.TitleLights() == null && caption.IsVisible && caption.IsEnabled &&
                    caption.IsHitTestVisible && !NativeCaption(childHwnd, "collapsed child"));
                if (!red.Focus()) throw new InvalidOperationException("No red light focus");
                red.RaiseEvent(new KeyEventArgs { RoutedEvent = KeyDownEvent, Key = Key.Space, Source = red });
                if (!red.IsPressed) throw new InvalidOperationException("Missing pending light press");
                child.lane.ClipToBounds = true;
                child.lane.MaxHeight = 0;
                child.titleHost.InvalidateVisual();
                bool collapsed = await Observed(releasedFrame) && CheckSystemControls(childHwnd, false) &&
                    CheckSystemControls(mainHwnd, true) && TitleLights() != null;
                var recoveredFrame = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                child.ExpectFirstTitle("expanded child", recoveredFrame);
                child.lane.MaxHeight = double.PositiveInfinity;
                child.titleHost.InvalidateVisual();
                bool expanded = await Observed(recoveredFrame) && CheckSystemControls(childHwnd, true) &&
                    child.TitleLights() == group && group.Bounds.Height > 0;
                red.RaiseEvent(new KeyEventArgs { RoutedEvent = KeyUpEvent, Key = Key.Space, Source = red });
                child.toolbar.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
                bool intact = child.actionCount == 1 && child.closeRequests == 0 && editor.Text == "retain" &&
                    editor.Parent == child.lane && detaches == 0 && child.Owner == this;
                File.AppendAllText(report, $"row release={collapsed} expand={expanded} intact={intact} " +
                    $"actions={child.actionCount} stale={child.closeRequests} detaches={detaches}\n");
                if (!collapsed || !expanded || !intact) throw new InvalidOperationException("Title height handoff failed");
                input.Focus();
                var originalStyle = GetWindowLongW(mainHwnd, -16);
                // Two synchronous host writes, with no managed template change or
                // dispatcher turn in between. The old caption must never resurface.
                const int Caption = 0x00C00000, Border = 0x00800000;
                var before = TitleLights();
                int bare = originalStyle & ~Caption;
                bool borderless = (originalStyle & Caption) == Border &&
                    SetWindowLongW(mainHwnd, -16, bare) == originalStyle &&
                    GetWindowLongW(mainHwnd, -16) == bare && CheckSystemControls(mainHwnd, true);
                int prior = SetWindowLongW(mainHwnd, -16, originalStyle | Caption);
                bool protectedAgain = CheckSystemControls(mainHwnd, true) && prior == bare &&
                    GetWindowLongW(mainHwnd, -16) == originalStyle && before != null && before == TitleLights() &&
                    group == child.TitleLights() && editor.Text == "retain" && detaches == 0;
                File.AppendAllText(report, $"caption refresh borderless={borderless} protected={protectedAgain}\n");
                if (!borderless || !protectedAgain) throw new InvalidOperationException("Native caption returned during style refresh");
                WindowState = WindowState.FullScreen;
                await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
                bool full = WindowState == WindowState.FullScreen && TitleLights() == null &&
                    GetProp(mainHwnd, "Macdows.Avalonia.TitleLayoutActive") == IntPtr.Zero &&
                    CheckSystemControls(childHwnd, true);
                NativeCaption(mainHwnd, "full screen");
                WindowState = WindowState.Normal;
                await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
                bool returned = TitleLights() != null && CheckSystemControls(mainHwnd, true) &&
                    GetWindowLongW(mainHwnd, -16) == originalStyle && editor.Text == "retain";
                File.AppendAllText(report, $"full screen released={full} returned={returned}\n");
                if (!full || !returned) throw new InvalidOperationException("Full screen handoff failed");

                TitleBar.ExtendsContentIntoTitleBar = false;
                await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
                bool builtIn = TitleLights() != null && CheckSystemControls(mainHwnd, true) &&
                    CheckSystemControls(childHwnd, true);
                TitleBar.ExtendsContentIntoTitleBar = true;
                await Dispatcher.UIThread.InvokeAsync(() => UpdateLayout(), DispatcherPriority.Background);
                bool rebound = TitleLights() != null && CheckSystemControls(mainHwnd, true) &&
                    child.TitleLights() == group && editor.Text == "retain";
                File.AppendAllText(report, $"default title attached={builtIn} rebound={rebound}\n");
                if (!builtIn || !rebound) throw new InvalidOperationException("Title mode handoff failed");
            }
            if (Environment.GetEnvironmentVariable("WC_AVALONIA_INTERRUPT") == "1")
            {
                var childGroup = child.TitleLights()!;
                var childRed = childGroup.GetVisualDescendants().OfType<Button>().First();
                var childHandle = child.TryGetPlatformHandle()!.Handle;
                static void Space(Button key, bool down) => key.RaiseEvent(new KeyEventArgs {
                    RoutedEvent = down ? KeyDownEvent : KeyUpEvent, Key = Key.Space, Source = key
                });
                if (!childRed.Focus()) throw new InvalidOperationException("child title focus");
                Space(childRed, true);
                if (!childRed.IsPressed) throw new InvalidOperationException("child title press");
                var modal = new FixtureWindow(Path.Combine(output, "dialog"), directContent: true);
                var closed = modal.ShowDialog(child);
                bool first = await Observed(modal.firstTitle);
                bool suspended = !IsWindowEnabled(childHandle) && modal.Owner == child &&
                    CheckSystemControls(modal.TryGetPlatformHandle()!.Handle, true);
                childRed.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
                var red = modal.TitleLights()!.GetVisualDescendants().OfType<Button>().First();
                if (!red.Focus()) throw new InvalidOperationException("modal title focus");
                Space(red, true);
                Space(red, false);
                bool veto = modal.closeRequests == 1 && !closed.IsCompleted && modal.IsVisible;
                modal.allowClose = true;
                Space(red, true);
                Space(red, false);
                await closed.WaitAsync(TimeSpan.FromSeconds(3));
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                childRed.Focus();
                Space(childRed, false);
                int stale = child.closeRequests;
                Space(childRed, true);
                Space(childRed, false);
                bool ok = first && suspended && veto && modal.closeRequests == 2 && stale == 0 &&
                    child.closeRequests == 1 && closeRequests == 0 && IsWindowEnabled(childHandle) &&
                    child.TitleLights() == childGroup && child.IsVisible && editor.Text == "retain" && detaches == 0;
                File.AppendAllText(report, $"modal handoff={ok} suspended={suspended} veto={veto} " +
                    $"dialog={modal.closeRequests} stale={stale} child={child.closeRequests} main={closeRequests} detaches={detaches}\n");
                if (!ok) throw new InvalidOperationException("modal command isolation");
                input.Focus();
            }
            phase = "child direction";
            var changed = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            child.ExpectFirstTitle("mirrored child", changed);
            child.titleHost.FlowDirection = FlowDirection.RightToLeft;
            child.titleHost.InvalidateVisual();
            var mirrored = await Observed(changed);
            phase = "main replacement";
            var rebuilt = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            Build();
            ExpectFirstTitle("replacement", rebuilt);
            titleHost.InvalidateVisual();
            var replacement = await Observed(rebuilt);
            bool skin = Environment.GetEnvironmentVariable("WC_AVALONIA_NAVSKIN") == "1";
            const string insetKey = "NavigationViewContentMargin";
            if (skin)
            {
                phase = "navigation skin";
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
                var nav = navigation!;
                var position = bodyAction.TranslatePoint(default, this);
                var bar = TitleLights()!;
                int removed = 0;
                bar.DetachedFromVisualTree += (_, _) => ++removed;
                var changedSkin = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                ExpectFirstTitle("navigation skin", changedSkin);
                nav.Resources[insetKey] = new Thickness(0, 64, 0, 0);
                titleHost.InvalidateVisual();
                var stable = await Observed(changedSkin) && position != null &&
                    position == bodyAction.TranslatePoint(default, this) && bar == TitleLights() && removed == 0 &&
                    (Thickness)nav.Resources[insetKey]! == default && editor.Text == "retain" && detaches == 0;
                File.AppendAllText(report, $"navigation skin stable={stable} detaches={removed}\n");
                if (!stable) throw new InvalidOperationException("Skin update displaced navigation or detached title");
                // Replace the entire dictionary before the controller exits.
                nav.Resources = new ResourceDictionary { [insetKey] = new Thickness(0, 52, 0, 0) };
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
            }
            (FrameBounds Visible, FrameBounds Title, PixelPoint Body)? maximized = null;
            if (Environment.GetEnvironmentVariable("WC_AVALONIA_PENDING") == "1")
                maximized = await CheckMaximize(true);
            phase = "controller exit";
            if (!stop.Set()) throw new InvalidOperationException("controller stop request");
            await controller.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
            bool Restored(FixtureWindow window)
            {
                var caption = window.GetVisualDescendants().OfType<MinMaxCloseControl>().SingleOrDefault();
                var hwnd = window.TryGetPlatformHandle()!.Handle;
                bool released = CheckSystemControls(hwnd, false);
                var clear = GetProp(hwnd, "Macdows.WindowStyler.Owner.v1") == IntPtr.Zero;
                var visible = window.TitleLights() != null;
                File.AppendAllText(report, $"direct={window.directContent} clear={clear} lights={visible} " +
                    $"caption={caption?.IsVisible}/{caption?.IsEnabled}/{caption?.IsHitTestVisible}\n");
                return released && !visible && caption is { IsVisible: true, IsHitTestVisible: true, IsEnabled: true } && clear;
            }
            File.AppendAllText(report, $"editor={editor.Text} toolbar={child.lane.Children.Contains(child.toolbar)} " +
                $"owner preserved={child.Owner == this}\n");
            if (maximized.HasValue)
            {
                var stock = await CheckMaximize(false);
                if (!maximized.Value.Equals(stock))
                    throw new InvalidOperationException($"Maximized visible frame or layout changed: {stock} -> {maximized}");
                File.AppendAllText(report, "same maximized visible frame, title and body=True\n");
            }
            var mainRestored = Restored(this);
            var childRestored = Restored(child);
            var restored = mainRestored && childRestored && editor.Text == "retain" && input.Text == "retain" &&
                detaches == 0 &&
                child.lane.Children.Contains(child.toolbar) && child.Owner == this;
            if (skin)
            {
                var nav = navigation!;
                var clean = Grid.GetRow(nav) == 0 && Grid.GetRowSpan(nav) == 2 &&
                    (Thickness)nav.Resources[insetKey]! == new Thickness(0, 52, 0, 0);
                File.AppendAllText(report, $"navigation skin restored={clean}\n");
                restored &= clean;
            }
            File.AppendAllText(report, $"both restored={restored} controller exit={controller.ExitCode}\n");
            if (initial && owned && mirrored && replacement && restored && controller.ExitCode == 0)
                status = 0;
        }
        catch (Exception ex) { File.AppendAllText(report, ex + "\n"); }
        finally
        {
            if (child != null) child.allowClose = true;
            allowClose = true;
            File.AppendAllText(report, status == 0 ? "PASS\n" : "FAIL\n");
            ((IClassicDesktopStyleApplicationLifetime)Application.Current!.ApplicationLifetime!).Shutdown(status);
        }
    }
}
