"""Test a native, tray-minimized Tauri document on a private desktop."""
import ctypes as c
from ctypes import wintypes as w
import json, os, runpy, subprocess, sys, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'research/netui-title'))
from session import bind, check, find, iconic, idle, pid, post, prop, send, test, visible

x = runpy.run_path(str(root / 'research/read-caption-ownership.py'))
desktop = bind('GetThreadDesktop', w.HANDLE, w.DWORD)(c.windll.kernel32.GetCurrentThreadId())
name = c.create_unicode_buffer(256)
check(bind('GetUserObjectInformationW', w.BOOL, w.HANDLE, w.INT, c.c_void_p, w.DWORD, c.c_void_p)(
    desktop, 2, name, c.sizeof(name), None) and name.value.startswith('WindowChanger-StartupTest-Capture-'),
    'inactive desktop required')
check(not c.windll.shell32.IsUserAnAdmin(), 'ordinary user test only')
program, out = map(lambda v: Path(v).resolve(), sys.argv[1:])
out.mkdir(exist_ok=False)
log = out / 'handoff.txt'
exe = root / 'out/tauri-title/target/debug/title-grid-check.exe'
show = bind('ShowWindowAsync', w.BOOL, w.HWND, c.c_int)
foreground = bind('GetForegroundWindow', w.HWND)
menu = bind('GetMenu', w.HMENU, w.HWND)
msg = bind('RegisterWindowMessageW', w.UINT, w.LPCWSTR)('Macdows.WindowStyler.Diagnostics.v1')
placement = bind('GetWindowPlacement', w.BOOL, w.HWND, c.c_void_p)
client = bind('GetClientRect', w.BOOL, w.HWND, c.c_void_p)
child = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)


def wait(fn, reason, seconds=4):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = fn()
        if value:
            return value
        time.sleep(.04)
    raise RuntimeError(reason)


def bounds():
    # WINDOWPLACEMENT on Win32 has three UINTs, two POINTs and one RECT.
    data = (c.c_int32 * 11)()
    data[0] = c.sizeof(data)
    check(placement(frame, c.byref(data)), 'placement')
    return [data[2], *data[7:]]


def body():
    r = w.RECT()
    check(client(frame, c.byref(r)), 'client')
    return [r.right, r.bottom]


def attr(key):
    return prop(frame, 'Macdows.WindowStyler.' + key + '.v1')


def counts():
    return [send(controller, test, key) for key in (18, 23, 24)]


def park():
    check(show(frame, 7), 'minimize')
    wait(lambda: iconic(frame), 'not minimized')
    check(show(frame, 0), 'hide')
    wait(lambda: not visible(frame) and iconic(frame), 'not parked')


app = subprocess.Popen([exe], cwd=exe.parent, env=dict(os.environ, TITLE_GRID_CHECK_LOG=str(log),
    WEBVIEW2_USER_DATA_FOLDER=str(out / 'profile')), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
host = controller = frame = None
try:
    wait(lambda: log.exists() and 'main tray ready' in log.read_text() and 'WRY_WEBVIEW' in log.read_text(),
         'real webview missing', 9)
    frame = find('Tauri Window', 'Title grid')
    check(frame and pid(frame) == app.pid and visible(frame) and not menu(frame), 'native frame')
    view = child(frame, None, 'WRY_WEBVIEW', None)
    check(view and pid(view) == app.pid and not attr('OwnerLease'), 'stock content')
    before = body()
    park()
    initial = bounds()
    active = foreground()
    with (out / 'controller.log').open('w') as output:
        host = subprocess.Popen([program, '--background', '--scope-pid', str(app.pid), '--test-mode',
            f'snapshot-{app.pid}-{int(time.monotonic()*1000)}'], cwd=program.parent,
            stdout=output, stderr=subprocess.STDOUT)
    check(idle(int(host._handle), 5000) == 0, 'controller startup')
    controller = find('Macdows.WindowStyler.Controller.v1', None)
    check(controller and pid(controller) == host.pid and send(controller, test, 14) == app.pid, 'scope')
    wait(lambda: counts()[2] == 1, 'hidden document skipped')
    lease = attr('OwnerLease')
    print('parked', initial, bounds(), counts(), lease, attr('Adapter'), flush=True)
    check(counts() == [0, 1, 1] and lease and attr('Adapter') == 301 and menu(frame) and bounds() == initial
          and iconic(frame) and not visible(frame) and foreground() == active, 'tray snapshot')
    check(show(frame, 4), 'restore')
    wait(lambda: visible(frame) and not iconic(frame) and send(frame, msg, 16, 0), 'no first layout')
    r = w.RECT()
    check(x['get_attr'](frame, 9, c.byref(r), 16) == 0, 'DWM frame')
    dpi = bind('GetDpiForWindow', w.UINT, w.HWND)(frame)
    centers = [[send(frame, msg, 16, i)-r.left, send(frame, msg, 17, i)-r.top] for i in range(3)]
    record = dict(pid=app.pid, hwnd=frame, view=view, lease=lease, initial=initial, dpi=dpi, centers=centers,
                  before=before, after=body(), counts=counts())
    x['read_roles'](frame, record)
    print(record, flush=True)
    (out / 'result.json').write_text(json.dumps(record, indent=2))
    check(all(abs(pt[0] - dip*dpi/96) <= 1 for pt, dip in zip(centers, (18, 38, 58))), 'left alignment')
    check(all(list(role['size']) == [0, 0] and role['state'] == '0x8001' for role in record['nativeRoles']),
          'original buttons still available')
    check(before == body() and child(frame, None, 'WRY_WEBVIEW', None) == view and foreground() == active
          and attr('OwnerLease') == lease and counts() == [0, 1, 1], 'restored body, focus or lease')
    park()
    check(post(controller, test, 9, 0) and host.wait(timeout=5) == 0, 'return title')
    check(not menu(frame) and not attr('OwnerLease') and not visible(frame) and iconic(frame)
          and bounds() == initial, 'original hidden title')
    print('PASS real Tauri tray, preserved position, content, focus, left edge, retirement and handback')
finally:
    if host and host.poll() is None and controller and pid(controller) == host.pid:
        post(controller, test, 9, 0)
        host.wait(timeout=5)
    if frame and pid(frame) == app.pid:
        post(frame, 16, 0, 0)
        app.wait(timeout=4)
