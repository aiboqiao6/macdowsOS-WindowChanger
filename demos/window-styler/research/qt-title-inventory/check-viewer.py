"""Open one synthetic local image in a private, host-driven Qt 5 viewer process."""
import argparse
import configparser
from datetime import datetime
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import threading
import zlib


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def sample_png():
    # A small, solid-color test pattern, with no metadata or external references.
    def chunk(name, data):
        return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
    header = struct.pack('>2I5B', 128, 96, 8, 2, 0, 0, 0)
    scan = (bytes([0]) + bytes([64, 120, 164]) * 128) * 96
    return bytes.fromhex('89504e470d0a1a0a') + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(scan)) + chunk(b'IEND', b'')


def main():
    parser = argparse.ArgumentParser()
    for key in ('reference', 'runner', 'release', 'plugin-build', 'output'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--header-image', action='store_true', help='Save only the synthetic viewer title widget')
    parser.add_argument('--title-plugin', action='store_true', help='Use only the packaged Qt startup plugin for takeover')
    parser.add_argument('--exercise', action='store_true', help='Exercise the title controls of the generated sample')
    parser.add_argument('--controller', action='store_true', help='Observe the desktop controller without attaching in the plugin')
    parser.add_argument('--composition', action='store_true', help='Measure WGC frames from the generated viewer only')
    parser.add_argument('--frames-only', action='store_true',
                        help='Use the shipped local title plugin, measure the initial title, send no window commands')
    parser.add_argument('--interactive-sample', action='store_true',
                        help='Show only the generated sample on the interactive desktop without requesting focus')
    parser.add_argument('--stock-frames', action='store_true',
                        help='Observe the same interactive sample without loading the title plugin')
    parser.add_argument('--join-maximized', action='store_true', help='Reattach after maximizing the original window')
    parser.add_argument('--interrupt', action='store_true', help='Interrupt green release before the viewer receives a request')
    parser.add_argument('--refresh-lights', action='store_true', help='Rebuild the private title layout during a green release')
    args = parser.parse_args()
    if args.refresh_lights and not args.exercise:
        parser.error('Use --refresh-lights with --exercise')
    if args.interrupt and not (args.exercise or args.title_plugin):
        parser.error('Use --interrupt with --exercise or --title-plugin')
    if args.join_maximized and (not args.exercise or args.title_plugin):
        parser.error('Use --join-maximized with --exercise and the direct adapter')
    if args.stock_frames and not (args.frames_only and args.interactive_sample):
        parser.error('A stock comparison requires --frames-only --interactive-sample')
    if args.interactive_sample and not args.frames_only:
        parser.error('Interactive checks are limited to --frames-only')
    if args.frames_only and any((args.header_image, args.title_plugin, args.controller, args.exercise, args.composition)):
        parser.error('Use --frames-only on its own, without any command, capture or controller mode')
    if args.title_plugin and (args.controller or args.exercise or args.composition):
        parser.error('Use --title-plugin independently of other takeover modes')
    if args.frames_only:
        args.title_plugin = not args.stock_frames
        args.composition = True
    exercise = args.exercise or args.title_plugin or args.stock_frames
    if args.composition and not (args.controller or args.exercise or args.frames_only):
        parser.error('Use --composition with --controller or --exercise and a SURVEY_VIEWER_STREAM build')
    if args.controller and (args.exercise or args.header_image):
        parser.error('Controller observation and explicit host exercise are separate checks')
    reference = json.loads((args.reference / 'launch.json').read_text(encoding='utf-8-sig'))
    app = Path(reference['application']).resolve(strict=True)
    files = [app, *(app.parent / name for name in ('Qt5Core.dll', 'Qt5Gui.dll', 'Qt5Widgets.dll'))]
    if not reference.get('idleHost') or any(digest(f) != reference['sha256'][f.name] for f in files):
        parser.error('Expected the examined Qt 5 viewer and its original runtime')
    running = subprocess.check_output(['tasklist.exe', '/fi', 'imagename eq ' + app.name, '/fo', 'csv', '/nh'])
    if b'"' + os.fsencode(app.name.lower()) + b'"' in running.lower():
        parser.error('Existing viewer process, skipping')
    release = args.release.resolve(strict=True)
    config = configparser.ConfigParser(interpolation=None)
    config.read(release / 'adapters.ini', encoding='utf-8-sig')
    adapter = release / config['Adapter284']['File']
    plugins = args.plugin_build.resolve(strict=True) / 'plugins'
    runner = args.runner.resolve(strict=True)
    local_plugin = release / 'host/qt-5.15.2/generic/WindowChangerMdi.dll'
    if not args.stock_frames:
        files.append(local_plugin if args.title_plugin else adapter)
    files.append(plugins / 'generic/TitleSurvey.dll')
    if not args.interactive_sample:
        files.append(runner)
    if args.controller:
        host = runner.parent / 'ControllerQtTestHost.exe'
        test = runner.parent / 'ControllerQtTests.exe'
        files.extend([test, host, runner.parent / 'WindowStyleHost.exe'])
        if digest(runner.parent / adapter.name) != digest(adapter):
            parser.error('The controller must use the packaged adapter')
    folder = args.output.resolve(strict=True) / ('viewer-' + datetime.now().strftime('%Y%m%d-%H%M%S%f'))
    folder.mkdir()
    print(folder, flush=True)
    profile = folder / ('sample' if args.controller else 'profile')
    profile.mkdir()
    sample = profile / 'WindowChangerSample.png'
    sample.write_bytes(sample_png())
    files.append(sample)
    hashes = {f.name: digest(f) for f in files}
    env = {k: v for k, v in os.environ.items() if not k.startswith(('WC_SURVEY_', 'QQKIT_'))}
    for key in ('HOME', 'USERPROFILE', 'TEMP', 'TMP'):
        env[key] = str(profile)
    for sub, key in (('Local', 'LOCALAPPDATA'), ('Roaming', 'APPDATA')):
        loc = profile / 'AppData' / sub
        loc.mkdir(parents=True)
        env[key] = str(loc)
    output = folder / 'windows.json'
    env.update(QT_PLUGIN_PATH=str(plugins), WC_SURVEY_FILE=str(output), WC_SURVEY_ADAPTER=str(adapter), WC_SURVEY_VIEWER='1')
    env['WC_SURVEY_VIEWER_BAR'] = '1' if args.header_image else '0'
    env['WC_SURVEY_EXERCISE_VIEWER'] = '1' if exercise else '0'
    if args.interrupt:
        env['WC_SURVEY_VIEWER_INTERRUPT'] = '1'
    if args.refresh_lights:
        env['WC_SURVEY_REFRESH_LIGHTS'] = '1'
    if args.join_maximized:
        env['WC_SURVEY_JOIN_MAXIMIZED'] = '1'
    cmd = [runner, '--inactive', '--timeout-ms', '13000', '--startup-desktop', app,
           '-plugin', 'WindowChangerTitleSurvey', '--stdio']
    if args.title_plugin:
        env.pop('WC_SURVEY_ADAPTER')
        env['WC_SURVEY_TITLE_PLUGIN'] = '1'
        env['QT_PLUGIN_PATH'] = os.pathsep.join((str(plugins), str(local_plugin.parent.parent)))
        cmd[cmd.index(app) + 1:cmd.index(app) + 1] = ['-plugin', 'WindowChangerTitle']
    if args.stock_frames:
        env.pop('WC_SURVEY_ADAPTER')
        env['WC_SURVEY_TITLE_PLUGIN'] = '0'
    if args.composition:
        env['WC_SURVEY_VIEWER_STREAM'] = '1'
    if args.frames_only:
        env['WC_SURVEY_TITLE_FRAMES_ONLY'] = '1'
    startup = None
    if args.interactive_sample:
        env.update(WC_SURVEY_INTERACTIVE_SAMPLE='1', WC_SURVEY_SAMPLE_HOST=str(app))
        cmd = cmd[cmd.index(app):]
        cmd[cmd.index('WindowChangerTitleSurvey')] = 'WindowChangerSampleFrames'
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 4  # SW_SHOWNOACTIVATE
    if args.controller:
        # A fresh bridge location on every launch is not representative
        # of desktop startup. Reuse only an existing byte-identical bridge.
        # The controller has a disposable settings scope. Its viewer gets
        # a fresh, separate profile from ControllerQtTests.
        manifest = json.loads((release / 'runtime-manifest.json').read_text(encoding='utf-8-sig'))
        name, = [x for x in manifest['startupBridges'] if Path(x).name == x and 'Bridge64-' in x]
        cache = Path(os.environ['LOCALAPPDATA']) / 'macdowsOS/WindowChanger/StartupBridge/v1' / name
        if (cache.is_file() and digest(cache) == digest(release / name) == digest(runner.parent / name)):
            env['LOCALAPPDATA'] = os.environ['LOCALAPPDATA']
            hashes[name] = digest(cache)
        else:
            cache = folder.parent / 'controller-cache'
            cache.mkdir(exist_ok=True)
            env['LOCALAPPDATA'] = str(cache)
        env.pop('QT_PLUGIN_PATH', None)
        env.pop('WC_SURVEY_ADAPTER', None)
        env.update(WC_TEST_WIDGET_MODULE=adapter.name, WC_SURVEY_EXERCISE_VIEWER='1')
        cmd = [runner, '--inactive', '--timeout-ms', '35000', '--startup-desktop', test,
               host, '--installed-viewer', app, plugins, folder]
    # Only the new child's stdin. No connection to the messaging client,
    # account, capture commands, host requests, clipboard, or downloaded files.
    message = dict(module='viewer', cmd='open', path=str(sample))
    with subprocess.Popen(cmd, cwd=profile, env=env, stdin=subprocess.PIPE, startupinfo=startup,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as proc:
        if args.interactive_sample:
            guarded = threading.Event()
            lines = []
            def read_events():
                for line in proc.stdout:
                    if line.strip() == ('viewer-guard=' + str(proc.pid)).encode('ascii'):
                        guarded.set()
                    lines.append(line)
            reader = threading.Thread(target=read_events, daemon=True)
            reader.start()
            if not guarded.wait(4):
                proc.stdin.close()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                raise SystemExit('No activation guard acknowledgement. Sample not opened.')
        proc.stdin.write((json.dumps(message) + '\n').encode('utf-8'))
        proc.stdin.flush()
        # The helper can request unrelated features via stdout. Do not
        # service them or retain their payloads in the observation report.
        def stop_input():
            try:
                proc.stdin.close()
            except OSError:
                pass
        if args.interactive_sample:
            # There is no desktop runner in this mode. Bound only the new process.
            try:
                proc.wait(timeout=7)
            except subprocess.TimeoutExpired:
                stop_input()
                try:
                    proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                raise SystemExit('New sample did not exit within the interactive time limit')
            reader.join(timeout=2)
            if reader.is_alive():
                raise SystemExit('Viewer output did not close')
            log = b''.join(lines)
        else:
            deadline = threading.Timer(23 if args.controller else 9, stop_input)
            deadline.start()
            try:
                log = proc.stdout.read()
                proc.wait()
            finally:
                deadline.cancel()
    prefixes = (b'isolated-desktop-', b'viewer-guard=', b'viewer-pid=', b'viewer-controller=', b'viewer-start-error=', b'attempts=', b'source=', b'restore request=')
    (folder / 'desktop.log').write_bytes(b''.join(line for line in log.splitlines(True) if line.startswith(prefixes)))
    pid = re.search(rb'viewer-pid=(\d+)' if args.controller else rb'child-pid=(\d+)', log)
    child_id = proc.pid if args.interactive_sample else int(pid[1]) if pid else None
    data = json.loads(output.read_text()) if output.exists() and output.stat().st_size else {}
    cycle = data.get('cycle', {})
    observed = [cycle.get('beforeClose', {})] if exercise else data.get('windows', [])
    events = []
    for line in log.splitlines():
        if not line.startswith(b'{'):
            continue
        try:
            item = json.loads(line)
        except (UnicodeDecodeError, ValueError):
            continue
        if item.get('module') == 'viewer':
            events.append(item.get('event'))
    result = dict(application=str(app), sha256=hashes, exit=proc.returncode, events=events,
                  pid=child_id, interactive=args.interactive_sample, qt=data.get('qt'), visibleBeforeClose=sum(bool(w.get('painted')) for w in observed))
    (folder / 'launch.json').write_text(json.dumps(result, indent=2) + '\n')
    print(result['exit'], events, result['visibleBeforeClose'])
    if args.controller and proc.returncode:
        if not pid:
            raise SystemExit('The desktop test stopped before launching the viewer. Check desktop.log.')
        if not cycle.get('firstTitle'):
            raise SystemExit('No takeover at the first title paint. Check the startup status and owner.')
        raise SystemExit('Controller handoff or shutdown failed. Check the observed window and exit status.')
    if args.refresh_lights:
        print('Refresh:', cycle.get('refresh'))
        if cycle.get('refresh') != dict(cancelled=True, restored=True, replaced=True):
            raise SystemExit('Lost viewer lights or stale activation after layout refresh')
    if args.interrupt:
        results = cycle.get('interrupted')
        print('Interrupted green release, window stayed normal:', results)
        if results != dict(menu=True, move=True, contrast=True, metrics=True, header=True, resize=True):
            raise SystemExit('Stale viewer command or lost title after interruption')
    if (proc.returncode or not child_id or child_id != data.get('pid') or
            (not args.interactive_sample and b'child-exit=0; timed-out=0; inactive=1' not in log) or not data.get('ready') or
            data.get('qt') != config['Adapter284']['QtCompatiblePatch'] or 'opened' not in events or
            data.get('adapterProbe') != (not (args.controller or args.title_plugin or args.stock_frames)) or not any(w.get('painted') for w in observed)):
        raise SystemExit('No verified viewer window. Inspect the isolated launch evidence.')
    if args.composition:
        capture = cycle.get('composition', {})
        ref = capture.get('reference', {})
        frames = list(capture.get('frames', []))
        if args.frames_only:
            plugin = data.get('hostPlugin')
            normal = cycle.get('normal', {})
            if args.stock_frames:
                if (plugin or cycle.get('localPlugin') is not False or not cycle.get('stockFrames') or
                        not all(cycle.get(key) for key in ('firstTitle', 'framesOnly', 'activationGuard')) or
                        cycle.get('paintsBeforeStream') != 0 or cycle.get('badPaints') != 0 or
                        cycle.get('originalPaints', 0) < 3 or not normal.get('valid') or normal.get('max') or
                        normal.get('min') or 'msaaMaxResult' in normal):
                    raise SystemExit('Cannot establish unmodified viewer title and three painted original buttons')
            elif (not plugin or Path(plugin).resolve() != local_plugin.resolve() or
                    not all(cycle.get(key) for key in ('firstTitle', 'framesOnly', 'localPlugin', 'activationGuard',
                                                     'observedBeforePlugin')) or
                    cycle.get('paintsBeforeStream') != 0 or cycle.get('paintsBeforeReference', 0) < 1 or
                    cycle.get('badPaints') != 0 or cycle.get('originalPaints') != 0 or
                    not normal.get('valid') or normal.get('systemTitle') is not False or
                    normal.get('msaaActive') != [] or normal.get('max') or normal.get('min') or
                    normal['bar'][:3] != [0, 0, normal['root'][0]] or 'msaaMaxResult' in normal):
                raise SystemExit('Expected first-paint title ownership without activating any window commands')
            print('Initial title verified, application activation observed:', cycle.get('activated'))
            if args.interactive_sample and (events != ['opened', 'closed'] or
                                            f'viewer-guard={child_id}'.encode('ascii') not in log.splitlines()):
                raise SystemExit('Incomplete sample lifetime or mismatched guard')
            if cycle.get('activated') is not False:
                raise SystemExit('Sample activated during observation')
            if capture.get('failed', True):
                raise SystemExit('Title capture failed: ' + capture.get('failure', 'no stream'))
            ticks = [int(item['tick']) for item in frames]
            if any(a >= b for a, b in zip(ticks, ticks[1:])):
                raise SystemExit('Non-increasing composition timestamps')
            # A fully transparent surface can precede the first visible content.
            # Once any content arrives, retain every subsequent sample.
            while frames and frames[0].get('nonempty') == 0:
                frames.pop(0)
            print('Delivered:', len(ticks), 'transparent before content:', len(ticks) - len(frames))
            if args.interactive_sample:
                before = cycle.get('framesBeforeUpdate', 0)
                if (not len(ticks) - len(frames) < before < len(ticks) or
                        not 0 < cycle.get('paintsBeforeUpdate', 0) < cycle['paintsBeforeReference']):
                    raise SystemExit('No pair of observations across the one-shot title refresh')
        if args.stock_frames:
            if (cycle.get('visibleAtStreamStart') is not True or len(frames) < 2 or
                    any(row['size'] != ref['size'] for row in frames) or not ref['opaque'] or
                    not frames[-1]['opaque'] or any(any(row['ink']) for row in frames)):
                raise SystemExit('Insufficient evidence for a stock title comparison')
            print('STOCK ONLY', [(f['maxAlpha'], f['nonempty'], f['digest']) for f in frames])
            return
        if (capture.get('failed', True) or cycle.get('visibleAtStreamStart') is not True or not frames or
                min(ref['ink']) < 20 or ref['starts'] != sorted(ref['starts']) or ref['brightRight'] or
                any(row['size'] != ref['size'] or row['brightRight'] or row['opaque'] < ref['opaque'] * 0.98 or
                    any(abs(a - b) > 1 for a, b in zip(row['starts'], ref['starts'])) or
                    any(abs(a - b) > b * 0.08 for a, b in zip(row['ink'], ref['ink'])) for row in frames)):
            raise SystemExit('No conclusive match for every delivered viewer frame')
        if args.frames_only and len(frames) < 2:
            raise SystemExit('One matching frame does not establish a sequence')
        print('PASS matched delivered title frames', len(frames))
        if args.frames_only:
            return
    if args.controller:
        if (not cycle.get('pass') or b'restore request=1 managed=1' not in log or
                cycle.get('adapter') != 284 or cycle['normal']['systemTitle'] or cycle['normal']['msaaActive'] or
                cycle['detached']['msaaActive'] != [2, 3, 5] or not cycle['detached']['systemTitle']):
            raise SystemExit('The controller did not complete automatic takeover and return')
        print('PASS automatic desktop startup, first title paint, and controller shutdown')
        return
    if not exercise:
        return
    if args.title_plugin and (not all(cycle.get(key) for key in ('observedBeforePlugin', 'firstTitle', 'localPlugin'))
                              or 'attach' in cycle or 'probe' in cycle):
        raise SystemExit('Expected a native title before Show and plugin-only ownership at first paint')
    if (any(cycle.get(key) is not True for key in ('beforeFirstPaint', 'minimized', 'released', 'original', 'closed'))
            or cycle.get('staleMaximized') is not False or cycle.get('paints', 0) < 1 or
            any(cycle.get(key) != 0 for key in ('badPaints', 'originalPaints')) or
            (args.exercise and any(cycle.get(key) != 0 for key in ('attach', 'probe'))) or
            cycle['normal'].get('msaaMaxResult') != 1 or 'closed' not in events or
            (args.header_image and not cycle.get('headerImage'))):
        raise SystemExit('Viewer command, paint, or handoff check failed')
    phases = ['normal', 'maximized', 'restored', 'afterMinimize']
    if args.join_maximized:
        phases.extend(['joinedMax', 'joinedNormal'])
        stock = cycle['stockMax']
        if (not stock['max'] or stock['msaaActive'] != [2, 3, 5] or
                any(stock[k] != cycle['joinedMax'][k] for k in ('root', 'bar', 'frameGaps'))):
            raise SystemExit('Maximized handoff changed the frame or did not start with the original commands')
    for name in phases:
        phase = cycle.get(name, {})
        if (not phase.get('valid') or phase.get('systemTitle') is not False or phase.get('msaaActive') != [] or
                phase.get('max') != (name in ('maximized', 'joinedMax')) or phase.get('min') is not False or
                phase['bar'][:3] != [0, 0, phase['root'][0]] or phase['bar'][3] != cycle['normal']['bar'][3] or
                any(item[1] != 1 for item in phase['systemHits'])):
            raise SystemExit('Viewer layout or native command mismatch in ' + name)
    old = cycle['detached']
    if (old.get('msaaActive') != [2, 3, 5] or not old.get('systemTitle') or
            any(old[key] != cycle['afterMinimize'][key] for key in ('root', 'frameGaps', 'bar')) or
            not all(key['qtHit'] and key['visible'] and key['enabled'] for key in cycle['restoredState'])):
        raise SystemExit('Original caption did not return intact')
    print('PASS installed Qt title, paints, commands, native accessibility, withdrawal and reuse')



if __name__ == '__main__':
    main()
