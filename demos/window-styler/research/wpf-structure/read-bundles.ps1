#requires -Version 7.0
# Read the public .NET 6 bundle directory, metadata and optional WPF call sites.
# No assembly load, resource deserialization, file extraction or app startup.
param(
    [Parameter(Mandatory)][string]$Inventory,
    [Parameter(Mandatory)][string]$Report,
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string]$Digest,
    [switch]$WindowRoles,
    [switch]$PortableForms
)
$ErrorActionPreference = 'Stop'

if ($PortableForms -and $WindowRoles) { throw 'Choose one metadata reader.' }
if ($PortableForms -and !('WindowChanger.Inventory.FormsLayout' -as [type])) {
    Add-Type -Path "$PSScriptRoot/../winforms-title/ReadTitleLayout.cs"
}
if ($WindowRoles -and !('WindowChanger.Inventory.WpfWindowRoles' -as [type])) {
    Add-Type -Path @("$PSScriptRoot/../winforms-title/ReadTitleLayout.cs", "$PSScriptRoot/ReadBundleRoles.cs")
}

function Read-WindowTypes([IO.MemoryStream]$Stream) {
    $pe = [Reflection.PortableExecutable.PEReader]::new($Stream)
    try {
        if (!$pe.HasMetadata) { return }
        $md = [Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
        $refs = foreach ($handle in $md.AssemblyReferences) {
            $md.GetString($md.GetAssemblyReference($handle).Name)
        }
        if ($PortableForms) {
            if ('System.Windows.Forms' -notin $refs) { return }
            return [ordered]@{ assemblyReference = 'System.Windows.Forms'
                forms = [WindowChanger.Inventory.FormsLayout]::Inspect($pe)
                note = 'Main assembly only. Direct control assignments do not establish live command ownership.' }
        }
        if ('PresentationFramework' -notin $refs) { return }
        # The title view model may expose localized labels only. Record the
        # framework's routed command references separately from their usage.
        $commands = foreach ($handle in $md.MemberReferences) {
            $member = $md.GetMemberReference($handle)
            if ($member.Parent.Kind -ne 'TypeReference') { continue }
            $type = $md.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$member.Parent)
            if ($md.GetString($type.Namespace) -cne 'System.Windows' -or
                $md.GetString($type.Name) -cne 'SystemCommands' -or
                $type.ResolutionScope.Kind -ne 'AssemblyReference') { continue }
            $lib = $md.GetAssemblyReference([Reflection.Metadata.AssemblyReferenceHandle]$type.ResolutionScope)
            if ($md.GetString($lib.Name) -cne 'PresentationFramework') { continue }
            $name = $md.GetString($member.Name)
            if ($name -cmatch '^(get_)?(MinimizeWindow|MaximizeWindow|RestoreWindow|CloseWindow|ShowSystemMenu)(Command)?$') {
                $name
            }
        }
        $types = foreach ($handle in $md.TypeDefinitions) {
            $type = $md.GetTypeDefinition($handle)
            $name = $md.GetString($type.Name)
            if ($type.BaseType.Kind -eq 'TypeReference') {
                $base = $md.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$type.BaseType)
                $parent = $md.GetString($base.Namespace) + '.' + $md.GetString($base.Name)
                if ($parent -eq 'System.Windows.Window' -or
                    ($parent -eq 'System.Windows.Controls.UserControl' -and $name -match 'TitleBar|Caption')) {
                    $interfaces = foreach ($implementation in $type.GetInterfaceImplementations()) {
                        $item = $md.GetInterfaceImplementation($implementation).Interface
                        if ($item.Kind -ne 'TypeReference') { continue }
                        $interface = $md.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$item)
                        $id = $md.GetString($interface.Namespace) + '.' + $md.GetString($interface.Name)
                        if ($id -in 'Prism.Dialogs.IDialogWindow','System.Windows.Markup.IComponentConnector') { $id }
                    }
                    [ordered]@{ type = $name; base = $parent; interfaces = @($interfaces) }
                }
            }
        }
        $models = foreach ($handle in $md.TypeDefinitions) {
            $type = $md.GetTypeDefinition($handle)
            $name = $md.GetString($type.Name)
            if ($name -notmatch '(TitleBar|Caption)ViewModel$') { continue }
            $roles = foreach ($p in $type.GetProperties()) {
                $definition = $md.GetPropertyDefinition($p)
                $prop = $md.GetString($definition.Name)
                if ($prop -match '^(Minimize|Maximize|Restore|MaximizeOrRestore|Close)(Command)?$') {
                    # Instance property, zero arguments, ELEMENT_TYPE_STRING.
                    # Do not infer a command from its name.
                    $signature = [Convert]::ToHexString($md.GetBlobBytes($definition.Signature))
                    $kind = if ($signature -eq '28000E') { 'System.String' } else { 'unresolved' }
                    [ordered]@{ name = $prop; signature = $signature; type = $kind }
                }
            }
            [ordered]@{ type = $name; roles = @($roles) }
        }
        $pages = @($md.ManifestResources | ForEach-Object {
            $md.GetString($md.GetManifestResource($_).Name)
        } | Where-Object { $_.EndsWith('.g.resources') })
        $directory = $pe.PEHeaders.CorHeader.ResourcesDirectory
        $tables = 0
        foreach ($handle in $md.ManifestResources) {
            $res = $md.GetManifestResource($handle)
            if (!$res.Implementation.IsNil -or $res.Offset -lt 0 -or $res.Offset -gt $directory.Size - 8) { continue }
            $block = $pe.GetSectionData([int]($directory.RelativeVirtualAddress + $res.Offset))
            if ($block.Length -lt 8) { continue }
            $head = [byte[]]$block.GetContent(0, 8)
            $length = [BitConverter]::ToUInt32($head, 0)
            if ($length -ge 4 -and $length -le $block.Length - 4 -and
                $length -le $directory.Size - $res.Offset - 4 -and [BitConverter]::ToUInt32($head, 4) -eq 0xbeefcaceu) {
                ++$tables
            }
        }
        $result = [ordered]@{ assemblyReference = 'PresentationFramework'; types = @($types)
            assemblySystemCommandReferences = @($commands | Sort-Object -Unique)
            manifestResources = $md.ManifestResources.Count; ordinaryResourceHeaders = $tables
            models = @($models); standardPageTables = $pages.Count }
        if ($WindowRoles) {
            $result.windowRoles = [WindowChanger.Inventory.WpfWindowRoles]::Inspect($pe)
        }
        $result
    } finally { $pe.Dispose() }
}

