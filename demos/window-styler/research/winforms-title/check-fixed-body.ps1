# Exercise the controller in a private, inactive desktop. Each run owns its logs.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][ValidateSet("x64","x86")][string]$Platform,
    [ValidateSet("tabs","radio","combo","list","rich","help","installed","about","choices","grouped","selectors","wizardpage","options","minoptions")][string[]]$Cases=@("tabs","radio","combo","list","rich","help")
)
$ErrorActionPreference="Stop"
$bin=(Resolve-Path -LiteralPath (Join-Path $Build "Release")).Path
if(Test-Path -LiteralPath $Output){ throw "Select an unused output directory" }
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$illustrated=@($Cases | Where-Object {$_ -in 'about','choices'})
if($illustrated.Count -and $illustrated.Count -ne $Cases.Count){throw 'Use about and choices separately from the other cases'}
$fixture=if($illustrated.Count){'IllustrationDialog'}else{'FixedBody'}
$exe=Join-Path $dir "$fixture.exe"
$framework=if($Platform -eq "x64"){"Framework64"}else{"Framework"}
$compiler=Join-Path $env:WINDIR "Microsoft.NET\$framework\v4.0.30319\csc.exe"
& $compiler /nologo /target:winexe "/platform:$Platform" "/out:$exe" (Join-Path $PSScriptRoot "$fixture.cs")
if($LASTEXITCODE){ throw "Fixture compilation failed" }
$failed=@()
foreach($case in $Cases){
    $expected=if($case -eq 'installed'){'checks=2 failed=0'}elseif($case -eq 'help'){'checks=11 failed=0'}else{'checks=5 failed=0'}
    $file="$case.log"
    $probe=Join-Path $dir "$case-probe.log"
    & "$bin\IsolatedDesktopRunner.exe" --inactive --timeout-ms 15500 --startup-desktop `
        "$bin\InstalledWindowProbe.exe" "$bin\ControllerTestHost.exe" --observe-ms 1550 `
        --restoration-snapshots --require-layout-paint fixed $exe "$case $file" *> $probe
    $result=$LASTEXITCODE
    $trace=Get-Content -LiteralPath $probe -Raw
    $log=Join-Path $dir $file
    if($result -or $trace -notmatch 'timing=1 fixtureFirstPaint=2 .*adapter=301 .*moduleOriginVerified=1' -or
       $trace -notmatch 'exitedAfterClose=1' -or !(Test-Path -LiteralPath $log) -or
       (Get-Content -LiteralPath $log -Tail 1) -ne $expected){
        $failed+=$case
        Write-Host "FAIL $Platform $case ($probe)"
    }else{Write-Host "PASS $Platform $case"}
}
if($failed.Count){ throw "Failed cases $($failed -join ', ')" }
