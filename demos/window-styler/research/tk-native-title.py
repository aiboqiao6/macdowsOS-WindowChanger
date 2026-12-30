"""Same-thread native Tk caption regression, for an isolated desktop."""
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import sys
import tkinter as tk

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

u = c.WinDLL('user32')
u.GetMenu.argtypes = w.HWND,
u.GetMenu.restype = w.HMENU
u.GetPropW.argtypes = w.HWND, w.LPCWSTR
u.GetPropW.restype = w.HANDLE
u.GetMenuItemRect.argtypes = w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT)
u.GetMenuItemID.argtypes = w.HMENU, c.c_int
u.PostMessageW.argtypes = w.HWND, w.UINT, w.WPARAM, w.LPARAM
u.SendMessageW.argtypes = w.HWND, w.UINT, w.WPARAM, w.LPARAM
u.SendMessageW.restype = c.c_ssize_t
u.GetWindowLongW.argtypes = w.HWND, c.c_int
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))


def frame(top):
    return int(top.frame(), 0)


def layout(top):
    return (top.winfo_rootx(), top.winfo_rooty(), top.winfo_width(), top.winfo_height(),
            top.winfo_children(), str(top.cget('menu')))


def verify(top, roles):
    top.update()
    h = frame(top)
    assert u.GetPropW(h, 'Macdows.WindowStyler.Owner.v1') == h
    assert u.GetPropW(h, 'Macdows.WindowStyler.Inline.v4') == 301
    assert u.GetPropW(h, 'WindowChanger.Caption.Retired.v1')
    assert not u.GetPropW(h, 'Macdows.WindowStyler.OwnerLease.v1')
    assert not u.GetWindowLongW(h, -16) & 0x00400000
    bar = u.GetMenu(h)
    previous = None
    for i, role in enumerate(roles + [3]):
        r = w.RECT()
        assert u.GetMenuItemID(bar, i) == 0xefa0 + role
        assert u.GetMenuItemRect(h, bar, i, c.byref(r))
        assert r.right > r.left and r.bottom > r.top
        if previous is not None:
            assert previous.right == r.left and previous.top == r.top
        previous = r
        point = (((r.top + r.bottom) // 2 & 0xffff) << 16) | ((r.left + r.right) // 2 & 0xffff)
        assert u.SendMessageW(h, 0x84, 0, point) == (2 if role == 3 else 5)
    return h, bar


def run():
    root = tk.Tk()
    try:
        root.geometry('520x200+100+120')
        commands = []
        root.protocol('WM_DELETE_WINDOW', lambda: commands.append('veto'))
        menu = tk.Menu(root, tearoff=False)
        sub = tk.Menu(menu, tearoff=False)
        sub.add_command(label='Test', command=lambda: commands.append('Test'))
        menu.add_cascade(label='File', menu=sub)
        root.configure(menu=menu)
        label = tk.Label(root, text='original')
        label.grid(row=0, column=0)
        root.update()
        original, tags, handle = layout(root), root.bindtags(), u.GetMenu(frame(root))
        first = TkCaptions(root, sys.argv[1])
        second = TkCaptions(root, sys.argv[1])
        first.close()
        h, bar = verify(root, [0, 1, 2])
        assert layout(root) == original and label.grid_info()['row'] == 0
        sub.invoke(0)
        for message, wp, lp in ((0x211, 0, 0), (0x11f, 0xefa0, bar), (0x212, 0, 0), (0x111, 0xefa0, 0)):
            assert u.PostMessageW(h, message, wp, lp)
        root.update()
        assert commands == ['Test', 'veto']
        print('PASS client unchanged, original menu command, close veto, drag and lamp hits', flush=True)
        child = tk.Toplevel(root)
        child.withdraw()
        child.transient(root)
        child.geometry('280x120+150+170')
        tk.Label(child, text='body').pack()
        child.deiconify()
        verify(child, [0])
        assert len(child.winfo_children()) == 1
        child.withdraw()
        second.detach(child)
        assert not u.GetPropW(frame(child), 'WindowChanger.Caption.Retired.v1')
        child.destroy()
        floating = tk.Toplevel(root)
        floating.overrideredirect(True)
        floating.update()
        assert not u.GetPropW(frame(floating), 'Macdows.WindowStyler.Inline.v4')
        floating.destroy()
        second.close()
        root.update()
        assert layout(root) == original and root.bindtags() == tags and u.GetMenu(h) == handle
        assert u.GetWindowLongW(h, -16) & 0x00400000
        assert not u.GetPropW(h, 'Macdows.WindowStyler.Owner.v1')
        print('PASS nested session, transient, hidden detach, borderless skip, restore', flush=True)
    finally:
        root.destroy()


if __name__ == '__main__':
    run()
