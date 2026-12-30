param([Parameter(Mandatory)][string]$Output,[string]$Build='../../out/title-layout-current-x64',[string[]]$Roles=@('task','wizard'))
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$bin=(Resolve-Path "$Build/Release").Path
$lib="$env:windir/System32/inetsrv/Microsoft.Web.Management.dll"
if((Get-FileHash $lib).Hash -ne 'C9ECE779241F8DF428ECB852A408303CA1E1D8A6E7E0222C97A82BB5098E7E4E'){throw 'Unreviewed library'}
Copy-Item $lib $dir
Copy-Item "$env:windir/System32/inetsrv/Microsoft.Web.Administration.dll" $dir
$arch=if((Get-Content "$Build/runtime-Release.txt" -First 1) -like 'MacdowsStyleHook64-*'){'x64'}else{'x86'}
& "$env:windir/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo "/platform:$arch" /target:winexe "/reference:$lib" "/out:$dir/TaskDialogs.exe" (Join-Path $PSScriptRoot TaskDialogs.cs) (Join-Path $PSScriptRoot ShellServices.cs)
if($LASTEXITCODE){throw 'compile'}
$failed=$false
foreach($role in $Roles) {
    if($role -eq 'notice') {
        & "$env:windir/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo "/platform:$arch" "/out:$dir/Driver.exe" (Join-Path $PSScriptRoot CheckRecreation.cs)
        if($LASTEXITCODE){throw 'Driver compile'}
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop "$dir/Driver.exe" "$bin/ControllerTestHost.exe" "$dir/TaskDialogs.exe" "$dir/notice.log" --notice *> "$dir/$role-probe.log"
    } else {
        & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 16000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 2500 --require-layout-paint --restoration-snapshots StockFrame "$dir/TaskDialogs.exe" $role *> "$dir/$role-probe.log"
    }
    $status=$LASTEXITCODE
    if($role -eq 'shell' -and !(Select-String '^restored=True' "$dir/$role.log")){$failed=$true}
    Get-Content "$dir/$role.log"
    Get-Content "$dir/$role-probe.log" | Select-String 'eligible=1|restored=|failures=|exitedAfterClose='
    if($status -or !(Select-String '^actions=True ready=True' "$dir/$role.log")){$failed=$true}
}
if($failed){throw 'Dialog checks failed'}

