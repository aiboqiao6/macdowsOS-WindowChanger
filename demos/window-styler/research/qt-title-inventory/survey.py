"""Isolated Qt Widgets inventory and optional MDI plugin acceptance test."""
import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from datetime import datetime


def digest(path):
    with path.open('rb') as fp:
        return hashlib.file_digest(fp, 'sha256').hexdigest()


def write_preview(profile, hashes):
    # Both inputs are local fixtures. Never reuse an installed or recent file.
    form = profile / 'Preview.ui'
    form.write_text('<ui version="4.0"><class>Preview</class><widget class="QWidget" name="Preview">'
                    '<layout class="QVBoxLayout" name="box"><item><widget class="QLabel" name="label">'
                    '<property name="text"><string>Example</string></property></widget></item></layout>'
                    '</widget><resources/><connections/></ui>', encoding='utf-8')
    sample = profile / 'Preview_de.ts'
    sample.write_text('<TS version="2.1" language="de_DE" sourcelanguage="en_US">'
                      '<context><name>Preview</name><message><location filename="Preview.ui" line="1"/>'
                      '<source>Example</source><translation>Beispiel</translation>'
                      '</message></context></TS>', encoding='utf-8')
    hashes.update({item.name: digest(item) for item in (form, sample)})
    return sample


def help_collection(profile, qt_bin, hashes, env):
    # Use only a generated local page. The application can update its own
    # collection, so compare the source files and generator across launches.
    generator = qt_bin / 'qhelpgenerator.exe'
    documents = {
        'index.html': '<html><head><title>Panel fixture</title></head><body>Local help index</body></html>',
        'Local.qhp': '<QtHelpProject version="1.0"><namespace>org.windowchanger.sample</namespace>'
                     '<virtualFolder>doc</virtualFolder><filterSection>'
                     '<toc><section title="Panel fixture" ref="index.html"/></toc>'
                     '<keywords><keyword name="Panel" ref="index.html"/></keywords>'
                     '<files><file>index.html</file></files></filterSection></QtHelpProject>',
        'Local.qhcp': '<QHelpCollectionProject version="1.0"><assistant><title>Window layout</title>'
                      '<cacheDirectory>WindowChanger/IsolatedDocs</cacheDirectory>'
                      '<startPage>qthelp://org.windowchanger.sample/doc/index.html</startPage></assistant>'
                      '<docFiles><generate><file><input>Local.qhp</input><output>Local.qch</output>'
                      '</file></generate><register><file>Local.qch</file></register></docFiles>'
                      '</QHelpCollectionProject>',
    }
    for name, text in documents.items():
        with (profile / name).open('x', encoding='utf-8') as stream:
            stream.write(text)
        hashes[name] = digest(profile / name)
    hashes[generator.name] = digest(generator)
    hashes['Qt6Help.dll'] = digest(qt_bin / 'Qt6Help.dll')
    with (profile / 'generate.log').open('xb') as log:
        subprocess.run([generator, 'Local.qhcp', '-o', 'Local.qhc'], cwd=profile, env=env,
                       stdout=log, stderr=subprocess.STDOUT, timeout=15, check=True)
    for name in ('Local.qch', 'Local.qhc'):
        if not (profile / name).stat().st_size:
            raise RuntimeError('Empty help fixture')
    return profile / 'Local.qhc'


