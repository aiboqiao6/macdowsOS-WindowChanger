[CmdletBinding()]
param(
    [string]$Build = (Join-Path $PSScriptRoot '../../../../out/title-layout-current-x64'),
    [string]$Site = "$env:APPDATA/uv/tools/astrbot/Lib/site-packages",
    [string]$Pythonw = "$env:APPDATA/uv/python/cpython-3.12.13-windows-x86_64-none/pythonw.exe"
)
$ErrorActionPreference = 'Stop'
$bin = (Resolve-Path -LiteralPath (Join-Path $Build Release)).Path
$sitePath = (Resolve-Path -LiteralPath $Site).Path
$exe = (Resolve-Path -LiteralPath $Pythonw).Path
$driver = Join-Path $PSScriptRoot 'pythonwin-editor.py'
$id = [guid]::NewGuid().ToString('N')
$key = "Software\WindowChanger-Test-$id"
$profileKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($key)
if ($profileKey) {
    $profileKey.Dispose()
    throw 'Isolated profile already exists'
}
$out = (New-Item -ItemType Directory -Path "$PSScriptRoot/../../out/pythonwin-mdi/$id" -Force).FullName
$oldOutput = $env:WC_EDITOR_OUTPUT
$oldSite = $env:WC_EDITOR_SITE
try {
    $env:WC_EDITOR_OUTPUT = $out
    $env:WC_EDITOR_SITE = $sitePath
    & "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 22000 --startup-desktop `
        "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --observe-ms 3450 `
        --restoration-snapshots --require-pre-show pyeditor $exe ('-I -S -B "' + $driver + '"') *> "$out/probe.log"
    if ($LASTEXITCODE -ne 0 -or
        !(Select-String -LiteralPath "$out/probe.log" -Pattern '^failures=0\b' -Quiet) -or
        !(Select-String -LiteralPath "$out/editor.log" -Pattern '^PASS stale close canceled, green merged, only blank document closed$' -Quiet)) {
        throw "Check Pythonwin logs in $out"
    }
    Write-Output $out
} finally {
    $env:WC_EDITOR_OUTPUT = $oldOutput
    $env:WC_EDITOR_SITE = $oldSite
    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($key, $false)
}
