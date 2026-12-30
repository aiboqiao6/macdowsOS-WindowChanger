"""Supplement unresolved GUI records with local package and resource evidence."""
import argparse
from collections import Counter
import json
import mmap
from pathlib import Path
import re
import runpy
import struct


def bundle(path):
    # A section marker identifies the bundler, not the UI chosen by its author.
    with path.open('rb') as stream:
        if stream.read(2) != b'MZ':
            return False
        stream.seek(60)
        pe, = struct.unpack('<I', stream.read(4))
        stream.seek(pe)
        tag, count, optional = struct.unpack('<4s2xH12xH2x', stream.read(24))
        if tag != b'PE\0\0' or count > 96:
            return False
        stream.seek(optional, 1)
        return any(stream.read(40)[:8] == b'.wixburn' for _ in range(count))


def local(path):
    return path.is_absolute() and not path.drive.startswith('\\\\') and not any(
        part.is_symlink() or part.is_junction() for part in (path, *path.parents))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    folder = parser.parse_args().folder
    rows = json.loads((folder/'title-resources.json').read_text(encoding='utf-8-sig'))
    xaml = runpy.run_path(str(Path(__file__).with_name('read-xaml-titles.py')))
    inspect = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))['reader']()
    errors = []
    indexes = {}
    records = []
    for item in rows['records']:
        if item['source'] != 'unclassified' or item['status'] != 'no-dialog-evidence':
            continue
        path = Path(item['path'])
        entry = dict(path=str(path), verified=False, hints=[])
        records.append(entry)
        try:
            if not local(path):
                errors.append([str(path), 'nonlocal-or-link'])
                continue
            if bundle(path):
                entry['hints'].append('burn-bundle')
            for satellite in path.parent.glob('*/'+path.name+'.mui'):
                if not local(satellite) or not re.fullmatch(r'[a-zA-Z0-9-]{2,24}', satellite.parent.name):
                    continue
                resource = inspect(satellite)
                if resource.get('templates'):
                    entry.setdefault('satellites', []).append(dict(file=str(satellite), **resource))
                    if 'satellite-template' not in entry['hints']:
                        entry['hints'].append('satellite-template')
                if resource.get('error') or resource.get('warnings'):
                    errors.append([str(satellite), resource])
            index = path.parent/'resources.pri'
            if not index.is_file() or not local(index):
                continue
            if index not in indexes:
                if not 0 < index.stat().st_size <= xaml['MAX_FILE']:
                    errors.append([str(index), 'index-size'])
                    continue
                blocks = set()
                titles = set()
                with index.open('rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                    for match in re.finditer(b'XBF\x00', data):
                        status, digest, names = xaml['read_table'](data, match.start())
                        if not digest:
                            errors.append([str(index), status])
                            continue
                        blocks.add(digest)
                        titles.update(names)
                indexes[index] = dict(blocks=len(blocks), identifiers=sorted(titles))
            if indexes[index]['blocks']:
                entry['hints'].append('package-compiled-xaml')
                entry['index'] = str(index)
        except (OSError, struct.error) as exc:
            errors.append([str(path), type(exc).__name__])
    summary = dict(previouslyUnresolved=len(records), hints=dict(Counter(
        tag for r in records for tag in r['hints'])), noAdditionalHints=sum(not r['hints'] for r in records),
        indexes=len(indexes), errors=len(errors))
    report = dict(inventoryTime=rows['inventoryTime'], summary=summary, records=records,
                  indexes={str(k):v for k,v in indexes.items()}, errors=errors,
                  note='The package index can be shared with other programs. Neither the bundler nor package resources identify a live title.')
    (folder/'unclassified-titles.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
