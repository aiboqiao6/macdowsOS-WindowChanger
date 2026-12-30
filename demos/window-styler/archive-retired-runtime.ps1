# Preview by default. Run after the selected VS builds have finished.
param(
    [ValidateSet('x64','Win32')][string[]]$Architecture = @('x64','Win32'),
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [switch]$PeerX64,
    [switch]$Archive
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'package-title-registry.ps1')

function Get-TitleOutputDirectory([string]$Path) {
    $item = Get-Item -LiteralPath $Path
    if (!$item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected an ordinary build directory at $Path"
    }
    $item.FullName
}

$output = Get-TitleOutputDirectory (Join-Path $PSScriptRoot 'out')
$batch = Join-Path $output ('retired-' + [guid]::NewGuid().ToString('N'))
foreach ($platform in ($Architecture | Sort-Object -Unique)) {
    $folder = if ($PeerX64 -and $platform -eq 'x64') { 'peer-x64' } else { "vs-$platform" }
    $tree = Get-TitleOutputDirectory (Join-Path $output $folder)
    $dir = Get-TitleOutputDirectory (Join-Path $tree $Configuration)
    $arch = if ($platform -eq 'Win32') { 'x86' } else { 'x64' }
    $plan = Get-TitleRuntimePlan $tree $arch $Configuration
    $destination = Join-Path $batch "$platform-$Configuration"
    # Match complete generated basenames, including architecture and Qt kit.
    # Each independent component can have its own current version.
    $families = @{}
    $keep = @{}
    $pattern = '^Macdows[a-zA-Z0-9.-]+-[a-f0-9]{12}(-release|-debug)?\.(dll|runtimeconfig\.json)$'
    foreach ($name in $plan.Runtime) {
        if ($name -cnotmatch $pattern -or !(Test-Path -LiteralPath (Join-Path $dir $name) -PathType Leaf)) {
            throw "Incomplete build or unexpected name in $dir : $name"
        }
        $families[($name -replace '-[a-f0-9]{12}(?=-|\.)','-REV')] = $true
        $keep[$name] = $true
    }
    $files = @(Get-ChildItem -LiteralPath $dir -File -Filter 'Macdows*' | Where-Object {
        !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
            $_.Name -cmatch $pattern -and !$keep[$_.Name] -and
            $families[($_.Name -replace '-[a-f0-9]{12}(?=-|\.)','-REV')]
    })
    $retired = @(foreach ($file in $files) {
        $file
        if ($file.Extension -eq '.dll') {
            foreach ($ext in '.lib','.exp') {
                $sibling = [IO.Path]::ChangeExtension($file.FullName, $ext)
                if (Test-Path -LiteralPath $sibling -PathType Leaf) {
                    $entry = Get-Item -LiteralPath $sibling
                    if (!($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) { $entry }
                }
            }
        }
    })
    "$dir : $($plan.Runtime.Count) active runtime files, $($retired.Count) retired artifacts"
    if (!$Archive -or !$retired.Count) { continue }
    [void](New-Item -ItemType Directory -Path $destination)
    $index = foreach ($file in $retired) {
        [pscustomobject]@{ Source = $file.FullName; Name = $file.Name; SHA256 = Get-TitleRuntimeHash $file.FullName }
    }
    $index | Export-Csv -NoTypeInformation -Encoding UTF8 -LiteralPath (Join-Path $destination 'index.csv')
    "Archive: $destination"
    foreach ($entry in $index) {
        $target = Join-Path $destination $entry.Name
        Move-Item -LiteralPath $entry.Source -Destination $target
        if ((Get-TitleRuntimeHash $target) -ne $entry.SHA256) { throw "Changed during archive: $target" }
    }
}
