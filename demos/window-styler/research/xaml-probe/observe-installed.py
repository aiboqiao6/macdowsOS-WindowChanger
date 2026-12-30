"""Observe startup and optionally prepare a single tagged hidden frame for a temporary window on a shared dispatcher."""
from ctypes.wintypes import MSG
import runpy
from pathlib import Path
import ctypes as ct
import subprocess
import sys
import json
import uuid
import time

from contextlib import contextmanager

@contextmanager
def single_host(c, directory):
    if not directory:
        yield None
        return
    api, check = c['api'], c['check']
    P, U, I, W = ct.c_void_p, ct.c_uint, ct.c_int, ct.c_wchar_p
    parent = api('CreateWindowExW', P, U, W, W, U, I, I, I, I, P, P, P, P)(
        0, 'STATIC', '', 0, 0, 0, 0, 0, -3, None, None, None)
    check(parent, 'missing owner')
    proc = host = None
    try:
        message = api('RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Host.v2')
        check(message, 'host protocol unavailable')
        proc = subprocess.Popen([directory / 'WindowStyleHost.exe', '--owner', str(parent)],
                                cwd=directory, creationflags=subprocess.CREATE_NO_WINDOW)
        def ready():
            check(proc.poll() is None, 'host exited')
            return next((h for h in c['windows']('Macdows.WindowStyler.VisualHost.v2')
                         if c['identity'](h)[0] == proc.pid and
                         c['prop'](h, 'Macdows.WindowStyler.Host.Parent.v2') == parent), None)
        host = c['wait_for'](ready, 4, 'no host')
        def request(command, target=None):
            result = P()
            check(c['identity'](host)[0] == proc.pid and c['common']['send'](
                host, message, command, target, 2, 4000, ct.byref(result)), 'host timeout')
            return result.value or 0
        yield host, request
    finally:
        api('DestroyWindow', I, P)(parent)
        if host and proc.poll() is None:
            request(5)
            check(proc.wait(timeout=5) == 0, 'host shutdown failed')


