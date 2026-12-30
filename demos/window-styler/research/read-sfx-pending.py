"""Read previously deferred SFX members as a CRC-checked stream, never as programs."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import tempfile
import zlib

sfx = runpy.run_path(str(Path(__file__).with_name('read-sfx-segments.py')))
api = sfx['api']
MIB = sfx['MIB']


EMPTY = '4cf716efaf68e0cb2ec45ec55d291050b5712b05653cae68edbb999f803d2a98'


def scan(raw, folder, output):
    shapes = Counter()
    skipped = []
    def record(_, template):
        try:
            shape = api['dialogs']['describe'](template)
        except (ValueError, struct.error) as exc:
            skipped.append(dict(size=len(template), sha256=hashlib.sha256(template).hexdigest(),
                                empty=not any(template), reason=str(exc)))
            return
        if not shape['children'] and hashlib.sha256(template).hexdigest() == EMPTY:
            (output/'empty.bin').write_bytes(template)
            shape['fixtureSha256'] = EMPTY
        shapes[json.dumps(shape, sort_keys=True)] += 1
    image = folder / 'resource.bin'
    image.write_bytes(raw)
    resource = api['inspect_module'](image, api['dialogs']['resources']['reader'](on_dialog=record))
    header, = struct.unpack_from('<I', raw, 60)
    if raw[:2] != b'MZ' or raw[header:header+4] != b'PE\0\0':
        raise ValueError('unexpected image')
    return dict(subsystem=struct.unpack_from('<H', raw, header+92)[0], **resource, skipped=skipped,
                dialogs=[dict(**json.loads(k), count=v) for k,v in sorted(shapes.items())])


def batch(data, expected, deferred):
    tool = ['C:/Program Files/7-Zip/7z.exe']
    def run(mode, *args):
        return subprocess.run([*tool, mode, '-t7z', '-sccUTF-8', '-bd', *args, '--', str(data)],
                              check=True, capture_output=True, stdin=subprocess.DEVNULL, timeout=90).stdout
    body = run('l', '-slt').decode('utf8').replace('\r', '').split('\n----------\n', 1)[1]
    entries = [dict(line.split(' = ', 1) for line in entry.splitlines() if ' = ' in line)
               for entry in body.strip().split('\n\n')]
    files = [d for d in entries if d['Path'].lower().endswith('.exe')]
    if expected and [d['Path'] for d in files] != expected:
        raise ValueError('directory changed')
    if expected and files and all(d['Encrypted'] == '+' for d in files):
        deferred.update(encrypted=len(files), sizesAndCrc=[[int(d['Size']), d.get('CRC')] for d in files])
        return
    if (len(files) > 128 or sum(int(d['Size']) for d in files) > 192*MIB
            or any(d['Encrypted'] != '-' or not 0 < int(d['Size']) <= 32*MIB for d in files)):
        raise ValueError('unsupported executable list')
    stream = memoryview(run('x', '-so', '-ir!*.exe'))
    for entry in files:
        size = int(entry['Size'])
        buf, stream = stream[:size], stream[size:]
        if len(buf) != size or zlib.crc32(buf) != int(entry['CRC'], 16):
            raise ValueError('unexpected stream order or checksum')
        yield entry['Path'], buf
    if stream:
        raise ValueError('unexpected trailing data')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    sources, images, deferred = {}, {}, {}
    for group in json.loads(args.inventory.read_bytes()):
        pending = {m['name'] for m in group['members'] if 'unresolved' in m or
                   any(not d['children'] for d in m.get('dialogs', []))}
        if not pending and not group.get('directoryOnly'):
            continue
        path = Path(group['path'])
        with path.open('rb') as source, tempfile.TemporaryDirectory() as temp:
            if path not in sources:
                sources[path] = hashlib.file_digest(source,'sha256').hexdigest()
            if sources[path] != group['sha256'] or not 0 < group['length'] <= 320*MIB:
                raise ValueError('unexpected source')
            source.seek(group['offset'])
            folder = Path(temp)
            data = folder/'segment.7z'
            data.write_bytes(source.read(group['length']))
            status = {}
            for name, raw in batch(data, group.get('directoryOnly'), status):
                if pending and name not in pending:
                    continue
                key = hashlib.sha256(raw).hexdigest()
                if key not in images:
                    images[key] = dict(**scan(raw, folder, args.output.parent), origins=[])
                images[key]['origins'].append([group['sha256'],group['offset'],name])
            if status:
                deferred[group['offset']] = status
    args.output.write_text(json.dumps(dict(images=images, deferred=deferred), ensure_ascii=False, indent=2), encoding='utf8')


if __name__ == '__main__':
    main()
