"""Reconcile the installed model worker and WMP dispatchers without starting them."""
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

from pe_inspect import PE


WORKER = 'f374c043b4250266be93079cbf2ffc303b0df48b25e8c3c1aadbfab09035f049'


def read_calls(path, tool):
    pe = PE(path)
    data = pe.image
    fmt, step = ('<Q', 8) if pe.is64 else ('<I', 4)
    nt = struct.unpack_from('<I', data, 60)[0]
    base = struct.unpack_from(fmt, data, nt + (48 if pe.is64 else 52))[0]
    start, size = pe.directories[1]
    modules, calls = [], {}

    def string(rva):
        return data[rva:data.index(0, rva)].decode('ascii')

    for pos in range(start, start + size, 20):
        names, _, _, module, table = struct.unpack_from('<5I', data, pos)
        if not module:
            break
        modules.append(string(module).lower())
        for i in range(4096):
            rva = struct.unpack_from(fmt, data, names + i * step)[0]
            if not rva:
                break
            if rva < 1 << (step * 8 - 1):
                calls[base + table + i * step] = string(rva + 2)
    listing = subprocess.check_output([tool, '/nologo', '/disasm:nobytes', path], timeout=15)
    lines = {}
    for pc, op in re.findall(rb'^ +([0-9A-F]+): +([^\r\n]+)', listing, re.M):
        lines[int(pc, 16) - base] = ' '.join(op.decode('ascii', 'replace').split())
    refs = {}
    for pc, op in lines.items():
        slot = re.fullmatch(r'call [qd]word ptr (?:ds:)?\[([0-9A-F]+)h\]', op)
        if slot and int(slot[1], 16) in calls:
            refs[pc] = calls[int(slot[1], 16)]
    return pe, sorted(modules), lines, refs


def worker(root, path, tool):
    event = root / 'entry-events-20261219-122238/entry.json'
    records = json.loads(event.read_text(encoding='utf-8-sig'))['entries']
    record, = [r for r in records if r['sha256'] == WORKER and Path(r['path']) == path]
    if 'code=4294967295 processes=1 active=0 creates=0 shows=0 destroys=0' not in record['observed']:
        raise ValueError('expected previous no-argument observation')
    pe, modules, lines, refs = read_calls(path, tool)
    if sha256(pe.raw).hexdigest() != WORKER or modules != ['advapi32.dll', 'kernel32.dll', 'openvino.dll']:
        raise ValueError('worker version changed')
    if any(pe.directories[i][0] for i in (0, 9, 13, 14)):
        raise ValueError('unreviewed entry')
    links = {0x1c0e9: 0x6850, 0x691d: 0x3790, 0x6966: 0x3e80}
    for pc, target in links.items():
        if lines[pc] != f'call {0x140000000 + target:016X}':
            raise ValueError('worker entry changed')
    expected = {0x3954:'OpenEventW', 0x3997:'OpenEventW', 0x39da:'OpenFileMappingW',
                0x3a28:'MapViewOfFile', 0x3edd:'WaitForSingleObject', 0xebfd:'?infer@InferRequest@ov@@',
                0xf115:'?import_model@Core@ov@@', 0xf894:'?compile_model@Core@ov@@'}
    if any(not refs[pc].startswith(name) for pc, name in expected.items()):
        raise ValueError('shared memory or model interface changed')
    if lines[0x699d] != 'mov rax,0FFFFFFFFFFFFFFFFh' or lines[0x69bc] != 'ret':
        raise ValueError('unexpected return path')
    return dict(path=str(path), observation=record['observed'], evidence=str(event.relative_to(root)),
                modules=modules, role='shared memory inference worker', calls=links, interfaces=expected,
                scope='worker only, excludes caller, runtime error prompts and any subprocesses')


def media(path, ordinal, tool):
    pe, _, lines, refs = read_calls(path, tool)
    arg = ('mov edx,' if pe.is64 else 'push ') + f'0{ordinal:X}h'
    pcs = list(lines)
    matches = [pc for i, pc in enumerate(pcs) if refs.get(pc) == 'GetProcAddress'
               and arg in [lines[p] for p in pcs[max(0, i-3):i]]]
    if len(matches) != 1 or 'wmp.dll'.encode('utf-16le') not in pe.raw.lower():
        raise ValueError(f'unexpected dispatch from {path}')
    return dict(path=str(path), sha256=sha256(pe.raw).hexdigest(), arch='x64' if pe.is64 else 'Win32',
                ordinal=ordinal, lookupRva=matches[0])


def main(root, tool):
    source = root / 'entry-tasks-20261221.json'
    raw = source.read_bytes()
    pending = json.loads(raw)['pending']
    path, = pending.pop(WORKER)
    excluded = {WORKER: worker(root, Path(path), tool)}
    media_roles = []
    for digest, paths in pending.items():
        for name in paths:
            path = Path(name)
            ordinal = {'wmpconfig.exe':3004, 'wmpshare.exe':3003}.get(path.name.lower())
            if not ordinal:
                continue
            result = media(path, ordinal, tool)
            if result['sha256'] != digest:
                raise ValueError('media component changed')
            media_roles.append(result)
            if ordinal == 3004:
                media_roles.append(media(path.with_name('wmplayer.exe'), 3000, tool))
    if sorted((m['arch'], m['ordinal']) for m in media_roles) != [
            (a, o) for a in ('Win32', 'x64') for o in (3000, 3003, 3004)]:
        raise ValueError('missing media dispatcher')
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    result = dict(source=source.name, sourceHash=sha256(raw).hexdigest(), excluded=excluded,
                  dispatchers=media_roles, remaining=remaining, pending=pending)
    (root / 'entry-media-roles-20261221.json').write_text(
        json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
