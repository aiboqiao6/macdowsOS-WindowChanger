#requires -Version 7.5
# Join candidate links already found in local images to their PE imports.
# No target code is run, and there is no recursive dependency traversal.
param([Parameter(Mandatory)][string]$Folder, [switch]$DirectoryBatch, [switch]$PendingResources)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')
$folder = (Resolve-Path -LiteralPath $Folder).Path
$links = @{}
$output = 'companion-imports.json'
if ($PendingResources) {
    if ($DirectoryBatch) { throw 'Choose one source batch' }
    $output = 'pending-companion-imports.json'
    $delta = Get-Content -Raw -LiteralPath "$folder/pending-title-resources.json" | ConvertFrom-Json -DateKind String -AsHashtable
    $inputReport = Get-Content -Raw -LiteralPath "$folder/entry-interfaces.json" | ConvertFrom-Json -DateKind String
    if ($inputReport.capturedAt -ne $delta.inventoryTime) { throw 'Mixed inventories' }
    $inventory = @{capturedAt=$delta.inventoryTime; unresolvedGroups=@($inputReport.assigned) + @($inputReport.unresolvedGroups)}
    $batches = @()
    foreach ($row in $delta.entries) {
        $links[$row.path] = @(foreach ($candidate in $row.links) {
            [pscustomobject]@{path=$candidate.path; link=$candidate.reason}
        })
    }
} elseif ($DirectoryBatch) {
    $delta = Get-Content -Raw -LiteralPath "$folder/ui-entrypoints.json" | ConvertFrom-Json -DateKind String
    $inventory = @{ capturedAt=$delta.inventoryTime; unresolvedGroups=$delta.records }
    if (Test-Path -LiteralPath "$folder/native-dialog-roles.json") {
        $pending = Get-Content -Raw -LiteralPath "$folder/native-dialog-roles.json" | ConvertFrom-Json -DateKind String
        if ($pending.capturedAt -ne $delta.inventoryTime) { throw 'Mixed inventories' }
        $inventory.unresolvedGroups = @($pending.unresolvedGroups | Where-Object { $_.sha256 -in $delta.records.sha256 })
    }
    $batches = @('.')
} else {
    $inventory = Get-Content -Raw -LiteralPath "$folder/expanded-title-evidence.json" | ConvertFrom-Json -DateKind String
    $batches = @('.', 'registration-supplement', 'shortcut-supplement')
}
foreach ($batch in $batches) {
    $report = Get-Content -Raw -LiteralPath "$folder/$batch/launcher-titles.json" | ConvertFrom-Json -DateKind String
    if ($inventory.capturedAt -ne $report.inventoryTime) { throw "Mismatched snapshot in $batch" }
    foreach ($row in $report.records) { $links[$row.path] = $row.modules }
}
$images = @{}
$errors = @()
$groups = @(foreach ($group in $inventory.unresolvedGroups) {
    $matches = @(foreach ($path in $group.paths) {
        foreach ($candidate in $links[$path]) {
            $file = $candidate.path
            if (!$images.ContainsKey($file)) {
                try {
                    if ($file -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($file.Substring(0,1)).DriveType -ne 'Fixed' -or
                        ([int][IO.File]::GetAttributes($file) -band 0x441400)) {
                        throw "Not a local regular file"
                    }
                    if ($PendingResources) {
                        $expected = $delta.modules[$file].sha256
                        if (!$expected -or (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $expected) {
                            throw 'Companion changed since the resource check'
                        }
                    }
                    $image = Read-ImageMetadata $file
                    $imports = @($image.imports | Where-Object { $_.family -ne 'Win32 API' })
                    $families = @(@($image.frameworks) + @($imports | ForEach-Object family) | Sort-Object -Unique)
                    $images[$file] = [ordered]@{ machine=$image.machine; families=$families; imports=$imports }
                } catch {
                    $images[$file] = $null
                    $errors += [ordered]@{ file=$file; error=$_.Exception.Message }
                }
            }
            $details = $images[$file]
            if (!$details.families.Count) { continue }
            [ordered]@{ entry=$path; link=$candidate.link; file=$file; machine=$details.machine
                families=$details.families; imports=$details.imports }
        }
    })
    [pscustomobject]@{ machine=$group.machine; sha256=$group.sha256; paths=$group.paths; matches=$matches; verified=$false }
})
$summary = [ordered]@{ inputGroups=$groups.Count; uniqueFiles=$images.Count
    groupsWithLinks=@($groups.Where({$_.matches.Count})).Count; errors=$errors.Count }
[ordered]@{ inventoryTime=$inventory.capturedAt; summary=$summary; groups=$groups; errors=$errors
    scope='One-hop candidate links and companion imports only. No launch, owner, window or title layout inferred.' } |
    ConvertTo-Json -Depth 10 | Set-Content -LiteralPath "$folder/$output" -Encoding utf8
$summary
