// Fixture only. Load a signed, previously inspected Window class, without
// starting the installed application or sending any device command.
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Security.Cryptography;
using System.Text;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;

internal static class WindowTest
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr GetProp(IntPtr hwnd, string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr hwnd, uint message, IntPtr owner, IntPtr data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool GetUserObjectInformation(IntPtr handle, int field, StringBuilder name, int count, out uint needed);

    const string Library = "VisualStudio.Remoted.Simulator";
    const string TypeName = "Microsoft.Simulator.Windows.RemoteWindow";
    const string Expected = "D686A5E62BC23EF7E1078150C7A5F45EFC1A43EE43F435B2A24DADF24BDF6853";
    static StreamWriter log = null!;
    static int failures;

    static void Check(bool ok, string step)
    {
        if (!ok) failures++;
        log.WriteLine($"{(ok ? "PASS" : "FAIL")} {step}");
    }

    static ResourceDictionary Skin(string name) => new()
    {
        Source = new Uri($"pack://application:,,,/{Library};component/Themes/{name}.xaml")
    };

    public class OfflineClient : DispatchProxy
    {
        protected override object? Invoke(MethodInfo? method, object?[]? args)
        {
            log.WriteLine($"offline={method?.Name}");
            switch (method?.Name) {
                case "get_ConnectionState": return Activator.CreateInstance(method.ReturnType);
                case "add_ConnectionStateChanged":
                case "remove_ConnectionStateChanged": return null;
                default:
                    Check(false, "unexpected device request");
                    throw new InvalidOperationException("Unexpected device request");
            }
        }
    }

    [STAThread]
    public static int Main(string[] args)
    {
        var desktop = new StringBuilder(256);
        if (Environment.Is64BitProcess ||
            !GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()), 2, desktop, 512, out _) ||
            !desktop.ToString().StartsWith("WindowChanger-StartupTest-", StringComparison.Ordinal)) return 2;
        string folder = Environment.GetEnvironmentVariable("WC_COMPILED_TEST")!;
        using var file = new StreamWriter(new FileStream(Path.Combine(folder, "window.log"),
            FileMode.CreateNew, FileAccess.Write, FileShare.Read)) { AutoFlush = true };
        log = file;
        try {
            var dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
                                   "Visual Studio", "Shared", "RemotedSimulator");
            var path = Path.Combine(dir, Library + ".dll");
            var coreLibrary = Path.Combine(dir, "Microsoft.Simulator.Core.dll");
            if (Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))) != Expected ||
                Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(coreLibrary))) !=
                    "334791AEF5B31B200F80F5A75AFEA801CDEB426756101E5BA13B3DB9AE665B58")
                throw new InvalidDataException("Installed view changed");
            var domain = AssemblyLoadContext.Default;
            domain.Resolving += (load, name) => {
                if (name.Name == null || Path.GetFileName(name.Name) != name.Name ||
                    name.Name.EndsWith(".resources", StringComparison.OrdinalIgnoreCase)) return null;
                string dll = Path.Combine(dir, name.Name + ".dll");
                if (!File.Exists(dll)) return null;
                log.WriteLine($"dependency={name.Name}");
                return load.LoadFromAssemblyPath(dll);
            };
            var assembly = domain.LoadFromAssemblyPath(path);
            var app = new Application();
            app.Resources.MergedDictionaries.Add(Skin("Windows10-Dark"));
            app.Resources["BoolToVisibility"] = new BooleanToVisibilityConverter();
            bool three = args.Contains("--compiled-three");
            if (three) {
                var client = assembly.GetType("Microsoft.Simulator.Windows.App", true)!
                    .GetField("Client", BindingFlags.Public | BindingFlags.Static)!;
                if (!client.FieldType.IsInterface || client.GetValue(null)!=null)
                    throw new InvalidOperationException("Unexpected connection state");
                client.SetValue(null, DispatchProxy.Create(client.FieldType, typeof(OfflineClient)));
            }
            string name = three ? "Microsoft.Simulator.Windows.DeviceLauncher" : TypeName;
            var window = (Window)Activator.CreateInstance(assembly.GetType(name, true)!, true)!;
            var root = (Grid)window.Content;
            var row = (Grid)root.Children[0];
            var text = (TextBlock)row.Children[0];
            var originals = row.Children.OfType<ButtonBase>().ToArray();
            var close = (Button)originals.Last();
            int minClicks=0, maxClicks=0;
            if (three) {
                originals[0].Click += (_,_)=>minClicks++;
                originals[1].Click += (_,_)=>maxClicks++;
            }
            var body = root.Children[1];
            var contents = root.Children.Cast<UIElement>().ToArray();
            var columns = row.ColumnDefinitions.ToArray();
            var widths = columns.Select(c=>c.Width).ToArray();
            var chrome = WindowChrome.GetWindowChrome(window)!;
            log.WriteLine($"view={window.GetType().FullName} body={body.GetType().FullName} process={Environment.ProcessId}");
            Check(window.GetType().Assembly == assembly && row.Name == "titleBar" &&
                  originals.Length==(three ? 3 : 1) && row.Children.Count==originals.Length+1 &&
                  columns.Length==originals.Length+2 && Grid.GetColumn(close)==columns.Length-1 &&
                  (three ? window.ResizeMode==ResizeMode.CanResizeWithGrip && originals[1] is ToggleButton :
                    window.ResizeMode==ResizeMode.NoResize &&
                    body.GetType().FullName=="Microsoft.Simulator.Windows.Controls.RemoteControl"),
                  $"compiled {columns.Length}-column title and original body");
            int clicks = 0, vetoes = 0;
            bool veto = false, everMounted = false;
            Window? controller = null;
            IntPtr owner = IntPtr.Zero;
            var handle = new WindowInteropHelper(window);
            void Trace(string step)
            {
                var hwnd=handle.Handle;
                bool State(string name) => hwnd!=IntPtr.Zero && GetProp(hwnd,"Macdows.WindowStyler."+name+".v1")!=IntPtr.Zero;
                log.WriteLine($"event={step} hwnd={hwnd} root={hwnd!=IntPtr.Zero && HwndSource.FromHwnd(hwnd)?.RootVisual==window} " +
                    $"loaded={window.IsLoaded} visible={window.IsVisible} pending={State("PendingShow")} requested={State("Request")} " +
                    $"owned={State("Owner")} caption={chrome.CaptionHeight} controls={row.Children.Count}");
            }
            void Layout(object? sender, EventArgs e) { window.LayoutUpdated-=Layout; Trace("layout"); }
            window.LayoutUpdated+=Layout;
            window.SourceInitialized+=(_,_)=>Trace("source");
            window.Loaded+=(_,_)=>Trace("loaded");
            if (args is ["--managed", var core, _]) {
                // Isolate template support from native startup delivery.
                var entry = domain.LoadFromAssemblyPath(core).GetType("Macdows.WpfInline.Entry", true)!;
                controller = new Window();
                owner = new WindowInteropHelper(controller).EnsureHandle();
                app.MainWindow = window;
                app.ShutdownMode = ShutdownMode.OnMainWindowClose;
                int Call(string method) => (int)entry.GetMethod(method)!.Invoke(null,
                    new object[] { $"{handle.Handle.ToInt64()}|{owner.ToInt64()}|258" })!;
                void Diagnose(string stage) {
                    int probe = Call("Probe");
                    var slot = entry.GetMethod("TitleSlot", BindingFlags.NonPublic | BindingFlags.Static)!;
                    var click = entry.GetNestedType("ClickTitle", BindingFlags.NonPublic)!;
                    var title = click.GetMethod("Inspect")!.Invoke(null, new object?[] { window, null });
                    var bound = click.GetMethod("CaptionBound", BindingFlags.NonPublic | BindingFlags.Instance)!;
                    bool matches = title != null && (bool)bound.Invoke(title,null)!;
                    bool mountable = title != null && (bool)click.GetMethod("CanMount")!.Invoke(title,null)!;
                    log.WriteLine($"managed={stage} probe={probe} slot={slot.Invoke(null,new object[]{window,row})} " +
                                  $"bound={matches} style={close.Style==close.TryFindResource("CloseButtonStyle")} mountable={mountable}");
                    for (FrameworkElement? item=row; item!=null; item=VisualTreeHelper.GetParent(item) as FrameworkElement) {
                        if (item is Grid g && g.TemplatedParent==window)
                            foreach (FrameworkElement visual in g.Children)
                                log.WriteLine($"templateChild={visual.GetType().Name} horizontal={visual.HorizontalAlignment} " +
                                              $"vertical={visual.VerticalAlignment} margin={visual.Margin} visible={visual.Visibility}");
                        var border=item as Border;
                        log.WriteLine($"path={item.GetType().Name} templated={item.TemplatedParent==window} " +
                                      $"align={item.HorizontalAlignment} margin={item.Margin} border={border?.BorderThickness} " +
                                      $"padding={border?.Padding} frame={window.BorderThickness}");
                    }
                    if (probe==0) log.WriteLine($"attach={Call("Attach")}");
                }
                window.SourceInitialized += (_,_) => { if (Red()==null) Diagnose("source"); };
                window.Loaded += (_,_) => { if (Red()==null) Diagnose("loaded"); };
            }
            close.AddHandler(ButtonBase.ClickEvent, new RoutedEventHandler((_,_)=>clicks++), true);
            window.Closing += (_, e) => { if (veto) { e.Cancel=true; vetoes++; } };
            Button? Red() => row.Children.OfType<Border>().SingleOrDefault()?.Child is StackPanel lights &&
                lights.Children.Count == 3 && (lights.Children[1].Visibility==Visibility.Visible)==three &&
                (lights.Children[2].Visibility==Visibility.Visible)==three ? lights.Children[0] as Button : null;
            void FinishManaged()
            {
                if (controller==null) return;
                if (everMounted)
                    Check(SendMessage(handle.Handle, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
                                      owner, IntPtr.Zero).ToInt32()==0x4D414357, "managed detach acknowledged");
                Later(window.Close);
            }
            ResizeGrip? originalGrip = null;
            bool GripPreserved()
            {
                if (!three) return true;
                if (VisualTreeHelper.GetChild(window,0) is not Border { Child:Grid grid } ||
                    grid.Children.OfType<ResizeGrip>().SingleOrDefault() is not { } grip) return false;
                originalGrip ??= grip;
                return originalGrip==grip && grip.IsEnabled && grip.IsHitTestVisible &&
                       (window.WindowState!=WindowState.Normal || grip.IsVisible);
            }
            bool Ready(string stage)
            {
                var red = Red();
                var box = red?.TransformToAncestor(root).TransformBounds(new Rect(red.RenderSize)) ?? Rect.Empty;
                // Read back native hit testing after layout. No slot is positioned by these samples.
                int hit = 0;
                if (red is { IsVisible:true }) {
                    var point = red.PointToScreen(new Point(red.ActualWidth/2, red.ActualHeight/2));
                    hit = SendMessage(handle.Handle, 0x84, IntPtr.Zero,
                        new IntPtr(((int)point.X & 65535) | ((int)point.Y << 16))).ToInt32();
                }
                bool ok = GripPreserved() && hit==1 && red is { IsEnabled:true, IsVisible:true, IsHitTestVisible:true } &&
                    box.Width > 0 && Math.Abs(box.Left) < 0.01 && row.Children.Count==originals.Length+2 &&
                    row.ColumnDefinitions.Count==columns.Length+1 &&
                    originals.All(b=>b.Visibility==Visibility.Collapsed && !b.IsEnabled && !b.IsHitTestVisible) &&
                    window.WindowStyle == WindowStyle.None &&
                    row.ActualWidth == root.ActualWidth && row.ActualHeight == chrome.CaptionHeight &&
                    row.Children.Contains(text) && root.Children[1] == body && text.Text==window.Title;
                log.WriteLine($"stage={stage} ready={ok} clientHit={hit} left={box.Left} row={row.ActualWidth} height={row.ActualHeight} caption={chrome.CaptionHeight} original={close.Visibility}/{close.IsEnabled}/{close.IsHitTestVisible} chromeHit={WindowChrome.GetIsHitTestVisibleInChrome(close)}");
                return ok;
            }
            bool Restored() => GripPreserved() && Red()==null && row.Children.Count==originals.Length+1 && row.Children[0]==text &&
                originals.Select((b,i)=>row.Children[i+1]==b && b.IsEnabled && b.IsVisible && b.IsHitTestVisible &&
                    WindowChrome.GetIsHitTestVisibleInChrome(b) && Grid.GetColumn(b)==i+2).All(ok=>ok) &&
                row.ColumnDefinitions.SequenceEqual(columns) && columns.Select(c=>c.Width).SequenceEqual(widths) &&
                root.Children.Cast<UIElement>().SequenceEqual(contents) && chrome.CaptionHeight==row.ActualHeight;
            void Invoke(Button target) => ((IInvokeProvider)new ButtonAutomationPeer(target)
                .GetPattern(PatternInterface.Invoke)).Invoke();
            void Later(Action action) => window.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, action);
            void ExerciseState()
            {
                var lights = (StackPanel)Red()!.Parent;
                var green = (Button)lights.Children[2];
                var yellow = (Button)lights.Children[1];
                Invoke(green);
                Later(() => {
                    Check(maxClicks==1 && window.WindowState==WindowState.Maximized && Ready("maximized"),
                          "original maximize Click");
                    Invoke(green);
                    Later(() => {
                        Check(maxClicks==2 && window.WindowState==WindowState.Normal && Ready("restored"),
                              "original restore Click");
                        Invoke(yellow);
                        Later(() => {
                            Check(minClicks==1 && window.WindowState==WindowState.Minimized, "original minimize Click");
                            window.WindowState=WindowState.Normal;
                            Later(() => {
                                Check(Ready("normal"), "visible title after minimizing");
                                Exercise();
                            });
                        });
                    });
                });
            }
            void Exercise()
            {
                var initialRed = Red()!;
                var originalStyle = close.Style;
                int exposed = 0, lost = 0;
                void Exposed(object sender, DependencyPropertyChangedEventArgs e) { if ((bool)e.NewValue) ++exposed; }
                void Lost(object sender, DependencyPropertyChangedEventArgs e) { if (!(bool)e.NewValue) ++lost; }
                foreach (var b in originals) b.IsVisibleChanged += Exposed;
                initialRed.IsVisibleChanged += Lost;
                var alt = Skin("Windows10-HighContrast");
                app.Resources.MergedDictionaries[0] = alt;
                Later(() => {
                    Check(close.Style != originalStyle && close.Style==row.FindResource("CloseButtonStyle") &&
                          Ready("contrast"), "installed high-contrast theme changed the original style");
                    row.FlowDirection = FlowDirection.RightToLeft;
                    Later(() => {
                        Check(Ready("rtl"), "mirror keeps the physical left edge");
                        row.FlowDirection = FlowDirection.LeftToRight;
                        app.Resources.MergedDictionaries[0] = Skin("Windows10-Dark");
                        Later(() => {
                            Check(Ready("dark"), "return to dark theme and normal direction");
                            foreach (var b in originals) b.IsVisibleChanged -= Exposed;
                            initialRed.IsVisibleChanged -= Lost;
                            Check(exposed==0 && lost==0 && initialRed==Red(),
                                  $"original exposures={exposed} light disappearances={lost} during theme and mirror");
                            if (Red() is not { } red) { FinishManaged(); return; }
                            veto=true;
                            Invoke(red);
                            Later(() => {
                                veto=false;
                                Check(clicks==1 && vetoes==1 && window.IsVisible && Ready("veto"),
                                      "one native title Click and one close veto");
                                FinishManaged();
                            });
                        });
                    });
                });
            }
            app.DispatcherUnhandledException += (_,e) => {
                log.WriteLine("ERROR " + e.Exception); e.Handled=true; app.Shutdown(6);
            };
            void First(object? sender, EventArgs e)
            {
                if (!window.IsVisible) return;
                CompositionTarget.Rendering -= First;
                Trace("first");
                bool ready = everMounted = Ready("first");
                Check(ready, "first visible WPF rendering");
                SetProp(new WindowInteropHelper(window).Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(ready ? 2 : 3));
                if (ready) Later(three ? ExerciseState : Exercise); else Later(FinishManaged);
            }
            CompositionTarget.Rendering += First;
            window.Closing += (_,_) => {
                if (veto) return;
                Check(everMounted && Restored(), "controller returned original controls, columns, caption and body");
                log.WriteLine($"finished failures={failures} clicks={clicks} vetoes={vetoes}");
            };
            var result = app.Run(window);
            return result != 0 ? result : failures == 0 && clicks==1 && vetoes==1 ? 0 : 1;
        } catch (Exception e) {
            log.WriteLine("ERROR " + e);
            return 4;
        }
    }
}

