"""Refresh selected existing host integrations and README without rebuilding native binaries."""
from datetime import datetime, timezone
from hashlib import sha256
from pathlib import Path, PurePosixPath
import json
import os
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_DEFLATED

source = Path(__file__).resolve().parents[1]
root = source.parents[1] / 'out' / 'WindowChanger'
archive = root.with_suffix('.zip')
manifest = 'runtime-manifest.json'


def verify(data, record):
    if len(data) != record['bytes'] or sha256(data).hexdigest() != record['sha256']:
        raise ValueError('Unexpected content in ' + record['path'])


def publish(paths):
    old = (root/manifest).read_bytes()
    info = json.loads(old)
    doc = (source/'universal-runtime.md').read_text(encoding='utf8')
    if '\n## 构建和测试' not in doc:
        raise ValueError('Missing README boundary')
    changes = {'README.md': (doc.split('\n## 构建和测试')[0].rstrip()+'\n').encode()}
    for item in paths:
        rel, separator, name = item.partition('=')
        key = 'host/' + (name if separator else PurePosixPath(rel).name)
        if key not in info['hostIntegrations']:
            raise ValueError('Unknown integration ' + key)
        changes[key] = (source/rel).read_bytes()
    previous = {manifest:old}
    for record in info['files']:
        key = record['path']
        if (root/key).resolve().is_relative_to(root.resolve()) is False:
            raise ValueError(key)
        data = (root/key).read_bytes()
        verify(data, record)
        if key in changes:
            previous[key] = data
            record.update(bytes=len(changes[key]), sha256=sha256(changes[key]).hexdigest())
    if not changes.keys() <= previous.keys():
        raise ValueError('Missing manifest entry')
    changes = {k:v for k,v in changes.items() if v != previous[k]}
    if not changes:
        print('No changed files')
        return
    info['generatedAtUtc'] = datetime.now(timezone.utc).isoformat()
    changes[manifest] = (json.dumps(info, ensure_ascii=False, indent=2)+'\n').encode()
    with TemporaryDirectory(dir=root.parent) as tmp:
        stage = Path(tmp)
        bundle = stage/archive.name
        with ZipFile(archive) as current, ZipFile(bundle,'w',ZIP_DEFLATED,compresslevel=5) as updated:
            if current.read(root.name+'/'+manifest) != old:
                raise ValueError('Package manifest differs from live directory')
            for name in current.namelist():
                rel = name.removeprefix(root.name+'/')
                updated.writestr(name, changes[rel] if rel in changes else current.read(name))
        with ZipFile(bundle) as z:
            if z.read(root.name+'/'+manifest) != changes[manifest]:
                raise ValueError('Invalid new manifest')
            for record in info['files']:
                verify(z.read(root.name+'/'+record['path']),record)
        installed = []
        try:
            for key, data in changes.items():
                if (root/key).read_bytes() != previous[key]:
                    raise ValueError('Concurrent change to '+key)
                (stage/'next').write_bytes(data)
                os.replace(stage/'next',root/key)
                installed.append(key)
            os.replace(bundle,archive)
        except BaseException:
            for key in reversed(installed):
                (stage/'restore').write_bytes(previous[key])
                os.replace(stage/'restore',root/key)
            raise
    print('Verified',len(info['files']),'files. Published',', '.join(changes))


if __name__ == '__main__':
    publish(sys.argv[1:])
