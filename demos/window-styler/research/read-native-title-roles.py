"""Correlate native dialog roles with matching UI imports, without starting programs."""
from collections import Counter, defaultdict
import argparse
import hashlib
import json
from pathlib import Path
import runpy


def read(path):
    return json.loads(path.read_text('utf-8-sig'))


def review(folder):
    here = Path(__file__).parent
    source = read(folder/'shared-hosts/entry-roles.json')
    stamp = source['capturedAt']
    imports, cache = {}, defaultdict(list)
    for base in (folder, folder/'directory-supplement', folder/'shared-hosts'):
        entry = read(base/'ui-entrypoints.json')
        if entry['inventoryTime'] != stamp:
            raise ValueError('mixed inventory')
        for original in entry['records']:
            key = original['sha256'].lower()
            if key in imports:
                raise ValueError('duplicate entry scan')
            imports[key] = original
        if base == folder/'shared-hosts':
            continue
        shapes = read(base/'dialog-layouts.json')
        if shapes['inventoryTime'] != stamp:
            raise ValueError('mixed dialog evidence')
        failed = {e['file'] for e in shapes['errors']}
        for item in shapes['groups']:
            shape = {k: v for k, v in item.items() if k not in ('count', 'files', 'layoutVerified')}
            for name in item['files']:
                if name not in failed:
                    cache[name].append(shape)

    api = runpy.run_path(str(here/'read-dialog-layouts.py'))
    local = runpy.run_path(str(here/'read-unclassified-titles.py'))['local']
    excluded = runpy.run_path(str(here/'read-software-directories.py'))['excluded']
    def consume(path, data):
        if any(data):
            collected.append(api['describe'](data))
    inspect = api['resources']['reader'](on_dialog=consume)
    groups, pending, assigned, failures, hints = {}, [], [], [], []
    reused = checked = 0
    for row in source['unresolvedGroups']:
        key = row['sha256'].lower()
        entry = imports[key]
        if entry['machine'] != row['machine'] or not set(row['paths']).intersection(entry['paths']):
            raise ValueError('UI report mismatch')
        evidence = entry['hints']
        if 'service-dispatch' in evidence:
            hints.append(dict(sha256=key, otherImports=sorted(set(evidence)-{'service-dispatch'})))
        shapes = next((cache[name] for name in row['paths'] if name in cache), [])
        if shapes:
            reused += 1
        elif row.get('templates'):
            checked += 1
            collected = []
            try:
                path = Path(row['paths'][0])
                if not local(path) or excluded(path.lstat()):
                    raise ValueError('unavailable')
                with path.open('rb') as f:
                    if hashlib.file_digest(f, 'sha256').hexdigest() != key:
                        raise ValueError('different version')
                result = inspect(path)
                if result.get('error') or result.get('warnings') or result['templates'] != row['templates']:
                    raise ValueError(str(result))
                shapes = collected
            except (OSError, ValueError) as exc:
                failures.append(dict(sha256=key, reason=str(exc)))
        roles = set()
        for shape in shapes:
            signature = json.dumps(shape, sort_keys=True)
            group = groups.setdefault(signature, dict(**shape, hashes=[], layoutVerified=False))
            if key not in group['hashes']:
                group['hashes'].append(key)
            if shape['host'] != '#32770' or shape['titleClassHints'] or shape['containerHints']:
                continue
            if shape['frame'].startswith('system-caption') and 'dialog-template' in evidence:
                roles.add('Win32 dialog with system caption')
            if shape['frame'] == 'embedded-page' and 'property-sheet' in evidence:
                roles.add('Win32 property page')
        if roles:
            assigned.append(dict(**row, roles=sorted(roles), layoutVerified=False,
                                 functions={k: evidence[k] for k in ('dialog-template','property-sheet') if k in evidence}))
        else:
            pending.append(row)
    def pairs(records):
        return {(item['sha256'], p) for item in records for p in item['paths']}
    if pairs(assigned) & pairs(pending) or pairs(assigned) | pairs(pending) != pairs(source['unresolvedGroups']):
        raise ValueError('entry partition')
    summary = dict(inputGroups=len(source['unresolvedGroups']), reusedLayoutGroups=reused,
                   checkedLayoutGroups=checked, structuralGroups=len(groups),
                   frames=Counter(x['frame'] for x in groups.values()),
                   titleHints=sum(bool(x['titleClassHints']) for x in groups.values()),
                   containerHints=sum(bool(x['containerHints']) for x in groups.values()),
                   serviceDispatchHints=len(hints), assignedGroups=len(assigned), assignedPaths=len(pairs(assigned)),
                   byRole=Counter(' + '.join(x['roles']) for x in assigned),
                   pendingGroups=len(pending), pendingPaths=len(pairs(pending)), errors=len(failures))
    return dict(capturedAt=stamp, summary=summary, assigned=assigned, unresolvedGroups=pending,
                shapes=list(groups.values()), errors=failures, serviceDispatchHints=hints,
                note='Evidence is limited to declared dialog/page roles. Main windows and dynamically created '
                     'titles remain unverified for every group. Dispatcher imports alone do not classify a host.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    folder = parser.parse_args().folder
    result = review(folder)
    (folder/'shared-hosts/native-dialog-roles.json').write_text(
        json.dumps(result, indent=2, ensure_ascii=False)+'\n', encoding='utf-8')
    print(result['summary'], result['errors'][:2])
