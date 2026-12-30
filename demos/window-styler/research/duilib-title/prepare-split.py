"""Extract the original title rows of a split DuiLib skin into a test host."""
import argparse
import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET


def layout(element):
    # Keep layout, hierarchy and button semantics. Skip application assets.
    return {k: v for k, v in element.attrib.items() if k in {
        'name', 'width', 'height', 'padding', 'inset', 'align', 'childalign',
        'float', 'pos', 'layered', 'bktrans', 'caption', 'size', 'visible', 'wordbreak', 'endellipsis',
        'mouse', 'IsNcHit', 'autocalcwidth', 'valign'}}


def copy_into(parent, source):
    child = ET.SubElement(parent, source.tag, layout(source))
    for item in source:
        copy_into(child, item)
    return child


def prepare_navigation(folder, output):
    source = ET.parse(folder / 'hwaccountcenterinfo.xml').getroot()
    shell = source.find('HorizontalLayout')
    window = ET.Element('Window', layout(source))
    root = ET.SubElement(window, shell.tag, layout(shell))
    nav = ET.SubElement(root, shell[0].tag, layout(shell[0]))
    copy_into(nav, shell[0][0])
    menu = ET.SubElement(nav, shell[0][1].tag, layout(shell[0][1]))
    ET.SubElement(menu, 'Button', name='navigation', height='40')
    body = ET.SubElement(root, shell[1].tag, layout(shell[1]))
    for name in ('hwaccount_personal_center.xml', 'hwaccount_center_settings.xml'):
        page = ET.parse(folder / name).getroot().find('VerticalLayout')
        panel = ET.SubElement(body, page.tag, layout(page))
        copy_into(panel, page[0])
        ET.SubElement(panel, 'Button', name=name, height='40')
    copy_into(root, shell[2])
    output.with_name('navigation.xml').write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')


def prepare_forms(folder, output):
    """Keep the original shadow, first row and button. Replace all business content."""
    samples = []
    for path in sorted(folder.rglob('*.xml')):
        try:
            source = ET.parse(path).getroot()
        except ET.ParseError:
            continue
        shell = source.find('VerticalLayout')
        if source.get('layered') != 'true' or shell is None or len(shell) not in (1, 2):
            continue
        page = shell[0]
        if page.tag != 'VerticalLayout' or len(page) < 3 or page[1].tag != 'HorizontalLayout':
            continue
        slot = page[0]
        if slot.tag != 'VerticalLayout' or len(slot) != 1 or slot[0].tag != 'Button':
            continue
        key = slot[0]
        inset = (slot.get('width') == page.get('width') and slot.get('width') and
                 not slot.get('padding') and key.get('name') == 'btn_close' and
                 int(key.get('padding', '0').split(',')[0]) > int(key.get('width', '0')))
        hint = len(shell) == 2
        if hint and not (inset and shell[1].tag == 'Label' and shell[1].get('float') == 'true'):
            continue
        if not inset and (not key.get('name', '').endswith('_close') or not slot.get('padding')):
            continue
        if int(key.get('width', '0')) <= int(key.get('height', '0')):
            continue
        form = ET.Element('Window', layout(source))
        outer = ET.SubElement(form, shell.tag, layout(shell))
        inner = ET.SubElement(outer, page.tag, layout(page))
        copy_into(inner, slot)
        body = ET.SubElement(inner, 'HorizontalLayout')
        ET.SubElement(body, 'Edit', name='formField', text='Local sample', height='32')
        footer = ET.SubElement(inner, 'HorizontalLayout', height='40')
        ET.SubElement(footer, 'Button', name='btnOk', text='Sample action', width='96')
        variant = 'button' if inset else (
            'leading' if page.get('padding', '').endswith(',0,0') else 'symmetric')
        if hint:
            copy_into(outer, shell[1]).set('name', 'bodyHint')
            variant = 'button-hint'
        target = output.with_name('form-' + variant + '.xml')
        representative = not any(item['variant'] == variant for item in samples)
        if representative:
            target.write_text(ET.tostring(form, encoding='unicode'), encoding='utf8')
        samples.append(dict(path=path.relative_to(folder).as_posix(),
                            sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                            variant=variant, representative=representative, caption=source.get('caption'),
                            edge=page.get('padding'), row=layout(slot), button=layout(key)))
    if not {'leading', 'symmetric'} <= {s['variant'] for s in samples}:
        raise ValueError('Expected both shadow declarations')
    output.with_name('form-layouts.json').write_text(json.dumps(samples, indent=2) + '\n', encoding='utf8')


