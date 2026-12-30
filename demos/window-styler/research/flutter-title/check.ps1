param([string]$Flutter = 'flutter', [ValidateSet('0.3.9','0.5.1')][string]$Version='0.5.1')
$ErrorActionPreference='Stop'
$legacy=$Version -eq '0.3.9'
$suffix=if ($legacy) { "-$Version" } else { '' }
$root=Split-Path (Split-Path $PSScriptRoot)
$target=Join-Path $root "out/flutter-kit/fixture$suffix"
foreach($name in @('lib','test')) {
    [void](New-Item -ItemType Directory -Path (Join-Path $target $name) -Force)
}
Copy-Item -LiteralPath "$root/flutter-title/inline_window_caption.dart" -Destination "$target/lib"
(Get-Content -Raw -LiteralPath "$PSScriptRoot/pubspec.yaml").Replace('window_manager: 0.5.1', "window_manager: $Version") |
    Set-Content -LiteralPath "$target/pubspec.yaml" -Encoding utf8
Copy-Item -LiteralPath "$PSScriptRoot/inline_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/session_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/view_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/painted_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/handoff_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/role_focus_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/custom_row_test.dart" -Destination "$target/test"
Copy-Item -LiteralPath "$PSScriptRoot/view_focus_test.dart" -Destination "$target/test"
Push-Location -LiteralPath $target
try {
    & $Flutter pub get
    if ($LASTEXITCODE) { throw 'Flutter dependencies failed' }
    & $Flutter analyze --no-pub lib test
    if ($LASTEXITCODE) { throw 'Flutter analysis failed' }
    & $Flutter test --dart-define=PNG_CAPTION=$($legacy.ToString().ToLowerInvariant()) --no-pub --reporter expanded test/inline_test.dart test/session_test.dart test/view_test.dart test/handoff_test.dart test/painted_test.dart test/role_focus_test.dart test/custom_row_test.dart test/view_focus_test.dart
    if ($LASTEXITCODE) { throw 'WindowCaption test failed' }
} finally {
    Pop-Location
}
