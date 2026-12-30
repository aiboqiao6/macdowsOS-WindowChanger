#requires -Version 7.5
# Read a narrow set of UI import names once per distinct unknown GUI file.
param([Parameter(Mandatory)][string]$Folder, [string]$Dumpbin, [switch]$DirectoryDelta, [switch]$RemainingDelta)
$ErrorActionPreference = 'Stop'
if (!$Dumpbin) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $Dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" -File |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (!$Dumpbin -or !(Test-Path -LiteralPath $Dumpbin -PathType Leaf)) { throw 'Visual Studio dumpbin required' }
$inputFile = if ($DirectoryDelta) { 'directory-title-evidence.json' } else { 'title-evidence.json' }
$inventory = Get-Content -Raw -LiteralPath (Join-Path $Folder $inputFile) | ConvertFrom-Json -DateKind String
if ($RemainingDelta) {
    if ($DirectoryDelta) { throw 'Select a single delta' }
    $inventory = Get-Content -Raw -LiteralPath (Join-Path $Folder 'shared-hosts/entry-roles.json') | ConvertFrom-Json -DateKind String
    $known = @{}
    foreach ($report in 'ui-entrypoints.json','directory-supplement/ui-entrypoints.json') {
        $previous = Get-Content -Raw -LiteralPath (Join-Path $Folder $report) | ConvertFrom-Json -DateKind String
        if ($previous.inventoryTime -ne $inventory.capturedAt) { throw 'Mixed inventory' }
        foreach ($entry in $previous.records) { $known[$entry.sha256] = $true }
    }
    $inventory.unresolvedGroups = @($inventory.unresolvedGroups | Where-Object { !$known.ContainsKey($_.sha256) })
    $inventory.summary | Add-Member -NotePropertyName unresolvedGroups -NotePropertyValue $inventory.unresolvedGroups.Count
    $Folder = Join-Path $Folder 'shared-hosts'
} elseif ($DirectoryDelta) {
    $previous = Get-Content -Raw -LiteralPath (Join-Path $Folder 'extension-title-evidence.json') | ConvertFrom-Json -DateKind String
    if ($previous.capturedAt -ne $inventory.capturedAt) { throw 'Mixed inventory' }
    $known = @{}
    foreach ($group in $previous.unresolvedGroups) { $known[$group.sha256] = $true }
    $inventory.unresolvedGroups = @($inventory.unresolvedGroups | Where-Object { !$known.ContainsKey($_.sha256) })
    if ($inventory.unresolvedGroups.Count + $known.Count -ne $inventory.summary.unresolvedGroups) {
        throw 'Prior unresolved inventory changed'
    }
    $inventory.summary.unresolvedGroups = $inventory.unresolvedGroups.Count
    $Folder = Join-Path $Folder 'directory-supplement'
}
$functions = [ordered]@{
    'common-dialog' = 'TaskDialog(Indirect)?|MessageBox(Ex|Indirect)?|Get(Open|Save)FileName|Choose(Color|Font)'
    'dialog-template' = '(CreateDialog|DialogBox)(Indirect)?(Param)?'
    'property-sheet' = '(Create)?PropertySheet(Page)?|SQLManageDataSources|SQLConfigDataSource'
    'window-class' = 'CreateWindowEx|RegisterClass(Ex)?|DefWindowProc'
    'notification-icon' = 'Shell_NotifyIcon'
    'control-panel' = 'Control_RunDLL(AsUser)?|SHRunControlPanel'
    'shell-launch' = 'ShellExecute(Ex)?'
    'service-dispatch' = 'StartServiceCtrlDispatcher'
}
# Some applications import the common dialog family by ordinal. Resolve
# just those public names from local v6 common-controls libraries.
$common = @{}
function Get-DialogNames([string]$Machine) {
    if ($common.ContainsKey($Machine)) { return $common[$Machine] }
    $prefix = switch ($Machine) { 'Amd64' {'amd64'} 'I386' {'x86'} default {return @{}} }
    $libraries = Get-ChildItem -LiteralPath "$env:windir\WinSxS" -Directory -Filter ("${prefix}_microsoft.windows.common-controls_6595b64144ccf1df_6.*") |
        ForEach-Object { Join-Path $_.FullName 'comctl32.dll' } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf }
    $known = @{}
    foreach ($library in $libraries) {
        foreach ($line in (& $Dumpbin /nologo /exports $library)) {
            if ($line -cmatch '^\s*(\d+)\s+[0-9A-F]+\s+[0-9A-F]+\s+(TaskDialog(?:Indirect)?|PropertySheet[AW])\s*$') {
                $ordinal = $Matches[1]
                if (!$known.ContainsKey($ordinal)) { $known[$ordinal] = $Matches[2] }
                elseif ($known[$ordinal] -ne $Matches[2]) { $known[$ordinal] = $null }
            }
        }
    }
    $common[$Machine] = $known
    return $known
}
$rows = @(foreach ($group in $inventory.unresolvedGroups) {
    $path = $group.paths[0]
    if ($RemainingDelta) {
        if ($path -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($path.Substring(0,1)).DriveType -ne 'Fixed') {
            throw 'Expected a local software inventory'
        }
        for ($part=$path; $part; $part=[IO.Path]::GetDirectoryName($part)) {
            if ([int][IO.File]::GetAttributes($part) -band 0x441400) { throw "Unavailable entry: $path" }
        }
    }
    if ($path -notmatch '^[A-Za-z]:\\' -or !$group.sha256 -or
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $group.sha256) { throw "Stale or missing file: $path" }
    $names = & $Dumpbin /nologo /imports $path
    if ($LASTEXITCODE) {throw "Could not read UI imports: $path"}
    $hints = [ordered]@{}
    foreach ($family in $functions.Keys) {
        $pattern = '^\s*[0-9A-F]+\s+(' + $functions[$family] + ')[AW]?\s*$'
        $found = @(foreach ($line in $names) {
            if ($line -cmatch $pattern) { $Matches[1] }
        })
        if ($found.Count) { $hints[$family] = @($found | Sort-Object -Unique) }
    }
    $text = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($path))
    $level = [regex]::Match($text, 'requestedExecutionLevel\s+level=["''](asInvoker|highestAvailable|requireAdministrator)["'']').Groups[1].Value
    if ($text.Contains('Microsoft.Windows.Common-Controls')) {
        $inCommon = $false
        foreach ($line in $names) {
            if ($line -match '^\s+(\S+\.dll)\s*$') { $inCommon = $Matches[1] -eq 'comctl32.dll' }
            if ($inCommon -and $line -match '^\s+Ordinal\s+(\d+)\s*$') {
                $ordinal = $Matches[1]
                $dialog = (Get-DialogNames $group.machine)[$ordinal]
                if ($dialog) { $hints['common-controls-v6'] = @($dialog) }
            }
        }
    }
    $description = [Diagnostics.FileVersionInfo]::GetVersionInfo($path).FileDescription
    [pscustomobject]@{description=$description; executionLevelHint=$level; machine=$group.machine; sha256=$group.sha256; paths=$group.paths; hints=$hints; verified=$false}
})
if ($rows.Count -ne $inventory.summary.unresolvedGroups) {throw 'Group count mismatch'}
[ordered]@{inventoryTime=$inventory.capturedAt; groups=$rows.Count; paths=@($rows.paths).Count
    withHints=@($rows | Where-Object {$_.hints.Count}).Count; records=$rows
    note='Imports may serve diagnostics or secondary windows. Missing imports do not prove a headless process.'} |
    ConvertTo-Json -Depth 7 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $Folder 'ui-entrypoints.json')
foreach ($row in $rows) {
    [IO.Path]::GetFileName($row.paths[0]) + ' ' + ($row.hints.Values | ForEach-Object {$_} | Join-String -Separator ',')
}
