"""Read cleartext DuiLib XML resources in memory. Never load or extract target modules."""
import argparse
import collections
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import xml.etree.ElementTree as ET
import zipfile

# Some DuiLib dialects allow repeated attributes, e.g. separate visible
# overrides for each named component member. Keep them distinct in XML.
TOKEN = re.compile(r"""<!--.*?-->|<!\[CDATA\[.*?\]\]>|<\?.*?\?>|<[A-Za-z_][^<>"']*(?:("[^"]*"|'[^']*')[^<>"']*)*>""", re.S)
ATTR = re.compile(r"""([:\w.-]+)(\s*=\s*(?:"[^"]*"|'[^']*'))""")
PREFIX = '_wc_dup_'
ROLE = {'btn_sys_close': 'close', 'sysclosebutton': 'close', 'btn_sys_min': 'minimize',
        'btn_sys_max': 'maximize', 'btn_sys_restore': 'restore'}
AUX = {'btn_sys_menu': 'menu', 'btn_sys_shortcut': 'shortcut', 'btn_sys_link': 'link'}


def parse(raw):
    if raw.startswith((b'\xff\xfe', b'\xfe\xff')):
        xml = raw.decode('utf-16')
    else:
        decl = re.search(br"""encoding\s*=\s*['"]([\w-]+)""", raw[:150], re.I)
        encoding = decl[1].lower() if decl else b'utf-8'
        xml = raw.decode({b'utf-8': 'utf-8-sig', b'utf8': 'utf-8-sig',
                          b'gbk': 'gbk', b'gb2312': 'gb2312'}[encoding])
    if '\0' in xml or PREFIX in xml or re.search(r'<!\s*(?:DOCTYPE|ENTITY)', xml, re.I):
        raise ValueError('unsupported declaration')
    xml = xml.lstrip()
    try:
        return ET.fromstring(xml), False
    except ET.ParseError as exc:
        if 'duplicate attribute' not in str(exc):
            raise

    def tag(match):
        text = match[0]
        if text.startswith(('<!', '<?')):
            return text
        counts = collections.Counter()

        def rename(attr):
            key = attr[1]
            counts[key] += 1
            if counts[key] == 1:
                return attr[0]
            return f'{PREFIX}{counts[key]}_{key}{attr[2]}'
        return ATTR.sub(rename, text)
    return ET.fromstring(TOKEN.sub(tag, xml)), True


def attrs(node, key):
    return [v for k, v in node.items() if k == key or
            (k.startswith(PREFIX) and k[len(PREFIX):].partition('_')[2] == key)]


def key_for(name):
    path = PurePosixPath(name.replace('\\', '/'))
    if '..' in path.parts or path.is_absolute() or ':' in name:
        raise ValueError('non-local path')
    return path.as_posix().casefold()


