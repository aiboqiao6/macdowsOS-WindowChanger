"""Exercise an installed ATL list frame, its wizard and nested setup dialog without starting a trace."""
import ctypes as ct
import hashlib
import importlib
from pathlib import Path
import subprocess
import sys
import tempfile
import time

dialogs = importlib.import_module("check-list-dialogs")
api, sheet, check = dialogs.api, dialogs.sheet, dialogs.check
P, I, U, W = api.P, api.I, api.U, api.W
visible, enabled, owner = dialogs.visible, dialogs.enabled, dialogs.owner
diag = api.bind("RegisterWindowMessageW", U, W)("Macdows.WindowStyler.Diagnostics.v1")
submenu = api.bind("GetSubMenu", P, P, I)
state = api.bind("GetMenuState", U, P, U, U)


def stock_exit(session, child):
    # Same two dialogs on the stock frame. No controller or adapter is loaded.
    check(dialogs.idle(int(child._handle), 6000) == 0, "startup")
    time.sleep(.4)
    def find(parent):
        h = None
        while h := api.find(None, h, "#32770" if parent else None, None):
            pid = U()
            if (api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h)
                    and owner(h, 4) == parent and (parent or api.menu(h))):
                return h
        raise RuntimeError("missing stock window")

    frame = find(None)
    check(sheet.menu_id(submenu(api.menu(frame), 0), 0) == 131 and api.post(frame, 0x111, 131, 0), "stock menu")
    time.sleep(.65)
    wizard = find(frame)
    setup = find(wizard)
    for h in (setup, wizard, frame):
        check(enabled(h) and not session.prop(h, "Macdows.WindowStyler.Adapter.v1"), "stock frame")
        check(api.post(h, 0x10, 0, 0), "stock close")
        time.sleep(.4)
    code = child.wait(timeout=6)
    session.record("stock", exit=code)
    return code


