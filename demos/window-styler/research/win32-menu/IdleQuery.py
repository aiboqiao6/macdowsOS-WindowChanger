"""Check automatic native Tk wrapper handoff in a disposable IDLE session."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import sys
import tempfile
import traceback

u = c.WinDLL("user32")
u.GetMenu.argtypes, u.GetMenu.restype = (w.HWND,), w.HMENU
u.GetMenuItemCount.argtypes = (w.HMENU,)
u.GetMenuItemID.argtypes, u.GetMenuItemID.restype = (w.HMENU, c.c_int), w.UINT
u.GetWindowLongW.argtypes = (w.HWND, c.c_int)
u.PostMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
u.SendMessageW.argtypes = u.PostMessageW.argtypes


def row(widget, label, commands, popups=False):
    h = int(widget.wm_frame(), 0)
    menu = u.GetMenu(h)
    ids = [u.GetMenuItemID(menu, i) for i in range(u.GetMenuItemCount(menu))]
    style = u.GetWindowLongW(h, -16)
    print(label, hex(h), hex(style), ids, widget.winfo_geometry(), flush=True)
    expected = list(commands) + [0xefa3]
    assert style & 0xc00000 == 0x800000 and ids[:len(expected)] == expected
    assert (len(ids) > len(expected)) == popups
    return h


def run(profile):
    os.environ.update(USERPROFILE=profile, HOME=profile)
    import tkinter as tk
    from tkinter import ttk
    from idlelib import filelist, query
    from idlelib.config import idleConf
    assert Path(idleConf.userdir).resolve().is_relative_to(profile)
    root = tk.Tk()
    root.withdraw()
    files = filelist.FileList(root)
    editor = files.new()
    top = editor.top
    root.update()
    red, yellow, green = 0xefa0, 0xefa1, 0xefa2
    row(top, 'editor', [red, yellow, green], True)
    hold = '--hold' in sys.argv
    stages = []

    def inspect(dialog):
        try:
            h = row(dialog, 'query', [red])
            dialog.entry.insert(0, 'sample')
            dialog.entry.selection_range(1, 4)
            style = ttk.Style(root)
            style.theme_use('clam' if style.theme_use() != 'clam' else 'default')
            dialog.update_idletasks()
            assert row(dialog, 'theme', [red]) == h
            assert dialog.entry.get() == 'sample' and dialog.entry.selection_present()
            for button in (dialog.button_ok, dialog.button_cancel):
                bottom = button.winfo_rooty() + button.winfo_height() - dialog.winfo_rooty()
                print(button.cget('text'), bottom, dialog.winfo_height(), flush=True)
                assert button.winfo_ismapped() and button.instate(['!disabled']) and bottom <= dialog.winfo_height()
            stages.append('ready')
            if hold:
                # Let the controller inspect and release both live wrappers.
                return
            # Use the real system menu loop on this disposable query.
            for key in (0x24, 0x0d, 0x1b):
                assert u.PostMessageW(h, 0x100, key, 0)
            u.SendMessageW(h, 0x112, 0xf100, 0)
        except BaseException:
            traceback.print_exc(file=sys.stdout)
            dialog.cancel()

    def mapped(event):
        if isinstance(event.widget, query.ModuleName) and not stages:
            stages.append('mapped')
            root.after_idle(inspect, event.widget)

    root.bind_class('Toplevel', '<Map>', mapped, add='+')
    assert editor.open_module() is None and stages == ['mapped', 'ready'] and top.winfo_exists()
    print('query cancelled', flush=True)
    if hold:
        frame = int(top.wm_frame(), 0)
        assert u.GetWindowLongW(frame, -16) & 0xc00000 == 0xc00000
        assert u.GetMenuItemID(u.GetMenu(frame), 0) == 0xffffffff
        print("PASS restored editor", flush=True)
        editor.close()
        root.destroy()
        return
    top.resizable(False, False)
    root.update()
    row(top, 'fixed', [red, yellow], True)
    top.resizable(True, True)
    root.update()
    row(top, 'resizable', [red, yellow, green], True)
    print('PASS', flush=True)
    root.mainloop()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp, open(sys.argv[1], 'w', encoding='utf8') as output:
        sys.stdout = output
        try:
            run(str(Path(tmp).resolve()))
        except BaseException:
            traceback.print_exc(file=output)
            raise
