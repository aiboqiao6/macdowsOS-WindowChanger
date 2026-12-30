"""Join driver file lists to the open window inventory without launching a driver."""
from hashlib import sha256
import json
from pathlib import Path
import re
import sys


def deployment(path):
    for inf in path.parent.parent.glob('*.inf'):
        raw = inf.read_bytes()
        lines = raw.decode('utf-16' if raw.startswith(b'\xff\xfe') else 'latin1').splitlines()
        section = ''
        display = False
        matches = {}
        for number, line in enumerate(lines, 1):
            text = line.partition(';')[0].strip().casefold()
            if text.startswith('[') and text.endswith(']'):
                section = text[1:-1]
            elif section == 'version' and re.fullmatch(r'class\s*=\s*display', text):
                display = True
            elif section in ('ds.system32', 'ds.syswow64', 'sourcedisksfiles'):
                if re.split('[,=]', text, maxsplit=1)[0].strip() == path.name.casefold():
                    matches[section] = number
        if display and 'sourcedisksfiles' in matches and len(matches) == 2:
            return dict(file=str(inf), sha256=sha256(raw).hexdigest(), sections=matches)


def main(root):
    source = root / 'entry-helper-20261221.json'
    raw = source.read_bytes()
    report = json.loads(raw)
    baseline = (root / report['source']).read_bytes()
    if sha256(baseline).hexdigest() != report['sourceHash']:
        raise ValueError('inventory mismatch')
    evidence = json.loads(baseline)['evidence']
    markers = ['AiLdaAppStatusInfo', r'SOFTWARE\AMD\EEU', 'amdgfxinfo32.dll', 'amdgfxinfo64.dll']
    for key, paths in list(report['pending'].items()):
        info = evidence[key]
        if info['templates'] or info['windowImports']:
            continue
        records = []
        for name in paths:
            path = Path(name)
            data = path.read_bytes()
            if sha256(data).hexdigest() != key:
                raise ValueError('candidate changed')
            if not all(m.encode() in data or m.encode('utf-16le') in data for m in markers):
                break
            record = deployment(path)
            if not record:
                break
            records.append(record)
        if records and len(records) == len(paths):
            report['deferred'][key] = dict(role='display driver application status helper',
                markers=markers, paths=paths, deployment=records, mainWindowVerified=False,
                runtimeReview='Dynamic dialogs including runtime error messages remain unverified.')
            del report['pending'][key]
    pending = report['pending']
    report.update(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  remaining=dict(groups=len(pending), paths=sum(map(len, pending.values()))))
    (root / 'entry-driver-20261221.json').write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf8')
    print('deferred', len(report['deferred']), 'remaining', report['remaining'])


if __name__ == '__main__':
    main(Path(sys.argv[1]))
