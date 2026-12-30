"""Check actual menu rectangles, command order and body size in a saved launch sample."""
import re
from pathlib import Path


def verify(data):
    states = {}
    for line in data.splitlines():
        match = re.fullmatch(r'(\d+) (\S+) hwnd=(\d+) adapter=(\d+) lease=(True|False) dpi=(\d+) outer=([\d,-]+) client=([\d,-]+) menu=(-?\d+)(?: visible=([\d,-]+|unavailable) foreground=(\d+))?', line)
        if match:
            _, step, hwnd, adapter, lease, dpi, outer, client, menu, visible, foreground = match.groups()
            frame = dict(hwnd=int(hwnd), adapter=int(adapter), lease=lease == 'True', dpi=int(dpi),
                         outer=tuple(map(int,outer.split(','))), client=tuple(map(int,client.split(','))),
                         menu=int(menu), items={}, visible=visible, foreground=foreground)
            states[step] = frame
            continue
        item = re.fullmatch(r'\d+ cell=(\d+) cmd=(\d+) bounds=([\d,-]+)', line)
        if item:
            index, command, rect = item.groups()
            frame['items'][int(index)] = (int(command),tuple(map(int,rect.split(','))))
    for step in ('splash','declined','presented','attached','last'):
        if step not in states:
            raise ValueError('Missing '+step)
    for stage in ('splash','declined'):
        if states[stage]['adapter'] or states[stage]['lease']:
            raise ValueError('A splash without a title cannot own controls')
    old, new = states['presented'], states['last']
    if states['splash']['hwnd'] == new['hwnd'] or old['hwnd'] != new['hwnd']:
        raise ValueError('Expected a new main window')
    if new['adapter'] != 301 or not new['lease'] or old['menu'] != 2 or new['menu'] != 6:
        raise ValueError('Missing native row or displaced menu')
    if new['outer'] != old['outer'] or new['client'][1] < old['client'][1]:
        raise ValueError('Grew outer frame or lost customer area')
    business = [new['items'][i][1] for i in (4,5)]
    original = [old['items'][i][1] for i in (0,1)]
    if [r[::2] for r in business] != [r[::2] for r in original] or business[0][1::2] != business[1][1::2]:
        raise ValueError('Native business menu moved horizontally or wrapped')
    cells = sorted((rect[0],rect[2],cmd,rect[1],rect[3]) for cmd,rect in list(new['items'].values())[:4])
    if [cell[2] for cell in cells] != list(range(61344,61348)):
        raise ValueError('Physical order must be close, minimize, zoom, title')
    if any(cell[3:] != cells[0][3:] or cell[4] > business[0][1]+1 for cell in cells):
        raise ValueError('Title slots span extra rows')
    pitch=round(new['dpi'] * 20/96)
    pad=round(new['dpi'] * 8/96)
    visible=new['visible']
    if visible == 'unavailable':
        raise ValueError('DWM bounds unavailable')
    if visible:
        left, top, right, bottom = map(int,visible.split(','))
        if right <= left or bottom <= top:
            raise ValueError('Invalid DWM bounds')
        if 'previous' in states and any(states[k]['foreground']==str(new['hwnd']) for k in ('presented','attached','previous')):
            raise ValueError('Unexpected foreground transfer to background frame')
    else:
        # Historical samples recorded only the client and outer sizes.
        left=new['outer'][0]+(new['outer'][2]-new['outer'][0]-new['client'][0])/2
    # In the LTR case the first bitmap may own the leading inset. In the
    # mirrored case USER32 can leave the space outside the command item.
    centers=[r-pitch/2-left for l,r,cmd,t,b in cells[:3]]
    expected=[dip*new['dpi']/96 for dip in (18,38,58)] if visible else [pad+(i+.5)*pitch for i in range(3)]
    if any(abs(c-target) > (0.5 if visible else 2) for c,target in zip(centers,expected)):
        raise ValueError(('Physical left margin',centers,pad,pitch))
    return dict(basis="DWM" if visible else "legacy client estimate", centers=centers, dpi=new['dpi'], heightBefore=old['client'][1], heightAfter=new['client'][1])


if __name__ == '__main__':
    import sys
    for name in sys.argv[1:]:
        print(Path(name).parent.name,verify(Path(name).read_text(encoding='utf-8-sig')))
