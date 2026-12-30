"""Audit WMS color-keyed controls and bitmap ownership without loading a player or running skin scripts."""
import argparse
from collections import Counter
from hashlib import sha256
from io import BytesIO
import json
import os
from pathlib import Path
import re
import runpy
import winreg
from xml.etree import ElementTree
from zipfile import ZipFile

from PIL import Image


views = runpy.run_path(str(Path(__file__).with_name('read-skin-views.py')))
digest, properties = views['digest'], views['properties']
validate_file = views['runtime']['image']


def registry(root, key, name='', access=0):
    try:
        with winreg.OpenKey(root, key, 0, winreg.KEY_READ | access) as handle:
            return winreg.QueryValueEx(handle, name)[0]
    except FileNotFoundError:
        return None


def handler(extension, access, allowed):
    prog = registry(winreg.HKEY_CLASSES_ROOT, extension, access=access)
    if not prog or not re.fullmatch(r'[\w.-]+', prog):
        return None
    command = registry(winreg.HKEY_CLASSES_ROOT, prog + r'\shell\open\command', access=access)
    # File association evidence, not a launch instruction. Never expand or
    # invoke arbitrary commands found in the registry.
    result = dict(progId=prog, layoutHandler=False)
    match = re.fullmatch(r'\s*"([^"]+)"\s+/layout:"%[Ll1]"\s*', command or '', re.I)
    if match:
        path = Path(match[1])
        if path.parts and path.parts[0].casefold() in ('%programfiles%', '%programfiles(x86)%'):
            prefix = os.environ.get(path.parts[0].strip('%'))
            if not prefix:
                return result
            path = Path(prefix, *path.parts[1:])
        if path.parent in allowed and path.suffix.lower() == '.exe':
            validate_file(path)
            result.update(layoutHandler=True, executable=str(path), sha256=digest(path))
    return result


def bitmap(raw):
    with Image.open(BytesIO(raw), formats=['BMP']) as im:
        if im.width * im.height > 4_194_304:
            raise ValueError('Unexpected bitmap dimensions')
        return im.convert('RGB')


def command(element, view_id):
    if element.tag.lower() != 'buttonelement':
        return None
    script = properties(element).get('onclick', '').strip()
    save = views['PREFERENCE'].match(script)
    match = views['CALL'].fullmatch(script[save.end():] if save else script)
    if not match or (save and save[1] != view_id):
        return None
    return dict(role=match[1].lower(), savesOwnPreference=bool(save),
                handlerSha256=sha256(script.encode()).hexdigest())


def inspect_group(view, group, parent, members, archive):
    attrs = properties(group)
    v = properties(view)
    commands = [command(child, v.get('id')) for child in group]
    if not any(commands):
        return None
    keys = [properties(child).get('mappingcolor', '').lower() for child in group]
    if not all(re.fullmatch('#[0-9a-f]{6}', key) for key in keys) or len(set(keys)) != len(keys):
        raise ValueError('Color mapping is absent, duplicated or not a literal RGB key')
    assets = {k: members[value.casefold()] for k, value in attrs.items() if k.endswith('image')}
    mapping = bitmap(archive.read(assets['mappingimage']))
    palette = mapping.getcolors(4096)
    if palette is None:
        raise ValueError('Excessive color-key count')
    colors = {value: count for count, value in palette}
    masked = []
    for key, action in zip(keys, commands):
        pixels = colors.get(tuple(bytes.fromhex(key[1:])), 0)
        if not pixels:
            raise ValueError('Unmapped button ' + key)
        masked.append(dict(key=key, pixels=pixels, command=action))
    # A VIEW background remains even if all handlers of the child group
    # disappear. Never infer actionable controls from a bitmap filename.
    bg = v.get('backgroundimage', '').casefold()
    shared = parent is view and bg and (
        'image' not in assets or members[bg] == assets['image'])
    if shared:
        assets['backgroundimage'] = members[bg]
    elif 'image' not in assets:
        raise ValueError('No confirmed up-state artwork')
    for key, member in assets.items():
        if key != 'mappingimage' and bitmap(archive.read(member)).size != mapping.size:
            raise ValueError('Mismatched image dimensions')
    isolated = (len(group) == 1 and parent.tag.lower() == 'subview' and len(parent) == 1 and
                not any(k.startswith('background') or k.startswith('on') for k in properties(parent)) and
                not shared and 'image' in assets and attrs.get('showbackground', 'false').lower() == 'false')
    return dict(view=v.get('id'), originalTitle=v.get('titlebar'), parent=parent.tag, maskSize=mapping.size,
                assets={k: dict(name=n, sha256=sha256(archive.read(n)).hexdigest()) for k, n in assets.items()},
                keys=masked, businessElements=commands.count(None), viewBackgroundSuppliesArtwork=bool(shared),
                isolatedSubviewCandidate=isolated, runtimeVerified=False)


