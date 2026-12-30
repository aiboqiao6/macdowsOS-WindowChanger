"""Isolated read-only first/second page and cancel route of the stock IExpress wizard."""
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
item = api.bind("GetDlgItem", P, P, I)
owner = api.bind("GetWindow", P, P, U)
enabled = api.bind("IsWindowEnabled", I, P)


def exercise(session, process):
    def find(parent=None, owned=None):
        hwnd = None
        while True:
            hwnd = api.find(parent, hwnd, "#32770", None)
            check(hwnd, "visible dialog not found")
            pid = U()
            api.owner(hwnd, ct.byref(pid))
            if pid.value == process.pid and visible(hwnd) and (parent or owner(hwnd, 4) == owned):
                return hwnd

    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, process.pid)
        check(api.send(hwnd, msg, w, l, 2, 2200, ct.byref(P())), "message timeout")

    def click(hwnd, command):
        button = item(hwnd, command)
        check(button and enabled(button) and visible(button), "wizard command unavailable")
        api.validate(button, process.pid)
        check(api.post(button, 0xf5, None, None), "button click")
        time.sleep(.55)

    def record(stage, hwnd):
        api.validate(hwnd, process.pid)
        menu = api.menu(hwnd)
        ids = [sheet.menu_id(menu, i) for i in range(api.count(menu))]
        style = api.style(hwnd, -16)
        adapter = session.prop(hwnd, "Macdows.WindowStyler.Adapter.v1")
        session.record(stage, hwnd=hwnd, menu=menu, ids=ids, style=hex(style), adapter=adapter,
                       enabled=enabled(hwnd), timing=session.prop(hwnd, "Macdows.WindowStyler.AttachTiming.v1"))
        if adapter:
            check(adapter == 301 and ids == [0xefa0, 0xefa3] and style & 0xc00000 == 0x800000,
                  "single close expected")
            point, rect = sheet.wt.POINT(), sheet.wt.RECT()
            check(sheet.to_screen(hwnd, ct.byref(point)) and sheet.menu_rect(hwnd, menu, 0, ct.byref(rect))
                  and rect.left == point.x and rect.right > rect.left, "physical left edge")
        return menu

    check(api.bind("WaitForInputIdle", U, P, U)(int(process._handle), 6000) == 0, "startup")
    time.sleep(.48)
    main = find()
    bar = record("first", main)
    def page_controls(page):
        ids = []
        child = None
        while child := api.find(page, child, None, None):
            ids.append(api.bind("GetDlgCtrlID", I, P)(child))
        return sorted(ids)

    first = find(main)
    initial_ids = page_controls(first)
    check(bar and not enabled(item(main, 0x3023)), "unexpected initial page")
    click(main, 0x3024)  # ID_WIZNEXT, only the first page
    second = find(main)
    check(second != first and record("second", main) == bar, "page did not change")
    send(main, 0x31a)
    check(record("theme", main) == bar and find(main) == second, "theme changed the title")
    for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0), (0x212, 0, 0)]:
        check(api.post(main, msg, w, l), "queue menu selection")
    check(api.post(main, 0x111, 0xefa0, None), "red command")
    time.sleep(.85)
    prompt = find(owned=main)
    check(record("confirmation", prompt), "missing confirmation title")
    check(not enabled(main) and item(prompt, 6) and item(prompt, 7), "expected exit question")
    click(prompt, 7)  # IDNO
    check(enabled(main) and find(main) == second and record("veto", main) == bar, "veto lost page")
    check(api.post(main, 0x471, None, None), "PSM_PRESSBUTTON back")
    time.sleep(.55)
    record("after-back-request", main)
    if not enabled(main):
        notice = find(owned=main)
        check(record("back-prompt", notice), "missing back title")
        text = []
        label = None
        while label := api.find(notice, label, "Static", None):
            buf = ct.create_unicode_buffer(512)
            send(label, 0xd, len(buf), ct.addressof(buf))
            text.append(buf.value)
        session.record("back-question", text=text, ids=page_controls(notice))
        description = " ".join(text).lower()
        check(any(key in description for key in ("返回欢迎", "returning to the welcome page")) and
              item(notice, 6) and item(notice, 7), "unknown back confirmation")
        click(notice, 6)
    returned = find(main)
    session.record("back-page", first=first, second=second, returned=returned, controls=initial_ids,
                   current=page_controls(returned), backEnabled=enabled(item(main, 0x3023)))
    check(returned != second and initial_ids and page_controls(returned) == initial_ids and
          not enabled(item(main, 0x3023)) and record("back", main) == bar, "back command")
    session.stop()
    check(not record("restored", main) and api.style(main, -16) & 0xc00000 == 0xc00000, "restore")
    click(main, 2)
    prompt = find(owned=main)
    check(not record("stock-confirmation", prompt) and item(prompt, 7), "stock confirmation")
    click(prompt, 6)  # IDYES to exit the wizard without creating anything
    session.record("exit", result=process.wait(timeout=6))


def main(binary, dest):
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "isolated desktop required")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    session = sheet.Startup(api, dest, binary)
    app = Path(os.environ["WINDIR"]) / "System32" / "iexpress.exe"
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
