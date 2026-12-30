"""Link an inventoried launcher to its DuiLib title candidates without executing it."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import runpy
import sys

here = Path(__file__).resolve().parent
read_calls = runpy.run_path(str(here / 'read-media-entry-roles.py'))['read_calls']
links = runpy.run_path(str(here / 'duilib-title/read-template-links.py'))
digest = 'f18c89e1baad9451f50d40e34bdb0fc99e6974c9d9aed96c9864bd6ae36cf62d'


def main(root, tool):
    source = root / 'entry-dispatch-20261221.json'
    raw = source.read_bytes()
    pending = json.loads(raw)['pending']
    paths = pending.pop(digest)
    name, = paths
    launcher = Path(name)
    pe, modules, lines, calls = read_calls(launcher, tool)
    if sha256(pe.raw).hexdigest() != digest or 'user32.dll' in modules:
        raise ValueError('launcher changed')
    # Distinguish the strings actually appended to the command line from
    # the unrelated UTF-16 executable name in the same resource inventory.
    route = {0x24ca: 'lea rdx,[000000014000A358h]', 0x24d1: 'lea rcx,[000000014000C690h]',
             0x24fa: 'lea rdx,[000000014000A370h]', 0x2501: 'lea rcx,[000000014000CB70h]',
             0x39a5: 'lea r12,[000000014000CB70h]', 0x39f4: 'lea r13,[000000014000C690h]',
             0x3e0f: 'mov rdx,r12', 0x3e16: 'call 0000000140002A10',
             0x3e58: 'mov rdx,r13', 0x3e5f: 'call 0000000140002A10',
             0x3e9f: 'movups xmmword ptr [rbp+00000000000000D8h],xmm0',
             0x402b: 'lea rdx,[rbp+00000000000000D8h]', 0x4049: 'call 0000000140002A10',
             0x4081: 'movups xmmword ptr [rbp+00000000000000F8h],xmm0',
             0x40e0: 'lea rcx,[rbp+00000000000000F8h]', 0x4388: 'call 0000000140003940'}
    if any(lines.get(pc) != op for pc, op in route.items()) or calls.get(0x40f9) != 'WinExec':
        raise ValueError('unexpected launch route')

    def literal(offset):
        return pe.image[offset:pe.image.index(0, offset)].decode('ascii')

    target = launcher.parent / literal(0xa370) / literal(0xa358)
    data = links['local'](target)
    contracts = links['imports'](tool, target)
    module, = [m for m, names in contracts.items()
               if {'Create@CWindowWnd', 'FindControl@CPaintManagerUI', 'OnCreate@WindowImplBase'} <= set(names)]
    inventory = links['read'](root.parent / 'duilib-confirmed-nested.json')
    rows = []
    for tag in ('groups', 'hostConfirmationRequired'):
        for group in inventory[tag]:
            for filename in group['files']:
                path = Path(filename)
                if target.parent not in path.parents or not links['file_reference'](data, path.name):
                    continue
                content = links['local'](path)
                tree = links['ET'].fromstring(content)
                kind, row = (links['scan']['classify'](tree) if tag == 'groups'
                             else links['scan']['undeclared_title'](tree))
                shape = links['scan']['signature'](row) if row is not None else ''
                if tag != 'groups':
                    skin, kind = kind, kind.tag
                    if skin[0][0] is not row:
                        shape = 'state columns: ' + ' / '.join([shape] + [
                            links['scan']['signature'](h)
                            for _, h in links['scan']['alternate_headers'](skin[0], row)])
                if kind != group.get('kind', group.get('skin')) or shape != group['shape']:
                    raise ValueError(path)
                buttons = [b.get('name') for b in row.iter('Button')] if row is not None else []
                rows.append(dict(path=filename, sha256=sha256(content).hexdigest(), shape=shape, kind=kind,
                                 declared=tag == 'groups', buttons=buttons,
                                 referenced=[b for b in buttons if b and links['reference'](data, b)]))
    counts = Counter((r['declared'], r['kind'], r['shape']) for r in rows)
    # Compare against the adapter's existing role vocabulary only. The
    # structural checks and actual command ownership still apply at runtime.
    adapter = (here.parent / 'duilib-shared-inline.cpp').read_text(encoding='utf8')
    for record in rows:
        record['roleHints'] = [name for name in record['referenced'] if 'L"' + name + '"' in adapter]
    summary = dict(files=len(rows), structures=len(counts), declared=sum(r['declared'] for r in rows),
                   withRoleHints=sum(bool(r['roleHints']) for r in rows),
                   otherActions=sorted({name for r in rows for name in r['referenced']
                                        if name not in r['roleHints']}))
    if not rows:
        raise ValueError('no referenced templates')
    resolved = {digest: dict(paths=paths, role='DuiLib window launcher', target=str(target),
                             targetHash=sha256(data).hexdigest(), module=module,
                             route=list(map(hex, route)), launch='WinExec', summary=summary, rows=rows)}
    remaining = dict(groups=len(pending), paths=sum(map(len, pending.values())))
    report = dict(source=source.name, sourceHash=sha256(raw).hexdigest(), resolved=resolved,
                  scope='Static launch route and template references only. No command ownership or live window verified.',
                  pending=pending, remaining=remaining)
    (root / 'entry-dui-dispatch-20261221.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(summary, remaining)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
