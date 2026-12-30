[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory,ParameterSetName='Probe')][string]$ProbeBuild,
    [Parameter(Mandatory,ParameterSetName='Controller')][switch]$Controller,
    [Parameter(ParameterSetName='Probe')][switch]$Session,
    [Parameter(ParameterSetName='Probe')][switch]$ReleaseContainer,
    [Parameter(ParameterSetName='Probe')][switch]$SkinReset,
    [Parameter(ParameterSetName='Probe')][switch]$ReadingReset,
    [Parameter(ParameterSetName='Controller')][switch]$Startup,
    [Parameter(ParameterSetName='Controller')][switch]$OpenFile,
    [Parameter(ParameterSetName='Controller')][switch]$SecondView,
    [Parameter(ParameterSetName='Controller')][switch]$PaneState,
    [Parameter(ParameterSetName='Controller')][switch]$ReadingView,
    [Parameter(ParameterSetName='Controller')][switch]$ReadingFile,
    [Parameter(ParameterSetName='Controller')][switch]$ReadingCycle,
    [Parameter(ParameterSetName='Controller')][switch]$RibbonCycle,
    [Parameter(ParameterSetName='Controller')][switch]$EmptyFrame,
    [Parameter(ParameterSetName='Controller')][switch]$FullScreen,
    [Parameter(ParameterSetName='Controller')][switch]$ContainerTheme,
    [Parameter(ParameterSetName='Controller')][switch]$DocumentContainer,
    [Parameter(ParameterSetName='Controller')][switch]$FileContainer,
    [Parameter(ParameterSetName='Controller')][switch]$FilePicker,
    [Parameter(ParameterSetName='Controller')][switch]$ObjectDialog,
    [Parameter(ParameterSetName='Controller')][switch]$SymbolDialog,
    [Parameter(ParameterSetName='Controller')][switch]$OwnedDialog,
    [Parameter(ParameterSetName='Controller')][switch]$SwitchDialog,
    [Parameter(ParameterSetName='Controller')][switch]$HyperlinkDialog,
    [Parameter(ParameterSetName='Controller')][switch]$NestedDialog,
    [Parameter(ParameterSetName='Controller')][switch]$OptionsDialog,
    [Parameter(ParameterSetName='Controller')][switch]$ReplaceDialog,
    [Parameter(ParameterSetName='Controller')][switch]$TaskPane,
    [Parameter(ParameterSetName='Controller')][switch]$TaskPaneDock,
    [Parameter(ParameterSetName='Controller')][switch]$PanePair,
    [Parameter(ParameterSetName='Controller')][switch]$PaneMove,
    [Parameter(ParameterSetName='Controller')][switch]$PaneView,
    [Parameter(ParameterSetName='Controller')][switch]$PaneCancel,
    [Parameter(ParameterSetName='Controller')][switch]$PaneRefresh,
    [Parameter(ParameterSetName='Controller')][switch]$Mirror,
    [Parameter(ParameterSetName='Controller')][ValidateSet('Workbook','Slides')][string]$BlankFrame,
    [Parameter(ParameterSetName='Controller')][switch]$FormatCells,
    [Parameter(ParameterSetName='Controller')][switch]$FormatPages,
    [Parameter(ParameterSetName='Controller')][switch]$FillDialogs,
    [Parameter(ParameterSetName='Controller')][switch]$GoToSpecial,
    [Parameter(ParameterSetName='Controller')][switch]$WorkbookReplace,
    [Parameter(ParameterSetName='Controller')][switch]$RangePicker,
    [Parameter(ParameterSetName='Controller')][switch]$NameManager,
    [Parameter(ParameterSetName='Controller')][switch]$ShowSettings,
    [switch]$FilePage,
    [string]$Binary = "$env:ProgramFiles\Microsoft Office\root\Office16\WINWORD.EXE"
)
$ErrorActionPreference = 'Stop'
$runner = (Resolve-Path -LiteralPath (Join-Path $Build 'Release/IsolatedDesktopRunner.exe')).Path
if ($ReadingReset -and (!$Session -or $FilePage -or $SkinReset -or $ReleaseContainer)) { throw 'Expected a reading probe session' }
if (($ReleaseContainer -or $SkinReset) -and (!$Session -or $FilePage -or ($ReleaseContainer -and $SkinReset))) { throw 'Expected a plain probe session' }
$target = if ($Session) { 'netui-session/Release/NetUISessionHost.exe' } else { 'office-flow/Release/OfficeFlowHost.exe' }
$flowHost = if ($Controller) {
    (Resolve-Path -LiteralPath (Join-Path $Build 'Release/ControllerTestHost.exe')).Path
} else { (Resolve-Path -LiteralPath (Join-Path $ProbeBuild $target)).Path }
if ($GoToSpecial -and ($BlankFrame -ne 'Workbook' -or $WorkbookReplace -or $FilePage -or $RangePicker -or $NameManager -or $FormatCells)) { throw 'GoToSpecial requires a blank workbook' }
if ($WorkbookReplace -and ($BlankFrame -ne 'Workbook' -or $FilePage -or $RangePicker -or $NameManager -or $FormatCells)) { throw 'WorkbookReplace requires a blank workbook' }
if ($FillDialogs -and (!$FormatCells -or $FormatPages)) { throw 'FillDialogs needs FormatCells only' }
if ($FormatPages -and !$FormatCells) { throw 'FormatPages requires FormatCells' }
if ($RangePicker -and ($BlankFrame -ne 'Workbook' -or $FilePage -or $NameManager -or $FormatCells)) { throw 'RangePicker requires a blank workbook' }
if (($FormatCells -or $NameManager) -and ($BlankFrame -ne 'Workbook' -or $FilePage -or ($FormatCells -and $NameManager))) { throw 'Choose one dialog on a blank workbook' }
if ($ShowSettings -and ($BlankFrame -ne 'Slides' -or $FilePage)) { throw 'ShowSettings requires blank slides' }
if ($BlankFrame) {
    if (($FullScreen -or $EmptyFrame -or $SecondView) -and (($BlankFrame -ne 'Workbook' -and !$SecondView) -or $ShowSettings -or $FilePage -or $GoToSpecial -or $WorkbookReplace -or $RangePicker -or $NameManager -or $FormatCells -or $FormatPages -or $FillDialogs)) { throw 'Choose one supported blank document view change without dialogs' }
    if ($RibbonCycle -or $ReadingCycle -or $ReadingFile -or ($ReadingView -and ($BlankFrame -ne 'Slides' -or $ShowSettings -or $Mirror)) -or $PaneState -or $ContainerTheme -or $DocumentContainer -or $FileContainer -or $FilePicker -or $ObjectDialog -or $SymbolDialog -or $OwnedDialog -or $SwitchDialog -or $HyperlinkDialog -or $NestedDialog -or $OptionsDialog -or $ReplaceDialog -or $TaskPane -or $TaskPaneDock -or $PanePair -or $PaneView -or $PaneCancel -or $PaneMove -or $PaneRefresh -or $Mirror -or $OpenFile) { throw 'Blank frame only' }
    $Startup = $true
    $app = if ($BlankFrame -eq 'Workbook') { 'EXCEL.EXE' } else { 'POWERPNT.EXE' }
    $Binary = Join-Path "$env:ProgramFiles\Microsoft Office\root\Office16" $app
}
$binary = (Resolve-Path -LiteralPath $Binary).Path
$demo = Split-Path (Split-Path $PSScriptRoot)
if (([int]$EmptyFrame.IsPresent + [int]$RibbonCycle.IsPresent + [int]$ReadingCycle.IsPresent + [int]$ReadingFile.IsPresent + [int]$ReadingView.IsPresent + [int]$FullScreen.IsPresent + [int]$PaneState.IsPresent + [int]$ContainerTheme.IsPresent + [int]$DocumentContainer.IsPresent + [int]$FileContainer.IsPresent + [int]$TaskPane.IsPresent + [int]$TaskPaneDock.IsPresent + [int]$PanePair.IsPresent + [int]$PaneView.IsPresent + [int]$PaneCancel.IsPresent + [int]$PaneMove.IsPresent + [int]$PaneRefresh.IsPresent + [int]$SecondView.IsPresent + [int]$FilePage.IsPresent + [int]$SwitchDialog.IsPresent + [int]$HyperlinkDialog.IsPresent + [int]$NestedDialog.IsPresent + [int]$FilePicker.IsPresent + [int]$ObjectDialog.IsPresent + [int]$SymbolDialog.IsPresent + [int]$OwnedDialog.IsPresent + [int]$OptionsDialog.IsPresent + [int]$ReplaceDialog.IsPresent + [int]($Mirror.IsPresent -and !$TaskPane -and !$ReadingView)) -gt 1) { throw 'Choose one document scenario' }
if ($EmptyFrame -or $RibbonCycle -or $ReadingCycle -or $ReadingFile -or $ReadingView -or $FullScreen -or $SecondView -or $PaneState -or $ContainerTheme -or $DocumentContainer -or $FileContainer -or $FilePicker -or $ObjectDialog -or $SymbolDialog -or $OwnedDialog -or $SwitchDialog -or $HyperlinkDialog -or $NestedDialog -or $OptionsDialog -or $ReplaceDialog -or $TaskPane -or $TaskPaneDock -or $PanePair -or $PaneView -or $PaneCancel -or $PaneMove -or $PaneRefresh -or ($Mirror -and !$OpenFile)) { $Startup = $true }
if ($OpenFile -and ($Startup -or $FilePage)) { throw 'OpenFile starts the controller last' }
if ($FilePage -and $Controller) { $Startup = $true }
$mode = if ($BlankFrame -and $ReadingView) { 'slides-reading' } elseif ($BlankFrame -and $SecondView) { $BlankFrame.ToLowerInvariant() + '-second' } elseif ($BlankFrame -and $EmptyFrame) { 'workbook-empty' } elseif ($BlankFrame -and $FullScreen) { 'workbook-full' } elseif ($GoToSpecial) { 'workbook-goto' } elseif ($WorkbookReplace) { 'workbook-replace' } elseif ($RangePicker) { 'workbook-range' } elseif ($ShowSettings) { 'slides-settings' } elseif ($NameManager) { 'workbook-names' } elseif ($FillDialogs) { 'workbook-fill' } elseif ($FormatPages) { 'workbook-pages' } elseif ($FormatCells) { 'workbook-format' } elseif ($ReadingReset) { 'reading-reset' } elseif ($SkinReset) { 'skin-reset' } elseif ($ReleaseContainer) { 'release-container' } elseif ($EmptyFrame) { 'empty-frame' } elseif ($RibbonCycle) { 'ribbon-cycle' } elseif ($ReadingCycle) { 'reading-cycle' } elseif ($ReadingFile) { 'reading-file' } elseif ($ReadingView -and $Mirror) { 'reading-mirror' } elseif ($ReadingView) { 'reading-view' } elseif ($FullScreen) { 'full-screen' } elseif ($ContainerTheme) { 'container-theme' } elseif ($DocumentContainer) { 'document-container' } elseif ($FileContainer) { 'file-container' } elseif ($PaneState) { 'pane-state' } elseif ($BlankFrame) { $BlankFrame.ToLowerInvariant() + $(if ($FilePage) { "-file" }) } elseif ($Mirror -and $TaskPane) { 'task-pane-mirror' } elseif ($Mirror -and $OpenFile) { 'open-mirror' } elseif ($Mirror) { 'mirror' } elseif ($PaneView) { 'pane-view' } elseif ($PaneCancel) { 'pane-cancel' } elseif ($PaneMove) { 'pane-move' } elseif ($PaneRefresh) { 'pane-refresh' } elseif ($PanePair) { 'pane-pair' } elseif ($TaskPaneDock) { 'task-pane-dock' } elseif ($TaskPane) { 'task-pane' } elseif ($ReplaceDialog) { 'replace-dialog' } elseif ($HyperlinkDialog) { 'hyperlink-dialog' } elseif ($NestedDialog) { 'nested-dialog' } elseif ($SwitchDialog) { 'switch-dialog' } elseif ($OptionsDialog) { 'options-dialog' } elseif ($FilePicker) { 'file-picker' } elseif ($ObjectDialog) { 'object-dialog' } elseif ($SymbolDialog) { 'symbol-dialog' } elseif ($OwnedDialog) { 'owned-dialog' } elseif ($SecondView) { 'second-view' } elseif ($OpenFile) { 'open-file' } elseif ($Session -and $FilePage) { 'file-session' } elseif ($FilePage -and !$Controller) { 'file-flow' } elseif ($FilePage) { 'file-page' } elseif ($Startup) { 'startup' } elseif ($Controller) { 'controller' } elseif ($Session) { 'session' } else { 'flow' }
$dest = Join-Path $demo ("out/netui-title/$mode-" + (Get-Date -Format 'yyyyMMdd-HHmmssfff'))
$null = New-Item -ItemType Directory -Path $dest
Write-Output $dest
$driver = Join-Path $PSScriptRoot 'capture.ps1'
if ($Startup) {
    if (Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($binary)) -ErrorAction SilentlyContinue) { throw 'Existing Office session left untouched' }
    & $runner --inactive --timeout-ms 40000 --startup-desktop (Get-Command python.exe).Source -B "$PSScriptRoot/startup.py" $flowHost $binary $dest $mode *> "$dest/desktop.log"
} else {
    & $runner --inactive --timeout-ms 40000 (Get-Command powershell.exe).Source -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $driver -Binary $binary -Output $dest -Mode $mode -FlowHost $flowHost *> "$dest/desktop.log"
}
$code = $LASTEXITCODE
$log = Get-Content -LiteralPath "$dest/desktop.log"
$log | Select-Object -Last 6
if ($code -or !($log -match '^exited=True') -or !($log -match 'child-exit=0; timed-out=0; inactive=1')) {
    throw "Isolated document check failed ($code)"
}
$result = if ($Controller -or $Session) { Get-Content "$dest/session.jsonl" -Tail 1 } else { Get-Content "$dest/verified.json" -Raw }
if (!($result | ConvertFrom-Json).passed) {
    throw 'The native document layout did not pass'
}
