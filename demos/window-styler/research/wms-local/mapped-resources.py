"""Use only the reviewed local BMPs and command map in a test ActiveX site.
No installed script, media, plug-in, application or skin is executed.
"""
from hashlib import sha256
from pathlib import Path
from xml.etree import ElementTree as ET
from zipfile import ZipFile
import json
import os
import sys

archive = Path(os.environ['ProgramFiles(x86)']) / 'Windows Media Player/Skins/Revert.wmz'
digest = '0e10d7ac1125c0385a01fcaa7fd010cda420f004a80cc8f4ae06a8afcee371a3'
if sha256(archive.read_bytes()).hexdigest() != digest:
    raise ValueError('Unreviewed skin')
target = Path(sys.argv[1])
result = ['static bool writeSharedSkin(const fs::path &folder, bool mainView) {']
proof = {'source': digest, 'views': []}
with ZipFile(archive) as z:
    views = ET.fromstring(z.read('netgen.wms')).findall('VIEW')
    for index, (name, n) in enumerate([('vwPlayer', 14), ('vwEQ', 3)]):
        view, = [e for e in views if (e.get('id') or e.get('ID')) == name]
        group = view.find('BUTTONGROUP')
        assert len(group) == n and view.get('titleBar') == 'false'
        info = {'view': name, 'count': n, 'files': {}, 'commands': {}}
        proof['views'].append(info)
        args = 'stage,commands,oldClose,closeCurrent'
        if not index:
            args += ',oldMin,minCurrent'
        # Use a fixed site callback for each role and retain all declared hit colors.
        skin = ET.Element('THEME', author='Local')
        v = ET.SubElement(skin, 'VIEW', id='stage', width=view.get('width'), height=view.get('height'),
                          titleBar='false', backgroundImage=view.get('backgroundImage'),
                          scriptFile='sample.js', onLoad='observer.loaded(' + args + ');')
        buttons = ET.SubElement(v, 'BUTTONGROUP', id='commands', **group.attrib)
        for i, item in enumerate(group):
            color = item.get('mappingColor') or item.get('mappingcolor')
            click = item.get('onClick', '')
            attr = {'mappingColor': color, 'id': 'command'+str(i), 'accName': 'Business'+str(i)}
            if color == '#DE5C2F':
                assert click == ("theme.savePreference( 'vwEQ', 'false' ); view.close();" if index else "view.close();")
                attr.update(id='oldClose', accName='SampleClose', onClick='closeCurrent();')
                info['commands']['close'] = i
            elif color == '#13920D':
                assert click == 'view.minimize();'
                attr.update(id='oldMin', accName='SampleMin', onClick='minCurrent();')
                info['commands']['minimize'] = i
            elif item.tag == 'BUTTONELEMENT':
                attr['onClick'] = 'observer.business();'
            ET.SubElement(buttons, item.tag, **attr)
        result += ['    if (' + ('!' if index else '') + 'mainView) {',
                   '        std::ofstream xml(folder / L"sample.wms");',
                   '        xml << R"XML(' + ET.tostring(skin, encoding='unicode') + ')XML";',
                   '        xml.close(); if (!xml) return false;']
        files = [v.get('backgroundImage')] + [s for s in group.attrib.values() if s.endswith('.bmp')]
        for path in sorted(set(files)):
            raw = z.read(path)
            assert Path(path).name == path and raw.startswith(b'BM')
            info['files'][path] = sha256(raw).hexdigest()
            result += ['        { static const unsigned char bmp[] = {',
                       *['           ' + ','.join(map(str,raw[i:i+32])) + ',' for i in range(0,len(raw),32)],
                       '        }; std::ofstream out(folder / L"' + path + '", std::ios::binary);',
                       '        out.write(reinterpret_cast<const char *>(bmp), sizeof bmp);',
                       '        out.close(); if (!out) return false; }']
        result.append('    }')
result += ['    return true;', '}']
target.write_text('\n'.join(result)+'\n', encoding='ascii')
target.with_suffix('.json').write_text(json.dumps(proof, indent=2)+'\n', encoding='ascii')