def prepare_dialogs(folder, output):
    """Preserve the installed title slots, sibling visibility and command roles."""
    records = []
    for shape, filename in [('nested', 'hwaccountinfo.xml'), ('pair', 'hwaccountMultiFactorVerification.xml'),
                            ('spaced', 'hwaccountRegionChose.xml')]:
        path = folder / filename
        original = ET.parse(path).getroot()
        frame = ET.Element('Window', layout(original))
        tree = original.find('VerticalLayout')
        if tree is None or original.get('layered') == 'true':
            raise ValueError('Expected a non-layered dialog')
        root = ET.SubElement(frame, tree.tag, layout(tree))
        pages = list(tree) if shape == 'pair' else [tree]
        keys = []
        for index, page in enumerate(pages):
            owner = ET.SubElement(root, page.tag, layout(page)) if page is not tree else root
            title = copy_into(owner, page[0])
            buttons = list(title.iter('Button'))
            if title.tag != 'HorizontalLayout' or len(buttons) != 1 or 'close' not in buttons[0].get('name', ''):
                raise ValueError('Expected a single native close role in the first row')
            keys.append(buttons[0].get('name'))
            body = ET.SubElement(owner, 'HorizontalLayout')
            ET.SubElement(body, 'Edit', name=f'field{index}', text='Local input', height='32')
            footer = ET.SubElement(owner, 'HorizontalLayout', height='40')
            ET.SubElement(footer, 'Button', name=f'footer{index}', text='Local action', width='96')
        if shape == 'pair' and (len(pages) != 2 or keys[0] != keys[1]):
            raise ValueError('Expected two pages with duplicate close roles')
        target = output.with_name('dialog-' + shape + '.xml')
        target.write_text(ET.tostring(frame, encoding='unicode'), encoding='utf8')
        records.append(dict(source=filename, sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                            sample=target.name, roles=keys, caption=frame.get('caption')))
    output.with_name('dialog-layouts.json').write_text(json.dumps(records, indent=2) + '\n', encoding='utf8')


