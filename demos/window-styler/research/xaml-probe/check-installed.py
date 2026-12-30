"""Check newly tagged windows of an installed desktop XAML host.

The packaged host can broker -w new to the process that already owns other
windows. Never run automatic discovery on that PID. Only use the single-HWND
command. The red modes close only a marked test window with one remaining tab.
"""
import ctypes as ct
import json
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import time
import uuid

common = runpy.run_path(str(Path(__file__).with_name('check-presenter.py')))
api, check, kernel, owner, find, visible = (common[k] for k in ('api', 'check', 'kernel', 'owner', 'find', 'visible'))
P, U, I, W = ct.c_void_p, ct.c_uint, ct.c_int, ct.c_wchar_p
close = api('CloseHandle', I, P, dll=kernel)
prop = api('GetPropW', P, P, W)
post = api('PostMessageW', I, P, U, P, P)
title = api('GetWindowTextW', I, P, W, I)
iconic = api('IsIconic', I, P)
show = api('ShowWindowAsync', I, P, I)
bridge = 'Windows.UI.Composition.DesktopWindowContentBridge'
adapter = 'Macdows.WindowStyler.Adapter.v1'
manager = 'Macdows.WindowStyler.Owner.v1'


def hold(name):
    event = api('OpenEventW', P, U, I, W, dll=kernel)(0x100000, False, name)
    if event:
        try:
            api('WaitForSingleObject', U, P, U, dll=kernel)(event, 35000)
        finally:
            close(event)


def identity(h):
    pid = U()
    tid = owner(h, ct.byref(pid))
    return pid.value, tid


def windows(cls):
    h = None
    while (h := find(None, h, cls, None)):
        yield h


def attached(h):
    return prop(h, manager), prop(h, adapter)


def packaged(pid, image):
    proc = api('OpenProcess', P, U, I, U, dll=kernel)(0x1000, False, pid)
    if not proc:
        return False
    try:
        path = ct.create_unicode_buffer(1024)
        capacity = U(len(path))
        if not api('QueryFullProcessImageNameW', I, P, U, W, P, dll=kernel)(proc, 0, path, ct.byref(capacity)):
            return False
        package = ct.create_unicode_buffer(256)
        size = U(len(package))
        return Path(path.value) == image and api('GetPackageFullName', I, P, P, W, dll=kernel)(
            proc, ct.byref(size), package) == 0 and package.value == image.parent.name
    finally:
        close(proc)


def wait_for(action, seconds, message):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if (result := action()):
            return result
        time.sleep(.04)
    raise RuntimeError(message)


