#Requires AutoHotkey v2.0
#SingleInstance Off
#NoTrayIcon
; Synthetic read-only values only. Never inspect other windows or run scripts.
DetectHiddenWindows true
logPath := A_Args[1]
dllPath := A_Args[2]
owner := Gui()
prefix := "Macdows.WindowStyler."
closes := 0
clicks := 0

Check(ok, label) {
    FileAppend((ok ? "PASS " : "FAIL ") label Chr(10), logPath, "UTF-8-RAW")
    if !ok
        ExitApp(1)
}

Msg(hwnd, m, w := 0, l := 0) {
    return DllCall("SendMessageW", "ptr", hwnd, "uint", m, "uptr", w, "ptr", l, "ptr")
}

Geometry(h) {
    frame := Buffer(16), body := Buffer(16)
    Check(DllCall("dwmapi\DwmGetWindowAttribute", "ptr", h, "uint", 9, "ptr", frame, "uint", 16) == 0
          && DllCall("GetClientRect", "ptr", h, "ptr", body), "read frame and client")
    return Format("{}x{}/{}x{}",NumGet(frame,8,"int")-NumGet(frame,0,"int"),NumGet(frame,12,"int")-NumGet(frame,4,"int"),NumGet(body,8,"int"),NumGet(body,12,"int"))
}

