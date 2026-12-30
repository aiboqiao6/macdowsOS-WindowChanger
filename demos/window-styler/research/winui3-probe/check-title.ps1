param([Parameter(Mandatory=$true)][string]$Release, [switch]$CustomOnly, [switch]$SparseOnly)
$ErrorActionPreference='Stop'
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class XamlTitleCheck {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr hwnd, StringBuilder name, int length);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h,uint m,IntPtr w,IntPtr l,uint flags,uint ms,out IntPtr result);
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr h,int index);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h,uint command);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    delegate bool Visitor(IntPtr h,IntPtr unused);
    [DllImport("user32.dll")] static extern bool EnumThreadWindows(uint thread,Visitor visit,IntPtr unused);
    public static IntPtr OwnedTool(IntPtr owner) {
        uint pid;
        var thread=GetWindowThreadProcessId(owner,out pid);
        IntPtr result=IntPtr.Zero;
        int count=0;
        EnumThreadWindows(thread, delegate(IntPtr h,IntPtr unused) {
            if (!IsWindowVisible(h) || GetWindow(h,4)!=owner) return true;
            var name=new StringBuilder(128);
            GetClassName(h,name,128);
            if (name.ToString()=="WinUIDesktopWin32WindowClass") { ++count; result=h; }
            return true;
        },IntPtr.Zero);
        if (count!=1) throw new InvalidOperationException("Expected one owned fixture window");
        return result;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Title {
        public int size,left,top,right,bottom;
        [MarshalAs(UnmanagedType.ByValArray,SizeConst=6)] public int[] state;
    }
    [DllImport("user32.dll")] static extern bool GetTitleBarInfo(IntPtr h,ref Title title);
    public static bool Hidden(IntPtr h) {
        var title=new Title { size=Marshal.SizeOf(typeof(Title)), state=new int[6] };
        if (!GetTitleBarInfo(h,ref title)) throw new InvalidOperationException("No fixture title");
        return (title.state[0]&0x8000)!=0;
    }
}
"@
function Send-Fixture([long]$Command,[uint32]$Message=0x8028) {
    $reply=[IntPtr]::Zero
    if (![XamlTitleCheck]::SendMessageTimeout($hwnd,$Message,[IntPtr]$Command,[IntPtr]::Zero,2,2500,[ref]$reply)) {
        throw "No response to $Message/$Command"
    }
    $reply.ToInt64()
}
function Assert-Title([string]$Name,[long]$Actual,[long]$Expected) {
    if($Actual -ne $Expected) {throw "$Name returned $Actual, expected $Expected"}
    Write-Output "$Name OK"
}
function Wait-FixtureResult([string]$Name,[int]$Command,[int]$Expected) {
    $timeout=[DateTime]::UtcNow.AddSeconds(3)
    do {
        Start-Sleep -Milliseconds 40
        $status=Send-Fixture $Command
    } until($status -eq $Expected -or [DateTime]::UtcNow -gt $timeout)
    Assert-Title $Name $status $Expected
}
$registered=(Get-Content (Join-Path $Release 'adapters.ini') | Where-Object {$_ -match '^File=MacdowsWinUI3Inline-'}).Substring(5)
$env:MACDOWS_WINUI3_FIXTURE_DLL=Join-Path $Release $registered
$detach=[XamlTitleCheck]::RegisterWindowMessage('Macdows.WindowStyler.Detach.v1')
foreach($mode in 'native','custom') {
    if(($CustomOnly -or $SparseOnly) -and $mode -eq 'native'){continue}
    $arguments="--$mode-controls --unmarked"
    if($SparseOnly){ $arguments+=' --sparse-custom' }
    $fixture=Start-Process -FilePath (Join-Path $Release 'WinUI3InlineTarget.exe') -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try {
        $timeout=[DateTime]::UtcNow.AddSeconds(8)
        do {
            Start-Sleep -Milliseconds 100
            $fixture.Refresh()
            $hwnd=$fixture.MainWindowHandle
        } until($hwnd -ne 0 -or $fixture.HasExited -or [DateTime]::UtcNow -gt $timeout)
        if(!$hwnd){throw "No fixture window $mode, exit $($fixture.ExitCode)"}
        $name=New-Object Text.StringBuilder 128
        [void][XamlTitleCheck]::GetClassName($hwnd,$name,128)
        Write-Output "$mode $name"
        $style=[XamlTitleCheck]::GetWindowLong($hwnd,-16)
        if($mode -eq 'native'){
            Assert-Title 'native caption untouched' (Send-Fixture 9) 50
            continue
        }
        if($name.ToString() -ne 'WinUIDesktopWin32WindowClass'){throw 'Registered framework class does not match'}
        Assert-Title 'probe' (Send-Fixture 9) 0
        Assert-Title 'attach' (Send-Fixture 10) 0
        Assert-Title 'left column and suppression' (Send-Fixture 13) 7
        Assert-Title 'caption refresh' (Send-Fixture 16) 7
        Assert-Title 'watch original button properties' (Send-Fixture 18) 1
        if($SparseOnly){
            Assert-Title 'reversed Maximize and Close, original binding' (Send-Fixture 26) 1
            Assert-Title 'collapse bound maximize before rendering' (Send-Fixture 27) 1
            Assert-Title 'restore bound maximize without reacquisition' (Send-Fixture 28) 1
            Assert-Title 'invoke second light' (Send-Fixture 29) 1
            Wait-FixtureResult 'second light maximizes without minimize role' 30 1
            Assert-Title 'invoke after window state change' (Send-Fixture 29) 1
            Wait-FixtureResult 'second light restores' 30 0
            Assert-Title 'attach owned close-only before activation' (Send-Fixture 31) 0
            Wait-FixtureResult 'owned first render left, disabled originals, independent help' 32 2
            $tool=[XamlTitleCheck]::OwnedTool($hwnd)
            Assert-Title 'owned tool has no system title actions' ([XamlTitleCheck]::Hidden($tool)) 1
            Assert-Title 'parent keeps suppression after zoom' ([XamlTitleCheck]::Hidden($hwnd)) 1
            Assert-Title 'invoke owned close' (Send-Fixture 33) 1
            Wait-FixtureResult 'owned close veto, parent retained' 34 1
            Assert-Title 'restore owned controls before close' (Send-Fixture 35) 1
            Wait-FixtureResult 'parent title survived without releasing original buttons' 39 1
            Assert-Title 'detach' (Send-Fixture $hwnd.ToInt64() $detach) 0x4d414357
            Assert-Title 'original sources and binding restored' (Send-Fixture 36) 1
            Assert-Title 'original frame restored' ([XamlTitleCheck]::GetWindowLong($hwnd,-16)) $style
            Assert-Title 'duplicate name' (Send-Fixture 37) 0
            Assert-Title 'reject duplicate close' (Send-Fixture 9) 50
            Assert-Title 'unrelated action' (Send-Fixture 38) 0
            Assert-Title 'keep mixed group untouched' (Send-Fixture 9) 50
            continue
        }
        foreach($action in 14,15,1) {
            if ($action -eq 1) { Assert-Title 'mirror retained strip without showing or enabling originals' (Send-Fixture 19) 1 }
            Assert-Title "change $action" (Send-Fixture $action) 0
            $timeout=[DateTime]::UtcNow.AddSeconds(2)
            do {
                Start-Sleep -Milliseconds 40
                $frame=Send-Fixture 12
            } until($frame -ne 0 -or [DateTime]::UtcNow -gt $timeout)
            Assert-Title "first render $action" $frame 15
        }
        Assert-Title 'detach' (Send-Fixture $hwnd.ToInt64() $detach) 0x4d414357
        Assert-Title 'original buttons restored' (Send-Fixture 13) 0
        Assert-Title 'fixed column' (Send-Fixture 20) 0
        Assert-Title 'fixed-only page rejected' (Send-Fixture 9) 50
        Assert-Title 'split body' (Send-Fixture 21) 0
        Assert-Title 'sidebar title rejected' (Send-Fixture 9) 50
        Assert-Title 'span body' (Send-Fixture 22) 0
        Assert-Title 'spanning title accepted' (Send-Fixture 9) 0
        foreach($guard in 23,24,25) {
            Assert-Title "set guard $guard" (Send-Fixture $guard) 0
            Assert-Title "reject clip, transform or body row $guard" (Send-Fixture 9) 50
            Assert-Title "guard $guard preserved controls" (Send-Fixture 13) 0
        }
        Assert-Title 'styles preserved' ([XamlTitleCheck]::GetWindowLong($hwnd,-16)) $style
    } finally {
        if(!$fixture.HasExited){[void]$fixture.CloseMainWindow(); if(!$fixture.WaitForExit(2500)){$fixture.Kill()}}
        $fixture.Dispose()
    }
}
