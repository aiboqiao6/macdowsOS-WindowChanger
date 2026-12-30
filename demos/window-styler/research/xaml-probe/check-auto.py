"""Exercise PID-scoped WinEvent discovery for one new frame in a shared packaged process."""
import ctypes as ct
import json
from pathlib import Path
import runpy
import subprocess
import sys
import uuid

here = Path(__file__).resolve().parent
sample = here / 'check-installed.py'
c = runpy.run_path(str(sample))
api, check, kernel, identity, windows, attached, wait_for, find, bridge = (
    c[k] for k in 'api check kernel identity windows attached wait_for find bridge'.split())
P, U, I, W = ct.c_void_p, ct.c_uint, ct.c_int, ct.c_wchar_p


def run(image, release, output):
    cls = 'CASCADIA_HOSTING_WINDOW_CLASS'
    def state(h):
        return identity(h), attached(h), find(h, None, bridge, None)
    before = {h: state(h) for h in windows(cls)}
    pids = {pair[0] for pair, _, _ in before.values() if c['packaged'](pair[0], image)}
    check(image.name == 'WindowsTerminal.exe' and len(pids) == 1, 'one packaged broker required')
    pid = pids.pop()
    tag = 'IslandAuto-' + uuid.uuid4().hex
    message = api('RegisterWindowMessageW', U, W)('Macdows.WindowChanger.Test.v3')
    check(message, 'controller protocol missing')
    event = api('CreateEventW', P, P, I, I, W, dll=kernel)(None, True, False, tag)
    check(event and ct.get_last_error() != 183, 'missing exit signal')
    proc = ctl = None
    def ready():
        check(proc.poll() is None, 'controller exited')
        return next((h for h in windows('Macdows.WindowStyler.Controller.v1')
                     if identity(h)[0] == proc.pid), None)
    def metric(code):
        reply = P()
        check(identity(ctl)[0] == proc.pid and c['common']['send'](
            ctl, message, code, None, 2, 4500, ct.byref(reply)), 'controller timeout')
        return reply.value or 0
    def target():
        buf = ct.create_unicode_buffer(512)
        return next((h for h in windows(cls) if h not in before and identity(h)[0] == pid
                     and c['visible'](h) and c['title'](h, buf, len(buf)) and buf.value == tag), None)
    def stop():
        if proc and proc.poll() is None:
            if ctl and identity(ctl)[0] == proc.pid:
                c['post'](ctl, message, 9, None)
            check(proc.wait(timeout=6) == 0, 'controller failed to stop')
    def inspect(stage):
        check(target() == frame and state(frame)[::2] == (expected, source), 'sample changed')
        with output.with_suffix('.log').open('ab') as log:
            subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-MTA', '-File',
                            here / 'external-presenter.ps1', str(frame), str(pid), stage, tag],
                           creationflags=subprocess.CREATE_NO_WINDOW, stdout=log, stderr=subprocess.STDOUT,
                           timeout=6, check=True)
    try:
        proc = subprocess.Popen([release / 'ControllerTestHost.exe', '--background', '--test-mode',
                                 tag, '--scope-pid', str(pid), '--scope-new-test-title'],
                                cwd=release, creationflags=subprocess.CREATE_NO_WINDOW)
        ctl = wait_for(ready, 5, 'no controller')
        check(metric(6) and metric(14) == pid and metric(18) == 4 and not any(metric(i) for i in (8,11,22)),
              'unexpected discovery scope')
        info = subprocess.STARTUPINFO()
        info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        info.wShowWindow = 4
        subprocess.Popen([image, '-w', 'new', 'new-tab', '--title', tag, '--suppressApplicationTitle',
                          sys.executable, '-I', '-B', sample, '--hold', tag], cwd=output.parent, startupinfo=info)
        frame = wait_for(target, 6, 'no new tagged window')
        expected, _, source = state(frame)
        check(source and identity(source) == expected and all(source != item[2] for item in before.values()),
              'new content bridge missing')
        wait_for(lambda: metric(8) == 1 or metric(11) > 1, 4, 'no automatic attachment')
        stats = {key: metric(i) for key, i in dict(managed=8, attempts=11, accepted=13,
                 startupWatch=22, hiddenAttempts=23, hiddenAccepted=24).items()}
        stats.update(package=image.parent.name, adapter=attached(frame)[1],
                     timing=c['prop'](frame, 'Macdows.WindowStyler.AttachTiming.v1'))
        print(stats, flush=True)
        check(stats['managed'] == stats['attempts'] == stats['accepted'] == 1 and
              stats['adapter'] == 296 and not stats['startupWatch'], 'unexpected automatic result')
        inspect('Paired')
        check(metric(11) == 1 and all(state(h) == prior for h, prior in before.items()), 'peer changed')
        stop()
        wait_for(lambda: not any(attached(frame)), 2, 'not released')
        inspect('Released')
    finally:
        api('SetEvent', I, P, dll=kernel)(event)
        c['close'](event)
        stop()
    wait_for(lambda: identity(frame) != expected, 5, 'sample did not exit')
    check(all(state(h) == prior for h, prior in before.items()), 'peer changed after exit')
    stats.update(peersUnchanged=True, closed=True, released=True)
    output.write_text(json.dumps(stats, indent=2), encoding='utf8')
    check(stats['hiddenAccepted'] == stats['timing'] == 1, 'discovered after show')


if __name__ == '__main__':
    run(*(Path(arg).resolve() for arg in sys.argv[1:]))
