"""Confirm selected framework and launcher markers. Never execute or extract the target images."""
import argparse
from collections import Counter
import hashlib
import io
import json
from pathlib import Path
import re
import runpy
import zipfile

parse = runpy.run_path(str(Path(__file__).with_name('duilib-title') / 'scan-archives.py'))['parse']


def headers(image, layouts):
    end = image.rfind(b'PK\x05\x06')
    if end < 0:
        return []
    hashes = []
    budget = 16 << 20
    with zipfile.ZipFile(io.BytesIO(image[:end+22])) as archive:
        for entry in archive.infolist():
            if not entry.filename.lower().endswith('.xml'):
                continue
            if entry.flag_bits & 1 or entry.file_size > min(budget, 1 << 20):
                raise ValueError('Unsupported skin resource')
            budget -= entry.file_size
            raw = archive.read(entry)
            key = hashlib.sha256(raw).hexdigest()
            if key not in layouts:
                window = parse(raw)[0]
                if window.tag != 'Window':
                    continue
                page = next((c for c in window if c.tag.endswith('Layout')), None)
                kind = 'unmatched'
                if page is not None and page.tag == 'VerticalLayout' and len(page) >= 2:
                    top = page[0]
                    layer = (top.tag == 'Container' and top.get('name') == 'title_layout' and
                             [n.tag for n in top] == ['Label', 'Control', 'HorizontalLayout'])
                    row = top[2] if layer else top
                    if (window.get('caption') == '0,0,0,46' and row.tag == 'HorizontalLayout' and
                            [n.tag for n in row] == ['Control', 'Button', 'Button'] and not row[0].attrib):
                        names = [n.get('name') for n in row[1:]]
                        if layer and names == ['minbtn', 'closebtn']:
                            kind = 'layer-hidden' if top[0].get('visible') == 'false' else 'layer-visible'
                        elif not layer and names == ['min_btn', 'close_btn']:
                            kind = 'direct-host-pair'
                layouts[key] = dict(kind=kind, caption=window.get('caption'), layoutVerified=False)
            hashes.append(key)
    return hashes


def classify(raw, layouts):
    def has(*tokens):
        return all(token.encode('ascii') in raw for token in tokens)

    names = set(n.decode('ascii') for n in re.findall(rb'\.\?AV[?A-Za-z0-9_@$]{1,240}@@(?=\x00)', raw))
    classes = ['.?AV' + k + '@DuiLib@@' for k in ('CWindowWnd', 'WindowImplBase', 'CControlUI', 'CHorizontalLayoutUI')]
    if names.issuperset(classes):
        return 'DuiLib', dict(classes=classes, windows=headers(raw, layouts))
    if has('jvm.dll', 'JNI_GetDefaultJavaVMInitArgs', 'JNI_CreateJavaVM'):
        return 'Java VM launcher', dict(vmEntryPoints=['JNI_GetDefaultJavaVMInitArgs', 'JNI_CreateJavaVM'])
    if b'\xef\xbe\xad\xdeNullsoftInst' in raw and has('NSIS Error', 'Nullsoft Install System'):
        return 'NSIS loader', dict(header='NullsoftInst', errorStrings=True)
    if has('DialogBoxParamW') and '.?AV?$CDialogImplBaseT@VCWindow@ATL@@@ATL@@' in names:
        dialogs = sorted(n for n in names if n.startswith('.?AV?$CDialogImpl@V') and n.endswith('@@VCWindow@ATL@@@ATL@@'))
        controls = sorted(n for n in names if n.startswith('.?AV?$CWindowImplBaseT@V') and '@WTL@@' in n)
        if dialogs and controls:
            return 'ATL dialog with WTL controls', dict(dialogs=dialogs, controls=controls)
    frames = sorted(n for n in names if n.startswith(('.?AV?$CFrameWindowImpl@V', '.?AV?$CFrameWindowImplBase@V'))
                    and n.endswith('@WTL@@'))
    if len(frames) >= 2 and has('CreateWindowExW'):
        return 'WTL frame', dict(classes=frames)
    return None, None


def main(folder, output):
    def read(name):
        return json.loads((folder / name).read_text('utf-8-sig'))
    base = read('full-depth.json')
    todo = {g['sha256']: g for g in base['unresolvedGroups']}
    assigned, layouts = [], {}
    for item in read('full-depth-markers.json')['matches']:
        marks = item['markers']
        if not (set(marks.get('WTL/ATL', [])) & {'CDialogImpl', 'CFrameWindowImpl'} or 'DuiLib' in marks or
                'NullsoftInst' in marks.get('NSIS', []) or 'JNI_CreateJavaVM' in marks.get('Java', [])):
            continue
        digest = item['sha256']
        path = Path(item['path'])
        if (str(path) not in todo[digest]['paths'] or not path.is_absolute() or path.drive.startswith('\\\\') or
                any(p.is_symlink() or p.is_junction() for p in [path, *path.parents]) or path.stat().st_size > 512 << 20):
            raise ValueError('Unexpected input image')
        raw = path.read_bytes()
        if hashlib.sha256(raw).hexdigest() != digest:
            raise ValueError('Changed image')
        kind, evidence = classify(raw, layouts)
        if kind:
            assigned.append(dict(kind=kind, evidence=evidence, layoutVerified=False, **todo.pop(digest)))
    summary = dict(families=Counter(g['kind'] for g in assigned), uniqueWindows=len(layouts),
                   layouts=Counter(g['kind'] for g in layouts.values()),
                   pendingGroups=len(todo), pendingPaths=sum(len(g['paths']) for g in todo.values()))
    with output.open('x', encoding='utf-8') as stream:
        json.dump(dict(capturedAt=base['capturedAt'], summary=summary, assigned=assigned, windows=layouts,
                       unresolvedGroups=list(todo.values()), note='Static family or launcher evidence only.'),
                  stream, ensure_ascii=False, indent=2)
        stream.write('\n')
    print(json.dumps(summary))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    main(args.folder, args.output)
