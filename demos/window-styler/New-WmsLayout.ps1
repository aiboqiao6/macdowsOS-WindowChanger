# Compile a reviewed local archive into a separate layout. Never register a skin.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Destination,
    [string]$Archive = "${env:ProgramFiles(x86)}\Windows Media Player\Skins\Revert.wmz",
    [ValidatePattern('^[0-9a-fA-F]{64}$')]
    [string]$Sha256 = '0e10d7ac1125c0385a01fcaa7fd010cda420f004a80cc8f4ae06a8afcee371a3'
)
$ErrorActionPreference='Stop'
$source = (Resolve-Path -LiteralPath $Archive).ProviderPath
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $source).Hash -ne $Sha256) { throw 'Unreviewed input' }
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
if (Test-Path -LiteralPath $target) { throw 'Choose a new layout directory' }
$parent = Split-Path -LiteralPath $target
if (!(Test-Path -LiteralPath $parent -PathType Container)) { throw 'Parent directory missing' }
$stage = Join-Path $parent ('WmsBuild-' + [Guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $stage
try {
    $compiler = "$env:windir\Microsoft.NET\Framework\v4.0.30319\csc.exe"
    $exe = Join-Path $stage 'WmsInline.exe'
    & $compiler /nologo /optimize+ /r:System.IO.Compression.dll /r:System.Xml.Linq.dll /r:System.Drawing.dll "/out:$exe" (Join-Path $PSScriptRoot 'wms-inline.cs') | Out-Host
    if ($LASTEXITCODE) { throw 'Compiler failed' }
    $packed = Join-Path $stage 'prepared.wmz'
    & $exe $source $Sha256 $packed | Out-Host
    if ($LASTEXITCODE) { throw 'Unsupported layout' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $folder = Join-Path $stage 'layout'
    [System.IO.Compression.ZipFile]::ExtractToDirectory($packed,$folder)
    $entry = @(Get-ChildItem -LiteralPath $folder -File -Filter '*.wms')
    if ($entry.Count -ne 1) { throw 'Missing layout' }
    [System.IO.Directory]::Move($folder,$target)
    Join-Path $target $entry[0].Name
} finally {
    if ((Split-Path -LiteralPath $stage) -eq $parent -and [IO.Path]::GetFileName($stage) -match '^WmsBuild-[a-f0-9]{32}$') {
        Remove-Item -LiteralPath $stage -Force -Recurse
    }
}
