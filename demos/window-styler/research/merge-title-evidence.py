"""Combine existing snapshots. Only the remaining GUI binaries need a local file read."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import runpy


def read(root, name, stamp=None):
    data = json.loads((root / (name + '.json')).read_text(encoding='utf-8-sig'))
    if stamp and data.get('capturedAt', data.get('inventoryTime')) != stamp:
        raise ValueError(f'{root}/{name} belongs to another inventory')
    return data


def indexed(rows):
    result = {r['path'].casefold(): r for r in rows}
    if len(result) != len(rows):
        raise ValueError('Duplicate executable in inventory batch')
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--append-extensions", action="store_true",
                       help="merge existing AppX extension targets into a new report after shortcuts")
    group.add_argument("--append-shortcuts", action="store_true",
                        help="merge only new shortcut targets into a separate expanded report")
    group.add_argument("--append-directories", action="store_true",
                       help="merge additional GUI images from the directory scan into a separate report")
    args = parser.parse_args()
    root = args.folder
    local = runpy.run_path(str(Path(__file__).with_name('read-unclassified-titles.py')))['local']
    stamp = read(root, 'frameworks')['capturedAt']
    entries, unresolved = {}, defaultdict(list)
    batches = [root, root / 'registration-supplement']
    output = root / "title-evidence.json"
    if args.append_shortcuts or args.append_extensions or args.append_directories:
        if args.append_directories:
            prior, supplement, target = "extension-title-evidence", "directory-supplement", "directory-title-evidence"
        elif args.append_extensions:
            prior, supplement, target = "expanded-title-evidence", "extension-supplement", "extension-title-evidence"
        else:
            prior, supplement, target = "title-evidence", "shortcut-supplement", "expanded-title-evidence"
        previous = read(root, prior, stamp)
        if previous["summary"]["hashFailures"]:
            raise ValueError("Unresolved base inventory hashes")
        entries = indexed(previous["records"])
        for group in previous["unresolvedGroups"]:
            key = (group["machine"], group["sha256"])
            unresolved[key].extend(entries[path.casefold()] for path in group["paths"])
        batches = [root / supplement]
        output = root / (target + ".json")
    for folder in batches:
        batch = read(folder, 'frameworks', stamp)
        if "originalPaths" in batch and batch["originalPaths"] != len(entries):
            raise ValueError("Supplement does not match prior inventory")
        sources = indexed(batch['executables'])
        meta = indexed(read(folder, 'review-groups', stamp)['records'])
        titles = indexed(read(folder, 'title-resources', stamp)['records'])
        package = indexed(read(folder, 'unclassified-titles', stamp)['records'])
        launcher = indexed(read(folder, 'launcher-titles', stamp)['records'])
        if sources.keys() != meta.keys() or entries.keys() & meta.keys():
            raise ValueError('Conflicting path sets')
        if titles.keys() != {k for k, r in meta.items() if r['subsystem'] == 'WindowsGui'}:
            raise ValueError('Missing GUI evidence')
        if package.keys() != {k for k, r in titles.items() if r['source'] == 'unclassified' and
                              r['status'] == 'no-dialog-evidence'} or launcher.keys() != {
                              k for k, r in package.items() if not r['hints']}:
            raise ValueError('Incomplete resource or launcher review')
        for key, r in meta.items():
            path = Path(r['path'])
            row = entries[key] = dict(path=str(path), sources=sources[key]['sources'],
                machine=r['machine'], subsystem=r['subsystem'], evidence=r['evidence'],
                classes=r['classEvidence'], hints=r['hints'], layoutVerified=False)
            if args.append_directories:
                row['sha256'] = sources[key]['sha256']
            if key not in titles:
                continue
            row.update(resource=titles[key]['status'], packageHints=package.get(key, {}).get('hints', []),
                       companionHints=launcher.get(key, {}).get('hints', []))
            if r['evidence'] != 'unclassified':
                continue
            if row['resource'] != 'no-dialog-evidence':
                row['evidence'] = 'resource'
            elif row['packageHints']:
                row['evidence'] = 'package-resource-or-installer'
            elif row['companionHints']:
                row['evidence'] = 'linked-module'
            else:
                digest = None
                try:
                    if not local(path) or not path.is_file():
                        raise ValueError('Unavailable')
                    digest = row.get('sha256')
                    if not digest:
                        with path.open('rb') as stream:
                            digest = hashlib.file_digest(stream, 'sha256').hexdigest()
                except (OSError, ValueError) as error:
                    row['readError'] = type(error).__name__
                unresolved[(r['machine'], digest or key)].append(row)
    if len(entries) != batch['combinedPaths']:
        raise ValueError('Unexpected inventory size')
    groups = [dict(machine=machine, sha256=None if 'readError' in rows[0] else digest,
                   paths=[r['path'] for r in rows]) for (machine, digest), rows in unresolved.items()]
    gui = [row for row in entries.values() if row['subsystem'] == 'WindowsGui']
    summary = dict(paths=len(entries), bySubsystem=Counter(r['subsystem'] for r in entries.values()),
                   guiByEvidence=Counter(r['evidence'] for r in gui), unresolvedGroups=len(groups),
                   hashFailures=sum('readError' in r for r in gui))
    report = dict(capturedAt=stamp, summary=summary, unresolvedGroups=groups,
        note='Review candidates only. The same executable can host different title templates and roles.',
        records=list(entries.values()))
    if args.append_directories:
        report['checkedAt'] = batch['checkedAt']
        delta = dict(capturedAt=stamp, checkedAt=batch['checkedAt'], records=[entries[k] for k in meta],
                     note='Only newly observed GUI images. No layouts verified.')
        (batches[0] / 'title-evidence.json').write_text(
            json.dumps(delta, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(summary))
    for row in groups:
        print(row['machine'], Path(row['paths'][0]).name, len(row['paths']))


if __name__ == '__main__':
    main()
