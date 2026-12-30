"""Distinguish GUI subsystem files from programs. Read existing inventory paths only."""
import argparse
import ctypes
from datetime import datetime
from hashlib import file_digest
import json
from pathlib import Path
import runpy

directory = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))
check_local = runpy.run_path(str(Path(__file__).with_name('read-runtime-roles.py')))['image']


def report(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def inspect(path, expected):
    if (not path.is_absolute() or len(path.drive) != 2 or '..' in path.parts or
            ctypes.windll.kernel32.GetDriveTypeW(path.anchor) != 3):
        raise ValueError('not-local')
    # Enumeration also reports NTFS extended attributes as 0x40000.
    # Use the inventory's per-path check for the actual recall flags.
    check_local(path)
    with path.open('rb') as stream:
        image = directory['image_header'](stream)
        if not image or image['subsystem'] != 2:
            raise ValueError('image-changed')
        if not image['dll'] and image['entryPoint'] and image['executable']:
            return None
        # Check for a declared CLR header only in exceptional images.
        # NumberOfRvaAndSizes and data directories differ in PE32 and PE32+.
        header_end = stream.tell()
        stream.seek(header_end - 94 + 20)
        optional_size = int.from_bytes(stream.read(2), 'little')
        stream.seek(header_end - 94 + 24)
        optional = stream.read(min(optional_size, 240))
        base = 96 if optional[:2] == b'\x0b\x01' else 112
        cli = base + 14 * 8
        image['clrDirectory'] = (len(optional) >= cli+8 and
                                 int.from_bytes(optional[base-4:base], 'little') > 14 and
                                 int.from_bytes(optional[cli:cli+4], 'little') != 0 and
                                 int.from_bytes(optional[cli+4:cli+8], 'little') != 0)
        # A missing entry on its own is insufficient to rule out managed or
        # indirectly activated content. Exclude only verified library images.
        stream.seek(0)
        digest = file_digest(stream, 'sha256').hexdigest()
        if expected and digest != expected:
            raise ValueError('hash-changed')
        return dict(path=str(path), sha256=digest, hashMatched=bool(expected), **image,
                    standaloneExcluded=bool(expected and image['dll']), layoutVerified=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folder', type=Path)
    ap.add_argument('--output', type=Path)
    args = ap.parse_args()
    root = args.folder
    shared = root/'shared-hosts'
    dest = args.output or shared/'gui-image-headers.json'
    if dest.exists():
        raise FileExistsError(dest)
    previous = report(shared/'entry-interfaces.json')
    stamp = previous['capturedAt']
    pending = previous['assigned'] + previous['unresolvedGroups']
    hashes = {Path(p): g['sha256'].lower() for g in pending for p in g['paths']}
    seen, candidates = set(), {}
    for name in ('directory-title-evidence', 'deeper-imports', 'remaining-imports', 'registered-ui'):
        batch = report(root/(name+'.json'))
        if batch.get('inventoryTime', batch.get('capturedAt')) != stamp:
            raise ValueError('different inventory')
        for item in batch['records']:
            path = Path(item['path'])
            if path in seen:
                raise ValueError('duplicate inventory path')
            seen.add(path)
            if item.get('subsystem', item.get('status', 'WindowsGui')) != 'WindowsGui':
                continue
            sha = item.get('sha256', '').lower() or hashes.get(path)
            if path in hashes and hashes[path] != sha:
                raise ValueError('conflicting hashes')
            candidates[path] = sha
    if hashes.keys() - candidates.keys():
        raise ValueError('pending paths outside the GUI inventory')
    exceptions, errors, libraries = [], [], set()
    for path, sha in candidates.items():
        try:
            item = inspect(path, sha)
        except (ValueError, OSError) as exc:
            errors.append(dict(path=str(path), reason=str(exc) if isinstance(exc, ValueError) else type(exc).__name__))
            continue
        if item:
            exceptions.append(item)
            if item['standaloneExcluded']:
                libraries.add(path)
    pending_after = []
    for group in pending:
        remaining = [p for p in group['paths'] if Path(p) not in libraries]
        if remaining:
            pending_after.append(dict(group, paths=remaining))
    remaining_count = sum(len(g['paths']) for g in pending_after)
    summary = dict(inventoryPaths=len(seen), guiSubsystemPaths=len(candidates),
                   headerChecks=len(candidates)-len(errors), errors=len(errors),
                   zeroEntryWithClr=sum(not x['entryPoint'] and x['clrDirectory'] for x in exceptions),
                   excludedLibraryPaths=len(libraries), retainedGuiCandidates=len(candidates)-len(libraries),
                   inputGroups=len(pending), inputPaths=len(hashes),
                   pendingGroups=len(pending_after), pendingPaths=remaining_count,
                   withoutEntryEvidence=sum('role' not in g for g in pending_after),
                   pathsWithoutEntryEvidence=sum(len(g['paths']) for g in pending_after if 'role' not in g))
    if remaining_count != len(hashes.keys()-libraries):
        raise ValueError('unaccounted pending paths')
    data = dict(capturedAt=stamp, observedAt=datetime.now().astimezone().isoformat(), summary=summary,
                scope='Only a matching library hash excludes a standalone launch. Keep resources for host review. '
                      'Unreadable or changed entries remain pending. No application was started.',
                exceptions=exceptions, errors=errors, pending=pending_after)
    with dest.open('x', encoding='utf-8') as out:
        json.dump(data, out, ensure_ascii=False, indent=2)
        out.write('\n')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
