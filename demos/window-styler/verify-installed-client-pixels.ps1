#Requires -Version 7.3
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$InputFile,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidateRange(100,15000)][int]$ObservationMilliseconds = 4000,
    [switch]$RestoredPixels
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandArgumentPassing = 'Standard'
$PSNativeCommandUseErrorActionPreference = $false
$release = (Resolve-Path -LiteralPath $BuildDirectory).Path
$runner = Join-Path $release 'IsolatedDesktopRunner.exe'
$probe = Join-Path $release 'InstalledWindowProbe.exe'
$controller = Join-Path $release 'ControllerTestHost.exe'
foreach ($program in $runner,$probe,$controller) {
    if (!(Test-Path -LiteralPath $program -PathType Leaf)) { throw "Build output missing $program" }
}
$inputs = @(Get-Content -LiteralPath $InputFile -Raw | ConvertFrom-Json)
if (!$inputs.Count) { throw 'Supply at least one application' }
foreach ($app in $inputs) {
    if (!$app.Name -or !$app.Path -or !(Test-Path -LiteralPath $app.Path -PathType Leaf)) {
        throw 'Each manifest entry needs a name and an existing executable'
    }
}
if (Test-Path -LiteralPath $OutputDirectory) { throw "Preserve existing evidence in $OutputDirectory" }
$directory = New-Item -ItemType Directory -Path $OutputDirectory

function Test-VisibleCropOrigin($frame) {
    if ($null -eq $frame.captureOrigin) { return $true }
    return ($frame.bounds.Count -eq 4 -and $frame.captureOrigin.Count -eq 2 -and
        $frame.captureOrigin[0] -eq [Math]::Max(0,$frame.bounds[0]) -and
        $frame.captureOrigin[1] -eq [Math]::Max(0,$frame.bounds[1]) -and
        $frame.captureOrigin[0]+200 -le $frame.bounds[2] -and
        $frame.captureOrigin[1]+160 -le $frame.bounds[3])
}

