using System;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;
#if !NET6_0_OR_GREATER
using Macdows.WpfInline;
#endif

static class GroupTitleTests
{
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd, uint id, IntPtr w, IntPtr l);
    static void Check(bool ok, string what)
    {
        if (!ok) throw new InvalidOperationException(what);
        Console.WriteLine("PASS " + what);
    }
    static void Pump() { Dispatcher.CurrentDispatcher.Invoke(DispatcherPriority.ApplicationIdle, new Action(() => {})); }
    static void Invoke(Button button)
    {
        ((IInvokeProvider)new ButtonAutomationPeer(button).GetPattern(PatternInterface.Invoke)).Invoke();
        Pump();
    }
    static void KeyEvent(Button button, RoutedEvent kind)
    {
        button.RaiseEvent(new KeyEventArgs(Keyboard.PrimaryDevice, PresentationSource.FromVisual(button),
            Environment.TickCount, Key.Space) { RoutedEvent = kind });
    }

    static Type component = null;
    sealed class GlyphButton : Button { }
    sealed class Sample : Window
    {
        public readonly Grid Root = new Grid();
        public readonly Grid Row;
        public readonly Button ActionButton = new Button { Content = "Settings" };
        public readonly Button Menu;
        public UserControl Host;
        public Button[] Keys;
        public readonly TextBlock Status = new TextBlock { HorizontalAlignment=HorizontalAlignment.Right,
            Visibility=Visibility.Collapsed, Text="Status" };
        public readonly ItemsControl Notices = new ItemsControl { HorizontalAlignment=HorizontalAlignment.Right,
            VerticalAlignment=VerticalAlignment.Bottom };
        public int CloseCount, MinCount, MaxCount, RestoreCount, MenuCount, ActionCount;
        public Border Strip { get { return Row.Children.OfType<Border>().SingleOrDefault(b => b.Name=="MacdowsTitleLights"); } }
        public Button Light(int i) { return (Button)((StackPanel)Strip.Child).Children[i]; }
        public IntPtr Handle { get { return new WindowInteropHelper(this).Handle; } }

        void Bind(RoutedCommand command, Action run)
        {
            CommandBindings.Add(new CommandBinding(command, (s,e) => { run(); e.Handled=true; },
                (s,e) => { e.CanExecute=true; e.Handled=true; }));
        }
        void State()
        {
            if (component!=null) return;
            bool max = WindowState == WindowState.Maximized;
            ((Border)Keys[2].Parent).Visibility = max ? Visibility.Collapsed : Visibility.Visible;
            ((Border)Keys[3].Parent).Visibility = max ? Visibility.Visible : Visibility.Collapsed;
        }
        public void Replace()
        {
            if (component!=null)
            {
                int column=Grid.GetColumn(Host);
                int index=Row.Children.IndexOf(Host);
                Row.Children.Remove(Host);
                Host=(UserControl)Activator.CreateInstance(component);
                Host.HorizontalAlignment=HorizontalAlignment.Right;
                Grid.SetColumn(Host,column);
                Row.Children.Insert(index,Host);
                var items=((StackPanel)Host.Content).Children;
                Keys=new[] { (Button)items[3], (Button)items[0], (Button)((Border)items[1]).Child,
                    (Button)((Border)items[2]).Child };
                Console.WriteLine("component="+Host.GetType()+" key="+Keys[0].GetType());
                return;
            }
            var panel = new StackPanel { Orientation=Orientation.Horizontal };
            Keys = new[] { SystemCommands.CloseWindowCommand, SystemCommands.MinimizeWindowCommand,
                SystemCommands.MaximizeWindowCommand, SystemCommands.RestoreWindowCommand }.Select(c => {
                    var b = new GlyphButton { Width=46, Height=32, Command=c };
                    WindowChrome.SetIsHitTestVisibleInChrome(b,true);
                    return (Button)b;
                }).ToArray();
            panel.Children.Add(Keys[1]);
            panel.Children.Add(new Border { Child=Keys[2] });
            panel.Children.Add(new Border { Child=Keys[3] });
            panel.Children.Add(Keys[0]);
            Host.Content=panel;
            State();
        }
        public Sample(bool solo)
        {
            Width=570; Height=300;
            WindowChrome.SetWindowChrome(this,new WindowChrome { UseAeroCaptionButtons=false, CaptionHeight=32 });
            Root.RowDefinitions.Add(new RowDefinition { Height=GridLength.Auto });
            Root.RowDefinitions.Add(new RowDefinition());
            Host=new UserControl { HorizontalAlignment=HorizontalAlignment.Right };
            Row=solo ? Root : new Grid();
            if (!solo)
            {
                var wrapper = new Grid();
                wrapper.Children.Add(Row);
                Root.Children.Add(wrapper);
                Row.ColumnDefinitions.Add(new ColumnDefinition { Width=GridLength.Auto });
                Row.ColumnDefinitions.Add(new ColumnDefinition());
                Row.ColumnDefinitions.Add(new ColumnDefinition { Width=GridLength.Auto });
                Menu=new Button { Command=SystemCommands.ShowSystemMenuCommand, Width=16, Height=16 };
                WindowChrome.SetIsHitTestVisibleInChrome(Menu,true);
                Row.Children.Add(Menu);
                var title=new TextBlock { Text="Document" };
                Grid.SetColumn(title,1);
                Row.Children.Add(title);
                Grid.SetColumn(Host,2);
                Root.Children.Add(Status);
                System.Windows.Data.BindingOperations.SetBinding(Notices, Grid.RowSpanProperty,
                    new System.Windows.Data.Binding("RowDefinitions.Count") { Source=Root });
                Root.Children.Add(Notices);
            }
            Row.Children.Add(Host);
            Grid.SetRow(ActionButton,1);
            Root.Children.Add(ActionButton);
            ActionButton.Click+=(s,e)=>ActionCount++;
            Content=new Border { Child=solo ? (UIElement)Root : new ContentControl { Content=Root } };
            Bind(SystemCommands.ShowSystemMenuCommand,()=>MenuCount++);
            Bind(SystemCommands.CloseWindowCommand,()=>CloseCount++);
            Bind(SystemCommands.MinimizeWindowCommand,()=>MinCount++);
            Bind(SystemCommands.MaximizeWindowCommand,()=> { MaxCount++; WindowState=WindowState.Maximized; });
            Bind(SystemCommands.RestoreWindowCommand,()=> { RestoreCount++; WindowState=WindowState.Normal; });
            Replace();
            StateChanged+=(s,e)=>State();
        }
        public bool Ready()
        {
            if (Strip==null) return false;
            var bounds=Strip.TransformToAncestor(this).TransformBounds(new Rect(Strip.RenderSize));
            Console.WriteLine("solo="+(Menu==null)+" left="+bounds.Left+" rowHeight="+Root.RowDefinitions[0].ActualHeight);
            return Math.Abs(bounds.Left)<0.1 && bounds.Width>0 && Root.RowDefinitions[0].ActualHeight==32 &&
                Root.ColumnDefinitions.Count==0 && Grid.GetRow(ActionButton)==1 && Light(0).IsVisible &&
                Keys.All(k=>k.Visibility==Visibility.Collapsed && !k.IsEnabled && !k.IsHitTestVisible);
        }
        public bool Restored()
        {
            return Strip==null && Row.ColumnDefinitions.Count==(Menu==null ? 0 : 3) &&
                Keys.All(k=>k.Visibility==Visibility.Visible && k.IsEnabled && k.IsHitTestVisible);
        }
    }
