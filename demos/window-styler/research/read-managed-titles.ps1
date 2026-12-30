#requires -Version 7.5
# Read managed metadata only. No application assembly is loaded or executed.
param([Parameter(Mandatory)][string]$Folder, [switch]$SingleBatch, [string]$ImportReport)
$ErrorActionPreference = 'Stop'
$Folder = (Resolve-Path -LiteralPath $Folder).Path
if ($ImportReport) {
    $batch = Get-Content -LiteralPath $ImportReport -Raw | ConvertFrom-Json -DateKind String
    $inventory = @{ capturedAt=$batch.inventoryTime; records=@() }
} else {
    $inventory = Get-Content -LiteralPath (Join-Path $Folder 'title-evidence.json') -Raw | ConvertFrom-Json -DateKind String
}
$targets = @{}
function Add-LocalTarget([string]$Path, [string]$Origin) {
    if ($Path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($Path.Substring(0,1)).DriveType -ne 'Fixed') {return}
    if (!$targets.ContainsKey($Path)) { $targets[$Path] = [Collections.Generic.HashSet[string]]::new() }
    [void]$targets[$Path].Add($Origin)
}
foreach ($entry in $inventory.records) {
    if ($entry.subsystem -ne 'WindowsGui' -or !($entry.hints -match '^(Windows Forms|WPF|Wpf\.Ui)$')) {continue}
    Add-LocalTarget $entry.path $entry.path
    $sidecar = [IO.Path]::ChangeExtension($entry.path, '.dll')
    if (Test-Path -LiteralPath $sidecar -PathType Leaf) { Add-LocalTarget $sidecar $entry.path }
}
$batches = @()
if ($ImportReport) {
    # Group by the managed module itself. Native launchers with identical
    # hashes may be paired with different assemblies.
    $modules = @{}
    foreach ($entry in $batch.records) {
        foreach ($field in 'references','sidecarReferences') {
            if (!($entry.$field -match '^(Windows Forms|WPF|Wpf\.Ui)$')) { continue }
            $path = if ($field -eq 'references') { $entry.path } else { [IO.Path]::ChangeExtension($entry.path, '.dll') }
            if ($path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($path.Substring(0,1)).DriveType -ne 'Fixed' -or
                ([int][IO.File]::GetAttributes($path) -band 0x441400)) { throw 'Non-local managed image' }
            $hash = (Get-FileHash -LiteralPath $path).Hash
            if ($field -eq 'references' -and $hash -ne $entry.sha256) { throw 'Managed image changed' }
            if (!$modules.ContainsKey($hash)) { $modules[$hash] = $path }
            Add-LocalTarget $modules[$hash] $entry.path
        }
    }
} else {
    $batches += 'launcher-titles.json'
    if (!$SingleBatch) { $batches += 'registration-supplement/launcher-titles.json' }
}
foreach ($batch in $batches) {
    $scan = Get-Content -LiteralPath (Join-Path $Folder $batch) -Raw | ConvertFrom-Json -DateKind String
    if ($scan.inventoryTime -ne $inventory.capturedAt) { throw 'Mixed inventories' }
    foreach ($entry in $scan.records) {
        foreach ($module in $entry.modules) {
            if ($scan.modules.($module.path).hints -match '^(Windows Forms|WPF) identifiers$') {
                Add-LocalTarget $module.path $entry.path
            }
        }
    }
}