function Read-Capture($capture) {
    $summary = Join-Path $capture 'caption-pixels.json'
    $ledger = Join-Path $capture 'caption-frames.jsonl'
    $pixels = Join-Path $capture 'client-patches.bgr'
    if (!(Test-Path -LiteralPath $summary) -or !(Test-Path -LiteralPath $ledger) -or
        !(Test-Path -LiteralPath $pixels)) { return @{problem='Missing capture evidence'} }
    $proof = Get-Content -LiteralPath $summary -Raw | ConvertFrom-Json
    $frames = @(Get-Content -LiteralPath $ledger | ForEach-Object { $_ | ConvertFrom-Json })
    $bytes = [IO.File]::ReadAllBytes($pixels)
    $patchBytes = [int]$proof.clientPatchBytes
    $patchFrames = @($frames | Where-Object { $null -ne $_.clientPixelOffset })
    $windowFrames = @($frames | Where-Object { $_.frame -in 2,3 })
    $windowIds = @($windowFrames | ForEach-Object { "$($_.pid)/$($_.hwnd)" } | Sort-Object -Unique)
    $result = [ordered]@{proof=$proof; patchedFrames=$patchFrames.Count; stable=$false; problem=$null}
    if (!$proof.clientPixelFileWritten -or $proof.clientPixelFormat -ne 'BGR24' -or $patchBytes -le 0 -or
        $frames.Count -ne $proof.sampleCount -or $patchFrames.Count -ne $proof.clientPixelSamples -or
        $bytes.Length -ne $patchBytes * $patchFrames.Count) {
        $result.problem = 'Invalid raw bytes or frame ledger'
        return $result
    }
    for ($index=0; $index -lt $patchFrames.Count; $index++) {
        $frame = $patchFrames[$index]
        $rect = $frame.clientPatch
        if ($frame.clientPixelOffset -ne $index*$patchBytes -or $rect.Count -ne 4 -or
            ($rect[2]-$rect[0]) -notin 64,128 -or $rect[3]-$rect[1] -ne 56 -or $patchBytes -ne ($rect[2]-$rect[0])*56*3 -or
            !(Test-VisibleCropOrigin $frame)) {
            $result.problem = 'Invalid patch coordinates or byte offset'
            return $result
        }
    }
    if ($windowIds.Count -ne 1 -or $windowIds[0] -notmatch '^[1-9][0-9]*/[1-9][0-9]*$' -or $proof.multipleRoots -or $proof.disappeared -or
        $windowFrames.Count -lt 2 -or $null -eq $windowFrames[-1].clientPixelOffset -or
        $null -eq $windowFrames[-2].clientPixelOffset) {
        $result.problem = 'No repeated attributed final patch for a single observed window'
        return $result
    }
    $last,$prior = $windowFrames[-1],$windowFrames[-2]
    if ($last.presentedQpc -le $prior.presentedQpc -or $last.dpi -ne $prior.dpi -or !$last.dpi -or
        ($last.clientPatch -join ',') -ne ($prior.clientPatch -join ',')) {
        $result.problem = 'Final patch geometry or presentation timestamps changed'
        return $result
    }
    $finalPixels = [byte[]]::new($patchBytes)
    [Array]::Copy($bytes,[int]$last.clientPixelOffset,$finalPixels,0,$patchBytes)
    $priorPixels = [byte[]]::new($patchBytes)
    [Array]::Copy($bytes,[int]$prior.clientPixelOffset,$priorPixels,0,$patchBytes)
    $lastHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($finalPixels))
    $priorHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($priorPixels))
    $diverse = $false
    for ($i=3; $i -lt $patchBytes; $i+=3) {
        if ($finalPixels[$i] -ne $finalPixels[0] -or $finalPixels[$i+1] -ne $finalPixels[1] -or
            $finalPixels[$i+2] -ne $finalPixels[2]) { $diverse = $true; break }
    }
    $result.stable = $lastHash -eq $priorHash -and $diverse
    $result.pid = $last.pid
    $result.hwnd = $last.hwnd
    $result.patch = $last.clientPatch
    $result.dpi = $last.dpi
    $result.finalSha256 = $lastHash
    $result.previousSha256 = $priorHash
    $result.presentedQpc = @($prior.presentedQpc,$last.presentedQpc)
    if (!$result.stable) { $result.problem = 'Final samples differ or show a uniform color' }
    $result
}

