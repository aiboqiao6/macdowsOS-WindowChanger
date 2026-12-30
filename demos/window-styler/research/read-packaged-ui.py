"""Correlate pending GUI entries with INF copy lists and embedded 7z UI resources.

The archive is read through a fixed local 7-Zip tool. No entry or member runs.
Only an individual image is written, under a generated non-executable name,
for the existing resource-only Windows dialog reader.
"""
import argparse
from collections import Counter, defaultdict
from datetime import datetime
from hashlib import sha256
import json
from pathlib import Path, PureWindowsPath
import re
import runpy
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib


def script(name):
    return runpy.run_path(str(Path(__file__).with_name(name + '.py')))


safe_size = script('read-runtime-roles')['image']
dialogs = script('read-dialog-layouts')
inspect_module = script('read-launcher-titles')['inspect_module']
ARCHIVE_MAGIC = b'7z\xbc\xaf\x27\x1c'
MIB = 1024 * 1024


def inf_matches(file, path):
    """Match a literal source directory, source file, and referenced CopyFiles list."""
    if safe_size(file) > 8 * MIB:
        return []
    raw = file.read_bytes()
    encoding = 'utf-16' if raw[:2] in (b'\xff\xfe', b'\xfe\xff') else 'utf-8-sig'
    lines = raw.decode(encoding, errors='replace').splitlines()
    sections = defaultdict(list)
    section = ''
    for text in lines:
        line = text.partition(';')[0].strip()
        if line.startswith('[') and line.endswith(']'):
            section = line[1:-1].strip().casefold()
        elif section and line:
            sections[section].append(line)
    if 'version' not in sections:
        return []
    def pairs(section):
        for line in sections.get(section, ()):
            key, eq, value = line.partition('=')
            if eq:
                yield key.strip().casefold(), [v.strip(' \t"') for v in value.split(',')]
    version = dict(pairs('version'))
    if not version.get('class') or not version.get('signature'):
        return []
    relative = str(path.relative_to(file.parent)).casefold()
    sources = []
    for sec in sections:
        if not re.fullmatch(r'sourcedisksfiles(?:\.\w+)?', sec):
            continue
        for name, data in pairs(sec):
            if name != path.name.casefold():
                continue
            for disks in sections:
                if not re.fullmatch(r'sourcedisksnames(?:\.\w+)?', disks):
                    continue
                if '.' in sec and '.' in disks and sec.split('.')[1] != disks.split('.')[1]:
                    continue
                for idx, values in pairs(disks):
                    if idx != data[0]:
                        continue
                    sub = (values + [''] * 4)[3].strip('\\')
                    folder = (data + [''])[1].strip('\\')
                    if str(PureWindowsPath(sub, folder, name)).casefold() == relative:
                        sources.append([sec, disks, idx])
    if not sources:
        return []
    copied = set()
    for sec, lines in sections.items():
        for line in lines:
            if '=' in line:
                continue
            fields = [v.strip(' \t"') for v in line.split(',')]
            if ((fields[1] if len(fields) > 1 and fields[1] else fields[0]).casefold() == path.name.casefold()):
                copied.add(sec)
    # Distinct architecture-specific sections may copy an identically named
    # helper. Respect the disk/source decoration, not the helper's PE width.
    arches = {sec.split('.')[1] for pair in sources for sec in pair[:2] if '.' in sec}
    def compatible(section):
        match = re.search(r'\.nt(amd64|arm64|x86|arm|ia64)(?:\.|$)', section)
        return not arches or not match or match[1] in arches
    links = sorted({(parent, v.casefold()) for parent in sections if compatible(parent)
                    for k, vals in pairs(parent) if k == 'copyfiles'
                    for v in vals if v.casefold() in copied})
    if not links:
        return []
    return [dict(inf=str(file), digest=sha256(raw).hexdigest(), deviceClass=version['class'][0],
                 sources=sources, copyLists=sorted({s for _, s in links}), references=len(links))]


def archive_start(data):
    pos = data.find(ARCHIVE_MAGIC)
    while pos > 0 and pos + 32 <= len(data):
        crc, offset, length, tail_crc = struct.unpack_from('<IQQI', data, pos + 8)
        start = pos + 32 + offset
        if (0 < length <= MIB and start + length <= len(data)
                and crc == zlib.crc32(data[pos+12:pos+32])
                and tail_crc == zlib.crc32(data[start:start+length])):
            return pos
        pos = data.find(ARCHIVE_MAGIC, pos + 1)
    return None


def resource_shape(data, *, describe_form=None, on_dialog=None):
    if data[:2] != b'MZ':
        raise ValueError('member is not a Windows image')
    pos, = struct.unpack_from('<I', data, 60)
    if data[pos:pos+4] != b'PE\0\0':
        raise ValueError('missing PE header')
    machine, = struct.unpack_from('<H', data, pos + 4)
    subsystem, = struct.unpack_from('<H', data, pos + 24 + 68)
    shapes = Counter()
    forms = []
    def record_form(_, template):
        forms.append(describe_form(template))
    def record(_, template):
        if any(template):
            shapes[json.dumps(dialogs['describe'](template), sort_keys=True)] += 1
            if on_dialog:
                on_dialog(template)
    with TemporaryDirectory(prefix='title-resource-') as folder:
        image = Path(folder) / 'resource.bin'
        image.write_bytes(data)
        resource = inspect_module(image, dialogs['resources']['reader'](
            on_form=record_form if describe_form else None, on_dialog=record))
    if resource.get('error') or resource.get('warnings'):
        raise ValueError('incomplete dialog resource read: ' + str(resource))
    if describe_form and len(forms) != resource.get('templates', {}).get('streamed-form', 0):
        raise ValueError('incomplete form inventory')
    if forms:
        resource['forms'] = forms
    return dict(machine={0x14c:'x86', 0x8664:'x64', 0xaa64:'arm64'}.get(machine, hex(machine)),
                subsystem=subsystem, sha256=sha256(data).hexdigest(), **resource,
                dialogs=[dict(**json.loads(k), count=v) for k, v in sorted(shapes.items())])


