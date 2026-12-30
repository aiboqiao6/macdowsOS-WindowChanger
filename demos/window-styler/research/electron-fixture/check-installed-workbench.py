"""Exercise a fresh isolated Electron workbench profile. Never touch the user's settings."""
import ctypes as ct
import importlib
import json
from pathlib import Path
import os, subprocess, sys, time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"win32-menu"))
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
binary, out, exe = map(Path, sys.argv[1:4])
out.mkdir()
custom = "--custom" in sys.argv
if "--launcher" not in sys.argv:
    profile = out/"profile"
    (profile/"User").mkdir(parents=True)
    (profile/"User/settings.json").write_text(json.dumps({
        "window.titleBarStyle": "custom" if custom else "native",
        "window.menuBarVisibility": "classic",
        "workbench.startupEditor": "none",
        "telemetry.telemetryLevel": "off",
        "update.mode": "none",
        "extensions.autoCheckUpdates": False,
        "extensions.autoUpdate": False
    }))
session = sheet.Startup(api, out, binary)
app = None

def frames():
    return [h for h in capture.windows(app.pid) if capture.describe(h)["cls"] == "Chrome_WidgetWin_1"
            and not capture.describe(h)["owner"]]

def capture_view(hwnd, path):
    # The client belongs to this test process on the isolated desktop.
    from PIL import Image
    gdi = ct.WinDLL("gdi32")
    bounds = (I*4)()
    check(api.bind("GetWindowRect", I, P, P)(hwnd, bounds), "client")
    w,h = bounds[2]-bounds[0], min(160, bounds[3]-bounds[1])
    check(0 < w <= 5000 and 0 < h <= 3200, "unexpected view dimensions")
    dc = api.bind("CreateCompatibleDC", P, P, dll=gdi)(None)
    info = (U*10)(40,w,-h,0x200001)
    pixels = P()
    bmp = api.bind("CreateDIBSection", P, P, P, U, P, P, U, dll=gdi)(dc,info,0,ct.byref(pixels),None,0)
    check(dc and bmp and pixels.value, "capture surface")
    select = api.bind("SelectObject", P, P, P, dll=gdi)
    previous = select(dc,bmp)
    try:
        check(api.bind("PrintWindow", I, P, P, U)(hwnd,dc,2), "print view")
        im = Image.frombytes("RGB",(w,h),ct.string_at(pixels,w*h*4),"raw","BGRX")
        im.save(path)
        if "--compare-title" in sys.argv:
            reference = Path(sys.argv[sys.argv.index("--compare-title")+1])
            with Image.open(reference) as stock:
                # Compare the dominant color inside all three native menu slots
                # against the active stock caption, independent of its text.
                row = sheet.wt.RECT()
                frame = sheet.wt.RECT()
                check(bind("GetWindowRect", I, P, P)(hwnd, ct.byref(frame)), "window rect")
                for i in range(3):
                    check(sheet.menu_rect(hwnd, api.menu(hwnd), i, ct.byref(row)), "menu slot")
                    bounds = (row.left-frame.left, row.top-frame.top, row.right-frame.left, row.bottom-frame.top)
                    def dominant(img):
                        return max(img.crop(bounds).getcolors(100000))[1]
                    check(dominant(im) == dominant(stock), f"{path.name} slot {i} differs from stock")
                print("PASS stock caption", path.name, dominant(im), flush=True)
    finally:
        select(dc,previous)
        api.bind("DeleteObject", I, P, dll=gdi)(bmp)
        api.bind("DeleteDC", I, P, dll=gdi)(dc)


def state(h):
    api.validate(h, app.pid)
    wi = (U*16)()
    wi[0] = 60
    check(bind("GetWindowInfo", I, P, P)(h, wi), "caption state")
    print("active caption", wi[11], flush=True)
    info = capture.describe(h)
    bar = api.menu(h)
    ids = [sheet.menu_id(bar, i) for i in range(info["menu"])]
    print(info, ids, flush=True)
    for attr in [20, 35, 36]:
        v = U()
        if not bind("DwmGetWindowAttribute", I, P, U, P, U, dll=ct.WinDLL("dwmapi"))(h, attr, ct.byref(v), 4):
            print("DWM",attr,hex(v.value),flush=True)
    if custom:
        check(not info["adapter"] and not ids, "custom frame was changed")
    else:
        if "--stock" in sys.argv:
            check(not info["adapter"] and not ids, "expected original title")
            return
        check(info["adapter"] == 301 and info["timing"] == 1 and ids == list(range(0xefa0, 0xefa4)),
              "native frame")
        origin, cell = sheet.wt.POINT(), sheet.wt.RECT()
        check(sheet.to_screen(h,ct.byref(origin)) and sheet.menu_rect(h,bar,0,ct.byref(cell))
              and origin.x == cell.left, "left edge")
        print("PASS leading title", flush=True)
        check(api.style(h, -16) & 0xc00000 == 0x800000, "original caption")

