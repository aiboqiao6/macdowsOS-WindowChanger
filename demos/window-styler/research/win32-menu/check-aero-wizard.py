"""Observe a system wizard on its first page, without changing display settings."""
import hashlib
import ctypes as ct
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U = api.P, api.I, api.U
diag = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowStyler.Diagnostics.v1")


def exercise(session, process):
    def send(msg, w=0):
        api.validate(root, process.pid)
        result = P()
        check(api.send(root, msg, w, 0, 2, 2200, ct.byref(result)), "message timeout")
        return result.value or 0

    def record(stage, restored=False):
        api.validate(root, process.pid)
        bar = api.menu(root)
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))] if bar else []
        adapter = session.prop(root, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(root, "Macdows.WindowStyler.AttachTiming.v1")
        tree = api.document_tree(root, process.pid)
        original = [send(diag, n) for n in (9, 10, 12, 15)] if adapter else []
        edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
        check(sheet.to_screen(root, ct.byref(edge)), "client origin")
        offset = cell.left - edge.x if bar and sheet.menu_rect(root, bar, 0, ct.byref(cell)) else None
        session.record(stage, hwnd=root, bar=bar, ids=ids, adapter=adapter, timing=timing,
                       left=offset, metrics=original, tree=tree)
        if restored:
            check(not adapter and not bar and api.style(root, -16) & 0xc00000 == 0xc00000,
                  "failed to restore the native caption")
        else:
            check(adapter == 301 and timing == 1 and ids == [0xefa0, 0xefa3] and
                  api.style(root, -16) & 0xc00000 == 0x800000 and offset == 0 and cell.right > cell.left and
                  all(original[:2]) and original[2:] == [0, 0], "expected leftmost close at first show")
        check(tree[1]["role"] == "DirectUIHWND" and tree[1]["rect"][:2] == [edge.x, edge.y],
              "body origin")
        return [(c["parent"], c["role"], c["id"], c["style"], c["exStyle"]) for c in tree[1:]]

    check(api.bind("WaitForInputIdle", U, P, U)(int(process._handle), 6000) == 0, "startup")
    time.sleep(.75)
    root = api.find(None, None, "NativeHWNDHost", None)
    api.validate(root, process.pid)
    check(visible(root), "hidden wizard")
    initial = record("first")
    bar = api.menu(root)
    send(0x31a)  # WM_THEMECHANGED
    check(record("theme") == initial and api.menu(root) == bar, "theme changed controls")
    session.stop()
    check(record("restored", True) == initial, "changed page or navigation")
    check(api.post(root, 0x10, None, None), "close without applying")
    code = process.wait(timeout=5)
    session.record("exit", result=code)
    check(code == 1, "unexpected cancel result")


def main(binary, dest):
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "isolated desktop required")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    session = sheet.Startup(api, dest, binary)
    app = Path(os.environ["WINDIR"]) / "System32" / "cttune.exe"
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          "ed5e10ce65092374571125fefe919cc9f7444b208f7bd2444f047a0dabf57957", "sample changed")
    try:
        session.start()
        child = subprocess.Popen([app], cwd=app.parent)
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
