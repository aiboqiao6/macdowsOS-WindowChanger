"""Replay native setup dialog resources without running any installer or UI script.

Run with the project's inactive IsolatedDesktopRunner and an output JSON path.
Only resource templates with reviewed control classes are instantiated.
"""
import ctypes as ct
from ctypes import wintypes as w
from collections import Counter
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
layouts = runpy.run_path(str(here / 'read-dialog-layouts.py'))
inventory = here.parent / 'out/framework-inventory-20261212/shared-hosts/ui-host-roles.json'
kernel = ct.WinDLL('kernel32', use_last_error=True)
user = ct.WinDLL('user32', use_last_error=True)
msi = ct.WinDLL('msi', use_last_error=True)
P, U, W, I = ct.c_void_p, ct.c_uint, ct.c_wchar_p, ct.c_int


def require(ok, what):
    if not ok:
        raise RuntimeError(what)


def api(lib, name, result, *params):
    func = getattr(lib, name)
    func.restype, func.argtypes = result, params
    return func


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def database(path):
    # Read only the table names. Never open an installation session.
    close = api(msi, 'MsiCloseHandle', U, U)
    db, view, record = U(), U(), U()
    with ExitStack() as stack:
        opened = api(msi, 'MsiOpenDatabaseW', U, W, P, P)(str(path), None, ct.byref(db))
        require(not opened, ('database', opened))
        stack.callback(close, db)
        query = api(msi, 'MsiDatabaseOpenViewW', U, U, W, P)
        require(not query(db, 'SELECT `Name` FROM `_Tables`', ct.byref(view)), 'table list')
        stack.callback(close, view)
        require(not api(msi, 'MsiViewExecute', U, U, U)(view, 0), 'query')
        fetch = api(msi, 'MsiViewFetch', U, U, P)
        value = api(msi, 'MsiRecordGetStringW', U, U, U, W, P)
        names = []
        while True:
            code = fetch(view, ct.byref(record))
            if code == 259:
                break
            require(not code, ('read', code))
            try:
                buf = ct.create_unicode_buffer(256)
                require(not value(record, 1, buf, ct.byref(U(len(buf)))), 'name')
                names.append(buf.value)
            finally:
                close(record)
    ui = {'InstallUISequence', 'Dialog', 'Control', 'ControlEvent', 'Billboard', 'BBControl'}
    return dict(file=path.name, sha256=digest(path), tables=len(names), uiTables=sorted(ui.intersection(names)))


class Info(ct.Structure):
    _fields_ = [('cbSize', U), ('title', w.RECT), ('states', U * 6), ('rects', w.RECT * 6)]


@ct.WINFUNCTYPE(ct.c_ssize_t, P, U, P, P)
def dialog_proc(window, message, wp, lp):
    return 0  # standard dialog manager only


class AdapterContext(ct.Structure):
    _fields_ = [('size', U), ('abi', U), ('window', P), ('owner', P), ('adapterId', ct.c_size_t)]


class DialogLayout:
    def __init__(self, path):
        module = ct.WinDLL(str(path.resolve()))
        self.probe = api(module, 'MacdowsTitleLayoutProbeV1', U, P)
        self.attach = api(module, 'MacdowsTitleLayoutAttachV1', U, P)
        self.detach = api(user, 'RegisterWindowMessageW', U, W)('Macdows.WindowStyler.Detach.v1')
        self.set_prop = api(user, 'SetPropW', I, P, W, P)
        self.remove_prop = api(user, 'RemovePropW', P, P, W)
        self.get_menu = api(user, 'GetMenu', P, P)
        self.menu_count = api(user, 'GetMenuItemCount', I, P)
        self.menu_id = api(user, 'GetMenuItemID', U, P, I)
        self.item_rect = api(user, 'GetMenuItemRect', I, P, P, U, P)
        self.client = api(user, 'GetClientRect', I, P, P)

    def check(self, parent, dialog, row, send, style, child):
        ctx = AdapterContext(ct.sizeof(AdapterContext), 0x10000, dialog, parent, 301)
        eligible = row['layout']['frame'] == 'system-caption'
        rc = self.probe(ct.byref(ctx))
        require(rc == (0 if eligible else 50), ('dialog classification', rc, row))
        if not eligible:
            return 'unchanged'

        def controls():
            result = []
            h = child(dialog, 5)
            while h:
                result.append((h, style(h, -16)))
                h = child(h, 2)
            return result

        initial = controls()
        flags = style(dialog, -16)
        baseline, mounted = w.RECT(), w.RECT()
        require(self.client(dialog, ct.byref(baseline)), 'client area')
        key = 'Macdows.WindowStyler.Request.v1'
        require(self.set_prop(dialog, key, parent), 'set request')
        rc = self.attach(ct.byref(ctx))
        self.remove_prop(dialog, key)
        require(rc == 0, ('attach', rc))
        bar = self.get_menu(dialog)
        red = int(row['system']['mirror'])
        require(self.menu_count(bar) == 2 and self.menu_id(bar, red) == 0xefa0 and
                self.menu_id(bar, 1 - red) == 0xefa3, 'one close command')
        dot, text = w.RECT(), w.RECT()
        require(self.item_rect(dialog, bar, red, ct.byref(dot)) and
                self.item_rect(dialog, bar, 1 - red, ct.byref(text)) and
                dot.left < dot.right <= text.left and dot.top == text.top, ('left edge', dot.left, text.left))
        info = Info(ct.sizeof(Info))
        send(dialog, 0x33f, None, ct.byref(info))
        require(info.states[5] & 0x8001 == 0x8001 and style(dialog, -16) & 0xc00000 == 0x800000,
                'native caption still available')
        require(self.client(dialog, ct.byref(mounted)) and controls() == initial, 'body changed')
        require(send(dialog, self.detach, parent, None) == 0x4d414357 and not self.get_menu(dialog) and
                style(dialog, -16) == flags and controls() == initial, 'dialog restore')
        return dict(lamps=1, left=True, restored=True, clientHeightDelta=mounted.bottom-baseline.bottom)


