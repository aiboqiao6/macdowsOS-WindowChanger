#requires -Version 7.5
# Scan IL only. No application entry points or target assemblies are loaded.
param([Parameter(Mandatory)][string]$Folder,[Parameter(Mandatory)][string]$Output,
      [string[]]$Inventories=@('forms-layouts.json','directory-supplement/forms-layouts.json'))
$ErrorActionPreference='Stop'
Add-Type -Path @("$PSScriptRoot/winforms-title/ReadTitleLayout.cs","$PSScriptRoot/winforms-title/ReadOwnedForms.cs")
$seen=@{}
foreach ($file in $Inventories) {
    $inventory=Get-Content (Join-Path $Folder $file) -Raw | ConvertFrom-Json
    foreach($entry in $inventory.records) {
        if ($seen.ContainsKey($entry.sha256)) {continue}
        $path=$entry.files[0]
        if ($path -notmatch '^[A-Za-z]:\\' -or (Get-FileHash -LiteralPath $path).Hash -ne $entry.sha256) {
            throw "Inventory changed for $path"
        }
        $seen[$entry.sha256]=[ordered]@{
            file=[IO.Path]::GetFileName($path)
            sha256=$entry.sha256
            forms=$entry.forms.Count
            frames=[WindowChanger.Inventory.OwnedForms]::FrameChanges($path)
        }
    }
}
@($seen.Values | Sort-Object sha256) | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Output -Encoding utf8
