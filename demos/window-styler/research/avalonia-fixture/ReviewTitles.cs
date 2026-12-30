using System.Reflection;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Pointer = Avalonia.Input.Pointer;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Threading;
using Avalonia.VisualTree;
using FluentAvalonia.UI.Windowing;

namespace OwnedAvaloniaFixture;

// Runs only when explicitly selected on the isolated desktop. Drive the
// managed layout entry directly, without the fixture's command timer.
public sealed partial class FixtureWindow
{
    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern bool IsWindowEnabled(nint hwnd);

    async Task ReviewTitles(string library)
    {
        var log = new List<string>();
        int status = 1;
        void Require(bool passed, string name)
        {
            if (!passed) throw new InvalidOperationException(name);
            log.Add("PASS " + name);
        }
        try
        {
            var call = Assembly.LoadFrom(library).GetType("Macdows.AvaloniaInline.Entry", true)!
                .GetMethod("Call")!.CreateDelegate<Func<object, string, int>>();
            int Run(FixtureWindow window, string op) =>
                call(window, window.TryGetPlatformHandle()!.Handle.ToInt64() + "|0|0|" + op);
            static async Task Layout(FixtureWindow window)
            {
                window.InvalidateMeasure();
                window.UpdateLayout();
                await Dispatcher.UIThread.InvokeAsync(() => {}, DispatcherPriority.Background);
            }
            static bool Bound(FixtureWindow window)
            {
                var bar = window.TitleLights();
                var caption = window.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                return bar is { IsEffectivelyVisible: true } && bar.Bounds.Width > 0 &&
                       !caption.IsVisible && !caption.IsEnabled && !caption.IsHitTestVisible;
            }
            static bool Restored(FixtureWindow window)
            {
                var caption = window.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                return !window.GetVisualDescendants().OfType<Border>().Any(b => b.Name == "MacdowsTitleLights") &&
                       caption.IsVisible && caption.IsEnabled && caption.IsHitTestVisible;
            }
            if (Environment.GetCommandLineArgs().Contains("--fixture-stock"))
            {
                var stock = new FixtureWindow(Path.Combine(output, "stock-first"), directContent: true);
                var paint = new TitleBar();
                stock.Content = paint;
                stock.TitleBar.ExtendsContentIntoTitleBar = false;
                int result = -1;
                var seen = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                paint.ObserveNextRender = () => seen.TrySetResult(Bound(stock));
                stock.Opened += (_, _) => result = Run(stock, "attach");
                stock.Show(this);
                var first = await seen.Task.WaitAsync(TimeSpan.FromSeconds(3));
                Require(result == 0 && first, $"framework title at first render, attach={result}");
                var group = stock.TitleLights()!;
                var frame = stock.GetVisualDescendants().OfType<Panel>().Single(c => c.Name == "DefaultTitleBar");
                int moves = 0;
                group.DetachedFromVisualTree += (_, _) => ++moves;
                stock.TitleBar.Height = 48;
                stock.RequestedThemeVariant = Avalonia.Styling.ThemeVariant.Light;
                await Layout(stock);
                Require(Bound(stock) && moves == 0 && frame.Bounds.Height == group.Bounds.Height,
                    "live height and theme retain framework panel");
                frame.MaxHeight = 8;
                await Layout(stock);
                Require(Restored(stock) && frame.Parent is Panel, "clipped framework title gives back caption");
                frame.ClearValue(MaxHeightProperty);
                await Layout(stock);
                Require(Bound(stock) && stock.TitleLights() == group, "framework height recovery");
                var layout = (DockPanel)frame.Parent!;
                var root = (Panel)layout.Parent!;
                var position = root.Children.IndexOf(layout);
                layout.Children.Remove(frame);
                await Layout(stock);
                Require(Restored(stock) && frame.Parent == null && layout.Parent == null,
                    "skin removal does not resurrect retired bar");
                root.Children.Insert(position, frame);
                await Layout(stock);
                Require(Bound(stock) && Run(stock, "detach") == 0 && Restored(stock) &&
                    root.Children.IndexOf(frame) == position, "skin reinserted once and released in place");
                stock.allowClose = true;
                stock.Close();
                status = 0;
                return;
            }
            await Layout(this);
            Require(Run(this, "attach") == 0, "managed navigation title attached");
            await Layout(this);
            Require(Bound(this), "initial lights and disabled caption");
            var host = titleHost;
            int rewrites = 0;
            host.PropertyChanged += (_, e) => { if (e.Property == ContentProperty) ++rewrites; };
            entry.Text = "kept";
            bodyAction.Content = "new body";
            await Layout(this);
            Require(rewrites == 0 && Bound(this), "body layout leaves title untouched");

            var shell = (Grid)host.Parent!;
            if (Environment.GetCommandLineArgs().Contains("--fixture-interrupt"))
            {
                var group = TitleLights()!;
                var keys = group.GetVisualDescendants().OfType<Button>().ToArray();
                var red = keys[0];
                var green = keys[2];
                var caption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                int exposed = 0, wrong = 0;
                caption.PropertyChanged += (_, e) => {
                    if ((e.Property == IsVisibleProperty && caption.IsVisible) ||
                        (e.Property == IsEnabledProperty && caption.IsEnabled) ||
                        (e.Property == IsHitTestVisibleProperty && caption.IsHitTestVisible)) ++exposed;
                };
                static void Space(Button key, bool down) => key.RaiseEvent(new KeyEventArgs {
                    RoutedEvent = down ? KeyDownEvent : KeyUpEvent, Key = Key.Space, Source = key
                });
                void Press(Button key)
                {
                    if (!key.Focus() || !key.IsFocused) throw new InvalidOperationException("no light focus");
                    Space(key, true);
                    if (!key.IsPressed) throw new InvalidOperationException("press ignored");
                }
                void Record(string phase, bool valid)
                {
                    log.Add($"interrupt {phase} valid={valid} state={WindowState} close={closeRequests}");
                    if (!valid) ++wrong;
                }
                Press(green);
                WindowState = WindowState.Maximized;
                await Layout(this);
                Require(WindowState == WindowState.Maximized, "external maximize");
                Space(green, false);
                Record("zoom", WindowState == WindowState.Maximized);
                WindowState = WindowState.Normal;
                await Layout(this);
                Press(green);
                WindowState = WindowState.Maximized;
                WindowState = WindowState.Normal;
                await Layout(this);
                Space(green, false);
                Record("zoom-return", WindowState == WindowState.Normal);
                WindowState = WindowState.Normal;
                await Layout(this);

                Press(red);
                var modal = new Window { Title = "Owned dialog", Width = 420, Height = 220, ShowInTaskbar = false };
                var closed = modal.ShowDialog(this);
                await Layout(this);
                var handle = TryGetPlatformHandle()!.Handle;
                bool blocked = !IsWindowEnabled(handle);
                log.Add($"owner suspended={blocked} enabled={IsEnabled} light={green.IsEffectivelyEnabled}");
                green.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Record("blocked-invoke", blocked && WindowState == WindowState.Normal);
                modal.Close();
                await closed;
                await Layout(this);
                Space(red, false);
                Record("modal-return", IsWindowEnabled(handle) && closeRequests == 0);

                WindowState = WindowState.Normal;
                await Layout(this);
                Press(green);
                Width += 42;
                this.toolbar.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                await Layout(this);
                Space(green, false);
                Record("ordinary-resize", WindowState == WindowState.Maximized);
                await Layout(this);
                Press(green);
                Space(green, false);
                Record("fresh-restore", WindowState == WindowState.Normal);
                int before = closeRequests;
                Press(red);
                Space(red, false);
                Record("fresh-close", closeRequests == before + 1);

                // Use the current button only to aim fixture input. The title
                // itself is always arranged by the original framework layout.
                using var pointer = new Pointer(Pointer.GetNextFreeId(), PointerType.Mouse, true);
                void Left(Button key, bool down)
                {
                    var point = key.TranslatePoint(new Point(key.Bounds.Width / 2, key.Bounds.Height / 2), this)!.Value;
                    if (down)
                    {
                        key.RaiseEvent(new PointerPressedEventArgs(key, pointer, this, point, 1,
                            new PointerPointProperties(RawInputModifiers.LeftMouseButton,
                                PointerUpdateKind.LeftButtonPressed), KeyModifiers.None, 1));
                        if (!key.IsPressed) throw new InvalidOperationException("pointer press ignored");
                    }
                    else key.RaiseEvent(new PointerReleasedEventArgs(key, pointer, this, point, 2,
                        new PointerPointProperties(RawInputModifiers.None, PointerUpdateKind.LeftButtonReleased),
                        KeyModifiers.None, MouseButton.Left));
                }
                await Layout(this);
                Left(green, true);
                WindowState = WindowState.Maximized;
                await Layout(this);
                Left(green, false);
                Record("pointer-zoom", WindowState == WindowState.Maximized);
                WindowState = WindowState.Normal;
                await Layout(this);
                before = closeRequests;
                Left(red, true);
                Left(red, false);
                Record("pointer-close", closeRequests == before + 1);
                Press(green);
                CanMaximize = false;
                CanMaximize = true;
                Space(green, false);
                Record("capability-return", WindowState == WindowState.Normal);
                Require(Bound(this) && TitleLights() == group && actionCount == 1 &&
                    entry.Text == "kept" && exposed == 0, "retained lights, toolbar, editor and suppressed caption");
                var observer = red.GetType().GetField("modal", BindingFlags.NonPublic | BindingFlags.Instance)
                    ?? throw new InvalidOperationException("missing press subscription field");
                bool Idle() => keys.All(b => observer.GetValue(b) == null);
                Require(Idle(), "no modal subscriptions between presses");
                Left(red, true);
                Require(!Idle(), "watch dialog while held");
                Require(Run(this, "detach") == 0 && Restored(this) && Idle(), "restore original controls and release listener");
                Require(wrong == 0, "interrupted input");
                status = 0;
                return;
            }
            if (Environment.GetCommandLineArgs().Contains("--fixture-nav-skin"))
            {
                const string key = "NavigationViewContentMargin";
                var nav = navigation!;
                var navLights = TitleLights()!;
                var caption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                int exposed = 0, removals = 0;
                caption.PropertyChanged += (_, e) => {
                    if (e.Property == IsVisibleProperty && caption.IsVisible) ++exposed;
                };
                navLights.DetachedFromVisualTree += (_, _) => ++removals;
                var before = bodyAction.TranslatePoint(default, this);
                Thickness Inset() => (Thickness)nav.Resources[key]!;
                bool Active() => Bound(this) && Grid.GetRow(nav) == 1 && Grid.GetRowSpan(nav) == 1 &&
                    Inset() == default && entry.Text == "kept";
                bool Released() => Restored(this) && Grid.GetRow(nav) == 0 && Grid.GetRowSpan(nav) == 2;
                var render = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
                host.ObserveNextRender = () => render.TrySetResult(Active());
                nav.Resources[key] = new Thickness(0, 64, 0, 0);
                host.InvalidateVisual();
                var first = await render.Task.WaitAsync(TimeSpan.FromSeconds(3));
                var after = bodyAction.TranslatePoint(default, this);
                log.Add($"navigation skin first={first} top={Inset().Top} before={before} after={after}");
                Require(first && before != null && before == after, "first render keeps body and single title allowance");
                nav.Resources["FixtureUnrelated"] = 1;
                nav.Resources[key] = new Thickness(0, 72, 0, 0);
                nav.Resources[key] = new Thickness(0, 56, 0, 0);
                await Layout(this);
                Require(Active() && rewrites == 0 && exposed == 0 && removals == 0 && navLights == TitleLights(),
                    "coalesced skin writes keep caption suppressed and title attached");
                var previousSkin = nav.Resources;
                var replacementSkin = new ResourceDictionary { [key] = new Thickness(0, 62, 0, 0) };
                nav.Resources = replacementSkin;
                await Layout(this);
                Require(Active() && ((Thickness)previousSkin[key]!).Top == 56 && removals == 0 &&
                    rewrites == 0 && exposed == 0, "whole resource swap releases old dictionary without detaching lamps");
                nav.Resources = previousSkin;
                await Layout(this);
                Require(Active() && ((Thickness)replacementSkin[key]!).Top == 62 && removals == 0 &&
                    rewrites == 0 && before == bodyAction.TranslatePoint(default, this),
                    "reused skin retains original body position");
                bodyAction.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Require(bodyActionCount == 1 && nav.Resources["FixtureUnrelated"] is 1, "body and other theme value retained");
                Require(Run(this, "detach") == 0 && Released() && Inset() == new Thickness(0, 56, 0, 0),
                    "detach restores latest skin inset");
                Require(Run(this, "attach") == 0, "reattach navigation");
                await Layout(this);
                var invalid = new Thickness(12, 42, 0, 0);
                var old = TitleLights()!.GetVisualDescendants().OfType<Button>().First();
                nav.Resources[key] = invalid;
                old.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                await Layout(this);
                Require(Released() && Inset() == invalid && closeRequests == 0, "horizontal inset restores control and blocks pending close");
                nav.Resources[key] = new Thickness(0, 36, 0, 0);
                await Layout(this);
                Require(Active(), "eligible navigation resource resumes title");
                nav.Resources.Remove(key);
                await Layout(this);
                Require(Released() && !nav.Resources.ContainsKey(key), "removed key stays absent");
                nav.Resources[key] = new Thickness(0, 38, 0, 0);
                await Layout(this);
                Require(Active(), "reinserted key resumes title");
                nav.Resources = new ResourceDictionary();
                await Layout(this);
                Require(Released() && ((Thickness)previousSkin[key]!).Top == 38 && !nav.Resources.ContainsKey(key),
                    "empty resource replacement restores original layout and old dictionary");
                nav.Resources = replacementSkin;
                await Layout(this);
                Require(Active(), "full dictionary reappears");
                nav.Resources[key] = default(Thickness);
                await Layout(this);
                Require(Run(this, "detach") == 0 && Released() && Inset() == default,
                    "explicit zero from host survives detach");
                nav.Resources[key] = new Thickness(0, 55, 0, 0);
                await Layout(this);
                Require(Released() && Inset().Top == 55, "detached skin updates are untouched");
                status = 0;
                return;
            }
            if (Environment.GetCommandLineArgs().Contains("--fixture-pending"))
            {
                var childWindow = new FixtureWindow(Path.Combine(output, "pending"), directContent: true);
                childWindow.Show(this);
                await Layout(childWindow);
                Require(Run(childWindow, "attach") == 0, "attach search child");
                await Layout(childWindow);
                var pendingGrid = childWindow.lane;
                var pendingEditor = childWindow.search!;
                int pendingDetached = 0, resized = 0;
                pendingEditor.Text = "preserved";
                pendingEditor.DetachedFromVisualTree += (_, _) => ++pendingDetached;
                await Layout(childWindow);
                var pendingGroup = childWindow.TitleLights()!;
                var pendingRed = pendingGroup.GetVisualDescendants().OfType<Button>().First();
                var pendingEdge = (DockPanel)pendingGroup.Parent!;
                foreach (var cell in pendingGrid.Children) cell.SizeChanged += (_, _) => ++resized;
                // Keep the original no-signal case. The replacement can
                // have been constructed well before the skin is applied.
                var pendingColumns = new ColumnDefinitions("Auto,*,Auto");
                pendingColumns[0].Width = new GridLength(pendingEdge.Bounds.Width);
                await Layout(childWindow);
                pendingGrid.ColumnDefinitions = pendingColumns;
                await Layout(childWindow);
                bool pendingStillBound = Bound(childWindow);
                Require(!pendingStillBound && Restored(childWindow) && Bound(this),
                    "cached fixed edge restores original before input without a skin notification");
                pendingRed.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                log.Add($"same-size column resized={resized} mounted={pendingStillBound} close={childWindow.closeRequests}");
                Require(resized == 0 && childWindow.closeRequests == 0, "same-size fixed replacement cannot close child");
                await Layout(childWindow);
                Require(Restored(childWindow), "incompatible replacement restores original input");
                pendingColumns[0].Width = GridLength.Auto;
                await Layout(childWindow);
                Require(Bound(childWindow), "automatic edge recovered with new column notifications");
                int moved = 0;
                pendingGroup.DetachedFromVisualTree += (_, _) => ++moved;
                var same = new ColumnDefinitions("Auto,*,Auto");
                pendingGrid.ColumnDefinitions = same;
                for (int i = 0; i < 32; ++i)
                    _ = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto"),
                        RowDefinitions = new RowDefinitions("Auto,*") };
                await Layout(childWindow);
                Require(Bound(childWindow) && pendingGroup == childWindow.TitleLights() && moved == 0,
                    "compatible swap retains lights amid unrelated grids");
                same[0].MaxWidth = 1600;
                await Layout(childWindow);
                Require(Restored(childWindow) && Bound(this), "replacement limit noticed without a resize or input");
                pendingGrid.ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto");
                await Layout(childWindow);
                Require(Bound(childWindow), "new compatible collection recovers without input");
                var sameWidth = new ColumnDefinitions("Auto,*,Auto");
                sameWidth[0].Width = new GridLength(((DockPanel)childWindow.TitleLights()!.Parent!).Bounds.Width);
                pendingGrid.ColumnDefinitions = sameWidth;
                await Layout(childWindow);
                Require(Restored(childWindow) && Bound(this), "same-size fixed replacement yields before input");
                sameWidth[0].Width = GridLength.Auto;
                await Layout(childWindow);
                Require(Bound(childWindow), "first column after replacement is observed");
                var cached = new ColumnDefinitions("Auto,*,Auto");
                cached[0].MaxWidth = 1600;
                await Layout(childWindow);
                pendingGrid.Resources["TestSkin"] = "limited";
                pendingGrid.ColumnDefinitions = cached;
                await Layout(childWindow);
                Require(Restored(childWindow) && Bound(this), "cached skin limit takes effect before input");
                pendingGrid.ColumnDefinitions = sameWidth;
                pendingGrid.Resources.Remove("TestSkin");
                await Layout(childWindow);
                Require(Bound(childWindow) && Bound(this), "cached skin returns to automatic columns");
                childWindow.titleHost.FlowDirection = FlowDirection.RightToLeft;
                await Layout(childWindow);
                var pendingMirrored = childWindow.TitleLights()!;
                var pendingCurrentRed = pendingMirrored.GetVisualDescendants().OfType<Button>().First();
                var pendingNext = new ColumnDefinitions("Auto,*,Auto");
                pendingNext[2].MaxWidth = 44;
                pendingGrid.ColumnDefinitions = pendingNext;
                pendingCurrentRed.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Require(childWindow.closeRequests == 0, "mirror change rejected before layout");
                await Layout(childWindow);
                Require(Restored(childWindow), "mirrored original caption restored");
                pendingNext[2].MaxWidth = double.PositiveInfinity;
                await Layout(childWindow);
                Require(Bound(childWindow), "mirrored automatic edge recovered");
                pendingGrid.ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto");
                pendingCurrentRed.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Require(childWindow.closeRequests == 1 && closeRequests == 0, "compatible replacement retains current close once");
                await Layout(childWindow);
                childWindow.toolbar.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Require(pendingDetached == 0 && pendingEditor.Text == "preserved" && childWindow.actionCount == 1,
                    "editor and independent tool survive collection changes");
                var pendingMainRed = TitleLights()!.GetVisualDescendants().OfType<Button>().First();
                shell.RowDefinitions = new RowDefinitions("40,*");
                pendingMainRed.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Require(closeRequests == 0, "new fixed shell title rejected before layout");
                await Layout(this);
                Require(Restored(this) && Bound(childWindow), "main fallback independent of child");
                shell.RowDefinitions[0].Height = GridLength.Auto;
                await Layout(this);
                Require(Bound(this), "shell restored after fixed title");
                shell.RowDefinitions = new RowDefinitions("40,*");
                await Layout(this);
                Require(Restored(this) && Bound(childWindow), "same-height shell replacement yields before input");
                shell.RowDefinitions = new RowDefinitions("Auto,*");
                await Layout(this);
                Require(Bound(this), "new shell definition batch recovers without input");
                var cachedShell = new RowDefinitions("40,*");
                await Layout(this);
                const string insetKey = "NavigationViewContentMargin";
                navigation!.Resources.Remove(insetKey);
                shell.RowDefinitions = cachedShell;
                navigation.Resources[insetKey] = new Thickness(0, 40, 0, 0);
                await Layout(this);
                Require(Restored(this) && Bound(childWindow), "navigation skin and cached shell replaced together");
                cachedShell[0].Height = GridLength.Auto;
                await Layout(this);
                Require(Bound(this), "navigation recovered with current row subscription");
                pendingGrid.ColumnDefinitions = new ColumnDefinitions("Auto,*,44");
                Require(Run(childWindow, "detach") == 0 && Run(this, "detach") == 0 &&
                    Restored(this) && Restored(childWindow), "detach both titles during definition batch");
                await Layout(childWindow);
                pendingGrid.ColumnDefinitions = sameWidth;
                shell.RowDefinitions = new RowDefinitions("Auto,*");
                await Layout(childWindow);
                await Layout(this);
                Require(Restored(this) && Restored(childWindow), "later layout cannot reclaim detached titles");
                childWindow.allowClose = true;
                childWindow.Close();
                status = 0;
                return;
            }
            if (Environment.GetCommandLineArgs().Contains("--fixture-vacant"))
            {
                var childWindow = new FixtureWindow(Path.Combine(output, "vacant"), directContent: true);
                var grid = childWindow.lane;
                var label = grid.Children.OfType<TextBlock>().Single();
                grid.Children.Remove(label);
                var action = childWindow.toolbar;
                grid.Children.Remove(action);
                var search = childWindow.search!;
                search.Text = "unchanged";
                int removed = 0;
                search.DetachedFromVisualTree += (_, _) => ++removed;
                childWindow.Show(this);
                await Layout(childWindow);
                Require(Run(childWindow, "attach") == 0, "vacant search title attaches");
                await Layout(childWindow);
                var redGroup = childWindow.TitleLights()!;
                var originalGroup = childWindow.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                int exposures = 0;
                originalGroup.PropertyChanged += (_, e) => {
                    if ((e.Property == IsVisibleProperty || e.Property == IsEnabledProperty ||
                         e.Property == IsHitTestVisibleProperty) && e.NewValue is true) ++exposures;
                };
                bool AtEdge(bool rtl) => Bound(childWindow) && redGroup == childWindow.TitleLights() &&
                    redGroup.PointToScreen(default).X == childWindow.titleHost.PointToScreen(
                        new Point(rtl ? childWindow.titleHost.Bounds.Width : 0, 0)).X;
                Require(AtEdge(false) && redGroup.Parent == grid && Grid.GetColumn(redGroup) == 0,
                    "lights occupy empty first cell");
                childWindow.titleHost.FlowDirection = FlowDirection.RightToLeft;
                await Layout(childWindow);
                Require(AtEdge(true) && redGroup.Parent == grid && Grid.GetColumn(redGroup) == 2,
                    "mirror uses last Auto cell");
                grid.Children.Add(action);
                await Layout(childWindow);
                Require(AtEdge(true) && action.Parent == redGroup.Parent && action.Parent is DockPanel,
                    "returning action shares the same edge");
                action.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                ((DockPanel)action.Parent!).Children.Remove(action);
                await Layout(childWindow);
                Require(AtEdge(true) && redGroup.Parent == grid && action.Parent == null &&
                    childWindow.actionCount == 1 && exposures == 0, "removed action stays removed without exposing caption");
                Require(Run(childWindow, "detach") == 0 && Restored(childWindow) && grid.Children.Count == 1 &&
                    search.Parent == grid && removed == 0 && search.Text == "unchanged", "detach preserves editor and vacant cells");
                childWindow.allowClose = true;
                childWindow.Close();
                Require(Bound(this) && Run(this, "detach") == 0, "owner remains independent");
                status = 0;
                return;
            }
            if (Environment.GetCommandLineArgs().Contains("--fixture-edges"))
            {
                var caption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                int exposed = 0;
                caption.PropertyChanged += (_, e) => {
                    if ((e.Property == IsVisibleProperty || e.Property == IsEnabledProperty ||
                         e.Property == IsHitTestVisibleProperty) && e.NewValue is true) ++exposed;
                };
                var lights = TitleLights();
                Build();
                await Layout(this);
                log.Add($"template change exposed={exposed} sameLights={lights == TitleLights()}");
                bool kept = exposed == 0 && Bound(this) && lights == TitleLights();
                var current = titleHost;
                var root = (Grid)current.Parent!;
                bool released = true;
                async Task CheckRelease(FixtureWindow target, string reason)
                {
                    await Layout(target);
                    bool safe = Restored(target) && Run(target, "probe") == 50;
                    log.Add($"release {reason}={safe} lights={target.TitleLights()?.Bounds.Height} host={target.titleHost.Bounds.Height}");
                    released &= safe;
                }
                current.ClipToBounds = true;
                current.Height = 0;
                await CheckRelease(this, "hidden host");
                current.Height = 40;
                await Layout(this);
                Require(Bound(this), "visible host reacquired");
                root.RowDefinitions[0].MaxHeight = 0;
                await CheckRelease(this, "collapsed outer title row");
                root.RowDefinitions[0].MaxHeight = double.PositiveInfinity;
                await Layout(this);
                Require(Bound(this), "outer row reacquired");
                current.Margin = new Thickness(75, 0, 0, 0);
                await Layout(this);
                log.Add($"inset restored={Restored(this)} mounted={Bound(this)}");
                bool inset = Restored(this) && Run(this, "probe") == 50;
                current.Margin = default;
                await Layout(this);
                Require(Bound(this), "margin recovery");
                current.Padding = new Thickness(60, 0, 0, 0);
                await Layout(this);
                log.Add($"padding restored={Restored(this)}");
                inset &= Restored(this);
                current.Padding = default;
                await Layout(this);
                root.MaxWidth = 420;
                await Layout(this);
                log.Add($"capped shell restored={Restored(this)}");
                inset &= Restored(this);
                root.MaxWidth = double.PositiveInfinity;
                await Layout(this);
                var view = (UserControl)Content!;
                view.RenderTransform = new TranslateTransform(95, 0);
                await Layout(this);
                log.Add($"translated parent restored={Restored(this)}");
                inset &= Restored(this);
                view.RenderTransform = null;
                await Layout(this);
                Require(Bound(this) && entry.Text == "kept", "parent recovery and editor");
                var owned = new FixtureWindow(Path.Combine(output, "search"), directContent: true);
                owned.Show(this);
                await Layout(owned);
                Require(Run(owned, "attach") == 0, "editor attach");
                await Layout(owned);
                var cell = owned.lane.ColumnDefinitions[0];
                cell.Width = new GridLength(35);
                await Layout(owned);
                log.Add($"fixed search cell restored={Restored(owned)}");
                inset &= Restored(owned);
                cell.Width = GridLength.Auto;
                await Layout(owned);
                Require(Bound(owned), "automatic cell recovered");
                var ownedEditor = owned.search!;
                var editorParent = ownedEditor.Parent;
                int editorDetaches = 0;
                ownedEditor.DetachedFromVisualTree += (_, _) => ++editorDetaches;
                owned.lane.ClipToBounds = true;
                owned.lane.MaxHeight = 0;
                await CheckRelease(owned, "collapsed editor grid");
                owned.lane.MaxHeight = double.PositiveInfinity;
                await Layout(owned);
                Require(Bound(owned), "editor grid reacquired");
                owned.lane.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
                await Layout(owned);
                var titleRow = owned.lane.RowDefinitions.Single();
                titleRow.MaxHeight = 0;
                await CheckRelease(owned, "collapsed inner row");
                titleRow.MaxHeight = double.PositiveInfinity;
                await Layout(owned);
                Require(Bound(owned), "inner row reacquired");
                titleRow.Height = new GridLength(0);
                await CheckRelease(owned, "fixed zero inner row");
                titleRow.Height = new GridLength(40);
                await Layout(owned);
                var mounted = owned.TitleLights()!;
                int remounts = 0;
                mounted.DetachedFromVisualTree += (_, _) => ++remounts;
                titleRow.Height = new GridLength(35);
                owned.lane.MaxHeight = 38;
                await Layout(owned);
                Require(Bound(owned) && remounts == 0, "usable height changes keep live controls");
                owned.lane.MaxHeight = double.PositiveInfinity;
                titleRow.Height = GridLength.Auto;
                await Layout(owned);
                Require(Bound(owned) && Bound(this), "inner Auto row reacquired independently");
                owned.lane.ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto");
                await Layout(owned);
                owned.lane.ColumnDefinitions[0].Width = new GridLength(28);
                await Layout(owned);
                log.Add($"replaced fixed column restored={Restored(owned)}");
                inset &= Restored(owned);
                owned.lane.ColumnDefinitions[0].Width = GridLength.Auto;
                await Layout(owned);
                Require(Bound(owned) && ownedEditor.Parent == editorParent && editorDetaches == 0,
                    "new auto column and editor ownership");
                var original = owned.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                int toggles = 0;
                original.PropertyChanged += (_, e) => {
                    if ((e.Property == IsVisibleProperty || e.Property == IsEnabledProperty ||
                         e.Property == IsHitTestVisibleProperty) && e.NewValue is true) ++toggles;
                };
                owned.titleHost.FlowDirection = FlowDirection.RightToLeft;
                await Layout(owned);
                log.Add($"mirror exposed={toggles}");
                kept &= toggles == 0;
                Require(Bound(owned) && Run(owned, "detach") == 0 && Restored(owned), "editor detach");
                owned.allowClose = true;
                owned.Close();
                Require(Bound(this) && Run(this, "detach") == 0 && Restored(this), "main restored");
                Require(kept && inset, "caption continuity and physical edge protection");
                Require(released, "no unreachable lights on a collapsed title");
                status = 0;
                return;
            }
            void CheckCenters(FixtureWindow window, string role, int count)
            {
                var group = window.TitleLights()!;
                var keys = group.GetVisualDescendants().OfType<Button>().Where(b => b.IsVisible).ToArray();
                var left = group.PointToScreen(default).X;
                Require(keys.Length == count, role + " active keys");
                for (int i = 0; i < keys.Length; ++i)
                {
                    var key = keys[i];
                    var dot = key.GetVisualDescendants().OfType<Avalonia.Controls.Shapes.Ellipse>().Single();
                    var face = dot.PointToScreen(new Point(dot.Bounds.Width / 2, dot.Bounds.Height / 2));
                    var hit = key.PointToScreen(new Point(key.Bounds.Width / 2, key.Bounds.Height / 2));
                    int expected = (int)Math.Round((18 + 20 * i) * window.RenderScaling);
                    Require(Math.Abs(face.X - left - expected) <= 1 && Math.Abs(hit.X - face.X) <= 1 &&
                            Math.Abs(hit.Y - face.Y) <= 1,
                        $"{role} center {i} scale={window.RenderScaling} face={face.X-left} hit={hit.X-left} expected={expected}");
                }
            }
            async Task CheckFaces(FixtureWindow window, string role)
            {
                var group = window.TitleLights()!;
                var keys = group.GetVisualDescendants().OfType<Button>().ToArray();
                var faces = keys.Select(key => key.GetVisualDescendants()
                    .OfType<Avalonia.Controls.Shapes.Ellipse>().Single()).ToArray();
                bool Face(int i, string rgb) => faces[i].Fill is ISolidColorBrush brush &&
                    brush.Color == Color.Parse(rgb) && faces[i].Bounds.Size == new Size(12, 12) &&
                    keys[i].Bounds.Width == 20 && keys[i].Opacity == 1;
                bool Active() => Face(0, "#FF5F57") && Face(1, "#FFBD2E") && Face(2, "#28C840");
                Require(keys.Length == 3 && Active(), role + " physical slots and colors");
                CheckCenters(window, role, 3);
                var close = window.GetVisualDescendants().OfType<MinMaxCloseControl>().Single()
                    .GetVisualDescendants().OfType<Button>().Single(b => b.Name == "CloseButton");
                close.IsEnabled = false;
                Require(Face(0, "#969696") && !keys[0].IsEnabled, role + " close disabled synchronously");
                close.IsEnabled = true;
                window.CanResize = false;
                Require(!keys[2].IsEnabled && Face(2, "#969696"), role + " fixed size");
                window.CanResize = true;
                group.IsEnabled = false;
                Require(Enumerable.Range(0, 3).All(i => Face(i, "#969696")), role + " inherited disable");
                group.IsEnabled = true;
                await Layout(window);
                Require(Active() && Bound(window) && window.TitleLights() == group &&
                    keys.All(b => b.IsEffectivelyEnabled), role + " permissions restored without remount");
            }

            await CheckFaces(this, "navigation");
            shell.Children.Remove(host);
            await Layout(this);
            Require(Restored(this) && ReferenceEquals(host.Content, lane), "missing title restores original caption");
            var writesWhileMissing = rewrites;
            entry.Text = "still editing";
            await Layout(this);
            Require(Restored(this) && rewrites == writesWhileMissing, "incomplete shell stays unmodified");
            shell.Children.Insert(0, host);
            await Layout(this);
            Require(Bound(this) && entry.Text == "still editing", "returning title and editor");
            host.IsVisible = false;
            await Layout(this);
            Require(Restored(this), "hidden title releases original controls");
            host.IsVisible = true;
            await Layout(this);
            Require(Bound(this), "visible title reacquired");

            Build();
            var rendered = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            titleHost.ObserveNextRender = () => rendered.TrySetResult(Bound(this));
            titleHost.InvalidateVisual();
            Require(await rendered.Task.WaitAsync(TimeSpan.FromSeconds(3)), "first render of rebuilt shell");
            var toolbar = lane.Children.OfType<Button>().Single();
            toolbar.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Require(actionCount == 1 && entry.Text == "still editing", "new toolbar and preserved document text");
            var sameGroup = TitleLights();
            var modeCaption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
            int reveals = 0;
            void Observe(object? sender, AvaloniaPropertyChangedEventArgs e)
            {
                if (e.NewValue is true && (e.Property == IsVisibleProperty || e.Property == IsEnabledProperty ||
                    e.Property == IsHitTestVisibleProperty)) ++reveals;
            }
            modeCaption.PropertyChanged += Observe;
            TitleBar.ExtendsContentIntoTitleBar = false;
            await Layout(this);
            Require(Bound(this) && TitleLights() == sameGroup && navigation != null &&
                Grid.GetRow(navigation) == 0 && Grid.GetRowSpan(navigation) == 2, "built-in title keeps suppression and returns body");
            TitleBar.ExtendsContentIntoTitleBar = true;
            await Layout(this);
            modeCaption.PropertyChanged -= Observe;
            Require(Bound(this) && sameGroup == TitleLights() && reveals == 0, "custom title returns without caption flash");
            WindowState = WindowState.FullScreen;
            await Layout(this);
            Require(TitleLights() == null, "fullscreen releases title");
            WindowState = WindowState.Normal;
            await Layout(this);
            Require(Bound(this), "fullscreen exit");

            var dialog = new FixtureWindow(Path.Combine(output, "stock"), directContent: true);
            var body = new TextBlock { Text = "unchanged" };
            dialog.Content = body;
            dialog.TitleBar.ExtendsContentIntoTitleBar = false;
            dialog.TitleBar.TitleBarHitTestType = TitleBarHitTestType.Simple;
            var dismissed = dialog.ShowDialog(this);
            await Layout(dialog);
            var stockBar = dialog.GetVisualDescendants().OfType<Panel>().Single(p => p.Name == "DefaultTitleBar");
            var stockRoot = stockBar.Parent;
            var bodyStart = body.TranslatePoint(default, dialog);
            Require(Run(dialog, "attach") == 0, "standalone framework dialog attached");
            await Layout(dialog);
            await CheckFaces(dialog, "default dialog");
            dialog.Title = "new title";
            await Layout(dialog);
            Require(body.TranslatePoint(default, dialog) == bodyStart && stockBar.GetVisualDescendants()
                .OfType<TextBlock>().Single(t => t.Name == "TitleText").Text == dialog.Title,
                "stock text binding and body inset preserved");
            [System.Runtime.InteropServices.DllImport("user32.dll")]
            static extern nint SendMessageW(nint hwnd, int message, nint w, nint l);
            nint Hit(Control target)
            {
                var pt = target.PointToScreen(new Point(target.Bounds.Width / 2, target.Bounds.Height / 2));
                return SendMessageW(dialog.TryGetPlatformHandle()!.Handle, 0x84, 0, (pt.Y << 16) | (pt.X & 65535));
            }
            var stockKeys = dialog.TitleLights()!.GetVisualDescendants().OfType<Button>().ToArray();
            Require(stockKeys.All(b => Hit(b) == 1) && Hit(stockBar) == 2, "stock button input and independent drag");
            dialog.FlowDirection = FlowDirection.RightToLeft;
            await Layout(dialog);
            Require(Bound(dialog) && stockKeys[0].PointToScreen(default).X < stockKeys[2].PointToScreen(default).X &&
                stockKeys[2].PointToScreen(default).X < dialog.PointToScreen(new Point(dialog.Bounds.Width/2,0)).X,
                "stock mirror remains on physical left");
            var originalKeys = dialog.GetVisualDescendants().OfType<MinMaxCloseControl>().Single()
                .GetVisualDescendants().OfType<Button>().Where(b => b.Name != "CloseButton").ToArray();
            foreach (var key in originalKeys) key.IsVisible = false;
            await Layout(dialog);
            Require(stockKeys.Count(b => b.IsVisible) == 1 && stockKeys[0].IsVisible, "stock close-only mode");
            CheckCenters(dialog, "mirrored close-only", 1);
            stockKeys[0].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Require(dialog.closeRequests == 1 && !dismissed.IsCompleted, "stock modal close veto");
            Require(Run(dialog, "detach") == 0 && Restored(dialog) && stockBar.Parent == stockRoot,
                "stock panel restored");
            dialog.allowClose = true;
            dialog.Close();
            await dismissed;
            Require(Bound(this), "stock modal leaves owner intact");

            var child = new FixtureWindow(Path.Combine(output, "search"), directContent: true);
            child.Show(this);
            await Layout(child);
            Require(Run(child, "attach") == 0, "owned editor title attached");
            await Layout(child);
            var editor = child.search!;
            editor.Text = "unchanged";
            var parent = editor.Parent;
            int detached = 0;
            editor.DetachedFromVisualTree += (_, _) => ++detached;
            var initial = child.lane.ColumnDefinitions;
            child.lane.ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto");
            await Layout(child);
            Require(Bound(child) && initial.Count == 3 && child.lane.ColumnDefinitions.Count == 3 &&
                child.lane.Children.Contains(editor) && editor.Text == "unchanged", "whole editor column collection replaced");
            child.titleHost.FlowDirection = FlowDirection.RightToLeft;
            await Layout(child);
            var lamp = child.TitleLights();
            Require(Bound(child) && lamp != null && lamp.PointToScreen(default).X ==
                child.titleHost.PointToScreen(new Point(child.titleHost.Bounds.Width, 0)).X &&
                editor.Parent == parent && detached == 0, "mirrored edge keeps original editor attached");
            await CheckFaces(child, "mirrored editor");
            child.toolbar.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Require(child.actionCount == 1, "original edge action once");
            var extra = new Button { Content = "help" };
            Grid.SetColumn(extra, 2);
            child.lane.Children.Add(extra);
            await Layout(child);
            Require(Restored(child) && Run(child, "probe") == 50 && child.toolbar.Parent == child.lane &&
                Grid.GetColumn(child.toolbar) == 2, "shared edge releases original caption and both actions");
            Grid.SetColumn(extra, 0);
            await Layout(child);
            Require(Bound(child) && Grid.GetColumn(extra) == 0, "new title action retains its original column");
            child.lane.Children.Remove(extra);
            Require(Run(child, "detach") == 0, "release with a pending layout change");
            await Layout(child);
            Require(Restored(child) && child.lane.ColumnDefinitions.Count == 3 &&
                editor.Text == "unchanged" && detached == 0 && Grid.GetColumn(editor) == 1, "owned input and original columns restored");
            child.allowClose = true;
            child.Close();
            Require(Bound(this) && Run(this, "detach") == 0, "owned close leaves main title active");
            Build();
            await Layout(this);
            Require(Restored(this), "later rebuild stays detached");
            status = 0;
        }
        catch (Exception error) { log.Add("FAIL " + error); }
        finally
        {
            File.WriteAllLines(Path.Combine(output, "review.log"), log);
            allowClose = true;
            ((Avalonia.Controls.ApplicationLifetimes.IClassicDesktopStyleApplicationLifetime)
                Application.Current!.ApplicationLifetime!).Shutdown(status);
        }
    }
}
