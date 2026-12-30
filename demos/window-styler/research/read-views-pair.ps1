#requires -Version 7.0
# Analyze only the three saved snapshots. This script never starts a browser.
param(
    [Parameter(Mandatory)][string]$Directory,
    [Parameter(Mandatory)][string]$Browser,
    [switch]$App,
    [switch]$Maximized
)
$ErrorActionPreference = 'Stop'
$dir = (Resolve-Path -LiteralPath $Directory).Path
$image = (Get-Item -LiteralPath $Browser).FullName
$events = Get-Content -LiteralPath "$dir/desktop.log"
if (!($events -match 'exitedAfterClose=1') -or !($events -match '^failures=0;') -or
    ($events -match 'ownedAfterStartup=1|aliveOwned=[1-9]')) { throw 'Unverified isolated launch' }
$records = @($events -match '^framework-state pid=')
if ($records.Count -ne 3) { throw 'Expected three states' }
$index = 0
$states = if ($Maximized) { 'maximized','normal','returned' } else { 'normal','maximized','returned' }
$areaDifferences = @()
if (!($events -match 'framework-pair compared=1 restored=1')) { throw 'Window state pair was incomplete' }
$snapshots = [ordered]@{}
$fileName = $null
foreach ($state in $states) {
    $files = @(Get-ChildItem -LiteralPath "$dir/caps/$state" -Filter '*.json')
    if ($files.Count -ne 1 -or ($fileName -and $fileName -ne $files[0].Name)) {
        throw "Expected one unchanged process and window in $state"
    }
    $fileName = $files[0].Name
    $t = Get-Content -LiteralPath $files[0].FullName -Raw | ConvertFrom-Json
    $zoomed = $state -eq 'maximized' -or ($state -eq 'returned' -and $Maximized)
    if ($records[$index++] -notmatch '^framework-state pid=(\d+) hwnd=([a-fA-F0-9]+) zoomed=([01]) ' -or
        $Matches[1] -ne [string]$t.pid -or $Matches[3] -ne [string][int]$zoomed -or
        $fileName -ne ('{0}-{1}.json' -f $t.pid,[Convert]::ToUInt64($Matches[2],16))) {
        throw "Process, handle or state changed in $state"
    }
    if (!$t.complete -or $t.groups -ne 1 -or $t.maximized -ne $zoomed -or
        ($App -and (!$t.icons -or !$t.labels)) -or $t.buttons.Count -ne 4 -or
        (($t.buttons.role | Sort-Object) -join ',') -ne 'close,maximize,minimize,restore') {
        throw "Incomplete or ambiguous caption in $state"
    }
    $ids = @($t.buttons | ForEach-Object { $_.runtimeId -join ',' })
    if ($ids -contains '' -or @($ids | Select-Object -Unique).Count -ne 4) {
        throw "No distinct runtime identifiers for $state"
    }
    foreach ($button in $t.buttons) {
        $show = $button.role -ne $(if ($zoomed) { 'maximize' } else { 'restore' })
        # UIA can report the last nonempty bounds after a state change.
        # Report this independently. Never infer the active role from area.
        if ($button.hasArea -ne $show) { $areaDifferences += "$state/$($button.role)" }
        if ($null -eq $button.hasArea -or $null -eq $button.enabled -or $null -eq $button.invoke -or
            $null -eq $button.focusable -or $null -eq $button.offscreen) {
            throw "Unexpected presentation for $($button.role) in $state"
        }
    }
    $snapshots[$state] = $t
}
$roles = foreach ($role in 'close','minimize','maximize','restore') {
    $items = foreach ($snapshot in $snapshots.Values) {
        $snapshot.buttons | Where-Object role -eq $role
    }
    $ids = @($items | ForEach-Object { $_.runtimeId -join ',' } | Select-Object -Unique)
    [ordered]@{ role=$role; identities=$ids.Count; hasArea=$items.hasArea; enabled=$items.enabled;
                invoke=$items.invoke; focusable=$items.focusable; offscreen=$items.offscreen }
}
[ordered]@{
    fileVersion = [Diagnostics.FileVersionInfo]::GetVersionInfo($image).FileVersion
    imageSha256 = (Get-FileHash -LiteralPath $image).Hash
    requestedApp = [bool]$App
    requestedMaximized = [bool]$Maximized
    areaDifferences = $areaDifferences
    window = $fileName
    order = @($snapshots.Keys)
    roles = $roles
    observed = $snapshots
    layoutVerified = $false
} | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath "$dir/summary.json" -Encoding utf8NoBOM
$roles | ForEach-Object { [pscustomobject]$_ } | Format-Table
