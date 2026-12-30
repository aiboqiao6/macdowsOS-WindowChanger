#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$QtBin,
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Inventory,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$test = (Resolve-Path -LiteralPath (Join-Path $QtBin 'qmltestrunner.exe')).Path
$runnerPath = (Resolve-Path -LiteralPath $Runner).Path
python -B "$PSScriptRoot/prepare-caption-row.py" $Inventory $OutputDirectory
if ($LASTEXITCODE) { throw 'Could not stage the reviewed local template' }
$out = (Resolve-Path -LiteralPath $OutputDirectory).Path
$log = Join-Path $out 'review.log'
$before = $env:QT_QUICK_BACKEND
try {
    $env:QT_QUICK_BACKEND = 'software'
    & $runnerPath --inactive --timeout-ms 22000 --startup-desktop $test -platform windows -input $out -o "$log,txt" *> "$out/desktop.log"
    $rc = $LASTEXITCODE
} finally { $env:QT_QUICK_BACKEND = $before }
Get-Content -LiteralPath "$out/desktop.log" -Tail 3
$events = Get-Content -LiteralPath $log
$events | Where-Object { $_ -match '^QWARN|^FAIL|^Totals|^PASS|^QFATAL' }
if ($rc -or !(Select-String -LiteralPath "$out/desktop.log" -SimpleMatch 'child-exit=0; timed-out=0; inactive=1') -or
    ($events -match '^QWARN|^QFATAL|^FAIL') -or !($events -match '6 passed, 0 failed, 0 skipped')) {
    throw "Title row check incomplete. See $out"
}
