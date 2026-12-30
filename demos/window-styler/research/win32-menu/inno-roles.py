"""Read just the inventoried VCL form hierarchy for an isolated Win32 replay."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import runpy
import tempfile


def installed_prompts(kit):
    inventory = kit['FOLDER'].parent / 'vcl-titles.json'
    templates = json.loads(inventory.read_bytes())['templates']
    wanted = {'TTaskDialogForm', 'TUninstallSharedFileForm'}
    selected = {key: t for key, t in templates.items() if t['properties']['rootClass'] in wanted}
    forms = {}
    def collect(_, raw):
        key = sha256(raw).hexdigest()
        if key not in selected or key in forms:
            return
        form = kit['Form'](raw)
        props = form.describe()['properties']
        if (props != selected[key]['properties'] or props['BorderStyle'] != 'bsDialog' or
                props['BorderIcons'] != ['biSystemMenu']):
            raise ValueError('changed prompt frame')
        forms[key] = form.layout
    for key, t in selected.items():
        if key in forms:
            continue
        path = next(Path(p) for p in t['sources'] if Path(p).is_file())
        result = kit['reader'](collect)(path)
        if result.get('error') or result['warnings']:
            raise ValueError('incomplete VCL resources')
    if {layout[0]['component'] for layout in forms.values()} != wanted or len(forms) != len(wanted):
        raise ValueError('unexpected installed prompt family')
    return forms


def roles(output, installed=False):
    kit = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-inno-forms.py'))
    path = kit['FOLDER']
    report = json.loads((path / 'inno-forms.json').read_bytes())
    entries = json.loads((path / 'ui-entrypoints.json').read_bytes())
    # Both loaders have identical form digests, and both hide the background window.
    for record in report['records']:
        if record['windowOptions']['windowVisible'] or set(record['forms']) != set(report['templates']):
            raise ValueError('unexpected setup form family')
    digest = report['records'][0]['sha256']
    source = next(r for r in entries['records'] if r['sha256'] == digest)
    data = Path(source['paths'][0]).read_bytes()
    if sha256(data).hexdigest() != digest:
        raise ValueError('inventory changed')
    forms = {}

    def collect(_, raw):
        key = sha256(raw).hexdigest()
        expected = report['templates'][key]
        form = kit['Form'](raw)
        kind = form.describe()
        if (kind['properties'] != expected['properties'] or
                Counter(node['component'] for node in form.layout) != expected['components']):
            raise ValueError('changed layout')
        forms[key] = form.layout

    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        # Read only the verified wizard image as data. No setup payload or scripts.
        image = Path(directory) / 'forms.data'
        image.write_bytes(kit['setup_data'](data, kit['loader_offsets'](data)))
        result = kit['reader'](collect)(image)
        if result.get('error') or result['warnings'] or set(forms) != set(report['templates']):
            raise ValueError('incomplete resource set')
    if installed:
        forms.update(installed_prompts(kit))
    with output.open('w', encoding='ascii') as stream:
        for nodes in forms.values():
            print(len(nodes), file=stream)
            for node in nodes:
                print(node['component'], node['parent'] if node['parent'] is not None else -1, file=stream)


def sizeable_wizard(report, output):
    records = json.loads(report.read_bytes())['records']
    layouts = set()
    for record in records:
        if not record['options'].get('wizardResizable'):
            continue
        for form in record['forms']:
            props = form['properties']
            if props['rootClass'] != 'TWizardForm':
                continue
            if props['BorderIcons'] != ['biMinimize', 'biSystemMenu'] or props['BorderStyle'] != 'bsSingle':
                raise ValueError('unexpected wizard controls')
            layouts.add(tuple(map(tuple, form['hierarchy'])))
    if len(layouts) != 1:
        raise ValueError('expected one distinct sizeable wizard')
    nodes = layouts.pop()
    with output.open('x', encoding='ascii') as stream:
        print(f'+{len(nodes)}', file=stream)
        for kind, parent in nodes:
            print(kind, parent if parent is not None else -1, file=stream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--installed-prompts', action='store_true')
    mode.add_argument('--sizeable', type=Path, metavar='REPORT')
    args = parser.parse_args()
    if args.sizeable:
        sizeable_wizard(args.sizeable, args.output)
    else:
        roles(args.output, args.installed_prompts)
