"""Exercise a changing Tk menubar in an installed IDLE editor on a private desktop."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import sys
import tempfile
import traceback

u = c.WinDLL("user32")
u.GetMenu.argtypes, u.GetMenu.restype = (w.HWND,), w.HMENU
u.GetSubMenu.argtypes, u.GetSubMenu.restype = (w.HMENU, c.c_int), w.HMENU
u.GetMenuItemCount.argtypes = (w.HMENU,)
u.GetMenuItemID.argtypes, u.GetMenuItemID.restype = (w.HMENU, c.c_int), w.UINT
u.GetMenuState.argtypes, u.GetMenuState.restype = (w.HMENU, w.UINT, w.UINT), w.UINT
u.GetMenuStringW.argtypes = (w.HMENU, w.UINT, w.LPWSTR, c.c_int, w.UINT)
u.GetWindowLongW.argtypes = (w.HWND, c.c_int)
u.SendMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
u.SendMessageW.restype = w.LPARAM
u.PostMessageW.argtypes = u.SendMessageW.argtypes
BY_POSITION = 0x400


def run(profile):
    os.environ.update(USERPROFILE=profile, HOME=profile)
    import tkinter as tk
    from idlelib import filelist
    from idlelib.config import idleConf
    assert Path(idleConf.userdir).resolve().is_relative_to(profile)
    root = tk.Tk()
    root.withdraw()
    files = filelist.FileList(root)
    editor = files.new()
    top = editor.top
    root.update()
    frame = int(top.wm_frame(), 0)
    original = editor.menubar
    events = []

    def send(msg, wparam=0, lparam=0):
        # Tk must own the Tcl interpreter state when a message runs a
        # Python callback. Only the read-only mnemonic needs a direct reply.
        if msg == 0x120:
            return u.SendMessageW(frame, msg, wparam, lparam)
        assert u.PostMessageW(frame, msg, wparam, lparam)
        root.update()

    def labels(stage, attached=True):
        menu = u.GetMenu(frame)
        style = u.GetWindowLongW(frame, -16)
        ids = [u.GetMenuItemID(menu, i) for i in range(u.GetMenuItemCount(menu))]
        if attached:
            assert ids[:4] == list(range(0xefa0, 0xefa4)), (stage, hex(style), ids)
            assert style & 0xc00000 == 0x800000
        else:
            assert not set(ids).intersection(range(0xefa0, 0xefa4))
            assert style & 0xc00000 == 0xc00000
        result = []
        for i in range(4 if attached else 0, len(ids)):
            buf = c.create_unicode_buffer(512)
            u.GetMenuStringW(menu, i, buf, len(buf), BY_POSITION)
            result.append(buf.value.replace('&', ''))
        print(stage, result, flush=True)
        return result

    start = labels('original')
    assert start and len(start) == len(editor.menudict)
    # A top-level business command is not a popup. It may precede all of them.
    editor.text.mark_set('insert', '1.0')
    original.insert_command(0, label='Journal', underline=0, command=lambda: events.append('direct'))
    root.update()
    assert labels('prepend') == ['Journal'] + start
    menu = u.GetMenu(frame)
    direct = u.GetMenuItemID(menu, 4)
    assert direct not in (0, 0xffffffff) and u.GetSubMenu(menu, 5)
    send(0x111, direct)
    assert events == ['direct']
    entry = original.index('Journal')  # The logical tear-off row may be hidden.
    original.entryconfigure(entry, label='记录', state='disabled')
    root.update()
    assert labels('rename') == ['记录'] + start and u.GetMenuState(menu, 4, BY_POSITION) & 3
    original.delete(entry)
    root.update()
    assert labels('delete') == start
    help_key = send(0x120, ord('H'), u.GetMenu(frame))
    assert help_key == (2 << 16) + start.index('Help') + 4, hex(help_key)
    assert send(0x120, ord('F'), u.GetMenu(frame)) == (2 << 16) + 4
    print('PASS IDLE File and Help mnemonics', flush=True)

    def prepare():
        events.append('prepare')
        replacement.entryconfigure(2, label='Current', state='disabled')

    replacement = tk.Menu(top, tearoff=False, postcommand=prepare)
    actions = tk.Menu(replacement, tearoff=False)
    actions.add_command(label='Apply', command=lambda: events.append('apply'))
    for label in ['Alpha', 'Bravo', 'Charlie', 'Delta', 'Echo', 'Zulu']:
        replacement.add_cascade(label=label, underline=0, menu=actions)
    top.configure(menu=replacement)
    root.update()
    names = labels('replace')
    assert names[-1] == 'Zulu'
    menu = u.GetMenu(frame)
    send(0x211)
    send(0x116, menu)
    assert events == ['direct', 'prepare'], events
    assert labels('postcommand')[2] == 'Current' and u.GetMenuState(menu, 6, BY_POSITION) & 3
    # The sixth entry is beyond the lamp count, even before translation.
    assert send(0x120, ord('Z'), menu) == (2 << 16) + 9
    send(0x11f, (0x10 << 16) + 9, menu)
    send(0x11f, 0xffff0000)
    send(0x212)
    popup = u.GetSubMenu(menu, 9)
    send(0x111, u.GetMenuItemID(popup, 0))
    assert events[-1] == 'apply'
    # Run the actual USER32 menu loop with a vetoing application close.
    top.protocol('WM_DELETE_WINDOW', lambda: events.append('veto'))
    assert u.PostMessageW(frame, 0x112, 0xf100, 0)
    for key in (0x24, 0x0d, 0x1b):
        assert u.PostMessageW(frame, 0x100, key, 0)
    root.update()
    assert events[-2:] == ['prepare', 'veto'] and top.winfo_exists(), events
    replacement.delete(0, 'end')
    root.update()
    assert labels('empty') == []
    replacement.add_cascade(label='Pending', menu=actions)
    root.update()
    send(0x31a)
    assert labels('theme') == ['Pending']
    top.configure(menu=original)
    root.update()
    assert labels('IDLE again') == start
    assert editor.text.index('insert') == '1.0'
    print('PASS attached', events, flush=True)

    def close():
        try:
            assert labels('restore', False) == start
            print('PASS restored', flush=True)
        except BaseException:
            traceback.print_exc(file=sys.stdout)
        finally:
            editor.close()
            root.destroy()

    top.protocol('WM_DELETE_WINDOW', close)
    root.mainloop()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp, open(sys.argv[1], 'w', encoding='utf8') as output:
        sys.stdout = output
        try:
            run(str(Path(tmp).resolve()))
        except BaseException:
            traceback.print_exc(file=output)
            raise
