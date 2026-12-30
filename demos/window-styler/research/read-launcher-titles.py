"""Read UI evidence in launcher companions without starting or registering them."""
import argparse
import hashlib
from collections import Counter
import json
import mmap
import os
from pathlib import Path
import re
import runpy


def present(data, name):
    return any(data.find(name.encode(enc)) >= 0 for enc in ('ascii', 'utf-16le'))


def tokens(data):
    # Only local leaf names. Never follow an absolute path from an image.
    leaf = rb'(?i)(?<![\w.-])[a-z0-9_][a-z0-9._-]{1,72}\.(?:ocx|cpl|dll|exe)\b'
    names = {m[0].decode('ascii').lower() for m in re.finditer(leaf, data)}
    for match in re.finditer(rb'(?:[a-zA-Z0-9_.-]\0){5,}', data):
        names.update(s.decode('ascii').lower() for s in re.findall(leaf, match[0][::2]))
    return names


def candidates(path, machine, local, cached_names=None):
    # Only inspect direct references, matching application modules, and
    # version or locale subfolders. No recursive search or dependency loading.
    osdir = Path(os.environ['SystemRoot'])
    system = osdir / ('SysWOW64' if machine == 'I386' else 'System32')
    core = {osdir, osdir/'System32', osdir/'SysWOW64'}
    base = path.parent
    stem = path.stem.lower()
    with path.open('rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        names = tokens(data) if cached_names is None else cached_names
        if base not in core:
            folders = [base]
            folders += [p for p in base.iterdir() if re.fullmatch(r'\d{3,5}|\d+(?:\.\d+){1,4}', p.name)
                        and local(p) and p.is_dir()]
            if (base.parent/'AppxManifest.xml').is_file():
                folders.append(base.parent)
            for folder in folders:
                for suffix in ('*.dll', '*.exe'):
                    for child in folder.glob(suffix):
                        if child == path or not local(child) or not child.is_file():
                            continue
                        if child.name.lower() in names:
                            yield child, 'named-local-module'
                        elif child.stem.lower() == stem and child.suffix.lower() == '.dll':
                            yield child, 'same-stem-library'
                        elif child.stem.count('.') >= 2 and child.stem.isascii() and present(data, child.stem + '.'):
                            yield child, 'namespace-reference'
            for child in (base/'usr'/'bin', base/'bin'):
                if not local(child) or not child.is_dir():
                    continue
                for name in names:
                    if name.endswith('.exe') and present(data, str(child.relative_to(base)/name)):
                        item = child/name
                        if local(item) and item.is_file():
                            yield item, 'relative-executable'
        for name in names:
            if name.endswith(('.ocx', '.cpl')) or (name.endswith('.dll') and name.startswith(stem[:3])):
                item = system/name
                if local(item) and item.is_file():
                    yield item, 'named-system-module'


def inspect_module(path, read):
    result = read(path)
    hints = []
    if any('caption' in kind and kind != 'no-caption' for kind in result.get('templates', {})):
        hints.append('caption-resource')
    if 'streamed-form' in result.get('templates', {}):
        hints.append('streamed-form')
    if 0 < path.stat().st_size <= 512 * 1024 * 1024:
        with path.open('rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            if present(data, 'QWidget') and all(present(data, t) for t in
                    ('QApplication', 'QMainWindow', 'QHBoxLayout', 'QMetaObject')):
                hints.append('Qt Widgets identifiers')
            if present(data, 'BSJB'):
                for name, tag in (('System.Windows.Forms', 'Windows Forms'), ('PresentationFramework', 'WPF')):
                    if present(data, name):
                        hints.append(tag + ' identifiers')
            for name in ('Microsoft.UI.Xaml', 'Windows.UI.Xaml'):
                if present(data, name):
                    hints.append(name + ' identifiers')
    return dict(hints=hints, **result)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    parser.add_argument('--remaining', action='store_true', help='Use the pending portion of the deep entry delta')
    args = parser.parse_args()
    folder = args.folder
    def records(name):
        return json.loads((folder/name).read_text(encoding='utf-8-sig'))
    if args.remaining:
        delta = records('ui-entrypoints.json')
        pending = records('native-dialog-roles.json')
        if delta['inventoryTime'] != pending['capturedAt']:
            raise ValueError('mixed inventories')
        digests = {r['sha256'] for r in delta['records']}
        metadata = {Path(name): r for r in pending['unresolvedGroups'] if r['sha256'] in digests
                    for name in r['paths']}
        group = dict(inventoryTime=pending['capturedAt'], records=[dict(path=str(p), hints=[]) for p in metadata])
    else:
        group = records('unclassified-titles.json')
        metadata = {Path(r['path']): r for r in records('review-groups.json')['records']}
    read = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))['reader']()
    local = runpy.run_path(str(Path(__file__).with_name('read-unclassified-titles.py')))['local']
    if args.remaining:
        excluded = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))['excluded']
        def local(path):
            try:
                return path.is_absolute() and not path.drive.startswith('\\\\') and all(
                    not excluded(part.lstat()) for part in (path, *path.parents))
            except OSError:
                return False
    rows, modules, errors, by_hash = [], {}, [], {}
    for item in group['records']:
        if item['hints']:
            continue
        path = Path(item['path'])
        row = dict(path=str(path), verified=False, modules=[], hints=[])
        rows.append(row)
        try:
            if not local(path) or not path.is_file():
                errors.append([str(path), 'missing-or-link'])
                continue
            names = None
            if args.remaining:
                key = metadata[path]['sha256']
                with path.open('rb') as stream:
                    if hashlib.file_digest(stream, 'sha256').hexdigest() != key:
                        raise ValueError('different image')
                    if key not in by_hash:
                        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                            by_hash[key] = tokens(data)
                names = by_hash[key]
            for file, source in sorted(set(candidates(path, metadata[path]['machine'], local, names))):
                if file not in modules:
                    modules[file] = inspect_module(file, read)
                    if modules[file].get('error') or modules[file].get('warnings'):
                        errors.append([str(file), 'resource-read'])
                row['modules'].append(dict(path=str(file), link=source))
                row['hints'] = sorted(set(row['hints']) | set(modules[file]['hints']))
        except (OSError, ValueError) as exc:
            errors.append([str(path), type(exc).__name__])
    summary = dict(entries=len(rows), companions=len(modules),
                   hints=dict(Counter(h for row in rows for h in row['hints'])),
                   withoutHints=sum(not row['hints'] for row in rows), errors=len(errors))
    if args.remaining:
        summary['distinctEntries'] = len(by_hash)
    report = dict(inventoryTime=group['inventoryTime'], summary=summary, records=rows,
                  modules={str(k): v for k,v in modules.items()}, errors=errors,
                  note='Candidate links only. A component may belong to a secondary dialog or be unused. No window is verified.')
    (folder/'launcher-titles.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
