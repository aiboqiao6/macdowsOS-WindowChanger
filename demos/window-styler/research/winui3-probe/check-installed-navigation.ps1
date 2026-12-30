param(
    [Parameter(Mandatory)][string]$Release,
    [Parameter(Mandatory)][string]$Target,
    [switch]$WindowStates,
    [switch]$OwnerDisable,
    [switch]$StyleRefresh,
    [switch]$MenuRefresh,
    [switch]$ThreeRow
)
$ErrorActionPreference='Stop'
if ([int]$WindowStates.IsPresent + [int]$OwnerDisable.IsPresent + [int]$StyleRefresh.IsPresent + [int]$MenuRefresh.IsPresent + [int]$ThreeRow.IsPresent -gt 1) { throw 'Choose one navigation scenario' }
$release=(Resolve-Path -LiteralPath $Release).Path
$target=(Resolve-Path -LiteralPath $Target).Path
if (Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($target)) -ErrorAction SilentlyContinue) {
    throw 'An instance already exists, skipping installed check'
}
$base=Split-Path (Split-Path $PSScriptRoot)
$run=New-Item -ItemType Directory -Path (Join-Path $base ('out/navigation-installed-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))
$run.FullName
Push-Location -LiteralPath $run.FullName
try {
    $net=Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
    & "$net/csc.exe" /nologo /platform:x64 /out:CheckNavigation.exe /reference:Accessibility.dll "/reference:$net\WPF\UIAutomationClient.dll" "/reference:$net\WPF\UIAutomationTypes.dll" "/reference:$net\WPF\WindowsBase.dll" "$PSScriptRoot\CheckNavigation.cs"
    if ($LASTEXITCODE) { throw 'Observer build failed' }
    $extra=@()
    $expected='^PASS left actions and original pane toggle'
    if ($MenuRefresh) {
        $extra+='--menu-refresh'
        $expected='^PASS system menu close availability and recovery$'
    }
    if ($OwnerDisable) { $extra+='--owner-disable' }
    if ($StyleRefresh) {
        $extra+='--style-refresh'
        $expected='^PASS style refresh with independent size actions$'
    }
    if ($ThreeRow) {
        $extra+='--three-row'
        $expected='^PASS three-row theme, window states and original footer$'
    }
    if ($WindowStates) {
        $extra+='--window-states'
        $expected='^PASS window state actions and hidden caption'
    }
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 26000 --startup-desktop "$($run.FullName)\CheckNavigation.exe" $release $target @extra *> desktop.log
    $result=$LASTEXITCODE
    $lines=Get-Content desktop.log
    if ($OwnerDisable) {
        $lines -match '^(owner |CHECK )'
        if (!($lines -match '^PASS owner disable and cached action$')) { throw 'Owner disable check failed' }
    }
    $lines -match '^(CHECK|PASS|footer |state |action |runtime|root hwnd|native group|compact=|pane items|original close|Navigation:|isolated-desktop-end)|WinUIDesktopWin32WindowClass .*eligible=|idle-sample|restored=|exitedAfterClose=|failures='
    if ($StyleRefresh) {
        $lines -match '^style '
        if (@($lines -match '^style requested=').Count -ne 3 -or
            @($lines -match '^style cached invoke .* role=').Count -ne 2 -or
            !($lines -match '^style theme refresh delivered$') -or !($lines -match '^pane items=') -or
            !($lines -match '^style events .* nativeShows=0$')) { throw 'Missing style refresh evidence' }
    }
    if ($MenuRefresh) {
        $lines -match '^menu '
        if (!($lines -match '^menu off=True .*enabled=False/True/True$') -or
            !($lines -match '^menu off=False .*enabled=True/True/True$') -or
            !($lines -match '^menu cached close rejected$') -or !($lines -match '^pane items=') -or
            !($lines -match '^menu events .* nativeShows=0$')) { throw 'Missing menu permission evidence' }
    }
    if ($WindowStates -and !($lines -match '^PASS maximized work area$')) { throw 'Missing visible work area check' }
    if ($result -or !($lines -match 'WinUIDesktopWin32WindowClass .*synchronous=1 timing=1 .*adapter=266 .*originalLayoutReady=1') -or
        !($lines -match $expected) -or !($lines -match 'restored=1 aliveOwned=1') -or
        !($lines -match 'exitedAfterClose=1') -or !($lines -match '^failures=0;')) { throw "Installed navigation check failed ($result)" }
} finally { Pop-Location }
