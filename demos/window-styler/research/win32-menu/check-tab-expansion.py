"""Test the installed expandable dialog on a private desktop, without copying any data."""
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


def message(pid, window, msg, wparam=0, lparam=0):
    api.validate(window, pid)
    result = P()
    check(api.send(window, msg, wparam, lparam, 2, 1800, ct.byref(result)), "no reply")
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


def main(binary, dest, dropdown=False):
    buf = ct.create_unicode_buffer(160)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    bind("SetProcessDpiAwarenessContext", I, P)(-4)
    app = Path(os.environ["WINDIR"]) / "System32" / "mstsc.exe"
    # The IDs below describe this fixture only. The adapter uses no application IDs.
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          "32d3b739888a600ec1ecb89bace12e91a0ed60032606ff356de5a0afd8e568d6", "sample changed")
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
            bar = get_item(root, 5017)
            api.validate(bar, pid)
            tabs = get_item(root, 5015)
            combo = get_item(root, 5012)
            api.validate(tabs, pid)
            api.validate(combo, pid)
            check(not visible(tabs) and visible(combo) and visible(bar) and enabled(bar)
                  and message(pid, bar, 0x418) == 1, "expected collapsed single-action toolbar")

            def toggle():
                message(pid, bar, 0x448)  # TB_SETHOTITEM on the sole Options action
                check(message(pid, bar, 0x447) == 0, "options unavailable")
                message(pid, bar, 0x100, 0x20, 1)
                message(pid, bar, 0x101, 0x20, 0xc0000001)
                time.sleep(.25)

            def select(index):
                message(pid, tabs, 0x1330, index)  # TCM_SETCURFOCUS sends normal selection notifications
                time.sleep(.12)
                check(message(pid, tabs, 0x130b) == index, "page selection failed")
                page = api.find(root, None, "#32770", None)
                while page and not visible(page):
                    page = api.find(root, page, "#32770", None)
                api.validate(page, pid)
                return page

            menu = api.menu(root)
            if dropdown:
                inner = api.find(combo, None, "ComboBox", None)
                api.validate(inner, pid)
                check(visible(inner) and enabled(inner) and not message(pid, inner, 0x157),
                      "expected closed ComboBoxEx list")
                before = message(pid, inner, 0x147)  # selection index only, no text
                for queued in (False, True):
                    message(pid, root, 0x211)
                    message(pid, root, 0x11f, 0x8000efa0, menu)
                    if queued:
                        message(pid, root, 0x11f, 0xffff0000)
                        message(pid, root, 0x212)
                    message(pid, inner, 0x14f, 1)
                    check(message(pid, inner, 0x157), "list did not open")
                    message(pid, inner, 0x14f, 0)
                    if not queued:
                        message(pid, root, 0x11f, 0x8000efa0, menu)
                        message(pid, root, 0x11f, 0xffff0000)
                        message(pid, root, 0x212)
                    check(api.post(root, 0x111, 0xefa0, 0), "pending red")
                    time.sleep(.25)
                    check(child.poll() is None and visible(root) and enabled(root) and api.menu(root) == menu,
                          "previous close crossed dropdown")
                    check(not message(pid, inner, 0x157) and message(pid, inner, 0x147) == before and
                          visible(combo) and visible(bar) and enabled(bar) and not visible(tabs),
                          "profile or compact controls changed")
                    session.record("dropdown", queued=queued, selectionKept=True, compact=True, oldClose=False)
                message(pid, root, 0x31a)
                inspect(session, pid, root, "theme")
                message(pid, root, 0x211)
                message(pid, root, 0x11f, 0x8000efa0, menu)
                message(pid, root, 0x11f, 0xffff0000)
                message(pid, root, 0x212)
                check(api.post(root, 0x111, 0xefa0, 0) and child.wait(timeout=4) == 0, "new close failed")
                session.record("fresh-close", exit=child.returncode)
                return
            try:
                toggle()
                check(visible(tabs), "options did not expand")
                total = message(pid, tabs, 0x1304)
                first = message(pid, tabs, 0x130b)
                check(2 <= total <= 10 and first < total, "unexpected page count")
                session.record("expanded", tabs=total, selected=first)
                inspect(session, pid, root, "expanded-title")
                try:
                    page = select((first + 1) % total)
                    inspect(session, pid, root, "other-page")
                    message(pid, root, 0x31a)
                    check(visible(page) and api.menu(root) == menu, "page or caption replaced on theme")
                    inspect(session, pid, root, "theme")
                finally:
                    original = select(first)
                check(original != page, "no page transition")
                session.record("returned", selected=first, newPage=True)
            finally:
                if visible(tabs):
                    toggle()
            check(not visible(tabs) and visible(combo) and enabled(bar) and api.menu(root) == menu,
                  "failed to restore compact mode")
            inspect(session, pid, root, "collapsed")
            session.stop()
            check(not api.menu(root) and api.style(root, -16) & 0xc00000 == 0xc00000 and
                  not session.prop(root, "Macdows.WindowStyler.Owner.v1"), "caption did not return")
            check([get_item(root, i) for i in (5017, 5015, 5012)] == [bar, tabs, combo] and
                  visible(combo) and not visible(tabs) and enabled(bar), "original controls changed")
            session.record("restored", compact=True, controls=3)
        finally:
            if root and child.poll() is None:
                api.validate(root, child.pid)
                api.post(root, 0x10, None, None)
            check(child.wait(timeout=4) == 0, "dialog exit")
    finally:
        session.stop()


if __name__ == "__main__":
    args = sys.argv[1:]
    dropdown = args[:1] == ["--dropdown"]
    if dropdown:
        args.pop(0)
    main(*(Path(s).resolve(strict=True) for s in args), dropdown=dropdown)
