"""Observe the stock grid first. Optionally test late attachment on that same window."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import os
import subprocess
import time
import uuid

class Title(c.Structure):
    _fields_ = [('size', w.DWORD), ('title', w.RECT), ('state', w.DWORD*6), ('buttons', w.RECT*6)]

u = c.WinDLL("user32", use_last_error=True)
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
u.FindWindowW.restype = w.HWND
u.GetPropW.restype = w.HANDLE
u.SendMessageTimeoutW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, c.POINTER(c.c_size_t))

def send(window, msg, data=0):
    result = c.c_size_t()
    if not u.SendMessageTimeoutW(window, msg, 0, data, 3, 900, c.byref(result)):
        raise c.WinError(c.get_last_error())
    return result.value

def live_frame(controller, app, hwnd):
    u.GetMenu.argtypes, u.GetMenu.restype = (w.HWND,), w.HMENU
    u.GetMenuItemCount.argtypes = (w.HMENU,)
    u.GetMenuItemID.argtypes, u.GetMenuItemID.restype = (w.HMENU, c.c_int), w.UINT
    u.GetMenuItemRect.argtypes = (w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT))
    u.FindWindowExW.argtypes = (w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    u.FindWindowExW.restype = w.HWND
    owner = "Macdows.WindowStyler.Owner.v1"
    original = u.GetWindowLongW(hwnd, -16)
    assert not u.GetMenu(hwnd) and original & 0xc00000 == 0xc00000
    command = [controller, "--background", "--scope-pid", str(app.pid),
               "--test-mode", "grid-" + uuid.uuid4().hex]
    with subprocess.Popen(command, creationflags=subprocess.CREATE_NO_WINDOW) as control:
        try:
            limit = time.monotonic() + 6
            while not u.GetPropW(hwnd, owner) and control.poll() is None and time.monotonic() < limit:
                time.sleep(.05)
            send(hwnd, 0)
            bar = u.GetMenu(hwnd)
            adapter = u.GetPropW(hwnd, "Macdows.WindowStyler.Adapter.v1")
            style = u.GetWindowLongW(hwnd, -16)
            print("attached", "pid", app.pid, "adapter", adapter, "style", hex(style), "menu", bar)
            assert u.GetPropW(hwnd, owner) and adapter == 258 and style & 0xc00000 == 0x800000
            assert bar and u.GetMenuItemCount(bar) == 4
            info = Title(c.sizeof(Title))
            send(hwnd, 0x33f, c.addressof(info))
            assert all(info.state[i] & 0x8001 == 0x8001 for i in (2, 3, 5))
            edge = w.POINT()
            assert u.ClientToScreen(hwnd, c.byref(edge))
            for i in range(4):
                box = w.RECT()
                assert u.GetMenuItemRect(hwnd, bar, i, c.byref(box))
                assert u.GetMenuItemID(bar, i) == 0xefa0+i
                if i == 0:
                    top, left = box.top, edge.x
                x, y = (box.left+box.right)//2, (box.top+box.bottom)//2
                hit = send(hwnd, 0x84, (y << 16) | (x & 65535))
                print("item", i, "left", box.left-edge.x, "hit", hit)
                assert box.top == top and box.right > box.left and box.left >= left-1
                assert i or abs(box.left-edge.x) <= 1
                assert hit == (2 if i == 3 else 5)
                left = box.right
        finally:
            root = None
            pid = w.DWORD()
            while control.poll() is None:
                root = u.FindWindowExW(None, root, "Macdows.WindowStyler.Controller.v1", None)
                if not root:
                    break
                u.GetWindowThreadProcessId(root, c.byref(pid))
                if pid.value == control.pid:
                    u.PostMessageW(root, 0x111, 123, 0)
                    break
            try:
                control.wait(timeout=5)
            except subprocess.TimeoutExpired:
                control.terminate()
                raise
        assert control.returncode == 0 and app.poll() is None and u.IsWindowVisible(hwnd)
        assert not u.GetPropW(hwnd, owner) and not u.GetMenu(hwnd)
        restored = Title(c.sizeof(Title))
        send(hwnd, 0x33f, c.addressof(restored))
        assert u.GetWindowLongW(hwnd, -16) & 0xc00000 == 0xc00000
        assert not any(restored.state[i] & 0x8001 for i in (2, 3, 5))
        print("PASS installed Out-GridView late attach, physical left, disabled native controls and restore")


parser = argparse.ArgumentParser()
parser.add_argument("--controller")
options = parser.parse_args()
exe = os.path.join(os.environ["WINDIR"], r"System32\WindowsPowerShell\v1.0\powershell.exe")
name = "GridBaseline" + str(os.getpid())
with subprocess.Popen([exe, "-NoProfile", "-NonInteractive", "-STA", "-Command",
                       "1,2,3 | Out-GridView -Wait -Title " + name]) as app:
    try:
        limit = time.monotonic() + 7
        pid = w.DWORD()
        while time.monotonic() < limit:
            window = u.FindWindowW(None, name)
            if window and u.IsWindowVisible(window):
                u.GetWindowThreadProcessId(window, c.byref(pid))
                if pid.value == app.pid:
                    break
            time.sleep(.05)
        else:
            raise RuntimeError("No original grid")
        time.sleep(.7)
        if u.GetPropW(window, "Macdows.WindowStyler.Owner.v1"):
            raise RuntimeError("Expected unmodified window")
        title = Title(c.sizeof(Title))
        send(window, 0x33f, c.addressof(title))
        print("original style", u.GetWindowLongW(window,-16), u.GetWindowLongW(window,-20))
        for key in (2,3,5):
            r = title.buttons[key]
            x,y = (r.left+r.right)//2, (r.top+r.bottom)//2
            print(key, "bounds",r.left,r.top,r.right,r.bottom,"state",title.state[key],"hit",send(window,0x84,(y<<16)|(x&65535)))
        if options.controller:
            live_frame(options.controller, app, window)
        u.PostMessageW(window,0x10,0,0)
        app.wait(timeout=3)
    finally:
        if app.poll() is None:
            app.terminate()
