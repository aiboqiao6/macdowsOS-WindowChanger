param([Parameter(Mandatory)][string]$Build,[Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
$bin=(Resolve-Path -LiteralPath "$Build/Release").Path
$dir=(New-Item -ItemType Directory $Output).FullName
$module=Get-Content "$Build/runtime-Release.txt"|Where-Object {$_ -match '^MacdowsMenuInline-8-.*\.dll$'}
if(@($module).Count -ne 1){throw 'Expected one menu adapter'}
& "$env:windir/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /target:exe /platform:x64 "/out:$dir\PrintRim.exe" "$PSScriptRoot\PrintRim.cs"
if($LASTEXITCODE){throw 'fixture compilation failed'}
Push-Location $dir
try{
 & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 15000 --startup-desktop "$dir\PrintRim.exe" "$bin\$module" "$bin\WindowCaptionHost64.dll" *> frame.log
 if($LASTEXITCODE -or !(Select-String 'child-exit=0; timed-out=0; inactive=1' frame.log -SimpleMatch -Quiet)){throw 'inactive UI failed'}
 python -B "$PSScriptRoot/check-print-rim.py" $dir
 if($LASTEXITCODE){throw 'pixel mismatch'}
 Get-FileHash -LiteralPath "$bin\$module","$bin\WindowCaptionHost64.dll" |Select-Object Path,Hash|ConvertTo-Json|Set-Content binaries.json
}finally{Pop-Location}
