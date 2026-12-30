param(
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet('x64','Win32')][string]$Arch='x64',
    [switch]$Placement, [switch]$Edge, [switch]$Fixed, [switch]$FixedOwned, [switch]$Caption, [switch]$ClosePolicy
)
$ErrorActionPreference='Stop'
$target=(New-Item -ItemType Directory -Path $Output).FullName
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
    & $uicc.FullName "$PSScriptRoot/lamps.xml" layout.bml /header:layout.h /res:layout.rc *> xml.log
    if ($LASTEXITCODE){Get-Content xml.log; throw 'Ribbon resource failed'}
    $cmd='call "'+$vc+'" >nul && rc /nologo layout.rc && cl /nologo /EHsc /std:c++17 /utf-8 /I. /I"'+$source+'" /Feprobe.exe "'+$PSScriptRoot+'\maximized.cpp" layout.res ole32.lib oleaut32.lib user32.lib uuid.lib gdi32.lib comctl32.lib'
    & cmd.exe /d /c $cmd *> build.log
    if ($LASTEXITCODE){Get-Content build.log; throw 'Build failed'}
    $options = @(if ($ClosePolicy -and $FixedOwned) { '--policy-owned' } elseif ($ClosePolicy) { '--policy' } elseif ($Caption -and $FixedOwned) { '--caption-owned' } elseif ($Caption) { '--caption' } elseif ($FixedOwned) { '--fixed-owned' } elseif ($Fixed) { '--fixed' } elseif ($Edge) { '--edge' } elseif ($Placement) { '--placement' })
    & ./probe.exe @options *> test.log
    $status=$LASTEXITCODE
    Get-Content test.log -Tail 8
    $expected = if ($ClosePolicy) { '^PASS close policy' } elseif ($Caption) { '^PASS caption suspension' } elseif ($Fixed -or $FixedOwned) { '^PASS fixed close' } elseif ($Edge) { '^PASS left edge' } elseif ($Placement) { '^PASS reserved sidebar' } else { '^PASS original action' }
    if ($status -or !(Select-String -Path test.log -Pattern $expected)){throw "Ribbon test failed ($status)"}
} finally {Pop-Location}