def navigation_tabs(root, documents, result):
    if len(root) != 1 or not full_width(root) or root.get('height'):
        return result
    page = root[0]
    if (page.tag != 'VerticalLayout' or len(page) != 2 or
            not re.fullmatch(r'\d+,0,\d+,\d+', page.get('inset', '')) or
            any(page.get(k) for k in ('width', 'height', 'padding', 'float'))):
        return result
    row, body = page
    caption = re.fullmatch(r'0,0,-1,(\d+)', result['caption'])
    if (not caption or row.tag != 'HorizontalLayout' or not full_width(row) or
            not row.get('height', '').isdigit() or not 0 < int(row.get('height')) <= int(caption[1]) or
            not 3 <= len(row) <= 9):
        return result
    if body.tag == 'Component':
        if set(body.attrib) != {'xml'} or len(body):
            return result
        part = documents.get(key_for(body.get('xml')))
        if part is None or part.tag != 'cmpt' or len(part) != 1:
            return result
        body = part[0]
    options, actions = row[:-1], row[-1]
    if (body.tag != 'TabLayout' or len(body) != len(options) or not body.get('name') or
            any(body.get(k) for k in ('width', 'height', 'padding', 'float')) or
            not options[0].get('group') or
            any(c.tag != 'Option' or len(c) or c.get('group') != options[0].get('group') or
                c.get('bindtab') != body.get('name') or c.get('visible', 'true') != 'true' or
                not re.fullmatch(r'[1-9]\d*', c.get('width', c.get('size', '').split(',')[0])) or
                any(len(attrs(c, k)) > 1 for k in ('group', 'bindtab')) for c in options)):
        return result
    names = ['btn_win_min', 'btn_win_max', 'btn_win_restore', 'btn_win_close']
    if (actions.tag != 'HorizontalLayout' or not full_width(actions) or actions.get('height') or
            [c.tag for c in actions] != ['Control'] + ['Button'] * 5 or actions[0].attrib or
            any(len(c) or len(attrs(c, 'name')) != 1 or len(attrs(c, 'visible')) > 1 or
                c.get('visible', 'true') not in ('true', 'false') for c in actions[1:]) or
            not actions[1].get('name') or actions[1].get('name') in names + list(ROLE) or
            [c.get('name') for c in actions[2:]] != names or
            any(c.get('shortcut') for c in actions[2:]) or actions[-1].get('visible', 'true') != 'true' or
            all(c.get('visible', 'true') == 'true' for c in actions[3:5])):
        return result
    roles = ['action', 'minimize', 'maximize', 'restore', 'close']
    shape = [role if c.get('visible', 'true') == 'true' else '(' + role + ')'
             for role, c in zip(roles, actions[1:])]
    result.update(source='direct', template='navigation-tabs', signature=' '.join(shape),
                  options=len(options), height=row.get('height'), pageInset=page.get('inset'),
                  closeName=names[-1])
    return result


def component_page(reference, documents):
    # A page component can rename body fields independently on each tab.
    # Resolve one local level only. Never infer a command after an override
    # that changes the title tree or command roles.
    if len(reference) or len(attrs(reference, 'xml')) != 1:
        return None
    node = documents.get(key_for(reference.get('xml', '')))
    if node is None or node.tag != 'cmpt' or len(node) != 1:
        return None
    page = node[0]
    if page.tag != 'VerticalLayout' or len(page) < 2 or page[0].tag != 'Component':
        return None
    header = documents.get(key_for(page[0].get('xml', '')))
    if header is None or header.tag != 'cmpt' or len(header) != 1:
        return None
    forbidden = {c.get('name') for c in header.iter()} | set(ROLE) | set(AUX)
    forbidden.update(pair.partition(':')[2] for pair in attrs(page[0], 'name'))
    for key in reference.attrib:
        base = key[len(PREFIX):].partition('_')[2] if key.startswith(PREFIX) else key
        if base not in ('xml', 'name', 'string'):
            return None
    seen = set()
    for pair in attrs(reference, 'name'):
        original, _, new = pair.partition(':')
        if (not original or not new or original in forbidden or new in forbidden or
                original in seen or new in seen):
            return None
        seen.update((original, new))
    return page


