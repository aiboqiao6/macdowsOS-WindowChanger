param(
    [Parameter(Mandatory)][string]$Editor,
    [string]$Build='../../out/title-layout-current-x64',
    [switch]$Docked,
    [switch]$ConfigEditor,
    [switch]$Wizard,
    [switch]$TypeBrowser,
    [switch]$Preferences,
    [switch]$Culture,
    [switch]$Inspect
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $root=(New-Item -ItemType Directory -Force -Path 'out/forms-document1').FullName
    $run=(New-Item -ItemType Directory -Path (Join-Path $root ('installed-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))).FullName
    Write-Output $run
    $release=(Resolve-Path "$Build/Release").Path
    $controller=if($Inspect){'--inspect'}else{"$release/ControllerTestHost.exe"}
    $exe=(Resolve-Path -LiteralPath $Editor).Path
    $fx="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    $extra=@()
    if ($TypeBrowser -and (!$ConfigEditor -or $Wizard)) { throw 'TypeBrowser requires ConfigEditor without Wizard' }
    if ($Wizard -and !$ConfigEditor) { throw "Wizard requires ConfigEditor" }
    if ($Preferences -and $ConfigEditor) { throw "Choose one editor" }
    if ($Culture) {
        if ($ConfigEditor -or $Preferences -or $Docked -or $Inspect) { throw 'Choose one editor mode' }
        $extra=@('/define:CULTURE_DIALOG',"$PSScriptRoot\CheckCulture.cs")
    }
    if ($ConfigEditor -or $Preferences) {
        if ($Inspect -or $Docked) { throw 'ConfigEditor uses its own layout checks' }
        $extra=@('/define:CONFIG_EDITOR',"$PSScriptRoot\CheckConfig.cs")
        if ($Preferences) { $extra+="/define:MANIFEST_PREFERENCES" }
        if ($TypeBrowser) { $extra+="/define:CONFIG_TYPE_BROWSER" }
        if ($Wizard) { $extra+="/define:CONFIG_WIZARD" }
    }
    if ($Culture -or $ConfigEditor -or $Preferences) {
        foreach ($assembly in 'UIAutomationClient','UIAutomationTypes','WindowsBase') {
            $extra+="/reference:$fx/WPF/$assembly.dll"
        }
    }
    & "$fx/csc.exe" /nologo /reference:Accessibility.dll /optimize+ "/out:$run\CheckDocument.exe" @extra "$PSScriptRoot\CheckDocument.cs"
    if($LASTEXITCODE){throw 'Driver build failed'}
    if ($Inspect -and $Docked) { throw 'Choose one test mode' }
    $options=@(if($Docked){'--docked'})
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 30000 --startup-desktop "$run\CheckDocument.exe" $exe "$run\Blank.resx" $controller @options *> "$run/desktop.log"
    $code=$LASTEXITCODE
    Get-Content "$run/desktop.log"
    if ($code){throw "Driver failed $code"}
} finally {Pop-Location}
