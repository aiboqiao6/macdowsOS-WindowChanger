using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

// Launch only the SDK viewer on the probe's isolated desktop. Resolve the
// requested command from this instance's own menu, never a cached ID.
static partial class SdkAbout
{
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr m, int index);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr m);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr m, int index);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr w,uint msg,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern int GetMenuStringW(IntPtr m,int item,StringBuilder text,int capacity,int flags);

    static string Label(IntPtr menu,int index)
    {
        var sb=new StringBuilder(512);
        GetMenuStringW(menu,index,sb,sb.Capacity,0x400);
        return sb.ToString().Replace("&","").Trim();
    }

    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);

    delegate bool Visit(IntPtr w,IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit visit,IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr root,Visit visit,IntPtr data);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr w,uint cmd);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr w);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w,StringBuilder text,int length);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeoutW(
        IntPtr w,uint msg,IntPtr wp,StringBuilder text,uint flags,uint timeout,out IntPtr result);

    // Only the test driver waits for this process's own modal dialog. Do not
    // use a fixed command id or pick a button based on the order of its siblings.
    static bool OpenFilterDialog(int id,IntPtr root,bool addNamespace)
    {
        var deadline=Stopwatch.StartNew();
        while (deadline.ElapsedMilliseconds<3000)
        {
            IntPtr button=IntPtr.Zero;
            int matches=0;
            EnumWindows((w,unused)=>{
                int pid;
                if (GetWindow(w,4)!=root || !IsWindowVisible(w) || !IsWindowEnabled(w) ||
                    GetWindowThreadProcessId(w,out pid)==0 || pid!=id) return true;
                EnumChildWindows(w,(b,arg)=>{
                    var text=new StringBuilder(128);
                    int childPid;
                    IntPtr result;
                    if (!IsWindowVisible(b) || !IsWindowEnabled(b) || GetWindowThreadProcessId(b,out childPid)==0 ||
                        childPid!=id || GetClassNameW(b,text,text.Capacity)==0 ||
                        !text.ToString().StartsWith("WindowsForms10.BUTTON.")) return true;
                    text.Clear();
                    if (SendMessageTimeoutW(b,13,(IntPtr)text.Capacity,text,2,250,out result)==IntPtr.Zero) return true;
                    string label=text.ToString().Replace("&","");
                    if (addNamespace ? label=="添加(A)" || label=="Add" : label=="新建(N)..." || label=="New...")
                    {
                        button=b;
                        ++matches;
                    }
                    return true;
                },IntPtr.Zero);
                return true;
            },IntPtr.Zero);
            if (matches!=0)
            {
                int pid;
                return matches==1 && GetWindowThreadProcessId(button,out pid)!=0 && pid==id &&
                    IsWindowEnabled(button) && PostMessageW(button,0xf5,IntPtr.Zero,IntPtr.Zero);
            }
            System.Threading.Thread.Sleep(50);
        }
        return false;
    }

    static int Main(string[] args)
    {
        var exe=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
            @"Microsoft SDKs\Windows\v10.0A\bin\NETFX 4.8 Tools\SvcTraceViewer.exe");
        var start=new ProcessStartInfo(exe) { UseShellExecute=false };
        bool find=args.Length==1 && args[0]=="--find";
        bool addNamespace=args.Length==1 && args[0]=="--namespace";
        bool create=addNamespace || (args.Length==1 && args[0]=="--new-filter");
        string filter=args.Length==1 && (args[0]=="--filters" || create) ? "Custom Filters..." :
            args.Length==1 && args[0]=="--filter-options" ? "Filter Options..." : null;
#if TRACE_TEMPLATE
        if (args.Length==1 && args[0]=="--range") filter="Range";
        if (args.Length==1 && (args[0]=="--template" || args[0]=="--template-close")) filter="Template";
