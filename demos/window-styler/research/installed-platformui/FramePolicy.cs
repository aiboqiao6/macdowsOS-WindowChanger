// Test only. Measure the initial and final WM_GETMINMAXINFO values of
// otherwise identical, disposable windows on the isolated test desktop.
using System;
using System.Runtime.InteropServices;
using System.Windows.Forms;

sealed class FramePolicy : NativeWindow
{
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr value);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int id);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr window, int index);
    [DllImport("user32.dll")] static extern int SetWindowLongW(IntPtr window, int index, int value);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, [Out] int[] bounds);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window, int mode);
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr window, [In, Out] int[] title);
    readonly Macdows.WpfInline.NativeCaptionAccess frame = new Macdows.WpfInline.NativeCaptionAccess();
    bool observe, fakeCaption;
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string key);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string key, IntPtr value);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr hwnd, int message, IntPtr w, IntPtr l);
    const string BorderKey = "Macdows.WindowStyler.Caption.Border.v1";
    void Expect(bool ok, string check)
    {
        if (!ok) throw new Exception(check);
        Console.WriteLine("PASS "+check);
    }
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int color, int size);
    int CheckDwm()
    {
        CreateHandle(new CreateParams { Caption="DWM frame", Style=0x06CF0000, Width=680, Height=380 });
        IntPtr zero=IntPtr.Zero;
        var data=Marshal.AllocHGlobal(140);
        try
        {
            ShowWindow(Handle,4);
            int color=0x284673;
            bool supported=!SystemInformation.HighContrast && DwmSetWindowAttribute(Handle,34,ref color,4)>=0;
            var intent = new IntPtr(color + 1);
            if (supported) Expect(SetProp(Handle,"WindowChanger.Host.BorderColor.v1",intent),"host published pre-mount border");
            Expect(frame.WatchFrame(Handle,true), "managed subclass");
            frame.Sync(Handle,true);
            fakeCaption=true;
            Expect(frame.RetiredFrame && (GetProp(Handle,BorderKey)!=zero)==supported,"DWM ownership on caption retirement");
            if (supported) Expect(GetProp(Handle,BorderKey)==intent,"preserve host border before mounting");
            SendMessage(Handle,0x320,zero,zero);
            Expect(SendMessage(Handle,0x84,zero,zero).ToInt64()==2 &&
                SendMessage(Handle,0xA2,new IntPtr(20),zero)==zero &&
                SendMessage(Handle,0x242,new IntPtr(8<<16),zero)==zero &&
                SendMessage(Handle,0xA2,new IntPtr(21),zero).ToInt64()==17,"hit, click, pointer and help");
            Marshal.WriteInt32(data,140);
            SendMessage(Handle,0x33F,zero,data);
            foreach(int slot in new[]{2,3,5})
                Expect(Marshal.ReadInt32(data,20+4*slot)==0x8001 && Marshal.ReadInt32(data,44+16*slot)==0,"inactive native role "+slot);
            Expect(Marshal.ReadInt32(data,44+16*4)==77,"keep host help button");
            int native=GetWindowLongW(Handle,-16) | 0xc00000;
            SetWindowLongW(Handle,-16,native & ~0xc00000);
            Expect(!frame.RetiredFrame && GetProp(Handle,BorderKey)==zero,"withdraw on borderless style");
            SetWindowLongW(Handle,-16,native);
            Expect(frame.RetiredFrame && (GetProp(Handle,BorderKey)!=zero)==supported,"return on frame rebuild");
            if (supported) Expect(GetProp(Handle,BorderKey)==intent,"preserve host border on remount");
            frame.UnwatchFrame(Handle);
            frame.Sync(Handle,false);
            Expect(GetProp(Handle,BorderKey)==zero && SendMessage(Handle,0x84,zero,zero).ToInt64()==20 &&
                (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000,"restore DWM, hit and caption");
            return 0;
        }
        finally { Marshal.FreeHGlobal(data); DestroyHandle(); }
    }
    static string Size(IntPtr info) { return Marshal.ReadInt32(info,8)+"x"+Marshal.ReadInt32(info,12); }
    protected override void WndProc(ref Message message)
    {
        if (fakeCaption)
        {
            if (message.Msg==0x84) { message.Result=new IntPtr(20); return; }
            if (message.Msg==0xA2 || message.Msg==0x242) { message.Result=new IntPtr(17); return; }
            if (message.Msg==0x33F && message.LParam!=IntPtr.Zero)
            {
                for (int i=2;i<=5;i++) Marshal.WriteInt32(message.LParam,44+16*i,77);
                message.Result=new IntPtr(1); return;
            }
        }
        if (!observe || message.Msg!=0x24) { base.WndProc(ref message); return; }
        string input=Size(message.LParam);
        base.WndProc(ref message);
        frame.PreserveWorkArea(message.LParam);
        Console.Write(" default="+input+" final="+Size(message.LParam)+" offset="+
            Marshal.ReadInt32(message.LParam,16)+","+Marshal.ReadInt32(message.LParam,20));
    }
    int[] Check(int omit, bool mounted, int style = 0x06CF0000)
    {
        CreateHandle(new CreateParams { Caption="Frame policy", Style=style, Width=800, Height=600 });
        try {
            ShowWindow(Handle,4);
            int current=GetWindowLongW(Handle,-16);
            if (omit!=0) SetWindowLongW(Handle,-16,current & ~omit);
            if (mounted) frame.Sync(Handle,true);
            var title=new int[11];
            title[0]=title.Length*4;
            if (!GetTitleBarInfo(Handle,title)) throw new Exception("No title data");
            Console.Write("mounted="+mounted+" style="+GetWindowLongW(Handle,-16).ToString("X8")+" title state="+title[5].ToString("X"));
            observe=true;
            ShowWindow(Handle,3);
            observe=false;
            int[] r=new int[4];
            if (!GetWindowRect(Handle,r)) throw new Exception("Missing window");
            Console.WriteLine(" bounds="+String.Join(",",r)+" size="+(r[2]-r[0])+"x"+(r[3]-r[1]));
            if (mounted && (title[5]&0x8000)==0) throw new Exception("Caption still visible");
            return r;
        } finally { if (mounted) frame.Sync(Handle,false); DestroyHandle(); }
    }
    [STAThread]
    static int Main(string[] args)
    {
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        if (args.Length==1 && args[0]=="--dwm") return new FramePolicy().CheckDwm();
        Console.WriteLine("work="+Screen.PrimaryScreen.WorkingArea+" monitor="+Screen.PrimaryScreen.Bounds+
            " maximized="+GetSystemMetrics(61)+"x"+GetSystemMetrics(62));
        if (args.Length == 1 && (args[0] == "--popup" || args[0] == "--fixed"))
        {
            int mismatches = 0, frameDifferences = 0;
            // Same caption with and without a popup role, a resize border or a maximize command.
            var styles = args[0] == "--popup"
                ? new[] { 0x86CF0000u, 0x86CE0000u, 0x86CD0000u, 0x86CC0000u,
                    0x86C40000u, 0x06CE0000u, 0x06CD0000u, 0x06CC0000u, 0x06C40000u }
                : new[] { 0x86C50000u, 0x06C50000u, 0x06CB0000u, 0x86CB0000u, 0x06C80000u, 0x86C80000u };
            foreach (var style in styles)
            {
                var expected = new FramePolicy().Check(0, false, unchecked((int)style));
                var result = new FramePolicy().Check(0, true, unchecked((int)style));
                if (!System.Linq.Enumerable.SequenceEqual(expected, result)) ++frameDifferences;
                // Compare the screen area inside the symmetric resize border.
                // A fixed border and a dialog border have different thicknesses.
                int dx = expected[0] - result[0], dy = expected[1] - result[1];
                if (expected[2] - result[2] != -dx || expected[3] - result[3] != -dy ||
                    Math.Abs(dx) > 2 || Math.Abs(dy) > 2) ++mismatches;
            }
            Console.WriteLine(args[0] + " work area mismatches=" + mismatches + " outer frame differences=" + frameDifferences);
            return mismatches == 0 ? 0 : 1;
        }
        var stock=new FramePolicy().Check(0,false);
        foreach(int omit in new[] { 0x00400000,0x00800000,0x00C00000 }) new FramePolicy().Check(omit,false);
        var mounted=new FramePolicy().Check(0,true);
        if (!System.Linq.Enumerable.SequenceEqual(stock,mounted)) throw new Exception("Maximized size changed");
        Console.WriteLine("PASS same maximized work area");
        return 0;
    }
}