def prepare_rows(folder, output):
    """Extract role and layout only. Use one local body for every template."""
    result, unique, pages = [], {}, []
    def content(parent, shell, page, line, index):
        outer = ET.SubElement(parent, shell.tag, layout(shell))
        inner = ET.SubElement(outer, page.tag, layout(page))
        title = copy_into(inner, line)
        if title[0].tag in ('Label', 'Text'):
            title[0].set('text', 'Title')
        body = ET.SubElement(inner, 'HorizontalLayout')
        ET.SubElement(body, 'Edit', name=f'field{index}', text='Local sample', height='32')
        footer = ET.SubElement(inner, 'HorizontalLayout', height='40')
        ET.SubElement(footer, 'Button', name=f'footer{index}', text='Sample action', width='96')

    for path in sorted(folder.rglob('*.xml')):
        try:
            source = ET.parse(path).getroot()
        except ET.ParseError:
            continue
        shell = source.find('VerticalLayout')
        if shell is None or len(shell) != 1:
            continue
        page = shell[0]
        if page.tag != 'VerticalLayout' or len(page) < 3:
            continue
        line = page[0]
        if not len(line) or line[-1].tag != 'Button':
            continue
        key = line[-1]
        if key.get('name') not in {'btn_close', 'btn_account_close', 'account_close_button',
                                   'verify_password_close_button'}:
            continue
        parts = [c.tag for c in line]
        paged = (parts == ['Button', 'Control', 'Button'] and not source.get('caption'))
        if not paged and (source.get('layered') != 'true' or not source.get('caption')):
            continue
        if line.tag == 'VerticalLayout':
            if len(line) != 1 or not line.get('width') or not key.get('padding', '').split(',')[0].isdigit():
                continue
            if int(key.get('padding').split(',')[0]) <= int(key.get('width')):
                continue
            shape = 'indented'
        elif line.tag == 'HorizontalLayout' and (paged or parts[0] in ('Label', 'Text', 'Control')):
            shape = 'page' if paged else '-'.join(parts[:-1]).lower()
            if not paged and line.get('padding', '0').split(',')[0] != '0':
                shape += '-inset'
                if page.get('width') == shell.get('width'):
                    shape += '-outer'
        else:
            continue
        record = dict(path=path.relative_to(folder).as_posix(), sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                      shape=shape, caption=source.get('caption'), line=layout(line), children=[layout(i) for i in line])
        result.append(record)
        if paged:
            pages.append((shell, page, line))
        elif shape not in unique:
            form = ET.Element('Window', layout(source))
            content(form, shell, page, line, 0)
            unique[shape] = form
            record['sample'] = f'row-{shape}.xml'
            output.with_name(record['sample']).write_text(ET.tostring(form, encoding='unicode'), encoding='utf8')
    template = ET.parse(folder / 'HWAccountUI_view.xml').getroot()
    parent = template.find('TabLayout')
    if parent is None or len(pages) != 2 or 'indented' not in unique:
        raise ValueError('Missing local title templates')
    form = ET.Element('Window', layout(template))
    tabs = ET.SubElement(form, parent.tag, layout(parent))
    for i, args in enumerate(pages):
        content(tabs, *args, i)
    output.with_name('pages.xml').write_text(ET.tostring(form, encoding='unicode'), encoding='utf8')
    output.with_name('row-layouts.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf8')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('shell', type=Path)
    parser.add_argument('page', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--notice', type=Path)
    parser.add_argument('--navigation', type=Path)
    parser.add_argument('--choice', type=Path)
    parser.add_argument('--paired', type=Path)
    parser.add_argument('--forms', type=Path)
    parser.add_argument('--rows', type=Path)
    parser.add_argument('--prompt', type=Path)
    parser.add_argument('--flexible', type=Path)
    parser.add_argument('--dialogs', type=Path)
    args = parser.parse_args()
    if args.navigation:
        prepare_navigation(args.navigation, args.output)
    if args.choice:
        source = ET.parse(args.choice).getroot()
        window = ET.Element('Window', layout(source))
        shell = copy_into(window, source.find('HorizontalLayout'))
        if ([x.tag for x in shell[0][0]] != ['Control', 'Button'] or
                shell[0][0][1].get('name') != 'oobe_dlg_close' or
                [x.tag for x in shell[0][6]] != ['Button', 'Button']):
            raise ValueError('Expected distinct title and choice buttons')
        for node in shell.iter():
            if node.tag in ('Button', 'Text'):
                node.set('text', 'Sample')
        args.output.with_name('choice.xml').write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')
        print(hashlib.sha256(args.choice.read_bytes()).hexdigest())
    if args.paired:
        source = ET.parse(args.paired).getroot()
        window = ET.Element('Window', layout(source))
        shell = copy_into(window, source.find('VerticalLayout'))
        for index, roles in [(0, ['Control', 'Control', 'Button']), (3, ['Text', 'Button'])]:
            row = shell[0][index][0]
            if [x.tag for x in row] != roles or row[-1].get('name') != 'btn_close':
                raise ValueError('Expected two independent close rows')
        for node in shell.iter():
            if node.tag in ('RichEdit', 'Progress'):
                node.tag = 'Control'
            if node.tag in ('Button', 'Text'):
                node.set('text', 'Sample')
        args.output.with_name('paired.xml').write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')
        print(hashlib.sha256(args.paired.read_bytes()).hexdigest())
    if args.flexible:
        source = ET.parse(args.flexible).getroot()
        shell = source.find('VerticalLayout')
        if (shell is None or len(shell) != 2 or shell[0].tag != 'HorizontalLayout' or
                shell[0].get('height') != '0' or len(shell[0]) != 1 or shell[0][0].tag != 'Button' or
                shell[0][0].get('name') != 'btn_close' or source.get('layered') != 'true'):
            raise ValueError('Expected a flexible title row over one fixed body')
        frame = ET.Element('Window', layout(source))
        column = ET.SubElement(frame, shell.tag, layout(shell))
        copy_into(column, shell[0])
        # Keep only the body size. Do not instantiate a browser, load a
        # document, or bind an application command in the isolated test.
        ET.SubElement(column, 'Button', name='bodyAction', width=shell[1].attrib['width'],
                      height=shell[1].attrib['height'], text='Local action')
        args.output.with_name('flexible.xml').write_bytes(ET.tostring(frame, encoding='utf-8'))
        print(hashlib.sha256(args.flexible.read_bytes()).hexdigest())
    if args.prompt:
        source = ET.parse(args.prompt).getroot()
        frame = ET.Element('Window', layout(source))
        body = copy_into(frame, source.find('VerticalLayout'))
        if ([row.tag for row in body] != ['HorizontalLayout'] * 3 or len(body[0]) != 1 or
                body[0][0].get('visible') != 'false' or len(body[2].findall('Button')) != 2):
            raise ValueError('Expected hidden single command and two independent footer buttons')
        args.output.with_name('prompt.xml').write_text(ET.tostring(frame, encoding='unicode'), encoding='utf8')
        print(hashlib.sha256(args.prompt.read_bytes()).hexdigest())
    if args.dialogs:
        prepare_dialogs(args.dialogs, args.output)
    if args.rows:
        prepare_rows(args.rows, args.output)
    if args.forms:
        prepare_forms(args.forms, args.output)
    if args.notice:
        source = ET.parse(args.notice).getroot()
        shell = source.find('VerticalLayout')
        page = shell[0]
        if (len(shell) != 1 or len(page) != 4 or len(page[0]) != 1 or
                page[0][0].get('name') != 'btnClose' or page[-1][0].get('name') != 'btnOk'):
            raise ValueError('Expected separate notice title and footer')
        notice = ET.Element('Window', layout(source))
        container = ET.SubElement(notice, shell.tag, layout(shell))
        content = ET.SubElement(container, page.tag, layout(page))
        copy_into(content, page[0])
        for body in page[1:-1]:
            area = ET.SubElement(content, body.tag, layout(body))
            ET.SubElement(area, 'Label', text='Local sample')
        footer = copy_into(content, page[-1])
        footer[0].set('text', 'Sample action')
        args.output.with_name('notice.xml').write_text(ET.tostring(notice, encoding='unicode'), encoding='utf8')

    skin = ET.parse(args.shell).getroot()
    split = skin.find('HorizontalLayout')
    if split is None or [c.tag for c in split] != ['VerticalLayout', 'VerticalLayout']:
        raise ValueError('Expected a two-column root')
    include = split[1].find('Include')
    if include is None or Path(include.get('source', '')).name != args.page.name:
        raise ValueError('Expected the included page')
    page = ET.parse(args.page).getroot().find('VerticalLayout')
    if page is None or [c.tag for c in page] != ['VerticalLayout', 'TabLayout']:
        raise ValueError('Expected a caption followed by a tab body')
    window = ET.Element('Window', layout(skin))
    root = ET.SubElement(window, split.tag, layout(split))
    leading = ET.SubElement(root, split[0].tag, layout(split[0]))
    row = copy_into(leading, split[0][0])
    if [c.tag for c in row] != ['Label', 'Text']:
        raise ValueError('Expected an icon and title')
    row[0].set('name', 'icon')
    row[1].set('name', 'caption')
    row[1].set('text', 'Settings')
    ET.SubElement(leading, 'Button', dict(name='navigation', text='Options', height='32'))
    trailing = ET.SubElement(root, split[1].tag, layout(split[1]))
    content = ET.SubElement(trailing, page.tag, layout(page))
    copy_into(content, page[0])
    tabs = ET.SubElement(content, page[1].tag, layout(page[1]))
    ET.SubElement(tabs, 'Edit', dict(name='editor', text='preserve'))
    ET.SubElement(tabs, 'Button', dict(name='details', text='Details'))
    args.output.write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')


if __name__ == '__main__':
    main()
