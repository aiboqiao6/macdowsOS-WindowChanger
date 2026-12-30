[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(Mandatory,ParameterSetName='Run')][string]$Release,
    [Parameter(ParameterSetName='Run')][switch]$NoBuild,
    [Parameter(Mandatory,ParameterSetName='Read')][string]$CheckDirectory
)
$ErrorActionPreference='Stop'
if ($PSCmdlet.ParameterSetName -eq 'Run') {
    $bin=(Resolve-Path -LiteralPath $Release).Path
    $runner=Join-Path $bin 'IsolatedDesktopRunner.exe'
    $root=Split-Path (Split-Path $PSScriptRoot)
    if (!$NoBuild) { & "$PSScriptRoot/check.ps1" -Runner $runner -SystemFrame -BuildOnly }
    $exe=(Resolve-Path -LiteralPath "$root/out/tauri-title/target/debug/title-grid-check.exe").Path
    $CheckDirectory=(New-Item -ItemType Directory -Path (Join-Path $root ('out/tauri-title/system-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff')))).FullName
    Write-Output $CheckDirectory
    $oldLog=$env:TITLE_GRID_CHECK_LOG
    $oldProfile=$env:WEBVIEW2_USER_DATA_FOLDER
    try {
        $env:TITLE_GRID_CHECK_LOG=Join-Path $CheckDirectory 'handoff.txt'
        $env:WEBVIEW2_USER_DATA_FOLDER=Join-Path $CheckDirectory 'profile'
        $argsProbe=@('--inactive','--timeout-ms','20500','--startup-desktop',
            "$bin/InstalledWindowProbe.exe","$bin/ControllerTestHost.exe",'--observe-ms','7800',
            '--restoration-snapshots','tauri-system',$exe,'--fixture')
        & $runner @argsProbe *> "$CheckDirectory/handoff.log"
        if ($LASTEXITCODE) { throw "Tauri system frame probe failed ($LASTEXITCODE)" }
    } finally {
        $env:TITLE_GRID_CHECK_LOG=$oldLog
        $env:WEBVIEW2_USER_DATA_FOLDER=$oldProfile
    }
}
$steps=Get-Content -LiteralPath "$CheckDirectory/handoff.txt"
$log=Get-Content -LiteralPath "$CheckDirectory/handoff.log"
if (($steps -match ' FAIL ') -or !($steps -match '^main PASS main .*inline=301 pending=0') -or
    !($steps -match '^dialog PASS owned .*inline=301 pending=0')) { throw 'Missing title handoff or close veto' }
if (!($steps -match '^main iconic custom style=[2367abef]') -or
    !($steps -match '^main iconic system style=[2367abef]') -or
    !($steps -match '^main system again .*inline=301 pending=0')) { throw 'Missing minimized decoration changes' }
if (!($steps -match '^main initial system .*WRY_WEBVIEW.*WRY_WEBVIEW') -or
    !($steps -match '^main original menu invoked .*inline=301 pending=0') -or
    !($steps -match '^main single view .*inline=301 pending=0')) { throw 'Missing multi-view or business action' }
foreach ($stage in 'main custom','main fullscreen','dialog child custom') {
    $expected = if ($stage -like 'main *') { '\[\d+\]' } else { '\[\]' }
    if (!($steps -match "^$stage .*menu=$expected .*inline=0 pending=2")) { throw "Native title remained during $stage" }
}
if ($PSCmdlet.ParameterSetName -eq 'Run' -or ($steps -match '^main queued custom ')) {
    foreach ($stage in 'main remove minimize','main queued native','dialog child returned native','dialog keyboard veto') {
        if (!($steps -match "^$stage .*inline=301 pending=0")) { throw "Missing native row at $stage" }
    }
    foreach ($stage in 'main queued custom','main custom fullscreen','main custom restored','dialog child returned custom') {
        if (!($steps -match "^$stage .*menu=\[\] .*inline=0 pending=2")) { throw "Retained native row at $stage" }
    }
}
$owned='^  class=Tauri Window .*eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=301 alive=1'
$row='^  system-menu-layout; known=1 .*originalsVisible=0 originalsEnabled=0 count='
if (@($log -match $owned).Count -ne 2 -or !($log -match ($row+'4 ')) -or !($log -match ($row+'2 ')) -or
    !($log -match '^  restored=2 aliveOwned=2$') -or !($log -match '^failures=0;') -or
    !($log -match '^isolated-desktop-end; child-exit=0; timed-out=0; inactive=1')) {
    throw 'Controller did not attach and restore both windows'
}
'PASS Tauri main, owned dialog, DOM and native title handoff, keyboard close veto and restore'
