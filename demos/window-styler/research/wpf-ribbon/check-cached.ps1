#requires -Version 7.0
# A failing retirement test is an acceptance gap, even if both processes exit.
param(
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$fx = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
$source = Join-Path $PSScriptRoot 'CachedTitle.cs'
$runnerPath = (Resolve-Path -LiteralPath $Runner).Path
$files = @(Get-ChildItem -LiteralPath $Release -File -Filter 'MacdowsWpfManaged-*.dll')
if ($files.Count -ne 1) { throw 'Expected one WPF Framework module from the x64 package' }
$dir = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
$copy = (Copy-Item -LiteralPath $files[0].FullName -Destination $dir -PassThru).FullName
$refs = @('PresentationFramework','PresentationCore','WindowsBase','System.Windows.Controls.Ribbon',
    'UIAutomationClient','UIAutomationTypes','UIAutomationProvider') | ForEach-Object { "/reference:$fx/WPF/$_.dll" }
$exe = Join-Path $dir 'CacheCheck.exe'
& "$fx/csc.exe" /nologo /platform:x64 /target:exe "/out:$exe" /reference:Accessibility.dll /reference:System.Xaml.dll @refs "/reference:$copy" /codepage:65001 $source
if ($LASTEXITCODE) { throw 'Compilation failed' }
Get-FileHash -LiteralPath $source,$exe,$copy,"$fx/WPF/UIAutomationClientsideProviders.dll" |
    Select-Object Path,Hash | ConvertTo-Json | Set-Content "$dir/inputs.json" -Encoding utf8NoBOM
& $runnerPath --inactive --timeout-ms 19000 --startup-desktop $exe *> "$dir/desktop.log"
$rc = $LASTEXITCODE
$lines = Get-Content -LiteralPath "$dir/desktop.log"
$lines
if ($rc -or !($lines -match '^baseline=True retired=True restored=True$') -or
    !($lines -match '^green=True ') -or !($lines -match 'child-exit=0; timed-out=0; inactive=1')) {
    throw "Cached caption test failed or incomplete. See $dir/desktop.log"
}
