"""Group current native dialog entries by exact page resources without starting any application."""
from pathlib import Path
from hashlib import file_digest, sha256
import argparse
import json
import runpy
import struct

api = runpy.run_path(str(Path(__file__).with_name('read-packaged-ui.py')))
dialogs = api['dialogs']


def scan(inventory):
    groups, resources, changed = {}, {}, []
    for entry in json.loads(inventory.read_text(encoding='utf-8-sig'))['assigned']:
        paths = []
        for name in entry['paths']:
            path = Path(name)
            try:
                with path.open('rb') as stream:
                    current = file_digest(stream, 'sha256').hexdigest()
            except OSError as exc:
                changed.append(dict(path=name, error=str(exc)))
                continue
            if current != entry['sha256']:
                changed.append(dict(path=name, current=current, previous=entry['sha256']))
            else:
                paths.append(name)
        if not paths:
            continue
        ids = []

        def record(_, data):
            if not any(data):
                return
            key = sha256(data).hexdigest()
            ids.append(key)
            if key not in resources:
                flags, = struct.unpack_from('<I', data, 12 if data.startswith(b'\x01\x00\xff\xff') else 0)
                resources[key] = dict(style=hex(flags), **dialogs['describe'](data))

        result = api['inspect_module'](Path(paths[0]), dialogs['resources']['reader'](on_dialog=record))
        if result.get('error') or result.get('warnings') or len(ids) != sum(entry['templates'].values()):
            raise ValueError('Incomplete resources for ' + paths[0])
        # Preserve order and repetitions. Do not infer that equivalent resources imply identical main windows.
        group = groups.setdefault(tuple(ids), dict(resources=ids, entries=[]))
        item = dict(image=entry['sha256'], machine=entry['machine'], paths=paths, functions=entry['functions'])
        if entry['roles'] == ['Win32 property page']:
            builders = []
            for name in paths:
                builder = Path(name).with_name('bdist_wininst.py')
                if builder.is_file():
                    data = builder.read_bytes()
                    if all(token in data for token in (b'file.write(self.get_exe_bytes())', b'wininst-%.1f%s.exe',
                                                       b'file.write(open(arcname, "rb").read())')):
                        builders.append(dict(path=str(builder), sha256=sha256(data).hexdigest()))
            item['packagingScripts'] = builders
        group['entries'].append(item)
    entries = [item for group in groups.values() for item in group['entries']]
    return dict(summary=dict(images=len(entries), paths=sum(len(item['paths']) for item in entries),
                             exactSets=len(groups), templates=len(resources), changedPaths=len(changed)),
                source=inventory.name, sets=list(groups.values()), templates=resources, changed=changed)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    report = scan(args.inventory)
    with args.output.open('x', encoding='utf8') as output:
        json.dump(report, output, ensure_ascii=False, indent=2)
    print(report['summary'])
    for group in report['sets']:
        print(len(group['entries']), sum(len(item.get('packagingScripts', [])) for item in group['entries']),
              len(group['resources']), Path(group['entries'][0]['paths'][0]).name)
