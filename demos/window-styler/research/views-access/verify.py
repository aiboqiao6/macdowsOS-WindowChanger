"""Check new and retired commands separately. No fixture name is used in product code."""
import re, sys
from pathlib import Path

def verify(base, mode):
    case = base / (mode + '-complete')
    assert 'child-exit=0; timed-out=0; inactive=1' in (case / 'desktop.log').read_text('utf-8-sig')
    text = (case / 'result.log').read_text('utf-8-sig')
    assert 'candidate=1 attached=1' in text and 'Error' not in text
    assert text.rstrip().endswith('end') and 'close=1\nrestored=1' in text
    assert re.findall(r'clicked=(\d+) close=(\d+)', text) == [('1','0'),('2','0'),('3','0')]
    assert 'bar=0 lease=0 zoom=0' in text
    if mode == 'legacy' or 'frameChildren=' in text:
        assert re.findall(r'frameChildren=(\d+)', text) == ['1','2']
    states = [l for l in text.splitlines() if l.startswith(' dpi=') and 'bar=1 lease=1' in l]
    assert len(states) == 3
    for i, line in enumerate(states):
        assert line.count(' hit=2') == 3 and 'zoom='+str(int(i==1)) in line
        dpi = int(re.search('dpi=(\\d+)',line)[1])
        coords = [int(v) for v in re.findall(r'lamp=(\d+),',line)]
        cell = (20*dpi+48)//96
        assert len(coords)==3 and coords == [coords[0]+k*cell for k in range(3)]
        if i!=1:
            assert abs(coords[0]-(8*dpi+48)//96-cell//2)<=2, coords
    walks = text.split('walk \n')[1:]
    assert len(walks)==4
    for i, log in enumerate(walks):
        assert 'invoked=' in log and 'True True Allowed button' in log and 'ControlType.Edit' in log
        commands = [l for l in log.splitlines() if 'ControlType.Button' in l and 'Allowed button' not in l]
        if i<3:
            assert len(commands)==3 and all('Win32 Button' in x and 'True True' in x for x in commands),commands
            assert 'WinCaptionButton' not in log
            assert [x.split()[-1] for x in commands]==['Close','Minimize','Restore' if i==1 else 'Maximize']
        else:
            assert len(commands)==(4 if mode=='uia' else 3) and all('Win32 Button' not in x for x in commands)
            assert all('True True' in x for x in commands)
    return dict(states=3, activeLamps=3, retiredCommandsVisible=0, restoredControls=len(commands),
                bodyClicks=3, cancelledClose=1, cachedClient='frameChildren=2' in text, dpi=dpi)

if __name__=='__main__':
    for name in ('uia','legacy'):
        print(name,verify(Path(sys.argv[1]),name))
