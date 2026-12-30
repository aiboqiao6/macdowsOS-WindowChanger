#requires -Version 7.5
# Examine local managed form metadata without starting a target or loading its assemblies.
param([Parameter(Mandatory)][string]$Folder, [string]$Reuse)
$ErrorActionPreference = 'Stop'
$Folder = (Resolve-Path -LiteralPath $Folder).Path
$inventory = Get-Content -LiteralPath (Join-Path $Folder 'managed-titles.json') -Raw | ConvertFrom-Json -DateKind String
if (!('WindowChanger.Inventory.FormsLayout' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'winforms-title/ReadTitleLayout.cs')
}
$groups = @{}
$previous = @{}
if ($Reuse) {
    $cache = Get-Content -LiteralPath $Reuse -Raw | ConvertFrom-Json -DateKind String -AsHashtable
    if ($inventory.capturedAt -ne $cache.inventoryTime) {throw 'Mixed inventories'}
    foreach ($record in $cache.records) { $previous[$record.sha256] = $record.forms }
}
foreach ($entry in $inventory.records) {
    if (!$entry.metadata.windowBaseCounts.'System.Windows.Forms.Form') {continue}
    $file = Get-Item -LiteralPath $entry.path
    if ($file.FullName -notmatch '^[A-Za-z]:\\' -or $file.PSDrive.DisplayRoot -or
        [IO.DriveInfo]::new($file.FullName.Substring(0,1)).DriveType -ne 'Fixed' -or
        ($file.Attributes -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Offline))) {
        throw 'Expected an ordinary local file'
    }
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    if (!$groups.ContainsKey($hash)) {
        if ($previous.ContainsKey($hash)) { $forms = $previous[$hash] }
        else { $forms = [WindowChanger.Inventory.FormsLayout]::Inspect($file.FullName) }
        if ($forms.Count -ne $entry.metadata.windowBaseCounts.'System.Windows.Forms.Form') {
            throw 'Form count changed since inventory'
        }
        $groups[$hash] = [ordered]@{sha256=$hash; files=@(); forms=$forms}
    }
    $groups[$hash].files += $file.FullName
}
$targets = @($groups.Values | Sort-Object sha256)
$all = @($targets | ForEach-Object { $_.forms })
$summary = [ordered]@{
    files = @($targets | ForEach-Object { $_.files }).Count
    assemblies = $targets.Count
    reused = @($targets | Where-Object { $previous.ContainsKey($_.sha256) }).Count
    forms = $all.Count
    borderlessCandidates = @($all | Where-Object { $_.Borders -contains 0 }).Count
    disabledSystemBox = @($all | Where-Object { $_.ControlBoxes -contains 0 }).Count
    unsupportedMethods = ($all | ForEach-Object { $_.UnsupportedMethods } | Measure-Object -Sum).Sum
    indirectSetters = ($all | ForEach-Object { $_.IndirectSetters } | Measure-Object -Sum).Sum
}
[ordered]@{
    inventoryTime = $inventory.capturedAt
    summary = $summary
    records = $targets
    note = 'Static hints from direct calls only. Control owners and docking can change. No proof of command roles, top-level ownership, visibility or layout.'
} | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $Folder 'forms-layouts.json') -Encoding utf8
$summary
