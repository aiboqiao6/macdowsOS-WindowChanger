# Create explicit local launchers next to a verified, extracted runtime.
# This script never opens the applications or changes the original shell links.
[CmdletBinding()]
param(
    [string]$Release = $PSScriptRoot,
    [string]$Repository = $PWD.Path,
    [string]$GitRoot = "$env:ProgramFiles\Git",
    [string]$PythonRoot = "$env:ProgramFiles\Python313",
    [string]$Workbench = "$env:ProgramFiles\Microsoft VS Code\Code.exe",
    [string]$Node = "$env:ProgramFiles\nodejs\node.exe",
    [string]$Flow,
    [string]$Miao,
    [string]$IconHost,
    [string]$VueHost,
    [string[]]$JavaHomes = @(),
    [string[]]$QtPrograms = @()
)
$ErrorActionPreference='Stop'
$Release = (Resolve-Path -LiteralPath $Release).Path
$binary = Join-Path $Release 'WindowChanger'
$kit = Join-Path $binary 'host'
$manifest = Get-Content -LiteralPath (Join-Path $binary 'runtime-manifest.json') -Raw -Encoding utf8 | ConvertFrom-Json
$shell = New-Object -ComObject WScript.Shell
function Test-HostPayload([string[]]$Names) {
    foreach ($name in $Names) {
        $file = Join-Path $kit $name
        $record = @($manifest.files | Where-Object path -eq "host/$name")
        if ($record.Count -ne 1 -or !(Test-Path -LiteralPath $file -PathType Leaf) -or
            (Get-FileHash -LiteralPath $file).Hash -ne $record[0].sha256) {throw "Check host payload $name"}
    }
    return $true
}
function New-LocalEntry([string]$Label,[string]$Program,[string]$Parameters,[string]$Working,[string]$Icon,[int]$Style=1) {
    if (!$Program -or !(Test-Path -LiteralPath $Program -PathType Leaf)) {Write-Warning "Missing $Label";return}
    if (!(Test-Path -LiteralPath $Working -PathType Container)) {throw "Missing working directory for $Label"}
    $target = (Resolve-Path -LiteralPath $Program).Path
    $directory = (Resolve-Path -LiteralPath $Working).Path
    $name = "$Label - WindowChanger.lnk"
    $path = Join-Path $Release $name
    # Preserve existing entry paths when working with an older installation.
    if (!(Test-Path -LiteralPath $path)) {
        $links = Join-Path $Release 'Shortcuts'
        [void][IO.Directory]::CreateDirectory($links)
        $path = Join-Path $links $name
    }
    $existing = Test-Path -LiteralPath $path
    $entry = $shell.CreateShortcut($path)
    if (!$existing) {
        $entry.TargetPath=$target
        $entry.Arguments=$Parameters
        $entry.WorkingDirectory=$directory
        $entry.WindowStyle=$Style
        if ($Icon -and (Test-Path -LiteralPath $Icon -PathType Leaf)) {$entry.IconLocation="$Icon,0"}
        $entry.Save()
        $entry=$shell.CreateShortcut($path)
    }
    if ($entry.TargetPath -ne $target -or $entry.Arguments -cne $Parameters -or
        $entry.WorkingDirectory -ne $directory -or $entry.WindowStyle -ne $Style) {
        throw "Shortcut mismatch (no overwrite): $path"
    }
    "PASS $Label $($entry.TargetPath) | $($entry.Arguments) | $directory"
}
if (Test-Path -LiteralPath "$GitRoot\mingw64\bin\wish86.exe") {
    $mingw="$GitRoot\mingw64"
    $wish="$mingw\bin\wish86.exe"
    $null=Test-HostPayload @('wish_with_titles.tcl','tk_caption.tcl','WindowCaptionHost64.dll','WindowCaptionHost32.dll')
    foreach ($launch in @('libexec\git-core\git-gui','bin\gitk')) {
        $scriptFile="$mingw\$launch"
        if (!(Test-Path -LiteralPath $scriptFile -PathType Leaf)) {continue}
        $cli='"'+$kit+'\wish_with_titles.tcl" "'+$scriptFile+'"'
        if ($launch -eq 'bin\gitk') {
            New-LocalEntry 'gitk' $wish $cli $Repository ''
        } else {
            New-LocalEntry 'Git GUI' $wish $cli $env:USERPROFILE "$mingw\share\git-gui\lib\git-gui.ico"
        }
    }
}
if (Test-Path -LiteralPath "$PythonRoot\Lib\idlelib\pyshell.py") {
    $null=Test-HostPayload @('idle_with_titles.pyw','tk_title.py','tk_caption.tcl','WindowCaptionHost64.dll','WindowCaptionHost32.dll')
    $cli='-B "'+$kit+'\idle_with_titles.pyw"'
    $icon="$PythonRoot\Lib\idlelib\Icons\idle.ico"
    New-LocalEntry 'IDLE' "$PythonRoot\pythonw.exe" $cli $env:USERPROFILE $icon
    New-LocalEntry 'IDLE Editor' "$PythonRoot\pythonw.exe" ($cli+' -e') $env:USERPROFILE $icon
}
if (Test-Path -LiteralPath $Workbench -PathType Leaf) {
    $null=Test-HostPayload @('electron-workbench.mjs','electron-split.mjs')
    $cli='"'+$kit+'\electron-workbench.mjs" --native "'+$Workbench+'"'
    New-LocalEntry 'VS Code' $Node $cli $env:USERPROFILE $Workbench 7
}
if (!$Flow) {$Flow=Join-Path (Split-Path $Release) 'OpenCode-WindowChanger\OpenCode-WindowChanger.exe'}
if (Test-Path -LiteralPath $Flow -PathType Leaf) {
    New-LocalEntry 'OpenCode' $Flow '' (Split-Path $Flow) $Flow
}
if ($Miao) {
    New-LocalEntry 'DWMBlurGlass' $Miao '' (Split-Path $Miao) $Miao
}
# Use only the local layout compiled from the audited source, when explicitly present.
$layout = Join-Path $Release 'LocalLayout\netgen.wms'
$player = "${env:ProgramFiles(x86)}\Windows Media Player\wmplayer.exe"
if ((Test-Path -LiteralPath $layout -PathType Leaf) -and (Test-Path -LiteralPath $player -PathType Leaf)) {
    $null=Test-HostPayload @('New-WmsLayout.ps1','wms-inline.cs')
    New-LocalEntry 'WMS Layout' $player ('/layout:"'+$layout+'"') (Split-Path $layout) $player
}

