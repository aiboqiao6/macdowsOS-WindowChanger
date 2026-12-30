"""Run inside a disposable PTY on the installed-window probe desktop."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import sys
import time
import traceback

u = c.WinDLL("user32")
u.GetThreadDesktop.restype = w.HANDLE
u.GetUserObjectInformationW.argtypes = w.HANDLE, w.INT, w.LPVOID, w.DWORD, w.LPDWORD
u.GetMenu.argtypes, u.GetMenu.restype = (w.HWND,), w.HMENU
u.GetMenuItemCount.argtypes = (w.HMENU,)
u.GetMenuItemID.argtypes, u.GetMenuItemID.restype = (w.HMENU, w.INT), w.UINT
u.GetWindowLongW.argtypes = w.HWND, w.INT
u.GetWindowTextW.argtypes = w.HWND, w.LPWSTR, w.INT
callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
u.EnumWindows.argtypes = callback, w.LPARAM


def terminal():
    name = c.create_unicode_buffer(160)
    desktop = u.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
    if not u.GetUserObjectInformationW(desktop, 2, name, c.sizeof(name), None) or not (
            name.value.startswith("WindowChanger-StartupTest-installed-")):
        raise RuntimeError("requires InstalledWindowProbe desktop")
    # A POSIX runtime may start native children via an intermediate process.
    # Only read the session carrying this launch's unique test title.
    matches = []

    @callback
    def collect(h, unused):
        title = c.create_unicode_buffer(512)
        if u.GetWindowTextW(h, title, len(title)) and sys.argv[2] in title.value:
            matches.append(h)
        return True

    u.EnumWindows(collect, 0)
    if len(matches) != 1:
        raise RuntimeError(f"expected one matching PTY session, got {matches}")
    return matches[0]


class Monitor(c.Structure):
    _fields_ = [("size", w.DWORD), ("display", w.RECT), ("work", w.RECT), ("flags", w.DWORD)]


def inspect_bounds(h, full, log):
    u.MonitorFromWindow.argtypes, u.MonitorFromWindow.restype = (w.HWND, w.DWORD), w.HANDLE
    u.GetMonitorInfoW.argtypes = w.HANDLE, c.POINTER(Monitor)
    u.GetClientRect.argtypes = w.HWND, c.POINTER(w.RECT)
    u.ClientToScreen.argtypes = w.HWND, c.POINTER(w.POINT)
    info, client = Monitor(), w.RECT()
    info.size = c.sizeof(info)
    if not u.GetMonitorInfoW(u.MonitorFromWindow(h, 2), c.byref(info)) or not u.GetClientRect(h, c.byref(client)):
        raise c.WinError()
    origin = w.POINT()
    if not u.ClientToScreen(h, c.byref(origin)):
        raise c.WinError()
    target = info.display if full else info.work
    gaps = (origin.x - target.left, origin.y - target.top,
            target.right - origin.x - client.right, target.bottom - origin.y - client.bottom)
    print("display" if full else "work", "client insets", gaps, file=log, flush=True)
    if (full and any(gaps)) or (not full and min(gaps) < 0):
        raise RuntimeError("terminal client does not respect frame mode")


def inspect(h, phase, full, log):
    style = u.GetWindowLongW(h, -16)
    menu = u.GetMenu(h)
    ids = [u.GetMenuItemID(menu, i) for i in range(u.GetMenuItemCount(menu))]
    print(phase, hex(h), hex(style), ids, file=log, flush=True)
    native = "--native" in sys.argv
    expected = [] if full or native else [0xefa0, 0xefa1, 0xefa2, 0xefa3]
    caption = 0 if full else (0xc00000 if native else 0x800000)
    zoomed = phase in ("maximized", "fullscreen")
    if zoomed and "--work-area" in sys.argv:
        inspect_bounds(h, full, log)
    if (ids != expected or bool(menu) != bool(expected) or style & 0xe00000 != caption or
            bool(style & 0x01000000) != zoomed):
        raise RuntimeError(f"unexpected caption or vertical scroll bar at {phase}")


def run(log):
    if "--work-area" in sys.argv and not u.SetThreadDpiAwarenessContext(c.c_void_p(-4)):
        raise c.WinError()
    time.sleep(0.45)
    h = terminal()
    inspect(h, "initial", False, log)
    # The terminal itself handles the xterm window-operation sequences.
    for command, phase, full in [(b"\x1b[9;1t", "maximized", False),
                                 (b"\x1b[10;1t", "fullscreen", True),
                                 (b"\x1b[10;0t", "normal", False)]:
        os.write(1, command)
        time.sleep(0.65)
        inspect(h, phase, full, log)
    print("passed", file=log, flush=True)


if __name__ == "__main__":
    with Path(sys.argv[1]).open("w", encoding="utf8") as log:
        try:
            run(log)
        except Exception:
            traceback.print_exc(file=log)
            raise
    time.sleep(7)  # Keep the same session alive until the probe restores it.
