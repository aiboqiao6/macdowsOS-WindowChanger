"""Inspect AutoHotkey v2 UX forms on an isolated desktop. Never confirm or install."""
import ctypes as ct
import importlib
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
info = bind('GetClassLongPtrW', P, P, I)
diag = bind('RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Diagnostics.v1')


def observe(test, kit, role, stock):
    exe = kit / 'AutoHotkey64.exe'
    source = kit / 'UX' / ('ui-' + role + '.ahk')
    frame = None
    child = subprocess.Popen([exe, '/ErrorStdOut', source], cwd=source.parent)

    def send(message, w=0):
        api.validate(frame, child.pid)
        result = P()
        check(api.send(frame, message, w, 0, 2, 3000, ct.byref(result)), 'window response')
        return result.value or 0

    def record(stage):
        tree = api.document_tree(frame, child.pid)
        handles = []

        def scan(hwnd):
            handles.append(hwnd)
            item = None
            while item := api.find(hwnd, item, None, None):
                scan(item)

        scan(frame)
        check(len(handles) == len(tree) and len(tree) > 1, 'control tree')
        bar = api.menu(frame)
        cells = []
        for i in range(api.count(bar)):
            item = api.Item(ct.sizeof(api.Item), 0x1a7)
            check(api.read(bar, i, True, ct.byref(item)), 'menu cell')
            cells.append(item.id)
        prop = lambda key: test.prop(frame, 'Macdows.WindowStyler.' + key + '.v1')
        lease = prop('OwnerLease')
        test.record(stage, role=role, adapter=prop('Adapter'), lease=lease, cells=cells,
                    flags=info(frame, -26), extra=info(frame, -18), handles=handles, tree=tree)
        if stock or stage == 'restored':
            check(not lease and not prop('Adapter') and not bar and api.style(frame, -16) & 0xc00000 == 0xc00000,
                  role + ' original caption')
        else:
            check(prop('Adapter') == 301 and lease and prop('AttachTiming') == 1 and prop('Startup.Synchronous'),
                  role + ' startup')
            expected = [0xefa0, 0xefa3] if role == 'setup' else [0xefa0, 0xefa1, 0xefa3]
            check(cells == expected and api.style(frame, -16) & 0xc00000 == 0x800000, role + ' original layout')
            check(send(diag, 9) and send(diag, 10) and not send(diag, 12) and not send(diag, 15), 'original keys')
        return lease, handles, [(n['parent'], n['role'], n['id'], n['style'], n['exStyle']) for n in tree[1:]]

    try:
        deadline = time.monotonic() + 6
        while child.poll() is None and time.monotonic() < deadline:
            frame = api.find(None, None, 'AutoHotkeyGUI', None)
            if frame and visible(frame):
                break
            time.sleep(.1)
        api.validate(frame, child.pid)
        time.sleep(.35)
        first = record('initial')
        if not stock:
            send(0x31a)
            send(0)
            check(record('theme') == first, role + ' body on refresh')
            test.stop()
            check(record('restored')[1:] == first[1:], role + ' body on detach')
        print(role, 'controls', len(first[1])-1, 'PASS', flush=True)
    finally:
        test.stop()
        if child.poll() is None and frame and visible(frame):
            api.validate(frame, child.pid)
            check(api.post(frame, 0x10, None, None), 'close')
            check(child.wait(timeout=5) == 0, 'exit')


if __name__ == '__main__':
    desktop = ct.create_unicode_buffer(256)
    thread = bind('GetCurrentThreadId', U, dll=api.kernel)()
    desk = bind('GetThreadDesktop', P, U)(thread)
    check(bind('GetUserObjectInformationW', I, P, I, W, U, P)(desk, 2, desktop, ct.sizeof(desktop), None)
          and desktop.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')
    binary, kit, dest = map(Path, sys.argv[1:4])
    check(sys.argv[4] in ('--stock', '--adapted'), 'mode')
    for role in (sys.argv[5:] or ['setup', 'editor', 'launcherconfig']):
        check(role in ('setup', 'editor', 'launcherconfig', 'newscript', 'dash'), 'UX role')
        folder = dest / role
        folder.mkdir()
        test = Startup(api, folder, binary)
        if sys.argv[4] == '--adapted':
            test.start()
        observe(test, kit, role, sys.argv[4] == '--stock')

