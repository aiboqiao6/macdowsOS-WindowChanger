"""Test only the console allocated for this client on an isolated probe desktop."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import sys
import time
import traceback

u, k = c.WinDLL('user32'), c.WinDLL('kernel32')
k.GetConsoleWindow.restype = w.HWND
u.GetThreadDesktop.restype = w.HANDLE
u.GetUserObjectInformationW.argtypes = w.HANDLE, w.INT, w.LPVOID, w.DWORD, w.LPDWORD
u.GetMenu.restype = w.HMENU
u.GetMenuItemID.argtypes = w.HMENU, w.INT
u.GetMenuItemCount.argtypes = (w.HMENU,)
u.GetMenuItemRect.argtypes = w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT)
u.SendMessageW.argtypes = w.HWND, w.UINT, w.WPARAM, w.LPARAM


class Title(c.Structure):
    _fields_ = [('size', w.DWORD), ('rect', w.RECT), ('states', w.DWORD * 6), ('controls', w.RECT * 6)]


class MenuBar(c.Structure):
    _fields_ = [('size', w.DWORD), ('rect', w.RECT), ('menu', w.HMENU), ('child', w.HWND), ('flags', w.DWORD)]


def inspect(h, phase, log):
    menu = u.GetMenu(h)
    ids = [u.GetMenuItemID(menu, i) for i in range(u.GetMenuItemCount(menu))]
    bar = MenuBar(c.sizeof(MenuBar))
    title = Title(c.sizeof(Title))
    u.SendMessageW(h, 0x33f, 0, c.addressof(title))
    cells = [w.RECT() for _ in range(4)]
    measured = all(u.GetMenuItemRect(h, menu, i, c.byref(r)) for i, r in enumerate(cells))
    measured = measured and u.GetMenuBarInfo(h, -3, 0, c.byref(bar))
    print(phase, ids, 'edge', bar.rect.left, 'items', [(r.left, r.right) for r in cells],
          'caption', list(title.states), 'zoomed', u.IsZoomed(h), file=log, flush=True)
    assert ids == list(range(0xefa0, 0xefa4))
    assert measured and cells[0].left == bar.rect.left
    assert all(r.right > r.left and r.top == bar.rect.top for r in cells)
    assert all(a.right == b.left for a, b in zip(cells, cells[1:]))
    assert all(title.states[i] & 0x8001 == 0x8001 for i in (2, 3, 5))
    assert bool(u.IsZoomed(h)) == (phase == 'maximized')


def auxiliary(h, log):
    """Only invoke the isolated console's stock Find and Properties, then cancel."""
    u.GetSystemMenu.restype = w.HMENU
    u.GetMenuState.argtypes = w.HMENU, w.UINT, w.UINT
    u.GetWindow.argtypes = w.HWND, w.UINT
    u.GetWindow.restype = w.HWND
    u.FindWindowExW.argtypes = w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR
    u.FindWindowExW.restype = w.HWND
    u.GetMenu.argtypes = [w.HWND]
    u.PostMessageW.argtypes = w.HWND, w.UINT, w.WPARAM, w.LPARAM
    time.sleep(.35)
    for command in ((0xfff7,) if "--properties" in sys.argv else (0xfff4,)):
        assert u.GetMenuState(u.GetSystemMenu(h, False), command, 0) != -1
        assert u.PostMessageW(h, 0x112, command, 0)
        start = time.monotonic()
        while time.monotonic() - start < 2:
            child = None
            while child := u.FindWindowExW(None, child, '#32770', None):
                if u.GetWindow(child, 4) == h and u.IsWindowVisible(child):
                    break
            if child:
                break
            time.sleep(.04)
        assert child, hex(command)
        try:
            menu = u.GetMenu(child)
            ids = [u.GetMenuItemID(menu, i) for i in range(u.GetMenuItemCount(menu))]
            print(hex(command), hex(child), ids, hex(u.GetWindowLongW(child,-16) & 0xffffffff),file=log,flush=True)
            assert ids[:1] == [0xefa0], hex(command)
            u.SendMessageW(child, 0x31a, 0, 0)
            assert u.GetMenuItemID(u.GetMenu(child),0) == 0xefa0
            # Keep this modal dialog open through the controller inspection.
            # It is cancelled by the probe or the finally block. Never apply.
            time.sleep(3)
        finally:
            if u.IsWindow(child) and u.GetWindow(child, 4) == h:
                u.PostMessageW(child, 0x111, 2, 0)
        for _ in range(25):
            if not u.IsWindow(child):
                break
            time.sleep(.04)
        assert not u.IsWindow(child)
    print('auxiliary passed',file=log,flush=True)


def run(log):
    desktop = u.GetThreadDesktop(k.GetCurrentThreadId())
    name = c.create_unicode_buffer(160)
    if not u.GetUserObjectInformationW(desktop, 2, name, c.sizeof(name), None) or not (
            name.value.startswith(('WindowChanger-StartupTest-installed-', 'WindowChanger-StartupTest-Capture-'))):
        raise RuntimeError('requires isolated desktop')
    h = k.GetConsoleWindow()
    if not h or not u.GetClassNameW(h, name, len(name)) or name.value != 'ConsoleWindowClass':
        raise RuntimeError('no classic console')
    if '--auxiliary' in sys.argv:
        auxiliary(h, log)
        return
    time.sleep(.35)
    inspect(h, 'initial', log)
    assert k.SetConsoleTitleW('Console title refresh')
    marker = 'WindowChanger console text'
    print(marker, flush=True)
    for message, command, phase in [(0x31a, 0, 'theme'), (0x112, 0xf030, 'maximized'), (0x112, 0xf120, 'restore')]:
        u.SendMessageW(h, message, command, 0)
        time.sleep(.25)
        inspect(h, phase, log)
    text = c.create_unicode_buffer(64)
    count = w.DWORD()
    assert k.ReadConsoleOutputCharacterW(k.GetStdHandle(-11), text, len(marker), 0, c.byref(count))
    assert text.value == marker
    assert k.GetConsoleTitleW(text, len(text)) and text.value == 'Console title refresh'
    print('passed', file=log, flush=True)


if __name__ == '__main__':
    with Path(sys.argv[1]).open('w', encoding='utf8') as log:
        try:
            run(log)
        except Exception:
            traceback.print_exc(file=log)
            raise
    time.sleep(7)
