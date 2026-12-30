# One-shot check of public UI Automation title controls. No actions, coordinates,
# window titles, page text or application-specific selectors.
using namespace System.Windows.Automation
param([Parameter(Mandatory)][long[]]$Windows)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
function Read-TitleCapabilities([long]$Handle) {
    $root=[AutomationElement]::FromHandle([IntPtr]$Handle)
    $owner=$root.Current.ProcessId
    $walker=[TreeWalker]::RawViewWalker
    $queue=[Collections.Generic.Queue[object]]::new()
    $queue.Enqueue(@($root,0))
    $visited=0
    $limited=$false
    $budget=192
    $matches=while($queue.Count){
        $node,$depth=$queue.Dequeue()
        $visited++
        $state=$node.Current
        $kind=$state.ControlType.ProgrammaticName.Substring(12)
        if($kind -in 'Document','Edit','Menu','MenuBar','Tab','List','Tree','DataGrid','Table','Text'){continue}
        $role=$null
        if($kind -eq 'Button'){
            $label=$state.AutomationId
            if($label -notin 'Minimize','Maximize','Restore','Close'){$label=$state.Name.Trim()}
            $role=switch ($label){
                {$_ -in '最小化','Minimize'} {'Minimize';break}
                {$_ -in '最大化','最大化或还原','Maximize','Maximize or restore'} {'Maximize';break}
                {$_ -in '还原','Restore'} {'Restore';break}
                {$_ -in '关闭','Close'} {'Close';break}
            }
            if(!$role){continue}
        } elseif($kind -eq 'TitleBar' -or $state.ClassName -match 'CaptionButton|TitleBarWindow'){
            $role='TitleContainer'
        }
        if($role){
            $patterns=@($node.GetSupportedPatterns()|ForEach-Object {$_.ProgrammaticName.Split('.')[0]})
            $valueReadOnly=$null
            if('ValuePatternIdentifiers' -in $patterns){
                $valueReadOnly=$node.GetCurrentPattern([ValuePattern]::Pattern).Current.IsReadOnly
            }
            [pscustomobject]@{role=$role;depth=$depth;enabled=$state.IsEnabled;offscreen=$state.IsOffscreen
                valueReadOnly=$valueReadOnly;hasArea=!$state.BoundingRectangle.IsEmpty -and $state.BoundingRectangle.Width -gt 0 -and $state.BoundingRectangle.Height -gt 0
                sameProcess=$state.ProcessId -eq $owner;patterns=$patterns}
        }
        if($kind -eq 'Button'){continue}
        if($depth -ge 9){$limited=$true;continue}
        $child=$walker.GetFirstChild($node)
        while($child){
            if($queue.Count+$visited -ge $budget){$limited=$true;break}
            $queue.Enqueue(@($child,($depth+1)))
            $child=$walker.GetNextSibling($child)
        }
    }
    if([AutomationElement]::FromHandle([IntPtr]$Handle).Current.ProcessId -ne $owner){throw 'Window changed'}
    [pscustomobject]@{hwnd=$Handle;pid=$owner;visited=$visited;limited=$limited;roles=@($matches|Where-Object {$_})}
}
$results=foreach($handle in $Windows){Read-TitleCapabilities $handle}
ConvertTo-Json -InputObject @($results) -Depth 6