def observe(c, image, output, helper):
    api, kernel, check, identity, find, bridge = (c[k] for k in
        ('api', 'kernel', 'check', 'identity', 'find', 'bridge'))
    P, U, I = ct.c_void_p, ct.c_uint, ct.c_int
    cls = 'CASCADIA_HOSTING_WINDOW_CLASS'
    def state(h):
        return identity(h), c['attached'](h), find(h, None, bridge, None)
    before = {h: state(h) for h in c['windows'](cls)}
    pids = {pair[0] for pair, _, _ in before.values() if c['packaged'](pair[0], image)}
    check(len(pids) == 1 and image.name == 'WindowsTerminal.exe', 'expected one packaged broker')
    pid = pids.pop()
    token = 'IslandObserve-' + uuid.uuid4().hex
    events = {}
    attempt = {}
    names = {0x8000: 'create', 0x8002: 'show', 0x800c: 'name'}
    callback = ct.WINFUNCTYPE(None, P, U, P, I, I, U, U)
    get_class = api('GetClassNameW', I, P, ct.c_wchar_p, I)
    @callback
    def receive(hook, event, h, obj, child, thread, tick):
        if obj or child or not h or h in before or identity(h) != (pid, thread):
            return
        buf = ct.create_unicode_buffer(512)
        if not get_class(h, buf, len(buf)) or buf.value != cls:
            return
        tagged = bool(c['title'](h, buf, len(buf)) and buf.value == token)
        source = bool(find(h, None, bridge, None))
        events.setdefault(h, []).append(dict(event=names[event], tick=tick, tagged=tagged,
                                             bridge=source, visible=bool(c['visible'](h))))
        if helper and tagged and source and not attempt and not c['visible'](h):
            # Exact tag and package, never arm discovery on the broker.
            if identity(h) != (pid, thread) or any(c['attached'](h)):
                return
            attempt['frame'] = h
            try:
                # HostCommand::Apply, DefaultAppearance | BeforeShowFlag
                attempt['reply'] = helper[1](1 | ((0x1000 | 0x2000) << 8), h)
                attempt['visibleAtReturn'] = bool(c['visible'](h))
            except Exception as error:
                attempt['error'] = str(error)
    hook = api('SetWinEventHook', P, U, U, P, callback, U, U, U)
    unhook = api('UnhookWinEvent', I, P)
    peek = api('PeekMessageW', I, P, P, U, U, U)
    wait = api('MsgWaitForMultipleObjects', U, U, P, I, U, U)
    dispatch = api('DispatchMessageW', P, P)
    signal = api('CreateEventW', P, P, I, I, ct.c_wchar_p, dll=kernel)(None, True, False, token)
    check(signal and ct.get_last_error() != 183, 'signal unavailable')
    hooks = []
    frame = None
    try:
        msg = MSG()
        peek(ct.byref(msg), None, 0, 0, 0)
        for event in names:
            hooks.append(hook(event, event, None, receive, pid, 0, 0))
            check(hooks[-1], 'failed to observe events')
        info = subprocess.STARTUPINFO()
        info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        info.wShowWindow = 4
        child = subprocess.Popen([image, '-w', 'new', 'new-tab', '--title', token,
            '--suppressApplicationTitle', sys.executable, '-I', '-B',
            Path(__file__).with_name('check-installed.py').resolve(), '--hold', token],
            cwd=output.parent, startupinfo=info)
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            wait(0, None, False, max(1, int((deadline-time.monotonic())*1000)), 0x04ff)
            while peek(ct.byref(msg), None, 0, 0, 1):
                dispatch(ct.byref(msg))
            frame = next((h for h, rows in events.items() if any(x['event']=='show' for x in rows)
                          and rows[-1]['tagged'] and rows[-1]['visible'] and rows[-1]['bridge']), None)
            if frame:
                break
        check(frame and identity(frame)[0] == pid and (helper or not any(c['attached'](frame))), 'no tagged sample')
        expected = identity(frame)
        if helper:
            host, request = helper
            attempt.update(timing=c['prop'](frame, 'Macdows.WindowStyler.AttachTiming.v1'),
                           adapter=c['prop'](frame, c['adapter']), managed=request(4))
            print(attempt, flush=True)
            check(attempt.get('frame') == frame and c['attached'](frame) == (host, 296)
                  and attempt['managed'] == 1, 'single-frame attachment failed')
            for stage in ('Paired', 'Released'):
                if stage == 'Released':
                    check(request(2, frame) and not request(4), 'release failed')
                with output.with_suffix('.log').open('ab') as log:
                    subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-MTA', '-File',
                        Path(__file__).with_name('external-presenter.ps1'), str(frame), str(pid), stage, token],
                        creationflags=subprocess.CREATE_NO_WINDOW, stdout=log, stderr=subprocess.STDOUT,
                        timeout=6, check=True)
            check(attempt['timing'] == 1, 'not attached while hidden')
    finally:
        for handle in hooks:
            if handle:
                unhook(handle)
        api('SetEvent', I, P, dll=kernel)(signal)
        c['close'](signal)
    c['wait_for'](lambda: identity(frame) != expected, 5, 'sample did not exit')
    check(all(state(h) == old for h, old in before.items()), 'existing frame changed')
    report = dict(package=image.parent.name, shared=child.pid != pid, peersUnchanged=True,
                  closed=True, preparation=attempt, callbackSnapshots=events[frame])
    output.write_text(json.dumps(report, indent=2), encoding='utf8')
    print(report)

if __name__ == '__main__':
    c = runpy.run_path(str(Path(__file__).with_name('check-installed.py')))
    directory = Path(sys.argv[3]).resolve(strict=True) if len(sys.argv) == 4 else None
    with single_host(c, directory) as helper:
        observe(c, Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]).resolve(), helper)
