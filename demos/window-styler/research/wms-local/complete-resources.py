"""Build only the private test target, never a distributable skin."""
from hashlib import sha256
from pathlib import Path
import os
import re
import sys
from xml.etree import ElementTree as ET
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from wms_prepare import attr, bind_toggle, discover_views, prepare, primary_view, set_attr

archive = Path(os.environ['ProgramFiles(x86)']) / 'Windows Media Player/Skins/Revert.wmz'
digest = '0e10d7ac1125c0385a01fcaa7fd010cda420f004a80cc8f4ae06a8afcee371a3'
if sha256(archive.read_bytes()).hexdigest() != digest:
    raise ValueError('Only the reviewed local theme may run in this fixture')
with ZipFile(archive) as z:
    files = {item.filename: z.read(item) for item in z.infolist()}
source = files.pop('netgen.wms')
original = ET.fromstring(source)
views, owner, toggles = discover_views(source, files)
assert owner == 'vwPlayer' and len(views) == 3 and len(toggles) == 2


def fixture(primary):
    prepared = source
    for name in views:
        prepared = prepare(prepared, name, 'observer', notify_close=name == primary and name != owner)
    doc = ET.fromstring(prepared)
    assert len(doc) == len(original) == 3
    assert len(list(doc.iter())) == len(list(original.iter()))
    for old, new in zip(original.iter(), doc.iter()):
        assert old.tag == new.tag
        for key, value in old.items():
            if old.tag == 'VIEW' and key.lower() == 'onload':
                assert new.get(key).startswith(value)
            elif key.lower() == 'onclick' and 'observer.closed(' in new.get(key):
                assert new.get(key).startswith(value + ';observer.closed(')
            else:
                assert new.get(key) == value

    # In the fixture only, record completion of the actual commands and expose
    # the existing volume panel to the test. Do not replace any business code.
    main = doc[0]
    start = attr(main, 'onLoad')
    for command in ('close', 'minimize'):
        action = 'view.' + command + '();'
        notify = action + 'observer.' + command + '();'
        assert start.count(action) == 1
        start = start.replace(action, notify)
        key, = (node for node in main.iter() if attr(node, 'onClick') == action)
        set_attr(key, 'onClick', notify)
    set_attr(main, 'onLoad', start + 'observer.watch(VolumeSlider);')
    if primary == owner:
        # Simulate two persisted views before the original load script runs.
        set_attr(main, 'onLoad', "theme.savePreference('vwEQ','true');theme.savePreference('vwPL','true');" +
                 attr(main, 'onLoad'))
        data = ET.tostring(doc, encoding='utf-16')
        for key, target in toggles:
            data = bind_toggle(data, primary, 'observer', key, target, restore_owned=True)
        doc = ET.fromstring(data)
    for child in doc[1:]:
        name = attr(child, 'id')
        if name != primary:
            assert 'observer.closed(' not in ET.tostring(child, encoding='unicode')
            continue
        start = attr(child, 'onLoad')
        assert start.count('view.close();') == 1
        observe = "observer.toggled('%s',theme.loadPreference('%s'));observer.save();view.close();" % (name, name)
        set_attr(child, 'onLoad', start.replace('view.close();', observe))
        key, = (k for k in child.iter() if 'observer.closed(' in attr(k, 'onClick'))
        set_attr(key, 'onClick', attr(key, 'onClick').replace('view.close();', observe))
    prepared = ET.tostring(doc, encoding='utf-16', xml_declaration=False)
    return prepared, doc


for name in views:
    prepared, doc = fixture(name)
    data = primary_view(prepared, name)
    tree = ET.fromstring(data)
    assert attr(tree[0], 'id') == name and sorted(map(ET.tostring, tree)) == sorted(map(ET.tostring, doc))
    files[name + '.wms'] = data
lines = ['static bool writeSharedSkin(const fs::path &folder, bool) {']
for name, data in files.items():
    assert re.fullmatch(r'[A-Za-z0-9_]+\.(?:bmp|wms|js)', name)
    lines += ['    { static const unsigned char bytes[] = {',
              *['        ' + ','.join(map(str, data[i:i+32])) + ',' for i in range(0, len(data), 32)],
              '    }; std::ofstream file(folder / L"' + name + '", std::ios::binary);',
              '    file.write(reinterpret_cast<const char *>(bytes), sizeof bytes);',
              '    file.close(); if (!file) return false; }']
lines += ['    return true;', '}']
Path(sys.argv[1]).write_text('\n'.join(lines)+'\n', encoding='ascii')
print('source', digest, 'views', len(doc), 'elements', len(list(doc.iter())),
      'assets', len(files), 'unchanged JS', sha256(files['netgen.js']).hexdigest())
