"""Join portable title evidence by image digest, keeping unproved window roles explicit."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import runpy

here = Path(__file__).resolve().parent
image = runpy.run_path(str(here / 'read-runtime-roles.py'))['image']
reader = runpy.run_path(str(here / 'read-title-resources.py'))['reader']


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def matches(path, expected):
    return path.is_file() and image(path) <= 64 * 1024**2 and sha256(path.read_bytes()).hexdigest() == expected


def compare_forms(sfx, folder):
    prior = {}
    for root in (folder, folder / 'directory-supplement'):
        prior.update(read(root / 'vcl-titles.json')['templates'])
    rows = []
    for member in sfx['members']:
        for form in member.get('forms', []):
            key = form['sha256']
            same = [key] if key in prior else [other for other, template in prior.items()
                    if all(template[k] == form[k] for k in ('kind', 'properties', 'titleComponents'))]
            rows.append(dict(sha256=key, equalResource=key in prior, matchingTitleDeclarations=same))
    return rows


def inspect(folder, results, nsis, island):
    source = folder / 'portable-frames-20261219.json'
    items = read(source)['records']
    templates = read(folder / 'portable-templates-glfw.json')['groups']
    inno = {r['sha256'] for r in read(folder / 'portable-inno-20261219.json')['records']}
    dialogs = {s['path']: g['resource'] for g in read(nsis)['groups'] for s in g['samples']}
    assemblies = {r['sha256'] for r in read(results / 'forms.json')['matched'] if r['bundle']['metadata']['forms']}
    references = {r['sha256'] for r in read(results / 'forms-refs.json')['records'] if 'Form' in r['references']}
    archive = read(results / 'sfx.json')
    if archive['inventory'] != sha256(source.read_bytes()).hexdigest():
        raise ValueError('different SFX inventory')
    archives = {r['outer']['sha256']: r for r in archive['records']}
    files = read(island)['files']
    dirs = {Path(r['path']).parent for r in items}
    island_dirs = {d for d in dirs if files and all(matches(d / n, h) for n, h in files.items())}
    groups = {}
    for entry in items:
        path, key = Path(entry['path']), entry['sha256']
        if key in groups:
            groups[key]['paths'].append(str(path))
            continue
        row = groups[key] = dict(paths=[str(path)], evidence='unassigned')
        if key in templates:
            fields = templates[key]
            row['evidence'] = next((k for k in ('miaoRows', 'forms', 'layoutKeys', 'wxNotebookHints',
                                                   'glfwHints', 'packedScriptHints') if fields.get(k)), 'unassigned')
        elif key in inno:
            row['evidence'] = 'Inno Setup'
        elif str(path) in dialogs:
            row.update(evidence='NSIS', resource=dialogs[str(path)])
        elif key in assemblies:
            row['evidence'] = 'Windows Forms bundle'
        elif key in references:
            row['evidence'] = 'Windows Forms references only'
        elif key in archives:
            row.update(evidence='7z container', forms=compare_forms(archives[key], folder))
        elif entry['seenDigest']:
            row['evidence'] = 'previous image'
        elif path.parent in island_dirs:
            row.update(evidence='shared XAML settings resources', windowStyle=read(island)['windowStyle'])
        elif entry['resources']['warnings'] and entry['resources']['templates'].get('no-caption'):
            if not matches(path, key):
                raise ValueError('changed resource image')
            empty = []
            state = reader(on_dialog=lambda _, data: empty.append(not any(data)))(path)
            if not state.get('error') and not state.get('warnings') and empty and all(empty):
                row.update(evidence='zero-filled dialog resources only', count=len(empty))
        elif 'WinUI' in entry['markers'] and matches(path, key):
            markers = ('Windows.UI.Xaml.Hosting.DesktopWindowXamlSource', 'Windows.UI.Xaml.Controls.MenuFlyout')
            # Examine only adjacent modules. A flyout does not establish a top-level title.
            for dll in path.parent.glob('*.dll'):
                if image(dll) > 8 * 1024**2:
                    continue
                data = dll.read_bytes()
                if all(m.encode('utf-16le') in data for m in markers):
                    row.update(evidence='adjacent XAML flyout hints', module=dll.name,
                               moduleDigest=sha256(data).hexdigest(), markers=markers)
                    break
    return dict(scope='Static evidence only. Shared resources and references do not identify active title owners. '
                      'Matched VCL declarations omit body content and runtime layout. No targets run.',
                paths=len(items), distinctImages=len(groups),
                byEvidence=Counter(row['evidence'] for row in groups.values()), groups=groups)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('folder', 'results', 'nsis', 'island', 'output'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    report = inspect(args.folder, args.results, args.nsis, args.island)
    with args.output.open('x', encoding='utf-8') as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print(report['paths'], report['distinctImages'], report['byEvidence'])
    for row in report['groups'].values():
        if row['evidence'] == '7z container':
            forms = row['forms']
            print('VCL', len(forms), 'same', sum(f['equalResource'] for f in forms),
                  'matching', sum(bool(f['matchingTitleDeclarations']) for f in forms))
