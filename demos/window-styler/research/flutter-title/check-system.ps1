param(
    [Parameter(Mandatory)][string]$Release,
    [string]$Flutter='flutter',
    [switch]$BuildOnly,
    [switch]$SkipBuild,
    [switch]$FixedRunner,
    [ValidateSet('0.3.9','0.5.1')][string]$Version='0.5.1',
    [switch]$PreserveMaximize,
    [switch]$Stock,
    [string]$InstalledPlugin,
    [string]$ExpectedSha256,
    [switch]$Offline
)
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot)
$project=Join-Path $root 'out/fl-system'
$windowClass='FLUTTER_RUNNER_WIN32_WINDOW'
if ($FixedRunner) {
    $project=Join-Path $root 'out/fl-system-fixed'
    $windowClass='Fixture.Flutter.FixedWindow'
}
if ($Version -eq '0.3.9') { $project+="-$Version" }
$Release=(Resolve-Path -LiteralPath $Release).Path
if (!$SkipBuild) {
    if (!(Test-Path -LiteralPath "$project/windows/runner/main.cpp")) {
        & $Flutter --no-version-check create --empty --no-pub --platforms windows --project-name title_layout_fixture $project
        if ($LASTEXITCODE) { throw 'Could not prepare Flutter runner' }
    }
    (Get-Content -Raw -LiteralPath "$PSScriptRoot/pubspec.yaml").Replace('window_manager: 0.5.1', "window_manager: $Version") |
        Set-Content -LiteralPath "$project/pubspec.yaml" -Encoding utf8
    if ($Version -eq '0.3.9') {
        # Use the same per-engine channel lifetime as the two-window Dart host.
        Copy-Item -LiteralPath "$root/flutter-title/window-manager-0.3.9-owned.cmake" -Destination "$project/windows"
        $config="$project/windows/CMakeLists.txt"
        $text=Get-Content -Raw -LiteralPath $config
        $plugins='include(flutter/generated_plugins.cmake)'
        $include='include(window-manager-0.3.9-owned.cmake)'
        if (!$text.Contains($plugins)) { throw 'Missing generated plugins include' }
        if (!$text.Contains($include)) {
            $text.Replace($plugins, "$plugins`n$include") | Set-Content -LiteralPath $config -Encoding utf8
        }
    }
    Copy-Item -LiteralPath "$PSScriptRoot/system-main.cpp" -Destination "$project/windows/runner/main.cpp"
    Copy-Item -LiteralPath "$PSScriptRoot/system_main.dart" -Destination "$project/lib/main.dart"
    if ($FixedRunner) {
        # Change the SDK fixture only. Both windows have the same fixed
        # close-only frame, with a view published after WM_CREATE.
        $runner=Join-Path $project 'windows/runner/win32_window.cpp'
        $source=[IO.File]::ReadAllText($runner).Replace('FLUTTER_RUNNER_WIN32_WINDOW',$windowClass).Replace(
            'window_class, title.c_str(), WS_OVERLAPPEDWINDOW,',
            'window_class, title.c_str(), WS_CLIPSIBLINGS | WS_CAPTION | WS_SYSMENU,')
        if (!$source.Contains($windowClass) -or !$source.Contains('WS_CLIPSIBLINGS | WS_CAPTION | WS_SYSMENU,')) {
            throw 'Unexpected Flutter runner source'
        }
        [IO.File]::WriteAllText($runner,$source)
        $main=Join-Path $project 'windows/runner/main.cpp'
        [IO.File]::WriteAllText($main,"#define WC_FIXED_RUNNER 1`n"+[IO.File]::ReadAllText($main))
    }
    Push-Location -LiteralPath $project
    try {
        $options=@()
        if ($Offline) { $options+='--offline' }
        & $Flutter --no-version-check pub get @options
        if ($LASTEXITCODE) { throw 'Flutter dependency resolution failed' }
        & $Flutter --no-version-check build windows --release --no-pub
        if ($LASTEXITCODE) { throw 'Flutter desktop build failed' }
    } finally { Pop-Location }
}
if ($BuildOnly) { return }
$app=(Resolve-Path -LiteralPath "$project/build/windows/x64/runner/Release/title_layout_fixture.exe").Path
$run=New-Item -ItemType Directory -Path (Join-Path $project ('run-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))
if ($InstalledPlugin) {
    # The isolated runner registers this plugin via its normal Flutter registrar.
    # No application code, business plugins or user projects are copied.
    $plugin=Get-Item -LiteralPath $InstalledPlugin
    if ($plugin.Name -ne 'window_manager_plugin.dll' -or
        $ExpectedSha256 -notmatch '^[0-9a-fA-F]{64}$' -or
        (Get-FileHash -LiteralPath $plugin.FullName).Hash -ne $ExpectedSha256) {
        throw 'Expected the inventoried window manager plugin'
    }
    $stage=(New-Item -ItemType Directory -Path (Join-Path $run.FullName 'runner')).FullName
    $source=Split-Path $app
    foreach ($item in 'data','title_layout_fixture.exe','flutter_windows.dll') {
        Copy-Item -LiteralPath (Join-Path $source $item) -Destination $stage -Recurse
    }
    Get-ChildItem -LiteralPath $source -File -Filter 'screen_retriever*plugin.dll' |
        Copy-Item -Destination $stage
    Copy-Item -LiteralPath $plugin.FullName -Destination $stage
    $local=(Get-FileHash -LiteralPath "$stage/window_manager_plugin.dll").Hash
    if ($local -ne $ExpectedSha256) { throw 'Plugin copy mismatch' }
    $app=Join-Path $stage 'title_layout_fixture.exe'
    [ordered]@{ plugin=$local; runner=(Get-FileHash -LiteralPath $app).Hash
        engine=(Get-FileHash -LiteralPath "$stage/flutter_windows.dll").Hash
        dart=(Get-FileHash -LiteralPath "$stage/data/app.so").Hash; dartPackage=$Version } |
        ConvertTo-Json | Set-Content -LiteralPath "$($run.FullName)/runtime.json"
}
$priorStock=$env:WC_FLUTTER_STOCK
$priorMax=$env:WC_FLUTTER_KEEP_MAX
$previous=$env:WC_FLUTTER_CAPTION_LOG
try {
    $env:WC_FLUTTER_STOCK=if ($Stock) {'1'} else {$null}
    $env:WC_FLUTTER_KEEP_MAX=if ($PreserveMaximize) {'1'} else {$null}
    $env:WC_FLUTTER_CAPTION_LOG=Join-Path $run.FullName 'stages.txt'
    $log=Join-Path $run.FullName 'desktop.log'
    Write-Output $run.FullName
    if ($Stock) {
        & "$Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 15000 --startup-desktop $app *> $log
        $code=$LASTEXITCODE
        $lines=Get-Content -LiteralPath $env:WC_FLUTTER_CAPTION_LOG
        $lines
        if ($code -or !($lines -match '^STOCK 1 owner-ready ')) { throw 'Incomplete stock run' }
        return
    }
    & "$Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 22500 --startup-desktop `
        "$Release/InstalledWindowProbe.exe" "$Release/ControllerTestHost.exe" --observe-ms 6500 `
        --restoration-snapshots flutter-system $app '--fixture' *> $log
    $code=$LASTEXITCODE
    $stages=Get-Content -LiteralPath $env:WC_FLUTTER_CAPTION_LOG
    $stages
    $lines=Get-Content -LiteralPath $log
    $lines -match '^  (restored=|system-menu-layout;)|^failures=|^isolated-desktop-end'
    if ($code -or ($stages -match '^FAIL') -or !($stages -contains 'PASS child veto and owner')) {
        throw "Flutter native title failed ($code)"
    }
    $expected=@('1 first show','1 initial-system','1 no-maximize','1 fullscreen','1 restore-system',
        '1 own-frame','1 system-again','1 owner-ready','2 first show','2 initial-client',
        '2 system-again','2 blocked-close','2 veto-close','2 child-ready','1 restored','2 restored')
    if ($FixedRunner) {
        $expected=$expected | Where-Object { $_ -notin '1 no-maximize','1 fullscreen','1 restore-system' }
    }
    if (!$FixedRunner) {
        $expected += '1 iconic-client','1 returned-client','1 iconic-system','1 returned-system',
                     'first restored size 0','first restored size 4'
    }
    foreach ($stage in $expected) {
        if (!($stages -like "PASS $stage *")) { throw "Missing Flutter stage $stage" }
    }
    if ($PreserveMaximize -and !$FixedRunner) {
        # Check the style transactions, not just the end state. A transient
        # WS_CAPTION here can briefly expose the original commands.
        $returning=$false
        $sawReturn=$false
        foreach ($line in $stages) {
            if ($line -match '^PASS 1 fullscreen ') { $returning=$true }
            if ($line -match '^PASS 1 restore-system ') { $returning=$false }
            if ($returning -and $line -match '^style [0-9a-f]+ -> ([0-9a-f]+)$') {
                $bits=[Convert]::ToUInt32($Matches[1],16)
                if (($bits -band 0xc00000) -eq 0xc00000) { throw 'Stock caption resurfaced on exit from fullscreen' }
                if (($bits -band 0xcf0000) -eq 0x8e0000) { $sawReturn=$true }
            }
        }
        if (!$sawReturn) { throw 'Missing restored two-command frame' }
    }
    $ready='^  class='+[regex]::Escape($windowClass)+' .* eligible=1 ownedAtShowNotification=1 .* synchronous=1 timing=1 .* adapter=301 alive=1'
    $row='^  system-menu-layout; known=1 kind=23 .* originalsVisible=0 originalsEnabled=0 count='
    $ownerCount=if ($FixedRunner) { 2 } elseif ($PreserveMaximize) { 3 } else { 4 }
    if (@($lines -match $ready).Count -ne 2 -or @($lines -match ($row+'[234] ')).Count -ne 2 -or
        !($lines -match ($row+"$ownerCount ")) -or !($lines -match ($row+'2 ')) -or
        !($lines -match '^  restored=2 aliveOwned=2$') -or !($lines -match '^failures=0;')) {
        throw 'Flutter controller attach or restore failed'
    }
} finally {
    $env:WC_FLUTTER_CAPTION_LOG=$previous
    $env:WC_FLUTTER_STOCK=$priorStock
    $env:WC_FLUTTER_KEEP_MAX=$priorMax
}
