"""Check the native Views dialog in a fresh Chromium profile on an inactive desktop."""

import ctypes as c
import ctypes.wintypes as w
import importlib
import subprocess
import time
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup

P, U, I, W, bind, check = api.P, api.U, api.I, api.W, api.bind, api.check
name = c.create_unicode_buffer(256)
desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
check(
    bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, name, c.sizeof(name), None)
    and name.value.startswith("WindowChanger-StartupTest-Capture-"),
    "private desktop required",
)
r, d, exe = map(Path, sys.argv[1:4])
bind("SetProcessDpiAwarenessContext", I, P)(-4)
profile = d / "profile"
profile.mkdir()
session = Startup(api, d, r)
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-menu"))
tools = importlib.import_module("check-certificate-pages")
zoomed = bind("IsZoomed", I, P)
iconic = bind("IsIconic", I, P)
show = bind("ShowWindowAsync", I, P, I)


def adapter(h):
    return session.prop(h, "Macdows.WindowStyler.Adapter.v1") or 0


def widget(h):
    bind("GetClassNameW", I, P, W, I)(h, name, 256)
    return name.value == "Chrome_WidgetWin_1" and api.style(h, -16) & 0x80000


def frame(h, phase):
    api.validate(h, app.pid)
    bar = api.menu(h)
    ids = [tools.menu_id(bar, i) for i in range(api.count(bar))] if bar else []
    origin, cell = w.POINT(), w.RECT()
    left = None
    if bar and tools.to_screen(h, c.byref(origin)) and tools.menu_rect(h, bar, 0, c.byref(cell)):
        left = cell.left - origin.x
    timing = session.prop(h, "Macdows.WindowStyler.AttachTiming.v1")
    print(
        phase,
        "adapter",
        adapter(h),
        "timing",
        timing,
        "style",
        hex(api.style(h, -16) & 0xFFFFFFFF),
        "ex",
        hex(api.style(h, -20) & 0xFFFFFFFF),
        "ids",
        ids,
        "left",
        left,
        "tab adapter",
        adapter(main),
        flush=True,
    )
    check(not adapter(main) and not api.menu(main), "tab frame changed")
    check(
        adapter(h) == 301
        and timing == 1
        and ids == list(range(0xEFA0, 0xEFA4))
        and left == 0
        and api.style(h, -16) & 0xC00000 == 0x800000,
        "Views caption",
    )


def lamp(h, item):
    api.validate(h, app.pid)
    bar = api.menu(h)
    for msg, wp, lp in [
        (0x211, 0, 0),
        (0x11F, 0x80000000 | item, bar),
        (0x11F, 0xFFFF0000, 0),
        (0x212, 0, 0),
        (0x111, item, 0),
    ]:
        check(api.post(h, msg, wp, lp), "lamp command")
    time.sleep(0.52)


def open_tool():
    api.validate(main, app.pid)
    # Chromium 150 chrome/app/chrome_command_ids.h, IDC_TASK_MANAGER.
    check(api.post(main, 0x111, 40006, 0), "open standalone tool")
    time.sleep(0.93)
    (h,) = [h for h in tops() if h != main and widget(h)]
    frame(h, "show")
    return h


visible = bind("IsWindowVisible", I, P)


def tops():
    h = None
    while h := api.find(None, h, None, None):
        pid = U()
        api.owner(h, c.byref(pid))
        if pid.value == app.pid and visible(h):
            yield h


session.start()
app = None
try:
    with (d / "app.log").open("wb") as log:
        app = subprocess.Popen(
            [
                exe,
                "--user-data-dir=" + str(profile),
                "--no-first-run",
                "--no-default-browser-check",
                "--disable-background-networking",
                "--disable-sync",
                "--disable-extensions",
                "--disable-background-mode",
                "--disable-default-apps",
                "--new-window",
                "about:blank",
            ],
            stdout=log,
            stderr=subprocess.STDOUT,
        )
    time.sleep(2.6)
    (main,) = [h for h in tops() if widget(h)]
    h = open_tool()
    check(api.send(h, 0x31A, 0, 0, 2, 2400, c.byref(P())), "theme")
    time.sleep(0.25)
    frame(h, "theme")
    was = zoomed(h)
    lamp(h, 0xEFA2)
    check(zoomed(h) != was, "maximize")
    frame(h, "toggle")
    lamp(h, 0xEFA2)
    check(zoomed(h) == was, "restore")
    lamp(h, 0xEFA1)
    check(iconic(h), "minimize")
    show(h, 4)
    time.sleep(0.5)
    frame(h, "restore")
    lamp(h, 0xEFA0)
    check(h not in list(tops()) and main in list(tops()), "close tool only")
    h = open_tool()
    session.stop()
    time.sleep(0.25)
    check(
        not adapter(h) and not api.menu(h) and api.style(h, -16) & 0xC00000 == 0xC00000,
        "restore native title",
    )
    print("handoff ok", flush=True)
finally:
    session.stop()
    if app and app.poll() is None:
        for h in list(tops()):
            if not widget(h):
                continue
            api.validate(h, app.pid)
            api.post(h, 0x10, 0, 0)
        print("exited", app.wait(timeout=7))
