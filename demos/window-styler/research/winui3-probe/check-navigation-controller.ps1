param([Parameter(Mandatory)][string]$Release,[switch]$DialogGrid,[switch]$SwapNavigation,[switch]$Runtime18,[switch]$FooterTitle,[switch]$RowReturn)
$ErrorActionPreference='Stop'
if ($RowReturn -and $FooterTitle) { throw 'Use a fixed dialog or the two-row navigation template for RowReturn' }
$release=(Resolve-Path -LiteralPath $Release).Path
$run=New-Item -ItemType Directory -Path (Join-Path (Split-Path (Split-Path $PSScriptRoot)) ("out/navigation-controller-" + (Get-Date -Format 'yyyyMMdd-HHmmss')))
Push-Location -LiteralPath $run.FullName
try {
    $run.FullName
    $options='--navigation-title --observe-first-title --unmarked'
    if ($RowReturn) { $options+=' --observe-row-return' }
    if ($Runtime18) { $options+=' --runtime18' }
    if ($SwapNavigation) { $DialogGrid=$true; $options+=' --swap-navigation' }
    if ($FooterTitle) { $DialogGrid=$true; $options+=' --footer-title' } elseif ($DialogGrid) { $options+=' --dialog-grid' }
    $replacement=if ($FooterTitle -and !$SwapNavigation) { '^PASS controller preserved strip' } else { '^PASS controller moved lights' }
    $desktop=if ($RowReturn -or $DialogGrid -or $Runtime18) {'--inactive'} else {'--active'}
    & "$release/IsolatedDesktopRunner.exe" $desktop --timeout-ms 16000 --startup-desktop "$release/InstalledWindowProbe.exe" "$release/ControllerTestHost.exe" --active-root --observe-ms 2600 --idle-sample-ms 2000 --require-layout-paint Navigation "$release/WinUI3InlineTarget.exe" $options 2>&1 |
        Set-Content -LiteralPath 'controller.log'
    $code=$LASTEXITCODE
    $log=Get-Content -LiteralPath 'controller.log'
    $log -match 'class=WinUIDesktopWin32WindowClass .*eligible=|idle-sample|restored=|exitedAfterClose=|failures=|isolated-desktop-end'
    $layout=Get-Content -LiteralPath 'navigation.log'
    $layout
    if ($RowReturn -and (@($layout -ceq 'PASS controller retained the same owner').Count -ne 2 -or
        $layout -cnotcontains 'PASS controller returned native commands at first hidden-row render' -or
        $layout -cnotcontains 'PASS controller restored fresh buttons at first expanded-row render' -or
        !($log -match 'child-exit=0; timed-out=0; inactive=1'))) {
        throw 'Controller did not retain the first row across collapse and recovery'
    }
    if ($code -or !($log -match 'class=WinUIDesktopWin32WindowClass .*synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=266 .*originalLayoutReady=1') -or
        !($log -match 'restored=1 aliveOwned=1') -or !($log -match 'exitedAfterClose=1') -or !($log -match '^failures=0;') -or
        ($SwapNavigation -and !($layout -match '^switch dialog to navigation$')) -or
        ($layout -match '^FAIL ') -or !($layout -match '^PASS controller first render$') -or
        !($layout -match $replacement) -or !($layout -match '^PASS controller replacement render$')) {
        throw "Navigation controller verification failed ($code)"
    }
} finally { Pop-Location }
