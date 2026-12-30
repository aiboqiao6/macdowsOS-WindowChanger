param(
 [Parameter(Mandatory)][string]$Build,
 [Parameter(Mandatory)][string]$Library,
 [Parameter(Mandatory)][string]$Destination,
 [switch]$Existing,
 [switch]$Limited,
 [switch]$Unaware
)
$ErrorActionPreference='Stop'
$tree=(Resolve-Path -LiteralPath $Build).Path
$release=Join-Path $tree Release
$arch=if((Get-Content "$tree/runtime-Release.txt" -TotalCount 1) -like '*Hook32-*'){'x86'}else{'x64'}
$run=(New-Item -ItemType Directory -Path $Destination).FullName
$run
Copy-Item -LiteralPath $Library -Destination "$run\MaterialSkin.dll"
$csc="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
$defs=@()
if($Limited){$defs+='/define:LIMITED'}
if($Unaware){$defs+='/define:UNAWARE'}

& $csc /nologo @defs "/platform:$arch" /optimize+ "/out:$run\MaterialRow.exe" "/reference:$run\MaterialSkin.dll" (Join-Path $PSScriptRoot Fixture.cs)
if($LASTEXITCODE){throw 'fixture build'}
& $csc /nologo "/out:$run\Driver.exe" (Join-Path $PSScriptRoot ../winforms-title/CheckRecreation.cs)
if($LASTEXITCODE){throw 'driver build'}
$mode=if($Existing){'--page-existing'}else{'--page'}
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 23000 --startup-desktop "$run\Driver.exe" "$release/ControllerTestHost.exe" "$run\MaterialRow.exe" "$run/native.log" $mode *> "$run/desktop.log"
$rc=$LASTEXITCODE
Get-Content "$run/desktop.log" -Tail 11
if(Test-Path "$run/native.log"){Get-Content "$run/native.log" -Tail 8}
if($rc){throw "controller exit $rc"}
