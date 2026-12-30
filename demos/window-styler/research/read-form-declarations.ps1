#requires -Version 7.5
# Resolve directly declared form fields without loading assemblies or running code.
param([Parameter(Mandatory)][string]$Roles, [Parameter(Mandatory)][string]$OutputFile)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputFile) { throw 'Choose a new report path' }
$data = Get-Content -LiteralPath $Roles -Raw | ConvertFrom-Json -AsHashtable
$records = foreach ($pair in $data.groups.GetEnumerator()) {
    if ($pair.Value.evidence -ne 'Windows Forms references only') { continue }
    $file = Get-Item -LiteralPath $pair.Value.paths[0]
    if ($file.PSDrive.DisplayRoot -or $file.FullName -notmatch '^[A-Za-z]:\\' -or
        [IO.DriveInfo]::new($file.FullName.Substring(0,1)).DriveType -ne 'Fixed' -or
        ($file.Attributes -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Offline))) {
        throw 'Expected a local file'
    }
    $stream = $file.OpenRead()
    try {
        if ((Get-FileHash -InputStream $stream).Hash -ne $pair.Key) { throw 'Different image' }
        $stream.Position = 0
        $pe = [Reflection.PortableExecutable.PEReader]::new($stream)
        try {
            $meta = [Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
            $forms = foreach ($handle in $meta.TypeDefinitions) {
                $type = $meta.GetTypeDefinition($handle)
                if ($type.BaseType.Kind -ne 'TypeReference') { continue }
                $base = $meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$type.BaseType)
                if ($meta.GetString($base.Namespace) -ne 'System.Windows.Forms' -or
                    $meta.GetString($base.Name) -ne 'Form' -or $base.ResolutionScope.Kind -ne 'AssemblyReference') { continue }
                $assembly = $meta.GetAssemblyReference([Reflection.Metadata.AssemblyReferenceHandle]$base.ResolutionScope)
                if ($meta.GetString($assembly.Name) -ne 'System.Windows.Forms') { continue }
                $fields = [ordered]@{}
                foreach ($fieldHandle in $type.GetFields()) {
                    $field = $meta.GetFieldDefinition($fieldHandle)
                    if ($field.Attributes.HasFlag([Reflection.FieldAttributes]::Static)) { continue }
                    $sig = $meta.GetBlobReader($field.Signature)
                    if ($sig.ReadSignatureHeader().Kind -ne 'Field' -or $sig.ReadSignatureTypeCode() -ne 'TypeHandle') { continue }
                    $key = $sig.ReadTypeHandle()
                    if ($key.Kind -ne 'TypeReference') { continue }
                    $ref = $meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$key)
                    if ($ref.ResolutionScope -ne $base.ResolutionScope -or $meta.GetString($ref.Namespace) -ne 'System.Windows.Forms') { continue }
                    $name = $meta.GetString($ref.Name)
                    $fields[$name] = 1 + [int]$fields[$name]
                }
                [ordered]@{frameworkVersion=$assembly.Version.ToString(); instanceFields=$fields}
            }
            $setters = foreach ($handle in $meta.MemberReferences) {
                $member = $meta.GetMemberReference($handle)
                if ($member.Parent.Kind -ne 'TypeReference') { continue }
                $ref = $meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$member.Parent)
                if ($meta.GetString($ref.Namespace) -ne 'System.Windows.Forms' -or $meta.GetString($ref.Name) -ne 'Form') { continue }
                $name = $meta.GetString($member.Name)
                if ($name -in 'set_ControlBox','set_FormBorderStyle','set_MinimizeBox','set_MaximizeBox','set_MainMenuStrip') { $name }
            }
            [ordered]@{sha256=$pair.Key; directForms=@($forms); imageFormSetterReferences=@($setters | Sort-Object -Unique)}
        } finally { $pe.Dispose() }
    } finally { $stream.Dispose() }
}
[ordered]@{
    scope='Direct Form base types and declared instance fields. No control hierarchy, setter values or window roles inferred. No target loaded.'
    records=@($records)
} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $OutputFile -Encoding utf8
