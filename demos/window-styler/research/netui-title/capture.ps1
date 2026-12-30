# Reads one blank document in an isolated test process. No changes to document
# contents, installed templates or pre-existing application windows.
param(
    [Parameter(Mandatory)][string]$Binary,
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet("flow","session","controller","file-flow","file-session","release-container","skin-reset","reading-reset","open-file","open-mirror")][string]$Mode = "flow",
    [string]$FlowHost
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class NetUIRead {
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(int thread);
    [DllImport("kernel32.dll")] static extern int GetCurrentThreadId();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(
        IntPtr h,int attr,StringBuilder name,int len,out int bytes);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(
        IntPtr parent,IntPtr last,string cls,string title);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h,out int process);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
    public static bool Isolated() {
        var name=new StringBuilder(256);
        int bytes;
        return GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,name,512,out bytes) &&
            name.ToString().StartsWith("WindowChanger-Capture-",StringComparison.Ordinal);
    }
    public static IntPtr OwnFrame(int pid) {
        IntPtr h=IntPtr.Zero;
        int current;
        while((h=FindWindowEx(IntPtr.Zero,h,"OpusApp",null))!=IntPtr.Zero) {
            GetWindowThreadProcessId(h,out current);
            if(current==pid && IsWindowVisible(h))return h;
        }
        return IntPtr.Zero;
    }
}
"@
if (![NetUIRead]::Isolated()) {throw 'Use IsolatedDesktopRunner --inactive'}
if (Get-Process -Name WINWORD -ErrorAction SilentlyContinue) {throw 'Existing Office session left untouched'}
$root = [IO.Directory]::CreateDirectory($Output).FullName
$parent = Split-Path $PSScriptRoot -Parent
$python = (Get-Command python.exe).Source
if ($Mode -in 'file-session','release-container','skin-reset','reading-reset') { $env:WC_NETUI_TRACE = $root }
if ($Mode -eq 'release-container') { $env:WC_NETUI_RELEASE_TEST = '1' }
$launch = [Diagnostics.ProcessStartInfo]::new($Binary, '/a /q /w')
$launch.UseShellExecute = $false
$proc = [Diagnostics.Process]::Start($launch)
try {
    [void]$proc.WaitForInputIdle(9000)
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    do {
        $frame = [NetUIRead]::OwnFrame($proc.Id)
        if ($frame -ne [IntPtr]::Zero) {break}
        if ($proc.HasExited -or [DateTime]::UtcNow -gt $deadline) {throw 'Missing owned document frame'}
        Start-Sleep -Milliseconds 150
    } while ($true)
    [void]$proc.WaitForInputIdle(3000)
    Write-Output "frame=$frame pid=$($proc.Id) version=$((Get-Item $Binary).VersionInfo.FileVersion)"
    if ($Mode -eq 'file-flow') {
        & "$PSScriptRoot/file-page.ps1" $frame $proc.Id "$root/file-roles.json"
    }
    & $python -B "$parent/office-tree.py" --hwnd $frame --out "$root/office-tree.json"
    if ($LASTEXITCODE) {throw 'Unable to read NetUI tree'}
    if (!$FlowHost) {
        & $python -B "$parent/office-metadata.py" --hwnd $frame --max-objects 1000 --out "$root/office-metadata.json"
        if ($LASTEXITCODE) {throw 'Unable to read metadata'}
    }
    $window = [System.Windows.Automation.AutomationElement]::FromHandle($frame)
    $walker = [System.Windows.Automation.TreeWalker]::RawViewWalker
    $rows = [Collections.Generic.List[object]]::new()
    $probes = [Collections.Generic.List[string]]::new()
    function ReadNetUIBranch($item, $depth, $parentIndex) {
        if ($depth -gt 10 -or $rows.Count -ge 420) { return }
        $current = $item.Current
        $id = $rows.Count
        $role = $current.ControlType.ProgrammaticName.Split('.')[-1]
        if ($current.ClassName -eq 'NetUIAppFrameHelper' -and $role -eq 'Button' -and !$current.IsOffscreen) {
            $key = $item.GetRuntimeId()
            $box = $current.BoundingRectangle
            if ($key.Length -eq 5 -and $key[2] -eq 4 -and !$box.IsEmpty) {
                # Test input from the installed control itself. Never used for placement.
                $node = ([long]$key[4] -shl 32) -bor ([long]$key[3] -band 4294967295)
                $x = [int]($box.Left + $box.Width / 2)
                $y = [int]($box.Top + $box.Height / 2)
                $probes.Add("$node $x $y")
            }
        }
        $rows.Add([ordered]@{
            parent=$parentIndex; role=$role; class=$current.ClassName; automation=$current.AutomationId
            framework=$current.FrameworkId; hwnd=$current.NativeWindowHandle; offscreen=$current.IsOffscreen
            runtime=$item.GetRuntimeId(); enabled=$current.IsEnabled
        })
        if ($role -in 'Document','List','Tab','Table','Tree','DataGrid','ToolBar','Button','Edit') { return }
        $next = $walker.GetFirstChild($item)
        while ($next -and $rows.Count -lt 420) {
            ReadNetUIBranch $next ($depth+1) $id
            $next = $walker.GetNextSibling($next)
        }
    }
    ReadNetUIBranch $window 0 -1
    $rows | ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 -LiteralPath "$root/accessibility.json"
    Write-Output "accessible=$($rows.Count)"
    if ($FlowHost -and $Mode -in 'session','controller','file-session','release-container','skin-reset','reading-reset','open-file','open-mirror') {
        if ([NetUIRead]::OwnFrame($proc.Id) -ne $frame) {throw 'Owned frame replaced'}
        & $python -B "$PSScriptRoot/session.py" $FlowHost $frame $root $Mode
        if ($LASTEXITCODE) {throw 'NetUI session failed'}
    } elseif ($FlowHost) {
        if ([NetUIRead]::OwnFrame($proc.Id) -ne $frame) {throw 'Owned frame replaced'}
        $inputFile = Join-Path (Split-Path $FlowHost -Parent) "office-input-$($proc.Id).txt"
        $probes | Set-Content -Encoding ASCII -LiteralPath $inputFile
        & $FlowHost $frame
        $code = $LASTEXITCODE
        foreach ($part in 'readonly','flow') {
            $file = Join-Path (Split-Path $FlowHost -Parent) "office-$part-$($proc.Id).json"
            if (Test-Path -LiteralPath $file) {Copy-Item -LiteralPath $file -Destination "$root/$part.json"}
        }
        if ($code) {throw "Flow host reported $code"}
        & $python -B "$parent/office-tree.py" --hwnd $frame --out "$root/restored.json"
        if ($LASTEXITCODE) {throw 'Unable to read restored tree'}
        & $python -B "$PSScriptRoot/verify.py" $root
        if ($LASTEXITCODE) {throw 'Native title input, layout or restoration mismatch'}
    }
} finally {
    if (!$proc.HasExited) {
        $own = [NetUIRead]::OwnFrame($proc.Id)
        if ($own -ne [IntPtr]::Zero) {
            [void][NetUIRead]::PostMessage($own, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
            [void]$proc.WaitForExit(5000)
        }
    }
    if (!$proc.HasExited -and $Mode -in 'session','controller','file-session','release-container','skin-reset','reading-reset','open-file','open-mirror') { [void]$proc.WaitForExit(4000) }
    Write-Output "exited=$($proc.HasExited)"
    $proc.Dispose()
}
