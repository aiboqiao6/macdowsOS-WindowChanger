"""Supplement unresolved GUI or console entries with resource layouts, without running their code."""
import argparse
from collections import Counter
import hashlib
import json
import mmap
from pathlib import Path
import runpy


def static_qt_hints(path, image):
    # Only the native platform implementation plus Widgets internals are
    # useful here. An imported toolkit or a class name alone is ambiguous.
    if 'CreateWindowExW' not in image['imports'] or any(
            name.lower().startswith(('qt5gui', 'qt6gui', 'qt5core', 'qt6core'))
            for name in image['libraries']):
        return []
    with path.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        markers = ['QWindowsIntegration', 'QWindowsContext', 'QWindowsWindow', 'QWidgetWindow',
                   'QWidgetPrivate', 'QApplicationPrivate', 'QDialogPrivate', 'QMainWindowLayout']
        return [key for key in markers if data.find(key.encode('ascii')) >= 0]


def scan(report, archive, output, console=False):
    dialogs = runpy.run_path(str(Path(__file__).with_name('read-dialog-layouts.py')))
    resources = dialogs['resources']
    data = json.loads(report.read_bytes())
    if console:
        entries = {r['sha256']: r for r in data['records'] if r['sourceKind'] == 'console'}
    else:
        entries = {r['sha256']: r for r in data['paths'] if 'secondaryImports' in r}
    history = json.loads((archive/'directory-title-evidence.json').read_bytes())
    empty = {r.get('sha256') for r in history['records'] if r.get('resource') == 'no-dialog-evidence'}
    previous = json.loads(output.read_bytes())['images'] if output.exists() else {}
    images = {}
    for digest, row in entries.items():
        cached = previous.get(digest, {})
        if 'layouts' in cached and (not console or 'qtPlatform' in cached):
            images[digest] = cached
            continue
        if 'resources' in row:
            cached = dict(row['resources'], method='device')
        elif digest in empty:
            cached = dict(templates={}, method='archive')
        empty_dialogs = cached.get('templates') == {} and not cached.get('warnings')
        path = Path(row['path'])
        if not empty_dialogs or (console and 'CreateWindowExW' in data['images'][digest]['imports']):
            if not path.is_absolute() or path.drive.startswith('\\\\') or path.is_symlink():
                raise ValueError('Nonlocal entry or link')
            with path.open('rb') as stream:
                if hashlib.file_digest(stream, 'sha256').hexdigest() != digest:
                    raise ValueError('Entry changed: ' + str(path))
        extra = dict(qtPlatform=static_qt_hints(path, data['images'][digest])) if console else {}
        if empty_dialogs:
            images[digest] = dict(cached, layouts=[], **extra)
            continue
        layouts = []

        def inspect(_, raw):
            layout = dialogs['describe'](raw)
            _, style, ex, _, _ = resources['dialog_header'](raw, len(raw))
            layout.update(style=style, exStyle=ex)
            layouts.append(layout)

        info = resources['reader'](on_dialog=inspect)(path)
        if info.get('error') or info.get('warnings'):
            raise ValueError((path, info))
        images[digest] = dict(info, layouts=layouts, method=cached.get('method', 'direct'), **extra)
    result = dict(capturedAt=data['capturedAt'], images=images)
    output.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf8')
    print(len(images), Counter(r['method'] for r in images.values()))
    print(Counter(t['frame'] for r in images.values() for t in r['layouts']))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ('report', 'archive', 'output'):
        cli.add_argument(name, type=Path)
    cli.add_argument('--console', action='store_true', help='Use owner-evidence.json for console-subsystem entries')
    scan(**vars(cli.parse_args()))
