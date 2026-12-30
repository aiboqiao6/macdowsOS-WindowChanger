"""Group named XBF buttons by their creation scope and original neighboring controls.

This is an offline inventory, never a selector for a live window. A connection ID
or a localized resource key does not identify the command implemented by code.
"""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy


def read_tree(nodes):
    children = defaultdict(list)
    for i, node in enumerate(nodes):
        parent = node['parent']
        if parent is None:
            continue
        if not 0 <= parent < i or nodes[parent]['stream'] != node['stream']:
            raise ValueError(f'Invalid parent at {i}')
        children[parent].append(i)
    return children


def lineage(nodes, index):
    path = []
    while index is not None:
        path.append(index)
        index = nodes[index]['parent']
    return path[::-1]


def classify(nodes, path, peers):
    parent = nodes[path[-2]] if len(path) > 1 else {}
    names = {p.get('name') for p in peers}
    ancestors = {nodes[i].get('name') for i in path[:-1]}
    types = {p['type'] for p in peers}
    if 'CommandSpace' in ancestors and {'PrimaryButton', 'SecondaryButton'} <= names:
        return 'dialog-actions'
    if 'FindRow' in ancestors and 'FindSuggestBox' in names:
        return 'find-controls'
    if 'TabContainer' in ancestors and 'CloseButtonBorder' in ancestors:
        return 'tab-item'
    if 'DraggableThumbnailControl' in ancestors and 'ThumbnailImage' in names:
        return 'thumbnail'
    if parent.get('type') == 'StackPanel' and names & {'CaptureInfoBar', 'SnippingModeComboBox'}:
        return 'capture-toolbar'
    if 'Grabber' in types and 'Gripper' in names:
        if {'FontIcon', 'TextBlock'} <= types:
            return 'icon-text-gripper'
        if parent.get('Row') == '0':
            return 'gripper-row'
    if {'CaptionInfoFrame', 'SettingsButton', 'PrivacyTeachingTip'} <= names:
        return 'frame-settings-tip'
    if {'IconsRepeater', 'DisplayNameTextBlock', 'DetailedViewGrid'} <= names:
        return 'icons-detail-grid'
    if 'ContentDialog' in {nodes[i]['type'] for i in path}:
        return 'content-dialog'
    if 'ActionButton' in names and 'ContentArea' in ancestors:
        return 'content-actions'
    if {'StandardIconArea', 'UserIconBox', 'ContentArea'} <= names:
        return 'icon-content'
    if {'TitleBlock', 'MessageBlock'} <= names:
        return 'title-message'
    if any(nodes[i]['type'] == 'Border' and nodes[i].get('Row') == '1' for i in path[:-1]):
        return 'second-row-border'
    return 'unresolved'


def page_button(data, nodes, title, children):
    # Only inspect the immediate creation scope of the Button. Do not
    # associate a neighboring navigation bar's Uid or ConnectionId with it.
    text = data.decode('utf-16-le')
    name = nodes[title]['name']
    marker = f'SetName (x:Name={name})'
    if text.count(marker) != 1:
        raise ValueError('Ambiguous title scope')
    kinds = [nodes[i]['type'] for i in children[title]]
    if kinds != ['TextBlock', 'Button']:
        return None
    # Creation indices already include objects in the other streams.
    created = list(re.finditer(r'CreateTypeBeginInit \(type=([.\w]+)\)\s*$', text, re.M))
    button = children[title][1]
    if len(created) != len(nodes) or not created[button][1].endswith('.Button'):
        raise ValueError('Creation sequence changed')
    end = created[button+1].start() if button+1 < len(created) else len(text)
    body = text[created[button].end():end].partition('EndInitPopScope')[0]
    uid = re.search(r'GetResourcePropertyBag \(x:Uid=([.\w]+)\)', body)
    connection = re.search(r'SetConnectionId \(Id=type=Signed, value=(\d+)\)', body)
    return dict(index=button, type=created[button][1], uid=uid[1] if uid else None,
                connectionId=int(connection[1]) if connection else None)


def inspect(root):
    hashes = {}

    def load(name):
        raw = (root / name).read_bytes()
        hashes[name] = sha256(raw).hexdigest()
        return json.loads(raw.decode('utf-8-sig'))

    index = load('xaml-titles.json')
    scope_reader = Path(__file__).with_name('read-xaml-structure.py')
    records = {}
    for source in ['xaml-other-scopes.json', 'xaml-winui-scopes.json']:
        for record in load(source)['records']:
            digest = record['sha256']
            if digest in records or digest not in index['templates']:
                raise ValueError('Duplicate or unknown XBF')
            records[digest] = record['controls']
    if len(records) != index['summary']['newCandidates']:
        raise ValueError('Incomplete source scopes')
    buttons, pages = [], []
    for digest, nodes in records.items():
        children = read_tree(nodes)
        entry = index['templates'][digest]
        origin = dict(sha256=digest, packages=sorted({s['package'] for s in entry['sources']}))
        for i, node in enumerate(nodes):
            if node.get('name') == 'CloseButton' and node['type'] == 'Button':
                path = lineage(nodes, i)
                peers = [nodes[j] for j in children[node['parent']]] if node['parent'] is not None else []
                buttons.append(dict(**origin, index=i, stream=node['stream'], family=classify(nodes, path, peers),
                                    path=[dict(index=j, **nodes[j]) for j in path],
                                    siblings=[dict(index=j, **nodes[j]) for j in children[node['parent']] if j != i]))
            if node['type'] != 'Grid' or node.get('name') != 'PanelTitlebar' or node.get('Row') != '0':
                continue
            path = lineage(nodes, i)
            if [nodes[j]['type'] for j in path] != ['Page', 'Grid', 'Grid']:
                continue
            sdk = runpy.run_path(str(scope_reader))
            data = sdk['dump'](sdk['candidate'](entry, digest))
            if sdk['layout'](data) != nodes:
                raise ValueError('Inconsistent page scope')
            button = page_button(data, nodes, i, children)
            pages.append(dict(**origin, title=i, button=button, rows=[dict(index=j, **nodes[j])
                              for j in children[node['parent']]], titleChildren=[nodes[j] for j in children[i]]))
    return dict(inputs=hashes, scopeReaderHash=sha256(scope_reader.read_bytes()).hexdigest(),
                readerHash=sha256(Path(__file__).read_bytes()).hexdigest(),
                distinctResources=len(records), namedButtons=len(buttons),
                families=dict(sorted(Counter(b['family'] for b in buttons).items())),
                buttons=buttons, pageTitles=pages, liveCommandsVerified=False,
                scope='Original XBF creation scopes. No HWND ownership, enabled state or runtime action inferred.')


if __name__ == '__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('inventory', type=Path)
    cli.add_argument('output', type=Path)
    args = cli.parse_args()
    result = inspect(args.inventory)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(result['families'], [p['button'] for p in result['pageTitles']])
