[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(Mandatory,ParameterSetName='Run')][string]$Release,
    [Parameter(ParameterSetName='Run')][ValidateSet('x64','Win32')][string]$Architecture='x64',
    [Parameter(ParameterSetName='Run')][switch]$Early,
    [Parameter(ParameterSetName='Run')][switch]$Blank,
    [Parameter(ParameterSetName='Run')][switch]$Cold,
    [Parameter(ParameterSetName='Run')][switch]$Bare,
    [Parameter(ParameterSetName='Run')][switch]$Mixed,
    [Parameter(ParameterSetName='Run')][switch]$Bars,
    [Parameter(ParameterSetName='Run')][switch]$Tabs,
    [Parameter(ParameterSetName='Run')][switch]$Multiple,
    [Parameter(ParameterSetName='Run')][switch]$SplitTabs,
    [Parameter(ParameterSetName='Run')][switch]$Navigation,
    [Parameter(ParameterSetName='Run')][switch]$Report,
    [Parameter(ParameterSetName='Run')][switch]$TabPane,
    [Parameter(ParameterSetName='Run')][switch]$Nested,
    [Parameter(ParameterSetName='Run')][switch]$Composition,
    [Parameter(ParameterSetName='Run')][switch]$Positional,
    [Parameter(ParameterSetName='Run')][switch]$Reload,
    [Parameter(ParameterSetName='Run')][switch]$Existing,
    [Parameter(Mandatory,ParameterSetName='Read')][string]$CheckDirectory
)
$ErrorActionPreference='Stop'
if ($PSCmdlet.ParameterSetName -eq 'Run') {
    $root=Split-Path (Split-Path $PSScriptRoot)
    $bin=(Resolve-Path -LiteralPath $Release).Path
    $build=Join-Path $root "out/webview2-native-$Architecture"
    if ($Bare) {
        if ($Positional) { throw 'Bare has no application menu' }
        $Blank=$true
    }
    if ($Cold) { $Blank=$true }
    if ($Blank -and ($Early -or $Existing)) { throw 'Blank requires startup before the view request' }
    $mode=if ($Blank) {'blank'} elseif ($Early) {'early'} else {'ready'}
    if ($Cold) { $mode+='-cold' }
    if ($Bare) { $mode+='-bare' }
    if ($Mixed -and $Bars) {throw 'Choose one client layout'}
    if ($Mixed) { $mode+='-mixed' }
    if ($Bars) { $mode+='-bars' }
    if ($SplitTabs) {
        if ($Multiple -or $Early -or $Blank -or $Composition) {throw 'SplitTabs uses two ready windowed controllers'}
        $Tabs=$true
        $mode+='-split'
    }
    if ($Multiple) {
        if ($Early -or $Blank -or $Composition) {throw 'Multiple uses windowed controllers ready before first show'}
        $Tabs=$true
        $mode+='-multiple'
    }
    if ($Report) { $Navigation=$true; $mode+='-report' }
    if ($TabPane) { $Tabs=$true; $mode+='-outer' }
    if ($Navigation) { $mode+='-navigation' }
    if ($Tabs) { $mode+='-tabs' }
    if ($Nested) { $mode+='-nested' }
    if ($Composition) { $mode+='-composition' }
    if ($Existing -and $Early) { throw 'Existing requires ready controllers' }
    if ($Positional) { $mode+='-positional' }
    if ($Reload -and $Existing) { throw 'Reload requires startup mode' }
    if ($Reload) { $mode+='-reload' }
    if ($Existing) { $mode+='-existing' }
    $name=$mode+'-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')
    $CheckDirectory=(New-Item -ItemType Directory -Path "$build/$name" -Force).FullName
    Write-Output $CheckDirectory
    & cmake -S $PSScriptRoot -B "$build/build" -G 'Visual Studio 17 2022' -A $Architecture *> "$CheckDirectory/configure.log"
    if ($LASTEXITCODE) {throw 'CMake configuration failed'}
    & cmake --build "$build/build" --config Release *> "$CheckDirectory/build.log"
    if ($LASTEXITCODE) {throw 'WebView2 host build failed'}
    $testArgs='"'+$CheckDirectory+'" '+$mode
    if ($Existing) {
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18500 --startup-desktop `
            "$build/build/Release/WebView2Frame.exe" $CheckDirectory $mode "$bin/ControllerTestHost.exe" *> "$CheckDirectory/desktop.log"
    } else {
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18500 --startup-desktop `
            "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 4000 `
            --restoration-snapshots webview-system "$build/build/Release/WebView2Frame.exe" $testArgs *> "$CheckDirectory/desktop.log"
    }
    if ($LASTEXITCODE) {throw 'Controller observation failed'}
}
$hostLog=Get-Content -LiteralPath "$CheckDirectory/frame.log"
$probe=Get-Content -LiteralPath "$CheckDirectory/desktop.log"
$earlyCount=@($hostLog -match '^controller requested$').Count
if ($earlyCount -notin 0,2 -or @($hostLog -match '^PASS controller pending at first show$').Count -ne $earlyCount -or
    @($hostLog -match '^PASS loader without a direct view').Count -ne 2 -or
    $hostLog -cmatch '^FAIL(?:\s|$)' -or !($hostLog -match '^failures=0$')) {throw 'Missing WebView2 frame or input handoff'}
