"""Check the system-caption mode of a private portable XAML terminal."""
import ctypes as ct
from ctypes import wintypes as wt
import importlib
import json
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
a = importlib.import_module("observe-document")
from startup_menu import Startup

P, U, I, W, bind, check = a.P, a.U, a.I, a.W, a.bind, a.check
visible = bind("IsWindowVisible", I, P)
iconic = bind("IsIconic", I, P)
prop = bind("GetPropW", P, P, W)


class TitleInfo(ct.Structure):
    _fields_ = [("size", U), ("bounds", wt.RECT), ("state", U * 6), ("items", wt.RECT * 6)]


def exercise(session, child, second=None, single=False, modes=False, reopen=False):
    desktop = "Windows.UI.Composition.DesktopWindowContentBridge"
    end = time.monotonic() + 6
    while time.monotonic() < end:
        check(child.poll() is None, "private instance exited")
        h = a.find(None, None, "CASCADIA_HOSTING_WINDOW_CLASS", None)
        if h and visible(h):
            a.validate(h, child.pid)
            break
        time.sleep(.08)
    else:
        raise RuntimeError("no private window")
    bridge = a.find(h, None, desktop, None)
    check(bridge and a.find(bridge, None, "Windows.UI.Input.InputSite.WindowClass", None), "no input site")

    def send(msg, w=0, l=0):
        a.validate(h, child.pid)
        check(a.send(h, msg, w, l, 2, 2400, ct.byref(P())), "send")

    time.sleep(.65)
    late = modes in ("fullscreen", "focus")
    if late:
        session.record("beforeController", mode=modes, style=hex(a.style(h, -16)))
        session.start()
        time.sleep(.8)
    adapter = prop(h, "Macdows.WindowStyler.Adapter.v1") or 0
    info = TitleInfo()
    info.size = ct.sizeof(info)
    send(0x33f, 0, ct.addressof(info))
    session.record("caption", adapter=adapter, style=hex(a.style(h, -16)),
                   states=list(info.state), attempts=session.metric(11),
                   synchronous=bool(prop(h, "Macdows.WindowStyler.Startup.Synchronous.v1")))
    if not late:
        check(adapter == 296 and not a.menu(h), "expected XAML adapter")
        check(all(info.state[i] & 0x8001 == 0x8001 for i in (2, 3, 5)), "native actions exposed")
        send(0x31a)
    script = Path(__file__).with_name("external-strip.ps1")
    args = ["powershell.exe", "-NoProfile", "-NonInteractive", "-MTA", "-File",
            script, str(h), str(child.pid)]
    if single:
        args.extend(["-Single"])
    if modes:
        from presenter_modes import exercise as switch_modes
        attempts = session.metric(11)
        returns = 0

        def inspect(stage):
            nonlocal returns
            a.validate(h, child.pid)
            if stage == "ReturnedTitle":
                returns += 1
                current = TitleInfo()
                current.size = ct.sizeof(current)
                send(0x33f, 0, ct.addressof(current))
                session.record(stage, states=list(current.state), attempts=session.metric(11))
                check(all(current.state[i] & 0x8001 == 0x8001 for i in (2, 3, 5)), "native controls returned")
            flags = ["-CheckMenu"] if returns == (1 if late else 3) and not single else []
            subprocess.run([*args, "-" + stage, *flags], check=True, timeout=6)
        switch_modes(h, a.owner(h, None), bind, check, inspect, session.root, modes, allow_discovery=late)
        check(session.metric(11) <= attempts + int(late and not adapter), "repeated discovery")
        session.stop()
        check(a.style(h, -16) & 0xc00000 == 0xc00000 and a.find(h, None, desktop, None) == bridge,
              "native title or content bridge not restored")
        session.record("released", style=hex(a.style(h, -16)), sameBridge=True)
        send(0x10)
        check(child.wait(timeout=5) == 0, "exit")
        return
    if second:
        if reopen:
            args.extend(["-LocalRoot", str(Path(child.args[0]).parent)])
        subprocess.run([*args, "-Second", second], check=True, timeout=22)
        check(child.wait(timeout=6) == 0 and not visible(h), "single-tab close")
        session.record("closed", confirmationCancelled=True, singleTabExited=True, collapsed=single)
        return
    subprocess.run(args, check=True, timeout=22)
    check(iconic(h), "minimize")
    send(0x112, 0xf120)
    time.sleep(.3)
    check(not iconic(h) and a.find(h, None, desktop, None) == bridge and visible(bridge), "restore")
    session.record("returned", bridge=bridge)
    session.stop()
    check(not a.menu(h) and (a.style(h, -16) & 0xc00000) == 0xc00000 and
          a.find(h, None, desktop, None) == bridge, "caption restoration")
    session.record("detach", extended=hex(a.style(h, -20)))
    send(0x10)
    check(child.wait(timeout=5) == 0, "exit")


