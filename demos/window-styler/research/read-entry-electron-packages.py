"""Match pending GUI files to neighboring Electron package entry points, read-only.

A mention of a helper name in an ASAR member or a native module is evidence of
a package association only. It cannot establish the title or command owner.
"""
import argparse
from collections import defaultdict
import ctypes
from hashlib import file_digest, sha256
import json
from pathlib import Path, PurePosixPath
import re
import runpy
import struct

local = runpy.run_path(str(Path(__file__).with_name('read-runtime-roles.py')))['image']


def digest(path):
    local(path)
    with path.open('rb') as src:
        return file_digest(src, 'sha256').hexdigest()


def title_entry(path):
    # Restrict the walk to a nearby Windows resources/app package. Do not
    # follow manifests to arbitrary install, profile, or network paths.
    for root in path.parents[:3]:
        if (root.name.lower() != 'app' or root.parent.name.lower() != 'resources' or
                not (root/'package.json').is_file()):
            continue
        manifest = root/'package.json'
        if local(manifest) > 1024 * 1024:
            raise ValueError('oversized manifest')
        metadata = json.loads(manifest.read_text(encoding='utf-8-sig'))
        main = PurePosixPath(str(metadata.get('main', '')).replace('\\', '/'))
        if (len(main.parts) < 2 or main.is_absolute() or '..' in main.parts or
                not re.fullmatch(r'[a-z0-9._-]+\.asar', main.parts[0], re.I)):
            continue
        return root, main, metadata.get('version'), digest(manifest)


def index_archive(file):
    # Parse just the bounded ASAR file table. Resolve neither links nor
    # unpacked paths. All reported content must be stored in this archive.
    size = local(file)
    with file.open('rb') as src:
        first, block, payload, length = struct.unpack('<4I', src.read(16))
        if (first != 4 or not 0 < length <= 16*1024*1024 or
                payload + 4 != block or not 0 <= payload-4-length <= 3 or
                block % 4 or block + 8 > size):
            raise ValueError('invalid ASAR table')
        directory = json.loads(src.read(length))
    offset = 8 + block
    def walk(node, folder):
        for name, record in node['files'].items():
            if not name or name in ('.', '..') or '/' in name or '\\' in name:
                raise ValueError('invalid member path')
            key = folder/name
            if 'files' in record:
                yield from walk(record, key)
            elif 'offset' in record and not record.get('unpacked') and 'link' not in record:
                start, count = offset + int(record['offset']), int(record['size'])
                if start < offset or count < 0 or start + count > size:
                    raise ValueError('ASAR member outside archive')
                check = record.get('integrity', {})
                sha = check.get('hash') if check.get('algorithm') == 'SHA256' else None
                yield str(key), (start, count, sha)
    return dict(walk(directory, PurePosixPath()))


def mentions(data, names):
    # Count a complete basename with token boundaries. A substring of a
    # different executable or a longer extension is not an exact reference.
    result = {}
    for name in names:
        if not name.isascii():
            continue
        hits = {}
        for encoding in ('ascii', 'utf-16-le'):
            token = name.lower().encode(encoding)
            if token not in data:
                continue
            boundary = rb'[\w.-]' + (rb'\x00' if encoding == 'utf-16-le' else b'')
            unit = 2 if encoding == 'utf-16-le' else 1
            found = start = 0
            while (pos := data.find(token, start)) != -1:
                start = pos + len(token)
                if (not re.fullmatch(boundary, data[max(0, pos-unit):pos]) and
                        not re.fullmatch(boundary, data[start:start+unit])):
                    found += 1
            if found:
                hits[encoding] = found
        if hits:
            result[name] = hits
    return result


