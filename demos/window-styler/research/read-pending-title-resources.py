"""Check gaps in UI companion coverage across all launcher batches. Never start the applications."""
import argparse
import ctypes
from collections import Counter
from datetime import datetime
from hashlib import file_digest
import json
import os
from pathlib import Path
import re
import runpy


def script(name):
    return runpy.run_path(str(Path(__file__).with_name(name + '.py')))


def report(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def digest(path):
    with path.open('rb') as stream:
        return file_digest(stream, 'sha256').hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folder', type=Path, help='Root of the framework inventory')
    folder = ap.parse_args().folder
    work = folder / 'shared-hosts'
    previous = report(work / 'entry-interfaces.json')
    batches = [folder, folder/'registration-supplement', folder/'shortcut-supplement', work]
    known, seen = {}, set()
    for source in batches:
        data = report(source/'launcher-titles.json')
        if data['inventoryTime'] != previous['capturedAt']:
            raise ValueError('different inventories')
        for entry in data['records']:
            path = Path(entry['path'])
            seen.add(path)
            known.setdefault(path, set()).update(Path(m['path']) for m in entry['modules'])

    api = script('read-launcher-titles')
    attributes = script('read-runtime-roles')['attributes']
    forms = script('read-dialog-layouts')
    layouts = []
    def remember_dialog(path, raw):
        if any(raw):
            layouts.append(forms['describe'](raw))
    resources = forms['resources']['reader'](on_dialog=remember_dialog)
    metadata = script('read-mui-dialogs')['metadata']
    def local(path):
        # NTFS extended attributes can alias the recall bit on enumeration.
        # Use the same per-path attribute query as the entry report.
        return (path.is_absolute() and not path.drive.startswith('\\\\') and '..' not in path.parts and
                ctypes.windll.kernel32.GetDriveTypeW(path.anchor) == 3 and
                all(not (attributes(str(part)) & 0x441400) for part in (*reversed(path.parents), path)))

    errors, records, modules, cache = [], [], {}, {}
    system = [Path(os.environ['SystemRoot']) / name for name in ('System32', 'SysWOW64')]

    def inspect(path):
        if not local(path) or not path.is_file():
            raise ValueError('unavailable companion')
        key = digest(path)
        if key not in cache:
            layouts.clear()
            info = api['inspect_module'](path, resources)
            if layouts:
                info['dialogLayouts'] = layouts.copy()
            if info.get('error') or info.get('warnings'):
                raise ValueError('resource read')
            cache[key] = info
        item = dict(sha256=key, **cache[key], localized=[])
        kind, checksum, service, types = metadata(path)
        if kind == 2 and 5 in types and int(checksum, 16) and int(service, 16):
            roots = system if path.parent in system else [path.parent]
            for root in roots:
                if not local(root):
                    continue
                for lang in sorted(root.iterdir()):
                    if not re.fullmatch('[a-zA-Z0-9-]{2,24}', lang.name) or not local(lang) or not lang.is_dir():
                        continue
                    other = lang / (path.name + '.mui')
                    if not local(other) or not other.is_file() or metadata(other) != (4, checksum, service, types):
                        continue
                    layouts.clear()
                    info = resources(other)
                    if info.get('error') or info.get('warnings'):
                        raise ValueError('localized resource read')
                    item['localized'].append(dict(path=str(other), templates=info['templates'], dialogLayouts=layouts.copy()))
        return item

    groups = previous['unresolvedGroups'] + previous['assigned']
    names = {}
    for group in groups:
        key = group['sha256']
        for name in group['paths']:
            path = Path(name)
            entry = dict(path=name, sha256=key, presentInPriorReports=path in seen, links=[], verifiedWindow=False)
            records.append(entry)
            try:
                if not local(path) or not path.is_file() or digest(path) != key:
                    raise ValueError('entry changed or unavailable')
                if key not in names:
                    with path.open('rb') as stream:
                        names[key] = api['tokens'](stream.read(16 << 20))
                candidates = set(api['candidates'](path, group['machine'], local, names[key]))
                for source, reason in sorted(candidates):
                    if source in known.get(path, ()):
                        continue
                    if source not in modules:
                        try:
                            modules[source] = inspect(source)
                        except (OSError, ValueError) as exc:
                            errors.append(dict(path=str(source), reason=str(exc)))
                            modules[source] = dict(unreadable=True)
                    entry['links'].append(dict(path=str(source), reason=reason))
            except (OSError, ValueError) as exc:
                errors.append(dict(path=name, reason=str(exc)))

    def ui(item):
        return bool(item.get('hints') or any(row['templates'] for row in item.get('localized', [])))
    for row in records:
        row['uiCandidates'] = [link['path'] for link in row['links'] if ui(modules[Path(link['path'])])]
    paths = [r['path'] for r in records]
    if len(groups) != previous['summary']['windowReviewGroups'] or len(paths) != len(set(paths)) or \
            len(paths) != previous['summary']['windowReviewPaths']:
        raise ValueError('entry accounting mismatch')
    summary = dict(groups=len(groups), paths=len(paths), withoutPriorReport=sum(Path(p) not in seen for p in paths),
                   withNewLinks=sum(bool(r['links']) for r in records), newModules=len(modules),
                   uniqueImages=len(cache), uiModules=sum(ui(item) for item in modules.values()),
                   uiEntryPaths=sum(bool(row['uiCandidates']) for row in records),
                   uiEntryGroups=len({row['sha256'] for row in records if row['uiCandidates']}),
                   hints=dict(Counter(h for item in cache.values() for h in item['hints'])), errors=len(errors))
    result = dict(inventoryTime=previous['capturedAt'], checkedAt=datetime.now().astimezone().isoformat(),
                  summary=summary, entries=records, modules={str(k): v for k,v in modules.items()}, errors=errors,
                  scope='Only new links across four batches. Entry name tokens use up to 16 MiB, hashes use full files. '
                        'Local UI resource evidence only. No runtime dependency, title ownership or headless role inferred.')
    (work/'pending-title-resources.json').write_text(json.dumps(result, indent=2, ensure_ascii=False)+'\n', encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    main()
