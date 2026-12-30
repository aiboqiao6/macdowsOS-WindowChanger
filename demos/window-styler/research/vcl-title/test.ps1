[CmdletBinding(DefaultParameterSetName='normal')]
param(
    [Parameter(Mandatory)] [string] $Lazarus,
    [Parameter(Mandatory)] [string] $Runner,
    [Parameter(Mandatory)] [string] $OutputDirectory,
    [Parameter(ParameterSetName='mirror')] [switch] $Mirror,
    [Parameter(ParameterSetName='commands')] [switch] $Commands,
    [Parameter(ParameterSetName='lifecycle')] [switch] $Lifecycle,
    [Parameter(ParameterSetName='drag')] [switch] $Drag,
    [Parameter(ParameterSetName='handlers')] [switch] $Handlers,
    [Parameter(ParameterSetName='three')] [switch] $Three,
    [Parameter(ParameterSetName='slot')] [switch] $Slot
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Lazarus).Path
$runnerPath = (Resolve-Path -LiteralPath $Runner).Path
$project = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
[void](New-Item -ItemType Directory -Force -Path $OutputDirectory)
$out = (Resolve-Path -LiteralPath $OutputDirectory).Path
$fpc = (Get-ChildItem -Path "$root/fpc/*/bin/x86_64-win64/fpc.exe" -File |
    Sort-Object FullName -Descending | Select-Object -First 1).FullName
if (-not $fpc) { throw "Expected Lazarus with the Win64 FPC toolchain" }
$fpcDir = (Resolve-Path -LiteralPath "$(Split-Path $fpc)/../..").Path
$paths = @(
    "$root/lcl/units/x86_64-win64/win32",
    "$root/lcl/units/x86_64-win64",
    "$root/components/lazutils/lib/x86_64-win64",
    "$root/packager/units/x86_64-win64",
    $project,
    "$fpcDir/units/x86_64-win64/*"
)
$options = @($paths | ForEach-Object { "-Fu$_" })
& $fpc -n -Mdelphi -gl -Cr -Co -Ci "-FU$out" "-FE$out" @options "$PSScriptRoot/DragTitleFixture.pas"
if ($LASTEXITCODE) { throw "LCL compile failed" }
$fixtureArgs = @()
$logName = 'drag-title.log'
if ($Mirror) {
    $fixtureArgs += '--mirror'
    $logName = 'mirror.log'
} elseif ($Commands) {
    $fixtureArgs += '--commands'
    $logName = 'commands.log'
} elseif ($Lifecycle) {
    $fixtureArgs += '--lifecycle'
    $logName = 'lifecycle.log'
} elseif ($Drag) {
    $fixtureArgs += '--drag'
    $logName = 'drag.log'
} elseif ($Handlers) {
    $fixtureArgs += '--handlers'
    $logName = 'handlers.log'
} elseif ($Three) {
    $fixtureArgs += '--three'
    $logName = 'three.log'
} elseif ($Slot) {
    $fixtureArgs += '--slot'
    $logName = 'slot.log'
}
& $runnerPath --inactive --timeout-ms 15000 --startup-desktop "$out/DragTitleFixture.exe" @fixtureArgs 2>&1 |
    Tee-Object -FilePath "$out/$logName"
if ($LASTEXITCODE) { throw "LCL title lifecycle failed" }
