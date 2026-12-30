"""Relate compiled GF title candidates to installed XML interface and skin declarations."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path, PureWindowsPath
import runpy
from xml.etree import ElementTree as ET

root = Path(__file__).parent
rdb = runpy.run_path(str(root / 'read-txgui-titles.py'))
local_size = runpy.run_path(str(root / 'read-runtime-roles.py'))['image']
flags = ('ownerDrawTitle', 'showMinButton', 'showMaxButton', 'showCloseButton', 'fixSize', 'toolWindow')
input_keys = ('tabStop', 'tabOrder', 'tabGroup', 'shortcut', 'dragMove', 'dragSizing',
              'client', 'transparent', 'event', 'doubleClick')
control_id = '0bfbd0c8-507b-46dc-bc8c-d68af3baf298'


def digest(data):
    return sha256(data).hexdigest()


def read_file(path, expected=None):
    size = local_size(path)
    if size > rdb['MAX_SIZE']:
        raise ValueError('oversize archive')
    data = path.read_bytes()
    if len(data) != size or (expected and digest(data) != expected):
        raise ValueError('archive changed since inventory')
    return data


def declarations(raw):
    if len(raw) > 4 << 20 or b'<!DOCTYPE' in raw.replace(b'\0', b'').upper():
        raise ValueError('unsupported type document')
    tree = ET.fromstring(raw.decode('gbk') if b'gb2312' in raw[:100].lower() else raw)
    definitions = {}
    for x in tree.iter('interface'):
        identity = x.attrib['iid'].lower()
        desc = dict(name=x.attrib['id'], base=x.get('inherit'),
                    fields=sorted(y.get('field') for y in x.findall('prop') if y.get('field')))
        if identity in definitions or any(t['name'] == desc['name'] for t in definitions.values()):
            raise ValueError('duplicate type')
        definitions[identity] = desc
    return definitions


def tables(xml):
    types, sources, checked = {}, [], set()
    for host in xml['hosts']:
        for archive in host['archives']:
            key = archive['sha256']
            if key in checked:
                continue
            checked.add(key)
            path = Path(host['directory']) / archive['file']
            for name, block in rdb['resources'](read_file(path, key)):
                if PureWindowsPath(name) != PureWindowsPath('TypeDef/ExtraTypeDef.xml'):
                    continue
                raw = bytes(block)
                data = declarations(raw)
                if types and types != data:
                    raise ValueError('different GF type declarations must be reviewed separately')
                types = data
                sources.append(dict(archive=str(path), resource=name, sha256=digest(raw), archiveSha256=key))
    for guid, name, base in [(control_id, 'IGFControl', 'IGFFrame'),
                             (rdb['FRAME'], 'IGFFrame', 'IGFElement'),
                             (rdb['BUTTON'], 'IGFButton', 'IGFControl'),
                             (rdb['TEXT'], 'IGFStatic', 'IGFControl'),
                             (rdb['STACK'], 'IGFStackPanel', 'IGFLayout')]:
        if guid not in types or (types[guid]['name'], types[guid]['base']) != (name, base):
            raise ValueError('GF interface family mismatch')
    return types, sources


def fields(raw):
    result = {}
    for key, tag, value in rdb['entries'](raw):
        if key in result:
            raise ValueError('duplicate field ' + key)
        result[key] = (tag, value)
    return result


def properties(record, key='properties'):
    if key not in record:
        return {}
    tag, value = record[key]
    if tag != 11:
        raise ValueError('invalid field map ' + key)
    return fields(value)


def string(record, key):
    if key not in record:
        return None
    tag, value = record[key]
    if tag != 8 or len(value) > 2048:
        raise ValueError('invalid string ' + key)
    return rdb['identifier'](value, 'utf-16-le')


def boolean(record, key):
    tag, value = record[key]
    if tag != 1 or len(value) != 4 or int.from_bytes(value, 'little') not in (0, 1):
        raise ValueError('invalid bool ' + key)
    return bool(int.from_bytes(value, 'little'))


def configs(raw):
    records = defaultdict(list)
    for key, kind, config in rdb['entries'](raw):
        if kind != 11:
            raise ValueError('unknown config record')
        data = properties(fields(config))
        category = string(data, 'configType')
        if category not in ('IGFStandardWin', 'IGFPopupWin', 'IGFFloatingWnd', 'IGFSysButton'):
            continue
        props = properties(data, 'configProp')
        if string(data, 'name') != key or set(data) - {'configProp', 'name', 'configType'}:
            raise ValueError('unexpected configuration inheritance')
        records[category, key].append(props)
    return records


def settings(category, props, records):
    key = string(props, 'config')
    source = records.get((category, key), []) if key else []
    if len(source) > 1:
        raise ValueError('ambiguous window config')
    base = source[0] if source else {}
    other = sorted(kind for kind, name in records if name == key and kind != category)
    state = ('unique' if source else 'differentType' if other else 'missing' if key else 'absent')
    merged = {**base, **props}
    skin = string(merged, 'sysButtonConfig')
    buttons = records.get(('IGFSysButton', skin), []) if skin else []
    if len(buttons) > 1:
        raise ValueError('ambiguous system skin')
    return dict(config=key, resolution=state, otherTypes=other,
                flags={k: boolean(merged, k) for k in flags if k in merged},
                overrides=[k for k in flags if k in props],
                systemSkin=skin, skinResolved=len(buttons) == 1,
                skinFields=sorted(buttons[0]) if len(buttons) == 1 else [])


def inspect(previous, xml):
    if previous.get('errors') or xml.get('errors'):
        raise ValueError('incomplete source inventory')
    types, documents = tables(xml)
    work = defaultdict(dict)
    for item in previous['singleCloseCandidates'] + previous['groups']:
        batch = work[item['layout']]
        if item['path'] in batch:
            raise ValueError('ambiguous old title path')
        batch[item['path']] = item
    files = {v['file'] for group in previous['sources'].values() for v in group}
    if len(files) != 1:
        raise ValueError('resolve each archive with its own skin dictionary')
    source = Path(files.pop())
    data = read_file(source)
    skins = [bytes(b) for n, b in rdb['resources'](data)
             if PureWindowsPath(n) == PureWindowsPath('Default/Res/Config/configagent.xml.gmd')]
    if len(skins) != 1:
        raise ValueError('missing or duplicate compiled config')
    records = configs(skins[0])
    matches, seen = [], set()
    counts = Counter()

    def walk(name, raw, names, lineage, policy, batch, key, parent=None, index=None):
        desc = fields(raw)
        iid = (string(desc, 'iid') or '').lower()
        category = types.get(iid, {}).get('name')
        counts['nodes'] += 1
        if 'children' in desc and desc['children'][0] != 11:
            raise ValueError('invalid child map')
        children = list(rdb['entries'](desc['children'][1])) if 'children' in desc else []
        if iid == control_id:
            counts['controlNodes'] += 1
            counts['controlParents'] += int(bool(children))
        path = '/'.join(names + [name])
        if not names and any(k.split('/')[0] == name for k in batch):
            policy = settings(category, properties(desc), records)
        lineage = lineage + [category]
        if path in batch:
            entry = batch[path]
            if not all(lineage) or (key, path) in seen:
                raise ValueError('ambiguous or unknown lineage ' + path)
            seen.add((key, path))
            review = entry.get('structure', entry.get('review'))
            details = dict(layout=key, path=path, interfaces=lineage,
                           review=review, shape=entry.get('shape'), root=policy,
                           commands=entry.get('roles', ['close']))
            if review in ('separate-icon-caption-unverified-width', 'independent-icon-caption-unverified-width'):
                node = rdb['control'](name, raw)
                items = node['children']
                grouped = review.startswith('separate-')
                outer = dict(anchor=string(properties(parent), 'anchor'), children=[node],
                             **{'class': rdb['FRAME']})
                if (lineage != ['IGFPopupWin', 'IGFFrame', 'IGFFrame'] or index != 0 or
                        outer['anchor'] != 'CENTER' or len(items) != (2 if grouped else 3) or
                        (grouped and not rdb['separate_icon_caption']([outer, node])) or
                        (not grouped and node.get('anchor') != 'TOPLEFT')):
                    raise ValueError('changed popup title ' + path)
                content = items[0]['children'] if grouped else items[:2]
                leaves = content + items[-1:]
                if ([x['class'] for x in leaves] != [rdb['IMAGE'], rdb['TEXT'], rdb['BUTTON']] or
                        [x.get('anchor') for x in leaves] != ['LEFTCENTER', 'LEFTCENTER', 'TOPRIGHT'] or
                        [rdb['role'](x) for x in leaves] != [None, None, 'close'] or any(x['children'] for x in leaves)):
                    raise ValueError('changed popup commands ' + path)
                details['hostTemplate'] = 'SplitIconTitle' if grouped else 'PopupIconTitle'
                details['roleRequiresHost'] = True
                details['hostChecks'] = ['windowLeftEdge', 'leadingEnd', 'space', 'windowClose', 'input']
            if review == 'centered-control-panel':
                node = rdb['control'](name, raw)
                items = node['children']
                siblings = properties(parent, 'children')
                layers = [rdb['control'](k, body) for k, (kind, body) in siblings.items() if kind == 11]
                if (lineage == ['IGFStandardWin', 'IGFFrame', 'IGFFrame', 'IGFFrame'] and index == 0 and
                        policy['flags'].get('ownerDrawTitle') and
                        string(properties(parent), 'anchor') == 'TOPCENTER' and
                        'size' in properties(parent) and len(siblings) == 3 and
                        [x['class'] for x in layers] == [rdb['FRAME']] * 3 and
                        node.get('sizeAsParent') and node.get('anchor') == 'TOPLEFT' and
                        [x['class'] for x in items] == [rdb['FRAME'], rdb['STACK'], rdb['BUTTON']] and
                        [x.get('anchor') for x in items] == ['CENTER', 'LEFTCENTER', 'TOPRIGHT'] and
                        items[1].get('orientation') == 1 and items[1]['children'] and
                        [rdb['role'](x) for x in items] == [None, None, 'close'] and not items[2]['children']):
                    details['hostTemplate'] = 'LayeredPanelTitle'
                    details['hostChecks'] = ['fullWidthAncestor', 'windowClose', 'freeLeadingSlot',
                                             'statusLayers', 'actionRouting', 'input']
                    details['roleRequiresHost'] = True
            if review == 'mixed-toolbar':
                node = rdb['control'](name, raw)
                tools = node['children']
                direct = lineage == ['IGFStandardWin', 'IGFStackPanel']
                if not parent or not tools or node['class'] != rdb['STACK']:
                    raise ValueError('changed toolbar ' + path)
                parent_props, row_props = properties(parent), properties(desc)

                def automatic(props):
                    return all(k in props and boolean(props, k) for k in ('autoWidth', 'autoHeight'))

                parent_count = len(properties(parent, 'children'))
                close_only = ([rdb['role'](item) for item in tools if rdb['role'](item)] == ['close'] and
                              rdb['role'](tools[-1]) == 'close')
                sizes = {item.get('_size') for item in tools}
                sole = (direct and parent_count == 1 and automatic(parent_props) and automatic(row_props)
                        and node.get('margin') in (None, 'empty') and node.get('anchor') in (None, 'TOPLEFT')
                        and close_only and tools[0].get('margin') in (None, 'empty'))
                candidate = (sole and node.get('orientation') == 1 and
                             tools[-1].get('margin') in (None, 'empty', 'leading'))
                # A single vertical stack: no cross-axis inset, a common
                # natural slot for all visible tools.
                def top_gap(item):
                    if 'margin' not in item:
                        return True
                    margin = item.get('_margin')
                    return bool(margin and margin[1] >= 0 and not any((margin[0], margin[2], margin[3])))

                column = (sole and node.get('orientation') == 0 and len(sizes) == 1 and
                          None not in sizes and all(n > 0 for n in next(iter(sizes))) and
                          not tools[0].get('location') and not tools[-1].get('location') and
                          all(top_gap(item) and not item.get('anchor') for item in tools))
                details['toolRow'] = dict(direct=direct, siblings=parent_count - 1,
                                          parentAutoSize=automatic(parent_props), rowAutoSize=automatic(row_props),
                                          orientation=node.get('orientation'), leadingMargin=tools[0].get('margin'),
                                          closeMargin=tools[-1].get('margin'), trailingCloseOnly=close_only,
                                          otherItems=len(tools) - 1, nestedItems=sum(len(x['children']) for x in tools),
                                          commonItemSize=next(iter(sizes)) if len(sizes) == 1 else None,
                                          candidate=candidate, columnCandidate=column,
                                          declaredItemLocations=sum('location' in item for item in tools))
                if candidate or column:
                    details['hostTemplate'] = 'ToolColumnTitle' if column else 'ToolTitle'
                elif (lineage in (['IGFStandardWin', 'IGFFrame', 'IGFStackPanel'],
                                  ['IGFStandardWin', 'IGFFrame', 'IGFFrame', 'IGFStackPanel']) and
                      parent_count == 1 and string(parent_props, 'anchor') == 'TOPCENTER' and
                      node.get('anchor') in (None, 'TOPCENTER', 'TOPLEFT') and
                      node.get('orientation') == 1 and automatic(row_props) and close_only and
                      not tools[-1]['children'] and not tools[-1].get('location') and
                      node.get('margin') in (None, 'empty') and
                      (automatic(parent_props) or 'size' in parent_props)):
                    details['hostTemplate'] = 'CenteredToolTitle'
                    details['hostChecks'] = ['fullWidthAncestor', 'windowClose', 'freeLeadingSlot',
                                             'verticalAlignment', 'unlocked', 'input']
                details['roleRequiresHost'] = True
            if review == 'nonstandard-container-interface':
                node = rdb['control'](name, raw)
                actual = [types[x['class']]['name'] for x in node['children']]
                if (lineage != ['IGFStandardWin', 'IGFControl', 'IGFControl'] or
                        actual != ['IGFStatic', 'IGFButton', 'IGFFrame'] or
                        any(x['children'] for x in node['children']) or
                        rdb['role'](node['children'][1]) != 'close' or
                        node.get('anchor') != 'TOPLEFT,RIGHT' or
                        [x.get('anchor') for x in node['children']] !=
                        ['LEFTCENTER', 'RIGHTCENTER', 'BOTTOMLEFT,RIGHT']):
                    raise ValueError('changed nested control title')
                details['childTypes'] = actual
                outer = properties(parent)
                details['parent'] = dict(firstChild=index == 0, marginDeclared='margin' in outer,
                                         sizeAsParent=boolean(outer, 'sizeAsParent'))
                details['inputFields'] = []
                for element in [raw] + [v for n, t, v in children]:
                    props = properties(fields(element))
                    details['inputFields'].append([p for p in input_keys if p in props])
                button = properties(fields(children[1][2]))
                details['tabStop'] = boolean(button, 'tabStop') if 'tabStop' in button else None
                if index == 0 and details['tabStop'] is True:
                    details['hostTemplate'] = 'ControlDialogTitle'
                    details['hostChecks'] = ['writableControl', 'windowLeftEdge', 'windowClose', 'tabRoute', 'drag']
                details['roleRequiresHost'] = True
            if review and not details.get('hostTemplate'):
                # Preserve local actions even when a resource name resembles a caption command.
                node = rdb['control'](name, raw)
                items = node['children']
                commands = [x for x in items if rdb['role'](x)]
                details['localContent'] = dict(
                    rootIsFrame=lineage[0] == 'IGFFrame', firstChild=index == 0,
                    anchor=node.get('anchor'), margin=node.get('margin'),
                    childTypes=[types[x['class']]['name'] for x in items],
                    commandChildren=[len(x['children']) for x in commands],
                    commandAnchors=[x.get('anchor') for x in commands],
                    populatedButtons=sum(x['class'] == rdb['BUTTON'] and bool(x['children']) for x in items))
                details['roleRequiresHost'] = True
                # An explicit command in a content area must not be used as
                # the source of a lamp even if it dismisses the whole window.
                if len(commands) == 1:
                    command = commands[0]
                    peers = [properties(fields(z)) for n, tag, z in children
                             if tag == 11 and n in {x['id'] for x in items if x['class'] == rdb['BUTTON']}]
                    source = properties(fields(next(z for n, _, z in children if n == command['id'])))
                    config = string(source, 'config')
                    same = sum(string(x, 'config') == config for x in peers) if config else 0
                    evidence = dict(buttons=len(peers), sharedButtonStyle=same,
                                    label=bool(string(source, 'text')), tooltip=bool(string(source, 'toolTip')))
                    if (review == 'stack-with-separators' and lineage[0] == 'IGFFloatingWnd' and
                            items[-1] is command and len(peers) == same == 7 and
                            all(x['children'] for x in items[::2]) and
                            all(string(x, 'toolTip') for x in peers)):
                        evidence['context'] = 'choice-list-item'
                    elif (review == 'full-content-with-actions' and lineage[0] == 'IGFStandardWin' and
                          policy.get('skinResolved') and 'closeConfig' in policy['skinFields'] and
                          len(peers) == same == 4 and all(string(x, 'text') for x in peers) and
                          details['localContent']['childTypes'].count('IGFEdit') == 3):
                        evidence['context'] = 'form-action-with-separate-system-skin'
                    elif (lineage[0] == 'IGFFrame' and 'IGFRichStaticEx' in details['localContent']['childTypes']
                          and len(peers) == 1 and command.get('anchor') in ('TOPRIGHT', 'RIGHTCENTER')):
                        evidence['context'] = 'local-rich-tip'
                    if 'context' in evidence:
                        details['preserveContentAction'] = evidence
            matches.append(details)
        for offset, (child, kind, body) in enumerate(children):
            if kind != 11 or len(lineage) > 32:
                raise ValueError('invalid child tree')
            walk(child, body, names + [name], lineage, policy, batch, key, desc, offset)

    layouts = set()
    origins = defaultdict(list)
    for name, raw in rdb['layouts'](data):
        key = digest(raw)
        origins[key].append(name)
        if key in layouts:
            continue
        layouts.add(key)
        batch = work.get(key, {})
        for title, kind, body in rdb['entries'](raw):
            if kind != 11:
                raise ValueError('invalid layout')
            counts['definitions'] += 1
            walk(title, body, [], [], None, batch, key)
    expected = {k: sorted(src['resource'] for src in v) for k, v in previous['sources'].items()}
    if ({k: sorted(v) for k, v in origins.items()} != expected or
            any(counts[k] != previous['summary'][k] for k in ('definitions', 'nodes')) or
            len(seen) != sum(map(len, work.values()))):
        raise ValueError('layout inventory changed')
    single = [x for x in matches if x['commands'] == ['close']]
    review = [x for x in single if x['review']]
    # Do not infer actual window commands from a matching tool structure.
    unmatched = Counter(x['review'] for x in review if not x.get('hostTemplate'))
    def summary(items):
        return dict(paths=len(items), roots=dict(Counter(x['interfaces'][0] for x in items)),
                    rootConfigs=dict(Counter(x['root']['resolution'] for x in items)),
                    ownerDrawTitle=dict(Counter(str(x['root']['flags'].get('ownerDrawTitle', 'undeclared'))
                                                for x in items)),
                    anyExplicitSystemButton=sum(any(k in x['root']['flags'] for k in flags[1:4]) for x in items))
    used = {v for m in matches for v in m['interfaces']}
    used.update({'IGFButton', 'IGFStatic', 'IGFSysButton', 'IGFWin', 'IGFLayout'})
    return dict(summary=dict(**counts, layouts=len(layouts), typeDocuments=len(documents),
                             interfaces=len(types), singleClose=summary(single), pending=summary(review),
                             unmatchedStructures=dict(unmatched),
                             multiple=summary([x for x in matches if x not in single])),
                scope='Installed resource declarations only. A shared IID does not prove runtime ABI, writable '
                      'layout, window ownership or command identity. Missing settings are unknown. '
                      'No application or DLL loaded and no installed resources changed.',
                typeSources=documents, archive=str(source), archiveSha256=digest(data),
                compiledConfigSha256=digest(skins[0]),
                interfaces={k: v for k, v in types.items() if v['name'] in used}, candidates=matches)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--titles', type=Path, help='Use a newer title inventory for the same resources')
    args = parser.parse_args()
    load = lambda name: json.loads((args.inventory / name).read_text(encoding='utf-8-sig'))
    titles = json.loads(args.titles.read_bytes()) if args.titles else load('txgui-opposite-actions.json')
    result = inspect(titles, load('txgui-xml.json'))
    with args.output.open('x', encoding='utf8') as stream:
        json.dump(result, stream, ensure_ascii=False, indent=2)
        stream.write('\n')
    print(result['summary'])
