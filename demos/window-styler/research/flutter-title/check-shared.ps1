param([Parameter(Mandatory)][string]$Release, [Parameter(Mandatory)][string]$Package,
    [string]$Sdk="$PSScriptRoot/../../out/flutter-kit/flutter", [string]$VerifyRun, [switch]$CustomRow)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$project=if ($CustomRow) { "$root/out/fl-native-row" } else { "$root/out/fl-native-shared" }
$exeDir="$project/build/windows/x64/runner/Release"
$runner=(Resolve-Path "$Release/IsolatedDesktopRunner.exe").Path
$flutter=(Resolve-Path "$Sdk/bin/flutter.bat").Path
$header="$Sdk/engine/src/flutter/shell/platform/windows/flutter_windows_internal.h"
$caption="$root/flutter-title/inline_window_caption.dart"
$kit="$Package/host/inline_window_caption.dart"
function Check-Digest([string]$Path, [string]$Expected) {
    if ((Get-FileHash -LiteralPath $Path).Hash -ne $Expected) { throw "Digest mismatch for $Path" }
}
Check-Digest $header '59E36F8B90065701AB0958EA2BB44E2BAE1C3DB73FC03D4022446563ED7A5221'
Check-Digest $kit (Get-FileHash $caption).Hash
$sources=@{
    'lib/main.dart'="$PSScriptRoot/shared_views.dart"
    'windows/runner/main.cpp'="$PSScriptRoot/shared-main.cpp"
    'lib/inline_window_caption.dart'=$caption
    'pubspec.yaml'="$PSScriptRoot/pubspec.yaml"
}
$include=(Get-Content -Raw $header).Replace('"flutter/shell/platform/windows/public/flutter_windows.h"', '<flutter_windows.h>')
$localHeader="$project/windows/runner/fixture_views.h"
if (!$VerifyRun) {
    if (!(Test-Path "$project/windows/runner/main.cpp")) {
        & $flutter create --empty --no-pub --platforms windows --project-name title_layout_fixture $project
        if ($LASTEXITCODE) { throw 'Flutter create failed' }
    }
    foreach ($file in $sources.Keys) { Copy-Item -LiteralPath $sources[$file] -Destination "$project/$file" }
    [IO.File]::WriteAllText($localHeader,$include)
    Push-Location $project
    try {
        & $flutter pub get --offline
        if ($LASTEXITCODE) { throw 'Missing cached Flutter dependencies' }
        & $flutter build windows --release --no-pub --dart-define=CUSTOM_ROW=$($CustomRow.IsPresent.ToString().ToLowerInvariant())
        if ($LASTEXITCODE) { throw 'Flutter build failed' }
    } finally { Pop-Location }
}
foreach ($file in $sources.Keys) { Check-Digest "$project/$file" (Get-FileHash $sources[$file]).Hash }
if ((Get-Content -Raw $localHeader).Trim() -cne $include.Trim()) { throw 'Unexpected SDK fixture header' }
Check-Digest "$exeDir/flutter_windows.dll" 'A2CD07644FA514C515D690731C7E83CC754706C5891B0C8C84BFB738918D2F89'
if (!$VerifyRun) {
    $VerifyRun=(New-Item -ItemType Directory -Path "$project/run-$(Get-Date -Format yyyyMMdd-HHmmssfff)").FullName
    Push-Location $VerifyRun
    try {
        & $runner --inactive --timeout-ms 20000 --startup-desktop "$exeDir/title_layout_fixture.exe" *> desktop.log
        if ($LASTEXITCODE) { throw "Fixture failed in $VerifyRun" }
    } finally { Pop-Location }
}
$desktop=Get-Content "$VerifyRun/desktop.log"
$native=Get-Content "$VerifyRun/native.log"
$layout=Get-Content "$VerifyRun/layout.log"
$expected='sameEngine=1 owned=1 initiallyHidden=1 ids=0,1|ids=0,1|present=ok|1/zoom=ok|1/restore=ok|1/close=ok|release=ok|0/close=ok|finish=ok|shutdown'
if (($desktop + $native + $layout) -match 'ERROR|FAIL' -or
    $desktop[-1] -notmatch 'child-exit=0; timed-out=0; inactive=1' -or
    ($native -join '|') -cne $expected -or $layout.Count -ne 28 -or
    ($CustomRow -and !($layout -match 'first RTL .*custom=true grouped=true')) -or
    ($layout -notmatch '^PASS ') -or $layout[-1] -cne 'PASS single engine') {
    throw "Incomplete shared-engine evidence in $VerifyRun"
}
$files=@($sources.Values) + @($PSCommandPath,$header,$localHeader,$runner,$kit,
    "$Sdk/bin/cache/flutter.version.json","$project/pubspec.lock","$exeDir/title_layout_fixture.exe",
    "$exeDir/data/app.so","$exeDir/flutter_windows.dll","$exeDir/window_manager_plugin.dll",
    "$VerifyRun/desktop.log","$VerifyRun/native.log","$VerifyRun/layout.log")
$evidence=foreach ($file in $files) {
    $item=Get-FileHash -LiteralPath $file
    [ordered]@{path=$item.Path; sha256=$item.Hash}
}
[ordered]@{
    sdk=Get-Content -Raw "$Sdk/bin/cache/flutter.version.json" | ConvertFrom-Json
    customRow=$CustomRow.IsPresent
    passed=$layout.Count
    scope='Inactive desktop, fixture HWNDs, synthetic view gestures. No installed app, hardware input or composition capture.'
    evidence=$evidence
} | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 "$VerifyRun/verified.json"
Write-Output "Verified $($layout.Count) checks in $VerifyRun"
