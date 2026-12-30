param([Parameter(Mandatory)][string]$Run)
$ErrorActionPreference = 'Stop'
$manifest = Get-Content -LiteralPath "$Run/manifest.json" -Raw | ConvertFrom-Json
$log = @(Get-Content -LiteralPath "$Run/events.jsonl" | ForEach-Object { $_ | ConvertFrom-Json })
if (!(Select-String -LiteralPath "$Run/desktop.log" -SimpleMatch 'child-exit=0; timed-out=0; inactive=1') -or
    @($log | Where-Object { $_.event -eq 'error' -or $_.pass -eq $false }).Count) {
    throw 'Workbench did not finish successfully on the inactive desktop'
}
$passed = @($log | Where-Object { $_.event -eq 'renderer' -and $_.pass -eq $true })
if ($passed.Count -ne 1) { throw 'Expected one renderer result' }
$owner = $passed[0].id
$closed = @($log | Where-Object event -eq 'closed')
$commands = @($log | Where-Object { $_.event -in 'maximize','unmaximize','minimize','restore' })
function Confirm-TitleCapture([string]$Name, [int]$WindowId) {
    $shots = @($log | Where-Object { $_.event -eq 'capture' -and $_.name -eq $Name })
    if ($shots.Count -ne 1 -or $shots[0].id -ne $WindowId -or $null -eq $shots[0].red -or
        ($Name -eq 'restored' -and $shots[0].red -ne 0) -or ($Name -ne 'restored' -and $shots[0].red -le 0) -or
        !(Test-Path -LiteralPath "$Run/$Name.png" -PathType Leaf)) { throw "Invalid title capture $Name" }
}
if ($closed.Count -lt 1 -or $closed[-1].id -ne $owner) { throw 'Main window did not close last' }
$childTrace = $manifest.frames -and $manifest.scenario -eq 'workbench-auxiliary.js'
$scenario = if ($childTrace) { 'workbench-frames.js' } else { $manifest.scenario }
switch ($scenario) {
    'workbench-check.js' {
        if ($closed.Count -ne 1 -or ($commands.event -join ',') -ne 'maximize,unmaximize,minimize,restore' -or
            @($commands | Where-Object id -ne $owner).Count -or
            ($passed[0].hits -join ',') -ne 'toggle,toggle,minimize,close') { throw 'Main command sequence' }
        # Older logs only contain command receipts. Never use them to prove pixel recovery.
        if ('capture' -in $log.event) {
            Confirm-TitleCapture mounted $owner
            Confirm-TitleCapture restored $owner
        } else { Write-Output 'Command evidence only. No capture receipts in this revision.' }
    }
    'workbench-frames.js' {
        $names = 'mounted','menu-sheet','lead-sheet','mirror','mirror-sheet','ordinary','split-rebuild','restored','rebound'
        $target = $owner
        if ($childTrace) {
            $names[1] = 'compact'
            $names[6] = 'expanded'
            $target = $closed[0].id
            if ($manifest.script -eq $manifest.originalScript -or $closed.Count -ne 2 -or $target -eq $owner -or
                ($passed[0].hits -join ',') -ne 'close' -or $passed[0].mainHits.Count) { throw 'Child frame ownership' }
        } elseif ($manifest.script -ne $manifest.originalScript -or $closed.Count -ne 1) { throw 'Main frame ownership' }
        $trace = @($log | Where-Object event -eq 'trace')
        $frames = @($log | Where-Object event -eq 'frame')
        $stages = @($log | Where-Object { $_.event -eq 'renderer' -and $_.name -in $names })
        if ($commands.Count -or $trace.Count -ne 1 -or $trace[0].id -ne $target -or $trace[0].count -ne $frames.Count -or
            ($trace[0].stages -join ',') -ne ((1..9) -join ',') -or
            ($stages.name -join ',') -ne ($names -join ',')) { throw 'Incomplete title transition trace' }
        $last = 0
        $seq = 0
        foreach ($entry in $frames) {
            $serial = $entry.phase*100 + $entry.tick
            if ($entry.id -ne $target -or $entry.seq -ne (++$seq) -or $entry.tick -notin (1..10) -or
                $entry.phase -notin (1..9) -or $serial -lt $last -or $entry.valid -ne $true) {
                throw "Invalid title frame $seq in phase $($entry.phase)"
            }
            $last = $serial
        }
        foreach ($phase in 1..9) {
            $samples = @($frames | Where-Object phase -eq $phase)
            $stage = $stages[$phase-1]
            if ($stage.id -ne $owner -or $stage.phase -ne $phase -or $stage.validChange -ne $true -or
                @($samples.tick | Select-Object -Unique).Count -lt 2 -or
                !(Test-Path -LiteralPath "$Run/title-$phase.png" -PathType Leaf)) { throw "Missing transition $phase" }
            if ($phase -eq 8) {
                if ($stage.inert -ne $false -or $stage.originalWidth -le 0 -or $stage.buttons) { throw 'Original control' }
            } elseif ($stage.inert -ne $true -or $stage.originalWidth -ne 0 -or $stage.buttons -ne 3 -or
                     $stage.hits -ne 3 -or $stage.left -ne 0 -or $stage.top -ne 0) { throw "Title layout $phase" }
        }
        if ($trace[0].broken -ne $false) { throw 'Broken title frame' }
        Write-Output "Verified $seq delivered frames across nine phases"
    }
    'workbench-refresh.js' {
        if ($commands.Count -or $closed.Count -ne 1 -or
            'reloaded first title frame' -notin $log.phase -or 'reinserted' -notin $log.phase) { throw 'Refresh sequence' }
        if ('ambiguous root' -in $log.phase -or 'unique root' -in $log.phase) {
            $conflict = @($log | Where-Object phase -eq 'ambiguous root')
            $unique = @($log | Where-Object phase -eq 'unique root')
            if ($conflict.Count -ne 1 -or $conflict[0].oldCalls -ne 0 -or $conflict[0].inert -ne $false -or
                $unique.Count -ne 1 -or $unique[0].left -ne 0 -or !$unique[0].inert -or $unique[0].originalWidth -ne 0) {
                throw 'Workbench role changes'
            }
        }
        if ('menu priority' -in $log.phase) {
            foreach ($phase in 'menu priority','generated lead','generated mirror') {
                $match=@($log | Where-Object phase -eq $phase)
                if ($match.Count -ne 1 -or $match[0].left -ne 0 -or !$match[0].inert -or $match[0].originalWidth -ne 0) {
                    throw "Incorrect title order during $phase"
                }
            }
        }
        foreach ($name in 'mounted','mirror','restored','reload') { Confirm-TitleCapture $name $owner }
    }
    'workbench-auxiliary.js' {
        $child = $closed[0].id
        if ($closed.Count -ne 2 -or $owner -eq $child -or ($commands.event -join ',') -ne 'maximize,unmaximize' -or
            @($commands | Where-Object id -ne $child).Count -or $passed[0].mainHits.Count -or
            ($passed[0].hits -join ',') -ne 'toggle,toggle,close' -or
            'compact title' -notin $log.phase -or 'ordinary title' -notin $log.phase) { throw 'Auxiliary command routing' }
        if ('suppressed sources' -in $log.phase -or 'child button ownership' -in $log.phase) {
            $commandsBlocked = @($log | Where-Object phase -eq 'suppressed sources')
            $ownership = @($log | Where-Object phase -eq 'child button ownership')
            if ($commandsBlocked.Count -ne 1 -or $commandsBlocked[0].attempted -ne 6 -or
                $commandsBlocked[0].escaped -ne 0 -or $commandsBlocked[0].childHits -ne 0 -or
                $commandsBlocked[0].ownerHits -ne 0 -or $ownership.Count -ne 1 -or $ownership[0].adopted -ne 3) {
                throw 'Auxiliary hidden commands or button ownership'
            }
        }
        if ('child leading decoration' -in $log.phase) {
            foreach ($phase in 'child leading decoration','child mirrored decoration','child ordinary order') {
                $match=@($log | Where-Object phase -eq $phase)
                if ($match.Count -ne 1 -or $match[0].left -ne 0 -or !$match[0].inert -or
                    $match[0].available -ne 0 -or !$match[0].mainSame -or $match[0].count -ne 3) {
                    throw "Incorrect editor title order during $phase"
                }
            }
        }
        Confirm-TitleCapture auxiliary $child
    }
    'workbench-inspect.js' { if (!$log.tree) { throw 'Missing title structure' } }
    default { throw 'Unknown workbench scenario' }
}
Write-Output "Verified $($manifest.scenario) in $Run"
