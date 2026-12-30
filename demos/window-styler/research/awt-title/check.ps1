# Run from an x64 MSVC developer shell with JAVA_HOME pointing to the installed JDK.
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [string]$JdkHome = $env:JAVA_HOME,
    [string]$OutputDirectory = "$PSScriptRoot/../../out/awt-frame-check",
    [switch]$IndependentOnly,
    [switch]$JConsole
)
$ErrorActionPreference = 'Stop'
$jdk = (Resolve-Path $JdkHome).Path
$bin = (Resolve-Path "$BuildDirectory/Release").Path
$work = (New-Item -ItemType Directory -Force $OutputDirectory).FullName
$javaw = "$jdk/bin/javaw.exe"
$common = '-Duser.home="' + $work + '" -Duser.language=en '
$probe = @('--inactive','--timeout-ms','23000','--startup-desktop',
           "$bin/InstalledWindowProbe.exe","$bin/ControllerTestHost.exe",
           '--observe-ms','3200','--restoration-snapshots')

& "$jdk/bin/javac.exe" -d $work "$PSScriptRoot/FrameProbe.java"
if ($LASTEXITCODE) { throw 'FrameProbe compilation failed' }
& cl.exe /LD /nologo /std:c++20 /EHsc /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN "/I$jdk/include" "/I$jdk/include/win32" "/Fo$work/FrameCheck.obj" "/Fe$work/FrameCheck.dll" "$PSScriptRoot/FrameCheck.cpp" user32.lib
if ($LASTEXITCODE) { throw 'FrameCheck compilation failed' }
$fixture = $common + '-cp "' + $work + '" FrameProbe "' + $work + '/FrameCheck.dll"'
if ($IndependentOnly) {
    $independent = $fixture + ' --independent'
    & "$bin/IsolatedDesktopRunner.exe" @probe independent $javaw $independent *> "$work/independent.log"
    if ($LASTEXITCODE -or !(Select-String -Path "$work/independent.log" -Pattern 'class=SunAwtFrame .*ownedAtShowNotification=1 .*adapter=301 .*originalLayoutReady=1') -or
        !(Select-String -Path "$work/peer.log" -Pattern '^checks=14 failed=0$') -or
        !(Select-String -Path "$work/peer.log" -Pattern '^PASS restore extension and peer menus at original indices$')) {
        throw "Check $work/independent.log and $work/peer.log"
    }
    Get-Content "$work/peer.log"
    return
}
& "$bin/IsolatedDesktopRunner.exe" @probe commands $javaw $fixture *> "$work/commands.log"
if ($LASTEXITCODE) { throw "Check $work/commands.log" }
$owned = @(Select-String -Path "$work/commands.log" -Pattern 'class=SunAwt(Frame|Dialog) .*ownedAtShowNotification=1 .*adapter=301 .*originalLayoutReady=1')
if ($owned.Count -ne 5 -or !(Select-String -Path "$work/peer.log" -Pattern '^checks=19 failed=0$')) {
    throw "Check $work/commands.log and $work/peer.log"
}
Copy-Item "$work/peer.log" "$work/commands-peer.log" -Force
Get-Content "$work/commands-peer.log"
$menus = $fixture + ' --menus'
& "$bin/IsolatedDesktopRunner.exe" @probe menus $javaw $menus *> "$work/menus.log"
if ($LASTEXITCODE -or !(Select-String -Path "$work/menus.log" -Pattern 'class=SunAwtFrame .*ownedAtShowNotification=1 .*adapter=301 .*originalLayoutReady=1') -or
    !(Select-String -Path "$work/peer.log" -Pattern '^checks=23 failed=0$') -or
    !(Select-String -Path "$work/peer.log" -Pattern '^PASS latest original popup restored$')) {
    throw "Check $work/menus.log and $work/peer.log"
}
Get-Content "$work/peer.log"
if ($JConsole) {
    $module = $common + '-m jdk.jconsole/sun.tools.jconsole.JConsole'
    & "$bin/IsolatedDesktopRunner.exe" @probe --layout-buttons "$work/installed" JConsole $javaw $module *> "$work/jconsole.log"
    if ($LASTEXITCODE -or !(Select-String -Path "$work/jconsole.log" -Pattern 'class=SunAwtFrame .*ownedAtShowNotification=1 .*adapter=301 .*originalLayoutReady=1')) {
        throw "Check $work/jconsole.log"
    }
    Select-String -Path "$work/jconsole.log" -Pattern 'class=SunAwtFrame .*eligible=1|restored=|exitedAfterClose='
}
