param([Parameter(Mandatory)][string]$Release, [string]$Flutter='flutter', [switch]$BuildOnly, [switch]$Owned, [switch]$PaintedChild, [switch]$ViewChild, [ValidateSet('0.3.9','0.5.1')][string]$Version='0.5.1')
$ErrorActionPreference='Stop'
if ($ViewChild -and $PaintedChild) { throw 'Choose one child title template' }
if ($PaintedChild -or $ViewChild) { $Owned = $true }
$legacy=$Version -eq '0.3.9'
$suffix=if ($legacy) { "-$Version" } else { '' }
if ($Owned) { $suffix += '-owned' }
$root=Split-Path (Split-Path $PSScriptRoot)
$project=Join-Path $root "out/fl-native$suffix"
$runner=(Resolve-Path -LiteralPath "$Release/IsolatedDesktopRunner.exe").Path
if (!(Test-Path -LiteralPath "$project/windows/runner/main.cpp")) {
    & $Flutter create --empty --no-pub --platforms windows --project-name title_layout_fixture $project
    if ($LASTEXITCODE) { throw 'Failed to prepare the isolated Flutter host' }
}
(Get-Content -Raw -LiteralPath "$PSScriptRoot/pubspec.yaml").Replace('window_manager: 0.5.1', "window_manager: $Version") |
    Set-Content -LiteralPath "$project/pubspec.yaml" -Encoding utf8
Copy-Item -LiteralPath "$root/flutter-title/inline_window_caption.dart" -Destination "$project/lib"
Copy-Item -LiteralPath "$PSScriptRoot/windows_main.dart" -Destination "$project/lib/main.dart"
if ($Owned) {
    Copy-Item -LiteralPath "$PSScriptRoot/owned-main.cpp" -Destination "$project/windows/runner/main.cpp"
    if ($legacy) {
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
}
Push-Location -LiteralPath $project
try {
    & $Flutter build windows --release --dart-define=VIEW_CHILD=$($ViewChild.ToString().ToLowerInvariant()) --dart-define=PAINTED_CHILD=$($PaintedChild.ToString().ToLowerInvariant()) --dart-define=PNG_CAPTION=$($legacy.ToString().ToLowerInvariant())
    if ($LASTEXITCODE) { throw 'Flutter desktop build failed' }
    if ($BuildOnly) { return }
    $app=(Resolve-Path -LiteralPath 'build/windows/x64/runner/Release/title_layout_fixture.exe').Path
    $run=New-Item -ItemType Directory -Path (Join-Path $project ('run-'+(Get-Date -Format 'yyyyMMdd-HHmmss')))
    Set-Location -LiteralPath $run.FullName
    & $runner --inactive --timeout-ms 20000 --startup-desktop $app 2>&1 | Tee-Object 'desktop.log'
    $code=$LASTEXITCODE
    Write-Output $run.FullName
    if ($Owned) {
        foreach ($role in 'owner','child','relationship') {
            $lines=@(Get-Content -LiteralPath "flutter-$role.log")
            $lines
            if ($code -or $lines[-1] -ne "PASS $role caption" -or ($lines -match '^FAIL ')) {
                throw "Flutter $role check failed ($code)"
            }
        }
        return
    }
    $log=@(Get-Content -LiteralPath 'flutter-native.log')
    $log
    if ($code -or $log[-1] -ne 'PASS native caption' -or ($log -match '^FAIL ')) {
        throw "Flutter native host failed ($code)"
    }
} finally {
    Pop-Location
}
