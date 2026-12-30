"""Separate background roles from open window questions. No candidate is launched."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import subprocess
import sys

resources = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))
window = re.compile(r'\b(?:CreateWindowEx|RegisterClass(?:Ex)?|(?:CreateDialog|DialogBox)(?:Indirect)?Param|'
                    r'MessageBox(?:Ex|Indirect)?|PropertySheet|DispatchMessage|ShowWindow(?:Async)?|'
                    r'TaskDialog(?:Indirect)?|GetOpenFileName|GetSaveFileName)[AW]?\b')
roles = [
    ('restricted background module', r'Windows Defender Advanced Threat Protection .*module|immune-agent|Antimalware Service Executable'),
    ('browser messaging host', r'Browser Protection Native Messaging Host'),
    ('copy worker', r'Microsoft Malware Protection Copy Accelerator Utility'),
    ('virtualization helper', r'Microsoft Application Virtualization Injector'),
]


def main(root, tool):
    source = root / 'entry-maintenance-20261221.json'
    raw = source.read_bytes()
    previous = json.loads(raw)
    prior = json.loads((root.parents[1] / 'entry-static-pair1/replay.json').read_bytes())
    details = json.loads(sys.stdin.buffer.read().decode('utf-8-sig'))
    separate, pending, evidence = {}, {}, {}
    for key, paths in previous['pending'].items():
        if any(sha256(Path(p).read_bytes()).hexdigest() != key for p in paths):
            raise ValueError('inventory changed')
        path = Path(paths[0])
        templates = []
        res = resources['reader'](on_dialog=lambda _, b: templates.append(sha256(b).hexdigest()))(path)
        if res.get('error') or res['warnings']:
            raise ValueError(path)
        imports = subprocess.check_output([tool, '/nologo', '/imports', str(path)]).decode('latin1')
        hints = sorted(set(window.findall(imports)))
        desc = details[key] or ''
        role = next((name for name, pattern in roles if re.fullmatch(pattern, desc)), None)
        evidence[key] = row = dict(description=desc, templates=templates, windowImports=hints,
                                   mainWindowVerified=False)
        if key == prior['image'] and sorted(templates) == sorted(t['sha256'] for t in prior['templates']):
            row['resourceReplay'] = 'entry-static-pair1/replay.json'
        if key == previous['companion']['entry']:
            row['companion'] = previous['companion']
        if role and not templates and not res.get('templates') and not hints:
            separate[key] = dict(role=role, paths=paths)
        else:
            pending[key] = paths
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  scope='Version metadata and direct UI hints only. Deferred roles still require review if a window appears.',
                  deferred=separate, evidence=evidence, pending=pending, remaining=remaining)
    (root / 'entry-background-20261221.json').write_text(
        json.dumps(report, indent=2, ensure_ascii=False)+'\n', encoding='utf8')
    print(Counter(v['role'] for v in separate.values()), remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
