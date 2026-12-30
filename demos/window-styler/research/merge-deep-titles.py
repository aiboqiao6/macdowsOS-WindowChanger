"""Merge pending GUI hosts by image digest. Resource hints do not establish live title ownership."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import runpy


def merge(root, prior=None):
    def read(name):
        return json.loads((root / (name + '.json')).read_text('utf-8-sig'))

    base = read('directory-title-evidence')
    paths = {row['path'].casefold() for row in base['records']}
    if len(paths) != len(base['records']) or base['summary']['hashFailures']:
        raise ValueError('Invalid baseline')
    groups = {g['sha256']: dict(g, batches=['base']) for g in base['unresolvedGroups']}
    old = set(groups)
    proof = {g['sha256']: g['kind'] for g in read('directory-supplement/title-family-proof')['groups']}
    for name, family in [('../nim-ui-kit/structure', 'NIM Duilib'), ('directory-supplement/wpf-bundles', 'WPF bundle')]:
        proof.update({g['sha256']: family for g in read(name)['matched']})
    if not proof.keys() <= old:
        raise ValueError('Mixed baseline evidence')
    direct = Counter()
    gui = base['summary']['bySubsystem']['WindowsGui']
    for batch in ('deeper', 'remaining'):
        data = read(batch + '-imports')
        if data['inventoryTime'] != base['capturedAt']:
            raise ValueError('Mixed inventories')
        for row in data['records']:
            key = row['path'].casefold()
            if key in paths:
                raise ValueError('Repeated path')
            paths.add(key)
            gui += 1
            # A managed sidecar only applies to its own path, even for identical launchers.
            if row['families']:
                direct[' + '.join(row['families'])] += 1
                continue
            digest = row['sha256'].lower()
            group = groups.setdefault(digest, dict(sha256=digest, machine=row['machine'], paths=[], batches=[]))
            if group['machine'] != row['machine']:
                raise ValueError('Conflicting architecture')
            group['paths'].append(row['path'])
            if batch not in group['batches']:
                group['batches'].append(batch)
        if (len(paths), gui) != (data['summary']['combinedPaths'], data['summary']['combinedGui']):
            raise ValueError('Inconsistent totals')
    inspect = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))['reader']()
    local = runpy.run_path(str(Path(__file__).with_name('read-unclassified-titles.py')))['local']
    excluded = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))['excluded']
    todo = [g for key, g in groups.items() if key not in proof]
    new = [g for g in todo if g['sha256'] not in old]
    cache = {}
    if prior:
        history = json.loads(prior.read_text('utf-8-sig'))
        if history['capturedAt'] != base['capturedAt']:
            raise ValueError('Mismatched cache')
        cache = {g['sha256']: g['templates'] for g in history['unresolvedGroups'] if 'templates' in g}
    errors, kinds = [], Counter()
    for group in new:
        if group['sha256'] in cache:
            group['templates'] = cache[group['sha256']]
            kinds.update(group['templates'].keys())
            continue
        reason = 'unavailable'
        for path in map(Path, group['paths']):
            try:
                if not local(path) or excluded(path.lstat()):
                    reason = 'nonlocal'
                    continue
                with path.open('rb') as stream:
                    if hashlib.file_digest(stream, 'sha256').hexdigest() != group['sha256']:
                        reason = 'hash changed'
                        continue
                evidence = inspect(path)
                if 'error' in evidence or evidence['warnings']:
                    reason = evidence
                    continue
                group['templates'] = evidence['templates']
                kinds.update(group['templates'].keys())
                break
            except OSError as exc:
                reason = str(exc)
                continue
        else:
            errors.append([group['sha256'], reason])
    summary = dict(paths=len(paths), gui=gui, extraDirectPaths=sum(direct.values()), byDirectFamily=direct,
                   mergedBeforePriorProof=len(groups), previouslyConfirmed=len(proof),
                   pendingGroups=len(todo), pendingPaths=sum(len(g['paths']) for g in todo),
                   newPendingGroups=len(new), withTemplates=sum(bool(g.get('templates')) for g in new),
                   systemCaption=sum(any(k.startswith('system-caption') for k in g.get('templates', {})) for g in new),
                   byTemplate=kinds, errors=len(errors))
    return dict(capturedAt=base['capturedAt'], summary=summary, previousProof=proof,
                unresolvedGroups=todo, unreadable=errors,
                note='Groups without a family or launch-role assignment. No runtime verification inferred.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--reuse', type=Path)
    args = parser.parse_args()
    result = merge(args.folder, args.reuse)
    with args.output.open('x', encoding='utf-8') as target:
        json.dump(result, target, indent=2, ensure_ascii=False)
        target.write('\n')
    print(json.dumps(result['summary']))
