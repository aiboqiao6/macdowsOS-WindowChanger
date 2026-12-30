using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

// Run only the inventoried XAML window classes, without Program.Main,
// the background rules service, tray registration or startup integration.
internal static class SettingsHost
{
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(IntPtr h,int index,StringBuilder name,int size,out int used);
    [DllImport("advapi32")] static extern int RegOverridePredefKey(IntPtr root,IntPtr key);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32")] static extern int GetMessageW(IntPtr msg,IntPtr h,uint min,uint max);
    [DllImport("user32")] static extern bool TranslateMessage(IntPtr msg);
    [DllImport("user32")] static extern IntPtr DispatchMessageW(IntPtr msg);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    static IntPtr user=new IntPtr(unchecked((int)0x80000001));
    static object Create(Assembly a,string type) => Activator.CreateInstance(a.GetType("MicaForEveryone."+type,true),true);
    static object Get(object obj,string name) => obj.GetType().GetProperty(name,
        BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.Public).GetValue(obj);
    static void Check(bool ok,string what) {
        Console.WriteLine((ok?"PASS ":"FAIL ")+what);
        if(!ok) throw new InvalidOperationException(what);
    }
    static void Call(object obj,string name) =>
        obj.GetType().GetMethod(name,BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.Public,
            null,Type.EmptyTypes,null).Invoke(obj,null);
    static void Set(object obj,string name,object value) {
        var prop=obj.GetType().GetProperty(name,BindingFlags.Instance|BindingFlags.NonPublic|BindingFlags.Public);
        prop.SetValue(obj,prop.PropertyType.IsEnum?Enum.ToObject(prop.PropertyType,value):value);
    }
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,uint command);
    [DllImport("user32")] static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern IntPtr GetSystemMenu(IntPtr h,bool revert);
    static void Untouched(IntPtr h,string name) {
        Console.WriteLine("{0} hwnd={1} style={2:X}",name,h,GetWindowLongW(h,-16));
        var style=GetWindowLongW(h,-16);
        Check(IsWindow(h) && ((style&0xc00000)!=0xc00000 ||
            ((style&0xb0000)==0 && GetSystemMenu(h,false)==IntPtr.Zero)) &&
            GetMenu(h)==IntPtr.Zero && GetPropW(h,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero &&
            GetPropW(h,"Macdows.WindowStyler.Adapter.v1")==IntPtr.Zero,name+" without system commands is left intact");
    }
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int left,top,right,bottom; }
    [StructLayout(LayoutKind.Sequential)] struct Point { public int x,y; }
    [DllImport("user32")] static extern bool ClientToScreen(IntPtr h,ref Point point);
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr h,IntPtr menu,uint item,out Rect rect);
    [DllImport("user32")] static extern bool IsIconic(IntPtr h);
    static void SelectYellow(IntPtr h) {
        SendMessageW(h,0x211,IntPtr.Zero,IntPtr.Zero);
        SendMessageW(h,0x11f,new IntPtr(0x8000efa1L),GetMenu(h));
        SendMessageW(h,0x11f,new IntPtr(0xffff0000L),IntPtr.Zero);
        SendMessageW(h,0x212,IntPtr.Zero,IntPtr.Zero);
    }
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,uint attr,out Rect rect,int bytes);
    [DllImport("user32")] static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint item,uint flags);
    static void Verify(IntPtr h) {
        var menu=GetMenu(h);
        Console.WriteLine("window={0} style={1:X} menu={2} adapter={3}",h,GetWindowLongW(h,-16),GetMenuItemCount(menu),
            GetPropW(h,"Macdows.WindowStyler.Adapter.v1"));
        var edge=new Point();
        Check(GetMenuItemRect(h,menu,0,out var red) && ClientToScreen(h,ref edge) &&
            red.right>red.left && red.bottom<=edge.y,"red in original nonclient row");
        var count=GetMenuItemCount(menu);
        var diag=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
        Check(diag!=0 && GetDpiForWindow(h)>0,"window metrics available");
        Check(DwmGetWindowAttribute(h,9,out var bounds,16)==0,"DWM visible frame");
        var dpi=(int)GetDpiForWindow(h);
        var pitch=(20*dpi+48)/96;
        for(int i=0;i<count-1 && i<3;i++) {
            var x=SendMessageW(h,diag,new IntPtr(16),new IntPtr(i)).ToInt32();
            var y=SendMessageW(h,diag,new IntPtr(17),new IntPtr(i)).ToInt32();
            Console.WriteLine("slot={0} visibleX={1} y={2} dpi={3}",i,x-bounds.left,y-bounds.top,dpi);
            Check(GetMenuItemRect(h,menu,(uint)i,out var r) && r.left<=x && x<r.right && r.top<=y && y<r.bottom &&
                r.top==red.top && Math.Abs(x-bounds.left-((8*dpi+48)/96+i*pitch+pitch/2))<=1,"physical leading slot");
        }
        Check(IsWindowVisible(h) && GetPropW(h,"Macdows.WindowStyler.AttachTiming.v1").ToInt64()==1 &&
            GetPropW(h,"Macdows.WindowStyler.Inline.v4").ToInt64()==301 &&
            (GetWindowLongW(h,-16)&0xc00000)==0x800000 && count==4 &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa1 &&
            GetMenuItemID(menu,2)==0xefa2 && (GetMenuState(menu,0xefa2,0)&3)!=0 &&
            GetMenuItemID(menu,3)==0xefa3,"system caption retired with disabled zoom and original title");
    }
    static int Run() {
        var asm=Assembly.Load("MicaForEveryone");
        var app=Create(asm,"App");
        Console.WriteLine("XAML application initialized");
        // Keep the original tray view and style but skip MainWindow.Activate,
        // which would register a real notification icon with Explorer.
        var trayView=Create(Assembly.Load("MicaForEveryone.UI"),"UI.TrayIconView");
        var services=(IServiceProvider)asm.GetType("MicaForEveryone.Program").GetProperty("Container",
            BindingFlags.Static|BindingFlags.Public|BindingFlags.NonPublic).GetValue(null);
        Set(trayView,"ViewModel",services.GetService(Assembly.Load("MicaForEveryone.Core")
            .GetType("MicaForEveryone.Core.Ui.ViewModels.ITrayIconViewModel",true)));
        var tray=Activator.CreateInstance(asm.GetType("MicaForEveryone.Xaml.XamlWindow",true),trayView);
        Set(tray,"Style",0x80880000u);
        Call(tray,"Activate");
        var trayHandle=(IntPtr)Get(tray,"Handle");
        Untouched(trayHandle,"tray host");
        var window=Create(asm,"Views.SettingsWindow");
        Console.WriteLine("settings constructed");
        window.GetType().GetMethod("Activate").Invoke(window,null);
        var h=(IntPtr)Get(window,"Handle");
        Verify(h);
        SendMessageW(h,0x31a,IntPtr.Zero,IntPtr.Zero);
        Verify(h);
        var settingsView=Get(window,"View");
        var lookup=settingsView.GetType().GetMethod("FindName");
        var rules=lookup.Invoke(settingsView,new object[]{"RulesAppBarButton"});
        var label=lookup.Invoke(settingsView,new object[]{"SettingsTitle"});
        Check(rules!=null && label!=null,"original settings header loaded");
        SelectYellow(h);
        var dialog=Create(asm,"Views.ContentDialog");
        var service=Activator.CreateInstance(asm.GetType("MicaForEveryone.Services.DialogService",true),new object[]{null});
        service.GetType().GetMethod("ShowDialog",BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic)
            .Invoke(service,new object[]{window,dialog});
        var child=(IntPtr)Get(dialog,"Handle");
        Check(IsWindowVisible(child) && GetWindow(child,4)==h && !IsWindowEnabled(h),"owned dialog shown and owner disabled");
        var view=Get(dialog,"View");
        var find=view.GetType().GetMethod("FindName");
        var primary=find.Invoke(view,new object[]{"PrimaryButton"});
        var secondary=find.Invoke(view,new object[]{"SecondaryButton"});
        Untouched(child,"content dialog");
        SendMessageW(child,0x31a,IntPtr.Zero,IntPtr.Zero);
        Untouched(child,"dialog after theme");
        Check(primary!=null && secondary!=null && (bool)Get(primary,"IsEnabled") &&
            primary==find.Invoke(view,new object[]{"PrimaryButton"}) &&
            secondary==find.Invoke(view,new object[]{"SecondaryButton"}),"body actions retained across theme change");
        var vm=Get(dialog,"ViewModel");
        var primaryCommand=Get(vm,"PrimaryCommand");
        ((System.Windows.Input.ICommand)primaryCommand).Execute(Get(vm,"PrimaryCommandParameter"));
        Call(dialog,"Dispose");
        Check(!IsWindow(child) && IsWindowEnabled(h),"primary action closed dialog and restored owner");
        Verify(h);
        SendMessageW(h,0x111,new IntPtr(0xefa1),IntPtr.Zero);
        Check(!IsIconic(h) && rules==lookup.Invoke(settingsView,new object[]{"RulesAppBarButton"}) &&
            label==lookup.Invoke(settingsView,new object[]{"SettingsTitle"}),"stale minimize rejected and original header retained");
        SelectYellow(h);
        SendMessageW(h,0x111,new IntPtr(0xefa1),IntPtr.Zero);
        Check(IsIconic(h),"new minimize accepted");
        SendMessageW(h,0x112,new IntPtr(0xf120),IntPtr.Zero);
        Check(!IsIconic(h),"settings restored");
        Verify(h);
        Untouched(trayHandle,"tray after dialog");
        var msg=Marshal.AllocHGlobal(128);
        try {
            while(IsWindowVisible(h) && GetMessageW(msg,IntPtr.Zero,0,0)>0) {
                TranslateMessage(msg);
                DispatchMessageW(msg);
            }
        } finally {Marshal.FreeHGlobal(msg);}
        GC.KeepAlive(tray);
        GC.KeepAlive(window);
        GC.KeepAlive(app);
        return 0;
    }
    [STAThread] static int Main(string[] args) {
        var desk=new StringBuilder(256);
        if(args.Length!=2 || !Guid.TryParseExact(args[1],"N",out _) ||
            !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desk,512,out _) ||
            !desk.ToString().StartsWith("WindowChanger-StartupTest-installed-")) return 2;
        using var log=new StreamWriter(args[0],false){AutoFlush=true};
        Console.SetOut(log);
        using var key=Registry.CurrentUser.CreateSubKey("Software\\WindowChangerFixture-"+args[1],RegistryKeyPermissionCheck.ReadWriteSubTree,RegistryOptions.Volatile);
        using var settings=key.CreateSubKey(@"Software\MicaForEveryone",RegistryKeyPermissionCheck.ReadWriteSubTree,RegistryOptions.Volatile);
        if(RegOverridePredefKey(user,key.Handle.DangerousGetHandle())!=0) return 3;
        try { return Run(); }
        catch(Exception ex) { Console.WriteLine(ex); return 1; }
        finally { RegOverridePredefKey(user,IntPtr.Zero); }
    }
}
