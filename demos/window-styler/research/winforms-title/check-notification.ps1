param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$runner=(Resolve-Path "$Build/Release/IsolatedDesktopRunner.exe").Path
$dir=(New-Item -ItemType Directory -Path $Output).FullName
$source=(Resolve-Path "$PSScriptRoot/../../winforms-title/NotificationTitle.cs").Path
$face=(Resolve-Path "$PSScriptRoot/../../winforms-title/FormsLight.cs").Path
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /target:winexe "/out:$dir\Host.exe" $source $face "$PSScriptRoot\CheckNotification.cs"
if($LASTEXITCODE){throw 'compile'}
& $runner --inactive --timeout-ms 15000 --startup-desktop "$dir\Host.exe" "$dir/result.log" *> "$dir/process.log"
$result=$LASTEXITCODE
Get-Content "$dir/result.log"
if($result){throw 'host'}

