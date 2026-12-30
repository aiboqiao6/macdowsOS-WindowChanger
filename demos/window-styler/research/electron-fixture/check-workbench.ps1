param(
    [Parameter(Mandatory)][string]$Application,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$Runner,
    [switch]$Inspect,
    [switch]$Refresh,
    [switch]$Auxiliary,
    [switch]$Frames
)
$ErrorActionPreference='Stop'
if ($Frames -and ($Refresh -or $Inspect)) { throw 'Select one workbench scenario' }
$source=(Resolve-Path -LiteralPath $Application).Path
$runtime=(Resolve-Path -LiteralPath $Runtime).Path
$runner=(Resolve-Path -LiteralPath $Runner).Path
$project=Split-Path (Split-Path $PSScriptRoot)
$package=Get-Content -LiteralPath "$source/package.json" -Raw | ConvertFrom-Json
$version=(Get-Item -LiteralPath $runtime).VersionInfo.FileVersion
if ($package.devDependencies.electron -ne $version -or $package.main -ne './out/main.js') {
    throw 'Use a workbench with a matching standalone Electron runtime'
}
$entry='out/vs/code/electron-browser/workbench'
$html=Get-Content "$source/$entry/workbench.html" -Raw -Encoding utf8
$marker='<script src="./workbench.js" type="module"></script>'
if (!$html.Contains($marker)) { throw 'Unrecognized workbench startup template' }
$run=New-Item -ItemType Directory -Path "$project/out/electron-kit/workbench-$(Get-Date -Format yyyyMMdd-HHmmssfff)"
$out=$run.FullName
Write-Output $out
$profile="$out/profile"
$null=New-Item -ItemType Directory -Path "$profile/User","$out/extensions","$out/app"
$stage="$out/app"
# A disposable application source tree. The original executable, renderer
# scripts, preload, sandbox and content security policy remain untouched.
Get-ChildItem -LiteralPath $source -Force | Copy-Item -Destination $stage -Recurse
$renderer="$stage/$entry"
$testEntry = if ($Frames -and $Auxiliary) { './title-check.js?frames' } else { './title-check.js' }
$html.Replace($marker, '<script src="' + $testEntry + '" type="module"></script>' + [Environment]::NewLine + $marker) |
    Set-Content "$renderer/workbench.html" -Encoding utf8NoBOM
Copy-Item "$project/dom-title-layout.mjs" "$renderer/dom-title-layout.js"
Copy-Item "$PSScriptRoot/workbench-main.mjs" "$stage/workbench-main.mjs"
$originalScript = (Get-FileHash "$stage/out/vs/workbench/workbench.desktop.main.js").Hash
if ($Auxiliary) {
    if ($Refresh -or $Inspect) { throw 'Select one workbench scenario' }
    # Model the host passing its own container at title creation. This
    # one call site exists only in the disposable development copy.
    $path = "$stage/out/vs/workbench/workbench.desktop.main.js"
    $body = Get-Content -LiteralPath $path -Raw -Encoding utf8
    $method = 'createAuxiliaryTitlebarPart(e,t,s){'
    if ($body.IndexOf($method) -lt 0 -or $body.IndexOf($method) -ne $body.LastIndexOf($method)) {
        throw 'Missing or ambiguous auxiliary title factory in fixture'
    }
    $body.Replace($method,$method+'window.dispatchEvent(new CustomEvent("title-fixture-created",{detail:e}));') |
        Set-Content -LiteralPath $path -NoNewline -Encoding utf8NoBOM
    '[{"key":"ctrl+alt+shift+f9","command":"workbench.action.newEmptyEditorWindow"}]' |
        Set-Content -LiteralPath "$profile/User/keybindings.json" -Encoding utf8NoBOM
}
if ($Frames) {
    Copy-Item "$PSScriptRoot/workbench-subscriber.mjs" "$stage/workbench-subscriber.mjs"
    Copy-Item "$PSScriptRoot/workbench-frame-stages.js" "$renderer/workbench-frame-stages.js"
}
$case = if ($Auxiliary) { 'workbench-auxiliary.js' } elseif ($Frames) { 'workbench-frames.js' } elseif ($Inspect) { 'workbench-inspect.js' } elseif ($Refresh) { 'workbench-refresh.js' } else { 'workbench-check.js' }
Copy-Item "$PSScriptRoot/$case" "$renderer/title-check.js"
@{
    'window.titleBarStyle'='custom'
    'window.controlsStyle'='custom'
    'window.restoreWindows'='none'
    'window.newWindowDimensions'='default'
    'workbench.startupEditor'='none'
    'workbench.colorTheme'=$(if ($Refresh) { 'Default Light Modern' } else { 'Default Dark Modern' })
    'workbench.enableExperiments'=$false
    'telemetry.telemetryLevel'='off'
    'extensions.autoCheckUpdates'=$false
    'extensions.autoUpdate'=$false
    'update.mode'='none'
} | ConvertTo-Json | Set-Content "$profile/User/settings.json" -Encoding utf8NoBOM
@{
    source=$source
    version=$package.version
    electron=$version
    originalScript=$originalScript
    script=(Get-FileHash "$stage/out/vs/workbench/workbench.desktop.main.js").Hash
    style=(Get-FileHash "$stage/out/vs/workbench/workbench.desktop.main.css").Hash
    module=(Get-FileHash "$renderer/dom-title-layout.js").Hash
    scenario=$case
    frames=$Frames.IsPresent
} | ConvertTo-Json | Set-Content "$out/manifest.json" -Encoding utf8NoBOM
Push-Location -LiteralPath $out
try {
    & $runner --inactive --timeout-ms 34000 --startup-desktop $runtime "$stage/workbench-main.mjs" "--user-data-dir=$profile" "--extensions-dir=$out/extensions" --new-window --disable-extensions --disable-updates --disable-telemetry --skip-welcome --skip-release-notes *> "$out/desktop.log"
    $code=$LASTEXITCODE
} finally { Pop-Location }
Get-Content "$out/desktop.log" -Tail 5 | ForEach-Object { $_.Substring(0,[Math]::Min($_.Length,250)) }
if (Test-Path "$out/events.jsonl") { Get-Content "$out/events.jsonl" -Tail 12 | ForEach-Object { $_.Substring(0,[Math]::Min($_.Length,210)) } }
if ($code) { throw "Workbench check failed, exit $code" }
& "$PSScriptRoot/verify-workbench.ps1" -Run $out
