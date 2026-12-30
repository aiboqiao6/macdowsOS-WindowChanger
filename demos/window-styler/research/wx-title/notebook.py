"""Run a real wxMSW notebook in an inactive test desktop. No user data is opened."""
import ctypes as c
from ctypes.wintypes import RECT
from pathlib import Path
import sys
import traceback

P, U, I, S = c.c_void_p, c.c_uint, c.c_int, c.c_wchar_p
u = c.WinDLL('user32', use_last_error=True)


def api(name, result, *args):
    fn = getattr(u, name)
    fn.argtypes, fn.restype = args, result
    return fn


class Context(c.Structure):
    _fields_ = [('size', U), ('abi', U), ('window', P), ('owner', P), ('adapter', c.c_size_t)]


get_menu = api('GetMenu', P, P)
count = api('GetMenuItemCount', I, P)
ident = api('GetMenuItemID', U, P, I)
item_rect = api('GetMenuItemRect', I, P, P, U, c.POINTER(RECT))
prop = api('GetPropW', P, P, S)
put = api('SetPropW', I, P, S, P)
remove = api('RemovePropW', P, P, S)
get_style = api('GetWindowLongW', U, P, I)
set_style = api('SetWindowLongW', I, P, I, U)
send = api('SendMessageW', c.c_ssize_t, P, U, c.c_size_t, c.c_ssize_t)
get_class = api('GetClassNameW', I, P, S, I)
prefix = 'Macdows.WindowStyler.'
pending, request = prefix + 'PendingShow.v1', prefix + 'Request.v1'
inline = prefix + 'Inline.v4'
detach = api('RegisterWindowMessageW', U, S)(prefix + 'Detach.v1')
red, yellow, green, title = range(0xefa0, 0xefa4)
caption = 0xc00000
rtl = 0x00400000
checks = 0


def check(ok, message):
    global checks
    if not ok:
        raise AssertionError(message)
    checks += 1
    print('ok', message, flush=True)


def class_name(window):
    buf = c.create_unicode_buffer(128)
    get_class(window.GetHandle(), buf, len(buf))
    return buf.value


def row(h, lights):
    # Read the system layout for assertions only. No button placement here.
    menu = get_menu(h)
    if not menu or count(menu) != len(lights) + 1:
        return False
    cells = []
    for i in range(count(menu)):
        r = RECT()
        if not item_rect(h, menu, i, c.byref(r)) or r.right <= r.left:
            return False
        cells.append((r.left, r.right, ident(menu, i)))
    cells.sort()
    return ([v for _, _, v in cells] == [*lights, title] and
            all(a[1] <= b[0] for a, b in zip(cells, cells[1:])) and
            get_style(h, -16) & caption == 0x800000 and prop(h, inline) == 301)


def activate(h, lamp):
    send(h, 0x211, 0, 0)  # WM_ENTERMENULOOP
    send(h, 0x11f, lamp | 0x80000000, get_menu(h))
    send(h, 0x11f, 0xffff0000, 0)
    send(h, 0x212, 0, 0)
    send(h, 0x111, lamp, 0)


