[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(Mandatory, ParameterSetName='Run')][string]$Source,
    [Parameter(Mandatory, ParameterSetName='Evidence')][switch]$EvidenceOnly,
    [Parameter(Mandatory)][string]$Output,
    [string]$Build="$PSScriptRoot/../../out/vs-x64"
)
$ErrorActionPreference = 'Stop'
if (!$EvidenceOnly) {
    $kit = (Resolve-Path "$Source/Wpf.Ui.dll").Path
    if ((Get-FileHash $kit).Hash -ne 'C1B8A4AC3F10A9BD7131C0874940E922F5CEF5E408EBB3930A2210D9BD900FA9') {
        throw 'Use the reviewed Wpf.Ui 2.1 assembly'
    }
    $dir = (New-Item -ItemType Directory -Path $Output).FullName
    $release = (Resolve-Path "$Build/Release").Path
    $adapter = (Select-String '^MacdowsWpfCore-' "$Build/runtime-Release.txt").Line
    dotnet build "$PSScriptRoot/WpfUiSample.csproj" -c Release "-p:UiKit=$kit" -o "$dir/tool" --artifacts-path "$dir/tool/obj" *> "$dir/tool-build.log"
    if ($LASTEXITCODE) { throw "Build failed, see $dir/tool-build.log" }
    $runner = "$release/IsolatedDesktopRunner.exe"
    $sample = "$dir/tool/WpfUiSample.exe"
    & $runner --inactive --timeout-ms 14000 --startup-desktop $sample "$release/$adapter" --owned-tool --reveal --handoff *> "$dir/tool.log"
    if ($LASTEXITCODE) { throw 'Managed layout check failed' }
    $options = '--show "' + $dir + '/tool-actions.log" --owned-tool'
    & $runner --inactive --timeout-ms 24000 --startup-desktop "$release/InstalledWindowProbe.exe" "$release/ControllerTestHost.exe" --observe-ms 8000 --require-layout-paint WpfTool $sample $options *> "$dir/tool-controller.log"
    if ($LASTEXITCODE) { throw 'Startup check failed' }
}
$dir = (Resolve-Path $Output).Path
$checks = @{
    'tool.log' = @('first render .*left=0 retained=True exposed=0 ready=True', 'PASS tool one/two/three keys', 'template refresh and restoration passed', 'child-exit=0; timed-out=0')
    'tool-controller.log' = @('eligible=1 ownedAtShowNotification=1 .*showTitleLength=0 .*synchronous=1 timing=1 fixtureFirstPaint=2 ownedAfterStartup=1 adapter=258 .*moduleOriginVerified=1 .*originalLayoutReady=1', 'restored=1 aliveOwned=1', 'exitedAfterClose=1', 'failures=0;', 'child-exit=0; timed-out=0')
    'tool-actions.log' = @('^first .*prepared=True .*left=0 .*originals=Collapsed', 'maximized .*restore/True/True', 'Help, input, maximize, restore, minimize and cancel close passed\.')
}
foreach ($file in $checks.Keys) {
    $log = Get-Content -LiteralPath (Join-Path $dir $file) -Raw
    foreach ($pattern in $checks[$file]) {
        if (!$log -or $log -notmatch $pattern) { throw "Missing $pattern in $file" }
    }
}
'PASS owned WPF tool layout, first paint, actions and restoration'
