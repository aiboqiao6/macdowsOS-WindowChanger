"""Separate reviewed module dispatchers and console-task wrappers from GUI candidates.

Only inspect local PE files. A component invoked by a wrapper may have its
own UI, and must be considered independently of the wrapper's title role.
"""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import struct
import sys

read_calls = runpy.run_path(str(Path(__file__).with_name('read-media-entry-roles.py')))['read_calls']
LOADERS = {
    '3233431b1e0e3d8bb36a543214f427e8d29afd9cf17450a39afede9106a3de23': 'DarkMagicX64.dll',
    'df3d9329cb508aa579b06ddffaa8ea42148ac400397a1c67a0f527a2b349ed2b': 'DarkMagicX86.dll',
}
WORKERS = (
    'e08d6e0134d12186d37f9895a74867904671baeb17c2c627f6921facc1fcc2c7',
    'bc3e46b9018950f4c17b3b09eb3abe3b50fe608fb2fbb942619e261ada4e304a',
)


def inspect(path, key, tool):
    pe, modules, _, refs = read_calls(path, tool)
    data = pe.image
    if sha256(pe.raw).hexdigest() != key or any(pe.directories[i][0] for i in (0, 9, 13, 14)):
        raise ValueError('unexpected version or entry')
    root = pe.directories[2][0]
    types = [struct.unpack_from('<I', data, root + 16 + 8*i)[0]
             for i in range(sum(struct.unpack_from('<HH', data, root + 12)))]
    code, = [data[r:r+n] for name, r, n, *_ in pe.sections if name == '.text']
    if re.search(rb'(CreateWindow|MessageBox|DialogBox|CreateDialog|TaskDialog|RegisterClass|GetMessage|ShowWindow|DispatchMessage)\w*\x00', data):
        raise ValueError('review possible window ownership')
    result = dict(machine='x64' if pe.is64 else 'x86', modules=modules, resourceTypes=types,
                  textHash=sha256(code).hexdigest())
    if key in LOADERS:
        target = LOADERS[key]
        chain = ['GetCommandLineW', 'CommandLineToArgvW', 'SetErrorMode', 'LoadLibraryExW',
                 'GetProcAddress'] + (['StrToIntW'] * 2 if pe.is64 else []) + ['ExitProcess']
        if (types != [24] or list(refs.values()) != chain or target.encode('utf-16le') not in data
                or not path.with_name(target).is_file() or not all(m.startswith('api-ms-win-') for m in modules)):
            raise ValueError('unreviewed DLL dispatcher')
        return dict(result, role='architecture-specific DLL dispatcher', target=target, calls=chain)
    calls = {0x88ae:'CreatePipe', 0x89a9:'CreateProcessW', 0x8a50:'ReadFile',
             0x8afa:'ReadFile', 0x8b50:'WaitForSingleObject'}
    if (not pe.is64 or modules != ['advapi32.dll', 'kernel32.dll', 'shell32.dll']
            or types != [3,14,16,24] or any(refs.get(pc) != name for pc, name in calls.items())):
        raise ValueError('unexpected task wrapper')
    return dict(result, role='configuration helper with redirected child output', calls=list(calls.values()))


def main(root, tool):
    source = root / 'entry-media-tasks-20261221.json'
    raw = source.read_bytes()
    pending = json.loads(raw)['pending']
    resolved = {}
    for key in (*LOADERS, *WORKERS):
        paths = pending.pop(key)
        if any(sha256(Path(p).read_bytes()).hexdigest() != key for p in paths):
            raise ValueError('changed copy')
        resolved[key] = dict(paths=paths, **inspect(Path(paths[0]), key, tool))
    if len({resolved[k]['textHash'] for k in WORKERS}) != 1:
        raise ValueError('different task implementations')
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(),
                  scope='Static wrapper roles only. No launches. Delegated components and system UI excluded.',
                  resolved=resolved, pending=pending, remaining=remaining)
    (root / 'entry-wrapper-roles-20261221.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
