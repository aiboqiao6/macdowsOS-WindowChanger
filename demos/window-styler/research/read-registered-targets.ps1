#requires -Version 7.0
# Supplement missing display icons without running any registration command.
# Read the cached MSI File table and installed component paths. Never invoke
# an installer, advertised shortcut, product repair or application entry.
param([Parameter(Mandatory)][string]$Folder, [switch]$MissingComponents)
$ErrorActionPreference = 'Stop'
$folderPath = (Resolve-Path -LiteralPath $Folder).Path
$inventory = Get-Content -LiteralPath (Join-Path $folderPath 'frameworks.json') -Raw -Encoding utf8 | ConvertFrom-Json
$pending = @($inventory.unresolved | Where-Object { $_[0] -eq 'registration-icon' } | ForEach-Object { $_[1] })
if ($MissingComponents) {
    $prior = Get-Content -LiteralPath (Join-Path $folderPath 'registered-targets.json') -Raw | ConvertFrom-Json
    if ($prior.capturedAt -ne $inventory.capturedAt) {throw 'Inventory timestamp mismatch'}
    $targets = @($prior.records | Where-Object { $_.source -eq 'msi-component' -and $_.unresolvedFiles.Count })
    $pending = @($targets.name)
    if (-not ('InventoryMsi' -as [type])) {
        Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class InventoryMsi {
    [DllImport("msi.dll", CharSet=CharSet.Unicode, ExactSpelling=true)]
    public static extern uint MsiQueryComponentStateW(string product, IntPtr sid,
        uint context, string component, out int state);
}
"@
    }
}
$roots = @('HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
    'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*',
    'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*')
$entries = @(Get-ItemProperty -Path $roots -ErrorAction SilentlyContinue |
    Where-Object { $_.DisplayName -and $pending -contains $_.DisplayName })

function Test-LocalTarget([string]$Path) {
    if ($Path -notmatch '^[A-Za-z]:\\' -or $Path.Contains('..')) {return $false}
    $drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($Path))
    if ($drive.DriveType -ne 'Fixed') {return $false}
    $item = [IO.FileInfo]::new($Path)
    if (!$item.Exists -or $item.LinkTarget) {return $false}
    for ($dir = $item.Directory; $dir; $dir = $dir.Parent) {
        if ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) {return $false}
    }
    return $true
}