#endif
        if (args.Length!=0 && !find && filter==null) return 1;
        if (filter!=null)
        {
            string folder=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"profile");
            start.EnvironmentVariables["USERPROFILE"]=folder;
            start.EnvironmentVariables["APPDATA"]=Directory.CreateDirectory(Path.Combine(folder,"AppData","Roaming")).FullName;
            start.EnvironmentVariables["LOCALAPPDATA"]=Directory.CreateDirectory(Path.Combine(folder,"AppData","Local")).FullName;
            start.EnvironmentVariables["TEMP"]=start.EnvironmentVariables["TMP"]=folder;
            start.WorkingDirectory=folder;
#if TRACE_TEMPLATE
            if (filter=="Template" || filter=="Range") PrepareTrace(start,filter=="Range");
#endif
        }
        if (find)
        {
            start.FileName=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
                @"Windows Kits\10\bin\10.0.26100.0\x64\vsdiagview.exe");
            var sample=Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "sample.xml");
            using (var stream=new FileStream(sample, FileMode.CreateNew, FileAccess.Write))
            using (var writer=new StreamWriter(stream, new UTF8Encoding(false)))
                writer.Write("<Root _ElementDisplayName='Sample'><Item _ElementDisplayName='Blank'/></Root>");
            start.Arguments="\""+sample+"\"";
        }
        using(var app=Process.Start(start))
        {
            if (!app.WaitForInputIdle(5000)) return 2;
#if TRACE_TEMPLATE
            if (filter=="Range") return CheckRange(app);
#endif
            // The viewer can become idle before it has created MainMenu.
            IntPtr root=IntPtr.Zero, menu=IntPtr.Zero;
            var time=Stopwatch.StartNew();
            while (!app.HasExited && time.ElapsedMilliseconds<3500)
            {
                app.Refresh();
                root=app.MainWindowHandle;
                if (root!=IntPtr.Zero && GetMenuItemCount(menu=GetMenu(root))>0) break;
                System.Threading.Thread.Sleep(50);
            }
            int pid;
            if (menu==IntPtr.Zero || GetWindowThreadProcessId(root,out pid)==0 || pid!=app.Id) return 3;
#if TRACE_TEMPLATE
            if (filter=="Template") return OpenTemplate(app,root,args[0]=="--template-close");
#endif
            uint command=0;
            for (int i=0;i<GetMenuItemCount(menu);i++)
            {
                string parent=Label(menu,i);
                if (filter!=null ? parent.Length==0 : find ? parent!="Edit" :
                    !parent.StartsWith("Help",StringComparison.OrdinalIgnoreCase) && !parent.StartsWith("帮助")) continue;
                var child=GetSubMenu(menu,i);
                for (int j=0;j<GetMenuItemCount(child);j++)
                {
                    string label=Label(child,j);
                    if (filter!=null)
                    {
                        label=label.Split('\t')[0];
                        if (label=="筛选器选项(F)...") label="Filter Options...";
                        if (label=="自定义筛选器(C)...") label="Custom Filters...";
                    }
                    if (filter!=null ? label!=filter : find ? label.Split('\t')[0]!="Find..." :
                        !label.StartsWith("About ",StringComparison.OrdinalIgnoreCase) && !label.StartsWith("关于")) continue;
                    if ((GetMenuState(child,(uint)j,0x400)&3)!=0) return 6;
                    if (command!=0 || GetSubMenu(child,j)!=IntPtr.Zero) return 4;
                    command=GetMenuItemID(child,j);
                }
            }
            if (command==0 || command>=0xffff || GetWindowThreadProcessId(root,out pid)==0 || pid!=app.Id ||
                !PostMessageW(root,0x111,(IntPtr)(int)command,IntPtr.Zero)) return 5;
            if (create && !OpenFilterDialog(app.Id,root,false)) return 7;
            if (addNamespace && !OpenFilterDialog(app.Id,root,true)) return 8;
            app.WaitForExit();
            return app.ExitCode;
        }
    }
}
