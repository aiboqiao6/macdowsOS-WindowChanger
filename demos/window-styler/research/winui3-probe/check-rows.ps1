param([Parameter(Mandatory)][string]$Release, [switch]$MixedActions, [switch]$Runtime18)
$ErrorActionPreference = 'Stop'
$release = (Resolve-Path -LiteralPath $Release).Path
$root = Split-Path (Split-Path $PSScriptRoot)
$scenario = if ($MixedActions) { 'mixed' } else { 'custom' }
$log = if ($MixedActions) { 'mixed-actions.log' } else { 'custom-rows.log' }
$run = New-Item -ItemType Directory -Path (Join-Path $root ("out/$scenario-rows-" + (Get-Date -Format 'yyyyMMdd-HHmmss')))
$mode = @('--unmarked','--row-change')
$previous = $env:MACDOWS_WINUI3_FIXTURE_DLL
Push-Location -LiteralPath $run.FullName
try {
    if ($MixedActions) { $mode += '--mixed-actions' }
    else {
        $mode += '--custom-controls'
        $adapter = @(Get-Content "$release/adapters.ini" | Where-Object { $_ -match '^File=MacdowsWinUI3Inline-[a-f0-9]+\.dll$' })
        if ($adapter.Count -ne 1) { throw 'Expected one WinUI adapter' }
        $env:MACDOWS_WINUI3_FIXTURE_DLL = (Resolve-Path (Join-Path $release $adapter[0].Substring(5))).Path
    }
    if ($Runtime18) { $mode += '--runtime18' }
    $run.FullName
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 12000 --startup-desktop "$release/WinUI3InlineTarget.exe" @mode *> desktop.log
    $status = $LASTEXITCODE
    Get-Content desktop.log
    $lines = @(Get-Content $log)
    $lines
    if ($status -or $lines[-1] -ne "PASS $scenario rows lifecycle" -or $lines -match '^FAIL ') {
        throw "WinUI $scenario row check failed ($status)"
    }
} finally {
    $env:MACDOWS_WINUI3_FIXTURE_DLL = $previous
    Pop-Location
}
