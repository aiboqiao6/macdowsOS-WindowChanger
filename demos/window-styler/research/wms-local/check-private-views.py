"""Compare the private CLI outputs to the reviewed local ActiveX view bindings."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
import os
import subprocess
import sys
import xml.etree.ElementTree as ET

base = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(base))
from wms_prepare import attr, bind_toggle, discover_views, prepare, primary_view, private_views

archive = Path(os.environ['ProgramFiles(x86)']) / 'Windows Media Player/Skins/Revert.wmz'
digest = '0e10d7ac1125c0385a01fcaa7fd010cda420f004a80cc8f4ae06a8afcee371a3'
views = ['vwPlayer', 'vwEQ', 'vwPL']
toggles = [('cmdEQ', 'vwEQ'), ('cmdPL', 'vwPL')]
assert sha256(archive.read_bytes()).hexdigest() == digest
with TemporaryDirectory() as folder:
    work = Path(folder)
    dest = work/'private'
    args = [sys.executable, '-B', base/'wms_prepare.py', archive, dest, '--wmz-sha256', digest,
            '--site', 'observer', '--primary-view', views[0]]
    for view in views:
        args.extend(['--view', view])
    for button, target in toggles:
        args.extend(['--notify-toggle', button, target])
    subprocess.run(args, check=True)
    with ZipFile(archive) as theme:
        source = theme.read('netgen.wms')
        assets = set(theme.namelist()) - {'netgen.wms'}
        assert {item.name for item in dest.iterdir()} == assets | {v+'.wms' for v in views}
        for name in assets:
            assert theme.read(name) == (dest/name).read_bytes()
        print('PASS unchanged assets including JS', len(assets))
    for first in views:
        expected = source
        for view in views:
            expected = prepare(expected, view, 'observer', notify_close=view == first and view != views[0])
        if first == views[0]:
            for button, target in toggles:
                expected = bind_toggle(expected, first, 'observer', button, target)
        actual = (dest/(first+'.wms')).read_bytes()
        assert actual == primary_view(expected, first)
        tree = ET.fromstring(actual)
        assert attr(tree[0], 'id') == first and len(tree) == len(views)
        for node in tree:
            script = ET.tostring(node, encoding='unicode')
            assert script.count('observer.loaded(') == 1
            assert script.count('observer.viewChanged(') == (2 if first == views[0] and node is tree[0] else 0)
            assert script.count('observer.closed(') == (2 if first != views[0] and node is tree[0] else 0)
        print('PASS original bindings, primary and owned notifications', first)
    automatic = work/'automatic'
    subprocess.run([*args[:3], archive, automatic, '--wmz-sha256', digest, '--site', 'observer',
                    '--discover-views'], check=True)
    for entry in dest.iterdir():
        assert (automatic/entry.name).read_bytes() == entry.read_bytes()
    print('PASS automatic bindings match manual output including original script and art')
    with ZipFile(archive) as theme:
        files = {name:theme.read(name) for name in assets}
    assert discover_views(source, files) == (views, views[0], toggles)
    saved = work/'saved'
    expected = private_views(archive, saved, digest, views, views[0], 'observer', toggles, restore_owned=True)
    detected = private_views(archive, work/'auto-saved', digest, None, None, 'observer', restore_owned=True)
    assert expected.keys() == detected.keys()
    for name in expected:
        assert expected[name].read_bytes() == detected[name].read_bytes()
    print('PASS auto restored preferences for both owned views')
    def reject(label, path=archive, output=None, checksum=digest, names=views, bindings=toggles):
        try:
            private_views(path, output or work/'invalid', checksum, names, views[0], 'observer', bindings)
        except (ValueError, FileExistsError):
            assert not (work/'invalid').exists()
            print('PASS rejected', label)
        else:
            raise AssertionError(label)
    reject('existing directory', output=dest)
    reject('unreviewed digest', checksum='0'*64)
    reject('duplicate view', names=views+['VWEQ'])
    reject('wrong owner', bindings=[('cmdPL', views[0])])
    reject('repeat toggle', bindings=toggles*2)
    reject('unknown button', bindings=[('missing', views[1])])
    for filename in ['../outside.bmp', 'path\\asset.js', 'NUL.bmp', 'NETGEN.WMS', 'vwEQ.wms', 'trick.js:extra']:
        test = work/'scratch.wmz'
        with ZipFile(test, 'w') as z:
            z.writestr('netgen.wms', source)
            z.writestr(filename, b'')
        reject(filename, path=test, checksum=sha256(test.read_bytes()).hexdigest())
    assert sha256(archive.read_bytes()).hexdigest() == digest
    print('PASS source unchanged and no player launched')
