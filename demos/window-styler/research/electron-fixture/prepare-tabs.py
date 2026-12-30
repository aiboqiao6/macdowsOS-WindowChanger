"""Read the tab header's layout declarations only, without unpacking or running an app."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import struct

SELECTORS = {'.tab-page-header', '.tab-page-header .tab-page-left-icon',
             '.tab-page-header .tab-bar', '.tab-page-header .tab-bar .tab-item-box',
             '.tab-page-header .tab-win-icon', '.tab-page-header .tab-win-icon .win-icon-box'}
PROPERTIES = {'display', 'flex', 'width', 'height', 'padding-top', 'padding-left', 'margin-right',
              '-webkit-app-region', 'justify-content', 'align-items', 'position'}


def styles(files, prefix=''):
    for key, info in files.items():
        if 'files' in info and key not in ('node_modules', 'extensions'):
            yield from styles(info['files'], prefix + key + '/')
        elif key.endswith('.css') and not info.get('unpacked') and 'offset' in info:
            yield prefix + key, int(info['offset']), info['size']


def layout(css):
    rules = {}
    for block in css.split('}'):
        selector, _, declarations = block.rpartition('{')
        selector = selector.strip()
        if selector not in SELECTORS:
            continue
        for pair in declarations.split(';'):
            name, _, value = pair.partition(':')
            if name.strip() in PROPERTIES and re.fullmatch(r'[-\w. %]+', value, re.ASCII):
                rules.setdefault(selector, {})[name.strip()] = value.strip()
    if rules.keys() == SELECTORS:
        return ''.join(selector + '{' + ';'.join(k + ':' + v for k, v in rule.items()) + '}\n'
                       for selector, rule in rules.items())


def extract(archive, output):
    length = archive.stat().st_size
    with archive.open('rb') as source:
        tag, size, section, count = struct.unpack('<IIII', source.read(16))
        if tag != 4 or section + 4 != size or not 0 < count <= size - 8 <= 8 << 20 or size + 8 > length:
            raise ValueError('Expected a bounded ASAR header')
        entries = json.loads(source.read(count))['files']
        for path, offset, n in styles(entries):
            if not (0 < n <= 8 << 20 and offset >= 0 and offset + 8 + size + n <= length):
                continue
            source.seek(8 + size + offset)
            raw = source.read(n)
            filtered = layout(raw.decode('utf-8', 'ignore'))
            if not filtered:
                continue
            output.write_bytes(filtered.encode('utf-8'))
            result = dict(entry=path, stylesheetSha256=sha256(raw).hexdigest(),
                          layoutSha256=sha256(filtered.encode('utf-8')).hexdigest(),
                          rules=len(SELECTORS), note='Layout declarations only. Runtime DOM and roles not inferred.')
            output.with_suffix('.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
            return
    raise ValueError('Expected tab layout was not found')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    extract(args.archive, args.output)
