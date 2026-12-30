param([Parameter(Mandatory)][string]$Release, [switch]$Navigation, [switch]$AdaptiveNavigation, [switch]$DialogGrid, [switch]$InnerLights, [switch]$MenuPermissions, [switch]$CaptionRecreate, [switch]$Runtime18, [switch]$SharedHeader, [switch]$HostStandard, [switch]$FrameStandard, [switch]$MixedFrame, [switch]$PresenterTitle, [switch]$MixedActions, [switch]$MixedInterrupt, [switch]$MixedCommands, [switch]$FooterTitle, [switch]$PendingCommand, [switch]$PendingTitle, [switch]$RowHandoff, [switch]$DiscoverRow, [switch]$StockRow, [switch]$PendingEdit, [switch]$SlotLayout, [switch]$OccupiedContent, [switch]$ButtonHeader, [switch]$ToggleHeader, [switch]$LinkAction, [switch]$KeepIcon, [switch]$SymbolIcon, [switch]$LoadedPath, [switch]$TemplatePath, [switch]$EarlyPathAttach, [switch]$PendingPath, [switch]$InitialPath, [switch]$RenewPath, [switch]$BitmapIcon, [switch]$PendingBitmap, [switch]$CancelBeforeLoad, [switch]$Monochrome, [switch]$HeaderEditor, [switch]$SuggestEditor, [ValidateSet("Stock","Declined","Red")][string]$SearchExit, [switch]$SearchSlot, [switch]$WrappedSearch, [switch]$NestedEditor, [switch]$DeepEditor, [switch]$ToggleMode, [switch]$SwitchMode, [switch]$DirectGrid, [switch]$BorderHeader, [switch]$PresenterHeader, [switch]$GridShell, [switch]$ActionGrid, [switch]$StatusGrid, [switch]$StatusLayers, [switch]$StackedTools, [switch]$FramedTools, [ValidateSet("Button","Toggle")][string]$SplitMode, [switch]$CommandMode, [ValidateSet("menu","path","tabs")][string]$NavigationRow, [switch]$ComboMode, [ValidateSet("Calendar","Date","Time")][string]$PickerMode, [ValidateSet("Number","Slider")][string]$RangeMode, [switch]$EditableMode, [switch]$BoundSettings, [switch]$HostTemplate, [switch]$GridTemplate, [switch]$GridGap, [switch]$HeaderSelector, [switch]$CenterAction, [switch]$ShiftAction, [ValidateSet("Stock","Red","ControllerExit")][string]$OwnedEditor, [switch]$ReleaseEditorFocus, [switch]$NestedCommand)
$ErrorActionPreference = 'Stop'
$release = (Resolve-Path -LiteralPath $Release).Path
$root = Split-Path (Split-Path $PSScriptRoot)
$run = New-Item -ItemType Directory -Path (Join-Path $root ("out/standard-check-" + (Get-Date -Format 'yyyyMMdd-HHmmssfff')))
if ($MenuPermissions) {
    if ($PSBoundParameters.Keys | Where-Object { $_ -notin 'Release','MenuPermissions','Runtime18','DialogGrid','Navigation' }) {
        throw 'MenuPermissions exercises an independent dialog title scenario'
    }
    $DialogGrid = $true
}
if ($InnerLights) { $DialogGrid = $true }
if ($CaptionRecreate) {
    $DialogGrid = $true
    $Runtime18 = $true
}
if ($ToggleHeader) {
    if ($SlotLayout -and !$OccupiedContent) { throw 'Use OccupiedContent for the focused toggle scenario' }
    $ButtonHeader = $true
}
if ($StackedTools) {
    if ($FramedTools) { throw 'Choose one toolbar wrapper' }
    $ActionGrid = $true
}
if ($FramedTools) { $ActionGrid = $true }
if ($StatusLayers -and ($StatusGrid -or $StackedTools -or $FramedTools)) { throw 'Choose one nested toolbar layout' }
if ($StatusGrid -or $StatusLayers) { $ActionGrid = $true }
if ($ActionGrid) { $SwitchMode = $true }
if ($SwitchMode) { $ToggleMode = $true }
if ($EditableMode) { $ComboMode = $true }
if ($NavigationRow -and $CommandMode) { throw 'Choose a single business control' }
if ($CommandMode -or $NavigationRow) {
    if ($SplitMode -or $PickerMode -or $ToggleMode -or $ComboMode -or $RangeMode -or $FrameStandard -or $SuggestEditor -or $SearchSlot -or $WrappedSearch -or $SearchExit) {
        throw 'CommandMode requires a single command bar next to the nested editor'
    }
    $DeepEditor = $true
}
if ($SplitMode) {
    if ($ToggleMode -or $ComboMode -or $RangeMode -or $FrameStandard -or $SuggestEditor -or $SearchSlot -or $WrappedSearch -or $SearchExit) {
        throw 'SplitMode needs one split command next to the nested text editor'
    }
    $DeepEditor = $true
}
if ($PickerMode) {
    if ($RangeMode -or $SplitMode -or $ToggleMode -or $ComboMode -or $FrameStandard -or $SuggestEditor -or $SearchSlot -or $WrappedSearch -or $SearchExit) {
        throw 'PickerMode requires one picker with the nested title editor'
    }
    $DeepEditor = $true
}
if ($RangeMode) {
    if ($ToggleMode -or $ComboMode -or $FrameStandard -or $SuggestEditor -or $SearchSlot -or $WrappedSearch -or $SearchExit) {
        throw 'RangeMode needs a single range control next to the nested text editor'
    }
    $DeepEditor = $true
}
if ($ComboMode) {
    if ($ToggleMode -or $FrameStandard -or $SearchSlot -or $WrappedSearch -or $SearchExit -or $SuggestEditor) {
        throw 'ComboMode requires the nested TextBox title with a single selector'
    }
    $DeepEditor = $true
}
if ($AdaptiveNavigation) {
    if ($DialogGrid -or $FooterTitle -or $PresenterTitle) { throw 'AdaptiveNavigation needs the two-row navigation title' }
    $Navigation = $true
}
if ($GridGap) { $GridTemplate = $true }
if ($HeaderSelector -or $GridTemplate) { $HostTemplate = $true }
if ($SearchExit) {
    if (!$Runtime18 -or $SearchSlot -or $WrappedSearch -or $NestedEditor -or $DeepEditor -or $ToggleMode -or
        $FrameStandard -or $KeepIcon) { throw 'SearchExit requires the dedicated 1.8 search title' }
    $SuggestEditor = $true
    $WrappedSearch = $SearchExit -eq 'Declined'
}
if ($WrappedSearch) { $SearchSlot = $true }
if ($SearchSlot) {
    if ($FrameStandard -or $NestedEditor -or $DeepEditor -or $ToggleMode) { throw 'SearchSlot uses the focused center slot scenario' }
    $SuggestEditor = $true
}
if ($SuggestEditor) {
    if ($PendingTitle -or $PendingCommand) { throw 'Use SuggestEditor with the editing or page scenario' }
    $HeaderEditor = $true
}
if ($ToggleMode) { $DeepEditor = $true }
if ($DeepEditor) { $NestedEditor = $true }
if ($PresenterHeader -and $GridShell) { throw 'Choose a presenter or a single-cell grid inside the optional border' }
if ($BorderHeader -or $PresenterHeader -or $GridShell) { $NestedEditor = $true }
if ($DirectGrid) {
    if ($DeepEditor -or $FrameStandard -or $SearchSlot) { throw 'DirectGrid uses a toolbar and a status label' }
    $NestedEditor = $true
}
if ($NestedEditor) { $HeaderEditor = $true }
if ($LinkAction) {
    if ($ToggleHeader -or $OwnedEditor) { throw 'Choose a link or a toggle or owned editor' }
    if (!$HeaderEditor) { $ButtonHeader = $true }
}
if ($HeaderEditor) {
    if (!$Runtime18 -or $ButtonHeader -or $HostTemplate -or $BoundSettings -or $ShiftAction -or $CenterAction -or $OwnedEditor) {
        throw 'HeaderEditor needs a 1.8 horizontal action group with all slots occupied'
    }
    $OccupiedContent = $SharedHeader = $true
    if (!$FrameStandard) { $SlotLayout = $true }
}
if ($HostTemplate) {
    if ($BoundSettings -or $ShiftAction -or $CenterAction) { throw 'HostTemplate needs a standard three-slot title' }
    $ButtonHeader = $OccupiedContent = $SlotLayout = $true
}
if ($BoundSettings) {
    if (!$Runtime18 -or $OccupiedContent -or $ShiftAction) { throw 'BoundSettings requires a 1.8 slot handoff' }
    $SharedHeader = $SlotLayout = $true
}
if ($RenewPath) { $InitialPath = $true }
if ($InitialPath) { $PendingPath = $true }
if ($PendingPath) { $EarlyPathAttach = $true }
if ($EarlyPathAttach) { $TemplatePath = $true }
if ($TemplatePath) {
    if (!$FrameStandard -or !$Runtime18 -or $LoadedPath) {
        throw 'TemplatePath requires a 1.8 frame with a template event, without LoadedPath'
    }
    $LoadedPath = $true
}
if ($CancelBeforeLoad) { $PendingBitmap = $true }
if ($PendingBitmap) {
    if ($PendingTitle -or $PendingPath -or $HeaderEditor -or $MixedFrame) { throw 'Use a dedicated bitmap title' }
    $FrameStandard = $BitmapIcon = $true
}
if ($Monochrome) { $BitmapIcon = $true }
if ($BitmapIcon) {
    if (!$Runtime18 -or $SymbolIcon -or $LoadedPath -or $BoundSettings -or $OwnedEditor -or $ShiftAction -or $CenterAction -or $HostTemplate) {
        throw 'BitmapIcon requires the standard WinUI 1.8 title'
    }
    $KeepIcon = $SlotLayout = $OccupiedContent = $true
}
if ($LoadedPath) {
    if (!$Runtime18 -or $SymbolIcon -or $BoundSettings -or $OwnedEditor -or $ShiftAction -or $CenterAction -or $HostTemplate) {
        throw 'LoadedPath requires the standard WinUI 1.8 title after presentation'
    }
    $KeepIcon = $SlotLayout = $OccupiedContent = $true
}
if ($SymbolIcon) { $KeepIcon = $true }
if ($KeepIcon) {
    if (!$Runtime18 -or $ShiftAction) { throw 'KeepIcon checks the standard 1.8 presenter' }
    $SharedHeader = $true
    if (!$FrameStandard -or !$OccupiedContent) { $SlotLayout = $true }
}
if ($OwnedEditor) {
    if ($ButtonHeader -or $CenterAction -or $ShiftAction -or $OccupiedContent -or $SharedHeader -or
            $Navigation -or $DialogGrid -or $MixedFrame -or $PendingTitle -or $MixedActions -or
            $PendingEdit -or $PresenterTitle -or $FooterTitle) { throw 'OwnedEditor requires a simple frame title' }
    $SlotLayout = $true
}
if ($ShiftAction) {
    if (!$Runtime18 -or $CenterAction -or $OccupiedContent) { throw 'ShiftAction starts with an empty center on 1.8' }
    $SharedHeader = $SlotLayout = $true
}
if ($CenterAction -and $OccupiedContent) { throw 'CenterAction needs the right slot free' }
if ($ButtonHeader -or $CenterAction) {
    if ((!$Runtime18 -and !$ButtonHeader) -or $Navigation -or $MixedActions -or $PendingEdit -or $DialogGrid -or
        $PresenterTitle -or $MixedFrame -or $PendingTitle -or $FooterTitle) {
        throw 'Use a standard title with ButtonHeader for 2.7 or a shared header for 1.8'
    }
    $SharedHeader = $true
}
if ($SlotLayout) {
    if ((!$Runtime18 -and !$ButtonHeader -and !$OwnedEditor) -or $Navigation -or $DialogGrid -or $MixedFrame -or $PendingTitle -or
            $MixedActions -or $PendingEdit -or $PresenterTitle -or $FooterTitle) {
        throw 'SlotLayout needs a compatible standard title'
    }
    $FrameStandard = $true
}
if (($PendingEdit -and $MixedInterrupt) -or ($MixedCommands -and ($PendingEdit -or $MixedInterrupt))) { throw 'Choose one mixed title interruption scenario' }
if ($PendingEdit -or $MixedInterrupt -or $MixedCommands) { $MixedActions = $true }
if ($StockRow) {
    if ($DiscoverRow -or $RowHandoff) { throw 'Choose the stock row without an adapter' }
    $FrameStandard = $SharedHeader = $true
}
if ($DiscoverRow) {
    if ($Runtime18) { throw 'Row discovery needs the 2.7 runtime' }
    $RowHandoff = $true
}
if ($RowHandoff) {
    if ($PendingTitle -or $PendingCommand -or $MixedFrame -or $Navigation -or $DialogGrid -or $HeaderEditor) {
        throw 'Row handoff uses its own Frame title'
    }
    $FrameStandard = $SharedHeader = $true
}
if ($PendingTitle) {
    if ($Navigation -or $DialogGrid -or $MixedFrame -or $PresenterTitle -or $MixedActions -or $FooterTitle -or
        ($Runtime18 -and !$FrameStandard)) {
        throw 'PendingTitle needs a standard 2.7 title or a 1.8 Frame title'
    }
    $SharedHeader = $true
}
if ($FooterTitle) { $DialogGrid = $true }
if ($MixedActions) {
    if ($Navigation -or $DialogGrid -or $SharedHeader -or $FrameStandard -or $MixedFrame -or $PresenterTitle -or $HostStandard) {
        throw 'Choose only the mixed actions template'
    }
    $mode = @('--mixed-actions', '--unmarked')
    $expected = 'PASS mixed actions lifecycle'
    if ($MixedCommands) {
        $mode += '--mixed-commands'
        $expected = 'PASS mixed ICommand lifecycle'
    }
    if ($MixedInterrupt) {
        $mode += '--mixed-interrupt'
        $expected = 'PASS mixed interruptions'
    }
    if ($PendingEdit) {
        $mode += '--pending-edit'
        $expected = 'PASS mixed command handoff'
    }
    if ($Runtime18) { $mode += '--runtime18' }
    Push-Location -LiteralPath $run.FullName
    try {
        $run.FullName
        & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 13500 --startup-desktop "$release/WinUI3InlineTarget.exe" @mode *> desktop.log
        $status = $LASTEXITCODE
        Get-Content desktop.log
        $lines = @(Get-Content mixed-actions.log)
        $lines
        if ($status -or $lines[-1] -ne $expected -or $lines -match '^FAIL ') {
            throw "Mixed actions check failed ($status)"
        }
    } finally { Pop-Location }
    return
}
$previous = $env:MACDOWS_WINUI3_FIXTURE_DLL
if ($PresenterTitle -and ($DialogGrid -or $MixedFrame -or $SharedHeader -or $FrameStandard)) {
    throw 'Choose one title template'
}
if ($DialogGrid -or $PresenterTitle) { $Navigation = $true }
$scenario = if ($Navigation) { 'navigation' } else { 'standard' }
$mode = @("--exercise-$scenario", '--unmarked')
if ($AdaptiveNavigation) { $mode += '--adaptive-navigation' }
if ($InnerLights) { $mode += '--inner-lights' }
if ($MenuPermissions) { $mode += '--menu-permissions' }
if ($CaptionRecreate) { $mode += '--caption-recreate' }
if (!$Navigation) { $mode += '--standard-title' }
if ($SlotLayout) { $mode += '--slot-layout' }
if ($KeepIcon) { $mode += '--keep-icon' }
if ($SymbolIcon) { $mode += '--icon-Symbol' }
if ($LoadedPath) { $mode += '--loaded-path' }
if ($TemplatePath) { $mode += '--template-path' }
if ($EarlyPathAttach) { $mode += '--early-path-attach' }
if ($PendingPath) { $mode += '--pending-path' }
if ($InitialPath) { $mode += '--initial-path' }
if ($RenewPath) { $mode += '--renew-path' }
if ($PendingBitmap) { $mode += '--pending-bitmap' }
if ($CancelBeforeLoad) { $mode += '--cancel-before-load' }
if ($BitmapIcon -or $StatusLayers) {
    Add-Type -AssemblyName System.Drawing
    $image = [System.Drawing.SystemIcons]::Application.ToBitmap()
    try { $image.Save((Join-Path $run.FullName 'caption.png'), [System.Drawing.Imaging.ImageFormat]::Png) }
    finally { $image.Dispose() }
    if ($StatusLayers) { $mode += '--status-layers' }
    if ($BitmapIcon) { $mode += '--icon-Bitmap' }
    if ($Monochrome) { $mode += '--monochrome' }
}
if ($HeaderEditor) { $mode += '--header-editor' }
if ($SuggestEditor) { $mode += '--suggest-editor' }
if ($SearchExit) {
    $mode += "--search-exit-" + $SearchExit.Substring(0,1).ToUpperInvariant() + $SearchExit.Substring(1).ToLowerInvariant()
}
if ($SearchSlot) { $mode += '--search-slot' }
if ($WrappedSearch) { $mode += '--wrapped-search' }
if ($BorderHeader) { $mode += '--border-header' }
if ($PresenterHeader) { $mode += '--presenter-header' }
if ($GridShell) { $mode += '--grid-shell' }
if ($DirectGrid) { $mode += '--direct-grid' }
if ($NestedEditor) { $mode += '--nested-editor' }
if ($DeepEditor) { $mode += '--deep-editor' }
if ($PickerMode) { $mode += "--$($PickerMode.ToLowerInvariant())-mode" }
if ($RangeMode) { $mode += "--$($RangeMode.ToLowerInvariant())-mode" }
if ($CommandMode) { $mode += '--command-mode' }
if ($NavigationRow) { $mode += "--$NavigationRow-row" }
if ($SplitMode) { $mode += '--split-mode' }
if ($SplitMode -eq 'Toggle') { $mode += '--split-toggle' }
if ($ComboMode) { $mode += '--combo-mode' }
if ($EditableMode) { $mode += '--editable-mode' }
if ($FramedTools) { $mode += '--framed-tools' }
if ($StackedTools) { $mode += '--stacked-tools' }
if ($StatusGrid) { $mode += '--status-grid' }
if ($ActionGrid) { $mode += '--action-grid' }
if ($SwitchMode) { $mode += '--switch-mode' }
elseif ($ToggleMode) { $mode += '--toggle-mode' }
if ($BoundSettings) { $mode += '--bound-settings' }
if ($HostTemplate) { $mode += '--host-template' }
if ($HeaderSelector) { $mode += '--header-selector' }
if ($GridTemplate) { $mode += '--grid-template' }
if ($GridGap) { $mode += '--grid-gap' }
if ($OwnedEditor -eq 'ControllerExit') {
    if ($Runtime18 -or $ReleaseEditorFocus) { throw 'ControllerExit needs the 2.7 adapter discovery path' }
    $mode += '--controller-in-command'
}
if ($NestedCommand) {
    if ($OwnedEditor -ne 'Red') { throw 'NestedCommand requires OwnedEditor Red' }
    $mode += '--nested-command'
}
if ($ReleaseEditorFocus) {
    if (!$OwnedEditor -and !$StockRow -and !$RowHandoff) { throw 'ReleaseEditorFocus requires an editor scenario' }
    $mode += '--release-editor-focus'
}
if ($OwnedEditor) {
    $mode += '--owned-editor'
    $mode += if ($OwnedEditor -eq 'Stock') { '--stock-exit' } else { '--editor-exit' }
}
if ($PendingCommand) {
    $SharedHeader = $true
    $mode += '--pending-command'
}
if ($PendingTitle) { $mode += '--pending-title' }
if ($RowHandoff) { $mode += '--row-handoff' }
if ($DiscoverRow) { $mode += '--discover-row' }
if ($StockRow) { $mode += '--stock-row' }
if ($FooterTitle) { $mode += '--footer-title' } elseif ($DialogGrid) { $mode += '--dialog-grid' }
if ($PresenterTitle) { $mode += '--presenter-title' }
if ($Runtime18) {
    if (!$Navigation) { $HostStandard = $true }
    $mode += '--runtime18'
}
if ($MixedFrame) {
    if ($Runtime18 -or $Navigation) { throw 'MixedFrame requires the standard 2.7 host' }
    $mode += '--mixed-frame'
    $FrameStandard = $SharedHeader = $true
}
if ($OccupiedContent) {
    if ((!$Runtime18 -and !$ButtonHeader) -or $Navigation) {
        throw 'OccupiedContent needs a standard title. Use Runtime18 or ButtonHeader'
    }
    $mode += '--occupied-content'
    $SharedHeader = $true
}
if ($ShiftAction) { $mode += '--shift-action' }
if ($CenterAction) { $mode += '--center-action' }
if ($ButtonHeader) { $mode += '--button-header' }
if ($ToggleHeader) { $mode += '--toggle-header' }
if ($LinkAction) { $mode += '--link-action' }
if ($SharedHeader) { $mode += '--shared-header'; $HostStandard = $true }
if ($FrameStandard) { $mode += '--frame-standard'; $HostStandard = $true }
if ($HostStandard -and $Navigation) { throw 'Choose one title template' }
if ($HostStandard) { $mode += '--host-standard' }
$desktop = if ($PickerMode -or $AdaptiveNavigation -or $HostStandard -or $DialogGrid -or $PresenterTitle) { '--inactive' } else { '--active' }
Push-Location -LiteralPath $run.FullName
try {
    $adapter = @(Get-Content "$release/adapters.ini" | Where-Object { $_ -match '^File=MacdowsWinUI3Inline-[a-f0-9]+\.dll$' })
    if ($adapter.Count -ne 1) { throw 'Expected one WinUI adapter in the selected build' }
    $env:MACDOWS_WINUI3_FIXTURE_DLL = (Resolve-Path -LiteralPath (Join-Path $release $adapter[0].Substring(5))).Path
    & "$release/IsolatedDesktopRunner.exe" $desktop --timeout-ms 15000 --startup-desktop "$release/WinUI3InlineTarget.exe" @mode 2>&1 |
        Tee-Object -FilePath 'desktop.log'
    $code = $LASTEXITCODE
    Write-Output $run.FullName
    if (!(Test-Path -LiteralPath "$scenario.log") -and (Test-Path -LiteralPath 'fixture-resources.log')) {
        throw "WinUI fixture failed before $scenario checks. $(Get-Content -LiteralPath 'fixture-resources.log' -Raw)"
    }
    $log = @(Get-Content -LiteralPath "$scenario.log")
    $log
    $completed = Select-String -LiteralPath 'desktop.log' -Quiet -Pattern 'isolated-desktop-end; child-exit=0; timed-out=0;'
    $passed = if ($OwnedEditor) {
        $pathVerified = if ($OwnedEditor -eq 'ControllerExit') {
            ($log -ccontains 'PASS attach via adapter with independent controller') -and
            ($log -ccontains 'PASS controller exit waits for native system command to return') -and
            ($log -cmatch '^header removed inset=([1-9]\d*) cols=12 padding=\1,0 frame=1$') -and
            ($log -cmatch '^first restored layout inset=([1-9]\d*) cols=12 padding=\1,0 frame=1$') -and
            ($log -ccontains 'PASS automatic release restores original title, input and selection')
        } elseif ($OwnedEditor -eq 'Stock') {
            $log -match '^PASS stock editor with selection and no adapter loaded$'
        } else {
            ($log -match '^PASS only the owned editor has lights and its selected text still has focus$') -and
            ($log -match '^PASS button belongs to framework passthrough region$')
        }
        $pathVerified -and !($log -match '^stopped=') -and $log[-1] -eq 'application returned' -and
        ($log -match '^PASS owner command after closing selected editor$') -and
        ($log -match '^PASS owner still has its stock caption and help button$') -and ($log -match '^closing editor=2 selected=5$')
    } elseif ($RowHandoff -or $StockRow) {
        ($log -ccontains "PASS $scenario lifecycle") -and ($log[-1] -eq 'application returned') -and
        ($log -cmatch '^row closed adapter=[01] focus=\d+ selected=4$') -and
        (!$StockRow -or ($log -ccontains 'PASS stock page selection and help without adapter')) -and
        (!$ReleaseEditorFocus -or ($log -ccontains 'PASS accepted page close preserves selection and releases focus'))
    } else { $log[-1] -eq "PASS $scenario lifecycle" }
    if ($GridGap -and $log -cnotcontains 'PASS host spacer resize preserves input and original column') { throw 'Missing toolbar spacer check' }
    if ($NestedCommand -and $log -cnotcontains 'PASS single validation after nested system command with no busy loop') {
        throw 'Missing nested system command validation'
    }
    if ($ReleaseEditorFocus -and $OwnedEditor) {
        $routing = if ($OwnedEditor -eq 'Stock') { 'PASS stock caption and pre-close routes unchanged after veto' }
                   else { 'PASS adapted title retains all input routes after veto' }
        if ($log -cnotcontains $routing) { throw 'Missing post-cancellation input checks' }
        foreach ($check in 'cancelled close preserves title, keyboard focus and selection',
                          'cross-window focus target rejected',
                          'editor focus released after close decision with selection retained') {
            if ($log -cnotcontains "PASS $check") { throw "Missing close evidence for $check" }
        }
    }
    if ($InnerLights) {
        if ($log -cnotcontains 'PASS native controls returned after repair') { throw 'Missing inner strip repair' }
    } elseif ($MenuPermissions) {
        foreach ($check in 'original menu and left title ready on first render',
                           'original system menu changed close and dismissed',
                           'only red unavailable after native menu',
                           'independent body action while red disabled',
                           'focus recovered same red without a style change',
                           'permission round trip cancelled the pending close',
                           'new close delivered once without restoring native controls',
                           'host menu and native controls returned') {
            if ($log -cnotcontains "PASS $check") { throw "Missing system menu evidence for $check" }
        }
        if ($log -cnotcontains 'system menu updates=1 exits=1 enabled=0') { throw 'Missing native menu cycle' }
    } elseif ($AdaptiveNavigation -or ($DialogGrid -and !$FooterTitle)) {
        foreach ($check in 'hidden navigation row restores controls at first render',
                           'navigation recovers with fresh buttons at first render',
                           'retired close ignored and original navigation action preserved') {
            if ($log -cnotcontains "PASS $check") { throw "Missing title row evidence for $check" }
        }
    }
    if ($PickerMode -and ($log -cnotcontains 'PASS original date or time editor retained' -or
        $log -cnotcontains 'PASS picker keeps its value and route after release')) {
        throw "Missing $PickerMode input check"
    }
    if ($RangeMode -and ($log -cnotcontains 'PASS original range and value retained' -or
        $log -cnotcontains 'PASS range control keeps its value and route after release')) {
        throw "Missing $RangeMode command or input on release"
    }
    if ($AdaptiveNavigation -and $log -cnotcontains 'PASS compact toggle opens the original pane once') {
        throw "Missing adaptive navigation action ($code)"
    }
    if ($SearchExit) {
        $passed = ($log -ccontains 'PASS suggestions available before attach') -and
                  ($log -ccontains 'PASS original selection and input route') -and
                  !($log -match '^stopped=') -and $log[-1] -eq 'application returned'
        if ($SearchExit -eq 'Red') {
            $passed = $passed -and ($log -ccontains 'PASS vetoed red close retains search popup, selection and native suppression') -and
                      ($log -ccontains 'PASS accepted search close hands focus to its own toolbar') -and
                      ($log -ccontains 'search closed pending=0 vetoes=1 query=0')
        } else {
            $condition = if ($SearchExit -eq 'Stock') { 'PASS stock search exits without loading an adapter' }
                         else { 'PASS declined search remains usable before immediate exit' }
            $passed = $passed -and ($log -ccontains $condition) -and
                      ($log -ccontains 'PASS search exit starts with a pending first frame') -and
                      ($log -ccontains 'cancelled unconsumed first frame before exit') -and
                      ($log -ccontains 'search closed pending=0 vetoes=0 query=0')
        }
    }
    if (!$SearchExit -and $WrappedSearch -and $log -cnotcontains 'PASS interactive search sibling keeps original title and focus') {
        throw 'Missing interactive sibling handoff evidence'
    }
    if (!$SearchExit -and $SearchSlot -and $log -cnotcontains 'PASS center search binding and hierarchy preserved through release') {
        throw 'Missing bound title search evidence'
    }
    if ($SuggestEditor -and !$SlotLayout) {
        foreach ($item in 'search routed at startup', 'search handed off on page replacement',
                          'new search control routed after original toolbar replacement') {
            if ($log -cnotcontains "PASS $item") { throw "Missing search handoff evidence for $item" }
        }
    }
    if (!$SearchExit -and $SuggestEditor -and $SlotLayout) {
        foreach ($item in 'suggestions available before attach', 'open suggestions retained through attach',
                          'original search query submitted once', 'open suggestions retained through release') {
            if ($log -cnotcontains "PASS $item") { throw "Missing search evidence for $item" }
        }
    }
    if ($EditableMode) {
        foreach ($check in 'picker has the selected item after keyboard focus settles',
                           'original picker accepts an uncommitted selection',
                           'picker keeps its selection when a sibling changes width',
                           'picker keeps its live draft, focus and selection on release') {
            if ($log -cnotcontains "PASS $check") { throw "Missing editable ComboBox evidence for $check" }
        }
    }
    if ($NavigationRow) {
        foreach ($check in 'navigation remains in the original toolbar',
                           'navigation fires once without replacing the title', 'navigation and selection survive release') {
            if ($log -cnotcontains "PASS $check") { throw "Missing $NavigationRow evidence for $check" }
        }
    }
    if ($CommandMode) {
        foreach ($check in 'command bar primary and overflow retain title input',
                           'command bar primary runs alone', 'original command overflow opens',
                           'overflow fires once without replacing the title',
                           'command vectors and both input routes survive release') {
            if ($log -cnotcontains "PASS $check") { throw "Missing CommandBar evidence for $check" }
        }
    }
    if ($SplitMode) {
        foreach ($check in 'both split command surfaces retain title input',
                           'primary split command fires alone',
                           'secondary split command opens its original flyout',
                           'flyout command runs once without retriggering primary',
                           'split command retains both routes and state after release') {
            if ($log -cnotcontains "PASS $check") { throw "Missing split command evidence for $check" }
        }
    }
    if ($ComboMode) {
        foreach ($check in 'original drop-down opened with both options and unchanged caption',
                           'original selector receives one choice without unloading',
                           'selector retains its choice and input on release') {
            if ($log -cnotcontains "PASS $check") { throw "Missing ComboBox evidence for $check" }
        }
    }
    if ($FramedTools -and $log -cnotcontains 'PASS framed switch keeps its own visibility and padding') {
        throw 'Missing framed switch check'
    }
    if ($FramedTools -and $log -cnotcontains 'PASS framed toolbar retains its child and updated padding') {
        throw 'Framed toolbar ownership or padding did not survive layout'
    }
    if ($StackedTools -and ($log -cnotcontains 'PASS stacked editor changes direction and retains progress' -or
        $log -cnotcontains 'PASS collapsed options group keeps the original switch visible locally')) {
        throw 'Stacked toolbar check missing'
    }
    if ($StatusLayers -and ($log -cnotcontains 'PASS status ring replaces the icon in its original cell' -or
        $log -cnotcontains 'PASS same status image returns in the mirrored row')) {
        throw 'Status artwork failed to return'
    }
    if ($StatusGrid -and $log -cnotcontains 'PASS status label and progress update in the original cells') {
        throw 'Status grid update failed'
    }
    if ($LinkAction -and $log -cnotcontains 'PASS original link remains in the bound header') {
        throw 'The original header link was not exercised'
    }
    if ($ToggleHeader -and $log -cnotcontains 'PASS direct toggle keeps its binding, checked state and focus on detach') {
        throw 'Direct toggle did not preserve state on release'
    }
    if ($ActionGrid -and $log -cnotcontains 'PASS nested grid retains its own columns and spacing') {
        throw 'Missing nested grid preservation check'
    }
    if ($SwitchMode -and $log -cnotcontains 'PASS faded tools action and collapsed switch keep their original state') {
        throw 'Missing switch and tools visibility check'
    }
    if ($ToggleMode -and ($log -cnotcontains 'PASS toggle state changed through its own provider' -or
                         $log -cnotcontains 'PASS checked toggle retains its own route on release')) {
        throw "WinUI fixture did not preserve the original toggle ($code)"
    }
    if ($PendingCommand -and $log -cnotcontains 'PASS stale close suppressed, normal and native close preserved') {
        throw 'Missing queued title command checks'
    }
    if ($DiscoverRow -and $log -cnotcontains 'PASS adapter discovered the correct root before show') {
        throw 'Missing adapter root discovery'
    }
    if ($RowHandoff -and ($log -cnotcontains 'PASS row handoff preserves commands, binding and editor' -or
        $log -cnotcontains 'PASS brief row height limit cancels the queued close' -or
        $log -cnotcontains 'PASS brief frame fade cancels the queued close' -or
        $log -cnotcontains 'PASS transient frame clip cancels a queued close' -or
        $log -cnotcontains 'PASS clearing title clip preserves editor and commands' -or
        @($log -ceq 'PASS first presentation has working title routes').Count -ne 9 -or
        @($log -ceq 'PASS first presentation has working native controls').Count -ne 7)) {
        throw 'Missing row recovery and command evidence'
    }
    if ($PendingTitle -and $FrameStandard) {
        $frameCheck = if ($Runtime18) { 'PASS restored path accepts new clicks only' } else { 'PASS obsolete frame and page clicks blocked' }
        if ($log -cnotcontains $frameCheck) { throw 'Missing Frame and Page handoff checks' }
    }
    if ($InitialPath -and ($log -cnotcontains 'PASS initial path source owns its geometry before the template' -or
                           $log -cnotcontains 'PASS template owns a distinct icon with the initial geometry')) {
        throw 'Missing initial path source or template handoff'
    }
    if ($RenewPath -and $log -cnotcontains 'PASS initial path cancellation and renewal keep the source') {
        throw 'Missing initial title cancellation or renewal'
    }
    if ($PendingPath -and $log -cnotcontains 'PASS pending request retains original caption') {
        throw 'Missing pre-activation request evidence'
    }
    if ($EarlyPathAttach -and $log -cnotcontains 'PASS path and inline title ready at first rendering callback') {
        throw 'Missing early attachment evidence'
    }
    if ($TemplatePath -and !$InitialPath -and $log -cnotcontains 'PASS template path before first rendering callback') {
        throw 'Missing first rendering path evidence'
    }
    if ($LoadedPath -and $log -cnotcontains "static icon=Path") {
        throw "WinUI fixture did not retain the loaded path geometry ($code)"
    }
    if ($PresenterTitle) {
        foreach ($result in @('one automatic command drag refresh', 'one automatic search drag refresh',
            'cancel queued update without touching replacement drag', 'equal width column swap keeps search separate from drag',
            'outer track changes refresh the original drag once before rendering',
            'restoring the outer tracks preserves the search and lamp row',
            'new track objects keep drag off search and submit', 'retired track no longer updates drag',
            'replacement tracks now drive drag updates', 'replacement track changes preserve search and lamps',
            'presenter detach preserves replacement search and restores native controls',
            'stock search and submit separate from drag and native controls',
            'restored search and submit separate from drag and native controls',
            'detached mirrored search and drag remain separate', 'unloading the presenter cancels pending drag refresh')) {
            if ($log -cnotcontains "PASS $result") { throw "Missing presenter evidence for $result" }
        }
    }
    if ($CancelBeforeLoad -and $log -cnotcontains 'PASS bitmap request cancelled and renewed before Loaded') {
        throw 'Missing early cancellation evidence'
    }
    if ($PendingBitmap -and $log -cnotcontains 'PASS bitmap title ready at first rendering callback') {
        throw 'Missing first rendering bitmap evidence'
    }
    if ($BitmapIcon -and $log -cnotcontains "static icon=Bitmap") {
        throw "WinUI fixture did not observe the loaded bitmap ($code)"
    }
    if ($SymbolIcon -and $log -cnotcontains "static icon=Symbol") {
        throw "WinUI fixture did not observe the requested SymbolIcon element ($code)"
    }
    if ($CaptionRecreate -and (@($log -ceq 'PASS silent replacement suppressed in live template').Count -ne 2 -or
        $log -cnotcontains 'PASS unmanaged replacement works after detach')) {
        throw 'Missing WinUI renderer creation and release evidence'
    }
    if ($code -or !$completed -or !$passed -or ($log -match '^FAIL ')) {
        throw "WinUI $scenario test failed ($code)"
    }
} finally {
    $env:MACDOWS_WINUI3_FIXTURE_DLL = $previous
    Pop-Location
}
