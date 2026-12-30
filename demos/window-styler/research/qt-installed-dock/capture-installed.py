"""Observe an installed Qt Creator dock with a temporary empty settings directory.

The installed application loads its own check plugin via -plugin. It uses the Qt
Widgets adapter in-process and only opens a WGC stream on windows of this thread.
There is no controller on the interactive desktop and no desktop-wide capture.
The plugin prevents activation on its own UI thread, including during the
perspective switch. Never use this check on an existing application session.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
from datetime import datetime
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--application', type=Path, required=True)
    parser.add_argument('--release', type=Path, required=True)
    parser.add_argument('--plugin-build', type=Path, required=True)
    timing = parser.add_mutually_exclusive_group()
    timing.add_argument('--settled', action='store_true', help='Open WGC after the first dock paints')
    timing.add_argument('--first-expose', action='store_true', help='Require WGC before the first floating title paint')
    args = parser.parse_args()
    app = args.application.resolve(strict=True)
    if app.name.lower() != 'qtcreator.exe':
        parser.error('Use the installed Qt Creator sample with -settingspath support')
    active = subprocess.check_output(['tasklist.exe', '/fi', 'imagename eq qtcreator.exe', '/fo', 'csv', '/nh'])
    if b'"qtcreator.exe"' in active.lower():
        parser.error('An existing instance is running. Skipping the installed check.')
    release = args.release.resolve(strict=True)
    entries = (release / 'adapters.ini').read_text(encoding='utf-8-sig')
    name, = re.findall(r'^File=(MacdowsQtInline64-[a-f0-9]+\.dll)$', entries, re.M)
    dll = (release / name).resolve(strict=True)
    plugins = (args.plugin_build / 'capture').resolve(strict=True)
    plugin = (plugins / 'generic' / 'DockCapture.dll').resolve(strict=True)
    root = plugins.parent.parent / ("installed-wgc-" + datetime.now().strftime('%Y%m%d-%H%M%S%f'))
    root.mkdir()
    print(root, flush=True)
    profile = root / 'profile'
    profile.mkdir()
    with (root / 'launch').open('x', encoding='utf-8') as launch:
        for binary in (app, dll, plugin):
            with binary.open('rb') as fp:
                print(f'{binary.name} sha256={hashlib.file_digest(fp, "sha256").hexdigest()}', file=launch)
    env = dict(os.environ, WC_CAPTURE_DLL=str(dll), WC_CAPTURE_DIR=str(root),
               WC_CAPTURE_SETTLED=str(int(args.settled)), WC_CAPTURE_EXPOSE=str(int(args.first_expose)),
               QT_PLUGIN_PATH=str(plugins))
    # Request SW_SHOWNOACTIVATE. The test sends no global keyboard input.
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 4
    cmd = [app, '-settingspath', profile, '-no-crashcheck', '-plugin', 'WindowChangerDockCapture']
    with subprocess.Popen(cmd, cwd=root, env=env, startupinfo=startup, stdin=subprocess.DEVNULL,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as proc:
        try:
            result = proc.wait(timeout=27)
        except subprocess.TimeoutExpired:
            # The only child we created, with a fresh profile, no documents.
            proc.terminate()
            proc.wait(timeout=5)
            result = -1
        with (root / 'launch').open('a', encoding='utf-8') as launch:
            print(f'pid={proc.pid} exit={result}', file=launch)
    log = root / 'capture.log'
    if not log.is_file():
        sys.exit(f'Observer did not start. Exit code {result}')
    output = log.read_text(encoding='utf-8')
    print(output)
    if args.first_expose and ('stream opened paints=0 activeOwner=0 activeTool=0' not in output or
                              'first title paint mounted=1 stream=1' not in output):
        sys.exit('No capture before first floating title paint')
    if result or 'first title paint mounted=1' not in output or not output.endswith('PASS delivered installed title frames\n'):
        sys.exit(f'Check incomplete. Exit code {result}')


if __name__ == '__main__':
    main()
