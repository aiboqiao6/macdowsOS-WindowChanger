param([Parameter(Mandatory)][string]$Output,
      [ValidateSet('x64','Win32')][string]$Arch='x64', [string]$BuildDirectory)
$ErrorActionPreference='Stop'
if ($BuildDirectory) { $BuildDirectory=(Resolve-Path $BuildDirectory).Path }
$target=(New-Item -ItemType Directory -Path $Output -Force).FullName
$source=(Resolve-Path "$PSScriptRoot/../..").Path
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$tools=if($Arch -eq 'x64'){'vcvars64.bat'}else{'vcvars32.bat'}
$vc=Join-Path $vs "VC/Auxiliary/Build/$tools"
$kits=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10/bin'
$uicc=Get-ChildItem "$kits/*/x86/uicc.exe" | Sort-Object FullName -Descending | Select-Object -First 1
if(!$uicc){throw 'Windows SDK UICC not found'}
Push-Location $target
try {
    & $uicc.FullName "$PSScriptRoot/layout.xml" layout.bml /header:layout.h /res:layout.rc *> xml.log
    if ($LASTEXITCODE){Get-Content xml.log; throw 'Ribbon resource failed'}
    $cmd='call "'+$vc+'" >nul && rc /nologo layout.rc && cl /nologo /EHsc /std:c++20 /DCHECK_NATIVE_TOOLBAR /DUNICODE /D_UNICODE /DNOMINMAX /utf-8 /I. /I"'+$source+'" /Feprobe.exe "'+$PSScriptRoot+'\probe.cpp" layout.res ole32.lib oleaut32.lib user32.lib uuid.lib gdi32.lib comctl32.lib'
    & cmd.exe /d /c $cmd *> build.log
    if ($LASTEXITCODE){Get-Content build.log; throw 'Build failed'}
    $build=if ($BuildDirectory) { Join-Path $BuildDirectory Release } else { Join-Path $source "out/vs-$Arch/Release" }
    $file=Get-Content "$build/adapters.ini" | Where-Object {$_ -match '^File=MacdowsMenuInline-.*\.dll$'}
    $env:TITLE_TOOLBAR_MODULE=(Resolve-Path (Join-Path $build $file.Substring(5))).Path
    & ./probe.exe *> test.log
    Get-Content test.log
    if ($LASTEXITCODE -or !(Select-String -Path test.log -Pattern 'PASS native toolbar')) {throw 'Toolbar test failed'}
} finally {
    Remove-Item Env:TITLE_TOOLBAR_MODULE -ErrorAction SilentlyContinue
    Pop-Location
}
