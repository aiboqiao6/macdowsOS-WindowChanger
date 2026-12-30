"""Reconcile reviewed, version-specific native tasks with the GUI entry inventory.

Read PE data and static calls only. No image is activated, and a delegated
program is never excluded on the strength of its caller's classification.
"""
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

from pe_inspect import PE


FORWARD = 'verified launch and wait'
POWER = 'power request helper'
DISPLAY = 'display message only'
SERVICE = 'service notification only'
EMPTY = 'empty main'
IPC = 'named pipe file worker'
MODE = 'power notification worker'
REVIEWED = {
    'd6277e520402c6b1514c0eee36a506101dee323caf598071a6392d77e7689fa3': DISPLAY,
    '0f4b75fa313a2bc16642f0da18dbb4c2768a78033296a9c1b47f7b840dceba8d': DISPLAY,
    '9bc290a1d6dcd63bd40d9bdc0e4f7473c083f412f9da2309175fe6ba215db1f5': SERVICE,
    '7b92027b4ff610b182f49be7d762e2d6802d115839a7e098e34e4ecf5ce34b6c': SERVICE,
    '50d36f63c17f2255f9e48fc5c8002dcf5685b2215b398fc4909183cd0d3af9b9': EMPTY,
    'fb5f28876dbb126528f936ead3fd109f4632e7025997d5e3b1e352d035d0efc2': IPC,
    'f93774332447affebdb98773f4dcba3b326501962c44182e81da1ff3a867fa09': IPC,
    '9a2b3ef243554882da0a504fb4aa36b672bb218b2871b17d165539e1867c4481': IPC,
    '307c5784ef4de928ee93ef6608720f16d1e294b7f5d4587d350f63faf716fa2c': MODE,

    '5efc8b5d403532c80f23e4f0e3f891bcf9ed82fef64b3581be923f546f1e5e93': FORWARD,
    'f6f00e3d1ea4c0dae2ea3e32b5a53f27a36ba587dbc4f3f2950fc1b1d0a21e5d': FORWARD,
    'b16e278f886ef5a17202c09e2b725e8576242d23f7de8c7587251af624431c6c': POWER,
}
CONFIG = 'b72491e7784ca2bd4f9e9e039b455f56a39707bec8fb80e108f4e3a5537b48b1'


