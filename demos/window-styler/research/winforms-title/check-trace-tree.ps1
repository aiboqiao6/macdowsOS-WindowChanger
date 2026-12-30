param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output,[switch]$Close,[switch]$Range)
$ErrorActionPreference='Stop'
if ($Close -and $Range) {throw 'Select either the template close or range case'}
$exe="${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v10.0A\bin\NETFX 4.8 Tools\SvcTraceViewer.exe"
if ((Get-FileHash -LiteralPath $exe).Hash -ne 'D495351D66073922F036FA51CBF2314916BF6EEE7568855556E35CBB98FF35FB') {throw 'Unexpected SDK viewer'}
$bin=(Resolve-Path "$Build/Release").Path
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
$refs=foreach($a in 'UIAutomationClient','UIAutomationTypes','WindowsBase') {"/reference:$fx/WPF/$a.dll"}
& "$fx/csc.exe" /nologo /codepage:65001 /platform:x64 /optimize+ /define:TRACE_TEMPLATE @refs "/out:$dir\SdkAbout.exe" "$PSScriptRoot\SdkAbout.cs" "$PSScriptRoot\TraceTemplate.cs"
if ($LASTEXITCODE){throw 'Driver build failed'}
$mode=if($Range){'--range'}elseif($Close){'--template-close'}else{'--template'}
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 30000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 15500 --require-pre-show --restoration-snapshots --layout-buttons "$dir/layout" Filter "$dir\SdkAbout.exe" $mode *> "$dir/probe.log"
$rc=$LASTEXITCODE
Get-Content "$dir/probe.log" -Tail 5
$log=Get-Content "$dir/template.log" -Raw
$probe=Get-Content "$dir/probe.log" -Raw
if ($Range) {
    if ($rc -or $log -notmatch 'PASS range theme' -or $probe -notmatch 'restored=1 aliveOwned=1' -or
        $probe -notmatch 'originalsVisible=0 originalsEnabled=0 count=2 .*item=61344/256/1/1 item=61347/256/0/1' -or
        $probe -notmatch 'synchronous=1 timing=1 .*adapter=301 alive=1 .*originalLayoutReady=1' -or
        $probe -notmatch 'exitedAfterClose=1' -or $probe -notmatch 'failures=0;') {throw "Range check failed ($rc)"}
    return
}
if ($rc -or $log -notmatch 'PASS template theme' -or ($Close -and (
    $log -notmatch 'PASS red returned' -or $probe -notmatch 'adapter=283 .*closedAfterLayout=1' -or
    $probe -notmatch 'dialog-show; .*visible=0 enabled=0 origin=1 ready=1' -or
    $probe -notmatch 'restored=2 aliveOwned=2')) -or
    $probe -notmatch 'exitedAfterClose=1' -or $probe -notmatch 'failures=0;' -or
    (!$Close -and $probe -notmatch 'restored=3 aliveOwned=3')) {throw "Trace template check failed ($rc)"}
