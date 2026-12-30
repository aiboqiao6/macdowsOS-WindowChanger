"""Read Qt 5 x64 title signal declarations in a previously inventoried GUI entry.
Only Qt's static meta-object records are read. No image is loaded or started.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct


def inspect(data):
    header = struct.unpack_from('<I', data, 60)[0]
    machine, count = struct.unpack_from('<HH', data, header + 4)
    if (data[header:header+4] != b'PE\0\0' or machine != 0x8664 or not 0 < count <= 96
            or struct.unpack_from('<H', data, header + 24)[0] != 0x20b):
        raise ValueError('expected an x64 PE32+ image')
    size = struct.unpack_from('<H', data, header + 20)[0]
    base = struct.unpack_from('<Q', data, header + 48)[0]
    sections = [struct.unpack_from('<8sIIII', data, header + 24 + size + 40 * i) for i in range(count)]

    def offset(address):
        for _, _, start, length, raw in sections:
            if start <= address - base < start + length:
                return raw + address - base - start
        return None

    def record(name, n):
        # Qt 5 MSVC x64 moc stores one 24-byte QByteArrayData per string.
        found = []
        for hit in re.finditer(re.escape(name + b'\0'), data):
            start = hit.start() - n * 24
            if start < 0:
                continue
            strings = []
            for i in range(n):
                entry = start + i * 24
                refs, length, capacity, relative = struct.unpack_from('<iiI4xq', data, entry)
                p = entry + relative
                if (refs != -1 or capacity or not 0 <= length < 256 or not hit.start() <= p < hit.start() + 4096
                        or data[p + length:p + length + 1] != b'\0'):
                    break
                strings.append(data[p:p + length])
            if len(strings) != n or strings[0] != name:
                continue
            addresses = [base + va + start - raw for _, _, va, length, raw in sections if raw <= start < raw + length]
            if len(addresses) != 1:
                continue
            for link in re.finditer(re.escape(struct.pack('<Q', addresses[0])), data):
                pointer = struct.unpack_from('<Q', data, link.end())[0]
                meta = offset(pointer)
                if meta is None or meta + 56 > len(data):
                    continue
                fields = struct.unpack_from('<14I', data, meta)
                if fields[:2] != (8, 0) or fields[4] != fields[13] or fields[4] > n:
                    continue
                methods = []
                for i in range(fields[4]):
                    pos = meta + 4 * (fields[5] + 5 * i)
                    if pos + 20 > len(data):
                        break
                    symbol, argc, params, _, flags = struct.unpack_from('<5I', data, pos)
                    if (symbol >= n or argc or flags != 6 or meta + params * 4 + 4 > len(data)
                            or struct.unpack_from('<I', data, meta + params * 4)[0] != 43):
                        break
                    methods.append(strings[symbol].decode('ascii') + '()')
                if len(methods) == fields[4]:
                    found.append(dict(className=name.decode('ascii'), publicVoidSignals=methods))
        return found

    titles = []
    for name in sorted(set(re.findall(rb'([A-Za-z_][A-Za-z0-9_:]{0,96}TitleBar)\x00', data))):
        title = record(name, 5)
        if len(title) != 1 or sorted(title[0]['publicVoidSignals']) != [
                'closeRequested()', 'maxRestoreRequested()', 'minimizeRequested()']:
            continue
        prefix = name[:-len(b'TitleBar')]
        titles.append(dict(title=title[0], captionTypes=record(prefix + b'CaptionButton', 1),
                           otherToolTypes=record(prefix + b'ToolButton', 3)))
    return titles


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('launch', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    launch = json.loads(args.launch.read_text(encoding='utf-8-sig'))
    app = Path(launch['application'])
    if app.stat().st_size > 64 * 1024 * 1024:
        raise ValueError('image exceeds the metadata reader limit')
    data = app.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != launch['sha256'][app.name] or 'Qt5Widgets.dll' not in launch['sha256']:
        raise ValueError('image or runtime differs from the inventory')
    out = dict(reference=args.launch.parent.name, sha256=digest, declarations=inspect(data),
               scope='Qt 5 x64 static declarations only. Inheritance, widget instances, layout, input, and signal connections require a live title.',
               installedLayoutVerified=False)
    args.output.write_text(json.dumps(out, indent=2) + '\n', encoding='utf8')


if __name__ == '__main__':
    main()
