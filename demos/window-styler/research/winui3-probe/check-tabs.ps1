param([Parameter(Mandatory)][string]$Release, [switch]$Runtime18, [switch]$Owned, [switch]$Rebuild, [switch]$DragState, [string]$AdapterDirectory)
$ErrorActionPreference = 'Stop'
$release = (Resolve-Path -LiteralPath $Release).Path
if (!$AdapterDirectory) { $AdapterDirectory = $release }
$adapter = @(Get-Content (Join-Path $AdapterDirectory 'adapters.ini') |
    Where-Object { $_ -match '^File=MacdowsWinUI3Inline-[a-f0-9]+\.dll$' })
if ($adapter.Count -ne 1) { throw 'Expected one WinUI adapter' }
$dll = (Resolve-Path -LiteralPath (Join-Path $AdapterDirectory $adapter[0].Substring(5))).Path
$root = Split-Path (Split-Path $PSScriptRoot)
$mode = @('--unmarked','--tab-title')
if ($DragState -and $Rebuild) { throw 'Use separate drag-state and template rebuild checks' }
if ($DragState) { $mode += '--tab-drag-state' }
if ($Rebuild) { $mode += '--rebuild-tabs' }
if ($Owned) { $mode += '--owned-tabs' }
if ($Runtime18) { $mode += '--runtime18' }
$run = New-Item -ItemType Directory -Path (Join-Path $root ('out/tab-title-' + (Get-Date -Format 'yyyyMMdd-HHmmssfff')))
$previous = $env:MACDOWS_WINUI3_FIXTURE_DLL
Push-Location -LiteralPath $run.FullName
try {
    $env:MACDOWS_WINUI3_FIXTURE_DLL = $dll
    $run.FullName
    $dll
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop "$release/WinUI3InlineTarget.exe" @mode *> desktop.log
    $status = $LASTEXITCODE
    $desktop = @(Get-Content desktop.log)
    $desktop
    $lines = @(Get-Content tabs.log)
    $lines
    if ($status -or !($desktop -match 'child-exit=0; timed-out=0; inactive=1') -or
        $lines -match '^(FAIL |error)' -or $lines -notcontains 'watch=1' -or
        $lines -notcontains 'attach=0' -or $lines -notcontains 'PASS TabView lifecycle' -or
        ($DragState -and $lines -notcontains 'PASS detach after drag recovery') -or
        ($Rebuild -and $lines -notcontains 'PASS detach from rebuilt template') -or
        ($Owned -and $lines -notcontains 'PASS owner command after closing selected editor') -or
        $lines[-1] -ne 'returned') { throw "WinUI TabView check failed ($status)" }
} finally {
    $env:MACDOWS_WINUI3_FIXTURE_DLL = $previous
    Pop-Location
}
