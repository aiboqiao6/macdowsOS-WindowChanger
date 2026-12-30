param(
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet('x64','Win32')][string]$Arch='x64',
    [ValidateSet('existing','empty','absent')][string]$Variant='existing',
    [switch]$Context, [switch]$Palette
)
$ErrorActionPreference='Stop'
$source=(Resolve-Path "$PSScriptRoot/../..").Path
$target=(New-Item -ItemType Directory -Path "$Output/$Arch-$Variant" -Force).FullName
$vswhere=Join-Path $([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$tools=if($Arch -eq 'x64'){'vcvars64.bat'}else{'vcvars32.bat'}
$vc=Join-Path $vs "VC/Auxiliary/Build/$tools"
$kits=Join-Path $([Environment]::GetFolderPath('ProgramFilesX86')) 'Windows Kits/10/bin'
$uicc=Get-ChildItem "$kits/*/x86/uicc.exe" | Sort-Object FullName -Descending | Select-Object -First 1
Push-Location $target
try {
    $xml = Get-Content "$PSScriptRoot/layout.xml" -Encoding UTF8 -Raw
    if ($Variant -eq 'empty') {
        $xml=$xml -replace '(?s)<QuickAccessToolbar.ApplicationDefaults>.*?</QuickAccessToolbar.ApplicationDefaults>',''
        $xml=$xml.Replace('Name="Tools" Id="100"', 'Name="Tools" Id="59996"')
    } elseif ($Variant -eq 'absent') {
        $xml=$xml -replace '(?s)<Ribbon.QuickAccessToolbar>.*?</Ribbon.QuickAccessToolbar>',''
        $xml=$xml -replace '<Command Name="Tools" [^>]+/>',''
    }
    [IO.File]::WriteAllText("$target/input.xml",$xml)
    python -B "$source/windows_ribbon_prepare.py" input.xml layout.xml
    if ($LASTEXITCODE) {throw 'Prepare failed'}
    & $uicc.FullName layout.xml layout.bml /header:layout.h /res:layout.rc *> xml.log
    if ($LASTEXITCODE){Get-Content xml.log; throw 'Ribbon resource failed'}
    $cmd='call "'+$vc+'" >nul && rc /nologo layout.rc && cl /nologo /EHsc /std:c++17 /utf-8 /I. /I"'+$source+'" /Feprobe.exe "'+$PSScriptRoot+'\session.cpp" layout.res ole32.lib oleaut32.lib user32.lib uuid.lib gdi32.lib comctl32.lib'
    & cmd.exe /d /c $cmd *> build.log
    if ($LASTEXITCODE){Get-Content build.log; throw 'Build failed'}
    $options=@(if ($Palette) {'--palette'} elseif ($Context) {'--context'}; if ($Variant -ne 'existing') {'--no-default-business'})
    $timeout = if ($Palette) {90000} elseif ($Context) {60000} else {15000}
    & "$source/out/vs-x64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms $timeout --startup-desktop "$target/probe.exe" @options *> test.log
    Get-Content test.log
    if ($LASTEXITCODE -or !(Select-String -Path test.log -Pattern 'PASS session:')) {throw 'Session failed'}
} finally { Pop-Location }
