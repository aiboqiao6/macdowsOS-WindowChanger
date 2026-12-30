"""Reconcile two WMP helper roles using previously reviewed local DLL builds.
Read PE data only. Neither the dispatchers nor their targets are loaded.
"""
from hashlib import sha256
import json
from pathlib import Path
from struct import unpack_from
import sys
from uuid import UUID

from pe_inspect import PE


# The code references below apply only to these exact two images. In particular
# a new version may implement different roles behind the same ordinal.
BUILDS = {
    'x64': ('System32', '5a001fceb310d92634396640e10bea1725bd2cd2cb0f7d78bbecd71db2d74d9d',
            0xa9fd0, 0x303f70, 0x8340b0, 0x8033d0, 0x95310, 0x9552f),
    'Win32': ('SysWOW64', 'b02b3734237edd8239b9214bc3377c2af56a78116e439749c3b224b2a3dcb836',
              0x2f9dc0, 0x4b2dd4, 0x779e8, 0x6e1a0, 0x2e8190, 0x2e830c),
}
LIBRARIES = {
    'Music': '2112ab0a-c86a-4ffe-a368-0de96e47012e',
    'Videos': '491e922f-5643-4af4-a7eb-4e7a138d8174',
    'Pictures': 'a990ae9f-a03b-4e80-94bc-9912d7504104',
    'RecordedTV': '1a6fdba2-f42d-4358-a798-b74d745926c5',
}
COMMANDS = ['PromptLUA', 'SetDVDParentalLevel', 'HMEFixRegistryKeys', 'RemoveHMEDevice',
            'DisableHMEDevice', 'RestoreHMEDevice', 'HMEOn', 'HMEOff']


def roles(arch):
    folder, digest, share, target, lock, library, config, invalid = BUILDS[arch]
    path = Path('C:/Windows') / folder / 'wmp.dll'
    pe = PE(path)
    if sha256(pe.raw).hexdigest() != digest or pe.is64 != (arch == 'x64'):
        raise ValueError(f'Review changed media runtime: {path}')
    data = pe.image
    base, n, _, table = unpack_from('<4I', data, pe.directories[0][0] + 16)
    if base != 3000 or n < 5 or unpack_from('<2I', data, table + 12) != (share, config):
        raise ValueError('Unexpected exports')
    if data[share] != 0xe9 or share + 5 + unpack_from('<i', data, share + 1)[0] != target:
        raise ValueError('Unreviewed sharing target')
    mutex = 'Local\\/WMP-WMC/SharingProcessMutex'
    if not data.startswith((mutex + '\0').encode('utf-16le'), lock):
        raise ValueError('Sharing worker changed')
    for offset, value in zip((0, 32, 16, 48), LIBRARIES.values(), strict=True):
        if not data.startswith(UUID(value).bytes_le, library + offset):
            raise ValueError('Expected SDK KnownFolders.h library identifiers')
    if unpack_from('<I', data, invalid + 1)[0] != 0x80070057 or any(
            (cmd + '\0').encode('utf-16le') not in data for cmd in COMMANDS):
        raise ValueError('Configuration dispatcher changed')
    return dict(path=str(path), sha256=digest, roles={
        3003: dict(role='media library sharing task', entry=hex(share), target=hex(target),
                   mutex=mutex, libraryIds=LIBRARIES),
        3004: dict(role='configuration command dispatcher', entry=hex(config),
                   commands=COMMANDS, unknownArgument=hex(invalid), result='E_INVALIDARG')})


def main(root):
    source = root / 'entry-dui-dispatch-20261221.json'
    raw = source.read_bytes()
    pending = json.loads(raw)['pending']
    previous = root / 'entry-media-roles-20261221.json'
    runtimes = {arch: roles(arch) for arch in BUILDS}
    resolved = {}
    for row in json.loads(previous.read_bytes())['dispatchers']:
        arch, ordinal, digest = row['arch'], row['ordinal'], row['sha256']
        if ordinal == 3000:
            continue
        if pending.pop(digest) != [row['path']] or sha256(Path(row['path']).read_bytes()).hexdigest() != digest:
            raise ValueError('Dispatcher changed')
        resolved[digest] = dict(**row, role=runtimes[arch]['roles'][ordinal]['role'])
    if {(r['arch'], r['ordinal']) for r in resolved.values()} != {(a, o) for a in BUILDS for o in (3003, 3004)}:
        raise ValueError('Incomplete dispatcher set')
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(), dispatchSource=previous.name,
                  runtimes=runtimes, resolved=resolved, pending=pending, remaining=remaining,
                  scope='Static helper roles only. Excludes player, system prompts and UI provided by other components.')
    (root / 'entry-media-tasks-20261221.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]))
