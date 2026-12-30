"""Verify native skin output against the inventoried NIM layout families without running the hosts."""
from hashlib import sha256
import io
import json
from pathlib import Path
import sys
import zipfile
from xml.etree import ElementTree as ET
from PIL import Image

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[1] / 'duilib-title'))
from nim_skin import native_zip
from nim_prepare import prepare

import os
kit = Path(os.environ.get('NIM_TEST_KIT', here.parents[1] / 'out/nim-ui-kit'))
families = json.loads((kit / 'structure-styles.json').read_text('utf-8-sig'))['matched']
contracts = json.loads((kit / 'installed-contracts.json').read_text('utf-8-sig'))
for family in families:
    path = next(Path(c['path']) for c in contracts if c['sha256'].lower() == family['sha256']
                and Path(c['path']).is_file())
    payload = path.read_bytes()
    assert sha256(payload).hexdigest() == family['sha256']
    end = payload.rindex(b'PK\x05\x06')
    limit = end + 22 + int.from_bytes(payload[end+20:end+22], 'little')
    original = zipfile.ZipFile(io.BytesIO(payload[:limit]))
    pack = payload[min(i.header_offset for i in original.infolist()):limit]
    candidate, = family['candidates']
    member = candidate['resource']
    xml = original.read(member)
    assert sha256(xml).hexdigest() == candidate['xmlSha256']
    assert b'CaptionHBox' in prepare(xml)
    data = native_zip(pack, member)
    result = zipfile.ZipFile(io.BytesIO(data))
    assert result.testzip() is None
    assert all(result.read(n) == original.read(n) for n in original.namelist() if n != member)
    shared = candidate['template'] == 'shared-zoom-slot'
    if not shared and len(sys.argv) == 3 and sys.argv[1] == '--fixture':
        import shutil
        dest = Path(sys.argv[2])
        for sub in ('lang', 'theme'):
            shutil.copytree(here / sub, dest / sub, dirs_exist_ok=True)
        theme = dest / 'theme'
        root = ET.fromstring(result.read(member))
        root.find('VBox')[1:] = [ET.Element('Button', name='body', text='Content')]
        ET.ElementTree(root).write(theme / 'native.xml', encoding='utf-8')
        prefix = member.rsplit('/', 1)[0] + '/'
        for name in result.namelist():
            if name == prefix + 'bk_image.png' or name.startswith(prefix + 'windowchanger-'):
                (theme / Path(name).name).write_bytes(result.read(name))
        colors = ET.parse(theme / 'global.xml')
        ET.SubElement(colors.getroot(), 'TextColor', name='white', value='#ffffffff')
        colors.write(theme / 'global.xml', encoding='utf-8')
    row_path = 'Box/Box/VBox/HBox' if shared else 'VBox/HBox'
    old, new = (ET.fromstring(b).find(row_path) for b in (xml, result.read(member)))
    count = 3 if shared else 1
    assert [ET.tostring(c).rstrip() for c in old[:-count]] == [ET.tostring(c).rstrip() for c in new[count:]]
    buttons = [b for item in new[:count] for b in item.iter('Button')]
    assert [b.get('name') for b in buttons] == ['closebtn','minbtn','maxbtn','restorebtn'][:4 if shared else 1]
    if shared:
        assert buttons[3].get('visible') == 'false'
    for b in buttons:
        for attr in ['normalimage', 'hotimage', 'pushedimage', 'disabledimage']:
            name = b.get(attr)
            if attr == 'disabledimage':
                assert '969696' in name
            assert b.get('width') == b.get('height') == '20'
            icon = result.read(member.rsplit('/',1)[0] + '/' + name)
            if name.endswith('.png'):
                image = Image.open(io.BytesIO(icon))
                assert image.size == (40, 40) and image.getbbox() == (8, 8, 32, 32)
                if attr in ('hotimage', 'pushedimage'):
                    assert image.getpixel((20, 20)) == (76, 63, 49, 255)
                    assert icon != result.read(member.rsplit('/',1)[0] + '/' + b.get('normalimage'))
                else:
                    assert image.getpixel((20, 20)) == (*bytes.fromhex(name[-10:-4]), 255)
            else:
                group = ET.fromstring(icon)[0]
                assert group[0].get('r') == '6'
                assert (len(group) == 2) == (attr in ('hotimage', 'pushedimage'))
    try:
        native_zip(data, member)
    except ValueError:
        pass
    else:
        raise AssertionError('duplicate group accepted')
    print(candidate['template'], 'preserved',len(original.namelist())-1,'other files, commands',len(buttons),
          'art',buttons[0].get('normalimage'),'xml',sha256(result.read(member)).hexdigest())

