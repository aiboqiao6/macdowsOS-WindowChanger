#Requires -Version 7.3
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Manifest,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidateSet('Debug','Release')][string]$Configuration='Release',
    [ValidateRange(100,30000)][int]$ObservationMilliseconds=5500
)

$ErrorActionPreference='Stop'
$PSNativeCommandArgumentPassing='Standard'
$PSNativeCommandUseErrorActionPreference=$false
$probe=(Resolve-Path -LiteralPath (Join-Path $BuildDirectory "$Configuration/InstalledWindowProbe.exe")).Path
$controller=(Resolve-Path -LiteralPath (Join-Path $BuildDirectory "$Configuration/ControllerTestHost.exe")).Path
$inputs=@(Get-Content -LiteralPath $Manifest -Raw|ConvertFrom-Json)
if (!$inputs.Count) { throw 'Supply at least one isolated application launch.' }
foreach ($app in $inputs) {
    if (!$app.Name -or !$app.Path -or !(Test-Path -LiteralPath $app.Path -PathType Leaf)) {
        throw 'Each manifest entry needs a name and existing executable path.'
    }
}
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Choose a new output directory to preserve prior evidence.' }
New-Item -ItemType Directory -Path $OutputDirectory|Out-Null

function State-Fields($sample) {
    $region=$sample.region
    $fields=[ordered]@{
        style=$sample.style; exStyle=$sample.exStyle; dpi=$sample.dpi
        outer=$sample.outer; client=$sample.client
        region=if ($region.exact -eq 1) { $region }
               elseif ($region.kind -eq 0 -and $region.lastError -eq 0) { 'No explicit region reported' }
    }
    foreach ($entry in $sample.dwm.GetEnumerator()) {
        $fields[$entry.Key]=if ($entry.Value[0] -ge 0) { $entry.Value[1] }
    }
    $fields
}

function Compare-State($reference, $observed) {
    foreach ($name in $reference.Keys) {
        if ($null -eq $reference[$name] -or $null -eq $observed[$name]) { continue }
        if ((ConvertTo-Json -Compress -Depth 6 -InputObject $reference[$name]) -cne
            (ConvertTo-Json -Compress -Depth 6 -InputObject $observed[$name])) { $name }
    }
}

function Read-WindowRun($log, $mode, $exitCode) {
    $lines=Get-Content -LiteralPath $log
    $prefix='restoration-snapshot '
    $samples=@($lines|Where-Object { $_.StartsWith($prefix) }|ForEach-Object {
        $_.Substring($prefix.Length)|ConvertFrom-Json -AsHashtable
    })
    $windows=[ordered]@{}
    $problems=@()
    $styled=$mode -eq 'styled'
    $commandReturned=[bool]($lines -match '^restoration-command received=1 error=0$')
    $normalExit=[bool]($lines -match '^  exitedAfterClose=1$')
    if (!$samples.Count) { $problems+='No eligible window snapshots' }
    if (!$commandReturned) { $problems+='Restore-all command did not return' }
    if (!$normalExit) { $problems+='Normal exit not observed' }
    if ($lines -notcontains 'desktop watcher ready=1') { $problems+='Default startup route unavailable' }
    foreach ($group in ($samples|Group-Object -Property { $_.ordinal })) {
        $order=$group.Group.phase -join ','
        if ($order -ne 'before,before-repeat,after,after-repeat' -or @($group.Group|Where-Object { $_.valid -ne 1 }).Count) {
            $problems+="Incomplete samples for window $($group.Name)"
            continue
        }
        $before,$beforeRepeat,$after,$afterRepeat=$group.Group
        $key=$before.classUnits -join '-'
        if ($windows.Contains($key)) {
            $problems+="Ambiguous cross-launch match for window $($group.Name)"
            continue
        }
        foreach ($sample in $group.Group) {
            if ($sample.hwnd -ne $before.hwnd -or $sample.pid -ne $before.pid -or $sample.tid -ne $before.tid -or
                ($sample.classUnits -join '-') -ne $key) {
                $problems+="Window identity changed during sampling for window $($group.Name)"
            }
            $expectedOwned=[int]($styled -and $sample.phase.StartsWith('before'))
            if ($sample.owned -ne $expectedOwned -or $sample.stylerProperties -ne $expectedOwned) {
                $problems+="Unexpected styling state in $($sample.phase) for window $($group.Name)"
            }
        }
        if ($styled -and !($lines -match "^  implementation-origin; pid=$($before.pid) verified=1(?: |$)")) {
            $problems+="Unverified style module origin for window $($group.Name)"
        }
        $beforeFields=State-Fields $before
        $afterFields=State-Fields $after
        # Repeat stability includes query failures and loss of observability.
        if ((ConvertTo-Json -Compress -Depth 6 $beforeFields) -cne (ConvertTo-Json -Compress -Depth 6 (State-Fields $beforeRepeat)) -or
            (ConvertTo-Json -Compress -Depth 6 $afterFields) -cne (ConvertTo-Json -Compress -Depth 6 (State-Fields $afterRepeat))) {
            $problems+="State changed between repeated samples for window $($group.Name)"
        }
        $windows[$key]=[ordered]@{ordinal=$before.ordinal;before=$beforeFields;after=$afterFields}
    }
    [ordered]@{
        mode=$mode; exitCode=$exitCode; log=(Split-Path $log -Leaf)
        normalExitObserved=$normalExit; restoreCommandReturned=$commandReturned
        problems=$problems; windows=$windows
    }
}