def inspect(path):
    result = []
    with ZipFile(path) as archive:
        members = {n.casefold(): n for n in archive.namelist()}
        for name in members.values():
            if not name.casefold().endswith('.wms'):
                continue
            if archive.getinfo(name).file_size > 2 << 20:
                raise ValueError('Oversized skin definition')
            raw = archive.read(name)
            if b'<!doctype' in raw.replace(b'\0', b'').lower():
                raise ValueError('Unexpected DTD')
            for view in ElementTree.fromstring(raw):
                if view.tag.lower() != 'view':
                    continue
                for parent in view.iter():
                    for group in parent:
                        if group.tag.lower() == 'buttongroup':
                            row = inspect_group(view, group, parent, members, archive)
                            if row:
                                result.append(dict(definition=name, **row))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path, help='Output of read-skin-views.py')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    info = json.loads(args.inventory.read_text(encoding='utf-8-sig'))
    allowed = {Path(item['entry']).parent for item in info['chains']}
    rows = []
    for identity, skin in info['skins'].items():
        for item in skin['archives']:
            path = Path(item['path'])
            if path.parent.parent not in allowed or path.suffix.lower() != '.wmz':
                raise ValueError('Archive outside recorded installation')
            validate_file(path)
            if digest(path) != item['sha256'] or views['payload_key'](path) != (identity, skin['memberCount']):
                raise ValueError('Inventory payload changed')
        groups = inspect(Path(skin['archives'][0]['path']))
        rows.append(dict(payload=identity, archives=skin['archives'], groups=groups))
    roles = Counter(item['command']['role'] for entry in rows for g in entry['groups']
                    for item in g['keys'] if item['command'])
    nt = r'SOFTWARE\Microsoft\Windows NT\CurrentVersion'
    version = {k: registry(winreg.HKEY_LOCAL_MACHINE, nt, k, winreg.KEY_WOW64_64KEY)
               for k in ('DisplayVersion', 'CurrentBuildNumber', 'UBR', 'EditionID')}
    handlers = {name: {ext: handler(ext, mode, allowed) for ext in ('.wmz', '.wms')}
                for name, mode in [('x64', winreg.KEY_WOW64_64KEY), ('x86', winreg.KEY_WOW64_32KEY)]}
    output = dict(source=args.inventory.name, sourceHash=digest(args.inventory), readerHash=digest(Path(__file__)),
                  version=version, classesRoot=handlers, roles=roles, skins=rows,
                  scope='Read-only classification of mapping assets and registered handlers. '
                        'No script execution, registry changes, runtime verification or activation.')
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(output, out, ensure_ascii=False, indent=2)
        out.write('\n')
    print(roles, version)
    for entry in rows:
        for group in entry['groups']:
            print(group['view'], group['businessElements'], group['viewBackgroundSuppliesArtwork'],
                  group['isolatedSubviewCandidate'])


if __name__ == '__main__':
    main()
