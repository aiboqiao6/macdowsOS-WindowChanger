"""Observe a fresh, short-lived tab host, only on the private runner desktop."""
import ctypes as ct
import os
import json
import tempfile
from pathlib import Path
import subprocess
import sys
import time

user, kernel = ct.WinDLL("user32", use_last_error=True), ct.WinDLL("kernel32", use_last_error=True)
P, W, U, I = ct.c_void_p, ct.c_wchar_p, ct.c_uint, ct.c_int


def api(name, result, *args, dll=user):
    fn = getattr(dll, name)
    fn.argtypes, fn.restype = args, result
    return fn


find = api("FindWindowExW", P, P, P, W, W)
owner = api("GetWindowThreadProcessId", U, P, ct.POINTER(U))
visible = api("IsWindowVisible", I, P)
send = api("SendMessageTimeoutW", P, P, U, P, P, U, U, ct.POINTER(P))


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def related(pid, child, image):
    if pid == child.pid:
        return True
    # MSIX may forward the activation to a second instance of the same
    # image. Confirm the immediate parent and path, only on this desktop.
    class Process(ct.Structure):
        _fields_ = [("size", U), ("usage", U), ("pid", U), ("heap", P), ("module", U),
                    ("threads", U), ("parent", U), ("priority", I), ("flags", U), ("name", ct.c_wchar * 260)]
    tool = api("CreateToolhelp32Snapshot", P, U, U, dll=kernel)(2, 0)
    close = api("CloseHandle", I, P, dll=kernel)
    entry = Process()
    entry.size = ct.sizeof(entry)
    try:
        ok = api("Process32FirstW", I, P, P, dll=kernel)(tool, ct.byref(entry))
        while ok:
            if entry.pid == pid and entry.parent == child.pid:
                handle = api("OpenProcess", P, U, I, U, dll=kernel)(0x1000, False, pid)
                if not handle:
                    return False
                try:
                    buf, n = ct.create_unicode_buffer(1024), U(1024)
                    return api("QueryFullProcessImageNameW", I, P, U, W, P, dll=kernel)(
                        handle, 0, buf, ct.byref(n)) and Path(buf.value) == image
                finally:
                    close(handle)
            ok = api("Process32NextW", I, P, P, dll=kernel)(tool, ct.byref(entry))
    finally:
        close(tool)
    return False


