"""Read-only SFML import checks. Run on Windows, no SDK required."""
from pathlib import Path
import runpy
from unittest.mock import patch
from types import SimpleNamespace

desktop = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-runtime-roles.py'))['desktop_roles']
role = 'SFML 2 RenderWindow'


def classify(ctor, event, graphics='sfml-graphics-2.dll', window='sfml-window-2.dll', imports=True):
    data = ctor + b'\0' + event + b'\0'
    listing = f'    {graphics}\n        1C {ctor.decode()}\n    {window}\n        82 {event.decode()}\n'
    with patch('subprocess.run', return_value=SimpleNamespace(stdout=listing.encode() if imports else b'')):
        r = desktop(data, Path('sample.exe'), 'dumpbin')
    if r:
        assert r['layoutVerified'] is False
        return r['role']


if __name__ == '__main__':
    x64 = b'??0RenderWindow@sf@@QEAA@XZ'
    poll = b'?pollEvent@Window@sf@@QEAA_NAEAVEvent@2@@Z'
    assert classify(x64, poll) == role
    assert classify(b'??0RenderWindow@sf@@QAE@XZ', b'?pollEvent@WindowBase@sf@@QAE_NAAVEvent@2@@Z') == role
    assert classify(x64, poll, imports=False) is None
    assert classify(x64, poll, window='unrelated.dll') is None
    assert classify(x64, poll, graphics='sfml-window-2.dll') is None
    assert classify(x64, b'?pollEvent@Window@sf@@QAE_NAAVEvent@2@@Z') is None
    assert classify(b'RenderWindow@sf@@', poll) is None
    assert classify(x64, b'pollEvent@Window') is None
    print('PASS 2 contracts, 6 incomplete or unrelated combinations')
