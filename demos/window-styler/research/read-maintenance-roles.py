"""Reconcile local maintenance entry contracts without running their code.

The classification covers only the reviewed wrapper versions. A caller, DLL,
system prompt or delegated process can still supply a separate window.
"""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
read_calls = runpy.run_path(str(here / 'read-media-entry-roles.py'))['read_calls']
check_imports = runpy.run_path(str(here / 'read-runtime-roles.py'))['check_imports']
layouts = runpy.run_path(str(here / 'read-dialog-layouts.py'))
BOOST = '9d97ab66350b4d3f8e946caf85aabf720c94e5c37241a462f3b97c769f0c13e8'
CLEAN = '1858d404ece8c1f5164520d1304d8c83fc39785d1823cb4513190715abaa922b'
SETUP = 'a7bef968883b88ba5b62762f67d3b0a5e62beb8b5729c48166b136c4d5552f30'
COMPANION = '28720180a738366b6a1c378d62872cf559200dd846e97250f22631735a4a5cc4'


def inspect(path, key, tool):
    pe, modules, _, refs = read_calls(path, tool)
    if sha256(pe.raw).hexdigest() != key or not pe.is64:
        raise ValueError('unreviewed build')
    data = pe.image
    r = pe.directories[2][0]
    types = [struct.unpack_from('<I', data, r+16+8*i)[0]
             for i in range(sum(struct.unpack_from('<HH', data, r+12)))] if r else []
    if key == BOOST:
        role = 'Click-to-Run optimization task'
        user = ['RegisterWindowMessageA', 'RegisterWindowMessageW']
        calls = {0x26a4:'OpenEventW', 0x26b6:'SetEvent', 0x2824:'CreateMutexW', 0x29aa:'CreateEventExW'}
        markers = ['PBMutex', 'Microsoft ClickToRun Virtualization Optimization']
        required = {'appvisvsubsystems64.dll'}
        resources = [16]
    elif key == CLEAN:
        role = 'command-line application virtualization package cleaner'
        user = ['LoadStringW', 'UnregisterClassA']
        calls = {0x7ec4:'LoadStringW', 0x13c22:'UnregisterClassA'}
        markers = ['AppVCleaner.exe [/?] [/help] [/M:mode] [/PID:package ID]']
        required = {'appvmanifest.dll', 'appvpolicy.dll', 'msi.dll'}
        resources = [6,16]
    elif key == SETUP:
        role = 'host installation command dispatcher'
        user = ['CharUpperW', 'SendMessageTimeoutW']
        calls = {0x3d8b3:'CreateProcessW', 0x3dbfe:'CreateProcessW', 0x9de96:'GetCommandLineW'}
        markers = ['host_installer_win.cc', 'host_installer.log', 'HostInstaller must be launched']
        required = {'kernel32.dll'}
        resources = []
    else:
        raise ValueError('unknown role')
    contract = check_imports([(role, user, 'user32.dll')], path, tool)
    if (not contract or contract['windowImports'] or types != resources or not required.issubset(modules)
            or any(refs.get(pc) != name for pc, name in calls.items())
            or any(s.encode() not in data and s.encode('utf-16le') not in data for s in markers)
            or re.search(rb'(?:CreateWindow|RegisterClass|DialogBox|CreateDialog|MessageBox|TaskDialog|DispatchMessage|ShowWindow)\w*\x00', data)):
        raise ValueError(f'review changed UI contract for {path.name}')
    return dict(role=role, resources=types, user32=contract['contracts'][role], calls=list(calls.values()),
                dependencies=sorted(required), layoutVerified=False)


def existing_dialog(root, pending):
    entry, = pending[COMPANION]
    path = Path(entry).with_name('MSOIDCLIL.DLL')
    if sha256(Path(entry).read_bytes()).hexdigest() != COMPANION:
        raise ValueError('companion entry changed')
    inventory = root.parents[1] / 'empty-roles1/resources.json'
    prior = json.loads(inventory.read_bytes())['templates']
    hashes = []
    res = layouts['resources']['reader'](on_dialog=lambda _, b: hashes.append(sha256(b).hexdigest()))(path)
    key, = hashes
    row = prior[key]
    if (res.get('error') or res['warnings'] or str(path) not in row['sources'] or row['layout']['children']
            or row['style'] != '0x80c800c8' or row['hasMenu'] or row['layout']['host'] != '#32770'):
        raise ValueError('unmatched template')
    return dict(entry=COMPANION, template=key, inventory='empty-roles1/resources.json',
                role='known empty system dialog', activation='unknown, entry retained')


def main(root, tool):
    source = root / 'entry-wrapper-roles-20261221.json'
    raw = source.read_bytes()
    pending = json.loads(raw)['pending']
    resolved = {}
    for key in (BOOST, CLEAN, SETUP):
        paths = pending.pop(key)
        if any(sha256(Path(p).read_bytes()).hexdigest() != key for p in paths):
            raise ValueError('copy changed')
        resolved[key] = dict(paths=paths, **inspect(Path(paths[0]), key, tool))
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  scope='Static entry roles only. No launches, delegated components or system prompts tested.',
                  resolved=resolved, companion=existing_dialog(root, pending), pending=pending, remaining=remaining)
    (root / 'entry-maintenance-20261221.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
