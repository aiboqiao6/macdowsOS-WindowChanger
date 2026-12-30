param(
    [string]$X64 = '..\..\out\title-layout-current-x64',
    [string]$Win32 = 'out\title-layout-wpf-Win32',
    [string]$Output = 'out\forms-fixed1',
    [switch]$PressedOnly,
    [switch]$RebuildOnly,
    [switch]$FramesOnly,
    [switch]$DesktopPixelsOnly
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $fo = (New-Item -ItemType Directory -Force -Path $Output).FullName
    $fx = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
    if ($DesktopPixelsOnly) {
        # Run only on an active desktop with the automatic controller enabled.
        $exe = Join-Path $fo 'DockedPixels.exe'
        & "$fx/csc.exe" /nologo /define:CHECK_DWM_PIXELS /target:exe /platform:x86 /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/out:$exe" "$PSScriptRoot\DockedStartup.cs" "$PSScriptRoot\DockedPixels.cs"
        if ($LASTEXITCODE) { throw 'Desktop fixture build failed' }
        & $exe --pixels *> "$fo/pixels.log"
        Get-Content "$fo/pixels.log"
        if ($LASTEXITCODE) { throw 'Docked desktop pixels failed' }
        return
    }
    $bin = (Resolve-Path "$Win32/Release").Path
    $runner = (Resolve-Path "$X64/Release/IsolatedDesktopRunner.exe").Path
    dotnet build research/winforms-title/DockedFixture.csproj -c Release --artifacts-path "$fo/build" *> "$fo/fixture.log"
    if ($LASTEXITCODE) { throw "Fixture build failed. See $fo/fixture.log" }
    $fixtureArgs = @()
    if ($RebuildOnly) { $fixtureArgs += '--rebuild' }
    elseif ($PressedOnly) { $fixtureArgs += '--pressed' }
    elseif ($FramesOnly) { $fixtureArgs += '--frames' }
    foreach ($sys in 'net48', 'net8.0-windows') {
        $exe = "$fo/build/bin/DockedFixture/release_$sys/DockedFixture.exe"
        & $runner --inactive --timeout-ms 15000 --startup-desktop $exe @fixtureArgs *> "$fo/$sys.log"
        Get-Content "$fo/$sys.log" -Tail 3
        if ($LASTEXITCODE) { throw "Failed $sys docked frame" }
    }
    if ($PressedOnly -or $RebuildOnly) { return }
    & "$fx/csc.exe" /nologo /target:winexe /platform:x86 /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/out:$fo\DockedStartup.exe" "$PSScriptRoot\DockedStartup.cs"
    if ($LASTEXITCODE) { throw 'Startup fixture build' }
    $cases = @('fixed','tool')
    if (!$FramesOnly) { $cases += 'sizable' }
    foreach ($kind in $cases) {
        & $runner --inactive --timeout-ms 20000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 1800 --restoration-snapshots --require-layout-paint $kind "$fo/DockedStartup.exe" "--$kind" *> "$fo/startup-$kind.log"
        Get-Content "$fo/startup-$kind.log" | Select-String 'eligible=1|restored=|failures='
        if ($LASTEXITCODE) { throw "Controller startup check failed for $kind" }
    }
} finally {
    Pop-Location
}