def inspect(image, package, output, *, tabs=False, refresh=False, pair=False, red=False, fullscreen=False):
    check(image.is_file() and image.name == 'WindowsTerminal.exe' and
          image.parent.name.startswith('Microsoft.WindowsTerminal_'), 'installed package required')
    host = package / 'ControllerTestHost.exe'
    check(host.is_file(), 'missing controller test build')
    message = api('RegisterWindowMessageW', U, W)
    frontend = message('Macdows.WindowChanger.QtFrontend.v1')
    test = message('Macdows.WindowChanger.Test.v3')
    check(frontend and test, 'missing controller messages')
    run = Path(tempfile.mkdtemp(dir=output, prefix='installed-'))
    print(run, flush=True)

    def record(stage, **values):
        line = json.dumps(dict(stage=stage, **values))
        print(line, flush=True)
        with (run / 'session.jsonl').open('a', encoding='utf8') as stream:
            print(line, file=stream)

    # Only these top-level frames are candidates. Never read existing tab titles.
    cls = 'CASCADIA_HOSTING_WINDOW_CLASS'
    before = {h: (identity(h), attached(h), find(h, None, bridge, None)) for h in windows(cls)}
    token = ('IslandPeer-' if tabs and red else 'IslandCheck-') + uuid.uuid4().hex
    event = api('CreateEventW', P, P, I, I, W, dll=kernel)(None, True, False, token)
    check(event and ct.get_last_error() != 183, 'cannot allocate test signal')

    second = 'IslandPeer-' + uuid.uuid4().hex if pair else token + '-B'
    extra = None

    def tagged(h, exact=False, name=token):
        text = ct.create_unicode_buffer(512)
        return h not in before and title(h, text, len(text)) and (text.value == name if exact else name in text.value)

    def sample(name=token):
        for h in windows(cls):
            if h not in before and visible(h) and find(h, None, bridge, None) and tagged(h, exact=pair, name=name):
                return h

    frame, expected = None, None
    try:
        info = subprocess.STARTUPINFO()
        info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        info.wShowWindow = 4  # SW_SHOWNOACTIVATE
        def tab_args(name):
            return ['new-tab', '--title', name, '--suppressApplicationTitle',
                    sys.executable, '-I', '-B', Path(__file__).resolve(), '--hold', name]
        args = [image, '-w', 'new', *tab_args(token)]
        if tabs:
            extra = api('CreateEventW', P, P, I, I, W, dll=kernel)(None, True, False, second)
            check(extra and ct.get_last_error() != 183, 'cannot allocate second tab signal')
            args.extend([';', *tab_args(second)])
        launch = subprocess.Popen(args, cwd=run, startupinfo=info)
        frame = wait_for(sample, 6, 'no newly tagged installed frame')
        expected = identity(frame)
        pid, thread = expected
        # The broker may put several windows on a single dispatcher.
        # The adapter selects DesktopWindowXamlSource by the exact bridge.
        source = find(frame, None, bridge, None)
        check(thread and packaged(pid, image), 'unexpected package or window')
        check(source and identity(source) == expected and not find(frame, source, bridge, None) and
              all(peer != source for _, _, peer in before.values()), 'missing independent desktop island')
        check(not any(attached(frame)), 'sample already managed')
        record('fresh', package=image.parent.name, brokered=pid != launch.pid, pid=pid, thread=thread,
               frame=frame, source=source, existing=len(before),
               sharedThread=any(pair == expected for pair, _, _ in before.values()))

        def verify_sample():
            check(identity(frame) == expected and tagged(frame) and
                  find(frame, None, bridge, None) == source, 'test window changed')

        def check_peers():
            for h, (pair, old, peer) in before.items():
                check(identity(h) == pair and attached(h) == old and find(h, None, bridge, None) == peer,
                      'existing window or island changed')

        def inspect_controls(stage, target=frame, name=token):
            verify_sample()
            if pair:
                check(identity(target) == expected and tagged(target, exact=True, name=name),
                      'wrong installed sample')
            script = Path(__file__).with_name('external-presenter.ps1')
            with (run / 'actions.log').open('ab') as log:
                subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-MTA', '-File', script,
                                str(target), str(pid), stage, name if tabs or pair else 'single'], creationflags=subprocess.CREATE_NO_WINDOW,
                               stdout=log, stderr=subprocess.STDOUT, timeout=6, check=True)

        verify_sample()
        with (run / 'target.log').open('xb') as log:
            # --paused disables automatic management. With a test namespace
            # and no discovery scope, this controller serves manual commands only.
            proc = subprocess.Popen([host, '--background', '--paused', '--test-mode', token],
                                    cwd=package, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            ctl = observer = None

            def sync(phase):
                def ready():
                    check(observer.poll() is None, 'cached title observer stopped')
                    return ('ready=' + phase) in (run / 'cached.log').read_text(encoding='utf8', errors='replace')
                wait_for(ready, 6, 'title observer timeout')
                verify_sample()

            def advance(phase):
                verify_sample()
                observer.stdin.write((phase + chr(10)).encode())
                observer.stdin.flush()

            try:
                def controller():
                    check(proc.poll() is None, 'controller stopped')
                    return next((h for h in windows('Macdows.WindowStyler.Controller.v1')
                                 if identity(h)[0] == proc.pid), None)
                ctl = wait_for(controller, 4, 'no controller window')

                def request(msg, command, arg=None):
                    result = P()
                    check(identity(ctl)[0] == proc.pid and
                          common['send'](ctl, msg, command, arg, 2, 4500, ct.byref(result)), 'controller timeout')
                    return result.value or 0
                check(not any(request(test, code) for code in (6, 8, 11, 22)), 'automatic discovery active')
                verify_sample()
                if refresh:
                    with (run / 'cached.log').open('xb') as output_log:
                        observer = subprocess.Popen(
                            ['powershell.exe', '-NoProfile', '-NonInteractive', '-MTA', '-File',
                             Path(__file__).with_name('external-presenter.ps1'), str(frame), str(pid), 'Cache', token],
                            creationflags=subprocess.CREATE_NO_WINDOW, stdin=subprocess.PIPE,
                            stdout=output_log, stderr=subprocess.STDOUT)
                    sync('attached')
                check(request(frontend, 6, frame) == 1, 'manual apply declined')
                check(prop(frame, adapter) == 296 and request(test, 8) == 1, 'missing XAML title')
                check(prop(prop(frame, manager), 'Macdows.WindowStyler.Host.Parent.v2') == ctl, 'wrong lease')
                check_peers()
                record('attached', adapter=prop(frame, adapter), onlyTarget=True, automatic=request(test, 6),
                       attempts=request(test, 11), managed=request(test, 8))
                if fullscreen:
                    # Send F11 to the dedicated input site only, never to the active desktop.
                    # The temporary tab runs only hold(), so no user command receives input.
                    lease = attached(frame)
                    style = api('GetWindowLongW', I, P, I)
                    get = api('GetWindow', P, P, U)
                    scan = api('MapVirtualKeyW', U, U, U)(0x7a, 0)
                    def drag_child():
                        h = get(frame, 5)
                        while h:
                            if (style(h, -20) & 0x280000) == 0x280000:
                                return h
                            h = get(h, 2)
                        return None

                    def toggle(hidden):
                        verify_sample()
                        target = find(source, None, 'Windows.UI.Input.InputSite.WindowClass', None)
                        check(target and identity(target) == expected and tagged(frame, exact=True), 'wrong input site')
                        bits = (scan << 16) | 1
                        check(scan and post(target, 0x100, 0x7a, bits) and
                              post(target, 0x101, 0x7a, bits | 0xc0000000), 'F11 dispatch failed')
                        wait_for(lambda: bool(style(frame, -16) & 0x80000000) == hidden, 2, 'fullscreen transition')
                        if hidden:
                            verify_sample()
                            check(common['send'](frame, 0x31a, 0, 0, 2, 2000, ct.byref(P())), 'theme refresh timeout')
                        inspect_controls('HiddenTitle' if hidden else 'ReturnedTitle')
                        check(attached(frame) == lease and request(test, 8) == 1, 'fullscreen lost ownership')
                        check_peers()
                        record('fullscreen' if hidden else 'returned', drag=drag_child(), themeChanged=hidden,
                               style=hex(style(frame, -16) & 0xffffffff), sameLease=True, attempts=request(test, 11))

                    check(not style(frame, -16) & 0x80000000 and drag_child(), 'expected a normal title')
                    record('initial', drag=drag_child())
                    toggle(True)
                    toggle(False)
                    check(drag_child(), 'drag surface not restored')
                if pair:
                    # Both frames are ours but share a dispatcher with the existing windows.
                    # Keep the first lease alive across creation and destruction of the second.
                    first_lease = attached(frame)
                    extra = api('CreateEventW', P, P, I, I, W, dll=kernel)(None, True, False, second)
                    check(extra and ct.get_last_error() != 183, 'cannot allocate peer signal')
                    subprocess.Popen([image, '-w', 'new', *tab_args(second)], cwd=run, startupinfo=info)
                    peer = wait_for(lambda: sample(second), 6, 'no tagged peer')
                    peer_source = find(peer, None, bridge, None)
                    check(peer != frame and identity(peer) == expected and not any(attached(peer)) and
                          peer_source and identity(peer_source) == expected and peer_source != source and
                          not find(peer, peer_source, bridge, None) and
                          all(old != peer_source for _, _, old in before.values()),
                          'peer does not have an independent island on the same dispatcher')
                    verify_sample()
                    check(tagged(peer, exact=True, name=second) and request(frontend, 6, peer) == 1,
                          'peer apply failed')
                    check(prop(peer, adapter) == 296 and request(test, 8) == 2 and
                          prop(prop(peer, manager), 'Macdows.WindowStyler.Host.Parent.v2') == ctl and
                          not request(test, 11), 'peer not managed independently')
                    check_peers()
                    record('paired', frame=peer, source=peer_source, thread=identity(peer)[1],
                           managed=request(test, 8), automaticAttempts=request(test, 11))
                    inspect_controls('Paired')
                    inspect_controls('Peer', peer, second)
                    wait_for(lambda: iconic(peer), 1, 'peer did not minimize')
                    check(not iconic(frame) and attached(frame) == first_lease, 'peer affected first window')
                    check(identity(peer) == expected and tagged(peer, exact=True, name=second)
                          and show(peer, 4), 'peer restore dispatch')
                    wait_for(lambda: not iconic(peer), 1, 'peer remained iconic')
                    if red:
                        inspect_controls('ClosePeer', peer, second)
                    else:
                        check(api('SetEvent', I, P, dll=kernel)(extra), 'peer exit signal')
                    wait_for(lambda: identity(peer) != expected, 4, 'peer did not exit')
                    wait_for(lambda: request(test, 8) == 1, 3, 'closed peer still managed')
                    verify_sample()
                    check(attached(frame) == first_lease and not iconic(frame), 'survivor lost title')
                    check_peers()
                    record('peerClosed', minimizedOnlyPeer=True, redInvoked=red, firstLeasePreserved=True, managed=1)
                if tabs:
                    inspect_controls('Switch')
                    check_peers()
                    verify_sample()
                    check(api('SetEvent', I, P, dll=kernel)(extra), 'second tab exit signal')
                    wait_for(lambda: tagged(frame, exact=True), 3, 'first tab not restored')
                    check(prop(frame, adapter) == 296 and request(test, 8) == 1, 'lost title on tab removal')
                    record('tabs', switched=True, remaining=1)
                if refresh:
                    advance('attached')
                    sync('reshown')
                    lease = attached(frame)
                    check(show(frame, 0), 'hide dispatch')
                    wait_for(lambda: not visible(frame), 2, 'sample still visible')
                    verify_sample()
                    check(common['send'](frame, 0x031A, 0, 0, 2, 2000, ct.byref(P())), 'theme refresh timeout')
                    check(show(frame, 4), 'reshow dispatch')
                    wait_for(lambda: visible(frame), 2, 'sample remained hidden')
                    advance('reshown')
                    sync('released')
                    check(not iconic(frame) and attached(frame) == lease, 'stale action or lost lease')
                    check_peers()
                    record('refresh', hidden=True, themeChanged=True, reshow=True, cachedMinimizeBlocked=True)
                else:
                    inspect_controls('Installed')
                    wait_for(lambda: iconic(frame), 1, 'yellow command not delivered')
                    verify_sample()
                    check(show(frame, 4), 'restore dispatch')
                    wait_for(lambda: not iconic(frame), 1, 'sample remained iconic')
                    record('command', minimized=True, restored=True)
                verify_sample()
                if tabs and red:
                    check(tagged(frame, exact=True), 'expected only the initial test tab')
                    inspect_controls('ClosePeer')
                    wait_for(lambda: identity(frame) != expected, 4, 'test window did not close')
                    wait_for(lambda: not request(test, 8), 2, 'closed window still managed')
                    check_peers()
                    record('closedAfterSwitch', redInvoked=True, peersUnchanged=True)
                else:
                    check(request(frontend, 7, frame) == 1 and not request(test, 8), 'manual restore failed')
                if refresh:
                    wait_for(lambda: not any(attached(frame)), 2, 'lease still active')
                    advance('released')
                    check(observer.wait(timeout=6) == 0, 'cached button check failed')
            finally:
                if observer:
                    observer.stdin.close()
                if ctl and identity(ctl)[0] == proc.pid:
                    post(ctl, test, 9, None)
                check(proc.wait(timeout=6) == 0, 'controller shutdown failed')
        if not (tabs and red):
            wait_for(lambda: not any(attached(frame)), 2, 'sample did not release')
            if not refresh:
                inspect_controls('Released')
            check_peers()
            record('released', originalControls=True, peersUnchanged=True)
    finally:
        api('SetEvent', I, P, dll=kernel)(event)
        close(event)
        if extra:
            api('SetEvent', I, P, dll=kernel)(extra)
            close(extra)
    wait_for(lambda: identity(frame) != expected, 4, 'temporary tab did not exit automatically')
    check_peers()
    record('finished', closedOnlySample=True, passed=True)


if __name__ == '__main__':
    if sys.argv[1] == '--hold':
        hold(sys.argv[2])
    else:
        tabs = sys.argv[1] in ('--tabs', '--tabs-red')
        fullscreen = sys.argv[1] == '--fullscreen'
        refresh = sys.argv[1] == '--refresh'
        red = sys.argv[1] in ('--pair-red', '--tabs-red')
        pair = sys.argv[1] in ('--pair', '--pair-red')
        inspect(*(Path(arg).resolve(strict=True) for arg in sys.argv[1 + tabs + refresh + pair + fullscreen:]),
                tabs=tabs, refresh=refresh, pair=pair, red=red, fullscreen=fullscreen)
