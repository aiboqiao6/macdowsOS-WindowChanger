[CmdletBinding(DefaultParameterSetName='Default')]
param([Parameter(Mandatory)][string]$Application,
      [Parameter(Mandatory)][string]$Build,
      [Parameter(Mandatory)][string]$PluginBuild,
      [Parameter(ParameterSetName='NativePalette')][switch]$NativePalette,
      [Parameter(ParameterSetName='Refresh')][switch]$Refresh,
      [Parameter(ParameterSetName='HeldFeatures')][switch]$HeldFeatures,
      [Parameter(ParameterSetName='WindowStates')][switch]$WindowStates,
      [Parameter(ParameterSetName='ModalChild')][switch]$ModalChild,
      [Parameter(ParameterSetName='Frames')][switch]$Frames,
      [Parameter(ParameterSetName='Focus')][switch]$Focus,
      [Parameter(ParameterSetName='Drag')][switch]$Drag,
      [Parameter(ParameterSetName='Untitled')][switch]$Untitled)
$ErrorActionPreference='Stop'
$application=(Resolve-Path -LiteralPath $Application).Path
$build=(Resolve-Path -LiteralPath $Build).Path
$pluginBuild=(Resolve-Path -LiteralPath $PluginBuild).Path
$bin=Join-Path $build 'Release'
$cmake=((Get-Content "$build/CMakeCache.txt" | Select-String '^CMAKE_COMMAND:INTERNAL=').Line -split '=',2)[1]
& $cmake --build $pluginBuild --config Release --parallel 3 *> "$pluginBuild/build.log"
if ($LASTEXITCODE) { Get-Content "$pluginBuild/build.log" -Tail 10; throw 'Cannot build the test observer' }
$out=Join-Path (Split-Path $pluginBuild) ('installed-dock-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
$null=New-Item -ItemType Directory -Path $out
Write-Output $out
$oldRefresh=$env:WC_DOCK_REFRESH
$oldModule=$env:WC_QT_TITLE_MODULE
try {
    if ($NativePalette -or $ModalChild -or $Frames) {
        $entry=(Select-String -Path "$bin/adapters.ini" -Pattern '^File=MacdowsQtInline64-[0-9a-f]+\.dll$').Line
        if (!$entry) { throw 'Cannot identify current Qt title module' }
        $env:WC_QT_TITLE_MODULE=$entry.Substring(5)
    }
    $env:WC_DOCK_REFRESH = if ($NativePalette) { '9' } elseif ($ModalChild) { '8' } elseif ($WindowStates) { '7' } elseif ($HeldFeatures) { '6' } elseif ($Focus) { '5' } elseif ($Drag) { '4' } elseif ($Frames) { '3' } elseif ($Untitled) { '2' } elseif ($Refresh) { '1' } else { $null }
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 40000 --startup-desktop "$bin/ControllerQtTests.exe" "$bin/ControllerQtTestHost.exe" --installed-dock $application "$pluginBuild/plugins" $out *> "$out/desktop.log"
    $code=$LASTEXITCODE
} finally { $env:WC_QT_TITLE_MODULE=$oldModule; $env:WC_DOCK_REFRESH=$oldRefresh }
Get-Content "$out/desktop.log" -Tail 9
if (Test-Path "$out/layout.log") { Get-Content "$out/layout.log" -Tail 15 }
if ($code) { throw "Installed dock check returned $code" }
