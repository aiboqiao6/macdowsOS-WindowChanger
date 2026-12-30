"""Inventory GUI hosts adjacent to runtimes below the earlier depth boundary, without executing code."""
import argparse
from collections import Counter
import datetime
import json
import os
from pathlib import Path
import re
import runpy
import stat
import struct
import ctypes

directory = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))
excluded = directory['excluded']
gui_image = directory['gui_image']

# Only exact runtime names. Do not treat a generic browser library as proof of a title template.
RUNTIMES = {
    'Qt Widgets': r'qt[456]widgets[d]?\.dll|qtgui4d?\.dll',
    'Qt Quick': r'qt[56]quickd?\.dll',
    'wxWidgets': r'wxmsw[0-9]+u?d?(_core)?(_[a-z0-9_]+)?\.dll',
    'GTK': r'libgtk-(?:win32-)?[234](?:\.0)?-0\.dll',
    'Tk': r'tk[0-9]+t?\.dll',
    'Java': r'awt\.dll',
    'WinUI 3': r'microsoft\.ui\.xaml\.dll',
    'WebView2': r'(microsoft\.web\.webview2\.core|webview2loader)\.dll',
    'Avalonia': r'avalonia\.(?:win32|controls)\.dll',
    'Flutter': r'flutter_windows\.dll',
    'WPF': r'presentationframework\.dll|wpf\.ui\.dll|mahapps\.metro\.dll',
    'WinForms': r'system\.windows\.forms\.dll',
    'CEF': r'libcef\.dll',
    'Chromium': r'(?:chrome|msedge)\.dll',
    'MFC': r'mfc[0-9]+u?d?\.dll',
    'DuiLib': r'(?:duilibd?|duilib_ud)\.dll',
    'Sciter': r'sciter(?:32|64)?\.dll',
    'VCL': r'vcl[0-9]+\.bpl',
    'Office NetUI': r'netui[a-z0-9]*\.dll',
    'Electron': r'electron\.asar|app\.asar',
}
PATTERNS = [(key, re.compile(pattern, re.I)) for key, pattern in RUNTIMES.items()]


def scan(base, prev, levels, prior_batch=None):
    if prev['capturedAt'] != base['capturedAt'] or prev['combinedPaths'] != len(base['records']):
        raise ValueError('Expected matching directory inventory')
    prior = {Path(item['path']) for item in base['records']}
    if prior_batch is not None:
        if prior_batch['inventoryTime'] != base['capturedAt']:
            raise ValueError('Inconsistent prior batch')
        prior.update(Path(r['path']) for r in prior_batch['records'])
    counts = Counter()
    pending, hosts, errors = {}, {}, []

    def visit(folder, remaining, extra):
        try:
            with os.scandir(folder) as entries:
                dirs, images, runtime = [], [], []
                for entry in entries:
                    try:
                        if entry.is_dir(follow_symlinks=False):
                            if entry.name.lower() in {'windowsapps', 'modifiablewindowsapps'}:
                                continue
                            if excluded(entry.stat(follow_symlinks=False), entry.path):
                                counts['linkedOrOffline'] += 1
                                continue
                            dirs.append(Path(entry.path))
                            continue
                        if remaining >= 0 or not entry.name.lower().endswith(('.dll', '.exe', '.asar', '.bpl')):
                            continue
                        info = entry.stat(follow_symlinks=False)
                        if excluded(info, entry.path) or not stat.S_ISREG(info.st_mode):
                            continue
                        if entry.name.lower().endswith('.exe'):
                            if Path(entry.path) not in prior:
                                images.append(Path(entry.path))
                        else:
                            for family, pattern in PATTERNS:
                                if pattern.fullmatch(entry.name):
                                    runtime.append((family, Path(entry.path)))
                                    break
                    except OSError as exc:
                        errors.append([entry.path, type(exc).__name__])
        except OSError as exc:
            errors.append([str(folder), type(exc).__name__])
            return
        if remaining < 0:
            counts['additionalDirectories'] += 1
            if images:
                pending[folder] = images
            for family, file in runtime:
                key = folder.parent if family == 'Electron' and folder.name.lower() == 'resources' else folder
                hosts.setdefault(key, {}).setdefault(family, []).append(str(file))
        if extra is None or remaining > -extra:
            for child in dirs:
                visit(child, remaining - 1, extra)
        else:
            counts['deeperDirectories'] += len(dirs)

    for name, depth in prev['roots'].items():
        root = Path(name)
        if (not root.is_absolute() or root.drive.startswith('\\\\') or '..' in root.parts or
                ctypes.windll.kernel32.GetDriveTypeW(root.anchor) != 3 or
                not 0 <= depth <= 16 or any(excluded(p.lstat(), p) for p in (*reversed(root.parents), root))):
            raise ValueError('Expected the original fixed local directory')
        visit(root, depth, levels)
    records = []
    # The final pass also includes GUI images without a neighboring runtime.
    # Previously reviewed paths were filtered before opening any executable.
    for folder in sorted(pending if prior_batch is not None else hosts):
        runtimes = hosts.get(folder, {})
        candidates = []
        for path in sorted(pending.get(folder, ())):
            try:
                with path.open('rb') as stream:
                    if gui_image(stream):
                        candidates.append(str(path))
            except (OSError, struct.error) as exc:
                errors.append([str(path), type(exc).__name__])
        if candidates:
            records.append(dict(directory=str(folder), runtimes=runtimes, gui=candidates))
    counts.update(runtimeDirectories=len(hosts), newHostDirectories=len(records),
                  guiPaths=sum(len(x['gui']) for x in records), errors=len(errors))
    counts['withoutRuntime'] = sum(len(x['gui']) for x in records if not x['runtimes'])
    return dict(inventoryTime=base['capturedAt'], checkedAt=datetime.datetime.now().astimezone().isoformat(),
                scope='Additional depth only. Adjacent libraries are leads, not direct imports or verified layouts.',
                levels=levels, summary=dict(counts), errors=errors, records=records)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('report', type=Path)
    parser.add_argument('--levels', type=int, choices=range(1, 9), default=4)
    parser.add_argument('--remaining', action='store_true',
                        help='Continue through all deeper local directories, including hosts without adjacent runtimes')
    args = parser.parse_args()
    base = json.loads((args.folder / 'directory-title-evidence.json').read_text('utf-8-sig'))
    prev = json.loads((args.folder / 'directory-supplement/frameworks.json').read_text('utf-8-sig'))
    if args.remaining:
        prior = json.loads((args.folder / 'deeper-imports.json').read_text('utf-8-sig'))
        result = scan(base, prev, None, prior)
    else:
        result = scan(base, prev, args.levels)
    with args.report.open('x', encoding='utf-8') as target:
        json.dump(result, target, ensure_ascii=False, indent=2)
        target.write('\n')
    print(result['summary'])
