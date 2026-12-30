"""Publish revisioned dual-architecture binaries over a verified universal package."""
from datetime import datetime, timezone
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_DEFLATED
import json
import os
import re
import shutil
import runpy
import sys

source = Path(__file__).resolve().parents[1]
root = source.parents[1] / 'out' / 'WindowChanger'
archive = root.with_suffix('.zip')
manifest = 'runtime-manifest.json'


def signature(name):
    return re.sub(r'(?<=-)[a-f0-9]{12}(?=[.-])', '{revision}', name)


def verify(data, record):
    if len(data) != record['bytes'] or sha256(data).hexdigest() != record['sha256']:
        raise ValueError('Unexpected content in ' + record['path'])


def binaries():
    for prefix, arch in [('', 'x64'), ('x86/', 'Win32')]:
        build = source / 'out' / ('vs-' + arch)
        release = build / 'Release'
        modules = (build/'runtime-Release.txt').read_text().splitlines()
        old = {signature(p.name):p.name for p in (root/prefix).glob('Macdows*')}
        if len(old) != len(modules) or set(old) != set(map(signature, modules)):
            raise ValueError(f'{arch} runtime differs: {old.keys() ^ set(map(signature, modules))}')
        for name in modules:
            yield prefix + old[signature(name)], prefix + name, release/name
        host = 'host/WindowCaptionHost' + ('32' if prefix else '64') + '.dll'
        yield host, host, release/Path(host).name
        if not prefix:
            yield 'WindowChangerUI.exe', 'WindowChangerUI.exe', release/'WindowChangerUI.exe'
        for name in ['WindowStyler.exe', 'WindowStyleHost.exe', 'WindowInjector.exe', 'adapters.ini']:
            if name == 'adapters.ini' and signature((root/prefix/name).read_text()) != signature((release/name).read_text()):
                raise ValueError(f'Check {arch} adapter configuration before publishing')
            yield prefix + name, prefix + name, release/name