def replay(groups, adapter=None):
    # Use only system controls. Never load a vendor class, active content,
    # installer code, resource DLL entry point, or the Setup Factory overlay.
    common = ct.WinDLL('comctl32', winmode=0x800)
    rich = ct.WinDLL('riched20', winmode=0x800)
    options = (U * 2)(8, 0x2ff)
    require(rich and api(common, 'InitCommonControlsEx', I, P)(options), 'common controls')
    create = api(user, 'CreateDialogIndirectParamW', P, P, P, P, P, P)
    create_window = api(user, 'CreateWindowExW', P, U, W, W, U, I, I, I, I, P, P, P, P)
    destroy = api(user, 'DestroyWindow', I, P)
    show = api(user, 'ShowWindow', I, P, I)
    send = api(user, 'SendMessageW', ct.c_ssize_t, P, U, P, P)
    style = api(user, 'GetWindowLongW', U, P, I)
    menu = api(user, 'GetSystemMenu', P, P, I)
    state = api(user, 'GetMenuState', U, P, U, U)
    child = api(user, 'GetWindow', P, P, U)
    get_class = api(user, 'GetClassNameW', I, P, W, I)
    instance = api(kernel, 'GetModuleHandleW', P, W)(None)
    parent = create_window(0, 'STATIC', '', 0x80000000, 0, 0, 640, 480, None, None, instance, None)
    require(parent, 'test owner')
    try:
        show(parent, 4)
        for row, raw in groups:
            desc = row['layout']
            require(desc['host'] == '#32770' and set(desc['children']) <= {
                'static', 'button', 'edit', 'listbox', 'comboboxex32', 'syslistview32',
                'richedit20w', 'msctls_progress32'}, 'unexpected control')
            template = ct.create_string_buffer(raw)
            dialog = create(instance, template, parent, dialog_proc, None)
            require(dialog, (row['sample'], ct.get_last_error(), desc))
            try:
                show(dialog, 4)
                counts, drawn = Counter(), 0
                item = child(dialog, 5)
                while item:
                    label = ct.create_unicode_buffer(128)
                    require(get_class(item, label, len(label)), 'child class')
                    name = label.value.casefold()
                    counts[name] += 1
                    if name == 'button' and style(item, -16) & 15 == 11:
                        drawn += 1
                    item = child(item, 2)
                require(counts == desc['children'] and drawn == desc['ownerDrawButtons'],
                        ('child layout', desc, counts, drawn))
                flags = style(dialog, -16)
                info = Info(ct.sizeof(Info))
                send(dialog, 0x33f, None, ct.byref(info))

                def shown(i):
                    rect = info.rects[i] if i else info.title
                    return not info.states[i] & 0x18000 and rect.right > rect.left and rect.bottom > rect.top

                # Windows can return nonempty button rectangles even for
                # a WS_CHILD page with an invisible title and no system menu.
                commands = {2: ('min', 0xf020), 3: ('max', 0xf030), 4: ('help', 0xf180), 5: ('close', 0xf060)}
                candidates = [i for i in commands if shown(i) and not info.states[i] & 1]
                caption = shown(0) and (flags & 0xc00000) == 0xc00000
                system = menu(dialog, 0) if caption and flags & 0x80000 else None
                active = [commands[i][0] for i in candidates
                          if system and not state(system, commands[i][1], 0) & 3]
                row['system'] = dict(style=f'{flags:08x}', child=bool(flags & 0x40000000),
                                     mirror=bool(style(dialog, -20) & 0x400000), caption=caption,
                                     rawButtonSlots=len(candidates), enabled=active,
                                     children=sum(counts.values()), ownerDrawButtons=drawn)
                expected = desc['frame']
                require(row['system']['mirror'] == desc['mirror'] and
                        row['system']['child'] == (expected == 'embedded-page') and
                        caption == (expected not in ('embedded-page', 'no-caption')) and
                        active == (['close'] if expected == 'system-caption' else []),
                        ('unexpected frame', row))
                if adapter:
                    row['layoutResult'] = adapter.check(parent, dialog, row, send, style, child)
                print(row['sample'], desc['frame'], row['system'], row.get('layoutResult', ''), flush=True)
            finally:
                destroy(dialog)
    finally:
        destroy(parent)


