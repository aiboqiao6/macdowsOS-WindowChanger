using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Threading;
using Macdows.WpfInline;

namespace Microsoft.VisualStudio.PlatformUI.Shell.Controls
{
    public class CustomChromeWindow : Window {}
}

namespace TestArt
{
    public class GlyphButton : Button {}
    public class PanelWindow : Microsoft.VisualStudio.PlatformUI.Shell.Controls.CustomChromeWindow
    {
        public static readonly RoutedCommand CloseCommand = new RoutedCommand("Close", typeof(PanelWindow));
    }

    static class ArtworkTests
    {
        [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
        [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
        static void Pump()
        {
            Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {}));
        }
        static void Check(bool ok, string s)
        {
            if (!ok) throw new Exception(s);
            Console.WriteLine("PASS "+s);
        }
        static bool Hit(Window owner, Button button, Point point)
        {
            var hit=owner.InputHitTest(point) as DependencyObject;
            return hit!=null && (button==hit || button.IsAncestorOf(hit));
        }

        // Render the actual template at the requested monitor scale. Transparent
        // hit padding must not contribute to the diameter of the painted disk.
        static void Disk(Button button, int dpi, int rgb)
        {
            int[] data=new int[64*64];
            int x=(int)(button.ActualWidth*dpi/192.0);
            int y=(int)(button.ActualHeight*dpi/192.0);
            double w=0,h=0;
            var owner=Window.GetWindow(button);
            var full=new System.Windows.Media.Imaging.RenderTargetBitmap(
                (int)Math.Ceiling(owner.ActualWidth*dpi/96), (int)Math.Ceiling(owner.ActualHeight*dpi/96),
                dpi,dpi,PixelFormats.Pbgra32);
            full.Render(owner);
            var pt=button.TranslatePoint(new Point(),owner);
            full.CopyPixels(new Int32Rect((int)Math.Round(pt.X*dpi/96),(int)Math.Round(pt.Y*dpi/96),64,64),data,256,0);
            for(int i=0;i<64;i++)
            {
                w+=((uint)data[i+64*y]>>24)/255.0;
                h+=((uint)data[x+64*i]>>24)/255.0;
            }
            int center=data[x+64*y]&0xffffff;
            Console.WriteLine("paint dpi="+dpi+" rgb="+center.ToString("X6")+" size="+w.ToString("F2")+"x"+h.ToString("F2"));
            Check(center==rgb && Math.Abs(w-dpi/8.0)<.6 && Math.Abs(h-dpi/8.0)<.6,"circle and transparent padding");
        }

