"""Read two user-supplied original DuiLib title fragments. No product edits."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

parser = argparse.ArgumentParser()
parser.add_argument('output', type=Path)
parser.add_argument('main', type=Path)
parser.add_argument('dialog', type=Path)
parser.add_argument('--close-slot', type=Path, help='Optional vertical close-only dialog skin')
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
for name, file in [('main', args.main), ('dialog', args.dialog)]:
    root = ET.parse(file).getroot()
    row = root.find('HorizontalLayout') if name == 'main' else root.find('VerticalLayout/HorizontalLayout')
    if row is None or row.get('height') is None:
        raise ValueError(f'Expected full-width horizontal title in {file}')
    # No application assets or language catalog are required for layout.
    for element in row.iter():
        for key in list(element.attrib):
            if key.lower().endswith('image') or key.lower() in ('font', 'tooltipid', 'textid'):
                del element.attrib[key]
    window = ET.Element('Window')
    column = ET.SubElement(window, 'VerticalLayout')
    column.append(row)
    ET.SubElement(column, 'Edit', {'name':'editor', 'text':'preserve'})
    (args.output / (name+'.xml')).write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')

if args.close_slot:
    root = ET.parse(args.close_slot).getroot()
    outer = root.find('VerticalLayout')
    page = outer.find('VerticalLayout')
    slot = page.find('VerticalLayout')
    if slot is None or len(slot) != 1 or slot[0].tag != 'Button':
        raise ValueError('Expected a dedicated close-only title slot')
    window = ET.Element('Window', {key: root.attrib[key] for key in ('size', 'caption')})
    skin = ET.SubElement(window, outer.tag, {k:v for k,v in outer.attrib.items() if not k.endswith('image')})
    body = ET.SubElement(skin, page.tag, page.attrib)
    body.append(slot)
    for key in list(slot[0].attrib):
        if key.lower().endswith('image'):
            del slot[0].attrib[key]
    ET.SubElement(body, 'Edit', {'name':'editor', 'text':'preserve'})
    (args.output / 'slot.xml').write_text(ET.tostring(window, encoding='unicode'), encoding='utf8')
