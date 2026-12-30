param([Parameter(Mandatory)][string]$Root,[Parameter(Mandatory)][string]$Tools,
    [string]$Sdk='C:\Qt\6.11.1\msvc2022_64')
$ErrorActionPreference='Stop'
$dest=(New-Item -ItemType Directory -Force -Path "$Root\generic").FullName
$src="$PSScriptRoot\launch-observer.cpp"
Push-Location $Root
try {
  & "$Sdk\bin\moc.exe" "-I$Sdk\include" "-I$Sdk\include\QtCore" "-I$Sdk\include\QtGui" "-I$Sdk\include\QtWidgets" -o launch-observer.moc $src
  if($LASTEXITCODE){ throw 'moc failed' }
@"
@call "$Tools" >nul
cl /nologo /utf-8 /LD /EHsc /Zc:__cplusplus /permissive- /std:c++17 /MD /O2 /DQT_NO_DEBUG /DUNICODE /D_UNICODE /DNOMINMAX /I. /I"$Sdk\include" /I"$Sdk\include\QtCore" /I"$Sdk\include\QtGui" /I"$Sdk\include\QtWidgets" "$src" /link /out:"$dest\LaunchObserver.dll" /LIBPATH:"$Sdk\lib" Qt6Widgets.lib Qt6Gui.lib Qt6Core.lib user32.lib
"@ | Set-Content build-observer.cmd -Encoding ascii
  & .\build-observer.cmd *> observer-build.log
  if($LASTEXITCODE){Get-Content observer-build.log -Tail 10;throw 'Build failed'}
} finally {Pop-Location}

