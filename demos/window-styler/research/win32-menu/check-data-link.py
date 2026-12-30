"""Check the installed OLE DB property sheet on an inactive test desktop, using an empty file."""
import ctypes as ct
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'win32-mdi'))
import rebar_document as native

api = native.api
check = api.check
P, I, U = api.P, api.I, api.U
get = api.bind('GetWindow', P, P, U)
enabled = api.bind('IsWindowEnabled', I, P)



def main(binary, root):
    name = ct.create_unicode_buffer(256)
    tid = api.bind('GetCurrentThreadId', U, dll=api.kernel)()
    desktop = api.bind('GetThreadDesktop', P, U)(tid)
    check(api.bind('GetUserObjectInformationW', I, P, I, api.W, U, P)(
        desktop, 2, name, ct.sizeof(name), None) and
        name.value.startswith('WindowChanger-StartupTest-Capture-'), 'isolated desktop required')
    blank = root / 'blank.udl'
    blank.touch(exist_ok=False)
    library = Path(os.environ['CommonProgramFiles']) / 'System/OLE DB/oledb32.dll'
    host = Path(os.environ['SystemRoot']) / 'System32/rundll32.exe'
    controller = native.Startup(api, root, binary)
    controller.start()
    child = subprocess.Popen(f'"{host}" "{library}",OpenDSLFile {blank}', cwd=root)

    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, child.pid)
        result = P()
        check(api.send(hwnd, msg, w, l, 2, 1800, ct.byref(result)), 'message timeout')
        return result.value or 0

    def dialog(owner=None):
        hwnd = None
        while hwnd := api.find(None, hwnd, '#32770', None):
            pid = U()
            api.owner(hwnd, ct.byref(pid))
            if pid.value == child.pid and native.visible(hwnd) and get(hwnd, 4) == owner:
                return hwnd

    def title(hwnd, active=True):
        api.validate(hwnd, child.pid)
        adapter = native.prop(hwnd, 'Macdows.WindowStyler.Adapter.v1')
        bar = api.menu(hwnd)
        print('dialog', hwnd, 'adapter', adapter, 'menu', bar, 'enabled', enabled(hwnd), flush=True)
        if active:
            check(adapter == 301 and api.count(bar) >= 2 and
                  api.bind('GetMenuItemID', U, P, I)(bar, 0) == 0xefa0, 'leading close lamp missing')
        else:
            check(not adapter and not bar and api.style(hwnd, -16) & 0xc00000 == 0xc00000, 'restore')

    try:
        check(native.wait(int(child._handle), 4500) == 0, 'startup')
        time.sleep(1)
        launcher = api.find(None, None, 'RunDLL', None)
        api.validate(launcher, child.pid)
        frame = dialog(launcher)
        title(frame)
        tabs = api.find(frame, None, 'SysTabControl32', None)
        check(send(tabs, 0x1304) == 4 and send(tabs, 0x130b) == 1, 'unexpected pages')
        for index in (3, 1):
            check(send(frame, 0x465, index), 'PSM_SETCURSEL')
            time.sleep(.18)
            page = send(frame, 0x476)
            check(send(tabs, 0x130b) == index and native.visible(page), 'page not active')
            print(index, [(n['role'], n['id']) for n in api.document_tree(page, child.pid)])
            title(frame)
            if index == 3:
                listing = api.find(page, None, 'SysListView32', None)
                edit = api.find(page, None, 'Button', None)
                check(send(listing, 0x1004) > 0 and send(edit, 0x87) & 0x2000, 'property list')
                send(listing, 0x100, 0x24, 1)
                send(listing, 0x101, 0x24, 0xc0000001)
                check(send(listing, 0x1032) == 1 and enabled(edit), 'property selection')
                check(api.post(edit, 0xf5, None, None), 'edit')
                time.sleep(.45)
                popup = dialog(frame)
                check(popup and not enabled(frame), 'modal editor missing')
                print('editor', [(n['role'], n['id']) for n in api.document_tree(popup, child.pid)], flush=True)
                title(popup)
                check(api.post(popup, 0x10, 0, 0), 'dismiss editor')
                time.sleep(.25)
                check(not dialog(frame) and enabled(frame), 'return to properties')
                title(frame)
        controller.stop()
        title(frame, False)
        check(api.post(frame, 0x10, 0, 0) and child.wait(timeout=4) == 0, 'close')
        check(not blank.stat().st_size, 'unexpected write')
    finally:
        controller.stop()
        if child.poll() is None:
            child.terminate()


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:]))