def pane_title(root, result):
    caption = re.fullmatch(r'0,0,-1,([1-9]\d*)', result['caption'])
    side, page = root
    if (not caption or not full_width(root) or root.get('height') or
            side.tag != 'HorizontalLayout' or len(side) != 3 or
            not all(re.fullmatch(r'[1-9]\d*', side.get(k, '')) for k in ('width', 'sepwidth')) or
            side[0].tag != 'VerticalLayout' or len(side[0]) != 2 or not full_width(side[0]) or
            side[0][1].tag != 'VerticalLayout' or side[1].tag != 'Control' or
            side[2].tag != 'VerticalLayout' or page.tag != 'VerticalLayout' or len(page) != 2 or
            not re.fullmatch(r'\d+,0,\d+,\d+', page.get('inset', '')) or page[1].tag != 'TabLayout' or
            any(n.get(k) for n in (page, page[1]) for k in ('width', 'height', 'padding', 'float'))):
        return result
    text, actions = side[0][0], page[0]
    if (any(n.tag != 'HorizontalLayout' or not re.fullmatch(r'[1-9]\d*', n.get('height', '')) or
            n.get('width') or n.get('float') or n.get('padding') for n in (text, actions)) or
            int(actions.get('height')) > min(int(caption[1]), int(text.get('height'))) or
            len(text) != 2 or text[0].tag != 'Control' or text[0].get('name') or
            text[1].tag != 'Label' or attrs(text[1], 'name') != ['sys_title'] or
            len(actions) != 6 or actions[0].tag != 'Control' or actions[0].attrib or
            any(c.tag != 'Button' or len(c) or len(attrs(c, 'name')) != 1 or
                len(attrs(c, 'visible')) > 1 or c.get('float') for c in actions[1:])):
        return result
    names = [c.get('name') for c in actions[1:]]
    if names != ['btn_sys_menu', 'btn_sys_min', 'btn_sys_max', 'btn_sys_restore', 'btn_sys_close']:
        return result
    visible = [c.get('visible', 'true') == 'true' for c in actions[1:]]
    if not visible[0] or not visible[-1] or (visible[2] and visible[3]):
        return result
    roles = [AUX.get(k) or ROLE[k] for k in names]
    result.update(source='direct', template='pane-title', closeName=names[-1],
                  height=actions.get('height'), sidebarHeight=text.get('height'),
                  signature=' '.join(k if v else f'({k})' for k, v in zip(roles, visible)))
    return result


def two_row_heading(page, result):
    if (page.tag != 'VerticalLayout' or len(page) < 2 or not full_width(page) or page.get('height')
            or page[0].tag != 'VerticalLayout' or len(page[0]) != 2 or not full_width(page[0])):
        return False
    block = page[0]
    row, details = block
    caption = re.fullmatch(r'0,0,(-1|\d+),(\d+)', result['caption'])
    if (not caption or row.tag != 'HorizontalLayout' or details.tag != 'HorizontalLayout' or not len(details)
            or not all(re.fullmatch(r'[1-9]\d*', e.get('height', '')) for e in (block, row, details))
            or block.get('childpadding', '0') != '0'
            or int(row.get('height')) + int(details.get('height')) != int(block.get('height'))
            or int(caption[2]) < int(block.get('height'))
            or any(e.get('width') or e.get('float') or e.get('padding') for e in (row, details))
            or [e.tag for e in row] != ['Control', 'Label', 'Control', 'Button', 'Button']
            or row[0].get('name') or row[1].get('name') != 'sys_title' or row[2].attrib
            or any(len(e) or e.get('float') or e.get('shortcut') for e in row)
            or not all(e.get('width', '').isdigit() and int(e.get('width')) > 0 for e in (row[0], row[3], row[4]))
            or row[1].get('width') or not row[3].get('name') or row[3].get('name') in ROLE
            or row[3].get('name') == row[4].get('name') or not row[4].get('name')
            or row[4].get('visible', 'true') != 'true' or row[4].get('stringtip') != 'close'):
        return False
    result.update(source='direct', template='two-row-heading', height=row.get('height'),
                  inset=row.get('inset'), closeName=row[4].get('name'), signature='action close',
                  hostDeclarationRequired=True, detailsHeight=details.get('height'))
    return True


