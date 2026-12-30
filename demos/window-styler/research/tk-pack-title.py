"""Exercise packed bodies on an isolated Tk desktop."""
import ctypes
from pathlib import Path
import sys
import tkinter as tk
from tkinter import ttk

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

style = ctypes.WinDLL('user32').GetWindowLongW
style.argtypes = ctypes.c_void_p, ctypes.c_int
style.restype = ctypes.c_uint


def native(w):
    return style(int(w.wm_frame(), 0), -16) & 0xc00000 == 0xc00000


root = tk.Tk()
root.withdraw()
events = []
errors = []
root.report_callback_exception = lambda *exc: errors.append(exc)
titles = TkCaptions(root, sys.argv[1])
side = ttk.Frame(root, width=72, height=100)
side.pack(side='left', fill='y')
footer = ttk.Button(root, text='Keep', command=lambda: events.append('business'))
footer.pack(side='bottom', fill='x')
body = ttk.Entry(root, width=34)
body.pack(side='right', fill='both', expand=True)
body.insert(0, 'unchanged')
body.selection_range(1, 4)
root.update_idletasks()
order = root.pack_slaves()
settings = [w.pack_info() for w in order]
mapped = []
root.bind('<Map>', lambda e: mapped.append(not native(root)) if e.widget is root else None, add='+')
root.deiconify()
root.update()
assert mapped == [True] and root in titles.layouts, (mapped, errors)
main = titles.layouts[root]
assert root.pack_slaves() == [main.row] + order and main.row.winfo_width() == root.winfo_width()
assert [w.pack_info() for w in order] == settings
assert body.selection_present() and body.get() == 'unchanged'
print('PASS packed root and mixed sides, original order and selection', flush=True)
tool = tk.Toplevel(root)
tool.withdraw()
tool.transient(root)
tool.attributes('-toolwindow', True)
tool.protocol('WM_DELETE_WINDOW', lambda: events.append('veto'))
field = ttk.Entry(tool, width=30)
field.pack(fill='both', expand=True)
root.update_idletasks()
tool.deiconify()
root.update()
child = titles.layouts[tool]
assert not native(tool) and child.row.pack_slaves() == [child.lights[1], child.label]
assert tool.pack_slaves() == [child.row, field]
child.press(1)
theme = ttk.Style(root)
for name in ('clam', 'default', 'vista'):
    if name not in theme.theme_names():
        continue
    theme.theme_use(name)
    root.update()
    for layout in (main, child):
        b = layout.lights[1]
        assert b.winfo_width() == layout.art[1].width(), (name, b.winfo_width(), layout.art[1].width())
child.lights[1].invoke()
root.update()
assert not events, events
child.lights[1].invoke()
footer.invoke()
root.update()
assert sorted(events) == ['business', 'veto'] and tool.winfo_exists()
print('PASS owned tool, theme, cancelled press, veto and business command', flush=True)
tool.withdraw()
tool.title('Reopened')
tool.deiconify()
root.update()
assert titles.layouts[tool] is child and child.label.cget('text') == 'Reopened'
child.row.pack_forget()
root.update()
assert native(tool) and tool not in titles.layouts and tool.pack_slaves() == [field]
tool.destroy()
before = [(c.winfo_width(), c.winfo_height()) for c in order]
titles.close()
root.update()
assert native(root) and root.pack_propagate() and root.pack_slaves() == order
assert before == [(c.winfo_width(), c.winfo_height()) for c in order], (before, [c.winfo_geometry() for c in order])
assert not errors, errors
root.destroy()
print('PASS reopen, removal, original sizes and cleanup', flush=True)