def odbc_dialogs(output, module):
    # The 32-bit neutral lookup and the native MUI resolve to the same bytes.
    # No driver manager, provider or data source is opened in this replay.
    folder = inventory.parent / 'property-hosts1'
    lookup = json.loads((folder / 'lookup.json').read_bytes())
    library = Path(os.environ['windir']) / 'System32/zh-CN/odbcint.dll.mui'
    hashes, groups = [], []

    def collect(_, raw):
        key = hashlib.sha256(raw).hexdigest()
        hashes.append(key)
        controls = []
        desc = layouts['describe'](raw, controls=controls)
        if desc['frame'] == 'system-caption':
            groups.append((dict(sample=key[:12], sha256=key, layout=desc,
                                controls=[(ident, name) for ident, name, _ in controls]), raw))

    res = layouts['resources']['reader'](on_dialog=collect)(library)
    require(not res.get('error') and not res['warnings'] and len(groups) == 4 and
            Counter(hashes) == Counter(lookup['dialogHashes']), ('ODBC resource mismatch', res))
    replay(groups, DialogLayout(module))
    report = dict(library=str(library), sha256=digest(library), adapter=module.name,
                  templates=res['templates'], representatives=[row for row, _ in groups],
                  scope='Original resource templates only, no ODBC configuration callbacks.')
    output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')


def static_pair(output, module):
    # Inspect the two resources as data. The original process and its
    # configuration callbacks must never be started for a layout check.
    source = inventory.parent / 'entry-media-tasks-20261221.json'
    key = 'dbb21632418ebd5ea8cddfc47256a0d6ce07e4048029decc59c222d6454f0d97'
    filename, = json.loads(source.read_bytes())['pending'][key]
    path = Path(filename)
    require(digest(path) == key, 'resource host changed')
    groups = []

    def collect(_, raw):
        desc = layouts['describe'](raw)
        require(desc['host'] == '#32770' and desc['frame'] == 'system-caption' and
                not desc['ownerDrawButtons'], 'unreviewed frame')
        groups.append((dict(sample=path.name, layout=desc, sha256=hashlib.sha256(raw).hexdigest()), raw))

    res = layouts['resources']['reader'](on_dialog=collect)(path)
    require(not res.get('error') and not res['warnings'] and
            [row['layout']['children'] for row, _ in groups] == [{'button': 1, 'static': 3}, {'static': 2}],
            'unexpected templates')
    replay(groups, DialogLayout(module))
    report = dict(source=source.name, image=key, adapter=module.name,
                  templates=[row for row, _ in groups], scope='Original resources only, launch role unresolved')
    output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')