def strip_notice(page, documents, result):
    # Resolve a decorative control's height from its actual local style.
    # The component underneath must independently pass the normal title rules.
    caption = re.fullmatch(r'0,0,-1,([1-9]\d*)', result['caption'])
    if (not caption or page.tag != 'VerticalLayout' or len(page) != 3 or
            page.get('childalign') != 'center' or not full_width(page) or page.get('height') or
            page.get('childpadding', '0') != '0'):
        return None
    strip, reference, body = page
    if (strip.tag != 'Control' or len(strip) or set(strip.attrib) != {'style'} or
            reference.tag != 'Component' or set(reference.attrib) != {'xml'} or len(reference) or
            body.tag != 'VerticalLayout' or [c.tag for c in body] != ['TabLayout', 'HorizontalLayout'] or
            any(body.get(k) for k in ('float', 'height', 'width', 'padding')) or
            not re.fullmatch(r'\d+,0,\d+,\d+', body.get('inset', '0,0,0,0')) or
            body.get('childalign', 'left') != 'left' or body[0].get('height') or
            any(c.get('float') or c.get('padding') for c in body) or
            not re.fullmatch(r'[1-9]\d*', body[1].get('height', ''))):
        return None
    matches = [(path, item.get('value', '')) for path, doc in documents.items()
               if doc is not None and doc.tag == 'Styles' for item in doc.findall('Style')
               if item.get('name') == strip.get('style')]
    if len(matches) != 1:
        return None
    path, style = matches[0]
    try:
        props = ET.fromstring('<Control ' + style + '/>')
    except ET.ParseError:
        return None
    if (len(props) or set(props.attrib) != {'name', 'height', 'skin'} or
            not re.fullmatch(r'[1-9]\d*', props.get('height', ''))):
        return None
    record = examine_row(reference, page, documents, dict(result))
    if record.get('template') != 'notice' or record.get('signature') != 'close' or 'issue' in record:
        return None
    row = documents[record['component']][0]
    if (row.get('childvalign') != 'vcenter' or any(row.get(k) for k in ('width', 'float', 'padding')) or
            int(props.get('height')) + int(record['height']) > int(caption[1])):
        return None
    record.update(template='strip-notice', styleSource=path, stripHeight=props.get('height'))
    return record


def examine(window, documents):
    result = {'caption': window.get('caption'), 'source': 'other'}
    metadata = {'defaults', 'skin', 'styles', 'style', 'font', 'fonts', 'imagestyles'}
    roots = [n for n in window if n.tag.casefold() not in metadata]
    if len(roots) != 1:
        return result
    page = roots[0]
    decorated = strip_notice(page, documents, result)
    if decorated:
        return decorated
    if two_row_heading(page, result):
        return result
    if (page.tag == 'VerticalLayout' and len(page) == 2 and all(e.tag == 'HorizontalLayout' for e in page)
            and [c.tag for c in page[0]] == ['NumberPicker', 'Control', 'NumberPicker']
            and [c.tag for c in page[1]] == ['Control', 'Button'] and page[1][1].get('name') == 'btn_ok'):
        result['issue'] = 'picker body and confirmation only'
        return result
    if page.tag == 'Container' and len(page) == 3 and full_width(page) and not page.get('height'):
        base, effects, front = page
        if (any(c.tag != 'VerticalLayout' or not len(c) or c.get('float') for c in page)
                or any(c[0].tag != 'Control' for c in (base, effects))
                or not full_width(front) or front.get('height') or front.get('childalign') != 'center'
                or not 2 <= len(front) <= 32 or front[1].tag != 'TabLayout' or any(c.get('float') for c in front)):
            return result
        row = front[0]
        if (row.tag != 'HorizontalLayout' or row.get('width') or len(row) != 5 or
                row[1].get('name') != 'sys_title' or [c.get('name') for c in row[3:]] != ['sysminbutton', 'sysclosebutton']):
            return result
        result['foreground'] = True
        return examine_row(row, front, documents, result)
    if page.tag == 'HorizontalLayout' and len(page) == 2:
        return pane_title(page, result)
    if page.tag == 'VerticalLayout' and len(page) == 1 and page[0].tag != 'TabLayout':
        return navigation_tabs(page, documents, result)
    if page.tag in ('HorizontalLayout', 'Container') and len(page) == 1:
        if page.get('width', '0') != '0':
            return result
        result['wrapper'] = page.tag
        page = page[0]
    if page.tag != 'VerticalLayout' or not len(page):
        return result
    row = page[0]
    if len(page) == 1 and (row.tag != 'TabLayout' or row.get('height', '0') != '0' or 'wrapper' in result):
        return result
    if row.tag == 'TabLayout' and 0 < len(row) <= 64 and 'wrapper' not in result:
        # An inactive page can have the very same command names. Check
        # each path separately and count the window just once.
        if not full_width(row) or not full_width(page):
            return result
        direct = row.get('height', '0') != '0'
        parts = []
        for child in row:
            if not direct and child.tag == 'Component':
                child = component_page(child, documents)
                if child is None:
                    return result
            if direct:
                header = child
            elif child.tag == 'VerticalLayout' and full_width(child) and len(child) >= 2 and not child.get('height'):
                header = child[0]
            else:
                return result
            if header.tag != 'Component':
                return result
            part = examine_row(header, page, documents, dict(result))
            if 'issue' in part or 'signature' not in part or (direct and part['height'] != row.get('height')):
                return result
            parts.append(part)
        result.update(source='component', template='title-tabs' if direct else
                      'whole-pages' if len(page) == 1 else 'page-tabs',
                      pages=parts, signature=' | '.join(dict.fromkeys(p['signature'] for p in parts)))
        return result
    if len(page) == 1:
        return result
    if (row.tag == 'HorizontalLayout' and len(row) == 1 and row[0].tag == 'Component' and
            'wrapper' not in result and full_width(row) and full_width(page)):
        part = examine_row(row[0], page, documents, dict(result))
        if 'issue' not in part and 'signature' in part and part['height'] == row.get('height'):
            part['template'] = 'title-slot'
            return part
    return examine_row(row, page, documents, result, root_header='wrapper' not in result,
                       window_size=window.get('size', ''))


