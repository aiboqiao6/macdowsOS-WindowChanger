param([Parameter(Mandatory)][string]$HostDirectory)
$ErrorActionPreference='Stop'
if(([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run the sample as an ordinary user with the elevated controller already active.'}
$hostDir=(Resolve-Path -LiteralPath $HostDirectory).Path
$sample=Join-Path $PSScriptRoot 'vcl-layout.cpp'
$buildDir=Join-Path ([IO.Path]::GetTempPath()) ("WindowChanger-VCL-"+[guid]::NewGuid())
New-Item -ItemType Directory -Path $buildDir | Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars=Join-Path $vs 'VC\Auxiliary\Build\vcvars32.bat'
Push-Location $buildDir
try {
 Copy-Item -LiteralPath "$hostDir\WindowCaptionHost32.dll" -Destination .
 & cmd.exe /d /c "call ""$vcvars"" >nul && cl /nologo /EHsc /O2 /std:c++20 ""$sample"" ""$hostDir\host-dwm-delay.c"" ""$hostDir\WindowCaptionHost32.lib"" user32.lib dwmapi.lib delayimp.lib /link /delayload:dwmapi.dll"
 if($LASTEXITCODE){throw 'sample build failed'}
 & .\vcl-layout.exe
 if($LASTEXITCODE){throw "VCL sample failed with exit code $LASTEXITCODE"}
} finally {
 Pop-Location
 Write-Output "Build directory $buildDir"
}
