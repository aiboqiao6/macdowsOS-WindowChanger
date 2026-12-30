#requires -Version 7.0
# Use a fresh PowerShell process. This test runs only the reviewed view in a separate desktop.
param(
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Output,
    [string]$ManagedRunner,
    [switch]$Three,
    [switch]$DiagnoseFallback
)
$ErrorActionPreference='Stop'
$mode=if ($Three) { '--compiled-three' } else { '--compiled-window' }
$expectedStages=if ($Three) { 8 } else { 5 }
$bin=(Resolve-Path "$Build/Release").Path
$runtime=Get-Content "$Build/runtime-Release.txt"
if ($runtime[0] -notlike 'MacdowsStyleHook32-*') { throw 'Expected a Win32 Release build.' }
$core=@($runtime -like 'MacdowsWpfCore-*.dll')
if ($core.Count -ne 1) { throw 'Expected exactly one WPF Core adapter.' }
$root=(New-Item -ItemType Directory -Path $Output).FullName
$dir=Join-Path ${env:ProgramFiles(x86)} 'Visual Studio/Shared/RemotedSimulator'
$view=Join-Path $dir 'VisualStudio.Remoted.Simulator.dll'
if ((Get-FileHash $view).Hash -ne 'D686A5E62BC23EF7E1078150C7A5F45EFC1A43EE43F435B2A24DADF24BDF6853' -or
    (Get-FileHash "$dir/Microsoft.Simulator.Core.dll").Hash -ne '334791AEF5B31B200F80F5A75AFEA801CDEB426756101E5BA13B3DB9AE665B58') {
    throw 'Review the installed window and dependencies before testing this version.'
}
& dotnet build "$PSScriptRoot/CompiledTitle.csproj" -c Release -r win-x86 --no-self-contained --artifacts-path "$root/build" -o "$root/host" *> "$root/build.log"
if ($LASTEXITCODE) { throw "Build failed in $root" }
$target="$root/host/CompiledTitle.exe"
$profileRoot=(New-Item -ItemType Directory -Path "$root/profile").FullName
$paths=@{WC_COMPILED_TEST=$root;USERPROFILE=$profileRoot;APPDATA="$profileRoot/AppData/Roaming";
    LOCALAPPDATA="$profileRoot/AppData/Local";TEMP="$profileRoot/AppData/Local/Temp";TMP="$profileRoot/AppData/Local/Temp"}
$saved=@{}
try {
    foreach ($key in $paths.Keys) {
        $saved[$key]=[Environment]::GetEnvironmentVariable($key,'Process')
        [void](New-Item -ItemType Directory -Path $paths[$key] -Force)
        [Environment]::SetEnvironmentVariable($key,$paths[$key],'Process')
    }
    if ($ManagedRunner) {
        & $ManagedRunner --inactive --timeout-ms 12000 --startup-desktop $target --managed "$bin/$($core[0])" $mode *> "$root/desktop.log"
    } else {
        $options=@()
        if ($DiagnoseFallback) { $options+='--diagnose-fallback' }
        & "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" @options --require-layout-paint --observe-ms 4500 WPF $target $mode *> "$root/desktop.log"
    }
    $result=$LASTEXITCODE
} finally {
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key],'Process') }
}
$desktop=Get-Content "$root/desktop.log"
$viewLog=Get-Content "$root/window.log"
$viewLog
if ($result -or ($viewLog -match '^(FAIL|ERROR)') -or
    !($viewLog -match '^finished failures=0 clicks=1 vetoes=1$') -or
    !($viewLog -match '^PASS original exposures=0 light disappearances=0') -or
    @($viewLog -match '^stage=\w+ ready=True clientHit=1 left=0 .*original=Collapsed/False/False').Count -ne $expectedStages) {
    throw "Window checks failed in $root"
}
if ($ManagedRunner) {
    if (!($viewLog -match '^PASS managed detach acknowledged') -or
        !($desktop -match 'child-exit=0; timed-out=0; inactive=1')) { throw "Managed test failed in $root" }
} elseif (!($desktop -match '^desktop watcher ready=1') -or
    !($desktop -match 'eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 ownedAfterStartup=1 adapter=258 .*moduleOriginVerified=1 .*originalLayoutReady=1') -or
    !($desktop -match 'restored=1 aliveOwned=1') -or !($desktop -match 'exitedAfterClose=1') -or
    !($desktop -match '^failures=0;')) { throw "Startup checks failed in $root" }
