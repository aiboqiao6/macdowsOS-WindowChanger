"""Check unresolved GUI groups for statically linked window classes and Tk launch chains."""
import argparse
import hashlib
import json
from pathlib import Path
import re

# Report markers separately. A single incidental reference is not a title layout.
FAMILIES = {
    'MFC': ('CWinApp', 'CWnd', 'CFrameWnd', 'CDialog', 'CDialogEx', 'AfxWnd', 'AfxFrameOrView', 'AfxControlBar', 'CMFCRibbonBar'),
    'WTL/ATL': ('CFrameWindowImpl', 'CDialogImpl', 'CWindowImpl', '@WTL@@', '@ATL@@', 'ATL:AxWin', 'WTL_Window'),
    'wxWidgets': ('wxTopLevelWindow', 'wxWindow@', 'wxFrame@', 'wxDialog@', 'wxWidgets', 'wxWindowClass'),
    'Qt': ('QMainWindow', 'QWidget', 'QDialog', 'QApplication', 'QQuickWindow', 'QWindowSystemInterface'),
    'Delphi/LCL': ('TApplication', 'TCustomForm', 'TCustomControl', 'TWinControl', 'TScreen', 'TForm', 'TCustomFrame', 'TApplicationProperties'),
    'DuiLib': ('CWindowWnd', 'CControlUI', 'CPaintManagerUI', 'CHorizontalLayoutUI', 'CDialogBuilder'),
    'Chromium': ('Chrome_WidgetWin_', 'Chrome_RenderWidgetHostHWND', 'Chromium_WidgetWin_', 'CefBrowser', 'CefWindow', 'CefInitialize'),
    'Tk': ('TkTopLevel', 'Tk_Main', 'wish.exe', 'tk86.dll', 'TkChild'),
    'Java': ('SunAwtFrame', 'jvm.dll', 'JNI_CreateJavaVM', 'javaw.exe', 'javax/swing/'),
    'Win32 shell': ('PropertySheetW', 'CreatePropertySheetPageW', 'TaskDialogIndirect', 'DialogBoxParamW', 'DialogBoxIndirectParamW', 'CreateDialogParamW', 'CreateDialogIndirectParamW'),
    'XAML': ('Windows.UI.Xaml', 'Microsoft.UI.Xaml', 'DesktopWindowXamlSource', 'XamlControlsResources'),
    'DirectUI': ('DirectUI::', '@DirectUI@@', 'DirectUIHWND', 'DUIXmlParser', 'CreateDUINativeHWND'),
    'SWT': ('org/eclipse/swt', 'SWT_Window0', 'SWT_Window'),
    'Windows Forms': ('System.Windows.Forms', 'WindowsForms10.', 'System.Windows.Forms.Form'),
    'WPF': ('PresentationFramework', 'HwndWrapper[', 'System.Windows.Window', 'System.Windows.Controls'),
    'Sciter': ('SciterWindow', 'SciterCreateWindow', 'SciterClassName', 'SciterLoadFile', 'SciterAPI'),
    'Go GUI': ('github.com/lxn/walk', 'github.com/wailsapp', 'fyne.io/fyne', 'github.com/ying32/govcl'),
    'AutoIt': ('AutoIt v3', 'AutoIt3GUI', 'AutoItWin', 'AutoIt Error', 'AU3!EA06'),
    'NSIS': ('NullsoftInst', 'NSIS Error', 'Nullsoft Install System', '#32770'),
    'Inno Setup': ('Inno Setup Setup Data', 'Inno Setup Messages', 'TSetupForm', 'TWizardForm'),
    'AutoHotkey': ('AutoHotkeyGUI', 'AutoHotkeySC', 'AutoHotkey', 'ahk_class'),
}
ENCODED = {name: [(s, s.encode(), s.encode('utf-16le')) for s in group] for name, group in FAMILIES.items()}


def tk_script(path, raw):
    # Require both a launcher pointing at wish and a matching sibling script.
    if any(s.encode('utf-16le') not in raw for s in ('wish.exe', path.name, path.stem + '\0')):
        return
    for root in ('mingw64', 'mingw32'):
        if (root.upper() + '\\bin').encode('utf-16le') not in raw:
            continue
        directory = path.parent.parent / root / 'bin'
        script = directory / path.stem
        host = directory / 'wish.exe'
        if not all(p.is_file() and not p.is_symlink() and p.stat().st_size < 8 << 20 for p in (script, host)):
            continue
        source = script.read_bytes()
        if not re.search(rb'(?m)^exec wish "\$0"', source[:1024]):
            continue
        return dict(script=str(script), host=str(host), scriptHash=hashlib.sha256(source).hexdigest(),
                    hostHash=hashlib.sha256(host.read_bytes()).hexdigest(),
                    wm={s: len(re.findall(rb'(?m)^\s*wm\s+' + s.encode() + rb'\s+', source))
                        for s in ('title', 'protocol', 'transient', 'overrideredirect')})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inventory', type=Path)
    parser.add_argument('report', type=Path)
    parser.add_argument('--known', nargs='*', type=Path, default=[])
    parser.add_argument('--new-deep', action='store_true',
                        help='Skip baseline groups already reviewed in the directory batch')
    args = parser.parse_args()
    groups = json.loads(args.inventory.read_text('utf-8-sig'))['unresolvedGroups']
    if args.new_deep:
        groups = [g for g in groups if 'base' not in g['batches']]
    known = {m['sha256'] for f in args.known for m in json.loads(f.read_text('utf-8-sig'))['matched']}
    report = dict(excluded=[], checked=0, unreadable=[], matches=[],
                  scope='Static class and script hints only. No title ownership or adaptation inferred.')
    for group in groups:
        digest = group['sha256']
        if digest in known:
            report['excluded'].append(digest)
            continue
        for name in group['paths']:
            path = Path(name)
            try:
                if not path.is_absolute() or path.drive.startswith('\\\\') or path.is_symlink() or path.stat().st_size > 512 << 20:
                    continue
                raw = path.read_bytes()
                if hashlib.sha256(raw).hexdigest() != digest:
                    continue
                link = tk_script(path, raw)
            except OSError:
                continue
            report['checked'] += 1
            matches = {}
            for family, patterns in ENCODED.items():
                hits = [s for s, a, w in patterns if a in raw or w in raw]
                if hits:
                    matches[family] = hits
            if matches or link:
                report['matches'].append(dict(sha256=digest, path=str(path), markers=matches, tk=link))
            break
        else:
            report['unreadable'].append(digest)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', 'utf-8')


if __name__ == '__main__':
    main()