def full_width(node):
    return (node.get('width', '0') == '0' and node.get('float', 'false') == 'false' and
            all(node.get(key, '0,0,0,0') == '0,0,0,0' for key in ('padding', 'inset')))


def short_drag_band(row, page, result, band):
    # Only a centered, named first row with original fixed-height content.
    # Confirm each height after resolving the component, including hidden buttons.
    if (not full_width(page) or page.get('childalign', 'left') != 'left' or
            result.get('template') != 'component-title' or row.get('childvalign') != 'vcenter' or
            row.get('width', '0') != '0' or row.get('float', 'false') != 'false' or
            row.get('padding', '0,0,0,0') != '0,0,0,0' or
            not re.fullmatch(r'\d+,0,\d+,0', result.get('inset') or '0,0,0,0')):
        return False
    for child in [row[0], row[1], *row[3:]]:
        size = child.get('size', '').split(',')
        height = child.get('height', size[1] if len(size) == 2 else '')
        padding = result.get('labelPadding') if child is row[1] else None
        if (not height.isdigit() or not 0 < int(height) <= band or
                not re.fullmatch(r'\d+,0,\d+,0', padding or child.get('padding', '0,0,0,0'))):
            return False
    return True


def bounded_notice(row, page, documents, result, window_size):
    # A limited native drag range may coexist with an unconstrained title.
    # Require the actual four sections, including the expanded detail block.
    band = re.fullmatch(r'0,0,([1-9]\d*),([1-9]\d*)', result['caption'])
    size = re.fullmatch(r'([1-9]\d*),[1-9]\d*', window_size)
    if (not band or not size or int(band[1]) >= int(size[1]) or len(page) != 4 or
            page.tag != 'VerticalLayout' or not full_width(page) or page.get('height') or
            page.get('childpadding', '0') != '0' or page.get('childalign', 'left') != 'left' or
            row.get('childvalign') != 'vcenter' or not re.fullmatch(r'[1-9]\d*', result['height'] or '')):
        return False
    details, body, footer = page[1:]
    if details.tag == 'Component':
        part = documents.get(key_for(details.get('xml', '')))
        if part is None or part.tag != 'cmpt' or len(part) != 1 or part[0].tag != 'VerticalLayout':
            return False
        # Changes to inner labels are fine. A changed outer container or
        # an ambiguous override does not establish a full-width detail row.
        members = collections.Counter(item.get('name') for item in part[0].iter() if item.get('name'))
        for key in ('height', 'width', 'size', 'float', 'inset', 'padding', 'visible', 'name', 'pos'):
            for pair in attrs(details, key):
                name, sep, _ = pair.partition(':')
                if not sep or name == part[0].get('name') or members[name] != 1:
                    return False
        details = part[0]
    if (details.tag not in ('TabLayout', 'VerticalLayout') or not full_width(details) or
            body.tag != 'VerticalLayout' or footer.tag != 'VerticalLayout' or body.get('height') or
            not all(re.fullmatch(r'[1-9]\d*', item.get('height', '')) for item in (details, footer)) or
            int(result['height']) + int(details.get('height')) > int(band[2])):
        return False
    if any(any(item.get(key) for key in ('width', 'size', 'padding', 'minwidth', 'maxwidth', 'pos')) or
           item.get('float', 'false') != 'false' or item.get('visible', 'true') != 'true'
           for item in (page, row, details, body, footer)):
        return False
    result.update(template='bounded-notice', detailContainer=details.tag)
    return True


