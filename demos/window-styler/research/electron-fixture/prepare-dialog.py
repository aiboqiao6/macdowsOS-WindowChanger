"""Extract only native dialog layout declarations, without loading the application."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re

PROPS = {'display', 'position', 'align-items', 'justify-content', 'width', 'height',
         'padding', 'box-sizing', 'min-height', 'text-align', 'font-size',
         'right', 'top', '--dialog-padding-x', '--dialog-padding-y', '--dialog-width',
         '-webkit-app-region'}
RULES = {':root', '.td-dialog', '.td-dialog__header', '.td-dialog__header h2', '.td-dialog__close'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('shared', type=Path)
    parser.add_argument('renderer', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    result, hashes = [], []
    for source in (args.shared, args.renderer):
        if source.stat().st_size > 8 << 20:
            raise ValueError('Unexpected stylesheet size')
        data = source.read_bytes()
        hashes.append(sha256(data).hexdigest())
        for block in data.decode('utf-8').split('}'):
            selector, _, content = block.rpartition('{')
            selectors = [s.strip() for s in selector.split(',')]
            for sel in selectors:
                if sel not in RULES and sel != 'body .td-dialog__close':
                    continue
                properties = []
                for item in content.split(';'):
                    prop, _, value = item.strip().partition(':')
                    if prop in PROPS and re.fullmatch(r'[-\w.%(), ]+', value, re.ASCII):
                        properties.append(f'{prop}:{value}')
                if properties:
                    result.append(sel + '{' + ';'.join(properties) + '}')
    if not any('-webkit-app-region:drag' in s for s in result) or not any(
            '-webkit-app-region:no-drag' in s for s in result):
        raise ValueError('Missing native header or interactive close declaration')
    css = '\n'.join(result) + '\n'
    args.output.write_bytes(css.encode('utf-8'))
    report = dict(sources=hashes, rules=len(result), sha256=sha256(css.encode()).hexdigest(),
                  note='Layout declarations only. Host owns the close command, content and eligibility.')
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
