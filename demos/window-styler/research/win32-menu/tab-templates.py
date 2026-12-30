"""Read inert dialog templates for one representative of each tabbed shell."""
from hashlib import sha256
import json
from pathlib import Path
import runpy
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

here = Path(__file__).resolve().parent
inventory = here.parents[1] / 'out/framework-inventory-20261212/shared-hosts/packaged-ui-by-source.json'
packaged = runpy.run_path(str(here.parent / 'read-packaged-ui.py'))
layout = packaged['dialogs']
tool = Path('C:/Program Files/7-Zip/7z.exe')


def collect(folder):
    folder.mkdir(exist_ok=True, parents=True)
    groups = {}
    for sample in json.loads(inventory.read_bytes())['records']:
        for member in sample['members']:
            matches = [item for item in member['dialogs'] if item['frame'] == 'system-caption+min'
                       and item['host'] == '#32770' and item['children'].get('systabcontrol32')]
            if len(matches) != 1:
                continue
            key = json.dumps(member['dialogs'], sort_keys=True)
            if key in groups:
                groups[key]['equivalent'].append(member['sha256'])
                continue
            archive = Path(sample['path'])
            if sha256(archive.read_bytes()).hexdigest() != sample['sha256']:
                raise ValueError('Inventory has changed')
            data = subprocess.run([str(tool), 'x', '-spd', '-so', '--', str(archive), member['name']],
                                  check=True, timeout=20, stdout=subprocess.PIPE).stdout
            if len(data) != member['size'] or sha256(data).hexdigest() != member['sha256']:
                raise ValueError('Unexpected member')
            group = groups[key] = dict(source=sample['sha256'], representative=member['sha256'],
                                       equivalent=[], templates=[])
            def record(_, raw):
                if not any(raw):
                    return
                controls = []
                shape = layout['describe'](raw, controls=controls)
                if not shape['frame'].startswith('system-caption'):
                    return
                style, = struct.unpack_from('<I', raw, 12 if raw.startswith(bytes.fromhex('0100ffff')) else 0)
                item = dict(style=hex(style), controls=shape['children'], digest=sha256(raw).hexdigest())
                group['templates'].append(item)
                child = shape['children']
                tabs = set(child) == {'button', 'systabcontrol32', 'static'}
                choice = (child == {'button': 3, 'listbox': 1, 'static': 1} and
                          {n for n, cls, flags in controls if cls == 'button'} >= {1, 2} and
                          all(cls != 'listbox' or not flags & 0x2030 for n, cls, flags in controls))
                if (shape['host'] == '#32770' and not shape['ownerDrawButtons']
                        and set(child) <= {'button', 'static', 'edit', 'listbox', 'systabcontrol32'}):
                    item['role'] = ('tabs' if tabs else 'choice' if choice else 'empty' if not child
                                    else 'edits' if 'edit' in child else 'summary' if set(child) == {'button', 'static'}
                                    else 'unclassified')
                    item['resource'] = item['digest'][:16] + '.dlg'
                    item['ids'] = [(n, cls, hex(flags)) for n, cls, flags in controls]
                    (folder / item['resource']).write_bytes(raw)
            with TemporaryDirectory(dir=folder) as tmp:
                file = Path(tmp) / 'resources.bin'
                file.write_bytes(data)
                result = packaged['inspect_module'](file, layout['resources']['reader'](on_dialog=record))
                if result.get('error') or result.get('warnings'):
                    raise ValueError(result)
    report = dict(scope='System dialog templates only. No launcher or packaged executable run.',
                  groups=list(groups.values()))
    (folder / 'templates.json').write_text(json.dumps(report, indent=2) + chr(10), encoding='utf-8')


if __name__ == '__main__':
    collect(Path(sys.argv[1]))