def examine_row(row, page, documents, result, root_header=False, window_size=''):
    overrides = {}
    if row.tag == 'Component':
        target = key_for(row.get('xml', ''))
        result.update(source='component', component=target)
        node = documents.get(target)
        if node is None or node.tag != 'cmpt' or len(node) != 1:
            result['issue'] = 'unresolved component'
            return result
        for key in ('name', 'visible', 'size', 'width', 'height', 'inset', 'float', 'padding'):
            for pair in attrs(row, key):
                name, sep, value = pair.partition(':')
                if not name or not sep or (key, name) in overrides:
                    result['issue'] = 'ambiguous component override'
                    return result
                overrides[key, name] = value
        row = node[0]
    elif row.tag == 'HorizontalLayout':
        result['source'] = 'direct'
    if row.tag != 'HorizontalLayout':
        return result
    result.update(height=row.get('height'), inset=row.get('inset'))
    if row.get('childpadding'):
        result['childPadding'] = row.get('childpadding')
    text_only = len(row) > 0 and row[0].tag == 'Label'
    margins = page.get('inset', '0,0,0,0')
    shared = margins.split(',')[:3] != ['0', '0', '0']
    if shared:
        if not (text_only and result['source'] == 'direct' and 'wrapper' not in result and
                re.fullmatch(r'\d+,0,\d+,\d+', margins) and len(page) == 2 and page[0] is row and
                page[1].tag == 'VerticalLayout' and page[1].get('float', 'false') == 'false' and
                not any(page[1].get(key) for key in ('width', 'height', 'padding'))):
            result['issue'] = 'inset content column'
            return result
        result['pageInset'] = margins
    prefix = ['Label', 'Control'] if text_only else ['Control', 'Label', 'Control']
    count = len(prefix)
    if [c.tag for c in row[:count]] != prefix or len(row) <= count or any(len(c) for c in row):
        return result
    icon = None if text_only else row[0].get('name')
    label = row[count-2].get('name')
    notice = icon == 'ctrl_icon' and label == 'lab_titile'
    anonymous = not text_only and not icon and not label
    if (not notice and not anonymous and (label != 'sys_title' or icon)) or row[count-1].attrib:
        return result
    if anonymous and len(row) != count + 1:
        return result
    result['template'] = ('notice' if notice else 'anonymous-title' if anonymous else
                          'inset-text' if shared else 'text-only' if text_only else 'component-title')
    for (key, name), value in overrides.items():
        if key in ('name', 'visible'):
            continue
        if key == 'inset' and name == row.get('name') and re.fullmatch(r'\d+(,\d+){3}', value):
            result['inset'] = value
        elif key == 'padding' and name == label and re.fullmatch(r'\d+(,\d+){3}', value):
            result['labelPadding'] = value
        else:
            result['issue'] = 'component changes geometry'
            return result
    shape = []
    seen = set()
    for item in row[count:]:
        original = item.get('name')
        name = overrides.get(('name', original), original)
        state = overrides.get(('visible', original), item.get('visible', 'true'))
        role = ROLE.get(name, AUX.get(name))
        if (root_header and name == 'btn_close' and item is row[-1] and label == 'sys_title' and
                not text_only and not icon and full_width(page) and not page.get('height') and
                not any(row.get(k) for k in ('width', 'padding', 'float')) and [s.strip('()') for s in shape] in ([], ['menu', 'minimize']) and
                item.get('stringtip') == 'close' and original in ('btn_close', 'btn_sys_close')):
            role = 'close'
            result.update(template='confirmed-component-close', hostConfirmationRequired=True)
        if result.get('foreground') and name == 'sysminbutton':
            role = 'minimize'
            result['template'] = 'foreground-title'
        if (item.tag != 'Button' or not role or role in seen or state not in ('true', 'false')
                or any(len(attrs(item, a)) > 1 for a in ('name', 'visible'))):
            result['issue'] = 'unconfirmed action'
            return result
        seen.add(role)
        shape.append(role if state == 'true' else '(' + role + ')')
    result.update(signature=' '.join(shape), closeName=overrides.get(('name', row[-1].get('name')), row[-1].get('name')))
    order = [r.strip('()') for r in shape]
    rank = {'menu': 0, 'link': 0, 'shortcut': 0, 'minimize': 1, 'maximize': 2, 'restore': 3, 'close': 4}
    caption = re.fullmatch(r'0,0,-1,(\d+)', result['caption'])
    if shape[-1] == '(close)':
        result['issue'] = 'hidden close'
    elif (shape[-1] != 'close' or ('restore' in seen and 'maximize' not in seen)
            or (text_only and order not in (['close'], ['maximize', 'restore', 'close']))
            or sorted(order, key=rank.get) != order
            or (notice and (result['closeName'] != 'sysclosebutton' or len(shape) != 1))):
        result['issue'] = 'unconfirmed command order'
    elif (root_header and notice and result['caption'] == '0,0,-1,-1' and
          full_width(page) and not page.get('height') and page.get('childalign', 'left') == 'left' and
          len(page) == 2 and page[1].tag == 'VerticalLayout' and
          not any(page[1].get(k) for k in ('height', 'width', 'float', 'padding')) and
          page[1].get('childalign', 'left') == 'left' and
          re.fullmatch(r'\d+,0,\d+,\d+', page[1].get('inset', '0,0,0,0')) and
          row.get('childvalign') == 'vcenter' and not any(row.get(k) for k in ('width', 'float', 'padding')) and
          re.fullmatch(r'[1-9]\d*', result['height'] or '')):
        result['template'] = 'client-notice'
    elif root_header and notice and bounded_notice(row, page, documents, result, window_size):
        return result
    elif not caption or not (result['height'] or '').isdigit() or int(result['height']) <= 0:
        result['issue'] = 'caption does not establish a full header'
    elif int(result['height']) > int(caption[1]):
        if root_header and short_drag_band(row, page, result, int(caption[1])):
            result['template'] = 'short-drag-band'
        else:
            result['issue'] = 'caption does not establish a full header'
    return result


