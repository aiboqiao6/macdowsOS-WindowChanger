"""Verify anonymous scanner captures against the same classifier used by the desktop report."""
import argparse
from collections import Counter
import json
from pathlib import Path
import runpy


def verify(snapshot, mode):
    report = runpy.run_path(str(Path(__file__).with_name('device-owner-report.py')))
    commands = mode == 'commands'
    names = report['COMMAND_SHEETS' if commands else 'OPTION_PANELS']
    rows = json.loads(snapshot.read_bytes())['Types']
    counts = Counter()
    hidden = 0
    for row in rows:
        if row['ClassName'] != '#32770':
            continue
        n = row['Observations']
        if row['Visible'] or report['desktop'](row, {}, True)[0] != '非标题候选':
            raise ValueError('Hidden fixture counted as a desktop candidate')
        hidden += n
        status, group, reason = report['desktop'](dict(row, Visible=True, CloakFlags=0), {}, True)
        if status != '自动候选':
            counts['excluded'] += n
            continue
        key = row.get('CommandSheet') if commands else (
            int(row['FrameStyle'].split(':')[0], 16), row.get('OptionPanel'))
        if group != '09' or key not in names or names[key] not in reason:
            raise ValueError(f'Unexpected classification: {key}, {reason}')
        counts[names[key]] += n
    expected = Counter(names.values())
    if not commands:
        expected[names[0xcf0000, 'icons label push push split']] += 1
    expected['excluded'] = 2
    if counts != expected:
        raise ValueError(f'Missing {expected-counts}, unexpected {counts-expected}')
    return dict(source=snapshot.name, simulation='offline visibility only',
                hiddenExcluded=hidden, results=counts)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshot', type=Path)
    parser.add_argument('mode', choices=['commands', 'options'])
    args = parser.parse_args()
    print(json.dumps(verify(**vars(args)), indent=2, ensure_ascii=False))
