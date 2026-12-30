"""Exercise only disposable Tk windows, without changing the user's profile."""
import ctypes as ct
from pathlib import Path
import sys
import traceback

source = Path(sys.argv[1]) if (Path(sys.argv[1]) / 'tk_title.py').is_file() else Path(__file__).resolve().parents[1]
sys.path.insert(0, str(source))
import tkinter as tk
from tkinter import ttk
from tk_title import TkCaptions

user = ct.WinDLL('user32')
get_style = user.GetWindowLongW
get_style.argtypes = ct.c_void_p, ct.c_int
get_style.restype = ct.c_uint
set_style = user.SetWindowLongW
set_style.argtypes = ct.c_void_p, ct.c_int, ct.c_uint
set_style.restype = ct.c_uint
send = user.SendMessageW
send.argtypes = ct.c_void_p, ct.c_uint, ct.c_size_t, ct.c_ssize_t
send.restype = ct.c_ssize_t
checks = 0


def check(ok, label):
    global checks
    if not ok:
        raise AssertionError(label)
    checks += 1
    print('PASS', label, flush=True)


def frame(w):
    return int(w.wm_frame(), 0)


def standard(w):
    return get_style(frame(w), -16) & 0xc00000 == 0xc00000


def run(directory):
    root = tk.Tk()
    root.withdraw()
    errors = []
    root.report_callback_exception = lambda *exc: errors.append(''.join(traceback.format_exception(*exc)))
    adapter = TkCaptions(root, directory)
    w = tk.Toplevel(root)
    w.withdraw()
    w.title('Grid host')
    actions = []
    w.protocol('WM_DELETE_WINDOW', lambda: actions.append('veto'))
    body = ttk.Frame(w, padding=12)
    body.grid(sticky='nsew')
    entry = ttk.Entry(body, width=38)
    entry.insert(0, 'unchanged')
    entry.grid()
    button = ttk.Button(body, text='Keep', command=lambda: actions.append('keep'))
    button.grid()
    root.update_idletasks()
    req = body.winfo_reqwidth(), body.winfo_reqheight()
    mapped = []
    w.bind('<Map>', lambda e: mapped.append(not standard(w)) if e.widget is w else None, add='+')
    w.deiconify()
    root.update()
    check(mapped == [True] and w in adapter.layouts, 'mounted at first map')
    layout = adapter.layouts[w]
    red, yellow, green = (layout.lights[i] for i in (1, 2, 4))
    check(layout.row.pack_slaves() == [red, yellow, green, layout.label] and
          red.winfo_rootx() == body.winfo_rootx() + round(8 * w.winfo_fpixels('1i') / 96),
          'physical left and role order')
    slot = round(20 * w.winfo_fpixels('1i') / 96)
    check([b.winfo_rootx() - red.winfo_rootx() for b in (red, yellow, green)] == [0, slot, slot * 2],
          'contiguous role slots')
    diameter = round(12 * w.winfo_fpixels('1i') / 96)
    print('slots', [b.winfo_width() for b in (red, yellow, green)], slot, diameter, flush=True)
    for role, rgb in ((1, (255, 95, 87)), (2, (255, 189, 46)), (4, (40, 200, 64)), (0, (150,)*3)):
        art = layout.art[role]
        check(art.width() == slot and art.height() == diameter and art.transparency_get(0, 0)
              and art.get(slot//2, diameter//2) == rgb, 'native light art ' + str(role))
    check(all(b.winfo_width() == slot for b in (red, yellow, green)), 'uniform light width')
    check(req == (body.winfo_width(), body.winfo_height()), 'body keeps its requested size')
    check(not standard(w) and layout.row.winfo_toplevel() is w, 'system caption retired in same window')
    button.invoke()
    red.invoke()
    root.update()
    check(actions == ['keep', 'veto'] and w.winfo_exists(), 'business action and close veto')
    w.title('Changed')
    check(layout.label.cget('text') == 'Changed', 'live title change')
    h = frame(w)
    set_style(h, -16, get_style(h, -16) | 0xc00000)
    check(not standard(w), 'style refresh guarded before commit')
    layout.press(4)
    w.resizable(False, False)
    root.update()
    print('changed wrapper', h, frame(w), 'maps', mapped, 'state', layout.state, flush=True)
    check(frame(w) != h and layout.handles[0] == frame(w) and not standard(w) and
          not green.winfo_ismapped() and yellow.winfo_ismapped(), 'fixed wrapper and capabilities')
    w.resizable(True, True)
    root.update()
    check(green.winfo_ismapped() and all(mapped) and layout.handles[0] == frame(w),
          'sizing wrapper available at map')
    green.invoke()
    root.update()
    check(w.state() == 'normal', 'stale release cancelled')
    green.invoke()
    root.update()
    print('zoom', w.state(), w.winfo_geometry(), layout.row.winfo_geometry(), flush=True)
    check(w.state() == 'zoomed' and not standard(w) and layout.row.winfo_width() == w.winfo_width() and
          body.winfo_width() == req[0], 'maximize uses full caption width without stretching the body')
    green.invoke()
    root.update()
    check(w.state() == 'normal', 'restore')
    yellow.invoke()
    root.update()
    check(w.state() == 'iconic', 'minimize')
    w.deiconify()
    root.update()
    check(w.state() == 'normal' and adapter.layouts[w] is layout, 'reopen same layout')
    entry.selection_range(1, 3)
    original = (body.winfo_rootx(), body.winfo_rooty(), body.winfo_width(), body.winfo_height())
    adapter.detach(w)
    root.update()
    print('body bounds', original, (body.winfo_rootx(), body.winfo_rooty(), body.winfo_width(), body.winfo_height()))
    check(standard(w) and body.grid_info()['row'] == 0 and w.grid_propagate() and w.grid_slaves() == [body] and
          entry.selection_present() and entry.get() == 'unchanged', 'restore original grid and entry')
    check(original == (body.winfo_rootx(), body.winfo_rooty(), body.winfo_width(), body.winfo_height()),
          'original body bounds after restore')
    w.withdraw()
    w.deiconify()
    root.update()
    check(w in adapter.layouts and len(w.grid_slaves()) == 2, 'reattach without duplicate')
    adapter.layouts[w].row.grid_forget()
    root.update()
    check(standard(w) and w not in adapter.layouts and body.grid_info()['row'] == 0, 'removed row gives back caption')
    w.withdraw()
    w.grid_rowconfigure(0, weight=1)
    w.grid_columnconfigure(0, weight=1)
    w.deiconify()
    root.update()
    check(w in adapter.layouts and w.grid_rowconfigure(1, 'weight') == 1, 'stretch body remains stretchable')
    w.destroy()
    check(not adapter.layouts, 'destroy releases owner')
    multi = tk.Toplevel(root)
    multi.withdraw()
    label = ttk.Label(multi, text='Two rows')
    label.grid(row=0, column=0, rowspan=2, sticky='ns')
    ttk.Entry(multi).grid(row=0, column=1, padx=6, sticky='ew')
    ttk.Button(multi, text='Action').grid(row=1, column=1)
    ttk.Label(multi, text='Footer').grid(row=2, column=0, columnspan=2, sticky='ew')
    multi.grid_rowconfigure(0, uniform='pair', weight=1, pad=3)
    multi.grid_rowconfigure(1, uniform='pair', weight=2, minsize=24)
    multi.grid_columnconfigure(1, weight=1)
    root.update_idletasks()
    cells = {c: c.grid_info() for c in multi.grid_slaves()}
    rows = [multi.grid_rowconfigure(i) for i in range(3)]
    multi.deiconify()
    root.update()
    group = adapter.layouts[multi]
    check(not standard(multi) and multi.grid_slaves(row=0) == [group.row] and
          group.row.winfo_width() == multi.winfo_width() and
          all(c.grid_info() == dict(info, row=info['row']+1) for c, info in cells.items()) and
          rows == [multi.grid_rowconfigure(i) for i in range(1, 4)], 'multi-grid spans, uniform and weights')
    adapter.detach(multi)
    root.update()
    check(standard(multi) and multi.grid_size() == (2, 3) and
          all(c.grid_info() == info for c, info in cells.items()) and
          rows == [multi.grid_rowconfigure(i) for i in range(3)], 'restore multi-grid constraints')
    multi.destroy()
    excluded = tk.Toplevel(root)
    excluded.withdraw()
    excluded.configure(menu=tk.Menu(excluded))
    ttk.Label(excluded, text='A').grid(row=0)
    ttk.Button(excluded, text='B').place(relx=0.5)
    root.update_idletasks()
    excluded.deiconify()
    root.update()
    check(standard(excluded) and not adapter.layouts and len(excluded.grid_slaves()) == 1,
          'menu-bearing mixed layout unchanged')
    adapter.close()
    root.destroy()
    check(not errors, str(errors) if errors else 'no callback errors')
    print('checks=', checks)


if __name__ == '__main__':
    run(sys.argv[1])
