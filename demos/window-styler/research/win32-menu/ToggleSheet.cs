// Test only. Use the installed command's MSAA action on the isolated blank chart.
using System;
using System.Runtime.InteropServices;
using System.Text;
using Accessibility;

public static class ToggleSheet {
    [DllImport("oleacc.dll")]
    static extern int AccessibleObjectFromWindow(IntPtr h, uint obj, ref Guid id,
        [MarshalAs(UnmanagedType.Interface)] out IAccessible accessible);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern bool GetUserObjectInformationW(IntPtr h, int index,
        [MarshalAs(UnmanagedType.LPWStr)] StringBuilder value, int size, out int needed);
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(uint id);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();

    [STAThread] static void Main(string[] args) {
        var name = new StringBuilder(256);
        int needed;
        if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), 2, name, 512, out needed) ||
            !name.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) throw new Exception("desktop");
        int expected = int.Parse(args[0]);
        bool wasChecked = args[1] == "checked";
        var id = typeof(IAccessible).GUID;
        for (int n = 2; n < args.Length; ++n) {
            var h = new IntPtr(long.Parse(args[n]));
            int pid;
            if (GetWindowThreadProcessId(h, out pid) == 0 || pid != expected) throw new Exception("owner");
            IAccessible bar;
            Marshal.ThrowExceptionForHR(AccessibleObjectFromWindow(h, 0xfffffffc, ref id, out bar));
            for (int i = 1; i <= bar.accChildCount; ++i) {
                var entry = bar.get_accChild(i) as IAccessible;
                var item = entry ?? bar;
                int child = entry == null ? i : 0;
                if (Convert.ToInt32(item.get_accRole(child)) != 44 || item.get_accName(child) != "查看数据表")
                    continue;
                int state = Convert.ToInt32(item.get_accState(child));
                if ((state & 0x8001) != 0 || ((state & 16) != 0) != wasChecked)
                    throw new Exception("unexpected sheet command state");
                item.accDoDefaultAction(child);
                return;
            }
        }
        throw new Exception("missing sheet command");
    }
}
