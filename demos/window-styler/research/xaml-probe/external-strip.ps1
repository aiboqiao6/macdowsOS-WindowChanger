param([long]$Frame,[int]$Sample,[string]$Second,[switch]$Single,[switch]$HiddenTitle,[switch]$ReturnedTitle,[switch]$CheckMenu,[string]$LocalRoot)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$element=[System.Windows.Automation.AutomationElement]
$tree=[System.Windows.Automation.TreeScope]
$root=$element::FromHandle([IntPtr]$Frame)
if ($root.Current.ProcessId -ne $Sample) { throw 'Sample changed' }
$site=$root.FindFirst($tree::Descendants, [System.Windows.Automation.PropertyCondition]::new(
    $element::ClassNameProperty,'Windows.UI.Input.InputSite.WindowClass'))
if (!$site) { throw 'Input site missing' }
if ($LocalRoot) {
    function Get-StripHash([string]$Path) {
        $algorithm=[Security.Cryptography.SHA256]::Create()
        $stream=[IO.File]::OpenRead($Path)
        try { [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-','') }
        finally { $stream.Dispose(); $algorithm.Dispose() }
    }
    $process=Get-Process -Id $Sample
    if ($process.Path -ne (Join-Path $LocalRoot 'WindowsTerminal.exe') -or
        !(Test-Path -LiteralPath "$LocalRoot/.portable") -or !$Single -or !$Second) { throw 'Expected private tab fixture' }
    $manifest=Get-Content -LiteralPath "$LocalRoot/../inputs.json" -Raw | ConvertFrom-Json
    foreach ($name in 'WindowsTerminal.exe','TerminalApp.dll','Microsoft.UI.Xaml.dll','Microsoft.Terminal.UI.dll','Microsoft.Terminal.Control.dll') {
        $modules=@($process.Modules | Where-Object ModuleName -eq $name)
        $ref=@($manifest | Where-Object Name -eq $name)
        if ($modules.Count -ne 1 -or $ref.Count -ne 1 -or $modules[0].FileName -ne (Join-Path $LocalRoot $name) -or
            (Get-StripHash $modules[0].FileName) -ne $ref[0].SHA256) { throw "Unexpected module $name" }
        Write-Host "loaded $name version=$($modules[0].FileVersionInfo.FileVersion) matches=$($ref[0].Package)"
    }
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class StripInput {
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, int w, uint l);
    [DllImport("user32.dll")] public static extern uint MapVirtualKeyW(uint key, uint mode);
    [DllImport("user32.dll")] public static extern bool IsChild(IntPtr parent, IntPtr child);
}
'@
    function Send-LocalTabShortcut([int]$Key) {
        $target=[IntPtr]$site.Current.NativeWindowHandle
        if ($site.Current.ProcessId -ne $Sample -or ![StripInput]::IsChild([IntPtr]$Frame,$target)) { throw 'Lost input site' }
        $bits=([StripInput]::MapVirtualKeyW($Key,0) -shl 16) -bor 1
        if (![StripInput]::PostMessageW($target,256,$Key,$bits) -or
            ![StripInput]::PostMessageW($target,257,$Key,([uint32]$bits + 3221225472))) { throw 'Local shortcut failed' }
        Start-Sleep -Milliseconds 650
    }
}
function Get-StripLights([bool]$HiddenTabs=$false) {
    $items=$site.FindAll($tree::Descendants,[System.Windows.Automation.Condition]::TrueCondition)
    $live=@($items | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::Button -and
        $_.Current.Name -in 'Close','Minimize','Maximize or restore' -and $_.Current.IsEnabled -and !$_.Current.IsOffscreen } |
        Sort-Object { $_.Current.BoundingRectangle.Left })
    $tabs=@($items | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::TabItem })
    $split=@($items | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::SplitButton })
    if ($HiddenTitle) {
        Write-Host "content-only lights=$($live.Count) tabs=$($tabs.Count) split=$($split.Count)"
        if ($live.Count) { throw 'Active window actions in content-only mode' }
        return
    }
    $state=$root.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Current.WindowVisualState
    Write-Host "state=$state lights=$($live.Count) tabs=$($tabs.Count) split=$($split.Count)"
    if ($live.Count -ne 3) { throw 'missing lights' }
    if ($HiddenTabs) {
        if (@($tabs + $split | Where-Object { !$_.Current.IsOffscreen }).Count) { throw 'tabs unexpectedly visible' }
        if ([math]::Abs($site.Current.BoundingRectangle.Left-$live[0].Current.BoundingRectangle.Left) -gt 1 -or
            ($live.Current.Name -join ',') -ne 'Close,Minimize,Maximize or restore') { throw 'single tab layout' }
        return [PSCustomObject]@{Actions=$live;State=$state.ToString()}
    }
    if (!$tabs.Count) { throw 'missing tabs' }
    $left=$live[0].Current.BoundingRectangle.Left
    $edge=$site.Current.BoundingRectangle.Left
    $end=$live[-1].Current.BoundingRectangle.Right
    $begin=$tabs[0].Current.BoundingRectangle.Left
    Write-Host "left=$left edge=$edge end=$end tab=$begin"
    if ([math]::Abs($edge-$left) -gt 1 -or $end -gt ($begin+1)) { throw 'not at physical start' }
    if ($split.Count -ne 1 -or !$split[0].Current.IsEnabled -or $split[0].Current.IsOffscreen) {
        throw 'missing business action'
    }
    [PSCustomObject]@{Actions=$live;State=$state.ToString();Split=$split[0];Tabs=$tabs}
}
$current=Get-StripLights ($Single -and !$Second)
if ($HiddenTitle -or ($ReturnedTitle -and !$CheckMenu)) { return }
if ($Second) {
    function Invoke-StripButton($Button) {
        $Button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    }
    if ($current.Tabs.Count -ne 2 -or !$current.Tabs[1].Current.Name.Contains($Second) -or
        $current.Actions[0].Current.Name -ne 'Close') {throw 'Expected two private tabs and red light'}
    Invoke-StripButton $current.Actions[0]
    Start-Sleep -Milliseconds 600
    $buttons=$root.FindAll($tree::Descendants,[System.Windows.Automation.PropertyCondition]::new(
        $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button))
    $cancel=@($buttons | Where-Object { $_.Current.IsEnabled -and !$_.Current.IsOffscreen -and
        $_.Current.Name -in 'Cancel',([string][char]0x53d6+[char]0x6d88) })
    if ($cancel.Count -ne 1) {
        $buttons | ForEach-Object { Write-Host "button=$($_.Current.AutomationId) enabled=$($_.Current.IsEnabled) name=$($_.Current.Name)" }
        throw 'Missing cancel in original close confirmation'
    }
    Invoke-StripButton $cancel[0]
    Start-Sleep -Milliseconds 500
    $returned=Get-StripLights
    if ($returned.Tabs.Count -ne 2) { throw 'Cancel lost a tab' }
    foreach ($i in 0,1) {
        $pattern=$returned.Tabs[$i].GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern)
        $pattern.Select()
        Start-Sleep -Milliseconds 200
        if (!$pattern.Current.IsSelected) { throw 'Tab selection after cancel' }
    }
    Write-Host 'Original close confirmation cancelled and both tabs selectable'
    $event=[Threading.EventWaitHandle]::OpenExisting($Second)
    try { if (!$event.Set()) { throw 'Failed to signal peer' } } finally { $event.Dispose() }
    Start-Sleep -Milliseconds 750
    $last=Get-StripLights $Single
    if ($Single) {
        if (![System.Windows.Automation.Automation]::Compare($returned.Actions[0], $last.Actions[0])) {
            throw 'title was replaced when the last tab collapsed'
        }
    } elseif ($last.Tabs.Count -ne 1 -or !$last.Tabs[0].Current.Name.Contains('SystemFrame') -or
        $last.Actions[0].Current.Name -ne 'Close') {throw 'Original tab missing'}
    if ($LocalRoot) {
        Send-LocalTabShortcut 119
        $expanded=Get-StripLights
        if ($expanded.Tabs.Count -ne 2 -or !$expanded.Tabs[1].Current.Name.Contains('ReopenedStrip') -or
            ![System.Windows.Automation.Automation]::Compare($last.Actions[0],$expanded.Actions[0])) { throw 'Lost title or new tab' }
        $menu=$expanded.Split.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern)
        $menu.Expand()
        Start-Sleep -Milliseconds 250
        if ($menu.Current.ExpandCollapseState.ToString() -ne 'Expanded') { throw 'Reopened menu did not expand' }
        $menu.Collapse()
        Start-Sleep -Milliseconds 250
        if ($menu.Current.ExpandCollapseState.ToString() -ne 'Collapsed') { throw 'Reopened menu did not collapse' }
        Send-LocalTabShortcut 118
        $last=Get-StripLights $true
        if (![System.Windows.Automation.Automation]::Compare($current.Actions[0],$last.Actions[0])) { throw 'Red changed after second collapse' }
        Write-Host 'Reopened tab, toggled original dropdown and folded again with same red'
    }
    Invoke-StripButton $last.Actions[0]
    Write-Host 'Invoked red on remaining tab'
    return
}
if (!$Single) {
    $menu=$current.Split.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern)
    $menu.Expand()
    Start-Sleep -Milliseconds 250
    if ($menu.Current.ExpandCollapseState.ToString() -ne 'Expanded') { throw 'split did not open' }
    $menu.Collapse()
    Start-Sleep -Milliseconds 250
    if ($menu.Current.ExpandCollapseState.ToString() -ne 'Collapsed') { throw 'split did not close' }
    Write-Host 'business dropdown expanded and collapsed'
}
if ($ReturnedTitle) { return }
foreach ($step in @('Normal','Maximized','Normal')) {
    if ($next) { $current=Get-StripLights $Single }
    $next=$true
    if ($current.State -ne $step) { throw "expected $step" }
    $index=if ($step -eq 'Normal' -and $restored) { 1 } else { 2 }
    $current.Actions[$index].GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    Start-Sleep -Milliseconds 350
    if ($step -eq 'Maximized') { $restored=$true }
}
