"""Read portable template structures once per image. Never start a candidate."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
from xml.etree import ElementTree

here = Path(__file__).resolve().parent
Form = runpy.run_path(str(here / 'read-vcl-titles.py'))['Form']
reader = runpy.run_path(str(here / 'read-title-resources.py'))['reader']
image = runpy.run_path(str(here / 'read-runtime-roles.py'))['image']


def miao(data):
    if 'MiaoUI_Windows'.encode('utf-16le') not in data or b'@MiaoUI@Mui@@' not in data:
        return []
    found = []
    for match in re.finditer(rb'(?:[ -~]\x00){32,}', data):
        text = match.group().decode('utf-16le')
        if not text.startswith('<UIControl ') or 'align="LinearHL"' not in text:
            continue
        try:
            root = ElementTree.fromstring(text)
        except ElementTree.ParseError:
            continue
        for bar in root.findall("./UIControl[@align='LinearHL']"):
            if not any('close' in item.get('name', '').lower() for item in bar.findall('UIButton')):
                continue
            def summary(node):
                return dict(control=node.tag, **{k: v for k, v in node.attrib.items()
                                                if k in {'size', 'align', 'name', 'enable', 'autoSize'}})
            found.append(dict(root=summary(root), siblings=[summary(n) for n in root if n.tag != 'PropGroup'],
                              actions=[summary(n) for n in bar], template=sha256(match.group()).hexdigest()))
    return found


def inspect(source):
    groups = {}
    for record in source['records']:
        if record['seenDigest']:
            continue
        path = Path(record['path'])
        image(path)
        data = path.read_bytes()
        key = sha256(data).hexdigest()
        if key != record['sha256']:
            raise ValueError(f'Stale inventory for {path}')
        if key in groups:
            groups[key]['paths'].append(str(path))
            continue
        group = dict(paths=[str(path)], levels=record['levels'])
        # Separate framework-specific notebook hints from generic Win32
        # APIs and packaged script markers. None proves a visible caption.
        glfw_classes = ('GLFW30', 'GLFW3 Helper', 'GLFW message window', 'GLFW_ICON')
        if all(name.encode('utf-16le') in data for name in glfw_classes):
            group['glfwHints'] = list(glfw_classes)
        wx_classes = ('_wx_SysTabCtl32', 'wxNotebook', 'wxTopLevelWindow', 'wxPanel')
        if (b'wxFrame@@' in data and all(name.encode('utf-16le') in data for name in wx_classes)):
            group['wxNotebookHints'] = ['wxFrame@@', *wx_classes]
        if b'AU3!EA06' in data and b'UPX0' in data[:4096]:
            group['packedScriptHints'] = ['AU3!EA06', 'UPX0']
        rows = miao(data)
        if rows:
            group['miaoRows'] = rows
        if record['resources']['templates'].get('streamed-form'):
            group['forms'] = []

            def consume(_, raw):
                form = Form(raw)
                group['forms'].append(dict(**form.describe(), components=Counter(n['component'] for n in form.layout)))

            group['warnings'] = reader(consume)(path).get('warnings', [])
        if 'AfxFrame' in record['markers'] and not record['resources']['warnings']:
            group['dialogs'] = Counter(item['frame'] for item in record['dialogs'])
            group['layoutKeys'] = sorted({sha256(json.dumps(d, sort_keys=True).encode()).hexdigest()
                                          for d in record['dialogs']})
        if len(group) > 2:
            groups[key] = group
    return dict(scope='Static GLFW, wxMSW and packed script hints, MiaoUI rows, VCL forms and Afx dialog shapes. '
                      'Dialog keys omit text and geometry. No runtime ownership inferred.', groups=groups)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    result = inspect(json.loads(args.inventory.read_text(encoding='utf-8-sig')))
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
