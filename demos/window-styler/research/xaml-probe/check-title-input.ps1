# Test only. Hit points and window geometry are used here for validation.
param([int[]]$Sample,[string]$Log)
$ErrorActionPreference='Stop'
if ($Log){ Start-Transcript -Path $Log -Force | Out-Null }
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
if(!('TitlePath' -as [type])){Add-Type -Path "$PSScriptRoot/TitlePath.cs"}
$old=[TitlePath]::SetThreadDpiAwarenessContext([IntPtr](-4))
try {
 $a=[System.Windows.Automation.AutomationElement]
 $walk=[System.Windows.Automation.TreeWalker]::RawViewWalker
 foreach ($id in $Sample) {
  $process=Get-Process -Id $id
  $h=$process.MainWindowHandle
  if(!$h.ToInt64()){throw 'no frame'}
  Write-Host "sample $id dpi=$([TitlePath]::GetDpiForWindow($h))"
  Write-Host ([TitlePath]::Tree($h,0,[int]::MinValue))
  $process.Modules | Where-Object ModuleName -match 'island|styler|glass|theme|changer|dwmapi|windowstyle' | ForEach-Object {Write-Host $_.FileName}
  for($c=[TitlePath]::GetWindow($h,5);$c.ToInt64();$c=[TitlePath]::GetWindow($c,2)){
   if([TitlePath]::Name($c) -notlike '*ContentBridge'){continue}
   $site=[TitlePath]::GetWindow($c,5)
   if(!$site.ToInt64()){continue}
   $e=$a::FromHandle($site)
   $children=@()
   for($k=$walk.GetFirstChild($e);$k -and $children.Count -lt 12; $k=$walk.GetNextSibling($k)){
    $cur=$k.Current
    $children+=("$($cur.ControlType.ProgrammaticName)=$($cur.BoundingRectangle)")
   }
   Write-Host "site $site $children"
   $buttons=$e.FindAll([System.Windows.Automation.TreeScope]::Descendants,[System.Windows.Automation.PropertyCondition]::new($a::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button))
   foreach($button in $buttons){
    $v=$button.Current
    if ($v.IsOffscreen -or $v.Name -notin 'Close','Minimize','Maximize or restore','Maximize','Restore','关闭','最小化','最大化','还原','向下还原','最大化或还原'){continue}
    $rect=$v.BoundingRectangle
    if($rect.IsEmpty){continue}
    $x=[int]($rect.Left+$rect.Width/2)
    $y=[int]($rect.Top+$rect.Height/2)
    Write-Host "$($v.Name) enabled=$($v.IsEnabled) box=$rect $([TitlePath]::Tree($h,$x,$y))"
   }
  }
 }
} finally {
 [void][TitlePath]::SetThreadDpiAwarenessContext($old)
 if ($Log){Stop-Transcript | Out-Null}
}
