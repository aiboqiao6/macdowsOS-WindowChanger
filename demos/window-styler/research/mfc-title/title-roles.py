"""Resolve MFC caption ownership clues from x64 class hierarchies and dialog resources."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import runpy
import struct

research = Path(__file__).resolve().parents[1]
kit = research.parent / 'out/mfc-kit'
PE = runpy.run_path(str(research / 'pe_inspect.py'))['PE']
dialogs = runpy.run_path(str(research / 'read-dialog-layouts.py'))
bases = {'CDockablePane', 'CFrameWndEx', 'CMFCRibbonBar', 'CMFCTasksPane', 'CTabbedPane',
         'CMultiPaneFrameWnd', 'CPaneFrameWnd', 'CMFCCaptionButton', 'CMFCRibbonCaptionButton'}


def window_types(path):
    pe = PE(path)
    if not pe.is64:
        raise ValueError('x64 RTTI required')
    image = pe.image
    names = {m.start() - 16: m[1].decode('ascii')
             for m in re.finditer(rb'\.\?AV(\w+)@@\x00', image)}
    found = {}
    for section, start, size, _, _ in pe.sections:
        if section != '.rdata':
            continue
        # A relative x64 complete-object locator points back to itself. Match the
        # type descriptor again at the head of its base-class list.
        for pos in range(start, start + size - 23, 4):
            if image[pos] != 1:
                continue
            version, _, _, desc, hierarchy, ref = struct.unpack_from('<6I', image, pos)
            if version != 1 or ref != pos or desc not in names or hierarchy + 16 > len(image):
                continue
            count, array = struct.unpack_from('<II', image, hierarchy + 8)
            if not 1 <= count <= 256 or array + count * 4 > len(image):
                continue
            entries = struct.unpack_from(f'<{count}I', image, array)
            if any(x + 4 > len(image) for x in entries):
                continue
            types = [struct.unpack_from('<I', image, x)[0] for x in entries]
            if types[0] != desc:
                continue
            chain = [names.get(t, '') for t in types[1:]]
            if bases.intersection(chain) or names[desc] in bases:
                found[names[desc]] = [n for n in chain if n]
    return dict(sorted(found.items()))


def templates(path):
    rows = []
    scan = dialogs['resources']['reader'](on_dialog=lambda _, data: rows.append(dialogs['describe'](data)))
    result = scan(path)
    result.update(path=str(path), parsed=len(rows),
                  titleControls=dict(Counter(h for row in rows for h in row['titleClassHints'])),
                  containers=dict(Counter(h for row in rows for h in row['containerHints'])))
    return result


if __name__ == '__main__':
    inventory = json.loads((kit / 'adjacent.json').read_text(encoding='utf-8'))
    reports = []
    for row in inventory['records']:
        if row['arch'] != 'x64' or not bases.intersection(row['classes']):
            continue
        path = Path(row['path'])
        localized = [p / (path.stem + 'ui.dll') for p in path.parent.iterdir()
                     if p.name.isdecimal() and p.is_dir()]
        reports.append(dict(module=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                            derived=window_types(path),
                            resources=[templates(p) for p in [path, *sorted(localized)] if p.is_file()]))
    result = dict(scope='Class inheritance and declared dialog styles only. No runtime ownership inferred.',
                  records=reports)
    (kit / 'title-roles.json').write_text(json.dumps(result, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    print(json.dumps(reports, indent=2))
