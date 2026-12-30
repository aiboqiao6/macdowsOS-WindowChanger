"""Screen deduplicated stock dialogs with the production probe. No attachment or application startup."""
import argparse
from collections import Counter
import ctypes as ct
from ctypes import wintypes as wt
from hashlib import sha256
import json
from pathlib import Path
import runpy
import struct

api = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-packaged-ui.py'))
stock = {'sysdatetimepick32', 'nativefontctl', 'msctls_netaddress', 'sysipaddress32', 'msctls_hotkey32', 'sysmonthcal32', 'msctls_trackbar32', 'scrollbar', 'sysanimate32', 'richedit20a', 'button', 'static', 'listbox', 'combobox', 'edit', 'richedit20w', 'richedit50w', 'syslink', 'systabcontrol32',
         'syslistview32', 'msctls_progress32', 'systreeview32',
         'comboboxex32', 'msctls_updown32', 'toolbarwindow32'}
user = ct.WinDLL('user32', use_last_error=True)
dialog_proc = ct.WINFUNCTYPE(ct.c_ssize_t, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)
viewer = dialog_proc(lambda h, msg, w, l: 0)
user.CreateDialogIndirectParamW.argtypes = [wt.HINSTANCE, ct.c_void_p, wt.HWND, dialog_proc, wt.LPARAM]
user.CreateDialogIndirectParamW.restype = wt.HWND
user.GetDesktopWindow.restype = wt.HWND
user.DestroyWindow.argtypes = [wt.HWND]
user.SetPropW.argtypes = [wt.HWND, wt.LPCWSTR, wt.HANDLE]
user.RemovePropW.argtypes = [wt.HWND, wt.LPCWSTR]
user.RemovePropW.restype = wt.HANDLE


class Context(ct.Structure):
    _fields_ = [('size', wt.DWORD), ('abi', wt.DWORD), ('window', wt.HWND),
                ('owner', wt.HWND), ('adapter', ct.c_size_t)]


