#requires -Version 7.5
# Inventory only. Read PE metadata and hand distinct WPF resource containers to the existing BAML reader.
param([Parameter(Mandatory)][string[]]$Reports,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$folders=@{}
$known=@{}
$time=$null
foreach ($report in $Reports) {
    $inventory=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json -DateKind String
    if ($time -and $inventory.capturedAt -ne $time) { throw 'Mixed inventories' }
    $time=$inventory.capturedAt
    foreach ($row in $inventory.records) {
        if ($row.metadata.status -ne 'managed') { continue }
        $dir=[IO.Path]::GetDirectoryName($row.path)
        if ($dir -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($dir.Substring(0,1)).DriveType -ne 'Fixed') {continue}
        $known[$row.path]=$true
        $folders[$dir]=$true
    }
}
function Test-WpfResource($file) {
    $stream=$reader=$null
    try {
        $stream=[IO.File]::Open($file,'Open','Read',[IO.FileShare]'ReadWrite,Delete')
        $reader=[Reflection.PortableExecutable.PEReader]::new($stream)
        if (!$reader.HasMetadata) {return $false}
        $meta=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        foreach ($handle in $meta.ManifestResources) {
            $resource=$meta.GetManifestResource($handle)
            if ($resource.Implementation.IsNil -and $meta.GetString($resource.Name) -match '\.g\.resources$') {return $true}
        }
        return $false
    } finally {
        if ($reader) {$reader.Dispose()}
        if ($stream) {$stream.Dispose()}
    }
}
$distinct=@{}
$skipped=[Collections.Generic.List[string]]::new()
$count=0
foreach ($dir in ($folders.Keys | Sort-Object)) {
    if (!(Test-Path -LiteralPath $dir -PathType Container) -or ([int][IO.File]::GetAttributes($dir) -band 0x441400)) {
        $skipped.Add($dir); continue
    }
    foreach ($file in Get-ChildItem -LiteralPath $dir -Filter '*.dll' -File) {
        $path=$file.FullName
        if ($known.ContainsKey($path) -or $file.Name -match '^(PresentationFramework(\..+)?|PresentationCore|WindowsBase|System\.Windows\.Controls\.Ribbon)\.dll$') {continue}
        if (([int]$file.Attributes -band 0x441400) -or $file.Length -gt 128MB) {$skipped.Add($path);continue}
        ++$count
        try {
            if (!(Test-WpfResource $path)) {continue}
            $hash=(Get-FileHash -LiteralPath $path).Hash
        } catch { $skipped.Add($path);continue }
        if (!$distinct.ContainsKey($hash)) {
            $distinct[$hash]=[ordered]@{path=$path;sha256=$hash;copies=@();metadata=@{status='managed'};verified=$false}
        }
        $distinct[$hash].copies+=$path
    }
}
$rows=@($distinct.Values | Sort-Object path)
$summary=[ordered]@{directories=$folders.Count;checked=$count;containers=$rows.Count;skipped=$skipped.Count}
$Output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
[void][IO.Directory]::CreateDirectory($Output)
$dest=Join-Path $Output 'managed-titles.json'
if (Test-Path -LiteralPath $dest) {throw 'Choose a new report folder'}
[ordered]@{capturedAt=$time;observedAt=(Get-Date -Format o);summary=$summary;records=$rows;skipped=$skipped
    note='Adjacent DLLs with embedded compiled resources. Proximity does not establish loading or window ownership.'} |
    ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $dest -Encoding utf8
$summary
& "$PSScriptRoot/read-baml-titles.ps1" -Folder $Output
