"""Collect only new local alternatives after device-owner-report.py. No launches."""
import argparse
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


def helper(name):
    return runpy.run_path(str(Path(__file__).with_name(name)))


def collect(report, previous, tool):
    pe = helper('read-software-directories.py')
    evidence = helper('device-owner-evidence.py')
    resources = helper('read-title-resources.py')['reader']()
    paths = report['paths']
    known = {Path(r['path']) for r in paths if r['kind'] != 'unavailable'}
    candidates = {Path(x) for r in paths for x in r.get('alternatives', [])}
    cache = {r['sha256']: {k:r[k] for k in ('header','resources','libraries','imports')}
             for r in previous.get('new', []) if 'error' not in r and not r['resources'].get('error')}
    results = []
    inspected = reused = 0
    for path in sorted(candidates-known):
        row = dict(path=str(path))
        results.append(row)
        try:
            if not path.is_absolute() or path.drive.startswith('\\\\') or path.suffix.lower() != '.exe':
                raise ValueError('not a local executable')
            before = path.lstat()
            if pe['excluded'](before, path) or not path.is_file():
                raise ValueError('not a regular local file')
            digest = evidence['digest'](path)
            if digest in cache:
                detail = cache[digest]
                reused += 1
            else:
                with path.open('rb') as stream:
                    header = pe['image_header'](stream)
                if not header:
                    raise ValueError('invalid PE header')
                detail = dict(header=header, resources=resources(path), **evidence['image'](path, tool))
                inspected += 1
            after = path.lstat()
            if (before.st_ino, before.st_size, before.st_mtime_ns) != (after.st_ino, after.st_size, after.st_mtime_ns):
                raise ValueError('file changed while reading')
            row.update(sha256=digest, **detail)
            if not detail['resources'].get('error'):
                cache[digest] = detail
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            row['error'] = str(exc)
    print(f'new inspections={inspected}, content reused={reused}, unavailable={sum("error" in r for r in results)}')
    return dict(capturedAt=report['capturedAt'], distinct=len(candidates), existing=len(candidates & known), new=results)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--dumpbin', default='dumpbin.exe')
    args = parser.parse_args()
    dest = args.folder/'replacement-roles.json'
    report = json.loads((args.folder/'owner-report.json').read_text('utf8'))
    previous = json.loads(dest.read_text('utf8')) if dest.is_file() else {}
    result = collect(report, previous, args.dumpbin)
    if result != previous:
        with tempfile.NamedTemporaryFile('w', encoding='utf8', dir=args.folder, delete=False) as f:
            json.dump(result, f, ensure_ascii=False, indent=2)
            f.write('\n')
        Path(f.name).replace(dest)
