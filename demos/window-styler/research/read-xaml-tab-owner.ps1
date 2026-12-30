#requires -Version 7.0
# Correlate a previously captured, text-free tree with the resource owner's
# package registrations. No activation, provider calls or window operations.
param(
    [Parameter(Mandatory)][string]$Tree,
    [Parameter(Mandatory)][string]$Roles,
    [Parameter(Mandatory)][string]$OutputFile
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputFile) { throw 'Use a new evidence file' }
$report = Get-Content -LiteralPath $Roles -Raw -Encoding utf8 | ConvertFrom-Json
$tab = $report.tabTemplate
$resource = Get-Item -LiteralPath $tab.resource
if ((Get-FileHash -LiteralPath $resource.FullName).Hash -ne $tab.resourceSha256) {
    throw 'The PRI changed after the template scan'
}
$manifest = Join-Path $resource.DirectoryName 'AppxManifest.xml'
[xml]$xml = Get-Content -LiteralPath $manifest -Raw -Encoding utf8
$classes = @($xml.SelectNodes("//*[local-name()='InProcessServer']/*[local-name()='ActivatableClass']"))
$owners = foreach ($serverClass in $classes) {
    $className = $serverClass.GetAttribute('ActivatableClassId')
    if ($className -notmatch '\.TabsExtension$|\.\w*Tabs\w*Resources$') { continue }
    $library = $serverClass.ParentNode.SelectSingleNode("./*[local-name()='Path']").InnerText
    $references = @($xml.SelectNodes("//*[local-name()='AppExtension']//*[not(*)]") |
        Where-Object { $_.InnerText -eq $className } | ForEach-Object LocalName | Sort-Object -Unique)
    [ordered]@{ class = $className; inProcess = $library; references = $references }
}
$servers = @($owners | ForEach-Object { $_.inProcess } | Sort-Object -Unique)
if (!$servers.Count) { throw 'No registered tab extension or resource owner found' }
$inputTree = Get-Item -LiteralPath $Tree
$snapshot = Get-Content -LiteralPath $Tree -Raw -Encoding utf8 | ConvertFrom-Json
if (!$snapshot.frameworkTree -or $snapshot.hr -or $snapshot.exhausted -or $snapshot.navigationFailures -or
    $snapshot.visited -ne $snapshot.elements.Count) { throw 'Incomplete UIA tree' }
$lookup = @{}
foreach ($node in $snapshot.elements) {
    if (!$node.id -or $lookup.ContainsKey([int]$node.id) -or ($node.parent -and !$lookup.ContainsKey([int]$node.parent))) {
        throw 'Invalid node or parent sequence'
    }
    $lookup[[int]$node.id] = $node
}
$rolesFound = foreach ($node in $snapshot.elements) {
    if ($node.controlType -notin 50018,50019,50037 -and $node.class -notmatch 'Tab(WindowClass|View)$') { continue }
    $classesAbove = @()
    for ($a = $lookup[[int]$node.parent]; $a; $a = $lookup[[int]$a.parent]) {
        if ($a.class) { $classesAbove += $a.class }
    }
    [ordered]@{id=$node.id; type=$node.controlType; class=$node.class; ancestors=$classesAbove}
}
$process = Get-Process -Id $snapshot.pid
if ($process.StartTime.ToUniversalTime() -gt $inputTree.LastWriteTimeUtc) { throw 'The recorded PID was reused' }
$observedAt = [DateTime]::UtcNow
$modules = @($process.Modules)
if (!$modules.Count -or $process.HasExited) { throw 'Process modules unavailable' }
$uiModules = foreach ($module in $modules) {
    if ($module.ModuleName -notin $servers -and $module.ModuleName -notmatch '^(Microsoft\.UI\.Xaml|Windows\.UI\.Xaml|UIRibbon|ExplorerFrame|Microsoft\.WindowsAppRuntime)\.dll$') { continue }
    [ordered]@{path=$module.FileName; version=$module.FileVersionInfo.FileVersion}
}
$matches = @($modules | Where-Object { $_.ModuleName -in $servers } | ForEach-Object ModuleName)
$inputHashes = @(Get-FileHash -LiteralPath (@($Tree,$Roles,$manifest,$resource.FullName) +
    @($servers | ForEach-Object {Join-Path $resource.DirectoryName $_})) | Select-Object Path,Hash)
[ordered]@{
    package = $xml.DocumentElement.Identity.Name
    template = $tab.sha256
    tabNodes = @($report.namedRows | Where-Object { $_.sha256 -eq $tab.sha256 } | ForEach-Object relevant)
    registrations = @($owners)
    treeWrittenUtc = $inputTree.LastWriteTimeUtc.ToString('o')
    pid = $process.Id
    executable = $process.Path
    startedUtc = $process.StartTime.ToUniversalTime().ToString('o')
    modulesObservedUtc = $observedAt.ToString('o')
    relevantModules = @($uiModules)
    loadedTabServers = $matches
    observedRoles = @($rolesFound)
    inputs = $inputHashes
    limits = 'The module list is a later sample from the same process lifetime. No XAML activation or writable layout inferred.'
} | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $OutputFile -Encoding utf8NoBOM
