"""Match a saved GF tree to installed split-pane declarations, without starting the application."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import runpy

gf = runpy.run_path(str(Path(__file__).with_name('read-txgui-titles.py')))
roles = {'close-intent': 'close', 'minimize-intent': 'minimize', 'maximize-or-restore-intent': 'maximize'}


def saved_rows(report):
    intents = {s['identity']: roles[s['tooltipIntent']] for s in report['captionHitSamples']
               if s.get('tooltipIntent') in roles}
    paths = list(gf['visit'](report['tree']))
    declared = [p[-1] for p in paths if 'declaredCaptionIntent' in p[-1]]
    if declared:
        # Do not mix old strip samples with a newer tree's direct hit evidence.
        intents = {n['identity']: roles[n['declaredCaptionIntent']] for n in declared
                   if n['declaredCaptionIntent'] in roles and n.get('captionHitIdentity') == n['identity']
                   and n.get('visible') and n.get('enabled')}
    for path in paths:
        if len(path) < 3:
            continue
        root, title, group = path[-3:]
        if [n['frameworkType'] for n in (root, title, group)] != ['IGFFrame', 'IGFFrame', 'IGFStackPanel']:
            continue
        if len(title['children']) != 2 or not all(n['frameworkType'] == 'IGFStackPanel' for n in title['children']):
            continue
        order = [intents.get(n['identity'], 'other') for n in group['children']]
        if not all(order.count(r) == 1 for r in roles.values()) or title['margin'][0] <= 0:
            continue
        other = next(n for n in title['children'] if n is not group)
        for side in root['children']:
            if side is title or side['frameworkType'] != 'IGFFrame' or side['rect'][0] != root['rect'][0]:
                continue
            if side['rect'][2] != title['rect'][0]:
                continue
            for header in side['children']:
                if header['frameworkType'] != 'IGFStackPanel' or not header['visible']:
                    continue
                if not (title['rect'][1] <= header['rect'][1] < header['rect'][3] <= title['rect'][3]):
                    continue
                yield dict(root=root['identity'], title=title['identity'], sidebar=side['identity'],
                           header=header['identity'], content=other['identity'], commands=group['identity'],
                           contentFirst=title['children'][0] is other, contentItems=len(other['children']),
                           evidence='declared-and-hit' if declared else 'legacy-samples',
                           commandSlots=order, titleBounds=title['rect'], headerBounds=header['rect'])


def declared_rows(inventory, observed):
    for group in inventory['groups']:
        commands = group['commandParent']
        by_name = dict(zip(group['buttons'], group['roles']))
        if [by_name.get(k, 'other') for k in commands['members']] != observed['commandSlots']:
            continue
        parent = group['row']
        if parent.get('anchor') != 'TOPLEFT,RIGHT' or commands.get('anchor') != 'RIGHTCENTER':
            continue
        if not any(len(s['members']) == observed['contentItems'] for s in group['otherStacks']):
            continue
        for source in inventory['sources'][group['layout']]:
            path = Path(source['file'])
            if not path.is_file() or path.stat().st_size > gf['MAX_SIZE']:
                continue
            for name, data in gf['layouts'](path.read_bytes()):
                if name == source['resource'] and sha256(data).hexdigest() == group['layout']:
                    yield dict(**source, sha256=group['layout'], row=parent['id'],
                               contentFirst=parent['members'][0] != commands['id'],
                               preserve=group['preserve'], commandGroup=commands['id'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('tree', 'inventory', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    report, inventory = [json.loads(p.read_text(encoding='utf-8-sig')) for p in (args.tree, args.inventory)]
    if not report['treeComplete'] or report['layoutModified'] or not report['captionHitProfileVerified']:
        raise ValueError('expected a complete unmodified tree with original caption samples')
    matches = [dict(observation=row, declarations=list(declared_rows(inventory, row)))
               for row in saved_rows(report)]
    result = dict(scope='Past runtime tree and current installed resource only. No live handoff or click verified.',
                  tree=str(args.tree), nodes=report['nodes'], treeSha256=sha256(args.tree.read_bytes()).hexdigest(),
                  inventory=str(args.inventory), matches=matches)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print('saved rows', len(matches), 'compatible declarations', sum(len(m['declarations']) for m in matches))


if __name__ == '__main__':
    main()