$records=@()
$ordinal=0
foreach ($app in $inputs) {
    $ordinal++
    $runs=foreach ($mode in 'baseline-a','styled','baseline-b') {
        $flag=if ($mode -eq 'styled') { '--require-pre-show' } else { '--observe-only' }
        $log=Join-Path $OutputDirectory ('application-{0:D2}-{1}.log' -f $ordinal,$mode)
        & $probe $controller --restoration-snapshots --observe-ms $ObservationMilliseconds $flag ([string]$app.Name) ([string]$app.Path) ([string]$app.Args) *> $log
        Read-WindowRun $log $mode $LASTEXITCODE
    }
    $baseline,$styled,$control=$runs
    $allKeys=@(($baseline.windows.Keys + $styled.windows.Keys + $control.windows.Keys)|Sort-Object -Unique)
    $windows=@(foreach ($key in $allKeys) {
        if (!$baseline.windows.Contains($key) -or !$styled.windows.Contains($key) -or !$control.windows.Contains($key)) {
            [ordered]@{classKey=$key; exhaustiveWindowMatch=$false; matchedObservedState=$false}
            continue
        }
        $original=$baseline.windows[$key].before
        $baselineStates=@($baseline.windows[$key].after,$control.windows[$key].before,$control.windows[$key].after)
        $before=$styled.windows[$key].before
        $restored=$styled.windows[$key].after
        $unavailable=@($original.Keys|Where-Object {
            $field=$_
            $null -eq $original[$field] -or $null -eq $before[$field] -or $null -eq $restored[$field] -or
            @($baselineStates|Where-Object { $null -eq $_[$field] }).Count
        })
        $unstable=@($baselineStates|ForEach-Object { Compare-State $original $_ }|Sort-Object -Unique)
        $changed=@(Compare-State $original $before)
        $remaining=@(Compare-State $original $restored)
        $restoredFields=@($changed|Where-Object { $_ -notin $unavailable -and $_ -notin $unstable -and $_ -notin $remaining })
        # Use the real managed state as a control for leaving its changes in place.
        # It must differ from the baseline even when ownership markers are ignored.
        $negativeControlRejected=$changed.Count -gt 0
        [ordered]@{
            classKey=$key; exhaustiveWindowMatch=$true; unavailableFields=$unavailable
            unstableBaselineFields=$unstable; fieldsChangedWhileStyled=$changed
            fieldsStillMismatched=$remaining; changedFieldsRestored=$restoredFields
            managedStateRejectedByComparison=$negativeControlRejected
            matchedObservedState=($negativeControlRejected -and $restoredFields.Count -gt 0 -and !$unstable.Count -and !$remaining.Count)
        }
    })
    $runProblems=@(foreach ($run in $runs) { foreach ($problem in $run.problems) { $problem } })
    $matched=$windows.Count -gt 0 -and !$runProblems.Count -and
             !@($windows|Where-Object { !$_.matchedObservedState }).Count
    $records += [ordered]@{
        name=$app.Name; executable=$app.Path; commandArguments=[string]$app.Args
        matchedObservedState=$matched; runs=$runs; windows=@($windows)
        fullStartupAccepted=$false
    }
    Write-Output ("{0}: observed restoration matched={1}; windows={2}" -f $app.Name,$matched,@($windows).Count)
}
[ordered]@{
    generatedAtUtc=[DateTime]::UtcNow.ToString('o')
    scope='Job-owned, eligible top-level windows that were observed on private desktops'
    observationMilliseconds=$ObservationMilliseconds
    probeSha256=(Get-FileHash -LiteralPath $probe).Hash.ToLowerInvariant()
    controllerSha256=(Get-FileHash -LiteralPath $controller).Hash.ToLowerInvariant()
    matchedObservedState=@($records|Where-Object { $_.matchedObservedState }).Count
    total=$records.Count; applicationStartupAccepted=$false; applications=$records
}|ConvertTo-Json -Depth 18|Set-Content -LiteralPath (Join-Path $OutputDirectory 'summary.json')
if (@($records|Where-Object { !$_.matchedObservedState }).Count) { exit 1 }
