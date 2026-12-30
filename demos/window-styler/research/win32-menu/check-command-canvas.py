"""Check command panes and a native caption using only the installed wallpaper."""
import ctypes as ct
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
info = bind('GetClassLongPtrW', P, P, I)
visible = bind('IsWindowVisible', I, P)
diag = bind('RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Diagnostics.v1')


def observe(binary, dest, stock):
    desktop = ct.create_unicode_buffer(256)
    thread = bind('GetCurrentThreadId', U, dll=api.kernel)()
    desk = bind('GetThreadDesktop', P, U)(thread)
    check(bind('GetUserObjectInformationW', I, P, I, W, U, P)(desk, 2, desktop, ct.sizeof(desktop), None)
          and desktop.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')
    windows = Path(os.environ['windir'])
    viewer = Path(os.environ['ProgramFiles']) / 'Windows Photo Viewer/PhotoViewer.dll'
    sample = windows / 'Web/Wallpaper/Windows/img0.jpg'
    check(sample.is_file() and viewer.is_file(), 'system sample unavailable')
    app = windows / 'System32/rundll32.exe'
    test = Startup(api, dest, binary)
    child = None
    frame = None

    def send(message, w=0, l=0):
        api.validate(frame, child.pid)
        result = P()
        check(api.send(frame, message, w, l, 2, 3000, ct.byref(result)), 'window response')
        return result.value or 0

    def record(stage):
        tid = api.validate(frame, child.pid)
        tree = api.document_tree(frame, child.pid)
        nodes = []

        def scan(hwnd):
            node = tree[len(nodes)]
            nodes.append(hwnd)
            node.update(hwnd=hwnd, flags=hex(info(hwnd, -26) or 0), extra=info(hwnd, -18) or 0,
                        mod=info(hwnd, -16) == info(frame, -16), thread=api.owner(hwnd, None) == tid)
            item = None
            while item := api.find(hwnd, item, None, None):
                scan(item)

        scan(frame)
        prop = lambda key: test.prop(frame, 'Macdows.WindowStyler.' + key + '.v1')
        adapter = prop('Adapter')
        bar = api.menu(frame)
        cells = []
        for i in range(api.count(bar)):
            item = api.Item(ct.sizeof(api.Item), 0x1a7)
            check(api.read(bar, i, True, ct.byref(item)), 'menu cell')
            cells.append(item.id)
        lease = prop('OwnerLease')
        test.record(stage, adapter=adapter, lease=lease, style=tree[0]['style'], cells=cells, tree=tree)
        if not stock and stage != 'restored':
            check(adapter == 301 and lease and prop('AttachTiming') == 1 and prop('Startup.Synchronous'), 'startup')
            check(cells == list(range(0xefa0, 0xefa4)) and api.style(frame, -16) & 0xc00000 == 0x800000,
                  'native leading lamps')
            check(send(diag, 9) and send(diag, 10) and not send(diag, 12) and not send(diag, 15), 'retired keys')
        else:
            check(not lease and not adapter and not bar and api.style(frame, -16) & 0xc00000 == 0xc00000,
                  'original caption')
        return lease, [(n['hwnd'], n['parent'], n['role'], n['id'], n['style'], n['exStyle']) for n in tree[1:]]

    try:
        if not stock:
            test.start()
        child = subprocess.Popen(f'"{app}" "{viewer}",ImageView_Fullscreen {sample}', executable=app)
        deadline = time.monotonic() + 6
        while child.poll() is None and time.monotonic() < deadline:
            frame = api.find(None, None, 'Photo_Lightweight_Viewer', None)
            if frame and visible(frame):
                break
            time.sleep(.1)
        api.validate(frame, child.pid)
        time.sleep(.6)
        initial = record('initial')
        if not stock:
            send(0x31a)
            send(0)
            check(record('theme') == initial, 'theme changed the business controls')
            test.stop()
            check(record('restored')[1] == initial[1], 'body changed on detach')
    finally:
        test.stop()
        if child and child.poll() is None and frame and visible(frame):
            api.validate(frame, child.pid)
            check(api.post(frame, 0x10, None, None), 'close')
            check(child.wait(timeout=5) == 0, 'exit')


if __name__ == '__main__':
    check(len(sys.argv) == 4 and sys.argv[3] in ('--stock', '--adapted'), 'binary destination mode')
    observe(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3] == '--stock')
