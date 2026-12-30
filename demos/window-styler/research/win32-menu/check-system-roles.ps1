param([Parameter(Mandatory)][string]$OutputDirectory,
      [ValidateSet('msra','psr')][string[]]$Role=@('msra','psr'))
$OutputDirectory=(New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$ErrorActionPreference='Stop'
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class TestRole {
  [DllImport("advapi32.dll")] static extern bool OpenProcessToken(IntPtr h,uint access,out IntPtr token);
  [DllImport("advapi32.dll")] static extern bool GetTokenInformation(IntPtr token,int info,out int result,int size,out int len);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  public static int UIAccess(IntPtr h){
    IntPtr token;
    if(!OpenProcessToken(h,8,out token)) return -1;
    int bit,len;
    try {return GetTokenInformation(token,26,out bit,4,out len)?bit:-1;}
    finally {CloseHandle(token);}
  }
  public delegate bool EnumProc(IntPtr h,IntPtr unused);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback,IntPtr unused);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
  [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h,int key);
  [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr h,int state);
  [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h,int msg,IntPtr w,IntPtr l);
  public static void Visit(int process,bool show) {
    EnumWindows(delegate(IntPtr h,IntPtr unused){
      uint pid;
      GetWindowThreadProcessId(h,out pid);
      if(pid==process && (GetWindowLongW(h,-16)&0xc00000)!=0) {
         if(show) ShowWindowAsync(h,4);
         else PostMessageW(h,0x10,IntPtr.Zero,IntPtr.Zero);
         return false;
      }
      return true;
    },IntPtr.Zero);
  }
}
"@
foreach($name in $Role){
 if(Get-Process $name -ErrorAction SilentlyContinue){continue}
 $p=Start-Process "$env:windir\System32\$name.exe" -Verb RunAs -WindowStyle Hidden -PassThru
 try{
  [void]$p.WaitForInputIdle(5000)
  Start-Sleep -Milliseconds 500
  [TestRole]::Visit($p.Id,$true)
  Start-Sleep -Milliseconds 1500
  $p.Refresh()
  "UIAccess=$([TestRole]::UIAccess($p.Handle))"|Set-Content "$OutputDirectory\$name.token.txt"
  $p.Modules | Where-Object ModuleName -Match 'Macdows|StyleHook|DirectUI|dui70' |
    Select-Object ModuleName,FileVersion | ConvertTo-Json -AsArray | Set-Content "$OutputDirectory\$name.modules.json"
  & python -I "$PSScriptRoot\installed-system-roles.py" $p.Id "$OutputDirectory\$name.json" 2> "$OutputDirectory\$name.err"
  if($LASTEXITCODE){throw "$name capture exited $LASTEXITCODE"}
 } catch {
  "$name $_" | Add-Content "$OutputDirectory\errors.log"
  throw
 } finally {
  if(!$p.HasExited){
   [TestRole]::Visit($p.Id,$false)
   "$name closed=$($p.WaitForExit(10000))"|Add-Content "$OutputDirectory\close.txt"
  }
 }
}