function Read-WindowBundle([byte[]]$Bytes) {
    $mainLimit = if ($PortableForms) { 256MB } else { 128MB }
    $tailStart = [Math]::Max(0, $Bytes.Length - 1MB)
    $tail = [Text.Encoding]::Latin1.GetString($Bytes, $tailStart, $Bytes.Length - $tailStart)
    if (!$tail.Contains('.runtimeconfig.json') -or !$tail.Contains('.deps.json')) { return }
    # Require consistent offsets in the header and entries, then verify the assembly
    # associated with the runtime configuration. Dependencies alone do not count.
    $stream = [IO.MemoryStream]::new($Bytes, $false)
    $reader = [IO.BinaryReader]::new($stream)
    try {
        $headers = [regex]::Matches($tail, '\x06\x00{7}', [Text.RegularExpressions.RegexOptions]::RightToLeft)
        foreach ($header in $headers) {
            $offset = $tailStart + $header.Index
            if ($offset + 53 -gt $Bytes.Length) { continue }
            $stream.Position = $offset + 8
            $count = $reader.ReadInt32()
            if ($count -lt 3 -or $count -gt 8192 -or $offset + 53 + 26*$count -gt $Bytes.Length) { continue }
            try {
                $idLength = $reader.Read7BitEncodedInt()
                if ($idLength -le 0 -or $idLength -gt 128) { continue }
                $stream.Position += $idLength
                $deps = $reader.ReadInt64()
                $depsLength = $reader.ReadInt64()
                $cfg = $reader.ReadInt64()
                $cfgLength = $reader.ReadInt64()
                $null = $reader.ReadInt64()
                if ($cfg -lt 1 -or $cfgLength -lt 1 -or $cfgLength -gt 1MB -or
                    $cfg -gt $offset - $cfgLength -or $deps -lt 1 -or $depsLength -lt 1 -or
                    $deps -gt $offset - $depsLength) { continue }
                $entries = @{}
                for ($i = 0; $i -lt $count; ++$i) {
                    $pos = $reader.ReadInt64()
                    $length = $reader.ReadInt64()
                    $compressed = $reader.ReadInt64()
                    $kind = $reader.ReadByte()
                    $size = $reader.Read7BitEncodedInt()
                    $stored = if ($compressed) { $compressed } else { $length }
                    if ($pos -lt 0 -or $stored -lt 0 -or $length -lt 0 -or $pos -gt $offset - $stored -or
                        $size -lt 1 -or $size -gt 1024 -or $size -gt $stream.Length - $stream.Position) { break }
                    $name = [Text.Encoding]::UTF8.GetString($reader.ReadBytes($size))
                    $entries[$name] = @{ kind = $kind; pos = $pos; length = $length; compressed = $compressed }
                }
                if ($entries.Count -ne $count) { continue }
                $configs = @($entries.Keys | Where-Object { $_.EndsWith('.runtimeconfig.json') })
                if ($configs.Count -ne 1) { continue }
                $prefix = $configs[0].Substring(0, $configs[0].Length - '.runtimeconfig.json'.Length)
                $runtime = $entries[$configs[0]]
                $manifest = $entries[$prefix + '.deps.json']
                $main = $entries[$prefix + '.dll']
                if ($runtime.kind -ne 4 -or $runtime.pos -ne $cfg -or $runtime.length -ne $cfgLength -or
                    $manifest.kind -ne 3 -or $manifest.pos -ne $deps -or $manifest.length -ne $depsLength -or
                    $main.kind -ne 1 -or $main.compressed -or $main.length -lt 2 -or $main.length -gt $mainLimit) { continue }
                $options = ([Text.Encoding]::UTF8.GetString($Bytes, $cfg, $cfgLength) | ConvertFrom-Json).runtimeOptions
                $view = [IO.MemoryStream]::new($Bytes, $main.pos, $main.length, $false)
                try { $layout = Read-WindowTypes $view } finally { $view.Dispose() }
                if ($layout) {
                    return [ordered]@{ format = '6.0'; entries = $count; target = $options.tfm; metadata = $layout }
                }
            } catch [IO.EndOfStreamException], [FormatException], [BadImageFormatException] { continue }
        }
    } finally { $reader.Dispose() }
}