        [STAThread]
        public static int Main()
        {
            var app = new Application();
            var controller = new Window();
            var handle = new WindowInteropHelper(controller).EnsureHandle();
            var owner = new PanelWindow { Width=820, Height=400, WindowStyle=WindowStyle.None, ResizeMode=ResizeMode.NoResize };
            try
            {
                int called=0;
                bool allow=true;
                owner.CommandBindings.Add(new CommandBinding(PanelWindow.CloseCommand,
                    (s,e)=> { ++called; e.Handled=true; }, (s,e)=> { e.CanExecute=allow; e.Handled=true; }));
                var style=new Style(typeof(GlyphButton));
                style.Setters.Add(new Setter(FrameworkElement.WidthProperty,new System.Windows.Data.Binding { Source=17.0 }));
                style.Setters.Add(new Setter(FrameworkElement.HeightProperty,new System.Windows.Data.Binding { Source=17.0 }));
                owner.Resources.Add("CloseButtonStyle",style);
                owner.Template=(ControlTemplate)XamlReader.Parse(@"
<ControlTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'
 xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml'
 xmlns:t='clr-namespace:TestArt;assembly=ArtworkTests' TargetType='{x:Type t:PanelWindow}'>
 <AdornerDecorator><Border BorderThickness='1'><Grid>
 <Grid.RowDefinitions><RowDefinition Height='40'/><RowDefinition/><RowDefinition Height='40'/></Grid.RowDefinitions>
 <Grid.ColumnDefinitions><ColumnDefinition Width='49'/><ColumnDefinition Width='360'/><ColumnDefinition Width='49'/><ColumnDefinition Width='20'/><ColumnDefinition/><ColumnDefinition Width='29'/></Grid.ColumnDefinitions>
 <StackPanel Visibility='Collapsed' Grid.ColumnSpan='2'/>
 <Image Grid.RowSpan='5' Grid.ColumnSpan='3'/>
 <StackPanel Grid.Row='1' Grid.Column='1'/>
 <Rectangle Grid.Column='3' Grid.ColumnSpan='3' Grid.RowSpan='3'/>
 <t:GlyphButton Name='CloseButton' Grid.Column='4' VerticalAlignment='Top' HorizontalAlignment='Right' IsCancel='True'
 Margin='0,20,0,0' Command='{x:Static t:PanelWindow.CloseCommand}' Style='{DynamicResource CloseButtonStyle}'>
 <Path Data='M1 1 L9 9'/>
 </t:GlyphButton>
 <StackPanel Grid.Column='4' Grid.RowSpan='3' VerticalAlignment='Center'/>
 </Grid></Border></AdornerDecorator>
</ControlTemplate>");
                owner.Show(); Pump();
                var hwnd = new WindowInteropHelper(owner).Handle;
                string request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
                var b=(GlyphButton)owner.Template.FindName("CloseButton",owner);
                var g=(Grid)VisualTreeHelper.GetParent(b);
                var state=g.Children[0];
                var orig=b.Template;
                var art=g.Children[1];
                var bounds=art.RenderSize;
                var old=b.PointToScreen(new Point());
                var oldCenter=b.TranslatePoint(new Point(b.ActualWidth/2,b.ActualHeight/2),owner);
                Check(Hit(owner,b,oldCenter),"original hit");
                Func<bool> restored=()=>Grid.GetColumn(b)==4 && b.Template==orig && b.Margin==new Thickness(0,20,0,0) &&
                    b.HorizontalAlignment==HorizontalAlignment.Right && b.ActualWidth==17 && b.PointToScreen(new Point())==old;
                state.Visibility=Visibility.Visible; Pump();
                Check(Entry.Probe(request)!=0 && restored(),"occupied edge");
                state.Visibility=Visibility.Collapsed;
                b.Command=ApplicationCommands.Close; Pump();
                Check(Entry.Probe(request)!=0 && restored(),"unrelated command");
                b.Command=PanelWindow.CloseCommand; Pump();
                Check(Entry.Probe(request)==0,"candidate");
                Check(Entry.Attach(request)==0,"attach"); Pump();
                Check(Grid.GetColumn(b)==0 && b.Template!=orig && b.IsCancel && b.Command==PanelWindow.CloseCommand,"original command and cancel");
                Check(g.Children.Count==6 && g.Children[1]==art && art.RenderSize==bounds,"preserved image and grid");
                var dot=(System.Windows.Shapes.Ellipse)b.Template.FindName("Dot",b);
                var center=dot.TranslatePoint(new Point(6,6),owner);
                Console.WriteLine("center="+center);
                Check(Math.Abs(center.X-18)<0.8 && Math.Abs(center.Y-29.5)<0.8 && dot.ActualWidth==12,"position and diameter");
                Check(Hit(owner,b,center) && !Hit(owner,b,oldCenter),"new hit and retired hit");
                foreach(int dpi in new int[]{96,120,144}) Disk(b,dpi,0xFF5F57);
                ((IInvokeProvider)new ButtonAutomationPeer(b).GetPattern(PatternInterface.Invoke)).Invoke(); Pump();
                Check(called==1 && b.Template!=orig,"close veto");
                allow=false; CommandManager.InvalidateRequerySuggested(); Pump();
                Check(!b.IsEnabled,"disabled");
                foreach(int dpi in new int[]{96,120,144}) Disk(b,dpi,0x969696);
                allow=true; CommandManager.InvalidateRequerySuggested(); Pump();
                state.Visibility=Visibility.Visible; Pump();
                Check(restored(),"yield to business controls");
                state.Visibility=Visibility.Collapsed; Pump();
                Check(Grid.GetColumn(b)==0,"reclaim");
                b.Visibility=Visibility.Collapsed; Pump();
                Check(Grid.GetColumn(b)==4 && b.Template==orig,"page hides close");
                b.Visibility=Visibility.Visible; Pump();
                Check(Grid.GetColumn(b)==0,"page shows close");
                g.FlowDirection=FlowDirection.RightToLeft; Pump();
                dot=(System.Windows.Shapes.Ellipse)b.Template.FindName("Dot",b);
                Check(Grid.GetColumn(b)==5 && dot!=null && Math.Abs(dot.TranslatePoint(new Point(6,6),owner).X-18)<.8,
                    "physical edge after mirroring");
                g.FlowDirection=FlowDirection.LeftToRight; Pump();
                Check(Grid.GetColumn(b)==0 && b.IsCancel,"restore direction");
                Func<bool> atEdge=()=> Grid.GetColumn(b)==0 && b.Template!=orig &&
                    Math.Abs(b.TranslatePoint(new Point(b.ActualWidth/2,0),owner).X-18)<.8;
                Func<bool> original=()=>Grid.GetColumn(b)==4 && b.Template==orig &&
                    b.HorizontalAlignment==HorizontalAlignment.Right && b.Margin==new Thickness(0,20,0,0);
                g.Margin=new Thickness(4,0,0,0); Pump();
                Check(atEdge(),"absorb available margin");
                g.Margin=new Thickness(24,0,0,0); Pump();
                Check(original() && !Hit(owner,b,center),"yield on inset overflow");
                g.Margin=new Thickness(0); Pump();
                Check(atEdge(),"reclaim after overflow");
                var border=(Border)VisualTreeHelper.GetParent(g);
                border.Padding=new Thickness(25,0,0,0); Pump();
                Check(original(),"yield on ancestor padding");
                border.Padding=new Thickness(0); Pump();
                Check(atEdge(),"reclaim after padding");
                b.SetCurrentValue(FrameworkElement.WidthProperty,9.0); Pump();
                Check(original() && b.ActualWidth==9,"yield narrow control");
                b.InvalidateProperty(FrameworkElement.WidthProperty); Pump();
                Check(atEdge() && b.ActualWidth==17,"reclaim bound width");
                b.SetCurrentValue(FrameworkElement.HeightProperty,28.0); Pump();
                Check(original() && b.ActualHeight==28,"yield on height overflow");
                b.InvalidateProperty(FrameworkElement.HeightProperty); Pump();
                Check(atEdge() && b.ActualHeight==17,"reclaim bound height");
                g.RowDefinitions[0].Height=new GridLength(32); Pump();
                Check(original(),"yield short first row");
                g.RowDefinitions[0].Height=new GridLength(40); Pump();
                Check(atEdge(),"reclaim first row");
                b.IsHitTestVisible=false; Pump();
                Check(original() && !b.IsHitTestVisible,"yield without input");
                b.IsHitTestVisible=true; Pump();
                Check(atEdge() && Hit(owner,b,center),"restore input");
                var detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,detach,handle,IntPtr.Zero).ToInt32()==0x4D414357,"detach"); Pump();
                Check(restored() && b.IsCancel && b.Command==PanelWindow.CloseCommand && art.RenderSize==bounds,"handback");
                Check(Hit(owner,b,oldCenter) && !Hit(owner,b,center),"restored hit and retired lamp");
                return 0;
            }
            catch(Exception e){Console.WriteLine(e);return 1;}
            finally {owner.Close();controller.Close();app.Shutdown();}
        }
    }
}
