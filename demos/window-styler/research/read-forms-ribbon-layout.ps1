#requires -Version 7.5
param([Parameter(Mandatory)][string]$Folder, [string]$WindowTree)
$ErrorActionPreference = 'Stop'
$folder = (Resolve-Path -LiteralPath $Folder).Path
$inventory = Get-Content -LiteralPath "$folder/forms-ribbon.json" -Raw | ConvertFrom-Json -DateKind String
if (!('WindowChanger.Inventory.RibbonLayout' -as [type])) {
    Add-Type -Path @("$PSScriptRoot/winforms-title/ReadTitleLayout.cs", "$PSScriptRoot/winforms-title/ReadRibbonLayout.cs")
}
$records = foreach ($library in $inventory.libraries) {
    $file = Get-Item -LiteralPath $library.sources[0].module
    if ($file.FullName -notmatch '^[A-Za-z]:[\\/]' -or $file.PSDrive.DisplayRoot -or
        [IO.DriveInfo]::new($file.FullName.Substring(0,1)).DriveType -ne 'Fixed' -or
        ($file.Attributes -band [IO.FileAttributes]'ReparsePoint,Offline') -or
        (Get-FileHash -LiteralPath $file.FullName).Hash -ne $library.sha256) { throw 'Local toolbar inventory changed' }
    [ordered]@{ assembly=$library.assembly; version=$library.version; sha256=$library.sha256
        types=[WindowChanger.Inventory.RibbonLayout]::Inspect($file.FullName) }
}
$captions=@()
$tree=$null
if ($WindowTree) {
    $tree = Get-Content -LiteralPath $WindowTree -Raw | ConvertFrom-Json
    if (!$tree.frameworkTree -or $tree.hr -or $tree.exhausted -or $tree.navigationFailures) {
        throw 'Expected a complete framework tree'
    }
    $roots=@($tree.elements.Where({$_.parent -eq 0}))
    if ($roots.Count -ne 1 -or $roots[0].framework -ne 'WinForm') {throw 'Expected one WinForms window'}
    $captions=@(foreach ($caption in $tree.elements.Where({$_.controlType -eq 50037})) {
        $children=@($tree.elements.Where({$_.parent -eq $caption.id}))
        [ordered]@{ id=$caption.id; direct=$caption.parent -eq $roots[0].id; offscreen=$caption.offscreen
            childRoles=@($children | ForEach-Object { $_.controlType }); visibleButtons=@($children.Where({!$_.offscreen -and $_.controlType -eq 50000})).Count
            visibleToolbars=@($children.Where({!$_.offscreen -and $_.controlType -eq 50021})).Count }
    })
}
[ordered]@{ inventory=$inventory.inventory; libraries=@($records); treePid=$tree.pid; captions=$captions
    note='Public member names and distinct direct layout calls only. No execution, visual ordering or caption ownership inferred.'
} | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath "$folder/forms-ribbon-layout.json" -Encoding utf8
