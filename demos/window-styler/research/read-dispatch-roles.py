"""Resolve reviewed launchers and graphics configuration helpers as title roles.

Read local images and the registered COM target only. Do not start any of
the candidates or let a launcher's classification carry to its targets.
"""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import struct
import sys
import uuid
import winreg


here = Path(__file__).resolve().parent
read_calls = runpy.run_path(str(here / 'read-media-entry-roles.py'))['read_calls']
packaged = runpy.run_path(str(here / 'read-packaged-ui.py'))
FORWARD = '83018186cefea77a35fdb6b7774df669ca0574205931a1d3b7be2cc41c82c562'
SFX = '420edb674651bf2e70829145a0eef1cb9cc12135a394cd7d76fc94b28c9e913e'
GRAPHICS = {'377b22909ab5de04cc858e8b9cc13f78b796ddb3e739bf1ef90796a47ec0c68e',
            'dbaa28101fb276d92893e7e426eb38dda5fbe7370fb98fe03514639637c7076b'}


def load(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def dispatch(root, path):
    sample, = [r for r in load(root / 'packaged-ui-by-source.json')['records'] if r['sha256'] == SFX]
    raw = path.read_bytes()
    offset = packaged['archive_start'](raw)
    if offset != sample['archiveOffset'] or sample['path'] != str(path):
        raise ValueError('unknown SFX')
    start = raw.rindex(b';!@Install@!UTF-8!', 0, offset)
    config = raw[start:offset].decode('utf8').splitlines()
    if config[-1] != ';!@InstallEnd@!' or not {'Progress="no"', 'GUIMode="2"'} <= set(config):
        raise ValueError('unreviewed launcher configuration')
    routes = {}
    for line in config[1:-1]:
        if not line.startswith('RunProgram='):
            continue
        match = re.fullmatch(r'RunProgram="(x86|x64):\\"\%\%T\\([^"]+)\\"  %SfxVarCmdLine0%"', line)
        if not match or match[1] in routes:
            raise ValueError('ambiguous SFX target')
        routes[match[1]] = match[2]
    members = packaged['members'](Path('C:/Program Files/7-Zip/7z.exe'), path, offset)
    if (members != sample['members'] or len(members) != 2 or set(routes) != {'x86', 'x64'} or
            routes != {m['machine']:m['name'] for m in members} or
            members[0]['dialogs'] != members[1]['dialogs'] or
            members[0]['templates'] != members[1]['templates']):
        raise ValueError('SFX paths or original dialogs changed')
    return dict(role='architecture selector for Win32 tabbed dialogs', offset=offset, routes=routes,
                controls=members[0]['templates'], members=[m['sha256'] for m in members],
                source='packaged-ui-by-source.json', progress='no', guiMode=2)


def helper(root, path, digest, tool):
    pe, modules, lines, refs = read_calls(path, tool)
    if pe.is64 or any(pe.directories[i][0] for i in (0, 9, 13, 14)):
        raise ValueError('unreviewed entry points')
    data = pe.image
    r = pe.directories[2][0]
    types = [struct.unpack_from('<I', data, r+16+8*i)[0]
             for i in range(sum(struct.unpack_from('<HH', data, r+12)))]
    if not set(types) <= {16, 24}:
        raise ValueError('unexpected resources')
    user = []
    imports, size = pe.directories[1]
    for entry in range(imports, imports + size, 20):
        names, _, _, dll, _ = struct.unpack_from('<5I', data, entry)
        if not dll:
            break
        if data[dll:data.index(0, dll)].lower() != b'user32.dll':
            continue
        for i in range(1024):
            address, = struct.unpack_from('<I', data, names + i*4)
            if not address:
                break
            if address >= len(data) - 2:
                raise ValueError('unreviewed USER32 import')
            user.append(data[address+2:data.index(0, address+2)].decode('ascii'))
    if sorted(user) != (['wsprintfA','wsprintfW'] if digest == FORWARD else []):
        raise ValueError('unexpected UI imports')
    text, = [data[pos:pos+size] for name,pos,size,*_ in pe.sections if name == '.text']
    keys = list(lines)
    lookups = {}
    for pc, func in refs.items():
        if func != 'GetProcAddress':
            continue
        i = keys.index(pc)
        arg, = [match for k in keys[i-3:i] if (match := re.fullmatch(r'push (40[0-9A-F]{4})h', lines[k]))]
        pos = int(arg[1], 16) - 0x400000
        lookups[pc] = data[pos:data.index(0, pos)].decode('ascii')
    result = dict(textHash=sha256(text).hexdigest(), modules=modules, user32=user, resourceTypes=types, lookups=lookups)
    if digest in GRAPHICS:
        record = load(root / 'entry-display-helper.json')['groups'][digest]
        if ('user32.dll' in modules or not set(record['features']) >= {'Check config result','Repair config result'}
                or list(lookups.values()) != ['RegQueryValueExW','SHGetFolderPathW','IsWow64Process',
                                              'nvapi_QueryInterface','nvapi_QueryInterface']
                or refs[0x4c9f] != 'CommandLineToArgvW' or refs[0x77e0] != 'WriteFile'
                or refs[0x5dcf] != refs[0x6858] or refs[0x5dcf] != 'LoadLibraryW'
                or 'nvapi.dll'.encode('utf-16le') not in data):
            raise ValueError('unexpected configuration task')
        return dict(result, role='command line display configuration helper', source='entry-display-helper.json')
    if (list(lookups.values()) != ['_vsnprintf','memset','_vsnwprintf'] or
            refs[0x1198] != 'CommandLineToArgvW' or refs[0x1209] != 'CoCreateInstance' or
            refs[0x1887] != 'CreateProcessW' or lines[keys[keys.index(0x1209)-1]] != 'push 402108h'
            or not all(s.encode('utf-16le') in data for s in ('tencent://QQMusic', r'\QQ.exe'))):
        raise ValueError('unexpected forwarding logic')
    clsid = '{' + str(uuid.UUID(bytes_le=bytes(data[0x2108:0x2118]))).upper() + '}'
    with winreg.OpenKey(winreg.HKEY_CLASSES_ROOT, 'CLSID\\' + clsid + '\\LocalServer32',
                        0, winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as key:
        server = Path(winreg.QueryValueEx(key, '')[0].strip('"'))
    if server.name != 'QQMusicSvr.exe' or not server.is_file():
        raise ValueError('unverified target role')
    evidence = 'entry-events-20261219-122238/entry.json'
    prior, = [r for r in load(root / evidence)['entries'] if r['sha256'] == digest]
    if prior['probeExit'] or 'code=0 processes=1 active=0 creates=0 shows=0 destroys=0' not in prior['observed']:
        raise ValueError('unexpected previous observation')
    return dict(result, role='protocol forwarding task', clsid=clsid, server=str(server),
                launch='QQ.exe', source=evidence, observedPath=prior['path'], observed=prior['observed'])


def main(root, tool):
    source = root / 'entry-media-roles-20261221.json'
    pending = load(source)['pending']
    resolved = {}
    for digest in [SFX, FORWARD, *sorted(GRAPHICS)]:
        paths = pending.pop(digest)
        if not paths or any(sha256(Path(p).read_bytes()).hexdigest() != digest for p in paths):
            raise ValueError('version mismatch')
        path = Path(paths[0])
        details = dispatch(root, path) if digest == SFX else helper(root, path, digest, tool)
        resolved[digest] = dict(paths=paths, **details)
    if len({resolved[d]['textHash'] for d in GRAPHICS}) != 1:
        raise ValueError('different graphics helper implementations')
    result = dict(source=source.name, sourceHash=sha256(source.read_bytes()).hexdigest(),
                  scope='Reviewed entry roles only. No child, configuration operation or system prompt tested.',
                  resolved=resolved, pending=pending,
                  remaining=dict(groups=len(pending), paths=sum(map(len, pending.values()))))
    (root / 'entry-dispatch-20261221.json').write_text(
        json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(result['remaining'])


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
