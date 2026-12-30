#requires -Version 7.5
# Merge local inventory evidence only. No launches, title text, geometry, or adapter decisions.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
$Folder=(Resolve-Path -LiteralPath $Folder).Path
function Read-InventoryPart([string]$Name) {
    $data=Get-Content -LiteralPath (Join-Path $Folder $Name) -Raw | ConvertFrom-Json -DateKind String
    if ($stamp -and $stamp -ne ($data.capturedAt ?? $data.inventoryTime)) {throw "Mixed inventory at $Name"}
    $data
}
$stamp=$null
$inventory=Read-InventoryPart 'expanded-title-evidence.json'
$stamp=$inventory.capturedAt
$imports=Read-InventoryPart 'ui-entrypoints.json'
$roles=Read-InventoryPart 'entry-role-review.json'
$shortcuts=Read-InventoryPart 'shortcut-supplement/frameworks.json'

function Read-ManagedEntry([string]$Path,[string]$Digest) {
    if ($Path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($Path.Substring(0,1)).DriveType -ne 'Fixed') {
        throw 'Expected a local inventory'
    }
    $stream=[IO.File]::OpenRead($Path)
    $reader=$null
    try {
        $reader=[Reflection.PortableExecutable.PEReader]::new($stream)
        if (!$reader.HasMetadata) {return}
        if ((Get-FileHash -LiteralPath $Path).Hash -ne $Digest) {throw "Changed file $Path"}
        $token=$reader.PEHeaders.CorHeader.EntryPointTokenOrRelativeVirtualAddress
        if (($token -band 0xff000000) -ne 0x06000000) {return}
        $meta=[Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($reader)
        $method=$meta.GetMethodDefinition([Reflection.Metadata.Ecma335.MetadataTokens]::MethodDefinitionHandle($token -band 0xffffff))
        $owner=$meta.GetTypeDefinition($method.GetDeclaringType())
        $refs=@(foreach ($handle in $meta.AssemblyReferences) {
            $meta.GetString($meta.GetAssemblyReference($handle).Name)
        })
        $types=@(foreach ($handle in $meta.TypeReferences) {
            $ref=$meta.GetTypeReference($handle)
            $name=$meta.GetString($ref.Namespace)+'.'+$meta.GetString($ref.Name)
            if ($name -match '\.(Form|Window|ServiceBase|OleDbConnection|DbConnection|Application|MessageBox|TaskDialog)$') {$name}
        })
        [pscustomobject]@{entry=$meta.GetString($owner.Name)+'.'+$meta.GetString($method.Name)
            assemblies=@($refs | Sort-Object -Unique); types=@($types | Sort-Object -Unique)}
    } finally {
        if ($reader) {$reader.Dispose()}
        $stream.Dispose()
    }
}
$entries=@(foreach ($group in $inventory.unresolvedGroups) {
    $match=$imports.records | Where-Object {$_.sha256 -eq $group.sha256 -and $_.machine -eq $group.machine}
    $package=$roles.hiddenPackageEntries | Where-Object {$_.path -in $group.paths}
    $target=$shortcuts.links | Where-Object {$_.launcher -in $group.paths}
    $managed=Read-ManagedEntry $group.paths[0] $group.sha256
    $hint=if ($package) {'unlisted-package'}
        elseif ($target) {'shortcut-launcher'}
        elseif ($managed.assemblies -match 'Windows.Forms|PresentationFramework|Microsoft.UI.Xaml') {'managed-ui-reference'}
        elseif ($managed.assemblies -match '\.ServiceRuntime$') {'managed-service-runtime'}
        elseif ($managed.types -match '^System\.Data\..*Connection$') {'managed-data-connection'}
        elseif ($match.executionLevelHint -in 'requireAdministrator','highestAvailable') {'higher-execution-level-hint'}
        elseif ($match.hints.'window-class') {'window-class-imports'}
        elseif ($match.hints.'shell-launch') {'shell-launch-imports'}
        elseif ($match.description -match '\bBootstrapper\b') {'bootstrapper-description'}
        else {'unresolved'}
    [pscustomobject][ordered]@{machine=$group.machine; sha256=$group.sha256; paths=$group.paths; hint=$hint
        managed=$managed; shortcutTarget=$target.file; layoutVerified=$false}
})
# Match each title report to its own run's window handle. Group by UI structure,
# owner role and declared commands, never by executable, PID or window text.
$failures=[Collections.Generic.List[object]]::new()
$observations=@(foreach ($dir in $Folder,(Join-Path $Folder 'shortcut-supplement')) {
    foreach ($file in Get-ChildItem -LiteralPath $dir -Filter '*.log' -File) {
        $log=Get-Content -LiteralPath $file.FullName -Raw
        if ($log -notmatch 'observation-ms=\d+ active-root=0') {continue}
        $source=[IO.Path]::GetRelativePath($Folder,$file.FullName).Replace('\','/')
        if ($log -match 'launch error (\d+)') {
            $failures.Add([ordered]@{source=$source;error=[int]$Matches[1]})
            continue
        }
        $reports=Join-Path $dir $file.BaseName
        $pattern='(?m)^  window-type; class=(.*?) ownerClass=.*? childPaths=(\d+) hwnd=(\d+) ownerHwnd=(\d+)\r?\n((?:    child-path=.*(?:\r?\n|$))*)'
        foreach ($record in [regex]::Matches($log,$pattern)) {
            $cls=$record.Groups[1].Value
            $hwnd=$record.Groups[3].Value
            $owned=$record.Groups[4].Value -ne '0'
            $children=$record.Groups[5].Value
            $family=if ($cls -like 'WindowsForms*') {'Windows Forms'}
                elseif ($children -match 'UIRibbonCommandBarDock' -and $children -match 'Afx') {'MFC / Windows Ribbon'}
                elseif ($cls -eq 'NUIDialog' -and $children -match 'NetUIHWND') {'NetUI'}
                elseif ($cls -match '^T[A-Za-z]' -and $children -match 'child-path=T(Panel|PageControl)') {'VCL'}
                elseif ($cls -eq '#32770') {'Win32 dialog'}
                else {'unclassified native'}
            $files=@(Get-ChildItem -LiteralPath $reports -Filter "*-$hwnd.json" -File -ErrorAction SilentlyContinue)
            $data=$null; $report=$null
            if ($files.Count -eq 1) {
                $data=Get-Content -LiteralPath $files[0].FullName -Raw | ConvertFrom-Json
                if ($data.captionCommandSources.hwnd -ne [long]$hwnd) {throw "Report mismatch in $source"}
                $report=[IO.Path]::GetRelativePath($Folder,$files[0].FullName).Replace('\','/')
            }
            $commands=@(foreach ($command in $data.captionCommandSources.commands) {
                if ($command.state -band 0x8000) {continue}
                $name=switch ($command.role) {
                    20 {'close'} 8 {'minimize'} 9 {'maximize-restore'} default {"role-$($command.role)"}
                }
                $name + $(if ($command.state -band 1) {'-unavailable'} else {''})
            })
            $role=if ($owned) {'owned'} else {'top-level'}
            $signature=if (!$data -or !$data.captionCommandSources.titleInfoResponded) {'unknown'} else {$commands -join ','}
            [pscustomobject]@{family=$family; role=$role; captionRoles=$signature; source=$source; report=$report
                childPaths=[int]$record.Groups[2].Value; titleCandidates=$data.titleCandidates; layoutVerified=$false}
        }
    }
})
function Get-Counts($Values,[string[]]$Keys) {
    @(foreach ($group in $Values | Group-Object -Property $Keys) {
        [ordered]@{key=$group.Name; count=$group.Count}
    })
}
$result=[ordered]@{
    inventoryTime=$stamp
    scope='Evidence for triage only. A helper or an import hint does not prove absence or presence of windows. Caption roles are title-info reports, not a layout contract.'
    staticGroups=@(Get-Counts $entries @('hint'))
    observedGroups=@(Get-Counts $observations @('family','role','captionRoles'))
    blockedLaunches=$failures; observations=$observations; entries=$entries
}
$result | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath (Join-Path $Folder 'window-roles.json') -Encoding utf8
"Groups=$($entries.Count) observed=$($observations.Count) launchErrors=$($failures.Count)"