def pending_reason(window, record):
    """Explain a rejection using the XML only, without enabling any new action."""
    issue = record.get('issue')
    if issue and issue != 'unconfirmed action':
        return issue
    buttons = list(window.iter('Button'))
    if record.get('component'):
        refs = [item for item in window.iter('Component')
                if item.get('xml', '').replace('\\', '/').casefold() == record['component']]
        for item in refs:
            if any(value.partition(':')[2] not in ('true', 'false') for value in attrs(item, 'visible')):
                return 'invalid visibility override'
            for value in attrs(item, 'name'):
                name, _, new = value.partition(':')
                if ROLE.get(name) == 'close' and ROLE.get(new) != 'close':
                    return 'close mapped to another action'
    for button in buttons:
        name = button.get('name')
        if button.get('stringtip') == 'close' and name and sum(b.get('name') == name for b in buttons) > 1:
            return 'close tooltip with duplicate command name'
        if ROLE.get(name) != 'close':
            continue
        if button.get('stringtip') in ('min', 'max', 'restore'):
            return 'close name conflicts with tooltip'
        if button.get('string') or button.get('text'):
            return 'close name on labeled action'
    # A right-hand title with a preceding full-height rail cannot put
    # lights at the window edge by changing only its own button group.
    for split in window.iter('HorizontalLayout'):
        if len(split) != 2 or any(child.tag != 'VerticalLayout' for child in split):
            continue
        rail, page = split
        if (re.fullmatch(r'[1-9]\d*', rail.get('width', '')) and not rail.get('height') and
                len(page) >= 2 and page[0].tag == 'HorizontalLayout' and page[0].get('height') and
                any(ROLE.get(b.get('name')) == 'close' for b in page[0].iter('Button'))):
            return 'title starts after a separate sidebar'
    if issue:
        return issue
    if not buttons:
        return 'no direct button in window XML'
    if not any(ROLE.get(b.get('name')) for b in buttons):
        return 'no recognized direct caption command'
    return 'other layout'


