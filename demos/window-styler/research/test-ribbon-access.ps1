# Validate a mounted native Ribbon from a separate process. No UI actions.
param([Parameter(Mandatory)][long[]]$Windows)
$ErrorActionPreference='Stop'
$windowsJson=& python -B "$PSScriptRoot/read-caption-ownership.py" @Windows
if($LASTEXITCODE){throw 'Window query failed'}
$frames=@($windowsJson|ConvertFrom-Json)
$bars=@{}
foreach($frame in $frames){
    if($frame.nativeRetirement -ne 'retired'){throw "Missing native handoff on $($frame.hwnd)"}
    $ribbon=@($frame.children|Where-Object kind -eq 'UIRibbonCommandBarDock')
    $bar=@($frame.children|Where-Object { $_.kind -eq 'ToolbarWindow32' -and $_.visible -and $_.sameThread -and $_.sameProcess })
    if(!$ribbon.Count -or $bar.Count -ne 1){throw "Ambiguous Ribbon surface on $($frame.hwnd)"}
    $bars[[long]$frame.hwnd]=[long]$bar[0].hwnd
}
$roles=& "$PSScriptRoot/read-caption-roles.ps1" -Windows $Windows -Clients @($bars.Values) |ConvertFrom-Json
$failed=$false
$rows=foreach($frame in $frames){
    $title=@($roles|Where-Object { $_.Source -eq 'title' -and $_.Hwnd -eq $frame.hwnd })
    $tool=@($roles|Where-Object { $_.Source -eq 'client' -and $_.Hwnd -eq $bars[[long]$frame.hwnd] })
    if($title.Count -ne 1 -or $tool.Count -ne 1){ throw 'Window identity changed' }
    $t=$title[0]
    $b=$tool[0]
    $gone=$t.ProcessId -eq $frame.pid -and !$t.HResult -and !$t.Unreadable -and $t.RootRole -eq 1 -and
          ($t.RootState -band 0x8001) -eq 0x8001 -and $t.ChildCount -eq 0 -and !$t.InvokableNamedCommands
    $present=$b.ProcessId -eq $frame.pid -and !$b.HResult -and !$b.Unreadable -and !$b.Limited -and
             $b.ButtonCount -eq 3 -and $b.Close -eq 1 -and $b.Minimize -eq 1 -and ($b.Maximize+$b.Restore) -eq 1 -and
             $b.EnabledNamedCommands -eq 3 -and $b.InvokableNamedCommands -eq 3
    if(!$gone -or !$present){$failed=$true}
    [pscustomobject]@{root=$frame.hwnd;native=$frame.nativeRetirement;oldTitleRetired=$gone;threeAccessibleLights=$present;title=$t;toolbar=$b}
}
ConvertTo-Json -InputObject @($rows) -Depth 4
if($failed){throw 'Check the native title and replacement toolbar roles'}

