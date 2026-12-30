"""Opt-in Windows title layout for Tk pack, grid and place windows and packed cascade-menu editors."""

from pathlib import Path
from struct import calcsize, pack
from tkinter import ttk
from weakref import WeakSet
import zlib
import tkinter as tk


class _Native:
    def __init__(self, root, folder):
        self.tk = root.tk
        dll = Path(folder).resolve() / f'WindowCaptionHost{calcsize("P") * 8}.dll'
        if str(self.tk.call('info', 'tclversion')) != '8.6':
            raise RuntimeError('Tk caption host requires Tcl/Tk 8.6 on Windows')
        self.tk.call('load', str(dll), 'Tkcaptionhost')

    def read(self, frame, child):
        return self.tk.call('::windowChangerCaptionV1', 0, frame, child)

    def mount(self, frame, child, row):
        return self.tk.call('::windowChangerCaptionV1', 1, frame, child, row)

    def restore(self, frame, child, row):
        self.tk.call('::windowChangerCaptionV1', 2, frame, child, row)

    def action(self, frame, child, row, role, state):
        self.tk.call('::windowChangerCaptionV1', 3, frame, child, row, role, state)


_COLORS = {1: 'ff5f57', 2: 'ffbd2e', 4: '28c840'}
_STYLE = 'WindowChanger.Light.TButton'


def _dot(master, width, diameter, color):
    # Rasterize only the artwork. Pack and the native label own the hit box.
    def chunk(kind, data):
        return pack('>I', len(data)) + kind + data + pack('>I', zlib.crc32(kind + data))

    rgb = bytes.fromhex(color)
    rows = bytearray()
    for y in range(diameter):
        rows.append(0)
        for x in range(width):
            distance = ((x + .5 - width / 2)**2 + (y + .5 - diameter / 2)**2)**.5
            rows.extend(rgb)
            rows.append(round(255 * min(1, max(0, (diameter + 1) / 2 - distance))))
    data = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', pack('>IIBBBBB', width, diameter, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))
    return tk.PhotoImage(master=master, data=data, format='png')


def _inset_dialog(w):
    return (isinstance(w, (tk.Tk, tk.Toplevel)) and w.winfo_pixels(w.cget('borderwidth'))
            and not w.overrideredirect() and not str(w.cget('menu'))
            and not w.winfo_pixels(w.cget('highlightthickness'))
            and bool(w.pack_slaves() or w.grid_slaves() or w.place_slaves()))


def _first_body(window):
    if window.overrideredirect() or str(window.cget('menu')):
        return None
    if window.winfo_pixels(window.cget('highlightthickness')):
        return None
    body = [c for c in window.winfo_children() if c.winfo_manager() not in ('', 'wm')]
    if window.winfo_reqwidth() <= 1 or window.winfo_reqheight() <= 1:
        return None
    packed, grid, placed = window.pack_slaves(), window.grid_slaves(), window.place_slaves()
    if not body or set(packed + grid + placed) != set(body):
        return None
    if not grid:
        return packed[0] if packed else placed[0]
    # Leave space for one leading row and, on fixed grids, a trailing column.
    columns, rows = window.grid_size()
    if not 0 < rows < 10000 or not 0 < columns < 10000:
        return None
    return body[0]


