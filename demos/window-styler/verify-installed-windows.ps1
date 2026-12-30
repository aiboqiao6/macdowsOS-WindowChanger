#Requires -Version 7.3
param(
    [Parameter(Mandatory=$true)][string]$BuildDirectory,
    [Parameter(Mandatory=$true)][string]$Manifest,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [ValidateSet('Debug','Release')][string]$Configuration='Release',
    [ValidateRange(100,30000)][int]$ObservationMilliseconds=5500,
    [switch]$ProfileWaits
)
$ErrorActionPreference='Stop'
$PSNativeCommandArgumentPassing='Standard'
$PSNativeCommandUseErrorActionPreference=$false
$probe=Join-Path $BuildDirectory "$Configuration/InstalledWindowProbe.exe"
$controller=Join-Path $BuildDirectory "$Configuration/ControllerTestHost.exe"
if (!(Test-Path -LiteralPath $probe) -or !(Test-Path -LiteralPath $controller)) { throw 'Build the probe and test host first.' }
$inputs=@(Get-Content -LiteralPath $Manifest -Raw | ConvertFrom-Json)
if (!$inputs.Count) { throw 'The manifest must contain caller-selected executable paths and isolated arguments.' }
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$records=@()
foreach($inputApp in $inputs) {
    if (!$inputApp.Name -or !$inputApp.Path -or !(Test-Path -LiteralPath $inputApp.Path -PathType Leaf)) { throw 'Each manifest entry needs a name and existing executable path.' }
    $ordinal=$records.Count+1
    $log=Join-Path $OutputDirectory ("application-{0:D2}.log" -f $ordinal)
    # The executable launches only job-owned descendants on a private desktop.
    # Failed default registration remains a failure even when fallback is sampled.
    $launchOptions = @()
    if ($inputApp.NewConsole -eq $true) { $launchOptions += '--new-console' }
    if ($ProfileWaits) { $launchOptions += '--profile-waits' }
    & $probe $controller --require-pre-show --diagnose-fallback @launchOptions --observe-ms $ObservationMilliseconds ([string]$inputApp.Name) ([string]$inputApp.Path) ([string]$inputApp.Args) *> $log
    $result=$LASTEXITCODE
    $lines=@(Get-Content -LiteralPath $log)
    $windows=@($lines | Where-Object { $_ -match '^  class=' })
    $eligible=@($windows | Where-Object { $_ -match ' eligible=1(?: |$)' })
    $rendered=@($eligible | Where-Object { $_ -match ' rendererReady=1(?: |$)' })
    $records += [pscustomobject]@{
        name=$inputApp.Name; executable=$inputApp.Path; newConsole=($inputApp.NewConsole -eq $true); exitCode=$result; log=(Split-Path $log -Leaf)
        productVersion=(Get-Item -LiteralPath $inputApp.Path).VersionInfo.ProductVersion
        executableSha256=(Get-FileHash -LiteralPath $inputApp.Path -Algorithm SHA256).Hash.ToLowerInvariant()
        defaultStartupReady=[bool]($lines -match '^desktop watcher ready=1$')
        observedWindows=$windows.Count; eligibleWindows=$eligible.Count; rendererReadyWindows=$rendered.Count
        metadataCheckPassed=($result -eq 0 -and $eligible.Count -gt 0 -and $rendered.Count -eq $eligible.Count)
        observedWindowMetadataOnly=$true; applicationStartupAccepted=$false; startupCompletionVerified=$false
        normalExitObserved=[bool]($lines -match '^  exitedAfterClose=1$')
        startupPixelAccepted=$false
    }
    Write-Output ("{0}: exit={1}; eligible={2}; rendererReady={3}" -f $inputApp.Name,$result,$eligible.Count,$rendered.Count)
}
$summary=[ordered]@{
    generatedAtUtc=[DateTime]::UtcNow.ToString('o'); status='in_progress'; completionAllowed=$false
    scope='Caller-selected job-owned process trees on private desktops; default controller startup route'
    softwareSpecificAdaptersUsed=$false; debuggerUsed=$false; compositorFramesVerified=$false
    startupCompletionVerified=$false; applicationStartupAccepted=$false
    metadataScope='Only the observed eligible HWNDs; this may include a splash without any main window'
    allInstalledSoftwareCovered=$false; zeroStyleTransitionsThroughoutStartup=$false
    probeSha256=(Get-FileHash -LiteralPath $probe -Algorithm SHA256).Hash.ToLowerInvariant()
    controllerSha256=(Get-FileHash -LiteralPath $controller -Algorithm SHA256).Hash.ToLowerInvariant()
    observationMilliseconds=$ObservationMilliseconds
    metadataPassed=@($records | Where-Object metadataCheckPassed).Count; total=$records.Count; applications=$records
}
$summary | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'summary.json') -Encoding UTF8
# Metadata success deliberately cannot satisfy compositor startup acceptance.
if (@($records | Where-Object { !$_.metadataCheckPassed }).Count) { exit 1 }
