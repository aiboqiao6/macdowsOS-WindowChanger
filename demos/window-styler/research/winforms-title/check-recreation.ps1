param([Parameter(Mandatory)][string]$Build, [switch]$Legacy, [switch]$QueueOnRefresh)
$ErrorActionPreference='Stop'
$tree=(Resolve-Path -LiteralPath $Build).Path
$release=Join-Path $tree 'Release'
$sample=if($Legacy){'forms-fixture/legacy/TitleStripFixture.exe'}else{'forms-fixture/TitleStripFixture.exe'}
$sample=(Resolve-Path -LiteralPath (Join-Path $tree $sample)).Path
$run=New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ("../../out/forms-recreate-"+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')))
$run.FullName
$driver=Join-Path $run.FullName 'CheckRecreation.exe'
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo "/out:$driver" (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot 'CheckRecreation.cs')).Path
if($LASTEXITCODE){throw 'driver build'}
$options=@(if ($QueueOnRefresh) { '--queued' })
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 24000 --startup-desktop $driver "$release/ControllerTestHost.exe" $sample "$($run.FullName)/paint.log" @options *> "$($run.FullName)/desktop.log"
$code=$LASTEXITCODE
Get-Content "$($run.FullName)/desktop.log" -Tail 18
if(Test-Path "$($run.FullName)/paint.log"){Get-Content "$($run.FullName)/paint.log"}
if($code){throw "recreation check failed $code"}
