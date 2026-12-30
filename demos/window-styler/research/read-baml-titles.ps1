#requires -Version 7.5
# Read only resource keys and raw BAML streams. No assembly loading, control creation or object deserialization.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
$folder=(Resolve-Path -LiteralPath $Folder).Path
$inv=Get-Content "$folder/managed-titles.json" -Raw | ConvertFrom-Json -DateKind String
function Read-CompiledPages([string]$Path) {
    $stream = $reader = $null
    try {
        $stream=[IO.File]::Open($Path,'Open','Read',[IO.FileShare]'ReadWrite,Delete')
        $reader=[Reflection.PortableExecutable.PEReader]::new($stream)
        $meta=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        $directory=$reader.PEHeaders.CorHeader.ResourcesDirectory
        foreach ($handle in $meta.ManifestResources) {
            $r=$meta.GetManifestResource($handle)
            if (!$r.Implementation.IsNil -or $meta.GetString($r.Name) -notmatch '\.g(?:\.[a-zA-Z]{2,8}(?:-[a-zA-Z0-9]{1,8})*)?\.resources$') {continue}
            $block=$reader.GetSectionData([int]($directory.RelativeVirtualAddress + $r.Offset)).GetReader()
            $size=$block.ReadInt32()
            if ($size -le 0 -or $size -gt 96MB -or $size -gt $block.RemainingBytes) {throw 'Invalid managed resource size'}
            $buffer=[IO.MemoryStream]::new($block.ReadBytes($size), $false)
            $pages=$null
            try {
                $pages=[Resources.ResourceReader]::new($buffer)
                $enumerator=$pages.GetEnumerator()
                while ($enumerator.MoveNext()) {
                    $name=[string]$enumerator.Key
                    if ($name -notmatch '\.baml$') {continue}
                    $data=$kind=$null
                    $pages.GetResourceData($name,[ref]$kind,[ref]$data)
                    if ($kind -ne 'ResourceTypeCode.Stream') {continue}
                    $text=[Text.Encoding]::Latin1.GetString($data)
                    $patterns='(?i)(?:[a-zA-Z0-9_]*TitleBar(?:ViewModel)?|(?:NonClient)?(?:Minimize|Maximize|Close|Restore|MaximizeOrRestore)(?:Window)?(?:Button(?:Style)?|Command)|WindowChrome|WindowStyle|UseAeroCaptionButtons|IsHitTestVisibleInChrome|CaptionHeight|PART_CaptionButtons)'
                    $ids=@([regex]::Matches($text,$patterns) | ForEach-Object Value | Sort-Object -Unique)
                    if ($ids.Count) {
                        [pscustomobject]@{file=$Path; page=$name; sha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$data))
                            identifiers=$ids; layoutVerified=$false}
                    }
                    $script:pageCount++
                }
            } finally {
                if ($pages) {$pages.Dispose()}
                $buffer.Dispose()
            }
        }
    } finally {
        if ($reader) {$reader.Dispose()}
        if ($stream) {$stream.Dispose()}
    }
}
$pageCount=0
$targets=@($inv.records | Where-Object { $_.metadata.status -eq 'managed' })
$pages=@(foreach ($row in $targets) {Read-CompiledPages $row.path})
$summary=[ordered]@{assemblies=$targets.Count; streams=$pageCount; withMarkers=$pages.Count
    distinctWithMarkers=@($pages.sha256 | Sort-Object -Unique).Count}
[ordered]@{inventoryTime=$inv.capturedAt; summary=$summary; records=$pages
    note='Compiled WPF resource identifiers only. Occurrences can be style names or content titles.'} |
    ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $Folder 'baml-titles.json') -Encoding utf8
$summary