#if NET6_0_OR_GREATER
    [StructLayout(LayoutKind.Sequential)]
    struct Context { public uint Size, Abi; public IntPtr Window, Owner, Id; }
    delegate uint EntryPoint(ref Context context);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern bool SetProp(IntPtr hwnd,string key,IntPtr value);
    static int FirstPaint()
    {
        var app=new Application();
        var sample=new Sample(true);
        EventHandler first=null;
        first=(s,e)=>{
            if (!sample.IsVisible) return;
            CompositionTarget.Rendering-=first;
            SetProp(sample.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(sample.Ready()?2:3));
        };
        CompositionTarget.Rendering+=first;
        return app.Run(sample);
    }
    static IntPtr bridge;
    static bool Attach(IntPtr window, IntPtr owner)
    {
        var c = new Context { Size=(uint)Marshal.SizeOf<Context>(), Abi=0x10000, Window=window, Owner=owner, Id=new IntPtr(258) };
        foreach (string name in new[] { "MacdowsTitleLayoutProbeV1", "MacdowsTitleLayoutAttachV1" })
        {
            uint result=Marshal.GetDelegateForFunctionPointer<EntryPoint>(NativeLibrary.GetExport(bridge,name))(ref c);
            Console.WriteLine(name+"="+result);
            if (result!=0) return false;
        }
        return true;
    }
    [STAThread]
    public static int Main(string[] args)
    {
        Console.WriteLine("CLR "+Environment.Version+" bridge="+args[0]);
        if (args.Length==2) component=Type.GetType(args[1],true);
        if (args[0]=="--first") return FirstPaint();
        bridge=NativeLibrary.Load(args[0]);
        return Run();
    }
