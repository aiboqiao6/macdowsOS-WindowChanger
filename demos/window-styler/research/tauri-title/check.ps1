param([Parameter(Mandatory)][string]$Runner, [switch]$BuildOnly, [switch]$DragRow, [switch]$Decorations, [switch]$SystemFrame, [switch]$TrayFrame, [switch]$Visibility, [switch]$Committed, [switch]$Independent, [switch]$Presentation, [switch]$Declared, [switch]$Creator, [switch]$React, [switch]$Icons, [switch]$Scale, [switch]$Material)
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot)
$dir=Join-Path $root 'out/tauri-title'
$page=New-Item -ItemType Directory -Path "$dir/page" -Force
Copy-Item -LiteralPath "$root/dom-title-layout.mjs","$PSScriptRoot/index.html" -Destination $page.FullName
if (@($DragRow,$Decorations,$Visibility,$SystemFrame,$TrayFrame,$Committed,$Independent,$Presentation,$Declared,$Creator,$React,$Icons,$Scale,$Material | Where-Object { $_ }).Count -gt 1) { throw 'Choose one title scenario' }
if ($TrayFrame -and !$BuildOnly) { throw 'Use the isolated tray runner for tray frames' }
if ($SystemFrame -and !$BuildOnly) { throw 'Use check-system.ps1 for native frames' }
$case = if ($TrayFrame) { 'tray-frame' } elseif ($Material) { 'material' } elseif ($Scale) { 'scale' } elseif ($Icons) { 'icons' } elseif ($React) { 'react' } elseif ($Creator) { 'creator' } elseif ($Declared) { 'declared' } elseif ($Presentation) { 'presentation' } elseif ($Independent) { 'independent' } elseif ($Committed) { 'committed' } elseif ($Visibility) { 'visibility' } elseif ($SystemFrame) { 'system-frame' } elseif ($Decorations) { 'decorations' } elseif ($DragRow) { 'drag-row' } else { 'check' }
$prefix = if ($case -in 'check','drag-row') { 'owned' } else { $case }
$log = "$prefix-" + (Get-Date -Format 'yyyyMMdd-HHmmss')
# Copy-Item keeps the original timestamp. Switching to an older scenario
# can otherwise leave the previous page embedded in the executable.
$scenario = "$dir/page/check.js"
if ($Material) {
    $css = [IO.File]::ReadAllText("$root/tauri-material.css") | ConvertTo-Json -Compress
    Copy-Item -LiteralPath "$root/caption-activation.mjs" -Destination $page.FullName
    [IO.File]::WriteAllText($scenario, "const themeCSS = $css;" + [IO.File]::ReadAllText("$PSScriptRoot/material.js"))
} elseif ($React) {
    # Keep the React fixture out of the installed host and of other tests.
    $deps = "$dir/react-fixture"
    $esbuild = "$deps/node_modules/@esbuild/win32-x64/esbuild.exe"
    if (!(Test-Path $esbuild)) { throw "Install the isolated React fixture in $deps first" }
    Copy-Item -LiteralPath "$PSScriptRoot/react.js" -Destination $deps
    & $esbuild "$deps/react.js" --bundle --platform=browser --format=esm --external:./dom-title-layout.mjs "--outfile=$scenario"
    if ($LASTEXITCODE) { throw 'React fixture build failed' }
} else {
    [IO.File]::WriteAllBytes($scenario, [IO.File]::ReadAllBytes("$PSScriptRoot/$case.js"))
}
if (-not (Test-Path -LiteralPath "$dir/test.ico")) {
    Add-Type -AssemblyName System.Drawing
    $file=[IO.File]::Create("$dir/test.ico")
    try { [Drawing.SystemIcons]::Application.Save($file) } finally { $file.Dispose() }
}
$build=Join-Path $dir target
& cargo build --locked --jobs 5 --target-dir $build --manifest-path "$PSScriptRoot/Cargo.toml" *> "$dir/build.log"
if ($LASTEXITCODE) { Get-Content "$dir/build.log" -Tail 20; throw 'Tauri build failed' }
if ($BuildOnly) { return }
$env:WEBVIEW2_USER_DATA_FOLDER=Join-Path $dir 'profile'
& $Runner --inactive --timeout-ms 18000 --startup-desktop "$build/debug/title-grid-check.exe" 2>&1 |
    Tee-Object -FilePath "$dir/$log.log"
$expected = if ($Material) { '^PASS Tauri Material' } elseif ($Scale) { '^PASS Tauri scale' } elseif ($Icons) { '^PASS Tauri icon commands' } elseif ($React) { '^PASS Tauri React' } elseif ($Creator) { '^PASS Tauri creator' } elseif ($Declared) { '^PASS Tauri declared' } elseif ($Presentation) { '^PASS Tauri presentation' } elseif ($Independent) { '^PASS Tauri independent' } elseif ($Committed) { '^PASS Tauri committed' } elseif ($Visibility) { '^PASS Tauri visibility' } elseif ($DragRow) { '^PASS Tauri mixed tools' } elseif ($Decorations) { '^PASS Tauri native decorations?' } else { '^PASS Tauri RTL start' }
if ($LASTEXITCODE -or !(Select-String -Path "$dir/$log.log" -Pattern $expected)) {throw 'Tauri title verification failed'}