def lamp(h, command):
    api.validate(h, app.pid)
    for m, w, l in [(0x211,0,0),(0x11f,0x80000000 | command,api.menu(h)),
                    (0x11f,0xffff0000,0),(0x212,0,0),(0x111,command,0)]:
        check(api.post(h, m, w, l), "menu action")
    time.sleep(.4)

class NativeLaunch:
    def __init__(self, script):
        result = subprocess.run(["node", script, "--native", exe], cwd=out,
                                env={**os.environ, "LOCALAPPDATA":str(out)},
                                capture_output=True, text=True, check=True, timeout=8)
        print(result.stdout, flush=True)
        check(result.stdout.startswith("Native workbench PID "), "launcher")
        self.pid = int(result.stdout.split()[-1])
        self.handle = bind("OpenProcess", P, U, I, U, dll=api.kernel)(0x101000, 0, self.pid)
        check(self.handle, "process")
        configs = list((out/"WindowChanger/Workbenches").glob("*-native/profile/User/settings.json"))
        check(len(configs)==1 and json.loads(configs[0].read_text())["window.titleBarStyle"]=="native",
              "isolated profile")

    def poll(self):
        result = U()
        check(bind("GetExitCodeProcess", I, P, ct.POINTER(U), dll=api.kernel)(self.handle, ct.byref(result)), "process status")
        return None if result.value == 259 else result.value

    def wait(self, timeout):
        check(bind("WaitForSingleObject", U, P, U, dll=api.kernel)(self.handle, timeout*1000)==0, "exit timeout")
        return self.poll()

try:
    if "--stock" not in sys.argv:
        session.start()
    if "--launcher" in sys.argv:
        app = NativeLaunch(Path(sys.argv[sys.argv.index("--launcher")+1]).resolve(strict=True))
    else:
        with (out/"output.log").open("wb") as f:
            app = subprocess.Popen([exe, "--user-data-dir="+str(profile), "--extensions-dir="+str(out/"extensions"),
                "--disable-extensions", "--disable-updates", "--skip-welcome", "--skip-release-notes", "--new-window"],
                cwd=out, stdout=f, stderr=subprocess.STDOUT)
    end = time.monotonic()+12
    while time.monotonic()<end and app.poll() is None and not frames():
        time.sleep(.1)
    time.sleep(1)
    h, = frames()
    state(h)
    capture_view(h, out/"start.png")
    check(api.send(h, 0x31a, 0, 0, 2, 3000, ct.byref(P())), "theme")
    time.sleep(.24)
    state(h)
    if "--compare-title" in sys.argv:
        capture_view(h, out/"theme.png")
    if not custom and "--stock" not in sys.argv:
        was = api.zoomed(h)
        lamp(h, 0xefa2)
        check(api.zoomed(h) != was, "toggle")
        lamp(h, 0xefa2)
        check(api.zoomed(h) == was, "restore")
        lamp(h, 0xefa1)
        check(bind("IsIconic",I,P)(h), "minimize")
        bind("ShowWindowAsync", I, P, I)(h, 9)
        time.sleep(.45)
        state(h)
        capture_view(h, out/"restore.png")
        lamp(h, 0xefa0)
        check(app.wait(timeout=8)==0, "red close")
    print("PASS", "stock" if "--stock" in sys.argv else "custom untouched" if custom else "native workbench", flush=True)
finally:
    try:
        if app and app.poll() is None:
            for h in frames():
                api.validate(h, app.pid)
                api.post(h, 0x10, 0, 0)
            print("exit", app.wait(timeout=8), flush=True)
    finally:
        if isinstance(app, NativeLaunch):
            bind("CloseHandle", I, P, dll=api.kernel)(app.handle)
        session.stop()