#endif

    sealed class DialogRoute : ICommand
    {
        public ICommand CloseDialogCommand { get { return this; } }
        public int Close, Footer;
        public bool CanExecute(object p) { return true; }
        public void Execute(object p) { if (Equals(p,"title")) Close++; else Footer++; }
        public event EventHandler CanExecuteChanged { add {} remove {} }
    }

    [DllImport("user32.dll")] static extern IntPtr GetActiveWindow();
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    static void PrintFlags(IntPtr hwnd, bool mounted)
    {
        var source=HwndSource.FromHwnd(hwnd);
        var dc=CreateCompatibleDC(IntPtr.Zero);
        if (dc==IntPtr.Zero) throw new InvalidOperationException("test DC");
        int seen=-1, repaints=0;
        bool simulate=false;
        HwndSourceHook observe=delegate(IntPtr target,int message,IntPtr w,IntPtr l,ref bool handled) {
            if (simulate && message==0x000f)
            {
                SendMessage(hwnd,0x85,new IntPtr(1),IntPtr.Zero);
                handled=true;
            }
            if (simulate && message==0x85) { ++repaints; handled=true; }
            if (message==0x317 && w==dc) { seen=l.ToInt32(); handled=true; }
            return IntPtr.Zero;
        };
        source.AddHook(observe);
        try
        {
            simulate=true;
            SendMessage(hwnd,0x000f,IntPtr.Zero,IntPtr.Zero);
            Check(repaints==(mounted ? 0 : 1),"nested full frame mounted="+mounted);
            SendMessage(hwnd,0x85,new IntPtr(1),IntPtr.Zero);
            Check(repaints==(mounted ? 1 : 2),"ordinary border repaint mounted="+mounted);
            simulate=false;
            foreach (int flags in new[] { 0x3f, 0x1c, 2 })
            {
                seen=-1;
                SendMessage(hwnd,0x317,dc,new IntPtr(flags));
                Check(seen==(mounted ? flags & ~2 : flags),"print flags "+flags+" mounted="+mounted);
            }
        }
        finally { source.RemoveHook(observe); DeleteDC(dc); }
    }

    static int CloseHeight(IntPtr hwnd)
    {
        // TITLEBARINFOEX contains six RECTs after cbSize, rcTitleBar and six states.
        var buffer=Marshal.AllocHGlobal(140);
        try
        {
            for (int i=0;i<140;i+=4) Marshal.WriteInt32(buffer,i,0);
            Marshal.WriteInt32(buffer,140);
            SendMessage(hwnd,0x033F,IntPtr.Zero,buffer);
            return Marshal.ReadInt32(buffer,136)-Marshal.ReadInt32(buffer,128);
        }
        finally { Marshal.FreeHGlobal(buffer); }
    }

    static void FixedDialog(Window parent, IntPtr controller)
    {
        var route=new DialogRoute();
        var w=new Window { Width=540, Height=300, ResizeMode=ResizeMode.NoResize, Owner=parent };
        var root=new Grid();
        root.RowDefinitions.Add(new RowDefinition { Height=new GridLength(40) });
        root.RowDefinitions.Add(new RowDefinition());
        var row=new Grid();
        row.ColumnDefinitions.Add(new ColumnDefinition { Width=GridLength.Auto });
        row.ColumnDefinitions.Add(new ColumnDefinition());
        row.ColumnDefinitions.Add(new ColumnDefinition { Width=GridLength.Auto });
        var close=new Button { Width=42, HorizontalAlignment=HorizontalAlignment.Right, CommandParameter="title" };
        close.SetBinding(Button.CommandProperty,new System.Windows.Data.Binding("CloseDialogCommand") { Source=route });
        WindowChrome.SetIsHitTestVisibleInChrome(close,true);
        var back=new Button { Width=32, Content="Back" };
        var label=new TextBlock { Text="Dialog title" };
        Grid.SetColumn(label,1);
        Grid.SetColumn(close,2);
        row.Children.Add(new Border());
        row.Children.Add(back);
        row.Children.Add(label);
        row.Children.Add(close);
        var footer=new Button { Command=route, CommandParameter="footer", Content="Cancel" };
        Grid.SetRow(footer,1);
        root.Children.Add(row);
        root.Children.Add(footer);
        w.Content=new UserControl { Content=root };
        WindowChrome.SetWindowChrome(w,new WindowChrome { CaptionHeight=40, UseAeroCaptionButtons=false });
        w.Show();
        Pump();
        var rect=footer.PointToScreen(new Point());
        var size=footer.RenderSize;
        var hwnd=new WindowInteropHelper(w).Handle;
        var originalHeight=CloseHeight(hwnd);
        var active=GetActiveWindow();
        try
        {
#if NET6_0_OR_GREATER
            Check(Attach(hwnd,controller),"dialog attach");
#else
            var request=hwnd.ToInt64()+"|"+controller.ToInt64()+"|258";
            Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"dialog attach");
#endif
            Pump();
            Check(originalHeight>0 && CloseHeight(hwnd)==0,"native close retired");
            var frame=row.Children.OfType<Border>().Single(b=>b.Name=="MacdowsTitleLights");
            var lamps=((StackPanel)frame.Child).Children.OfType<Button>().ToArray();
            Check(lamps.Length==3 && lamps[0].IsEnabled && lamps.Skip(1).All(b=>b.IsVisible &&
                !b.IsEnabled && b.Command==null && b.CommandTarget==null) &&
                lamps.Select((b,i)=>Math.Abs(b.TranslatePoint(new Point(10,0),root).X-(18+i*20))<1).All(v=>v)
                && back.TranslatePoint(new Point(),root).X>=68,"dialog lights before back, inert gray pair");
            Check(footer.PointToScreen(new Point())==rect && footer.RenderSize==size &&
                !close.IsVisible && !close.IsHitTestVisible && !close.IsEnabled,"same body and suppressed original");
            Invoke(lamps[0]);
            Invoke(footer);
            Check(route.Close==1 && route.Footer==1,"shared command retains each original parameter");
            w.Width=121; Pump();
            Check(lamps[0].IsVisible && lamps.Skip(1).All(b=>!b.IsVisible && !b.IsEnabled),"compact dialog");
            w.Width=540; Pump();
            row.FlowDirection=FlowDirection.RightToLeft;
            Pump();
            Check(lamps.All(b=>b.IsVisible) && lamps.Skip(1).All(b=>!b.IsEnabled) &&
                Math.Abs(lamps[0].TranslatePoint(new Point(10,0),root).X-18)<1 &&
                footer.PointToScreen(new Point())==rect && footer.RenderSize==size,"wide mirrored dialog, stable body");
            Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),controller,IntPtr.Zero).ToInt32()==0x4D414357,
                "dialog detach");
            Pump();
            var restoredHeight=CloseHeight(hwnd);
            Console.WriteLine("Close bounds {0} -> {1}, active={2}",originalHeight,restoredHeight,active==hwnd);
            Check(active==GetActiveWindow() && restoredHeight>0 && (active!=hwnd || originalHeight==restoredHeight),
                "dialog activation and native close bounds");
            Check(row.ColumnDefinitions.Count==3 && row.Children.Count==4 && close.IsVisible &&
                close.IsEnabled && close.IsHitTestVisible && Grid.GetColumn(close)==2 &&
                close.Command==route && footer.RenderSize==size,"dialog restored");
        }
        finally { w.Close(); }
    }

    public static int Run()
    {
        var app=new Application();
        var controller=new Window();
        var handle=new WindowInteropHelper(controller).EnsureHandle();
        var main=new Sample(false);
        var child=new Sample(true);
        try
        {
            foreach (var w in new[] { main, child })
            {
                if (w==child) child.Owner=main;
                w.Show();
                Pump();
#if NET6_0_OR_GREATER
                Check(Attach(w.Handle,handle),"bridge probe and attach");
#else
                string request=w.Handle.ToInt64()+"|"+handle.ToInt64()+"|258";
                Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"probe and attach");
#endif
                Pump();
                Check(w.Ready(),"original first row and suppressed window keys");
                var strip=w.Strip;
                int exposed=0;
                foreach (var k in w.Keys) k.IsEnabledChanged+=(s,e)=> { if ((bool)e.NewValue) exposed++; };
                w.Row.FlowDirection=FlowDirection.RightToLeft;
                Pump();
                Check(w.Ready() && strip==w.Strip && exposed==0,"physical left in mirror, no original key enabled");
                w.Row.FlowDirection=FlowDirection.LeftToRight;
                Pump();
                Invoke(w.ActionButton);
                Check(w.ActionCount==1,"body command");
            }
            PrintFlags(main.Handle,true);
            FixedDialog(main,handle);
            var notice = new Button { Content="Dismiss" };
            int dismissals=0;
            notice.Click+=(s,e)=>dismissals++;
            var originalStrip=main.Strip;
            main.Status.Visibility=Visibility.Visible;
            main.Notices.Items.Add(notice);
            Pump();
            Invoke(notice);
            Check(main.Ready() && main.Strip==originalStrip && dismissals==1 &&
                main.Status.Parent==main.Root && main.Notices.Parent==main.Root &&
                Grid.GetRowSpan(main.Notices)==main.Root.RowDefinitions.Count,"notification layers and command retained");
            main.Notices.Items.Clear();
            main.Status.Visibility=Visibility.Collapsed;
            var extra=new Button { HorizontalAlignment=HorizontalAlignment.Right };
            main.Root.Children.Add(extra);
            Pump();
            Check(main.Restored() && extra.IsEnabled && child.Ready(),"another title action releases only its window");
            main.Root.Children.Remove(extra);
            Pump();
            Check(main.Ready(),"recover after competing title action leaves");
            Invoke(main.Menu);
            Invoke(child.Light(1));
            Invoke(child.Light(0));
            Invoke(main.Light(2));
            Check(main.MaxCount==1 && main.Ready(),"maximize");
            Invoke(main.Light(2));
            Check(main.RestoreCount==1 && main.MenuCount==1 && main.CloseCount==0 && child.CloseCount==1 &&
                child.MinCount==1,"restore, system menu and owner isolation");
            var old=child.Keys;
            var red=child.Light(0);
            KeyEvent(red,Keyboard.KeyDownEvent);
            Check(red.IsPressed,"armed");
            child.Replace();
            KeyEvent(red,Keyboard.KeyUpEvent);
            Pump();
            Check(child.CloseCount==1 && child.Ready() && old.All(k=>k.IsHitTestVisible && k.Visibility==Visibility.Visible),
                "replace group during press");
            child.Host.IsEnabled=false;
            Pump();
            Check(!child.Light(2).IsEnabled && !child.Light(0).IsEnabled,"group disabled");
            child.Host.IsEnabled=true;
            child.Keys[0].Command=ApplicationCommands.Save;
            Pump();
            Check(child.Strip==null && child.Keys[0].IsHitTestVisible && main.Ready(),"release changed business command");
            child.Keys[0].Command=SystemCommands.CloseWindowCommand;
            Pump();
            Check(child.Ready() && child.Light(2).IsEnabled,"reattach after command returns");
            main.Menu.CommandTarget=child;
            Pump();
            Check(main.Restored() && child.Ready(),"release foreign menu target");
            main.Menu.CommandTarget=null;
            Pump();
            Check(main.Ready(),"recover local menu target");
            var chrome=WindowChrome.GetWindowChrome(child);
            chrome.UseAeroCaptionButtons=true;
            Pump();
            Check(child.Restored(),"release to native caption");
            PrintFlags(child.Handle,false);
            chrome.UseAeroCaptionButtons=false;
            Pump();
            Check(child.Ready(),"recover custom chrome");
            PrintFlags(child.Handle,true);
            var detach=RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
            foreach (var w in new[] { child, main })
            {
                Check(SendMessage(w.Handle,detach,handle,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
                Pump();
                Check(w.Restored(),"original layout and commands restored");
                if (w==main) PrintFlags(w.Handle,false);
            }
            return 0;
        }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        finally { child.Close(); main.Close(); controller.Close(); }
    }
}
