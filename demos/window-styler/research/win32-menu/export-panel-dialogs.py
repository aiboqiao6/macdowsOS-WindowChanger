"""Export one representative per previously unseen control-panel title structure."""
from pathlib import Path
import argparse
import json
import os
import runpy
from hashlib import sha256
from collections import defaultdict

base = Path(__file__).resolve().parent
api = runpy.run_path(str(base.parent / 'read-dialog-companions.py'))
stock = runpy.run_path(str(base / 'screen-dialog-sets.py'))['stock']


def role(row):
    # Owner-draw policy, frame style and presence of each standard control
    # affect title ownership. Repeated labels do not create a new title.
    return (int(row['style'], 16) & 0xc0cf0480, row['ex'], row['menu'],
            tuple(sorted(row['children'])), bool(row['customButtons']))


def export(out, inventories):
    out.mkdir(parents=True)
    old = [r for inv in inventories for r in json.loads(inv.read_bytes())['templates']]
    roots = {str(p): {} for p in (Path(os.environ['WINDIR']) / 'System32').glob('*.cpl')}
    report = api['scan'](roots, {'templates':old}, system=True)
    if report['warnings']:
        raise ValueError(report['warnings'])
    known = {role(r) for r in old}
    pending = defaultdict(dict)
    groups = {}
    for row in report['templates']:
        key = role(row)
        if key in known or row['menu'] or set(row['children']) - stock:
            continue
        # The overlapped min/max templates have a separate exercise path.
        if not key[0] & 0x80000000:
            continue
        if key not in groups:
            groups[key] = dict(sample=row, sources=[])
            pending[Path(row['path'])][row['sha256']] = row
        name = Path(row['path']).name
        if name not in groups[key]['sources']:
            groups[key]['sources'].append(name)
    sets = defaultdict(dict)
    def collect(path, raw):
        digest = sha256(raw).hexdigest()
        if digest not in pending[path]:
            return
        row = pending[path].pop(digest)
        name = digest + '.dlg'
        (out / name).write_bytes(raw)
        controls = set(row['children'])
        test = ('controls' if controls & {'msctls_trackbar32','systreeview32','msctls_updown32'}
                else 'plain')
        sets[test][digest] = name
    reader = api['resources']['reader'](on_dialog=collect)
    for path in pending:
        reader(path)
        if pending[path]:
            raise ValueError(f'Resource changed: {path}')
    for key, value in sets.items():
        (out / (key + '.json')).write_text(json.dumps(value, indent=2))
    (out / 'inventory.json').write_text(json.dumps(list(groups.values()), indent=2))
    print('files',report['files'],'captions',report['captions'],'prior signatures',len(known),
          'representatives',len(groups), {k:len(v) for k,v in sets.items()})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('baseline',type=Path,nargs='+')
    args = parser.parse_args()
    export(args.output,args.baseline)