function Read-ProductFiles([string]$Code, $Row) {
    $cache = $installer.ProductInfo($Code, 'LocalPackage')
    if (!(Test-LocalTarget $cache) -or [IO.Path]::GetExtension($cache) -ne '.msi') {
        throw 'No local MSI database'
    }
    $database = $installer.OpenDatabase($cache, 0)
    $query = $null
    try {
        $sql = 'SELECT `File`.`FileName`, `Component`.`ComponentId` FROM `File`, `Component` WHERE `File`.`Component_` = `Component`.`Component`'
        if ($MissingComponents) {
            $sql = 'SELECT `File`.`FileName`, `Component`.`ComponentId`, `Component`.`Component`, `Component`.`Condition`, `FeatureComponents`.`Feature_` FROM `File`, `Component`, `FeatureComponents` WHERE `File`.`Component_` = `Component`.`Component` AND `FeatureComponents`.`Component_` = `Component`.`Component`'
        }
        $query = $database.OpenView($sql)
        [void]$query.Execute()
        while ($file = $query.Fetch()) {
            try {
                $leaf = ($file.StringData(1) -split '\|')[-1]
                if ($leaf -notmatch '\.exe$' -or $leaf -ne [IO.Path]::GetFileName($leaf)) {continue}
                $component = $file.StringData(2)
                if ($MissingComponents) {
                    if ($leaf -notin $Row.unresolvedFiles) {continue}
                    $state = -1
                    $rc = if ($component) {
                        [InventoryMsi]::MsiQueryComponentStateW($Code, [IntPtr]::Zero, 4, $component, [ref]$state)
                    }
                    $feature = $file.StringData(5)
                    [pscustomobject]@{
                        name=$Row.name; file=$leaf; component=$file.StringData(3); condition=$file.StringData(4)
                        feature=$feature; featureState=$installer.FeatureState($Code, $feature)
                        result=$rc; componentState=if ($rc -eq 0) {$state}
                    }
                    continue
                }
                $key = if ($component) { $installer.ComponentPath($Code, $component) }
                $filePath = if ($key -match '^[A-Za-z]:\\') {
                    [IO.Path]::Combine([IO.Path]::GetDirectoryName($key), $leaf)
                }
                if ($filePath -and (Test-LocalTarget $filePath)) { $filePath }
                else { $Row.unresolvedFiles += $leaf }
            } finally { [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($file) }
        }
    } finally {
        if ($query) {
            [void]$query.Close()
            [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($query)
        }
        [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($database)
    }
}

function Read-RegisteredDirectory([string]$Value) {
    if ($Value -notmatch '^\s*"?([a-z]:\\[^"]+?\.exe)(?:"|\s|$)') { throw 'No local executable directory' }
    $file = $Matches[1]
    if (!(Test-LocalTarget $file)) { throw 'Missing or nonlocal registration path' }
    $base = [IO.Path]::GetDirectoryName($file)
    if ($base -in @($env:WINDIR, "$env:WINDIR\System32", "$env:WINDIR\SysWOW64",
            $env:ProgramFiles, ${env:ProgramFiles(x86)}, [IO.Path]::GetPathRoot($file))) { throw 'Shared directory' }
    foreach ($item in Get-ChildItem -LiteralPath $base -Filter '*.exe' -File) {
        if (Test-LocalTarget $item.FullName) { $item.FullName }
    }
}

$installer = New-Object -ComObject WindowsInstaller.Installer
try {
    if ($MissingComponents) {
        $facts = @(foreach ($target in $targets) {
            $machine = @($entries | Where-Object { $_.DisplayName -eq $target.name -and
                $_.PSPath -like '*::HKEY_LOCAL_MACHINE\*' -and $_.WindowsInstaller -eq 1 })
            if ($machine.Count -ne 1) {throw "No unique machine registration for $($target.name)"}
            $found = @(Read-ProductFiles $machine[0].PSChildName $target)
            if (@($target.unresolvedFiles | Where-Object {$_ -notin $found.file}).Count) {
                throw "Could not map all files of $($target.name)"
            }
            $found
        })
        $dest = Join-Path $folderPath 'registration-supplement'
        [void][IO.Directory]::CreateDirectory($dest)
        [ordered]@{
            capturedAt=$inventory.capturedAt; checkedAt=[DateTimeOffset]::Now.ToString('o')
            context='machine'; records=$facts
        } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $dest 'component-states.json') -Encoding utf8
        $facts | Format-Table file, feature, featureState, condition, result, componentState
        return
    }
    $records = @(foreach ($entry in $entries) {
        $msi = $entry.WindowsInstaller -eq 1
        $row = [ordered]@{
            name=$entry.DisplayName
            source=if ($msi) {'msi-component'} else {'registered-directory'}
            files=@()
            unresolvedFiles=@()
        }
        try {
            $paths = if ($msi) { Read-ProductFiles $entry.PSChildName $row }
                     else { Read-RegisteredDirectory $entry.UninstallString }
            $row.files = @($paths | Where-Object { $_ } | Sort-Object -Unique)
        } catch { $row.error = $_.Exception.Message }
        [pscustomobject]$row
    })
} finally { [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($installer) }

[ordered]@{
    capturedAt=$inventory.capturedAt
    checkedAt=[DateTimeOffset]::Now.ToString('o')
    missing=@($pending | Where-Object {$_ -notin $entries.DisplayName})
    records=$records
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $folderPath 'registered-targets.json') -Encoding utf8
$records | ForEach-Object { '{0} files={1} pending={2} {3}' -f $_.name, $_.files.Count, $_.unresolvedFiles.Count, $_.error }
