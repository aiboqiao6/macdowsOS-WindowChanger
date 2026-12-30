"""Read legacy skin view roles and associated localized dialogs without running skin scripts or applications."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
from xml.etree import ElementTree
from zipfile import ZipFile


def helpers(name):
    return runpy.run_path(str(Path(__file__).with_name(name + '.py')))


files = helpers('read-pending-title-resources')
runtime = helpers('read-runtime-roles')
forms = helpers('read-dialog-layouts')
metadata = helpers('read-mui-dialogs')['metadata']
tokens = helpers('read-launcher-titles')['tokens']
digest = files['digest']
# A name such as "restoremin" on a bitmap is not a command. Only count direct
# calls, preserving any additional work the original handler needs to do.
CALL = re.compile(r'view\.(close|minimize|maximize|restore)\s*\(\s*\)\s*;?', re.I)
PREFERENCE = re.compile(r"""theme\.savePreference\(\s*'([^']+)'\s*,\s*'false'\s*\)\s*;\s*""", re.I)


def properties(element):
    return {k.lower(): v for k, v in element.attrib.items()}


def payload_key(path):
    # Packaging timestamps may differ across architectures. Compare the original
    # member names and uncompressed contents, including scripts and image assets.
    with ZipFile(path) as archive:
        members = archive.infolist()
        if len(members) > 2048 or sum(entry.file_size for entry in members) > 64 << 20:
            raise ValueError('Excessive skin payload')
        if len({item.filename.casefold() for item in members}) != len(members):
            raise ValueError('Ambiguous skin resource name')
        files = sorted((item.filename, sha256(archive.read(item)).hexdigest()) for item in members)
        return sha256(json.dumps(files, separators=(',', ':')).encode()).hexdigest(), len(files)


def skin(path):
    views = []
    with ZipFile(path) as archive:
        names = Counter(entry.filename.lower() for entry in archive.infolist())
        for entry in archive.infolist():
            if not entry.filename.lower().endswith('.wms'):
                continue
            if entry.file_size > 2 << 20 or names[entry.filename.lower()] != 1:
                raise ValueError('Oversized or ambiguous skin definition')
            raw = archive.read(entry)
            if b'<!doctype' in raw.replace(b'\0', b'').lower():
                raise ValueError('Unexpected DTD')
            theme = ElementTree.fromstring(raw)
            if theme.tag.lower() != 'theme':
                raise ValueError('Unexpected skin root')
            for view in theme:
                if view.tag.lower() != 'view':
                    continue
                flags = properties(view)
                groups = []
                for node in view.iter():
                    if node.tag.lower() != 'buttongroup':
                        continue
                    attrs = properties(node)
                    images = [v.lower() for k, v in attrs.items() if k.endswith('image')]
                    commands, other = [], Counter()
                    for control in node:
                        button = properties(control)
                        script = button.get('onclick', '').strip()
                        save = PREFERENCE.match(script)
                        match = CALL.fullmatch(script[save.end():] if save else script)
                        if not match or control.tag.lower() != 'buttonelement':
                            other[control.tag.lower()] += 1
                            continue
                        commands.append(dict(command=match[1].lower(), colorMapped='mappingcolor' in button,
                                             savesViewState=bool(save and save[1] == flags.get('id')),
                                             hasAdditionalWork=bool(save)))
                    groups.append(dict(elements=len(node), commands=commands, otherElements=dict(other),
                                       hasColorMap='mappingimage' in attrs,
                                       assetsPresent=bool(images) and all(names[i] == 1 for i in images),
                                       mixed=bool(commands and other)))
                views.append(dict(definition=entry.filename, view=flags.get('id'),
                                  titleBar=flags.get('titlebar'), resizable=flags.get('resizable'),
                                  groups=groups, layoutVerified=False))
    return views


