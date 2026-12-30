#requires -Version 7.5
# Reuse the existing local inventories. Resource keys and designer operations
# describe possible slots only. No target assemblies are imported or started.
param([Parameter(Mandatory)][string[]]$Inventories, [Parameter(Mandatory)][string]$OutputFile)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputFile) { throw 'Choose a new evidence file' }
if (!('WindowChanger.Inventory.FormResources' -as [type])) {
    Add-Type -Path @("$PSScriptRoot/winforms-title/ReadTitleLayout.cs", "$PSScriptRoot/winforms-title/ReadFormResources.cs")
}
$readEnum = [Func[string,byte[],Nullable[int]]] {
    param([string]$TypeName, [byte[]]$Payload)
    if (!('System.Formats.Nrbf.NrbfDecoder' -as [type])) { return $null }
    $stream = [IO.MemoryStream]::new($Payload, $false)
    try {
        if (![System.Formats.Nrbf.NrbfDecoder]::StartsWithPayloadHeader($stream)) { return $null }
        $stream.Position = 0
        $record = [System.Formats.Nrbf.NrbfDecoder]::DecodeClassRecord($stream)
        if ($record.TypeName.FullName -eq $TypeName -and $record.HasMember('value__')) {
            return $record.GetInt32('value__')
        }
    } finally { $stream.Dispose() }
}
$seen = @{}
$localized = [Collections.Generic.List[object]]::new()
$records = foreach ($inventory in $Inventories) {
    $source = Get-Content -LiteralPath $inventory -Raw -Encoding utf8 | ConvertFrom-Json -DateKind String
    foreach ($group in $source.records) {
        if ($seen.ContainsKey($group.sha256)) { continue }
        $file = Get-Item -LiteralPath $group.files[0]
        if ($file.FullName -notmatch '^[A-Za-z]:[\\/]' -or $file.PSDrive.DisplayRoot -or
            [IO.DriveInfo]::new($file.FullName.Substring(0,1)).DriveType -ne 'Fixed' -or
            ($file.Attributes -band [IO.FileAttributes]'ReparsePoint,Offline') -or
            (Get-FileHash -LiteralPath $file.FullName).Hash -ne $group.sha256) {
            throw "Local assembly changed since inventory $($file.Name)"
        }
        $data = [WindowChanger.Inventory.FormResources]::Inspect($file.FullName, $readEnum)
        if ($data.forms.Count -ne $group.forms.Count) { throw "Form count differs for $($file.Name)" }
        # Limit satellite lookup to the sibling culture directories of a
        # form that actually invokes ComponentResourceManager.ApplyResources.
        if ($data.calls.Where({ $_.operation -eq 'ApplyResources' }, 'First').Count) {
            foreach ($dir in Get-ChildItem -LiteralPath $file.DirectoryName -Directory) {
                if ($dir.Name -notmatch '^[a-z]{2,3}(?:-[a-z0-9]{2,8})*$' -or
                    ($dir.Attributes -band [IO.FileAttributes]'ReparsePoint,Offline')) { continue }
                $path = Join-Path $dir.FullName ($file.BaseName + '.resources.dll')
                if (!(Test-Path -LiteralPath $path -PathType Leaf)) { continue }
                $item = Get-Item -LiteralPath $path
                if ($item.Attributes -band [IO.FileAttributes]'ReparsePoint,Offline') { continue }
                $lang = [WindowChanger.Inventory.FormResources]::Inspect($item.FullName, $readEnum)
                $localized.Add([ordered]@{ parent=$group.sha256; culture=$dir.Name; file=$item.Name
                    sha256=(Get-FileHash -LiteralPath $item.FullName).Hash; sets=@($lang.sets) })
            }
        }
        $seen[$group.sha256] = $true
        [ordered]@{ file=$file.Name; sha256=$group.sha256; forms=@($data.forms | Sort-Object)
            sets=@($data.sets); calls=@($data.calls) }
    }
}
$sets = @($records | ForEach-Object { $_.sets })
$calls = @($records | ForEach-Object { $_.calls })
$applied = @($calls | Where-Object operation -eq 'ApplyResources')
$hints = @($sets | Where-Object status -eq 'read' | ForEach-Object { $_.hints })
$summary = [ordered]@{
    assemblies = $seen.Count
    forms = @($records | ForEach-Object { $_.forms }).Count
    resourceSets = $sets.Count
    skippedSets = @($sets | Where-Object status -ne 'read').Count
    exactFormNames = @($sets | Where-Object form).Count
    keys = ($sets | Measure-Object -Property count -Sum).Sum
    layoutKeys = $hints.Count
    designerStrips = @($sets | Where-Object status -eq 'read' | ForEach-Object { $_.strips }).Count
    applyCalls = $applied.Count
    applyingForms = @($applied | Select-Object -ExpandProperty form -Unique).Count
    applyForm = @($applied | Where-Object resource -eq '$this').Count
    setters = $calls.Count - $applied.Count
    localSatellites = $localized.Count
}
[ordered]@{ inputs=@($Inventories | ForEach-Object { (Get-FileHash -LiteralPath $_).Hash })
    summary=$summary; records=@($records | Sort-Object sha256)
    satellites=@($localized)
    scope='Embedded managed resources, direct calls in local Form types and adjacent culture satellites for ApplyResources callers. No application objects constructed, runtime control ownership or command inference.'
} | ConvertTo-Json -Depth 11 | Set-Content -LiteralPath $OutputFile -Encoding utf8
$summary