class _Content:
    """Give place an unchanged reference area below the caption via Tk's -in.

    The controls remain children of the same Toplevel. No offsets are read
    or recomputed. The frame is stacked below them, including popup overlays.
    """
    def __init__(self, window):
        self.window = window
        self.frame = None
        self.grid_extent = (0, 0)
        self.pack_enabled = bool(window.pack_propagate())
        self.grid_enabled = bool(window.grid_propagate())

    @staticmethod
    def _move(source, target, skip=()):
        # Grid and place enumerate in reverse management order.
        for item in source.pack_slaves():
            if item not in skip:
                item.pack_configure(in_=target)
        for item in reversed(source.grid_slaves()):
            item.grid_configure(in_=target)
        for item in reversed(source.place_slaves()):
            item.place_configure(in_=target)

    def mount(self, row):
        w = self.window
        # Keep the original inset and relief around the body only. The
        # wrapper will use its own native edge around the full title row.
        self.frame = frame = tk.Frame(w, borderwidth=w.cget('borderwidth'), relief=w.cget('relief'),
                                      highlightthickness=0,
                                      background=w.cget('background'), takefocus=False)
        frame.lower()
        w.pack_propagate(False)
        w.grid_propagate(False)
        frame.pack_propagate(False)
        frame.grid_propagate(False)
        self._grid_settings()
        self._move(w, frame)
        row.pack(side='top', fill='x')
        frame.pack(fill='both', expand=True)

    def _grid_settings(self):
        w, frame = self.window, self.frame
        if w.grid_slaves() or frame.grid_slaves() or self.grid_extent != (0, 0):
            extent = w.grid_size()
            cols, rows = (max(old, new) for old, new in zip(self.grid_extent, extent))
            frame.grid_anchor(w.tk.call('grid', 'anchor', w))
            for count, read, write in ((rows, w.grid_rowconfigure, frame.grid_rowconfigure),
                                       (cols, w.grid_columnconfigure, frame.grid_columnconfigure)):
                for i in range(count):
                    settings = read(i)
                    # None is omitted by Tkinter and would retain a previous
                    # document's uniform group on this reusable Frame.
                    if settings['uniform'] is None:
                        settings['uniform'] = ''
                    write(i, **settings)
            self.grid_extent = extent

    def valid(self, row, committed):
        w, f = self.window, self.frame
        if not f.winfo_exists() or [c for c in w.pack_slaves() if c in (row, f)] != [row, f]:
            return False
        # Synchronous document rebuilds may introduce fresh children on the
        # original Toplevel. Redirect only those children, never the caption.
        if committed or w.grid_slaves() or w.place_slaves() or len(w.pack_slaves()) > 2:
            children = set(w.grid_slaves() + w.place_slaves() + w.pack_slaves())
            if any(c.master is not w for c in children):
                return False
            self._grid_settings()
            self._move(w, f, (row, f))
        if f.cget('background') != w.cget('background'):
            f.configure(background=w.cget('background'))
        return bool(f.pack_slaves() or f.grid_slaves() or f.place_slaves())

    def restore(self):
        w, f = self.window, self.frame
        if f and f.winfo_exists():
            f.pack_forget()
            self._move(f, w)
            f.destroy()
        # A replacement may newly mix grid and pack. Tk allows only one
        # manager to propagate in that case. Retain the fixed body size.
        mixed = bool(w.pack_slaves() and w.grid_slaves() and self.pack_enabled and self.grid_enabled)
        w.pack_propagate(self.pack_enabled and not mixed)
        w.grid_propagate(self.grid_enabled and not mixed)