def popup_resources(output, module, delta=False):
    source = inventory.parent / 'entry-background-20261221.json'
    key = '91b4fe2b2fd82188498f08041a59b55ac44e1646f57d448457abe4d5681bf51b'
    filename, = json.loads(source.read_bytes())['pending'][key]
    path = Path(filename)
    require(digest(path) == key and 'msedgeupdate.dll'.encode('utf-16le') in path.read_bytes(),
            'unrecognized resource host')
    resource = path.with_name('msedgeupdateres_zh-CN.dll')
    missing = None
    if delta:
        source = inventory.parent / 'entry-update-resources-20261221.json'
        current = json.loads(source.read_bytes())
        require(current['launchers'][-1]['sha256'] == key, 'launcher mismatch')
        previous = json.loads((here.parent / 'out/entry-popup1/replay.json').read_bytes())
        done = {h for item in previous['representatives'] if item['layoutResult'] == 'unchanged'
                for h in item['templates']}
        missing = set(current['groups']) - done
        require(missing, 'no new popup layouts')
        name, record = next((name, record) for name, record in current['resources'].items()
                            if missing.issubset(record['templates']))
        resource = path.with_name(name)
        require(digest(resource) == record['sha256'], 'resource changed')
    groups = {}

    def collect(_, raw):
        template = hashlib.sha256(raw).hexdigest()
        if missing is not None and template not in missing:
            return
        controls = []
        desc = layouts['describe'](raw, controls=controls)
        flags, = struct.unpack_from('<I', raw, 12 if raw.startswith(bytes.fromhex('0100ffff')) else 0)
        require(desc['frame'] == 'no-caption' and flags & 0x80000000 and
                not desc['ownerDrawButtons'], 'unexpected popup')
        # Same window style, child roles, command IDs and styles share one replay.
        identity = flags, desc['mirror'], tuple(controls)
        if identity not in groups:
            groups[identity] = (dict(sample=resource.name, layout=desc, templates=[]), raw)
        groups[identity][0]['templates'].append(template)

    res = layouts['resources']['reader'](on_dialog=collect)(resource)
    require(res == dict(templates={'no-caption': 6}, warnings=[]), res)
    if missing is not None:
        require(missing == {h for row, _ in groups.values() for h in row['templates']}, 'incomplete delta')
    replay(groups.values(), DialogLayout(module))
    report = dict(source=source.name, image=key, resource=digest(resource), adapter=module.name,
                  representatives=[row for row, _ in groups.values()],
                  scope='Resource styles only. Dynamic title and command roles remain unknown.')
    output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')


def main(output, module=None, odbc=False, pair=False, popups=False):
    desktop = api(user, 'GetThreadDesktop', P, U)(kernel.GetCurrentThreadId())
    name = ct.create_unicode_buffer(140)
    require(api(user, 'GetUserObjectInformationW', I, P, I, P, U, P)(
        desktop, 2, name, ct.sizeof(name), None) and name.value.startswith('WindowChanger-StartupTest-Capture-'),
        'isolated desktop required')
    if popups:
        return popup_resources(output, module, popups == '--popup-delta')
    if pair:
        return static_pair(output, module)
    if odbc:
        require(module, 'ODBC replay needs the native layout adapter')
        return odbc_dialogs(output, module)
    records = json.loads(inventory.read_bytes())['assigned']
    host, = (r for r in records if r['role'] == 'MSI dialog bootstrapper')
    factory, = (r for r in records if r['role'] == 'Setup Factory bootstrapper')
    libraries, packages, groups = {}, [], {}
    for filename in host['paths']:
        path = Path(filename)
        require(digest(path) == host['sha256'], 'host changed')
        packages.extend(database(p) for p in path.parent.glob('*.msi'))
        for lib in sorted(path.parent.glob('install.res.*.dll')):
            key = digest(lib)
            if key not in libraries:
                libraries[key] = dict(sha256=key, files=[], templates=0)
            libraries[key]['files'].append(str(lib))
            if len(libraries[key]['files']) != 1:
                continue

            def collect(_, raw):
                desc = layouts['describe'](raw)
                extended = raw[:4] == b'\x01\x00\xff\xff'
                a, b = struct.unpack_from('<II', raw, 8 if extended else 0)
                signature = (extended, a, b, json.dumps(desc, sort_keys=True))
                if signature not in groups:
                    groups[signature] = (dict(sample=lib.name, sha256=hashlib.sha256(raw).hexdigest(),
                                              layout=desc, count=0), raw)
                groups[signature][0]['count'] += 1
                libraries[key]['templates'] += 1

            res = layouts['resources']['reader'](on_dialog=collect)(lib)
            require(not res.get('error') and not res['warnings'] and libraries[key]['templates'], (lib, res))
    factory_path = Path(factory['paths'][0])
    require(digest(factory_path) == factory['sha256'], 'bootstrapper changed')
    resource = layouts['resources']['reader']()(factory_path)
    require(not resource.get('error') and not resource['warnings'], resource)
    replay(groups.values(), DialogLayout(module) if module else None)
    rows = [row for row, _ in groups.values()]
    report = dict(inventorySha256=digest(inventory), hostSha256=host['sha256'], databases=packages,
                  libraries=list(libraries.values()), representatives=rows, factoryOuterResources=resource,
                  scope='Resource-only dialog replay. No installer, runtime scripts, or setup payload executed.')
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print('libraries', len(libraries), 'templates', sum(r['count'] for r in rows), 'cases', len(rows),
          'databases', len(packages), 'outer', resource, flush=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else None,
         sys.argv[3:] == ['--odbc'], sys.argv[3:] == ['--static-pair'], sys.argv[3] if sys.argv[3:] in (['--popups'], ['--popup-delta']) else False)
