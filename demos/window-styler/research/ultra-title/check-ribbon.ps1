param(
    [Parameter(Mandatory)][string]$Build,
    [string]$ReferenceDirectory,
    [switch]$EmbeddedOnly,
    [switch]$Existing,
    [switch]$Standard,
    [switch]$Maximized,
    [switch]$ControllerOnly
)
$ErrorActionPreference='Stop'
$tree=(Resolve-Path -LiteralPath $Build).Path
$release=Join-Path $tree Release
if(!$ReferenceDirectory) {
    $line=Select-String -LiteralPath "$tree/CMakeCache.txt" -Pattern '^STYLER_ULTRA_TOOLBARS_DIR:PATH='
    if(!$line) { throw 'Specify the Infragistics 11.1 reference directory.' }
    $ReferenceDirectory=($line.Line -split '=',2)[1]
}
$managed=Get-Content -LiteralPath "$tree/runtime-Release.txt" | Where-Object {$_ -like 'MacdowsFormsManaged-*.dll'}
if(!$managed -or ($ControllerOnly -and $EmbeddedOnly)){throw 'Select one or both available test paths.'}
$run=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ('../../out/ultra-kit/ribbon-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))).FullName
$run
$refs=@()
foreach($name in 'Shared','Win','Win.UltraWinToolbars','Win.Misc') {
    $file="Infragistics2.$name.v11.1.dll"
    Copy-Item -LiteralPath (Join-Path $ReferenceDirectory $file) -Destination $run
    $refs+="/reference:$run/$file"
}
$arch=if((Get-Content "$tree/runtime-Release.txt" -TotalCount 1) -like '*Hook32-*'){'x86'}else{'x64'}
$csc="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
$runner="$release/IsolatedDesktopRunner.exe"
$src=Join-Path $PSScriptRoot 'Ribbon.cs'
$defines=@()
if($Maximized) {
    if (!$Standard -or !$Existing -or !$ControllerOnly) {throw 'Maximized requires -Standard -Existing -ControllerOnly'}
    $defines+='/define:MAXIMIZED'
}
if($Standard) {
    $defines+='/define:STANDARD'
}
if(!$EmbeddedOnly) {
    & $csc /nologo "/platform:$arch" /define:CONTROLLER @defines /optimize+ "/out:$run/NativeRibbon.exe" @refs $src
    if($LASTEXITCODE){throw 'native fixture build'}
    & $csc /nologo "/out:$run/Driver.exe" (Join-Path $PSScriptRoot '../winforms-title/CheckRecreation.cs')
    if($LASTEXITCODE){throw 'driver build'}
    $mode=if($Existing){"--ribbon-existing"}else{"--ribbon"}
    & $runner --inactive --timeout-ms 20000 --startup-desktop "$run/Driver.exe" "$release/ControllerTestHost.exe" "$run/NativeRibbon.exe" "$run/native.log" $mode *> "$run/desktop.log"
    $rc=$LASTEXITCODE
    Get-Content "$run/desktop.log" -Tail 11
    if(Test-Path "$run/native.log"){Get-Content "$run/native.log" -Tail 8}
    if($rc){throw "controller exit $rc"}
}
if($ControllerOnly){return}
Copy-Item -LiteralPath "$release/$managed" -Destination $run
& $csc /nologo "/platform:$arch" @defines /optimize+ "/out:$run/Embedded.exe" @refs "/reference:$run/$managed" $src
if($LASTEXITCODE){throw 'embedded fixture build'}
foreach($mode in 'normal','mirror'){
    $options=@()
    if($mode -eq 'mirror'){ $options+= '--mirror' }
    & $runner --inactive --timeout-ms 11000 --startup-desktop "$run/Embedded.exe" @options *> "$run/$mode.log"
    $rc=$LASTEXITCODE
    Get-Content "$run/$mode.log" -Tail 8
    if($rc){throw "$mode exit $rc"}
    if($mode -eq 'mirror' -and !(Select-String -Path "$run/$mode.log" -SimpleMatch 'PASS mirrored form')) {
        throw 'Mirror flag did not reach the fixture'
    }
}
