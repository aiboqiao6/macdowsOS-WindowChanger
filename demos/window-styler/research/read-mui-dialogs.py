"""Match local split dialog resources by MUI identity, including cross-architecture peers."""
import argparse
import ctypes as ct
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import struct


def metadata(path):
    # FILEMUIINFO (WinNls.h). Offsets are byte offsets, not DWORD indices.
    api = ct.WinDLL('kernel32', use_last_error=True).GetFileMUIInfo
    word = ct.c_uint32
    api.argtypes = [word, ct.c_wchar_p, ct.c_void_p, ct.POINTER(word)]
    api.restype = ct.c_int
    length = word(1024)
    while length.value <= 1024 * 1024:
        buf = ct.create_string_buffer(length.value)
        struct.pack_into('<II', buf, 0, len(buf), 1)
        if api(0x0b, str(path), buf, ct.byref(length)):
            fields = struct.unpack_from('<III16s16s7I', buf)
            count, start = fields[9:11]
            if count and (start < 72 or start + 4 * count > len(buf)):
                raise ValueError('invalid MUI type list')
            types = struct.unpack_from('<%dI' % count, buf, start) if count else ()
            return fields[2], fields[3].hex(), fields[4].hex(), sorted(types)
        if ct.get_last_error() != 122 or length.value <= len(buf):
            raise ct.WinError(ct.get_last_error())
    raise ValueError('large MUI descriptor')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('folder', type=Path)
    ap.add_argument('--directory-batch', action='store_true', help='Use only the additional directory inventory')
    args = ap.parse_args()
    folder = args.folder
    if args.directory_batch:
        delta = json.loads((folder/'ui-entrypoints.json').read_text(encoding='utf-8-sig'))
        data = dict(capturedAt=delta['inventoryTime'], unresolvedGroups=delta['records'])
        if (folder/'native-dialog-roles.json').is_file():
            pending = json.loads((folder/'native-dialog-roles.json').read_text(encoding='utf-8-sig'))
            if pending['capturedAt'] != delta['inventoryTime']:
                raise ValueError('mixed inventories')
            keys = {r['sha256'] for r in delta['records']}
            data['unresolvedGroups'] = [g for g in pending['unresolvedGroups'] if g['sha256'] in keys]
        batches = [folder]
    else:
        data = json.loads((folder/'expanded-title-evidence.json').read_text(encoding='utf-8-sig'))
        batches = [folder, folder/'registration-supplement', folder/'shortcut-supplement']
    local = runpy.run_path(str(Path(__file__).with_name('read-unclassified-titles.py')))['local']
    excluded = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))['excluded']
    def available(path):
        try:
            return local(path) and not any(excluded(p.lstat()) for p in (path, *path.parents))
        except OSError:
            return False
    read = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))['reader']()
    paths = {Path(p): group['sha256'] for group in data['unresolvedGroups'] for p in group['paths']}
    links = {}
    for base in batches:
        batch = json.loads((base/'launcher-titles.json').read_text(encoding='utf-8-sig'))
        if batch['inventoryTime'] != data['capturedAt']:
            raise ValueError('mismatched inventories')
        for row in batch['records']:
            links[Path(row['path'])] = [Path(m['path']) for m in row['modules']]
    win = Path(os.environ['SystemRoot'])
    system = [win/'System32', win/'SysWOW64']
    records, failures, owners = [], [], {}
    for path, digest in paths.items():
        if not available(path) or not path.is_file():
            failures.append([str(path), 'entry unavailable'])
            continue
        with path.open('rb') as stream:
            actual = hashlib.file_digest(stream, 'sha256').hexdigest()
        if actual != digest:
            failures.append([str(path), 'entry changed or unavailable'])
            continue
        for source in [path] + links.get(path, []):
            owners.setdefault(source, []).append(str(path))
    for source, entries in owners.items():
        try:
            if not available(source) or not source.is_file():
                raise ValueError('missing or nonlocal module')
            kind, checksum, service, types = metadata(source)
            if kind != 2 or 5 not in types or not int(checksum, 16) or not int(service, 16):
                continue
            row = dict(path=str(source), entries=entries, checksum=checksum, serviceChecksum=service,
                       muiTypes=types, matches=[], layoutVerified=False)
            records.append(row)
            # No directory crawl: only culture subdirectories and the exact module name.
            roots = system if source.parent in system else [source.parent]
            for root in roots:
                for path in sorted(root.glob('*/' + source.name + '.mui')):
                    if not available(path) or not re.fullmatch('[a-zA-Z0-9-]{2,24}', path.parent.name):
                        continue
                    if metadata(path) != (4, checksum, service, types):
                        continue
                    info = read(path)
                    if info.get('error') or info.get('warnings'):
                        failures.append([str(path), 'dialog read'])
                        continue
                    row['matches'].append(dict(path=str(path), sameDirectoryTree=root == source.parent,
                                                templates=info['templates']))
        except (ValueError, OSError, struct.error) as error:
            failures.append([str(source), str(error)])
    report = dict(inventoryTime=data['capturedAt'], entries=len(paths), modules=len(owners),
                  records=records, errors=failures,
                  scope='Matching local resource signatures only. Does not establish which file the loader selects, '
                        'the window role, an editable title or an attached adapter.')
    (folder/'mui-dialogs.json').write_text(json.dumps(report, indent=2, ensure_ascii=False)+'\n', encoding='utf-8')
    print(len(paths), len(owners), 'split dialog modules', len(records), 'errors', len(failures))


if __name__ == '__main__':
    main()
