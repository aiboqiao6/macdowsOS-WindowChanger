param([Parameter(Mandatory)][string]$Source,[Parameter(Mandatory)][string]$Output,
    [string]$Build='../../out/title-layout-current-x64')
$ErrorActionPreference='Stop'
$kit=(Resolve-Path "$Source/Wpf.Ui.dll").Path
if((Get-FileHash $kit).Hash -ne 'C1B8A4AC3F10A9BD7131C0874940E922F5CEF5E408EBB3930A2210D9BD900FA9'){throw 'Unreviewed source'}
$dir=(New-Item -ItemType Directory -Path $Output).FullName
Copy-Item "$PSScriptRoot/*.cs","$PSScriptRoot/*.csproj" $dir
dotnet build "$dir/WpfUiSample.csproj" -c Release -p:UseWindowsForms=true "-p:UiKit=$kit" -o "$dir/bin" > "$dir/build.log"
if($LASTEXITCODE){Get-Content "$dir/build.log" -Tail 12;throw 'build'}
$adapter=(Select-String '^MacdowsWpfCore-' "$Build/runtime-Release.txt").Line
$bin=(Resolve-Path "$Build/Release").Path
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop "$dir/bin/WpfUiSample.exe" "$bin/$adapter" --message-title *> "$dir/check.log"
Get-Content "$dir/check.log" -First 14
if($LASTEXITCODE -or !(Select-String '^PASS message' "$dir/check.log")){throw 'Message checks failed'}
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 2100 --require-layout-paint --restoration-snapshots UiMessage "$dir/bin/WpfUiSample.exe" "--show-message" *> "$dir/controller.log"
$rc=$LASTEXITCODE
Select-String -Path "$dir/controller.log" -Pattern "eligible=1|restored=|failures=|exitedAfterClose" | ForEach-Object {$_.Line}
if($rc -or !(Select-String -Path "$dir/controller.log" -Pattern "fixtureFirstPaint=2 .*adapter=258 .*originalLayoutReady=1")){throw "Controller check failed"}
