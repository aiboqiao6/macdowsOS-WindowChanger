# Isolated, non-interactive capture of the same anonymous control styles
# recorded by collect-panel-layouts.py. Does not load any applet.
param([Parameter(Mandatory)][string]$Layouts, [Parameter(Mandatory)][string]$Snapshot, [switch]$CommandSheets)
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class PanelCaptureSample
{
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    struct Context {
        public uint size, flags;
        public string source;
        public ushort arch, lang;
        public IntPtr directory, resource, app, module;
    }
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] static extern IntPtr CreateActCtx(ref Context ctx);
    [DllImport("kernel32.dll")] static extern bool ActivateActCtx(IntPtr handle,out UIntPtr cookie);
    [DllImport("kernel32.dll")] public static extern bool DeactivateActCtx(uint flags,UIntPtr cookie);
    [DllImport("kernel32.dll")] static extern void ReleaseActCtx(IntPtr handle);
    static IntPtr active;
    public static UIntPtr Activate(string manifest) {
        var ctx = new Context {size=(uint)Marshal.SizeOf<Context>(),source=manifest};
        var handle = CreateActCtx(ref ctx);
        if (handle == new IntPtr(-1)) throw new Exception("create controls context");
        try {
            if (!ActivateActCtx(handle,out var cookie)) throw new Exception("activate controls context");
            active=handle;
            return cookie;
        } catch {ReleaseActCtx(handle); throw;}
    }
    public static void Finish(UIntPtr cookie) {
        if (!DeactivateActCtx(0,cookie)) throw new Exception("deactivate context");
        ReleaseActCtx(active);
    }
    [DllImport("comctl32.dll")] public static extern void InitCommonControls();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    static extern IntPtr CreateWindowEx(uint ex, string cls, string title, uint style,
        int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr param);
    [DllImport("user32.dll")] public static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr CreateMenu();
    [DllImport("user32.dll")] static extern bool SetMenu(IntPtr root, IntPtr menu);
    public static IntPtr Create(bool resize, bool menu)
    {
        return CreateFrame(resize ? 0xCF0048u : 0xCB0048u,0,menu);
    }
    public static IntPtr CreateFrame(uint style, uint ex, bool menu)
    {
        var h=CreateWindowEx(0x10000 | ex, "#32770", "", style,
            0,0,400,300,IntPtr.Zero,IntPtr.Zero,IntPtr.Zero,IntPtr.Zero);
        if (h==IntPtr.Zero || (menu && !SetMenu(h,CreateMenu()))) throw new Exception("create panel");
        return h;
    }
    public static void Add(IntPtr h, string kind, uint style)
    {
        switch(kind) {
            case "syslink": case "systabcontrol32": case "msctls_trackbar32":
            case "static": case "button": case "combobox": case "syslistview32":
            case "systreeview32": case "listbox": case "edit": break;
            default: throw new ArgumentException(kind);
        }
        if ((style & 0xC0000000u)!=0x40000000u ||
            CreateWindowEx(0,kind,kind=="syslink" ? "<a>Sample</a>" : "",style,0,0,80,20,h,IntPtr.Zero,IntPtr.Zero,IntPtr.Zero)==IntPtr.Zero)
            throw new Exception("create child " + kind);
    }
}
"@
$data=Get-Content -LiteralPath $Layouts -Raw | ConvertFrom-Json -AsHashtable
$windows=[Collections.Generic.List[IntPtr]]::new()
$cookie=$null
try {
    if ($CommandSheets) { $cookie=[PanelCaptureSample]::Activate((Resolve-Path "$PSScriptRoot/../app.manifest").Path) }
    [PanelCaptureSample]::InitCommonControls()
    $items=@($data.layouts.Values | Where-Object panelControls)
    if (!$items.Count) {throw 'No panel templates'}
    foreach ($item in $items) {
        if ($CommandSheets) {
            $edge=if ($item.style -band 0x80) {1} else {0}
            $h=[PanelCaptureSample]::CreateFrame($item.style,($item.exStyle -bor $edge),$false)
        } else {
            $h=[PanelCaptureSample]::Create([bool]($item.style -band 0x40000),$false)
        }
        $windows.Add($h)
        foreach ($pair in $item.panelControls) { [PanelCaptureSample]::Add($h,$pair[0],$pair[1]) }
    }
    foreach ($menu in $false,$true) {
        if ($CommandSheets) {
            $h=[PanelCaptureSample]::CreateFrame(0x80CF00C8u,1,$menu)
            $windows.Add($h)
            [PanelCaptureSample]::Add($h,'syslistview32',0x50010005)
            if (!$menu) { [PanelCaptureSample]::Add($h,'edit',0x50010004) }
            continue
        }
        $h=[PanelCaptureSample]::Create($true,$menu)
        $windows.Add($h)
        [PanelCaptureSample]::Add($h,'static',0x50020000)
        if (!$menu) { [PanelCaptureSample]::Add($h,'edit',0x50010000) }
    }
    & "$PSScriptRoot/collect-window-types.ps1" -OutputPath $Snapshot -IncludeHiddenForImage (Get-Process -Id $PID).Path
} finally {
    foreach ($h in $windows) { [void][PanelCaptureSample]::DestroyWindow($h) }
    if ($cookie) { [PanelCaptureSample]::Finish($cookie) }
}

$mode=if ($CommandSheets) {'commands'} else {'options'}
python -B "$PSScriptRoot/verify-panel-capture.py" $Snapshot $mode
if ($LASTEXITCODE) {throw 'Panel classification failed'}
