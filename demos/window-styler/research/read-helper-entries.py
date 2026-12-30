"""Refine the unresolved title inventory from executable metadata only."""
from hashlib import sha256
import json
from pathlib import Path
import sys


def main(root):
    source = root / 'entry-background-20261221.json'
    raw = source.read_bytes()
    previous = json.loads(raw)
    deferred = dict(previous['deferred'])
    pending = {}
    for key, paths in previous['pending'].items():
        path = Path(paths[0])
        data = path.read_bytes()
        if sha256(data).hexdigest() != key or any(sha256(Path(p).read_bytes()).hexdigest() != key for p in paths[1:]):
            raise ValueError('inventory changed')
        info = previous['evidence'][key]
        if not info['templates'] and not info['windowImports']:
            # These are binary string references, not proof of calls at runtime.
            for role, markers in (
                ('browser migration helper', ['msedge.dll', 'ExportSpartanCookies', 'cookie_exporter.exe.pdb']),
                ('dump helper', ['CrashDump', 'MiniDumpWriteDump', 'dbghelp.dll']),
            ):
                if all(m.encode() in data or m.encode('utf-16le') in data for m in markers):
                    deferred[key] = dict(role=role, markers=markers, paths=paths)
                    break
        if key not in deferred:
            pending[key] = paths
    if set(deferred) & set(pending) or set(deferred) | set(pending) != set(previous['deferred']) | set(previous['pending']):
        raise ValueError('inconsistent partition')
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  scope='Static roles only. Review any runtime windows separately.',
                  deferred=deferred, pending=pending, remaining=remaining)
    (root / 'entry-helper-20261221.json').write_text(
        json.dumps(report, indent=2, ensure_ascii=False) + '\n', encoding='utf8')
    print('deferred', len(deferred), 'remaining', remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]))
