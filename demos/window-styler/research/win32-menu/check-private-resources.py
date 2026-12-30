"""Check actual private dialog controls in a separate Regedit /m. No edits or confirmation."""
import ctypes as ct
import importlib
from pathlib import Path
import os, subprocess, sys, time, winreg

sheet = importlib.import_module("check-certificate-pages")
capture = importlib.import_module("installed-system-roles")
api = sheet.api
P, U, I, W = api.P, api.U, api.I, api.W
bind, check = api.bind, api.check
desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
name = ct.create_unicode_buffer(256)
check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, name, ct.sizeof(name), None)
      and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
bind("SetProcessDpiAwarenessContext", I, P)(-4)
out = Path(sys.argv[2])
out.mkdir()
session = sheet.Startup(api, out, Path(sys.argv[1]))
enabled = bind("IsWindowEnabled", I, P)
control = bind("GetDlgItem", P, P, I)
owner = bind("GetWindow", P, P, U)
reg = r"Software\Microsoft\Windows\CurrentVersion\Applets\Regedit"
with winreg.OpenKey(winreg.HKEY_CURRENT_USER, reg) as pref:
    original = winreg.QueryValueEx(pref, "LastKey")[0]

def send(h, m, w=0, l=0):
    api.validate(h, proc.pid)
    result = P()
    check(api.send(h, m, w, l, 2, 2000, ct.byref(result)), ("send", hex(m)))
    return result.value or 0

def post(h, m, w=0, l=0):
    api.validate(h, proc.pid)
    check(api.post(h, m, w, l), "post")

def wait(test, desc):
    end = time.monotonic() + 4
    while time.monotonic() < end:
        value = test()
        if value:
            return value
        time.sleep(.06)
    raise RuntimeError(desc)

def children(h):
    c = owner(h, 5)
    while c:
        yield c
        c = owner(c, 2)

def cls(h):
    buf = ct.create_unicode_buffer(128)
    bind("GetClassNameW", I, P, W, I)(h, buf, 128)
    return buf.value.lower()

def descendant(h, kind):
    for c in children(h):
        if cls(c) == kind:
            return c
        child = descendant(c, kind)
        if child:
            return child

def navigate(path):
    buf = ct.create_unicode_buffer(path)
    check(send(address, 12, 0, ct.addressof(buf)), "address")
    post(address, 0x100, 13, 0x1c0001)
    post(address, 0x101, 13, 0xc01c0001)
    time.sleep(.35)

def dialog(parent):
    return wait(lambda: next((h for h in capture.windows(proc.pid)
                             if owner(h, 4) == parent and cls(h) == "#32770"), None), "opening dialog")

def inspect(h, kind, count, static):
    def snapshot():
        info = capture.describe(h)
        ids = [sheet.menu_id(api.menu(h), i) for i in range(info["menu"])]
        return info["adapter"], ids, [(c, cls(c), enabled(c)) for c in children(h)]
    state = snapshot()
    print("dialog", state, flush=True)
    check(state[:2] == (301, [0xefa0, 0xefa3]), "missing title")
    kinds = [k for c, k, e in state[2]]
    check(kinds.count(kind) == count and kinds.count("static") == static, "layout")
    send(h, 0x31a)
    send(h, 0x0f)
    check(snapshot() == state, "refresh")
    print("PASS", kind, count, static, "refresh", flush=True)

def close(h):
    time.sleep(.15)
    bar = api.menu(h)
    check(sheet.menu_id(bar, 0) == 0xefa0, "red")
    for m,w,l in [(0x211,0,0),(0x11f,0x8000efa0,bar),(0x11f,0xffff0000,0),(0x212,0,0)]:
        post(h,m,w,l)
    post(h, 0x111, 0xefa0)
    try:
        wait(lambda: h not in capture.windows(proc.pid), "red close")
    except RuntimeError:
        print("red diagnostic",enabled(h),api.menu(h),bar,flush=True)
        post(h,0x112,0xf060)
        time.sleep(.35)
        print("SC_CLOSE dismissed",h not in capture.windows(proc.pid),flush=True)
        raise
    print("PASS red close", flush=True)

def run():
    global address
    frame = wait(lambda: next((h for h in capture.windows(proc.pid) if cls(h) == "regedit_regedit"), None), "main")
    print(capture.describe(frame), flush=True)
    address = descendant(frame, "edit")
    view = descendant(frame, "syslistview32")
    check(address and view, "address and list")
    paths = [(r"HARDWARE\RESOURCEMAP\System Resources\Physical Memory", 8, "columnlistbox", 0),
             (r"SYSTEM\CurrentControlSet\Enum\ACPI\AMDI0010\1\LogConf", 10, "columnlistbox", 6),
             (r"SYSTEM\MountedDevices", 3, "hex", 2)]
    for path, typ, kind, static in paths:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, path) as key:
            values = sorted((winreg.EnumValue(key, i) for i in range(winreg.QueryInfoKey(key)[1])),
                            key=lambda v: v[0].lower())
            idx = next(i for i,v in enumerate(values, 1) if v[2] == typ)
            print("test type", typ, "index", idx, flush=True)
            navigate("HKEY_LOCAL_MACHINE\\" + path)
            print("rows", send(view,0x1004), flush=True)
            check(send(view,0x1004) == len(values)+1, "value list")
            post(view, 0x100, 0x24, 1)
            for _ in range(idx):
                post(view, 0x100, 0x28, 1)
            time.sleep(.15)
            check(send(view, 0x100c, -1, 2) == idx, "selection")
            post(view, 0x100, 13, 0x1c0001)
            h = dialog(frame)
            inspect(h, kind, 1, static)
            if typ == 8:
                button = control(h, 0x4b3)
                listing = control(h, 0x4b5)
                print("contents",capture.describe(listing), flush=True)
                box = descendant(listing, "listbox") or listing
                post(box, 0x100, 0x24, 1)
                time.sleep(.18)
                print("selection",send(box,0x188),enabled(button),flush=True)
                check(button and cls(button) == "button" and enabled(button), "show resources")
                post(button, 0xf5)
                nested = dialog(h)
                inspect(nested, kind, 5, 17)
                close(nested)
                check(enabled(h), "parent enabled")
            close(h)
            check(enabled(frame), "frame enabled")
            check(values == sorted((winreg.EnumValue(key,i) for i in range(winreg.QueryInfoKey(key)[1])),
                                   key=lambda v: v[0].lower()), "data changed")
            print("PASS unchanged type", typ, flush=True)

address = proc = None
try:
    session.start()
    proc = subprocess.Popen([Path(os.environ["WINDIR"])/"regedit.exe", "/m"], cwd=out)
    bind("WaitForInputIdle",U,P,U)(int(proc._handle),5000)
    run()
finally:
    try:
        if proc and proc.poll() is None:
            for _ in range(4):
                dialogs = [h for h in capture.windows(proc.pid) if cls(h) == "#32770" and enabled(h)]
                if not dialogs:
                    break
                post(dialogs[0], 0x10)
                time.sleep(.2)
            if address and original:
                navigate(original)
            for h in capture.windows(proc.pid):
                if cls(h) == "regedit_regedit":
                    post(h, 0x10)
            print("exit", proc.wait(timeout=6), flush=True)
    finally:
        session.stop()
