[CmdletBinding(DefaultParameterSetName='Stock')]
param(
    [string]$X64 = '..\..\out\title-layout-current-x64',
    [string]$Win32 = 'out\title-layout-wpf-Win32',
    [Parameter(ParameterSetName='Navigation')][switch]$Navigation,
    [Parameter(ParameterSetName='AutoSize')][ValidateSet('height','both')][string]$AutoSize,
    [Parameter(ParameterSetName='Data')][switch]$DataBody,
    [Parameter(ParameterSetName='Grip')][switch]$Grip,
    [Parameter(ParameterSetName='Menu')][switch]$Menu,
    [Parameter(ParameterSetName='Live')][switch]$Live,
    [Parameter(ParameterSetName='Live')][switch]$LiveMenu,
    [ValidateSet('x86','x64')][string]$Arch = 'x86',
    [string]$Output = 'out\wix-kit\wpf-caption1'
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $oldTrace=$env:WC_FRAME_STARTUP_LOG
    $x = $X64
    $build = if ($Arch -eq 'x64') { $X64 } else { $Win32 }
    $bin = (Resolve-Path "$build/Release").Path
    $o = (New-Item -ItemType Directory -Force -Path $Output).FullName
    $fx = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
    $refs = @('WindowsBase','PresentationFramework','PresentationCore','UIAutomationTypes','UIAutomationProvider') |
        ForEach-Object { "/reference:$fx/WPF/$_.dll" }
    if ($Live -or $LiveMenu) {
        $options = @()
        if ($LiveMenu) { $options += '--menu' }
        & "$fx/csc.exe" /nologo /target:exe "/platform:$Arch" /reference:Accessibility.dll /reference:System.Xaml.dll @refs "/out:$o\LiveFrame.exe" (Resolve-Path research/burn-title/LiveFrame.cs).Path
        if ($LASTEXITCODE) { throw 'live fixture' }
        & "$x/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 22000 --startup-desktop "$o/LiveFrame.exe" "$bin/ControllerTestHost.exe" @options *> "$o/live.log"
        Get-Content "$o/live.log" -Tail 12
        if ($LASTEXITCODE) { throw 'live frame checks' }
        return
    }
    $roles = if ($DataBody) { 'data','selector','text' } elseif ($AutoSize) { $AutoSize } elseif ($Navigation) { 'ready-nav','auto-nav' } elseif ($Menu) { 'menu' } elseif ($Grip) { 'grip','grip-tool','grip-3d' } else { 'main','tool','domain-tool','resize' }
    & "$fx/csc.exe" /nologo /target:winexe "/platform:$Arch" /reference:System.Xaml.dll @refs "/out:$o\FrameStartup.exe" (Resolve-Path research/burn-title/FrameStartup.cs).Path
    if ($LASTEXITCODE) { throw 'startup fixture' }
    $exe=(Resolve-Path "$o/FrameStartup.exe").Path
    foreach ($role in $roles) {
        $env:WC_FRAME_STARTUP_LOG="$o/first-$role.log"
        $observe = if ($role -eq 'domain-tool') { 4800 } else { 2100 }
        & "$x/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 19000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms $observe --require-layout-paint --restoration-snapshots StockFrame $exe "--$role" *> "$o/startup-$role.log"
        Get-Content "$o/startup-$role.log" | Select-String 'eligible=1|restored=|failures=|exitedAfterClose=|isolated-desktop-end'
        if ($LASTEXITCODE) { throw "startup $role" }
    }

    if ($Navigation -or $AutoSize) {
        foreach ($role in $roles) {
            $samples = @(Get-Content "$o/startup-$role.log" | Where-Object { $_.StartsWith('restoration-snapshot ') } |
                ForEach-Object { $_.Substring(21) | ConvertFrom-Json })
            if ($samples.Count -ne 4 -or $samples[0].owned -ne 1 -or $samples[2].owned -ne 0) {
                throw "Missing auto-size lifecycle for $role"
            }
            $original = $samples[2].outer
            foreach ($sample in $samples) {
                $bounds = $sample.outer
                foreach ($axis in 0,1) {
                    $delta = ($bounds[$axis+2]-$bounds[$axis]) - ($original[$axis+2]-$original[$axis])
                    if ([Math]::Abs($delta) -gt 1) { throw "$role frame size drift on axis $axis by $delta px" }
                }
            }
            Write-Output "PASS $role keeps auto-sized frame across handoff"
        }
        return
    }
    if ($Menu -or $DataBody) { return }

    # Use the same managed assembly as the controller above.
    $adapter = @(Get-Content "$build/runtime-Release.txt" | Where-Object { $_ -match '^MacdowsWpfManaged-[a-f0-9]+\.dll$' })
    if ($adapter.Count -ne 1) { throw 'Select one WPF managed runtime' }
    Copy-Item -LiteralPath "$bin/$($adapter[0])" -Destination $o -Force
    $refs+="/reference:$o\$($adapter[0])"
    $extra = @()
    if ($Grip) { $extra += '--grip' }
    & "$fx/csc.exe" /nologo /target:exe "/platform:$Arch" /reference:Accessibility.dll /reference:System.Xaml.dll @refs "/out:$o\WpfFrame.exe" (Resolve-Path research/burn-title/WpfFrame.cs).Path
    if($LASTEXITCODE){throw 'fixture'}
    & "$x/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop "$o/WpfFrame.exe" @extra *> "$o/WpfFrame.log"
    Get-Content "$o/WpfFrame.log" -Tail 12
    if ($LASTEXITCODE) { throw 'frame checks' }
} finally {
    $env:WC_FRAME_STARTUP_LOG=$oldTrace
    Pop-Location
}
