"""Check only GUI entry points without a family. Never load the target."""
import argparse
import json
import runpy
from pathlib import Path

def scan(report, tool, output):
    helpers = runpy.run_path(str(Path(__file__).with_name('device-owner-evidence.py')))
    current = json.loads(report.read_bytes())
    images = {}
    for row in current['paths']:
        if row['kind'] != 'gui' or row.get('groups') or row.get('group') == 'Compiled XAML':
            continue
        key = row['sha256']
        if key in images:
            continue
        f = Path(row['path'])
        if helpers['digest'](f) != key:
            raise ValueError('Changed entry: ' + str(f))
        images[key] = helpers['image'](f, tool)
    output.write_text(json.dumps(dict(capturedAt=current['capturedAt'], images=images),
                                 ensure_ascii=False, indent=2), encoding='utf8')
    print(len(images), 'distinct images')

if __name__ == '__main__':
    args = argparse.ArgumentParser()
    args.add_argument('report', type=Path)
    args.add_argument('tool', type=Path)
    args.add_argument('output', type=Path)
    scan(**vars(args.parse_args()))
