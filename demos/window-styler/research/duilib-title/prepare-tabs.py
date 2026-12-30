"""Combine a captioned root tab host with two page layouts for the isolated fixture."""
import argparse
from pathlib import Path
import runpy
import xml.etree.ElementTree as ET

helpers = runpy.run_path(str(Path(__file__).with_name('prepare-dialog.py')))
parser = argparse.ArgumentParser()
parser.add_argument('root', type=Path)
parser.add_argument('pages', type=Path, nargs=2)
parser.add_argument('output', type=Path)
args = parser.parse_args()
root = ET.parse(args.root).getroot()
tabs = root.find('TabLayout')
if tabs is None or len(tabs) or root.tag != 'Window' or not root.get('caption'):
    raise ValueError('Expected a root tab container with a caption')
window = ET.Element('Window', {key: root.attrib[key] for key in ('size', 'caption')})
target = ET.SubElement(window, tabs.tag, helpers['layout'](tabs))
command = None
for i, source in enumerate(args.pages):
    skin = ET.parse(source).getroot().find('VerticalLayout')
    if skin is None or len(skin) != 1 or skin[0].tag != 'VerticalLayout':
        raise ValueError('Expected a single content column')
    row = skin[0][0]
    if row.tag != 'HorizontalLayout' or [n.tag for n in row] != ['Button', 'Control', 'Button']:
        raise ValueError('Expected one independent action, spacer and close candidate')
    if not row[2].get('name') or (command and command != row[2].get('name')):
        raise ValueError('Expected same-named trailing buttons')
    command = row[2].get('name')
    frame = ET.SubElement(target, skin.tag, helpers['layout'](skin))
    content = ET.SubElement(frame, skin[0].tag, helpers['layout'](skin[0]))
    helpers['add'](content, row)
    ET.SubElement(content, 'Edit', name=f'editor{i}', text=f'page{i}')
args.output.write_text(ET.tostring(window, encoding='unicode'), encoding='utf-8')
print(command)
