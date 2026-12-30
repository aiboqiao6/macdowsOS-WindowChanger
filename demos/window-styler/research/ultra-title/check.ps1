param(
    [Parameter(Mandatory)][string]$Build,
    [switch]$EmbeddedOnly,
    [switch]$Existing,
    [switch]$WithOwner,
    [string]$ReferenceDirectory
)
$ErrorActionPreference='Stop'
$tree=(Resolve-Path -LiteralPath $Build).Path
$release=Join-Path $tree Release
if(!$ReferenceDirectory) {
    $line=Select-String -LiteralPath "$tree/CMakeCache.txt" -Pattern '^STYLER_ULTRA_TOOLBARS_DIR:PATH='
    if(!$line) { throw 'Specify the Infragistics 11.1 reference directory.' }
    $ReferenceDirectory=($line.Line -split '=',2)[1]
}
if(!$ReferenceDirectory) { throw 'Build with -UltraToolbarsDirectory first.' }
$managed=Get-Content -LiteralPath "$tree/runtime-Release.txt" | Where-Object {$_ -like 'MacdowsFormsManaged-*.dll'}
if(!$managed) {throw 'Build with the WinForms adapter first.'}
$run=(New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ('../../out/ultra-kit/run-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))).FullName
$run
$refs=@()
foreach($name in 'Shared','Win','Win.UltraWinToolbars') {
    $file="Infragistics2.$name.v11.1.dll"
    Copy-Item -LiteralPath (Join-Path $ReferenceDirectory $file) -Destination $run
    $refs+="/reference:$run/$file"
}
$arch=if($managed -and (Get-Content "$tree/runtime-Release.txt" -TotalCount 1) -like '*Hook32-*'){'x86'}else{'x64'}
$csc="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
$runner="$release/IsolatedDesktopRunner.exe"
$src=Join-Path $PSScriptRoot 'Fixture.cs'
if(!$EmbeddedOnly) {
    & $csc /nologo "/platform:$arch" /define:CONTROLLER /optimize+ "/out:$run/NativeToolbar.exe" @refs $src
    if($LASTEXITCODE){throw 'native fixture build'}
    & $csc /nologo "/out:$run/Driver.exe" (Join-Path $PSScriptRoot '../winforms-title/CheckRecreation.cs')
    if($LASTEXITCODE){throw 'driver build'}
    # At this point the application directory contains only the vendor libraries.
    $mode=if($WithOwner){'--floating-both'}elseif($Existing){'--floating'}else{'--floating-first'}
    & $runner --inactive --timeout-ms 21000 --startup-desktop "$run/Driver.exe" "$release/ControllerTestHost.exe" "$run/NativeToolbar.exe" "$run/native.log" $mode *> "$run/desktop.log"
    $rc=$LASTEXITCODE
    Get-Content "$run/desktop.log" -Tail 11
    if(Test-Path "$run/native.log"){Get-Content "$run/native.log" -Tail 4}
    if($rc){throw "controller exit $rc"}
    if($Existing -or $WithOwner){return}
}
Copy-Item -LiteralPath "$release/$managed" -Destination $run
& $csc /nologo "/platform:$arch" /optimize+ "/out:$run/Embedded.exe" @refs "/reference:$run/$managed" $src
if($LASTEXITCODE){throw 'embedded fixture build'}
& $runner --inactive --timeout-ms 9000 --startup-desktop "$run/Embedded.exe" *> "$run/embedded.log"
$rc=$LASTEXITCODE
Get-Content "$run/embedded.log" -Tail 5
if($rc){throw "embedded exit $rc"}
