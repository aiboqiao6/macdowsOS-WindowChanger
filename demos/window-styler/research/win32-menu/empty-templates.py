"""Inventory initially childless dialog frames using the existing resource-only loader."""
from pathlib import Path
from hashlib import sha256
import json
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
api = runpy.run_path(str(here.parent / 'read-packaged-ui.py'))
layout = api['dialogs']


def collect(base, output):
    output.mkdir(parents=True, exist_ok=False)
    sources = set()
    for report in sorted(base.rglob('dialog-layouts.json')):
        for group in json.loads(report.read_bytes())['groups']:
            if group['frame'].startswith('system-caption') and not group['children']:
                sources.update(Path(name) for name in group['files'])
    extra = json.loads((base/'shared-hosts/pending-title-resources.json').read_bytes())['modules']
    for name, module in extra.items():
        if any(not r['children'] and r['frame'].startswith('system-caption')
               for r in module.get('dialogLayouts', [])):
            sources.add(Path(name))
    results, errors = {}, []
    for path in sorted(sources):
        def record(_, raw):
            if not any(raw):
                return
            extended = raw.startswith(b'\x01\x00\xff\xff')
            ex, style, count = struct.unpack_from('<IIH', raw, 8 if extended else 0)
            if not extended:
                style, ex = ex, style
            if count:
                return
            shape = layout['describe'](raw)
            if not shape['frame'].startswith('system-caption'):
                return
            digest = sha256(raw).hexdigest()
            row = results.setdefault(digest, dict(style=hex(style), ex=hex(ex), size=len(raw),
                 extended=extended, hasMenu=bool(struct.unpack_from('<H', raw, 26 if extended else 18)[0]),
                 layout=shape, sources=[]))
            row['sources'].append(str(path))
            if not row['hasMenu']:
                (output/(digest+'.dlg')).write_bytes(raw)
        try:
            api['safe_size'](path)
            report=api['inspect_module'](path,layout['resources']['reader'](on_dialog=record))
            if report.get('error') or report.get('warnings'):
                errors.append([str(path),report])
        except (OSError,ValueError) as exc:
            errors.append([str(path),str(exc)])
    report=dict(scope='Resource templates only. No program started or dynamic frame inferred.',
                images=len(sources), templates=results, errors=errors)
    (output/'resources.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n',encoding='utf8')
    print('images',len(sources),'distinct',len(results),'errors',len(errors))
    for digest,row in results.items():
        print(digest[:10],row['style'],row['ex'],row['size'],row['layout']['host'],
              ', '.join(Path(s).name for s in row['sources']))


if __name__ == '__main__':
    collect(Path(sys.argv[1]), Path(sys.argv[2]))

