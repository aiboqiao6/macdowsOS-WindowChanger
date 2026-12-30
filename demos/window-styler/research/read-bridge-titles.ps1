# Windows PowerShell. Read the structure of one observed window without
# activating it, expanding tabs or querying names, values or coordinates.
param(
    [Parameter(Mandatory)][string]$FrameClass,
    [Parameter(Mandatory)][string]$OutputPath
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputPath) { throw 'Choose a new report path' }
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class BridgeTitleWindow {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string cls, IntPtr caption);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr hwnd, uint key, out int value, int bytes);
}
"@
$hwnd = [IntPtr]::Zero
do {
    $hwnd = [BridgeTitleWindow]::FindWindowEx([IntPtr]::Zero, $hwnd, $FrameClass, [IntPtr]::Zero)
    if (!$hwnd.ToInt64()) { throw 'No visible instance of this class' }
    $cloak = 0
} until ([BridgeTitleWindow]::IsWindowVisible($hwnd) -and
    [BridgeTitleWindow]::DwmGetWindowAttribute($hwnd, 14, [ref]$cloak, 4) -eq 0 -and !$cloak)
$element = [Windows.Automation.AutomationElement]::FromHandle($hwnd)
if ($element.Current.ClassName -cne $FrameClass) {throw 'Root changed'}
$walker = [Windows.Automation.TreeWalker]::RawViewWalker
$rows = [Collections.Generic.List[object]]::new()
$limits = [Collections.Generic.List[string]]::new()
function Add-BridgeTitleNode($Node, [int]$ParentIndex, [int]$Depth) {
    $info = $Node.Current
    $kind = $info.ControlType.ProgrammaticName.Substring('ControlType.'.Length)
    $class = $info.ClassName
    if ($class -notmatch '^[a-zA-Z_][a-zA-Z_.0-9:-]{0,90}$') { $class = '' }
    $identifier = ''
    if ($kind -in 'Button','TitleBar','Group','Custom','Pane') {
        $id = $info.AutomationId
        if ($id -match '^(?:PART_)?(?:Window|Caption|TitleBar|Tab|Pane|Header|System)?(?:Minimize|Maximize|Restore|Close|MinMaxClose|TitleBar|WindowControls|DragBar|DragRegion|Back|Add|NewTab|TabView|TabStrip)(?:Control|Button|Group|Panel|Container|Presenter|Host)?$') {
            $identifier = $id
        }
    }
    $index = $rows.Count
    $rows.Add([pscustomobject]@{parent=$ParentIndex; kind=$kind; class=$class; framework=$info.FrameworkId
        id=$identifier; enabled=$info.IsEnabled; offscreen=$info.IsOffscreen})
    if ($kind -in 'Edit','Document','Text','List','Tree','DataGrid','Menu','TabItem','Button','Hyperlink','Image','ComboBox' -or
        $class -match 'TermControl|TerminalControl|WebView|TextBox') { return }
    if ($Depth -ge 10) { $limits.Add('depth'); return }
    $child = $walker.GetFirstChild($Node)
    while ($child) {
        if ($rows.Count -ge 128) { $limits.Add('nodes'); return }
        Add-BridgeTitleNode $child $index ($Depth + 1)
        $child = $walker.GetNextSibling($child)
    }
}
Add-BridgeTitleNode $element -1 0
[pscustomobject]@{
    capturedAt=(Get-Date).ToString('o'); frameClass=$FrameClass; nodes=$rows.ToArray()
    limits=@($limits | Sort-Object -Unique); layoutVerified=$false
    scope='One visible root. UI Automation structure only. No input or changes. Content subtrees excluded.'
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $OutputPath -Encoding utf8