def inspect(path, digest, tool):
    pe = PE(path)
    if sha256(pe.raw).hexdigest() != digest:
        raise ValueError('reviewed image changed')
    if any(pe.directories[i][0] for i in (0, 9, 13, 14)):
        raise ValueError('unexpected exports, TLS, delayed imports or managed entry')
    r = pe.directories[2][0]
    types = [struct.unpack_from('<I', pe.image, r + 16 + 8*i)[0]
             for i in range(sum(struct.unpack_from('<HH', pe.image, r + 12)))]
    if not set(types) <= {3, 14, 16, 24}:
        raise ValueError('unexpected application resources')
    data = pe.image
    def name(offset):
        return data[offset:data.index(0, offset)].decode('ascii')
    imports = {}
    slots = {}
    nt = struct.unpack_from('<I', data, 60)[0]
    step = 8 if pe.is64 else 4
    base = struct.unpack_from('<Q' if pe.is64 else '<I', data, nt + (48 if pe.is64 else 52))[0]
    start, size = pe.directories[1]
    for pos in range(start, start + size, 20):
        names, _, _, module, table = struct.unpack_from('<5I', data, pos)
        if not module:
            break
        entries = imports.setdefault(name(module).lower(), [])
        for i in range(1024):
            offset = struct.unpack_from('<Q' if pe.is64 else '<I', data, names + step*i)[0]
            if not offset:
                break
            if offset >> 31:
                raise ValueError('unreviewed ordinal')
            entries.append(name(offset + 2))
            slots[base + table + step*i] = entries[-1]
    listing = subprocess.check_output([tool, '/nologo', '/disasm:nobytes', path], timeout=12)
    role = REVIEWED[digest]
    # These ranges are reviewed application code in specific images, not
    # signatures for classifying other builds. Addresses are relative to the PE.
    scopes = {
        DISPLAY: (0x1000, 0x1026, ['SendMessageW']),
        SERVICE: (0x1000, 0x10de, ['OpenSCManagerW', 'OpenServiceW', 'QueryServiceStatus',
                                  'ControlService', 'SetLastError', 'CloseServiceHandle', 'CloseServiceHandle']),
        EMPTY: (0x1000, 0x1002, []),
        IPC: (0x1520, 0x1855, ['CreateNamedPipeW', 'ConnectNamedPipe', 'ReadFile', 'WriteFile',
                               'DisconnectNamedPipe', 'CommandLineToArgvW', 'WaitForMultipleObjects']),
        MODE: (0x13c0, 0x1a6a, ['PowerSettingRegisterNotification', 'WaitForMultipleObjects',
                                'RegNotifyChangeKeyValue', 'PowerGetActiveScheme']),
    }
    refs = [(int(pc, 16) - base, slots[int(slot, 16)]) for pc, slot in
            re.findall(rb'^ +([0-9a-f]+): [^\r\n]*?\[([0-9a-f]+)h\]', listing, re.I | re.M)
            if int(slot, 16) in slots]
    code = next(data[rva:rva+n] for section, rva, n, *_ in pe.sections if section == '.text')
    result = dict(role=role, resourceTypes=types, imports=imports, textHash=sha256(code).hexdigest())
    if role in scopes:
        main, end, expected = scopes[role]
        if pe.is64 != (role != IPC) or not re.search(rb'call +0*%X\b' % (base + main), listing):
            raise ValueError('missing reviewed main call')
        if not re.search(rb' 0*%X: ret\b' % (base + end), listing):
            raise ValueError('unexpected main return')
        task = [item for pc, item in refs if 0x1000 <= pc <= end]
        if (task != expected if role in (DISPLAY, SERVICE, EMPTY) else not set(expected) <= set(task)):
            raise ValueError(f'unexpected task operations: {task}')
        if imports.get('user32.dll', []) != (['SendMessageW'] if role == DISPLAY else []):
            raise ValueError('unexpected window interface')
        if role == EMPTY and data[main:end+1] != bytes.fromhex('33c0c3'):
            raise ValueError('expected immediate zero return')
        loaders = [pc for pc, name in refs if name in ('LoadLibraryExW', 'GetProcAddress')]
        if len(loaders) != 7 or min(loaders) <= end:
            raise ValueError('unexpected runtime resolver')
        return dict(result, mainRva=main, lastReturnRva=end, taskReferences=task, resolverReferences=loaders)
    calls = [slots[int(addr, 16)] for addr in re.findall(rb'call\s+dword ptr ds:\[([0-9a-f]+)h\]', listing, re.I)
             if int(addr, 16) in slots]
    if role == FORWARD:
        required = ['GetModuleFileNameW', 'PathCchRemoveFileSpec', 'PathCchAppend',
                    'CreateProcessW', 'WaitForSingleObject', 'GetExitCodeProcess']
        marker, user = 'MicrosoftEdgeUpdate.exe', 'wsprintfW'
    else:
        required = ['ExitWindowsEx']
        marker, user = '-shutdown', 'ExitWindowsEx'
    if (imports.get('user32.dll') != [user] or marker.encode('utf-16le') not in pe.raw
            or any(item not in calls for item in required)
            or any(s.startswith(('LoadLibrary', 'GetProcAddress', 'CoCreate')) for s in slots.values())):
        raise ValueError(f'unconfirmed task {path}: {calls}')
    return dict(result, directCalls=[item for item in calls if item in required], marker=marker)


def main(source, managed, tool, output):
    raw = source.read_bytes()
    inventory = json.loads(raw.decode('utf-8-sig'))
    clr = json.loads(managed.read_text(encoding='utf-8-sig'))
    if (clr['sourceHash'].lower() != sha256(raw).hexdigest()
            or [r['sha256'] for r in clr['records']] != [CONFIG]):
        raise ValueError('expected matching managed review')
    groups = defaultdict(set)
    for group in inventory['groups']:
        for entry in group['files']:
            groups[entry['sha256']].add(entry['path'])
    for path, entry in inventory['replacements'].items():
        groups[entry['sha256']].add(path)
    def totals():
        return dict(groups=len(groups), paths=sum(map(len, groups.values())))
    original = totals()
    if original != dict(groups=clr['groups'], paths=clr['paths']):
        raise ValueError('manifest accounting mismatch')
    excluded = {}
    for digest in [CONFIG, *REVIEWED]:
        paths = sorted(groups.pop(digest))
        if not paths or any(sha256(Path(p).read_bytes()).hexdigest() != digest for p in paths):
            raise ValueError('task version changed')
        details = inspect(paths[0], digest, tool) if digest in REVIEWED else dict(role='managed configuration', source=managed.name)
        excluded[digest] = dict(paths=paths, **details)
    for role in (DISPLAY, SERVICE, IPC):
        if len({r['textHash'] for r in excluded.values() if r['role'] == role}) != 1:
            raise ValueError('unexpected code variants')
    result = dict(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  scope='Static application-owned title roles only. System prompts and launched targets are separate.',
                  original=original, excluded=excluded, remaining=totals(),
                  pending={k:sorted(v) for k,v in groups.items()})
    output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(original, result['remaining'])


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:]))
