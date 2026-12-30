param([Parameter(Mandatory=$true)][string]$OutputPath, [switch]$CommonTabs)
$ErrorActionPreference = 'Stop'
# Run on an inactive desktop with IsolatedDesktopRunner. Compare identical class trees
# with different flags, menu ownership and common-control roles.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class SheetSample {
    [DllImport("comctl32.dll")] public static extern void InitCommonControls();
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr CreateWindowEx(uint ex, string cls, string title, uint style,
        int x, int y, int w, int h, IntPtr owner, IntPtr menu, IntPtr module, IntPtr data);
    [DllImport("user32.dll")] public static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr CreateMenu();
    static IntPtr Make(string cls, uint style, IntPtr parent, IntPtr menu, uint ex = 0) {
        var h = CreateWindowEx(ex, cls, "", style, 0, 0, 320, 180, parent, menu, IntPtr.Zero, IntPtr.Zero);
        if (h == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        return h;
    }
    public static IntPtr TabFrame(int variant) {
        var root = Make("#32770", 0x90c80000u, IntPtr.Zero,
                        variant == 1 ? CreateMenu() : IntPtr.Zero, 0x10000u);
        Make("#32770", variant == 2 ? 0x50000000u : 0x50000400u, root, IntPtr.Zero);
        Make("SysTabControl32", variant == 3 ? 0x50002000u : 0x50000000u, root,
             new IntPtr(variant == 4 ? 123 : 0x3020));
        Make("Button", 0x50000001u, root, new IntPtr(1));
        Make("Button", 0x50000000u, root, new IntPtr(variant == 5 ? 9 : 2));
        return root;
    }
    public static IntPtr Frame(bool modal, bool menu) {
        var root = Make("#32770", 0x90c80000u | (modal ? 0x80u : 0u), IntPtr.Zero,
                        menu ? CreateMenu() : IntPtr.Zero);
        foreach (var name in new [] {"#32770","SysTabControl32","Button"})
            Make(name, 0x50000000u, root, IntPtr.Zero);
        return root;
    }
}
'@
[SheetSample]::InitCommonControls()
$frames = @()
try {
    if ($CommonTabs) {
        foreach ($variant in 0..5) { $frames += [SheetSample]::TabFrame($variant) }
    } else {
        $frames += [SheetSample]::Frame($true, $false)
        $frames += [SheetSample]::Frame($false, $false)
        $frames += [SheetSample]::Frame($true, $true)
    }
    & "$PSScriptRoot/collect-window-types.ps1" -OutputPath $OutputPath
    $snapshot = Get-Content -LiteralPath $OutputPath -Raw -Encoding UTF8 | ConvertFrom-Json
    $rows = @($snapshot.Types | Where-Object { $_.ClassName -eq '#32770' -and
        $_.ChildPaths -contains 'SysTabControl32' -and $_.ChildPaths -contains 'Button' -and
        $_.ChildPaths -contains '#32770' })
    if ($CommonTabs) {
        if ($rows.Count -ne 2 -or ($rows | Where-Object CommonTabSheet).Observations -ne 1 -or
            ($rows | Where-Object { $_.CommonTabSheet -eq $false }).Observations -ne 5 -or
            ($rows | Where-Object FixedPopupDialog)) { throw 'Unexpected common sheet classification' }
        Write-Output 'PASS one common sheet, excluded menu, page, owner draw, tab ID and cancel ID'
        return
    }
    if ($rows.Count -ne 2 -or ($rows | Where-Object FixedPopupDialog).Observations -ne 1 -or
        ($rows | Where-Object { $_.FixedPopupDialog -eq $false }).Observations -ne 2) {
        throw 'Expected one fixed sheet and two excluded frames'
    }
    Write-Output 'PASS fixed popup, nonmodal and menu-bearing sheets'
} finally {
    foreach ($frame in $frames) { [void][SheetSample]::DestroyWindow($frame) }
}
