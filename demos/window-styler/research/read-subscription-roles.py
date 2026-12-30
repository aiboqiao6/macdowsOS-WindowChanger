"""Classify maintenance roles without inferring that dynamic prompts are absent."""
from hashlib import sha256
import json
from pathlib import Path
import sys


def classify(root):
    source = root / 'entry-driver-20261221.json'
    raw = source.read_bytes()
    report = json.loads(raw)
    prior = report
    for _ in range(2):
        data = (root / prior['source']).read_bytes()
        if sha256(data).hexdigest() != prior['sourceHash']:
            raise ValueError('inventory mismatch')
        prior = json.loads(data)
    markers = ['Global\\HeartbeatFinishedDBSFetch', 'HeartbeatCache.xml',
               'heartbeatAdapter.InstallKey() failed', 'heartbeatAdapter.ActivateKey() failed',
               'Microsoft.Office.Licensing.HeartbeatDaysBeforeExpDate']
    pending = report['pending']
    for key, paths in list(pending.items()):
        evidence = prior['evidence'][key]
        if evidence['templates'] or evidence['windowImports'] or not paths:
            continue
        for path in paths:
            image = Path(path).read_bytes()
            if sha256(image).hexdigest() != key:
                raise ValueError('candidate changed')
            if not all(marker.encode('utf-16le') in image for marker in markers):
                break
        else:
            report['deferred'][key] = dict(role='subscription maintenance helper',
                paths=paths, markers=markers, mainWindowVerified=False,
                runtimeReview='External sign-in dialogs, notification UI and error prompts remain unverified.')
            del pending[key]
    report.update(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  remaining=dict(groups=len(pending), paths=sum(map(len, pending.values()))))
    (root / 'entry-subscription-20261221.json').write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf8')
    print('deferred', len(report['deferred']), 'remaining', report['remaining'])


if __name__ == '__main__':
    classify(Path(sys.argv[1]))
