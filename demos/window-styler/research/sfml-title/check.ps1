param([Parameter(Mandatory)][string]$SDK,[Parameter(Mandatory)][string]$Work,[Parameter(Mandatory)][string]$Build)
$ErrorActionPreference='Stop'
$SDK=(Resolve-Path $SDK).Path
$Build=(Resolve-Path $Build).Path
$Work=(Resolve-Path $Work).Path
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -DevCmdArguments '-arch=x64 -host_arch=x64' -SkipAutomaticLocation | Out-Null
Set-Location $Work
$menu=Get-Content "$PSScriptRoot/../win32-menu/MenuFrame.cpp" -Raw
$start=$menu.IndexOf('constexpr COLORREF redDot=')
$end=$menu.IndexOf('// Dialog resources found',$start)
$menu.Substring($start,$end-$start) | Set-Content LampsFromMenuFrame.h -Encoding utf8
& cl.exe /nologo /std:c++17 /EHsc /MD /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX "/I$SDK/include" "/I$Work" "$PSScriptRoot/Frame.cpp" /link "/LIBPATH:$SDK/lib" user32.lib gdi32.lib dwmapi.lib sfml-window.lib sfml-graphics.lib sfml-system.lib
if($LASTEXITCODE){throw 'compile'}
$env:PATH="$SDK/bin;$env:PATH"
$name=Get-Content "$Build/runtime-Release.txt" | Where-Object {$_ -like 'MacdowsMenuInline-*.dll'}
$dll=(Resolve-Path "$Build/Release/$name").Path
Write-Output "$name $((Get-FileHash $dll).Hash)"
& "$Build/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 18000 --startup-desktop "$Work/Frame.exe" $dll
if($LASTEXITCODE){throw 'SFML frame'}
