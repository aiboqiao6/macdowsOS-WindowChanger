"""Read activation metadata only. No candidate is launched or loaded as executable code."""
import argparse
from pathlib import Path
from collections import Counter
import ctypes as ct
from hashlib import file_digest, sha256
import json
import winreg
import re
import struct
import xml.parsers.expat as expat

folder = Path(__file__).resolve().parents[1] / 'out/framework-inventory-20261212'
sources = folder / 'shared-hosts'
kernel = ct.WinDLL('kernel32', use_last_error=True)
ptr = ct.c_void_p


def api(name, result, *types):
    func = getattr(kernel, name)
    func.argtypes = types
    func.restype = result
    return func


load = api('LoadLibraryExW', ptr, ct.c_wchar_p, ptr, ct.c_ulong)
find = api('FindResourceW', ptr, ptr, ptr, ptr)
size = api('SizeofResource', ct.c_ulong, ptr, ptr)
read = api('LoadResource', ptr, ptr, ptr)
lock = api('LockResource', ptr, ptr)
free = api('FreeLibrary', ct.c_int, ptr)


def activation(path):
    with path.open('rb') as source:
        source.seek(60)
        offset, = struct.unpack('<I', source.read(4))
        source.seek(offset)
        header = source.read(24 + 70)
        if len(header) != 94 or header[:4] != b'PE\0\0':
            raise ValueError('not a PE file')
        gui = (struct.unpack_from('<H', header, 24+68)[0] == 2 and
               not struct.unpack_from('<H', header, 22)[0] & 0x2000)
        source.seek(0)
        digest = file_digest(source, 'sha256').hexdigest()
    result = dict(sha256=digest, gui=gui, level='unspecified', uiAccess=None, commonControls6=False, registeredClasses=[],
                  runAsAdminLayers=[])
    for hive, label in [(winreg.HKEY_CURRENT_USER, 'user'), (winreg.HKEY_LOCAL_MACHINE, 'machine')]:
        try:
            with winreg.OpenKey(hive, r'SOFTWARE\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers') as key:
                flags, _ = winreg.QueryValueEx(key, str(path))
                if 'RUNASADMIN' in flags.upper().split():
                    result['runAsAdminLayers'].append(label)
        except FileNotFoundError:
            pass

    module = load(str(path), None, 0x22)
    if not module:
        raise ct.WinError(ct.get_last_error())
    try:
        item = find(module, 1, 24)  # CREATEPROCESS_MANIFEST_RESOURCE_ID, RT_MANIFEST
        if not item:
            if ct.get_last_error() not in (1812,1813,1814,1815):
                raise ct.WinError(ct.get_last_error())
            result['embeddedManifest'] = False
            return result
        length = size(module, item)
        data = lock(read(module, item))
        if not data or not 0 < length <= 2**20:
            raise ValueError('unreadable manifest')
        raw = ct.string_at(data,length)
    finally:
        free(module)
    result.update(embeddedManifest=True, manifestSha256=sha256(raw).hexdigest())
    # Read element local names without namespace expansion. Older manifests
    # sometimes omit a namespace declaration for unrelated DPI elements.
    parser = expat.ParserCreate()
    text = []
    levels = []

    def start(tag, attrs):
        text.clear()
        name = tag.rsplit(':', 1)[-1]
        if name == 'requestedExecutionLevel':
            # Read the XML element, never sample strings in comments or binaries.
            # Duplicate declarations are not a basis for a startup decision.
            value = attrs.get('uiAccess', 'false').lower()
            if value not in ('true', 'false', '1', '0') or levels:
                raise ValueError('invalid or ambiguous process execution level')
            levels.append(attrs.get('level', 'unspecified'))
            result.update(level=levels[0], uiAccess=value in ('true', '1'))
        elif name == 'assemblyIdentity' and attrs.get('name','').lower() == 'microsoft.windows.common-controls':
            result['commonControls6'] |= attrs.get('version','').startswith('6.')

    def end(tag):
        name = tag.rsplit(':', 1)[-1]
        if name == 'description':
            result.setdefault('descriptions', []).append(''.join(text).strip())
        elif name == 'windowClass':
            result['registeredClasses'].append(''.join(text).strip())

    parser.StartElementHandler = start
    parser.CharacterDataHandler = text.append
    parser.EndElementHandler = end
    parser.Parse(raw.rstrip(b'\0') if b'\0' not in raw[:8] else raw, True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--review', type=Path, default=sources/'entry-review-20261216-102956.json')
    parser.add_argument('--output', type=Path, default=sources/'entry-manifests.json')
    args = parser.parse_args()
    review = args.review
    original = json.loads(review.read_bytes())
    groups, errors, stale, replacements = [], [], [], {}
    for entry in original['pending']:
        files = []
        for name in entry['paths']:
            try:
                data = activation(Path(name))
                if data['sha256'] != entry['sha256']:
                    stale.append(dict(path=name, reason='changed', previous=entry['sha256']))
                    replacements[name] = data
                else:
                    files.append(dict(path=name, **data))
            except FileNotFoundError:
                stale.append(dict(path=name, reason='missing', previous=entry['sha256']))
            except (OSError, ValueError, expat.ExpatError) as exc:
                errors.append(dict(path=name, error=str(exc)))
        if files:
            groups.append(dict(sha256=entry['sha256'], files=files))
    sample, = {s['file'] for group in json.loads((folder/'xui-structure.json').read_bytes())['groups']
               for s in group['sources'] if s['file'].lower().endswith('.exe')}
    rows = [item for group in groups for item in group['files']]
    seen = {row['path'] for row in rows}
    # For missing versioned paths check only same-name siblings in the
    # same product folder. Never look at browser profiles or launch a helper.
    names = {Path(item['path']).name.lower() for item in stale}
    roots = {Path(name).parent.parent / Path(name).name for entry in original['pending']
             for name in entry['paths'] if Path(name).name.lower() in names and
             re.fullmatch(r'\d+(?:\.\d+){2,3}', Path(name).parent.name)}
    for root in sorted(roots):
        if not root.parent.is_dir():
            continue
        for version in sorted(root.parent.iterdir()):
            other = version/root.name
            if (not re.fullmatch(r'\d+(?:\.\d+){2,3}', version.name) or version.is_junction() or
                    version.is_symlink() or other.is_symlink() or not other.is_file() or str(other) in seen):
                continue
            if str(other) not in replacements:
                replacements[str(other)] = activation(other)
    current = {row['path']: row for row in rows if row['gui']}
    current.update({name: data for name, data in replacements.items() if data['gui']})
    unique = {data['sha256']: data for data in current.values()}
    summary = dict(groups=len(groups), paths=len(rows), levels=Counter(g['files'][0]['level'] for g in groups),
                   commonControls6Groups=sum(g['files'][0]['commonControls6'] for g in groups),
                   registeredClassGroups=sum(bool(g['files'][0]['registeredClasses']) for g in groups),
                   runAsAdminPaths=sum(bool(f['runAsAdminLayers']) for f in rows), errors=len(errors),
                   currentPaths=len(current), currentGroups=len(unique),
                   currentLevels=Counter(data['level'] for data in unique.values()))
    report = dict(review=review.name, reviewSha256=sha256(review.read_bytes()).hexdigest(),
                  scope='Embedded process manifest and explicit compatibility settings. No window inferred or launched.',
                  summary=summary, xui=dict(path=sample, **activation(Path(sample))), groups=groups,
                  stale=stale, replacements=replacements, errors=errors)
    args.output.write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n',encoding='utf8')
    print(summary)
    print('XUI', report['xui']['level'], report['xui']['runAsAdminLayers'])
    for group in groups:
        f=group['files'][0]
        if f['commonControls6'] or f['registeredClasses']:
            print(Path(f['path']).name, f['level'], f['registeredClasses'])


if __name__ == '__main__':
    main()
