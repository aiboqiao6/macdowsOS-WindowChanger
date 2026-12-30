using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;

// Exercise the original view constructors and compiled layouts without
// creating a setup session, running the engine or invoking setup actions.
class BurnView
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd, int index);
    static IEnumerable<DependencyObject> Tree(DependencyObject root)
    {
        yield return root;
        for (int i=0; i<VisualTreeHelper.GetChildrenCount(root); ++i)
            foreach (var child in Tree(VisualTreeHelper.GetChild(root,i))) yield return child;
    }

    [STAThread] static int Main(string[] args)
    {
        var role = args.Single();
        var log = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, role+".log");
        try
        {
            var app = new Application();
            var assembly = Assembly.Load("Microsoft.Bootstrapper.Presentation");
            var type = assembly.GetType("Microsoft.Bootstrapper.Presentation."+role, true);
            bool main = role=="SetupWindow";
            var window = (Window)type.GetConstructors().Single().Invoke(new object[main ? 2 : 1]);
            // The normal close path requires an active session and may request a reboot.
            if (main) type.GetProperty("ErrorHappened",BindingFlags.Instance|BindingFlags.NonPublic)
                .SetValue(window,true,null);
            var body = (FrameworkElement)window.Content;
            var original = Tree(body).OfType<Button>().ToArray();
            EventHandler first = null;
            first = delegate {
                if (!window.IsVisible) return;
                CompositionTarget.Rendering -= first;
                var hwnd = new WindowInteropHelper(window).Handle;
                var edge = Tree(window).OfType<Border>().FirstOrDefault(b=>b.Name=="MacdowsTitleLights");
                var row = edge==null ? null : edge.Parent as DockPanel;
                var lights = edge==null ? new Button[0] : Tree(edge).OfType<Button>()
                    .Where(b=>b.IsEnabled && b.IsVisible).ToArray();
                bool left = row!=null && row.Children[0]==edge && lights.Length>0 &&
                    Math.Abs(lights[0].PointToScreen(new Point()).X-row.PointToScreen(new Point()).X)<0.6;
                bool intact = body.IsVisible && original.All(b=>Tree(body).Contains(b)) &&
                    (main || original.Length==(role=="ErrorDialog" ? 1 : 3));
                bool retired = (GetWindowLongW(hwnd,-16)&0xc00000)==0x800000;
                bool ok = left && lights.Length==(main ? 2 : 1) && retired && intact;
                File.WriteAllText(log,String.Format("{0} lights={1} left={2} retired={3} body={4} buttons={5}\n",
                    role,lights.Length,left,retired,intact,original.Length));
                SetProp(hwnd,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ok ? 2 : 3));
            };
            CompositionTarget.Rendering += first;
            if (main) app.Run(window);
            else window.ShowDialog();
            File.AppendAllText(log,"closed\n");
            return 0;
        }
        catch (Exception ex) { File.WriteAllText(log,ex.ToString()); return 1; }
    }
}
