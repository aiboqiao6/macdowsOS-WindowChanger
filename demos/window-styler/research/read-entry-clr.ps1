#requires -Version 7.5
# Inventory CLR entry points without loading or starting the target. A GUI
# subsystem alone does not tell us whether the program owns a title bar.
param([Parameter(Mandatory)][string]$Manifest,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$source=Get-Content -LiteralPath $Manifest -Raw | ConvertFrom-Json -AsHashtable
$rows=@($source.groups.files | Where-Object gui)
foreach($pair in $source.replacements.GetEnumerator()){
    if($pair.Value.gui){ $rows+=@{path=$pair.Key;sha256=$pair.Value.sha256} }
}
$groups=@($rows | Group-Object -Property {$_.sha256})
if($groups.Count -ne $source.summary.currentGroups -or $rows.Count -ne $source.summary.currentPaths){
    throw 'Manifest coverage mismatch'
}
$records=foreach($group in $groups){
    $file=Get-Item -LiteralPath $group.Group[0].path
    if($file.PSDrive.DisplayRoot -or $file.PSDrive.Name.Length -ne 1 -or
       [IO.DriveInfo]::new($file.PSDrive.Root).DriveType -ne 'Fixed' -or
       ($file.Attributes -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Offline))){
       throw 'Expected ordinary local file'
    }
    $stream=$file.OpenRead()
    try {
        if((Get-FileHash -InputStream $stream).Hash -ne $group.Name){throw "Image changed: $file"}
        $stream.Position=0
        $pe=[Reflection.PortableExecutable.PEReader]::new($stream)
        try {
            if(!$pe.HasMetadata){continue}
            $md=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
            $cor=$pe.PEHeaders.CorHeader
            $methods=foreach($h in $md.MethodDefinitions){
                $method=$md.GetMethodDefinition($h)
                $type=$md.GetTypeDefinition($method.GetDeclaringType())
                $id=$md.GetString($type.Name)+'::'+$md.GetString($method.Name)
                if($method.Attributes -band [Reflection.MethodAttributes]::PinvokeImpl){'native '+$id}
                if([Reflection.Metadata.Ecma335.MetadataTokens]::GetToken([Reflection.Metadata.EntityHandle]$h) -eq $cor.EntryPointTokenOrRelativeVirtualAddress){'entry '+$id}
                if($method.Attributes -band [Reflection.MethodAttributes]::Abstract){continue}
                if($method.RelativeVirtualAddress -eq 0){'external '+$id}
            }
            $refs=foreach($h in $md.MemberReferences){
                $ref=$md.GetMemberReference($h)
                $parent=$ref.Parent.Kind.ToString()
                if($parent -eq 'TypeReference'){
                    $type=$md.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$ref.Parent)
                    $parent=$md.GetString($type.Namespace)+'.'+$md.GetString($type.Name)
                }
                $parent+'::'+$md.GetString($ref.Name)
            }
            [ordered]@{
                sha256=$group.Name;paths=@($group.Group.path);flags=$cor.Flags.ToString()
                assemblies=@(foreach($h in $md.AssemblyReferences){$md.GetString($md.GetAssemblyReference($h).Name)})
                methods=@($methods);references=@($refs | Sort-Object -Unique)
                types=@(foreach($h in $md.TypeDefinitions){$md.GetString($md.GetTypeDefinition($h).Name)})
            }
        } finally {$pe.Dispose()}
    } finally {$stream.Dispose()}
}
[ordered]@{source=(Split-Path $Manifest -Leaf);sourceHash=(Get-FileHash $Manifest).Hash
    groups=$groups.Count;paths=$rows.Count;managed=@($records).Count;records=@($records)
    scope='One digest-verified file per group. Metadata only, no automatic headless classification.'
} | ConvertTo-Json -Depth 8 | Out-File -LiteralPath $Output -NoClobber -Encoding utf8