def inventory(directories):
    counts = collections.Counter()
    digests = set()
    archives, rows, issues = [], [], []
    failed_roots = collections.Counter()
    budget = 128 << 20
    for directory in sorted(directories):
        for path in sorted(directory.glob('*.ui')):
            if path.is_symlink() or not path.is_file() or path.stat().st_size > 128 << 20:
                issues.append([str(path), 'skipped container'])
                continue
            documents, hashes = {}, {}
            stats = collections.Counter()
            try:
                with zipfile.ZipFile(path) as z:
                    for info in z.infolist():
                        if not info.filename.lower().endswith('.xml'):
                            continue
                        stats['xml'] += 1
                        try:
                            key = key_for(info.filename)
                            if key in documents:
                                documents[key] = None
                                raise ValueError('ambiguous member')
                            if info.flag_bits & 1 or info.file_size > min(budget, 2 << 20):
                                raise ValueError('encrypted or over limit')
                            budget -= info.file_size
                            raw = z.read(info)
                            digest = hashlib.sha256(raw).hexdigest()
                            stats['duplicates'] += digest in digests
                            digests.add(digest)
                            hashes[key] = digest
                            try:
                                documents[key], repeated = parse(raw)
                            except (KeyError, ValueError, ET.ParseError):
                                # Only a root tag hint, never a parsed document.
                                prefix = re.match(rb'(?:\xef\xbb\xbf)?\s*(?:<\?xml\b[^?]*\?>\s*)?'
                                                  rb'<(stringtable|item|Window)(?=[\s/>])', raw[:512])
                                failed_roots[prefix[1].decode('ascii') if prefix else 'unknown'] += 1
                                raise
                            stats['repeatedAttributeSyntax'] += repeated
                        except (KeyError, ValueError, ET.ParseError, zipfile.BadZipFile, RuntimeError) as exc:
                            stats['failed'] += 1
                            issues.append([path.name, info.filename, str(exc)[:100]])
            except (OSError, zipfile.BadZipFile) as exc:
                issues.append([str(path), str(exc)])
                continue
            for key, node in documents.items():
                if node is None or node.tag != 'Window':
                    continue
                stats['windows'] += 1
                if not node.get('caption') or node.get('caption') == '0,0,0,0':
                    continue
                stats['captions'] += 1
                try:
                    record = examine(node, documents)
                except ValueError as exc:
                    record = {'issue': str(exc)}
                if 'issue' in record or 'signature' not in record:
                    record['review'] = pending_reason(node, record)
                rows.append(dict(archive=path.name, entry=key, sha256=hashes[key], **record))
                if 'signature' in record and 'issue' not in record:
                    stats[record['source']] += 1
            archives.append(dict(path=str(path), **stats))
            counts.update(stats)
    candidates = [r for r in rows if 'signature' in r and 'issue' not in r]
    groups = collections.Counter(r['signature'] for r in candidates)
    layouts = collections.Counter(r['template'] + ('-wrapped' if 'wrapper' in r else '') for r in candidates)
    unresolved = collections.Counter(r.get('issue', 'other layout') for r in rows
                                     if 'issue' in r or 'signature' not in r)
    return dict(summary=dict(archives=len(archives), uniqueXml=len(digests), signatures=len(groups),
                             candidates=len(candidates), otherCaptions=len(rows)-len(candidates), **counts),
                layouts=layouts, groups=groups, unresolved=unresolved, failedRootHints=failed_roots,
                review=collections.Counter(r['review'] for r in rows if 'review' in r),
                archives=archives, captions=rows, issues=issues)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('imports', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    inputs = json.loads(args.imports.read_text(encoding='utf-8-sig'))
    report = inventory({Path(r['path']).parent for r in inputs['records'] if 'DuiLib' in r['families']})
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(report['summary'], report['groups'])
