# Exercise only the File tab of an owned blank document. Do not read file names or document contents.
param([long]$Frame, [int]$ProcessId, [string]$OutputPath)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
$window = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Frame)
if (!$window -or $window.Current.ProcessId -ne $ProcessId) { throw 'Unexpected document' }
$tabId = [System.Windows.Automation.PropertyCondition]::new(
    [System.Windows.Automation.AutomationElement]::AutomationIdProperty, 'FileTabButton')
$tab = $window.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $tabId)
if (!$tab -or $tab.Current.ProcessId -ne $ProcessId -or $tab.Current.IsOffscreen -or
    $tab.Current.ClassName -ne 'NetUIRibbonTab' -or !$tab.Current.IsEnabled) { throw 'Missing File button' }
$tab.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
Start-Sleep -Milliseconds 450
$rows = [Collections.Generic.List[object]]::new()
$walker = [System.Windows.Automation.TreeWalker]::RawViewWalker
function ReadTitleRoles($element, $parent, $depth) {
    if ($depth -gt 10 -or $rows.Count -ge 120) { return }
    $info = $element.Current
    $role = $info.ControlType.ProgrammaticName.Split('.')[-1]
    $id = $rows.Count
    $rows.Add([ordered]@{
        parent=$parent; role=$role; class=$info.ClassName; offscreen=$info.IsOffscreen
        enabled=$info.IsEnabled; runtime=$element.GetRuntimeId(); hwnd=$info.NativeWindowHandle
        automation=$(if ($info.AutomationId -match '^(FileTabButton|Back(stage)?\w*|Close\w*)$') { $info.AutomationId })
    })
    if ($role -in 'Document','List','Tab','Table','Tree','DataGrid','ToolBar','Button','Edit','Hyperlink') { return }
    $child = $walker.GetFirstChild($element)
    while ($child -and $rows.Count -lt 120) {
        ReadTitleRoles $child $id ($depth + 1)
        $child = $walker.GetNextSibling($child)
    }
}
ReadTitleRoles $window -1 0
$rows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
