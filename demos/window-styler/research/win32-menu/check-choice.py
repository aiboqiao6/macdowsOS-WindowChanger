"""Check native mandatory and cancellable USER32 prompts on a private test desktop."""
import ctypes as ct
import importlib
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
from startup_menu import Startup
api = importlib.import_module("observe-document")
check, bind, P, I, U = api.check, api.bind, api.P, api.I, api.U


def verify(session, binary, dest, cancellable):
    role = "cancel-choice" if cancellable else "mandatory-choice"
    output = dest / (role + ".log")
    with output.open("xb") as log:
        child = subprocess.Popen([binary / "Win32CommonDialogProbe.exe", role, "restore", "-"], stdout=log)
    try:
        end = time.monotonic() + 5
        while True:
            win = api.find(None, None, "#32770", "WindowChanger choice")
            if win and output.exists() and "choice-theme" in output.read_text(errors="replace"):
                break
            check(child.poll() is None and time.monotonic() < end, "prompt did not become ready")
            time.sleep(.05)
        api.validate(win, child.pid)
        adapter = session.prop(win, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(win, "Macdows.WindowStyler.AttachTiming.v1")
        menu = api.menu(win)
        check(adapter == 301 and timing == 1 and menu and api.count(menu) == 4, "prompt first show")
        check("FAIL" not in output.read_text(errors="replace"), "prompt policy")
        session.record(role, adapter=adapter, timing=timing)
        if cancellable:
            check(api.post(win, 0x112, 0xf100, 0) and api.post(win, 0x100, 0x24, 0), "select Close")
        else:
            session.stop()
            api.validate(win, child.pid)
            check(not api.menu(win) and api.style(win, -16) & 0xc00000 == 0xc00000 and
                  not session.prop(win, "Macdows.WindowStyler.Owner.v1"), "caption not released")
            system = bind("GetSystemMenu", P, P, I)(win, 0)
            check(bind("GetMenuState", U, P, U, U)(system, 0xf060, 0) & 3, "Close enabled on release")
        check(api.post(win, 0x100, 0x0d, 0) and child.wait(timeout=4) == 0, "unexpected dialog response")
        session.record("returned", role=role, result="IDCANCEL" if cancellable else "IDNO")
    finally:
        if child.poll() is None:
            child.terminate()
            child.wait(timeout=4)


def main(binary, dest):
    buf = ct.create_unicode_buffer(256)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    session = Startup(api, dest, binary)
    try:
        session.start()
        for cancellable in (True, False):
            verify(session, binary, dest, cancellable)
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
