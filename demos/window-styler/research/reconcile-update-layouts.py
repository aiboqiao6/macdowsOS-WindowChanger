"""Join the two remaining maintenance entries to actual layout evidence, without launching them."""
import argparse
from hashlib import sha256
import re
import json
from pathlib import Path
import runpy

here = Path(__file__).resolve().parent
reader = runpy.run_path(str(here / 'read-update-resources.py'))
root, out = reader['root'], reader['out']


def read(path):
    return json.loads(path.read_bytes())


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def verify_popups(report, inventory, baseline, evidence):
    runtime = report['runtime']
    require(sha256(Path(runtime['path']).read_bytes()).hexdigest() == runtime['sha256'], 'different core')
    key = report['launchers'][-1]['sha256']
    seen = set()
    for folder in ('entry-popup1','entry-update-rtl1'):
        replay = read(out / folder / 'replay.json')
        require(replay['image'] == baseline['launchers'][-1]['sha256'], 'different launcher')
        for item in replay['representatives']:
            resource = report['resources'][item['sample']]
            require(baseline['resources'][item['sample']]['sha256'] == replay['resource'], 'different replay source')
            path = Path(runtime['path']).with_name(item['sample'])
            require(sha256(path.read_bytes()).hexdigest() == resource['sha256'], 'installed resource changed')
            system = item['system']
            require(not system['caption'] and not system['enabled'] and not system['rawButtonSlots']
                    and item['layoutResult'] == 'unchanged', 'review original controls')
            for h in item['templates']:
                require(h in baseline['resources'][item['sample']]['templates'] and
                        h in resource['templates'] and h not in seen and
                        item['layout'] == report['groups'][h]['layout'], 'layout was changed or repeated')
                seen.add(h)
    require(seen == set(report['groups']), 'unreviewed resource template')
    return key, dict(role='maintenance DLL dispatcher', paths=inventory['pending'][key],
                     mainWindowVerified=False, evidence=evidence.name,
                     templates=len(seen), runtimeReview='Check runtime-created chrome in the DLL or setup process.')


def inspect_helper(inventory):
    replay = read(out / 'entry-static-pair1/replay.json')
    key = replay['image']
    path, = map(Path, inventory['pending'][key])
    pe = reader['PE'](path)
    require(sha256(pe.raw).hexdigest() == key, 'helper changed')
    api = {'GetCommandLineW','CreateProcessW','WaitForSingleObject','CoCreateInstance'}
    require(api <= set(reader['names'](pe)), 'different task contract')
    markers = ['parseCmdLine err','handleCmd end','Failed to create INetFwPolicy2 instance.',
               'Failed to get firewall rules.', 'remove rule.']
    require(all(s.encode() in pe.raw for s in markers), 'missing task markers')
    native = set()
    reader['ui']['resource_shape'](pe.raw, on_dialog=lambda raw: native.add(sha256(raw).hexdigest()))
    require(native == {t['sha256'] for t in replay['templates'] if t['layoutResult']['lamps']==1 and
                       t['layoutResult']['left'] and t['layoutResult']['restored']} and len(native)==2,
            'review native resources')
    xml = out / 'duilib-kit/embedded-dialog1'
    shared = read(xml / 'shared-layouts.json')
    roles = {item['sha256']:shared[item['sha256']]['role']
             for item in read(xml / 'layouts.json') if item['entry']==key}
    require(sorted(roles.values())==['layer-visible','single-close-row','single-close-row'], 'review skin')
    # Embedded ZIP filenames alone do not establish that this helper opens these layouts.
    section_data = b''.join(pe.image[start:start+size] for name,start,_,size,_ in pe.sections
                            if name != '.rsrc')
    files = [t['member'] for t in read(xml / 'layouts.json') if t['entry'] == key]
    refs = [f for f in files if any(Path(f).name.lower().encode(enc) in section_data.lower()
                                  for enc in ('utf-8', 'utf-16le'))]
    loaded = set(reader['names'](pe))
    return key, dict(role='command-line configuration helper with embedded dialog resources',
                     windowImports=reader['title_apis'](loaded), skinNamesOutsideResources=refs,
                     resourceImports=sorted(loaded & {'FindResourceW','FindResourceA','FindResourceExW',
                                                      'FindResourceExA','LoadResource','LockResource'}),
                     paths=inventory['pending'][key], mainWindowVerified=False,
                     taskImports=sorted(api), taskMarkers=markers, nativeDialogs=sorted(native), skinTemplates=roles,
                     runtimeReview='Actual selection between native prompts and DuiLib skins is unknown.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', help='check an installed version already inspected with --refresh')
    version = parser.parse_args().version
    require(not version or re.fullmatch(r'[0-9]+(?:\.[0-9]+){3}', version), 'bad version')
    baseline = read(root / 'entry-update-resources-20261221.json')
    tag = version or '20261221'
    evidence = root / f'entry-update-resources-{tag}.json'
    resources = read(evidence)
    require(not version or version == resources['version'], 'version mismatch')
    source = root / resources['source']
    raw = source.read_bytes()
    require(sha256(raw).hexdigest() == resources['sourceHash'], 'source mismatch')
    inventory = json.loads(raw)
    if version:
        old, current = baseline['launchers'][-1], resources['launchers'][-1]
        require(inventory['pending'].pop(old['sha256']) == [old['path']], 'unexpected previous path')
        require(current['sha256'] not in inventory['pending'], 'duplicate pending entry')
        inventory['pending'][current['sha256']] = [current['path']]
        inventory['superseded'] = old
    review = dict([verify_popups(resources, inventory, baseline, evidence), inspect_helper(inventory)])
    require(set(review) == set(inventory['pending']), 'pending set changed')
    for key, info in review.items():
        for path in info['paths']:
            require(sha256(Path(path).read_bytes()).hexdigest()==key, 'entry changed')
    inventory.update(source=source.name, sourceHash=resources['sourceHash'], runtimeReview=review,
                     scope='Both pending entries have template mappings. Neither was run. Keep runtime review open.')
    output = root / f'entry-runtime-review-{tag}.json'
    output.write_text(json.dumps(inventory, indent=2, ensure_ascii=False)+'\n', encoding='utf8')
    print('Mapped entries',len(review),'remaining runtime checks',len(inventory['pending']))


if __name__ == '__main__':
    main()
