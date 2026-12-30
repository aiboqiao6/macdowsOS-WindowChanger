param(
    [string] $Kit = 'out\wix-kit',
    [string] $Adapter,
    [string] $Runner = '..\..\out\title-layout-current-x64\Release\IsolatedDesktopRunner.exe'
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $locate = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $locate -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'MSVC required' }
    $init = Join-Path $vs 'VC\Auxiliary\Build\vcvars32.bat'
    $sdk = (Resolve-Path "$Kit\sdk").Path
    if (!(Test-Path "$Kit\themes\index.json")) {
        python -B "$PSScriptRoot\samples.py" "$Kit\themes"
        if ($LASTEXITCODE) {throw 'Failed to read theme resources'}
    }
    $files = @(Get-Content "$Kit\themes\index.json" -Encoding utf8 -Raw | ConvertFrom-Json | ForEach-Object {
        $theme = (Resolve-Path "$Kit\themes\$($_.sha256.Substring(0,12))\theme.xml").Path
        if ((Get-FileHash -LiteralPath $theme).Hash -ne $_.sha256) {throw 'Theme has changed'}
        $theme
    })
    $libs = 'user32.lib gdi32.lib msimg32.lib ole32.lib oleaut32.lib comctl32.lib shell32.lib shlwapi.lib gdiplus.lib advapi32.lib uuid.lib wininet.lib msi.lib version.lib'
    $build = "call `"$init`" >nul && cl.exe /nologo /utf-8 /std:c++20 /EHsc /MT /DUNICODE /D_UNICODE /I`"$sdk\inc`" /Fo`"$Kit\ThemeTitle.obj`" /Fe`"$Kit\ThemeTitle.exe`" research\burn-title\ThemeTitle.cpp /link `"$sdk\vs2017\lib\x86\dutil.lib`" $libs /SUBSYSTEM:CONSOLE"
    & cmd.exe /d /c $build
    if ($LASTEXITCODE) {throw 'Theme host build failed'}
    $log = if ($Adapter) { "$Kit\layout.log" } else { "$Kit\desktop.log" }
    $arguments = if ($Adapter) { @('--layout', (Resolve-Path $Adapter).Path) + $files } else { $files }
    & $Runner --inactive --timeout-ms 17000 --startup-desktop (Resolve-Path "$Kit\ThemeTitle.exe").Path @arguments *> $log
    $status = $LASTEXITCODE
    Get-Content $log
    if ($status) {throw "Incomplete theme coverage ($status)"}
} finally { Pop-Location }
