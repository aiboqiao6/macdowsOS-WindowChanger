using System.Runtime.InteropServices;
using System.Text.Json;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Styling;
using Avalonia.Threading;
using Avalonia.VisualTree;
using FluentAvalonia.Styling;
using FluentAvalonia.UI.Controls;
using FluentAvalonia.UI.Windowing;
using Path = System.IO.Path;

namespace OwnedAvaloniaFixture;

internal static class Program
{
    public static string Output = "";
    public static string? ReviewLibrary;
    public static bool ControllerReview;
    [STAThread] public static void Main(string[] args)
    {
        Output = Path.GetFullPath(args.Single(a => a.StartsWith("--fixture-output=")).Split('=', 2)[1]);
        Directory.CreateDirectory(Output);
        ControllerReview = args.Contains("--fixture-controller");
        ReviewLibrary = args.FirstOrDefault(a => a.StartsWith("--fixture-review="))?.Split('=', 2)[1];
        AppBuilder.Configure<App>().UsePlatformDetect().StartWithClassicDesktopLifetime(args);
    }
}
public sealed class App : Application
{
    public override void Initialize() => Styles.Add(new FluentAvaloniaTheme());
    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime lifetime)
        {
            RequestedThemeVariant = lifetime.Args?.Contains("--fixture-light") == true ? ThemeVariant.Light : ThemeVariant.Dark;
            lifetime.MainWindow = new FixtureWindow(Program.Output);
        }
        base.OnFrameworkInitializationCompleted();
    }
}
public sealed partial class FixtureWindow : AppWindow
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr h, string name, IntPtr value);
    readonly string output;
    Grid lane = null!;
    TitleBar titleHost = null!;
    readonly bool directContent;
    NavigationView? navigation;
    AutoCompleteBox? search;
    Button bodyAction = null!;
    Button toolbar = null!;
    int bodyActionCount;
    readonly TextBox entry = new() { Text = "Keep this original text", Width = 300 };
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(150) };
    int lastCommand;
    int rebuilt;
    int actionCount;
    int closeRequests;
    bool allowClose;
    public FixtureWindow(string output, bool directContent = false)
    {
        this.output = output;
        this.directContent = directContent;
        Directory.CreateDirectory(output);
        Title = "Owned Avalonia title fixture";
        Width = 1000; Height = 650; MinWidth = 720; MinHeight = 400;
        Topmost = true;
        TitleBar.ExtendsContentIntoTitleBar = true;
        TitleBar.TitleBarHitTestType = TitleBarHitTestType.Complex;
        TitleBar.Height = 40;
        Build();
        if (Program.ControllerReview) ExpectFirstTitle(directContent ? "child" : "main", firstTitle);
        Closing += (_, e) => { closeRequests++; e.Cancel = !allowClose; };
        Opened += (_, _) => {
            if (Program.ControllerReview)
            {
                if (!directContent) Dispatcher.UIThread.Post(() => _ = ReviewController(), DispatcherPriority.Loaded);
                return;
            }
            SetProp(TryGetPlatformHandle()!.Handle, "Macdows.WindowStyler.Sample.PaintCount", new IntPtr(1));
            Save("ready.json", new { hwnd = TryGetPlatformHandle()!.Handle.ToInt64(), pid = Environment.ProcessId,
                avalonia = typeof(Window).Assembly.FullName, fluent = typeof(AppWindow).Assembly.FullName });
            if (Program.ReviewLibrary is { } library)
            {
                if (!directContent) Dispatcher.UIThread.Post(() => _ = ReviewTitles(library), DispatcherPriority.Loaded);
            }
            else timer.Start();
        };
        timer.Tick += (_, _) => { try { Tick(); } catch (Exception error) { Save("tick-error.json", new { error = error.ToString() }); } };
        Closed += (_, _) => timer.Stop();
    }
    void Build()
    {
        Save("build-phase.json", new { rebuilt, phase = "start" });
        if (entry.Parent is StackPanel old) old.Children.Remove(entry);
        Save("build-phase.json", new { rebuilt, phase = "entry detached" });
        var root = new Grid { RowDefinitions = new RowDefinitions("Auto,*") };
        lane = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto"),
            Margin = new Thickness(0, 0, 140, 0), Background = Brushes.Transparent };
        var title = new TextBlock { Text = "Original title content", VerticalAlignment = VerticalAlignment.Center,
            Margin = new Thickness(14, 0, 0, 0) };
        lane.Children.Add(title);
        toolbar = new Button { Content = "Original toolbar action", VerticalAlignment = VerticalAlignment.Center };
        AppWindow.SetAllowInteractionInTitleBar(toolbar, true);
        toolbar.Click += (_, _) => actionCount++;
        Grid.SetColumn(toolbar, 2); lane.Children.Add(toolbar);
        titleHost = new TitleBar { Name = directContent ? "PART_TitleBar" : "TitleBarHost", Content = lane, Height = 40 };
        root.Children.Add(titleHost);
        var body = new StackPanel { Margin = new Thickness(24), Spacing = 18 };
        body.Children.Add(new TextBlock { Text = "The title row, toolbar and editor must stay visible." });
        body.Children.Add(entry);
        body.Children.Add(new TextBlock { Text = "This is an owned test window. No user application is closed or rethemed." });
        bodyAction = new Button { Content = "Original content action" };
        bodyAction.Click += (_, _) => bodyActionCount++;
        body.Children.Add(bodyAction);
        if (directContent)
        {
            search = new AutoCompleteBox {
                Name = "FixtureSearch", Width = 220, VerticalAlignment = VerticalAlignment.Center
            };
            AppWindow.SetAllowInteractionInTitleBar(search, true);
            Grid.SetColumn(search, 1);
            lane.Children.Add(search);
            Grid.SetRow(body, 1);
            root.Children.Add(body);
            Content = root;
            return;
        }
        navigation = new NavigationView {
            Name = "FixtureNavigation", PaneDisplayMode = NavigationViewPaneDisplayMode.Left,
            IsBackButtonVisible = false, IsPaneToggleButtonVisible = false, Content = body
        };
        navigation.Resources["NavigationViewContentMargin"] = new Thickness(0, 40, 0, 0);
        Grid.SetRowSpan(navigation, 2);
        root.Children.Add(navigation);
        Content = new MainView { Content = root };
        Save("build-phase.json", new { rebuilt, phase = "content assigned" });
    }
    void Save(string name, object value) => File.WriteAllText(Path.Combine(output, name), JsonSerializer.Serialize(value));
    Border? TitleLights()
    {
        return this.GetVisualDescendants().OfType<Border>().SingleOrDefault(control => control.Name == "MacdowsTitleLights");
    }

    void ChangeFrame(string mode)
    {
        titleHost.ObserveNextRender = () =>
        {
            var lights = TitleLights();
            var original = this.GetVisualDescendants().OfType<MinMaxCloseControl>().SingleOrDefault();
            Save($"frame-{lastCommand}.json", new {
                mode, state = WindowState.ToString(), defaultTitle = TemplateSettings.IsTitleBarContentVisible,
                lightsAttached = lights != null, lightsWidth = lights?.Bounds.Width,
                originalVisible = original?.IsVisible, originalEnabled = original?.IsEnabled,
                originalHitTest = original?.IsHitTestVisible, navigationRow = navigation == null ? (int?)null : Grid.GetRow(navigation),
                navigationRows = navigation == null ? (int?)null : Grid.GetRowSpan(navigation)
            });
        };

        if (mode == "fullscreen")
            WindowState = WindowState.FullScreen;
        else
        {
            TitleBar.ExtendsContentIntoTitleBar = mode == "content-title";
            WindowState = WindowState.Normal;
        }
        titleHost.InvalidateVisual();
    }

    void Tick()
    {
        var commandFile = Path.Combine(output, "command.json");
        if (File.Exists(commandFile)) try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(commandFile));
            var command = document.RootElement;
            var id = command.GetProperty("id").GetInt32();
            if (id != lastCommand)
            {
                lastCommand = id;
                var action = command.GetProperty("action").GetString();
                Save("command-start.json", new { lastCommand, action });
                if (action == "theme") Application.Current!.RequestedThemeVariant = command.GetProperty("value").GetString() == "light" ? ThemeVariant.Light : ThemeVariant.Dark;
                if (action == "capabilities") { CanMinimize = command.GetProperty("minimize").GetBoolean(); CanMaximize = command.GetProperty("maximize").GetBoolean(); }
                if (action == "refresh")
                {
                    var group = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                    group.IsVisible = true; group.IsEnabled = true; group.IsHitTestVisible = true;
                    lane.Margin = new Thickness(12, 0, 140, 0);
                }
                if (action == "rebuild")
                {
                    rebuilt++;
                    Build();
                    EventHandler? firstLayout = null;
                    firstLayout = (_, _) =>
                    {
                        LayoutUpdated -= firstLayout;
                        var lights = TitleLights();
                        var caption = this.GetVisualDescendants().OfType<MinMaxCloseControl>().SingleOrDefault();
                        Save("first-rebuild-layout.json", new { rebuilt, originalHidden = caption?.IsVisible == false,
                            lightsAttached = lights != null });
                    };
                    LayoutUpdated += firstLayout;
                }
                if (action == "mirror")
                    this.GetVisualDescendants().OfType<TitleBar>().Single().FlowDirection = FlowDirection.RightToLeft;
                if (action == "move-toolbar")
                    Grid.SetColumn(toolbar, command.GetProperty("column").GetInt32());
                if (action == "open-owned")
                {
                    var child = new FixtureWindow(Path.Combine(output, "owned"), directContent: true)
                    {
                        ShowAsDialog = true
                    };
                    _ = child.ShowDialog(this);
                }
                if (action == "caption-close-enabled")
                {
                    var group = this.GetVisualDescendants().OfType<MinMaxCloseControl>().Single();
                    var close = group.GetVisualDescendants().OfType<Button>().Single(b => b.Name == "CloseButton");
                    close.IsEnabled = command.GetProperty("value").GetBoolean();
                }
                if (action == "frame") ChangeFrame(command.GetProperty("mode").GetString()!);
                if (action == "restore") WindowState = WindowState.Normal;
                if (action == "close") { allowClose = true; Close(); }
                if (action == "click")
                {
                    var label = command.GetProperty("label").GetString();
                    var button = this.GetVisualDescendants().OfType<Button>().Single(b =>
                        Avalonia.Automation.AutomationProperties.GetName(b) == label);
                    if (button.IsEnabled) button.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
                }
            }
        }
        catch (Exception error) { Save("command-error.json", new { lastCommand, error = error.ToString() }); }
        var original = this.GetVisualDescendants().OfType<MinMaxCloseControl>().SingleOrDefault();
        var lights = TitleLights();
        var host = this.GetVisualDescendants().OfType<TitleBar>().SingleOrDefault();
        var toolbarPoint = toolbar.IsAttachedToVisualTree()
            ? toolbar.PointToScreen(new Point(toolbar.Bounds.Width / 2, toolbar.Bounds.Height / 2)) : default;
        var left = host?.IsAttachedToVisualTree() == true ? host.PointToScreen(host.FlowDirection == FlowDirection.RightToLeft ?
            new Point(host.Bounds.Width, 0) : default).X : (int?)null;
        var lightLeft = lights?.IsAttachedToVisualTree() == true ?
            lights.PointToScreen(default).X : (int?)null;
        var bodyPoint = bodyAction.IsAttachedToVisualTree()
            ? bodyAction.PointToScreen(new Point(bodyAction.Bounds.Width / 2, bodyAction.Bounds.Height / 2)) : default;
        var navigationTopInset = navigation == null ? (double?)null :
            ((Thickness)navigation.Resources["NavigationViewContentMargin"]!).Top;
        var searchEditor = search?.GetVisualDescendants().OfType<TextBox>().FirstOrDefault();
        var searchPoint = searchEditor?.IsAttachedToVisualTree() == true
            ? searchEditor.PointToScreen(new Point(searchEditor.Bounds.Width / 2, searchEditor.Bounds.Height / 2)) : default;
        var lightPoints = lights?.GetVisualDescendants().OfType<Button>().Select(b =>
            b.PointToScreen(new Point(b.Bounds.Width / 2, b.Bounds.Height / 2))).ToArray();
        Save("status.json", new { lightPoints, bodyActionCount, bodyPoint, navigationTopInset, searchPoint, searchText = search?.Text,
            searchFocused = searchEditor?.IsKeyboardFocusWithin,
            navigationRow = navigation == null ? (int?)null : Grid.GetRow(navigation), navigationRows = navigation == null ? (int?)null : Grid.GetRowSpan(navigation), left, lightLeft, lastCommand, rebuilt, actionCount, closeRequests, entry.Text, theme = ActualThemeVariant.ToString(),
            state = WindowState.ToString(), laneLeft = lane.Margin.Left,
            originalVisible = original?.IsVisible, originalEnabled = original?.IsEnabled,
            originalHitTest = original?.IsHitTestVisible,
            enabled = lights?.GetVisualDescendants().OfType<Button>().Select(b => b.IsEnabled),
            visibleLights = lights?.GetVisualDescendants().OfType<Button>().Count(b => b.IsVisible),
            originalDialogControls = original?.GetVisualDescendants().OfType<Button>()
                .Where(b => b.IsVisible).Select(b => b.Name).ToArray(),
            lightsAttached = lights != null, columnCount = lane.ColumnDefinitions.Count, toolbarColumn = Grid.GetColumn(toolbar), toolbarPoint });
    }
}
