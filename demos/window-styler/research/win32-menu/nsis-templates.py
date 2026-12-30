"""Select one inert top-level NSIS dialog resource per native control layout."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys


here = Path(__file__).resolve().parent
layouts = runpy.run_path(str(here.parent / 'read-dialog-layouts.py'))
base = here.parents[1] / 'out/framework-inventory-20261212'


def candidates():
    for batch in (base, base / 'directory-supplement'):
        for row in json.loads((batch / 'dialog-layouts.json').read_bytes())['groups']:
            children = row['children']
            if (row['host'] == '#32770' and row['frame'] == 'system-caption+min' and
                    set(children) == {'button', 'static'} and children['button'] == 3):
                yield from map(Path, row['files'])
    for row in json.loads((base / 'full-depth-markers.json').read_bytes())['matches']:
        if 'NullsoftInst' in row['markers'].get('NSIS', []):
            yield Path(row['path'])
    for row in json.loads((base / 'portable-frames-20261219.json').read_bytes())['records']:
        if row['resources']['templates'].get('system-caption+min'):
            yield Path(row['path'])


def collect(folder, inputs=None):
    folder.mkdir(parents=True, exist_ok=True)
    groups, skipped = {}, []
    paths = set(candidates() if inputs is None else inputs)
    machines = {}
    for path in sorted(paths):
        with path.open('rb') as stream:
            header = stream.read(512 * 1024)
        if b'\xef\xbe\xad\xdeNullsoftInst' not in header:
            skipped.append(path.name)
            continue
        pe, = struct.unpack_from('<I', header, 0x3c)
        if header[pe:pe+4] != b'PE\0\0':
            raise ValueError('invalid PE')
        machines[path] = hex(struct.unpack_from('<H', header, pe + 4)[0])

        def dialog(file, raw):
            controls = []
            info = layouts['describe'](raw, controls=controls)
            if info['frame'] != 'system-caption+min':
                return
            extended = raw[:4] == b'\x01\x00\xff\xff'
            style, = struct.unpack_from('<I', raw, 12 if extended else 0)
            # Never replay a registered application class or load a menu.
            offset = 26 if extended else 18
            if (raw[offset:offset+4] != bytes(4) or info['host'] != '#32770' or
                    set(info['children']) != {'button', 'static'} or info['ownerDrawButtons']):
                raise ValueError('unexpected wizard layout')
            signature = (style, tuple(sorted((cid, kind, flags & 31) for cid, kind, flags in controls)))
            if signature not in groups:
                ident = 'dialog-' + str(len(groups)+1) + '.bin'
                (folder / ident).write_bytes(raw)
                groups[signature] = dict(resource=ident, style=hex(style), children=info['children'],
                                         controls=signature[1], samples=[])
            groups[signature]['samples'].append(dict(path=str(file), machine=machines[file],
                                                     templateSha256=hashlib.sha256(raw).hexdigest()))

        result = layouts['resources']['reader'](on_dialog=dialog)(path)
        if result.get('error') or result['warnings']:
            raise ValueError((path, result))

    records = list(groups.values())
    report = dict(scope='NSIS signature and system dialog templates only. No application launched or payload extracted.',
                  paths=len(paths), identified=len(machines), skipped=skipped, groups=records)
    (folder / 'resources.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n',encoding='utf8')
    print('candidates',len(paths),'NSIS',len(machines),'groups',len(records),'other',skipped)
    for row in records:
        print(row['resource'], row['style'],len(row['samples']),row['controls'])


if __name__ == '__main__':
    collect(Path(sys.argv[1]))
