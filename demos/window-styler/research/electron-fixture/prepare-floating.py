from pathlib import Path
import sys
import re

# Copy just the original layout rules. Never import the renderer bundle or
# resolve any of its media resources in the isolated Electron fixture.
source, dest = map(Path, sys.argv[1:])
selectors = {
    '.xmpc-player', '.xmpc-player.is-hover .xmpc-player__header',
    '.xmpc-player__header', '.xmpc-player__header h1', '.xmpc-player__body',
    '.xmpc-player.is-popup .xmpc-player-operate',
    '.xmpc-player.is-popup .xmpc-player-operate__button',
    '.xmpc-player-operate', '.xmpc-player-operate__button',
}
rules = [r.strip() + '}' for r in source.read_text(encoding='utf8').split('}')
         if r.strip().split('{')[0] in selectors]
if len(rules) != len(selectors) or {r.split('{')[0] for r in rules} != selectors or any(
        r.count('{') != 1 or re.search(r'url\s*\(|@|\\', r, re.I) for r in rules):
    raise ValueError('Unrecognized title styles')
dest.write_text('\n'.join(rules), encoding='utf8')
