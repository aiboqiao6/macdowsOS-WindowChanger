"""Verify inset Tk title rows with real IDLE modal constructors on an inactive desktop."""
import ctypes
import sys
import tkinter as tk
from tkinter import ttk
from idlelib import config_key, help_about, textview
import traceback

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

style = ctypes.WinDLL('user32').GetWindowLongW
style.argtypes = ctypes.c_void_p, ctypes.c_int
style.restype = ctypes.c_uint


def native(w):
    return style(int(w.wm_frame(), 0), -16) & 0xc00000 == 0xc00000


root = tk.Tk()
root.update()
errors = []
root.report_callback_exception = lambda *exc: errors.append(''.join(traceback.format_exception(*exc)))
titles = TkCaptions(root, sys.argv[1])
seen = []


def verify(w):
    try:
        layout = titles.layouts[w]
        f = layout.content.frame
        assert not native(w) and w.grab_current() is w
        assert f.winfo_pixels(f.cget('borderwidth')) == 5
        assert layout.row.pack_slaves()[0] is layout.lights[1]
        assert layout.row.winfo_width() == f.winfo_width()
        assert layout.row.winfo_rooty() + layout.row.winfo_height() == f.winfo_rooty()
        controls = f.pack_slaves()
        assert controls and all(c.master is w and c.winfo_ismapped() for c in controls)
        print(type(w).__name__, f.winfo_geometry(), [c.winfo_geometry() for c in controls],flush=True)
        if not isinstance(w, textview.ViewWindow):
            assert f.winfo_height() == sum(c.winfo_reqheight() for c in controls) + 10
            assert f.winfo_width() == max(c.winfo_reqwidth() for c in controls) + 10
        theme = ttk.Style(w)
        theme.theme_use('clam' if theme.theme_use() != 'clam' else 'default')
        w.title('Changed')
        w.update_idletasks()
        assert titles.layouts[w] is layout and layout.label.cget('text') == 'Changed'
        assert f.pack_slaves() == controls
        if isinstance(w, textview.ViewWindow):
            assert w.viewframe.button_ok.winfo_ismapped()
            assert w.viewframe.text.get('1.0', 'end-1c') == 'sample'
        else:
            assert w.button_ok.winfo_ismapped()
        seen.append(type(w).__name__)
        layout.lights[1].invoke()
    except Exception:
        errors.append(traceback.format_exc())
        w.destroy()


def mapped(e):
    w = e.widget
    if isinstance(w, tk.Toplevel):
        print('first map', type(w).__name__, w in titles.layouts, native(w), flush=True)
        if native(w) or w not in titles.layouts:
            errors.append('unadapted first map')
            w.after_idle(w.destroy)
            return
        layout = titles.layouts[w]
        pending = set(layout.content.frame.pack_slaves() + [layout.lights[1]])
        def ready(event):
            pending.discard(event.widget)
            if not pending:
                root.after_idle(verify, w)
        for item in tuple(pending):
            if item.winfo_ismapped():
                pending.remove(item)
            else:
                item.bind('<Map>', ready, add='+')
        if not pending:
            root.after_idle(verify, w)


token = root.bind_class('Toplevel', '<Map>', mapped, add='+')
for cls, args in [(config_key.GetKeysWindow, ('Keys', 'test', [])),
                  (help_about.AboutDialog, ()), (textview.ViewWindow, ('View', 'sample'))]:
    dlg = cls(root, *args)
    assert not errors, errors
    assert not dlg.winfo_exists() and root.grab_current() is None and not titles.layouts
    assert seen[-1] == cls.__name__
    print('PASS', cls.__name__, 'first map, body, theme, grab and close', flush=True)
root.unbind_class('Toplevel', '<Map>')
w = tk.Toplevel(root, borderwidth=7, relief='sunken', background='#bcbcbc')
w.withdraw()
w.grid_columnconfigure(0, weight=1)
field = ttk.Entry(w, width=42)
field.grid(sticky='ew', padx=4)
field.insert(0, 'draft')
field.selection_range(0, 2)
w.deiconify()
root.update()
layout = titles.layouts[w]
f = layout.content.frame
assert str(f.cget('relief')) == 'sunken' and str(w.cget('relief')) == 'flat'
assert field.grid_info()['in'] is f and field.selection_present()
assert layout.row.pack_slaves() == [*layout.lights.values(), layout.label]
events = []
w.protocol('WM_DELETE_WINDOW', lambda: events.append('veto'))
layout.press(1)
def rebuild():
    field.grid_forget()
    field.pack(fill='x', padx=4)
    w.configure(background='#ccddcc')
titles.commit(w, rebuild)
layout.lights[1].invoke()
root.update()
assert field.pack_info()['in'] is f and field.get() == 'draft' and not events
assert f.cget('background') == w.cget('background')
layout.lights[1].invoke()
root.update()
assert events == ['veto']
titles.commit(w, w.configure, borderwidth=9, relief='ridge')
root.update()
assert titles.layouts[w] is layout and str(f.cget('relief')) == 'ridge'
assert f.winfo_pixels(f.cget('borderwidth')) == 9
assert w.winfo_pixels(w.cget('borderwidth')) == layout.edge
titles.commit(w, w.configure, borderwidth=7)
root.update()
size = field.winfo_width(), field.winfo_height()
titles.close()
root.update()
assert native(w) and str(w.cget('relief')) == 'ridge'
assert w.winfo_pixels(w.cget('borderwidth')) == 7 and field.pack_info()['in'] is w
assert (field.winfo_width(), field.winfo_height()) == size, (size,field.winfo_geometry())
assert not errors, errors
print('PASS inset grid to pack, selection, stale click, veto, relief and native handback')
root.destroy()
