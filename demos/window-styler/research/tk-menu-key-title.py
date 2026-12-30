"""Open native Tk menus by keyboard on a private desktop, then return focus."""
import ctypes as ct
from ctypes import wintypes as wt
import sys
from threading import Timer
import tkinter as tk

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

user = ct.WinDLL('user32')


class GuiThread(ct.Structure):
    _fields_ = [('size', wt.DWORD), ('flags', wt.DWORD)] + [(f, wt.HWND) for f in (
        'active', 'focus', 'capture', 'menu', 'move', 'caret')] + [('rect', wt.RECT)]


tid = ct.windll.kernel32.GetCurrentThreadId()
observed = []


def cancel():
    # A single WM_CANCELMODE is scoped to the menu owner of our own Tk thread.
    info = GuiThread()
    info.size = ct.sizeof(info)
    assert user.GetGUIThreadInfo(tid, ct.byref(info))
    observed.append(bool(info.menu))
    if info.menu:
        user.PostMessageW(wt.HWND(info.menu), 0x001f, 0, 0)


root = tk.Tk()
root.withdraw()
titles = TkCaptions(root, sys.argv[1])
marks = []
menu = tk.Menu(root, tearoff=0)
for label in ['File', 'Edit']:
    model = tk.Menu(menu, tearoff=0, postcommand=lambda n=label: marks.append(n))
    model.add_command(label='Preserve')
    menu.add_cascade(label=label, underline=0, menu=model)
root.config(menu=menu)
body = tk.Entry(root, width=48)
body.pack()
assert titles.attach_menubar(root)
root.deiconify()
root.update()
body.focus_force()
root.update()
for key, expected in [('<Alt-KeyPress-e>', 'Edit'), ('<KeyPress-F10>', 'File')]:
    timer = Timer(.25, cancel)
    timer.start()
    body.event_generate(key)
    root.update()
    timer.join()
    print(key, marks, observed, root.focus_get(), flush=True)
    assert marks and marks[-1] == expected and observed[-1]
    assert root.focus_get() == body
titles.close()
root.destroy()
print('PASS keyboard popup and focus return')
