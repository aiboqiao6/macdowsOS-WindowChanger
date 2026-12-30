param($q,$vc,$qtHost,$runner,$arch='msvc2022_64')
$ErrorActionPreference='Stop'
$base="C:\Qt\6.11.1\$arch"
$dir="$q\$arch"
$source=(Resolve-Path "$PSScriptRoot/launcher-check.cpp").Path
New-Item -ItemType Directory -Force "$dir\platforms" | Out-Null
$oldPath=$env:Path
$oldLog=$env:WC_LAUNCH_LOG
$oldKit=$env:QT_PLUGIN_PATH
$oldPrev=$env:WC_PREV_PATH
Push-Location $dir
try {
if(Test-Path result.log){throw 'Use a fresh output folder'}
if($arch -eq 'msvc2022_64'){
@"
@call "$vc" >nul
cl /nologo /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /EHsc /Zc:__cplusplus /permissive- /std:c++17 /MD /O2 /DQT_NO_DEBUG /I$base\include /I$base\include\QtCore /I$base\include\QtGui /I$base\include\QtWidgets "$source" /link /LIBPATH:$base\lib Qt6Widgets.lib Qt6Gui.lib Qt6Core.lib user32.lib
"@ | Set-Content build.cmd -Encoding ascii
& .\build.cmd *> build.log
}else{
$env:Path='C:\Qt\Tools\mingw1310_64\bin;'+$env:Path
& g++.exe -std=c++17 -DUNICODE -D_UNICODE -DNOMINMAX -O1 -DQT_NO_DEBUG "-I$base\include" "-I$base\include\QtCore" "-I$base\include\QtGui" "-I$base\include\QtWidgets" $source "-L$base\lib" -lQt6Widgets -lQt6Gui -lQt6Core -luser32 -o launcher-check.exe *> build.log
}
if($LASTEXITCODE){Get-Content build.log -Tail 5;throw "Build failed"}
foreach($dll in 'Qt6Core','Qt6Gui','Qt6Widgets'){ Copy-Item "$base\bin\$dll.dll" . }
Copy-Item "$base\plugins\platforms\qwindows.dll" platforms
$env:Path="$base\bin;$env:Path"
$env:WC_LAUNCH_LOG="$dir\result.log"
$env:QT_PLUGIN_PATH=$env:WC_PREV_PATH="$dir\empty prior"
& $runner --inactive --timeout-ms 12000 --startup-desktop $qtHost --wait "$dir\launcher-check.exe" *> runner.log
Get-Content runner.log,result.log


if ($LASTEXITCODE -or !(Select-String -Path result.log -Pattern '^PASS owned tool') -or
    !(Select-String -Path runner.log -Pattern 'child-exit=0; timed-out=0')) {throw 'Qt plugin test failed'}
} finally {
    Pop-Location
    $env:Path=$oldPath
    $env:WC_LAUNCH_LOG=$oldLog
    $env:QT_PLUGIN_PATH=$oldKit
    $env:WC_PREV_PATH=$oldPrev
}
