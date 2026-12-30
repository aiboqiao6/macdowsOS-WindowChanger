"""Check General and Details dialogs for a new empty file. Never apply changes."""
import ctypes as ct
import importlib
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, U, I = api.P, api.U, api.I
owner = api.bind("GetWindow", P, P, U)
enabled = api.bind("IsWindowEnabled", I, P)
item = api.bind("GetDlgItem", P, P, I)
diag = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowStyler.Diagnostics.v1")


def exercise(session, child, details):
    def send(h, message, w=0, l=0):
        api.validate(h, child.pid)
        result = P()
        check(api.send(h, message, w, l, 2, 2000, ct.byref(result)), "message")
        return result.value or 0

    def wait(test):
        end = time.monotonic() + 3
        while not (value := test()):
            check(child.poll() is None and time.monotonic() < end, "missing Shell transition")
            time.sleep(.05)
        return value

    def dialog(parent=None):
        h = None
        while h := api.find(None, h, "#32770", None):
            pid = U()
            if api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h):
                if parent is None and not api.find(h, None, 'SysTabControl32', None):
                    continue
                if parent is not None and owner(h, 4) != parent:
                    continue
                return h

    def inspect(h, stage, attached=True):
        api.validate(h, child.pid)
        bar = api.menu(h)
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        adapter = session.prop(h, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(h, "Macdows.WindowStyler.AttachTiming.v1")
        style = api.style(h, -16)
        originals = [send(h, diag, i) for i in (12, 15)] if adapter else []
        nodes = api.document_tree(h, child.pid)
        session.record(stage, hwnd=h, ids=ids, adapter=adapter, timing=timing, originals=originals,
                       style=hex(style), ex=hex(api.style(h, -20)), nodes=nodes)
        if attached:
            edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
            check(adapter == 301 and timing == 1 and originals == [0, 0] and style & 0xc00000 == 0x800000
                  and ids == [0xefa0, 0xefa3], "title handoff " + stage)
            check(sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, bar, 0, ct.byref(cell))
                  and cell.left == edge.x and cell.right > cell.left, "left edge")
        else:
            check(not bar and not adapter and style & 0xc00000 == 0xc00000, "original title")
        return [(n["parent"], n["id"], n["role"]) for n in nodes[1:]]

    def press(h):
        send(h, 0x211)
        send(h, 0x11f, 0x8000efa0, api.menu(h))

    def release(h):
        api.validate(h, child.pid)
        for msg, w, l in [(0x11f, 0x8000efa0, api.menu(h)), (0x11f, 0xffff0000, 0),
                          (0x212, 0, 0), (0x111, 0xefa0, 0)]:
            check(api.post(h, msg, w, l), "red command")

    root = wait(dialog)
    time.sleep(.28)
    body = inspect(root, "general")
    if details:
        tabs = api.find(root, None, "SysTabControl32", None)
        # Shell extensions may insert other property pages. Match the actual
        # list and link together, and only activate the known local action.
        for index in range(1, send(tabs, 0x1304)):
            send(tabs, 0x1330, index)
            page = None
            while page := api.find(root, page, "#32770", None):
                listing, link = item(page, 271), item(page, 272)
                if (visible(page) and listing and link
                        and api.find(page, None, "SysListView32", None) == listing
                        and api.find(page, None, "SysLink", None) == link):
                    break
            if page:
                break
        else:
            raise RuntimeError("missing Details page")
        label = ct.create_unicode_buffer(512)
        send(link, 0xd, len(label), ct.addressof(label))
        check(label.value in ("<A>删除属性和个人信息</A>", "<A>Remove Properties and Personal Information</A>")
              and visible(link) and enabled(link), "unexpected Details link")
        before = inspect(root, "details")
        send(root, 0x28, link, 1)
        press(root)
        check(api.post(link, 0x100, 13, 1) and api.post(link, 0x101, 13, 0xc0000001), "open choices")

        def find_choices():
            # The property removal dialog has no owner HWND on this Shell.
            h = None
            while h := api.find(None, h, "#32770", None):
                pid = U()
                if (api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h)
                        and h != root and item(h, 275) and item(h, 276) and item(h, 274)):
                    return h

        h = wait(find_choices)
        controls = inspect(h, "choices", False)
        check(not api.style(h, -16) & 0x80000 and not owner(h, 4) and enabled(root), "unexpected title or owner")
        listing = item(h, 271)
        first, second = item(h, 274), item(h, 276)
        check(listing and send(first, 0xf0) == 1 and not enabled(listing), "initial selection")
        send(second, 0xf5)
        check(send(second, 0xf0) == 1 and enabled(listing), "selection did not enable list")
        send(h, 0x31a)
        check(inspect(h, "theme", False) == controls and send(second, 0xf0) == 1 and enabled(listing),
              "theme changed controls or selection")
        send(first, 0xf5)
        check(send(first, 0xf0) == 1 and not enabled(listing), "restore selection")
        check(api.post(item(h, 2), 0xf5, 0, 0), "cancel choices")
        wait(lambda: enabled(root) and not visible(h))
        release(root)
        time.sleep(.2)
        check(visible(root) and visible(page) and enabled(link) and inspect(root, "old-red") == before
              and not enabled(item(root, 0x3021)), "stale close or changed Details page")
        press(root)
        release(root)
        check(child.wait(timeout=4) == 0, "fresh close")
        return
    page = api.find(root, None, "#32770", None)
    check(page and visible(page), "General page")
    launch = None
    while launch := api.find(page, launch, "Button", None):
        if not enabled(launch) or not visible(launch) or api.style(launch,-16) & 15 not in (0, 1):
            continue
        text = ct.create_unicode_buffer(96)
        send(launch, 0xd, len(text), ct.addressof(text))
        if text.value.replace("&", "").split("(")[0].strip(". …") in ("高级", "Advanced"):
            break
    check(launch, "Advanced button")
    apply = item(root, 0x3021)
    check(apply and not enabled(apply), "unchanged property sheet")

    def open_attributes(stage):
        api.validate(launch, child.pid)
        check(api.post(launch, 0xf5, 0, 0), "open Advanced Attributes")
        h = wait(lambda: dialog(root))
        check(enabled(h) and not enabled(root) and api.menu(root) != api.menu(h), "modal child")
        controls = inspect(h, stage)
        check(all(enabled(item(h, k)) for k in (1, 2)), "child footer")
        return h, controls

    press(root)
    h, controls = open_attributes("attributes")
    send(h, 0x31a)
    check(inspect(h, "theme") == controls, "child controls")
    press(h)
    release(h)
    wait(lambda: not visible(h) and enabled(root))
    release(root)
    time.sleep(.18)
    check(visible(root) and inspect(root, "old-red") == body and visible(page) and enabled(launch)
          and not enabled(apply), "old parent close or changed page")
    h, reopened = open_attributes("reopen")
    check(reopened == controls, "new child controls")
    session.stop()
    check(inspect(h, "child-return", False) == controls and not enabled(root)
          and inspect(root, "parent-return", False) == body, "modal handback")
    check(api.post(item(h, 2), 0xf5, 0, 0), "cancel child")
    wait(lambda: enabled(root) and not visible(h))
    check(not enabled(apply) and api.post(item(root, 2), 0xf5, 0, 0), "cancel sheet")
    check(child.wait(timeout=4) == 0, "fixture exit")


def main(binary, dest, probe, details):
    buf = ct.create_unicode_buffer(160)
    desk = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desk, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    file = dest / "blank.txt"
    file.touch(exist_ok=False)
    original = file.stat().st_file_attributes
    session = sheet.Startup(api, dest, binary)
    try:
        session.start()
        with subprocess.Popen([probe, "file-sheet", "restore", file, dest / "fixture.log"], cwd=dest) as child:
            try:
                exercise(session, child, details)
            finally:
                if child.poll() is None:
                    child.terminate()
        check(file.stat().st_file_attributes == original and file.stat().st_size == 0, "test file changed")
        session.record("cancelled", attributes=original)
    finally:
        session.stop()


if __name__ == "__main__":
    check(len(sys.argv) == 4 or (len(sys.argv) == 5 and sys.argv[4] == "--details"), "invalid arguments")
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:4]), details=len(sys.argv) == 5)
