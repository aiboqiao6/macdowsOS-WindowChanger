"""Build a test-only include from the installed, previously reviewed WMS close subview."""
from hashlib import sha256
from pathlib import Path
import json
import os
import sys
from xml.etree import ElementTree as ET
from zipfile import ZipFile

# Only the local, pinned Microsoft sample is accepted. Never import the
# theme's script file, root, startup code, media library or other views.
digest = '0e10d7ac1125c0385a01fcaa7fd010cda420f004a80cc8f4ae06a8afcee371a3'
archive = Path(os.environ['ProgramFiles(x86)']) / 'Windows Media Player/Skins/Revert.wmz'
if sha256(archive.read_bytes()).hexdigest() != digest:
    raise ValueError('Unreviewed playlist resource')
target = Path(sys.argv[1])
source = {'sha256': digest, 'assets': {}}
with ZipFile(archive) as z:
    playlist, = ET.fromstring(z.read('netgen.wms')).findall("./VIEW[@ID='vwPL']")
    part, = [p for p in playlist.findall('SUBVIEW') if p.find('BUTTONGROUP') is not None]
    group, = part
    button, = group
    action = button.get('onClick')
    if (button.tag != 'BUTTONELEMENT' or button.get('mappingColor') != '#DE5C2F' or
            action != "theme.savePreference( 'vwPL', 'false' ); view.close();"):
        raise ValueError('Unexpected command')
    source['commandSha256'] = sha256(action.encode()).hexdigest()
    # Local IDs expose the component references to the host onLoad handler.
    # Both the retained key and the lamp use the same instrumented handler.
    for e, name in zip((part, group, button), ('part', 'commands', 'originalKey')):
        e.set('id', name)
    button.set('onClick', 'closeCurrent();')
    body = ET.tostring(part, encoding='unicode')
    result = ['constexpr char playlistPart[] = R"XML(' + body + ')XML";',
              'static bool writePlaylistArt(const fs::path &folder) {']
    for item in ('mappingImage', 'image', 'downImage', 'hoverImage'):
        name = group.get(item)
        data = z.read(name)
        if not data.startswith(b'BM') or Path(name).name != name:
            raise ValueError('Unexpected artwork')
        source['assets'][name] = sha256(data).hexdigest()
        result += ['  {', '    const unsigned char pixels[] = {',
                   *['      ' + ','.join(str(v) for v in data[i:i+24]) + ',' for i in range(0,len(data),24)],
                   '    };', '    std::ofstream out(folder / L"' + name + '", std::ios::binary);',
                   '    out.write(reinterpret_cast<const char *>(pixels), sizeof pixels);',
                   '    out.close();', '    if (!out) return false;', '  }']
    result += ['  return true;', '}']
target.write_text('\n'.join(result)+'\n', encoding='ascii')
target.with_suffix('.json').write_text(json.dumps(source, indent=2)+'\n', encoding='ascii')
