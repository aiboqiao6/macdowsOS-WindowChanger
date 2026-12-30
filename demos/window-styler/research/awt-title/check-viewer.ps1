# Run from an x64 MSVC developer shell. Only a generated local Applet is loaded.
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$JdkHome,
    [string]$OutputDirectory = "$PSScriptRoot/../../out/awt-viewer-$(Get-Date -Format yyyyMMdd-HHmmssfff)",
    [switch]$Menu
)
$ErrorActionPreference = 'Stop'
$jdk = (Resolve-Path $JdkHome).Path
$bin = (Resolve-Path "$BuildDirectory/Release").Path
$work = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
@'
public final class LocalPanel extends java.applet.Applet {
    public void init() { add(new java.awt.Button("Local")); }
}
'@ | Set-Content -LiteralPath "$work/LocalPanel.java" -Encoding ascii
'<html><body><applet code="LocalPanel.class" width="480" height="260"></applet></body></html>' |
    Set-Content -LiteralPath "$work/index.html" -Encoding ascii
& "$jdk/bin/javac.exe" -d $work "$work/LocalPanel.java"
if ($LASTEXITCODE) {throw 'LocalPanel compilation failed'}
$viewer = "$jdk/bin/appletviewer.exe"
$viewArgs = '"-J-Duser.home=' + $work + '" -J-Duser.language=en "' + $work + '\index.html"'
$options = @('--observe-ms','2300','--restoration-snapshots','--layout-buttons',"$work/tree",'--idle-sample-ms','1250')
if ($Menu) {
    $viewer = "$work/ViewerMenu.exe"
    & cl.exe /nologo /std:c++20 /EHsc /utf-8 "/Fo$work/ViewerMenu.obj" "/Fe$viewer" "$PSScriptRoot/ViewerMenu.cpp" user32.lib
    if ($LASTEXITCODE) {throw 'ViewerMenu compilation failed'}
    $viewArgs = '"' + $jdk + '" "' + $work + '"'
    # Keep the controller attached for the close action after the two-window
    # snapshot. This interval includes input and is not an idle measurement.
    $options = @('--observe-ms','2900','--restoration-snapshots','--idle-sample-ms','3000')
}
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 23000 --startup-desktop "$bin/InstalledWindowProbe.exe" `
    "$bin/ControllerTestHost.exe" @options viewer $viewer $viewArgs *> "$work/desktop.log"
$exitCode = $LASTEXITCODE
$windows = if ($Menu) {2} else {1}
$frames = @(Select-String "$work/desktop.log" -Pattern 'class=SunAwtFrame .*ownedAtShowNotification=1 .*adapter=301 .*originalLayoutReady=1')
if ($exitCode -or $frames.Count -ne $windows -or
    !(Select-String "$work/desktop.log" -Pattern "restored=1 aliveOwned=$windows")) { throw "Check $work/desktop.log" }
if ($Menu) {
    Get-Content "$work/input.log"
    if (!(Select-String "$work/input.log" -Pattern '^tag-destroyed main-ready=1$')) {throw "Check $work/input.log"}
}
Select-String "$work/desktop.log" -Pattern 'system-menu-layout|idle-sample|restored=|exitedAfterClose|child-exit='
