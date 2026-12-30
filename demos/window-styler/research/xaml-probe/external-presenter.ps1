# Inspect only this fresh sample. Read direct input-site children so the
# split button inside a tab cannot be mistaken for a window action.
param([long]$Frame,[int]$Sample,[ValidateSet('Active','Released','Installed','Switch','Cache','Paired','Peer','ClosePeer','HiddenTitle','ReturnedTitle')][string]$Stage,[string]$Token='single')
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.Encoding]::UTF8
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$element=[System.Windows.Automation.AutomationElement]
$tree=[System.Windows.Automation.TreeScope]
$root=$element::FromHandle([IntPtr]$Frame)
if ($root.Current.ProcessId -ne $Sample) { throw 'Sample changed' }
$site=$root.FindFirst($tree::Descendants, [System.Windows.Automation.PropertyCondition]::new(
    $element::ClassNameProperty,'Windows.UI.Input.InputSite.WindowClass'))
if (!$site) { throw 'Input site missing' }
function Get-SampleCaption {
    # The original three buttons are explicitly AccessibilityView="Raw".
    $walker=[System.Windows.Automation.TreeWalker]::RawViewWalker
    $items=[Collections.Generic.List[object]]::new()
    $item=$walker.GetFirstChild($site)
    while ($item) {
        if ($items.Count -ge 32) { throw 'unexpected input site' }
        $items.Add($item)
        $item=$walker.GetNextSibling($item)
    }
    $buttons=@($items | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::Button })
    $live=@($buttons | Where-Object { $_.Current.IsEnabled -and !$_.Current.IsOffscreen })
    $tabs=@($items | Where-Object { $_.Current.ControlType -eq [System.Windows.Automation.ControlType]::Tab })
    $originals=@($live | Where-Object { $_.Current.AutomationId -in 'MinimizeButton','MaximizeButton','CloseButton' })
    # A fullscreen popup no longer exposes WindowPattern.
    $state=if ($Stage -eq 'HiddenTitle') { 'ContentOnly' } else {
        $root.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Current.WindowVisualState
    }
    Write-Host "stage=$Stage state=$state live=$($live.Count) old=$($originals.Count) tabs=$($tabs.Count)"
    if ($Stage -eq 'HiddenTitle') {
        if ($live.Count -or $originals.Count) { throw 'Window controls still active in content-only mode' }
        return
    }
    if ($live.Count -ne 3) {
        foreach ($item in $buttons) {
            Write-Host "id=$($item.Current.AutomationId) enabled=$($item.Current.IsEnabled) offscreen=$($item.Current.IsOffscreen)"
        }
    }
    if ($tabs.Count -ne 1 -or $live.Count -ne 3) { throw 'unexpected active controls' }
    if ($Stage -eq 'Released' -or ($Stage -eq 'Cache' -and !$managed)) {
        if ($originals.Count -ne 3) { throw 'originals missing after release' }
    } else {
        if ($originals.Count) { throw 'originals still active' }
        if ($Stage -eq 'Cache') {
            $old=@($buttons | Where-Object { $_.Current.AutomationId -in 'MinimizeButton','MaximizeButton','CloseButton' })
            Write-Host "originals in raw tree=$($old.Count)"
            foreach ($button in $old) {
                if ($button.Current.IsEnabled -or !$button.Current.IsOffscreen) { throw 'Original still exposed' }
            }
        }
        $live=@($live | Sort-Object { $_.Current.BoundingRectangle.Left })
        $left=$live[0].Current.BoundingRectangle.Left
        $edge=$site.Current.BoundingRectangle.Left
        $end=$live[-1].Current.BoundingRectangle.Right
        $begin=$tabs[0].Current.BoundingRectangle.Left
        Write-Host "left=$left edge=$edge groupEnd=$end tabStart=$begin"
        if ([math]::Abs($edge-$left) -gt 1 -or $end -gt ($begin+1)) { throw 'not at physical start' }
    }
    [PSCustomObject]@{Actions=$live;Strip=$tabs[0];State=$state.ToString()}
}
function Invoke-SampleLight($Button) {
    $Button.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    Start-Sleep -Milliseconds 350
}
if ($Stage -eq 'Cache') {
    $managed=$false
    if ($root.Current.Name -ne $Token) { throw 'Unexpected sample' }
    $stock=(Get-SampleCaption).Actions
    $yellow=@($stock | Where-Object { $_.Current.AutomationId -eq 'MinimizeButton' })
    if ($yellow.Count -ne 1) { throw 'Missing original minimize action' }
    $invoke=$yellow[0].GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern)
    foreach ($phase in 'attached','reshown','released') {
        [Console]::WriteLine("ready=$phase")
        [Console]::Out.Flush()
        if ([Console]::ReadLine() -ne $phase -or $root.Current.Name -ne $Token) { throw 'Sample changed' }
        $managed=$phase -ne 'released'
        $current=Get-SampleCaption
        if ($current.State -ne 'Normal') { throw 'Unexpected window state' }
        foreach ($original in $stock) {
            try {
                $id=$original.GetCurrentPropertyValue($element::AutomationIdProperty,$true)
                $enabled=$original.GetCurrentPropertyValue($element::IsEnabledProperty,$true)
                $hidden=$original.GetCurrentPropertyValue($element::IsOffscreenProperty,$true)
                if ($id -eq $element::NotSupported -and $enabled -eq $element::NotSupported -and
                    $hidden -eq $element::NotSupported) {
                    Write-Host "phase=$phase cached properties unavailable"
                    continue
                }
                Write-Host "phase=$phase id=$id enabled=$enabled hidden=$hidden"
                if ($managed -and ($enabled -or !$hidden)) { throw 'Old button still exposed' }
            } catch [System.Windows.Automation.ElementNotAvailableException] {
                Write-Host "phase=$phase old element unavailable"
            }
        }
        if ($phase -eq 'reshown') {
            try {
                $invoke.Invoke()
                Write-Host 'cached invoke returned'
            } catch [System.Windows.Automation.ElementNotEnabledException] {
                Write-Host 'cached invoke disabled'
            } catch [System.Windows.Automation.ElementNotAvailableException] {
                Write-Host 'cached invoke unavailable'
            }
            Start-Sleep -Milliseconds 250
            if ((Get-SampleCaption).State -ne 'Normal') { throw 'Old minimize action still executed' }
        }
    }
    return
}
$caption=Get-SampleCaption
if ($Token -ne 'single') {
    $condition=[System.Windows.Automation.PropertyCondition]::new(
        $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::TabItem)
    $entries=$caption.Strip.FindAll($tree::Descendants,$condition)
    $expected=if ($Stage -eq 'Switch') { 2 } else { 1 }
    if ($entries.Count -ne $expected) { throw "Unexpected tab count $($entries.Count)" }
    $pattern=[System.Windows.Automation.SelectionItemPattern]::Pattern
    $names=@($Token,"$Token-B")
    for ($i=0;$i -lt $expected;$i++) {
        if (!$entries[$i].Current.Name.Contains($names[$i])) { throw 'Unexpected tab identity' }
    }
    if ($Stage -eq 'Switch') {
        foreach ($i in 0,1) {
            $selection=$entries[$i].GetCurrentPattern($pattern)
            $selection.Select()
            Start-Sleep -Milliseconds 220
            if (!$selection.Current.IsSelected -or $root.Current.Name -ne $names[$i]) { throw 'Selection failed' }
            $caption=Get-SampleCaption
            Write-Host "selected=$i count=$expected"
        }
    } else {
        if (!$entries[0].GetCurrentPattern($pattern).Current.IsSelected) { throw 'Remaining tab inactive' }
        Write-Host 'remaining=1 selected=True'
    }
}
if ($Stage -eq 'ClosePeer') {
    if ($Token -notmatch '^IslandPeer-[0-9a-f]{32}$' -or $root.Current.Name -cne $Token -or
        $root.Current.ProcessId -ne $Sample -or $entries.Count -ne 1 -or
        !$entries[0].Current.Name.Contains($Token) -or $caption.State -ne 'Normal') {
        throw 'Expected only the fresh secondary sample'
    }
    Invoke-SampleLight $caption.Actions[0]
    Write-Host 'red invoked on dedicated peer'
} elseif ($Stage -in 'Installed','Peer') {
    # Keep the installed sample behind other applications. Do not maximize it.
    Invoke-SampleLight $caption.Actions[1]
    Write-Host 'yellow invoked'
} elseif ($Stage -eq 'Active') {
    if ($caption.State -ne 'Normal') { throw 'unexpected initial state' }
    Invoke-SampleLight $caption.Actions[2]
    $caption=Get-SampleCaption
    if ($caption.State -ne 'Maximized') { throw 'green maximize failed' }
    Invoke-SampleLight $caption.Actions[2]
    $caption=Get-SampleCaption
    if ($caption.State -ne 'Normal') { throw 'green restore failed' }
    Invoke-SampleLight $caption.Actions[1]
    Write-Host 'yellow invoked'
}
