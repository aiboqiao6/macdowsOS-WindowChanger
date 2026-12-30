"""Exercise a live Tk cascade menu and its native caption on an inactive desktop."""
import ctypes as ct
import sys
import tkinter as tk
from tkinter import ttk
import traceback

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

user = ct.WinDLL('user32')
user.GetMenu.argtypes = (ct.c_void_p,)
user.GetMenu.restype = ct.c_void_p
user.GetWindowLongW.argtypes = (ct.c_void_p, ct.c_int)
user.GetWindowLongW.restype = ct.c_uint


def native(w):
    hwnd = int(w.wm_frame(), 0)
    return bool(user.GetWindowLongW(hwnd, -16) & 0x400000), bool(user.GetMenu(hwnd))


def popup(button, *args):
    return button.tk.call(button.cget('menu'), *args)


root = tk.Tk()
root.withdraw()
errors = []
root.report_callback_exception = lambda *exc: errors.append(''.join(traceback.format_exception(*exc)))
titles = TkCaptions(root, sys.argv[1])
calls = []
model = tk.Menu(root, tearoff=False)
file = tk.Menu(model, tearoff=False, postcommand=lambda: calls.append('post'))
flag = tk.BooleanVar(root)
file.add_command(label='Run', command=lambda: calls.append('run'), accelerator='Ctrl+R')
file.add_checkbutton(label='Flag', variable=flag)
model.add_cascade(label='File', underline=0, menu=file)
other = tk.Menu(model, tearoff=False)
other.add_command(label='Inspect', command=lambda: calls.append('inspect'))
model.add_cascade(label='More tools and settings', underline=0, menu=other)
w = tk.Toplevel(root, menu=model)
w.withdraw()
w.protocol('WM_DELETE_WINDOW', lambda: calls.append('close'))
body = tk.Text(w, width=56, height=12)
body.pack(fill='both', expand=True)
body.insert('end', 'unchanged')
body.tag_add('sel', '1.0', '1.4')
mapped = []
w.bind('<Map>', lambda event: mapped.append(native(w)) if event.widget is w else None, add='+')
root.update_idletasks()
requested = body.winfo_reqheight()
assert titles.attach_menubar(w)
assert not w.winfo_ismapped()
w.deiconify()
root.update()
layout = titles.layouts[w]
bar = layout.menubar
print('first map', mapped, w.state(), w.winfo_geometry(), body.winfo_height(), requested, errors, flush=True)
assert mapped == [(False, False)] and w.pack_slaves() == [layout.row, bar.bar, body]
assert body.winfo_height() == requested, (body.winfo_height(), requested)
assert layout.row.pack_slaves() == [*layout.lights.values(), layout.label]
assert all(b.winfo_ismapped() and b.winfo_width() == layout.art[1].width() for b in layout.lights.values())
assert bar.strip.winfo_ismapped() and not bar.more.winfo_ismapped()
assert popup(bar.buttons[0], 'entrycget', 0, '-accelerator') == 'Ctrl+R'
assert popup(bar.buttons[0], 'cget', '-postcommand') == file.cget('postcommand')
popup(bar.buttons[0], 'invoke', 0)
popup(bar.buttons[0], 'invoke', 1)
assert calls == ['run'] and flag.get()
file.entryconfigure(0, state='disabled')
popup(bar.buttons[0], 'invoke', 0)
assert calls == ['run']
print('PASS first map, original body, command, disabled state and check variable', flush=True)
layout.press(1)
model.entryconfigure(1, label='Updated tools and settings for the current document')
root.update_idletasks()
assert bar.buttons[1]['text'] == 'Updated tools and settings for the current document', (errors,bar.buttons)
layout.lights[1].invoke()
assert calls == ['run']
theme = ttk.Style(root)
theme.theme_use('clam')
w.title('Updated')
w.geometry('220x350')
root.update()
print('size',bar.bar.winfo_width(),bar.strip.winfo_reqwidth(),bar.more.winfo_ismapped(),errors,flush=True)
assert layout.label['text'] == 'Updated' and bar.more.winfo_ismapped()
assert not bar.strip.winfo_ismapped()
child = popup(bar.more, 'entrycget', 1, '-menu')
w.tk.call(child, 'invoke', 0)
assert calls[-1] == 'inspect'
model.delete(1)
root.update()
assert len(bar.buttons) == 1 and bar.strip.winfo_ismapped(), errors
model.add_cascade(label='Tools', menu=other, underline=0)
root.update()
assert len(bar.buttons) == 2
print('PASS dynamic headers, stale press, theme and narrow menu', flush=True)
for role, state in [(4, 'zoomed'), (4, 'normal'), (2, 'iconic')]:
    layout.lights[role].invoke()
    root.update()
    assert w.state() == state, (role,w.state(),errors)
w.deiconify()
root.update()
layout.lights[1].invoke()
root.update()
assert calls[-1] == 'close' and w.winfo_exists()
assert body.get('sel.first', 'sel.last') == 'unch'
print('PASS maximize, restore, minimize, close veto, selection',flush=True)
original_row = layout.row
layout.press(1)
def replace():
    model.delete(0, 'end')
    model.add_cascade(label='Tools', menu=other, underline=0)
    model.add_cascade(label='File', menu=file, underline=0)
titles.commit(w, replace)
assert [b['text'] for b in bar.buttons] == ['Tools', 'File']
root.update()
layout.lights[1].invoke()
root.update()
assert calls.count('close') == 1 and native(w) == (False, False)
assert titles.layouts[w].row is original_row
assert not any(any(entry) for entry in mapped)
popup(bar.buttons[0], 'invoke', 0)
assert calls[-1] == 'inspect'
print('PASS full menu rebuild retains first row and invalidates old command',flush=True)
titles.detach(w)
root.update()
assert native(w) == (True, True) and str(w.cget('menu')) == str(model), native(w)
assert w.pack_slaves() == [body] and w.pack_propagate()
assert not root.tk.call('trace','info','execution',model)
file.entryconfigure(0, state='normal')
file.invoke(0)
assert calls[-1] == 'run'
w.destroy()
# A layout that stops providing cascade headings must regain its native menu.
w = tk.Toplevel(root, menu=model)
w.withdraw()
tk.Entry(w).pack()
assert titles.attach_menubar(w)
w.deiconify()
root.update()
model.add_command(label='Direct', command=lambda: calls.append('direct'))
root.update()
assert native(w) == (True, True) and w not in titles.layouts
model.invoke('end')
assert calls[-1] == 'direct' and not root.tk.call('trace','info','execution',model)
w.destroy()
assert not errors, errors
titles.close()
root.destroy()
print('PASS native menu, caption and pack restored',flush=True)
