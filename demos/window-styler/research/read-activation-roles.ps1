#requires -Version 7.5
# Correlate unresolved GUI inventory entries with registered activation roles.
# Never start a target, persist command lines, or select an adapter by path.
[CmdletBinding(DefaultParameterSetName='Classes')]
param([Parameter(Mandatory)][string]$Folder,
      [Parameter(ParameterSetName='Classes')][switch]$ClassRegistrations,
      [Parameter(ParameterSetName='Background')][switch]$BackgroundRegistrations)
$ErrorActionPreference = 'Stop'
$dir = Join-Path $Folder 'shared-hosts'
$inputName = if ($BackgroundRegistrations) { 'interaction-interfaces.json' } elseif ($ClassRegistrations) { 'activation-roles.json' } else { 'native-dialog-roles.json' }
$outputName = if ($BackgroundRegistrations) { 'background-roles.json' } elseif ($ClassRegistrations) { 'class-roles.json' } else { 'activation-roles.json' }
$source = Get-Content -LiteralPath (Join-Path $dir $inputName) -Raw | ConvertFrom-Json -DateKind String
$records = @($source.unresolvedGroups)
$pending = [Collections.Generic.List[object]]::new()
$assigned = [Collections.Generic.List[object]]::new()
$evidence = [Collections.Generic.List[object]]::new()
$failed = [Collections.Generic.List[object]]::new()
$hints = [Collections.Generic.List[object]]::new()

function Test-LocalActivationFile([string]$File) {
    if ($File -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($File.Substring(0,1)).DriveType -ne 'Fixed') { return $false }
    for ($part = $File; $part; $part = [IO.Path]::GetDirectoryName($part)) {
        if ([int][IO.File]::GetAttributes($part) -band 0x441400) { return $false }
    }
    return [IO.File]::Exists($File)
}

function Test-ImageCommand([string]$Command, [string]$File) {
    $value = $Command.Trim()
    if ($value -eq $File) { return $true }
    if ($value.StartsWith('"')) { return $value -match ('^"' + [regex]::Escape($File) + '"(?:\s|$)') }
    return $File -notmatch '\s' -and $value -match ('^' + [regex]::Escape($File) + '(?:\s|$)')
}

# The last pass includes helpers with no direct service dispatcher import.
# Match the entire image, never a basename, argument, name or status.
$dispatch = @($records | Where-Object {
    $BackgroundRegistrations -or (!$ClassRegistrations -and $_.sha256 -in $source.serviceDispatchHints.sha256)
})
$clauses = foreach ($file in $dispatch.paths) {
    $leaf = [IO.Path]::GetFileName($file)
    if ($leaf -match '^[a-z0-9_.-]+\.exe$') { "PathName LIKE '%\\$leaf%'" }
}
$services = @()
if ($clauses) {
    try {
        $filter = ($clauses | Sort-Object -Unique) -join ' OR '
        $services = @(Get-CimInstance -ClassName Win32_Service -Property PathName -Filter $filter -OperationTimeoutSec 8)
    } catch { $failed.Add(@{source='service registration'; error=$_.Exception.GetType().Name}) }
}

$tasks = @{}
if ($BackgroundRegistrations) {
    # The action exposes an executable field separately from its arguments.
    # Keep just a presence flag for exact local inventory paths.
    $candidates = @{}
    foreach ($path in $records.paths) { $candidates[$path] = $true }
    try {
        Get-ScheduledTask -ErrorAction Stop | ForEach-Object {
            foreach ($action in $_.Actions) {
                if (!$action.Execute) { continue }
                $file = [Environment]::ExpandEnvironmentVariables($action.Execute.Trim())
                if ($file -match '^"([^"]+)"$') { $file = $Matches[1] }
                if ($candidates.ContainsKey($file)) { $tasks[$file] = $true }
            }
        }
    } catch { $failed.Add(@{source='scheduled execution'; error=$_.Exception.GetType().Name}) }
}

