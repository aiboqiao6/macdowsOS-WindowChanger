#requires -Version 7.0
# Read PE metadata and .NET assembly references without starting, importing, or
# reflecting over application code. A metadata hint never verifies the title.
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference = 'Stop'
$Folder = (Resolve-Path -LiteralPath $Folder).Path
$inventory = Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $Folder 'frameworks.json') | ConvertFrom-Json

. (Join-Path $PSScriptRoot 'pe-ui-imports.ps1')

$rows = @(foreach ($entry in $inventory.executables) {
    $record = [ordered]@{
        path = $entry.path
        subsystem = 'Unknown'
        machine = $null
        managed = $null
        references = @()
        imports = @()
        nativeHints = @()
        embeddedHints = @($entry.embeddedMarkers.PSObject.Properties | ForEach-Object Name | Where-Object { $_ })
        declaredEntries = @($entry.packageEntries | Where-Object { $_ })
        appHost = $false
        hints = @($entry.runtimeHints)
        classEvidence = @($entry.windows | ForEach-Object { $_[1] }) +
            @($entry.historicalClasses | Where-Object { $_ })
        verified = $false
    }
    if (!$entry.exists) { $record.subsystem = 'Missing' }
    else {
        try {
            $image = Read-ImageMetadata $entry.path
            $record.machine = $image.machine
            $record.subsystem = $image.subsystem
            $record.managed = $image.managed
            $record.references = $image.frameworks
            $record.imports = $image.imports
            $record.nativeHints = @($image.imports | Where-Object { $_.family -ne 'Win32 API' } |
                ForEach-Object family | Sort-Object -Unique)
            # A .NET apphost has a native PE header. Only inspect a matching
            # companion assembly with its own runtime configuration.
            $config = [IO.Path]::ChangeExtension($entry.path, 'runtimeconfig.json')
            $companion = [IO.Path]::ChangeExtension($entry.path, 'dll')
            if (!$image.managed -and [IO.File]::Exists($config) -and [IO.File]::Exists($companion)) {
                $app = Read-ImageMetadata $companion
                if ($app.managed) {
                    $record.appHost = $true
                    $record.managed = $true
                    $record.references = $app.frameworks
                }
            }
        }
        catch { $record.error = $_.Exception.GetType().Name }
    }
    $record.hints += $record.references + $record.nativeHints + $record.embeddedHints
    foreach ($dependency in $entry.frameworkDependencies) {
        if ($dependency -like 'Microsoft.WindowsAppRuntime.*') { $record.hints += 'Windows App SDK' }
        if ($dependency -like 'Microsoft.UI.Xaml.*') { $record.hints += 'Windows XAML' }
    }
    $record.hints = @($record.hints | Sort-Object -Unique)
    $record.classEvidence = @($record.classEvidence | Sort-Object -Unique)
    $record.evidence = if ($record.classEvidence.Count) { 'observed-class' }
        elseif ($record.references.Count) { 'assembly-reference' }
        elseif ($record.nativeHints.Count) { 'native-import' }
        elseif ($record.embeddedHints.Count) { 'embedded-marker' }
        elseif ($record.hints.Count) { 'package-or-directory' }
        else { 'unclassified' }
    [pscustomobject]$record
})
$result = [ordered]@{
    capturedAt = $inventory.capturedAt
    note = 'Subsystem describes the executable header. A console process can still create GUI windows. No UI coverage is inferred.'
    bySubsystem = @($rows | Group-Object subsystem | Select-Object Name, Count)
    byEvidence = @($rows | Group-Object evidence | Select-Object Name, Count)
    unknownGui = @($rows | Where-Object { $_.subsystem -eq 'WindowsGui' -and $_.evidence -eq 'unclassified' } |
        Group-Object { if ($_.declaredEntries.Count) { 'packaged' } else { 'desktop-or-unresolved' } } |
        Select-Object Name, Count)
    groups = @($rows | Group-Object { if ($_.classEvidence.Count) { $_.classEvidence -join ' + ' }
        elseif ($_.hints.Count) { $_.hints -join ' + ' } else { $_.subsystem } } |
        Sort-Object Name | ForEach-Object {
            [pscustomobject]@{ key = $_.Name; count = $_.Count; candidates = @($_.Group.path) }
        })
    records = $rows
}
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $Folder 'review-groups.json') -Encoding utf8
$result.bySubsystem
$result.byEvidence
$rows | Where-Object { $_.references.Count } | Select-Object @{n='File';e={[IO.Path]::GetFileName($_.path)}},references | Format-Table
