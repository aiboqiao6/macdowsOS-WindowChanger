"""Check an installed, initially maximized MDI workspace on an inactive desktop."""
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import importlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from startup_menu import Startup

api = importlib.import_module("observe-document")
P, I, U = api.P, api.I, api.U
bind, check = api.bind, api.check


class Monitor(ct.Structure):
    _fields_ = [("size", U), ("display", wt.RECT), ("work", wt.RECT), ("flags", U)]


def exercise(session, app):
    check(bind("WaitForInputIdle", U, P, U)(int(app._handle), 5000) == 0, "startup")
    time.sleep(1)
    root = api.find(None, None, "MSOChart32", None)
    api.validate(root, app.pid)
    get_id = bind("GetMenuItemID", U, P, I)
    submenu = bind("GetSubMenu", P, P, I)
    rect = bind("GetMenuItemRect", I, P, P, U, ct.POINTER(wt.RECT))
    client_rect = bind("GetClientRect", I, P, ct.POINTER(wt.RECT))
    map_rect = bind("MapWindowPoints", I, P, P, ct.POINTER(wt.RECT), U)
    monitor = Monitor(ct.sizeof(Monitor))
    check(bind("GetMonitorInfoW", I, P, P)(bind("MonitorFromWindow", P, P, U)(root, 2),
                                          ct.byref(monitor)), "work area")
    work = monitor.work

    def inspect(stage, managed=True):
        api.validate(root, app.pid)
        nodes = api.document_tree(root, app.pid)
        body = wt.RECT()
        check(client_rect(root, ct.byref(body)), "client")
        map_rect(root, None, ct.byref(body), 2)
        bar = api.menu(root)
        ids = [get_id(bar, i) for i in range(api.count(bar))]
        popups = [submenu(bar, i) for i in range(len(ids)) if submenu(bar, i)]
        controls = [(n["parent"], n["role"], n["id"], n["style"]) for n in nodes[1:]]
        status = next(n for n in nodes if n["role"] == "OPWStatusClass")
        adapter = session.prop(root, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(root, "Macdows.WindowStyler.AttachTiming.v1")
        first = wt.RECT()
        check(bar and rect(root, bar, 0, ct.byref(first)), "first item")
        session.record(stage, adapter=adapter, timing=timing, ids=ids, popups=popups,
                       work=[work.left, work.top, work.right, work.bottom],
                       client=[body.left, body.top, body.right, body.bottom],
                       firstLeft=first.left, statusTop=status["rect"][1], nodes=nodes)
        check(api.zoomed(root) and work.left <= body.left < body.right <= work.right and
              work.top <= body.top < status["rect"][1] < body.bottom <= work.bottom, "clipped status row")
        check([n["id"] for n in nodes if n["role"] == "SEIconButtonClass"] == list(range(3001, 3013)),
              "palette buttons")
        check(len(popups) == 11 and len(set(popups)) == 11, "document and application menus")
        if managed:
            check(adapter == 295 and timing == 1 and first.left == body.left and
                  ids[:7] == [0xefa0, 0xefa1, 0xefa2, 0xefa3, 0xefe0, 0xefe1, 0xefe2] and
                  len(ids) == 18 and api.style(root, -16) & 0xc00000 == 0x800000, "merged title")
        else:
            check(not adapter and len(ids) == 14 and ids[-3:] == [0xf020, 0xf120, 0xf060] and
                  api.style(root, -16) & 0xc00000 == 0xc00000, "native controls")
        return controls, popups

    original = inspect("first")
    check(api.send(root, 0x31a, 0, 0, 2, 3000, ct.byref(P())), "theme refresh")
    check(inspect("theme") == original, "theme changed the workspace")
    session.stop()
    check(inspect("returned", False) == original, "menu or controls changed on detach")
    check(api.post(root, 0x10, 0, 0) and app.wait(timeout=5) == 0, "close blank chart")
    session.record("exit", code=app.returncode)


def main(binary, dest):
    name = ct.create_unicode_buffer(256)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    image = Path(os.environ["ProgramFiles"]) / "Microsoft Office/root/Office16/ORGCHART.EXE"
    check(hashlib.sha256(image.read_bytes()).hexdigest() ==
          "3e0f1c9bb6305d993d2cf16ae2d90d46174af825655ce2104da392333d6c4ab0", "sample changed")
    session = Startup(api, dest, binary)
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, USERPROFILE=tmp, HOME=tmp, TEMP=tmp, TMP=tmp, LOCALAPPDATA=tmp, APPDATA=tmp)
        try:
            session.start()
            child = subprocess.Popen([image], env=env, cwd=tmp)
            try:
                exercise(session, child)
            finally:
                if child.poll() is None:
                    child.terminate()
                    child.wait(timeout=5)
        finally:
            session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
