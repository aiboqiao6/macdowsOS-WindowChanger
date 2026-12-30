"""Prepare a separate Windows SDK Ribbon resource. No installed files are edited."""
import argparse
from pathlib import Path
import re
from xml.etree import ElementTree as ET

NS = 'http://schemas.microsoft.com/windows/2009/Ribbon'
PREFIX = 'WindowChangerRibbon'
LIGHTS = ('Close', 'Minimize', 'MaximizeRestore')
LABELS = ('Close window', 'Minimize window', 'Maximize or restore window')


def tag(name):
    return '{' + NS + '}' + name


def single(parent, name, optional=False):
    matches = parent.findall(tag(name))
    if not matches and optional:
        return None
    if len(matches) != 1:
        raise ValueError('Expected exactly one ' + name)
    return matches[0]


def prepare(data, labels=LABELS, help_label='Context help'):
    if len(labels) != 3 or any(not label.strip() for label in labels):
        raise ValueError('Expected three accessible labels')
    if not help_label.strip():
        raise ValueError('Expected an accessible context help label')
    # Do not flatten custom preprocessing directives or include fragments.
    parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=True, insert_pis=True))
    root = ET.fromstring(data, parser=parser)
    if root.tag != tag('Application') or any(
            node.tag is ET.ProcessingInstruction or
            (isinstance(node.tag, str) and not node.tag.startswith('{' + NS + '}'))
            for node in root.iter()):
        raise ValueError('Expected a complete SDK Ribbon application')
    commands = single(root, 'Application.Commands')
    ribbon = single(single(root, 'Application.Views'), 'Ribbon')
    used, names = set(), {}
    for cmd in commands.findall(tag('Command')):
        name = cmd.get('Name', '')
        if not name or name.casefold().startswith(PREFIX.casefold()) or name.casefold() in names:
            raise ValueError('Missing, conflicting or already prepared command name: ' + name)
        names[name.casefold()] = cmd
        if 'Id' in cmd.attrib:
            raw = cmd.get('Id').strip()
            number = int(raw, 16 if raw.lower().startswith('0x') else 10)
            if number in used:
                raise ValueError('Duplicate command id')
            used.add(number)
    # Keep resource IDs (60000+) and the usual low automatic range free.
    first = next((i for i in range(59996, 0, -1)
                  if used.isdisjoint(range(i, i + 4))), None)
    if not first:
        raise ValueError('No free command block')
    # Preserve the previous three IDs and the generated toolbar ID so that
    # previously saved business settings still refer to the same commands.
    help_id = next((i for i in range(59999, 0, -1)
                    if i not in used and i not in range(first, first + 4)), None)
    if not help_id:
        raise ValueError('No free context help command')
    section = single(ribbon, 'Ribbon.QuickAccessToolbar', True)
    if section is None:
        section = ET.Element(tag('Ribbon.QuickAccessToolbar'))
        # ApplicationMenu precedes QuickAccessToolbar in Ribbon markup.
        index = next((i for i, child in enumerate(ribbon) if child.tag in (
            tag('Ribbon.Tabs'), tag('Ribbon.ContextualTabs'), tag('Ribbon.HelpButton'))), len(ribbon))
        ribbon.insert(index, section)
        toolbar = ET.SubElement(section, tag('QuickAccessToolbar'))
    else:
        toolbar = single(section, 'QuickAccessToolbar')
    tools = toolbar.get('CommandName')
    generated = 'false' if tools else 'true'
    if not tools:
        tools = PREFIX + 'Tools'
        toolbar.set('CommandName', tools)
        ET.SubElement(commands, tag('Command'), Name=tools, Id=str(first + 3))
    elif (not re.fullmatch('[A-Za-z_][A-Za-z0-9_]*', tools)
          or tools.casefold() not in names or names[tools.casefold()].get('Name') != tools):
        raise ValueError('Expected a declared toolbar command with a C identifier')
    defaults = single(toolbar, 'QuickAccessToolbar.ApplicationDefaults', True)
    if defaults is None:
        defaults = ET.Element(tag('QuickAccessToolbar.ApplicationDefaults'))
        toolbar.insert(0, defaults)
    for i, (suffix, label) in enumerate(zip((*LIGHTS, 'ContextHelp'), (*labels, help_label))):
        name = PREFIX + suffix
        command_id = first + i if i < 3 else help_id
        ET.SubElement(commands, tag('Command'), Name=name, Id=str(command_id), LabelTitle=label)
        defaults.insert(i, ET.Element(tag('Button'), {
            'CommandName': name, 'ApplicationDefaults.IsChecked': 'false'}))
    ET.register_namespace('', NS)
    # Include after the UICC header. Use its original command symbols,
    # including generated IDs, instead of guessing the toolbar ID.
    header = f"""#pragma once
static_assert({PREFIX}Minimize == {PREFIX}Close + 1 &&
              {PREFIX}MaximizeRestore == {PREFIX}Close + 2, "Ribbon command order");
using WindowChangerRibbonSession = styler::windows_ribbon::Session<{tools}, {PREFIX}Close, {generated}, {PREFIX}ContextHelp>;
"""
    return ET.tostring(root, encoding='utf-8', xml_declaration=True), header.encode('ascii')


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('source', type=Path)
    args.add_argument('output', type=Path, help='Generated .xml (also writes .session.h)')
    args.add_argument('--labels', nargs=3, default=LABELS, metavar=('CLOSE', 'MINIMIZE', 'ZOOM'))
    args.add_argument('--help-label', default='Context help')
    opt = args.parse_args()
    src, dst = opt.source.resolve(), opt.output.resolve()
    header = dst.with_suffix('.session.h')
    if dst.suffix.lower() != '.xml' or src in (dst, header) or any(
            path.exists() and path.samefile(src) for path in (dst, header)):
        args.error('Use a separate XML output and companion header')
    xml, text = prepare(src.read_bytes(), opt.labels, opt.help_label)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(xml)
    header.write_bytes(text)
    print(dst, header)


if __name__ == '__main__':
    main()