function Read-RestoredCrop($capture) {
    $summary = Join-Path $capture 'restored-crop.json'
    $ledger = Join-Path $capture 'restored-crop-frames.jsonl'
    $pixels = Join-Path $capture 'restored-crops.bgr'
    if (!(Test-Path -LiteralPath $summary) -or !(Test-Path -LiteralPath $ledger) -or
        !(Test-Path -LiteralPath $pixels)) { return @{stable=$false;problem='Missing post-restoration capture'} }
    $proof = Get-Content -LiteralPath $summary -Raw | ConvertFrom-Json
    $frames = @(Get-Content -LiteralPath $ledger | ForEach-Object { $_ | ConvertFrom-Json })
    $bytes = [IO.File]::ReadAllBytes($pixels)
    $cropBytes = 200*160*3
    $result = [ordered]@{stable=$false;proof=$proof;problem=$null}
    if (!$proof.filesWritten -or $proof.format -ne 'BGR24' -or $proof.width -ne 200 -or $proof.height -ne 160 -or
        $frames.Count -ne $proof.retained -or $bytes.Length -ne $frames.Count*$cropBytes) {
        $result.problem = 'Invalid restored crop file or frame ledger'
        return $result
    }
    if ($null -ne $proof.expectedWindows -and $proof.expectedWindows -ne 1) {
        $result.problem = 'Cross-launch pixel comparison requires one expected window per run'
        return $result
    }
    $previousQpc = $proof.phaseStartQpc
    for ($i=0; $i -lt $frames.Count; $i++) {
        $frame = $frames[$i]
        if ($frame.offset -ne $i*$cropBytes -or $frame.presentedQpc -le $previousQpc -or
            !$frame.window -or !$frame.pid -or !$frame.thread -or !$frame.dpi -or
            $frame.bounds.Count -ne 4 -or $frame.clientPatch.Count -ne 4 -or
            $frame.bounds[2]-$frame.bounds[0] -lt 200 -or $frame.bounds[3]-$frame.bounds[1] -lt 160 -or
            $frame.clientPatch[2]-$frame.clientPatch[0] -ne 128 -or $frame.clientPatch[3]-$frame.clientPatch[1] -ne 56) {
            $result.problem = 'Invalid post-restoration frame identity, geometry or timestamp'
            return $result
        }
        if (!(Test-VisibleCropOrigin $frame)) {
            $result.problem = 'Restored capture origin is outside the visible window'
            return $result
        }
        $previousQpc = $frame.presentedQpc
    }
    if ($frames.Count -lt 2 -or $proof.unavailable -or $proof.sampleLimitReached) {
        $result.problem = 'Insufficient complete post-restoration samples'
        return $result
    }
    $last = $frames[-1]
    $result.finalWindow = $last
    $identityOf = {
        param($frame)
        @($frame.window, $frame.pid, $frame.thread, $frame.dpi, ($frame.bounds -join ','),
          ($frame.captureOrigin -join ','), ($frame.clientPatch -join ',')) -join '/'
    }
    $identity = & $identityOf $last
    if ((& $identityOf $frames[-2]) -ne $identity) {
        $result.problem = 'Restored window identity or geometry changed across final samples'
        return $result
    }
    $slot = [byte[]]::new($cropBytes)
    $unmatched = 0
    $hashes = @(foreach ($frame in $frames) {
        if ((& $identityOf $frame) -ne $identity) {
            $unmatched++
            continue
        }
        [Array]::Copy($bytes,[int]$frame.offset,$slot,0,$cropBytes)
        [pscustomobject]@{
            presentedQpc = $frame.presentedQpc
            sha256 = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($slot))
        }
    })
    $result.finalSha256 = $hashes[-1].sha256
    $result.priorSha256 = $hashes[-2].sha256
    $result.stable = $result.priorSha256 -eq $result.finalSha256
    $result.framesOutsideFinalLayout = $unmatched
    $result.framesDifferingFromFinal = @($hashes | Where-Object { $_.sha256 -ne $result.finalSha256 })
    if (!$result.stable) { $result.problem = 'Restored crop pixels changed across final samples' }
    $result
}

