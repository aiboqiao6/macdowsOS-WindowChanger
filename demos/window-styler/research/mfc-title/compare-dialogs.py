"""Compare native dialog signatures with the local shared MFC resources, without executing the samples."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
layouts = runpy.run_path(str(here.parent / 'read-dialog-layouts.py'))


def dialogs(path):
    entries = {}
    def collect(_, data):
        if layouts['resources']['dialog_kind'](data) != 'system-caption':
            return
        controls = []
        info = layouts['describe'](data, controls=controls)
        extended = data.startswith(b'\x01\x00\xff\xff')
        style, = struct.unpack_from('<I', data, 12 if extended else 0)
        key = (info['host'], style, tuple(sorted(controls)))
        entries.setdefault(key, []).append(hashlib.sha256(data).hexdigest())
    report = layouts['resources']['reader'](on_dialog=collect)(path)
    if report.get('error') or report['warnings']:
        raise ValueError(report)
    return entries


def compare(batch):
    reference = Path('C:/Windows/System32/mfc140u.dll')
    stock = dialogs(reference)
    rows = {}
    for item in json.loads(batch.read_bytes())['records']:
        if not item.get('resources', {}).get('templates', {}).get('system-caption'):
            continue
        path = Path(item['paths'][0])
        with path.open('rb') as stream:
            if hashlib.file_digest(stream, 'sha256').hexdigest() != item['sha256']:
                raise ValueError('changed entry point')
        for key, resources in dialogs(path).items():
            host, style, controls = key
            row = rows.setdefault(key, dict(host=host, style=hex(style), controls=controls,
                                           stock=stock.get(key, []), sources={}))
            row['sources'][item['sha256']] = resources
    return dict(reference=str(reference), scope='Dialog style, host, direct IDs, classes and child styles only.',
                roles=list(rows.values()))


if __name__ == '__main__':
    result = compare(Path(sys.argv[1]))
    with Path(sys.argv[2]).open('x', encoding='utf8') as stream:
        json.dump(result, stream, indent=2)
        stream.write('\n')
    for item in result['roles']:
        print(item['style'], len(item['sources']), len(item['stock']), [c[0] for c in item['controls']][:5])
