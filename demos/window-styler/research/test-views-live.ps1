#requires -Version 7.0
# Inspect only an isolated browser with a new profile and a local test page.
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Browser,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [switch]$App,
    [switch]$Maximized,
    [switch]$StatePair,
    [switch]$Detached
)
$ErrorActionPreference = 'Stop'
$bin = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'Release')).Path
$image = (Get-Item -LiteralPath $Browser).FullName
$dir = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
if ($Detached) {
    if ($App -or $Maximized -or $StatePair) { throw 'Detached requires a new, normal browser window.' }
    $log = Join-Path $dir 'desktop.log'
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 35000 --startup-desktop `
        (Get-Command python.exe).Source -B "$PSScriptRoot/views-probe/check-detached.py" $bin $dir $image *> $log
    $status = $LASTEXITCODE
    Get-Content -LiteralPath $log
    if ($status) { throw "Detached caption probe failed ($status)" }
    return
}
$page = Join-Path $dir 'empty.html'
Set-Content -LiteralPath $page -Value '<!doctype html><title>Window Layout Check</title>' -Encoding utf8NoBOM
$url = [Uri]::new($page).AbsoluteUri
if (!$url.StartsWith('file:///')) { throw 'Expected a local test page.' }
$profile = (New-Item -ItemType Directory -Path (Join-Path $dir 'profile')).FullName
$arguments = @(
    ('--user-data-dir="' + $profile + '"'), '--no-first-run', '--no-default-browser-check',
    '--disable-background-networking', '--disable-sync', '--disable-extensions',
    '--disable-background-mode', '--force-renderer-accessibility'
    if ($Maximized) { '--start-maximized' }
    if ($App) { '--app=' + $url } else { '--new-window'; $url }
) -join ' '
$log = Join-Path $dir 'desktop.log'
$mode = if ($StatePair) { '--views-caption-pair' } else { '--views-caption' }
& "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-only --observe-ms 2650 `
    --caption-capabilities "$dir/caps" $mode Views $image $arguments *> $log
$exitCode = $LASTEXITCODE
$events = Get-Content -LiteralPath $log
if ($exitCode -or !($events -match 'exitedAfterClose=1') -or !($events -match '^failures=0;') -or
    ($events -match 'ownedAfterStartup=1|aliveOwned=[1-9]')) { throw "Isolated observation failed. See $log" }
if ($StatePair) {
    & "$PSScriptRoot/read-views-pair.ps1" -Directory $dir -Browser $image -Maximized:$Maximized -App:$App
    return
}
$captions = @(foreach ($file in Get-ChildItem -LiteralPath "$dir/caps" -Filter '*.json') {
    $tree = Get-Content -Raw -LiteralPath $file.FullName | ConvertFrom-Json
    if ($tree.groups -gt 0) { $tree }
})
if ($captions.Count -ne 1 -or $captions[0].groups -ne 1 -or !$captions[0].complete -or
    !$captions[0].buttons.Count) { throw "No unique complete caption. See $dir/caps" }
$tree = $captions[0]
$summary = [ordered]@{
    fileVersion = [Diagnostics.FileVersionInfo]::GetVersionInfo($image).FileVersion
    imageSha256 = (Get-FileHash -LiteralPath $image).Hash
    requestedApp = [bool]$App
    requestedMaximized = [bool]$Maximized
    observed = $tree
    layoutVerified = $false
}
$summary | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$dir/summary.json" -Encoding utf8NoBOM
$tree.buttons | Format-Table
if ($tree.maximized -ne [bool]$Maximized -or ($App -and (!$tree.icons -or !$tree.labels))) {
    throw "Requested presentation was not observed. See $dir/summary.json"
}
