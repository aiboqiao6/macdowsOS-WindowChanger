"""Run the installed Pythonwin editor with a fresh MFC profile, no DDE and a blank file."""
import ctypes as c
import json
import os
from pathlib import Path
import sys
import traceback

user = c.WinDLL("user32")
user.GetThreadDesktop.restype = c.c_void_p
user.GetDlgItem.restype = c.c_void_p
user.GetDlgItem.argtypes = (c.c_void_p, c.c_int)
for query in (user.IsZoomed, user.IsWindowVisible, user.IsWindow):
    query.argtypes = (c.c_void_p,)
desk = user.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
name = c.create_unicode_buffer(256)
if not user.GetUserObjectInformationW(c.c_void_p(desk), 2, name, c.sizeof(name), None) or not name.value.startswith("WindowChanger-StartupTest-"):
    raise SystemExit("Requires isolated test desktop")
out = Path(os.environ["WC_EDITOR_OUTPUT"])
lib = Path(os.environ["WC_EDITOR_SITE"])
os.chdir(out)
log = (out / "editor.log").open("x", encoding="utf8", buffering=1)
try:
    sys.path.extend(str(lib / s) for s in ("", "win32", "win32/lib", "pythonwin"))
    import pywin32_bootstrap
    import win32ui, win32gui
    from pywin.framework import intpyapp
    original = win32ui.SetRegistryKey
    win32ui.SetRegistryKey = lambda _: original("WindowChanger-Test-" + out.name)
    blank = out / "Blank.py"
    blank.touch(exist_ok=False)
    sys.argv = ["/nodde", "/edit", str(blank)]
    app = win32ui.GetApp()
    print("init", file=log)
    handled = app.InitInstance()
    win32ui.SetRegistryKey = original
    root = win32ui.GetMainFrame().GetSafeHwnd()
    def snapshot(phase):
        def node(h):
            return [win32gui.GetClassName(h), win32gui.GetDlgCtrlID(h),
                    hex(win32gui.GetWindowLong(h, -16) & 0xffffffff),
                    user.GetPropW(c.c_void_p(h), "Macdows.WindowStyler.Inline.v4")]
        rows = [node(root)]
        def add(h, ignored):
            if win32gui.IsWindowVisible(h):
                rows.append(node(h))
            return True
        win32gui.EnumChildWindows(root, add, None)
        print(phase, json.dumps(rows), file=log)
    snapshot("initial")
    def exercise():
        send = win32gui.SendMessage
        client = win32gui.FindWindowEx(root, 0, "MDIClient", None)
        editor = send(client, 0x229, 0, 0)
        shell = win32gui.GetWindow(editor, 2)
        assert shell and win32gui.GetParent(shell) == client
        assert win32gui.GetClassName(win32gui.GetDlgItem(shell, 0xe900)) == "Scintilla"
        splitter = win32gui.GetDlgItem(editor, 0xe900)
        assert win32gui.GetClassName(splitter).startswith("AfxMDIFrame")
        def record(phase):
            win32gui.PumpWaitingMessages()
            menu = win32gui.GetMenu(root)
            ids = [user.GetMenuItemID(c.c_void_p(menu), i) for i in range(win32gui.GetMenuItemCount(menu))]
            active = send(client, 0x229, 0, 0)
            rows = []
            for doc in [editor, shell]:
                bar = user.GetDlgItem(doc, 0xe818)
                rows.append([bool(user.IsZoomed(doc)), bool(bar and user.IsWindowVisible(bar)),
                             bool(win32gui.GetWindowLong(doc, -16) & 0x400000),
                             send(bar, 0x418, 0, 0) if bar else 0])
            print(phase, "editor" if active == editor else "shell" if active == shell else "other",
                  json.dumps(ids), json.dumps(rows), file=log)
            expected = shell if phase in ("switch", "theme", "restore") else editor
            assert active == expected
            merged = phase in ("maximize", "switch", "theme")
            head = list(range(0xefa0, 0xefa4))
            if merged:
                head += list(range(0xefe0, 0xefe3)) + [-1]
            assert ids == head + [-1] * 6, (phase, ids)
            for doc, state in zip((editor, shell), rows):
                zoom = doc == active and merged
                assert state == [zoom, not zoom, zoom, 4], (phase, state)

        def command(index):
            toolbar = user.GetDlgItem(editor, 0xe818)
            assert toolbar and user.IsWindowVisible(toolbar)
            assert send(toolbar, 0x419, 0xefa0 + index, 0) == index  # TB_COMMANDTOINDEX
            send(editor, 0x111, 0xefa0 + index, toolbar)

        record("normal")
        command(0)
        send(client, 0x222, shell, 0)
        send(client, 0x222, editor, 0)
        record("switch-cancel")
        command(2)
        record("maximize")
        send(client, 0x222, shell, 0)
        record("switch")
        send(root, 0x31a, 0, 0)
        record("theme")
        send(client, 0x223, shell, 0)
        record("restore")
        send(client, 0x222, editor, 0)
        record("return")
        command(0)
        win32gui.PumpWaitingMessages()
        assert not user.IsWindow(editor) and user.IsWindow(shell)
        assert send(client, 0x229, 0, 0) == shell
        assert user.IsWindowVisible(user.GetDlgItem(shell, 0xe818))
        assert blank.stat().st_size == 0
        print("PASS stale close canceled, green merged, only blank document closed", file=log)
    try:
        exercise()
    except Exception:
        traceback.print_exc(file=log)
    if not handled:
        app.Run()
    print("exit", file=log)
except BaseException:
    traceback.print_exc(file=log)
    raise

