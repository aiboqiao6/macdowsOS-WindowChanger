using System;
using System.Runtime.InteropServices;
using Accessibility;
public static class OriginalMenu {
    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr h,uint obj,ref Guid id,
        [MarshalAs(UnmanagedType.Interface)] out IAccessible a);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
    [StructLayout(LayoutKind.Sequential)] struct Point { public int x,y; }
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr h,ref Point p);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h,uint m,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern bool GetUserObjectInformationW(IntPtr h,int index,
        [MarshalAs(UnmanagedType.LPWStr)] System.Text.StringBuilder value,int size,out int needed);
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint id);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr mode);
    [STAThread] static void Main(string[] args) {
        if(!SetProcessDpiAwarenessContext(new IntPtr(-4))) throw new Exception("dpi");
        var name=new System.Text.StringBuilder(256);
        int needed;
        if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,name,512,out needed) ||
            !name.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) throw new Exception("desktop");
        var h=new IntPtr(long.Parse(args[0]));
        int expected=int.Parse(args[1]);
        int pid;
        if (GetWindowThreadProcessId(h,out pid)==0 || pid!=expected) throw new Exception("owner");
        var id=typeof(IAccessible).GUID;
        IAccessible bar;
        Marshal.ThrowExceptionForHR(AccessibleObjectFromWindow(h,0xfffffffc,ref id,out bar));
        for(int i=1;i<=bar.accChildCount;i++) {
            var entry=bar.get_accChild(i) as IAccessible;
            var menu=entry??bar;
            int child=entry==null?i:0;
            if (Convert.ToInt32(menu.get_accRole(child))==12 && menu.get_accKeyboardShortcut(child)=="Alt+v") {
                int x,y,width,height;
                menu.accLocation(out x,out y,out width,out height,child);
                var pt=new Point {x=x+width/2,y=y+height/2};
                if(width<=0 || height<=0 || !ScreenToClient(h,ref pt)) throw new Exception("missing menu bounds");
                var hit=new IntPtr((pt.x & 65535) | (pt.y << 16));
                if (!PostMessageW(h,0x200,IntPtr.Zero,hit) || !PostMessageW(h,0x201,new IntPtr(1),hit) ||
                    !PostMessageW(h,0x202,IntPtr.Zero,hit)) throw new Exception("input");
                return;
            }
        }
        throw new Exception("no View menu");
    }
}
