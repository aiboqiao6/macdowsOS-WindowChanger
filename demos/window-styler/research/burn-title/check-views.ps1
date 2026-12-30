param([ValidateSet('ErrorDialog','SourceResolutionDialog','SetupWindow')][string[]]$Roles=@('ErrorDialog','SourceResolutionDialog','SetupWindow'))
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/../.."
try {
    & python "$PSScriptRoot/stage-views.py"
    if ($LASTEXITCODE) { throw 'SDK view dependencies' }
    $dir=(Resolve-Path out/burn-views1).Path
    $bin=(Resolve-Path out/title-layout-wpf-Win32/Release).Path
    $fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $refs='WindowsBase','PresentationFramework','PresentationCore' | ForEach-Object { "/reference:$fx/WPF/$_.dll" }
    & "$fx/csc.exe" /nologo /target:winexe /platform:x86 /reference:System.Xaml.dll @refs "/out:$dir/BurnView.exe" (Resolve-Path research/burn-title/BurnView.cs).Path
    if ($LASTEXITCODE) { throw 'compile' }
    foreach($role in $Roles) {
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 3200 --require-layout-paint --restoration-snapshots StockFrame "$dir/BurnView.exe" $role *> "$dir/$role-probe.log"
        $result=$LASTEXITCODE
        Get-Content "$dir/$role.log" -TotalCount 6
        Get-Content "$dir/$role-probe.log" | Select-String 'eligible=1|failures=|exitedAfterClose=|isolated-desktop-end'
        if ($result) { throw $role }
    }
} finally { Pop-Location }
