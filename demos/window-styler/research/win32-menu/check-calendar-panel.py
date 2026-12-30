"""Open the installed calendar editor on a private desktop. Never change or accept a value."""
import ctypes as ct
import importlib
from pathlib import Path
import os, subprocess, sys, time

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


def check_title(h):
    info = capture.describe(h)
    ids = [sheet.menu_id(api.menu(h), i) for i in range(info["menu"])]
    print("frame", info["adapter"], info["timing"], ids, flush=True)
    check(info["adapter"] == 301 and info["timing"] == 1 and ids == [0xefa0, 0xefa3], "title")
    pt, cell = sheet.wt.POINT(), sheet.wt.RECT()
    check(sheet.to_screen(h, ct.byref(pt)) and sheet.menu_rect(h, api.menu(h), 0, ct.byref(cell))
          and pt.x == cell.left, "leading close")

def run():
    root = wait(lambda: next((h for h in capture.windows(proc.pid) if cls(h)=="#32770" and
                              descendant(h, "clockwndmain")), None), "clock sheet")
    page = bind("GetParent",P,P)(descendant(root, "clockwndmain"))
    change = control(page, 116)
    print("sheet",capture.describe(root),flush=True)
    check(change and cls(change) == "button" and enabled(change) and sheet.visible(change), "date editor unavailable")
    post(change, 0xf5)
    editor = wait(lambda: next((h for h in capture.windows(proc.pid) if h != root and
                                cls(h)=="#32770" and descendant(h,"sysmonthcal32")), None), "date editor")
    print("editor", capture.describe(editor),flush=True)
    check(not enabled(root) and owner(editor,4) == root, "modal relationship")
    check_title(editor)
    def snapshot():
        return [(c, cls(c), enabled(c),sheet.visible(c)) for c in children(editor)]
    before = snapshot()
    check({"clockwndmain","digitalclock","sysmonthcal32"} <= {k for _,k,_,_ in before}, "date controls")
    send(editor,0x31a)
    send(editor,0xf)
    check_title(editor)
    check(snapshot()==before, "refresh changed controls")
    close(editor)
    wait(lambda: enabled(root), "owner disabled")
    print("PASS calendar refresh and parent restored", flush=True)
    post(root,0x10)
    check(proc.wait(timeout=5)==0, "sheet exit")

proc = None
try:
    session.start()
    system = Path(os.environ["WINDIR"])/"System32"
    proc = subprocess.Popen([system/"rundll32.exe","shell32.dll,Control_RunDLL",system/"timedate.cpl"],cwd=system)
    run()
finally:
    try:
        if proc and proc.poll() is None:
            for _ in range(3):
                for h in capture.windows(proc.pid):
                    if cls(h)=="#32770" and enabled(h):
                        post(h,0x10)
                time.sleep(.2)
                if proc.poll() is not None:
                    break
            print("exit",proc.wait(timeout=5),flush=True)
    finally:
        session.stop()