def inspect(root, image, runtime=None, startup=False, move=False, menu=False, modes=False):
    thread = api("GetCurrentThreadId", U, dll=kernel)()
    desktop = api("GetThreadDesktop", P, U)(thread)
    name = ct.create_unicode_buffer(256)
    check(api("GetUserObjectInformationW", I, P, I, W, U, P)(
        desktop, 2, name, ct.sizeof(name), None) and
        name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    check(image.name == "WindowsTerminal.exe" and (image.parent.name.startswith("Microsoft.WindowsTerminal_") or (image.parent / ".portable").is_file()),
          "expected packaged or portable sample")
    run = Path(tempfile.mkdtemp(prefix="session-",dir=root))
    print(run, flush=True)
    env = dict(os.environ, WC_ISLAND_OBSERVATION=str(run), WC_ISLAND_DESKTOP=name.value)
    if not startup:
        if move or menu or modes:
            check(runtime and (image.parent / ".portable").is_file(), "requires isolated portable host")
        return observe(root, image, runtime, run, env, move=move, menu=menu, modes=modes)
    check(runtime and (image.parent / ".portable").is_file(), "startup requires isolated portable sample")
    with (run / "controller.log").open("xb") as output:
        proc = subprocess.Popen([runtime / "ControllerTestHost.exe", "--background", "--desktop-startup",
                                 "--test-mode", "drag-start-" + str(os.getpid())], cwd=runtime,
                                stdout=output, stderr=subprocess.STDOUT)
        ctl, pid = None, U()
        message = api("RegisterWindowMessageW", U, W)("Macdows.WindowChanger.Test.v3")

        def metric(code):
            result = P()
            check(ctl and owner(ctl, ct.byref(pid)) and pid.value == proc.pid and
                  send(ctl, message, code, None, 2, 4000, ct.byref(result)), "startup status")
            return result.value or 0
        try:
            check(api("WaitForInputIdle", U, P, U)(int(proc._handle), 5000) == 0, "startup controller")
            ctl = find(None, None, "Macdows.WindowStyler.Controller.v1", None)
            check(metric(22) == 1 and not metric(25), "startup registration unavailable")
            observe(root, image, runtime, run, env, metric, modes=modes)
        finally:
            if ctl and owner(ctl, ct.byref(pid)) and pid.value == proc.pid:
                api("PostMessageW", I, P, U, P, P)(ctl, message, 9, None)
            check(proc.wait(timeout=6) == 0, "startup controller exit")


def observe(root, image, runtime, run, env, startup_metric=None, move=False, menu=False, modes=False):
    # The child exits on its own even if the installed application brokers the request.
    flags = {"fullscreen": ["-F"], "focus": ["-f"]}.get(modes, [])
    child = subprocess.Popen([image, *flags, "-w", "new", "new-tab", "--title", "IslandCheck",
                              sys.executable, "-I", "-c", "import time\ntime.sleep(21)"],
                             env=env, cwd=root)
    end = time.monotonic() + 7
    seen = set()
    known = {child.pid}
    while time.monotonic() < end:
        check(child.poll() is None, f"launcher exited or handed off ({child.returncode}), no access to other processes")
        frame = None
        while frame := find(None, frame, None, None):
            pid = U()
            tid = owner(frame, ct.byref(pid))
            if pid.value not in seen:
                seen.add(pid.value)
                if related(pid.value, child, image):
                    known.add(pid.value)
                    print("private instance", pid.value, flush=True)
            if pid.value in known and visible(frame) and find(
                    frame, None, "Windows.UI.Composition.DesktopWindowContentBridge", None):
                break
        if frame:
            break
        time.sleep(.08)
    else:
        raise RuntimeError("no source in private process")
    actual = pid.value
    time.sleep(.45)
    check(child.poll() is None and owner(frame, ct.byref(pid)) == tid and pid.value == actual, "stale owner")
    registered = runtime is not None
    runtime = runtime or root / "private"
    prop = api("GetPropW", P, P, W)
    adapter = "Macdows.WindowStyler.Adapter.v1"

    def external(stage):
        check(child.poll() is None and owner(frame, ct.byref(pid)) == tid and pid.value == actual, "host changed")
        script = Path(__file__).with_name("external-presenter.ps1")
        with (run / "actions.log").open("ab") as out:
            subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-MTA", "-File", script, str(frame), str(actual), stage],
                           stdout=out, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW, timeout=12, check=True)

    if startup_metric:
        def value(key):
            return prop(frame, "Macdows.WindowStyler." + key + ".v1") or 0
        status = dict(adapter=value("Adapter"), timing=value("AttachTiming"), synchronous=value("Startup.Synchronous"),
                      attempts=startup_metric(11), hidden=startup_metric(23), accepted=startup_metric(24))
        print(status, flush=True)
        (run / "startup.json").write_text(json.dumps(status), encoding="utf-8")
        check(status["adapter"] == 296, "startup missed presenter")
        if modes:
            from presenter_modes import exercise
            exercise(frame, tid, api, check, external, run, modes)
            check(startup_metric(11) == status["attempts"], "repeated startup discovery")
            print((run / "actions.log").read_text(encoding="utf8"), flush=True)
        return

    msg = api("RegisterWindowMessageW", U, W)("Macdows.WindowChanger.Test.v3")
    completed = False
    with (run / "controller.log").open("xb") as output:
        process = subprocess.Popen([runtime / "ControllerTestHost.exe", "--background", "--scope-pid",
                                    str(actual), "--test-mode", f"island-drag-{actual}"],
                                   cwd=runtime, stdout=output, stderr=subprocess.STDOUT)
        ctl = None
        try:
            check(api("WaitForInputIdle", U, P, U)(int(process._handle), 4000) == 0, "controller startup")
            ctl = find(None, None, "Macdows.WindowStyler.Controller.v1", None)
            check(ctl and owner(ctl, ct.byref(pid)) and pid.value == process.pid, "controller identity")
            def metric(code):
                result = P()
                check(send(ctl, msg, code, None, 2, 2200, ct.byref(result)), "controller response")
                return result.value or 0
            check(metric(14) == actual, "scope mismatch")
            time.sleep(1.2)
            print("attempts", metric(11), "registered", prop(frame, adapter), flush=True)
            if registered:
                if modes:
                    from presenter_modes import exercise
                    exercise(frame, tid, api, check, external, run, modes)
                    check(prop(frame, adapter) == 296 and metric(11) == 1, "lost or repeated attachment")
                    completed = True
                    return
                check(prop(frame, adapter) == 296, "formal adapter missing")
                if move:
                    from presenter_move import exercise
                    exercise(frame, tid, api, check, run, "attached")
                    check(prop(frame, adapter) == 296 and metric(11) == 1, "lost or repeated attachment")
                    external("Paired")
                    completed = True
                    return
                if menu:
                    class GuiInfo(ct.Structure):
                        _fields_ = [('size', U), ('flags', U), ('active', P), ('focus', P), ('capture', P),
                                    ('menuOwner', P), ('move', P), ('caret', P), ('bounds', I * 4)]
                    info = GuiInfo(ct.sizeof(GuiInfo))
                    query = api("GetGUIThreadInfo", I, U, ct.POINTER(GuiInfo))
                    post = api("PostMessageW", I, P, U, P, P)
                    check(post(frame, 0x112, 0xf100, 32), "system menu dispatch")
                    try:
                        time.sleep(.3)
                        check(query(tid, ct.byref(info)) and info.menuOwner == frame and info.flags & 8,
                              "system menu did not open")
                    finally:
                        if owner(frame, ct.byref(pid)) == tid and pid.value == actual:
                            post(frame, 0x1f, 0, 0)
                    time.sleep(.25)
                    check(query(tid, ct.byref(info)) and not (info.flags & 4), "menu not cancelled")
                    print("system menu opened and cancelled", flush=True)
                external("Active")
                check(api("IsIconic", I, P)(frame), "minimize failed")
                check(send(frame, 0x112, 0xf120, None, 3, 1800, ct.byref(P())), "restore window")
                time.sleep(.35)
                check(not api("IsIconic", I, P)(frame), "minimize did not restore")
                completed = True
                return
            data = (run / "layout.log").read_text(encoding="utf-8")
            print(data, flush=True)
            check(data.startswith(f"pid={actual} ") and "bound=1" in data, "no matching island")
            test = api("RegisterWindowMessageW", U, W)("WindowChanger.Research.PrivatePresenter.1")
            zoom = api("IsZoomed", I, P)
            iconic = api("IsIconic", I, P)

            def inspect_action(action):
                check(owner(frame, ct.byref(pid)) == tid and pid.value == actual, "stale host")
                result = P()
                check(send(frame, test, action, None, 3, 1800, ct.byref(result)) and result.value == 1,
                      "original title did not retain ownership")
                time.sleep(.35)
            check(not zoom(frame), "expected normal window at start")
            inspect_action(2)
            check(zoom(frame), "maximize failed")
            inspect_action(2)
            check(not zoom(frame), "restore failed")
            inspect_action(1)
            check(iconic(frame), "minimize failed")
            check(send(frame, 0x112, 0xf120, None, 3, 1800, ct.byref(P())), "restore window")
            time.sleep(.35)
            inspect_action(0)
            check(not iconic(frame) and not zoom(frame), "unexpected window state")

        finally:
            if ctl and owner(ctl, ct.byref(pid)) and pid.value == process.pid:
                api("PostMessageW", I, P, U, P, P)(ctl, msg, 9, None)
            check(process.wait(timeout=5) == 0, "controller exit")
            if registered and completed:
                time.sleep(.25)
                check(not prop(frame, adapter), "adapter did not detach")
                if move:
                    exercise(frame, tid, api, check, run, "released")
                external("Released")
                print((run / "actions.log").read_text(encoding="utf8"), flush=True)
            if (run / "layout.log").exists():
                data = (run / "layout.log").read_text(encoding="utf-8")
                print(data.partition("bound=1")[2], flush=True)
    check("restored=1" in data and data.count("windowCommand=") == 3, "unexpected dispatch or incomplete detach")


if __name__ == "__main__":
    args = sys.argv[1:]
    startup = "--startup" in args
    if startup:
        args.remove("--startup")
    move = args[-1:] == ["--move"]
    menu = args[-1:] == ["--menu"]
    modes = {"--modes": "cycle", "--from-fullscreen": "fullscreen", "--from-focus": "focus"}.get(args[-1])
    inspect(*map(Path, args[:-1] if move or menu or modes else args),
            startup=startup, move=move, menu=menu, modes=modes)
