"""Cross-check local executable paths against the inventory, independent of past attribute values."""
import argparse
import ctypes
from collections import Counter
from datetime import datetime
import json
from pathlib import Path
import runpy
import stat

api = runpy.run_path(str(Path(__file__).with_name('read-gui-image-kinds.py')))
directory = api['directory']
report = api['report']


def review(root):
    scan = report(root/'directory-supplement/frameworks.json')
    stamp = scan['capturedAt']
    prior = set()
    for name in ['directory-title-evidence', 'deeper-imports', 'remaining-imports', 'registered-ui']:
        data = report(root/(name+'.json'))
        if data.get('inventoryTime', data.get('capturedAt')) != stamp:
            raise ValueError('different inventories')
        prior.update(Path(item['path']) for item in data['records'])
    counts, entries, errors = Counter(), [], []
    found = set()

    def visit(folder, levels, recovered=False):
        try:
            paths = sorted(folder.iterdir())
        except OSError as exc:
            errors.append([str(folder), type(exc).__name__])
            return
        for path in paths:
            try:
                info = path.lstat()
                if directory['excluded'](info, path):
                    counts['linkedOrOffline'] += 1
                    continue
                was_skipped = recovered or directory['excluded'](info)
                if stat.S_ISDIR(info.st_mode):
                    if levels and path.name.lower() not in ('windowsapps', 'modifiablewindowsapps'):
                        visit(path, levels-1, was_skipped)
                    continue
                if not stat.S_ISREG(info.st_mode) or path.suffix.lower() != '.exe':
                    continue
                if path in found:
                    continue
                found.add(path)
                known = path in prior
                counts['localImages'] += 1
                counts['previouslyListed' if known else 'unlisted'] += 1
                if was_skipped:
                    counts['excludedByOldTestNow'] += 1
                if known and not was_skipped:
                    continue
                item = dict(path=str(path), known=known, excludedByOldTestNow=was_skipped, layoutVerified=False)
                if not known:
                    api['check_local'](path)
                    with path.open('rb') as stream:
                        image = directory['image_header'](stream)
                    item['image'] = image
                    item['guiCandidate'] = bool(image and image['subsystem'] == 2 and image['executable'] and not image['dll'])
                    if not item['guiCandidate']:
                        counts['otherImage'] += 1
                        continue
                entries.append(item)
            except (ValueError, OSError) as exc:
                errors.append([str(path), type(exc).__name__])

    for name, depth in scan['roots'].items():
        path = Path(name)
        if (not path.is_absolute() or len(path.drive) != 2 or '..' in path.parts or not 0 <= depth <= 16 or
                ctypes.windll.kernel32.GetDriveTypeW(path.anchor) != 3 or
                any(directory['excluded'](p.lstat(), p) for p in (*reversed(path.parents), path))):
            raise ValueError('expected the recorded local root')
        visit(path, depth)
    gui = sum(bool(e.get('guiCandidate')) for e in entries)
    return dict(capturedAt=stamp, observedAt=datetime.now().astimezone().isoformat(),
                scope='Original roots and depths. Read headers only for unlisted EXEs. Current attributes cannot establish historical exclusions. No programs started.',
                summary=dict(counts, excludedByOldTestNow=counts['excludedByOldTestNow'], priorPaths=len(prior), newGui=gui, errors=len(errors)),
                entries=entries, errors=errors)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folder', type=Path)
    ap.add_argument('output', type=Path)
    args = ap.parse_args()
    if args.output.exists():
        raise FileExistsError(args.output)
    data = review(args.folder)
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(data, out, ensure_ascii=False, indent=2)
        out.write('\n')
    print(data['summary'])
