param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$AgentDirectory,
    [string]$JdkHome = $env:JAVA_HOME,
    [string[]]$Runtime = @(),
    [string]$OutputDirectory = "$PSScriptRoot/../../out/awt-local-$([guid]::NewGuid().ToString('N'))"
)
# Run in an x64 MSVC developer shell with a JDK 21 compiler.
$ErrorActionPreference = 'Stop'
$jdk = (Resolve-Path $JdkHome).Path
$bin = (Resolve-Path "$BuildDirectory/Release").Path
$kit = (Resolve-Path $AgentDirectory).Path
$jar = (Resolve-Path "$kit/SwingTitle.jar").Path
$null = Resolve-Path "$kit/SwingWindowPress64.dll"
if (!$Runtime.Count) { $Runtime = @($jdk) }
$work = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
& "$jdk/bin/javac.exe" --release 8 -encoding UTF-8 -cp $jar -d $work "$PSScriptRoot/FrameProbe.java" "$PSScriptRoot/LocalFrameCheck.java"
if ($LASTEXITCODE) { throw 'Compilation failed' }
& cl.exe /LD /nologo /std:c++20 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN "/I$jdk/include" "/I$jdk/include/win32" "/Fo$work/FrameCheck.obj" "/Fe$work/FrameCheck.dll" "$PSScriptRoot/FrameCheck.cpp" user32.lib
if ($LASTEXITCODE) { throw 'FrameCheck compilation failed' }
$i = 0
foreach ($vm in $Runtime) {
    $test = (New-Item -ItemType Directory -Path "$work/runtime-$i").FullName
    $i++
    $exe = (Resolve-Path "$vm/bin/javaw.exe").Path
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 20000 --startup-desktop $exe "-javaagent:$jar=native-frame" "-Duser.home=$test" '-Duser.language=en' -cp "$work;$jar" LocalFrameCheck "$work/FrameCheck.dll" *> "$test/runner.log"
    if ($LASTEXITCODE -or !(Select-String -Path "$test/local.log" -Pattern '^checks=89 failed=0$')) {
        throw "Check $test/runner.log and $test/local.log"
    }
    Write-Output "$exe passed, see $test/local.log"
}
