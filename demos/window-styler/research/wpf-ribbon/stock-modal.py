"""Native size reference for the installed WPF editor on a private desktop."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import os
import subprocess
import sys
import time

u, k = c.WinDLL("user32"), c.WinDLL("kernel32")
def fn(name, result, *args):
    f = getattr(u,name)
    f.argtypes, f.restype = args, result
    return f
P, U, I = c.c_void_p, c.c_uint, c.c_int
desk = fn("GetThreadDesktop",P,U)(k.GetCurrentThreadId())
name = c.create_unicode_buffer(256)
assert fn("GetUserObjectInformationW",I,P,I,P,U,P)(desk,2,name,c.sizeof(name),None)
assert name.value.startswith("WindowChanger-StartupTest-Capture-")
fn("SetProcessDPIAware",I)()
find = fn("FindWindowExW",P,P,P,P,P)
owner = fn("GetWindow",P,P,U)
visible = fn("IsWindowVisible",I,P)
identity = fn("GetWindowThreadProcessId",U,P,P)
attach = fn("AttachThreadInput",I,U,U,I)
post = fn("PostMessageW",I,P,U,P,P)
rect = fn("GetWindowRect",I,P,P)
def sample(parent):
    for _ in range(75):
        h = None
        while h := find(None,h,None,None):
            pid = U()
            tid = identity(h,c.byref(pid))
            if pid.value != child.pid or not visible(h) or owner(h,4) != parent:
                continue
            cls = c.create_unicode_buffer(256)
            fn("GetClassNameW",I,P,P,I)(h,cls,256)
            if not cls.value.startswith("HwndWrapper["):
                continue
            time.sleep(.5)
            r = w.RECT()
            assert rect(h,c.byref(r))
            print("owned",bool(parent),"size",r.right-r.left,r.bottom-r.top,flush=True)
            return h,tid
        time.sleep(.08)
    raise RuntimeError(("no editor window",child.poll()))
directory = Path(sys.argv[1])
document = directory / "empty.ps1"
with document.open("xb") as output:
    output.write(b"# title fixture\r\n# line 2\r\n")
env = dict(os.environ)
profile = directory / "profile"
for key in ("USERPROFILE","TEMP","TMP","HOME"):
    env[key] = str(profile)
for key, folder in (("LOCALAPPDATA","Local"),("APPDATA","Roaming")):
    path = profile / "AppData" / folder
    path.mkdir(exist_ok=True, parents=True)
    env[key] = str(path)
image = Path(env["WINDIR"])/"System32/WindowsPowerShell/v1.0/powershell_ise.exe"
child = subprocess.Popen(f'"{image}" -NoProfile -File "{document}"',executable=image,env=env,cwd=profile)
main, thread = sample(None)
time.sleep(1.5)
current = k.GetCurrentThreadId()
assert attach(current,thread,1)
try:
    state = (c.c_ubyte*256)()
    state[17] = state[162] = 128
    assert u.SetKeyboardState(state)
    assert post(main,256,71,0x220001) and post(main,257,71,0xc0220001)
    time.sleep(.25)
finally:
    u.SetKeyboardState((c.c_ubyte*256)())
    attach(current,thread,0)
dialog, dt = sample(main)
assert dt == thread
post(dialog,16,0,0)
time.sleep(.4)
post(main,16,0,0)
print("exit",child.wait(timeout=4))
