param([long]$Frame,[int]$Sample,[string]$Dir,[switch]$NoSearch)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
if(!('TitlePath' -as [type])){Add-Type -Path "$PSScriptRoot/TitlePath.cs"}
$oldDpi=[TitlePath]::SetThreadDpiAwarenessContext([IntPtr](-4))
try {
$element=[System.Windows.Automation.AutomationElement]
$tree=[System.Windows.Automation.TreeScope]
$root=$element::FromHandle([IntPtr]$Frame)
if ($root.Current.ProcessId -ne $Sample) { throw 'sample changed' }
$sites=@(for($c=[TitlePath]::GetWindow([IntPtr]$Frame,5);$c.ToInt64();$c=[TitlePath]::GetWindow($c,2)){
    if([TitlePath]::Name($c) -notlike '*ContentBridge'){continue}
    $child=[TitlePath]::GetWindow($c,5)
    if($child.ToInt64()){$element::FromHandle($child)}
})
foreach($site in $sites) {
    $buttons=$site.FindAll($tree::Descendants,[System.Windows.Automation.PropertyCondition]::new(
       $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button))
    $lights=@($buttons | Where-Object {$_.Current.Name -in 'Close','Minimize','Maximize or restore' -and !$_.Current.IsOffscreen})
    if($lights.Count -ne 3){continue}
    function Assert-Order($Group) {
        if($Group.Count -ne 3 -or $Group[0].Current.Name -ne 'Close' -or
           $Group[1].Current.Name -ne 'Minimize' -or $Group[2].Current.Name -ne 'Maximize or restore'){
            throw 'unexpected button order'
        }
    }
    Assert-Order $lights
    $items=@(foreach($b in $lights) {
        $r=$b.Current.BoundingRectangle
        [PSCustomObject]@{Name=$b.Current.Name;X=[int]($r.Left+$r.Width/2);Y=[int]($r.Top+$r.Height/2);Left=$r.Left;Width=$r.Width;Enabled=$b.Current.IsEnabled}
    })
    $items | ConvertTo-Json | Set-Content "$Dir/buttons.json" -Encoding utf8
    $hwnd=[IntPtr]$Frame
    $edge=[TitlePath]::Edge($hwnd)
    Write-Host "client=$edge red=$($items[0].Left)"
    $spacing=20*[TitlePath]::GetDpiForWindow($hwnd)/96
    for($i=0;$i -lt 3;++$i){
        $b=$items[$i]
        if(!$b.Enabled -or [Math]::Abs($b.Left-$edge-$spacing*$i) -gt 1 -or [Math]::Abs($b.Width-$spacing) -gt 1){throw 'wrong light geometry'}
        $target=[TitlePath]::Route($hwnd,$Sample,$b.X,$b.Y,$false)
        Write-Host "$($b.Name) receiver=$target client hit"
    }
    $search=$site.FindAll($tree::Descendants,[System.Windows.Automation.PropertyCondition]::new(
       $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::Edit))
    Write-Host "Search edit count=$($search.Count)"
    if(!$NoSearch -and (!$search.Count -or !$search[0].Current.IsEnabled)){throw "search"}
    $window=$root.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern)
    $start=$window.Current.WindowVisualState
    if ($start -ne 'Normal') {throw 'unexpected initial state'}
    function Test-Click([int]$Index) {
        $buttons=$site.FindAll($tree::Descendants,[System.Windows.Automation.PropertyCondition]::new(
           $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button))
        $lights=@($buttons | Where-Object {$_.Current.Name -in 'Close','Minimize','Maximize or restore' -and !$_.Current.IsOffscreen})
        Assert-Order $lights
        Write-Host "current edge=$([TitlePath]::Edge($hwnd)) lights=$($lights.Count) red=$($lights[0].Current.BoundingRectangle)"
        $menu=[TitlePath]::GetSystemMenu($hwnd,$false)
        foreach($id in 0xF060,0xF020,0xF030,0xF120){Write-Host "menu $id flags=$([TitlePath]::GetMenuState($menu,$id,0))"}
        foreach($button in $lights){Write-Host "$($button.Current.Name) $($button.Current.BoundingRectangle) enabled=$($button.Current.IsEnabled)"}

        $rect=$lights[$Index].Current.BoundingRectangle
        if ($rect.IsEmpty -or !$lights[$Index].Current.IsEnabled){throw 'missing or disabled target'}
        if ([Math]::Abs($lights[0].Current.BoundingRectangle.Left-[TitlePath]::Edge($hwnd)) -gt 1){throw 'light offset'}
        $target=[TitlePath]::Route($hwnd,$Sample,($rect.Left+$rect.Width/2),($rect.Top+$rect.Height/2),$true)
        Start-Sleep -Milliseconds 650
        Write-Host "receiver=$target state=$($window.Current.WindowVisualState) zoom=$([TitlePath]::IsZoomed($hwnd)) minimized=$([TitlePath]::IsIconic($hwnd))"
    }
    try {
        Test-Click 2
        if (![TitlePath]::IsZoomed($hwnd)){throw 'maximize'}
        Test-Click 2
        if ([TitlePath]::IsZoomed($hwnd)){throw 'restore'}
        Test-Click 1
        if (![TitlePath]::IsIconic($hwnd)){throw 'minimize'}
    } finally {
        if($window.Current.WindowVisualState -ne $start){$window.SetWindowVisualState($start)}
        Start-Sleep -Milliseconds 700
    }
    $buttons=$site.FindAll($tree::Descendants,[System.Windows.Automation.PropertyCondition]::new(
       $element::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button))
    $lights=@($buttons | Where-Object {$_.Current.Name -in 'Close','Minimize','Maximize or restore' -and !$_.Current.IsOffscreen})
    Assert-Order $lights
    if ([TitlePath]::IsIconic($hwnd) -or [TitlePath]::IsZoomed($hwnd) -or [Math]::Abs($lights[0].Current.BoundingRectangle.Left-[TitlePath]::Edge($hwnd)) -gt 1){throw 'reveal'}
    Write-Host 'PASS frame edge, native receiver, maximize, restore, minimize and reveal'
    return
}
throw "lights missing in $($sites.Count) sites"
} finally { [void][TitlePath]::SetThreadDpiAwarenessContext($oldDpi) }
