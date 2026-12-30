#requires -Version 7.0
param(
    [Parameter(Mandatory)][ValidateSet('Wpf10', 'Forms8')][string]$Kind,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Dotnet,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$bin = Join-Path $build 'Release'
$sdk = (Resolve-Path -LiteralPath $Dotnet).Path
$wpf = $Kind -eq 'Wpf10'
if ($wpf) {
    $bits = 64
    $id = 258
    $project = Join-Path $PSScriptRoot 'MenuHost.csproj'
    $name = 'MenuHost'
    $mode = '--system-menu-show'
    $options = @()
} else {
    $bits = 32
    $id = 283
    $project = Join-Path $PSScriptRoot '../../winforms-title/Fixture.csproj'
    $name = 'TitleStripFixture'
    $mode = '--show'
    $options = @('-f','net8.0-windows','-r','win-x86','--no-self-contained',
        '-p:PlatformTarget=x86','-p:PublishSingleFile=true','-p:EnableSingleFileAnalyzer=false',
        '-p:NuGetAudit=false','-p:DebugType=None')
}
if ((Get-Content "$build/runtime-Release.txt" -First 1) -notlike "MacdowsStyleHook$bits-*") {
    throw "Use a $bits-bit Release build for $Kind"
}
$dir = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
& $sdk publish $project --artifacts-path "$dir/build" -o "$dir/bundle" -c Release @options *> "$dir/publish.log"
if ($LASTEXITCODE) { throw "Publish failed. See $dir/publish.log" }
$exe = "$dir/bundle/$name.exe"
if (!(Test-Path -LiteralPath $exe -PathType Leaf) -or @(Get-ChildItem "$dir/bundle" -Force).Count -ne 1) {
    throw 'Expected a standalone executable without a configuration file beside it.'
}
$before = (Get-FileHash -LiteralPath $exe).Hash
$previous = $env:DOTNET_ROOT_X64
Push-Location -LiteralPath $dir
try {
    if ($wpf) { $env:DOTNET_ROOT_X64 = Split-Path $sdk }
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop `
        "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --active-root --observe-ms 3800 `
        --idle-sample-ms 2000 --require-layout-paint $Kind $exe $mode *> controller.log
    $status = $LASTEXITCODE
    $log = Get-Content controller.log
    $log -match 'eligible=1|idle-sample|restored=|exitedAfterClose=|failures=|isolated-desktop-end'
    if ($status -or !($log -match "synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=$id .*moduleOriginVerified=1 .*originalLayoutReady=1") -or
        !($log -match 'restored=1 aliveOwned=1') -or !($log -match 'exitedAfterClose=1') -or
        !($log -match '^failures=0;') -or !($log -match 'child-exit=0; timed-out=0; inactive=1') -or
        !($log -match 'idle-sample .*cpuKnown=1') -or @(Get-ChildItem "$dir/bundle" -Force).Count -ne 1 -or
        $before -ne (Get-FileHash -LiteralPath $exe).Hash) {
        throw "Bundle verification failed. See $dir/controller.log"
    }
    if ($wpf) {
        $layout = Get-Content system-menu.log
        $layout
        if (!($layout -match '^runtime=10[.]\d+[.]\d+ bundled=True hostfxr=True') -or
            !($layout -match '^first menu=True .*old=Collapsed/False/False .* x=0 .*ready=True$')) {
            throw 'The first WPF render or host did not match the single-file fixture.'
        }
    }
} finally {
    $env:DOTNET_ROOT_X64 = $previous
    Pop-Location
}
