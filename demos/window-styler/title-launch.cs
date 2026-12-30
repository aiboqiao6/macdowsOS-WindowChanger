// One-shot companion for applications that do not link the DWM forwarding library.
// Shell activation runs at the caller's integrity level. A consent retry carries
// only the window identity and cannot launch an application or pass arguments.
using System;
using System.ComponentModel;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

internal static class TitleLaunch {
    const string Adapter = "Macdows.WindowStyler.Adapter.v1";
    const string Lease = "Macdows.WindowStyler.OwnerLease.v1";
    const string Controller = "Macdows.WindowStyler.Controller.v1";
    const string ShellCommand = "namespace:";
    [DllImport("user32")] static extern IntPtr GetShellWindow();
    static readonly IntPtr Zero = IntPtr.Zero;
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h, string name);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern bool IsIconic(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h, uint flag);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left,Top,Right,Bottom; }
    [DllImport("user32")] static extern IntPtr GetLastActivePopup(IntPtr h);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h,out Rect rect);
    delegate bool WindowVisitor(IntPtr window, IntPtr data);
    [DllImport("user32")] static extern bool EnumWindows(WindowVisitor callback, IntPtr data);
    [DllImport("user32")] static extern IntPtr GetForegroundWindow();
    [DllImport("kernel32", CharSet=CharSet.Unicode, ExactSpelling=true)]
    static extern int GetApplicationUserModelId(IntPtr process, ref uint length, StringBuilder appId);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern int GetWindowLong(IntPtr h,int index);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr SendMessageTimeout(IntPtr h,uint msg,IntPtr command,IntPtr target,uint flags,uint timeout,out IntPtr reply);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out int value,int size);
    [DllImport("dwmapi")] static extern int DwmFlush();
    [DllImport("kernel32", SetLastError=true)] static extern IntPtr OpenProcess(uint access,bool inherit,int id);
    [DllImport("kernel32", CharSet=CharSet.Unicode)] static extern bool QueryFullProcessImageName(IntPtr p,int flags,StringBuilder path,ref int size);
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr p);
    [DllImport("kernel32")] static extern bool GetProcessTimes(IntPtr p,out long creation,out long exit,out long kernel,out long user);

    internal static int Owner(IntPtr h) {
        int pid;
        return h != Zero && GetWindowThreadProcessId(h,out pid) != 0 ? pid : 0;
    }
    internal static long Identity(int id,string image) {
        if (id <= 0) return 0;
        var p = OpenProcess(0x1000,false,id);
        if (p == Zero) return 0;
        try {
            if (image!=null && image.StartsWith("aumid:",StringComparison.Ordinal)) {
                uint length=256;
                var actual=new StringBuilder((int)length);
                if (GetApplicationUserModelId(p,ref length,actual)!=0 ||
                    !String.Equals(actual.ToString(),image.Substring(6),StringComparison.OrdinalIgnoreCase)) return 0;
            } else if (image != null) {
                int n=32768;
                var path=new StringBuilder(n);
                if (!QueryFullProcessImageName(p,0,path,ref n) ||
                    !string.Equals(path.ToString(),image,StringComparison.OrdinalIgnoreCase)) return 0;
            }
            long start,end,kernel,user;
            return GetProcessTimes(p,out start,out end,out kernel,out user) && end==0 ? start : 0;
        } finally { CloseHandle(p); }
    }
    static bool HasArea(IntPtr h) {
        Rect rect;
        return GetWindowRect(h,out rect) && rect.Right>rect.Left && rect.Bottom>rect.Top;
    }
    // A topmost DirectUI panel has an ordinary system caption but must
    // never activate. The adapter rechecks the client and button geometry.
    static bool DirectPanel(IntPtr h) {
        const uint shape=0x16ce0000u;
        const int extended=0x08040008;
        var child=GetWindow(h,5);
        int panelPid,sitePid;
        return ((uint)GetWindowLong(h,-16)&(shape|0xc8000000u))==shape &&
            (GetWindowLong(h,-20)&(extended|0x004004a0))==extended &&
            GetWindow(h,4)==Zero && child!=Zero && GetWindow(child,2)==Zero &&
            FindWindowEx(h,Zero,"DirectUIHWND",null)==child && IsWindowVisible(child) && IsWindowEnabled(child) &&
            GetWindowThreadProcessId(h,out panelPid)==GetWindowThreadProcessId(child,out sitePid) &&
            panelPid!=0 && panelPid==sitePid;
    }
    static bool Candidate(IntPtr h,int id) {
        int cloak;
        if (h==Zero || id<=0 || !IsWindowVisible(h) || IsIconic(h) || !HasArea(h) || Owner(h)!=id) return false;
        var owner=GetWindow(h,4);
        if (owner!=Zero) {
            if (Owner(owner)!=id || GetLastActivePopup(owner)!=h) return false;
            // A popup proxy can retain a nonempty rectangle while hidden.
            // Only accept a native captioned popup on its own UI thread.
            int unused;
            if (HasArea(owner) && (IsWindowVisible(owner) ||
                GetWindowThreadProcessId(owner,out unused)!=GetWindowThreadProcessId(h,out unused) ||
                (GetWindowLong(h,-16)&0x80c80000u)!=0x80c80000u)) return false;
        }
        return
            ((GetWindowLong(h,-20)&0x08000080)==0 || DirectPanel(h)) &&
            DwmGetWindowAttribute(h,14,out cloak,4)==0 && cloak==0;
    }
    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern int GetClassName(IntPtr h,StringBuilder name,int size);
    // Subscribe before the initial lookup. Subsequent lookups require a real
    // WinEvent. The deadline just terminates the wait, it never triggers a scan.
    internal sealed class WindowEvents : IDisposable {
        delegate void Callback(IntPtr hook,uint code,IntPtr h,int obj,int child,uint thread,uint time);
        [DllImport("user32")] static extern IntPtr SetWinEventHook(uint first,uint last,IntPtr module,
            Callback callback,uint pid,uint thread,uint flags);
        [DllImport("user32")] static extern bool UnhookWinEvent(IntPtr hook);
        [DllImport("user32")] static extern IntPtr GetAncestor(IntPtr h,uint flags);
        [DllImport("user32")] static extern uint MsgWaitForMultipleObjectsEx(uint count,IntPtr handles,
            uint timeout,uint mask,uint flags);
        [StructLayout(LayoutKind.Sequential)]
        struct Message {
            public IntPtr hwnd;
            public uint id;
            public IntPtr w,l;
            public uint time;
            public int x,y;
            public uint reserved;
        }
        [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool PeekMessage(out Message m,
            IntPtr hwnd,uint first,uint last,uint remove);
        [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr DispatchMessage(ref Message m);
        [DllImport("user32")] static extern void PostQuitMessage(int code);
        readonly List<IntPtr> hooks=new List<IntPtr>();
        readonly Callback callback;
        readonly IntPtr target;
        bool changed;
        internal WindowEvents(IntPtr frame) {
            target=frame;
            callback=OnEvent;
            // CREATE, SHOW, UNCLOAKED, NAMECHANGE, RESTORE, FOREGROUND.
            foreach(uint code in new uint[]{0x8000,0x8002,0x8018,0x800c,0x17,3})
                Subscribe(code);
            if (frame!=Zero) Subscribe(0x800b); // layout of this frame or its children
        }
        void Subscribe(uint code) {
            var hook=SetWinEventHook(code,code,Zero,callback,0,0,2);
            if (hook!=Zero) hooks.Add(hook);
        }
        void OnEvent(IntPtr hook,uint code,IntPtr h,int obj,int child,uint thread,uint time) {
            if (changed || h==Zero || obj!=0 || child!=0) return;
            if (target!=Zero) {
                if (h!=target && GetAncestor(h,2)!=target) return;
            } else if (code==0x800c && GetAncestor(h,2)!=h) return;
            changed=true;
        }
        internal bool Next(long remaining) {
            if (hooks.Count==0 || remaining<=0) return false;
            var watch=Stopwatch.StartNew();
            while (!changed) {
                long left=remaining-watch.ElapsedMilliseconds;
                if (left<=0 || MsgWaitForMultipleObjectsEx(0,Zero,(uint)left,0x4ff,4)!=0) return false;
                Message msg;
                while (PeekMessage(out msg,Zero,0,0,1)) {
                    if (msg.id==0x12) { PostQuitMessage(msg.w.ToInt32()); return false; }
                    DispatchMessage(ref msg);
                    if (watch.ElapsedMilliseconds>=remaining) return false;
                }
            }
            changed=false;
            return true;
        }
        public void Dispose() {
            foreach (var hook in hooks) UnhookWinEvent(hook);
            hooks.Clear();
            GC.KeepAlive(callback);
        }
    }

    internal static bool WaitForTitle(int width,int strip,long observed,long elapsed) {
        return width>0 && strip>=width && observed>=0 && observed<3200 &&
            elapsed>=0 && elapsed<8400;
    }
    // A shared frame can expose a full-width caption before the shorter title strip.
    static void SettleFrame(IntPtr h,int id,long born,string image,long stamp,Stopwatch watch) {
        var name=new StringBuilder(128);
        if (!image.StartsWith("aumid:",StringComparison.Ordinal) || Bound(h) ||
            GetClassName(h,name,name.Capacity)==0 || name.ToString()!="ApplicationFrameWindow") return;
        long start=watch.ElapsedMilliseconds;
        using (var events=new WindowEvents(h))
        do {
            Rect area,bar;
            if (Owner(h)!=id || Identity(id,null)!=born || WindowIdentity(h,id,image)!=stamp ||
                !Candidate(h,id) || !GetClientRect(h,out area)) return;
            IntPtr title=Zero,visible=Zero;
            while ((title=FindWindowEx(h,title,"ApplicationFrameTitleBarWindow",null))!=Zero) {
                if (!IsWindowVisible(title) || !HasArea(title)) continue;
                if (visible!=Zero || Owner(title)!=id) return;
                visible=title;
            }
            if (visible==Zero || !GetWindowRect(visible,out bar)) return;
            long elapsed=watch.ElapsedMilliseconds;
            if (!WaitForTitle(area.Right-area.Left,bar.Right-bar.Left,elapsed-start,elapsed)) return;
        } while (events.Next(Math.Min(3200+start,8400)-watch.ElapsedMilliseconds));
    }
    static int SettleDelay(IntPtr h) {
        var name=new StringBuilder(128);
        // Web windows can be presented before their first caption paint.
        if (GetClassName(h,name,name.Capacity)==0 ||
            !name.ToString().StartsWith("Chrome_WidgetWin_",StringComparison.Ordinal)) return 450;
        // Fixed borderless web windows can present a blank surface before
        // the renderer has installed both controls on the same HWND.
        const int commands=0x00cf0000; // caption, sysmenu, resize, min, max
        return (GetWindowLong(h,-16)&commands)==0x00020000 && GetWindow(h,4)==Zero ? 3000 : 1250;
    }
    internal static bool Bound(IntPtr h) { return GetProp(h,Adapter)!=Zero && GetProp(h,Lease)!=Zero &&
        GetProp(h,"Macdows.WindowStyler.OriginalTitle.v1")!=(IntPtr)2; }

    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32",SetLastError=true)]
    static extern bool EnumThreadWindows(uint thread,WindowVisitor visitor,IntPtr data);

    // A launch may already be in its first modal loop. Keep the normal
    // frame as the identity anchor. Never pick a sibling or a tool palette.
    // A borderless web prompt may leave its owner enabled. Require the
    // same renderer architecture and a single full-size input proxy.
    static bool FullView(IntPtr h,uint thread) {
        int unused;
        var view=FindWindowEx(h,Zero,"Chrome_RenderWidgetHostHWND",null);
        Rect a,b;
        return view!=Zero && GetWindowThreadProcessId(view,out unused)==thread &&
            FindWindowEx(h,view,"Chrome_RenderWidgetHostHWND",null)==Zero &&
            GetWindowRect(h,out a) && GetWindowRect(view,out b) &&
            a.Left==b.Left && a.Top==b.Top && a.Right==b.Right && a.Bottom==b.Bottom;
    }
    static bool WebFrame(IntPtr frame,uint thread) {
        var cls=new StringBuilder(128);
        if (GetClassName(frame,cls,cls.Capacity)==0 ||
            !cls.ToString().StartsWith("Chrome_WidgetWin_",StringComparison.Ordinal) ||
            (GetWindowLong(frame,-16)&0x00c70000)!=0x00c70000 || !FullView(frame,thread)) return false;
        return true;
    }
    static IntPtr WebPrompt(IntPtr frame,uint thread) {
        if (!WebFrame(frame,thread)) return Zero;
        var cls=new StringBuilder(128);
        if (GetClassName(frame,cls,cls.Capacity)==0) return Zero;
        var child=Zero;
        int count=0;
        if (!EnumThreadWindows(thread,delegate(IntPtr h,IntPtr data) {
            int cloak;
            var name=new StringBuilder(128);
            if (GetWindow(h,4)!=frame || !IsWindowVisible(h) || !IsWindowEnabled(h) || IsIconic(h) ||
                !HasArea(h) || (GetWindowLong(h,-16)&0x40cf0000)!=0 ||
                (GetWindowLong(h,-20)&0x084800a0)!=0 ||
                GetClassName(h,name,name.Capacity)==0 || name.ToString()!=cls.ToString() ||
                DwmGetWindowAttribute(h,14,out cloak,4)!=0 || cloak!=0 || !FullView(h,thread)) return true;
            ++count;
            child=h;
            return true;
        },Zero)) return Zero;
        return count==1 && GetWindow(child,4)==frame ? child : Zero;
    }
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,int key,out Rect value,int size);
    // ShowDialog and ShowModal use ordinary top-level forms. Require the
    // framework's control container, an actual caption and a visible child.
    // The adapter still checks the UI tree before accepting a title.
    static bool FixedForm(IntPtr h,int id,uint thread,string cls) {
        const uint mask=0xc0cd0000u; // child, popup, caption, system menu, sizing, maximize
        if (((uint)GetWindowLong(h,-16)&mask)!=0x00c80000u ||
            (GetWindowLong(h,-20)&0x00410400)!=0x00010000) return false;
        bool forms=cls.StartsWith("WindowsForms10.Window.",StringComparison.Ordinal);
        if (!forms && !(cls.Length>1 && cls[0]=='T' && cls!="TApplication" &&
            GetProp(h,"Delphi"+id.ToString("X8",CultureInfo.InvariantCulture))!=Zero)) return false;
        Rect box;
        if (DwmGetWindowAttribute(h,5,out box,16)!=0 || box.Right<=box.Left || box.Bottom<=box.Top)
            return false;
        int pid;
        var name=new StringBuilder(256);
        var child=Zero;
        while ((child=FindWindowEx(h,child,null,null))!=Zero) {
            if (!IsWindowVisible(child) || !IsWindowEnabled(child) || !HasArea(child) ||
                GetWindowThreadProcessId(child,out pid)!=thread || pid!=id) continue;
            if (forms ? GetClassName(child,name,name.Capacity)>0 &&
                        name.ToString().StartsWith("WindowsForms10.",StringComparison.Ordinal)
                      : GetProp(child,"Delphi"+id.ToString("X8",CultureInfo.InvariantCulture))!=Zero)
                return true;
        }
        return false;
    }
    internal static IntPtr StartupDialog(IntPtr frame,int id) {
        int pid,cloak;
        uint thread=GetWindowThreadProcessId(frame,out pid);
        if (thread==0 || pid!=id || GetWindow(frame,4)!=Zero || !Candidate(frame,id)) return Zero;
        if (IsWindowEnabled(frame)) return WebPrompt(frame,thread);
        var h=GetLastActivePopup(frame);
        if (h==Zero || h==frame || GetWindow(h,4)!=frame ||
            GetWindowThreadProcessId(h,out pid)!=thread || pid!=id ||
            !IsWindowEnabled(h) || !IsWindowVisible(h) || IsIconic(h) || !HasArea(h) ||
            DwmGetWindowAttribute(h,14,out cloak,4)!=0 || cloak!=0) return Zero;
        var cls=new StringBuilder(256);
        if (GetClassName(h,cls,cls.Capacity)==0 || (GetWindowLong(h,-20)&0x08000080)!=0) return Zero;
        const uint need=0x80c80080u; // WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME
        if (cls.ToString()=="#32770") {
            if (((uint)GetWindowLong(h,-16)&(need|0x40040400u))!=need) return Zero;
        } else if (!FixedForm(h,id,thread,cls.ToString())) return Zero;
        int count=0;
        if (!EnumThreadWindows(thread,delegate(IntPtr other,IntPtr data) {
            if (GetWindow(other,4)==frame && IsWindowVisible(other) && IsWindowEnabled(other) && HasArea(other))
                ++count;
            return true;
        },Zero)) return Zero;
        return count==1 && GetLastActivePopup(frame)==h && !IsWindowEnabled(frame) ? h : Zero;
    }
    [DllImport("user32")] static extern bool GetClientRect(IntPtr h,out Rect rect);
    [DllImport("user32")] static extern bool ClientToScreen(IntPtr h,ref Point point);
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X,Y; }

    // A Form can paint its body several seconds before adding
    // the docked title. A child is only a readiness signal: the adapter
    // still has to identify the original command objects on the UI thread.
    internal static uint FormThread(IntPtr h,int id) {
        int pid;
        var thread=GetWindowThreadProcessId(h,out pid);
        var name=new StringBuilder(256);
        return thread!=0 && pid==id && GetWindow(h,4)==Zero && IsWindowEnabled(h) &&
            (GetWindowLong(h,-16)&0x40000000)==0 && (GetWindowLong(h,-20)&0x10000)!=0 &&
            GetClassName(h,name,name.Capacity)>0 &&
            name.ToString().StartsWith("WindowsForms10.Window.",StringComparison.Ordinal) ? thread : 0;
    }
    // A framed startup must transition from one client-filling control to
    // the same control docked exactly below a new top row. Geometry alone
    // never authorizes an edit. The framework still verifies its own roles.
    internal static IntPtr FormBody(IntPtr h,uint thread,IntPtr row) {
        Rect client,child,header,caption;
        var origin=new Point();
        if (thread==0 || (GetWindowLong(h,-16)&0x00c80000)!=0x00c80000 ||
            DwmGetWindowAttribute(h,5,out caption,16)!=0 || caption.Right<=caption.Left ||
            caption.Bottom<=caption.Top || !GetClientRect(h,out client) || !ClientToScreen(h,ref origin)) return Zero;
        int top=origin.Y;
        if (row!=Zero) {
            if (!GetWindowRect(row,out header)) return Zero;
            top=header.Bottom;
        }
        var item=Zero;
        var body=Zero;
        var name=new StringBuilder(256);
        for (int i=0;i<64;i++) {
            item=FindWindowEx(h,item,null,null);
            if (item==Zero) return body;
            if (item==row || !IsWindowVisible(item)) continue;
            int pid;
            if (body!=Zero || GetWindowThreadProcessId(item,out pid)!=thread ||
                !GetWindowRect(item,out child) || child.Top!=top || child.Left!=origin.X ||
                child.Right!=origin.X+client.Right || child.Bottom!=origin.Y+client.Bottom ||
                GetClassName(item,name,name.Capacity)==0 ||
                !name.ToString().StartsWith("WindowsForms10.",StringComparison.Ordinal)) return Zero;
            body=item;
        }
        return Zero;
    }
    internal static bool AwaitFormRow(IntPtr h,uint thread,out IntPtr body) {
        body=Zero;
        if (thread==0 || FormRow(h,thread)!=Zero) return false;
        if ((GetWindowLong(h,-16)&0xc00000)==0) return true;
        body=FormBody(h,thread,Zero);
        return body!=Zero;
    }
    internal static IntPtr FormRow(IntPtr h,uint thread) {
        Rect client,child;
        var origin=new Point();
        if (thread==0 || !GetClientRect(h,out client) || !ClientToScreen(h,ref origin)) return Zero;
        var name=new StringBuilder(256);
        var item=Zero;
        for (int i=0;i<64 && (item=FindWindowEx(h,item,null,null))!=Zero;i++) {
            int pid;
            if (GetWindowThreadProcessId(item,out pid)==thread && IsWindowVisible(item) &&
                GetWindowRect(item,out child) && child.Top==origin.Y && child.Left==origin.X &&
                child.Right-child.Left==client.Right && child.Bottom>child.Top &&
                // A bottom toolbar also shrinks a docked fill panel at (0,0).
                child.Bottom-child.Top<client.Bottom/2 && GetClassName(item,name,name.Capacity)>0 &&
                name.ToString().StartsWith("WindowsForms10.Window.",StringComparison.Ordinal)) return item;
        }
        return Zero;
    }
    static int LateFormRow(IntPtr controller,uint message,IntPtr h,int id,long born,uint thread,string path,IntPtr body) {
        // A declined startup request may be retried once, in the same
        // consent scope, only on a newly materialized row of this Form.
        var watch=Stopwatch.StartNew();
        using (var events=new WindowEvents(h))
        do {
            long age=DateTime.UtcNow.ToFileTimeUtc()-born;
            if (age<0 || age>=90000000L) break;
            if (!Candidate(h,id) || FormThread(h,id)!=thread || Identity(id,null)!=born) break;
            if (Bound(h)) return 0;
            var row=FormRow(h,thread);
            if (row==Zero || (body!=Zero && FormBody(h,thread,row)!=body)) continue;
            DwmFlush();
            if (Identity(Owner(controller),path)==0 || !Candidate(h,id) || FormThread(h,id)!=thread ||
                Identity(id,null)!=born || FormRow(h,thread)!=row ||
                (body!=Zero && FormBody(h,thread,row)!=body) || DateTime.UtcNow.ToFileTimeUtc()-born>=90000000L)
                break;
            return Request(controller,message,h,id);
        } while (events.Next(Math.Min(6000-watch.ElapsedMilliseconds,9000-(DateTime.UtcNow.ToFileTimeUtc()-born)/10000)));
        return 7;
    }
    static int Request(IntPtr controller,uint message,IntPtr h,int id) {
        if (Bound(h)) return 0;
        IntPtr reply;
        if (SendMessageTimeout(controller,message,(IntPtr)6,h,0x22,12000,out reply)!=Zero)
            return reply!=Zero && Owner(h)==id && Bound(h) ? 0 : 7;
        int error=Marshal.GetLastWin32Error();
        return error==0 ? 8 : error;
    }
    // A public launch can also be the first use of the controller.
    // Start only the installed sibling, with fixed switches. Never pass the
    // application name, user arguments or window data to the elevated process.
    static bool startedController;
    internal static ProcessStartInfo ControllerStart(string path) {
        if (String.IsNullOrEmpty(path) || !Path.IsPathRooted(path) ||
            path.StartsWith(@"\\",StringComparison.Ordinal) || !File.Exists(path) ||
            !String.Equals(Path.GetFullPath(path),Path.Combine(AppDomain.CurrentDomain.BaseDirectory,
                @"WindowChanger\WindowStyler.exe"),StringComparison.OrdinalIgnoreCase) ||
            (File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0 ||
            (File.GetAttributes(Path.GetDirectoryName(path))&FileAttributes.ReparsePoint)!=0) return null;
        return new ProcessStartInfo(path,"--background --dwm-only") {
            UseShellExecute=true, Verb="runas", WorkingDirectory=Path.GetDirectoryName(path),
            WindowStyle=ProcessWindowStyle.Hidden
        };
    }
    static int StartController(string path,IntPtr h,int id,long born,out IntPtr controller) {
        controller=Zero;
        var start=ControllerStart(path);
        if (start==null || startedController) return 3;
        startedController=true;
        using (var child=Process.Start(start)) {
            if (child==null) return 3;
            // The normal DWM startup snapshot can finish the request itself.
            // Limit the wait to startup. No resident timer or desktop scan.
            try { child.WaitForInputIdle(6000); }
            catch (InvalidOperationException) {}
            catch (Win32Exception) {}
            if (!Candidate(h,id) || Identity(id,null)!=born) return 2;
            controller=FindWindow(Controller,null);
            if (controller!=Zero && Identity(Owner(controller),path)==0) return 4;
            return controller==Zero || GetProp(controller,"Macdows.WindowChanger.Primary.v3")==Zero ? 3 : 0;
        }
    }
    internal static int Apply(IntPtr h,int id,long born,bool retry,IntPtr dialog,Stopwatch launch=null,bool publicGroup=false,bool formStartup=false) {
        if (born<=0 || !Candidate(h,id) || Identity(id,null)!=born) return 5;
        var controller=FindWindow(Controller,null);
        string path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"WindowChanger\WindowStyler.exe");
        if (controller==Zero) {
            // Internal consent retries are identity-only and never start a process.
            if (retry && !publicGroup) return 3;
            int code=StartController(path,h,id,born,out controller);
            if (code!=0) return code;
        }
        if (Identity(Owner(controller),path)==0) return 4;
        uint message=RegisterWindowMessage("Macdows.WindowChanger.QtFrontend.v1");
        if (message==0 || !Candidate(h,id) || Identity(id,null)!=born) return 5;
        uint formThread=dialog==Zero && !publicGroup && (launch!=null || formStartup)
            ? FormThread(h,id) : 0;
        IntPtr body;
        bool awaitingRow=AwaitFormRow(h,formThread,out body);
        int error=Request(controller,message,h,id);
        if (error==7 && awaitingRow)
            return LateFormRow(controller,message,h,id,born,formThread,path,body);
        // A web renderer may create its initial prompt after the main row
        // has been painted. Take one more snapshot within the launch budget.
        // On access denied, carry both verified handles in the same consent.
        if (launch!=null && dialog==Zero && (error==0 || error==5) &&
            launch.ElapsedMilliseconds<=7200 && GetWindow(h,4)==Zero && IsWindowEnabled(h)) {
            int pid;
            uint thread=GetWindowThreadProcessId(h,out pid);
            if (thread!=0 && pid==id && WebFrame(h,thread)) {
                Thread.Sleep(1750);
                if (launch.ElapsedMilliseconds<9000 && Identity(id,null)==born &&
                    GetWindowThreadProcessId(h,out pid)==thread && IsWindowEnabled(h) && Candidate(h,id))
                    dialog=WebPrompt(h,thread);
            }
        }
        // Revalidate after any synchronous host work and again on consent.
        // A replacement popup must not inherit the old request.
        if ((error==0 || error==7) && dialog!=Zero && Identity(id,null)==born &&
            StartupDialog(h,id)==dialog) {
            int childResult=Request(controller,message,dialog,id);
            if (childResult==5 || childResult==0) error=childResult;
        }
        if (error!=5 || retry) return error;
        var request=string.Format(CultureInfo.InvariantCulture,awaitingRow ? "--apply-form {0} {1} {2}" : "--apply {0} {1} {2}",h.ToInt64(),id,born);
        if (dialog!=Zero) request+=" "+dialog.ToInt64().ToString(CultureInfo.InvariantCulture);
        return Consent(request,18000);
    }
    static int Consent(string request,int timeout) {
        var self=System.Reflection.Assembly.GetExecutingAssembly().Location;
        using (var child=Process.Start(new ProcessStartInfo(self,request) {UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden})) {
            if (child==null || !child.WaitForExit(timeout)) return 9;
            return child.ExitCode;
        }
    }
    [DllImport("shlwapi.dll", CharSet=CharSet.Unicode)]
    static extern int AssocQueryString(uint flags,uint query,string extension,string verb,
        StringBuilder result,ref uint count);

    // A system console link targets a document. Let the shell open the
    // original link and match only a new frame of its registered host.
    static string DocumentHost(string target) {
        bool help=String.Equals(Path.GetExtension(target),".chm",StringComparison.OrdinalIgnoreCase);
        if (help && (!Path.IsPathRooted(target) || new Uri(target).IsUnc)) return null;
        if (!File.Exists(target) || !help && !String.Equals(Path.GetDirectoryName(Path.GetFullPath(target)),
                Environment.SystemDirectory,StringComparison.OrdinalIgnoreCase)) return null;
        uint size=32768;
        var text=new StringBuilder((int)size);
        // ASSOCF_VERIFY, ASSOCSTR_EXECUTABLE
        if (AssocQueryString(0x40,2,help ? ".chm" : ".msc","open",text,ref size)!=0) return null;
        string host=Path.GetFullPath(text.ToString());
        string folder=help ? Environment.GetFolderPath(Environment.SpecialFolder.Windows) : Environment.SystemDirectory;
        if (!File.Exists(host) || !String.Equals(Path.GetDirectoryName(host),folder,
            StringComparison.OrdinalIgnoreCase) || !String.Equals(Path.GetExtension(host),".exe",
            StringComparison.OrdinalIgnoreCase)) return null;
        return (help ? "help:" : "console:")+host;
    }
    // Virtualized application links may name an absent Program Files path
    // while the window owner lives in the same package's VFS tree.
    // Resolve only a single quoted executable. Never execute its arguments.
    static string VirtualImage(string target,string arguments) {
        if (String.IsNullOrEmpty(arguments) || arguments.Length<7 || arguments[0]!='"' ||
            arguments.IndexOf('"',1)!=arguments.Length-1 || !File.Exists(target)) return null;
        string requested=arguments.Substring(1,arguments.Length-2);
        if (!requested.EndsWith(".exe",StringComparison.OrdinalIgnoreCase) ||
            !Path.IsPathRooted(requested) || requested.StartsWith(@"\\") ||
            requested.IndexOf(':',2)>=0 ||
            !String.Equals(Path.GetFullPath(requested),requested,StringComparison.OrdinalIgnoreCase) ||
            File.Exists(requested)) return null;
        var parent=Directory.GetParent(Path.GetDirectoryName(target));
        if (parent==null || parent.Parent==null) return null;
        foreach (var pair in new[] {
            new {key=Environment.SpecialFolder.ProgramFilesX86,dir="ProgramFilesX86"},
            new {key=Environment.SpecialFolder.ProgramFiles,dir="ProgramFilesX64"}}) {
            string folder=Environment.GetFolderPath(pair.key);
            if (folder.Length==0 || !requested.StartsWith(folder+@"\",StringComparison.OrdinalIgnoreCase)) continue;
            string root=Path.Combine(parent.FullName,"VFS",pair.dir);
            string candidate=Path.GetFullPath(Path.Combine(root,requested.Substring(folder.Length+1)));
            if (candidate.StartsWith(root+@"\",StringComparison.OrdinalIgnoreCase) && File.Exists(candidate))
                return candidate;
        }
        return null;
    }
    [DllImport("msi.dll",CharSet=CharSet.Unicode)]
    static extern uint MsiGetShortcutTarget(string link,StringBuilder product,StringBuilder feature,StringBuilder component);
    [DllImport("msi.dll",CharSet=CharSet.Unicode)]
    static extern int MsiGetComponentPath(string product,string component,StringBuilder path,ref uint size);
    // Advertised shortcuts can expose an icon or a cached resource EXE.
    // Only read MSI registration. Do not install, repair or activate a feature.
    static string InstalledImage(string link) {
        var product=new StringBuilder(39);
        var component=new StringBuilder(39);
        var feature=new StringBuilder(39);
        if (MsiGetShortcutTarget(link,product,feature,component)!=0) return null;
        uint size=32768;
        var mapped=new StringBuilder((int)size);
        const int installedLocal=3;
        if (MsiGetComponentPath(product.ToString(),component.ToString(),mapped,ref size)!=installedLocal) return null;
        string result=mapped.ToString();
        return result.EndsWith(".exe",StringComparison.OrdinalIgnoreCase) &&
            Path.IsPathRooted(result) && !result.StartsWith(@"\\") && File.Exists(result) ? result : null;
    }
    // Shell namespace commands have a PIDL but no target executable.
    // Limit this route to local start-menu links without arguments,
    // filesystem targets, URL schemes or delegated window images.
    internal static bool NamespaceCommand(string path,string parsing,string args,object attributes) {
        if (String.IsNullOrWhiteSpace(parsing) || !String.IsNullOrEmpty(args) ||
            parsing.IndexOfAny(Path.GetInvalidFileNameChars())>=0 || attributes==null ||
            (Convert.ToUInt32(attributes,CultureInfo.InvariantCulture) & 0x60000004u)!=4u) return false;
        path=Path.GetFullPath(path);
        if (new Uri(path).IsUnc) return false;
        foreach (var folder in new[] { Environment.SpecialFolder.Programs, Environment.SpecialFolder.CommonPrograms }) {
            string dir=Environment.GetFolderPath(folder);
            if (!String.IsNullOrEmpty(dir) && path.StartsWith(dir+Path.DirectorySeparatorChar,
                StringComparison.OrdinalIgnoreCase)) return true;
        }
        return false;
    }
    // Some System32 links are redirected by Windows to a per-user app
    // execution alias. Keep launching the original link, but match its
    // registered AUMID instead of the short-lived system executable.
    [DllImport("kernel32", CharSet=CharSet.Unicode)]
    static extern Microsoft.Win32.SafeHandles.SafeFileHandle CreateFileW(
        string path,uint access,uint share,IntPtr sa,uint creation,uint flags,IntPtr template);
    [DllImport("kernel32")]
    static extern bool DeviceIoControl(Microsoft.Win32.SafeHandles.SafeFileHandle file,uint code,
        IntPtr input,int inputSize,[Out] byte[] output,int capacity,out int count,IntPtr asyncHandle);
    [DllImport("kernel32",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int GetPackagePathByFullName(string name,ref uint size,StringBuilder path);
    [DllImport("kernel32",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern int PackageFamilyNameFromFullName(string name,ref uint size,StringBuilder family);

    internal static string AliasIdentity(byte[] data,int count,string leaf) {
        // IO_REPARSE_TAG_APPEXECLINK v3. Unknown formats use the ordinary route.
        if (data==null || count<20 || count>data.Length || (count&1)!=0 ||
            BitConverter.ToUInt32(data,0)!=0x8000001b || BitConverter.ToUInt16(data,4)!=count-8 ||
            BitConverter.ToUInt32(data,8)!=3) return null;
        var fields=Encoding.Unicode.GetString(data,12,count-12).Split('\0');
        if (fields.Length!=5 || fields[3]!="0" || fields[4]!="" ||
            !fields[1].StartsWith(fields[0]+"!",StringComparison.Ordinal) ||
            fields[1].Length>128 || !System.Text.RegularExpressions.Regex.IsMatch(fields[1],
                @"\A[A-Za-z0-9.-]+_[A-Za-z0-9]+![A-Za-z0-9.-]+\z")) return null;
        string root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"WindowsApps")+@"\";
        string target=fields[2];
        if (!target.StartsWith(root,StringComparison.OrdinalIgnoreCase) ||
            target.IndexOfAny(Path.GetInvalidPathChars())>=0 || target.IndexOf(':',2)>=0 ||
            !String.Equals(Path.GetFileName(target),leaf,StringComparison.OrdinalIgnoreCase) ||
            !String.Equals(Path.GetFullPath(target),target,StringComparison.OrdinalIgnoreCase)) return null;
        int end=target.IndexOf('\\',root.Length);
        if (end<=root.Length) return null;
        string package=target.Substring(root.Length,end-root.Length);
        uint size=256;
        var family=new StringBuilder((int)size);
        if (PackageFamilyNameFromFullName(package,ref size,family)!=0 ||
            family.ToString()!=fields[0]) return null;
        size=32768;
        var folder=new StringBuilder((int)size);
        if (GetPackagePathByFullName(package,ref size,folder)!=0 ||
            !String.Equals(folder.ToString(),target.Substring(0,end),StringComparison.OrdinalIgnoreCase) ||
            !File.Exists(target)) return null;
        // Confirm the application and its alias in the installed manifest.
        // A package can expose more than one application or executable.
        var settings=new System.Xml.XmlReaderSettings {
            XmlResolver=null, DtdProcessing=System.Xml.DtdProcessing.Prohibit,
            MaxCharactersInDocument=4*1024*1024
        };
        var manifest=new System.Xml.XmlDocument {XmlResolver=null};
        using (var reader=System.Xml.XmlReader.Create(Path.Combine(folder.ToString(),"AppxManifest.xml"),settings))
            manifest.Load(reader);
        string appId=fields[1].Substring(fields[0].Length+1);
        foreach (System.Xml.XmlElement app in manifest.SelectNodes(
                "/*[local-name()='Package']/*[local-name()='Applications']/*[local-name()='Application']")) {
            if (app.GetAttribute("Id")!=appId || !String.Equals(app.GetAttribute("Executable"),
                    target.Substring(end+1),StringComparison.OrdinalIgnoreCase)) continue;
            foreach (System.Xml.XmlElement alias in app.SelectNodes(
                    ".//*[@Category='windows.appExecutionAlias']//*[local-name()='ExecutionAlias']"))
                if (String.Equals(alias.GetAttribute("Alias"),leaf,StringComparison.OrdinalIgnoreCase))
                    return "aumid:"+fields[1];
        }
        return null;
    }
    internal static string SystemAlias(string target) {
        if (!String.Equals(Path.GetDirectoryName(target),Environment.SystemDirectory,
                           StringComparison.OrdinalIgnoreCase)) return null;
        string leaf=Path.GetFileName(target);
        if (!String.Equals(Path.GetExtension(leaf),".exe",StringComparison.OrdinalIgnoreCase)) return null;
        try {
            bool redirect=false;
            using (var key=Microsoft.Win32.Registry.LocalMachine.OpenSubKey(
                @"SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options\"+leaf)) {
                if (key==null || !Object.Equals(key.GetValue("UseFilter"),1)) return null;
                foreach (var name in key.GetSubKeyNames()) using (var filter=key.OpenSubKey(name)) {
                    if (filter==null || !String.Equals(filter.GetValue("FilterFullPath") as string,
                            target,StringComparison.OrdinalIgnoreCase)) continue;
                    if (redirect || !Object.Equals(filter.GetValue("AppExecutionAliasRedirect"),1) ||
                        !Object.Equals(filter.GetValue("AppExecutionAliasRedirectPackages"),"*")) return null;
                    redirect=true;
                }
            }
            if (!redirect) return null;
            string local=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            if (String.IsNullOrEmpty(local)) return null;
            using (var file=CreateFileW(Path.Combine(local,@"Microsoft\WindowsApps",leaf),
                    0,7,Zero,3,0x00200000,Zero)) { // OPEN_REPARSE_POINT, never execute the alias
                if (file.IsInvalid) return null;
                byte[] bytes=new byte[16384];
                int count;
                if (DeviceIoControl(file,0x900a8,Zero,0,bytes,bytes.Length,out count,Zero))
                    return AliasIdentity(bytes,count,leaf);
            }
        } catch (IOException) {} catch (UnauthorizedAccessException) {}
          catch (System.Security.SecurityException) {} catch (ArgumentException) {}
          catch (NotSupportedException) {} catch (EntryPointNotFoundException) {}
          catch (System.Xml.XmlException) {}
        return null;
    }

    static string Image(string path) {
        var ext=Path.GetExtension(path);
        if (string.Equals(ext,".lnk",StringComparison.OrdinalIgnoreCase)) {
            dynamic shell=Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            dynamic link=shell.CreateShortcut(path);
            string target=link.TargetPath;
            if (!String.IsNullOrEmpty(target) && target.StartsWith(
                    Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows),"Installer")+@"\",
                    StringComparison.OrdinalIgnoreCase)) {
                target=InstalledImage(path);
                if (target==null) return null;
            }
            if (string.IsNullOrEmpty(target)) {
                // Shell links for packaged desktop applications have no EXE.
                // Require the shell's AppsFolder identity and match the process AUMID.
                dynamic explorer=Activator.CreateInstance(Type.GetTypeFromProgID("Shell.Application"));
                dynamic dir=explorer.NameSpace(Path.GetDirectoryName(path));
                dynamic item=dir.ParseName(Path.GetFileName(path));
                string parsing=item.ExtendedProperty("System.Link.TargetParsingPath") as string;
                if (NamespaceCommand(path,parsing,(string)link.Arguments,
                                     (object)item.ExtendedProperty("System.Link.TargetSFGAOFlags")))
                    return ShellCommand;
                if (String.IsNullOrEmpty(parsing) || !parsing.StartsWith("shell:",StringComparison.OrdinalIgnoreCase))
                    return null;
                string id=parsing.Substring(parsing.LastIndexOf('\\')+1);
                if (id.Length>128 || id.IndexOf('!')<=0 || id.EndsWith("!") ||
                    id.IndexOfAny(Path.GetInvalidFileNameChars())>=0) return null;
                return "aumid:"+id;
            }
            if (String.Equals(Path.GetExtension(target),".msc",StringComparison.OrdinalIgnoreCase) ||
                String.Equals(Path.GetExtension(target),".chm",StringComparison.OrdinalIgnoreCase))
                return DocumentHost(target);
            if (String.Equals(Path.GetExtension(target),".exe",StringComparison.OrdinalIgnoreCase)) {
                string alias=SystemAlias(target);
                if (alias!=null) return alias;
                string mapped=VirtualImage(target,(string)link.Arguments);
                if (mapped!=null) return mapped;
            }
            path=target;
        }
        if (!File.Exists(path) || !string.Equals(Path.GetExtension(path),".exe",StringComparison.OrdinalIgnoreCase))
            return null;
        path=Path.GetFullPath(path);
        return string.Equals(path,System.Reflection.Assembly.GetExecutingAssembly().Location,StringComparison.OrdinalIgnoreCase) ? null : path;
    }
    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string title);
    // A hosted CoreWindow belongs to the application. Its visible outer
    // frame belongs to a different process and is the actual caption owner.
    static long WindowIdentity(IntPtr h,int pid,string image) {
        if (image==ShellCommand)
            return pid>0 && pid==Owner(GetShellWindow()) ? Identity(pid,null) : 0;
        long start=Identity(pid,image);
        if (start!=0 || !image.StartsWith("aumid:",StringComparison.Ordinal)) return start;
        var cls=new StringBuilder(128);
        if (GetClassName(h,cls,cls.Capacity)==0 || cls.ToString()!="ApplicationFrameWindow") return 0;
        IntPtr child=Zero;
        int visible=0;
        long match=0;
        while ((child=FindWindowEx(h,child,"Windows.UI.Core.CoreWindow",null))!=Zero) {
            if (!IsWindowVisible(child) || !HasArea(child)) continue;
            int app=Owner(child);
            if (++visible>1 || app==pid) return 0;
            match=Identity(app,image);
        }
        return visible==1 && Owner(h)==pid ? match : 0;
    }
    static IntPtr Resolve(string image,IntPtr prior,long since) {
        return ResolveFrame(image,prior,since,false);
    }
    // A single-instance app can present a new HWND on a pre-existing UI
    // thread without taking focus. Snapshot matching frames once before
    // shell activation. Keep document hosts on their stricter process rule.
    static Dictionary<IntPtr,long> PresentedFrames(string image) {
        var frames=new Dictionary<IntPtr,long>();
        if (!EnumWindows(delegate(IntPtr h,IntPtr unused) {
            int id=Owner(h);
            if (!Candidate(h,id)) return true;
            long start=WindowIdentity(h,id,image);
            if (start!=0) frames[h]=start;
            return true;
        },Zero)) return null;
        return frames;
    }
    // A session restore can present several document frames together.
    // Never expand a shell activation to a shared frame host, a tool window,
    // a modal loop, or frames from another instance of the same image.
    static bool RestoredGroup(string image,Dictionary<IntPtr,long> frames) {
        if (frames.Count<2 || frames.Count>BatchLimit) return false;
        int owner=0;
        string kind=null;
        var cls=new StringBuilder(256);
        foreach (var pair in frames) {
            var h=pair.Key;
            int id=Owner(h);
            const uint mask=0xc0cc0000u; // popup, child, caption, sysmenu, resizable
            if (id<=0 || (owner!=0 && id!=owner) || GetWindow(h,4)!=Zero ||
                !IsWindowEnabled(h) || (GetWindowLong(h,-20)&0x08000080)!=0 ||
                ((uint)GetWindowLong(h,-16)&mask)!=0x00cc0000u ||
                GetClassName(h,cls,cls.Capacity)==0 || cls.ToString()=="#32770" ||
                (kind!=null && cls.ToString()!=kind) || Identity(id,image)!=pair.Value) return false;
            kind=cls.ToString();
            owner=id;
        }
        return true;
    }
    internal static IntPtr ResolveFrame(string image,IntPtr prior,long since,bool requireNew,
                               Dictionary<IntPtr,long> before=null,Dictionary<IntPtr,long> restored=null) {
        if (restored!=null) restored.Clear();
        bool collect=restored!=null && before!=null && !requireNew && image!=ShellCommand;
        // Resolve only visible frames. A zero-area application proxy may
        // own the actual main form. An unrelated modal is never a substitute.
        var active=GetForegroundWindow();
        IntPtr one=Zero, current=Zero, foregroundNew=Zero;
        int count=0, commonOwner=0, pending=0;
        IntPtr unbound=Zero;
        bool ordinary=before!=null && !requireNew && image!=ShellCommand &&
            !image.StartsWith("aumid:",StringComparison.Ordinal);
        if (!EnumWindows(delegate(IntPtr h,IntPtr unused) {
            int id=Owner(h);
            if (!Candidate(h,id)) return true;
            long start=WindowIdentity(h,id,image);
            if (start==0 || (requireNew && start<since)) return true;
            if (h==active && (active!=prior || since==0 || start>=since)) current=h;
            long previous;
            if (start>=since || (before!=null && !requireNew &&
                                 (!before.TryGetValue(h,out previous) || previous!=start))) {
                one=h;
                if (collect && (!before.TryGetValue(h,out previous) || previous!=start))
                    restored.Add(h,start);
                if (ordinary) {
                    if (count==0) commonOwner=id;
                    else if (id!=commonOwner) commonOwner=-1;
                    if (!Bound(h)) { ++pending; unbound=h; }
                }
                ++count;
                if (h==active) foregroundNew=h;
            }
            return true;
        },Zero)) return Zero;
        if (image==ShellCommand)
            return count==1 && before!=null && !before.ContainsKey(foregroundNew) ? foregroundNew : Zero;
        if (collect) {
            if (restored.Count==count && RestoredGroup(image,restored))
                return foregroundNew!=Zero ? foregroundNew : one;
            restored.Clear();
        }
        if (foregroundNew!=Zero) return foregroundNew;
        // One already-presented application can create a pair of windows
        // without focus. Only choose the sole unfinished one when all new
        // frames belong to one process. The launch loop repeats this check
        // after settling. Never use this for a mixed or shared host.
        if (count>1 && commonOwner>0 && pending==1) return unbound;
        if (count!=0) return count==1 ? one : Zero;
        return current;
    }
    // Some launchers hand their first-run property sheet to a sibling EXE.
    // Keep the process returned by ShellExecute open across the handoff.
    // Never infer a relationship from a filename, title or foreground change.
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct ProcessEntry {
        public uint Size,Usage,Pid;
        public UIntPtr Heap;
        public uint Module,Threads,Parent;
        public int Priority;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string Name;
    }
    [DllImport("kernel32")] static extern IntPtr CreateToolhelp32Snapshot(uint flags,uint pid);
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern bool Process32First(IntPtr list,ref ProcessEntry entry);
    [DllImport("kernel32",CharSet=CharSet.Unicode)] static extern bool Process32Next(IntPtr list,ref ProcessEntry entry);
    static bool DirectChild(int pid,int parent) {
        IntPtr list=CreateToolhelp32Snapshot(2,0);
        if (list==new IntPtr(-1)) return false;
        try {
            var e=new ProcessEntry { Size=(uint)Marshal.SizeOf(typeof(ProcessEntry)) };
            for (bool more=Process32First(list,ref e);more;more=Process32Next(list,ref e))
                if (e.Pid==pid) return e.Parent==parent;
            return false;
        } finally { CloseHandle(list); }
    }
    static string FileNameOf(IntPtr process) {
        int n=32768;
        var path=new StringBuilder(n);
        return QueryFullProcessImageName(process,0,path,ref n) ? path.ToString() : null;
    }
    internal static bool WizardShape(IntPtr h,int id) {
        const uint need=0x80c80080u; // popup, caption, system menu, modal border
        var cls=new StringBuilder(32);
        if (GetClassName(h,cls,cls.Capacity)==0 || cls.ToString()!="#32770" ||
            ((uint)GetWindowLong(h,-16)&(need|0x40070400u))!=need ||
            GetWindow(h,4)!=Zero || !IsWindowEnabled(h) || !Candidate(h,id)) return false;
        int unused,visible=0;
        uint thread=GetWindowThreadProcessId(h,out unused);
        IntPtr page=Zero;
        while ((page=FindWindowEx(h,page,"#32770",null))!=Zero) {
            if (GetWindowThreadProcessId(page,out unused)!=thread) return false;
            if (IsWindowVisible(page) && HasArea(page)) ++visible;
        }
        if (visible!=1) return false;
        IntPtr button=Zero;
        while ((button=FindWindowEx(h,button,"Button",null))!=Zero)
            if (IsWindowVisible(button) && HasArea(button) &&
                GetWindowThreadProcessId(button,out unused)==thread) return true;
        return false;
    }
    // Verify while the shell's process is still alive. Its handle stays
    // open, but querying its image may fail once the parent exits.
    internal static bool WizardParent(Process parent,string image,long since) {
        if (parent==null || since<=0 || image.StartsWith("aumid:",StringComparison.Ordinal) ||
            !Path.IsPathRooted(image)) return false;
        long start,end,kernel,user;
        try {
            IntPtr handle=parent.Handle;
            return GetProcessTimes(handle,out start,out end,out kernel,out user) && start>=since &&
                end==0 && Identity(parent.Id,image)==start;
        } catch (InvalidOperationException) { return false; }
          catch (Win32Exception) { return false; }
    }
    internal static bool PreparingDocument(int id) {
        // A console client can also build a GUI before its first show.
        // Use only the client's own unowned native document. Hidden helper
        // windows, tool palettes and console proxies do not qualify.
        if (id<=0) return false;
        bool found=false;
        EnumWindows(delegate(IntPtr h,IntPtr data) {
            if (Owner(h)!=id || GetWindow(h,4)!=Zero ||
                (GetWindowLong(h,-16)&0x40c80000)!=0x00c80000 ||
                (GetWindowLong(h,-20)&0x08000080)!=0 || !HasArea(h)) return true;
            found=true;
            return false;
        },Zero);
        return found;
    }
    // ConPTY publishes a proxy on the client process, owned by the
    // terminal's real top-level window. Follow only the launched client's
    // unique owner chain, including when the terminal process predates it.
    internal static IntPtr ConsoleFrame(Process client,string image,long since,out IntPtr proxy) {
        proxy=Zero;
        if (!WizardParent(client,image,since)) return Zero;
        int id=client.Id;
        IntPtr cursor=Zero,frame=Zero;
        while ((cursor=FindWindowEx(Zero,cursor,"PseudoConsoleWindow",null))!=Zero) {
            if (Owner(cursor)!=id) continue;
            if (proxy!=Zero) return Zero;
            proxy=cursor;
            frame=GetWindow(cursor,4);
        }
        int host=Owner(frame);
        if (proxy==Zero || frame==Zero || host==id || GetWindow(frame,4)!=Zero ||
            !Candidate(frame,host) || !IsWindowEnabled(frame) || Owner(proxy)!=id ||
            GetWindow(proxy,4)!=frame) return Zero;
        return frame;
    }
    internal static IntPtr Wizard(Process parent,string image,long since,out long born) {
        born=0;
        long start,end,kernel,user;
        if (!GetProcessTimes(parent.Handle,out start,out end,out kernel,out user) || start<since) return Zero;
        int parentId=parent.Id, count=0;
        IntPtr one=Zero;
        long stamp=0;
        if (!EnumWindows(delegate(IntPtr h,IntPtr unused) {
            int id=Owner(h);
            if (id<=0 || id==parentId || !WizardShape(h,id)) return true;
            IntPtr child=OpenProcess(0x1000,false,id);
            if (child==Zero) return true;
            try {
                long created,exit,k,u;
                if (!GetProcessTimes(child,out created,out exit,out k,out u) || exit!=0 ||
                    created<start || (end!=0 && created>end)) return true;
                string path=FileNameOf(child);
                if (path==null || !String.Equals(Path.GetDirectoryName(path),Path.GetDirectoryName(image),
                    StringComparison.OrdinalIgnoreCase) || !DirectChild(id,parentId)) return true;
                one=h;
                stamp=created;
                ++count;
            } finally { CloseHandle(child); }
            return count<2;
        },Zero) || count!=1) return Zero;
        born=stamp;
        return one;
    }
    // For direct or restored frames, consent is limited to the
    // snapshot: no application path, launch arguments or new enumeration.
    // Leave room for all identities in the ShellExecute command line.
    const int BatchLimit=256;
    internal static string BatchRequest(string image,Dictionary<IntPtr,long> frames) {
        var args=new StringBuilder("--apply-batch");
        int count=0;
        foreach (var pair in frames) {
            int id;
            var h=pair.Key;
            uint thread=GetWindowThreadProcessId(h,out id);
            if (thread==0 || pair.Value<=0 || Identity(id,image)!=pair.Value || !Candidate(h,id)) return null;
            if (Bound(h)) continue;
            if (++count>BatchLimit) return null;
            args.AppendFormat(CultureInfo.InvariantCulture," {0},{1},{2},{3}",h.ToInt64(),id,thread,pair.Value);
        }
        return count==0 ? String.Empty : args.ToString();
    }
    internal static int ApplyBatch(string[] args) {
        if (args.Length<2 || args.Length>BatchLimit+1 || args[0]!="--apply-batch") return 1;
        var frames=new Dictionary<IntPtr,long>();
        var threads=new Dictionary<IntPtr,uint>();
        string image=null;
        for (int i=1;i<args.Length;++i) {
            string[] data=args[i].Split(',');
            long value,born;
            int id,pid;
            uint thread;
            var invariant=CultureInfo.InvariantCulture;
            if (data.Length!=4 || !long.TryParse(data[0],NumberStyles.None,invariant,out value) || value<=0 ||
                !int.TryParse(data[1],NumberStyles.None,invariant,out id) || id<=0 ||
                !uint.TryParse(data[2],NumberStyles.None,invariant,out thread) || thread==0 ||
                !long.TryParse(data[3],NumberStyles.None,invariant,out born) || born<=0) return 1;
            var h=new IntPtr(value);
            if (frames.ContainsKey(h) || GetWindowThreadProcessId(h,out pid)!=thread || pid!=id ||
                !Candidate(h,id)) return 2;
            if (image==null) {
                var process=OpenProcess(0x1000,false,id);
                if (process==Zero) return 5;
                try { image=FileNameOf(process); } finally { CloseHandle(process); }
                if (String.IsNullOrEmpty(image) ||
                    !String.Equals(Path.GetExtension(image),".exe",StringComparison.OrdinalIgnoreCase)) return 5;
            }
            if (Identity(id,image)!=born) return 2;
            frames.Add(h,born);
            threads.Add(h,thread);
        }
        return ApplyFrames(image,frames,true,threads);
    }
    internal static int CurrentFrames(string image,bool group) {
        var frames=PresentedFrames(image);
        if (frames==null || frames.Count==0) return 2;
        return ApplyFrames(image,frames,group,null);
    }
    static int ApplyFrames(string image,Dictionary<IntPtr,long> frames,bool group,
                           Dictionary<IntPtr,uint> approvedThreads) {
        var active=GetForegroundWindow();
        bool ambiguous=!group && frames.Count>1 && !frames.ContainsKey(active);
        int result=0;
        foreach (var pair in frames) {
            var h=pair.Key;
            if (!group && !ambiguous && frames.Count>1 && h!=active) continue;
            int id=Owner(h);
            long born=Identity(id,null);
            if (born==0 || !Candidate(h,id) || WindowIdentity(h,id,image)!=pair.Value) return 2;
            if (Bound(h)) continue;
            if (ambiguous) return 2;
            DwmFlush();
            if (!Candidate(h,id) || WindowIdentity(h,id,image)!=pair.Value) return 2;
            int current;
            if (approvedThreads!=null &&
                (GetWindowThreadProcessId(h,out current)!=approvedThreads[h] || current!=id)) return 2;
            // Batch mode must never raise a consent dialog per frame.
            int code=Apply(h,id,born,group,Zero,null,group && approvedThreads==null);
            if (code==5 && group && approvedThreads==null) {
                var request=BatchRequest(image,frames);
                if (request==null) return 2;
                if (request.Length==0) return result;
                int batch=Consent(request,18000+12000*Math.Min(frames.Count,BatchLimit));
                return batch==0 ? result : batch;
            }
            if (code==7) result=code;
            else if (code!=0) return code;
        }
        return result;
    }
    static int Launch(string file,bool existing,string windowImage=null,bool package=false,bool group=false) {
        if (package && (file.Length>128 || !System.Text.RegularExpressions.Regex.IsMatch(file,
                @"\A[A-Za-z0-9.-]+_[A-Za-z0-9]+![A-Za-z0-9.-]+\z"))) return 1;
        string path=package ? @"shell:AppsFolder\"+file : Path.GetFullPath(file);
        if (!package && !File.Exists(path)) return 1;
        string image=package ? "aumid:"+file : Image(path);
        if (image==null) return 1;
        bool command=image==ShellCommand;
        if (command && (existing || windowImage!=null || GetShellWindow()==Zero)) return 1;
        bool help=image.StartsWith("help:",StringComparison.Ordinal);
        bool requireNew=help || image.StartsWith("console:",StringComparison.Ordinal);
        if (requireNew) {
            if (existing || windowImage!=null) return 1;
            image=image.Substring(help ? 5 : 8);
        }
        if (windowImage!=null) {
            // A portable entry may delegate to a different executable.
            // Keep shell activation on the original link and match only
            // the explicit UI image below its installation directory.
            if (image.StartsWith("aumid:",StringComparison.Ordinal) ||
                !Path.GetExtension(windowImage).Equals(".exe",StringComparison.OrdinalIgnoreCase)) return 1;
            string folder=Path.GetDirectoryName(image).TrimEnd(Path.DirectorySeparatorChar)+Path.DirectorySeparatorChar;
            string child=Image(Path.GetFullPath(windowImage));
            if (child==null || !child.StartsWith(folder,StringComparison.OrdinalIgnoreCase)) return 1;
            image=child;
        }
        if (existing) return CurrentFrames(image,group);
        var before=requireNew ? null : PresentedFrames(image);
        if (!requireNew && before==null) return 2;
        var old=GetForegroundWindow();
        // A shell reactivation can leave the same single-instance frame
        // foreground. Accept that frame only after confirming its identity.
        if (WindowIdentity(old,Owner(old),image)>0) old=Zero;
        long since=DateTime.UtcNow.ToFileTimeUtc();
        using (var p=Process.Start(new ProcessStartInfo(path){UseShellExecute=true,WorkingDirectory=package ? Environment.SystemDirectory : Path.GetDirectoryName(path)})) {
            var watch=Stopwatch.StartNew();
            bool allowWizard=p!=null && !command && !package && !requireNew &&
                windowImage==null && WizardParent(p,image,since);
            if (p!=null) {
                try { p.WaitForInputIdle(3000); }
                catch (InvalidOperationException) {}
                catch (Win32Exception) {}
            }
            // A short-lived splash may stay up past the first DWM flush.
            // Apply handles a late title on the same Form. After that only try a replacement HWND.
            var declined = new System.Collections.Generic.HashSet<IntPtr>();
            using (var events=new WindowEvents(Zero))
            do {
                var restored=new Dictionary<IntPtr,long>();
                var h=ResolveFrame(image,old,since,requireNew,before,restored);
                if (h==Zero && allowWizard) {
                    IntPtr proxy;
                    var terminal=ConsoleFrame(p,image,since,out proxy);
                    if (terminal!=Zero) {
                        if (declined.Contains(terminal)) continue;
                        int host=Owner(terminal);
                        long stamp=Identity(host,null);
                        if (stamp==0) continue;
                        Thread.Sleep(SettleDelay(terminal));
                        DwmFlush();
                        IntPtr verified;
                        if (ResolveFrame(image,old,since,requireNew,before)!=Zero ||
                            ConsoleFrame(p,image,since,out verified)!=terminal || verified!=proxy ||
                            Owner(terminal)!=host || Identity(host,null)!=stamp) continue;
                        // Give a pending GUI its turn in the same bounded launch
                        // loop. A tray-only client still gets its console fallback.
                        if (watch.ElapsedMilliseconds<4000 && PreparingDocument(p.Id)) continue;
                        if (Bound(terminal)) return 0;
                        int applied=Apply(terminal,host,stamp,false,Zero);
                        if (applied!=7) return applied;
                        declined.Add(terminal);
                        continue;
                    }
                    long created;
                    var sheet=Wizard(p,image,since,out created);
                    if (sheet!=Zero && !declined.Contains(sheet)) {
                        int owner=Owner(sheet);
                        Thread.Sleep(SettleDelay(sheet));
                        long again;
                        if (ResolveFrame(image,old,since,requireNew,before)!=Zero ||
                            Wizard(p,image,since,out again)!=sheet || again!=created || Owner(sheet)!=owner) continue;
                        DwmFlush();
                        if (!WizardShape(sheet,owner)) continue;
                        int result=Apply(sheet,owner,created,false,Zero);
                        if (result!=7) return result;
                        declined.Add(sheet);
                    }
                    continue;
                }
                if (h==Zero) continue;
                int id=Owner(h);
                // A packaged CoreWindow can have a separate frame host.
                // Bind the request to the process that owns the outer HWND.
                long born=Identity(id,null);
                long frameStamp=WindowIdentity(h,id,image);
                if (born==0 || frameStamp==0) return 5;
                if (declined.Contains(h)) continue;
                Thread.Sleep(SettleDelay(h));
                SettleFrame(h,id,born,image,frameStamp,watch);
                if (ResolveFrame(image,old,since,requireNew,before,restored)!=h ||
                    Owner(h)!=id || Identity(id,null)!=born || WindowIdentity(h,id,image)!=frameStamp) continue;
                if (restored.Count>1) return ApplyFrames(image,restored,true,null);
                var startup=!command && !package && !requireNew && born>=since;
                var dialog=startup
                    ? StartupDialog(h,id) : Zero;
                if (Bound(h) && dialog==Zero) return 0;
                DwmFlush();
                if (Candidate(h,id)) {
                    int result=Apply(h,id,born,false,dialog,startup ? watch : null);
                    if (result!=7) return result;
                    declined.Add(h);
                    continue;
                }
            } while (events.Next(9000-watch.ElapsedMilliseconds));
            if (declined.Count!=0) return 7;
        }
        return 2;
    }
    [STAThread] static int Main(string[] a) {
        try {
            int pid; long handle,born,dialog=0;
            if (a.Length>0 && a[0]=="--apply-batch") return ApplyBatch(a);
            if (a.Length==2 && a[0]=="--check-namespace")
                return File.Exists(a[1]) && Image(Path.GetFullPath(a[1]))==ShellCommand ? 0 : 1;
            if ((a.Length==4 || (a.Length==5 && long.TryParse(a[4],out dialog))) &&
                (a[0]=="--apply" || (a.Length==4 && a[0]=="--apply-form")) && long.TryParse(a[1],out handle) &&
                int.TryParse(a[2],out pid) && long.TryParse(a[3],out born))
                return Apply(new IntPtr(handle),pid,born,true,new IntPtr(dialog),null,false,a[0]=="--apply-form");
            if (a.Length==3 && a[0]=="--via") return Launch(a[1],false,a[2]);
            if (a.Length==2 && a[0]=="--package") return Launch(a[1],false,null,true);
            if (a.Length==2 && a[0]=="--current-all" &&
                String.Equals(Path.GetExtension(a[1]),".exe",StringComparison.OrdinalIgnoreCase))
                return Launch(a[1],true,null,false,true);
            if (a.Length==2 && a[0]=="--current") return Launch(a[1],true);
            return a.Length==1 ? Launch(a[0],false) : 1;
        } catch (Win32Exception e) { return e.NativeErrorCode==0 ? 8 : e.NativeErrorCode; }
          catch (Exception) { return 8; }
    }
}
