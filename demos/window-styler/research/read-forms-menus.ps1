#requires -Version 7.5
# Resolve direct Windows Forms menu and MDI calls, without loading applications.
param([Parameter(Mandatory)][string]$Folder,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
Add-Type -Path @("$PSScriptRoot/winforms-title/ReadTitleLayout.cs","$PSScriptRoot/winforms-title/ReadOwnedForms.cs")
$seen=@{}
$inputs=@(Get-ChildItem -LiteralPath $Folder -Recurse -File -Filter forms-layouts.json)
if (!$inputs.Count) { throw 'No Forms inventories found' }
foreach ($file in $inputs) {
    $inventory=Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json
    foreach ($entry in $inventory.records) {
        if ($seen.ContainsKey($entry.sha256)) { continue }
        $path=$entry.files[0]
        if ($path -notmatch '^[A-Za-z]:\\' -or (Get-FileHash -LiteralPath $path).Hash -ne $entry.sha256) {
            throw "Inventory changed for $path"
        }
        $seen[$entry.sha256]=[ordered]@{
            file=[IO.Path]::GetFileName($path)
            sha256=$entry.sha256
            forms=$entry.forms.Count
            calls=[WindowChanger.Inventory.OwnedForms]::MenuCalls($path)
        }
    }
}
[ordered]@{
    inventories=$inputs.Count
    assemblies=$seen.Count
    forms=($seen.Values | ForEach-Object { $_.forms } | Measure-Object -Sum).Sum
    scope='Direct IL calls in inventoried form assemblies only. Dynamic calls and other assemblies are outside this check.'
    records=@($seen.Values | Sort-Object { $_.sha256 })
} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $Output -Encoding utf8NoBOM
Get-Content -LiteralPath $Output -First 5
