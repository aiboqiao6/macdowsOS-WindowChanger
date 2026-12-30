param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$runner=(Resolve-Path "$Build/Release/IsolatedDesktopRunner.exe").Path
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$inventory=Get-Content "$PSScriptRoot/../../out/framework-inventory-20261212/remaining-managed/forms-layouts.json" -Raw|ConvertFrom-Json
$hash='35b1126c29c9ffbad48346c0e5937bfa51ea5302c9dc17f04311e42405223d53'
$source=($inventory.records|Where-Object {$_.sha256 -eq $hash}).files[0]
if((Get-FileHash -LiteralPath $source).Hash -ne $hash){throw 'Unreviewed layout'}
Copy-Item -LiteralPath "$source.config" -Destination "$dir/Host.exe.config"
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /platform:x86 /target:winexe "/out:$dir\Host.exe" "$PSScriptRoot\InstalledNotification.cs"
if($LASTEXITCODE){throw 'compile'}
Set-Content -LiteralPath "$dir/source.txt" -Value $source -NoNewline
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /platform:x86 "/out:$dir\Driver.exe" "$PSScriptRoot\CheckRecreation.cs"
if($LASTEXITCODE){throw 'driver'}
$bin=Split-Path $runner
& $runner --inactive --timeout-ms 18000 --startup-desktop "$dir\Driver.exe" "$bin\ControllerTestHost.exe" "$dir\Host.exe" "$dir/result.log" --owned-templates *> "$dir/process.log"
$result=$LASTEXITCODE
Get-Content "$dir/result.log"
if($result){throw 'host'}

