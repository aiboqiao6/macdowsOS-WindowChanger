#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$InstalledTarget,
    [switch]$InstalledCycle,
    [switch]$BeforeShow,
    [switch]$InSource,
    [switch]$LateContent,
    [switch]$AfterHandle,
    [switch]$AfterIdle,
    [switch]$BeforeContent,
    [switch]$BeforeRibbon,
    [switch]$DockTop
)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$bin = Join-Path $build 'Release'
$file = @(Select-String -LiteralPath "$bin/adapters.ini" -Pattern '^File=MacdowsWpfInline-[48]-([a-f0-9]+)\.dll$')
if ($file.Count -ne 1) { throw 'No unique Framework adapter version' }
$id = $file[0].Matches[0].Groups[1].Value
if ($InstalledCycle -and !$InstalledTarget) { throw 'InstalledCycle needs a private installed target' }
if ($BeforeRibbon) { $BeforeContent = $true }
if ($BeforeContent -and $DockTop) { throw "Choose one content stage" }
if ($BeforeContent -or $DockTop) { $AfterIdle = $true }
if ($AfterIdle) { $AfterHandle = $true }
if ($AfterHandle -and $LateContent) { throw "Choose one content stage" }
if ($LateContent -or $AfterHandle) { $InSource = $true }
if ($InSource -and $BeforeShow) { throw "Choose one stage" }
if ($InstalledTarget -and ($BeforeShow -or $InSource)) { throw 'Only the independent fixture can pause before Show' }
if ($InstalledTarget) {
    $fixture = (Resolve-Path -LiteralPath $InstalledTarget).Path
    if (Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($fixture)) -ErrorAction SilentlyContinue) {
        throw 'An instance already exists, skipping installed check'
    }
    $mode = '--require-pre-show'
    $observe = 5700
} else {
    $fixture = (Resolve-Path -LiteralPath "$build/managed/$id/WpfTitleGridTests.exe").Path
    $mode = '--require-layout-paint'
    $observe = 3200
}
$arguments = '"' + $fixture + '"'
if ($InstalledTarget) { $arguments += ' --installed' }
if ($BeforeRibbon) { $arguments += ' --before-ribbon'; $observe = 5200 }
elseif ($BeforeContent) { $arguments += ' --before-content'; $observe = 5200 }
elseif ($DockTop) { $arguments += ' --dock-top'; $observe = 5200 }
elseif ($AfterIdle) { $arguments += ' --after-idle'; $observe = 5200 }
elseif ($AfterHandle) { $arguments += ' --after-handle'; $observe = 5200 }
elseif ($LateContent) { $arguments += ' --late-content'; $observe = 5200 }
elseif ($InSource) { $arguments += ' --in-source'; $observe = 5200 }
if ($BeforeShow) { $arguments += ' --before-show'; $observe = 5200 }
$obs = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
$platform = if (Select-String -LiteralPath "$bin/adapters.ini" -Pattern '^StyleHook=MacdowsStyleHook32-' -Quiet) { 'x86' } else { 'x64' }
$framework = if ($platform -eq 'x86') { 'Framework' } else { 'Framework64' }
$fx = Join-Path $env:WINDIR "Microsoft.NET/$framework/v4.0.30319"
$refs = @('WindowsBase','UIAutomationClient','UIAutomationTypes') | ForEach-Object { "/reference:$fx/WPF/$_.dll" }
$watcher = Join-Path $obs 'FirstTitle.exe'
& "$fx/csc.exe" /nologo /target:winexe "/platform:$platform" /reference:Accessibility.dll @refs "/out:$watcher" "$PSScriptRoot\FirstTitle.cs"
if ($LASTEXITCODE) { throw 'Compilation failed' }
Get-FileHash -LiteralPath $fixture,$watcher,"$bin/MacdowsWpfManaged-$id.dll","$bin/InstalledWindowProbe.exe","$bin/ControllerTestHost.exe" |
    Select-Object Path,Hash | ConvertTo-Json | Set-Content "$obs/inputs.json" -Encoding utf8NoBOM
