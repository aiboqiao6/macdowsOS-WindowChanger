"""Exercise mixed and non-propagating Tk layouts on an inactive desktop."""
import ctypes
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


def options(c):
    return getattr(c, c.winfo_manager() + '_info')()


root = tk.Tk()
root.withdraw()
errors = []
root.report_callback_exception = lambda *exc: errors.append(exc)
titles = TkCaptions(root, sys.argv[1])
for index, kind in enumerate(('place', 'pack-place', 'grid-place', 'pack', 'grid')):
    w = tk.Toplevel(root) if index else root
    w.withdraw()
    w.configure(width=460, height=210, background='#dae0e3')
    events = []
    w.protocol('WM_DELETE_WINDOW', lambda: events.append('veto'))
    if index:
        w.transient(root)
    if index == 1:
        w.attributes('-toolwindow', True)
    if index == 2:
        w.resizable(False, False)
    entry = ttk.Entry(w)
    entry.insert(0, 'preserved')
    entry.selection_range(0, 4)
    action = ttk.Button(w, text='Apply', command=lambda: events.append('apply'))
    if kind.startswith('pack'):
        w.pack_propagate(False)
        action.pack(side='right', padx=8)
        entry.pack(side='left', expand=True, fill='x')
    elif kind.startswith('grid'):
        w.grid_propagate(False)
        w.grid_columnconfigure(0, weight=3, minsize=60)
        w.grid_rowconfigure(0, weight=1, uniform='top')
        w.grid_anchor('center')
        entry.grid(row=0, column=0, sticky='ew', padx=8)
        action.grid(row=0, column=1)
    else:
        action.place(relx=1, rely=.5, anchor='e')
        entry.place(relwidth=.5, rely=.5, anchor='w')
    if 'place' in kind:
        badge = ttk.Label(w, text='Status')
        badge.place(anchor='se', relx=1, rely=1)
    w.update_idletasks()
    original = {c: options(c) for c in w.winfo_children() if c.winfo_manager() in ('pack', 'grid', 'place')}
    propagation = (w.pack_propagate(), w.grid_propagate())
    first = []
    w.bind('<Map>', lambda e: first.append(not native(w)) if e.widget is w else None, add='+')
    w.deiconify()
    w.update()
    assert first == [True] and not native(w), (kind, first, errors, w.winfo_reqwidth(), w.winfo_reqheight())
    layout = titles.layouts[w]
    assert entry.selection_present() and entry.get() == 'preserved'
    assert all(c.winfo_ismapped() and c.winfo_rooty() >= layout.row.winfo_rooty()+layout.row.winfo_height()
               for c in original), (kind, [(c, c.winfo_geometry()) for c in original], layout.row.winfo_geometry())
    if 'place' in kind:
        f = layout.content.frame
        assert all(options(c) == dict(old, **{'in': f}) for c,old in original.items()), (kind,original,[options(c) for c in original])
        assert badge.winfo_rooty()+badge.winfo_height() == f.winfo_rooty()+f.winfo_height()
        w.configure(background='#cbcecc')
        w.title('Updated')
        assert f.cget('background') == w.cget('background') and layout.label.cget('text') == 'Updated'
    action.invoke()
    layout.lights[1].invoke()
    w.update()
    assert events == ['apply', 'veto'] and w.winfo_exists(), events
    before = {c: (c.winfo_width(), c.winfo_height()) for c in original}
    titles.detach(w)
    w.update()
    assert native(w) and (w.pack_propagate(), w.grid_propagate()) == propagation
    assert all(options(c) == old for c, old in original.items())
    assert before == {c: (c.winfo_width(), c.winfo_height()) for c in original}, (kind,before,[c.winfo_geometry() for c in original])
    assert not errors, errors
    print('PASS',kind,'first map, content, veto, original geometry and propagation',flush=True)
    if index:
        w.destroy()
titles.close()
root.destroy()