function Get-PackageActivation([string]$File) {
    if ($File -notmatch '^(?<package>[A-Za-z]:\\[^\\]+\\WindowsApps\\[^\\]+)\\(?<relative>.+)$') { return }
    $manifest = Join-Path $Matches.package 'AppxManifest.xml'
    $relative = $Matches.relative
    if (!(Test-LocalActivationFile $manifest) -or [IO.FileInfo]::new($manifest).Length -gt 2MB) { return }
    $doc = [xml]::new()
    $doc.XmlResolver = $null
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Prohibit
    $reader = [Xml.XmlReader]::Create($manifest, $settings)
    try { $doc.Load($reader) } finally { $reader.Dispose() }
    foreach ($node in $doc.SelectNodes('//*[@Executable]')) {
        if ($node.GetAttribute('Executable').Replace('/','\') -ne $relative) { continue }
        if ($node.LocalName -eq 'Application' -and $node.ParentNode.LocalName -eq 'Applications') {
            if ($node.GetAttribute('EntryPoint') -eq 'Windows.FullTrustApplication') { 'Full-trust package application' }
            else { 'Package application' }
        }
        if ($node.LocalName -eq 'ExeServer' -and $node.ParentNode.LocalName -eq 'ComServer') { 'Packaged COM server' }
    }
}

function Get-OpenRegistration([string]$File) {
    $leaf = [IO.Path]::GetFileName($File)
    foreach ($view in 'Registry64','Registry32') {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('ClassesRoot',$view)
        try {
            $key = $base.OpenSubKey("Applications\$leaf\shell\open\command", $false)
            if (!$key) { continue }
            try {
                $command = $key.GetValue('')
                if ($command -is [string] -and (Test-ImageCommand $command $File)) {
                    if ($command -match '%(1|L|\*)') { return 'Shell open handler' }
                    return 'Registered open command'
                }
            } finally { $key.Dispose() }
        } finally { $base.Dispose() }
    }
}

# Query only executable server and shell activation values. Index the
# unmatched paths first, and retain no arguments, CLSIDs or unrelated values.
function Add-RegisteredImage($Base, [string]$KeyName, [string]$Role, [string]$ValueName = '') {
    $key = $null
    try {
        $key = $Base.OpenSubKey($KeyName, $false)
        if (!$key) { return }
        $value = $key.GetValue($ValueName)
        if ($value -isnot [string] -or $value.Length -gt 32767) { return }
        $command = $value.Trim()
        if ($command -match '^"([A-Za-z]:\\[^"]+\.exe)"(?:\s|$)') { $path = $Matches[1] }
        elseif ($command -match '^([A-Za-z]:\\[^\s"]+\.exe)(?:\s|$)') { $path = $Matches[1] }
        elseif ($images.ContainsKey($command)) { $path = $command }
        else { return }
        if ($images.ContainsKey($path) -and (Test-ImageCommand $command $path)) {
            $images[$path][$Role] = $true
        }
    } catch { $failed.Add(@{source=$Role; error=$_.Exception.GetType().Name}) }
    finally { if ($key) { $key.Dispose() } }
}

if ($ClassRegistrations) {
    $images = @{}
    foreach ($path in $records.paths) { $images[$path] = @{} }
    foreach ($view in 'Registry64','Registry32') {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey('ClassesRoot',$view)
        try {
            $classes = $base.OpenSubKey('CLSID', $false)
            try {
                foreach ($id in $classes.GetSubKeyNames()) {
                    if ($id -notmatch '^\{[0-9a-f-]{36}\}$') { continue }
                    Add-RegisteredImage $classes "$id\LocalServer32" 'COM executable server'
                    Add-RegisteredImage $classes "$id\LocalServer32" 'COM executable server' 'ServerExecutable'
                }
            } finally { $classes.Dispose() }
            foreach ($keyName in $base.GetSubKeyNames()) {
                if (!$keyName -or $keyName.StartsWith('.') -or $keyName -eq 'Applications') { continue }
                Add-RegisteredImage $base "$keyName\shell\open\command" 'Shell class open handler'
            }
        } finally { $base.Dispose() }
    }
}

foreach ($record in $records) {
    $proven = @()
    foreach ($file in $record.paths) {
        $roles = @()
        try {
            if ($ClassRegistrations) {
                $roles = @($images[$file].Keys)
            } else {
                if ($BackgroundRegistrations -or $record.sha256 -in $source.serviceDispatchHints.sha256) {
                    foreach ($service in $services) {
                        if (Test-ImageCommand ([Environment]::ExpandEnvironmentVariables([string]$service.PathName)) $file) { $roles += 'Registered service image'; break }
                    }
                }
                if ($BackgroundRegistrations) {
                    if ($tasks.ContainsKey($file)) { $roles += 'Scheduled executable' }
                } else {
                    $roles += @(Get-PackageActivation $file)
                    $roles += @(Get-OpenRegistration $file)
                }
            }
            if (!$roles.Count) { continue }
            if (!(Test-LocalActivationFile $file) -or (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $record.sha256) {
                $failed.Add(@{source=$record.sha256; error='changed or unavailable image'})
                continue
            }
            $entry = [ordered]@{sha256=$record.sha256; path=$file; roles=@($roles | Sort-Object -Unique); layoutVerified=$false}
            $proven += $entry
        } catch { $failed.Add(@{source=$record.sha256; error=$_.Exception.GetType().Name}) }
    }
    # A registration for one copy cannot classify all copies of the same image.
    if ($proven.Count -eq $record.paths.Count -and $proven.Count) {
        $assigned.Add($record)
        foreach ($match in $proven) { $evidence.Add($match) }
    } else {
        foreach ($match in $proven) { $hints.Add($match) }
        $pending.Add($record)
    }
}
function Get-EntryPairs($Rows) {
    foreach ($row in $Rows) { foreach ($file in $row.paths) { $row.sha256 + '|' + $file } }
}
$before = @(Get-EntryPairs $records)
$after = @(Get-EntryPairs ($assigned.ToArray() + $pending.ToArray()))
if ($before.Count -ne $source.summary.pendingPaths -or $records.Count -ne $source.summary.pendingGroups -or
    ($after | Sort-Object -Unique).Count -ne $before.Count -or (Compare-Object $before $after)) { throw 'Entry partition mismatch' }
$counts = [ordered]@{}
foreach ($item in $evidence) { foreach ($role in $item.roles) { $counts[$role] = 1 + [int]$counts[$role] } }
$summary = [ordered]@{inputGroups=$records.Count; inputPaths=$before.Count; assignedGroups=$assigned.Count
    assignedPaths=$evidence.Count; byRole=$counts; partialPaths=$hints.Count
    pendingGroups=$pending.Count; pendingPaths=$after.Count-$evidence.Count; errors=$failed.Count}
$report = [ordered]@{capturedAt=$source.capturedAt; observedAt=[DateTimeOffset]::Now.ToString('o')
    summary=$summary; assigned=$assigned; evidence=$evidence; partial=$hints; errors=$failed
    unresolvedGroups=$pending; note='Registered activation roles only. A program can also own windows. No title or absence of UI is inferred.'}
if ($BackgroundRegistrations) { $report.inputReport = $inputName }
$report | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $dir $outputName) -Encoding utf8
$summary | ConvertTo-Json
