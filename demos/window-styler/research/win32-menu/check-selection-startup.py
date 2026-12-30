"""Check the installed selector and its property sheet on a private desktop with an offline fixture."""
import ctypes as ct
from ctypes import wintypes as wt
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'win32-mdi'))
api = importlib.import_module('observe-document')
from startup_menu import Startup
measure = importlib.import_module('check-certificate-pages')

P, I, U, W = api.P, api.I, api.U, api.W
bind, check = api.bind, api.check
get_item = bind('GetDlgItem', P, P, I)
visible = bind('IsWindowVisible', I, P)
enabled = bind('IsWindowEnabled', I, P)
menu_id = bind('GetMenuItemID', U, P, I)
owner = bind('GetWindow', P, P, U)
hook_type = ct.WINFUNCTYPE(None, P, U, P, I, I, U, U)


def main(binary, folder, builder, detach):
    buf = ct.create_unicode_buffer(160)
    desktop = bind('GetThreadDesktop', P, U)(bind('GetCurrentThreadId', U, dll=api.kernel)())
    check(bind('GetUserObjectInformationW', I, P, I, W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')
    bind('SetProcessDpiAwarenessContext', I, P)(-4)
    folder.mkdir()
    book = folder / 'fixture.pbk'
    subprocess.run([builder], cwd=folder, check=True, timeout=10)
    original = book.read_bytes()
    session = Startup(api, folder, binary)
    try:
        session.start()
        app = Path(os.environ['WINDIR']) / 'System32/rasphone.exe'
        start = time.monotonic()
        child = subprocess.Popen([app, '-f', book], cwd=folder)
        message = wt.MSG()
        root = None

        @hook_type
        def event(hook, code, h, obj, index, thread, tick):
            nonlocal root
            if not h or obj or index or owner(h, 4) or not get_item(h, 1457):
                return
            root = h
            api.user.PostQuitMessage(0)

        handle = bind('SetWinEventHook', P, U, U, P, hook_type, U, U, U)(0x8002, 0x8002, None, event, child.pid, 0, 0)
        check(handle, 'show hook')
        try:
            bind('WaitForInputIdle', U, P, U)(int(child._handle), 4000)
            time.sleep(0.4)
            h = None
            while h := api.find(None, h, '#32770', None):
                pid = U()
                if not api.owner(h, ct.byref(pid)) or pid.value != child.pid:
                    continue
                session.record('startup', shown=bool(visible(h)), selector=bool(get_item(h, 1457)),
                               adapter=session.prop(h, 'Macdows.WindowStyler.Adapter.v1'),
                               timing=session.prop(h, 'Macdows.WindowStyler.AttachTiming.v1'))
                if visible(h) and get_item(h, 1457):
                    root = h
            timer = bind('SetTimer', P, P, P, U, P)(None, None, 6500, None)
            check(timer, 'deadline')
            while not root and api.user.GetMessageW(ct.byref(message), None, 0, 0) > 0:
                if message.message == 0x113 and message.wParam == timer:
                    break
                api.user.DispatchMessageW(ct.byref(message))
            bind('KillTimer', I, P, P)(None, timer)
        finally:
            bind('UnhookWinEvent', I, P)(handle)
        session.record('transition', elapsed=round(time.monotonic()-start, 2), shown=bool(root), exit=child.poll())
        check(root and visible(root), 'selector not shown')
        api.validate(root, child.pid)
        ids = (1456, 1457, 1449, 1460, 1459, 1455)

        def controls():
            return [(get_item(root, i), bool(enabled(get_item(root, i)))) for i in ids]

        before = controls()

        def send(h, msg, w=0, l=0):
            api.validate(h, child.pid)
            result = P()
            check(api.send(h, msg, w, l, 2, 2000, ct.byref(result)), 'control timeout')
            return result.value or 0

        def text(h):
            buf = ct.create_unicode_buffer(128)
            send(h, 13, len(buf), ct.addressof(buf))
            return buf.value

        def red(h, bar):
            for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                              (0x212, 0, 0), (0x111, 0xefa0, 0)]:
                check(api.post(h, msg, w, l), 'queue red lamp')
            time.sleep(.55)

        def title(h, stage):
            api.validate(h, child.pid)
            bar = api.menu(h)
            lamps = [menu_id(bar, i) for i in range(api.count(bar))]
            adapter = session.prop(h, 'Macdows.WindowStyler.Adapter.v1')
            timing = session.prop(h, 'Macdows.WindowStyler.AttachTiming.v1')
            edge, cell = wt.POINT(), wt.RECT()
            left = bool(bar and measure.to_screen(h, ct.byref(edge)) and
                        measure.menu_rect(h, bar, 0, ct.byref(cell)) and cell.left == edge.x and cell.right > cell.left)
            session.record(stage, lamps=lamps, adapter=adapter, timing=timing, left=left)
            check(adapter == 301 and timing == 1 and lamps == [0xefa0, 0xefa3] and left
                  and api.style(h, -16) & 0xc00000 == 0x800000, 'single leading close required')
            return bar

        check(all(h for h, _ in before), 'selector body')
        menu = title(root, 'selector')
        send(root, 0x31a)
        check(menu == api.menu(root) and before == controls(), 'controls changed on refresh')
        combo = get_item(root, 1457)
        check(send(combo, 0x146) == 1 and text(combo) == 'Offline', 'isolated selection required')
        buttons = {text(h).replace('&', '').rstrip('.…').split('(')[0].strip(): h for h, active in before[2:] if active}
        key = buttons.get('属性') or buttons.get('Properties')
        check(key and api.post(key, 0xf5, None, None), 'properties button missing: ' + str(list(buttons)))
        time.sleep(.65)
        popup = None
        while popup := api.find(None, popup, '#32770', None):
            if visible(popup) and owner(popup, 4) == root:
                break
        check(popup and not enabled(root) and enabled(popup), 'properties window')
        bar = title(popup, 'properties')
        tabs = api.find(popup, None, 'SysTabControl32', None)
        count = send(tabs, 0x1304)
        first = send(popup, 0x476)
        check(count > 1 and visible(first), 'property tabs')
        send(tabs, 0x1330, 1)
        options = send(popup, 0x476)
        settings = get_item(options, 1419)
        check(visible(settings) and enabled(settings) and 'PPP' in text(settings), 'settings button')
        check(api.post(settings, 0xf5, None, None), 'open settings')
        time.sleep(.45)
        nested = None
        while nested := api.find(None, nested, '#32770', None):
            if visible(nested) and owner(nested, 4) == popup:
                break
        check(nested and not enabled(popup) and not enabled(root), 'nested modal ownership')
        settings_bar = title(nested, 'nested')
        send(nested, 0x31a)
        check(settings_bar == title(nested, 'nested-theme'), 'nested title replaced')
        if detach:
            session.stop()
            for h in (nested, popup, root):
                check(not api.menu(h) and api.style(h, -16) & 0xc00000 == 0xc00000
                      and not session.prop(h, 'Macdows.WindowStyler.Adapter.v1'), 'caption handback')
            check(enabled(nested) and not enabled(popup) and not enabled(root), 'modal state on handback')
            session.record('detached', captions=3, blocked=2)
            for h, parent in ((nested, popup), (popup, root)):
                cancel = get_item(h, 2)
                api.validate(cancel, child.pid)
                check(enabled(cancel) and visible(cancel) and api.post(cancel, 0xf5, None, None), 'cancel')
                time.sleep(.45)
                check(not visible(h) and enabled(parent), 'modal return after handback')
                if parent == popup:
                    check(send(popup, 0x476) == options and not enabled(root), 'property page on return')
            check(controls() == before and text(combo) == 'Offline', 'selection on return')
            session.record('original-cancel', returned=2, unchanged=True)
        else:
            red(nested, settings_bar)
            check(not visible(nested) and enabled(popup) and not enabled(root) and
                  send(popup, 0x476) == options and api.menu(popup) == bar, 'nested return')
            send(tabs, 0x1330, count-1)
            send(popup, 0x31a)
            page = send(popup, 0x476)
            check(page != first and visible(page) and send(tabs, 0x130b) == count-1 and
                  bar == title(popup, 'page-theme'), 'property tab or caption lost')
            red(popup, bar)
            check(not visible(popup) and enabled(root) and menu == api.menu(root) and before == controls()
                  and text(combo) == 'Offline', 'return to selection')
            session.record('returned', pages=count, controls=len(before), sameMenu=True)
            session.stop()
        check(not api.menu(root) and api.style(root, -16) & 0xc00000 == 0xc00000 and before == controls(), 'restore')
        session.record('restored', theme=True, unchanged=True)
        api.post(root, 0x10, None, None)
        status = child.wait(timeout=6)
        session.record('closed', exit=status, fileUnchanged=book.read_bytes() == original)
        check(status == 0 and book.read_bytes() == original, 'selector exit or changed fixture')
    finally:
        session.stop()


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path, help='Release directory containing ControllerTestHost')
    parser.add_argument('folder', type=Path, help='New directory for the private sample and results')
    parser.add_argument('builder', type=Path, help='OfflineSelection.exe built with cl /EHsc OfflineSelection.cpp')
    parser.add_argument('--detach', action='store_true', help='Hand back all three windows before cancelling')
    args = parser.parse_args()
    main(args.binary.resolve(), args.folder.resolve(), args.builder.resolve(), args.detach)