def run(module):
    import wx
    print(wx.version(), flush=True)
    dll = c.WinDLL(str(module.resolve(strict=True)))
    probe = dll.MacdowsTitleLayoutProbeV1
    attach = dll.MacdowsTitleLayoutAttachV1
    for fn in (probe, attach):
        fn.argtypes, fn.restype = [c.POINTER(Context)], U
    app = wx.App(False)
    watcher = wx.Frame(None, title='Observer')
    owner = watcher.GetHandle()

    def create(parent=None):
        flags = wx.CAPTION | wx.SYSTEM_MENU | wx.CLOSE_BOX | wx.CLIP_CHILDREN
        if parent is None:
            flags |= wx.MINIMIZE_BOX
        frame = wx.Frame(parent, title='Notebook', style=flags, size=(600, 390))
        h = frame.GetHandle()
        ctx = Context(c.sizeof(Context), 0x10000, h, owner, 301)
        if not put(h, request, owner) or not put(h, pending, owner):
            raise c.WinError(c.get_last_error())
        book = wx.Notebook(frame)
        check(probe(c.byref(ctx)) == 50 and not get_menu(h), 'incomplete notebook ignored')
        page = wx.Panel(book)
        edit = wx.TextCtrl(page, value='project')
        book.AddPage(page, 'General')
        book.AddPage(wx.Panel(book), 'Details')
        action = wx.Button(frame, label='Apply')
        frame.CreateStatusBar()
        layout = wx.BoxSizer(wx.VERTICAL)
        layout.Add(book, 1, wx.EXPAND)
        layout.Add(action, 0, wx.ALIGN_RIGHT)
        frame.SetSizer(layout)
        frame.Layout()
        events = []
        action.Bind(wx.EVT_BUTTON, lambda e: events.append('button'))

        def veto(event):
            events.append('veto')
            event.Veto()

        frame.Bind(wx.EVT_CLOSE, veto)
        print('classes', [class_name(obj) for obj in (frame, book, page, action, frame.GetStatusBar())],
              'style', hex(get_style(h, -16)), flush=True)
        code = probe(c.byref(ctx))
        check(code == 0, f'notebook ready ({code})')
        code = attach(c.byref(ctx))
        check(code == 0 and not frame.IsShown() and prop(h, inline) == 301, f'attach before show ({code})')
        remove(h, pending)
        frame.Show()
        frame.Update()
        wx.Yield()
        check(row(h, [red] if parent else [red, yellow]), 'physical left at first show')
        return frame, h, book, edit, action, events

    def fullscreen():
        for release in (True, False):
            frame, h, book, edit, action, events = create()
            edit.SetSelection(1, 5)
            status = frame.GetStatusBar()
            check(frame.ShowFullScreen(True), 'enter wx fullscreen')
            wx.Yield()
            print('fullscreen', hex(get_style(h, -16)), get_menu(h), flush=True)
            check(frame.IsFullScreen() and not get_menu(h) and not status.IsShown(), 'no title in fullscreen')
            send(h, 0x31a, 0, 0)
            if release:
                check(send(h, detach, owner, 0) == 0x4d414357 and not prop(h, inline) and
                      not get_menu(h), 'release while fullscreen')
                remove(h, request)
            check(frame.ShowFullScreen(False), 'leave wx fullscreen')
            wx.Yield()
            print('restored', hex(get_style(h, -16)), get_menu(h), 'release', release, flush=True)
            send(action.GetHandle(), 0xf5, 0, 0)
            check(status.IsShown() and events == ['button'] and edit.GetSelection() == (1, 5),
                  'status, action and edit selection restored')
            if release:
                check(not get_menu(h) and get_style(h, -16) & caption == caption, 'native caption on return')
                frame.Destroy()
                wx.Yield()
            else:
                check(row(h, [red, yellow]), 'managed caption on return')
                restore(frame, h)
        watcher.Destroy()
        wx.Yield()
        print('wxMSW fullscreen checks', checks, 'failures 0')

    def restore(frame, h):
        check(send(h, detach, owner, 0) == 0x4d414357 and not prop(h, inline) and not get_menu(h) and
              get_style(h, -16) & caption == caption, 'restore native caption')
        remove(h, request)
        frame.Destroy()
        wx.Yield()

    if sys.argv[3:] == ['--fullscreen']:
        return fullscreen()

    frame, h, book, edit, action, events = create()
    edit.SetSelection(1, 5)
    book.SetSelection(1)
    frame.SetTitle('Details')
    send(h, 0x31a, 0, 0)  # WM_THEMECHANGED
    check(book.GetSelection() == 1 and row(h, [red, yellow]), 'other page and theme')
    book.SetSelection(0)
    send(action.GetHandle(), 0xf5, 0, 0)  # BM_CLICK
    check(events == ['button'] and edit.GetSelection() == (1, 5), 'button and selection preserved')
    activate(h, yellow)
    wx.Yield()
    check(frame.IsIconized(), 'minimize')
    frame.Iconize(False)
    wx.Yield()
    check(not frame.IsIconized() and row(h, [red, yellow]), 'restore from minimized')
    set_style(h, -20, get_style(h, -20) | rtl)
    send(h, 0x31a, 0, 0)
    check(row(h, [red, yellow]), 'mirrored left edge')
    set_style(h, -20, get_style(h, -20) & ~rtl)
    original = get_style(h, -16) | caption
    set_style(h, -16, original | 0x50000)
    check(row(h, [red, yellow, green]), 'add maximize and refresh native style')
    set_style(h, -16, original)
    check(row(h, [red, yellow]), 'remove maximize')
    child, ch, _, _, _, child_events = create(frame)
    activate(ch, red)
    check(child_events == ['veto'] and events == ['button'], 'owned close veto stays in child')
    restore(child, ch)
    activate(h, red)
    check(events == ['button', 'veto'] and row(h, [red, yellow]), 'parent close veto after child')
    restore(frame, h)
    watcher.Destroy()
    wx.Yield()
    print('wxMSW checks', checks, 'failures 0')


if __name__ == '__main__':
    with Path(sys.argv[2]).open('x', encoding='utf-8') as log:
        sys.stdout = sys.stderr = log
        try:
            run(Path(sys.argv[1]))
        except Exception:
            traceback.print_exc()
            sys.exit(1)
