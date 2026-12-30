param([string]$Jdk = $env:JAVA_HOME, [switch]$Test, [switch]$WindowPress, [string]$CMake = "cmake")
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$kit=Join-Path $root 'out/swing-kit'
if (!$Jdk) { $Jdk=(Get-ItemProperty -Path 'HKLM:\SOFTWARE\JavaSoft\JDK\21*' -ErrorAction SilentlyContinue | Sort-Object { [version]$_.PSChildName } -Descending | Select-Object -First 1).JavaHome }
$compiler=if ($Jdk) { Join-Path $Jdk 'bin/javac.exe' } else { (Get-Command javac.exe).Source }
$archiver=if ($Jdk) { Join-Path $Jdk 'bin/jar.exe' } else { (Get-Command jar.exe).Source }
$pressHash = $null
if ($WindowPress) {
    if (!$Jdk) { throw 'Specify the Windows x64 JDK with -Jdk or JAVA_HOME.' }
    $nativeBuild = Join-Path $kit 'window-press-x64'
    & $CMake -S $PSScriptRoot -B $nativeBuild -A x64 "-DJDK_HOME:PATH=$Jdk"
    if ($LASTEXITCODE) { throw 'Configuration failed for SwingWindowPress64' }
    & $CMake --build $nativeBuild --config Release --target SwingWindowPress64
    if ($LASTEXITCODE) { throw 'Compilation failed for SwingWindowPress64' }
    $dll = Join-Path $kit 'SwingWindowPress64.dll'
    Copy-Item -LiteralPath "$nativeBuild/Release/SwingWindowPress64.dll" -Destination $dll -Force
    $pressHash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
}
function New-TitleJar([string]$Name, [string]$Entry, [string[]]$Source) {
    $build=Join-Path $kit ([guid]::NewGuid().ToString('N'))
    [void](New-Item -ItemType Directory -Path $build -Force)
    $classes=Join-Path $build 'classes'
    # One agent for the installed 8, 17 and 21 VMs. The modular test hosts require 17.
    $release = if ($Name -eq 'SwingCheck') { 17 } else { 8 }
    & $compiler --release $release -encoding utf8 -cp "$kit/SwingTitle.jar" -d $classes @Source
    if ($LASTEXITCODE) {throw "Compilation failed for $Name"}
    "Premain-Class: $Entry" | Set-Content "$build/manifest.mf" -Encoding ascii
    if ($Name -eq 'SwingTitle' -and $pressHash) {
        "Window-Press-SHA256: $pressHash" | Add-Content "$build/manifest.mf" -Encoding ascii
    }
    & $archiver --create --date=2026-01-01T00:00:00Z --file "$kit/$Name.jar" --manifest "$build/manifest.mf" -C $classes .
    if ($LASTEXITCODE) {throw "Archiving failed for $Name"}
}
New-TitleJar SwingTitle org.macdows.title.SwingTitle @("$PSScriptRoot/SwingTitle.java","$PSScriptRoot/MetalRootTitle.java","$PSScriptRoot/WindowPress.java")
if ($Test) {New-TitleJar SwingCheck SwingCheck @("$root/research/swing-title/SwingCheck.java","$root/research/swing-title/MetalRootCheck.java","$root/research/swing-title/WindowPressCheck.java","$root/research/swing-title/EditPadCheck.java","$root/research/swing-title/JConsoleDialogCheck.java")}
if ($Test) {New-TitleJar LegacySwingCheck LegacySwingCheck @("$root/research/swing-title/LegacySwingCheck.java","$root/research/swing-title/WindowPressCheck.java")}