def inspect(review):
    inventory = json.loads(review.read_text(encoding='utf-8-sig'))
    if digest(review.parent/'gui-image-headers.json') != inventory['inventoryHash']:
        raise ValueError('inventory mismatch')
    packages = defaultdict(list)
    seen = set()
    for item in inventory['pending']:
        for name in item['paths']:
            path = Path(name)
            if path in seen or len(path.drive) != 2 or '..' in path.parts or ctypes.windll.kernel32.GetDriveTypeW(path.anchor) != 3:
                raise ValueError('unexpected path')
            seen.add(path)
            package = title_entry(path)
            if not package:
                continue
            if digest(path) != item['sha256']:
                raise ValueError('helper no longer matches the inventory')
            packages[package].append(dict(path=name, sha256=item['sha256'], role=item.get('role')))
    if len(seen) != inventory['summary']['pendingPaths']:
        raise ValueError('incomplete entry review')
    records, cached, links = [], {}, []
    for (root, main, version, manifest), entries in packages.items():
        archive = root/main.parts[0]
        names = sorted({Path(e['path']).name for e in entries})
        record = dict(package=str(root), version=version, manifestSha256=manifest, entry=str(main),
                      archivePresent=archive.is_file(), entryStored=False, helpers=entries, references=[])
        if archive.is_file():
            members = index_archive(archive)
            record['archiveSha256'] = digest(archive)
            record['entryStored'] = str(PurePosixPath(*main.parts[1:])) in members
            stats = record['members'] = dict(stored=len(members), sha256Matched=0, types={})
            with archive.open('rb') as src:
                for name, (start, count, expected) in members.items():
                    if count > 64*1024*1024:
                        raise ValueError('oversized archive member')
                    src.seek(start)
                    raw = src.read(count)
                    if len(raw) != count or (expected and sha256(raw).hexdigest() != expected):
                        raise ValueError('member digest mismatch')
                    stats['sha256Matched'] += int(bool(expected))
                    suffix = PurePosixPath(name).suffix.lower()
                    if suffix not in ('.css', '.js', '.cjs', '.mjs', '.json', '.html'):
                        continue
                    kind = stats['types'].setdefault(suffix, dict(total=0, utf8=0))
                    kind['total'] += 1
                    try:
                        raw.decode('utf-8-sig')
                    except UnicodeDecodeError:
                        continue
                    kind['utf8'] += 1
                    if suffix == '.css':
                        continue
                    match = mentions(raw.lower(), names)
                    if match:
                        record['references'].append(dict(member=name, mentions=match))
        for node in sorted(root.glob('*.node')):
            if local(node) > 384*1024*1024:
                raise ValueError('unexpected module size')
            signature = digest(node)
            key = signature, tuple(names)
            if key not in cached:
                cached[key] = mentions(node.read_bytes().lower(), names)
            if cached[key]:
                record['references'].append(dict(module=node.name, sha256=signature, mentions=cached[key]))
        for item in entries:
            item['namedBySibling'] = any(Path(item['path']).name in r['mentions'] for r in record['references'])
            if item['namedBySibling']:
                links.append(item)
        records.append(record)
    for record in records:
        if record['archivePresent']:
            continue
        # A duplicate manifest and matching binaries can tie a loose copy
        # to a package. Do not treat a partial directory as a launch root.
        peers = [r for r in records if r['entryStored'] and
                 r['manifestSha256'] == record['manifestSha256']]
        record['matchingHelperCopies'] = sum(any(
            Path(e['path']).relative_to(record['package']) == Path(p['path']).relative_to(r['package'])
            and e['sha256'] == p['sha256'] for r in peers for p in r['helpers'])
            for e in record['helpers'])
    helpers = [e for r in records for e in r['helpers']]
    return dict(review=review.name, reviewSha256=digest(review), capturedAt=inventory['capturedAt'],
                summary=dict(reviewGroups=len(inventory['pending']), reviewPaths=len(seen), packageRoots=len(records),
                             distinctManifests=len({r['manifestSha256'] for r in records}),
                             archivesWithEntry=sum(r['entryStored'] for r in records),
                             helperPaths=len(helpers), helperGroups=len({e['sha256'] for e in helpers}),
                             referencedPaths=len(links), referencedGroups=len({e['sha256'] for e in links}),
                             acceptedLayouts=0),
                scope='Exact basename mentions in sibling .node files and UTF-8 packed JS, HTML or JSON. '
                      'No application run. A mention does not identify a launcher, window or layout.',
                packages=records)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('review', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    report = inspect(args.review.absolute())
    with args.output.open('x', encoding='utf8') as dst:
        json.dump(report, dst, ensure_ascii=False, indent=2)
        dst.write('\n')
    print(report['summary'])
