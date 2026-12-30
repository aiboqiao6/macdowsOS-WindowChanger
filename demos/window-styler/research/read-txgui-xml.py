"""Read TXGui XML layout and inherited window declarations without loading any runtime."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path, PureWindowsPath
import runpy
from xml.etree import ElementTree as ET

here = Path(__file__).parent
rdb = runpy.run_path(str(here / 'read-txgui-titles.py'))
local_size = runpy.run_path(str(here / 'read-runtime-roles.py'))['image']
flags = ('showCloseButton', 'showMinButton', 'showMaxButton')
fields = (*flags, 'sysButtonConfig', 'layered', 'ncArea', 'toolWindow', 'fixSize', 'client')
skins = ('closeConfig', 'minimizeConfig', 'maximizeConfig', 'restoreConfig')


def sha(data):
    return sha256(data).hexdigest()


def properties(node):
    props = {}
    for prop in node.findall('configProp/prop'):
        key = prop.get('field')
        if key in (*fields, *skins):
            value = prop.get('value')
            if value is None or (key in props and value != props[key]):
                raise ValueError('ambiguous property ' + key)
            props[key] = value
    return props


def resolve(configs, category, name):
    visited, merged = [], {}
    while name:
        options = configs[category, name]
        if name in visited or len(options) != 1:
            raise ValueError('cyclic, missing or ambiguous ' + category + ' config ' + name)
        visited.append(name)
        name, values = next(iter(options))
        # Closer declarations override base defaults, including explicit false.
        for key, value in values:
            merged.setdefault(key, value)
    return visited, merged


def inspect(root, errors):
    configs = defaultdict(set)
    layouts, templates, windows, archives = [], [], [], []
    for path in sorted(root.glob('*.rdb')):
        try:
            if local_size(path) > rdb['MAX_SIZE']:
                raise ValueError('oversize archive')
            raw = path.read_bytes()
            archives.append(dict(file=path.name, sha256=sha(raw)))
            for name, view in rdb['resources'](raw):
                parts = [part.lower() for part in PureWindowsPath(name).parts]
                if not name.lower().endswith('.xml') or not {'config', 'xtml'}.intersection(parts):
                    continue
                try:
                    if len(view) > 4 << 20:
                        raise ValueError('oversize XML')
                    data = bytes(view)
                    if b'<!DOCTYPE' in data.replace(b'\0', b'').upper():
                        raise ValueError('unsupported XML declaration')
                    tree = ET.fromstring(data)
                    if 'xtml' in parts and tree.tag == 'UI':
                        item = dict(archive=path.name, resource=name, sha256=sha(data))
                        layouts.append((item, tree))
                    for node in tree.iter('ConfigAgent'):
                        kind, key = node.get('configType'), node.get('name')
                        if kind in ('IGFStandardWin', 'IGFSysButton') and key:
                            configs[kind, key].add((node.get('comboConfig'), tuple(sorted(properties(node).items()))))
                except (ValueError, ET.ParseError, LookupError) as exc:
                    errors.append([str(path), name, str(exc)])
        except (ValueError, OSError) as exc:
            errors.append([str(path), str(exc)])

    for item, tree in layouts:
        for node in tree.iter():
            if node.tag == 'Template' and node.find('IGFSysButton') is not None:
                templates.append(dict(**item, name=node.get('name'), children=[
                    dict(kind=n.tag, name=n.get('name'), anchor=n.get('anchor'),
                         explicitLocation='location' in n.attrib) for n in node]))
            if node.tag not in ('Window', 'PopupWindow'):
                continue
            window = dict(**item, name=node.get('name'), kind=node.tag, layoutVerified=False)
            windows.append(window)
            try:
                chain, props = resolve(configs, 'IGFStandardWin', node.get('config'))
                props.update((key, node.attrib[key]) for key in fields if key in node.attrib)
                buttons, skin = resolve(configs, 'IGFSysButton', props.get('sysButtonConfig'))
                # Skin names are not permission to invoke, disable or hide a command.
                window.update(configs=chain, buttonConfigs=buttons, properties=props,
                              skinFields=sorted(k for k in skins if k in skin),
                              explicitlyOff=all(props.get(k) == 'false' for k in flags),
                              explicitlyOn=[k for k in flags if props.get(k) == 'true'])
            except ValueError as exc:
                errors.append([str(root), item['resource'], node.get('name'), str(exc)])
    return dict(directory=str(root), archives=archives, layouts=[item for item, tree in layouts],
                templates=templates, windows=windows)


def scan(source):
    result, errors = [], []
    for host in source['assigned']:
        if 'TXGui GF object factory and DPI' not in host['contracts']:
            continue
        for entry in host['paths']:
            try:
                p = Path(entry)
                local_size(p)
                folder = p.parent if any(p.parent.glob('*.rdb')) else p.parent.parent
                if folder == Path(folder.anchor):
                    raise ValueError('no local resource folder')
                result.append(dict(entry=entry, hostSha256=host['sha256'], **inspect(folder, errors)))
            except (OSError, ValueError) as exc:
                errors.append([entry, str(exc)])
    groups = defaultdict(list)
    for host in result:
        for w in host['windows']:
            key = {k: w.get(k) for k in ('kind', 'properties', 'skinFields')}
            if key['properties'] is not None:
                groups[json.dumps(key, sort_keys=True)].append([host['entry'], w['resource'], w['name']])
    summary = dict(inputs=len(result), withArchives=sum(bool(h['archives']) for h in result),
                   uniqueArchives=len({a['sha256'] for h in result for a in h['archives']}),
                   uniqueLayouts=len({a['sha256'] for h in result for a in h['layouts']}),
                   uniqueTemplates=len({a['sha256'] for h in result for a in h['templates']}),
                   declarations=sum(len(h['windows']) for h in result), policyGroups=len(groups),
                   errors=len(errors))
    return dict(summary=summary, inventoryTime=source['capturedAt'], hosts=result,
                policies=[dict(**json.loads(k), sources=v) for k, v in sorted(groups.items())],
                errors=errors, note='XML declarations only. A default skin is not a command or a verified title row.')


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('report', type=Path)
    cli.add_argument('output', type=Path)
    args = cli.parse_args()
    result = scan(json.loads(args.report.read_text('utf-8-sig')))
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + '\n', encoding='utf8')
    print(result['summary'])
    if result['errors']:
        print(result['errors'][:4])
        raise SystemExit(1)
