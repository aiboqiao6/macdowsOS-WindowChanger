# Create explicit local launchers next to a verified, extracted runtime.
# This script never opens the applications or changes the original shell links.
[CmdletBinding()]
param(
    [string]$Release = $PSScriptRoot,
    [string]$Repository = $PWD.Path,
    [string]$GitRoot = "$env:ProgramFiles\Git",
    [string]$PythonRoot = "$env:ProgramFiles\Python313",
    [string]$Workbench = "$env:ProgramFiles\Microsoft VS Code\Code.exe",
    [string]$Node = "$env:ProgramFiles\nodejs\node.exe",
    [string]$Flow,
    [string]$Miao,
    [string]$IconHost,
    [string]$VueHost,
    [string[]]$JavaHomes = @(),
    [string[]]$QtPrograms = @()
)
# Keep the old research entry point for scripts passing arrays or named paths.
if (!$PSBoundParameters.ContainsKey('Release')) { $PSBoundParameters['Release'] = $Release }
& (Join-Path $PSScriptRoot '../New-HostShortcuts.ps1') @PSBoundParameters