def dialogs(path):
    counts = Counter()
    def record(_, raw):
        counts[json.dumps(forms['describe'](raw), sort_keys=True)] += 1
    resource = forms['resources']['reader'](on_dialog=record)(path)
    if resource.get('error') or resource['warnings'] or sum(resource['templates'].values()) != sum(counts.values()):
        raise ValueError('Incomplete localized dialog read')
    return dict(templates=resource['templates'], distinctStructures=len(counts),
                structures=[dict(count=n, **json.loads(key)) for key, n in sorted(counts.items())])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('review', type=Path, help='Reconciled entry review in shared-hosts')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    folder = args.review.parent
    pending = files['report'](args.review)
    resources = files['report'](folder/'pending-title-resources.json')
    if (pending['capturedAt'] != resources['inventoryTime'] or
            pending['inventoryHash'] != digest(folder/'gui-image-headers.json')):
        raise ValueError('Mismatched inventory')
    records = {Path(i['path']): i for i in resources['entries']}
    modules = {Path(p): r for p, r in resources['modules'].items()}
    chains, libraries, skins, locales = [], {}, {}, {}
    archives = set()
    for group in pending['pending']:
        for item in group['paths']:
            entry = Path(item)
            row = records[entry]
            for link in row['links']:
                if link['reason'] != 'named-system-module':
                    continue
                lib = Path(link['path'])
                # Limit resource discovery to a sibling <stem>loc.dll actually named
                # by the library. Never search user documents or follow arbitrary paths.
                loc = lib.with_name(lib.stem+'loc.dll')
                if not loc.is_file():
                    continue
                for source, key in ((entry, group['sha256']), (lib, modules[lib]['sha256'])):
                    runtime['image'](source)
                    if digest(source) != key:
                        raise ValueError('Inventory member changed')
                if lib not in libraries:
                    libraries[lib] = tokens(lib.read_bytes())
                refs = libraries[lib]
                if loc.name.lower() not in refs or entry.name.lower() not in refs:
                    continue
                runtime['image'](loc)
                kind, checksum, service, types = metadata(loc)
                if kind != 2 or 5 not in types or not (int(checksum, 16) and int(service, 16)):
                    continue
                chains.append(dict(entry=item, entryHash=group['sha256'], module=str(lib),
                                   moduleHash=modules[lib]['sha256'], localeLibrary=str(loc),
                                   localeHash=digest(loc), checksum=checksum, service=service, types=types))
                directory = entry.parent/'Skins'
                if not directory.is_dir() or runtime['attributes'](str(directory)) & 0x441400:
                    continue
                for source in directory.glob('*.wmz'):
                    if source in archives:
                        continue
                    archives.add(source)
                    runtime['image'](source)
                    key, members = payload_key(source)
                    if key not in skins:
                        skins[key] = dict(archives=[], memberCount=members, views=skin(source))
                    skins[key]['archives'].append(dict(path=str(source), sha256=digest(source)))
    roots = {Path(c['localeLibrary']).parent for c in chains}
    matches = {}
    for chain in chains:
        name = Path(chain['localeLibrary']).name
        signature = (name, chain['checksum'], chain['service'], tuple(chain['types']))
        if signature in matches:
            chain['matchingResources'] = matches[signature]
            continue
        chain['matchingResources'] = matches[signature] = []
        for root in sorted(roots):
            for lang in sorted(root.iterdir()):
                if not re.fullmatch('[a-zA-Z0-9-]{2,24}', lang.name) or not lang.is_dir():
                    continue
                path = lang/(name+'.mui')
                if runtime['attributes'](str(lang)) & 0x441400 or not path.is_file():
                    continue
                runtime['image'](path)
                if metadata(path) != (4, chain['checksum'], chain['service'], chain['types']):
                    continue
                key = digest(path)
                chain['matchingResources'].append(key)
                if key not in locales:
                    locales[key] = dict(paths=[], **dialogs(path))
                if str(path) not in locales[key]['paths']:
                    locales[key]['paths'].append(str(path))
    summary = dict(entries=len({r['entry'] for r in chains}), modules=len({r['module'] for r in chains}),
                   locales=len(locales), archives=len(archives), skins=len(skins),
                   views=sum(len(v['views']) for v in skins.values()))
    out = dict(inventoryTime=pending['capturedAt'], source=args.review.name, sourceHash=digest(args.review),
               scope='Static references and neighboring skin archives only. No runtime selection or window verified.',
               summary=summary, chains=chains, locales=locales, skins=skins)
    with args.output.open('x', encoding='utf-8') as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print(summary)


if __name__ == '__main__':
    main()
