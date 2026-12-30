[CmdletBinding(DefaultParameterSetName='Default')]
param([Parameter(Mandatory)][string]$Application,
      [Parameter(Mandatory)][string]$Build,
      [Parameter(Mandatory)][string]$PluginBuild,
      [Parameter(ParameterSetName='NativePalette')][switch]$NativePalette,
      [Parameter(ParameterSetName='Fade')][switch]$Fade,
      [Parameter(ParameterSetName='SilentFlags')][switch]$SilentFlags,
      [Parameter(ParameterSetName='Refresh')][switch]$Refresh,
      [Parameter(ParameterSetName='Styles')][switch]$Styles,
      [Parameter(ParameterSetName='Theme')][switch]$Theme,
      [Parameter(ParameterSetName='WindowStates')][switch]$WindowStates,
      [Parameter(ParameterSetName='ClearOutput')][switch]$ClearOutput,
      [Parameter(ParameterSetName='PermissionChange')][switch]$PermissionChange,
      [Parameter(ParameterSetName='MixedPress')][switch]$MixedPress,
      [Parameter(ParameterSetName='ModalChild')][switch]$ModalChild,
      [Parameter(ParameterSetName='Transitions')][switch]$Transitions,
      [Parameter(ParameterSetName='HeldReopen')][switch]$HeldReopen,
      [Parameter(ParameterSetName='Reinsert')][switch]$Reinsert)
$ErrorActionPreference='Stop'
$application=(Resolve-Path -LiteralPath $Application).Path
$build=(Resolve-Path -LiteralPath $Build).Path
$pluginBuild=(Resolve-Path -LiteralPath $PluginBuild).Path
$bin=Join-Path $build 'Release'
$cmake=((Get-Content "$build/CMakeCache.txt" | Select-String '^CMAKE_COMMAND:INTERNAL=').Line -split '=',2)[1]
& $cmake --build $pluginBuild --config Release --parallel 3 *> "$pluginBuild/build.log"
if ($LASTEXITCODE) { Get-Content "$pluginBuild/build.log" -Tail 12; throw 'Cannot build the test observer' }
$out=Join-Path (Split-Path $pluginBuild) ('installed-popup-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
$null=New-Item -ItemType Directory -Path "$out/sample"
Write-Output $out
'import QmlProject
Project {
    mainFile: "Blank.qml"
    QmlFiles { directory: "." }
    qt6Project: true
    importPaths: [ "." ]
}' | Set-Content "$out/sample/Blank.qmlproject" -Encoding utf8
'import QtQuick
Item { width: 320; height: 180 }' | Set-Content "$out/sample/Blank.qml" -Encoding utf8
$prior=$env:WC_POPUP_REFRESH
$oldModule=$env:WC_QT_TITLE_MODULE
try {
    if ($NativePalette -or $Fade -or $SilentFlags -or $PermissionChange -or $MixedPress -or $ModalChild -or $ClearOutput) {
        $entry=(Select-String -Path "$bin/adapters.ini" -Pattern '^File=MacdowsQtQuickInline64-[0-9a-f]+\.dll$').Line
        if (!$entry) { throw 'Cannot identify current Qt title module' }
        $env:WC_QT_TITLE_MODULE=$entry.Substring(5)
    }
    $env:WC_POPUP_REFRESH = if ($NativePalette) { '14' } elseif ($Fade) { '13' } elseif ($SilentFlags) { '12' } elseif ($PermissionChange) { '11' } elseif ($MixedPress) { '10' } elseif ($ClearOutput) { '9' } elseif ($ModalChild) { '8' } elseif ($WindowStates) { '7' } elseif ($Transitions) { '6' } elseif ($HeldReopen) { '5' } elseif ($Theme) { '4' } elseif ($Reinsert) { '3' } elseif ($Styles) { '2' } elseif ($Refresh) { '1' } else { $null }
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 42000 --startup-desktop "$bin/ControllerQtTests.exe" "$bin/ControllerQtTestHost.exe" --installed-popup $application "$pluginBuild/plugins" $out *> "$out/desktop.log"
    $code=$LASTEXITCODE
} finally { $env:WC_QT_TITLE_MODULE=$oldModule; $env:WC_POPUP_REFRESH=$prior }
Get-Content "$out/desktop.log" -Tail 9
if (Test-Path "$out/layout.log") { Get-Content "$out/layout.log" -Tail 20 }
if ($code) { throw "Installed popup check returned $code" }
if ($NativePalette) {
    $lines = Get-Content -LiteralPath "$out/layout.log"
    foreach ($expected in @('native theme held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'native colors held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'high contrast held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'frame metrics held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'popup resized=1', 'passive resize held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'firstSync=1 stable=1 native palette', 'original tab switched to issues',
        'close signals=1 visible=0 main visible=1', 'reopen firstSync=1 ready=1', 'restored original=1', 'PASS')) {
        if ($lines -cnotcontains $expected) { throw "Missing native palette evidence: $expected" }
    }
}
if ($Fade) {
    $lines = Get-Content -LiteralPath "$out/layout.log"
    foreach ($expected in @('transparent clicks=1 forwarded=0',
        'header fade held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'firstSync=1 stable=1 header fade', 'original tab switched to issues',
        'close signals=1 visible=0 main visible=1', 'reopen firstSync=1 ready=1', 'restored original=1', 'PASS')) {
        if ($lines -cnotcontains $expected) { throw "Missing fade evidence: $expected" }
    }
}
if ($PermissionChange) {
    $lines = Get-Content -LiteralPath "$out/layout.log"
    foreach ($expected in @('released permission held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'release permission restored=1', 'firstSync=1 stable=1 permission round trip', 'original tab switched to issues',
        'close signals=1 visible=0 main visible=1', 'reopen firstSync=1 ready=1', 'restored original=1', 'PASS')) {
        if ($lines -cnotcontains $expected) { throw "Missing permission change evidence: $expected" }
    }
}
if ($MixedPress) {
    $lines = Get-Content -LiteralPath "$out/layout.log"
    foreach ($expected in @('same lamp blocked=1 recovered=1 accessible clicks=0 still pressed=1',
        'native and accessible held=1 unintended=0 visible=1 same=1 original flag changes=0',
        'firstSync=1 stable=1 mixed press', 'original tab switched to issues', 'fresh accessible press',
        'close signals=1 visible=0 main visible=1', 'reopen firstSync=1 ready=1', 'restored original=1', 'PASS')) {
        if ($lines -cnotcontains $expected) { throw "Missing mixed input evidence: $expected" }
    }
}
if ($ClearOutput) {
    $lines = Get-Content -LiteralPath "$out/layout.log"
    if ($lines -cnotcontains 'output context=1 model rows=0 repeater=1 empty=1' -or
        $lines -cnotcontains 'clear clicks=1 resets=1 unread=2->0 tab changes=0 close signals=0 original flag changes=0 same lamp=1') {
        throw 'Missing an isolated, empty-model clear with unchanged title and tab'
    }
}
