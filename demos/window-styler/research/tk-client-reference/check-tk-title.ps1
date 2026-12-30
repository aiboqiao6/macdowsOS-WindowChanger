param(
    [string]$X64 = '..\..\out\title-layout-current-x64',
    [string]$HostDirectory,
    [string]$Output = 'out\tk-frame1',
    [string]$Python = 'python'
)
$ErrorActionPreference = 'Stop'
$callerHost = if ($HostDirectory) { (Resolve-Path -LiteralPath $HostDirectory).Path }
Push-Location (Join-Path $PSScriptRoot '..')
try {
    $runner = (Resolve-Path "$X64/Release/IsolatedDesktopRunner.exe").Path
    $lib = if ($callerHost) { $callerHost } else { (Resolve-Path "$X64/Release").Path }
    $src = if (Test-Path -LiteralPath "$lib/tk_title.py") { $lib } else { $PWD.Path }
    $py = (Get-Command $Python).Source
    $dir = (New-Item -ItemType Directory -Path $Output -Force).FullName
    foreach ($case in 'grid', 'pack', 'place', 'rebuild', 'transaction', 'inset', 'menubar', 'menu-key', 'idle-launch', 'idle-shell', 'installed') {
        $script = Join-Path $PSScriptRoot "tk-$case-title.py"
        $extra = @()
        if ($case -eq 'idle-shell') {
            $script = Join-Path $PSScriptRoot 'tk-idle-launch-title.py'
            $extra = @('--shell')
        }
        $log = Join-Path $dir "$case.log"
        & $runner --inactive --timeout-ms 14000 --startup-desktop $py -B $script $lib $dir $src @extra *> $log
        Get-Content -LiteralPath $log -Tail 4
        if ($LASTEXITCODE) { throw "Tk $case failed. See $log" }
    }
} finally {
    Pop-Location
}
