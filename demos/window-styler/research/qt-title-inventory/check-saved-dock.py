"""Observe a native saved panel on a private desktop, with and without the desktop controller."""
import argparse
import configparser
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess
from survey import digest, help_collection


def saved_state(db, panel):
    with sqlite3.connect(db.as_uri() + '?mode=ro', uri=True) as connection:
        settings = dict(connection.execute(
            "SELECT key,value FROM SettingsTable WHERE key IN ('MainWindow','MainWindowGeometry')"))
        state = settings.get('MainWindow')
        if not isinstance(state, bytes) or panel.encode('utf-16be') not in state:
            return {}
        return {k: len(v) for k,v in settings.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('application', 'release', 'build', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--mode', required=True, choices=('save', 'stock', 'managed'))
    parser.add_argument('--saved', type=Path, help='Profile created by a completed --mode save')
    args = parser.parse_args()
    if (args.mode == 'save') != (args.saved is None):
        parser.error('Use --saved for the stock and managed launches only')
    app = args.application.resolve(strict=True)
    base = args.release.resolve(strict=True)
    plugins = args.build.resolve(strict=True) / 'saved'
    out = args.out.resolve()
    profile = out / 'profile'
    runner = base / 'IsolatedDesktopRunner.exe'
    controller = base / 'ControllerQtTestHost.exe'
    driver = base / 'ControllerQtTests.exe'
    config = configparser.ConfigParser(interpolation=None)
    config.read(base / 'adapters.ini', encoding='utf-8-sig')
    section = config['Adapter256']
    mingw = (app.parent / 'libgcc_s_seh-1.dll').is_file()
    if mingw and ('QtMinGWFile' not in section or not (app.parent / 'libstdc++-6.dll').is_file()):
        parser.error('Incomplete MinGW runtime or adapter registration')
    name = section['QtMinGWFile' if mingw else 'File']
    if app.name.lower() != 'assistant.exe' or section['QtVersion'] != '6.11.1':
        parser.error('Expected the Qt 6.11.1 help viewer and matching registered adapter')
    active = subprocess.check_output(['tasklist.exe', '/fi', 'imagename eq ' + app.name, '/fo', 'csv', '/nh'])
    if b'"' + os.fsencode(app.name.lower()) + b'"' in active.lower():
        parser.error('Sample already running')
    files = [app, runner, plugins / 'generic/SavedDockSurvey.dll',
             *(app.parent / ('Qt6' + lib + '.dll') for lib in ('Core', 'Gui', 'Widgets', 'Help'))]
    if args.mode == 'managed':
        prefix = 'MacdowsQtMinGW' if mingw else 'MacdowsQt'
        revision = re.fullmatch(prefix + r'Inline64-([0-9a-f]{12})\.dll', name)
        if not revision:
            parser.error('Expected a revisioned x64 Qt Widgets module')
        hook = base / ('MacdowsStyleHook64-' + revision[1] + '-release.dll')
        files.extend((base / name, controller, driver, base / 'WindowStyleHost.exe', hook, base / 'adapters.ini'))
    hashes = {f.name: digest(f) for f in files}
    out.mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith(('WC_', 'QT_'))}
    env.update(WC_SAVED_DOCK=args.mode, WC_DOCK_CHECK=str(out))
    (out / 'saved-dock.fixture').write_text(args.mode, encoding='ascii')
    if args.mode != 'managed':
        profile.mkdir()
        env.update({k: str(profile) for k in ('USERPROFILE','HOME','APPDATA','LOCALAPPDATA','TEMP','TMP')})
        env['QT_PLUGIN_PATH'] = str(plugins)
    metadata = {'mode': args.mode, 'compiler': 'mingw' if mingw else 'msvc', 'sha256': hashes, 'application': str(app)}
    if args.mode == 'save':
        help_collection(out, app.parent, hashes, env)
    else:
        saved = args.saved.resolve(strict=True)
        seed = json.loads((saved / 'result.json').read_text(encoding='utf-8'))
        if seed['mode'] != 'save' or not seed.get('pass') or not seed['panel']:
            parser.error('Expected an accepted, application-saved layout')
        for filename in (app.name,'Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','Qt6Help.dll'):
            if hashes[filename] != seed['sha256'][filename]:
                parser.error('Different application or Qt runtime')
        env['WC_SAVED_PANEL'] = seed['panel']
        for filename in ('Local.qhc','Local.qch'):
            source = saved / 'snapshot' / filename
            if digest(source) != seed['snapshot'][filename]:
                parser.error('Changed saved resource')
            shutil.copyfile(source, out / ('saved.qhc' if filename=='Local.qhc' else filename))
        if digest(saved / 'Local.qhc') != seed['sha256']['Local.qhc']:
            parser.error('Changed collection source')
        shutil.copyfile(saved / 'Local.qhc', out / 'Local.qhc')
        state = saved_state(out / 'saved.qhc', seed['panel'])
        if not state:
            parser.error('Saved docking state lacks the selected panel')
        metadata.update(panel=seed['panel'], snapshot=seed['snapshot'], settings=state)
    hashes.update({f.name: digest(f) for f in (out / 'Local.qhc',out / 'Local.qch')})
    if args.mode == 'managed':
        env['WC_TEST_WIDGET_MODULE'] = name
        command = [driver, controller, '--installed-help-collection', app, plugins, out]
    else:
        command = [app, '-plugin', 'WindowChangerTitleSurvey', '-collectionFile', out / 'Local.qhc']
    with (out / 'desktop.log').open('xb') as log:
        result = subprocess.run([runner, '--inactive', '--timeout-ms', '35000', '--startup-desktop', *command],
                                cwd=out, env=env, stdout=log, stderr=subprocess.STDOUT)
    desktop = (out / 'desktop.log').read_text(encoding='utf-8', errors='replace')
    print(desktop[-540:])
    trace = out / 'trace.jsonl'
    events = [json.loads(line) for line in trace.read_text(encoding='utf-8').splitlines()] if trace.exists() else []
    ok = (not result.returncode and 'child-exit=0; timed-out=0; inactive=1' in desktop and
          bool(events) and events[0].get('mode') == args.mode)
    if args.mode == 'save' and ok:
        seeds = [e for e in events if e['event']=='seed']
        ok = len(seeds)==1 and events[-1].get('accepted') is True
        dbs = list(profile.rglob('Local.qhc'))
        print('Local collection copies', [str(db.relative_to(out)) for db in dbs])
        if ok and len(dbs)==1:
            db = dbs[0]
            metadata.update(panel=seeds[0]['name'], settings=saved_state(db, seeds[0]["name"]))
            print('Saved settings', metadata['settings'])
            snapshot = out / 'snapshot'
            snapshot.mkdir()
            shutil.copyfile(db, snapshot / 'Local.qhc')
            shutil.copyfile(out / 'Local.qch', snapshot / 'Local.qch')
            metadata['snapshot'] = {f.name: digest(f) for f in snapshot.iterdir()}
            ok = bool(metadata['settings'])
        else:
            ok = False
    elif ok:
        visible = [e for e in events if e['event'] == 'visible' and e['visible']]
        managed = args.mode == 'managed'
        frames = [e for e in events if e['event'] in ('visible', 'nonclient-paint', 'wm-paint') and e['visible']]
        ok = (events[-1].get('pass') is True and len(visible) == (2 if managed else 1) and
              all(e['native'] != managed and e['row'] == managed and e['managed'] == managed for e in frames))
        if managed:
            ids = [e['hwnd'] for e in events if e['event'] == 'identity' and e['qtEvent'] == 17]
            ok = (ok and 'restore request=1 managed=1' in desktop and len(ids) == 2 and all(ids) and
                  ids[0] != ids[1] and any(e['event'] == 'destroy' for e in events) and
                  any(e['event'] == 'released' and e['restored'] for e in events))
        metadata.update(visibleShows=len(visible), visibleFrames=len(frames))
    metadata.update(exit=result.returncode, **{'pass': ok})
    (out / 'result.json').write_text(json.dumps(metadata, indent=2)+'\n', encoding='utf-8')
    print('Result', args.mode, ok)
    if not ok:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
