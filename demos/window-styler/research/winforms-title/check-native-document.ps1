param(
    [string]$X64 = '../../out/title-layout-current-x64',
    [string]$Win32 = 'out/title-layout-wpf-Win32',
    [switch]$MainMenu,
    [string]$Output = $(if ($MainMenu) {'out/forms-mainmdi1'} else {'out/forms-nomenu1'})
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $run=(New-Item -ItemType Directory -Force -Path $Output).FullName
    $runner=(Resolve-Path "$X64/Release/IsolatedDesktopRunner.exe").Path
    $mode,$startupMode=if ($MainMenu) { '--main-menu','--main-mdi' } else { '--no-menu','--native-mdi' }
    foreach ($sys in 'net48','net8.0-windows') {
        $build,$arch,$name=if ($sys -eq 'net48') { $Win32,'x86','Managed' } else { $X64,'x64','Core' }
        if ($MainMenu) { $sys='net48'; $name='Managed' }
        $label=if ($MainMenu) { "main-$arch" } else { $sys }
        $bin=(Resolve-Path "$build/Release").Path
        $files=Get-Content "$build/runtime-Release.txt"
        $native=$files -like 'MacdowsFormsInline-*.dll'
        $managed=$files -like "MacdowsForms$name-*.dll"
        dotnet build research/winforms-title/DocumentFixture.csproj -c Release -f $sys "-p:PlatformTarget=$arch" --artifacts-path "$run/build-$arch" *> "$run/build-$label.log"
        if ($LASTEXITCODE) {Get-Content "$run/build-$label.log" -Tail 10; throw "Build failed $sys"}
        $exe="$run/build-$arch/bin/DocumentFixture/release_$sys/DocumentFixture.exe"
        & $runner --inactive --timeout-ms 15000 --startup-desktop $exe $mode "$bin/$native" "$bin/$managed" *> "$run/$label.log"
        $status=$LASTEXITCODE
        Get-Content "$run/$label.log"
        if ($status) {throw "Failed $sys native document"}
    }
    $bin=(Resolve-Path "$Win32/Release").Path
    $startup=Join-Path $run ("DockedStartup-"+(Get-Date -Format 'HHmmssfff')+".exe")
    & "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /target:winexe /platform:x86 /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "/out:$startup" "$PSScriptRoot\DockedStartup.cs"
    if ($LASTEXITCODE) {throw 'Startup fixture build'}
    & $runner --inactive --timeout-ms 20000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 1800 --restoration-snapshots --require-layout-paint nativeMDI $startup $startupMode *> "$run/startup.log"
    $status=$LASTEXITCODE
    Get-Content "$run/startup.log" | Select-String 'eligible=1|restored=|failures='
    if ($status -or (Get-Content "$startup.restored" -Raw) -ne 'PASS') {throw "Controller startup check failed. See $run/startup.log"}
    Add-Content "$run/startup.log" "PASS native commands and frame returned on detach ($startup.restored)"
} finally {Pop-Location}
