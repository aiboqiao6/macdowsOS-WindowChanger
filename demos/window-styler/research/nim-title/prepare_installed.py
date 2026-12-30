"""Build isolated NIM layout samples from the two previously inventoried skins."""
import hashlib
import io
import json
from pathlib import Path
import shutil
import sys
import xml.etree.ElementTree as ET
import zipfile

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[1] / 'duilib-title'))
from nim_prepare import prepare

kit = here.parents[1] / 'out/nim-ui-kit'
report = json.loads((kit / 'structure-styles.json').read_text('utf-8-sig'))
contracts = json.loads((kit / 'installed-contracts.json').read_text('utf-8-sig'))
dest = Path(sys.argv[1])
for sub in ('lang', 'theme'):
    shutil.copytree(here / sub, dest / sub, dirs_exist_ok=True)

tested = skipped = 0
for group in report['matched']:
    path = next(Path(c['path']) for c in contracts if c['sha256'].lower() == group['sha256']
                and Path(c['path']).is_file())
    data = path.read_bytes()
    assert hashlib.sha256(data).hexdigest() == group['sha256']
    end = data.rindex(b'PK\x05\x06')
    limit = end + 22 + int.from_bytes(data[end+20:end+22], 'little')
    archive = zipfile.ZipFile(io.BytesIO(data[:limit]))
    candidate, = group['candidates']
    for entry in archive.namelist():
        if not entry.lower().endswith('.xml'):
            continue
        source = archive.read(entry)
        if entry != candidate['resource']:
            try:
                prepare(source)
            except ValueError:
                skipped += 1
                continue
            raise AssertionError(entry)
        assert hashlib.sha256(source).hexdigest() == candidate['xmlSha256']
        marked = prepare(source)
        recovered = marked
        for new, old in [(b'CaptionHBox', b'HBox'), (b'CaptionZoomSlot', b'Box'), (b'CaptionCommand', b'Button')]:
            recovered = recovered.replace(new, old)
        assert recovered == source
        root = ET.fromstring(marked)
        shared = candidate['template'] == 'shared-zoom-slot'
        column = root.find('Box/Box/VBox' if shared else 'VBox')
        row = column[0]
        assert row.tag == 'CaptionHBox' and len(list(row.iter('CaptionCommand'))) == (4 if shared else 1)
        # Keep the original layout and size rules, omit media and business data.
        column[1:] = [ET.Element('Button', name='body', text='Content')]
        assert not row.get('name')
        row[2 if shared else 0].set('name', 'space')
        if shared:
            classes = {el.get('name'): el for el in ET.fromstring(archive.read('themes/global.xml')).iter('Class')}
            row[0].set('text', 'Title')
            row[1].set('text', 'Status')
            row[3][1].set('text', 'Details')
            row[3][2].set('name', 'action')
            row[3][2].set('text', 'Recover')
            for node in row.iter():
                if 'class' in node.attrib:
                    for k, v in classes[node.get('class')].items():
                        if k in ('width', 'height', 'padding', 'bordersize', 'textpadding'):
                            node.attrib.setdefault(k, v)
        for node in root.iter():
            for k in list(node.attrib):
                if k.endswith(('color', 'image')) or k in ('class', 'textid'):
                    del node.attrib[k]
        label = 'main' if shared else 'child'
        ET.ElementTree(root).write(dest / 'theme' / (label + '.xml'), encoding='utf-8')
        print(label, candidate['template'], 'reversible markup, commands', len(list(row.iter('CaptionCommand'))))
        tested += 1
assert tested == 2 and skipped == sum(g['xml'] for g in report['matched']) - tested
print('matched', tested, 'untouched', skipped)