class _CascadeBar:
    """Keep Tcl's live menu models. Tk positions and posts each native popup."""
    def __init__(self, window, source):
        self.window, self.source = window, source
        self.bar = self.strip = self.more = None
        self.buttons = []
        self.bindings = []
        self.trace = None
        self.layout = None
        self.dirty = False

    def entries(self):
        menu = self.source
        items = []
        if menu.cget('postcommand'):
            return []
        last = menu.index('end')
        if last is None:
            return []
        for i in range(last + 1):
            kind = menu.type(i)
            if kind == 'tearoff':
                continue
            if kind != 'cascade' or menu.entrycget(i, 'image') or menu.entrycget(i, 'bitmap'):
                return []
            model = str(menu.entrycget(i, 'menu'))
            if not model or not menu.tk.call('winfo', 'exists', model):
                return []
            items.append((str(menu.entrycget(i, 'label')), int(menu.entrycget(i, 'underline')),
                          str(menu.entrycget(i, 'state')), model))
        return items

    @staticmethod
    def button(parent, label, underline, state, model):
        b = tk.Menubutton(parent, text=label, underline=underline, state=state,
                          font='TkMenuFont', background='SystemMenu', foreground='SystemMenuText',
                          activebackground='SystemHighlight', activeforeground='SystemHighlightText',
                          bd=0, highlightthickness=0, relief='flat', padx='4p', pady='1p')
        # Tk requires the popup to be a descendant of its Menubutton. A Tcl
        # clone shares entries, postcommands, accelerators and check variables.
        popup = f'{b}.popup'
        b.tk.call(model, 'clone', popup, 'normal')
        b.configure(menu=popup)
        return b

    def build(self, items):
        strip = tk.Frame(self.bar, background='SystemMenu', bd=0)
        try:
            buttons = []
            for label, underline, state, model in items:
                button = self.button(strip, label, underline, state, model)
                button.pack(side='left')
                buttons.append(button)
        except tk.TclError:
            strip.destroy()
            raise
        if self.strip:
            self.strip.destroy()
        self.strip, self.buttons = strip, buttons
        self.fit()

    def fit(self):
        # Compare the space granted by pack with its natural request. Never
        # place a button or a popup using screen positions.
        if self.bar.winfo_width() > 1 and self.strip.winfo_reqwidth() > self.bar.winfo_width():
            show, hide = self.more, self.strip
        else:
            show, hide = self.strip, self.more
        if not show.winfo_manager():
            hide.pack_forget()
            show.pack(side='left')

    def keyboard(self, event):
        if event.state & 0x5:  # Leave Shift+F10 and Ctrl combinations to the editor.
            return
        key = event.keysym.lower()
        for button in self.buttons:
            label, i = str(button['text']), int(button['underline'])
            if str(button['state']) == 'disabled':
                continue
            if key == 'f10' or (0 <= i < len(label) and key == label[i].lower()):
                target = self.more if self.more.winfo_manager() else button
                target.tk.call('tk::MbPost', target)
                return 'break'

    def changed(self, command, code, result, phase):
        if code != '0' or self.layout is None:
            return
        args = self.source.tk.splitlist(command)
        if len(args) < 2 or args[1] not in ('add', 'insert', 'delete', 'entryconfigure', 'configure'):
            return
        if args[1] == 'entryconfigure' and len(args) < 5:
            return
        if args[1] == 'configure' and len(args) < 4:
            return
        # Emptying a menu and repopulating it can be one transaction. Invalidate
        # any press now, then read the final set of headings before repaint.
        self.dirty = True
        self.layout.revision += 1
        if not self.layout.depth and self.layout.idle is None:
            self.layout.idle = self.window.after_idle(self.layout._refresh_once)

    def refresh(self):
        if self.dirty:
            items = self.entries()
            if not items:
                return False
            self.dirty = False
            self.build(items)
            # Pack resolves the new strip's requested size at idle.
            if self.layout.idle is None:
                self.layout.idle = self.window.after_idle(self.layout._refresh_once)
        self.fit()
        return True

    def mount(self, items):
        w = self.window
        self.bar = tk.Frame(w, bd=0, background='SystemMenu')
        self.more = self.button(self.bar, '…', -1, 'normal', self.source)
        self.build(items)
        self.bar.pack(side='top', fill='x', before=w.pack_slaves()[0])
        w.configure(menu='')
        for seq in ('<Alt-KeyPress>', '<KeyPress-F10>'):
            self.bindings.append((seq, w.bind(seq, self.keyboard, add='+')))
        self.bar.bind('<Destroy>', self.untrace, add='+')
        self.trace = self.bar.register(self.changed)
        w.tk.call('trace', 'add', 'execution', self.source, 'leave', self.trace)

    def untrace(self, event=None):
        # The model may belong to the interpreter root and outlive the editor.
        if self.trace and self.source.winfo_exists():
            self.window.tk.call('trace', 'remove', 'execution', self.source, 'leave', self.trace)
        self.trace = None

    def close(self):
        w = self.window
        self.layout = None
        self.untrace()
        for seq, token in self.bindings:
            w.unbind(seq, token)
        self.bindings.clear()
        if self.bar and self.bar.winfo_exists():
            self.bar.destroy()
        if not str(w.cget('menu')) and self.source.winfo_exists():
            w.configure(menu=self.source)


