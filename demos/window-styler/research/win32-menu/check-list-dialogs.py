"""Read-only installed list manager title and owned dialog routes on a private desktop."""
import ctypes as ct
import importlib
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sheet = importlib.import_module('check-certificate-pages')
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U = api.P, api.I, api.U
owner = api.bind('GetWindow', P, P, U)
enabled = api.bind('IsWindowEnabled', I, P)
idle = api.bind('WaitForInputIdle', U, P, U)


def release_red(hwnd):
    for msg, w, l in [(0x11f, 0x8000efa0, api.menu(hwnd)), (0x11f, 0xffff0000, 0),
                      (0x212, 0, 0), (0x111, 0xefa0, 0)]:
        check(api.post(hwnd, msg, w, l), 'red command')
    time.sleep(.4)


def close_red(hwnd):
    check(api.post(hwnd, 0x211, 0, 0), 'enter menu')
    release_red(hwnd)


def browse(session, child, main, popup, find, record):
    def send(h, msg, w=0, l=0):
        api.validate(h, child.pid)
        v = P()
        check(api.send(h, msg, w, l, 2, 2500, ct.byref(v)), 'message timeout')
        return v.value or 0

    def check_title(h):
        edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
        check(sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, api.menu(h), 0, ct.byref(cell))
              and cell.left == edge.x and cell.right > cell.left, 'not leftmost')
        check(api.style(h, -16) & 0xc00000 == 0x800000 and
              session.prop(h, 'Macdows.WindowStyler.Adapter.v1') == 301 and
              session.prop(h, 'Macdows.WindowStyler.AttachTiming.v1') == 1, 'title handoff')

    tabs = api.find(popup, None, 'SysTabControl32', None)
    bar = api.menu(popup)
    check(send(tabs, 0x1304) == 6, 'unexpected options')
    check_title(popup)
    for index in (1, 2, 3, 4, 5, 0):
        check(send(popup, 0x465, index), 'switch page')
        page = send(popup, 0x476)
        check(visible(page) and send(tabs, 0x130b) == index and api.menu(popup) == bar and
              record('page-' + str(index), popup) == [0xefa0, 0xefa3, 0xefa4], 'lost property sheet')
        if index != 3:
            continue
        # The fixture has three editor paths. Only the first Browse command
        # is used. Never view field text, select a file or apply settings.
        item = api.bind('GetDlgItem', P, P, I)
        button = item(page, 101)
        api.validate(button, child.pid)
        check(visible(button) and enabled(button) and item(page, 100) and item(page, 105), 'browse button')
        send(popup, 0x211)
        send(popup, 0x11f, 0x8000efa0, bar)
        check(api.post(button, 0xf5, 0, 0), 'browse')
        time.sleep(1.1)
        picker = find(popup)
        ids = record('browse', picker)
        check(not enabled(popup) and not enabled(main) and ids and ids[0] == 0xefa0, 'nested title')
        check_title(picker)
        send(picker, 0x31a)
        check(record('browse-theme', picker) == ids, 'picker theme')
        close_red(picker)
        check(not visible(picker) and enabled(popup) and not enabled(main), 'modal return')
        release_red(popup)
        check(visible(popup) and enabled(popup) and not enabled(main) and
              send(popup, 0x476) == page and enabled(button), 'stale red closed parent')
        record('after-stale-red', popup)


def tree_picker(session, child, main, popup):
    # The blank editor enumerates transform categories. Select only top-level
    # entries, never accept a transform or create any media source.
    tree = api.find(popup, None, 'SysTreeView32', None)
    check(tree and enabled(tree), 'missing tree')

    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, child.pid)
        value = P()
        check(api.send(hwnd, msg, w, l, 2, 2500, ct.byref(value)), 'tree request')
        return value.value or 0

    def title(stage):
        edge, red = sheet.wt.POINT(), sheet.wt.RECT()
        bar = api.menu(popup)
        check(sheet.to_screen(popup, ct.byref(edge)) and sheet.menu_rect(popup, bar, 0, ct.byref(red)),
              'menu bounds')
        diag = api.bind('RegisterWindowMessageW', U, api.W)('Macdows.WindowStyler.Diagnostics.v1')
        visible_old, enabled_old = send(popup, diag, 12), send(popup, diag, 15)
        session.record(stage, left=red.left-edge.x, originalVisible=visible_old, originalEnabled=enabled_old,
                       tree=tree, count=send(tree, 0x1105))
        check(red.left == edge.x and red.right > red.left and not visible_old and not enabled_old
              and not enabled(main) and enabled(popup) and sheet.menu_id(bar, 0) == 0xefa0, 'tree title')
        return bar

    menu = title('before-selection')
    first = send(tree, 0x110a, 0)
    second = send(tree, 0x110a, 1, first)
    check(first and second and first != second, 'two categories')
    for node in (first, second):
        check(send(tree, 0x110b, 9, node) and send(tree, 0x110a, 9) == node, 'category selection')
    send(popup, 0x31a)
    check(title('selection-and-theme') == menu and send(tree, 0x110a, 9) == second, 'tree changed')
    state = api.bind('GetMenuState', U, P, U, U)(menu, 0, 0x400)
    session.record('red-policy', state=state)
    check(not state & 3, 'close unavailable')
    close_red(popup)
    session.record('red-return', popupVisible=bool(visible(popup)), mainEnabled=bool(enabled(main)),
                   lastPopup=api.bind('GetLastActivePopup', P, P)(main))
    if visible(popup) and enabled(popup):
        # This template also stays open for stock SC_CLOSE on a category.
        # Exercise its original Cancel separately. Never send OK.
        cancel = api.bind('GetDlgItem', P, P, I)(popup, 2)
        api.validate(cancel, child.pid)
        check(visible(cancel) and enabled(cancel) and send(tree, 0x110a, 9) == second, 'cancel or selection')
        check(api.post(cancel, 0xf5, 0, 0), 'original cancel')
        time.sleep(.5)
        session.record('cancel-return', popupVisible=bool(visible(popup)), mainEnabled=bool(enabled(main)))


