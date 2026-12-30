using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Threading;
using Microsoft.Win32.SafeHandles;
using WindowChanger.VisualStudioResearch;

namespace Macdows.WpfInline;

// Loaded only by the separately registered Visual Studio research adapter.
public static class Entry
{
    const string Owner = "Macdows.WindowStyler.Owner.v1";
    const string Inline = "Macdows.WindowStyler.Inline.v4";
    const string Adapter = "Macdows.WindowStyler.Adapter.v1";
    const string AttachTiming = "Macdows.WindowStyler.AttachTiming.v1";
    const string Startup = "Macdows.WindowStyler.Startup.Synchronous.v1";
    const int Ack = 0x4D414357;
    const int Unsupported = 50;

    static readonly uint Query = RegisterWindowMessage("Macdows.WindowStyler.Query.v1");
    static readonly uint Detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
    static readonly uint Diagnostics = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr window, string name, IntPtr value);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr window, string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr RemoveProp(IntPtr window, string name);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr hwnd);
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, uint pid);

#if NET8_0_OR_GREATER
    [UnmanagedCallersOnly]
    public static int CoreProbe(IntPtr data, int length) => Probe(Marshal.PtrToStringUni(data, length)!);
    [UnmanagedCallersOnly]
    public static int CoreAttach(IntPtr data, int length) => Attach(Marshal.PtrToStringUni(data, length)!);
