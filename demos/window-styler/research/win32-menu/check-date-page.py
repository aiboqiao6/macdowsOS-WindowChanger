"""Open the original date tool in a new classic calculator, then return to the initial basic pane."""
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
enabled = api.bind("IsWindowEnabled", I, P)
diag = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowStyler.Diagnostics.v1")


def exercise(session, child):
    def send(h, msg, w=0, l=0):
        api.validate(h, child.pid)
        result = P()
        check(api.send(h, msg, w, l, 2, 2400, ct.byref(result)), "message")
        return result.value or 0


    check(api.bind("WaitForInputIdle", U, P, U)(int(child._handle), 5000) == 0, "startup")
    time.sleep(.55)
    frame = api.find(None, None, "CalcFrame", None)
    api.validate(frame, child.pid)
    bar = api.menu(frame)
    body = api.find(frame, None, "CalcFrame", None)
    api.validate(body, child.pid)
    label = api.bind("GetMenuStringW", I, P, U, api.W, I, U)
    sub = api.bind("GetSubMenu", P, P, I)
    state = api.bind("GetMenuState", U, P, U, U)

    def title(stage):
        ids = [sheet.menu_id(bar, k) for k in range(3)]
        originals = [send(frame, diag, i) for i in (12, 15)]
        adapter = session.prop(frame, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(frame, "Macdows.WindowStyler.AttachTiming.v1")
        session.record(stage, adapter=adapter, timing=timing, ids=ids, originals=originals)
        check(api.menu(frame) == bar and ids == [0xefa0, 0xefa1, 0xefa3] and adapter == 301
              and timing == 1 and originals == [0, 0], "title or business menu changed")

    title("initial")
    view = sub(bar, 3)
    options = {}
    for index in range(api.count(view)):
        buf = ct.create_unicode_buffer(160)
        label(view, index, buf, len(buf), 0x400)
        options[buf.value] = (sheet.menu_id(view, index), state(view, index, 0x400))

    def command(names):
        choices = [pair for text, pair in options.items() if text.replace("&", "").startswith(names)]
        check(len(choices) == 1 and 0 < choices[0][0] < 65536 and not choices[0][1] & 3, "unknown menu command")
        return choices[0]
    basic, initial = command(("基本", "Basic"))
    date, original = command(("日期计算", "Date calculation"))
    check(initial & 8 and not original & 8, "require initial basic pane")
    try:
        send(frame, 0x111, date)
        time.sleep(.55)
        title("date")
        controls = []
        name = api.bind("GetClassNameW", I, P, api.W, I)
        def visit(parent, path):
            node = None
            while node := api.find(parent, node, None, None):
                if not visible(node):
                    continue
                api.validate(node, child.pid)
                buf = ct.create_unicode_buffer(80)
                name(node, buf, len(buf))
                branch = path + [buf.value]
                if buf.value == "SysDateTimePick32" and enabled(node):
                    session.record("date-field", path=branch)
                    controls.append(node)
                visit(node, branch)
        visit(body, ["CalcFrame"])
        session.record("date-page", pickers=controls, active=state(view, date, 0))
        check(len(controls) == 2 and state(view, date, 0) & 8, "missing date page")
        picker = controls[0]
        send(frame, 0x211)
        send(frame, 0x11f, 0x8000efa0, bar)
        send(picker, 0x100, 0x73, 1)
        month = send(picker, 0x1008)
        session.record("calendar", month=month, visible=bool(month and visible(month)))
        check(month and visible(month), "missing calendar")
        send(picker, 0x100d)
        send(picker, 0x101, 0x73, 0xc0000001)
        check(not visible(month), "calendar did not close")
        send(frame, 0x11f, 0x8000efa0, bar)
        for msg, w in ((0x11f, 0xffff0000), (0x212, 0), (0x111, 0xefa0)):
            check(api.post(frame, msg, w, None), "deliver earlier selection")
        time.sleep(.28)
        check(visible(frame) and all(visible(c) and enabled(c) for c in controls), "old close fired")
        title("calendar-return")
        send(frame, 0x31a)
        title("theme")
        send(frame, 0x111, basic)
        time.sleep(.55)
        title("basic")
        check(state(view, basic, 0) & 8 and not any(visible(c) for c in controls), "original basic menu")
    finally:
        if child.poll() is None:
            session.stop()
            native_view = sub(api.menu(frame), 0)
            if not state(native_view, basic, 0) & 8:
                send(frame, 0x111, basic)
                time.sleep(.55)
            session.record("return", basic=state(native_view, basic, 0))
    check(state(sub(api.menu(frame), 0), basic, 0) & 8, "return to basic pane")
    check(api.style(frame, -16) & 0xc00000 == 0xc00000 and api.count(api.menu(frame)) == 3, "handback")
    check(api.post(frame, 0x10, None, None) and child.wait(timeout=4) == 0, "exit")
    session.record("restored", exited=True)


def main(binary, dest):
    buf = ct.create_unicode_buffer(160)
    desk = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desk, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    session = sheet.Startup(api, dest, binary)
    try:
        session.start()
        with subprocess.Popen([Path(os.environ["windir"]) / "System32/win32calc.exe"], cwd=dest) as child:
            try:
                exercise(session, child)
            finally:
                if child.poll() is None:
                    child.terminate()
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
