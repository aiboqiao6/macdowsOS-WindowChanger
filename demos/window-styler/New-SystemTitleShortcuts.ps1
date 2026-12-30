param([Parameter(Mandatory)][string]$Release)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Release).Path
if(!(Test-Path -LiteralPath "$root/WindowChanger/WindowStyler.exe")){throw 'Missing local controller'}
$exe=Join-Path $root 'SystemTitleLaunch.exe'
$compiler=Join-Path $env:SystemRoot 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
& $compiler /nologo /target:winexe /main:SystemTitleLaunch /platform:x64 /optimize+ "/out:$exe" "$PSScriptRoot\system-title-launch.cs" "$PSScriptRoot\title-launch.cs"
if($LASTEXITCODE){throw 'Launcher build failed'}
$shell=New-Object -ComObject WScript.Shell
foreach($app in 'settings','taskmgr'){
 $label,$icon=if($app -eq 'settings'){'Windows Settings',"$env:windir/ImmersiveControlPanel/SystemSettings.exe"}else{'Task Manager',"$env:windir/System32/Taskmgr.exe"}
 $path=Join-Path $root "Shortcuts/$label - WindowChanger.lnk"
 $entry=$shell.CreateShortcut($path)
 if((Test-Path -LiteralPath $path) -and $entry.TargetPath -ne $exe){throw "Unrelated entry $path"}
 $entry.TargetPath=$exe
 $entry.Arguments=$app
 $entry.WorkingDirectory=$root
 $entry.IconLocation=(Resolve-Path -LiteralPath $icon).Path+',0'
 $entry.Save()
 $saved=$shell.CreateShortcut($path)
 if($saved.TargetPath -ne $exe -or $saved.Arguments -ne $app){throw "Bad entry $path"}
 $path
}

