"""Read individual 7z segments in SFX images. No extracted executable is started."""
import argparse
import hashlib
import json
import mmap
from pathlib import Path
import runpy
import struct
import subprocess
import tempfile
import zlib

api = runpy.run_path(str(Path(__file__).with_name('read-packaged-ui.py')))
Form = api['script']('read-vcl-titles')['Form']
MIB = 1024 * 1024
REGISTERED = 'b314fd5eca96e2697dbb4f238011e0b84657dbd087bc6e8f3a16b70dcc0f81f3'


def segments(raw):
    pos = 0
    while (pos := raw.find(api['ARCHIVE_MAGIC'], pos + 1)) > 0:
        if pos + 32 > len(raw):
            break
        crc, offset, size, tail = struct.unpack_from('<IQQI', raw, pos + 8)
        end = pos + 32 + offset + size
        if (0 < size <= MIB and end <= len(raw) and crc == zlib.crc32(raw[pos+12:pos+32])
                and tail == zlib.crc32(raw[end-size:end])):
            yield pos, end


def inspect(data, group, known, output):
    def read(mode, *args):
        return subprocess.run(['C:/Program Files/7-Zip/7z.exe', mode, '-t7z', '-sccUTF-8',
                               '-bd', '-spd', *args, '--', str(data)], capture_output=True,
                              check=True, stdin=subprocess.DEVNULL, timeout=25).stdout

    def describe(raw):
        key = hashlib.sha256(raw).hexdigest()
        if key in known:
            return dict(sameResourceAs=key)
        return dict(sha256=key, **Form(raw).describe())

    listing = read('l', '-slt').decode('utf8').replace('\r', '').split('\n----------\n', 1)[1]
    items = [dict(line.split(' = ', 1) for line in entry.splitlines() if ' = ' in line)
             for entry in listing.strip().split('\n\n')]
    exes = [d for d in items if d['Path'].lower().endswith('.exe')]
    group.update(entries=len(items), executables=len(exes), members=[])
    if len(exes) > 16 or sum(int(d['Size']) for d in items) > 68*MIB:
        group['directoryOnly'] = [d['Path'] for d in exes]
        return
    for entry in exes:
        name = entry['Path']
        if (entry['Encrypted'] != '-' or not 0 < int(entry['Size']) <= 27*MIB
                or any(c in name for c in '*?') or sum(
                    d['Path'].casefold() == name.casefold() for d in items) != 1):
            raise ValueError('unsupported member metadata')
        buf = read('x', '-so', '-i!' + name)
        if len(buf) != int(entry['Size']) or zlib.crc32(buf) != int(entry['CRC'], 16):
            raise ValueError('invalid member')
        templates = []
        try:
            rec = api['resource_shape'](buf, describe_form=describe, on_dialog=templates.append)
        except ValueError as exc:
            rec = dict(sha256=hashlib.sha256(buf).hexdigest(), unresolved=str(exc)[:256])
        else:
            for template in templates:
                if hashlib.sha256(template).hexdigest() == REGISTERED:
                    (output/'class.bin').write_bytes(template)
                    rec['fixtureSha256'] = REGISTERED
        group['members'].append(dict(name=name, **rec))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('roles', 'vcl', 'output'):
        parser.add_argument(key, type=Path)
    parser.add_argument('--offset', type=int, help='limit inspection to one recorded segment offset')
    args = parser.parse_args()
    known = json.loads(args.vcl.read_bytes())['sources']
    args.output.mkdir(parents=True, exist_ok=False)
    groups = []
    for row in json.loads(args.roles.read_bytes())['records']:
        if 'resources' not in row:
            continue
        path = Path(row['paths'][0])
        with path.open('rb') as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as raw:
            if raw.find(b';!@Install@!UTF-8!') < 0:
                continue
            if hashlib.sha256(raw).hexdigest() != row['sha256']:
                raise ValueError('changed source image')
            for pos, end in segments(raw):
                if args.offset is not None and pos != args.offset:
                    continue
                group = dict(path=str(path), sha256=row['sha256'], offset=pos, length=end-pos)
                with tempfile.TemporaryDirectory() as temp:
                    data = Path(temp)/'segment.7z'
                    data.write_bytes(memoryview(raw)[pos:end])
                    inspect(data, group, known, args.output)
                groups.append(group)
                if args.offset is not None:
                    break
        if args.offset is not None and groups:
            break
    if not groups:
        raise ValueError('no matching segments')
    (args.output/'segments.json').write_text(json.dumps(groups, indent=2, ensure_ascii=False), encoding='utf8')


if __name__ == '__main__':
    main()
