#requires -Version 7.0
# Use the Win32 controller and an actual .NET 8 x86 apphost. A managed call to
# Entry.Attach or a net48 executable does not exercise the CoreCLR delegate ABI.
param([Parameter(Mandatory)][string]$Build, [Parameter(Mandatory)][string]$Output)
$ErrorActionPreference = 'Stop'
$Build = (Resolve-Path -LiteralPath $Build).Path
$bin = Join-Path $Build 'Release'
if ((Get-Content "$Build/runtime-Release.txt" -First 1) -notlike 'MacdowsStyleHook32-*') {
    throw 'Use a Win32 Release build with WPF and Windows Forms enabled.'
}
$dir = (New-Item -ItemType Directory -Path $Output).FullName
& dotnet build "$PSScriptRoot/ClickCheck.csproj" --artifacts-path "$dir/build" -o "$dir/wpf" -c Release -r win-x86 --no-self-contained -p:PlatformTarget=x86 *> "$dir/build.log"
if ($LASTEXITCODE) { throw "Build failed. See $dir/build.log" }
. (Join-Path $PSScriptRoot '../pe-ui-imports.ps1')
function Test-CoreTitle([string]$Name, [string]$Target, [string]$Mode, [int]$Adapter) {
    if ((Read-ImageMetadata $Target).machine -ne 'I386') { throw "Expected an x86 apphost for $Name" }
    $log = Join-Path $dir "$Name.log"
    & "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --require-layout-paint --observe-ms 2450 $Name $Target $Mode *> $log
    $result = $LASTEXITCODE
    $lines = Get-Content -LiteralPath $log
    $lines | Where-Object { $_ -match 'eligible=1|restored=|failures=|exitedAfterClose=|exitCode=' }
    if ($result -or !($lines -match "fixtureFirstPaint=2 .*adapter=$Adapter .*moduleOriginVerified=1") -or
        !($lines -match 'restored=1 aliveOwned=1') -or !($lines -match 'exitedAfterClose=1')) {
        throw "CoreCLR controller check failed. See $log"
    }
}
Test-CoreTitle 'WPF' "$dir/wpf/ClickCheck.exe" '--click-show' 258
Test-CoreTitle 'Forms' "$Build/forms-fixture/TitleStripFixture.exe" '--show' 283
