"""Compare two existing guarded Qt viewer captures. No target process is started."""
import argparse
from hashlib import sha256
import json
from pathlib import Path


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(file):
    return sha256(file.read_bytes()).hexdigest()


def read(folder, stock):
    launch = json.loads((folder / 'launch.json').read_text(encoding='utf-8-sig'))
    data = json.loads((folder / 'windows.json').read_text(encoding='utf-8-sig'))
    c = data['cycle']
    n = c['normal']
    stream = c['composition']
    frames, ref = stream['frames'], stream['reference']
    pid = launch['pid']
    require(launch['interactive'] and not launch['exit'] and launch['events'] == ['opened', 'closed'] and
            pid == data['pid'] and launch['qt'] == data['qt'] and data['ready'] and not data['adapterProbe'] and
            f'viewer-guard={pid}' in (folder / 'desktop.log').read_text().splitlines(), 'unverified sample process')
    require(c['framesOnly'] and c['activationGuard'] and not c['activated'] and c['firstTitle'] and
            c['visibleAtStreamStart'] and not c['paintsBeforeStream'] and not c['badPaints'] and
            0 < c['paintsBeforeUpdate'] < c['paintsBeforeReference'] and not stream['failed'] and
            n['valid'] and not n['max'] and not n['min'] and 'msaaMaxResult' not in n, 'title observation failed')
    require(bool(c.get('stockFrames')) == stock and c['localPlugin'] != stock and
            bool(data.get('hostPlugin')) != stock and n['systemTitle'] == stock and
            n['msaaActive'] == ([2, 3, 5] if stock else []) and
            (c['originalPaints'] >= 3 if stock else c['originalPaints'] == 0), 'title ownership mismatch')
    require(1 < c['framesBeforeUpdate'] < len(frames) and
            all(int(a['tick']) < int(b['tick']) for a, b in zip(frames, frames[1:])), 'missing ordered repaint')
    require(all(f['size'] == ref['size'] for f in frames) and
            len({f['digest'] for f in frames[1:]}) == 1 and len(frames[1]['digest']) == 64 and
            all(f['opaque'] > 0 for f in frames[1:]), 'unstable title content')
    require(all(f['ink'] == ref['ink'] and f['starts'] == ref['starts'] and
                bool(f['brightRight']) == stock for f in frames[1:]), 'unexpected original or replacement pixels')
    require(not any(ref['ink']) if stock else min(ref['ink']) >= 20 and ref['starts'] == sorted(ref['starts']),
            'missing representative control colors')
    require(launch['sha256']['WindowChangerSample.png'] == digest(folder / 'profile/WindowChangerSample.png'),
            'sample changed')
    return launch, data, frames


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stock', 'attached', 'release', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    stock, plain, before = read(args.stock, True)
    active, styled, after = read(args.attached, False)
    require(stock['application'] == active['application'] and stock['qt'] == active['qt'], 'different viewer')
    for key in (Path(stock['application']).name, 'Qt5Core.dll', 'Qt5Gui.dll', 'Qt5Widgets.dll', 'WindowChangerSample.png'):
        require(stock['sha256'][key] == active['sha256'][key], 'different fixture or runtime')
    plugin = args.release / 'host/qt-5.15.2/generic/WindowChangerMdi.dll'
    require(digest(plugin) == active['sha256'][plugin.name], 'different packaged title implementation')
    for key in ('bar', 'root', 'frameGaps'):
        require(plain['cycle']['normal'][key] == styled['cycle']['normal'][key], 'different title geometry')
    first = {k: v for k, v in before[0].items() if k != 'tick'}
    require(first == {k: v for k, v in after[0].items() if k != 'tick'} and len(first['digest']) == 64 and
            0 < first['maxAlpha'] < 255 and first['nonempty'] and not first['opaque'] and not any(first['ink']),
            'unmatched initial surface')
    require(before[1]['digest'] != after[1]['digest'], 'expected different caption content')
    # The compositor includes translucent edges even with the original
    # buttons. Retain the absolute Qt test independently of the paired check.
    for key in ('size', 'nonempty', 'opaque', 'partialRows', 'incompleteRows', 'maxAlpha'):
        require(all(f[key] == before[1][key] for f in before[1:] + after[1:]), 'different content coverage')
    def summary(frames, data):
        reference = data['cycle']['composition']['reference']
        return dict(delivered=len(frames), firstContentMs=(int(frames[1]['tick']) - int(frames[0]['tick'])) / 10000,
                    contentFrames=len(frames)-1, title=frames[1], referenceOpaque=reference['opaque'],
                    contentMeetsQtOpacity=all(f['opaque'] >= reference['opaque'] * .98 for f in frames[1:]))
    files = [plugin, Path(__file__), Path(__file__).with_name('viewer-stream.h')]
    for folder in (args.stock, args.attached):
        files.extend(folder / name for name in ('launch.json', 'windows.json', 'desktop.log', 'profile/WindowChangerSample.png'))
        observer = folder.parent / 'build/plugins/generic/TitleSurvey.dll'
        require(digest(observer) == (stock if folder == args.stock else active)['sha256'][observer.name],
                'observer changed')
        files.append(observer)
    report = dict(initialSurface=first, stock=summary(before, plain), attached=summary(after, styled),
                  sameInitialPixels=True, sameContentCoverage=True, stableContentAcrossUpdate=True, continuousCompositionVerified=False,
                  scope='Delivered title frames only. No statement about dropped frames or other startup paths.',
                  sha256={p.as_posix(): digest(p) for p in files})
    with args.output.open('x', encoding='utf-8') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')
    print('Matched initial surface', first['digest'], 'content frames', len(before)-1, len(after)-1)


if __name__ == '__main__':
    main()