if ($Reload -or (Split-Path $CheckDirectory -Leaf) -match '-reload-') {
    $count = if ((Split-Path $CheckDirectory -Leaf) -match '-(multiple|split)-') {4} else {2}
    if (@($hostLog -match '^PASS offline reload preserves controller parent and command row$').Count -ne $count) {
        throw 'Not all browser controllers retained the original command row'
    }
}
if ($Positional -and !($hostLog -match '^PASS Inspect uses original menu and position$')) {
    throw 'Missing positional menu callback'
}
if (($Cold -or (Split-Path $CheckDirectory -Leaf) -match '^blank-cold-') -and
    !($hostLog -match '^PASS first presentation precedes both SDK and browser runtime$')) { throw 'SDK already loaded' }
if ($TabPane -and @($hostLog -match '^PASS native tab pane created').Count -ne 2) {throw 'Missing tab panes'}
if ($Report -and @($hostLog -match '^PASS navigation round trip preserves report').Count -ne 2) {throw 'Missing report checks'}
if ($Navigation -and (@($hostLog -match '^PASS navigation round trip').Count -ne 2 -or
    !($hostLog -match '^PASS navigation cancels old close'))) {throw 'Missing navigation checks'}
if (($SplitTabs -or (Split-Path $CheckDirectory -Leaf) -match '-split-') -and
    (@($hostLog -match '^PASS second tab selection preserves first').Count -ne 4 -or
     @($hostLog -match '^PASS old close retired after second group').Count -ne 2)) {throw 'Missing split tab checks'}
if ($Multiple -and @($hostLog -match '^PASS native tab selection switches independent').Count -ne 10) {
    throw 'Missing second controller handoff'
}
$blankMode=$Blank -or (Split-Path $CheckDirectory -Leaf) -match '^blank-'
if ($blankMode -and (@($hostLog -match '^PASS empty native frame ready').Count -ne 2 -or
    @($hostLog -match '^PASS view arrival preserves first menu row').Count -ne 2)) {
    throw 'Missing empty frame handoff or menu stability'
}
if (($Mixed -or ($hostLog -match '^mixed client controls$')) -and
    (@($hostLog -match '^PASS native edit').Count -ne 4 -or
     @($hostLog -match '^PASS same-id client').Count -ne 4 -or
     !($hostLog -match '^PASS client clicks never') -or
     (!$blankMode -and !$earlyCount -and @($hostLog -match '^PASS unrecognized sibling').Count -ne 2))) {
    throw 'Missing mixed native controls or command isolation'
}
if (($Bars -or (Split-Path $CheckDirectory -Leaf) -match '-bars-') -and
    (@($hostLog -match '^PASS toolbar invokes').Count -ne 4 -or
     !($hostLog -match '^PASS toolbar did not invoke') -or
     (!$blankMode -and !$earlyCount -and @($hostLog -match '^PASS unrecognized sibling').Count -ne 2))) {
    throw 'Missing native toolbar or status checks'
}
if (($Tabs -or (Split-Path $CheckDirectory -Leaf) -match '-tabs-') -and
    (@($hostLog -match '^PASS native tab selection').Count -ne 10 -or
     @($hostLog -match '^PASS old close retired after tab round trip').Count -ne 2 -or
     (!$blankMode -and !$earlyCount -and @($hostLog -match '^PASS unrecognized tab content rejected').Count -ne 2))) {
    throw 'Missing native tab handoff or page selection'
}
if (($Nested -or $hostLog -match '^nested view pane$') -and
    @($hostLog -match '^PASS SDK view belongs to original client pane$').Count -ne 2) {throw 'Missing nested SDK views'}
if (($Composition -or $CheckDirectory -match '[-]composition-') -and
    @($hostLog -match '^PASS composition visual connected$').Count -ne 2) {throw 'Missing composition visuals'}
if ($Existing -or $hostLog -match '^PASS both original frames visible') {
    if (!($hostLog -match '^PASS menu-free blank main left intact') -or
        !($hostLog -match '^PASS owned frame without browser on parent left intact')) {throw 'Unexpected empty frame takeover'}
    if (!($hostLog -match '^PASS both original frames and business menu restored') -or
        !($probe -match '^isolated-desktop-end; child-exit=0; timed-out=0; inactive=1')) {throw 'Missing existing frame restore'}
    "PASS $(@($hostLog -match '^PASS ').Count) checks, both existing frames restored"
    return
}
$bareMode=$Bare -or (Split-Path $CheckDirectory -Leaf) -match '-bare-'
if ($bareMode -and (!($hostLog -match '^menu-free redraw surface$') -or
    !($hostLog -match '^PASS no business menu or spurious command$'))) { throw 'Missing bare surface checks' }
$mainCount=if ($bareMode) { '4 ' } else { '5 ' }
$owned='^  class=FrameTest.WebHost .*eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=301 alive=1'
$row='^  system-menu-layout; known=1 .*originalsVisible=0 originalsEnabled=0 count='
if (@($probe -match $owned).Count -ne 2 -or !($probe -match ($row+$mainCount)) -or !($probe -match ($row+'2 ')) -or
    !($probe -match '^  restored=2 aliveOwned=2$') -or !($probe -match '^failures=0;') -or
    !($probe -match '^isolated-desktop-end; child-exit=0; timed-out=0; inactive=1')) {
    throw 'Missing system control retirement, show or restore'
}
"PASS $(@($hostLog -match '^PASS ').Count) checks, both native WebView2 frames restored"
