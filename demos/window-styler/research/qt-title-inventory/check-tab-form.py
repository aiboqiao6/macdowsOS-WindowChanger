"""Check the installed Qt standalone tab form without invoking its business commands."""
from pathlib import Path
import json
import sys


def inspect(folder):
    source, = folder.glob('*.json')
    data = json.loads(source.read_text(encoding='utf-8-sig'))
    assert data['hr'] == 0 and not data['navigationFailures'] and not data['exhausted']
    rows = data['elements']
    root = rows[0]
    tabs, = (r for r in rows if r['class'] == 'QTabWidget' and r['parent'] == root['id'])
    ids = {root['id']: 0}
    body = []
    for row in rows:
        if row is tabs or row['parent'] in ids and row['parent'] != root['id']:
            ids[row['id']] = len(ids)
            body.append((ids[row['parent']], row['class'], row['controlType'], row['offscreen'], row.get('enabled')))
    assert any(r[1] == 'QPushButton' for r in body)
    native = [r['controlType'] for r in rows if r['id'] not in ids]
    return data['pid'], body, native


run = Path(sys.argv[1])
log = (run / 'desktop.log').read_text(encoding='utf-8-sig')
assert all(item in log for item in ('ownedAtShowNotification=1', 'adapter=256', 'originalLayoutReady=1',
                                    'originalsVisible=0 originalsEnabled=0 count=4', 'restored=1 aliveOwned=1',
                                    'exitedAfterClose=1', 'failures=0;', 'child-exit=0;'))
pid, body, attached = inspect(run / 'layout/attached')
after, restored, native = inspect(run / 'layout/restored')
assert pid == after and body == restored
assert attached == [50010] + [50011] * 4 and native.count(50000) == 3 and native.count(50037) == 1
print(json.dumps(dict(pid=pid, sameTabTree=len(body), buttons=sum(r[1] == 'QPushButton' for r in body),
                      titleItems=attached.count(50011), restoredButtons=native.count(50000))))
