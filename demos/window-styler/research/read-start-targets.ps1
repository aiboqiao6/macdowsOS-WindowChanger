# Read desktop shortcut targets from the shell namespace. Keep this as a
# separate input so that old inventories can be enriched without relaunching.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference = 'Stop'
$folderPath = (Resolve-Path -LiteralPath $Folder).Path
$source = Get-Content -LiteralPath (Join-Path $folderPath 'software.json') -Raw -Encoding utf8 | ConvertFrom-Json
$wanted = @{}
foreach ($record in $source.startEntries) { $wanted[$record.AppID] = $true }
$shell = New-Object -ComObject Shell.Application
$apps = $shell.NameSpace('shell:AppsFolder')
try {
    $targets = @(foreach ($item in $apps.Items()) {
        if (!$wanted.ContainsKey($item.Path)) { continue }
        $target = $item.ExtendedProperty('System.Link.TargetParsingPath')
        if ($target) { [pscustomobject]@{ appId = $item.Path; target = $target } }
    })
}
finally {
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($apps)
}
# Advertised shortcuts can report an icon path. Read the registered component
# key path without advertising, repairing, resolving or executing any product.
$missing = @($source.shortcuts | Where-Object { !$_.target -or $_.target -like '*.ico' } | ForEach-Object name)
$installer = New-Object -ComObject WindowsInstaller.Installer
try {
    $roots = @([Environment]::GetFolderPath('Programs'), [Environment]::GetFolderPath('CommonPrograms'))
    $links = @(foreach ($link in Get-ChildItem -LiteralPath $roots -Filter '*.lnk' -File -Recurse) {
        if ($link.BaseName -notin $missing) { continue }
        $item = $shell.NameSpace($link.DirectoryName).ParseName($link.Name)
        if (!$item) { continue }
        $id = $item.ExtendedProperty('System.AppUserModel.ID')
        $target = $null
        try {
            $record = $installer.ShortcutTarget($link.FullName)
            if ($record) { $target = $installer.ComponentPath($record.StringData(1), $record.StringData(3)) }
        } catch [System.Runtime.InteropServices.COMException] { }
        if ($id -or $target) {
            [pscustomobject]@{name=$link.BaseName; appId=$id; componentPath=$target}
        }
    })
}
finally {
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($installer)
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($shell)
}
[ordered]@{ capturedAt = [DateTime]::UtcNow.ToString('o'); targets = $targets; shortcuts = $links } |
    ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $folderPath 'start-targets.json') -Encoding utf8
