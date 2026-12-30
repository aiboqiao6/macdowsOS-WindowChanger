param([Parameter(Mandatory)][string]$Folder,[Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$source=Get-Item -LiteralPath $Folder
$bin=(Resolve-Path "$Build/Release").Path
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$stage=(New-Item -ItemType Directory -Path "$dir/stage").FullName
$known=@{
    'MicaForEveryone.exe'='EC62BA0742D31EB19E90A2F9835250199D7A3A0A124F5CFB7B9424630B04CBF9'
    'MicaForEveryone.UI.exe'='85B56B6855BCDB38FB7CF3FD9FD24C3C3093A0C59CC6833E7EEAE222CB7D6766'
    'MicaForEveryone.dll'='9310C74AE26418D3EA1F46C7C1AAD095F1BBB36D7EF989B5F9CF96D341B28C35'
    'MicaForEveryone.Core.dll'='8D540C508553EEF9291CC3C20E3A61B9E55D1ED22F969526F81DCE552D942647'
    'MicaForEveryone.Win32.dll'='0CF99FEAFAB7F8939D93D0F61C2060580EE1B0573C02827C60F74A7CD6F4587F'
}
foreach($entry in $known.GetEnumerator()){
    if((Get-FileHash -LiteralPath "$Folder/$($entry.Key)").Hash -ne $entry.Value){throw 'Unknown sample'}
}
if($source.Attributes -band [IO.FileAttributes]::ReparsePoint -or (Get-ChildItem $Folder -Recurse -Attributes ReparsePoint)){throw 'Expected local data'}
foreach($f in Get-ChildItem $Folder -Recurse -File){
    if($f.Extension -notin '.dll','.pri','.xbf','.winmd','.png' -and $f.Name -ne 'MicaForEveryone.UI.exe'){continue}
    $to=Join-Path $stage ([IO.Path]::GetRelativePath($source.FullName,$f.FullName))
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
    Copy-Item -LiteralPath $f.FullName -Destination $to
}
foreach($name in 'runtimeconfig.json','deps.json'){ Copy-Item -LiteralPath "$Folder/MicaForEveryone.$name" -Destination "$stage/SettingsHost.$name" }
$sdk="$env:ProgramFiles/dotnet/sdk/9.0.316"
$runtime="$env:ProgramFiles/dotnet/shared/Microsoft.NETCore.App/3.1.27"
$refs=Get-ChildItem "$runtime/*.dll" |Where-Object {$_.Name -match '^(System\.|Microsoft.Win32|mscorlib|netstandard)'}|ForEach-Object {"/reference:$($_.FullName)"}
& dotnet "$sdk/Roslyn/bincore/csc.dll" /nologo /nostdlib /target:exe /platform:x64 "/out:$stage/SettingsHost.dll" @refs "$PSScriptRoot/SettingsHost.cs"
if($LASTEXITCODE){throw 'Build failed'}
Add-Type -Path "$sdk/Microsoft.NET.HostModel.dll"
$hostTemplate=(Get-ChildItem "$env:ProgramFiles/dotnet/packs/Microsoft.NETCore.App.Host.win-x64/*/runtimes/win-x64/native/apphost.exe" |Select-Object -First 1).FullName
[Microsoft.NET.HostModel.AppHost.HostWriter]::CreateAppHost($hostTemplate,"$stage/SettingsHost.exe",'SettingsHost.dll',$true,"$Folder/MicaForEveryone.exe",$false,$false,$null)
$id=[Guid]::NewGuid().ToString('N')
$key="Software\WindowChangerFixture-$id"
if(Test-Path -LiteralPath "HKCU:\$key"){throw 'Fixture collision'}
try {
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 19000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 3700 --sample-profile "$dir/profile" --restoration-snapshots --diagnose-fallback settings "$stage/SettingsHost.exe" ('"'+$dir+'/host.log" '+$id) *> "$dir/desktop.log"
    $rc=$LASTEXITCODE
    if(Test-Path "$dir/host.log"){ Get-Content "$dir/host.log" -Tail 25 }
    Get-Content "$dir/desktop.log" -Tail 5
    $test=Get-Content "$dir/host.log" -Raw
    $capture=Get-Content "$dir/desktop.log" -Raw
    if($rc -or $test -match 'FAIL' -or $test -notmatch 'PASS tray after dialog' -or
        $capture -notmatch 'class=SettingsWindow[+]\S+ .*ownedAtShowNotification=1 .*adapter=301 .*moduleOriginVerified=1 .*originalLayoutReady=1' -or
        $capture -notmatch 'class=ContentDialog[+]\S+ .*ownedAtShowNotification=0 .*adapter=0 ' -or
        $capture -notmatch 'originalsVisible=0 originalsEnabled=0 count=4 ' -or
        $test -notmatch 'PASS system caption retired with disabled zoom and original title' -or
        $capture -notmatch 'restored=1 aliveOwned=1' -or $capture -notmatch 'exitedAfterClose=1'){
        throw "Host verification failed (probe exit $rc)"
    }
} finally {
    if(Test-Path -LiteralPath "HKCU:\$key"){[Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($key)}
}
