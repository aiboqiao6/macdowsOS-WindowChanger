#requires -Version 7.5
# Reconcile missing AppX sources without activating or repairing applications.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference = 'Stop'
$software = Get-Content -Raw -LiteralPath (Join-Path $Folder 'software.json') | ConvertFrom-Json -DateKind String
$inventory = Get-Content -Raw -LiteralPath (Join-Path $Folder 'frameworks.json') | ConvertFrom-Json -DateKind String
if ($software.capturedAt -ne $inventory.capturedAt) { throw 'Mixed inventory dates' }
$gaps = @($inventory.unresolved | Where-Object { $_[0] -in 'manifest-unavailable','no-manifest-application','start' })
$shell = New-Object -ComObject Shell.Application
$apps = $shell.NameSpace('shell:AppsFolder')
try {
    $links = @(foreach ($gap in $gaps) {
        if ($gap[0] -ne 'start') { continue }
        foreach ($start in $software.startEntries | Where-Object Name -EQ $gap[1]) {
            $item = $apps.ParseName($start.AppID)
            if (!$item -or $item.ExtendedProperty('System.AppUserModel.ID') -ne $start.AppID) { throw 'Unresolved application ID' }
            [pscustomobject]@{appId=$start.AppID
                package=$item.ExtendedProperty('System.AppUserModel.PackageFullName')
                folder=$item.ExtendedProperty('System.AppUserModel.PackageInstallPath')
                target=$item.ExtendedProperty('System.Link.TargetParsingPath')}
        }
    })
} finally {
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($apps)
    [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($shell)
}
$packages = @(foreach ($gap in $gaps) {
    if ($gap[0] -eq 'start') { continue }
    $package = @($software.packages | Where-Object Name -EQ $gap[1])
    if ($package.Count -ne 1) { throw 'Package count changed' }
    $pkg = $package[0]
    $related = @($links | Where-Object package -EQ $pkg.PackageFullName)
    $paths = @(@($pkg.InstallLocation) + @($related | ForEach-Object folder) | Where-Object { $_ } | Sort-Object -Unique)
    $results = @(foreach ($path in $paths) {
        if ($path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($path.Substring(0,1)).DriveType -ne 'Fixed') { throw 'Nonlocal path' }
        try { $dir = Get-Item -LiteralPath $path -Force -ErrorAction Stop }
        catch [System.Management.Automation.ItemNotFoundException] {
            [pscustomobject]@{path=$path; status='directory-not-found'}
            continue
        }
        $manifest = Join-Path $dir.FullName 'AppxManifest.xml'
        [xml]$xml = Get-Content -LiteralPath $manifest -Raw
        if ($xml.Package.Identity.Name -ne $pkg.Name) { throw 'Package identity changed' }
        $payload = @(Get-ChildItem -LiteralPath $dir.FullName -Force -Recurse -File)
        [pscustomobject]@{path=$path; status='manifest-read'
            applications=$xml.SelectNodes('//*[local-name()="Application"]').Count
            extensions=$xml.SelectNodes('//*[local-name()="Extension"]').Count
            capabilities=@($xml.SelectNodes('//*[local-name()="Capability"]') | ForEach-Object Name)
            files=$payload.Count; executables=@($payload | Where-Object Extension -In '.exe','.dll','.com' | ForEach-Object Name)}
    })
    [pscustomobject]@{package=$pkg.PackageFullName; reason=$gap[0]; appIds=@($related | ForEach-Object appId); folders=$results; verified=$false}
})
if (($links.Count + $packages.Count) -ne $gaps.Count) { throw 'Incomplete source reconciliation' }
[ordered]@{inventoryTime=$inventory.capturedAt; checkedAt=[DateTimeOffset]::Now.ToString('o')
    sourceRecords=$gaps.Count; links=$links; packages=$packages} | ConvertTo-Json -Depth 8 |
    Set-Content -Encoding utf8 -LiteralPath (Join-Path $Folder 'package-gaps.json')
