"""Compare a blank installed MDI form before and during desktop controller ownership."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser()
    for name in ('application', 'build', 'plugin-build', 'out'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--reference', type=Path, help='Reuse the unmodified stock run from a matching pair')
    parser.add_argument('--scoped-sheet', action='store_true', help='Exercise a named form field with scoped body colors')
    parser.add_argument('--page-sheet', action='store_true', help='Change and restore tab and header colors on the MDI area')
    parser.add_argument('--panels', action='store_true', help='Check the six standard Designer panels with the document')
    parser.add_argument('--idle', action='store_true', help='Measure one quiet interval before the document and panel actions')
    parser.add_argument('--dialog', action='store_true', help='Open and cancel the built-in New Form dialog')
    parser.add_argument('--preferences', action='store_true', help='Switch settings pages, reject via the red lamp and reopen')
    parser.add_argument('--preview', action='store_true', help='Open the generated form preview and close only its frame')
    parser.add_argument('--profile', action='store_true', help='Cancel nested device profile editor twice without saving')
    args = parser.parse_args()
    app = args.application.resolve(strict=True)
    bin_dir = args.build.resolve(strict=True) / 'Release'
    plugins = args.plugin_build.resolve(strict=True) / 'plugins'
    observer = plugins / 'generic/TitleSurvey.dll'
    runner = bin_dir / 'IsolatedDesktopRunner.exe'
    test = bin_dir / 'ControllerQtTests.exe'
    controller = bin_dir / 'ControllerQtTestHost.exe'
    module = re.search(r'^File=(MacdowsQtInline64-[a-f0-9]+\.dll)$',
                       (bin_dir / 'adapters.ini').read_text(encoding='utf-8-sig'), re.M)[1]
    out = args.out.resolve()
    out.mkdir()
    print(out, flush=True)
    native = re.search(r'^File=(MacdowsMenuInline-8-[a-f0-9]+\.dll)$',
                       (bin_dir / 'adapters.ini').read_text(encoding='utf-8-sig'), re.M)[1]
    inputs = [app, observer, bin_dir / module, bin_dir / native, runner, test, controller, bin_dir / 'WindowStyleHost.exe',
              *(app.parent / f'Qt6{x}.dll' for x in ('Core', 'Gui', 'Widgets'))]
    hashes = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in inputs}
    stock = out / 'stock'
    if args.reference:
        reference = args.reference.resolve(strict=True)
        previous = json.loads((reference / 'inputs.json').read_text(encoding='utf-8'))
        for name in (app.name, observer.name, runner.name, 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll'):
            if hashes[name] != previous[name]:
                raise SystemExit(f'Reference differs for {name}')
        stock = reference / 'stock'
        hashes['stock'] = hashlib.sha256((stock / 'WindowChangerBlank.ui').read_bytes()).hexdigest()
        if hashes['stock'] != previous['stock']:
            raise SystemExit('Reference form changed')
    for phase in (('controller',) if args.reference else ('stock', 'controller')):
        running = subprocess.check_output(['tasklist.exe', '/fi', 'imagename eq ' + app.name, '/fo', 'csv', '/nh'])
        if b'"' + os.fsencode(app.name.lower()) + b'"' in running.lower():
            raise SystemExit('Sample already running')
        root = out / phase
        root.mkdir()
        form = root / 'WindowChangerBlank.ui'
        field = ('<layout class="QVBoxLayout" name="formLayout"><item>'
                 '<widget class="QLineEdit" name="scopeEntry"><property name="text">'
                 '<string>kept</string></property></widget></item></layout>') if args.scoped_sheet else ''
        form.write_text('<ui version="4.0"><class>Blank</class><widget class="QWidget" name="Blank">'
                        '<property name="geometry"><rect><x>0</x><y>0</y><width>400</width><height>300</height>'
                        f'</rect></property>{field}</widget><resources/><connections/></ui>', encoding='utf-8')
        hashes[phase] = hashlib.sha256(form.read_bytes()).hexdigest()
        env = {k: v for k, v in os.environ.items() if not k.startswith('WC_SURVEY_')}
        if args.idle:
            env['WC_SURVEY_IDLE'] = '1'
        env['WC_TEST_WIDGET_MODULE'] = module
        env['WC_MDI_REFERENCE'] = str(stock / 'windows.json')
        cmd = [runner, '--inactive', '--timeout-ms', '42000', '--startup-desktop']
        if phase == 'stock':
            profile = root / 'profile'
            profile.mkdir()
            for key in ('USERPROFILE', 'HOME', 'TEMP', 'TMP', 'APPDATA', 'LOCALAPPDATA'):
                env[key] = str(profile)
            env.update(WC_SURVEY_MDI='1', WC_SURVEY_FILE=str(root / 'windows.json'), QT_PLUGIN_PATH=str(plugins))
            cmd.extend([app, '-plugin', 'WindowChangerTitleSurvey', form])
        else:
            if args.profile:
                env['WC_SURVEY_PROFILE'] = '1'
            if args.preview:
                env['WC_SURVEY_PREVIEW'] = '1'
            if args.preferences:
                env['WC_SURVEY_PREFERENCES'] = '1'
            if args.dialog:
                env['WC_SURVEY_DIALOG'] = '1'
            if args.scoped_sheet:
                env['WC_SURVEY_SCOPED_SHEET'] = '1'
            if args.page_sheet:
                env['WC_SURVEY_PAGE_SHEET'] = '1'
            if args.panels:
                env.update(WC_SURVEY_DOCK='1', WC_SURVEY_VERTICAL='1')
            cmd.extend([test, controller, '--installed-mdi', app, plugins, root])
        with (root / 'desktop.log').open('wb') as log:
            result = subprocess.run(cmd, env=env, cwd=root, stdout=log, stderr=subprocess.STDOUT, check=False)
        desktop = (root / 'desktop.log').read_text(encoding='utf-8', errors='replace')
        data = json.loads((root / 'windows.json').read_text(encoding='utf-8'))
        cycle = data['cycle']
        for key in ('initialState', 'maximizedState', 'restoredState'):
            print(phase, key, cycle.get(key))
        if phase == 'controller' and args.scoped_sheet:
            if not (cycle.get('scopedColor') and cycle.get('scopedRestore')):
                raise SystemExit(f'Scoped input color, caption or restoration failed. See {root}')
            print('PASS scoped field color, text, title and restoration')
        if phase == 'controller' and args.page_sheet:
            if not (cycle.get('pageColors') and cycle.get('pageRestore')):
                raise SystemExit(f'Document row or original commands changed during page styling. See {root}')
            print('PASS tab and header color changes and restoration')
        if phase == 'controller' and args.panels:
            dock = data['dock']
            print('panels', dock)
            if (dock.get('panels') != 6 or dock.get('returned') != 6 or not cycle.get('panels') or
                    not all(dock.get(k) for k in ('first', 'left', 'float', 'nativeOff', 'systemMenu', 'vertical',
                                                 'horizontal', 'redock', 'closed', 'reopened', 'originalOff', 'document'))):
                raise SystemExit(f'Incomplete Designer panel cycle. See {root}')
        if result.returncode or 'child-exit=0; timed-out=0; inactive=1' not in desktop or not data['ready']:
            raise SystemExit(f'Incomplete {phase} check. See {root}')
        if phase == 'controller' and args.preview:
            child = cycle.get('preview', {})
            print('preview', child)
            if not all(child.get(k) for k in ('first', 'red', 'attached', 'owner', 'parentEnabled',
                                                   'maximized', 'restored', 'returned')):
                raise SystemExit('Preview frame check failed')
        if phase == 'controller' and args.profile:
            settings = cycle.get('settings', {})
            profile = settings.get('profile', {})
            print('nested profile', settings)
            if not all(settings.get(k) for k in ('first', 'owner', 'parentBlocked', 'sameRow', 'cancel', 'returned')):
                raise SystemExit('Preferences frame did not return to the document')
            for step in ('red', 'cancel'):
                child = profile.get(step, {})
                required = ('first', 'owner', 'blocked', 'cancel', 'sameRow', 'selection', 'rejected', 'returned')
                if child.get('action') != step or not all(child.get(k) for k in required):
                    raise SystemExit('Nested profile frame failed at ' + step)
        if phase == 'controller' and args.preferences:
            checks = cycle.get('preferences', {})
            print('preferences', checks)
            for step in ('red', 'reopen'):
                child = checks.get(step, {})
                if (not child.get('type', '').endswith('PreferencesDialog') or
                        not all(child.get(key) for key in ('first', 'owner', 'parentBlocked', 'pages',
                                                            'sameRow', 'cancel', 'returned')) or
                        (step == 'red' and not child.get('rejected'))):
                    raise SystemExit('Preferences dialog check failed at ' + step)
        if phase == 'controller' and args.dialog:
            child = cycle.get('dialog', {})
            print('dialog', child)
            if child.get('buttons', 0) < 2 or not all(child.get(key) for key in
                    ('first', 'owner', 'parentBlocked', 'cancel', 'returned')):
                raise SystemExit('New Form dialog did not complete its title and cancel checks')
        if data['adapterProbe'] or data.get('hostPlugin'):
            raise SystemExit('Unexpected product library loaded by test observer')
        if phase == 'stock':
            if (not cycle['restored'] or cycle['initialState']['documentModified'] or
                    not cycle['maximizedState']['maximized'] or cycle['restoredState']['maximized']):
                raise SystemExit('Unexpected reference form')
            # A failed controller run can reuse the untouched stock recording.
            (out / 'inputs.json').write_text(json.dumps(hashes, indent=2)+'\n', encoding='utf-8')
        elif ('restore request=1 managed=1' not in desktop or cycle['module'] != module or
              not all(cycle[k] for k in ('first', 'approved', 'owner', 'loaded', 'nativeFrame', 'mainFirst', 'mainWithDocument', 'genericAbsent',
                                         'matchesStock', 'returned', 'restoredLayout', 'pass'))):
            raise SystemExit('Controller did not complete the original document handback')
    stock_data = json.loads((stock / 'windows.json').read_text(encoding='utf-8'))
    if (not stock_data['ready'] or stock_data['adapterProbe'] or stock_data.get('hostPlugin') or
            not stock_data['cycle']['restored'] or
            'child-exit=0; timed-out=0; inactive=1' not in (stock / 'desktop.log').read_text(encoding='utf-8')):
        raise SystemExit('Invalid stock evidence')
    if args.idle:
        for phase, sample in (('stock', stock_data), ('controller', data)):
            quiet = sample.get('idle', {})
            print(phase, 'idle', quiet)
            if (quiet.get('elapsedMs', 0) < 2900 or quiet.get('documents') != 1 or
                    quiet.get('panels', 0) < 1 or quiet.get('processCpuMs', -1) < 0 or
                    quiet.get('guiCpuMs', -1) < 0 or 'paints' not in quiet or 'layoutRequests' not in quiet or
                    (phase == 'controller' and (quiet.get('controllerCpuMs', -1) < 0 or quiet.get('rows', 0) < 1)) or
                    (phase == 'stock' and quiet.get('rows') != 0)):
                raise SystemExit(f'Missing idle evidence for {phase}')
    hashes['reference'] = hashlib.sha256((stock / 'windows.json').read_bytes()).hexdigest()
    if hashes['stock'] != hashes['controller']:
        raise SystemExit('Form changed')
    (out / 'inputs.json').write_text(json.dumps(hashes, indent=2)+'\n', encoding='utf-8')
    print('PASS installed controller, first document paint, menu takeover, shutdown and stock comparison')


if __name__ == '__main__':
    main()
