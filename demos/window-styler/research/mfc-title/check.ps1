param(
    [switch] $Group,
    [switch] $Tabs,
    [switch] $FloatingTabs,
    [switch] $Tasks,
    [switch] $Ribbon,
    [switch] $Mirror,
    [string] $Color,
    [string] $Manager,
    [string] $Editors,
    [Alias('Win32')][switch] $KeyMap32,
    [string] $KeyMap,
    [string] $Runtime,
    [string] $Split,
    [string] $Document,
    [string] $Kit = 'out\mfc-kit\sdk',
    [string] $Runner = '..\..\out\title-layout-current-x64\Release\IsolatedDesktopRunner.exe',
    [string] $Output = 'out\mfc-kit\pane1'
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    if (@($Tabs,$Group,$Tasks,$Ribbon,$FloatingTabs,$Color,$Manager,$Editors,$KeyMap,$Runtime,$Split,$Document | Where-Object { $_ }).Count -gt 1) { throw 'Choose one test mode' }
    $null = New-Item -ItemType Directory -Path $Output -Force
    $locate = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $locate -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'MSVC x64 build tools required' }
    $init = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    if ($KeyMap32 -and !$Color -and !$Manager -and !$KeyMap -and !$Editors -and !$Document -and !$Runtime) { throw 'Win32 requires KeyMap, Color, Manager, Editors, Runtime or Document' }
    $arch = if ($KeyMap32) { 'x86' } else { 'x64' }
    if ($KeyMap32) { $init = Join-Path $vs 'VC\Auxiliary\Build\vcvars32.bat' }
    $sdk = if ($Kit -and (Test-Path "$Kit\include\afxwin.h")) { "/I`"$Kit\include`"" } else { '' }
    $lib = if ($sdk) { "/LIBPATH:`"$Kit\lib\$arch`"" } else { '' }
    $target = if ($Manager -or $Color) { "Manager" } elseif ($Document) { "Document" } elseif ($Editors) { "Editors" } elseif ($KeyMap) { "KeyMap" } elseif ($Split) { "Split" } elseif ($Runtime) { "Runtime" } elseif ($Ribbon) { "Ribbon" } else { "Pane" }
    if ($Ribbon) { $lib += " oleacc.lib oleaut32.lib runtimeobject.lib comctl32.lib" }
    $resource = if ($Split -or $Document -or $Manager -or $Color) { "rc.exe /nologo /fo`"$Output\Split.res`" research\mfc-title\Split.rc && " } else { "" }
    if ($Split -or $Document -or $Manager -or $Color) { $lib += " `"$Output\Split.res`" comctl32.lib" }
    $build = "call `"$init`" >nul && ${resource}cl.exe /nologo /EHsc /utf-8 /std:c++17 /MD /D_AFXDLL /DUNICODE /D_UNICODE /DWIN32 /D_WINDOWS $sdk /Fo`"$Output\$target.obj`" /Fe`"$Output\$target.exe`" research\mfc-title\$target.cpp /link $lib /SUBSYSTEM:CONSOLE"
    & cmd.exe /d /c $build
    if ($LASTEXITCODE) { throw 'MFC host build failed' }
    $options = @()
    if ($Mirror -and !$Ribbon) { throw 'Mirror is an additional Ribbon mode' }
    if ($Color) { $options += (Resolve-Path -LiteralPath $Color).Path; $options += "--color" }
    if ($Manager) { $options += (Resolve-Path -LiteralPath $Manager).Path }
    if ($Document) { $options += (Resolve-Path -LiteralPath $Document).Path }
    if ($Split) { $options += (Resolve-Path -LiteralPath $Split).Path }
    if ($Editors) { $options += (Resolve-Path -LiteralPath $Editors).Path }
    if ($KeyMap) { $options += (Resolve-Path -LiteralPath $KeyMap).Path }
    if ($Runtime) { $options += (Resolve-Path -LiteralPath $Runtime).Path }
    if ($Mirror) { $options += '--mirror' }
    if ($Group) { $options += '--group' }
    if ($Tabs) { $options += '--tabs' }
    if ($FloatingTabs) { $options += '--floating-tabs' }
    if ($Tasks) { $options += '--tasks' }
    & $Runner --inactive --timeout-ms 12000 --startup-desktop (Resolve-Path "$Output\$target.exe").Path @options *> "$Output\desktop.log"
    $code = $LASTEXITCODE
    Get-Content "$Output\desktop.log"
    if ($code) { throw "Isolated desktop returned $code" }
} finally {
    Pop-Location
}
