"""Observe a fixed registered dialog and its startup notice, without reading any field."""
import ctypes as ct
import hashlib
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'win32-mdi'))
api = importlib.import_module('observe-document')
from startup_menu import Startup

P, U, I, W = api.P, api.U, api.I, api.W
bind, check = api.bind, api.check
visible = bind('IsWindowVisible', I, P)
extra = bind('GetClassLongW', U, P, I)
owner = bind('GetWindow', P, P, U)


def observe(binary, dest, stock):
    name = ct.create_unicode_buffer(256)
    desk = bind('GetThreadDesktop', P, U)(bind('GetCurrentThreadId', U, dll=api.kernel)())
    check(bind('GetUserObjectInformationW', I, P, I, W, U, P)(desk, 2, name, ct.sizeof(name), None)
          and name.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')
    app = Path(os.environ['windir']) / 'System32/dialer.exe'
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          '6cea454934cbe8560781f5c301b952e9655d2b99de6d0ab82bbaf7a0adffe610', 'unexpected sample')
    test = Startup(api, dest, binary)

    def row(hwnd):
        bar = api.menu(hwnd)
        items = []
        for i in range(api.count(bar)):
            item = api.Item(ct.sizeof(api.Item), 0x1a7)
            check(api.read(bar, i, True, ct.byref(item)), 'menu item')
            items.append([item.submenu, item.id, item.type, item.state, item.bitmap])
        return items

    diag = bind('RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Diagnostics.v1')

    def send(hwnd, message, param=0):
        api.validate(hwnd, child.pid)
        result = P()
        check(api.send(hwnd, message, param, None, 2, 2500, ct.byref(result)), 'unresponsive window')
        return result.value or 0

    def record(frame, stage):
        api.validate(frame, child.pid)
        items = row(frame)
        props = {k: test.prop(frame, 'Macdows.WindowStyler.' + k + '.v1')
                 for k in ['Adapter', 'AttachTiming', 'Startup.Synchronous', 'OwnerLease']}
        tree = api.document_tree(frame, child.pid)
        if props['Adapter']:
            props.update({key: send(frame, diag, index) for index, key in
                          [(9, 'width'), (10, 'height'), (12, 'originalVisible'), (15, 'originalEnabled')]})
        test.record(stage, style=hex(api.style(frame, -16)), ex=hex(api.style(frame, -20)),
                    extra=extra(frame, -18), registration=extra(frame, -26), items=items, props=props, tree=tree)
        return items, props, tree

    try:
        if not stock:
            test.start()
        child = subprocess.Popen([app])
        time.sleep(2)
        root = api.find(None, None, 'DialerClass', None)
        api.validate(root, child.pid)
        initial = record(root, 'initial')
        popup = notice = None
        while popup := api.find(None, popup, '#32770', None):
            if visible(popup) and owner(popup, 4) == root:
                api.validate(popup, child.pid)
                notice = record(popup, 'notice')
                check([x['id'] for x in notice[2] if x['role'] == 'Button'] == [2], 'unexpected prompt')
                check(api.post(popup, 0x10, None, None), 'dismiss startup notice')
                time.sleep(.35)
                break
        check(notice and child.poll() is None and visible(root), 'startup notice or owner missing')
        send(root, 0x31a)  # WM_THEMECHANGED
        current = record(root, 'after-theme')
        test.stop()
        restored = record(root, 'restored')
        check(api.post(root, 0x112, 0xf060, None), 'system close')
        if not stock:
            for items, props, _ in (initial, current, notice):
                check(props['Adapter'] == 301 and props['AttachTiming'] == 1 and
                      props['Startup.Synchronous'] and props['width'] and props['height'] and
                      not props['originalVisible'] and not props['originalEnabled'], 'system controls')
            check([i[1] for i in notice[0]] == [0xefa0, 0xefa3], 'single close')
            check(initial[1]['OwnerLease'] == current[1]['OwnerLease'] and
                  initial[1]['OwnerLease'] != notice[1]['OwnerLease'], 'modal handoff')
            menu, props, body = restored
            check(not props['Adapter'] and not props['OwnerLease'] and len(menu) == 4, 'restoration')
            for items, _, tree in (initial, current):
                check([i[1] for i in items[:3]] == [0xefa0, 0xefa1, 0xefa3], 'fixed two-lamp row')
                business = [i.copy() for i in items[3:]]
                business[0][2] &= ~0x40
                check(business == menu, 'original popup handles and order')
            check(current[2][0]['rect'] == body[0]['rect'] and len(current[2]) == len(body), 'outer frame')
            shifts = set()
            for a, b in zip(current[2][1:], body[1:]):
                check(all(a[k] == b[k] for k in ('parent', 'id', 'role', 'style', 'exStyle')), 'client state')
                shifts.add(tuple(i-j for i, j in zip(a['rect'], b['rect'])))
            check(len(shifts) == 1, 'client alignment')
            dx, dy, right, bottom = next(iter(shifts))
            check(dx == right and dy == bottom, 'control dimensions')
            test.record('verified', popups=len(menu), descendants=len(body)-1, originDelta=[dx,dy])
        try:
            code = child.wait(timeout=3)
            test.record('exit', code=code)
            check(code == 0, 'window exit')
        except subprocess.TimeoutExpired:
            test.record('close-pending', rootAlive=bool(bind('IsWindow', I, P)(root)),
                        visible=bool(visible(root)), ownedPopup=bool(bind('GetLastActivePopup', P, P)(root) not in (None, root)))
            raise
    finally:
        test.stop()


if __name__ == '__main__':
    check(len(sys.argv) == 4 and sys.argv[3] in ('--stock', '--adapted'), 'binary output mode')
    observe(*(Path(p).resolve(strict=True) for p in sys.argv[1:3]), sys.argv[3] == '--stock')
