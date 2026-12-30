param(
    [Parameter(Mandatory)][string]$Executable,
    [string]$Build='../../out/title-layout-current-x64',
    [string]$Component,
    [switch]$Inspect
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $exe=(Resolve-Path -LiteralPath $Executable).Path
    if(Get-Process -Name ([System.IO.Path]::GetFileNameWithoutExtension($exe)) -ErrorAction SilentlyContinue){throw 'Application already running'}
    $tag=if($Component){'component'}else{'installed'}
    $run=(New-Item -ItemType Directory -Path ("out/wpf-companion1/$tag-"+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))).FullName
    Write-Output $run
    $release=(Resolve-Path "$Build/Release").Path
    $controller=if($Inspect){'--inspect'}else{"$release/ControllerTestHost.exe"}
    $net="$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319"
    & "$net/csc.exe" /nologo /optimize+ "/out:$run\CheckInstalled.exe" "/r:$net\WPF\WindowsBase.dll" "/r:$net\WPF\UIAutomationClient.dll" "/r:$net\WPF\UIAutomationTypes.dll" "$PSScriptRoot\CheckInstalled.cs"
    if($LASTEXITCODE){throw 'Driver build failed'}
    $options=@(if ($Component) { $Component })
    & "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 32000 --startup-desktop "$run/CheckInstalled.exe" $exe $controller @options *> "$run/desktop.log"
    $code=$LASTEXITCODE
    Get-Content "$run/desktop.log"
    if ($code){throw "Driver failed $code"}
} finally {Pop-Location}