def members(tool, path, offset, *, archive_limit=64 * MIB, member_limit=16 * MIB, describe_form=None):
    safe_size(tool)
    def run(mode, option, *members):
        return subprocess.run([str(tool), mode, '-sccUTF-8', '-bd', '-spd', option, '--',
                               str(path), *members], check=True, capture_output=True,
                              stdin=subprocess.DEVNULL, timeout=20).stdout
    listing = run('l', '-slt').decode('utf-8-sig').replace('\r', '')
    head, sep, body = listing.partition('\n----------\n')
    if not sep or '\nType = 7z\n' not in head or f'\nOffset = {offset}\n' not in head:
        raise ValueError('unexpected container metadata')
    items = [dict(line.split(' = ',1) for line in group.splitlines() if ' = ' in line)
             for group in body.strip().split('\n\n')]
    files = [item for item in items if item.get('Path','').casefold().endswith('.exe')]
    if len(files) > 16 or sum(int(i['Size']) for i in items) > archive_limit:
        raise ValueError('archive exceeds UI resource review size')
    result = []
    for item in files:
        name = item['Path']
        if (not 0 < int(item['Size']) <= member_limit or item.get('Encrypted') != '-'
                or not re.fullmatch(r'[\w .()\\/-]+', name) or PureWindowsPath(name).anchor
                or '..' in PureWindowsPath(name).parts
                or sum(other.get('Path','').casefold()==name.casefold() for other in items)!=1):
            raise ValueError('unsupported member metadata')
        raw = run('x', '-so', name)
        if len(raw) != int(item['Size']) or zlib.crc32(raw) != int(item['CRC'],16):
            raise ValueError('member integrity mismatch')
        result.append(dict(name=name, size=len(raw), **resource_shape(raw, describe_form=describe_form)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--report', default='packaged-ui-by-source.json',
                        help='New report filename inside shared-hosts')
    parser.add_argument('--tool', type=Path, default=Path('C:/Program Files/7-Zip/7z.exe'))
    args = parser.parse_args()
    root = args.folder / 'shared-hosts'
    if not re.fullmatch(r'[a-zA-Z0-9_-]+[.]json',args.report) or (root/args.report).exists():
        parser.error('Expected a fresh JSON report name')
    previous = json.loads((root/'entry-interfaces.json').read_text(encoding='utf-8-sig'))
    output, errors = [], []
    for bucket in ('assigned', 'unresolvedGroups'):
        for group in previous[bucket]:
            for file in group['paths']:
                path = Path(file)
                try:
                    if safe_size(path) > 128 * MIB:
                        raise ValueError('image too large')
                    raw = path.read_bytes()
                    if sha256(raw).hexdigest() != group['sha256'].lower():
                        raise ValueError('image differs from inventory')
                    links = []
                    for parent in path.parents[:2]:
                        for inf in sorted(parent.glob('*.inf')):
                            links.extend(inf_matches(inf, path))
                    offset = archive_start(raw)
                    if not links and not offset:
                        continue
                    payloads = members(args.tool, path, offset) if offset else []
                    output.append(dict(path=file,sha256=group['sha256'],prior=bucket,inf=links,
                                       archiveOffset=offset,members=payloads))
                except (OSError, ValueError, KeyError, struct.error, subprocess.SubprocessError) as exc:
                    errors.append(dict(path=file,reason=str(exc)))
    payloads = [m for row in output for m in row['members']]
    summary = dict(inputGroups=sum(len(previous[key]) for key in ('assigned','unresolvedGroups')),
                   inputPaths=sum(len(g['paths']) for key in ('assigned','unresolvedGroups') for g in previous[key]),
                   driverPayloads=sum(bool(r['inf']) for r in output),
                   previouslyUnassigned=sum(r['prior']=='unresolvedGroups' for r in output),
                   archives=sum(bool(r['archiveOffset']) for r in output),members=len(payloads),
                   guiMembers=sum(m['subsystem']==2 for m in payloads),
                   templateFamilies=len({json.dumps(m['dialogs'],sort_keys=True) for m in payloads if m['dialogs']}),
                   frameOccurrences=dict(sum((Counter(m['templates']) for m in payloads),Counter())),
                   structuralGroups=len({json.dumps({k:v for k,v in shape.items() if k!='count'},sort_keys=True)
                                         for m in payloads for shape in m['dialogs']}), errors=len(errors))
    report=dict(capturedAt=previous['capturedAt'], observedAt=datetime.now().astimezone().isoformat(),
                summary=summary,records=output,errors=errors,
                scope='Package metadata and embedded resources only. A copy list is not an installed or running '
                      'window. A member is not a separate installed entry. Runtime review counts are unchanged.')
    with (root/args.report).open('x', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
        stream.write('\n')
    print(summary)
    for e in errors: print(e)
    for m in payloads:print(m['machine'],m['templates'],m['hints'],len(m['dialogs']))


if __name__ == '__main__':
    main()