#endif

    sealed class ProcessWait : WaitHandle
    {
        internal ProcessWait(IntPtr handle) => SafeWaitHandle = new SafeWaitHandle(handle, true);
    }

    static HwndSource? Source(string data)
    {
        var source = HwndSource.FromHwnd(new IntPtr(long.Parse(data.Split('|')[0])));
        if (source == null || !source.Dispatcher.CheckAccess() || source.RootVisual is not Window window)
            return null;
        return source;
    }

    static (Border Host, Grid Grid, StackPanel Caption)? FindTitle(Window window)
    {
        var template = window.Template;
        if (template?.FindName("MainWindowTitleBar", window) is not Border host ||
            host.GetType().FullName != "Microsoft.VisualStudio.PlatformUI.MainWindowTitleBar" ||
            host.GetType().Assembly.GetName().Name != "Microsoft.VisualStudio.Shell.UI.Internal" ||
            host.Visibility != Visibility.Visible || host.Child is not Grid grid ||
            template.FindName("WindowTitleBarButtons", window) is not StackPanel caption ||
            !CaptionButtons.CanAttach(grid, caption))
            return null;
        return (host, grid, caption);
    }

    static void Record(string text)
    {
        var path = Environment.GetEnvironmentVariable("MACDOWS_VS_TITLE_RESEARCH_LOG");
        if (!string.IsNullOrWhiteSpace(path))
            File.AppendAllText(path, text + Environment.NewLine);
    }

    public static int Probe(string data)
    {
        try
        {
            if (Source(data)?.RootVisual is not Window window)
            {
                Record("Probe declined: target root is not a WPF window");
                return Unsupported;
            }
            if (FindTitle(window) != null || FloatingTitle.Find(window) != null)
            {
                Record("Probe accepted");
                return 0;
            }
            var host = window.Template?.FindName("MainWindowTitleBar", window) as Border;
            var caption = window.Template?.FindName("WindowTitleBarButtons", window) as StackPanel;
            var grid = host?.Child as Grid;
            var matches = grid != null && caption != null && CaptionButtons.CanAttach(grid, caption);
            Record($"Probe declined: host={host?.GetType().FullName}; visibility={host?.Visibility}; " +
                   $"layers={grid?.Children.Count}; columns={grid?.ColumnDefinitions.Count}; " +
                   $"captionChildren={caption?.Children.Count}; captionContract={matches}");
            return Unsupported;
        }
        catch (Exception error)
        {
            Record("Probe failed: " + error.GetType().FullName);
            return Unsupported;
        }
    }

    public static int Attach(string data)
    {
        Lease? lease = null;
        try
        {
            var fields = data.Split('|');
            var source = Source(data);
            if (source?.RootVisual is not Window window)
                return Unsupported;
            var title = FindTitle(window);
            var floating = title == null ? FloatingTitle.Find(window) : null;
            if (title == null && floating == null) return Unsupported;
            if (GetProp(source.Handle, Owner) != IntPtr.Zero)
                return 183;
            var owner = new IntPtr(long.Parse(fields[1]));
            var adapter = new IntPtr(long.Parse(fields[2]));
            if (GetWindowThreadProcessId(owner, out uint pid) == 0)
                return 5;
            var process = OpenProcess(0x100000, false, pid);
            if (process == IntPtr.Zero)
                return 5;
            lease = new Lease(source, window, owner, new ProcessWait(process));
            if (lease.Start(title, floating, adapter))
            {
                Record("Attach accepted");
                return 0;
            }
            lease.Dispose();
            return Unsupported;
        }
        catch (Exception error)
        {
            lease?.Dispose();
            if (!string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("MACDOWS_VS_TITLE_RESEARCH_LOG")))
                try { Record($"Attach failed {error.GetType().Name} {error.HResult:X8} in {error.TargetSite?.Name}"); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
            return Unsupported;
        }
    }

    sealed class Lease : IDisposable
    {
        readonly HwndSource source;
        readonly Window window;
        readonly IntPtr hwnd;
        readonly ManagedRestore restore;
        readonly IntPtr owner;
        readonly ProcessWait ownerProcess;
        RegisteredWaitHandle? ownerWatch;
        Border? host;
        Grid? grid;
        CaptionButtons? buttons;
        Action? stopRoleWatch;
        FloatingTitle? floating;
        bool changing, disabled;
        bool stopped;
        bool published;
        bool tracingRender, applyingCaption;
        FrameworkElement? measuredRed;
        DispatcherOperation? frameCheck;
        // The native frame can settle after WPF has already arranged the title.
        // Coalesce the notifications for a single edit, without a render loop.
        void QueueInset()
        {
            if (stopped || buttons == null || frameCheck != null || source.IsDisposed ||
                source.Dispatcher.HasShutdownStarted) return;
            frameCheck = source.Dispatcher.BeginInvoke(DispatcherPriority.ContextIdle, new Action(() =>
            {
                frameCheck = null;
                if (stopped || buttons == null || source.IsDisposed) return;
                measuredRed = null;
                if (!changing) RefreshTitle(null, EventArgs.Empty);
            }));
        }

        void TitleSizeChanged(object sender, SizeChangedEventArgs args)
        {
            // Use the existing title's layout, never global window events.
            if (args.WidthChanged) QueueInset();
        }

        [StructLayout(LayoutKind.Sequential)]
        struct FrameBounds { public int Left, Top, Right, Bottom; }
        [DllImport("dwmapi.dll")]
        static extern int DwmGetWindowAttribute(IntPtr h, int attribute, out FrameBounds value, int bytes);

        // An existing PlatformUI border can sit inside the visible DWM
        // bounds. Consume that space once per arranged button or frame change.
        void AlignInset(StackPanel strip)
        {
            if (strip.Children.Count == 0 || strip.Children[0] is not FrameworkElement red ||
                measuredRed == red || !strip.IsLoaded || !strip.IsVisible || !strip.IsArrangeValid ||
                !red.IsLoaded || !red.IsVisible || !red.IsArrangeValid || red.ActualWidth <= 0 ||
                source.CompositionTarget == null || window.WindowState == WindowState.Minimized)
                return;
            const int extendedFrameBounds = 9;
            if (DwmGetWindowAttribute(hwnd, extendedFrameBounds, out var frame, Marshal.SizeOf<FrameBounds>()) < 0 ||
                frame.Right <= frame.Left) return;
            double scale = source.CompositionTarget.TransformToDevice.M11;
            if (!(scale > 0)) return;
            // Use the arranged button, including any shared Grid offset and
            // layout rounding. Keep the business layers at the same location.
            double center = red.PointToScreen(new Point(red.ActualWidth / 2, 0)).X - frame.Left;
            double delta = (8 + WpfLight.Slot / 2) * scale - center;
            double inset = red.Margin.Left + delta / scale;
            if (inset < -.5 / scale || inset > 8 + .5 / scale) return;
            inset = Math.Min(8, Math.Max(0, inset));
            measuredRed = red;
            if (Math.Abs(inset - red.Margin.Left) * scale >= .5)
                red.Margin = new Thickness(inset, 0, 0, 0);
            if (Math.Abs(strip.Margin.Right - (8 - inset)) * scale >= .5)
                strip.Margin = new Thickness(0, 0, 8 - inset, 0);
        }
        readonly NativeCaptionAccess nativeCaption = new NativeCaptionAccess();

        readonly bool customChrome;

        internal Lease(HwndSource source, Window window, IntPtr owner, ProcessWait ownerProcess)
        {
            this.source = source;
            this.window = window;
            hwnd = source.Handle;
            this.owner = owner;
            restore = new ManagedRestore(Dispose);
            for (Type? type = window.GetType(); type != null; type = type.BaseType)
                if (type.FullName == "Microsoft.VisualStudio.PlatformUI.Shell.Controls.CustomChromeWindow" &&
                    type.Assembly.GetName().Name == "Microsoft.VisualStudio.Shell.ViewManager")
                {
                    customChrome = true;
                    break;
                }
            this.ownerProcess = ownerProcess;
        }

        internal bool Start((Border Host, Grid Grid, StackPanel Caption)? title, FloatingTitle? tool, IntPtr adapter)
        {
            if (title.HasValue) Bind(title.Value);
            else if (tool != null)
            {
                floating = tool;
                floating.OriginalChanged += RefreshTitle;
                floating.Mount();
            }
            if (buttons == null && floating == null)
                return false;
            source.AddHook(Hook);
            window.StateChanged += StateChanged;
            if (!IsWindowEnabled(hwnd)) InvalidateActions(true);
            nativeCaption.OwnsCaptionHit = OwnsCaptionHit;
            if (!nativeCaption.WatchFrame(hwnd, customChrome)) return false;
            UpdateCaption();
            source.Disposed += SourceDisposed;
            window.LayoutUpdated += RefreshTitle;
            published = true;
            if (!SetProp(hwnd, Owner, owner) || !SetProp(hwnd, Inline, new IntPtr(3)) || !SetProp(hwnd, Adapter, adapter) ||
                !restore.Publish(hwnd, owner))
                return false;
            if (floating != null && !string.IsNullOrWhiteSpace(Environment.GetEnvironmentVariable("MACDOWS_VS_TITLE_RESEARCH_LOG")))
            {
                Record($"Floating {hwnd} mounted {floating.GetType().Name}");
                tracingRender = true;
                System.Windows.Media.CompositionTarget.Rendering += FirstRender;
            }
            ownerWatch = ThreadPool.RegisterWaitForSingleObject(ownerProcess, (_, _) =>
                source.Dispatcher.BeginInvoke(new Action(() => restore.Request(changing))), null, Timeout.Infinite, true);
            return true;
        }

        // The isolated check requests a single sample. Normal sessions never
        // subscribe to the dispatcher-wide rendering event.
        void FirstRender(object? sender, EventArgs args)
        {
            System.Windows.Media.CompositionTarget.Rendering -= FirstRender;
            tracingRender = false;
            try
            {
                var title = floating;
                bool ready = title != null && title.Lights.IsVisible && title.Lights.ActualWidth > 0 &&
                    title.Lights.ActualHeight > 0 && !title.OriginalsVisible && !title.OriginalsInteractive;
                Record($"Floating {hwnd} first rendering {title?.GetType().Name} ready={ready}");
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        void Bind((Border Host, Grid Grid, StackPanel Caption) title)
        {
            buttons = CaptionButtons.TryAttach(title.Grid, title.Caption);
            if (buttons != null)
            {
                host = title.Host;
                grid = title.Grid;
                grid.SizeChanged += TitleSizeChanged;
                QueueInset();
                buttons.OriginalChanged += RefreshTitle;
            }
        }

        void RefreshTitle(object? sender, EventArgs e)
        {
            if (changing || stopped)
                return;
            changing = true;
            try
            {
                if (floating != null)
                {
                    if (floating.Valid(window)) return;
                    stopRoleWatch = floating.WaitForRoles(RefreshTitle);
                    floating.Dispose();
                    floating = null;
                }
                if (buttons != null && host != null && grid != null &&
                    host.Visibility == Visibility.Visible && host.IsLoaded && ReferenceEquals(host.Child, grid) &&
                    grid.IsAncestorOf(buttons.OriginalGroup) && grid.Children.Contains(buttons.Lights) &&
                    buttons.RefreshOriginals())
                {
                    AlignInset(buttons.Lights);
                    return;
                }

                if (buttons != null)
                {
                    stopRoleWatch = buttons.WaitForRoles(RefreshTitle);
                    buttons.Dispose();
                    buttons = null;
                }
                if (grid != null) grid.SizeChanged -= TitleSizeChanged;
                measuredRed = null;
                host = null;
                grid = null;
                if (FindTitle(window) is { } title)
                    Bind(title);
                else if ((floating = FloatingTitle.Find(window)) != null)
                {
                    floating.OriginalChanged += RefreshTitle;
                    floating.Mount();
                }
                if (buttons != null || floating != null)
                {
                    if (disabled) InvalidateActions(true);
                    stopRoleWatch?.Invoke();
                    stopRoleWatch = null;
                }
                UpdateCaption();
            }
            catch { Dispose(); }
            finally { changing = false; restore.EndEdit(); }
        }

        void UpdateCaption()
        {
            if (applyingCaption || stopped || source.IsDisposed) return;
            applyingCaption = true;
            try { nativeCaption.Sync(hwnd, buttons != null || floating != null); }
            finally { applyingCaption = false; }
        }

        void StateChanged(object? sender, EventArgs e)
        {
            measuredRed = null;
            InvalidateActions(disabled);
            QueueInset();
        }

        void InvalidateActions(bool suspend)
        {
            if (stopped) return;
            disabled = suspend;
            buttons?.InvalidateActions(suspend);
            floating?.InvalidateActions(suspend);
        }

        void SourceDisposed(object? sender, EventArgs e) => Dispose();

        public void Dispose()
        {
            if (stopped)
                return;
            stopped = true;
            frameCheck?.Abort();
            frameCheck = null;
            if (grid != null) grid.SizeChanged -= TitleSizeChanged;
            measuredRed = null;
            if (tracingRender) System.Windows.Media.CompositionTarget.Rendering -= FirstRender;
            window.StateChanged -= StateChanged;
            window.LayoutUpdated -= RefreshTitle;
            stopRoleWatch?.Invoke();
            stopRoleWatch = null;
            source.Disposed -= SourceDisposed;
            nativeCaption.OwnsCaptionHit = null;
            nativeCaption.UnwatchFrame(hwnd);
            if (!source.IsDisposed)
            {
                source.RemoveHook(Hook);
                nativeCaption.Sync(hwnd, false);
            }
            ownerWatch?.Unregister(null);
            try { buttons?.Dispose(); floating?.Dispose(); }
            finally
            {
                ownerProcess.Dispose();
                if (published)
                {
                    restore.Unpublish();
                    RemoveProp(hwnd, Owner);
                    RemoveProp(hwnd, Inline);
                    RemoveProp(hwnd, Adapter);
                    RemoveProp(hwnd, AttachTiming);
                    RemoveProp(hwnd, Startup);
                }
            }
        }

        IntPtr Hook(IntPtr target, int message, IntPtr w, IntPtr l, ref bool handled)
        {
            if (message == 0x02E0 || message == 0x031A || (message == 0x0018 && w != IntPtr.Zero))
            {
                measuredRed = null;
                QueueInset();
            }
            // WM_WINDOWPOSCHANGED and SWP_FRAMECHANGED only. Ignore moves.
            if (message == 0x0047 && l != IntPtr.Zero &&
                (Marshal.ReadInt32(l, 2 * IntPtr.Size + 4 * sizeof(int)) & 0x20) != 0)
                QueueInset();
            if (message == 0x000A && disabled != (w == IntPtr.Zero)) // WM_ENABLE
                InvalidateActions(w == IntPtr.Zero);
            if (message == 0x003D && unchecked((int)l.ToInt64()) == -2 && !stopped && !changing)
            {
                try
                {
                    if ((floating != null || buttons != null) && Metric(9) > 0 && Metric(12) == 0 && Metric(15) == 0)
                    {
                        var result = nativeCaption.Respond(hwnd, w);
                        if (result.ToInt64() > 0) { handled = true; return result; }
                    }
                }
                catch (Exception) { } // Retired template or inaccessible COM provider.
                return IntPtr.Zero;
            }
            uint id = unchecked((uint)message);
            if (id == Query)
            {
                handled = true;
                return new IntPtr(Ack);
            }
            if (id == Detach || id == ManagedRestore.Queued)
            {
                handled = true;
                return restore.Receive(id == ManagedRestore.Queued, w, l, changing);
            }
            if (id == Diagnostics)
            {
                handled = true;
                return new IntPtr(Metric(w.ToInt32(), unchecked((int)l.ToInt64())));
            }
            return IntPtr.Zero;
        }

        bool OwnsCaptionHit(int role, IntPtr packed)
        {
            if (stopped || changing || disabled || source.IsDisposed) return false;
            int slot = role == 20 ? 0 : role == 8 ? 1 : 2;
            var strip = buttons?.Lights ?? floating?.Lights as StackPanel;
            if (strip == null || strip.Children.Count != 3 ||
                strip.Children[slot] is not System.Windows.Controls.Primitives.ButtonBase lamp ||
                !lamp.IsLoaded || !lamp.IsArrangeValid || !lamp.IsVisible || !lamp.IsEnabled ||
                !lamp.IsHitTestVisible || lamp.Command == null || PresentationSource.FromVisual(lamp) != source)
                return false;
            // Check the WPF input tree as well as the native hit. A modal
            // surface over the title or a replaced command cannot pass.
            long point = packed.ToInt64();
            var screen = new Point(unchecked((short)point), unchecked((short)(point >> 16)));
            return window.InputHitTest(window.PointFromScreen(screen)) is DependencyObject hit &&
                   (hit == lamp || lamp.IsAncestorOf(hit));
        }

        int Metric(int id, int index = 0)
        {
            if (id == 13)
                return 3;
            FrameworkElement? lights = floating?.Lights ?? (FrameworkElement?)buttons?.Lights;
            UIElement? original = floating?.Original ?? (UIElement?)buttons?.OriginalGroup;
            if (lights == null || original == null || !lights.IsLoaded || source.CompositionTarget == null)
                return 0;
            if (id == 12)
                return (floating?.OriginalsVisible ?? original.IsVisible) ? 3 : 0;
            if (id == 15)
                return (floating?.OriginalsInteractive ?? (original.IsEnabled || original.IsHitTestVisible)) ? 3 : 0;
            if (id == 16 || id == 17)
            {
                if (index < 0 || index > 2) return 0;
                var button = floating != null ? floating.Lamp(index) :
                    buttons != null && index < buttons.Lights.Children.Count ? buttons.Lights.Children[index] as FrameworkElement : null;
                if (button == null) return 0;
                if (!button.IsLoaded || !button.IsVisible || !button.IsArrangeValid) return 0;
                var center = button.PointToScreen(new Point(button.ActualWidth / 2, button.ActualHeight / 2));
                return (int)Math.Round(id == 16 ? center.X : center.Y);
            }
            var scale = source.CompositionTarget.TransformToDevice;
            switch (id)
            {
                case 9: return (int)Math.Round(lights.ActualWidth * scale.M11);
                case 10: return (int)Math.Round(lights.ActualHeight * scale.M22);
                case 25: return (int)Math.Round(lights.Margin.Right * scale.M11);
                case 26: return measuredRed != null ? (int)Math.Round(measuredRed.Margin.Left * scale.M11) : -1;
                default: return 0;
            }
        }
    }
}
