"""Read local imaging dialog resources as data and extract templates for isolated replay."""
from pathlib import Path
from hashlib import sha256
import json
import os
import runpy
import struct
import sys

api = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-packaged-ui.py'))
layout = api['dialogs']


def collect(folder):
    folder.mkdir(exist_ok=False, parents=True)
    templates = {}
    sources = {}
    for arch, programs in [('System32', 'ProgramFiles'), ('SysWOW64', 'ProgramFiles(x86)')]:
        system = Path(os.environ['windir']) / arch
        viewer = Path(os.environ[programs]) / 'Windows Photo Viewer'
        for path in (viewer/'zh-CN/ImagingDevices.exe.mui', system/'zh-CN/wiashext.dll.mui',
                     system/'zh-CN/wiadefui.dll.mui', system/'zh-CN/wiaacmgr.exe.mui'):
            if not path.exists():
                continue
            api['safe_size'](path)
            sources[str(path)] = sha256(path.read_bytes()).hexdigest()

            def record(_, raw):
                if not any(raw):
                    return
                digest = sha256(raw).hexdigest()
                controls = []
                form = layout['describe'](raw, controls=controls)
                extended = raw.startswith(bytes.fromhex('0100ffff'))
                style, = struct.unpack_from('<I', raw, 12 if extended else 0)
                item = templates.setdefault(digest, dict(style=hex(style), layout=form,
                    controls=[(ident, kind, hex(flags)) for ident,kind,flags in controls], sources=[]))
                item['sources'].append(str(path))
                page = path.name == 'wiashext.dll.mui' and form['frame'] == 'embedded-page'
                dialog = path.name in ('wiaacmgr.exe.mui', 'wiadefui.dll.mui') and form['frame'] == 'system-caption'
                progress = form['children'] == {
                    'button': 1, 'static': 1, 'sysanimate32': 1, 'msctls_progress32': 1}
                if page or dialog or progress or 'wiatextcontrol' in form['children']:
                    (folder/(digest+'.dlg')).write_bytes(raw)

            result = api['inspect_module'](path, layout['resources']['reader'](on_dialog=record))
            if result.get('error') or result.get('warnings'):
                raise ValueError((path, result))
    (folder/'templates.json').write_text(json.dumps(dict(sources=sources, templates=templates),
        indent=2, ensure_ascii=False)+'\n',encoding='utf8')


if __name__ == '__main__':
    collect(Path(sys.argv[1]))
