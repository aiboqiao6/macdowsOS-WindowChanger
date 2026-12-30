# Run on the interactive desktop only. Both HWNDs are private test fixtures.
# Stop if capture is unavailable, minimized, clipped or has missing phases.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$QtBin,
    [switch]$OwnedOnly,
    [switch]$FirstExpose,
    [switch]$BeforeOwned
)
$ErrorActionPreference='Stop'
$build=(Resolve-Path -LiteralPath $Build).Path
$release=(Resolve-Path -LiteralPath $Release).Path
$qtBin=(Resolve-Path -LiteralPath $QtBin).Path
$program=Join-Path $build 'Release/QtTitleCapture.exe'
$files=@(Select-String -LiteralPath "$release/adapters.ini" -Pattern '^File=(MacdowsQtInline64-[0-9a-f]+\.dll)$')
if ($files.Count -ne 1) { throw 'Expected one Qt 6 Widgets adapter in this release' }
$adapter=(Resolve-Path -LiteralPath (Join-Path $release $files[0].Matches[0].Groups[1].Value)).Path
$parameters=@($adapter)
if($FirstExpose -and $BeforeOwned){ throw 'Select one capture start point' }
if($FirstExpose){ $parameters+='--first-expose' }
if($OwnedOnly){ $parameters+='--owned-only' }
if($BeforeOwned){ $parameters+='--before-owned' }
$log=Join-Path $build ('qt-stream-'+(Get-Date -Format yyyyMMdd-HHmmssfff)+'.log')
$original=$env:Path
try {
    $env:Path=$qtBin+';'+$original
    Write-Output $log
    ('adapter='+[IO.Path]::GetFileName($adapter)+' sha256='+(Get-FileHash -LiteralPath $adapter).Hash) |
        Set-Content -LiteralPath $log -Encoding utf8
    & $program @parameters 2>&1 | Tee-Object -FilePath $log -Append
    $result=$LASTEXITCODE
} finally { $env:Path=$original }
$lines=Get-Content -LiteralPath $log
if ($FirstExpose -and (!($lines -match '^first exposure role=owned titlePaints=0 bodyPaints=0$') -or
        (!$OwnedOnly -and !($lines -match '^first exposure role=main titlePaints=0 bodyPaints=0$')))) {
    throw "Missing capture before paint. See $log"
}
if ($result -or ($BeforeOwned -and !($lines -match '^owner-only baseline .*dialogVisible=0$')) -or
    !($lines -match '^owned phases=6 .*invalid=0 menu=6 restoredClicks=1 PASS$') -or
    (!$OwnedOnly -and !($lines -match '^main phases=6 .*invalid=0 menu=6 restoredClicks=1 PASS$')) -or
    ($lines -match 'INCONCLUSIVE| ok=0$') -or $lines[-1] -ne 'PASS Qt title frames (WGC, fixture only)') {
    throw "Incomplete window capture ($result). See $log"
}