$results = @()
$ordinal = 0
foreach ($app in $inputs) {
    $ordinal++
    $runs = @(foreach ($mode in 'baseline-a','styled','baseline-b') {
        $stem = 'application-{0:D2}-{1}' -f $ordinal,$mode
        $capture = Join-Path $directory.FullName $stem
        $log = "$capture.log"
        $flag = if ($mode -eq 'styled') { '--require-pre-show' } else { '--observe-only' }
        $options = @('--client-pixels')
        if ($RestoredPixels) { $options += '--restored-pixels' }
        & $runner --active --timeout-ms ($ObservationMilliseconds+25000) --startup-desktop $probe $controller --caption-pixels $capture @options --observe-ms $ObservationMilliseconds $flag ([string]$app.Name) ([string]$app.Path) ([string]$app.Args) *> $log
        $exitCode = $LASTEXITCODE
        $restored = Select-String -LiteralPath $log -SimpleMatch 'original-restored=1' -Quiet
        $exited = Select-String -LiteralPath $log -Pattern '^  exitedAfterClose=1\s*$' -Quiet
        $observed = Read-Capture $capture
        $implementationVerified = $observed.pid -and
            (Select-String -LiteralPath $log -Pattern "^  implementation-origin; pid=$($observed.pid) verified=1(?: |$)" -Quiet)
        $record = [ordered]@{mode=$mode; implementationVerified=$implementationVerified; capture=$stem; log="$stem.log"; exitCode=$exitCode;
            desktopRestored=$restored; normalExitObserved=$exited; observed=$observed}
        if ($RestoredPixels) {
            $record.restorationCommandObserved = Select-String -LiteralPath $log -Pattern '^restoration-command received=1 error=0\s*$' -Quiet
            $record.restoredCrop = Read-RestoredCrop $capture
        }
        $record
        if (!$restored) { break }
    })
    $baseline,$styled,$control = $runs
    $same = $runs.Count -eq 3 -and !@($runs | Where-Object {
        !$_.desktopRestored -or !$_.normalExitObserved -or !$_.observed.stable -or
        $_.observed.finalSha256 -ne $baseline.observed.finalSha256 -or
        $_.observed.dpi -ne $baseline.observed.dpi -or
        ($_.observed.patch -join ',') -ne ($baseline.observed.patch -join ',')
    }).Count
    $positiveTitleEvidence = $runs.Count -eq 3 -and $styled.implementationVerified -and $styled.observed.proof.styled -gt 0 -and
        !$baseline.observed.proof.styled -and !$control.observed.proof.styled
    $record = [ordered]@{name=$app.Name; executable=$app.Path; matchedObservedClientPatch=($same -and $positiveTitleEvidence);
        titlePixelControlDistinguished=$positiveTitleEvidence; applicationStartupAccepted=$false; runs=$runs}
    if ($RestoredPixels) {
        $crop = $baseline.restoredCrop
        $record.matchedObservedRestoredCrop = $positiveTitleEvidence -and !@($runs | Where-Object {
            !$_.desktopRestored -or !$_.normalExitObserved -or !$_.restorationCommandObserved -or !$_.restoredCrop.stable -or
            $_.restoredCrop.finalWindow.pid -ne $_.observed.pid -or $_.restoredCrop.finalWindow.window -ne $_.observed.hwnd -or
            $_.restoredCrop.finalSha256 -ne $crop.finalSha256 -or $_.restoredCrop.finalWindow.dpi -ne $crop.finalWindow.dpi -or
            ($_.restoredCrop.finalWindow.bounds -join ',') -ne ($crop.finalWindow.bounds -join ',') -or
            ($_.restoredCrop.finalWindow.clientPatch -join ',') -ne ($crop.finalWindow.clientPatch -join ',')
        }).Count
        Write-Output ("{0}: exact observed restored crop match={1}" -f $app.Name,$record.matchedObservedRestoredCrop)
    }
    $results += $record
    Write-Output ("{0}: exact observed client match={1}" -f $app.Name,($same -and $positiveTitleEvidence))
    if (@($runs | Where-Object { !$_.desktopRestored }).Count) { break }
}
[ordered]@{ generatedAtUtc=[DateTime]::UtcNow.ToString('o'); observationMilliseconds=$ObservationMilliseconds;
    probeSha256=(Get-FileHash -LiteralPath $probe).Hash.ToLowerInvariant();
    controllerSha256=(Get-FileHash -LiteralPath $controller).Hash.ToLowerInvariant();
    matchedObservedClientPatches=@($results | Where-Object matchedObservedClientPatch).Count;
    inputs=$inputs.Count; applicationStartupAccepted=$false; applications=$results;
    restoredCropRequested=[bool]$RestoredPixels;
    matchedObservedRestoredCrops=@($results | Where-Object matchedObservedRestoredCrop).Count
} | ConvertTo-Json -Depth 18 | Set-Content -LiteralPath (Join-Path $directory.FullName 'summary.json') -Encoding utf8
if ($results.Count -ne $inputs.Count -or @($results | Where-Object {
    !$_.matchedObservedClientPatch -or ($RestoredPixels -and !$_.matchedObservedRestoredCrop)
}).Count) { exit 1 }