def main():
    parser = argparse.ArgumentParser()
    for key in ('application', 'runner', 'release', 'plugin-build'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--dock-state-check', action='store_true', help='Change the dock or host state during button release')
    parser.add_argument('--dock-tabs-check', action='store_true', help='Switch panel tabs while releasing a title button')
    parser.add_argument('--dock-skin-check', action='store_true', help='Switch an initially custom, docked panel to stock and back')
    parser.add_argument('--initial-float-check', action='store_true', help='Prepare one hidden panel to float before its first show')
    parser.add_argument('--dock-action-check', action='store_true', help='Insert a temporary action at the front of the floating panel title')
    parser.add_argument('--vertical-check', action='store_true', help='Turn a floating panel title vertical and back')
    parser.add_argument('--dock-check', type=Path, help='Test stock QDockWidget titles from a Qt plugin root')
    styles = parser.add_mutually_exclusive_group()
    styles.add_argument('--proxy-style', action='store_true', help='Use a Qt proxy over Fusion, then the Windows 11 factory style')
    styles.add_argument('--local-sheet', action='store_true', help='Apply a document color rule without changing its base style')
    styles.add_argument('--application-sheet', action='store_true', help='Apply one application-wide document text color to the temporary blank form')
    styles.add_argument('--form-sheet', action='store_true', help='Apply a global palette to ordinary form controls')
    styles.add_argument('--mixed-sheet', action='store_true', help='Combine global document text and editor color rules')
    styles.add_argument('--ancestor-sheet', action='store_true', help='Set document text color on the containing MDI area')
    styles.add_argument('--application-proxy', action='store_true', help='Apply both proxy layers to the temporary application')
    styles.add_argument('--nested-style', action='store_true', help='Change the innermost factory style under two Qt proxies')
    parser.add_argument('--document-style-baseline', action='store_true', help='Measure the stock document resizing between styles')
    parser.add_argument('--document-style-check', type=Path, metavar='BASELINE', help='Change a local factory style during red release')
    parser.add_argument('--moved-menu-check', action='store_true', help='Move only the original close action, without a declaration')
    parser.add_argument('--custom-menu-check', action='store_true', help='Declare original MDI commands in a replacement menu')
    parser.add_argument('--menu-skin-check', action='store_true', help='Remove the stock MDI close icon before first show')
    parser.add_argument('--confirmation-check', action='store_true', help='Check original menu and modal close cancellation')
    parser.add_argument('--mirror-check', action='store_true', help='Switch the maximized menu to RTL and back')
    parser.add_argument('--document-check', action='store_true', help='Also verify normal and shaded MDI titles')
    parser.add_argument('--tab-baseline', action='store_true', help='Observe the same temporary menu and tab sequence without the title plugin')
    parser.add_argument('--menu-extension-check', type=Path, metavar='BASELINE',
                        help='Compare menu additions and a tabbed round trip with a --tab-baseline folder')
    parser.add_argument('--mdi-check', type=Path, help='Qt 6.11.1 generic plugin root for a generated MDI form')
    parser.add_argument('--mdi-cycle', action='store_true',
                        help='Maximize and restore the generated MDI form, recording the menu slots')
    parser.add_argument('--blank-form', action='store_true',
                        help='Open a generated, empty Qt Designer form in the isolated profile')
    parser.add_argument('--idle-host', action='store_true',
                        help='Keep the local input pipe open without sending a command')
    parser.add_argument('--framework-tree', action='store_true',
                        help='Use the separate read-only UI Automation observer on a private desktop')
    parser.add_argument('--help-collection', action='store_true', help='Use a new single-page local help collection')
    parser.add_argument('--frame-history', action='store_true',
                        help='Observe menu and central widget at startup')
    parser.add_argument('--live-tool', action='store_true',
                        help='Require in-place acquisition of an already visible, resizable tool')
    parser.add_argument('--visible-tool', action='store_true',
                        help='Float one empty-profile panel before loading the registered adapter')
    parser.add_argument('--translation-preview', action='store_true',
                        help='Open a generated translation with a single local form in a private profile')
    parser.add_argument('--float-preview', action='store_true',
                        help='Float the generated preview, maximize and restore its document, then redock')
    parser.add_argument('--maximize-preview', action='store_true',
                        help='Observe original preview maximization and restore in the generated form')
    parser.add_argument('--show-preview-panel', action='store_true',
                        help='Try the original panel view action if the generated form belongs to a hidden dock')
    parser.add_argument('--qt-bin', type=Path, help='For a bundled runtime in a subdirectory')
    parser.add_argument('--resource', type=Path, action='append', default=[],
                        help='Relative static UI resource needed in the blank working directory')
    args = parser.parse_args()
    args.application_sheet = args.application_sheet or args.mixed_sheet or args.form_sheet
    if args.help_collection and (not args.frame_history or args.visible_tool or args.live_tool or
                                 args.translation_preview or args.mdi_check or args.dock_check or args.resource):
        parser.error('Use --help-collection only for an isolated passive history')
    if args.live_tool:
        args.visible_tool = True
    if args.visible_tool and (not args.frame_history or args.translation_preview or args.resource or args.mdi_check or args.dock_check):
        parser.error('Use --visible-tool only with --frame-history on an empty test profile')
    if args.frame_history and (args.blank_form or args.framework_tree or args.idle_host):
        parser.error('Frame history is incompatible with the Designer, native tree and idle fixtures')
    if args.float_preview and (not args.show_preview_panel or args.maximize_preview):
        parser.error('Use --float-preview with --show-preview-panel separately from --maximize-preview')
    if args.maximize_preview and not args.show_preview_panel:
        parser.error('Maximize only a generated preview with its panel visible')
    if args.show_preview_panel and not args.translation_preview:
        parser.error('Only a generated translation preview can request a hidden panel')
    if args.translation_preview and (not args.frame_history or args.mdi_check or args.dock_check or args.resource):
        parser.error('Use --translation-preview only with a passive --frame-history survey')
    depth = 2 if args.nested_style or args.application_proxy else int(args.proxy_style)
    sheet = args.local_sheet or args.ancestor_sheet or args.application_sheet
    if sheet and not (args.document_style_baseline or args.document_style_check):
        parser.error('A color rule needs a document style check or baseline')
    if depth and not (args.document_style_baseline or args.document_style_check):
        parser.error('A proxy style needs a document style check or baseline')
    if args.document_style_baseline:
        if not args.blank_form or args.tab_baseline or args.mdi_check or args.mdi_cycle or args.dock_check:
            parser.error('Use --document-style-baseline only on an unadapted blank form')
        args.mdi_cycle = True
    if args.document_style_check and (not args.blank_form or not args.document_check or args.menu_extension_check
                                      or args.menu_skin_check or args.dock_check or args.tab_baseline):
        parser.error('Use --document-style-check with a single generated form and --document-check')
    if args.confirmation_check and (not args.blank_form or not args.document_check or args.custom_menu_check
                                    or args.moved_menu_check or args.menu_extension_check or args.menu_skin_check
                                    or args.dock_check or args.document_style_check or args.tab_baseline):
        parser.error('Use --confirmation-check with --document-check and an unmodified menu on one blank form')
    if args.moved_menu_check:
        if args.custom_menu_check:
            parser.error('Choose either declared commands or automatic action recognition')
        args.custom_menu_check = True
    if args.custom_menu_check and (not args.blank_form or not args.document_check or args.menu_extension_check
                                   or args.menu_skin_check or args.dock_check or args.document_style_check or args.tab_baseline):
        parser.error('Use --custom-menu-check with one generated document and no other menu fixtures')
    if args.menu_skin_check and (not args.document_check or args.menu_extension_check or args.dock_check):
        parser.error('Use --menu-skin-check with --document-check and without other menu or dock fixtures')
    if (args.document_check or args.mirror_check or args.menu_extension_check) and not args.mdi_check:
        parser.error('Document acceptance requires --mdi-check')
    if args.tab_baseline and (args.mdi_check or args.dock_check or args.mdi_cycle):
        parser.error('Tab baseline runs without any adaptation')
    if args.mdi_check or args.tab_baseline:
        args.mdi_cycle = True
    if args.dock_state_check and (not args.dock_check or args.initial_float_check or args.vertical_check or
                                  args.dock_action_check or args.dock_skin_check or args.dock_tabs_check or args.mdi_cycle):
        parser.error('Use --dock-state-check with --blank-form and --dock-check alone')
    if args.dock_tabs_check and (not args.dock_check or args.initial_float_check or args.vertical_check or
                                 args.dock_action_check or args.dock_skin_check or args.mdi_cycle):
        parser.error('Use --dock-tabs-check with --blank-form and --dock-check alone')
    if args.dock_skin_check and (not args.dock_check or args.initial_float_check or args.vertical_check or
                                 args.dock_action_check or args.mdi_cycle):
        parser.error('Use --dock-skin-check with --blank-form and --dock-check alone')
    if args.initial_float_check and not args.dock_check:
        parser.error('Startup float requires --dock-check and --blank-form')
    if (args.vertical_check or args.dock_action_check) and not args.dock_check:
        parser.error('Panel title changes require --dock-check')
    if args.dock_check and not args.blank_form:
        parser.error('Use a generated form for the isolated dock test')
    if args.dock_check and args.mdi_check and args.dock_check.resolve() != args.mdi_check.resolve():
        parser.error('Both plugin keys must come from the same candidate')
    if args.mdi_cycle and not args.blank_form:
        parser.error('MDI observations require the generated blank form')
    if args.blank_form and (args.framework_tree or args.idle_host):
        parser.error('A blank form uses only the Qt observer')
    if args.framework_tree and args.idle_host:
        parser.error('Use either the native observer or an idle Qt helper')
    app = args.application.resolve(strict=True)
    qt_bin = args.qt_bin.resolve(strict=True) if args.qt_bin else app.parent
    runner = args.runner.resolve(strict=True)
    root = args.plugin_build.resolve(strict=True)
    plugins = root / 'plugins'
    release = args.release.resolve(strict=True)
    config = configparser.ConfigParser(interpolation=None)
    config.read(release / 'adapters.ini', encoding='utf-8-sig')
    qt6 = (qt_bin / 'Qt6Widgets.dll').is_file()
    section = config['Adapter256' if qt6 else 'Adapter284']
    mingw = (qt_bin / 'libgcc_s_seh-1.dll').is_file()
    if mingw and (not qt6 or 'QtMinGWFile' not in section or not (qt_bin / 'libstdc++-6.dll').is_file()):
        parser.error('No matching registered MinGW runtime')
    dll = (release / section['QtMinGWFile' if mingw else 'File']).resolve(strict=True)
    modules = [qt_bin / item for item in section['RequiredModules'].split(',')]
    if section['QtVersion'] != ('6.11.1' if qt6 else '5.15.2') or not qt_bin.is_relative_to(app.parent):
        parser.error('Use a Widgets installation matching the registered module and observer')
    if qt6 and (qt_bin / 'Qt5Widgets.dll').is_file():
        parser.error('Expected one Qt runtime in the application directory')
    running = subprocess.check_output(['tasklist.exe', '/fi', 'imagename eq ' + app.name, '/fo', 'csv', '/nh'])
    if b'"' + os.fsencode(app.name.lower()) + b'"' in running.lower():
        parser.error('Already running. Skipping the sample.')
    files = [app, *modules]
    if args.framework_tree:
        observer = runner.parent / 'InstalledWindowProbe.exe'
        host = runner.parent / 'ControllerTestHost.exe'
        files.extend([observer, host, runner.parent / 'TitleCapabilityProbe.exe'])
    else:
        files.extend([dll, plugins / 'generic/TitleSurvey.dll'])
    if args.mdi_check or args.dock_check:
        if not qt6:
            parser.error('The MDI plugin requires Qt 6.11.1')
        mdi_root = (args.mdi_check or args.dock_check).resolve(strict=True)
        files.append(mdi_root / 'generic/WindowChangerMdi.dll')
    hashes = {item.name: digest(item) for item in files}
    folder = root.parent / ('qt-title-survey-' + datetime.now().strftime('%Y%m%d-%H%M%S%f'))
    folder.mkdir()
    print(folder, flush=True)
    profile = folder / 'profile'
    profile.mkdir()
    for rel in args.resource:
        source = (app.parent / rel).resolve(strict=True)
        if (rel.is_absolute() or '..' in rel.parts or not source.is_relative_to(app.parent) or
                source.suffix.lower() not in {'.resource', '.qss', '.png', '.ico', '.svg'}):
            parser.error('Expected a static resource within the sample directory')
        dest = profile / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(source.read_bytes())
        hashes[rel.as_posix()] = digest(dest)
    output = folder / 'windows.json'
    env = dict(os.environ)
    if args.frame_history:
        env = {k: v for k, v in env.items() if not k.startswith('WC_SURVEY_')}
    env['WC_SURVEY_VISIBLE_TOOL'] = '1' if args.visible_tool else '0'
    env['WC_SURVEY_LIVE_TOOL'] = '1' if args.live_tool else '0'
    env['WC_SURVEY_FRAME_HISTORY'] = '1' if args.frame_history else '0'
    for key in ('USERPROFILE', 'TEMP', 'TMP', 'HOME'):
        env[key] = str(profile)
    for sub, key in (('Local', 'LOCALAPPDATA'), ('Roaming', 'APPDATA'), ('LocalLow', None)):
        directory = profile / 'AppData' / sub
        directory.mkdir(parents=True)
        if key:
            env[key] = str(directory)
    if args.framework_tree:
        cmd = [observer, host, '--observe-only', '--observe-ms', '4800',
               '--caption-capabilities', folder / 'caps', '--framework-tree', 'QtWidgetTree', app, '']
    else:
        env.update(QT_PLUGIN_PATH=str(plugins), WC_SURVEY_FILE=str(output), WC_SURVEY_ADAPTER=str(dll))
        cmd = [runner, '--inactive', '--timeout-ms', '14500', '--startup-desktop', app]
        survey_args = ['-plugin', 'WindowChangerTitleSurvey']
        prepare_title = args.initial_float_check or args.dock_skin_check
        if not prepare_title:
            cmd.extend(survey_args)
        env['WC_SURVEY_TAB_BASELINE'] = '1' if args.tab_baseline else '0'
        env['WC_SURVEY_EXTEND_MENU'] = '1' if args.menu_extension_check else '0'
        env['WC_SURVEY_MDI'] = '1' if args.mdi_cycle else '0'
        env['WC_SURVEY_PROXY_STYLE'] = str(depth)
        env['WC_SURVEY_APP_PROXY'] = '1' if args.application_proxy else '0'
        env['WC_SURVEY_FORM_SHEET'] = '1' if args.form_sheet else '0'
        env['WC_SURVEY_MIXED_SHEET'] = '1' if args.mixed_sheet else '0'
        env['WC_SURVEY_DOC_SHEET'] = '3' if args.application_sheet else '2' if args.ancestor_sheet else '1' if args.local_sheet else '0'
        env['WC_SURVEY_DOC_STYLE'] = '2' if args.document_style_baseline else '1' if args.document_style_check else '0'
        env['WC_SURVEY_CUSTOM_MENU'] = '2' if args.moved_menu_check else '1' if args.custom_menu_check else '0'
        env['WC_SURVEY_MENU_SKIN'] = '1' if args.menu_skin_check else '0'
        env['WC_SURVEY_CONFIRMATIONS'] = '1' if args.confirmation_check else '0'
        env['WC_SURVEY_MIRROR'] = '1' if args.mirror_check else '0'
        env['WC_SURVEY_DOCUMENT'] = '1' if args.document_check else '0'
        env['WC_SURVEY_CHECK'] = '1' if args.mdi_check else '0'
        env['WC_SURVEY_INITIAL_DOCK'] = '1' if args.initial_float_check else '0'
        env['WC_SURVEY_DOCK_STATE'] = '1' if args.dock_state_check else '0'
        env['WC_SURVEY_DOCK_TABS'] = '1' if args.dock_tabs_check else '0'
        env['WC_SURVEY_DOCK_SKIN'] = '1' if args.dock_skin_check else '0'
        env['WC_SURVEY_DOCK_ACTION'] = '1' if args.dock_action_check else '0'
        env['WC_SURVEY_VERTICAL'] = '1' if args.vertical_check else '0'
        env['WC_SURVEY_DOCK'] = '1' if args.dock_check else '0'
        if args.mdi_check or args.dock_check:
            env['QT_PLUGIN_PATH'] += os.pathsep + str(mdi_root)
        if args.dock_check:
            cmd.extend(['-plugin', 'WindowChangerDock'])
        if args.mdi_check:
            cmd.extend(['-plugin', 'WindowChangerMdi'])
        if prepare_title:
            # Qt runs the last installed application filter first. Set the
            # test state before the production plugin sees the polish event.
            cmd.extend(survey_args)
        if args.blank_form:
            sample = profile / 'WindowChangerBlank.ui'
            editors = ''
            if args.form_sheet:
                editors = ('<layout class="QVBoxLayout" name="controls">'
                           '<item><widget class="QComboBox" name="probeChoice"><item>'
                           '<property name="text"><string>Choice</string></property></item></widget></item>'
                           '<item><widget class="QSpinBox" name="probeCount">'
                           '<property name="value"><number>42</number></property></widget></item>'
                           '<item><widget class="QPushButton" name="probeApply">'
                           '<property name="text"><string>Apply</string></property></widget></item></layout>')
            if args.mixed_sheet:
                fields = [('QLineEdit', 'text'), ('QPlainTextEdit', 'plainText'), ('QTextEdit', 'plainText')]
                editors = ('<layout class="QVBoxLayout" name="editorLayout">' + ''.join(
                    f'<item><widget class="{kind}" name="probe{kind}"><property name="{prop}">'
                    f'<string>keep {kind}</string></property></widget></item>'
                    for kind, prop in fields) + '</layout>')
            sample.write_text('<ui version="4.0"><class>Blank</class><widget class="QWidget" name="Blank">'
                              '<property name="geometry"><rect><x>0</x><y>0</y><width>400</width><height>300</height></rect></property>' + editors + '</widget><resources/><connections/></ui>',
                              encoding='utf-8')
            hashes[sample.name] = digest(sample)
            cmd.append(sample)
        if args.help_collection:
            cmd.extend(['-collectionFile', help_collection(profile, qt_bin, hashes, env)])
        if args.translation_preview:
            sample = write_preview(profile, hashes)
            env['WC_SURVEY_PREVIEW'] = '1'
            if args.show_preview_panel:
                env['WC_SURVEY_PREVIEW_PANEL'] = '1'
            if args.float_preview:
                env['WC_SURVEY_PREVIEW_FLOAT'] = '1'
            if args.maximize_preview:
                env['WC_SURVEY_PREVIEW_MAX'] = '1'
            cmd.append(sample)
    with (folder / 'desktop.log').open('wb') as out:
        with subprocess.Popen(cmd, cwd=profile, env=env, stdout=out, stderr=subprocess.STDOUT,
                              stdin=subprocess.PIPE if args.idle_host else subprocess.DEVNULL) as result:
            if args.idle_host:
                try:
                    result.wait(timeout=8)
                except subprocess.TimeoutExpired:
                    result.stdin.close()
            result.wait()
    launch = (folder / 'desktop.log').read_bytes()
    pid = re.search(rb'child-pid=(\d+)', launch)
    if args.framework_tree:
        pid = re.search(rb'title-capability; pid=(\d+)', launch)
    details = dict(application=str(app), compiler='mingw' if mingw else 'msvc', sha256=hashes, exit=result.returncode, pid=int(pid[1]) if pid else None,
                   idleHost=args.idle_host, frameworkTree=args.framework_tree)
    (folder / 'launch.json').write_text(json.dumps(details, indent=2, ensure_ascii=False), encoding='utf-8')
    if args.framework_tree:
        reports = [json.loads(p.read_text(encoding='utf-8-sig')) for p in (folder / 'caps').glob('*.json')]
        if (result.returncode or not reports or b'failures=0;' not in launch or
                any(r.get('hr') or not r.get('frameworkTree') or not r.get('elements') or
                    r.get('navigationFailures') or r.get('exhausted') for r in reports)):
            raise SystemExit('Incomplete UI Automation observation. Inspect desktop.log')
        print('Visible window trees only. No adapter was attached.')
        return
    if (result.returncode or not pid or b'child-exit=0; timed-out=0; inactive=1' not in launch or
            not output.is_file() or output.stat().st_size == 0):
        raise SystemExit('Incomplete application survey. Inspect desktop.log')
    data = json.loads(output.read_text(encoding='utf-8'))
    if args.frame_history and ('frameEvents' not in data or any(len(event) != 12 for event in data['frameEvents'])):
        raise SystemExit('Observer did not provide frame history')
    print(data)
    if args.live_tool and data.get('cycle', {}).get('live') is not True:
        raise SystemExit('In-place handoff was not observed')
    if args.visible_tool and data.get('cycle', {}).get('pass') is not True:
        raise SystemExit('Visible tool handoff incomplete')
    if (data['pid'] != details['pid'] or data['qt'] not in {section['QtVersion'], section.get('QtCompatiblePatch')} or
            not data.get('ready') or not data.get('adapterProbe') or
            not all(row.get('unchanged') and 'probe' in row for row in data['windows'])):
        raise SystemExit('Missing or inconsistent window evidence')
    if args.dock_check or args.mdi_check:
        expected = mdi_root / 'generic/WindowChangerMdi.dll'
        if (not data.get('windows') or not data.get('hostPlugin') or
                not expected.samefile(data['hostPlugin']) or digest(expected) != hashes[expected.name]):
            raise SystemExit('Missing host or loaded a different generic plugin')
    if args.dock_check:
        dock = data.get('dock', {})
        checks = ('first', 'left', 'float', 'nativeOff', 'systemMenu', 'redock', 'closed', 'reopened', 'originalOff', 'document')
        if args.dock_state_check:
            for key in ('hostClose', 'hostFloat', 'toolClose', 'toolDock'):
                stage = dock.get(key, {})
                if (stage.get('refreshed') is not True or stage.get('kept') is not True
                        or stage.get('changes', 0) < 2 or stage.get('paints', 0) < 1
                        or any(stage.get(k) != 0 for k in ('hidden', 'invalid', 'transfers'))):
                    raise SystemExit(f'Incomplete dock state change {key}: {dock}')
        if args.dock_tabs_check:
            checks = ('first', 'left', 'closeCancelled', 'floatCancelled', 'restored', 'originalOff', 'document')
        if args.dock_skin_check:
            checks = ('hostTitle', 'firstReturn', 'secondReturn', 'hostAction', 'cancelled', 'originalOff', 'body')
        if args.initial_float_check:
            checks += ('startup',)
        if args.dock_action_check:
            checks += ('added', 'action', 'actionAfterReopen')
        if args.vertical_check:
            checks += ('horizontal', 'vertical')
        if not dock.get('panels') or not all(dock.get(check) is True for check in checks):
            raise SystemExit(f'Incomplete dock acceptance: {dock}')
        print('Stock dock acceptance passed. Main frame only probed.')
        if not args.mdi_cycle:
            return
    if args.tab_baseline or args.menu_extension_check:
        cycle = data['cycle']
        trace = cycle.get('tabTrace', {})
        if (not all(cycle.get('extension', {}).get(k) is True for k in ('reordered', 'preserved', 'custom', 'tabs', 'back'))
                or set(trace) != {'initial', 'extended', 'tabbed', 'restored'}
                or trace['initial']['modified'] or trace['initial'] != trace['extended']
                or not trace['tabbed']['tabbed'] or trace['restored']['tabbed']):
            raise SystemExit(f'Incomplete menu and tab sequence: {trace}')
        if args.tab_baseline:
            if not cycle.get('noPlugin'):
                raise SystemExit('Unexpected title plugin in baseline')
            print('Unadapted tab sequence recorded.')
            return
        baseline = args.menu_extension_check.resolve(strict=True)
        reference = json.loads((baseline / 'windows.json').read_text(encoding='utf-8'))
        launch_ref = json.loads((baseline / 'launch.json').read_text(encoding='utf-8'))
        compared = {k: v for k, v in hashes.items() if k != 'WindowChangerMdi.dll'}
        if (launch_ref['exit'] or launch_ref['sha256'] != compared or launch_ref['pid'] != reference['pid']
                or b'child-exit=0; timed-out=0; inactive=1' not in (baseline / 'desktop.log').read_bytes()
                or not reference['cycle'].get('noPlugin') or reference['cycle']['tabTrace'] != trace
                or cycle['modifiedBefore'] != trace['restored']['modified']):
            raise SystemExit(f'Tab sequence differs from unadapted application: {trace}')
        details['tabReference'] = baseline.name
        (folder / 'launch.json').write_text(json.dumps(details, indent=2, ensure_ascii=False), encoding='utf-8')
        print('Menu and tab states match the unadapted application.')
    if args.document_style_baseline or args.document_style_check:
        cycle = data['cycle']
        skin = cycle.get('documentStyle', {})
        if (skin.get('localSheet') != args.local_sheet or skin.get('ancestorSheet', False) != args.ancestor_sheet
                or skin.get('applicationSheet', False) != args.application_sheet
                or skin.get('mixedSheet', False) != args.mixed_sheet
                or skin.get('formControls', False) != args.form_sheet
                or (args.mixed_sheet and (skin.get('editorText') is not True
                    or skin.get('editorPalettes') is not True or skin.get('editorColors') != ['#116644', '#614295', '#925741']))
                or (args.application_sheet and (skin.get('windowText') != '#345678' or not all(
                    skin.get(k) is True for k in ('inheritedAtPolish', 'globalInitiallyEmpty', 'globalApplied'))))
                or skin.get('proxyDepth') != depth or skin.get('proxyStyle') != bool(depth)
                or skin.get('applicationProxy', False) != args.application_proxy
                or (depth == 2 and not skin.get('innerChanged')) or not all(skin.get(k) is True for k in ('firstStyle', 'secondStyle', 'sameMenu'))
                or len(skin.get('beforeBody', [])) != 5 or len(skin.get('afterBody', [])) != 5
                or skin['beforeBody'][-1] or skin.get('paints', 0) <= 0 or skin.get('hidden') or skin.get('expiredClose')):
            raise SystemExit(f'Incomplete document style sequence: {skin}')
        if args.document_style_baseline:
            if not cycle.get('noPlugin'):
                raise SystemExit('Unexpected title plugin in style baseline')
            print('Stock document style sequence recorded.')
            return
        baseline = args.document_style_check.resolve(strict=True)
        reference = json.loads((baseline / 'windows.json').read_text(encoding='utf-8'))
        stock = reference['cycle']['documentStyle']
        launch_ref = json.loads((baseline / 'launch.json').read_text(encoding='utf-8'))
        compared = {k: v for k, v in hashes.items() if k != 'WindowChangerMdi.dll'}
        if (launch_ref['exit'] or launch_ref['sha256'] != compared or launch_ref['pid'] != reference['pid']
                or b'child-exit=0; timed-out=0; inactive=1' not in (baseline / 'desktop.log').read_bytes()
                or stock.get('localSheet') != args.local_sheet or stock.get('ancestorSheet', False) != args.ancestor_sheet
                or stock.get('applicationSheet', False) != args.application_sheet
                or stock.get('mixedSheet', False) != args.mixed_sheet
                or stock.get('formControls', False) != args.form_sheet
                or (args.mixed_sheet and (stock.get('editorText') is not True
                    or stock.get('editorPalettes') is not True or stock.get('editorColors') != ['#116644', '#614295', '#925741']))
                or (args.application_sheet and (stock.get('windowText') != '#345678' or not all(
                    stock.get(k) is True for k in ('inheritedAtPolish', 'globalInitiallyEmpty', 'globalApplied', 'secondStyle'))))
                or stock.get('proxyDepth') != depth or stock.get('proxyStyle') != bool(depth)
                or stock.get('applicationProxy', False) != args.application_proxy
                or (depth == 2 and not stock.get('innerChanged'))
                or not reference['cycle'].get('noPlugin') or cycle['modifiedBefore'] != skin['afterBody'][-1]
                or skin['beforeBody'] != stock['beforeBody'] or skin['afterBody'][:4] != stock['afterBody'][:4]):
            raise SystemExit(f'Document dimensions or initial state differ from stock: {skin}')
        if sheet:
            # A color-only rule must not resize or dirty the blank form.
            # Stock Designer can mark it dirty after a transient full-size resize.
            if (skin['sizes'] or skin['beforeBody'] != skin['afterBody'] or not cycle['modifiedMax']
                    or not cycle.get('cancelled') or not cycle.get('checks', {}).get('veto')):
                raise SystemExit(f'Unexpected color change or lost close veto: {skin}')
            if stock['afterBody'][-1]:
                sizes = stock['sizes']
                if (not sizes or sizes[0][:2] != stock['beforeBody'][2:4]
                        or sizes[-1] != stock['afterBody'] or len(sizes) < 2):
                    raise SystemExit(f'Unexplained stock modification: {stock}')
                details['stockTransientResize'] = sizes
        elif (skin['afterBody'] != stock['afterBody'] or not stock['sizes']
              or stock['sizes'][-1][:4] != stock['afterBody'][:4]
              or [size[:4] for size in skin['sizes']] != [stock['afterBody'][:4]]):
            raise SystemExit(f'Document size or modified flag differs from stock: {skin}')
        details['styleReference'] = baseline.name
        (folder / 'launch.json').write_text(json.dumps(details, indent=2, ensure_ascii=False), encoding='utf-8')
    if args.mdi_cycle and not data.get('cycle', {}).get('restored'):
        raise SystemExit('Incomplete MDI cycle. Inspect windows.json')
    if args.mdi_check:
        if args.document_style_check:
            style = data['cycle'].get('documentStyle', {})
            if (not all(style.get(k) is True for k in ('firstStyle', 'secondStyle', 'sameRow', 'sameMenu'))
                    or style.get('paints', 0) <= 0 or any(style.get(k) != 0 for k in ('invalidPaints', 'hidden', 'expiredClose'))
                    or not all(style.get(stage, {}).get(k) is True for stage in ('initial', 'after')
                               for k in ('frame', 'hit', 'left', 'role', 'shade', 'disabled'))):
                raise SystemExit(f'Incomplete per-document skin change: {style}')
        checks = data['cycle'].get('checks', {})
        if not checks or not all(checks.values()):
            raise SystemExit(f'MDI acceptance failed: {checks}')
        if args.confirmation_check:
            result = data['cycle'].get('confirmations', {})
            required = {'shown': 2, 'cancelled': 2, 'blocked': 2, 'unblocked': 2, 'commands': 2,
                        'attemptsDuringModal': 1, 'originalPaints': 0, 'originalEnabled': 0, 'rowHides': 0, 'valid': True}
            if any(result.get(k) != v for k, v in required.items()):
                raise SystemExit(f'Missing confirmation sequence or unexpected original control: {result}')
        if args.moved_menu_check and data['cycle'].get('movedMenu') != {'items': 2, 'actionsRegistered': False, 'lights': 1}:
            raise SystemExit('Expected one retained close and one unrelated action without registration')
        if args.custom_menu_check and data['cycle'].get('customMenu') != {'declared': not args.moved_menu_check, 'business': 1, 'close': 1}:
            raise SystemExit('Missing or misrouted custom menu command')
        if args.menu_skin_check and data['cycle'].get('earlyIconRemoved') is not True:
            raise SystemExit('Missing pre-show icon change')
        if args.menu_extension_check:
            extended = data['cycle'].get('extension', {})
            if not all(extended.get(k) is True for k in ('reordered', 'preserved', 'custom', 'tabs', 'back', 'popup', 'independent')):
                raise SystemExit(f'Incomplete MDI menu extension check: {extended}')
        if args.mirror_check:
            mirror = data['cycle'].get('mirror', {})
            if not mirror or not all(mirror.values()):
                raise SystemExit(f'Mirrored MDI acceptance failed: {mirror}')
        if args.document_check:
            cycle = data['cycle']
            keys = {'frame', 'hit', 'left', 'role', 'shade', 'disabled'}
            for phase in ('normal', 'normalAgain'):
                if not all(cycle.get(phase, {}).get(key) is True for key in keys):
                    raise SystemExit(f'Incomplete document title: {phase}')
            paints = [row for row in cycle['startup'] if row[0] == 'QMdiSubWindow' and row[1] == 12]
            modified_at_start = (cycle['tabTrace']['initial']['modified'] if args.menu_extension_check
                                 else cycle['documentStyle']['beforeBody'][-1] if args.document_style_check
                                 else cycle['modifiedBefore'])
            if (not paints or not all(row[5] for row in paints) or modified_at_start or
                    not cycle.get('shaded') or not cycle.get('unshaded')):
                raise SystemExit('Unexpected initial paint, modification or shade transition')
        print('MDI acceptance passed. Main frame only probed.')
        return
    if not data['windows']:
        print('No visible widget at this sample. The title template remains unverified.')
        return
    if args.show_preview_panel:
        print('Preview panel observation:', data.get('previewPanel'))
    else:
        print('Read-only survey complete. A rejected template is not a passing adaptation.')


if __name__ == '__main__':
    main()
