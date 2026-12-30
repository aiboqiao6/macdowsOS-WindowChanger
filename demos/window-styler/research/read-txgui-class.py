"""Trace GF title member references without executing the window class or opening a host."""
import argparse
import json
import re
import runpy
from collections import Counter
from pathlib import Path, PureWindowsPath
from xml.etree import ElementTree as ET

source = runpy.run_path(str(Path(__file__).with_name('read-txgui-xml.py')))
sha = source['sha']


def methods(raw):
    # Accept only simple member calls in the observed setters. Reject a changed
    # grammar rather than inferring that indirect access is safe to reparent.
    result = {}
    current = None
    for line in raw.decode('utf-8-sig').splitlines():
        line = line.strip()
        if not line:
            continue
        declaration = re.fullmatch(r'function\s+(\w+)\(self,\s*(\w+)\)', line)
        call = re.fullmatch(r'self\.(\w+):(\w+)\(((?:not )?\w+)?\)', line)
        if current is None and declaration and declaration[1] not in result:
            current, argument = declaration.groups()
            result[current] = []
        elif current and line == 'end':
            current = None
        elif current and call and call[3] in (None, argument, 'not ' + argument):
            result[current].append(dict(member=call[1], method=call[2], inverted=call[3] == 'not ' + argument))
        else:
            raise ValueError('unclassified template class statement')
    if current or not result or not all(result.values()):
        raise ValueError('incomplete template class')
    return result


def xml(raw):
    if b'<!DOCTYPE' in raw.replace(b'\0', b'').upper():
        raise ValueError('unsupported document')
    return ET.fromstring(raw)


def inspect(report):
    if report['errors']:
        raise ValueError('unresolved input')
    templates, bodies, archives = {}, {}, {}
    counts = Counter()
    for host in report['hosts']:
        if not host['archives']:
            counts['withoutResources'] += 1
            continue
        tables = {}
        for info in host['archives']:
            path = Path(host['directory']) / info['file']
            size = source['local_size'](path)
            if size > source['rdb']['MAX_SIZE']:
                raise ValueError('archive too large')
            raw = path.read_bytes()
            digest = sha(raw)
            if len(raw) != size or digest != info['sha256']:
                raise ValueError('changed inventory input')
            if digest not in archives:
                table = {}
                for name, view in source['rdb']['resources'](raw):
                    normalized = PureWindowsPath(name)
                    if normalized.suffix.lower() not in ('.xml', '.lua'):
                        continue
                    if normalized in table or len(view) > 4 << 20:
                        raise ValueError('duplicated or oversized resource')
                    table[normalized] = bytes(view)
                archives[digest] = table
            tables[info['file']] = archives[digest]

        def original(item):
            raw = tables[item['archive']][PureWindowsPath(item['resource'])]
            if sha(raw) != item['sha256']:
                raise ValueError('stale resource index')
            return xml(raw)

        for item in host['templates']:
            template, = (node for node in original(item).iter('Template') if node.get('name') == item['name'])
            file = PureWindowsPath(item['resource']).with_name(template.attrib['classfile'])
            script = tables[item['archive']][file]
            key = item['sha256'] + '/' + sha(script)
            if key not in templates:
                calls = methods(script)
                members = {entry['member'] for group in calls.values() for entry in group}
                system, = (node for node in template if node.tag == 'IGFSysButton')
                children = [dict(name=node.get('name'), kind=node.tag, referenced=node.get('name') in members,
                                 locationDeclared='location' in node.attrib, anchor=node.get('anchor')) for node in template]
                if not members.issubset({child['name'] for child in children}):
                    raise ValueError('unknown template member')
                templates[key] = dict(template=item['name'], resource=item['resource'], script=str(file),
                                      children=children, methods=calls, systemMember=system.get('name'),
                                      directSystemAccess=system.get('name') in members,
                                      hosts=[])
            templates[key]['hosts'].append(host['hostSha256'])
            counts['templateOccurrences'] += 1

        for w in host['windows']:
            if w['explicitlyOff']:
                counts['explicitlyOff'] += 1
                continue
            if not w['properties'].get('sysButtonConfig'):
                counts['unresolvedButtonConfig'] += 1
                continue
            counts['configuredWindows'] += 1
            root, = (node for node in original(w).iter(w['kind']) if node.get('name') == w['name'])
            roles = {k: w['properties'].get(k) for k in source['flags']}
            # Only the client subtree is examined here. Child labels like
            # Cancel/Exit cannot establish a link to a template command.
            nodes = list(root.iter())[1:]
            buttons = [dict(kind=n.tag, name=n.get('name')) for n in nodes if n.tag.endswith('Button')]
            key = (w['sha256'], w['name'], tuple(roles.values()), tuple(w['buttonConfigs']))
            if key not in bodies:
                bodies[key] = dict(resource=w['resource'], sha256=w['sha256'], name=w['name'], roles=roles,
                                   buttonConfigs=w['buttonConfigs'], directChildren=[n.tag for n in root],
                                   clientButtons=buttons, systemGroups=sum(n.tag == 'IGFSysButton' for n in nodes),
                                   hosts=[])
            bodies[key]['hosts'].append(host['hostSha256'])
    counts.update(uniqueTemplates=len(templates), uniqueBodies=len(bodies), uniqueArchives=len(archives),
                  clientButtonDeclarations=sum(len(b['clientButtons']) for b in bodies.values()))
    if sum(counts[k] for k in ['configuredWindows', 'explicitlyOff', 'unresolvedButtonConfig']) != report['summary']['declarations']:
        raise ValueError('unaccounted declaration')
    return dict(summary=dict(counts), templateClasses=templates, bodies=list(bodies.values()),
                runtimeVerified=False, automaticMount=False,
                scope='Static declarations and direct class references only. No link to a live command is inferred.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('report', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    raw = args.report.read_bytes()
    result = inspect(json.loads(raw.decode('utf-8-sig')))
    result.update(reportSha256=sha(raw), readerSha256=sha(Path(__file__).read_bytes()))
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(result, out, indent=2, ensure_ascii=False)
        out.write('\n')
    print(result['summary'])
