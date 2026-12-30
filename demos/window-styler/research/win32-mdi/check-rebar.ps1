param([string]$Run = (Get-Date -Format 'yyyyMMdd-HHmmssfff'), [string]$Package, [switch]$Stock, [switch]$Observe, [switch]$Candidate, [ValidateSet('Switch','Close','Minimize','First','Layout','SingleView','MultiView')][string]$Action='Switch')
$ErrorActionPreference='Stop'
$base=(Resolve-Path "$PSScriptRoot/../..").Path
$build=(Resolve-Path "$base/../../out/title-layout-current-x64").Path
$l=(New-Item -ItemType Directory "$base/out/mdi-toolbar1/$Run").FullName
$fx="$env:windir/Microsoft.NET/Framework64/v4.0.30319"
& "$fx/csc.exe" /nologo /platform:x64 /target:exe "/out:$l/BandRoles.exe" /reference:Accessibility.dll "/reference:$fx/WPF/UIAutomationClient.dll" "/reference:$fx/WPF/UIAutomationTypes.dll" "/reference:$fx/WPF/WindowsBase.dll" "$PSScriptRoot\BandRoles.cs"
if($LASTEXITCODE){throw 'role helper'}
$release="$build/Release"
if(!$Stock){
    $private=(New-Item -ItemType Directory "$l/private").FullName
    if(!$Package){$Package=$release}
    $ini=Get-Content "$Package/adapters.ini" -Raw
    $list=Get-Content "$build/runtime-Release.txt"
    $mdi=$list -match '^MacdowsMdiInline-'
    if($Candidate){
        Copy-Item "$release/$mdi" $private
        $ini=$ini -replace 'MacdowsMdiInline-8-\w+.dll',"$mdi"
    }
    $bridge=$mdi -replace 'MdiInline','MfcMdi'
    if($Candidate -or $Package -eq $release){
        if(Test-Path "$release/$bridge"){Copy-Item "$release/$bridge" $private}
    }else{Copy-Item "$Package/MacdowsMfcMdi-8-*.dll" $private}
    foreach($f in @('WindowStyleHost.exe') + [regex]::Matches($ini,'Macdows(?:StyleHook64|MenuInline|MdiInline)-[\w-]+\.dll').Value){
        if(!(Test-Path "$private/$f")){Copy-Item "$Package/$f" $private}
    }
    if($Package -eq $release){Copy-Item "$release/$($list -match '^MacdowsStartupBridge64-')" $private}
    else{Copy-Item "$Package/MacdowsStartupBridge64-*.dll" $private}
    if($Action -eq 'First' -or $Observe){
        $cmake=(Select-String -Path "$build/CMakeCache.txt" -Pattern '^CMAKE_COMMAND:').Line.Split('=')[1]
        & $cmake -S $PSScriptRoot -B "$l/build" -G 'Visual Studio 17 2022' -A x64 *> "$l/config.log"
        if($LASTEXITCODE){throw 'observer configure'}
        & $cmake --build "$l/build" --config Release --target MdiFirstRebar *> "$l/build.log"
        if($LASTEXITCODE){throw 'observer build'}
        Copy-Item "$private/MacdowsMdiInline-8-*.dll" "$private/ObservedMdi.dll"
        Copy-Item "$l/build/Release/MdiFirstRebar.dll" $private
        $ini=$ini -replace 'MacdowsMdiInline-8-\w+.dll','MdiFirstRebar.dll'
    }
    $ini|Set-Content "$private/adapters.ini" -Encoding ascii -NoNewline
    Copy-Item "$release/ControllerTestHost.exe" $private
}
if((Get-Process mmc -ErrorAction SilentlyContinue) -or (Get-AuthenticodeSignature "$env:WINDIR/System32/mmc.exe").Status -ne 'Valid'){throw 'MMC unavailable'}
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 24000 --startup-desktop (Get-Command python.exe).Source -B "$PSScriptRoot/rebar_document.py" $l $Action *> "$l/desktop.log"
$rc=$LASTEXITCODE
Get-Content "$l/desktop.log" -Tail 12
if($rc){throw "fixture failed $rc"}

