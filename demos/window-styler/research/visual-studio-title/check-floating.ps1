param(
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$Ide,
    [ValidateSet('Lifecycle','ShellLifecycle','QueuedLifecycle','Group','View','ThemedLifecycle','Themed','Tabs','TabsLifecycle','ThemedTabs','ThemedTabsLifecycle')][string]$Case='Lifecycle',
    [switch]$PendingTab,
    [switch]$PendingZoom,
    [string]$HeaderDictionary
)
$ErrorActionPreference='Stop'
if ($PendingZoom -and $Case -ne 'ThemedLifecycle') { throw 'PendingZoom requires the themed floating window' }
if ($PendingTab -and !$Case.EndsWith('TabsLifecycle')) { throw 'PendingTab requires a tab lifecycle case' }
$release=(Resolve-Path -LiteralPath $Release).Path
$ide=(Resolve-Path -LiteralPath $Ide).Path
$root=Split-Path (Split-Path $PSScriptRoot)
$kit=Join-Path $root 'out/vs-title-original-layout-inspection/floating'
$run=New-Item -ItemType Directory -Path (Join-Path $kit ($Case+'-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))
$run.FullName
$previous=@($env:STYLER_VIEW_CHECK,$env:STYLER_HEADER_XAML,$env:STYLER_CHECK_FLOATING,$env:STYLER_PENDING_TAB,$env:STYLER_PENDING_ZOOM)
Push-Location
try {
    $env:STYLER_PENDING_ZOOM=if ($PendingZoom) { "1" } else { $null }
    $env:STYLER_PENDING_TAB=if ($PendingTab) { "1" } else { $null }
    $env:STYLER_HEADER_XAML=$null
    $env:STYLER_CHECK_FLOATING=$null
    $env:STYLER_VIEW_CHECK=$null
    if ($Case.StartsWith('Themed')) {
        if (!$HeaderDictionary) { $HeaderDictionary=Join-Path $kit 'Styles-viewheaderstyle.xaml' }
        $env:STYLER_HEADER_XAML=(Resolve-Path -LiteralPath $HeaderDictionary).Path
        $env:STYLER_VIEW_CHECK=if ($Case.StartsWith('ThemedTabs')) {'themed-tabs'} else {'themed'}
    } elseif ($Case.StartsWith('Tabs')) { $env:STYLER_VIEW_CHECK='tabs' }
    elseif ($Case -eq 'ShellLifecycle') { $env:STYLER_VIEW_CHECK='shell' }
    elseif ($Case -eq 'QueuedLifecycle') { $env:STYLER_VIEW_CHECK='queued' }
    elseif ($Case -eq 'View') { $env:STYLER_VIEW_CHECK='1' }
    Set-Location -LiteralPath $run.FullName
    & dotnet build "$PSScriptRoot/LayoutFixture.csproj" -c Release --artifacts-path "$kit/build" *> build.log
    if ($LASTEXITCODE) { throw 'Layout fixture build failed. See build.log.' }
    $exe="$kit/build/bin/LayoutFixture/release/LayoutFixture.exe"
    $runner="$release/IsolatedDesktopRunner.exe"
    if ($Case.EndsWith('Lifecycle')) {
        $adapter=Select-String -LiteralPath "$release/adapters.ini" -Pattern '^File=MacdowsVisualStudioTitle-([0-9a-f]{12})-release\.dll$'
        if (@($adapter).Count -ne 1) { throw 'Expected a single PlatformUI adapter' }
        $tag=$adapter.Matches[0].Groups[1].Value
        $env:STYLER_CHECK_FLOATING=(Resolve-Path -LiteralPath "$release/MacdowsVsTitleCore-$tag.dll").Path
        Get-FileHash -Algorithm SHA256 -LiteralPath $env:STYLER_CHECK_FLOATING |
            Select-Object Path, Hash | ConvertTo-Json | Set-Content -Encoding utf8 -LiteralPath inputs.json
        & $runner --inactive --timeout-ms 14000 --startup-desktop $exe --floating $ide *> desktop.log
        $code=$LASTEXITCODE
        $log=Get-Content floating.log
        $log
        $last=if ($Case.EndsWith('TabsLifecycle')) { 'PASS tab title restored' } elseif ($Case -in @('Lifecycle','QueuedLifecycle')) { 'PASS original restored' } else { 'PASS themed originals restored' }
        if ($Case -eq 'ShellLifecycle') { $last='PASS shell commands and release' }
        if ($PendingZoom) { $last='PASS floating zoom handoff and detach' }
        if ($code -or ($log -match '^FAIL') -or $log[-1] -ne $last) { throw 'Floating window lifecycle failed' }
    } else {
        $options='--floating "'+$ide+'"'
        & $runner --inactive --timeout-ms 19000 --startup-desktop "$release/InstalledWindowProbe.exe" "$release/ControllerTestHost.exe" --active-root --observe-ms 3000 --idle-sample-ms 2000 --require-layout-paint Floating $exe $options *> controller.log
        $code=$LASTEXITCODE
        $log=Get-Content controller.log
        $log -match 'class=HwndWrapper.*eligible|restored=|exitedAfterClose|idle-sample|failures=|isolated-desktop-end'
        if ($code -or !((Get-Content floating.log) -match '^first-visible-render=True$') -or
            !($log -match 'synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=282 .*originalLayoutReady=1') -or
            !($log -match 'restored=1 aliveOwned=1') -or !($log -match 'exitedAfterClose=1') -or
            !($log -match '^failures=0;')) { throw 'Floating window first render failed' }
    }
} finally {
    Pop-Location
    $env:STYLER_VIEW_CHECK,$env:STYLER_HEADER_XAML,$env:STYLER_CHECK_FLOATING,$env:STYLER_PENDING_TAB,$env:STYLER_PENDING_ZOOM=$previous
}