class _Layout:
    def __init__(self, integration, window, body):
        self.integration, self.window, self.body = integration, window, body
        self.api = integration.api
        self.handles = None
        self.state = 0
        self.revision = 0
        self.depth = 0
        self.pressed = None
        self.row = None
        self.menubar = None
        self.bindings = []
        self.edge = None
        self.original_edge = window.cget('borderwidth')
        self.inset = bool(window.winfo_pixels(self.original_edge))
        self.original_relief = window.cget('relief')
        self.packed = body.winfo_manager() == "pack"
        self.art = None
        mixed = window.place_slaves() or (window.pack_slaves() and window.grid_slaves())
        self.content = _Content(window) if self.inset or mixed or window in integration.replaceable else None
        self.propagate = bool(window.pack_propagate() if self.packed else window.grid_propagate())
        if not self.packed and not self.content:
            self.columns, count = window.grid_size()
            self.cells = {c: c.grid_info()['row'] for c in window.grid_slaves()}
            self.rows = [window.grid_rowconfigure(i) for i in range(count)]
            # Tkinter silently drops None when writing a row. An empty
            # uniform group must explicitly replace the preceding group's name.
            for settings in self.rows:
                if settings['uniform'] is None:
                    settings['uniform'] = ''
            self.trailing_column = not any(window.grid_columnconfigure(i, 'weight')
                                           for i in range(self.columns))
        self.moved = False
        self.idle = None

    def _mount_row(self):
        w = self.window
        self.row = row = tk.Frame(w, bd=0, highlightthickness=0, takefocus=False)
        row.pack_propagate(False)
        self.lights = {}
        for role in _COLORS:
            button = ttk.Button(row, style=_STYLE, takefocus=True, command=lambda n=role: self.invoke(n))
            button.bind('<ButtonPress-1>', lambda event, n=role: self.press(n), add='+')
            button.bind('<KeyPress>', self._keyboard, add='+')
            self.lights[role] = button
        self.label = tk.Label(row, font='TkCaptionFont', anchor='w', bd=0, highlightthickness=0)
        self.label.pack(side='left', fill='both', expand=True)
        self.label.bind('<ButtonPress-1>', lambda event: self.action(8))
        self.label.bind('<ButtonPress-3>', lambda event: self.action(16))
        self.label.bind('<Double-Button-1>', lambda event: self.action(4))

        # Tk's native wrapper still includes the original caption in its
        # requested outer size. Do not request that space a second time.
        if self.content:
            self.moved = True
            self.content.mount(row)
            if self.inset:
                w.configure(relief='flat')
        elif self.packed:
            w.pack_propagate(False)
            self.moved = True
            row.pack(side='top', fill='x', before=self.body)
        else:
            w.grid_propagate(False)
            self.moved = True
            # Shift logical row assignments together. Spans, sticky, padding and
            # original parents remain unchanged, including uniform row groups.
            for i, settings in enumerate(self.rows, 1):
                w.grid_rowconfigure(i, **settings)
            w.grid_rowconfigure(0, minsize=0, weight=0, pad=0, uniform='')
            for cell, index in self.cells.items():
                cell.grid_configure(row=index + 1)
            if self.trailing_column:
                w.grid_columnconfigure(self.columns, weight=1)
            row.grid(row=0, column=0, columnspan=self.columns + int(self.trailing_column), sticky='ew')
        for sequence in ('<Map>', '<<ThemeChanged>>', '<Configure>', '<Unmap>', '<Destroy>'):
            self.bindings.append((sequence, w.bind(sequence, self._event, add='+')))

    def _event(self, event):
        if event.widget is not self.window:
            # Pack allocates the menu frame after the toplevel has resized.
            if (self.menubar and event.widget is self.menubar.bar
                    and event.type == tk.EventType.Configure):
                self.menubar.fit()
                return
            if (getattr(event.widget, "master", None) is self.window and
                    event.type in (tk.EventType.Destroy, tk.EventType.Unmap) and self.idle is None):
                self.idle = self.window.after_idle(self._refresh_once)
            return
        if event.type in (tk.EventType.Unmap, tk.EventType.VirtualEvent):
            self.revision += 1
        if event.type == tk.EventType.Destroy:
            self.integration.layouts.pop(self.window, None)
            self.cancel_idle()
        elif event.type == tk.EventType.Map:
            self.integration.refresh(self.window)
        elif self.idle is None:
            self.idle = self.window.after_idle(self._refresh_once)

    def _refresh_once(self):
        self.idle = None
        self.integration.refresh(self.window)

    def cancel_idle(self):
        if self.idle is not None:
            self.window.after_cancel(self.idle)
            self.idle = None

    def refresh(self, committed=False):
        w = self.window
        if w.overrideredirect() or str(w.cget('menu')):
            return False
        frame, child = int(str(w.wm_frame()), 0), w.winfo_id()
        state, height, edge = self.api.read(frame, child)
        if not state:
            return False
        if self.row is None:
            self._mount_row()
        if self.content:
            if not self.content.valid(self.row, committed):
                return False
        elif self.packed:
            packed = w.pack_slaves()
            if len(packed) < 2 or packed[0] is not self.row:
                return False
            self.body = packed[1]
        elif (self.row.winfo_manager() != 'grid' or self.row.grid_info()['row'] != 0 or
              w.grid_slaves(row=0) != [self.row] or not any(
                  cell.winfo_exists() and cell.winfo_manager() == 'grid' for cell in self.cells)):
            return False
        if self.menubar:
            if (not self.packed or self.content or not self.menubar.source.winfo_exists() or not self.menubar.bar.winfo_exists()
                    or len(packed) < 3 or packed[1] is not self.menubar.bar):
                return False
            if not self.menubar.refresh():
                return False
        if self.edge is not None:
            border = w.cget('borderwidth')
            relief = w.cget('relief')
            changed = w.winfo_pixels(border) != self.edge
            if self.inset and (changed or str(relief) != 'flat'):
                # A host style commit may change the inset without rebuilding
                # its children. Hand back this latest style on detach.
                if changed:
                    self.original_edge = border
                if str(relief) != 'flat':
                    self.original_relief = relief
                self.content.frame.configure(borderwidth=self.original_edge, relief=self.original_relief)
                w.configure(borderwidth=edge, relief='flat')
                self.revision += 1
            elif changed:
                return False
        row = self.row
        key = frame, child, row.winfo_id()
        if self.handles and self.handles != key:
            self.api.restore(*self.handles)
        art = self.integration.artwork(w, height)
        if self.art is not art:
            self.revision += 1
            self.art = art
            for role, b in self.lights.items():
                b.configure(image=(art[role], 'disabled', art[0], 'pressed', art[-role]))
        inset = round(8 * w.winfo_fpixels('1i') / 96)
        if self.handles != key or self.state != state or getattr(self, 'lamp_inset', None) != inset:
            self.lamp_inset = inset
            self.revision += 1
            for role, b in self.lights.items():
                b.pack_forget()
                if state & role:
                    b.configure(state='normal' if state & (role << 8) else 'disabled')
                    b.pack(side='left', fill='y', before=self.label, padx=(inset if role == 1 else 0, 0))
        if self.edge != edge:
            self.edge = edge
            w.configure(borderwidth=self.edge)
        if row.winfo_pixels(row.cget('height')) != height:
            row.configure(height=height)
        title = w.title()
        if self.label.cget('text') != title:
            self.label.configure(text=title)
        if not row.pack_slaves() or row.pack_slaves()[0] is not self.lights[1]:
            return False
        if not self.api.mount(*key):
            return False
        self.handles, self.state = key, state
        return True

    def press(self, role):
        self.pressed = (role, self.revision)

    def _keyboard(self, event):
        self.pressed = None

    def invoke(self, role):
        pressed, self.pressed = self.pressed, None
        if pressed is None or pressed == (role, self.revision):
            self.action(role)

    def action(self, role):
        if not self.depth and self.handles and self.integration.layouts.get(self.window) is self:
            self.api.action(*self.handles, role, self.state)

    def close(self):
        w = self.window
        self.cancel_idle()
        for sequence, token in self.bindings:
            w.unbind(sequence, token)
        if self.handles:
            self.api.restore(*self.handles)
            self.handles = None
        if self.row is not None:
            self.row.destroy()
        if self.menubar:
            self.menubar.close()
        if self.moved and self.content:
            self.content.restore()
        elif self.moved and self.packed:
            w.pack_propagate(self.propagate)
        elif self.moved:
            for cell, index in self.cells.items():
                if (cell.winfo_exists() and cell.winfo_manager() == 'grid' and
                        cell.grid_info()['row'] == index + 1):
                    cell.grid_configure(row=index)
            if self.trailing_column:
                w.grid_columnconfigure(self.columns, weight=0)
            for i, settings in enumerate(self.rows):
                w.grid_rowconfigure(i, **settings)
            w.grid_rowconfigure(len(self.rows), minsize=0, pad=0, weight=0, uniform='')
            w.grid_propagate(self.propagate)
        if self.moved and w.winfo_pixels(w.cget('borderwidth')) == self.edge:
            w.configure(borderwidth=self.original_edge)
        if self.moved and self.inset and str(w.cget('relief')) == 'flat':
            w.configure(relief=self.original_relief)