def screen(raw, probe, module):
    meta = api['dialogs']['describe'](raw)
    if not meta['frame'].startswith('system-caption'):
        return meta['frame']
    if meta['host'] != '#32770' or set(meta['children']) - stock:
        return 'custom'
    # Keep the template and original child styles. Suppress WS_VISIBLE on the root only.
    data = bytearray(raw)
    index = 15 if data.startswith(b'\x01\x00\xff\xff') else 3
    data[index] &= ~0x10
    if data[index] & 0x40:
        return 'embedded-page'
    buffer = ct.create_string_buffer(bytes(data))
    h = user.CreateDialogIndirectParamW(module, buffer, None, viewer, 0)
    if not h:
        return 'create-error-' + str(ct.get_last_error())
    key = 'Macdows.WindowStyler.PendingShow.v1'
    try:
        owner = user.GetDesktopWindow()
        if not user.SetPropW(h, key, owner):
            raise ct.WinError(ct.get_last_error())
        rc = probe(ct.byref(Context(ct.sizeof(Context), 0x10000, h, owner, 301)))
        return {0: 'candidate', 50: 'unmatched'}.get(rc, 'probe-error-' + str(rc))
    finally:
        user.RemovePropW(h, key)
        user.DestroyWindow(h)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('sets', 'adapter', 'output'):
        parser.add_argument(name, type=Path)
    parser.add_argument('--export', '--compound', dest='export', type=Path, metavar='DIRECTORY',
                        help='Read a companion-dialogs inventory and export unique stock dialogs for replay')
    parser.add_argument('--family', choices=['compound', 'rich-edit', 'tab-tool', 'edit-help', 'list-tool', 'stock'], default='compound',
                        help='Select a control family when exporting companion dialogs')
    args = parser.parse_args()
    if args.family != 'compound' and not args.export:
        parser.error('--family needs a companion export directory (--export)')
    report = json.loads(args.sets.read_text(encoding='utf8'))
    if args.export:
        wanted = {'comboboxex32', 'msctls_updown32', 'toolbarwindow32'}
        if args.family == 'stock':
            wanted = stock
        elif args.family == 'rich-edit':
            wanted = {'richedit50w'}
        elif args.family == 'tab-tool':
            wanted = {'systabcontrol32'}
        elif args.family == 'edit-help':
            wanted = {'edit'}
        elif args.family == 'list-tool':
            wanted = {'listbox'}
        unique = {}
        for row in report['templates']:
            kinds = set(row['children'])
            if row['menu'] or not kinds <= stock or (args.family != 'stock' and not kinds & wanted):
                continue
            if args.family == 'edit-help' and not int(row['ex'], 16) & 0x400:
                continue
            if args.family in ('tab-tool', 'list-tool') and not int(row['ex'], 16) & 0x80:
                continue
            key = (row['style'], row['ex'], tuple(sorted(row['children'].items())), row['customButtons'])
            # The inventory already distinguishes child styles. Do not collapse
            # distinct styles just because their class counts are identical.
            unique.setdefault(row['sha256'] if args.family == 'stock' else key, row)
        if not unique:
            raise ValueError('No matching dialog templates')
        args.export.mkdir(parents=True)
        rows = sorted(unique.values(), key=lambda row: int(row['ex'], 16) & 0x400000)
        report = dict(templates={r['sha256']: r for r in rows},
                      sets=[dict(resources=[r['sha256']], entries=[dict(paths=[r['path']])]) for r in rows])
    rich = ct.WinDLL('riched20.dll')
    if any("richedit50w" in r.get("children", {}) for r in report["templates"].values()):
        modern_rich = ct.WinDLL("msftedit.dll", winmode=0x800)
    common = ct.WinDLL('comctl32.dll')
    # Include ICC_DATE_CLASSES, ICC_USEREX_CLASSES, ICC_INTERNET_CLASSES
    # and ICC_NATIVEFNTCTL_CLASS in addition to Win95 controls and links.
    classes = 0x80ff | 0x0100 | 0x0200 | 0x0800 | 0x2000
    if not common.InitCommonControlsEx(struct.pack('II', 8, classes)):
        raise RuntimeError('common controls unavailable')
    if any('msctls_netaddress' in r.get('children', {}) for r in report['templates'].values()):
        shell = ct.WinDLL('shell32.dll', winmode=0x800)
        if not shell.InitNetworkAddressControl():
            raise RuntimeError('Network address class unavailable')
    probe = ct.WinDLL(str(args.adapter.resolve())).MacdowsTitleLayoutProbeV1
    probe.argtypes = [ct.POINTER(Context)]
    probe.restype = wt.DWORD
    results = {}

    def record(_, raw):
        digest = sha256(raw).hexdigest()
        if digest in report['templates'] and digest not in results:
            results[digest] = screen(raw, probe, module)
            if args.export and results[digest] in ('candidate', 'unmatched'):
                (args.export / (digest + '.dlg')).write_bytes(raw)

    kernel = ct.WinDLL('kernel32', use_last_error=True)
    kernel.LoadLibraryExW.argtypes = [wt.LPCWSTR, wt.HANDLE, wt.DWORD]
    kernel.LoadLibraryExW.restype = wt.HMODULE
    kernel.FreeLibrary.argtypes = [wt.HMODULE]
    for group in report['sets']:
        if set(group['resources']) <= results.keys():
            continue
        source = Path(group['entries'][0]['paths'][0])
        # Resolve menu and icon resource IDs without executing the source image.
        module = kernel.LoadLibraryExW(str(source), None, 0x22)
        if not module:
            raise ct.WinError(ct.get_last_error())
        try:
            api['inspect_module'](source, api['dialogs']['resources']['reader'](on_dialog=record))
        finally:
            kernel.FreeLibrary(module)
    if results.keys() != report['templates'].keys():
        raise RuntimeError('template set changed, regenerate inventory')
    if args.export:
        replay = {k: k + '.dlg' for k in report['templates'] if results[k] == 'candidate'}
        for name, data in [('replay.json', replay), ('sources.json', report['templates'])]:
            (args.export / name).write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding='utf8')
    totals = Counter(results.values())
    with args.output.open('x', encoding='utf8') as f:
        json.dump(dict(adapter=args.adapter.name, totals=totals, templates=results), f, indent=2)
    print(totals)
    for k, result in results.items():
        if result == 'unmatched' or 'error' in result:
            print(result, k[:8], report['templates'][k]['children'])


if __name__ == '__main__':
    main()