if ($VueHost) {
    $null=Test-HostPayload @('electron-vue-captions.mjs','electron-vue-package.mjs','caption-activation.mjs')
    $dir=Split-Path $VueHost
    if (!(Test-Path -LiteralPath (Join-Path $dir 'resources\app\package.json') -PathType Leaf)) {
        throw 'Expected an unpacked renderer package'
    }
    New-LocalEntry 'Electron Vue Font' $VueHost '' $dir $VueHost
}
if ($IconHost) {
    $null=Test-HostPayload @('electron-icon-package.mjs','electron-icon-rows.mjs','caption-activation.mjs')
    if (!(Test-Path -LiteralPath (Join-Path (Split-Path $IconHost) 'resources\app.asar') -PathType Leaf)) {
        throw 'Side build lacks its ASAR'
    }
    New-LocalEntry 'Electron Icon Rows' $IconHost '' (Split-Path $IconHost) $IconHost
}
foreach ($homeDir in ($JavaHomes | Sort-Object -Unique)) {
    $java=Join-Path $homeDir 'bin\jconsole.exe'
    if (!(Test-Path -LiteralPath $java -PathType Leaf)) { continue }
    $null=Test-HostPayload @('SwingTitle.jar','SwingWindowPress64.dll')
    $name=Split-Path $homeDir -Leaf
    New-LocalEntry "JConsole $name" $java ('"-J-javaagent:'+$kit+'\SwingTitle.jar=native-frame"') $env:USERPROFILE $java
}

foreach ($program in ($QtPrograms | Sort-Object -Unique)) {
    $exe=(Resolve-Path -LiteralPath $program).Path
    $launcher=Join-Path $kit 'QtHost.exe'
    if (Test-Path -LiteralPath $launcher) {
        $null=Test-HostPayload @('QtHost.exe')
    } else {
        $launcher=Join-Path $Release 'QtHost.exe'
    }
    $probe=Start-Process -FilePath $launcher -ArgumentList ('--check "'+$exe+'"') -WindowStyle Hidden -PassThru -Wait
    if ($probe.ExitCode -ne 0) {throw "Unsupported Qt Widgets program $exe"}
    $bin=Split-Path $exe
    $variant=Split-Path (Split-Path $bin) -Leaf
    $label=[IO.Path]::GetFileNameWithoutExtension($exe)
    New-LocalEntry "$label $variant" $launcher ('"'+$exe+'"') $bin $exe
}
