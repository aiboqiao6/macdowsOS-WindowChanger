using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

using System.Reflection;
using System.Resources;
using System.Xaml;
using System.Xaml.Permissions;
using System.Windows.Baml2006;

class OriginalPair
{
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string name,IntPtr value);
    static void Check(bool ok,string name) {
        if (!ok) throw new InvalidOperationException(name);
        Console.WriteLine("PASS "+name);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle,new Action(()=>{})); }
    static void Invoke(Button button) {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static Border Strip(Grid row) { return row.Children.OfType<Border>().SingleOrDefault(); }
    static Button Lamp(Grid row,int role) { return (Button)((StackPanel)Strip(row).Child).Children[role]; }
    static bool Ready(Window w, Grid row) {
        var strip=Strip(row);
        if(strip==null) return false;
        var box=strip.TransformToAncestor(w).TransformBounds(new Rect(strip.RenderSize));
        Console.WriteLine("strip="+box+" row="+row.ActualHeight);
        return Math.Abs(box.Left)<0.1 && box.Width>0 && Lamp(row,0).IsVisible &&
            Lamp(row,1).IsVisible && !Lamp(row,2).IsVisible &&
            row.Children.OfType<StackPanel>().Last().Children.OfType<Button>().All(
                b=>!b.IsEnabled && !b.IsHitTestVisible && b.Visibility==Visibility.Hidden);
    }
    static ResourceDictionary Resource(string path) {
        return (ResourceDictionary)Application.LoadComponent(
            new Uri("/StoreInstaller;component/Resources/"+path+".xaml",UriKind.Relative));
    }
    // Only materialize the title Grid. Do not connect the installer's code-behind.
    static Grid ReadTitle(Assembly component) {
        using(var resources=new ResourceReader(component.GetManifestResourceStream("StoreInstaller.g.resources"))) {
            var entries=resources.GetEnumerator();
            while(entries.MoveNext()) {
                if((string)entries.Key!="mainwindow.baml") continue;
                using(var input=new Baml2006Reader((System.IO.Stream)entries.Value,
                    new XamlReaderSettings {LocalAssembly=component})) {
                    int grids=0;
                    while(input.Read()) {
                        if(input.NodeType!=XamlNodeType.StartObject || input.Type.UnderlyingType!=typeof(Grid) || ++grids!=2) continue;
                        using(var title=input.ReadSubtree())
                        using(var output=new XamlObjectWriter(input.SchemaContext,new XamlObjectWriterSettings {
                            AccessLevel=XamlAccessLevel.AssemblyAccessTo(component)
                        })) {
                            title.Read();
                            while(!title.IsEof) {
                                if(title.NodeType==XamlNodeType.StartMember &&
                                   (title.Member==XamlLanguage.ConnectionId || title.Member.IsEvent)) {
                                    title.Skip();
                                    continue;
                                }
                                output.WriteNode(title);
                                title.Read();
                            }
                            return (Grid)output.Result;
                        }
                    }
                }
            }
        }
        throw new InvalidOperationException("Title grid missing");
    }
    [STAThread] static int Main(string[] args) {
        try {
            var component=Assembly.LoadFrom(args[1]);
            if(args[0]!="--first") Console.OutputEncoding=System.Text.Encoding.UTF8;
            var app=new Application();
            var themes=app.Resources.MergedDictionaries;
            foreach(string path in new[]{"Theme/Light","Variables","Fonts","Typography","StaticColors","Accent",
                "Palette","DefaultFocusVisualStyle","Controls/Button","Controls/CheckBox","Controls/ProgressBar",
                "Controls/TitleBar","Controls/Window"}) themes.Add(Resource(path));
            var window=new Window { Title="WindowChrome pair",SizeToContent=SizeToContent.Width,
                ResizeMode=ResizeMode.NoResize,Height=296,WindowStyle=WindowStyle.SingleBorderWindow };
            var page=new Grid();
            page.RowDefinitions.Add(new RowDefinition {Height=GridLength.Auto});
            page.RowDefinitions.Add(new RowDefinition());
            window.BeginInit();
            window.Style=(Style)app.FindResource("DefaultWindowStyle");
            var row=ReadTitle(component);
            var identity=(StackPanel)row.Children[0];
            var label=(TextBlock)identity.Children[1];
            var actions=(StackPanel)row.Children[1];
            var min=(Button)actions.Children[0];
            var close=(Button)actions.Children[1];
            var type=component.GetType("StoreInstaller.Controls.TitleBarButton",true);
            var role=System.ComponentModel.DependencyPropertyDescriptor.FromName("ButtonType",type,type).DependencyProperty;
            Check(row.Name=="Titlebar" && min.GetType()==type && close.GetType()==type &&
                min.GetValue(role).ToString()=="Minimize" && close.GetValue(role).ToString()=="Close" &&
                min.Command==null && close.Command==null,"original title subtree and typed controls");
            int red=0,yellow=0,body=0;
            close.Click+=(s,e)=>{if(s==close) red++;};
            min.Click+=(s,e)=>{if(s==min) yellow++;};
            page.Children.Add(row);
            var next=new Button {Content="Continue",Width=440,IsDefault=true};
            next.Click+=(s,e)=>body++;
            Grid.SetRow(next,1); page.Children.Add(next);
            window.Content=page;
            WindowChrome.SetWindowChrome(window,new WindowChrome {CaptionHeight=43});
            window.EndInit();
            if(args.Length>0 && args[0]=="--first") {
                EventHandler first=null;
                first=(s,e)=>{
                    if(!window.IsVisible) return;
                    CompositionTarget.Rendering-=first;
                    SetProp(new WindowInteropHelper(window).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                        new IntPtr(Ready(window,row)?2:3));
                };
                CompositionTarget.Rendering+=first;
                return app.Run(window);
            }
            var owner=new Window {Title="Owner",Style=null};
            owner.Show(); window.Owner=owner; window.Show(); Pump();
            var handle=new WindowInteropHelper(window).Handle;
            var controller=new WindowInteropHelper(owner).Handle;
            string request=handle.ToInt64()+"|"+controller.ToInt64()+"|258";
            Check(min.Style!=null && close.Style!=null && window.Style!=null &&
                min.Template!=null && close.Template!=null && WindowChrome.GetIsHitTestVisibleInChrome(min) &&
                WindowChrome.GetIsHitTestVisibleInChrome(close),"original chrome and button templates applied");
            Console.WriteLine("parameters="+min.CommandParameter+"/"+close.CommandParameter);
            double height=row.ActualHeight;
            int probe=Entry.Probe(request);
            int attach=Entry.Attach(request);
            Console.WriteLine("probe="+probe+" attach="+attach);
            Check(probe==0 && attach==0,"owned pair attached");
            Pump();
            Check(Ready(window,row) && row.ActualHeight==height,"physical left, original height and suppression");
            Invoke(Lamp(row,0)); Invoke(Lamp(row,1)); Invoke(next);
            Check(red==1 && yellow==1 && body==1 && next.IsDefault,"original click handlers and default action");
            var strip=Strip(row);
            window.Title="Renamed";
            themes[0]=Resource("Theme/Dark"); Pump();
            Check(Ready(window,row) && strip==Strip(row) && label.Text==window.Title,"dark theme and live title");
            Invoke(Lamp(row,1)); Invoke(next);
            Check(red==1 && yellow==2 && body==2,"commands after theme change");
            themes[0]=Resource("Theme/Light"); Pump();
            Check(Ready(window,row) && strip==Strip(row),"light theme without remount");
            var lamps=(StackPanel)strip.Child;
            var originalRed=Lamp(row,0);
            var originalYellow=Lamp(row,1);
            lamps.Children.Clear();
            window.FlowDirection=FlowDirection.RightToLeft;
            Pump();
            Check(lamps.Children.Count==3 && Ready(window,row) && Lamp(row,0)==originalRed &&
                Lamp(row,1)==originalYellow,"recover cleared lights in mirrored title");
            lamps.Children.Remove(originalYellow);
            Pump();
            Check(lamps.Children.Count==3 && Lamp(row,1)==originalYellow && Ready(window,row),"recover single light");
            Invoke(originalYellow);
            Check(yellow==3 && red==1,"recovered command runs once");
            var rebuilt=ReadTitle(component);
            var newActions=(StackPanel)rebuilt.Children[1];
            var newClose=(Button)newActions.Children[1];
            int rebuiltClicks=0;
            newClose.Click+=(s,e)=>rebuiltClicks++;
            page.Children.Remove(row);
            page.Children.Insert(0,rebuilt);
            Pump();
            Check(Ready(window,rebuilt) && Strip(row)==null && close.IsEnabled &&
                min.Visibility==Visibility.Visible,"rebuild releases original buttons");
            Invoke(Lamp(rebuilt,0));
            Check(rebuiltClicks==1 && red==1,"only rebuilt handler receives click");
            page.Children.Remove(rebuilt);
            page.Children.Insert(0,row);
            window.FlowDirection=FlowDirection.LeftToRight;
            Pump();
            Check(Ready(window,row) && newClose.IsEnabled && Strip(rebuilt)==null,"original title reconnected");
            lamps.Children.Clear();
            Check(SendMessage(handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),controller,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
            Pump();
            Check(lamps.Children.Count==0 && Strip(row)==null && close.IsEnabled && close.IsVisible && min.IsHitTestVisible &&
                row.ColumnDefinitions.Count==2 && Grid.GetColumn(identity)==0 && Grid.GetColumn(actions)==1,"original layout restored");
            Invoke(close); Invoke(min);
            Check(red==2 && yellow==4,"original typed buttons restored");
            window.Close(); owner.Close();
            return 0;
        } catch(Exception ex) {Console.Error.WriteLine(ex);return 1;}
    }
}
