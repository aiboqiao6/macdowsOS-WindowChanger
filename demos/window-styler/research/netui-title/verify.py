"""Correlate public accessibility identities and native frame commands in one owned window."""
import json
import sys
from pathlib import Path


def verify(root):
    def read(name):
        return json.loads((root / (name + '.json')).read_text(encoding='utf-8-sig'))

    tree, ui = read('office-tree'), read('accessibility')
    native, flow, restored = (read(key) for key in ('readonly', 'flow', 'restored'))
    if not (tree['complete'] and restored['complete'] and native['treeComplete']
            and tree['pid'] == native['pid'] == restored['pid'] and native['activeCaptionGroups'] == 1):
        raise ValueError('missing or inconsistent document tree')
    before = {int(n['address'], 16): n for n in tree['nodes']}
    after = {int(n['address'], 16): n for n in restored['nodes']}

    def native_id(row):
        # Runtime IDs are opaque outside this live snapshot. Never dereference
        # an ID. Only join it against a separately collected, complete tree.
        key = row['runtime']
        if len(key) != 5 or key[0] != 42 or key[2] != 4:
            return None
        address = (key[3] & 0xffffffff) | (key[4] & 0xffffffff) << 32
        node = before.get(address)
        if node and int(node['rootHwnd'], 16) == (key[1] & 0xffffffff):
            return address
        return None

    def chain(address):
        while address:
            yield address
            address = int(before[address]['parent'], 16)

    caption = [row for row in ui if row['class'] == 'NetUIOfficeCaption'
               and row['role'] == 'TitleBar' and not row['offscreen']]
    if len(caption) != 1 or native_id(caption[0]) != flow['caption']:
        raise ValueError('caption identity mismatch')
    siblings = [row for row in ui if row['parent'] == caption[0]['parent'] and not row['offscreen']]
    buttons = {native_id(row) for row in siblings if row['class'] == 'NetUIAppFrameHelper'
               and row['role'] == 'Button'}
    file_page = bool(flow.get('filePage'))
    extra = buttons - set(flow['original'])
    if not set(flow['original']) <= buttons or len(buttons) != 3 + int(file_page) or None in buttons:
        raise ValueError('accessible and native controls disagree')
    roles = {n['object']: (n['sysCommand'], n['hitTest']) for n in native['frameHelpers']
             if n['framePart'] == 1 and n['rootVisible']}
    expected = [((0xf060, 20),), ((0xf020, 8),), ((0xf030, 9), (0xf120, 9))]
    for address, allowed in zip(flow['original'], expected, strict=True):
        if roles.get(address) not in allowed or flow['caption'] in chain(address):
            raise ValueError('wrong command or not a separate branch')
    controls = {'toolbar': ('ToolBar', 'NetUIElement'), 'search': ('MenuItem','NetUISearchBoxAnchor'),
                'account': ('MenuItem','NetUIAnchor')}
    if file_page:
        controls = {}
        if len(extra) != 1 or not any(r['class'] == 'NetUIFullpageUIWindow' and not r['offscreen'] for r in ui):
            raise ValueError('file page identity mismatch')
    business = {'extraAction': next(iter(extra))} if file_page else {}
    for key, (role, kind) in controls.items():
        hits = [native_id(r) for r in siblings if r['class'] == kind and r['role'] == role and
                (key != 'account' or r['automation'] == 'MeControlWidget')]
        if len(hits) != 1 or not hits[0] or hits[0] in buttons:
            raise ValueError('business control identity missing: ' + key)
        business[key] = hits[0]
    if not file_page and not {flow['toolbar'], flow['leading']} <= set(chain(business['toolbar'])):
        raise ValueError('leading group does not contain original toolbar')
    retained = {flow['leading'], flow['caption'], *buttons, *business.values()}
    retained = set().union(*(set(chain(n)) for n in retained))
    identical = all(after.get(n) == before[n] for n in retained)
    expected_hits = [[2, roles[k][1]] for k in flow['original']]
    route = (flow.get('systemBefore') == expected_hits == flow.get('lampHits') == flow.get('systemAfter')
             and len(flow.get('systemDuring', [])) == 3
             and all(outer not in (8, 9, 20) and inner not in (8, 9, 20)
                     for outer, inner in flow['systemDuring']))
    rendered = flow.get('printed') and len(flow.get('colors', [])) == 3 and all(flow['colors'])
    return dict(profile=tree['readOnlyProfile'], pid=tree['pid'], nativeCommands=[roles[k] for k in flow['original']],
                sameTree=tree == restored, nativeHitsMatch=route, lightsRendered=bool(rendered),
                captionIsSeparate=True, business=list(business), retainedPaths=len(retained),
                restoredPaths=identical, layout=flow, passed=bool(identical and route and rendered and flow['flow'] and
                    flow['handedOff'] and flow['restored']))


if __name__ == '__main__':
    directory = Path(sys.argv[1])
    result = verify(directory)
    (directory / 'verified.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result))
    sys.exit(0 if result['passed'] else 1)
