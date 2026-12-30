# Test a single Iced contract at a time. No installed application is launched.
param(
    [Parameter(Mandatory)][ValidateSet('Tree','Windows','Commands','System','Winit')][string]$Case,
    [string]$Release,
    [switch]$Win32
)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
$build = Join-Path $root 'out/iced-title'
if ($Case -ne 'Tree') {
    if (!$Release) {throw 'Supply the Release directory with IsolatedDesktopRunner.exe'}
    $runner = (Resolve-Path -LiteralPath (Join-Path $Release 'IsolatedDesktopRunner.exe')).Path
}
$platform = @()
$artifact = $build
if ($Win32) {
    $platform = @('--target', 'i686-pc-windows-msvc')
    $artifact = Join-Path $build 'i686-pc-windows-msvc'
}
& cargo build --locked -j 3 @platform --target-dir $build --manifest-path (Join-Path $PSScriptRoot 'Cargo.toml')
if ($LASTEXITCODE) {throw 'Iced fixture build failed'}
$test = Join-Path $artifact 'debug/iced-title-check.exe'
$run = New-Item -ItemType Directory -Path (Join-Path $build ($Case.ToLowerInvariant()+'-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))
$run.FullName
Push-Location $run.FullName
try {
    if ($Case -eq 'Tree') {
        & $test | Tee-Object tree.log
        if ($LASTEXITCODE -or @(Select-String '^PASS ' tree.log).Count -ne 10) {throw 'Iced tree checks failed'}
        return
    }
    if ($Case -in 'System','Winit') {
        $bin = Split-Path $runner
        $expected = if ($Case -eq 'Winit') { 3 } else { 1 }
        $mode = '--' + $Case.ToLowerInvariant()
        $oldLog = $env:WC_WINIT_LOG
        try {
            $env:WC_WINIT_LOG = Join-Path $run.FullName 'frames.log'
            & $runner --inactive --timeout-ms 20000 --startup-desktop (Join-Path $bin 'InstalledWindowProbe.exe') `
                (Join-Path $bin 'ControllerTestHost.exe') --observe-ms 3100 --restoration-snapshots `
                $Case $test $mode *> desktop.log
            $status = $LASTEXITCODE
        } finally { $env:WC_WINIT_LOG = $oldLog }
        if (Test-Path -LiteralPath 'frames.log') { Get-Content 'frames.log' }
        $rows = @(Select-String '^  class=Window Class .*ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=301 .*originalLayoutReady=1' desktop.log)
        $controls = @(Select-String 'system-menu-layout; known=1 .*originalsVisible=0 originalsEnabled=0' desktop.log)
        if ($status -or $rows.Count -ne $expected -or $controls.Count -ne $expected -or
            !(Select-String "restored=$expected aliveOwned=$expected" desktop.log) -or
            !(Select-String 'child-exit=0; timed-out=0; inactive=1' desktop.log) -or
            ($Case -eq 'Winit' -and !(Select-String '^PASS$' frames.log))) {
            throw "Incomplete $Case system frame check. See $($run.FullName)"
        }
        Write-Output "PASS $Case first show, original controls retired and $expected restored"
        return
    }
    $mode = if ($Case -eq 'Windows') {'--live'} else {'--input'}
    & $runner --inactive --timeout-ms 20000 --startup-desktop $test $mode 2>&1 | Tee-Object desktop.log
    if ($LASTEXITCODE -or !(Select-String 'child-exit=0; timed-out=0; inactive=1' desktop.log)) {
        throw 'Iced isolated window did not exit normally'
    }
    if ($Case -eq 'Windows') {
        Get-Content main.log,child.log
        foreach ($file in 'main.log','child.log') {
            if (@(Select-String '^phase=' $file).Count -ne 4 -or !(Select-String '^PASS renderer transitions' $file)) {
                throw "Incomplete rendering check in $file"
            }
        }
        if (!(Select-String '^PASS child closed independently' main.log)) {throw 'Child lifecycle failed'}
    } else {
        Get-Content commands.log
        if (!(Select-String '^PASS host veto' commands.log) -or !(Select-String '^PASS help, .*unchanged style' commands.log)) {
            throw 'Iced command route failed'
        }
    }
} finally {Pop-Location}
