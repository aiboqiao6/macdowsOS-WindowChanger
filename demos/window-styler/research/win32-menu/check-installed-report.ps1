param([Parameter(Mandatory=$true)][string]$OutputPath)
$ErrorActionPreference='Stop'
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class ReportFrameCheck {
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd,string key);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr hwnd,IntPtr after,string cls,string title);
 [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr hwnd);
 [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
 [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr menu,int index);
 [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr hwnd,int key);
 [DllImport("user32.dll")] static extern IntPtr SendMessageTimeoutW(IntPtr hwnd,uint msg,IntPtr w,IntPtr l,uint flags,uint timeout,out IntPtr result);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
 [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr hwnd,int cmd);
 public static void Present(int process) {
   uint pid;
   for(var h=FindWindowEx(IntPtr.Zero,IntPtr.Zero,"WdcWindow",null); h!=IntPtr.Zero;h=FindWindowEx(IntPtr.Zero,h,"WdcWindow",null)) {
     GetWindowThreadProcessId(h,out pid);
     if(pid==process){ShowWindowAsync(h,4);return;}
   }
 }
 public static string Read(IntPtr hwnd) {
   var menu=GetMenu(hwnd);
   var count=GetMenuItemCount(menu);
   var original=0;
   for (int n=0;n<count;n++) if(GetSubMenu(menu,n)!=IntPtr.Zero) original++;
   var host=FindWindowEx(hwnd,IntPtr.Zero,"NativeHWNDHost",null);
   var body=host!=IntPtr.Zero && FindWindowEx(host,IntPtr.Zero,"DirectUIHWND",null)!=IntPtr.Zero;
   return String.Format("adapter={0} timing={1} style={2:X8} items={3} submenus={4} body={5}", GetProp(hwnd,"Macdows.WindowStyler.Adapter.v1"),GetProp(hwnd,"Macdows.WindowStyler.AttachTiming.v1"),GetWindowLongW(hwnd,-16),count,original,body);
 }
 public static bool Theme(IntPtr hwnd) {
   IntPtr result;
   return SendMessageTimeoutW(hwnd,0x031A,IntPtr.Zero,IntPtr.Zero,2,1500,out result)!=IntPtr.Zero;
 }
}
"@
if(Get-Process resmon,perfmon -ErrorAction SilentlyContinue){throw 'Existing monitor left untouched'}
$p=Start-Process "$env:SystemRoot\System32\perfmon.exe" -ArgumentList '/res' -WindowStyle Hidden -PassThru
try {
 [void]$p.WaitForInputIdle(7000)
 [ReportFrameCheck]::Present($p.Id)
 Start-Sleep -Milliseconds 1700
 $p.Refresh()
 $h=$p.MainWindowHandle
 "pid=$($p.Id) hwnd=$h exited=$($p.HasExited)"|Set-Content $OutputPath
 if(!$h.ToInt64()){throw 'Missing monitor window'}
 $before=[ReportFrameCheck]::Read($h)
 $before|Add-Content $OutputPath
 if($before -notmatch '^adapter=301 .*submenus=3 body=True'){throw 'Expected report menu'}
 if(![ReportFrameCheck]::Theme($h)){throw 'No response'}
 Start-Sleep -Milliseconds 250
 $after=[ReportFrameCheck]::Read($h)
 $after|Add-Content $OutputPath
 if($before -ne $after){throw 'Report changed after WM_THEMECHANGED'}
} catch {$_ | Out-String|Add-Content $OutputPath;throw} finally {
 if(!$p.HasExited){[void]$p.CloseMainWindow(); "closed=$($p.WaitForExit(3500))"|Add-Content $OutputPath}
}