$source = Get-Content -Raw -LiteralPath $Inventory | ConvertFrom-Json
$scope = 'unresolvedGroups'
$groups = $source.unresolvedGroups
if ($PortableForms) {
    $scope = 'portableForms'
    $groups = @($source.records | Where-Object { 'System.Windows.Forms' -in $_.markers } |
        Group-Object sha256 | ForEach-Object {
            [pscustomobject]@{ sha256=$_.Name; machine=$_.Group[0].machine; paths=@($_.Group.path) }
        })
}
if ($Digest) {
    $groups = @($groups | Where-Object sha256 -eq $Digest)
    if ($groups.Count -ne 1) { throw 'Expected one matching bundle group.' }
}
$read = 0
$items = foreach ($group in $groups) {
    foreach ($path in $group.paths) {
        if (![IO.Path]::IsPathFullyQualified($path) -or $path.StartsWith('\\') -or
            ![IO.File]::Exists($path) -or [IO.FileInfo]::new($path).Length -gt 512MB) { continue }
        $data = [IO.File]::ReadAllBytes($path)
        if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)) -ne $group.sha256) { continue }
        ++$read
        $candidate = Read-WindowBundle $data
        if ($candidate) {
            [ordered]@{ sha256 = $group.sha256; machine = $group.machine; bundle = $candidate }
        }
        $data = $null
        break
    }
}
[ordered]@{ scope = $scope; groups = $groups.Count; verified = $read; matched = @($items) } |
    ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $Report -Encoding utf8
