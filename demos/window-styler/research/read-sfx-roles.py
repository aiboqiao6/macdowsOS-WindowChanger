"""Read the outer and inner GUI templates of local 7-Zip SFX entries as data."""
import argparse
from collections import Counter
from datetime import datetime
from hashlib import sha256
import json
from pathlib import Path
import runpy

api = runpy.run_path(str(Path(__file__).with_name('read-packaged-ui.py')))
MIB = api['MIB']


def review(row, describe_form=None):
    path = Path(row['paths'][0])
    if not 0 < api['safe_size'](path) <= 64 * MIB:
        raise ValueError('unexpected SFX image size')
    raw = path.read_bytes()
    if sha256(raw).hexdigest() != row['sha256'].lower():
        raise ValueError('inventory image changed')
    offset = api['archive_start'](raw)
    if offset is None:
        raise ValueError('missing 7z header or CRC mismatch')
    outer = api['resource_shape'](raw, describe_form=describe_form)
    inner = api['members'](Path('C:/Program Files/7-Zip/7z.exe'), path, offset,
                           archive_limit=68 * MIB, member_limit=27 * MIB, describe_form=describe_form)
    return dict(paths=row['paths'], archiveOffset=offset, outer=outer, members=inner)


def classify(images):
    groups = {}
    frames = Counter()
    placeholders = 0
    for image in images:
        # resource_shape skips all-zero RT_DIALOG blobs. Its raw header count
        # still calls these no-caption. Only parsed children describe a layout.
        parsed = Counter()
        for dialog in image['dialogs']:
            parsed[dialog['frame']] += dialog['count']
        counts = Counter(image['templates'])
        counts.pop('streamed-form', None)
        if parsed - counts or set(counts - parsed) - {'no-caption'}:
            raise ValueError('unexplained dialog count mismatch')
        placeholders += (counts - parsed)['no-caption']
        frames.update(parsed)
        # Missing dialog resources cannot establish equivalence between binaries.
        shape = {key: image[key] for key in ('hints', 'subsystem', 'templates', 'dialogs')}
        if not image['dialogs'] or 'streamed-form' in image['templates']:
            shape['image'] = image['sha256']
        group = groups.setdefault(json.dumps(shape, sort_keys=True), [])
        group.append(image['sha256'])
    return dict(images=len(images), distinctImages=len({m['sha256'] for m in images}),
                gui=sum(m['subsystem'] == 2 for m in images), frames=dict(frames),
                zeroDialogs=placeholders,
                resourceGroups=list(groups.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path, help='shared-hosts directory or VCL inventory folder for --portable')
    parser.add_argument('output', type=Path)
    parser.add_argument('--portable', type=Path, help='portable GUI inventory instead of shared-hosts/desktop-roles.json')
    parser.add_argument('--digest', help='one portable archive SHA256')
    args = parser.parse_args()
    if args.output.exists():
        parser.error('expected a new output file')
    if args.portable:
        source = args.portable
        entries = json.loads(source.read_text(encoding='utf-8-sig'))['records']
        paths = [e['path'] for e in entries if e['sha256'] == args.digest]
        if not paths:
            parser.error('specify --digest for a known portable archive')
        known = json.loads((args.folder / 'vcl-title-roles.json').read_text(encoding='utf-8-sig'))['sources']
        form = api['script']('read-vcl-titles')['Form']

        def describe_form(raw):
            key = sha256(raw).hexdigest()
            if key in known:
                return dict(sha256=key, sameResourceAs=known[key])
            return dict(sha256=key, **form(raw).describe())

        rows = [review(dict(paths=paths, sha256=args.digest), describe_form)]
    else:
        if args.digest:
            parser.error('--digest requires --portable')
        source = args.folder / 'desktop-roles.json'
        groups = json.loads(source.read_text(encoding='utf-8-sig'))['assigned']
        rows = [review(r) for r in groups if r['role'] == '7-Zip SFX dialog']
    if not rows:
        raise ValueError('no matching entries')
    outer = classify([r['outer'] for r in rows])
    inner = classify([m for r in rows for m in r['members']])
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(dict(observedAt=datetime.now().astimezone().isoformat(),
                       inventory=sha256(source.read_bytes()).hexdigest(), outer=outer, inner=inner,
                       records=rows, layoutVerified=False, executedTargets=False),
                  stream, ensure_ascii=False, indent=2)
        stream.write('\n')
    for summary in (outer, inner):
        print(summary['images'], summary['distinctImages'], summary['frames'],
              'groups', len(summary['resourceGroups']))
    for row in rows:
        for m in [row['outer'], *row['members']]:
            print(m.get('name', 'outer'), m['machine'], m['subsystem'], m['templates'],
                  m['hints'], 'shapes', len(m['dialogs']))


if __name__ == '__main__':
    main()