def exercise(session, child, baseline):
    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, child.pid)
        result = P()
        check(api.send(hwnd, msg, w, l, 2, 2400, ct.byref(result)), "message timeout")
        return result.value or 0

    def active():
        end = time.monotonic() + 4
        while time.monotonic() < end:
            h = None
            while h := api.find(None, h, None, None):
                pid = U()
                if (api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h)
                        and enabled(h) and (api.menu(h) or owner(h, 4))):
                    return h
            time.sleep(.06)
        raise RuntimeError("missing active window")

    def keys(h):
        result = {}
        b = None
        while b := api.find(h, b, None, None):
            if not visible(b):
                continue
            cls = ct.create_unicode_buffer(128)
            api.bind("GetClassNameW", I, P, W, I)(b, cls, len(cls))
            if cls.value.lower() == "button":
                label = ct.create_unicode_buffer(160)
                send(b, 13, len(label), ct.addressof(label))
                result[label.value.replace("&", "")] = b
            elif cls.value == "#32770":
                result.update(keys(b))
        return result

    def inspect(stage, h, prefix):
        nodes = api.document_tree(h, child.pid)
        bar = api.menu(h)
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        prop = lambda key: session.prop(h, "Macdows.WindowStyler." + key + ".v1")
        originals = [send(h, diag, code) for code in (12, 15)] if prop("Adapter") else []
        session.record(stage, hwnd=h, owner=owner(h, 4), adapter=prop("Adapter"), timing=prop("AttachTiming"),
                       sync=prop("Startup.Synchronous"), ids=ids, keys=keys(h), originals=originals, nodes=nodes)
        if prefix:
            edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
            check(prop("Adapter") == 301 and prop("AttachTiming") == 1 and prop("Startup.Synchronous")
                  and ids[:len(prefix)] == prefix and originals == [0, 0], stage + " title")
            check(sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, bar, 0, ct.byref(cell))
                  and cell.left == edge.x and cell.right > cell.left, stage + " left edge")
        else:
            check(not prop("Adapter") and api.style(h, -16) & 0xc00000 == 0xc00000, "frame restoration")
        return ids, [(n["parent"], n["role"], n["id"]) for n in nodes[1:]]

    check(dialogs.idle(int(child._handle), 6000) == 0, "startup")
    time.sleep(.4)
    main = active()
    three, red = [0xefa0, 0xefa1, 0xefa2, 0xefa3], [0xefa0, 0xefa3]
    initial, body = inspect("main", main, three)
    file_menu = submenu(api.menu(main), 4)
    check(file_menu and sheet.menu_id(file_menu, 0) == 131 and not state(file_menu, 131, 0) & 3, "new dialog")
    check(api.post(main, 0x111, 131, 0), "open wizard")
    time.sleep(.6)
    # The wizard automatically opens provider selection on its first page.
    setup = active()
    wizard = owner(setup, 4)
    original = inspect("wizard", wizard, red)
    check(owner(wizard, 4) == main and not enabled(main), "wizard owner")
    options = inspect("setup", setup, red)
    check(owner(setup, 4) == wizard and not enabled(wizard), "nested owner")
    send(setup, 0x31a)
    check(inspect("setup-theme", setup, red) == options, "setup controls changed")
    dialogs.close_red(setup)
    check(not visible(setup) and enabled(wizard) and not enabled(main), "nested return")
    send(wizard, 0x31a)
    check(inspect("wizard-return", wizard, red) == original, "wizard changed")
    add = keys(wizard).get("Add Provider")
    check(add and enabled(add) and api.post(add, 0xf5, 0, 0), "reopen selection")
    time.sleep(.45)
    again = active()
    check(owner(again, 4) == wizard and inspect("reopened", again, red) == options, "reopened setup")
    item = api.bind("GetDlgItem", P, P, I)
    radio = item(again, 1121)
    choose = item(again, 1054)
    check(keys(again).get("Registered Provider") == radio and not enabled(choose), "original option")
    send(radio, 0xf5)
    check(send(radio, 0xf0) == 1 and enabled(choose), "radio command")
    check(api.post(choose, 0xf5, 0, 0), "open registered provider list")
    time.sleep(.75)
    listing = active()
    before = inspect("list", listing, red)
    check(owner(listing, 4) == again and not enabled(again), "list owner")
    send(listing, 0x31a)
    check(inspect("list-theme", listing, red) == before, "list changed")
    dialogs.close_red(listing)
    check(not visible(listing) and enabled(again) and send(radio, 0xf0) == 1 and enabled(choose), "list return")
    check(inspect("setup-return", again, red) == options, "selection dialog changed")
    cancel = item(again, 2)
    check(enabled(cancel) and api.post(cancel, 0xf5, 0, 0), "original cancel")
    time.sleep(.4)
    check(not visible(again) and enabled(wizard) and inspect("second-return", wizard, red) == original, "cancel return")
    dialogs.close_red(wizard)
    check(not visible(wizard) and enabled(main) and inspect("main-return", main, three) == (initial, body), "main return")
    session.stop()
    check(inspect("restored", main, []) == (initial[4:], body), "original menu or content")
    check(api.post(main, 0x10, 0, 0), "close")
    code = child.wait(timeout=6)
    session.record("exit", code=code, baseline=baseline)
    check(code == baseline and 0 <= code < 256, "exit")
    session.record("passed", exited=True)


def main(binary, dest, app):
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          "be88d126886a19d7e441c4d796988d176a14fae35379e228d3ea1858d6c1f8cd", "sample changed")
    name = ct.create_unicode_buffer(160)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    session = sheet.Startup(api, dest, binary)
    with tempfile.TemporaryDirectory() as temp:
        try:
            with subprocess.Popen([app], cwd=temp) as stock:
                try:
                    baseline = stock_exit(session, stock)
                finally:
                    if stock.poll() is None:
                        stock.terminate()
            session.start()
            with subprocess.Popen([app], cwd=temp) as child:
                try:
                    exercise(session, child, baseline)
                finally:
                    if child.poll() is None:
                        child.terminate()
        finally:
            session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
