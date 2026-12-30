#requires -Version 7.5
# Read type and title-control references only for additional managed GUI entries.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
$batch=Join-Path $Folder 'shortcut-supplement'
$metadata=Get-Content -Raw -LiteralPath (Join-Path $batch 'review-groups.json') | ConvertFrom-Json -DateKind String
$records=@(foreach($item in $metadata.records) {
    if (!$item.managed -or $item.subsystem -ne 'WindowsGui') {continue}
    $stream=[IO.File]::OpenRead($item.path)
    $reader=[Reflection.PortableExecutable.PEReader]::new($stream)
    try {
        $meta=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        $windows=@(foreach ($handle in $meta.TypeDefinitions) {
            $type=$meta.GetTypeDefinition($handle)
            $base=$type.BaseType
            $depth=0
            while (!$base.IsNil -and $base.Kind -eq 'TypeDefinition' -and ++$depth -lt 64) {
                $base=$meta.GetTypeDefinition([Reflection.Metadata.TypeDefinitionHandle]$base).BaseType
            }
            if ($base.Kind -ne 'TypeReference') {continue}
            $ref=$meta.GetTypeReference([Reflection.Metadata.TypeReferenceHandle]$base)
            $parent=$meta.GetString($ref.Namespace)+'.'+$meta.GetString($ref.Name)
            if ($parent -in 'System.Windows.Forms.Form','System.Windows.Window','System.Windows.Controls.Ribbon.RibbonWindow') {
                [ordered]@{name=$meta.GetString($type.Name);base=$parent}
            }
        })
        $members=@(foreach ($handle in $meta.MemberReferences) {
            $ref=$meta.GetMemberReference($handle)
            $name=$meta.GetString($ref.Name)
            if ($name -match '^(get_|set_)(ControlBox|ShowIcon|FormBorderStyle|MainMenuStrip|WindowStyle|ExtendsContentIntoTitleBar|.*(TitleBar|Caption|NonClient).*)$') {
                $name
            }
        })
        $libraries=@(foreach ($handle in $meta.AssemblyReferences) {
            $name=$meta.GetString($meta.GetAssemblyReference($handle).Name)
            if ($name -match 'Windows.Forms|PresentationFramework|WinToolbars|Ribbon|WinUI') {$name}
        })
        [ordered]@{path=$item.path; machine=$item.machine; windows=$windows; references=$libraries;
            titleMembers=@($members|Sort-Object -Unique);verified=$false}
    } finally { $reader.Dispose(); $stream.Dispose() }
})
[ordered]@{inventoryTime=$metadata.capturedAt;records=$records
    note='Local type inheritance and assembly-level API references only. No program launch, window role or actual title verified.'} |
    ConvertTo-Json -Depth 7 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $batch 'managed-windows.json')
$records | ForEach-Object { [IO.Path]::GetFileName($_.path)+' forms='+$_.windows.Count+' references='+($_.references -join ',') }