def publish(stage, stage_only=False):
    next_root = stage / root.name
    bundle = stage / archive.name
    original = (root/manifest).read_bytes()
    info = json.loads(original)
    replacements = {old:(new, path) for old,new,path in binaries()}
    # The source SDK and compiled adapters use the same drawing contract.
    for header in ['electron-workbench.mjs', 'dom-title-layout.mjs', 'vue-title.mjs', 'cef-views-title.h', 'chromium_views_prepare.py', 'windows-ribbon-title.h', 'wms-subview-title.h', 'wms_prepare.py', 'wms-mapped-art.h', 'wms-mapped-buttons.h', 'miaoui-title.h', 'iced_title.rs', 'tk_title.py', 'txgui-title.h', 'win32-mdi-title.h','mfc-title-events.h','mfc-pane-title.h',
                   'native-zoom-menu.h', 'mfc-ribbon-live.h', 'mfc-ribbon-title.h','mfc-ribbon-document.h','island-title.h', 'island-desktop-caption.h',
                   'winui3-mixed-title.h', 'qt-stock-dock.h', 'qt-mdi-title.h', 'qt-mdi-document.h', 'qt-title-light.h', 'InlineCaptionRow.qml',
                   'WindowChangerDragTitle.pas', 'duilib-title/dui-title.h',
                   'duilib-title/skin_lights.py', 'duilib-title/flow_skin.py', 'duilib-title/nim-title.h', 'duilib-title/nim_skin.py']:
        key = 'host/' + header
        if key not in info['hostIntegrations']:
            raise ValueError('Missing SDK header ' + key)
        replacements[key] = (key, source/header)
    for name in ['lamps.xml', 'maximized.cpp']:
        key = 'host/windows-ribbon/' + name
        if key not in info['hostIntegrations']:
            raise ValueError('Missing Ribbon sample ' + key)
        replacements[key] = (key, source/'research'/'windows-ribbon'/name)
    dart = 'host/inline_window_caption.dart'
    if dart not in info['hostIntegrations']:
        raise ValueError('Missing Flutter source')
    replacements[dart] = (dart, source/'flutter-title'/Path(dart).name)
    swing = source/'out'/'swing-kit'
    if (swing/'SwingTitle.jar').exists():
        peer = swing/'SwingWindowPress64.dll'
        with ZipFile(swing/'SwingTitle.jar') as jar:
            attributes = jar.read('META-INF/MANIFEST.MF').replace(b'\r\n ', b'').decode()
        expected = 'Window-Press-SHA256: ' + sha256(peer.read_bytes()).hexdigest()
        if expected.lower() not in attributes.lower().splitlines():
            raise ValueError('Swing agent and window press DLL differ')
        for name in ['SwingTitle.jar', peer.name]:
            key = 'host/' + name
            if key not in info['hostIntegrations']:
                raise ValueError('Missing Swing integration ' + key)
            replacements[key] = (key, swing/name)
    build = source / 'out' / 'vs-x64'
    kits = {'6.11.1': build, '6.11.1-mingw': build/'qt-host'/'mingw-6.11.1'}
    for version in ['5.15.2', '6.4.1', '6.10.3']:
        kits[version] = build/'qt-host'/('msvc-' + version)
    if 'host/qt-6.8.3/generic/WindowChangerMdi.dll' in info['hostIntegrations']:
        kits['6.8.3'] = build/'qt-host'/'msvc-6.8.3'
    for version, folder in kits.items():
        key = f'host/qt-{version}/generic/WindowChangerMdi.dll'
        if key not in info['hostIntegrations']:
            raise ValueError('Missing Qt plugin ' + key)
        replacements[key] = (key, folder/'Release'/'WindowChangerMdi.dll')
    paths = {r['path'] for r in info['files']}
    if not replacements.keys() <= paths or paths | {manifest} != {
            p.relative_to(root).as_posix() for p in root.rglob('*') if p.is_file()}:
        raise ValueError('Untracked package files')
    additions = {}
    launcher = build/'qt-starter'/'QtHost.exe'
    if not launcher.is_file() or any((source/name).stat().st_mtime_ns > launcher.stat().st_mtime_ns
                                     for name in ('qt-host-start.cs','Build-QtHost.ps1')):
        raise ValueError('Rebuild the x64 Qt launcher with Build-QtHost.ps1 -Destination out/vs-x64/qt-starter/QtHost.exe')
    key = 'host/QtHost.exe'
    if (key in paths) != (key in info['hostIntegrations']):
        raise ValueError('Inconsistent Qt launcher record')
    if key in paths:
        replacements[key] = (key,launcher)
    else:
        additions[key] = launcher
    for sdk in ['qt-host-start.cs', 'Build-QtHost.ps1', 'electron-icon-package.mjs', 'electron-icon-rows.mjs', 'electron-vue-captions.mjs', 'electron-vue-package.mjs', 'New-WmsLayout.ps1', 'wms-inline.cs', 'tk_caption.tcl', 'wish_with_titles.tcl', 'idle_with_titles.pyw', 'electron-flow-caption.ts', 'electron-flow-main.ts', 'tauri-material.css', 'core-presenter-session.h', 'electron-local-overlay.mjs', 'electron-local-preload.cjs', 'windows-ribbon-session.h', 'windows_ribbon_prepare.py', 'qt-live-dock.h', 'qt-title-leases.h', 'qt-composite-title.h', 'xaml-light.h', 'caption-light.h', 'caption-activation.mjs', 'native-toolbar-lights.h', 'winforms-title/NotificationTitle.cs', 'winforms-title/FormsLight.cs']:
        key = 'host/' + Path(sdk).name
        if key in paths:
            if key not in info['hostIntegrations']:
                raise ValueError('Unexpected SDK path ' + key)
            replacements[key] = (key, source/sdk)
        elif key in info['hostIntegrations']:
            raise ValueError('Missing SDK file ' + key)
        else:
            additions[key] = source/sdk
    doc, boundary, _ = (source/'universal-runtime.md').read_text(encoding='utf8').partition('\n## 构建和测试')
    if not boundary:
        raise ValueError('Missing README boundary')
    with ZipFile(archive) as current:
        if current.read(root.name+'/'+manifest) != original:
            raise ValueError('Package manifest mismatch')
        for r in info['files']:
            key = r['path']
            if not (root/key).resolve().is_relative_to(root):
                raise ValueError(key)
            data = (root/key).read_bytes()
            verify(data, r)
            verify(current.read(root.name+'/'+key), r)
            if key in replacements:
                key, path = replacements[key]
                data = path.read_bytes()
            elif key == 'README.md':
                data = (doc.rstrip()+'\n').encode()
            target = next_root/key
            target.parent.mkdir(exist_ok=True,parents=True)
            with target.open('xb') as f:
                f.write(data)
            r.update(path=key,bytes=len(data),sha256=sha256(data).hexdigest())
    for key, path in additions.items():
        data = path.read_bytes()
        with (next_root/key).open('xb') as f:
            f.write(data)
        info['files'].append(dict(path=key,bytes=len(data),sha256=sha256(data).hexdigest()))
        info['hostIntegrations'].append(key)
    info['hostIntegrations'].sort()
    info['files'].sort(key=lambda r: r['path'])
    for field in ['hooks','startupBridges','originalTitleAdapters']:
        info[field] = [replacements[key][0] for key in info[field]]
    info['generatedAtUtc'] = datetime.now(timezone.utc).isoformat()
    (next_root/manifest).write_bytes((json.dumps(info,ensure_ascii=False,indent=2)+'\n').encode())
    # Apply the full build-to-package check before replacing any published
    # output. Hashes alone cannot detect a stale file carried from the old kit.
    sys.path.insert(0, str(source))
    try:
        check = runpy.run_path(str(source/'archive-universal.py'))['verify']
        check(next_root, build, source/'out'/'vs-Win32')
    finally:
        sys.path.pop(0)
    with ZipFile(bundle,'w',ZIP_DEFLATED,compresslevel=5) as z:
        for p in next_root.rglob('*'):
            if p.is_file():
                z.write(p, p.relative_to(stage).as_posix())
    with ZipFile(bundle) as z:
        if json.loads(z.read(root.name+'/'+manifest)) != info:
            raise ValueError('New manifest mismatch')
        for r in info['files']:
            verify(z.read(root.name+'/'+r['path']), r)
            verify((next_root/r['path']).read_bytes(),r)
    if (root/manifest).read_bytes() != original:
        raise ValueError('Concurrent package change')
    if stage_only:
        print('Verified and staged', len(info['files']), info['hooks'], 'in', stage)
        return
    backup = root.parent / ('previous-' + datetime.now().strftime('%Y%m%d-%H%M%S'))
    backup.mkdir()
    shutil.copy2(archive,backup/archive.name)
    root.rename(backup/root.name)
    try:
        next_root.rename(root)
        os.replace(bundle,archive)
    except BaseException:
        if root.exists():
            root.rename(next_root)
        (backup/root.name).rename(root)
        raise
    print('Verified and published',len(info['files']),info['hooks'],'backup',backup)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument('--stage-only', action='store_true', help='Keep a verified sibling package without changing the running copy')
    if parser.parse_args().stage_only:
        from tempfile import mkdtemp
        publish(Path(mkdtemp(prefix='staged-', dir=root.parent)), stage_only=True)
    else:
        with TemporaryDirectory(dir=root.parent) as tmp:
            publish(Path(tmp))
