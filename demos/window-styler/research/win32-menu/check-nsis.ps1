param(
    [Parameter(Mandatory=$true)][string]$Output,
    [string]$X64='../../out/title-layout-current-x64',
    [string]$Win32='out/title-layout-wpf-Win32',
    [ValidateSet('modern','classic')][string[]]$Variant=@('modern','classic'),
    [switch]$CheckOnly
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $rel=(Resolve-Path "$Win32/Release").Path
    $out=(Resolve-Path $Output).Path
    $report=Get-Content "$out/templates/resources.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach($label in $Variant) {
        $statics=if($label -eq 'classic'){3}else{11}
        $group=$report.groups | Where-Object { $_.children.static -eq $statics } | Select-Object -First 1
        if (!$group -or $group.children.button -ne 3) {throw "Missing layout $label"}
        $template=Join-Path "$out/templates" $group.resource
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $template).Hash -ne $group.samples[0].templateSha256) {
            throw "Changed template $label"
        }
        if (!$CheckOnly) {
            $arguments='"'+$template+'" "'+$out+'\'+$label+'.log"'
            & "$X64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 15600 --startup-desktop `
                "$rel/InstalledWindowProbe.exe" "$rel/ControllerTestHost.exe" --observe-ms 2150 `
                --require-layout-paint --restoration-snapshots PageWizard "$rel/Win32WizardDialogProbe.exe" `
                $arguments *> "$out/$label-desktop.log"
            if ($LASTEXITCODE) { throw "Isolated desktop $label" }
        }
        $record=Get-Content "$out/$label-desktop.log"
        $hostLog=Get-Content "$out/$label.log"
        if (!($record -match 'eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=301 .*moduleOriginVerified=1') -or
            !($record -match 'restored=1 aliveOwned=1') -or !($record -match '^failures=0;') -or
            !($record -match 'child-exit=0; timed-out=0; inactive=1') -or
            ($hostLog -cmatch '^FAIL ') -or !($hostLog -match '^next=1 back=1 cancel=1 veto=1 mixed=0 failures=0$') -or
            !($hostLog -match '^restored=1 failures=0$')) { throw "Failed wizard check $label" }
        Write-Output "$label $($group.resource) OK"
    }
} finally {
    Pop-Location
}
