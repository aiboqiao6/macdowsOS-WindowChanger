"""Check the SDK log viewer dialog layout on the runner's inactive desktop.
Only the original Settings and Cancel buttons may be clicked. Never read list data.
"""
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import importlib
from pathlib import Path
import subprocess
import sys
import time

palette = importlib.import_module("check-palette")
api = palette.api
P, I, U, W = api.P, api.I, api.U, api.W
bind, check = api.bind, api.check
class_name = bind("GetClassNameW", I, P, W, I)
text = bind("GetWindowTextW", I, P, W, I)
owner = bind("GetWindow", P, P, U)


def dialog(pid, parent=None):
    deadline = time.monotonic() + 2
    while time.monotonic() < deadline:
        h = None
        while (h := api.find(None, h, "#32770", None)):
            current = U()
            if (api.owner(h, ct.byref(current)) and current.value == pid and
                    palette.visible(h) and owner(h, 4) == parent):
                return h
        time.sleep(.025)
    raise RuntimeError("dialog missing")


def buttons(h):
    item = None
    while (item := api.find(h, item, "Button", None)):
        if api.style(item, -16) & 15 not in (0, 1):
            continue
        buf = ct.create_unicode_buffer(100)
        text(item, buf, len(buf))
        yield item, buf.value, bool(palette.enabled(item))


def inspect(session, pid, window, stage):
    api.validate(window, pid)
    bar = api.menu(window)
    ids = [palette.menu_id(bar, i) for i in range(api.count(bar))]
    timing = session.prop(window, "Macdows.WindowStyler.AttachTiming.v1")
    shape = []
    k = None
    while (k := api.find(window, k, None, None)):
        name = ct.create_unicode_buffer(100)
        class_name(k, name, len(name))
        shape.append((name.value,hex(api.style(k,-16)),hex(api.style(k,-20)),api.style(k,-12)))
    edge, first = wt.POINT(), wt.RECT()
    check(palette.to_screen(window, ct.byref(edge)) and bar and
          palette.menu_rect(window, bar, 0, ct.byref(first)), "missing system layout")
    session.record(stage, ids=ids, timing=timing, leftOffset=first.left - edge.x, shape=shape)
    expected = [0xefa0, 0xefa1, 0xefa3] if stage == "main" else [0xefa0, 0xefa3]
    check(ids == expected and first.left == edge.x and first.right > first.left, "not leading")
    check(session.prop(window, "Macdows.WindowStyler.Adapter.v1") == 301 and timing == 1 and
          api.style(window,-16) & 0xc00000 == 0x800000, "missing first-show title")
    return bar, shape


def main(binary, dest, app):
    buf = ct.create_unicode_buffer(160)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    bind("SetProcessDpiAwarenessContext", I, P)(-4)
    check(hashlib.sha256(app.read_bytes()).hexdigest() in {
        "e2b88a0b960146e1253b09a2d0568f8ac0bd47a49980f3b7faa693f5dff39776",
        "ea8e7e664125bf135c4cbb3e892b38cddf9f1b11637d171b2749d31c1dccaed0"
    }, "sample changed")
    session = palette.Startup(api, dest, binary)
    root = modal = None
    try:
        session.start()
        child = subprocess.Popen([app], cwd=dest)
        try:
            pid = child.pid
            root = dialog(pid)
            bar, _ = inspect(session, pid, root, "main")
            settings, = [h for h,n,e in buttons(root) if e and n.replace("&","").startswith(("设置","Settings"))]
            api.validate(settings,pid)
            check(api.post(settings,0xf5,None,None),"settings command")
            modal = dialog(pid,root)
            check(not palette.enabled(root),"owner still enabled")
            palette.message(pid, modal, 0)
            caption = inspect(session,pid,modal,"modal")
            palette.message(pid,modal,0x31a)
            check(inspect(session,pid,modal,"theme") == caption,"changed caption")
            cancel = palette.get_item(modal,2)
            api.validate(cancel,pid)
            check(any(h == cancel and e and n.replace("&","").startswith(("取消","Cancel"))
                      for h,n,e in buttons(modal)),"missing cancel")
            check(api.post(cancel,0xf5,None,None),"cancel command")
            deadline = time.monotonic()+2
            while time.monotonic()<deadline and (palette.visible(modal) or not palette.enabled(root)):
                time.sleep(.025)
            check(not palette.visible(modal) and palette.enabled(root) and api.menu(root)==bar,"no modal return")
            modal = None
            session.stop()
            check(not api.menu(root) and api.style(root,-16) & 0xc00000 == 0xc00000 and
                  not session.prop(root,"Macdows.WindowStyler.Owner.v1"),"restore")
            check(palette.enabled(settings), "settings unavailable after restore")
            session.record("restored", settingsEnabled=True, cancelled=True)
        finally:
            if child.poll() is None:
                for h in (modal,root):
                    if h and palette.visible(h):
                        api.validate(h,child.pid)
                        api.post(h,0x10,None,None)
                check(child.wait(timeout=3)==0,"viewer exit")
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(s).resolve(strict=True) for s in sys.argv[1:]))
