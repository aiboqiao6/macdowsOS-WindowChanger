#requires -Version 7.5
# Join the deeper candidates to direct PE imports and same-basename managed
# sidecars. A sibling runtime is not automatically an application's framework.
param([Parameter(Mandatory)][string]$Folder, [switch]$Remaining)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')
$previous = Get-Content "$Folder/directory-title-evidence.json" -Raw | ConvertFrom-Json -DateKind String
$prefix = if ($Remaining) { 'remaining' } else { 'deeper' }
$outputPath = "$Folder/$prefix-imports.json"
if ($Remaining -and (Test-Path -LiteralPath $outputPath)) { throw 'Remaining inventory already exists' }
$batch = Get-Content "$Folder/$prefix-frameworks.json" -Raw | ConvertFrom-Json -DateKind String
if ($batch.inventoryTime -ne $previous.capturedAt) { throw 'Inventory mismatch' }
$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($r in $previous.records) { [void]$seen.Add($r.path) }
$previousGui = $previous.summary.bySubsystem.WindowsGui
if ($Remaining) {
    $prior = Get-Content "$Folder/deeper-imports.json" -Raw | ConvertFrom-Json -DateKind String
    if ($prior.inventoryTime -ne $batch.inventoryTime -or $null -ne $batch.levels) { throw 'Continuation mismatch' }
    foreach ($r in $prior.records) {
        if (!$seen.Add($r.path)) { throw 'Repeated prior path' }
    }
    $previousGui += $prior.records.Count
}
$images = @{}
$results = @(foreach ($group in $batch.records) {
    foreach ($path in $group.gui) {
        if (!$seen.Add($path) -or $path -notmatch '^[A-Za-z]:\\' -or
            [IO.Path]::GetDirectoryName($path) -ne $group.directory -or
            [IO.DriveInfo]::new($path.Substring(0,1)).DriveType -ne 'Fixed') { throw 'Nonlocal or repeated path' }
        if ([int][IO.File]::GetAttributes($path) -band 0x441400) { throw 'Image no longer local' }
        $digest = (Get-FileHash -LiteralPath $path).Hash
        if (!$images.ContainsKey($digest)) { $images[$digest] = Read-ImageMetadata $path }
        $entry = $images[$digest]
        if ($entry.subsystem -ne 'WindowsGui') { throw 'Image changed' }
        $sidecar = [IO.Path]::ChangeExtension($path,'.dll')
        $reference = $null
        if (!$entry.managed -and (Test-Path -LiteralPath $sidecar -PathType Leaf) -and
            !([int][IO.File]::GetAttributes($sidecar) -band 0x441400)) {
            $module = Read-ImageMetadata $sidecar
            if ($module.managed) { $reference = $module.frameworks }
        }
        $families = @(@($entry.frameworks) + @($reference) +
            @($entry.imports | Where-Object family -ne 'Win32 API' | ForEach-Object family) |
            Where-Object { $_ } | Sort-Object -Unique)
        [ordered]@{ path=$path; sha256=$digest; machine=$entry.machine; direct=$entry.imports
            references=$entry.frameworks; sidecarReferences=@($reference | Where-Object { $_ })
            families=$families; layoutVerified=$false }
    }
})
$items = @($results | Where-Object { $_.families.Count })
$summary = [ordered]@{ extraPaths=$results.Count; distinctExtraImages=$images.Count
    combinedPaths=$seen.Count; combinedGui=$previousGui + $results.Count
    withImportOrReference=$items.Count }
if ($Remaining) {
    $summary.withoutImportOrReference = $results.Count - $items.Count
    $summary.unresolvedDigests = @($results | Where-Object { !$_.families.Count } |
        Group-Object { $_.sha256 }).Count
} else { $summary.adjacencyOnly = $results.Count - $items.Count }
[ordered]@{ inventoryTime=$batch.inventoryTime; summary=$summary; records=$results } |
    ConvertTo-Json -Depth 8 | Set-Content $outputPath -Encoding utf8
$summary
$items | Group-Object { $_.families -join ' + ' } | Select-Object Name,Count | Format-Table