BindForm(form) {
    h := form.Hwnd
    form.Show("Hide AutoSize")
    original := Geometry(h)
    ctx := Buffer(8 + 3*A_PtrSize, 0)
    NumPut("uint", ctx.Size, "uint", 0x10000, "ptr", h, "ptr", owner.Hwnd, "uptr", 301, ctx)
    for key in ["Request.v1", "PendingShow.v1"]
        DllCall("SetPropW", "ptr", h, "str", prefix key, "ptr", owner.Hwnd)
    entry := A_PtrSize == 8 ? "MacdowsTitleLayoutAttachV1" : "_MacdowsTitleLayoutAttachV1@4"
    rc := DllCall(dllPath "\" entry, "ptr", ctx, "uint")
    DllCall("RemovePropW", "ptr", h, "str", prefix "PendingShow.v1", "ptr")
    Check(rc == 0 && !DllCall("IsWindowVisible", "ptr", h), "before show, result " rc)
    form.Show()
    current := Geometry(h)
    Check(original == current, "frame and client " original " to " current)
}

ReturnForm(form) {
    h := form.Hwnd
    detach := DllCall("RegisterWindowMessageW", "str", prefix "Detach.v1", "uint")
    Check(Msg(h, detach, owner.Hwnd) == 0x4D414357 && !MenuOf(h)
          && (WinGetStyle(h) & 0xc00000) == 0xc00000, "native title restored")
    DllCall("RemovePropW", "ptr", h, "str", prefix "Request.v1", "ptr")
}

MenuOf(h) => DllCall("GetMenu", "ptr", h, "ptr")

Row(h, count) {
    bar := MenuOf(h)
    if (WinGetStyle(h) & 0xc00000) != 0x800000 || DllCall("GetMenuItemCount", "ptr", bar) != count + 1
        return false
    rtl := WinGetExStyle(h) & 0x400000
    rect := Buffer(16), frame := Buffer(16)
    diag := DllCall("RegisterWindowMessageW", "str", "Macdows.WindowStyler.Diagnostics.v1", "uint")
    dpi := DllCall("GetDpiForWindow", "ptr", h, "uint")
    if DllCall("dwmapi\DwmGetWindowAttribute", "ptr", h, "uint", 9, "ptr", frame, "uint", 16)
        return false
    if !DllCall("PhysicalToLogicalPointForPerMonitorDPI", "ptr", h, "ptr", frame)
        return false
    loop count + 1 {
        i := A_Index - 1
        pos := rtl ? count - i : i
        id := DllCall("GetMenuItemID", "ptr", bar, "int", pos, "uint")
        if id != (i == count ? 0xefa3 : 0xefa0 + i)
            return false
        if !DllCall("GetMenuItemRect", "ptr", h, "ptr", bar, "uint", pos, "ptr", rect)
            return false
        if i < 3 {
            x := Msg(h,diag,16,i) - NumGet(frame,0,"int")
            if Abs(x - Round((18+i*20)*dpi/96)) > 1
                return false
            flags := DllCall("GetMenuState", "ptr", bar, "uint", pos, "uint", 0x400, "uint")
            if i && ((flags & 3) != 0) == ((WinGetStyle(h) & (i == 1 ? 0x20000 : 0x10000)) != 0)
                return false
        }
        left := NumGet(rect, 0, "int")
        if i && left < lastRight
            return false
        lastRight := NumGet(rect, 8, "int")
        if lastRight <= left
            return false
    }
    return true
}

Activate(h, id) {
    Msg(h, 0x211)
    Msg(h, 0x11F, id | 0x80000000, MenuOf(h))
    Msg(h, 0x11F, 0xFFFF0000)
    Msg(h, 0x212)
    Msg(h, 0x111, id)
    Sleep(40)
}

Veto(*) {
    global closes
    closes += 1
    return true
}

Business(*) {
    global clicks
    clicks += 1
}

try {
    Check(DllCall("LoadLibraryW", "str", dllPath, "ptr"), "adapter loaded")
    main := Gui("+Resize", "Read-only panel")
    main.OnEvent("Close", Veto)
    main.AddText(, "State")
    toggle := main.AddCheckbox("Checked", "Details")
    toggle.OnEvent("Click", Business)
    output := main.AddEdit("r4 w340 ReadOnly", "Unchanged")
    BindForm(main)
    Check(Row(main.Hwnd, 3), "three lights on physical left")
    Msg(toggle.Hwnd, 0xF5)
    Sleep(30)
    Check(!toggle.Value && clicks == 1 && output.Value == "Unchanged", "original switch and read-only value")
    WinSetExStyle("+0x400000", main.Hwnd)
    Msg(main.Hwnd, 0x31A)
    Check(Row(main.Hwnd, 3), "mirror and theme")
    WinSetExStyle("-0x400000", main.Hwnd)
    Msg(main.Hwnd, 0x31A)
    Activate(main.Hwnd, 0xefa2)
    Check(WinGetMinMax(main.Hwnd) == 1, "maximize")
    Activate(main.Hwnd, 0xefa2)
    Check(WinGetMinMax(main.Hwnd) == 0 && Row(main.Hwnd, 3), "restore")
    child := Gui("+Owner" main.Hwnd " -MinimizeBox -MaximizeBox", "Owned list")
    child.OnEvent("Close", Veto)
    items := child.AddListView("r3 w260", ["Item"])
    items.Add(, "Preserved")
    child.AddButton("Default", "Apply").OnEvent("Click", Business)
    BindForm(child)
    Check(Row(child.Hwnd, 3), "owned list close only")
    Activate(child.Hwnd, 0xefa1)
    Activate(child.Hwnd, 0xefa2)
    Check(WinGetMinMax(child.Hwnd) == 0, "disabled pair inert")
    Activate(child.Hwnd, 0xefa0)
    Check(closes == 1 && items.GetText(1) == "Preserved" && Row(main.Hwnd, 3), "child close veto leaves parent")
    ReturnForm(child)
    child.Destroy()
    Activate(main.Hwnd, 0xefa0)
    Check(closes == 2 && Row(main.Hwnd, 3), "parent close veto")
    ReturnForm(main)
    Check(!toggle.Value && output.Value == "Unchanged", "latest form state retained")
    main.Destroy()
    owner.Destroy()
    ExitApp(0)
} catch as err {
    FileAppend("FAIL line " err.Line " " err.Message " " err.Extra Chr(10), logPath, "UTF-8-RAW")
    ExitApp(2)
}
