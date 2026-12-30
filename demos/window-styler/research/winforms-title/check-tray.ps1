param([ValidateSet("x64","x86")][string]$Arch="x64",[switch]$Summary)
$ErrorActionPreference="Stop"
Push-Location (Join-Path $PSScriptRoot "../..")
try {
    $build=if($Arch -eq "x64"){"../../out/title-layout-current-x64"}else{"out/title-layout-wpf-Win32"}
    $bin=(Resolve-Path "$build/Release").Path
    $role=if($Summary){"summary"}else{"diagnostics"}
    $out=(New-Item -ItemType Directory ("out/tray-$role-"+$Arch+"-"+(Get-Date -Format "yyyyMMdd-HHmmssfff"))).FullName
    $out
    $fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $refs="WindowsBase","PresentationCore","PresentationFramework" | ForEach-Object {"/reference:$fx/WPF/$_.dll"}
    & "$fx/csc.exe" /nologo /target:winexe "/platform:$Arch" "/out:$out/TrayDiagnostics.exe" /reference:System.Xaml.dll @refs (Resolve-Path research/winforms-title/TrayDiagnostics.cs).Path
    if($LASTEXITCODE){throw "Compile failed"}
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 2300 --require-layout-paint --restoration-snapshots TrayDialog "$out/TrayDiagnostics.exe" $role *> "$out/desktop.log"
    $rc=$LASTEXITCODE
    Select-String -Path "$out/desktop.log" -Pattern 'eligible=1|restored=|exitedAfterClose|failures=|child-exit=' | ForEach-Object {$_.Line}
    Get-Content "$out/dialog.log" -TotalCount 9
    if($rc -or !(Select-String -Path "$out/dialog.log" -Pattern '^restored=True$') -or
        !(Select-String -Path "$out/desktop.log" -Pattern 'ownedAtShowNotification=1 .*fixtureFirstPaint=2 .*adapter=258 .*originalLayoutReady=1')){throw "Dialog check failed"}
} finally {Pop-Location}

