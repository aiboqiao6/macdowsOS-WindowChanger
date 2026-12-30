param(
    [Parameter(Mandatory=$true)][string]$Output,
    [ValidateSet('x64','Win32')][string]$Arch='x64',
    [ValidateSet('display','edits','option','actions')][string]$Role='display',
    [switch]$CheckOnly
)
$ErrorActionPreference='Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out=(Resolve-Path $Output).Path
    $x64=(Resolve-Path '../../out/title-layout-current-x64/Release').Path
    $rel=if($Arch -eq 'x64'){$x64}else{(Resolve-Path 'out/title-layout-wpf-Win32/Release').Path}
    $data=Get-Content "$out/templates/templates.json" -Raw | ConvertFrom-Json
    $items=@($data.groups.templates | Where-Object {
        if($Role -eq 'edits'){$_.role -eq 'edits'}
        elseif($Role -eq 'display'){$_.role -eq 'summary' -and $_.controls.button -eq 1 -and $_.controls.static -eq 1}
        elseif($_.role -eq 'summary' -and $_.controls.button -eq 3 -and $_.style -eq '0x80c800c8'){
            $kinds=@($_.ids | Where-Object {$_[1] -eq 'button'} | ForEach-Object {[int]$_[2] -band 15} | Sort-Object)
            ($kinds -join ',') -eq $(if($Role -eq 'option'){'0,1,3'}else{'0,0,1'})
        }
    })
    if($items.Count -ne 1){throw "Ambiguous $Role resource"}
    $file=Join-Path "$out/templates" $items[0].resource
    if((Get-FileHash -LiteralPath $file).Hash -ne $items[0].digest){throw 'Changed resource'}
    $label="$Role-$Arch"
    if(!$CheckOnly){
        $arguments='"'+$file+'" "'+$out+'\'+$label+'.log" --details'
        & "$x64/IsolatedDesktopRunner.exe" --inactive --timeout-ms 15600 --startup-desktop `
            "$rel/InstalledWindowProbe.exe" "$rel/ControllerTestHost.exe" --observe-ms 1450 `
            --require-layout-paint --restoration-snapshots Details "$rel/Win32WizardDialogProbe.exe" `
            $arguments *> "$out/$label-desktop.log"
        if($LASTEXITCODE){throw "Isolated desktop $label"}
    }
    $record=Get-Content "$out/$label-desktop.log"
    $body=Get-Content "$out/$label.log"
    $counts=switch($Role){
        'edits'   {'edits=2 toggles=2 actions=4'}
        'display' {'edits=0 toggles=0 actions=1'}
        'option'  {'edits=0 toggles=1 actions=3'}
        'actions' {'edits=0 toggles=0 actions=3'}
    }
    if(!($record -match 'eligible=1 ownedAtShowNotification=1 .*synchronous=1 timing=1 fixtureFirstPaint=2 .*adapter=301 .*moduleOriginVerified=1') -or
       !($record -match 'restored=1 aliveOwned=1') -or !($record -match '^failures=0;') -or
       !($record -match 'child-exit=0; timed-out=0; inactive=1') -or ($body -match '^FAIL ') -or
       !($body -contains "$counts veto=1 mixed=0 failures=0") -or !($body -contains 'restored=1 failures=0')){
        throw "Failed details check $label"
    }
    Write-Output "$label OK"
} finally {
    Pop-Location
}