def exercise(session, child, nested=False, picker=False):
    def find(parent=None):
        hwnd = None
        while True:
            hwnd = api.find(None, hwnd, '#32770' if parent else None, None)
            check(hwnd, 'missing window')
            pid = U()
            api.owner(hwnd, ct.byref(pid))
            if (pid.value == child.pid and visible(hwnd) and owner(hwnd, 4) == parent and
                    (parent or api.menu(hwnd))):
                return hwnd

    def record(stage, hwnd):
        api.validate(hwnd, child.pid)
        bar = api.menu(hwnd)
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        nodes = api.document_tree(hwnd, child.pid)
        session.record(stage, hwnd=hwnd, style=hex(api.style(hwnd, -16)), ex=hex(api.style(hwnd, -20)),
                       timing=session.prop(hwnd, 'Macdows.WindowStyler.AttachTiming.v1'),
                       adapter=session.prop(hwnd, 'Macdows.WindowStyler.Adapter.v1'), ids=ids, nodes=nodes)
        return ids

    check(idle(int(child._handle), 6000) == 0, 'startup')
    time.sleep(.45)
    main = find()
    initial = record('main', main)
    check(initial[:4] == [0xefa0, 0xefa1, 0xefa2, 0xefa3], 'title not attached')
    # Sample menu IDs from the installed 7zFM resource. Never confirm a dialog.
    # The SDK editor uses Add Transform (203) with its own cancellation policy.
    for cmd in ([203] if picker else [900] if nested else [603, 736, 900, 961]):
        check(api.post(main, 0x111, cmd, None), 'menu command')
        time.sleep(1.1 if picker else .6)
        popup = find(main)
        check(not enabled(main), 'expected modal dialog')
        ids = record(str(cmd), popup)
        check(api.send(popup, 0x31a, None, None, 2, 2500, ct.byref(P())), 'theme')
        check(record('theme-'+str(cmd), popup) == ids, 'lost title')
        check(ids and ids[0] == 0xefa0 and session.prop(popup, 'Macdows.WindowStyler.Adapter.v1') == 301
              and session.prop(popup, 'Macdows.WindowStyler.AttachTiming.v1') == 1, 'missing owned title')
        if picker:
            tree_picker(session, child, main, popup)
        if nested:
            browse(session, child, main, popup, find, record)
        if not picker:
            close_red(popup)
        check(not visible(popup) and enabled(main) and record('return-'+str(cmd), main) == initial, 'parent')
    session.stop()
    check(record('restored', main) == initial[4:], 'menu restoration')
    check(api.post(main, 0x10, None, None) and child.wait(timeout=6) == 0, 'exit')


def main(binary, dest, app, nested=False, picker=False):
    if picker:
        import hashlib
        check(hashlib.sha256(app.read_bytes()).hexdigest() ==
              '1688fe4698c45680851f5d90aff71fffdccb19c1b283a8c10cbc729c8efca7d8', 'sample changed')
    if nested:
        import hashlib
        check(hashlib.sha256(app.read_bytes()).hexdigest() ==
              'ebc4f14a05deb7443a2ca3c8c379b6ae1b0f1a3fe193e00f51e10da6bb3adf3a', 'sample changed')
    buf = ct.create_unicode_buffer(160)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    session = sheet.Startup(api, dest, binary)
    with tempfile.TemporaryDirectory() as tmp:
        try:
            session.start()
            child = subprocess.Popen([app] if picker else [app, tmp], cwd=tmp)
            try:
                exercise(session, child, nested, picker)
            finally:
                if child.poll() is None:
                    child.terminate()
                    child.wait(timeout=4)
        finally:
            session.stop()


if __name__ == '__main__':
    nested = sys.argv[-1] == '--browse'
    picker = sys.argv[-1] == '--treepicker'
    args = sys.argv[1:-1] if nested or picker else sys.argv[1:]
    main(*(Path(arg).resolve(strict=True) for arg in args), nested=nested, picker=picker)
