#NoTrayIcon
; The desktop runner supplies a new output file and optionally a test DLL.
; Only the sample form's client controls use AutoIt's normal fixed layout.
Global $log = FileOpen($CmdLine[1], 2 + 256)
If $log = -1 Then Exit 2
Global $main = GUICreate("Sample form", 530, 280)
Global $input = GUICtrlCreateInput("Draft", 20, 25, 270)
Global $apply = GUICtrlCreateButton("Apply", 20, 75, 90)
Global $radio = GUICtrlCreateRadio("Mode", 20, 125, 100)
Global $group = GUICtrlCreateGroup("Options", 10, 5, 310, 170)
Global $user = DllOpen("user32.dll")
Global $checks = 0

Func NameOf($h)
    Local $r = DllCall($user, "int", "GetClassNameW", "hwnd", $h, "wstr", "", "int", 128)
    Return $r[2]
EndFunc

Func Style($h, $index = -16)
    Local $r = DllCall($user, "dword", "GetWindowLongW", "hwnd", $h, "int", $index)
    Return $r[0]
EndFunc

Func Report($h)
    FileWriteLine($log, NameOf($h) & " style=" & Hex(Style($h)) & " ex=" & Hex(Style($h, -20)))
EndFunc

FileWriteLine($log, @AutoItVersion & " x64=" & @AutoItX64)
Report($main)
Report(GUICtrlGetHandle($input))
Report(GUICtrlGetHandle($apply))
Report(GUICtrlGetHandle($radio))
Report(GUICtrlGetHandle($group))
FileFlush($log)
If $CmdLine[0] = 1 Then
    GUISetState(@SW_SHOW, $main)
    While GUIGetMsg() <> -3
    WEnd
    Exit
EndIf

Global $owner = GUICreate("Test controller")
Global $dll = DllOpen($CmdLine[2])
Global Const $prefix = "Macdows.WindowStyler."
Global $detach = DllCall($user, "uint", "RegisterWindowMessageW", "wstr", $prefix & "Detach.v1")

Func Check($ok, $text)
    If Not $ok Then
        FileWriteLine($log, "FAIL " & $text)
        Exit 1
    EndIf
    $checks += 1
    FileWriteLine($log, "PASS " & $text)
    FileFlush($log)
EndFunc

Func Message($h, $id, $w = 0, $l = 0)
    Local $r = DllCall($user, "lresult", "SendMessageW", "hwnd", $h, "uint", $id, "wparam", $w, "lparam", $l)
    Return $r[0]
EndFunc

Func Mark($h, $name)
    DllCall($user, "bool", "SetPropW", "hwnd", $h, "wstr", $prefix & $name, "hwnd", $owner)
EndFunc

Func Geometry($h)
    Local $frame = DllStructCreate("long l;long t;long r;long b")
    Local $client = DllStructCreate("long l;long t;long r;long b")
    Local $r = DllCall("dwmapi.dll", "long", "DwmGetWindowAttribute", "hwnd", $h, "dword", 9, "struct*", $frame, "dword", 16)
    Check($r[0] = 0, "read original frame")
    DllCall($user, "bool", "GetClientRect", "hwnd", $h, "struct*", $client)
    Local $dims = (DllStructGetData($frame,3)-DllStructGetData($frame,1)) & "x" & (DllStructGetData($frame,4)-DllStructGetData($frame,2)) & "/" & DllStructGetData($client,3) & "x" & DllStructGetData($client,4)
    FileWriteLine($log, "frame/client=" & $dims)
    Return $dims
EndFunc

Func Attach($h)
    Local $before = Geometry($h)
    Local $ctx = DllStructCreate("uint size;uint abi;hwnd target;hwnd owner;ulong_ptr adapter")
    DllStructSetData($ctx, 1, DllStructGetSize($ctx))
    DllStructSetData($ctx, 2, 0x10000)
    DllStructSetData($ctx, 3, $h)
    DllStructSetData($ctx, 4, $owner)
    DllStructSetData($ctx, 5, 301)
    Mark($h, "Request.v1")
    Mark($h, "PendingShow.v1")
    Local $entry = @AutoItX64 ? "MacdowsTitleLayoutAttachV1" : "_MacdowsTitleLayoutAttachV1@4"
    Local $r = DllCall($dll, "dword", $entry, "struct*", $ctx)
    Check(@error = 0, "adapter entry")
    Check($r[0] = 0 And Not BitAND(Style($h), 0x10000000), "hidden attach code " & $r[0])
    DllCall($user, "handle", "RemovePropW", "hwnd", $h, "wstr", $prefix & "PendingShow.v1")
    GUISetState(@SW_SHOW, $h)
    Check(Geometry($h) = $before, "unchanged frame and client")
EndFunc

Func MenuOf($h)
    Local $r = DllCall($user, "handle", "GetMenu", "hwnd", $h)
    Return $r[0]
EndFunc