$timeout = if ($InstalledTarget) { 60000 } else { 30000 }
$exercise = if ($InstalledCycle) { '--exercise-wpf-cycle' } else { '--exercise-wpf-caption' }
# This sample writes physical screen coordinates back as DIPs even on a private desktop.
$placement = @()
if ($fixture -eq "$env:ProgramFiles\Windows MultiPoint Server\WmsDashboard.exe") {
    $placement = @(Get-ChildItem 'HKCU:/Software/Microsoft/Windows MultiPoint Server/WmsDashboard' |
        Where-Object { $_.PSChildName -match '^\d+x\d+$' } |
        ForEach-Object { Get-ItemProperty -LiteralPath $_.PSPath | Select-Object PSPath,Left,Top,Width,Height,Maximized })
}
try {
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms $timeout --startup-desktop "$bin/InstalledWindowProbe.exe" `
        "$bin/ControllerTestHost.exe" --observe-ms $observe $mode --restoration-snapshots `
        --layout-buttons "$obs/controls" $exercise Ribbon $watcher $arguments *> "$obs/desktop.log"
    $rc = $LASTEXITCODE
}
finally {
    if ($placement.Count -and !(Get-Process WmsDashboard -ErrorAction SilentlyContinue)) {
        foreach ($entry in $placement) {
            $now = Get-ItemProperty -LiteralPath $entry.PSPath
            foreach ($name in 'Left','Top','Width','Height','Maximized') {
                if ($null -ne $entry.$name -and $entry.$name -ne $now.$name) {
                    Set-ItemProperty -LiteralPath $entry.PSPath -Name $name -Value $entry.$name
                }
            }
        }
    }
}
$lines = Get-Content "$obs/desktop.log"
$lines | Where-Object { $_ -match 'wpf-cycle|wpf-roundtrip|failures=|exitedAfterClose=|isolated-desktop-end' }
if (!(Test-Path -LiteralPath "$obs/show.log" -PathType Leaf) -or !($lines -match '^Ribbon: exitCode=259 ')) {
    throw "First title observer did not stay active. See $obs/desktop.log"
}
$report = Get-Content "$obs/show.log"
$report
$timing = if ($InstalledTarget) { 'ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=258 .*moduleOriginVerified=1 .*originalLayoutReady=1' }
          else { 'synchronous=1 .*fixtureFirstPaint=2 .*adapter=258 .*moduleOriginVerified=1' }
if ($InstalledCycle -and !($lines -match 'wpf-cycle; yellow=1 theme=1 restored=1 systemMenu=1 returned=1')) { throw 'Installed Ribbon cycle failed' }
if ($BeforeShow -and !($report -match '^EnsureHandle adapter and caption bits=258 800000$')) {
    throw "Ribbon was not ready at EnsureHandle return. See $obs"
}
$entry = if ($AfterHandle) { '^AfterHandle entry=' } else { '^SourceInitialized entry=' }
$expectedOwner = if ($BeforeContent) { 'owned=False adapter=0' } else { 'owned=True adapter=258' }
if ($InSource -and (!($report -match $entry) -or
    !($report -match "^hidden .*$expectedOwner .*children=0 UIA titleBars=0 enabledInvoke=0$"))) {
    throw "Hidden Ribbon exposed original controls. See $obs"
}
if ($BeforeRibbon -and !($report -match '^PASS pending query preserves the original body$')) {
    throw "Pending Ribbon body was not preserved. See $obs"
}
if ($BeforeContent -and !($report -match '^PASS cancel restores pending Ribbon frame and title$')) {
    throw "Pending Ribbon cancellation did not restore the original controls. See $obs"
}
if (($BeforeShow -or $InSource) -and !($report -match '^hiddenReferenceRetired=True$')) { throw "Pre-show cached action not verified as retired. See $obs" }
if ($rc -or !($lines -match $timing) -or
    !($lines -match 'wpf-roundtrip; changed=1 returned=1 ready=1') -or !($lines -match '^failures=0;') -or
    !($lines -match 'exitedAfterClose=1') -or !($report -match 'MSAA children=0 UIA titleBars=0 red=1 yellow=1 green=1 pass=True') -or
    !($report -match 'observed=True fixtureExit=0')) { throw "First title check incomplete. See $obs" }
