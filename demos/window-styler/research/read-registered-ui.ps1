#requires -Version 7.5
# Static entry points only. Do not run shell commands or store their arguments.
param([Parameter(Mandatory)][string]$Folder, [Parameter(Mandatory)][string]$OutputPath)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')
if (Test-Path -LiteralPath $OutputPath) { throw 'Choose a new report name' }
$known=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$base=Get-Content -LiteralPath "$Folder/directory-title-evidence.json" -Raw | ConvertFrom-Json -DateKind String
$gui=$base.summary.bySubsystem.WindowsGui
foreach ($item in $base.records) { [void]$known.Add($item.path) }
foreach ($name in 'deeper-imports','remaining-imports') {
    $report=Get-Content -LiteralPath "$Folder/$name.json" -Raw | ConvertFrom-Json -DateKind String
    if ($report.inventoryTime -ne $base.capturedAt) { throw 'Mixed inventory dates' }
    foreach ($item in $report.records) {
        if (!$known.Add($item.path)) { throw 'Duplicate in input inventories' }
        ++$gui
    }
}
$targets=@{}
$stats=[ordered]@{priorPaths=$known.Count; priorGui=$gui; entries=0; noDirectTarget=0; unreadableKeys=0}
function Add-RegisteredTarget([string]$Value, [string]$Source) {
    ++$stats.entries
    $token=$Value.Trim()
    if ($token -match '^"([^"]+\.exe)"(?:\s|$)') { $token=$Matches[1] }
    elseif ($Source -ne 'AppPaths' -and $token -match '^([^\s"]+\.exe)(?:\s|$)') { $token=$Matches[1] }
    elseif ($Source -ne 'AppPaths' -or $token -notmatch '^[^"]+\.exe$') { ++$stats.noDirectTarget; return }
    # Leave architecture-dependent variables unresolved in the two registry views.
    if ($token -match '^%(SystemRoot|windir)%\\') { $token=$env:windir+$token.Substring($Matches[0].Length-1) }
    if ($token -notmatch '^[a-z]:\\[^"%:*\?<>|]+\.exe$' -or $token -match '(^|\\)\.\.?(\\|$)') {
        ++$stats.noDirectTarget
        return
    }
    $path=[IO.Path]::GetFullPath($token)
    if (!$targets.ContainsKey($path)) { $targets[$path]=@{} }
    $targets[$path][$Source]=$true
}
function Test-RegisteredImage([string]$Path) {
    if ([IO.DriveInfo]::new([IO.Path]::GetPathRoot($Path)).DriveType -ne 'Fixed') { return $false }
    $parts=[Collections.Generic.Stack[string]]::new()
    for ($part=$Path; $part; $part=[IO.Path]::GetDirectoryName($part)) { $parts.Push($part) }
    foreach ($part in $parts) {
        if ([int][IO.File]::GetAttributes($part) -band 0x441400) { return $false }
    }
    return [IO.File]::Exists($Path)
}
foreach ($hive in 'LocalMachine','CurrentUser') {
    foreach ($view in 'Registry64','Registry32') {
        $root=[Microsoft.Win32.RegistryKey]::OpenBaseKey($hive,$view)
        try {
            foreach ($source in 'AppPaths','Applications') {
                $keyName=if ($source -eq 'AppPaths') { 'Software\Microsoft\Windows\CurrentVersion\App Paths' }
                    else { 'Software\Classes\Applications' }
                $key=$root.OpenSubKey($keyName)
                if (!$key) { continue }
                try {
                    foreach ($exe in $key.GetSubKeyNames()) {
                        $suffix=if ($source -eq 'AppPaths') { $exe } else { "$exe\shell\open\command" }
                        $entry=$null
                        try {
                            $entry=$key.OpenSubKey($suffix)
                            if ($entry) { Add-RegisteredTarget ($entry.GetValue('', '', 'DoNotExpandEnvironmentNames')) $source }
                        } catch [UnauthorizedAccessException] { ++$stats.unreadableKeys }
                        finally { if ($entry) { $entry.Dispose() } }
                    }
                } finally { $key.Dispose() }
            }
        } finally { $root.Dispose() }
    }
}
$stats.distinctTargets=$targets.Count
$stats.knownTargets=0
$images=@{}
$delta=@(foreach ($path in ($targets.Keys | Sort-Object)) {
    if ($known.Contains($path)) { ++$stats.knownTargets; continue }
    $row=[ordered]@{path=$path; sources=@($targets[$path].Keys | Sort-Object); status='Skipped'; layoutVerified=$false}
    try {
        if (Test-RegisteredImage $path) {
            $digest=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
            if (!$images.ContainsKey($digest)) { $images[$digest]=Read-ImageMetadata $path }
            $pe=$images[$digest]
            $row.sha256=$digest
            $row.status=$pe.subsystem
            $row.machine=$pe.machine
            $row.imports=$pe.imports
            $row.families=@(@($pe.frameworks) + @($pe.imports | Where-Object family -ne 'Win32 API' |
                ForEach-Object family) | Where-Object { $_ } | Sort-Object -Unique)
        }
    } catch { $row.status=$_.Exception.GetBaseException().GetType().Name }
    [pscustomobject]$row
})
$stats.unseenTargets=$delta.Count
$stats.newGui=@($delta | Where-Object status -eq 'WindowsGui').Count
$stats.combinedGui=$stats.priorGui+$stats.newGui
if ($stats.knownTargets+$delta.Count -ne $targets.Count) { throw 'Unaccounted registration' }
[ordered]@{inventoryTime=$base.capturedAt; checkedAt=[DateTimeOffset]::Now.ToString('o')
    scope='Literal local App Paths and Applications open commands. Registry targets do not prove a window or title layout.'
    summary=$stats; records=$delta} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $OutputPath -Encoding utf8
$stats
$delta | Group-Object status | Select-Object Name,Count