Func Row($h, $lights)
    Local $menu = MenuOf($h)
    Local $count = DllCall($user, "int", "GetMenuItemCount", "handle", $menu)
    If $count[0] <> $lights + 1 Or BitAND(Style($h), 0xC00000) <> 0x800000 Then Return False
    Local $previous, $rect = DllStructCreate("long x;long y;long right;long bottom")
    Local $frame = DllStructCreate("long x;long y;long right;long bottom")
    Local $attr = DllCall("dwmapi.dll", "long", "DwmGetWindowAttribute", "hwnd", $h, "dword", 9, "struct*", $frame, "dword", 16)
    Local $point = DllCall($user, "bool", "PhysicalToLogicalPointForPerMonitorDPI", "hwnd", $h, "struct*", $frame)
    Local $diag = DllCall($user, "uint", "RegisterWindowMessageW", "wstr", $prefix & "Diagnostics.v1")
    Local $dpi = DllCall($user, "uint", "GetDpiForWindow", "hwnd", $h)
    If $attr[0] <> 0 Or Not $point[0] Then Return False
    For $i = 0 To $lights
        Local $pos = BitAND(Style($h, -20), 0x400000) ? $lights - $i : $i
        Local $id = DllCall($user, "uint", "GetMenuItemID", "handle", $menu, "int", $pos)
        Local $want = ($i = $lights) ? 0xEFA3 : 0xEFA0 + $i
        Local $r = DllCall($user, "bool", "GetMenuItemRect", "hwnd", $h, "handle", $menu, "uint", $pos, "struct*", $rect)
        If Not $r[0] Or $id[0] <> $want Or DllStructGetData($rect, 3) <= DllStructGetData($rect, 1) Then Return False
        If $i > 0 And DllStructGetData($rect, 1) < $previous Then Return False
        If $i < 3 Then
            Local $x = Message($h, $diag[0], 16, $i) - DllStructGetData($frame, 1)
            Local $flags = DllCall($user, "uint", "GetMenuState", "handle", $menu, "uint", $pos, "uint", 0x400)
            FileWriteLine($log, "lamp=" & $x & " dpi=" & $dpi[0] & " flags=" & $flags[0])
            If Abs($x - Round((18 + $i * 20) * $dpi[0] / 96)) > 1 Then Return False
            If $i > 0 And (BitAND($flags[0], 3) <> 0) = (BitAND(Style($h), ($i = 1 ? 0x20000 : 0x10000)) <> 0) Then Return False
        EndIf
        $previous = DllStructGetData($rect, 3)
    Next
    Return True
EndFunc

Func Activate($h, $id)
    Message($h, 0x211)
    Message($h, 0x11F, BitOR($id, 0x80000000), MenuOf($h))
    Message($h, 0x11F, 0xFFFF0000)
    Message($h, 0x212)
    Message($h, 0x111, $id)
EndFunc

Func Restore($h)
    Check(Message($h, $detach[0], $owner) = 0x4D414357 And Not MenuOf($h) And BitAND(Style($h), 0xC00000) = 0xC00000, "restore original caption")
    DllCall($user, "handle", "RemovePropW", "hwnd", $h, "wstr", $prefix & "Request.v1")
EndFunc

Func ExpectEvent($h, $id)
    Local $start = TimerInit()
    Do
        Local $msg = GUIGetMsg(1)
        If $msg[0] = $id Then Return $msg[1] = $h
    Until TimerDiff($start) > 750
    Return False
EndFunc

Check($dll <> -1, "load menu adapter")
Global $origEx = Style($main, -20)
Global $origStyle = Style($main)
Global $fixedGeometry = Geometry($main)
Attach($main)
Check(Row($main, 3), "left row on first show")
Activate($main, 0xEFA2)
Check(Not BitAND(WinGetState($main), 32), "fixed maximize disabled")
Message(GUICtrlGetHandle($apply), 0xF5)
Check(ExpectEvent($main, $apply) And GUICtrlRead($input) = "Draft", "business action and original text")
WinSetTitle($main, "", "Updated form")
Message($main, 0x31A)
Check(Row($main, 3), "title and theme refresh")
Global $ex = Style($main, -20)
DllCall($user, "long", "SetWindowLongW", "hwnd", $main, "int", -20, "long", BitOR($ex, 0x400000))
Message($main, 0x31A)
Check(Row($main, 3), "mirrored physical left")
DllCall($user, "long", "SetWindowLongW", "hwnd", $main, "int", -20, "long", $ex)
GUISetStyle(0xCF0000, $ex, $main)
Check(Row($main, 3), "resizable with maximize")
Activate($main, 0xEFA2)
Check(BitAND(WinGetState($main), 32), "maximize")
Activate($main, 0xEFA2)
Check(Not BitAND(WinGetState($main), 32) And Row($main, 3), "restore from maximized")
GUISetStyle($origStyle, $origEx, $main)
Check(Row($main, 3) And Geometry($main) = $fixedGeometry, "original fixed frame after resize")
GUISetStyle(0xCF0000, $origEx, $main)
Check(Row($main, 3), "second resizable frame")
Global $child = GUICreate("Child form", 330, 170, -1, -1, 0xC80000, -1, $main)
Global $edit = GUICtrlCreateInput("Child input", 20, 25, 270)
Global $cancel = GUICtrlCreateButton("Cancel", 20, 75, 90)
Report($child)
Attach($child)
Check(Row($child, 3), "only close enabled")
Activate($child, 0xEFA1)
Activate($child, 0xEFA2)
Check(Not BitAND(WinGetState($child), 48), "disabled pair inert")
Activate($child, 0xEFA0)
Check(ExpectEvent($child, -3) And WinExists($child) And GUICtrlRead($edit) = "Child input", "owned close veto")
Restore($child)
GUIDelete($child)
Activate($main, 0xEFA0)
Check(ExpectEvent($main, -3) And Row($main, 3), "parent close veto")
Restore($main)
Check(Style($main, -20) = $origEx, "original extended frame restored")
Check(GUICtrlRead($input) = "Draft" And BitAND(Style($main), 0xCF0000) = 0xCF0000, "latest style and text retained")
FileWriteLine($log, "checks=" & $checks & " failures=0")
GUIDelete($main)
GUIDelete($owner)
