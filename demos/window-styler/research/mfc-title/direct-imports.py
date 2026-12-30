"""Identify direct MFC title consumers using the matching MSVC import library."""
from pathlib import Path
import json
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
inventory = root / 'out/framework-inventory-20261212'
kit = root / 'out/mfc-kit'
classes = ('CDockablePane', 'CPaneFrameWnd', 'CMultiPaneFrameWnd', 'CMFCTasksPane',
           'CMFCToolBar', 'CMFCRibbonBar', 'CMFCMenuBar', 'CMFCCaptionButton',
           'CFrameWndEx', 'CMDIFrameWndEx', 'CFrameWnd', 'CMDIFrameWnd', 'CDialogEx', 'CDialog')


def dump(*args):
    return subprocess.check_output([sys.argv[1], '/nologo', *args]).decode('ascii', errors='replace')


def imports(path, symbols):
    output = dump('/imports:mfc140u.dll', path)
    ordinals = set(re.findall(r'^\s+Ordinal\s+(\d+)\s*$', output, re.MULTILINE))
    names = [symbols[i] for i in ordinals if i in symbols]
    return dict(path=str(path), ordinals=len(ordinals), resolved=len(names),
                classes={c: sum(c + '@@' in name and name.split('@@',1)[0].endswith(c) for name in names)
                         for c in classes if any(name.split('@@',1)[0].endswith(c) for name in names)})


def inspect(arch, machine):
    lib = kit / 'sdk/lib' / arch / 'mfc140u.lib'
    symbols = dict(re.findall(r'^\s+(\d+)\s+(\?\S+)', dump('/all', lib), re.MULTILINE))
    paths = set()
    for report in ('review-groups', 'remaining-imports', 'deeper-imports'):
        rows = json.loads((inventory / (report + '.json')).read_text(encoding='utf-8-sig'))['records']
        for row in rows:
            if row.get('machine') == machine and any(
                d['library'].lower() == 'mfc140u.dll' for d in row.get('imports', row.get('direct', []))):
                paths.add(Path(row['path']))
    return [imports(path, symbols) if path.is_file() else dict(path=str(path), missing=True)
            for path in sorted(paths)]


if __name__ == '__main__':
    evidence = {arch: inspect(arch, machine) for arch, machine in (('x64', 'Amd64'), ('x86', 'I386'))
                if (kit / 'sdk/lib' / arch / 'mfc140u.lib').is_file()}
    report = kit / 'direct-imports.json'
    report.write_text(json.dumps(evidence, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    for arch, rows in evidence.items():
        for row in rows:
            print(arch, Path(row['path']).name, row.get('resolved'), row.get('ordinals'), row.get('classes'))
