"""Group original Windows dialog templates by frame and child classes, without running the programs."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import runpy
import struct

resources = runpy.run_path(str(Path(__file__).with_name('read-title-resources.py')))
BUILTINS = {128: 'button', 129: 'edit', 130: 'static', 131: 'listbox', 132: 'scrollbar', 133: 'combobox'}
TITLE = re.compile(r'titlebar|captionbar|windowbuttons|captionbuttons|titlepane|windowcontrols|customcaption')
CONTAINER = re.compile(r'directui|xaml|duilib|windowless|wpf|webview|qtwidget|chromium|netui|bcgp|ribbon')


def describe(data, *, controls=None):
    # DLGTEMPLATE and DLGTEMPLATEEX use different font and creation-data lengths.
    extended, style, ex, count, offset = resources['dialog_header'](data, len(data))

    def word():
        nonlocal offset
        value, = struct.unpack_from('<H', data, offset)
        offset += 2
        return value

    def field(keep=False):
        start = offset
        value = word()
        if value == 0xffff:
            ordinal = word()
            return BUILTINS.get(ordinal, '#' + str(ordinal)) if keep else None
        while value:
            value = word()
        # Discard all captions, menu names and typefaces.
        if keep:
            return data[start:offset-2].decode('utf-16le').casefold()

    field()
    host = field(True) or '#32770'
    field()
    if style & 0x40:
        offset += 6 if extended else 2
        field()
    children = Counter()
    owner_drawn = 0
    for _ in range(count):
        offset = (offset + 3) & ~3
        header = offset
        flags, = struct.unpack_from('<I', data, offset + (8 if extended else 0))
        offset += 24 if extended else 18
        kind = field(True)
        if not kind:
            raise ValueError('missing dialog child class')
        children[kind] += 1
        if controls is not None:
            ident, = struct.unpack_from('<I' if extended else '<H', data, header + (20 if extended else 16))
            controls.append((ident, kind, flags))
        if kind == 'button' and flags & 15 == 11:
            owner_drawn += 1
        field()
        size = word()
        if size:
            if not extended and size < 2:
                raise ValueError('invalid creation data')
            offset += size if extended else size - 2
            if offset > len(data):
                raise ValueError('truncated creation data')
    caption = resources['dialog_kind'](data)
    if len(data) - offset > 3:
        raise ValueError('unparsed template suffix')
    return dict(frame=caption, host=host, tool=bool(ex & 0x80), help=bool(ex & 0x400),
                mirror=bool(ex & 0x400000), children=dict(sorted(children.items())), ownerDrawButtons=owner_drawn,
                titleClassHints=sorted(x for x in [host, *children] if TITLE.search(x)),
                containerHints=sorted(x for x in [host, *children] if CONTAINER.search(x)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--single-batch', action='store_true')
    args = parser.parse_args()
    folder = args.folder
    source = 'title-evidence.json' if args.single_batch else 'expanded-title-evidence.json'
    inventory = json.loads((folder/source).read_text(encoding='utf-8-sig'))
    paths = {Path(r['path']) for r in inventory['records'] if r.get('subsystem') == 'WindowsGui'
             and r.get('resource') in ('native-caption-template', 'page-or-other-dialog', 'streamed-form')}
    groups, errors, frames, placeholders = {}, [], Counter(), Counter()

    def consume(path, data):
        if data and not any(data):
            placeholders[str(path)] += 1
            return
        row = describe(data)
        frames[row['frame']] += 1
        key = json.dumps(row, sort_keys=True)
        group = groups.setdefault(key, dict(**row, files=[], count=0, layoutVerified=False))
        group['count'] += 1
        if str(path) not in group['files']:
            group['files'].append(str(path))

    read = resources['reader'](on_dialog=consume)
    for path in sorted(paths):
        item = read(path)
        if item.get('error') or item.get('warnings'):
            errors.append(dict(file=str(path), error=item.get('error'), warnings=item.get('warnings', [])))
    rows = list(groups.values())
    summary = dict(filesChecked=len(paths), zeroResources=sum(placeholders.values()),
                   templates=sum(frames.values()), frames=dict(sorted(frames.items())),
                   structuralGroups=len(rows), titleHints=sum(bool(r['titleClassHints']) for r in rows),
                   containerHints=sum(bool(r['containerHints']) for r in rows), filesWithErrors=len(errors))
    report = dict(inventoryTime=inventory['capturedAt'], summary=summary, zeroResources=dict(placeholders),
                  groups=rows, errors=errors,
                  scope='Local dialog resources only. Class names and styles cannot establish runtime '
                        'ownership, layout access, or the absence of dynamically created controls.')
    (folder/'dialog-layouts.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
