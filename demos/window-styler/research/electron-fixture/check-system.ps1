# Run in a VS x64 developer shell, using a separate Electron test runtime.
param([Parameter(Mandatory)][string]$Electron,
      [string]$Build='out/vs-x64',
      [ValidateSet('tool','inspect','positive','options','negative','handoff','controller')][string[]]$Cases =
          @('positive','options','negative','handoff','controller'))
$ErrorActionPreference = 'Stop'
$kit = (Resolve-Path -LiteralPath $Electron).Path
$base = Split-Path (Split-Path $PSScriptRoot)
$release = Join-Path $base "$Build/Release"
$runner = Join-Path $release 'IsolatedDesktopRunner.exe'
$out = [IO.Directory]::CreateDirectory((Join-Path $base 'out/electron05')).FullName
if (@($Cases | Where-Object { $_ -ne 'controller' }).Count) {
    $dll = @(Get-Content (Join-Path $base "$Build/runtime-Release.txt") | Where-Object {$_ -like 'MacdowsMenuInline-8-*.dll'})
    if ($dll.Count -ne 1) { throw 'Expected exactly one native menu adapter' }
    Copy-Item -LiteralPath (Join-Path $release $dll[0]) -Destination "$out/frame-menu.dll"
    & cl.exe /nologo /std:c++20 /MD /EHsc /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 /DUNICODE /D_UNICODE /DNOMINMAX /LD "/Fo:$out/system-frame.obj" "$PSScriptRoot/system-frame.cpp" /link user32.lib "/IMPLIB:$out/system-frame.lib" "/OUT:$out/system-frame.node"
    if ($LASTEXITCODE) { throw 'Node-API fixture build failed' }
}
foreach ($name in $Cases) {
    $log = Join-Path $out "frame-$name.log"
    $data = Join-Path $out "frame-$name.jsonl"
    $launch = @('--inactive','--timeout-ms','28000','--startup-desktop')
    if ($name -eq 'controller') {
        $launch += @("$release/InstalledWindowProbe.exe","$release/ControllerTestHost.exe",
            '--observe-ms','5800','--restoration-snapshots','--require-pre-show','electron-system',
            $kit,('"'+$PSScriptRoot+'\system-controller.cjs"'))
    } else {
        $launch += @($kit,"$PSScriptRoot/system-frame.cjs","--mode=$name")
    }
    & $runner @launch *> $log
    if ($LASTEXITCODE) { throw "Failed $name, see $log and $data" }
    if ($name -eq 'controller') {
        $ok = @(Select-String -LiteralPath $log -Pattern 'class=Chrome_WidgetWin_1 .*eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=301 .*moduleOriginVerified=1')
        if ($ok.Count -ne 3 -or !(Select-String -LiteralPath $log -SimpleMatch 'restored=3 aliveOwned=3') -or
            !(Select-String -LiteralPath $data -SimpleMatch '["ready"]')) {throw "Missing first show or restoration, see $log"}
    } elseif ((Get-Content -LiteralPath $data -Tail 1) -ne '["pass"]') {
        throw "Incomplete case, see $data"
    }
    Write-Output "PASS $name"
}
