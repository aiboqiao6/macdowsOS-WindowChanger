"""Exercise a fixed two-command form and its owned options dialog. Never submit the dialog."""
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
owner = api.bind("GetWindow", P, P, U)
enabled = api.bind("IsWindowEnabled", I, P)
diag = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowStyler.Diagnostics.v1")


def exercise(session, child):
    def send(h, msg, w=0, l=0):
        api.validate(h, child.pid)
        result = P()
        check(api.send(h, msg, w, l, 2, 2400, ct.byref(result)), "message")
        return result.value or 0

    def window(parent=None):
        h = None
        while h := api.find(None, h, "#32770", None):
            pid = U()
            if api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h) and owner(h, 4) == parent:
                return h
        raise RuntimeError("missing dialog")

    def title(stage, h, ids):
        api.validate(h, child.pid)
        bar = api.menu(h)
        actual = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        adapter = session.prop(h, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(h, "Macdows.WindowStyler.AttachTiming.v1")
        flags = api.style(h, -16)
        originals = [send(h, diag, i) for i in (12, 15)] if adapter else []
        nodes = api.document_tree(h, child.pid)
        session.record(stage, hwnd=h, ids=actual, adapter=adapter, timing=timing, originals=originals,
                       style=hex(flags), ex=hex(api.style(h, -20)), nodes=nodes)
        if ids:
            edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
            check(adapter == 301 and timing == 1 and actual == ids and originals == [0, 0]
                  and flags & 0xc00000 == 0x800000, "title handoff")
            check(sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, bar, 0, ct.byref(cell))
                  and cell.left == edge.x and cell.right > cell.left, "left edge")
        else:
            check(not bar and not adapter and flags & 0xc00000 == 0xc00000, "original title")
        return [(n["parent"], n["id"], n["role"]) for n in nodes[1:]]

    check(api.bind("WaitForInputIdle", U, P, U)(int(child._handle), 5000) == 0, "startup")
    time.sleep(.4)
    main = window()
    pair = [0xefa0, 0xefa1, 0xefa3]
    body = title("main", main, pair)
    # Only read the launch button label. Do not query any fields in either dialog.
    launch = None
    while launch := api.find(main, launch, "Button", None):
        if not visible(launch) or not enabled(launch):
            continue
        text = ct.create_unicode_buffer(128)
        send(launch, 0xd, len(text), ct.addressof(text))
        if text.value.replace("&", "").split("(")[0].strip(". …") in ("连接", "Connect"):
            break
    check(launch, "launch button")
    item = api.bind("GetDlgItem", P, P, I)

    def open_options(stage):
        api.validate(launch, child.pid)
        check(api.post(launch, 0xf5, None, None), "open options")
        time.sleep(.5)
        h = window(main)
        check(not enabled(main) and enabled(h), "modal owner")
        check(api.style(h, -16) & 0xcf0000 == 0xc00000, "expected commandless caption")
        controls = title(stage, h, None)
        check(all((0, k, "Button") in controls for k in (1, 2)), "dialog actions")
        return h, controls

    def cancel(h):
        button = item(h, 2)
        api.validate(button, child.pid)
        check(visible(button) and enabled(button) and api.post(button, 0xf5, None, None), "cancel")
        time.sleep(.35)
        check(enabled(main) and not visible(h), "modal return")

    bar = api.menu(main)
    send(main, 0x211)
    send(main, 0x11f, 0x8000efa0, bar)
    popup, options = open_options("options")
    send(popup, 0x31a)
    check(title("theme", popup, None) == options, "options rebuilt")
    cancel(popup)
    for msg, w in ((0x11f, 0xffff0000), (0x212, 0), (0x111, 0xefa0)):
        check(api.post(main, msg, w, None), "pending close")
    time.sleep(.35)
    check(visible(main) and enabled(main) and title("stale-close", main, pair) == body, "old command fired")
    # A system move can end at the original position (e.g. Escape).
    # No geometry notification is guaranteed before the queued command.
    send(main, 0x211)
    send(main, 0x11f, 0x8000efa0, api.menu(main))
    send(main, 0x231)
    send(main, 0x232)
    send(main, 0x11f, 0x8000efa0, api.menu(main))
    for msg, w in ((0x11f, 0xffff0000), (0x212, 0), (0x111, 0xefa0)):
        check(api.post(main, msg, w, None), "queue move selection")
    time.sleep(.25)
    session.record("move-return", visible=bool(visible(main)), exited=child.poll())
    check(visible(main) and enabled(main), "old red fired after move cancellation")
    popup, reopened = open_options("reopened")
    check(reopened == options, "new options structure")
    session.stop()
    check(title("returned", popup, None) == options and not enabled(main), "child handback")
    check(title("owner-returned", main, None) == body, "owner handback")
    cancel(popup)
    check(api.post(main, 0x10, None, None) and child.wait(timeout=4) == 0, "exit")


def main(binary, dest):
    buf = ct.create_unicode_buffer(160)
    desk = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desk, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    session = sheet.Startup(api, dest, binary)
    try:
        session.start()
        with subprocess.Popen([Path(os.environ["windir"]) / "System32/wbem/wbemtest.exe"], cwd=dest) as child:
            try:
                exercise(session, child)
            finally:
                if child.poll() is None:
                    child.terminate()
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
