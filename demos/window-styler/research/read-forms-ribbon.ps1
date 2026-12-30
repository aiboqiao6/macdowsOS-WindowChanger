#requires -Version 7.5
# Read type declarations only. Do not execute application or control assemblies.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference = 'Stop'
$folder = (Resolve-Path -LiteralPath $Folder).Path
$main = Get-Content -Raw -LiteralPath "$folder/managed-titles.json" | ConvertFrom-Json -DateKind String
$extra = Get-Content -Raw -LiteralPath "$folder/shortcut-supplement/managed-windows.json" | ConvertFrom-Json -DateKind String
$paths = @($main.records.Where({$_.metadata.status -eq 'managed'}).path) + @($extra.records.path) |
    Sort-Object -Unique
$assemblies = @{}
$controls = @{}
$missing = @()
function Read-TitleMetadata([string]$Path, [scriptblock]$Inspect) {
    if ($Path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($Path.Substring(0,1)).DriveType -ne 'Fixed') {
        throw "Expected a local file: $Path"
    }
    $file = [IO.File]::Open($Path, 'Open', 'Read', [IO.FileShare]'ReadWrite,Delete')
    try {
        $reader = [Reflection.PortableExecutable.PEReader]::new($file)
        try {
            if ($reader.HasMetadata) { & $Inspect ([Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)) }
        } finally { $reader.Dispose() }
    } finally { $file.Dispose() }
}
foreach ($path in $paths) {
    $refs = @(Read-TitleMetadata $path {
        param($meta)
        foreach ($handle in $meta.AssemblyReferences) {
            $ref = $meta.GetAssemblyReference($handle)
            $name = $meta.GetString($ref.Name)
            if ($name -match '^Infragistics\d*\.Win\.UltraWinToolbars(\.v\d+\.\d+)?$') {
                [pscustomobject]@{ name=$name; version=$ref.Version.ToString() }
            }
        }
    })
    foreach ($ref in $refs) {
        $module = Join-Path (Split-Path $path) ($ref.name+'.dll')
        if (!(Test-Path -LiteralPath $module -PathType Leaf)) { $missing += $module; continue }
        $digest = (Get-FileHash -LiteralPath $module).Hash
        if (!$assemblies.ContainsKey($digest)) {
            $details = Read-TitleMetadata $module {
                param($meta)
                $definition = $meta.GetAssemblyDefinition()
                $types = @(foreach ($handle in $meta.TypeDefinitions) {
                    $type = $meta.GetTypeDefinition($handle)
                    $name = $meta.GetString($type.Name)
                    if ($name -notmatch '^(FormCaptionButtons|SystemButtonId|RibbonCaption(Area|Button)?UIElement|FloatingToolbarCaptionAreaUIElement|RibbonCaption(Area|Button)AccessibleObject|UltraToolbarsManager|Ribbon)$') { continue }
                    $base = switch ($type.BaseType.Kind) {
                        'TypeDefinition' { $meta.GetTypeDefinition([Reflection.Metadata.TypeDefinitionHandle]$type.BaseType) }
                        'TypeReference' { $meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$type.BaseType) }
                    }
                    $roles = @(foreach ($field in $type.GetFields()) {
                        $data = $meta.GetFieldDefinition($field)
                        if ($meta.GetString($base.Name) -eq 'Enum' -and $data.Attributes.HasFlag([Reflection.FieldAttributes]::Literal)) { $meta.GetString($data.Name) }
                    })
                    $methods = @(foreach ($method in $type.GetMethods()) {
                        $data = $meta.GetMethodDefinition($method)
                        $member = $meta.GetString($data.Name)
                        if ($name -in 'UltraToolbarsManager','Ribbon' -and
                            $member -notmatch '(CaptionButton|FormCaption|SystemButton|CaptionArea|QuickAccessToolbar|CreationFilter)') { continue }
                        if ($member -match '^\.' -or $member -match '^(ShouldSerialize|Reset)') { continue }
                        [pscustomobject]@{ name=$member; access=($data.Attributes -band [Reflection.MethodAttributes]::MemberAccessMask).ToString() }
                    })
                    [pscustomobject]@{ type=$name; base=$meta.GetString($base.Name); roles=$roles; declared=$methods }
                })
                [pscustomobject]@{ assembly=$meta.GetString($definition.Name); version=$definition.Version.ToString()
                    types=$types; sources=@(); sha256=$digest; verified=$false }
            }
            $assemblies[$digest] = $details
        }
        # Follow only the exact core assembly referenced by this toolbar.
        # A different version in the same directory may have a different API.
        $coreRefs = @(Read-TitleMetadata $module {
            param($meta)
            foreach ($h in $meta.AssemblyReferences) {
                $refData = $meta.GetAssemblyReference($h)
                $refName = $meta.GetString($refData.Name)
                if ($refName -match '^Infragistics[0-9]*\.Win(\.v[0-9]+\.[0-9]+)?$') {
                    [pscustomobject]@{ name=$refName; version=$refData.Version.ToString() }
                }
            }
        })
        foreach ($core in $coreRefs) {
            $library = Join-Path (Split-Path $module) ($core.name+'.dll')
            if (!(Test-Path -LiteralPath $library -PathType Leaf)) { $missing += $library; continue }
            $hash = (Get-FileHash -LiteralPath $library).Hash
            if (!$controls.ContainsKey($hash)) {
                $controls[$hash] = Read-TitleMetadata $library {
                    param($meta)
                    $definition = $meta.GetAssemblyDefinition()
                    $types = @(foreach ($h in $meta.TypeDefinitions) {
                        $type = $meta.GetTypeDefinition($h)
                        $name = $meta.GetString($type.Name)
                        if ($name -notin 'UIElement','UIElementsCollection','IUIElementCreationFilter',
                            'ButtonUIElementBase','UltraComponentControlManagerBase') { continue }
                        $members = @(foreach ($mh in $type.GetMethods()) {
                            $data = $meta.GetMethodDefinition($mh)
                            if (($data.Attributes -band [Reflection.MethodAttributes]::MemberAccessMask) -eq
                                [Reflection.MethodAttributes]::Public) { $meta.GetString($data.Name) }
                        })
                        [pscustomobject]@{ type=$name; publicMembers=@($members | Sort-Object -Unique) }
                    })
                    [pscustomobject]@{ assembly=$meta.GetString($definition.Name); version=$definition.Version.ToString()
                        types=$types; sources=@(); sha256=$hash }
                }
            }
            $control = $controls[$hash]
            $control.sources += [pscustomobject]@{ toolbar=$digest; module=$library; reference=$core.version
                exactNameAndVersion=($control.assembly -eq $core.name -and $control.version -eq $core.version) }
        }
        $entry = $assemblies[$digest]
        $entry.sources += [pscustomobject]@{ caller=$path; module=$module; reference=$ref.version
            exactNameAndVersion=($entry.assembly -eq $ref.name -and $entry.version -eq $ref.version) }
    }
}
$report = [ordered]@{ inventory=@($main.capturedAt,$extra.inventoryTime); examined=$paths.Count
    libraries=@($assemblies.Values | Sort-Object sha256); coreLibraries=@($controls.Values | Sort-Object sha256); missing=$missing
    note='Assembly references and declared members only. No runtime caption, command routing, layout, or style activation inferred.' }
$report | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath "$folder/forms-ribbon.json" -Encoding utf8
Write-Output "Managed files $($paths.Count), distinct control libraries $($assemblies.Count), missing $($missing.Count)"

