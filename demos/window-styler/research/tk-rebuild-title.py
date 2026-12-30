"""Mixed geometry, live replacement and nested windows on an inactive desktop."""
import sys
import tkinter as tk
from tkinter import ttk

sys.path.insert(0, sys.argv[3])
from tk_title import TkCaptions

root = tk.Tk()
root.withdraw()
errors = []
root.report_callback_exception = lambda *exc: errors.append(exc)
titles = TkCaptions(root, sys.argv[1])
events = []
child = tk.Toplevel(root)
child.withdraw()
child.transient(root)
for w in (root, child):
    w.configure(width=440, height=210)
    w.pack_propagate(False)
    w.grid_propagate(False)
    w.protocol('WM_DELETE_WINDOW', lambda item=w: events.append(item))
    old = ttk.Frame(w)
    old.pack(side='bottom')
    obsolete = ttk.Button(w)
    obsolete.grid(sticky='n')
    root.update_idletasks()
    mapped = []
    w.bind('<Map>', lambda e: mapped.append(w in titles.layouts) if e.widget is w else None, add='+')
    w.deiconify()
    root.update()
    assert mapped == [True], (w, mapped, errors)
    layout = titles.layouts[w]
    frame = layout.content.frame
    assert old.pack_info()['in'] is frame and obsolete.grid_info()['in'] is frame
    row = layout.row
    hidden = []
    row.bind('<Unmap>', lambda e: hidden.append(e.widget), add='+')
    layout.press(1)

    def rebuild():
        old.destroy()
        obsolete.destroy()
        badge = ttk.Button(w, text='Action', command=lambda: events.append('ok'))
        badge.place(relx=1, rely=1, anchor='se')
        w.grid_columnconfigure(0, weight=4)
        entry = ttk.Entry(w)
        entry.grid(sticky='ew')
        entry.insert(0, 'replaced')
        return badge, entry

    badge, entry = titles.commit(w, rebuild)
    assert badge.place_info()['in'] is frame and entry.grid_info()['in'] is frame
    assert frame.grid_columnconfigure(0, 'weight') == 4
    root.update()
    assert titles.layouts[w].row is row and not hidden and row.winfo_ismapped()
    layout.lights[1].invoke()
    root.update()
    assert not events
    layout.lights[1].invoke()
    root.update()
    badge.invoke()
    root.update()
    assert events == [w, 'ok'] and entry.get() == 'replaced', (events,errors,entry.get())
    events.clear()
    try:
        def rejected():
            w.configure(background='#c8d7e9')
            raise RuntimeError('rejected')
        titles.commit(w, rejected)
        raise AssertionError('swallowed error')
    except RuntimeError as exc:
        assert str(exc) == 'rejected'
    assert w in titles.layouts and frame.cget('background') == '#c8d7e9'
    print('PASS mixed pack/grid to grid/place, same row, stale click denied, veto, error propagation',flush=True)

for state in ('zoomed', 'iconic', 'normal'):
    popup = tk.Toplevel(child)
    popup.withdraw()
    popup.configure(width=360, height=150)
    if state != 'iconic':
        popup.transient(child)
    ttk.Button(popup, text='Body').place(relx=.5, rely=.5)
    root.update_idletasks()
    seen = []
    popup.bind('<Map>', lambda e: seen.append(popup in titles.layouts) if e.widget is popup else None, add='+')
    popup.state(state)
    root.update()
    assert popup in titles.layouts and all(seen), (state, seen, errors)
    if state == 'iconic':
        popup.deiconify()
        root.update()
    assert seen and all(seen)
    popup.destroy()
    assert popup not in titles.layouts
    print('PASS nested window hidden to',state,flush=True)

tool = tk.Toplevel(child)
tool.withdraw()
tool.configure(menu=tk.Menu(tool))
ttk.Label(tool, text='A').grid(row=0)
ttk.Button(tool, text='B').place(relx=.5)
root.update_idletasks()
tool.deiconify()
root.update()
assert tool not in titles.layouts and len(tool.grid_slaves()) == 1
tool.destroy()
titles.close()
root.update()
assert not errors, errors
for w in (child, root):
    assert len(w.grid_slaves()) == len(w.place_slaves()) == 1
    assert not w.pack_propagate() and not w.grid_propagate() and not w.pack_slaves()
    assert w.grid_slaves()[0].get() == 'replaced'
    w.destroy()
print('PASS native menu retained, both owners released and new controls preserved')