def main(binary, dest, app, confirm=False, single=False, modes=False, reopen=False):
    buf = ct.create_unicode_buffer(180)
    desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=a.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    check(app.name == "WindowsTerminal.exe" and (app.parent / ".portable").is_file(),
          "use a private portable release")
    settings = json.loads((app.parent / "settings/settings.json").read_text(encoding="utf-8-sig"))
    check(settings.get("showTabsInTitlebar") is False, "expected tabs below the caption")
    check(settings.get("alwaysShowTabs") is (not single), "wrong portable single tab visibility")
    if reopen:
        check(single and confirm and (app.parent.parent / "inputs.json").is_file() and
              {"User.LocalTab": "f8", "Terminal.ClosePane": "f7"}.items() <=
              {item["id"]: item["keys"] for item in settings["keybindings"]}.items(),
              "use the private local strip fixture")
    if confirm:
        check(settings.get("warning.confirmCloseAllTabs") is True, "enable portable tab warning")
    bind("SetThreadDpiAwarenessContext", P, P)(-4)
    session = Startup(a, dest, binary)
    event = second = None
    try:
        flags = {"fullscreen": ["-F"], "focus": ["-f"]}.get(modes, [])
        if not flags:
            session.start()
        args = [app, *flags, "-w", "new", "new-tab", "--title", "SystemFrame"]
        if confirm:
            args.append("--suppressApplicationTitle")
        args.extend([sys.executable, "-I", "-c", "import time\ntime.sleep(32)"])
        if confirm:
            second = "StripPeer-" + str(time.monotonic_ns())
            event = bind("CreateEventW", P, P, I, I, W, dll=a.kernel)(None, True, False, second)
            check(event, "tab event")
            args.extend([";", "new-tab", "--title", second, "--suppressApplicationTitle",
                         sys.executable, "-I", "-B", Path(__file__).with_name("check-installed.py").resolve(),
                         "--hold", second])
        elif not single and not modes:
            subprocess.run([binary / "Win32IslandFrameProbe.exe", dest / "body.log", "--composed"],
                           check=True, timeout=5)
        with subprocess.Popen(args, cwd=dest) as child:
            try:
                exercise(session, child, second, single, modes, reopen)
            finally:
                if child.poll() is None:
                    child.terminate()
    finally:
        if event:
            bind("SetEvent", I, P, dll=a.kernel)(event)
            bind("CloseHandle", I, P, dll=a.kernel)(event)
        session.stop()


if __name__ == "__main__":
    options = set(sys.argv[4:])
    switches = {"--modes": "cycle", "--late-fullscreen": "fullscreen", "--late-focus": "focus"}
    choice = options - {"--single", "--reopen"}
    check(len(choice) <= 1 and choice <= switches.keys() | {"--confirm"}, "unknown mode")
    main(*(Path(x).resolve(strict=True) for x in sys.argv[1:4]),
         confirm="--confirm" in options, reopen="--reopen" in options, single="--single" in options, modes=switches.get(next(iter(choice), None)))

