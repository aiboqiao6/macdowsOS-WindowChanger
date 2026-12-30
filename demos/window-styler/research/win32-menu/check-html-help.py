"""Exercise HTML Help on the private desktop using a local Windows manual."""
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
visible = bind('IsWindowVisible', I, P)


def private_desktop():
    name = ct.create_unicode_buffer(256)
    desk = bind('GetThreadDesktop', P, U)(bind('GetCurrentThreadId', U, dll=api.kernel)())
    check(bind('GetUserObjectInformationW', I, P, I, W, U, P)(desk, 2, name, ct.sizeof(name), None)
          and name.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')



def help_caller():
    import tkinter as tk
    root = tk.Tk()
    root.title('Help caller')
    manual = Path(os.environ['windir']) / 'Help/mui/0804/odbcinst.chm'
    library = ct.WinDLL(str(Path(os.environ['windir']) / 'System32/hhctrl.ocx'))
    show_help = bind('HtmlHelpW', P, P, W, U, P, dll=library)
    parent = bind('GetAncestor', P, P, U)

    def open_help(*_):
        window = show_help(parent(root.winfo_id(), 2), str(manual), 0, None)
        check(window, 'help control unavailable')

    tk.Button(root, text='Help', command=open_help).pack()
    root.bind('<F1>', open_help)
    # Let Tk finish wrapping the client in its native top-level first.
    import threading

    def request():
        if sys.stdin.readline().strip() == 'reopen':
            root.after(0, open_help)

    threading.Thread(target=request, daemon=True).start()
    root.after(250, open_help)
    root.mainloop()


def observe(binary, dest, mode):
    wow = mode == 'Win32'
    windows = Path(os.environ['windir'])
    app = windows / ('SysWOW64/hh.exe' if wow else 'hh.exe')
    manual = windows / 'Help/mui/0804/mmc.CHM'
    test = Startup(api, dest, binary)
    diag = bind('RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Diagnostics.v1')
    menu_id = bind('GetMenuItemID', U, P, I)

    def send(message, w=0, l=0):
        api.validate(root, child.pid)
        result = P()
        check(api.send(root, message, w, l, 2, 3000, ct.byref(result)), 'unresponsive viewer')
        return result.value or 0

    def green(*, refresh=False):
        send(0x211)
        send(0x11f, 0x8000efa2, bar)
        send(0x11f, 0xffff0000)
        send(0x212)
        if refresh:
            send(0x31a)  # WM_THEMECHANGED before the pending command arrives
        send(0x111, 0xefa2)

    def record(stage):
        api.validate(root, child.pid)
        props = {k: test.prop(root, 'Macdows.WindowStyler.' + k + '.v1')
                 for k in ['Adapter', 'AttachTiming', 'Startup.Synchronous', 'OwnerLease']}
        menu = api.menu(root)
        ids = [menu_id(menu, i) for i in range(api.count(menu))]
        if props['Adapter']:
            props.update({key: send(diag, index) for index, key in
                          [(9, 'width'), (10, 'height'), (12, 'originalVisible'), (15, 'originalEnabled')]})
        test.record(stage, ids=ids, props=props, tree=api.document_tree(root, child.pid))
        if stage == 'restored':
            check(not menu and not props['OwnerLease'] and not props['Adapter'] and
                  (api.style(root, -16) & 0xc00000) == 0xc00000, 'original frame')
            return
        check(menu and menu == bar and ids == [0xefa0, 0xefa1, 0xefa2, 0xefa3], 'three lamps and title')
        check(props['Adapter'] == 301 and props['AttachTiming'] == 1 and props['Startup.Synchronous']
              and props['width'] and props['height'] and not props['originalVisible']
              and not props['originalEnabled'], 'first-show handoff')

    def navigation():
        api.validate(toolbar, child.pid)
        # htmlhelp.h IDTB_EXPAND / IDTB_CONTRACT. Ignore the hidden twin.
        def query(msg, command):
            result = P()
            check(api.send(toolbar, msg, command, None, 2, 2000, ct.byref(result)), 'toolbar')
            return I(result.value or 0).value

        active = [cmd for cmd in (200, 201) if query(0x419, cmd) >= 0 and not query(0x40c, cmd)]
        test.record('toolbar', active=active)
        check(len(active) == 1, 'expected one visible navigation command')
        send(0x111, active[0], toolbar)
        time.sleep(.35)

    try:
        test.start()
        if mode == 'owned':
            child = subprocess.Popen([sys.executable, __file__, '--caller'], stdin=subprocess.PIPE)
            time.sleep(1.6)
            caller = api.find(None, None, 'TkTopLevel', None)
            api.validate(caller, child.pid)
            prop = lambda h: test.prop(h, 'Macdows.WindowStyler.OwnerLease.v1')
            parent_lease = prop(caller)
            owner = bind('GetWindow', P, P, U)
            test.record('caller', hwnd=caller, lease=parent_lease)
            for turn in range(2):
                root = api.find(None, None, 'HH Parent', None)
                api.validate(root, child.pid)
                bar = api.menu(root)
                path = []
                h = owner(root, 4)
                while h and len(path) < 8:
                    api.validate(h, child.pid)
                    cls = ct.create_unicode_buffer(256)
                    bind('GetClassNameW', I, P, W, I)(h, cls, len(cls))
                    path.append([h, cls.value, visible(h)])
                    h = owner(h, 4)
                test.record('relationship', path=path, caller=caller, visible=visible(caller))
                record('opened' if not turn else 'reopened')
                check(path and path[0][0] == caller and parent_lease and prop(root) and prop(root) != parent_lease, 'help owner')
                if not turn:
                    send(0x211)
                    send(0x11f, 0x8000efa0, bar)
                    send(0x11f, 0xffff0000)
                    send(0x212)
                    send(0x111, 0xefa0)
                    time.sleep(.4)
                    check(not visible(root) and visible(caller) and prop(caller) == parent_lease, 'red closed only help')
                    child.stdin.write(b'reopen\n')
                    child.stdin.flush()
                    time.sleep(.8)
            test.stop()
            record('restored')
            check(not prop(caller) and visible(caller), 'parent restored')
            check(api.post(root, 0x10, None, None), 'dismiss help')
            time.sleep(.25)
            check(api.post(caller, 0x10, None, None) and child.wait(timeout=4) == 0, 'caller exit')
            test.record('verified', owned=True, reopened=True, restored=True)
            return
        child = subprocess.Popen([app, manual])
        time.sleep(1.6)
        root = api.find(None, None, 'HH Parent', None)
        api.validate(root, child.pid)
        bar = api.menu(root)
        record('initial')
        toolbar = api.find(root, None, 'ToolbarWindow32', None)
        def expanded():
            split = api.find(root, None, 'HH SizeBar', None)
            if split:
                api.validate(split, child.pid)
            return bool(split and visible(split))

        initial = expanded()
        navigation()
        record('navigation-toggle')
        changed = expanded()
        navigation()
        check(changed != initial and expanded() == initial, 'navigation round trip')
        check(not api.zoomed(root), 'initial normal state')
        green(refresh=True)
        check(not api.zoomed(root), 'stale green after theme change')
        record('theme-cancelled-green')
        green()
        send(0x31a)
        record('zoom-theme')
        check(api.zoomed(root), 'maximize')
        green()
        check(not api.zoomed(root), 'restore')
        test.stop()
        record('restored')
        check(visible(toolbar) and expanded() == initial, 'toolbar and panes')
        check(api.post(root, 0x10, None, None), 'close help')
        check(child.wait(timeout=4) == 0, 'viewer exit')
        test.record('verified', navigation=[initial, changed, initial], zoom=True, restored=True)
    finally:
        test.stop()


if __name__ == '__main__':
    private_desktop()
    if sys.argv[1:] == ['--caller']:
        help_caller()
    else:
        check(len(sys.argv) == 4 and sys.argv[3] in ('x64', 'Win32', 'owned'), 'binary output mode')
        observe(*(Path(p).resolve(strict=True) for p in sys.argv[1:3]), sys.argv[3])
