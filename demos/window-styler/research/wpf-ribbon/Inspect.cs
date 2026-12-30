using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Ribbon;
using System.Windows.Shell;
using System.Windows.Media;

static class InspectRibbon
{
    static void Inspect(Control control, string name)
    {
        var part = control.Template.FindName(name, control) as FrameworkElement;
        Console.Write(name + ": ");
        if (part == null) { Console.WriteLine("absent"); return; }
        Console.WriteLine("{0} {1} hit={2} enabled={3} inChrome={4} parent={5}",
            part.GetType().Name, part.Visibility, part.IsHitTestVisible, part.IsEnabled,
            WindowChrome.GetIsHitTestVisibleInChrome(part), VisualTreeHelper.GetParent(part).GetType().Name);
        var button=part as Button;
        if (button != null)
            Console.WriteLine("  Command={0} target={1} param={2} parent={3}",button.Command,button.CommandTarget,
                button.CommandParameter,((FrameworkElement)button.Parent).Name);
        if (name == "PART_TitlePanel" || name == "PART_Icon" || name == "PART_CloseWindowButton")
        {
            for (FrameworkElement node = part; node != null && node != control;
                node = VisualTreeHelper.GetParent(node) as FrameworkElement)
                Console.WriteLine("  {0} {1} {2}x{3} {4} align={5} row={6} column={7} span={8}",
                    node.GetType().Name,node.Name,node.ActualWidth,node.ActualHeight,node.Margin,
                    node.HorizontalAlignment,Grid.GetRow(node),Grid.GetColumn(node),Grid.GetColumnSpan(node));
        }
    }

    [STAThread]
    static int Main(string[] args)
    {
        var app = new Application();
        app.DispatcherUnhandledException += (s,e) => { Console.WriteLine(e.Exception); Environment.Exit(2); };
        var window = new RibbonWindow { Width=980, Height=510, Title="Ribbon layout" };
        if (args.Length > 0)
        {
            var theme=(ResourceDictionary)Application.LoadComponent(new Uri(
                "/System.Windows.Controls.Ribbon;component/themes/" + args[0] + ".xaml", UriKind.Relative));
            window.Resources.MergedDictionaries.Add(theme);
            var style=(Style)theme[new ComponentResourceKey(typeof(Ribbon),"RibbonWindowStyle")];
            foreach (Setter setter in style.Setters)
            {
                Console.WriteLine("base setter {0} {1}",setter.Property,setter.Value);
                var reference=setter.Value as DynamicResourceExtension;
                if (reference != null) window.SetResourceReference(setter.Property,reference.ResourceKey);
                else window.SetValue(setter.Property,setter.Value);
            }
        }
        var ribbon = new Ribbon {Title="Ribbon title", QuickAccessToolBar=new RibbonQuickAccessToolBar(),
            ApplicationMenu=new RibbonApplicationMenu()};
        ribbon.QuickAccessToolBar.Items.Add(new RibbonButton {Label="Quick access"});
        ribbon.Items.Add(new RibbonTab {Header="Tools"});
        var grid=new Grid();
        grid.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        grid.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
        grid.RowDefinitions.Add(new RowDefinition());
        grid.Children.Add(ribbon);
        window.Content=grid;
        window.ContentRendered += (s,e) => {
            var chrome=WindowChrome.GetWindowChrome(window);
            Console.WriteLine("Ribbon={0} glass={1} style={2} chrome={3} nativeHit={4} frozen={5}",
                typeof(RibbonWindow).Assembly.GetName().Version,SystemParameters.IsGlassEnabled,window.WindowStyle,
                chrome == null ? "none" : chrome.GlassFrameThickness.ToString(),
                chrome != null && chrome.UseAeroCaptionButtons, chrome != null && chrome.IsFrozen);
            foreach (string name in new[]{"PART_Icon","TitleGrid","ButtonPanel","PART_MinimizeWindowButton",
                "PART_MaximizeWindowButton","PART_RestoreWindowButton","PART_CloseWindowButton"})
                Inspect(window,name);
            foreach (string name in new[]{"PART_TitlePanel","windowButtonPlaceHolder","windowIconPadding",
                "PART_TitleHost","QatTopHostContentPresenter"}) Inspect(ribbon,name);
            if (window.Template.FindName("PART_RestoreWindowButton",window) != null)
            {
                foreach (var state in new [] {WindowState.Maximized, WindowState.Normal, WindowState.Minimized, WindowState.Normal})
                {
                    window.WindowState = state;
                    window.Dispatcher.Invoke(System.Windows.Threading.DispatcherPriority.ApplicationIdle, new Action(()=>{}));
                    Console.Write("unmodified " + state + " ");
                    Inspect(window,"PART_RestoreWindowButton");
                }
            }
            window.Close();
        };
        return app.Run(window);
    }
}
