param([Parameter(Mandatory=$true)][string]$OutputPath)
$ErrorActionPreference = 'Stop'
# Inactive desktop only. Use real USER32 properties with no app-specific hooks.
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Collections.Generic;
public static class RegistrationSample {
    const string Prefix = "Macdows.WindowStyler.";
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    struct Wc {
        public uint style;
        public IntPtr proc;
        public int clsExtra, wndExtra;
        public IntPtr module, icon, cursor, background, menu;
        public string name;
    }
    [DllImport("user32.dll", CharSet=CharSet.Unicode,SetLastError=true)]
    static extern ushort RegisterClass(ref Wc wc);
    [DllImport("user32.dll", CharSet=CharSet.Unicode,SetLastError=true)]
    static extern IntPtr CreateWindowEx(uint ex,string cls,string title,uint style,
        int x,int y,int w,int h,IntPtr owner,IntPtr menu,IntPtr module,IntPtr data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern bool SetProp(IntPtr h,string name,IntPtr value);
    [DllImport("user32.dll")] static extern bool DestroyWindow(IntPtr h);
    static List<IntPtr> windows = new List<IntPtr>();
    static readonly IntPtr DefaultProc = NativeLibrary.GetExport(NativeLibrary.Load("user32.dll"),"DefWindowProcW");
    static IntPtr Make(string cls,bool visible=false) {
        IntPtr module = System.Diagnostics.Process.GetCurrentProcess().MainModule.BaseAddress;
        string name = Prefix + cls;
        var wc = new Wc {name=name,module=module,
            proc=DefaultProc};
        if (RegisterClass(ref wc)==0 && Marshal.GetLastWin32Error()!=1410) throw new System.ComponentModel.Win32Exception();
        var h=CreateWindowEx(0,name,"private-test-title",visible?0x10cf0000u:0u,0,0,360,210,
            IntPtr.Zero,IntPtr.Zero,module,IntPtr.Zero);
        if(h==IntPtr.Zero) throw new System.ComponentModel.Win32Exception();
        windows.Add(h);
        return h;
    }
    static void Set(IntPtr h,string key,IntPtr value) {
        if(value!=IntPtr.Zero && !SetProp(h,Prefix+key,value)) throw new System.ComponentModel.Win32Exception();
    }
    static void Frame(IntPtr owner,int adapter=301,int title=0,int inline=301,int lease=7) {
        IntPtr h=Make("RegistrationSample",true);
        Set(h,"Owner.v1",owner);
        Set(h,"Adapter.v1",(IntPtr)adapter);
        Set(h,"OriginalTitle.v1",(IntPtr)title);
        Set(h,"Inline.v4",(IntPtr)inline);
        Set(h,"OwnerLease.v1",(IntPtr)lease);
    }
    public static void Setup() {
        var controller=Make("Controller.v1");
        var host=Make("VisualHost.v2");
        Set(host,"Host.Parent.v2",controller);
        Frame(host);
        Frame(controller,256,1,0);
        Frame(host,301,2,0);
        Frame(host,301,0,0);
        Frame(host,255);
        Frame(host,296,0,0);
        Frame(host,301,0,301,0);
        Frame(IntPtr.Zero,0,0,0,0);
        Frame(IntPtr.Zero);
        Frame(Make("VisualHost.v2"));
        Frame(Make("Other"));
        var stale=Make("Controller.v1");
        Frame(stale);
        DestroyWindow(stale);
        windows.Remove(stale);
    }
    public static void Cleanup() { windows.Reverse(); foreach(var h in windows) DestroyWindow(h); }
}
"@
try {
    [RegistrationSample]::Setup()
    & "$PSScriptRoot/collect-window-types.ps1" -OutputPath $OutputPath
    $raw = Get-Content -LiteralPath $OutputPath -Raw -Encoding UTF8
    if ($raw -match 'private-test-title|"(Handle|Pid|Lease|Token)"\s*:') { throw 'Unexpected identity fields' }
    $snapshot = $raw | ConvertFrom-Json
    $rows = @($snapshot.Types | Where-Object ClassName -eq 'Macdows.WindowStyler.RegistrationSample')
    if ($rows.Count -ne 1 -or $rows[0].Observations -ne 12) { throw 'Expected one signature with 12 observations' }
    $profiles = @($rows[0].Profiles | Sort-Object Id | ForEach-Object { "$($_.Id)=$($_.Count)" })
    if (($profiles -join ',') -ne '256=1,296=1,301=3') { throw "Unexpected profiles $profiles" }
    $expected = @{bound=2; original=1; registered=4; unmarked=1; unconfirmed=4}
    foreach ($key in $expected.Keys) {
        $actual = ($rows[0].TitleStates | Where-Object State -eq $key).Count
        if ($actual -ne $expected[$key]) { throw "Unexpected $key count $actual" }
    }
    'PASS 12 windows, one signature, 3 verified profiles, 2 bound, 1 original, 4 registered, 1 unmarked, 4 unconfirmed'
} finally {
    [RegistrationSample]::Cleanup()
}
