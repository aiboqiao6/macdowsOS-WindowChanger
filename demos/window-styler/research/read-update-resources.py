"""Group a versioned maintenance dispatcher with its UI resources. Never launch it."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import runpy
import struct
import winreg

from pe_inspect import PE

here = Path(__file__).resolve().parent
out = here.parent / 'out'
root = out / 'framework-inventory-20261212/shared-hosts'
ui = runpy.run_path(str(here / 'read-packaged-ui.py'))
describe = ui['dialogs']['describe']


def directory(pe, index):
    start, size = pe.directories[index]
    return start, start + size


def names(pe, exports=False):
    def string(rva):
        return pe.image[rva:pe.image.index(0, rva)].decode('ascii')
    if pe.is64:
        raise ValueError('This inventory uses x86 launcher metadata')
    def word(pos):
        return struct.unpack_from('<I', pe.image, pos)[0]
    if exports:
        base, end = directory(pe, 0)
        if base:
            table = word(base + 32)
            for i in range(word(base + 24)):
                yield string(word(table + i * 4))
        return
    for index, step, off in [(1, 20, 0), (13, 32, 16)]:
        base, end = directory(pe, index)
        for pos in range(base, end, step):
            if not word(pos + (12 if index == 1 else 4)):
                break
            if index == 13 and word(pos) != 1:
                raise ValueError('Unexpected delay import format')
            t = word(pos + off) or word(pos + 16)
            while word(t):
                item = word(t)
                if item < 0x80000000:
                    yield string(item + 2)
                t += 4


def title_apis(api):
    return sorted(s for s in api if s.startswith(('CreateWindow', 'MessageBox', 'DialogBox',
        'CreateDialog', 'TaskDialog', 'RegisterClass', 'GetMessage', 'ShowWindow', 'DispatchMessage')))


def refresh_helpers(path):
    records = []
    for file in (path.parent.parent / 'CopilotUpdate.exe', path.with_name('CopilotUpdate.exe'),
                 path.with_name('MicrosoftEdgeUpdateCore.exe'), path.with_name('MicrosoftEdgeUpdateSetup.exe')):
        if not file.is_file():
            continue
        pe = PE(file)
        api = set(names(pe))
        calls = title_apis(api)
        info = ui['resource_shape'](pe.raw)
        if info['templates'] or set(calls) - {'MessageBoxW'}:
            raise ValueError(('Review helper title', file, calls))
        forwards = (not calls and {'GetCommandLineW', 'CreateProcessW', 'WaitForSingleObject',
                     'GetExitCodeProcess'} <= api and path.name.encode('utf-16le') in pe.raw)
        records.append(dict(path=str(file), sha256=info['sha256'], windowImports=calls,
                            role='process forwarding' if forwards else 'system prompt candidate' if calls else 'unknown'))
    return records


def main(refresh=False):
    source = root / 'entry-subscription-20261221.json'
    raw = source.read_bytes()
    report = json.loads(raw)
    prior = json.loads((out / 'entry-popup1/replay.json').read_bytes())
    key = prior['image']
    path, = map(Path, report['pending'][key])
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'SOFTWARE\Microsoft\EdgeUpdate', 0,
                        winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as reg:
        version, launcher = [winreg.QueryValueEx(reg, prop)[0] for prop in ('version', 'path')]
    registered = Path(launcher)
    if (registered.parent != path.parent.parent or registered.name != path.name or
            not all(s.isascii() and s.isdecimal() for s in version.split('.')) or len(version.split('.')) != 4):
        raise ValueError('Unexpected registered installation')
    active = registered.parent / version / path.name
    if refresh:
        baseline = root / 'entry-update-resources-20261221.json'
        old = json.loads(baseline.read_bytes())
        if old['launchers'][-1]['sha256'] != key or Path(old['launchers'][-1]['path']) != path:
            raise ValueError('Inventory baseline mismatch')
        path = active
    elif active != path:
        raise ValueError('Maintenance version changed, use --refresh for a separate report')
    core = path.with_name('msedgeupdate.dll')
    markers = ['DllEntry','msedgeupdate.dll','MicrosoftEdgeUpdateSetup.exe','/selfrepair']
    entrypoints = []
    for file in [Path(launcher), path]:
        pe = PE(file)
        api = set(names(pe))
        calls = title_apis(api)
        meta = ui['resource_shape'](pe.raw)
        if (meta['templates'] or calls or not {'LoadLibraryExW','GetProcAddress'} <= api or
                not all(m.encode() in pe.raw or m.encode('utf-16le') in pe.raw for m in markers)):
            raise ValueError(('Review launcher UI', file, calls))
        entrypoints.append(dict(path=str(file), sha256=meta['sha256'], templates=meta['templates'],
                                windowImports=calls, markers=markers))
    if not refresh and key != entrypoints[-1]['sha256']:
        raise ValueError('Versioned launcher changed')
    pe = PE(core)
    calls = sorted(set(names(pe)) & {'CreateWindowExW','CreateDialogIndirectParamW','MessageBoxW'})
    if 'DllEntry' not in set(names(pe, True)) or not calls or ui['resource_shape'](pe.raw)['templates']:
        raise ValueError('Runtime contract changed')
    refs = {h for case in prior['representatives'] for h in case['templates']}
    if refresh:
        rtl = json.loads((out / 'entry-update-rtl1/replay.json').read_bytes())
        if rtl['image'] != key:
            raise ValueError('Unexpected RTL replay origin')
        refs.update(h for case in rtl['representatives'] for h in case['templates'])
    groups, resources = {}, {}
    def collect(_, data):
        digest = sha256(data).hexdigest()
        if digest not in groups:
            groups[digest] = dict(layout=describe(data), replay=digest in refs, count=0)
        groups[digest]['count'] += 1
        hashes.append(digest)
    reader = ui['dialogs']['resources']['reader'](on_dialog=collect)
    for resource in sorted(path.parent.glob('msedgeupdateres_*.dll')):
        hashes = []
        inv = ui['inspect_module'](resource, reader)
        if inv.get('error') or inv.get('warnings') or not hashes or sum(inv['templates'].values()) != len(hashes):
            raise ValueError((resource, inv))
        resources[resource.name] = dict(sha256=sha256(resource.read_bytes()).hexdigest(), templates=hashes)
    if not resources:
        raise ValueError('No localization modules')
    if not refresh and (resources[prior['representatives'][0]['sample']]['sha256'] != prior['resource']
                        or not refs <= groups.keys()):
        raise ValueError('Replayed templates no longer match')
    result = dict(source=source.name, sourceHash=sha256(raw).hexdigest(), version=version, launchers=entrypoints,
                  runtime=dict(path=str(core), sha256=sha256(pe.raw).hexdigest(), export='DllEntry', windowImports=calls),
                  files=len(resources), templates=sum(g['count'] for g in groups.values()), unique=len(groups),
                  frames=dict(Counter(g['layout']['frame'] for g in groups.values())),
                  groups=groups, resources=resources, scope='Static ownership only. Runtime controls and visible windows unconfirmed.')
    evidence = root / 'entry-update-resources-20261221.json'
    if refresh:
        # A signed resource DLL can change while all its RT_DIALOG records stay identical.
        # Reuse a replay only for an exact template match, never by file name or version.
        compared = old['resources']
        result['comparison'] = dict(baseline=baseline.name, previous=old['version'],
            filesChanged=sum(v['sha256'] != compared[k]['sha256'] for k, v in resources.items() if k in compared),
            changedTemplates=[k for k,v in resources.items() if v['templates'] != compared.get(k, {}).get('templates')],
            removedFiles=sorted(compared.keys() - resources.keys()),
            added=sorted(groups.keys() - old['groups'].keys()), removed=sorted(old['groups'].keys() - groups.keys()),
            exactReplayMatches=len(refs & groups.keys()))
        result['helpers'] = refresh_helpers(path)
        evidence = root / f'entry-update-resources-{version}.json'
        print(result['comparison'])
    evidence.write_text(json.dumps(result, indent=2, ensure_ascii=False)+'\n', encoding='utf8')
    print(result['files'], result['templates'], result['unique'], result['frames'], calls)
    print('templates without direct replay', len(set(groups) - refs))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--refresh', action='store_true', help='compare the registered version to the original inventory')
    main(parser.parse_args().refresh)
