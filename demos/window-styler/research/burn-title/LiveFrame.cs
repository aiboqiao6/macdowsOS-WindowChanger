using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;

// Start a scoped test controller only after the target is on screen.
// Only the test computes screen points, from USER32's published layout.
class LiveFrame
{
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu, int position);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern int GetSystemMetricsForDpi(int metric,uint dpi);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr h,IntPtr menu,int i,out Bounds rect);
    [DllImport("user32.dll")] static extern IntPtr FindWindowExW(IntPtr parent,IntPtr after,
        [MarshalAs(UnmanagedType.LPWStr)] string cls,IntPtr name);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h,out Bounds rect);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h,ref PointPx pt);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr h, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible title);
    [StructLayout(LayoutKind.Sequential)] struct Bounds { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct PointPx { public int X, Y; }
    static readonly IntPtr Zero = IntPtr.Zero;
    static int checks;
    static bool menuMode;
    [DllImport("user32.dll")] static extern IntPtr CreateMenu();
    [DllImport("user32.dll")] static extern IntPtr CreatePopupMenu();
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr menu,int index);
    [DllImport("user32.dll")] static extern bool SetMenu(IntPtr h,IntPtr menu);
    [DllImport("user32.dll")] static extern bool DestroyMenu(IntPtr menu);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool AppendMenu(IntPtr menu,uint flags,IntPtr id,string text);

    sealed class BusinessMenu
    {
        public IntPtr Source;
        IntPtr popup, initialized;
        int command, count, ordinal;
        public void Replace(IntPtr h)
        {
            var previous=Source;
            var oldPopup=popup;
            Source=CreateMenu();
            popup=CreatePopupMenu();
            command=previous==Zero ? 701 : 702;
            Check(AppendMenu(popup,0,new IntPtr(command),"Check") && AppendMenu(Source,16,popup,"&Inspect") &&
                SetMenu(h,Source),"application installs native menu");
            if(previous!=Zero)
                Check(GetSubMenu(previous,0)==oldPopup && DestroyMenu(previous),"old popup belongs to original menu");
        }
        public IntPtr Hook(IntPtr h,int msg,IntPtr w,IntPtr l,ref bool handled)
        {
            if(msg==0x116) initialized=w;
            if(msg==0x117 && w==popup) ordinal=(int)(l.ToInt64()&65535);
            if(msg==0x111 && w.ToInt64()==command && l==Zero) { ++count; handled=true; }
            return Zero;
        }
        public async Task Invoke(IntPtr h,int slots)
        {
            var shown=GetMenu(h);
            Check(GetMenuItemCount(Source)==1 && GetSubMenu(Source,0)==popup &&
                GetSubMenu(shown,slots)==popup && (slots==0 ? Source==shown : Source!=shown),
                "preserve popup and source ordinal");
            var before=count;
            initialized=Zero;
            ordinal=-1;
            PostMessageW(h,0x100,new IntPtr(13),Zero);
            PostMessageW(h,0x100,new IntPtr(27),Zero);
            SendMessageW(h,0x112,new IntPtr(0xf100),new IntPtr('i'));
            await Settle();
            Console.WriteLine("business id={0} calls={1} ordinal={2} original={3}",command,count,ordinal,initialized==Source);
            Check(count==before+1 && ordinal==0 && initialized==Source,"original menu callback and mnemonic");
        }
    }
    static void Check(bool ok,string what)
    {
        if (!ok) throw new InvalidOperationException(what);
        Console.WriteLine("PASS "+what);
        ++checks;
    }
    static async Task Settle()
    {
        await Dispatcher.CurrentDispatcher.InvokeAsync(delegate{},DispatcherPriority.ApplicationIdle);
    }
    static int NativeButtons(IntPtr h)
    {
        var id=typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        return AccessibleObjectFromWindow(h,unchecked((uint)-2),ref id,out title)==0 && title!=null ?
            title.accChildCount : -1;
    }
    static int Hit(IntPtr h, Bounds r)
    {
        int x=(r.Right+r.Left)/2, y=(r.Bottom+r.Top)/2;
        return SendMessageW(h,0x84,Zero,new IntPtr(y<<16 | (x&65535))).ToInt32();
    }
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Bounds value,int size);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
    static void Inspect(IntPtr h,int roles,string phase)
    {
        var bar=GetMenu(h);
        Bounds red, title, client;
        bool mirrored=(GetWindowLongW(h,-20)&0x400000)!=0;
        if(!GetClientRect(h,out client)) throw new InvalidOperationException("no client");
        var edge=new PointPx { X=mirrored ? client.Right : 0 };
        int count=GetMenuItemCount(bar);
        var buttons=NativeButtons(h);
        Console.WriteLine("{0} owner={1} adapter={2} style={3:X} items={4} native={5}",phase,
            GetProp(h,"Macdows.WindowStyler.Owner.v1"),GetProp(h,"Macdows.WindowStyler.Adapter.v1"),
            GetWindowLongW(h,-16),count,buttons);
        Check(bar!=Zero && count==roles+1+(menuMode ? 1 : 0) && GetMenuItemID(bar,mirrored ? roles : 0)==0xefa0 &&
            GetProp(h,"Macdows.WindowStyler.Adapter.v1").ToInt64()==258 &&
            (GetWindowLongW(h,-16)&0xc00000)==0x800000 && buttons==0,phase+" frame and roles");
        if(!GetMenuItemRect(h,bar,mirrored ? roles : 0,out red) || !GetMenuItemRect(h,bar,mirrored ? 0 : roles,out title) || !ClientToScreen(h,ref edge))
            throw new InvalidOperationException("missing row");
        Console.WriteLine("offset={0} red={1} drag={2}",red.Left-edge.X,Hit(h,red),Hit(h,title));
        Bounds frame;
        Check(DwmGetWindowAttribute(h,9,out frame,16)>=0 && frame.Right>frame.Left,"DWM bounds");
        var diag=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
        var dpi=GetDpiForWindow(h);
        bool aligned=true;
        for(int i=0;i<roles;++i)
        {
            int x=SendMessageW(h,diag,new IntPtr(16),new IntPtr(i)).ToInt32()-frame.Left;
            Console.WriteLine("lamp={0} offset={1} dpi={2}",i,x,dpi);
            int slot=(int)((20*dpi+48)/96);
            int inset=(int)((8*dpi+48)/96);
            aligned &= mirrored && menuMode ? x==inset+slot/2+i*slot : Math.Abs(x-(18+20*i)*dpi/96.0)<=1;
            if(i>0 && (GetWindowLongW(h,-20)&0x80)!=0)
            {
                uint flags=GetMenuState(bar,(uint)(0xefa0+i),0);
                Check(flags!=uint.MaxValue && (flags&3)!=0,"inert tool slot");
            }
        }
        var previous=red;
        bool ordered=true;
        for(int i=1;i<=roles;++i)
        {
            Bounds next;
            if(!GetMenuItemRect(h,bar,mirrored ? roles-i : i,out next) ||
                next.Top!=red.Top || next.Left<previous.Right) { ordered=false; break; }
            previous=next;
        }
        Check(aligned && ordered && red.Right>red.Left &&
            Hit(h,red)==5 && Hit(h,title)==2,phase+" physical left, lamp and drag hit");
    }
    static async Task Key(IntPtr h,int index)
    {
        // Alt starts on the first application menu if there is one.
        // Escape after Enter cancels USER32's queued command.
        int entry=menuMode ? GetMenuItemCount(GetMenu(h))-1 : 0;
        for (int i=entry;i>index;--i) PostMessageW(h,0x100,new IntPtr(0x25),Zero);
        for (int i=entry;i<index;++i) PostMessageW(h,0x100,new IntPtr(0x27),Zero);
        PostMessageW(h,0x100,new IntPtr(13),Zero);
        SendMessageW(h,0x112,new IntPtr(0xf100),Zero);
        await Settle();
    }
    static IntPtr Controller(Process p)
    {
        IntPtr next=Zero;
        int pid;
        while((next=FindWindowExW(Zero,next,"Macdows.WindowStyler.Controller.v1",Zero))!=Zero)
            if(GetWindowThreadProcessId(next,out pid)!=0 && pid==p.Id) return next;
        return Zero;
    }
    static async Task Run(string controller, Window owner)
    {
        bool tool=owner!=null;
        int loads=0, unloads=0, actions=0, closes=0;
        var edit=new TextBox { Text="existing document" };
        var action=new Button { Content="_Keep" };
        var body=new Border { Child=new StackPanel { Children={edit,action} } };
        var window=new Window { Title="Normal title",Content=body,Width=730,Height=460,
            WindowStyle=tool ? WindowStyle.ToolWindow : WindowStyle.SingleBorderWindow,
            ResizeMode=tool ? ResizeMode.NoResize : ResizeMode.CanResize };
        if(tool) window.Owner=owner;
        body.Loaded+=delegate{++loads;};
        body.Unloaded+=delegate{++unloads;};
        action.Click+=delegate{++actions;};
        CancelEventHandler veto=(sender,e)=>{++closes;e.Cancel=true;};
        window.Closing+=veto;
        window.Show();
        await Settle();
        var h=new WindowInteropHelper(window).Handle;
        var menu=new BusinessMenu();
        if(menuMode)
        {
            HwndSource.FromHwnd(h).AddHook(menu.Hook);
            menu.Replace(h);
            await Settle();
        }
        var parent=VisualTreeHelper.GetParent(body);
        var original=body.PointToScreen(new Point());
        var size=body.RenderSize;
        edit.Focus();
        edit.Select(9,8);
        Check(loads==1 && unloads==0 && parent is ContentPresenter && NativeButtons(h)==5 && GetMenu(h)==menu.Source,
            "window fully loaded before controller starts");
        string args="--background --scope-pid "+Process.GetCurrentProcess().Id+" --test-mode frame-"+Guid.NewGuid().ToString("N");
        using (var p=Process.Start(new ProcessStartInfo(controller,args) { UseShellExecute=false,CreateNoWindow=true }))
        try
        {
            var deadline=Stopwatch.StartNew();
            while(!p.HasExited && GetProp(h,"Macdows.WindowStyler.Owner.v1")==Zero && deadline.ElapsedMilliseconds<5800)
                await Task.Delay(25);
            await Settle();
            if(p.HasExited) Console.WriteLine("early controller exit="+p.ExitCode);
            Inspect(h,3,tool ? "owned" : "main");
            var delta=body.PointToScreen(new Point())-original;
            Console.WriteLine("body delta={0} width={1} height={2}",delta,body.ActualWidth-size.Width,body.ActualHeight-size.Height);
            double scale=HwndSource.FromHwnd(h).CompositionTarget.TransformToDevice.M11;
            Check(Math.Abs(delta.X)<=1 && Math.Abs(delta.Y)<=1 &&
                Math.Abs(body.ActualWidth-size.Width)*scale<=1.01 && Math.Abs(body.ActualHeight-size.Height)*scale<=1.01,
                "original body retained");
            if(tool)
            {
                var main=new WindowInteropHelper(owner).Handle;
                // The controller can finish the child before it reaches its parent.
                while(!p.HasExited && GetProp(main,"Macdows.WindowStyler.Owner.v1")==Zero && deadline.ElapsedMilliseconds<5800)
                    await Task.Delay(25);
                Console.WriteLine("parent owner={0} items={1} native={2}",GetProp(main,"Macdows.WindowStyler.Owner.v1"),
                    GetMenuItemCount(GetMenu(main)),NativeButtons(main));
                Check(GetProp(main,"Macdows.WindowStyler.Owner.v1")!=Zero && GetMenuItemCount(GetMenu(main))==(menuMode ? 5 : 4) &&
                    NativeButtons(main)==0 && owner.IsVisible,"parent independently attached alongside tool");
            }
            Check(VisualTreeHelper.GetParent(body)==parent && loads==1 && unloads==0 &&
                FocusManager.GetFocusedElement(window)==edit && edit.SelectedText=="document","editor, selection and focus retained");
            ((IInvokeProvider)UIElementAutomationPeer.CreatePeerForElement(action).GetPattern(PatternInterface.Invoke)).Invoke();
            await Settle();
            Check(actions==1 && closes==0,"original business action independent");
            PostMessageW(h,0x106,new IntPtr('k'),new IntPtr(0x20000001));
            await Settle();
            Check(actions==2 && closes==0,"original Alt shortcut remains routed to body");
            if(menuMode)
            {
                await menu.Invoke(h,4);
                if(!tool) menu.Replace(h);
            }
            window.Title="Retitled";
            window.FlowDirection=FlowDirection.RightToLeft;
            SendMessageW(h,0x31a,Zero,Zero);
            await Settle();
            Inspect(h,3,"theme and RTL");
            if(menuMode && !tool)
            {
                await menu.Invoke(h,4);
                window.Width+=37;
                await Settle();
                Inspect(h,3,"resized RTL");
                window.Width-=37;
                await Settle();
                Inspect(h,3,"restored RTL");
                await menu.Invoke(h,4);
            }
            window.FlowDirection=FlowDirection.LeftToRight;
            await Settle();
            if(!tool)
            {
                await Key(h,2);
                Check(window.WindowState==WindowState.Maximized,"native keyboard maximize");
                await Key(h,2);
                Check(window.WindowState==WindowState.Normal,"native keyboard restore");
                WindowChrome.SetWindowChrome(window,new WindowChrome { CaptionHeight=28,GlassFrameThickness=new Thickness() });
                await Settle();
                Check(GetMenu(h)==menu.Source && GetProp(h,"Macdows.WindowStyler.Owner.v1")!=Zero,
                    "custom WindowChrome releases native row without losing session");
                WindowChrome.SetWindowChrome(window,null);
                await Settle();
                Inspect(h,3,"return from custom chrome");
                window.ResizeMode=ResizeMode.CanMinimize;
                await Settle();
                Inspect(h,2,"minimize only");
                window.WindowStyle=WindowStyle.None;
                await Settle();
                Check(GetMenu(h)==menu.Source && (GetWindowLongW(h,-16)&0xc00000)==0,"borderless mode releases row");
                window.WindowStyle=WindowStyle.SingleBorderWindow;
                window.ResizeMode=ResizeMode.CanResize;
                await Settle();
                Inspect(h,3,"return from borderless");
            }
            await Key(h,0);
            Check(closes==1 && window.IsVisible,"original closing veto");
            var control=Controller(p);
            Check(control!=Zero && PostMessageW(control,0x111,new IntPtr(123),Zero),"request scoped controller exit");
            while(!p.HasExited && deadline.ElapsedMilliseconds<9600) await Task.Delay(40);
            Check(p.HasExited && p.ExitCode==0,"controller returned normally");
        }
        finally
        {
            if(!p.HasExited)
            {
                var control=Controller(p);
                if(control!=Zero) PostMessageW(control,0x111,new IntPtr(123),Zero);
            }
        }
        await Settle();
        Check(GetMenu(h)==menu.Source && NativeButtons(h)==5 && GetProp(h,"Macdows.WindowStyler.Owner.v1")==Zero &&
            loads==1 && unloads==0 && VisualTreeHelper.GetParent(body)==parent && edit.SelectedText=="document",
            "restore without reparenting or reloading body");
        if(menuMode) await menu.Invoke(h,0);
        if(!tool) await Run(controller,window);
        window.Closing-=veto;
        window.Close();
    }
    [STAThread] static int Main(string[] args)
    {
        menuMode=args.Length==2 && args[1]=="--menu";
        if(args.Length!=1 && !menuMode) return 2;
        var app=new Application { ShutdownMode=ShutdownMode.OnExplicitShutdown };
        app.Startup+=async delegate {
            try { await Run(args[0],null); Console.WriteLine("checks="+checks);app.Shutdown(0); }
            catch(Exception e){ Console.WriteLine("FAIL "+e);app.Shutdown(1); }
        };
        return app.Run();
    }
}
