param([string]$Exe='C:\Qt\MaintenanceTool.exe',[switch]$ExitPrompt)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $Exe=(Resolve-Path -LiteralPath $Exe).Path
    if(Get-Process MaintenanceTool -ErrorAction SilentlyContinue){throw 'Existing maintenance process'}
    $r=(New-Item -ItemType Directory ('out/qt-settings-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    Write-Output $r
    $fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $bin=(Resolve-Path ../../out/title-layout-current-x64/Release).Path
    & "$fx/csc.exe" /nologo /codepage:65001 /platform:x64 "/out:$r/QtSettings.exe" "/reference:$fx/WPF/UIAutomationClient.dll" "/reference:$fx/WPF/UIAutomationTypes.dll" "/reference:$fx/WPF/WindowsBase.dll" "$PSScriptRoot\QtSettings.cs"
    if($LASTEXITCODE){throw 'Qt settings driver build failed'}
    $options='"'+$Exe+'"'
    if($ExitPrompt){$options+=' --exit-prompt'}
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 26000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --sample-profile "$r/profile" --observe-ms 4200 --require-pre-show --restoration-snapshots --layout-buttons "$r/layout" QtSettings "$r/QtSettings.exe" $options *> "$r/probe.log"
    $exitCode=$LASTEXITCODE
    Get-Content "$r/driver.log"
    Get-Content "$r/probe.log" | Select-String 'dialog-show;|failures=|exitedAfterClose|restored=|child-exit'
    if($exitCode){throw 'Check probe.log'}
    $mode=if($ExitPrompt){'prompt'}else{'settings'}
    python -B -X utf8 "$PSScriptRoot/verify-qt-settings.py" $r $mode
    if($LASTEXITCODE){throw 'Settings interaction or restoration failed'}
} finally { Pop-Location }
