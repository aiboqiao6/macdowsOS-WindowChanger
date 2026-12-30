param([Parameter(Mandatory)][string]$Release, [switch]$Runtime18, [switch]$Owned, [switch]$SwitchTitle, [switch]$RebuildTitle, [switch]$AfterDetach, [switch]$Tall, [switch]$OverrideHeight, [switch]$RestartController, [switch]$MultiIsland, [switch]$NativeSites, [switch]$SiteMenu)
$ErrorActionPreference='Stop'
$bin=(Resolve-Path $Release).Path
$run=New-Item -ItemType Directory -Path (Join-Path (Split-Path (Split-Path $PSScriptRoot)) ("out/winui-system-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))
Push-Location $run.FullName
try {
    $run.FullName
    $options='--system-frame --unmarked'
    $extra=@()
    if ($SiteMenu) { $NativeSites=$true; $options+=' --site-menu' }
    if ($NativeSites) {
        if ($PSBoundParameters.Keys | Where-Object { $_ -notin 'Release','Runtime18','NativeSites','SiteMenu' }) {
            throw 'NativeSites uses a native HWND with two independent content sites'
        }
        $options+=' --native-sites'
    }
    if ($RestartController) { $extra+='--restart-controller'; $AfterDetach=$true }
    if ($MultiIsland) { $options+=' --multi-island'; $AfterDetach=$true }
    if ($Runtime18) { $options+=' --runtime18' }
    if ($Owned) { $options+=' --owned-system' }
    if ($OverrideHeight) { $options+=' --override-height'; $AfterDetach=$true }
    if ($Tall) { $options+=' --tall-before-detach'; $AfterDetach=$true }
    if ($AfterDetach) { $options+=' --after-detach'; $SwitchTitle=$true }
    if ($RebuildTitle) { $options+=' --rebuild-title'; $SwitchTitle=$true }
    if ($SwitchTitle) { $options+=' --switch-title' }
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --active-root @extra --observe-ms 2150 --require-layout-paint SystemFrame "$bin/WinUI3InlineTarget.exe" $options *> desktop.log
    $rc=$LASTEXITCODE
    $log=Get-Content desktop.log
    $log -match 'replacement-controller|class=WinUIDesktopWin32WindowClass|class=NativeSiteFixture|system-menu-layout|restored=|exitedAfterClose=|failures=|child-exit='
    $body=Get-Content system-frame.log
    $body
    if ($NativeSites) {
        $items=if ($SiteMenu) { 6 } else { 4 }
        $passed=if ($SiteMenu) { 7 } else { 4 }
        $restoredMenu=[int]$SiteMenu.IsPresent
        if ($rc -or !($log -match '^failures=0;') -or !($log -match 'child-exit=0; timed-out=0; inactive=1') -or
            !($log -match 'class=NativeSiteFixture .*ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=266 .*originalLayoutReady=1') -or
            !($log -match "kind=23 .*originalsVisible=0 originalsEnabled=0 count=$items delegatedMenuVerified=1") -or
            !($log -match 'restored=1 aliveOwned=1') -or !($log -match 'exitedAfterClose=1') -or
            ($body -match '^FAIL') -or @($body -match '^PASS ').Count -ne $passed -or
            $body -cnotcontains "closed menu=$restoredMenu caption=1 commands=2 sibling=1") { throw 'Native site handoff failed' }
        return
    }
    if ($rc -or !($log -match '^failures=0;') -or !($log -match 'child-exit=0; timed-out=0; inactive=1') -or !($log -match 'class=WinUIDesktopWin32WindowClass .*ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=266 .*originalLayoutReady=1') -or
        !($log -match 'kind=23 .*originalsVisible=0 originalsEnabled=0 count=4 delegatedMenuVerified=1') -or
        !($log -match 'restored=1 aliveOwned=1') -or !($log -match 'exitedAfterClose=1') -or
        ($body -match '^FAIL') -or @($body -match '^PASS ').Count -ne (3+[int]$Owned.IsPresent+3*[int]$SwitchTitle.IsPresent+3*[int]$RebuildTitle.IsPresent+3*[int]$AfterDetach.IsPresent+(3+[int]$RebuildTitle.IsPresent)*[int]$MultiIsland.IsPresent) -or
        ($SwitchTitle -and ($body -match 'sameLease=0' -or !($body -match '^system render .*sameLease=1'))) -or
        ($AfterDetach -and $body -cnotcontains 'PASS first independent render restores caption controls and original height') -or
        ($RestartController -and !($log -match 'replacement-controller ready=1 rebound=1 adapter=266 kind=301 items=4 released=1')) -or
        ($OverrideHeight -and $body -cnotcontains 'host selected height=1') -or
        ($Owned -and $body -cnotcontains 'PASS owned close veto and independent parent') -or
        $body -cnotcontains 'closed menu=0 caption=1 commands=1') { throw 'WinUI system frame was not verified' }
} finally { Pop-Location }