function Get-TypeName($Metadata, $Handle) {
    $type = $Metadata.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$Handle)
    $Metadata.GetString($type.Namespace) + '.' + $Metadata.GetString($type.Name)
}
function Get-WindowMetadata([string]$Path) {
    $stream = $reader = $null
    try {
        $stream = [IO.File]::Open($Path, 'Open', 'Read', [IO.FileShare]'ReadWrite,Delete')
        $reader = [Reflection.PortableExecutable.PEReader]::new($stream)
        if (!$reader.HasMetadata) { return @{status='native'} }
        $meta = [Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        $bases = @{}
        foreach ($handle in $meta.TypeDefinitions) {
            $base = $meta.GetTypeDefinition($handle).BaseType
            $depth = 0
            while (!$base.IsNil -and $base.Kind -eq 'TypeDefinition' -and ++$depth -lt 64) {
                $base = $meta.GetTypeDefinition([Reflection.Metadata.TypeDefinitionHandle]$base).BaseType
            }
            if ($base.Kind -ne 'TypeReference') { continue }
            $name = Get-TypeName $meta $base
            if ($name -match '^(System\.Windows\.(Forms\.Form|Window)|Wpf\.Ui\.Controls\.(FluentWindow|UiWindow))$') {
                $bases[$name] = 1 + [int]$bases[$name]
            }
        }
        $controls = @(foreach ($handle in $meta.TypeReferences) {
            $name = Get-TypeName $meta $handle
            if ($name -match '^(System\.Windows\.(Forms\.(ToolStrip|ToolStripButton|MenuStrip|MdiClient|FormBorderStyle|TitleBar)|Shell\.WindowChrome|WindowStyle)|Wpf\.Ui\.Controls\.(TitleBar|WindowButtons))$') { $name }
        })
        $properties = @(foreach ($handle in $meta.MemberReferences) {
            $member = $meta.GetMemberReference($handle)
            $name = $meta.GetString($member.Name)
            if ($name -notmatch '^set_(MainMenuStrip|IsMdiContainer|FormBorderStyle|ControlBox|WindowStyle|AllowsTransparency)$' -or
                $member.Parent.Kind -ne 'TypeReference') {continue}
            $owner = Get-TypeName $meta $member.Parent
            if ($owner -in 'System.Windows.Forms.Form','System.Windows.Window') { $name.Substring(4) }
        })
        $names = @()
        # Search only known layout identifiers, without materializing other user strings.
        if ($stream.Length -le 128MB) {
            $raw = [Text.Encoding]::Latin1.GetString($reader.GetEntireImage().GetReader().ReadBytes([int]$stream.Length))
            $names = @(foreach ($part in 'PART_TitleBar','PART_CloseButton','PART_MinimizeButton',
                'PART_MaximizeRestoreButton','PART_MainGrid','WindowChrome','ExtendedIntoTitleBar','ExtendsContentIntoTitleBar') {
                if ($raw.Contains($part) -or $raw.Contains([Text.Encoding]::Latin1.GetString([Text.Encoding]::Unicode.GetBytes($part)))) { $part }
            })
        }
        return [ordered]@{status='managed'; windowBaseCounts=$bases; controlReferences=@($controls | Sort-Object -Unique)
            setters=@($properties | Sort-Object -Unique); titleIdentifiers=$names; identifiersChecked=$stream.Length -le 128MB}
    } finally {
        if ($reader) { $reader.Dispose() }
        if ($stream) { $stream.Dispose() }
    }
}
$rows = @(foreach ($path in ($targets.Keys | Sort-Object)) {
    try { $evidence = Get-WindowMetadata $path }
    catch { $evidence = @{status='error'; reason=$_.Exception.Message} }
    [pscustomobject]@{path=$path; entries=@($targets[$path] | Sort-Object); metadata=$evidence; verified=$false}
})
$summary = [ordered]@{entries=@($rows.entries | Sort-Object -Unique).Count; files=$rows.Count
    managed=@($rows | Where-Object {$_.metadata.status -eq 'managed'}).Count
    errors=@($rows | Where-Object {$_.metadata.status -eq 'error'}).Count}
[ordered]@{capturedAt=$inventory.capturedAt; summary=$summary; records=$rows
    note='Counts follow local inheritance only. Names and references may belong to different windows. No runtime layout verified.'} |
    ConvertTo-Json -Depth 8 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $Folder 'managed-titles.json')
$summary
if ($summary.errors) {throw ($rows | Where-Object {$_.metadata.status -eq 'error'} | Select-Object -First 1).metadata.reason}
