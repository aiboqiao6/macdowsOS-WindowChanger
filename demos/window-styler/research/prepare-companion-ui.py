"""Create a hash-deduplicated resource batch for newly found GUI entries and companions."""
import argparse
import hashlib
import json
from pathlib import Path
import runpy


def read(path):
    return json.loads(path.read_text('utf-8-sig'))


def prepare(folder):
    links = read(folder/'launcher-titles.json')
    imports = read(folder/'companion-imports.json')
    stamp = links['inventoryTime']
    if stamp != imports['inventoryTime']:
        raise ValueError('mixed inputs')
    output = folder/'component-ui'
    output.mkdir(exist_ok=True)
    paths = {Path(p): None for p in links['modules']}
    managed = {}
    for row in imports['groups']:
        for p in row['paths']:
            paths[Path(p)] = row['sha256'].lower()
        for match in row['matches']:
            if set(match['families']) & {'Windows Forms', 'WPF'}:
                managed[Path(match['file'])] = match['families']
    previous = set()
    for batch in (folder.parent, folder.parent/'directory-supplement', folder.parent/'remaining-managed', folder):
        data = read(batch/'managed-titles.json')
        if stamp != data['capturedAt']:
            raise ValueError('mixed managed inputs')
        previous.update(Path(r['path']) for r in data['records'])
    excluded = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))['excluded']
    entries, modules, skipped = {}, [], []
    for path, expected in sorted(paths.items()):
        try:
            if not path.is_absolute() or len(path.drive) != 2 or any(
                    excluded(p.lstat()) for p in (path, *path.parents)) or not path.is_file():
                skipped.append([str(path), 'unavailable or filtered attributes'])
                continue
            with path.open('rb') as stream:
                key = hashlib.file_digest(stream, 'sha256').hexdigest()
            if expected and key != expected:
                skipped.append([str(path), 'changed'])
                continue
            group = entries.setdefault(key, dict(sha256=key, path=str(path), aliases=[]))
            if group['path'] != str(path):
                group['aliases'].append(str(path))
            if path in managed and path not in previous:
                modules.append(dict(path=str(path), references=managed[path], sidecarReferences=[], sha256=key))
        except OSError as exc:
            skipped.append([str(path), str(exc)])
    summary = dict(paths=len(paths), unique=len(entries), skipped=len(skipped),
                   reusedManaged=len(set(managed) & previous), additionalManaged=len(modules))
    for filename, obj in [('images', dict(capturedAt=stamp, summary=summary, records=list(entries.values()),
                                         skipped=skipped, reusedManaged=sorted(map(str,set(managed) & previous)))),
                          ('managed-input', dict(inventoryTime=stamp, records=modules))]:
        (output/(filename+'.json')).write_text(json.dumps(obj, ensure_ascii=False, indent=2)+'\n', 'utf-8')
    print(summary)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    prepare(parser.parse_args().folder)
