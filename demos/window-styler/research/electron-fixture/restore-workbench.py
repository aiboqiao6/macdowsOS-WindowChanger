"""Restore only the private fixture's minimized workbench on its inactive desktop."""
import ctypes as c
from ctypes import wintypes as w
import sys

user = c.WinDLL('user32', use_last_error=True)
user.GetThreadDesktop.restype = w.HANDLE
user.GetUserObjectInformationW.argtypes = [w.HANDLE, c.c_int, w.LPVOID, w.DWORD, w.LPDWORD]
desktop = user.GetThreadDesktop(c.windll.kernel32.GetCurrentThreadId())
name = c.create_unicode_buffer(256)
if not user.GetUserObjectInformationW(desktop, 2, name, c.sizeof(name), None) or not name.value.startswith('WindowChanger-StartupTest-'):
    raise SystemExit('Expected the startup test desktop')
pid = int(sys.argv[1])
matches = []


@c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
def check(hwnd, _):
    owner = w.DWORD()
    target = w.HWND(hwnd)
    user.GetWindowThreadProcessId(target, c.byref(owner))
    if owner.value == pid and user.IsIconic(target) and user.IsWindowVisible(target):
        cls = c.create_unicode_buffer(256)
        if user.GetClassNameW(target, cls, len(cls)) and cls.value.startswith('Chrome_WidgetWin_'):
            matches.append(target)
    return True


if not user.EnumWindows(check, 0) or len(matches) != 1:
    raise SystemExit(f'Expected one minimized instance, found {len(matches)}')
if not user.ShowWindowAsync(matches[0], 9):
    raise SystemExit('Failed to request restore')
print('minimized=1 restoreRequested=1')
