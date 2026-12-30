// Inspect only the fresh blank fixture's native command group. Optional close action for a blank test document.
using System;
using System.Runtime.InteropServices;
using System.Windows.Automation;
using Accessibility;
class BandRoles {
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr h, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out IAccessible obj);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [StructLayout(LayoutKind.Sequential)] struct Point { public int x,y; }
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr h, ref Point p);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, uint m, int w, int l);
    static void Main(string[] args) {
        Console.OutputEncoding=System.Text.Encoding.UTF8;
        int pid;
        var h = new IntPtr(long.Parse(args[0]));
        if (GetWindowThreadProcessId(h, out pid)==0 || pid!=int.Parse(args[1])) throw new ArgumentException();
        var iid = typeof(IAccessible).GUID;
        IAccessible group;
        if (AccessibleObjectFromWindow(h, 0xfffffffc, ref iid, out group)==0) {
            Console.WriteLine("group={0} children={1}",group.get_accRole(0),group.accChildCount);
            for (int i=1; i<=Math.Min(group.accChildCount,8); ++i) {
                try {Console.WriteLine("MSAA {0} {1} {2} {3}", i, group.get_accRole(i), group.get_accState(i),group.get_accName(i));}
                catch(COMException) {Console.WriteLine("unavailable");}
            }
        }
        if (args.Length==3 && args[2]=="--blank-close") {
            if (group==null || group.accChildCount!=3 || (int)group.get_accRole(3)!=43 ||
                group.get_accName(3)!="关闭" || ((int)group.get_accState(3)&1)!=0)
                throw new InvalidOperationException();
            // Test input only. The legacy provider reports success for a no-op default action.
            int x,y,w,hgt;
            group.accLocation(out x,out y,out w,out hgt,3);
            Point p=new Point {x=x+w/2,y=y+hgt/2};
            if (w<=0 || hgt<=0 || !object.Equals(group.accHitTest(p.x,p.y),3) ||
                !ScreenToClient(h,ref p)) throw new InvalidOperationException();
            int l=p.x|(p.y<<16);
            if (!PostMessageW(h,0x200,0,l) || !PostMessageW(h,0x201,1,l) ||
                !PostMessageW(h,0x202,0,l)) throw new InvalidOperationException();
            return;
        }
        var root=AutomationElement.FromHandle(h);
        foreach(AutomationElement child in root.FindAll(TreeScope.Children,Condition.TrueCondition)) {
            var c=child.Current;
            Console.WriteLine("UIA {0} {1} {2} {3} {4}",c.ControlType.Id,c.AutomationId,c.IsEnabled,c.IsOffscreen,c.Name);
        }
    }
}

