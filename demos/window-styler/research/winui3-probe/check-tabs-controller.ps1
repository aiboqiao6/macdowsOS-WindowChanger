param(
    [Parameter(Mandatory)][string]$Release,
    [switch]$Runtime18,
    [ValidateSet('Title','Rebuild','Withdrawal','Unconfirmed')][string]$Case='Title'
)
$ErrorActionPreference='Stop'
$release=(Resolve-Path -LiteralPath $Release).Path
$root=Split-Path (Split-Path $PSScriptRoot)
$run=New-Item -ItemType Directory -Path (Join-Path $root ('out/tab-controller-' + (Get-Date -Format 'yyyyMMdd-HHmmssfff')))
$options='--tab-title --controller-tabs --unmarked'
if ($Runtime18) { $options+=' --runtime18' }
switch ($Case) {
    Rebuild { $options+=' --rebuild-tabs' }
    Withdrawal { $options+=' --retire-tabs' }
    Unconfirmed { $options+=' --unconfirmed-tabs' }
}
Push-Location -LiteralPath $run.FullName
try {
    $run.FullName
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop "$release/InstalledWindowProbe.exe" "$release/ControllerTestHost.exe" --active-root --observe-ms 1800 --idle-sample-ms 1400 --require-layout-paint Tabs "$release/WinUI3InlineTarget.exe" $options *> controller.log
    $code=$LASTEXITCODE
    $log=Get-Content -LiteralPath controller.log
    $layout=Get-Content -LiteralPath tabs.log
    $log -match 'class=WinUIDesktopWin32WindowClass .*eligible=|idle-sample|restored=|exitedAfterClose=|failures=|isolated-desktop-end'
    $layout
    if ($layout -match '^FAIL |^error' -or $layout[-1] -ne 'returned' -or
        !($log -match 'exitedAfterClose=1') -or !($log -match 'timed-out=0; inactive=1') -or
        !($log -match 'idle-sample .*cpuKnown=1 .*captionRepaints=0')) {
        throw "TabView lifecycle failed ($code)"
    }
    $title=@($log -match 'class=WinUIDesktopWin32WindowClass .*eligible=1 ')
    if ($title.Count -ne 1) { throw 'Expected one eligible WinUI window' }
    if ($Case -eq 'Unconfirmed') {
        # The positive probe must reject this window. Assert the independent
        # host evidence as well, so a launch failure cannot pass as rejection.
        if ($code -ne 1 -or !($log -match '^failures=2;') -or
            !($title -match 'ownedAtShowNotification=0 .*synchronous=0 timing=0 fixtureFirstPaint=3 ownedAfterStartup=0 adapter=0 .*originalLayoutReady=0') -or
            $layout -notcontains 'PASS unconfirmed footer unchanged' -or
            $layout -notcontains 'PASS unconfirmed mirror unchanged') { throw 'Unconfirmed title changed' }
        return
    }
    foreach ($test in 'registered host drag before show','duplicate binding rejected','controller first TabView render',
                      'controller mirror first render','controller theme first render','controller tools and add') {
        if ($layout -notcontains "PASS $test") { throw "Missing TabView check $test" }
    }
    if ($Case -eq 'Withdrawal') {
        if ($code -ne 1 -or !($log -match '^failures=1;') -or
            $layout -notcontains 'PASS retired title restores caption, tools and drag' -or
            !($title -match 'ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 ownedAfterStartup=0 adapter=0')) { throw 'Route withdrawal failed' }
        return
    }
    if ($code -or !($title -match 'ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 ownedAfterStartup=1 adapter=266 .*moduleOriginVerified=1 .*originalLayoutReady=1') -or
        !($log -match 'restored=1 aliveOwned=1') -or !($log -match '^failures=0;') -or
        ($Case -eq 'Rebuild' -and $layout -notcontains 'PASS controller rebuilt first render')) {
        throw "TabView controller verification failed ($code)"
    }
} finally { Pop-Location }
