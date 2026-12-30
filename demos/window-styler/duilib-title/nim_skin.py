"""Build a NIM skin ZIP with native buttons at the start of the title row."""
import argparse
import io
from pathlib import Path, PurePosixPath
from xml.etree import ElementTree as ET
from xml.parsers import expat
import zipfile
from skin_lights import COLORS, DISABLED, png, svg as vector
from nim_prepare import parse_skin


def native_skin(source, *, svg):
    roles, positions, ends = parse_skin(source)
    row, = (n for n, tag in roles.items() if tag == 'CaptionHBox')
    if int(row.get('height')) < 20:
        raise ValueError("Caption too short for the native buttons")
    files = {}

    def graphic(color, state=''):
        suffix = '-' + state if state else ''
        name = 'windowchanger-' + color[-6:].lower() + suffix + ('.svg' if svg else '.png')
        if name not in files:
            files[name] = vector(color, state) if svg else png(color, state, size=40, radius=12)
        return name

    def button(node):
        allowed = {'name', 'class', 'margin', 'width', 'height', 'valign', 'visible', 'enabled',
                   'mouse', 'keyboard', 'tooltip', 'tooltipid', 'cursor', 'cursortype',
                   'borderround', 'fadehot', 'forenormalimage'}
        if set(node.attrib) - allowed:
            raise ValueError('Unexpected caption button attributes')
        attrs = {k: v for k, v in node.items() if k not in ('class', 'margin', 'borderround', 'forenormalimage')}
        color = COLORS[node.get('name')]
        attrs.update(width='20', height='20', valign='center', normalimage=graphic(color),
                     hotimage=graphic(color, 'hot'), pushedimage=graphic(color, 'pushed'),
                     disabledimage=graphic(DISABLED), fadehot='false')
        return ET.Element('Button', attrs)

    commands = [row[-1]]
    lights = [button(row[-1])]
    lights[0].set('margin', '8,0,0,0')
    if len(row) == 7:
        minimize, slot = row[4], row[5]
        if set(slot.attrib) - {'width', 'height', 'margin', 'valign', 'visible', 'enabled', 'mouse', 'mousechild'}:
            raise ValueError('Unexpected zoom slot attributes')
        group = ET.Element('Box', dict(slot.attrib))
        group.attrib.pop('margin', None)
        group.attrib.update(width='20', height='20', valign='center')
        group.extend(button(child) for child in slot)
        lights.extend([button(minimize), group])
        commands.extend([slot, minimize])

    # Splice in reverse document order. No hit targets remain after the business controls.
    data = bytearray(source)
    for node in commands:
        del data[positions[node][0]-1:ends[node]]
    start = positions[row[0]][0] - 1
    data[start:start] = b''.join(ET.tostring(n, encoding='utf-8') for n in lights)
    ET.fromstring(data)
    return bytes(data), files


def native_zip(data, member):
    if not data.startswith(b'PK\x03\x04'):
        raise ValueError('Expected standalone ZIP data')
    path = PurePosixPath(member)
    if path.is_absolute() or '..' in path.parts or str(path) != member or '\\' in member:
        raise ValueError('Expected a relative XML entry')
    output = io.BytesIO()
    with zipfile.ZipFile(io.BytesIO(data)) as src:
        names = {name.casefold() for name in src.namelist()}
        if len(names) != len(src.infolist()) or member not in src.namelist():
            raise ValueError('Missing or ambiguous skin entry')
        xml, assets = native_skin(src.read(member), svg=any(n.endswith('.svg') for n in names))
        with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED) as dst:
            dst.comment = src.comment
            for entry in src.infolist():
                dst.writestr(entry, xml if entry.filename == member else src.read(entry))
            for name, content in assets.items():
                target = str(path.with_name(name))
                if target.casefold() in names:
                    raise ValueError('Lamp resource already exists')
                dst.writestr(target, content)
    return output.getvalue()


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('source', type=Path)
    cli.add_argument('member')
    cli.add_argument('output', type=Path)
    args = cli.parse_args()
    try:
        pack = native_zip(args.source.read_bytes(), args.member)
        with args.output.open('xb') as stream:
            stream.write(pack)
    except (ValueError, OSError, ET.ParseError, expat.ExpatError, zipfile.BadZipFile) as error:
        cli.error(str(error))
