#requires -Version 7.5
param([Parameter(Mandatory)][string]$Inventory, [Parameter(Mandatory)][string]$OutputFile)
$ErrorActionPreference='Stop'
$record=Get-Content -LiteralPath $Inventory -Raw | ConvertFrom-Json
$file=Get-Item -LiteralPath $record.source
if ($file.PSDrive.DisplayRoot -or $file.FullName -notmatch '^[A-Za-z]:' -or
    [IO.DriveInfo]::new($file.FullName.Substring(0,1)).DriveType -ne 'Fixed' -or
    ($file.Attributes -band [IO.FileAttributes]'ReparsePoint,Offline') -or
    (Get-FileHash -LiteralPath $file.FullName).Hash -ne $record.sha256) { throw 'Caller inventory changed' }
Add-Type -Path @("$PSScriptRoot/../winforms-title/ReadTitleLayout.cs", "$PSScriptRoot/../winforms-title/ReadRibbonLayout.cs")
[ordered]@{sha256=$record.sha256
    roles=[WindowChanger.Inventory.RibbonLayout]::InspectCaller($file.FullName)
    scope='Declared forms, typed manager and dock fields, direct construction and configuration calls. No execution or reflection at runtime.'
} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $OutputFile -Encoding utf8
