param(
    [Parameter(Mandatory=$true)][string]$RuntimeDirectory,
    [Parameter(Mandatory=$true)][string]$FixtureExecutable,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [string]$DotNetExecutable = "",
    [switch]$ActionsOnly
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class AvaloniaTestNative {
 [StructLayout(LayoutKind.Sequential)] public struct R {public int left,top,right,bottom;}
 [StructLayout(LayoutKind.Sequential)] public struct P {public int x,y;}
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out R r);
 [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern bool GetCursorPos(out P p);
 [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,uint x,uint y,uint data,UIntPtr extra);
 [StructLayout(LayoutKind.Sequential)] struct MouseInput { public int x,y; public uint data,flags,time; public UIntPtr extra; }
 [StructLayout(LayoutKind.Sequential)] struct KeyInput { public ushort key,scan; public uint flags,time; public UIntPtr extra; }
 [StructLayout(LayoutKind.Explicit)] struct InputData {
    [FieldOffset(0)] public MouseInput mouse;
    [FieldOffset(0)] public KeyInput keyboard;
 }
 [StructLayout(LayoutKind.Sequential)] struct Input { public uint type; public InputData data; }
 [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint count,Input[] inputs,int size);
 public static void TypeCharacter(char character) {
    var key = new Input { type=1, data=new InputData { keyboard=new KeyInput { scan=character, flags=4 } } };
    var release = key;
    release.data.keyboard.flags |= 2;
    if (SendInput(2,new[] { key,release },Marshal.SizeOf(typeof(Input))) != 2)
        throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
 }
 [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint relation);
 [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr h);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr GetProp(IntPtr h,string n);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string s);
 [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h,uint m,IntPtr w,IntPtr l,uint f,uint t,out UIntPtr r);
 public static long Send(IntPtr h,uint m,long w=0,long l=0){UIntPtr r; if(SendMessageTimeout(h,m,(IntPtr)w,(IntPtr)l,2,3000,out r)==IntPtr.Zero)throw new Exception("Window message timed out");return unchecked((long)r.ToUInt64());}
 public static bool Ready(IntPtr h){return Send(h,RegisterWindowMessage("Macdows.WindowStyler.Query.v1"))==0x4d414357;}
}
'@
[void][AvaloniaTestNative]::SetProcessDpiAwarenessContext([IntPtr](-4))
$foreground=[AvaloniaTestNative]::GetForegroundWindow()
$cursor=[AvaloniaTestNative+P]::new();[void][AvaloniaTestNative]::GetCursorPos([ref]$cursor)
$results=[Collections.Generic.List[object]]::new()
function Until([string]$Name,[scriptblock]$Test) {
    $deadline=[DateTime]::UtcNow.AddSeconds(10)
    do { try {if (& $Test) {$script:checks.Add($Name);return}} catch {} ; Start-Sleep -Milliseconds 100 } while([DateTime]::UtcNow -lt $deadline)
    throw "Assertion failed: $Name"
}
function Status {Get-Content -LiteralPath (Join-Path $out "status.json") -Raw | ConvertFrom-Json}
function Command($Data) {$script:sequence++;$Data.id=$script:sequence;$Data|ConvertTo-Json -Compress|Set-Content -LiteralPath (Join-Path $out "command.json") -Encoding UTF8}
function CheckOwnedWindow {
    Command @{action="open-owned"}
    $childOutput = Join-Path $out "owned"
    $childReadyFile = Join-Path $childOutput "ready.json"
    $childStateFile = Join-Path $childOutput "status.json"
    Until "the fixture creates an independently rendered owned window" {
        Test-Path -LiteralPath $childReadyFile
    }
    $childReady = Get-Content -LiteralPath $childReadyFile -Raw | ConvertFrom-Json
    $child = [IntPtr]([long]$childReady.hwnd)
    Until "the original title search editor is laid out before attachment" {
        $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
        $state.searchPoint.X -ne 0 -and $state.searchPoint.Y -ne 0 -and
            ($state.originalDialogControls -join ',') -eq 'CloseButton'
    }
    $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
    ClickPoint $state.searchPoint.X $state.searchPoint.Y $child
    Until "the original title search editor can receive focus before attachment" {
        (Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json).searchFocused
    }
    $ownedWorker = Start-Process -FilePath (Join-Path $RuntimeDirectory "StylerTests.exe") -ArgumentList @("--inline-lease-worker",$child.ToInt64()) -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $out "owned-worker.log")
    try {
        Until "the owned window installs its own title lights and keeps its owner" {
            $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
            [AvaloniaTestNative]::Ready($child) -and [AvaloniaTestNative]::GetWindow($child,4) -eq $h -and
                $state.lightsAttached -and $state.lightLeft -eq $state.left -and -not $state.originalVisible -and
                -not $state.originalEnabled -and (Status).lightsAttached
        }
        Until "the owned dialog keeps only its original close action available" {
            (Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json).visibleLights -eq 1
        }
        $childCommand = Join-Path $childOutput "command.json"
        @{action="caption-close-enabled";value=$false;id=1} | ConvertTo-Json -Compress |
            Set-Content -LiteralPath $childCommand -Encoding UTF8
        Until "the red light follows the app disabling its original close button" {
            $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
            $state.lastCommand -eq 1 -and -not $state.enabled[0] -and $state.visibleLights -eq 1
        }
        @{action="caption-close-enabled";value=$true;id=2} | ConvertTo-Json -Compress |
            Set-Content -LiteralPath $childCommand -Encoding UTF8
        Until "the red light becomes available when the app reenables its close button" {
            $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
            $state.lastCommand -eq 2 -and $state.enabled[0] -and $state.visibleLights -eq 1
        }
        Until "the original title search editor retains keyboard focus during attachment" {
            (Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json).searchFocused
        }
        if ([AvaloniaTestNative]::GetForegroundWindow() -ne $child) { throw "The owned window did not acquire keyboard input." }
        [AvaloniaTestNative]::TypeCharacter([char]"t")
        Until "keyboard input reaches the owned window's original title search field" {
            $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
            $state.searchText -eq "t" -and $state.lightsAttached
        }

    } finally {
        if (-not $ownedWorker.HasExited) { $ownedWorker.Kill(); $ownedWorker.WaitForExit() }
    }
    Until "detaching the owned window restores only its own title" {
        $state = Get-Content -LiteralPath $childStateFile -Raw | ConvertFrom-Json
        $state.originalVisible -and $state.originalEnabled -and -not $state.lightsAttached -and $state.searchText -eq "t" -and $state.searchFocused -and
            ($state.originalDialogControls -join ',') -eq 'CloseButton' -and
            [AvaloniaTestNative]::GetWindow($child,4) -eq $h -and (Status).lightsAttached
    }
    @{action="close";id=3} | ConvertTo-Json -Compress | Set-Content -LiteralPath (Join-Path $childOutput "command.json") -Encoding UTF8
    Until "the original owned window closes" {-not [AvaloniaTestNative]::IsWindow($child)}
}
function CheckFirstTitleRender([string]$Mode,[string]$State,[bool]$DefaultTitle,[bool]$Attached) {
    $ownerProperty = "Macdows.WindowStyler.Owner.v1"
    $owner = [AvaloniaTestNative]::GetProp($h,$ownerProperty)
    Command @{action="frame";mode=$Mode}
    $snapshot = Join-Path $out "frame-$sequence.json"
    Until "$Mode has the expected controls at the first title render" {
        $frame = Get-Content -LiteralPath $snapshot -Raw | ConvertFrom-Json
        $controlsMatch = if ($Attached) {
            $frame.lightsWidth -gt 0 -and -not $frame.originalVisible -and -not $frame.originalEnabled -and
                -not $frame.originalHitTest -and
                (($DefaultTitle -and $frame.navigationRow -eq 0 -and $frame.navigationRows -eq 2) -or
                 (!$DefaultTitle -and $frame.navigationRow -eq 1 -and $frame.navigationRows -eq 1))
        } else {
            $frame.originalEnabled -and $frame.originalHitTest -and
                $frame.navigationRow -eq 0 -and $frame.navigationRows -eq 2
        }
        $frame.state -eq $State -and $frame.defaultTitle -eq $DefaultTitle -and
            $frame.lightsAttached -eq $Attached -and $controlsMatch -and
            $owner -ne [IntPtr]::Zero -and [AvaloniaTestNative]::GetProp($h,$ownerProperty) -eq $owner
    }
}
function ClickPoint([int]$X,[int]$Y,[IntPtr]$Window = $h) {
    [void][AvaloniaTestNative]::SetForegroundWindow($Window);Start-Sleep -Milliseconds 150
    [void][AvaloniaTestNative]::SetCursorPos($X,$Y);[AvaloniaTestNative]::mouse_event(2,0,0,0,[UIntPtr]::Zero)
    Start-Sleep -Milliseconds 70;[AvaloniaTestNative]::mouse_event(4,0,0,0,[UIntPtr]::Zero)
}
function ClickLight([int]$Index) {
    $point=(Status).lightPoints[$Index]
    if (-not $point) { throw "Fixture button $Index unavailable" }
    ClickPoint $point.X $point.Y
}
function Attach {
    $script:worker=Start-Process -FilePath (Join-Path $RuntimeDirectory "StylerTests.exe") -ArgumentList @("--inline-lease-worker",$h.ToInt64()) -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $out ("worker-"+$sequence+".log"))
    Until "original-tree attachment acknowledged" {[AvaloniaTestNative]::Ready($h)}
}
function StopWorker {if($script:worker -and -not $script:worker.HasExited){$script:worker.Kill();$script:worker.WaitForExit()};$script:worker=$null}
function Capture([string]$Name) {
    [void][AvaloniaTestNative]::SetForegroundWindow($h);Start-Sleep -Milliseconds 400
    $r=[AvaloniaTestNative+R]::new();[void][AvaloniaTestNative]::GetWindowRect($h,[ref]$r)
    $bitmap=[Drawing.Bitmap]::new(($r.right-$r.left),($r.bottom-$r.top));$graphics=[Drawing.Graphics]::FromImage($bitmap)
    try {$graphics.CopyFromScreen($r.left,$r.top,0,0,$bitmap.Size);$bitmap.Save((Join-Path $out ($Name+".png")),[Drawing.Imaging.ImageFormat]::Png)} finally {$graphics.Dispose();$bitmap.Dispose()}
}
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
try { foreach($theme in @("dark")) {
    $out=Join-Path $OutputDirectory $theme;New-Item -ItemType Directory -Path $out -Force|Out-Null
    $sequence=0;$checks=[Collections.Generic.List[string]]::new();$fixture=$null;$worker=$null
    try {
        $fixtureArguments=@(('--fixture-output="'+$out+'"'),("--fixture-"+$theme))
        $fixtureProgram=$FixtureExecutable
        if($DotNetExecutable){$fixtureProgram=$DotNetExecutable;$fixtureArguments=@(('"'+$FixtureExecutable+'"'))+$fixtureArguments}
        $fixture=Start-Process -FilePath $fixtureProgram -ArgumentList $fixtureArguments -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $out "fixture-error.log")
        Until "fixture rendered" {Test-Path (Join-Path $out "ready.json")}
        $ready=Get-Content (Join-Path $out "ready.json") -Raw|ConvertFrom-Json;$h=[IntPtr]([long]$ready.hwnd)
        Until "fixture status available" {(Status).state -eq "Normal"}
        $original=Status;Capture "before";Attach
        Until "three lights occupy the title host's physical left edge with the Grid assignments intact" {
            $s=Status
            $s.lightsAttached -and $s.lightLeft -eq $s.left -and $s.columnCount -eq 3 -and
                $s.toolbarColumn -eq 2 -and $s.enabled.Count -eq 3 -and
                $s.navigationRow -eq 1 -and $s.navigationRows -eq 1 -and $s.navigationTopInset -eq 0
        }
        Until "original button group is hidden and disabled" {
            $s=Status
            -not $s.originalVisible -and -not $s.originalEnabled -and -not $s.originalHitTest
        }
        Capture "attached"
        if (-not $ActionsOnly) {
        CheckFirstTitleRender "default-title" "Normal" $true $true
        CheckFirstTitleRender "content-title" "Normal" $false $true
        CheckFirstTitleRender "fullscreen" "FullScreen" $false $false
        CheckFirstTitleRender "content-title" "Normal" $false $true
        CheckOwnedWindow
        Command @{action="move-toolbar";column=1}
        Until "the app can move its original toolbar while attached" {
            $s=Status
            $s.lightsAttached -and $s.toolbarColumn -eq 1 -and $s.toolbarPoint.X -ne $original.toolbarPoint.X
        }
        $point=(Status).toolbarPoint; ClickPoint $point.X $point.Y
        Until "original toolbar still receives mouse input" {(Status).actionCount -eq 1}
        $point=(Status).bodyPoint; ClickPoint $point.X $point.Y
        Until "original navigation content still receives mouse input" {(Status).bodyActionCount -eq 1}
        }
        ClickLight 2; Until "green light maximizes" {[AvaloniaTestNative]::IsZoomed($h) -and (Status).state -eq "Maximized"}
        ClickLight 2; Until "green light restores" {[AvaloniaTestNative]::IsZoomed($h) -eq $false -and (Status).state -eq "Normal"}
        ClickLight 1; Until "yellow light minimizes" {[AvaloniaTestNative]::IsIconic($h)}
        Command @{action="restore"}; Until "fixture restores after minimizing" {(Status).lastCommand -eq $sequence -and (Status).state -eq "Normal" -and -not [AvaloniaTestNative]::IsIconic($h)}
        ClickLight 0; Until "red light reaches the original cancelable Closing handler" {(Status).closeRequests -eq 1}
        Command @{action="rebuild"}
        Until "replacement title Grid binds in the same lease" {
            $s=Status
            $s.rebuilt -eq 1 -and $s.lightsAttached -and -not $s.originalVisible -and $s.Text -eq "Keep this original text"
        }
        Until "first layout completion has lights and suppressed originals" {
            $first=Get-Content -LiteralPath (Join-Path $out "first-rebuild-layout.json") -Raw | ConvertFrom-Json
            $first.rebuilt -eq 1 -and $first.lightsAttached -and $first.originalHidden
        }
        Command @{action="mirror"}
        Until "mirroring retains the physical leading edge" {
            $s=Status
            $s.lastCommand -eq $sequence -and $s.lightsAttached -and $null -ne $s.lightLeft -and [Math]::Abs($s.lightLeft - $s.left) -le 1
        }
        StopWorker
        Until "owner exit restores the original Grid and caption buttons" {
            $s=Status
            $s.originalVisible -and $s.originalEnabled -and $s.originalHitTest -and -not $s.lightsAttached -and
                $s.columnCount -eq 3 -and $s.toolbarColumn -eq 2 -and
                $s.navigationRow -eq 0 -and $s.navigationRows -eq 2 -and $s.navigationTopInset -eq 40 -and
                [AvaloniaTestNative]::GetProp($h,"Macdows.WindowStyler.Owner.v1") -eq [IntPtr]::Zero
        }
        Capture "restored"
        $results.Add(@{theme=$theme;checks=$checks.ToArray();avalonia=$ready.avalonia;fluent=$ready.fluent;passed=$true})
    } finally {
        $checks|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $out "checks.json") -Encoding UTF8
        @{fixturePid=$fixture.Id;fixtureExited=$fixture.HasExited;fixtureExitCode=$(if($fixture.HasExited){$fixture.ExitCode}else{$null});workerPid=$worker.Id}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $out "process-state.json") -Encoding UTF8
        StopWorker;if($fixture -and -not $fixture.HasExited){Command @{action="close"};if(-not $fixture.WaitForExit(5000)){$fixture.Kill();$fixture.WaitForExit()}}
    }
    $results|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $OutputDirectory "progress.json") -Encoding UTF8
 };$results|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $OutputDirectory "done.json") -Encoding UTF8
} catch {$_|Out-String|Set-Content -LiteralPath (Join-Path $OutputDirectory "error.txt") -Encoding UTF8;throw}
finally {[void][AvaloniaTestNative]::SetCursorPos($cursor.x,$cursor.y);[void][AvaloniaTestNative]::SetForegroundWindow($foreground)}
