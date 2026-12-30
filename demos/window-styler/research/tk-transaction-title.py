"""Only the outer Tk document commit may publish a replacement layout."""
import sys
import tkinter as tk
from tkinter import ttk

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

root = tk.Tk()
root.withdraw()
errors, events, hidden = [], [], []
root.report_callback_exception = lambda *exc: errors.append(exc)
titles = TkCaptions(root, sys.argv[1])
child = tk.Toplevel(root)
child.withdraw()
child.transient(root)
for w in (root, child):
    w.protocol('WM_DELETE_WINDOW', lambda owner=w: events.append(owner))
    w.configure(width=440, height=220)
    old = ttk.Entry(w, width=38)
    if w is root:
        titles.commit(w, old.pack, fill='x')
    else:
        old.grid(row=1, column=1)
        root.update_idletasks()
        assert titles.attach(w, replaceable=True)
    root.update_idletasks()
    w.deiconify()
    root.update()
    layout = titles.layouts[w]
    row = layout.row
    f = layout.content.frame
    row.bind('<Unmap>', lambda e: hidden.append(e.widget), add='+')
    assert row.winfo_ismapped()
    layout.press(1)

    def clear():
        old.destroy()
        w.title('New document')
        assert titles.layouts[w] is layout
        layout.action(1)

    def replace():
        titles.commit(w, clear)
        assert titles.layouts[w] is layout
        assert not titles.refresh(w)
        w.grid_columnconfigure(3, weight=4, minsize=27, pad=4, uniform='far')
        w.grid_rowconfigure(2, weight=1, minsize=18, pad=5, uniform='vertical')
        w.grid_columnconfigure(0, weight=2, uniform='near')
        entry = ttk.Entry(w)
        entry.insert(0, 'kept')
        entry.grid(row=0, column=0, sticky='ew')
        return entry

    field = titles.commit(w, replace)
    assert layout.label.cget('text') == w.title()
    assert field.grid_info()['in'] is f and f.grid_size() == (4, 3)
    assert f.grid_columnconfigure(0, 'uniform') == 'near'
    assert f.grid_rowconfigure(2, 'minsize') == 18
    root.update()
    assert not hidden and not events, (hidden, events)
    layout.lights[1].invoke()
    root.update()
    assert not events

    def shrink():
        for write, i in ((w.grid_columnconfigure, 3), (w.grid_rowconfigure, 2),
                         (w.grid_columnconfigure, 0)):
            write(i, minsize=0, weight=0, pad=0, uniform='')
        w.grid_anchor('se')
        raise RuntimeError('render stopped')

    try:
        titles.commit(w, titles.commit, w, shrink)
        raise AssertionError('lost host exception')
    except RuntimeError as exc:
        assert str(exc) == 'render stopped'
    assert f.grid_size() == (1, 1), (f.grid_size(), w.grid_size())
    assert not f.grid_columnconfigure(0, 'uniform')
    assert str(f.tk.call('grid', 'anchor', f)) == 'se'
    assert not layout.depth and field.get() == 'kept'
    layout.lights[1].invoke()
    root.update()
    assert events == [w] and not hidden, (events, hidden, errors)
    events.clear()
    print('PASS',w,'empty nested state, title, veto, grid shrink, failed inner render',flush=True)

    def reflow():
        field.grid_forget()
        field.pack(fill='x')
        badge = ttk.Label(w, text='Notice')
        badge.place(anchor='se', relx=1, rely=1)
        return badge

    badge = titles.commit(w, reflow)
    root.update()
    assert field.pack_info()['in'] is f and badge.place_info()['in'] is f
    assert row is titles.layouts[w].row and row.winfo_ismapped() and not hidden
    assert field.get() == 'kept'
    print('PASS', w, 'grid to pack/place, same mapped title, retained entry',flush=True)

titles.commit(root, titles.commit, child, child.destroy)
assert child not in titles.layouts and root in titles.layouts
titles.close()
root.update()
assert len(root.pack_slaves()) == len(root.place_slaves()) == 1
assert root.pack_propagate() and root.grid_propagate() and not errors, errors
root.destroy()
print('PASS cross-window destruction and native handback')
