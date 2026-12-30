using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Shell;
using System.Windows.Threading;
using Macdows.WpfInline;

class DialogHost
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    static Type type;
    static void Check(bool ok, string what)
    {
        if (!ok) throw new InvalidOperationException(what);
        Console.WriteLine("PASS " + what);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(()=>{})); }
    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static void Space(Button button, RoutedEvent kind)
    {
        button.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(button),
            Environment.TickCount, Key.Space) { RoutedEvent=kind });
    }
    static Grid Header(Window window)
    {
        var grid=(Grid)Activator.CreateInstance(type,true);
        DockPanel.SetDock(grid,Dock.Top);
        grid.SetBinding(FrameworkElement.DataContextProperty,new Binding { Source=window });
        return grid;
    }
    static Border Strip(Panel row) { return row.Children.OfType<Border>().SingleOrDefault(); }
    static Button Red(Panel row) { return (Button)((StackPanel)Strip(row).Child).Children[0]; }
    static bool Ready(Window window, Panel row)
    {
        var strip=Strip(row);
        var original=row.Children.OfType<Button>().Single();
        if (strip==null) return false;
        var rect=strip.TransformToAncestor(window).TransformBounds(new Rect(strip.RenderSize));
        Console.WriteLine("left="+rect.Left+" h="+rect.Height+" visible="+original.IsVisible+" hit="+original.IsHitTestVisible);
        return Math.Abs(rect.Left)<0.1 && rect.Width>0 && rect.Height>0 &&
            ((StackPanel)strip.Child).Children.Cast<Button>().Count(b=>b.IsVisible)==1 &&
            Red(row).IsEnabled && original.Visibility==Visibility.Hidden && !original.IsEnabled && !original.IsHitTestVisible;
    }

    static void Modal(Window owner, bool vertical)
    {
        var w=new Window { Owner=owner, Width=510, Height=290, Title="Review", ResizeMode=ResizeMode.NoResize,
            WindowStyle=vertical?WindowStyle.None:WindowStyle.SingleBorderWindow };
        var chrome=new WindowChrome { CaptionHeight=0 };
        WindowChrome.SetWindowChrome(w,chrome);
        Panel panel=vertical?(Panel)new StackPanel():new DockPanel();
        var row=Header(w);
        panel.Children.Add(row);
        var actions=new WrapPanel();
        var ok=new Button { Content="Confirm",IsDefault=true };
        var cancel=new Button { Content="Cancel",IsCancel=true };
        actions.Children.Add(ok);
        actions.Children.Add(cancel);
        DockPanel.SetDock(actions,Dock.Bottom);
        panel.Children.Add(actions);
        panel.Children.Add(new TextBox { Text="Keep" });
        w.Content=panel;
        int confirms=0, closes=0;
        ok.Click+=(s,e)=>confirms++;
        w.Closing+=(s,e)=>closes++;
        var controller=new WindowInteropHelper(owner).Handle;
        Exception error=null;
        w.ContentRendered+=delegate {
            if(Strip(row)!=null || !w.IsVisible) return;
            try {
                var hwnd=new WindowInteropHelper(w).Handle;
                string request=hwnd.ToInt64()+"|"+controller.ToInt64()+"|258";
                double height=row.ActualHeight;
                var original=(Button)row.Children[1];
                Console.WriteLine("host="+panel.GetType()+" style="+w.WindowStyle+" role="+original.Name+" title="+((TextBlock)row.Children[0]).Text);
                Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"probe and attach real control");
                Pump();
                Check(Ready(w,row) && height==row.ActualHeight,"left edge, original height and suppressed close");
                var strip=Strip(row);
                int exposed=0;
                original.IsEnabledChanged+=(s,e)=>{if((bool)e.NewValue) exposed++;};
                w.Title="Review changes";
                row.FlowDirection=FlowDirection.RightToLeft;
                Pump();
                Check(Ready(w,row) && Strip(row)==strip && exposed==0 && row.Children.OfType<TextBlock>().Single().Text==w.Title,
                    "title binding and mirror without reopening");
                Invoke(ok);
                Check(confirms==1 && cancel.IsEnabled && cancel.IsCancel && w.IsVisible,"body actions");
                var red=Red(row);
                Space(red,Keyboard.KeyDownEvent);
                Check(red.IsPressed,"held before owner swap");
                row.DataContext=owner;
                row.DataContext=w;
                Space(red,Keyboard.KeyUpEvent);
                Pump();
                Check(closes==0 && Ready(w,row),"owner round trip invalidates press");
                row.DataContext=owner;
                Pump();
                Check(Strip(row)==null && original.IsVisible && original.IsEnabled,"release foreign owner");
                row.DataContext=w;
                Pump();
                Check(Ready(w,row),"recover original owner");
                var old=row;
                panel.Children.Remove(old);
                row=Header(w);
                panel.Children.Insert(0,row);
                Pump();
                Check(Ready(w,row) && Strip(old)==null && original.IsHitTestVisible && original.Visibility==Visibility.Visible,
                    "rebuild and return previous glyph");
                uint detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
                Check(SendMessage(hwnd,detach,controller,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
                Pump();
                Check(Strip(row)==null && row.ColumnDefinitions.Count==2 && ((Button)row.Children[1]).IsVisible,
                    "restore original row");
                Check(Entry.Attach(request)==0,"reattach");
                Pump();
                Invoke(Red(row));
                Check(!w.IsVisible && closes==1 && owner.IsVisible,"original modal close and owner isolation");
            }
            catch(Exception ex) {error=ex;if(w.IsVisible)w.Close();}
        };
        var result=w.ShowDialog();
        if(error!=null) throw error;
        Check(result==false && closes==1 && confirms==1,"original dialog result");
    }
    static void BorderHeader(Window owner, string ide)
    {
        var view=Assembly.LoadFrom(Path.Combine(ide,"Microsoft.VisualStudio.Shell.ViewManager.dll"));
        var glyph=view.GetType("Microsoft.VisualStudio.PlatformUI.Shell.Controls.GlyphButton",true);
        var w=new Window { Owner=owner, Width=480, Height=310, WindowStyle=WindowStyle.SingleBorderWindow,
            DataContext=new { Title="Review" }, ResizeMode=ResizeMode.NoResize };
        w.SetBinding(AutomationProperties.NameProperty,new Binding("Title"));
        WindowChrome.SetWindowChrome(w,new WindowChrome { CaptionHeight=0 });
        var page=new Grid();
        w.Content=new Border { Child=page };
        page.RowDefinitions.Add(new RowDefinition{Height=GridLength.Auto});
        page.RowDefinitions.Add(new RowDefinition{Height=GridLength.Auto});
        page.RowDefinitions.Add(new RowDefinition());
        var row=new DockPanel();
        var label=new Label { Margin=new Thickness(9,5,0,0) };
        label.SetBinding(ContentControl.ContentProperty,new Binding("Title"));
        var close=(Button)Activator.CreateInstance(glyph,true);
        close.Name="CloseButton";
        close.HorizontalAlignment=HorizontalAlignment.Right;
        close.Width=46;
        close.Height=33;
        close.Content=new System.Windows.Shapes.Path();
        int fired=0, business=0;
        close.Click+=(s,e)=>{if(e.OriginalSource==close) ++fired;};
        DockPanel.SetDock(label,Dock.Left);
        DockPanel.SetDock(close,Dock.Right);
        row.Children.Add(label);
        row.Children.Add(close);
        page.Children.Add(row);
        var info=new ContentControl { Content="Info" };
        var action=new Button { Content="Continue" };
        action.Click+=(s,e)=>business++;
        var body=new ContentControl { Content=action };
        Grid.SetRow(info,1);
        Grid.SetRow(body,2);
        page.Children.Add(info);
        page.Children.Add(body);
        w.Show();
        Pump();
        var hwnd=new WindowInteropHelper(w).Handle;
        var handle=new WindowInteropHelper(owner).Handle;
        string request=hwnd.ToInt64()+"|"+handle.ToInt64()+"|258";
        Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"zero caption DockPanel and real glyph");
        Pump();
        var strip=Strip(row);
        Check(Ready(w,row) && row.ActualHeight==33,"dock before label");
        int exposed=0;
        close.IsEnabledChanged+=(s,e)=>{if ((bool)e.NewValue) ++exposed;};
        row.FlowDirection=FlowDirection.RightToLeft;
        Pump();
        Check(Ready(w,row) && Strip(row)==strip && exposed==0,"mirror dock without reopening");
        Invoke(Red(row));
        Invoke(action);
        Check(fired==1 && business==1 && info.IsVisible && Grid.GetRow(body)==2,"original Click, info and content");
        label.DataContext=new { Title="Different" };
        Pump();
        Check(Strip(row)==null && close.IsVisible && close.IsEnabled,"release unrelated label");
        label.ClearValue(FrameworkElement.DataContextProperty);
        Pump();
        Check(Ready(w,row),"recover shared title");
        close.Command=ApplicationCommands.Save;
        Pump();
        Check(Strip(row)==null && close.IsHitTestVisible,"return repurposed glyph");
        close.Command=null;
        Pump();
        Check(Ready(w,row),"recover close role");
        Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),handle,IntPtr.Zero).ToInt32()==0x4D414357,
            "detach dock");
        Pump();
        Check(row.Children.Count==2 && row.Children[0]==label && row.Children[1]==close &&
            close.IsVisible && close.IsEnabled && close.IsHitTestVisible,"restore caption and content");
        w.Close();
    }

    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h, string key, IntPtr value);
    static int First(Application app)
    {
        var w=new Window { Name="thisDialogWindow", Title="Review", Width=440, Height=290,
            ResizeMode=ResizeMode.NoResize, WindowStyle=WindowStyle.SingleBorderWindow };
        var panel=new DockPanel();
        var row=Header(w);
        NameScope.SetNameScope(w,new NameScope());
        w.RegisterName(w.Name,w);
        row.SetBinding(FrameworkElement.DataContextProperty,new Binding { ElementName=w.Name });
        panel.Children.Add(row);
        panel.Children.Add(new Button { Content="Confirm", IsDefault=true });
        w.Content=panel;
        WindowChrome.SetWindowChrome(w,new WindowChrome { CaptionHeight=0 });
        EventHandler first=null;
        first=(s,e)=>{
            if (!w.IsVisible) return;
            System.Windows.Media.CompositionTarget.Rendering-=first;
            SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",
                new IntPtr(Ready(w,row) ? 2 : 3));
        };
        System.Windows.Media.CompositionTarget.Rendering+=first;
        return app.Run(w);
    }

    [STAThread] static int Main(string[] args)
    {
        if (args.Length!=2) return 2;
        bool first=args[0]=="--first";
        if (first) args[0]=Path.GetFullPath(Path.Combine(Path.GetDirectoryName(args[1]),@"..\..\..\.."));
        AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{
            var name=new AssemblyName(e.Name).Name+".dll";
            foreach(var dir in new[]{args[0],Path.Combine(args[0],"PublicAssemblies"),Path.Combine(args[0],"PrivateAssemblies"),Path.GetDirectoryName(args[1])}){
                var path=Path.Combine(dir,name);
                if(File.Exists(path)) return Assembly.LoadFrom(path);
            }
            return null;
        };
        try {
            var app=new Application();
            type=Assembly.LoadFrom(args[1]).GetType("Microsoft.TeamFoundation.Git.Provider.Dialog.DialogTitleBar",true);
            if (first) return First(app);
            var owner=new Window { Title="Owner" };
            owner.Show();
            BorderHeader(owner,args[0]);
            Modal(owner,true);
            Modal(owner,false);
            owner.Close();
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
    }
}
