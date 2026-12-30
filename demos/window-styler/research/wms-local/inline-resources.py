"""Build only the private test target, never a distributable skin."""
from hashlib import sha256
from pathlib import Path
import os
import re
import sys
from xml.etree import ElementTree as ET
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from wms_prepare import activation_callback, attr, discover_views, primary_view, set_attr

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


from collections import Counter
from tempfile import TemporaryDirectory
from subprocess import run
with TemporaryDirectory() as td:
    binary = Path(td) / 'WmsInline.exe'
    output = Path(td) / 'local.wmz'
    compiler = Path(os.environ['windir']) / 'Microsoft.NET/Framework/v4.0.30319/csc.exe'
    run([compiler, '/nologo', '/optimize+', '/r:System.IO.Compression.dll', '/r:System.Xml.Linq.dll',
         '/r:System.Drawing.dll', '/out:'+str(binary), Path(__file__).resolve().parents[2]/'wms-inline.cs'], check=True)
    run([binary, archive, digest, output], check=True)
    with ZipFile(output) as z:
        compiled = {i.filename:z.read(i) for i in z.infolist()}
assert compiled['netgen.js'] == files['netgen.js']
for fname in ('eq_colormap.bmp','player_map.bmp'):
    compiled['original_'+fname]=files[fname]
files = compiled
markup = files.pop('netgen.wms')
assert discover_views(markup,files) == (views,owner,toggles)
doc = ET.fromstring(markup)
for old,v in zip(original,doc):
    def actions(node):
        return Counter(attr(k,'onClick') for k in node.iter() if attr(k,'onClick'))
    assert old.attrib == {k:val for k,val in v.attrib.items() if k.lower() not in ('onfocus','onblur')}
    assert actions(old) == actions(v)
    name = attr(v,'id')
    group, = (e for e in v.iter() if attr(e,'mappingImage').startswith('wcTitle'))
    group_id = attr(group,'id')
    assert group_id and all(group_id+'.image=' in attr(v,k) for k in ('onFocus','onBlur'))
    set_attr(group[0],'id','wcProbeClose')
    parameters = 'view,'+group_id+',wcProbeClose,'+activation_callback(v)
    start = attr(v,'onLoad')+';'
    end = 'observer.close();'
    if name == owner:
        set_attr(group[1],'id','wcProbeMin')
        parameters += ',wcProbeMin,function(){}'
        start += 'observer.watch(VolumeSlider);'
        set_attr(group[1],'onClick',attr(group[1],'onClick')+'observer.minimize();')
    else:
        end = "observer.toggled('%s',theme.loadPreference('%s'));observer.save();" % (name,name)+end
    set_attr(group[0],'onClick',attr(group[0],'onClick')+end)
    set_attr(v,'onLoad',start+'observer.loaded('+parameters+');')
prepared = ET.tostring(doc, encoding='utf-16', xml_declaration=False)
for name in views:
    files[name+'.wms'] = primary_view(prepared,name)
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