class TkCaptions:
    """Call on the Tk thread. Use close() before destroying the root interpreter."""

    def __init__(self, root, directory=None):
        self.root = root
        self.api = _Native(root, directory or Path(__file__).parent)
        self.layouts = {}
        self.replaceable = WeakSet()
        self.images = {}
        self.themes = set()
        self.busy = False
        self.command = root.register(self._wm)
        root.tk.call('trace', 'add', 'execution', 'wm', ('enter', 'leave'), self.command)

        self.wait_command = root.register(self._wait_window)
        root.tk.call('trace', 'add', 'execution', 'tkwait', 'enter', self.wait_command)

    def _wait_window(self, command, phase):
        # Some modal constructors enter tkwait directly without deiconify.
        if self.busy:
            return
        args = self.root.tk.splitlist(command)
        if len(args) != 3 or args[1] != 'window':
            return
        try:
            w = self.root.nametowidget(args[2])
            if (w not in self.layouts and _inset_dialog(w) and
                    not w.winfo_ismapped() and w.state() == 'normal'):
                w.deiconify()
        except (KeyError, tk.TclError):
            return

    def artwork(self, window, height):
        style = ttk.Style(window)
        theme = style.theme_use()
        if theme not in self.themes:
            style.layout(_STYLE, [('Button.label', {'sticky': 'nswe'})])
            style.configure(_STYLE, anchor='center', padding=0, borderwidth=0)
            self.themes.add(theme)
        dpi = window.winfo_fpixels('1i')
        size = max(1, round(20*dpi/96)), max(1, min(height, round(12*dpi/96)))
        if size not in self.images:
            colors = dict(_COLORS)
            colors[0] = '969696'
            for role, color in _COLORS.items():
                colors[-role] = bytes(v // 2 for v in bytes.fromhex(color)).hex()
            self.images[size] = {k: _dot(self.root, *size, v) for k, v in colors.items()}
        return self.images[size]

    def _wm(self, command, *result):
        if self.busy:
            return
        args = self.root.tk.splitlist(command)
        if len(args) < 3:
            return
        enter = result[-1] == 'enter'
        showing = args[1] == 'deiconify' or (args[1] == 'state' and args[3:4] in (('normal',), ('zoomed',), ('iconic',)))
        if enter and not showing:
            return
        if not enter and (result[0] != '0' or len(args) < 4 or args[1] not in
                          ('attributes', 'resizable', 'transient', 'title', 'state', 'overrideredirect')):
            return
        try:
            window = self.root.nametowidget(args[2])
        except KeyError:
            return
        if enter and showing:
            if args[1] == 'state' and args[3] == 'iconic' and str(window.transient()):
                return  # Tk rejects this transition for owned windows.
            if (window not in self.layouts and _inset_dialog(window) and
                    not window.winfo_ismapped() and window.state() == 'normal'):
                # The original show request resumes when this trace returns.
                window.withdraw()
            self.attach(window)
        elif window in self.layouts:
            self.refresh(window)

    def attach_menubar(self, window):
        """Attach a packed editor with a cascade menu before its first map."""
        if (self.busy or window in self.layouts or window in self.replaceable
                or not isinstance(window, (tk.Toplevel, tk.Tk)) or window.winfo_ismapped()
                or window.state() not in ('normal', 'withdrawn') or window.overrideredirect()
                or not window.pack_slaves() or window.grid_slaves() or window.place_slaves()
                or window.winfo_pixels(window.cget('borderwidth'))
                or window.winfo_pixels(window.cget('highlightthickness'))):
            return False
        try:
            source = window.nametowidget(str(window.cget('menu')))
        except KeyError:
            return False
        if not isinstance(source, tk.Menu):
            return False
        bar = _CascadeBar(window, source)
        items = bar.entries()
        if not items:
            return False
        show = window.state() == 'normal'
        if show:
            window.withdraw()
        try:
            bar.mount(items)
            window.update_idletasks()
            if not self.attach(window):
                return False
            layout = self.layouts[window]
            layout.menubar = bar
            bar.layout = layout
            window.update_idletasks()
            bar.fit()
            return self.layouts.get(window) is layout
        except tk.TclError:
            self.detach(window)
            return False
        finally:
            if window.winfo_exists():
                if window not in self.layouts:
                    bar.close()
                if show:
                    window.deiconify()

    def attach(self, window, *, replaceable=False):
        if self.busy or window in self.layouts or not isinstance(window, (tk.Tk, tk.Toplevel)):
            return False
        self.busy = True
        try:
            if window.winfo_ismapped():
                return False
            if _inset_dialog(window) and window.state() == 'withdrawn':
                # Settle pending layout requests before freezing propagation.
                window.update_idletasks()
                if not window.winfo_exists() or window.winfo_ismapped():
                    return False
            body = _first_body(window)
            if body is None:
                return False
            if replaceable:
                self.replaceable.add(window)
            # Tk 8.6.15 can skip wrapper creation when a transient was
            # scheduled while its owner was withdrawn (Tk bug 562c3a3da5).
            # Restack while still withdrawn to create the wrapper synchronously.
            if (window.state() == 'withdrawn' and int(str(window.wm_frame()), 0) == window.winfo_id()
                    and not str(window.cget('use'))):
                owner = str(window.transient())
                if owner and not window.tk.call('winfo', 'ismapped', owner):
                    return False
                window.lift()
            self.layouts[window] = _Layout(self, window, body)
        finally:
            self.busy = False
        if not self.refresh(window):
            return False
        layout = self.layouts[window]
        if layout.inset and window.state() == 'withdrawn':
            # Commit the replacement row before Tk maps the native wrapper.
            window.update_idletasks()
        return self.layouts.get(window) is layout

    def refresh(self, window, *, committed=False):
        layout = self.layouts.get(window)
        if self.busy or layout is None or layout.depth:
            return False
        self.busy = True
        try:
            try:
                if layout.refresh(committed):
                    return True
            except tk.TclError:
                pass
            self.detach(window)
            return False
        finally:
            self.busy = False

    def commit(self, window, render, *args, **kwargs):
        """Run the host's synchronous body replacement before returning to Tk."""
        layout = self.layouts.get(window)
        if not layout:
            if isinstance(window, (tk.Tk, tk.Toplevel)) and not window.winfo_ismapped():
                self.replaceable.add(window)
            return render(*args, **kwargs)
        if not layout.depth:
            layout.revision += 1
        layout.depth += 1
        try:
            return render(*args, **kwargs)
        finally:
            layout.depth -= 1
            if not layout.depth and self.layouts.get(window) is layout:
                layout.cancel_idle()
                self.refresh(window, committed=True)

    def detach(self, window):
        layout = self.layouts.pop(window, None)
        if layout:
            layout.close()

    def close(self):
        if self.command:
            self.root.tk.call('trace', 'remove', 'execution', 'wm', ('enter', 'leave'), self.command)
            self.root.tk.call('trace', 'remove', 'execution', 'tkwait', 'enter', self.wait_command)
            self.root.deletecommand(self.wait_command)
            self.root.deletecommand(self.command)
            self.command = None
        for window in list(self.layouts):
            self.detach(window)
        self.images.clear()
        self.replaceable.clear()
        self.themes.clear()
