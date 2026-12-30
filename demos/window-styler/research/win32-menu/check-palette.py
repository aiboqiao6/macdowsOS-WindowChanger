"""Test the installed fixed palette on a private desktop, without copying any data."""
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup

P, I, U, W = api.P, api.I, api.U, api.W
bind, check = api.bind, api.check
get_item = bind("GetDlgItem", P, P, I)
enabled = bind("IsWindowEnabled", I, P)
visible = bind("IsWindowVisible", I, P)
menu_id = bind("GetMenuItemID", U, P, I)
menu_rect = bind("GetMenuItemRect", I, P, P, U, ct.POINTER(wt.RECT))
to_screen = bind("ClientToScreen", I, P, ct.POINTER(wt.POINT))


def message(pid, window, msg):
    api.validate(window, pid)
    result = P()
    check(api.send(window, msg, None, None, 2, 1800, ct.byref(result)), "no reply")
    return result.value or 0


def inspect(session, pid, root, stage):
    api.validate(root, pid)
    bar = api.menu(root)
    ids = [menu_id(bar, i) for i in range(api.count(bar))]
    check(ids == [0xefa0, 0xefa1, 0xefa3] and api.style(root, -16) & 0xc00000 == 0x800000,
          "expected Close and Minimize only")
    edge = wt.POINT()
    cells = [wt.RECT() for _ in ids]
    check(to_screen(root, ct.byref(edge)) and all(menu_rect(root, bar, i, ct.byref(r))
          for i, r in enumerate(cells)), "menu layout unavailable")
    session.record(stage, ids=ids, leftOffset=cells[0].left-edge.x, widths=[r.right-r.left for r in cells])
    check(cells[0].left == edge.x and cells[0].right == cells[1].left and cells[1].right == cells[2].left
          and all(r.right > r.left for r in cells), "not leading")


def main(binary, dest):
    buf = ct.create_unicode_buffer(160)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    bind("SetProcessDpiAwarenessContext", I, P)(-4)
    app = Path(os.environ["WINDIR"]) / "System32" / "charmap.exe"
    # The IDs below describe this fixture only. The adapter uses no application IDs.
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          "7e36122b493b6a3902ef9a335221c2c38b7cc514be617fd1e6ac02ee5f2b54fb", "sample changed")
    session = Startup(api, dest, binary)
    root = None
    try:
        session.start()
        child = subprocess.Popen([app], cwd=dest)
        try:
            check(bind("WaitForInputIdle", U, P, U)(int(child._handle), 5000) == 0, "startup")
            time.sleep(0.35)
            while True:
                root = api.find(None, root, "#32770", None)
                check(root, "empty instance not found")
                pid = U()
                if api.owner(root, ct.byref(pid)) and pid.value == child.pid and visible(root):
                    break
            pid = child.pid
            check(session.prop(root, "Macdows.WindowStyler.Adapter.v1") == 301 and
                  session.prop(root, "Macdows.WindowStyler.AttachTiming.v1") == 1, "not claimed on show")
            inspect(session, pid, root, "initial")
            controls = [get_item(root, i) for i in (108, 104, 103, 102, 100, 105)]
            for h in controls:
                api.validate(h, pid)
            grid, field, select, copy, help_key, fonts = controls
            check(enabled(select) and not enabled(copy) and enabled(help_key)
                  and message(pid, field, 0x0e) == 0, "expected empty initial selection")
            message(pid, select, 0xf5)  # BM_CLICK on Select. Do not invoke Copy.
            length = message(pid, field, 0x0e)
            check(length > 0 and enabled(copy), "original selection did not enable Copy")
            session.record("selection", length=length, copyEnabled=True)
            message(pid, root, 0x31a)
            inspect(session, pid, root, "theme")
            session.stop()
            check(not api.menu(root) and api.style(root, -16) & 0xc00000 == 0xc00000 and
                  not session.prop(root, "Macdows.WindowStyler.Owner.v1"), "caption did not return")
            check(controls == [get_item(root, i) for i in (108, 104, 103, 102, 100, 105)] and
                  all(enabled(h) for h in controls) and message(pid, field, 0x0e) == length,
                  "control identity, selection or availability lost")
            session.record("restored", controls=len(controls), length=length, copyEnabled=True)
        finally:
            if root and child.poll() is None:
                api.validate(root, child.pid)
                api.post(root, 0x10, None, None)
            check(child.wait(timeout=4) == 0, "palette exit")
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(s).resolve(strict=True) for s in sys.argv[1:]))
