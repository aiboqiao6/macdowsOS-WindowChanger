[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(Mandatory,ParameterSetName='Run')][string]$Release,
    [Parameter(Mandatory,ParameterSetName='Read')][string]$EvidenceDirectory,
    [switch]$Viewer,
    [switch]$Outer
)
$ErrorActionPreference = 'Stop'
$run = $PSCmdlet.ParameterSetName -eq 'Run'
$prior = $env:MACDOWS_WINUI3_FIXTURE_DLL
try {
    if ($run) {
        $Release = (Resolve-Path -LiteralPath $Release).Path
        $files = @(Get-Content -LiteralPath "$Release/adapters.ini" |
            Where-Object { $_ -cmatch '^File=MacdowsWinUI3Inline-[a-f0-9]{12}\.dll$' })
        if ($files.Count -ne 1) { throw 'Expected one registered WinUI 3 adapter' }
        $env:MACDOWS_WINUI3_FIXTURE_DLL = (Resolve-Path -LiteralPath (Join-Path $Release $files[0].Substring(5))).Path
        $work = Join-Path (Split-Path (Split-Path $PSScriptRoot)) ('out/winui-insets-' + (Get-Date -Format yyyyMMdd-HHmmssfff))
        $EvidenceDirectory = (New-Item -ItemType Directory -Path $work).FullName
        Get-FileHash -LiteralPath $env:MACDOWS_WINUI3_FIXTURE_DLL,"$Release/WinUI3InlineTarget.exe" |
            Select-Object Path,Hash | ConvertTo-Json | Set-Content -LiteralPath "$EvidenceDirectory/binaries.json" -Encoding UTF8
    }
    $cases = if ($Outer) { 'outer' } elseif ($Viewer) { 'viewer' } else { 'split-live','split-return' }
    foreach ($case in $cases) {
        $folder = Join-Path $EvidenceDirectory $case
        if ($run) {
            $arguments = @('--inset-actions')
            if ($Outer) { $arguments += '--outer-title' }
            elseif ($Viewer) { $arguments += '--viewer-panel' }
            if ($case -eq 'split-return') { $arguments += '--inset-return' }
            Push-Location -LiteralPath (New-Item -ItemType Directory -Path $folder).FullName
            try {
                & "$Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop "$Release/WinUI3InlineTarget.exe" @arguments *> desktop.log
                if ($LASTEXITCODE) { throw "Fixture failed in $folder" }
            } finally { Pop-Location }
        }
        $log = @(Get-Content -LiteralPath "$folder/inset.log")
        $desktop = Get-Content -LiteralPath "$folder/desktop.log" -Raw
        $expected = if ($Outer) {
            @('lights precede the icon and nested viewer','nested actions and close veto',
              'nested editor retains selection in mirror','switch to search restores both viewer columns',
              'search and commands share the original title','overlay and deferred tip preserve lamp input',
              'search actions survive restyle','release search','release leaves original search layers intact',
              'partial search span stays native')
        } elseif ($Viewer) {
            @('spanning commands and editor retain client input',
              'viewer commands and close veto','mirrored viewer keeps selection and commands',
              'viewer returns without native flash','release viewer',
              'viewer original columns and editing restored','partial viewer span stays native')
        } elseif ($case -eq 'split-live') {
            @('independent back, open, account and close veto',
              'mirror and restyle preserve routes and input',
              'empty deferred action stack keeps the same strip',
              'synchronous frame replacement restores all four previous columns and drag span',
              'back and title share their original slot after the lights',
              'native caption restored while back and drag stay independent',
              'retired header restores original span and unsplit input cannot be claimed','inset lifecycle')
        } else {
            @('temporary title disable cancels the pending command',
              'restoring native controls preserves three actions and drag',
              'each business action still dispatches after release',
              'alternate host drag and original spanning layout return together','inset return')
        }
        if ($desktop -notmatch 'child-exit=0; timed-out=0; inactive=1' -or
            $log -cnotcontains 'attach=0 beforeShow=1 rightInset=0' -or $log[-1] -ne 'window closed' -or
            ($log -match '^(FAIL|stopped=|failed )')) { throw "Unverified run in $folder" }
        $samples = @($log -cmatch '^mounted step=')
        $columns = if ($Outer) { '[36]' } elseif ($Viewer) { '4' } else { '[56]' }
        if (!$samples.Count -or ($samples -cnotmatch " left=0 rtl=[01] columns=$columns captions=6 restores=0 routes=1 ")) {
            throw "Check left edge, original controls and action routing in $folder"
        }
        foreach ($name in $expected) {
            if ($log -cnotcontains "PASS $name") { throw "Missing $name in $folder" }
        }
        [pscustomobject]@{ Folder=$folder; Checks=@($log -cmatch '^PASS ').Count; Samples=$samples.Count }
    }
} finally { if ($run) { $env:MACDOWS_WINUI3_FIXTURE_DLL = $prior } }
