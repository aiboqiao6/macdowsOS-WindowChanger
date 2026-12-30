"""Check positive frameless signatures independently of process and app names."""
from pathlib import Path
from runpy import run_path

desktop = run_path(str(Path(__file__).with_name('device-owner-report.py')))['desktop']
cases = [
    ('Tauri Window', ['WRY_WEBVIEW'], '01/02'), ('Tauri Window', [], ''),
    ('Chrome_WidgetWin_1', [], '04/05/06'), ('ApplicationFrameWindow', [], '14'),
    ('Frame', ['Microsoft.UI.Content.DesktopChildSiteBridge'], '16'),
    ('Frame', ['Windows.UI.Composition.DesktopWindowContentBridge'], '15'),
    ('Frame', ['NetUIHWND'], '25'), ('Qt6111QWindowIcon', [], '20/21'),
    ('HwndWrapper[any]', [], '17'), ('WindowsForms10.Window.42', [], '18'),
    ('Avalonia-X', [], '19'), ('TXGuiFoundation', [], '24'), ('SunAwtFrame', [], '26'),
    ('SunAwtDialog', [], '26'), ('FLUTTER_RUNNER_WIN32_WINDOW', [], '27'),
    ('TkTopLevel', [], '28'), ('Overlay', ['Button'], ''), ('Other', ['MDIClient'], ''),
]
for name, children, expected in cases:
    row = dict(ClassName=name, ChildPaths=children, FrameStyle='80000000:00000000', Visible=True, CloakFlags=0)
    status, groups, note = desktop(row, {}, True)
    assert groups == expected and status != '自动候选', (row, status, groups, note)
    for override in [dict(Visible=False),dict(CloakFlags=1),dict(FrameStyle='80000000:08000000')]:
        assert desktop({**row, **override}, {}, True)[:2] == ('非标题候选', '')
    print('PASS',name,groups or 'unassigned')
print('PASS',len(cases),'signatures and',3*len(cases),'visibility exclusions')
