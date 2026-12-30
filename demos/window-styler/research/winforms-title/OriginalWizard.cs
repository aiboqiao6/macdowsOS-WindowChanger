using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Security.Cryptography;
using System.Windows.Forms;

// Use only the reviewed form and its page navigation on the private desktop.
// Do not run the bundle entry point, installer buttons or background discovery.
static class OriginalWizard {
    const BindingFlags All = BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.Instance | BindingFlags.Static;
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32")] static extern bool SetPropW(IntPtr h,[MarshalAs(UnmanagedType.LPWStr)] string name,IntPtr value);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,int msg,int w,int l);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,int msg,int w,int l);
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint id);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(IntPtr h,int index,System.Text.StringBuilder name,int bytes,out int size);
    delegate void EventProc(IntPtr hook,uint evt,IntPtr hwnd,int obj,int child,uint thread,uint time);
    [DllImport("user32")] static extern IntPtr SetWinEventHook(uint first,uint last,IntPtr module,EventProc cb,uint pid,uint thread,uint flags);
    [DllImport("user32")] static extern bool UnhookWinEvent(IntPtr hook);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,uint role);
    [DllImport("user32")] static extern IntPtr GetDlgItem(IntPtr h,int id);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string key);
    static StreamWriter log;
    static bool failed, painted, veto;
    static int denied;
    static void Check(bool ok,string name) {
        log.WriteLine((ok?"PASS ":"FAIL ")+name);
        failed |= !ok;
    }
    static bool Ready(Form form) {
        var menu=GetMenu(form.Handle);
        bool panel=(GetWindowLongW(form.Handle,-20)&0x40000)!=0;
        return (GetWindowLongW(form.Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(menu)==(panel?4:2) &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,panel?3:1)==0xefa3 &&
            (!panel || (GetMenuItemID(menu,1)==0xefa1 && GetMenuItemID(menu,2)==0xefa2 &&
                        (GetMenuState(menu,0xefa1,0)&3)!=0 && (GetMenuState(menu,0xefa2,0)&3)!=0));
    }
    static void Tree(Control c,int depth=0) {
        log.WriteLine($"{depth} {c.GetType().Name} {c.Name} visible={c.Visible} handle={c.IsHandleCreated} tab={c.TabStop}");
        foreach(Control child in c.Controls) Tree(child,depth+1);
    }
    static Assembly Load(string path) {
        using var stream=File.OpenRead(path);
        if(Convert.ToHexString(SHA256.HashData(stream))!="2AE88E7EDABB563753F07E4B73955A8E0AA2FDCC71C906D7FDD06E4A6AC4F76E")
            throw new InvalidDataException("Unknown bundle");
        using var reader=new BinaryReader(stream);
        stream.Position=stream.Length-65536;
        var tail=reader.ReadBytes(65536);
        var offset=tail.AsSpan().LastIndexOf(new byte[]{6,0,0,0,0,0,0,0,28,0,0,0});
        if(offset<0) throw new InvalidDataException();
        stream.Position=stream.Length-tail.Length+offset+12;
        reader.ReadString();
        stream.Position+=40;
        Assembly main=null;
        for(int i=0;i<28;i++){
            long pos=reader.ReadInt64(), length=reader.ReadInt64(), compressed=reader.ReadInt64();
            int kind=reader.ReadByte();
            var name=reader.ReadString();
            if(name!="Rectify11Installer.dll" && name!="libmsstyle.dll" && name!="TaskDialog.dll") continue;
            if(compressed!=0 || kind!=1) throw new InvalidDataException(name);
            var next=stream.Position;
            stream.Position=pos;
            using var data=new MemoryStream(reader.ReadBytes(checked((int)length)));
            var loaded=AssemblyLoadContext.Default.LoadFromStream(data);
            if(name=="Rectify11Installer.dll") main=loaded;
            stream.Position=next;
        }
        return main ?? throw new InvalidDataException();
    }
    static void Run(Assembly assembly) {
        Type Local(string name)=>assembly.GetTypes().Single(t=>t.Name==name);
        var resources=Local("Resources");
        foreach(string key in new[]{"Dark","light"})
            File.WriteAllBytes(Path.Combine(Path.GetTempPath(),key+".msstyles"),(byte[])resources.GetProperty(key,All).GetValue(null));
        Local("ThemeUtil").GetMethod("LoadTheme",All).Invoke(null,null);
        var type=Local("FrmWizard");
        using var form=(Form)Activator.CreateInstance(type,true);
        Application.Idle-=(EventHandler)type.GetMethod("Application_Idle",All).CreateDelegate(typeof(EventHandler),form);
        Control Field(string name)=>(Control)type.GetField(name,All).GetValue(form);
        var page=Field("navPane");
        var welcome=page.Controls[0];
        var next=Field("nextButton");
        var cancel=Field("cancelButton");
        var back=Field("navBackButton");
        var parents=new[]{next.Parent,cancel.Parent,back.Parent};
        bool Intact()=>next.Parent==parents[0] && cancel.Parent==parents[1] && back.Parent==parents[2];
        form.Paint+=delegate {
            if(painted || !form.Visible) return;
            painted=true;
            var ready=Ready(form);
            SetPropW(form.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
            Check(ready && welcome.GetType().Name=="WelcomePage","welcome first paint");
            Tree(form);
            form.BeginInvoke(new Action(()=>{
                var navigate=type.GetMethod("Navigate",All);
                var eula=Local("RectifyPages").GetFields(All).Single(f=>f.FieldType.Name=="EulaPage").GetValue(null);
                navigate.Invoke(form,new[]{eula});
                SendMessageW(form.Handle,0x31a,0,0);
                form.Refresh();
                Check(Ready(form) && page.Controls[0]==eula && Intact() && next.Visible && cancel.Visible,"page with footer and theme");
                navigate.Invoke(form,new object[]{welcome});
                form.Refresh();
                Check(Ready(form) && page.Controls[0]==welcome && Intact(),"welcome return");
                if(!Ready(form)) return;
                veto=true;
                foreach(Keys key in new[]{Keys.Home,Keys.Enter,Keys.Escape}) PostMessageW(form.Handle,0x100,(int)key,0);
                SendMessageW(form.Handle,0x112,0xf100,0);
            }));
        };
        // Only the original exit confirmation on this thread may answer.
        // It is reached from the welcome page, with no installer task started.
        int prompts=0;
        // Leave the first modal open for the external SHOW observer.
        using var delay=new System.Windows.Forms.Timer { Interval=350 };
        EventProc confirm=(_,evt,h,obj,child,tid,time)=>{
            if(obj!=0 || child!=0 || GetWindow(h,4)!=form.Handle || page.Controls[0]!=welcome ||
                IsWindowEnabled(form.Handle) || prompts>=2) return;
            var yes=GetDlgItem(h,6);
            var no=GetDlgItem(h,7);
            if(yes==IntPtr.Zero || no==IntPtr.Zero) return;
            bool bound=GetPropW(h,"Macdows.WindowStyler.Adapter.v1").ToInt64()==301;
            Check(prompts==0 ? veto && bound && Ready(form) : !veto && !bound && !Ready(form),
                  prompts==0 ? "owned exit confirmation" : "native confirmation after restore");
            if(prompts++==0) {
                delay.Tick+=(_,_)=>{
                    delay.Stop();
                    if(GetWindow(h,4)==form.Handle && GetDlgItem(h,7)==no) PostMessageW(no,0xf5,0,0);
                };
                delay.Start();
            }else PostMessageW(yes,0xf5,0,0);
        };
        var hook=SetWinEventHook(0x8002,0x8002,IntPtr.Zero,confirm,(uint)Environment.ProcessId,GetCurrentThreadId(),0);
        if(hook==IntPtr.Zero) throw new InvalidOperationException();
        form.FormClosing+=(_,e)=>{
            if(veto){
                veto=false;
                if(e.Cancel) ++denied;
                Check(e.Cancel && Ready(form) && Intact() && form.Enabled,"red veto");
            }else Check(denied==1 && GetMenu(form.Handle)==IntPtr.Zero &&
                (GetWindowLongW(form.Handle,-16)&0xc00000)==0xc00000 && Intact(),"native restore");
        };
        try { Application.Run(form); }
        finally { UnhookWinEvent(hook); GC.KeepAlive(confirm); }
    }
    [STAThread] static int Main(string[] args) {
        var desk=new System.Text.StringBuilder(256);
        if(args.Length!=1 || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desk,512,out _) ||
            !desk.ToString().StartsWith("WindowChanger-StartupTest-")) return 2;
        string work=AppContext.BaseDirectory;
        using var output=new StreamWriter(Path.Combine(work,"original.log")) { AutoFlush=true };
        log=output;
        try {
            var temp=Directory.CreateDirectory(Path.Combine(work,"theme"));
            Environment.SetEnvironmentVariable("TEMP",temp.FullName);
            Environment.SetEnvironmentVariable("TMP",temp.FullName);
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Run(Load(args[0]));
            return failed || denied!=1 ? 1 : 0;
        }catch(Exception ex){log.WriteLine(ex);return 3;}
    }
}
