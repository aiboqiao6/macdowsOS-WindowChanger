"""Offline checks for mixed registration states in structural snapshots."""
from pathlib import Path
import hashlib
import json
import runpy
from tempfile import TemporaryDirectory
import unittest

report = runpy.run_path(str(Path(__file__).with_name('device-owner-report.py')))
title_states = report['title_states']


def sample(**counts):
    return dict(status='自动候选', Visible=True, CloakFlags=0, FrameStyle='00CF0000:00000000',
                Observations=sum(counts.values()),
                TitleStates=[dict(State=name, Count=n) for name, n in counts.items()])


class CaptionOverlay(unittest.TestCase):
    def test_native_owners(self):
        base = dict(sample(unmarked=1), ClassName='Chrome_WidgetWin_1', OwnerClass='',
                    ChildPaths=['Chrome_RenderWidgetHostHWND'], groups='04/05/06')
        def classify(role, count=None, **changes):
            return report['desktop'](dict(base, NativeCaptionRole=role, NativeCaptionButtons=count, **changes), {}, True)[:2]
        self.assertEqual(classify('browser-views'), ('需宿主','04'))
        self.assertEqual(classify('application-frame-split', ClassName='ApplicationFrameWindow'), ('需宿主','14'))
        self.assertEqual(classify('chrome-overlay',3), ('需宿主','05'))
        for role,count in [('browser-views',3),('application-frame-split',None),('chrome-overlay',None),('other',2)]:
            self.assertEqual(classify(role,count)[1], '04/05/06')
        key = report['layout_key']
        self.assertNotEqual(key(base), key(dict(base, NativeCaptionRole='browser-views')))
        old = dict(base, NativeCaptionButtons=3)
        self.assertEqual(key(old), key(dict(old, NativeCaptionRole='chrome-overlay')))

    def test_caption_container_precedes_frame(self):
        for style in ('00CF0000', '00C70000', '00000000'):
            view = dict(sample(unmarked=1), ClassName='Chrome_WidgetWin_1', FrameStyle=style+':00040000',
                        ChildPaths=['Chrome_RenderWidgetHostHWND','Intermediate D3D Window'])
            for count in (1, 2, 3):
                self.assertEqual(report['desktop'](dict(view, NativeCaptionButtons=count), {}, True)[:2],
                                 ('需宿主', '05'))
            for count in (None, True, 0, 4, '3'):
                self.assertEqual(report['desktop'](dict(view, NativeCaptionButtons=count), {}, True)[1],
                                 '04/05/06')


class TransientPopup(unittest.TestCase):
    def test_keep_title_capable_windows(self):
        view = dict(sample(unmarked=1), ClassName='Qt6111QWindowPopupSaveBitsOwnDC',
                    FrameStyle='80000000:00080088', ChildPaths=[])
        def classify(**changes):
            row = dict(view, **changes)
            row['status'] = report['desktop'](row, {}, True)[0]
            return title_states([row])['total']
        self.assertEqual(classify(), 0)
        self.assertEqual(classify(ClassName='Qt5152QWindowPopupSaveBits'), 0)
        for change in (dict(ClassName='Qt6111QWindowToolSaveBitsOwnDC'),
                       dict(ClassName='Qt6111QWindowPopupSaveBitsOwnDCExtra'),
                       dict(ChildPaths=['TitlePanel']), dict(NativeCaptionButtons=1),
                       dict(FrameStyle='80080000:00080088'), dict(FrameStyle='80CF0000:00080088'),
                       dict(FrameStyle='80000000:000C0088'), dict(Profiles=[dict(Id=257, Count=1)])):
            with self.subTest(change=change):
                self.assertEqual(classify(**change), 1)


class PictureFrames(unittest.TestCase):
    def test_field_evidence(self):
        view = dict(sample(unmarked=1), ClassName='WTWindow', ChildPaths=['Button','Edit'])
        desktop = report['desktop']
        self.assertEqual(desktop(view, {}, True)[:2], ('待判定', '09'))
        for child in ['_EL_PicBox', 'CPageControl', '_EL_ShapeBox', 'OwnerDraw']:
            self.assertEqual(desktop(dict(view, ChildPaths=view['ChildPaths']+[child]), {}, True)[1], '')
        bound = dict(view | sample(bound=1), Profiles=[dict(Id=301,Count=1)], FrameStyle='00000000:00000000')
        self.assertEqual(desktop(bound, {}, True)[:2], ('已绑定', '09'))

    def test_page_picture_structure(self):
        paths = ['CPageControl', '_EL_PicBox', '_EL_ShapeBox', '_EL_ShapeBox/_EL_Label']
        view = dict(sample(unmarked=1), ClassName='WTWindow', FrameStyle='14CA0000:00000100', ChildPaths=paths)
        desktop = report['desktop']
        self.assertEqual(desktop(view, {}, True)[:2], ('需宿主', '09'))
        self.assertEqual(desktop(view, {}, False)[:2], ('待判定', '09'))
        for child in paths:
            nested = ['Page/' + p if p == child else p for p in paths]
            self.assertNotEqual(desktop(dict(view, ChildPaths=nested), {}, True)[0], '需宿主')
        self.assertNotEqual(desktop(dict(view, ClassName='Other'), {}, True)[0], '需宿主')
        self.assertEqual(desktop(dict(view, CloakFlags=1), {}, True)[0], '非标题候选')


class RibbonFrames(unittest.TestCase):
    def classify(self, paths, visible=True, cls='Afx:00007FF7B1230000:0', style='16CF0000'):
        window = dict(sample(unmarked=1), ClassName=cls, FrameStyle=style + ':00080100', ChildPaths=paths)
        return report['desktop'](window, {}, visible)[:2]

    def test_direct_bcg_ribbon(self):
        children = ['BCGPRibbonBar:b1230000:8:10003:10', 'BCGPRibbonStatusBar:b1230000:8:10003:10']
        self.assertEqual(self.classify(children), ('需宿主', '12'))
        self.assertEqual(self.classify(children + ['MDIClient'], style='16000000'), ('需宿主', '12'))
        self.assertEqual(self.classify(children, False), ('待判定', '12'))

    def test_unrelated_bcg_controls(self):
        for child in ('BCGPRibbonStatusBar:1', 'BCGPGridCtrl:2', 'Page/BCGPRibbonBar:3',
                      'BCGPRibbonBar:1/Toolbar', 'BCGPRibbonBarTool:1'):
            self.assertNotEqual(self.classify([child]), ('需宿主', '12'))
        self.assertNotEqual(self.classify(['BCGPRibbonBar:1'], cls='#32770'), ('需宿主', '12'))


class PackageTitles(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.exe = self.root / 'Host.exe'
        self.exe.write_bytes(b'Windows.UI.Xaml')
        self.digest = hashlib.sha256(self.exe.read_bytes()).hexdigest()
        self.item = dict(path=str(self.exe), kind='gui', sha256=self.digest,
                         group='Compiled XAML + WebView2', hints=['Windows App SDK'])
        self.manifest = self.root / 'AppxManifest.xml'
        self.xml = ('<Package xmlns="urn:example"><Dependencies>'
                    '<PackageDependency Name="Microsoft.WindowsAppRuntime.1.7"/>'
                    '</Dependencies><Applications><Application Executable="HOST.EXE" '
                    'EntryPoint="Windows.FullTrustApplication"/></Applications></Package>')
        self.manifest.write_text(self.xml)
        (self.root / 'App.xbf').write_bytes(b'XBF\0')
        source = dict(file=str(self.root / 'resources.pri'), executable=self.exe.name)
        host = dict(contract='full-trust', identifiers=['TitleBarTemplateSelector'],
                    titles=[dict(type='App.Caption')], sources=[source])
        control = dict(type='Caption', base='Microsoft.UI.Xaml.Controls.UserControl')
        dll = self.root / 'Title.dll'
        dll.write_bytes(b'metadata')
        info = dict(path=str(dll), sha256=hashlib.sha256(dll.read_bytes()).hexdigest(), types=[control])
        for name, data in [('hosts', dict(records=[host])), ('presenter-contracts', dict(metadata=[info]))]:
            (self.root / f'xaml-{name}.json').write_text(json.dumps(dict(inventoryTime=1, **data)))

    def test_host_inventory(self):
        files = [dict(path=name) for name in ('host/a.h','host/parts/b.h','README.md')]
        manifest = dict(files=files, hostIntegrations=['host/parts/b.h','host/a.h'])
        self.assertEqual(report['host_files'](self.root,manifest), {'host/a.h','host/parts/b.h'})
        for names in (['host/a.h'], ['host/a.h']*2, ['README.md','host/a.h']):
            with self.assertRaises(ValueError):
                report['host_files'](self.root,dict(files=files,hostIntegrations=names))
        files.append(dict(path='host/../outside.h'))
        manifest['hostIntegrations'].append(files[-1]['path'])
        with self.assertRaises(ValueError):
            report['host_files'](self.root,manifest)

    def test_mixed(self):
        def classify(**changes):
            return report['classify'](dict(self.item, **changes), {}, {})['groups']
        self.assertEqual(classify(), '07/14')
        self.assertEqual(classify(sha256='0'*64), '07')
        self.manifest.write_text(self.xml.replace('HOST.EXE', 'Other.exe').replace(
            '</Package>', '<Extension Executable="Host.exe"/></Package>'))
        self.assertEqual(classify(), '07')

    def test_scoped(self):
        other = self.root / 'copy' / self.exe.name
        other.parent.mkdir()
        other.write_bytes(self.exe.read_bytes())
        def hints(**changes):
            return report['packaged_title_hints'](self.root, [dict(self.item, **changes),
                                                             dict(self.item, path=str(other))])
        self.assertEqual(list(hints()), [(self.exe, self.digest)])
        self.assertEqual(hints()[(self.exe, self.digest)][0], '16')
        self.assertFalse(hints(sha256='0'*64))
        for key in ('Windows.FullTrustApplication', 'HOST.EXE', 'Microsoft.WindowsAppRuntime.'):
            self.manifest.write_text(self.xml.replace(key, 'other'))
            self.assertFalse(hints())
        self.manifest.write_text(self.xml)
        (self.root / 'Title.dll').write_bytes(b'changed')
        self.assertFalse(hints())


class RegistrationReport(unittest.TestCase):
    def test_template_roles(self):
        classify = report['standard_modal_template']
        row = dict(host='#32770', frame='system-caption', style=0x90c808c8, exStyle=0,
                   children={'static':1, 'button':2, 'edit':1}, ownerDrawButtons=0)
        self.assertTrue(classify(row))
        self.assertTrue(classify(dict(row, children={'static':2}, style=0x80c808c8)))
        for flag in (0x80, 0x400, 0x80000, 0x40000000, 0x40000, 0x10000, 0x20000):
            self.assertFalse(classify(dict(row, style=row['style'] ^ flag)))
        for changes in [dict(children={}), dict(children={'TitleBar':1}), dict(ownerDrawButtons=1),
                        dict(host='Other'), dict(exStyle=0x80)]:
            self.assertFalse(classify(dict(row, **changes)))

    def test_library_dialog_stats(self):
        count = report['library_dialog_stats']
        t = dict(host='#32770', frame='system-caption', style=0x80c800c8, exStyle=0,
                 children={'static':1, 'msctls_progress32':1}, ownerDrawButtons=0)
        other = dict(t, children={'msctls_progress32':1, 'static':1})
        mini = dict(t, frame='system-caption+min', style=0x80ca00c0, children={'listbox':1})
        images = {'a': dict(templates={'system-caption':2, 'embedded-page':1},
                            captionLayouts=[t,dict(t,children={})]),
                  'b': dict(templates={'system-caption':2,'system-caption+min':1},
                            captionLayouts=[other,dict(t,exStyle=0x200),mini])}
        self.assertEqual(count(images, ['a','a','b']), dict(total=5, distinct=4, closeOnly=4,
                         minimize=1, emptyBody=1, progress=3, listBox=1))
        self.assertIsNone(count(images, []))
        del images['a']['captionLayouts']
        self.assertIsNone(count(images, ['a','b']))
        images['b']['captionLayouts'][-1] = t
        with self.assertRaises(ValueError):
            count(images, ['b'])

    def test_console_titles(self):
        classify = report['console_roles']
        qt = ['QWindowsIntegration','QWindowsContext','QWindowsWindow','QWidgetWindow',
              'QWidgetPrivate','QApplicationPrivate','QDialogPrivate']
        info = dict(imports=['CreateWindowExW', 'MessageBoxW'], libraries=['user32.dll'])
        template = dict(host='#32770', frame='system-caption', style=0x80c800c0, exStyle=0x200,
                        children={'static':4,'button':1,'edit':5}, ownerDrawButtons=0)
        evidence = dict(qtPlatform=qt, layouts=[])
        result = classify(info, evidence)
        self.assertEqual((result['groups'],result['dialogGroups']), ('20','09'))
        self.assertEqual(result['calls'], ['CreateWindowExW'])
        for name in ['Qt6Gui.dll','QT5COREd.dll']:
            self.assertNotIn('groups',classify(dict(info,libraries=[name]),evidence))
        self.assertNotIn('groups',classify(info,dict(evidence,qtPlatform=qt[:-1])))
        self.assertNotIn('groups',classify(dict(info,imports=[]),evidence))
        bare = dict(imports=[], libraries=[])
        for flags, expected in [(0x200, True), (0x280, False), (0x20000, False)]:
            result = classify(bare,dict(qtPlatform=[],layouts=[dict(template,exStyle=flags)]))
            self.assertEqual(result.get('dialogGroups')=='09',expected)
            self.assertNotIn('groups',result)
        self.assertNotIn('dialogGroups',classify(bare))
        self.assertEqual(classify(dict(bare,imports=['TaskDialogIndirect']))['dialogGroups'],'09')

    def test_legacy(self):
        self.assertIsNone(title_states([]))
        self.assertIsNone(title_states([sample(bound=1), dict(Observations=1)]))

    def test_mixed_signature(self):
        result = title_states([sample(bound=2, original=1, registered=3, unmarked=1, unconfirmed=4),
                               dict(sample(denied=1), status='需宿主')])
        self.assertEqual(result, dict(total=12, boundPercent=16.67,
                         counts=dict(bound=2, original=1, registered=3, unmarked=1, unconfirmed=4, denied=1)))

    def test_visibility(self):
        hidden = [dict(sample(bound=1), **v) for v in
                  [dict(Visible=False), dict(CloakFlags=2), dict(FrameStyle='00CF0000:08000080')]]
        self.assertEqual(title_states(hidden), dict(total=0, boundPercent=None, counts={}))

    def test_caption_removed(self):
        row = dict(sample(bound=1, registered=1, original=1, unmarked=5), status='非标题候选')
        self.assertEqual(title_states([row])['total'], 3)

    def test_layout_delta(self):
        wpf = dict(sample(unmarked=1), ClassName='HwndWrapper[abc;]', OwnerClass='',
                   ChildPaths=[], groups='17')
        other = dict(wpf, ClassName='HwndWrapper[xyz;]', FrameStyle='00CC0000:00040000')
        child = dict(other, OwnerClass=other['ClassName'])
        tab = dict(wpf, ClassName='Tauri Window', groups='03', ChildPaths=['WRY_WEBVIEW'])
        rebuilt = dict(tab, ChildPaths=['WRY_WEBVIEW','WRY_WEBVIEW/Chrome_WidgetWin_0'])
        bound = dict(wpf, **sample(bound=1))
        self.assertEqual(report['layout_delta']([other, child, wpf, rebuilt, bound], [wpf, tab]),
                         dict(reused=[1,4], new=[2], duplicate=[3], managed=[5]))

    def test_minimized_shell(self):
        old = dict(sample(unmarked=1), ClassName='Chrome_WidgetWin_1', OwnerClass='',
                   groups='04/05/06', ChildPaths=['Intermediate D3D Window', 'Chrome_RenderWidgetHostHWND'])
        mini = dict(old, MinimizedObservations=1, ChildPaths=['Intermediate D3D Window'])
        rows = [mini, dict(mini, MinimizedObservations=0), dict(mini, OwnerClass='Other'),
                dict(mini, NativeCaptionButtons=3), dict(mini, ChildPaths=['Custom'])]
        delta = report['layout_delta'](rows, [old])
        self.assertEqual(delta['minimizedShell'], [1])
        self.assertEqual(delta['reused'], [1])
        self.assertEqual(delta['managed'], [])
        self.assertEqual(delta['new'], [2,3,4,5])
        self.assertEqual(report['layout_delta']([mini], [])['new'], [1])

    def test_wpf_menu(self):
        row = dict(sample(unmarked=1), ClassName='HwndWrapper[abc;]', FrameStyle='00C70000:00000080',
                   ChildPaths=[], OwnerClass='HwndWrapper[abc;]')
        self.assertEqual(report['desktop'](row, {}, True)[:2], ('待判定','17'))
        self.assertEqual(report['desktop'](dict(row,WpfOwnedTool=True), {}, True)[:2], ('自动候选','17'))
        row['WpfTitleRole'] = 'platformui-buttons'
        self.assertEqual(report['desktop'](row, {}, True)[:2], ('自动候选','17'))

    def test_owned_layout_identity(self):
        row = dict(sample(unmarked=1), ClassName='HwndWrapper[abc;]', groups='17',
                   FrameStyle='00C70000:00000080', OwnerClass='HwndWrapper[abc;]',
                   WpfOwnedTool=True, ChildPaths=['HwndWrapper[abc;]/Button'])
        rebuilt = dict(row, ChildPaths=['HwndWrapper[xyz;]/Button'])
        sibling = dict(row, ChildPaths=['HwndWrapper[abc;]/Edit'])
        foreign = dict(row, WpfOwnedTool=False)
        self.assertEqual(report['layout_delta']([rebuilt, sibling, foreign], [row]),
                         dict(reused=[1], new=[2, 3], duplicate=[], managed=[]))

    def test_command_sheets(self):
        classify, key = report['desktop'], report['layout_key']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='', groups='09',
                   ChildPaths=['Button','SysTabControl32'])
        layouts = []
        for roles in report['COMMAND_SHEETS']:
            style = int(roles[:8], 16) & 0xc0cf0000
            ex = 0x10001 if roles.endswith(' report') else 0x10000
            item = dict(row, FrameStyle=f'{style:08X}:{ex:08X}', CommandSheet=roles)
            layouts.append(item)
            self.assertEqual(classify(item,{},True)[:2],('自动候选','09'))
            for change in [dict(CommandSheet=None), dict(CommandSheet=roles+' push'),
                           dict(FrameStyle=f'{style:08X}:00010080'), dict(Visible=False),
                           dict(FrameStyle=f'{style ^ 0x40000:08X}:{ex:08X}')]:
                self.assertNotEqual(classify(dict(item,**change),{},True)[0],'自动候选')
        self.assertEqual(len(set(map(key, layouts))),7)
        self.assertNotEqual(classify(dict(row,FrameStyle='80CF0000:00010000',
                                          CommandSheet='80CF00C8 report'),{},True)[0],'自动候选')

    def test_independent_option_panels(self):
        classify, key = report['desktop'], report['layout_key']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='', groups='09',
                   FrameStyle='00CF0000:00010100', ChildPaths=['Static'], OptionPanel='label')
        layouts = [dict(row, FrameStyle=f'{style:08X}:00010100', OptionPanel=roles)
                   for style,roles in report['OPTION_PANELS']]
        self.assertEqual(len({key(layout) for layout in layouts}), 7)
        for layout in layouts:
            self.assertEqual(classify(layout,{},True)[:2],('自动候选','09'))
            self.assertNotEqual(classify(dict(layout,OptionPanel=None),{},True)[0], '自动候选')
        for ex in (0, 0x10001, 0x10080, 0x10400, 0x10020, 0x90000, 0x8010000):
            self.assertNotEqual(classify(dict(row,FrameStyle=f'00CF0000:{ex:08X}'),{},True)[0],'自动候选')
        for flags in (0x80cf0000,0x00cb0000,0x40cf0000,0x00cc0000,0x00c70000):
            self.assertNotEqual(classify(dict(row,FrameStyle=f'{flags:08X}:00010100'),{},True)[0],'自动候选')
        for roles in ('label label label', 'label edit', 'icons label push push push', ''):
            self.assertNotEqual(classify(dict(row,OptionPanel=roles),{},True)[0],'自动候选')
        self.assertEqual(report['coverage'](layouts)['marked'],0)
        self.assertEqual(key(dict(row,OptionPanel=None)),key({k:v for k,v in row.items() if k!='OptionPanel'}))

    def test_standard_modal_panels(self):
        classify = report['desktop']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='#32770', groups='09',
                   FrameStyle='80C80000:00010001', FixedPopupDialog=True)
        for body in report['PANEL_BODIES']:
            paths = sorted(body)
            if 'ComboBox' in body:
                paths.append('ComboBox/Edit')
            if 'SysListView32' in body:
                paths.append('SysListView32/SysHeader32')
            view = dict(row, ChildPaths=paths)
            with self.subTest(paths=paths):
                self.assertEqual(classify(view, {}, True)[:2], ('自动候选','09'))
                for patch in (dict(FixedPopupDialog=False), dict(FrameStyle='80C80000:00010401'),
                              dict(ChildPaths=paths+['CustomTitle']), dict(ChildPaths=paths+['Static/Edit'])):
                    self.assertNotEqual(classify(dict(view, **patch), {}, True)[0], '自动候选')
        self.assertIsNone(report['fixed_panel_body']({'Static','SysLink','ComboBox/Edit'}))

    def test_composite_controls(self):
        classify = report['desktop']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='#32770', groups='09',
                   FrameStyle='80C80000:00010001', FixedPopupDialog=True)
        for paths, label in report['COMPOSITE_BODIES'].items():
            view = dict(row, ChildPaths=sorted(paths))
            self.assertEqual(classify(view, {}, True)[:2], ('自动候选', '09'))
            marked = dict(view, **sample(bound=1), Profiles=[dict(Id=301, Count=1)], FixedPopupDialog=False)
            self.assertIn(label, classify(marked, {}, True)[2])
            minimizable = dict(view, FrameStyle='80CA0000:00010001')
            self.assertEqual(classify(minimizable, {}, True)[0] == '自动候选', 'SysAnimate32' in paths)
            for patch in (dict(FixedPopupDialog=False), dict(FrameStyle='80C80000:00010401'),
                          dict(ChildPaths=sorted(paths | {'PrivateTitle'})),
                          dict(ChildPaths=sorted(paths | {'SysIPAddress32/Button'}))):
                self.assertNotEqual(classify(dict(view, **patch), {}, True)[0], '自动候选')

    def test_calendar_time_panel(self):
        classify = report['desktop']
        key = report['layout_key']
        paths = ['Button','Static','SysLink','SysMonthCal32','Dial','Time',
                 'Time/Static','Time/Edit','Time/msctls_updown32']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='#32770', groups='09',
                   FrameStyle='80C80000:00010001', FixedPopupDialog=True, ChildPaths=paths)
        self.assertEqual(classify(row, {}, True)[:2], ('自动候选', '09'))
        other = [p.replace('Time','Editor').replace('Dial','Display') for p in paths] + ['Editor/ListBox']
        self.assertEqual(key(row), key(dict(row, ChildPaths=other)))
        bound = dict(row, **sample(bound=1), Profiles=[dict(Id=301,Count=1)], FixedPopupDialog=False)
        bound['FrameStyle'] = '80880000:00010001'
        self.assertIn('月历', classify(bound, {}, True)[2])
        for patch in (dict(OwnerClass=''), dict(FixedPopupDialog=False), dict(ChildPaths=paths[:-1]),
                      dict(ChildPaths=paths+['Toolbar']), dict(ChildPaths=paths+['Dial/Edit']),
                      dict(FrameStyle='80CA0000:00010001'), dict(FrameStyle='80C80000:00010401')):
            self.assertNotEqual(classify(dict(row, **patch), {}, True)[0], '自动候选')

    def test_modal_body_capture(self):
        classify = report['desktop']
        row = dict(sample(unmarked=1), ClassName='#32770', OwnerClass='', groups='09',
                   FrameStyle='80C80000:00010201', FixedPopupDialog=True,
                   ChildPaths=['Button','Static','Edit'])
        result = classify(row, {}, True)
        self.assertEqual(result[:2], ('自动候选','09'))
        self.assertIn('内边框', result[2])
        plain = dict(row, FrameStyle='80C80000:00010001')
        self.assertNotEqual(report['layout_key'](row),report['layout_key'](plain))
        for child in ('ListBox','msctls_progress32'):
            self.assertEqual(classify(dict(plain, ChildPaths=['Static',child]),{},True)[:2],
                             ('自动候选','09'))
        mini = dict(plain, FrameStyle='80CA0000:00010001')
        self.assertEqual(classify(mini,{},True)[0],'自动候选')
        self.assertEqual(report['layout_key'](mini),report['layout_key'](plain))
        for flags in (0x20,0x80,0x400,0x80000,0x8000000):
            self.assertNotEqual(classify(dict(row,FrameStyle=f'80C80000:{flags:08X}'),{},True)[0],'自动候选')
        for change in (dict(ChildPaths=[]),dict(ChildPaths=['CustomTitle']),dict(FixedPopupDialog=False),
                       dict(FrameStyle='80C90000:00010001'),dict(FrameStyle='80CC0000:00010001')):
            self.assertNotEqual(classify(dict(row,**change),{},True)[0],'自动候选')
        managed = dict(row, **sample(bound=1), Profiles=[dict(Id=301,Count=1)], FixedPopupDialog=False)
        managed['FrameStyle']='80880000:00010201'
        self.assertEqual(classify(managed,{},True)[:2],('已绑定','09'))

    def test_live_profiles(self):
        for profile, cls, group in [(301,'ConsoleWindowClass','11'), (301,'Tauri Window','03'),
                                    (258,'HwndWrapper[one;]','17'), (282,'HwndWrapper[two;]','17')]:
            row = dict(sample(bound=1), ClassName=cls, ChildPaths=['WRY_WEBVIEW'],
                       Profiles=[dict(Id=profile,Count=1)],FrameStyle='00800000:00000000')
            self.assertEqual(report['desktop'](row,{},True)[:2], ('已绑定',group))
            self.assertIsNone(report['placement'](dict(row, **sample(bound=1,unmarked=1))))
            self.assertIsNone(report['placement'](dict(row, **sample(registered=1))))

    def test_navigation_transfer(self):
        body = 'ShellTabWindowClass/DUIViewWndClassName/DirectUIHWND'
        row = dict(sample(bound=1), ClassName='CabinetWClass', Profiles=[dict(Id=301,Count=1)],
                   FrameStyle='008F0000:00000000',ChildPaths=['ShellTabWindowClass',body])
        self.assertEqual(report['placement'](row)[1],'')
        for view in ('ShellTabWindowClass/SHELLDLL_DefView',body+'/CtrlNotifySink/SHELLDLL_DefView'):
            page = dict(row,ChildPaths=row['ChildPaths']+[view])
            self.assertEqual(report['desktop'](page,{},True)[:2],('已绑定','08'))
            held = dict(page,ChildPaths=page['ChildPaths']+['UIRibbonCommandBarDock'])
            self.assertEqual(report['placement'](held)[1],'')
            held.update(sample(original=1), FrameStyle='00CF0000:00000000')
            self.assertEqual(report['desktop'](held,{},True)[:2],('待判定','13'))
            visible = dict(held,ChildPaths=held['ChildPaths']+[report['RIBBON_SURFACE']])
            self.assertEqual(report['desktop'](visible,{},True)[:2],('自动候选','13'))
            self.assertEqual(report['desktop'](visible,{},False)[:2],('待判定','08/13'))
            bound = dict(row,ChildPaths=visible['ChildPaths']+['ToolbarWindow32'])
            self.assertEqual(report['desktop'](bound,{},True)[:2],('已绑定','13'))
            for missing in (report['RIBBON_SURFACE'],'ToolbarWindow32'):
                partial = dict(bound,ChildPaths=[p for p in bound['ChildPaths'] if p != missing])
                self.assertEqual(report['placement'](partial)[1],'')
            self.assertEqual(report['coverage']([held])['percent'],0)

    def test_island_replacements(self):
        row = dict(sample(registered=1), ClassName='Frame',
                   ChildPaths=['DRAG_BAR_WINDOW_CLASS','Windows.UI.Composition.DesktopWindowContentBridge'],
                   Profiles=[dict(Id=296,Count=1)], IslandTitleRole='tab-caption-replacements', MinimizedObservations=0)
        row['status'],row['groups'],_ = report['desktop'](row,{},True)
        self.assertEqual(row['status'],'已核对结构')
        self.assertEqual(report['layout_delta']([row],[])['managed'], [1])
        batch = [row, sample(bound=5), sample(unmarked=1)]
        self.assertEqual(report['coverage'](batch),dict(total=7, marked=5, structureOnly=1, percent=85.71))
        self.assertEqual(title_states(batch)['boundPercent'],71.43)
        for rejected in [dict(MinimizedObservations=1),dict(MinimizedObservations=None),
                         dict(Profiles=[]),dict(Profiles=[dict(Id=301,Count=1)]),
                         dict(ChildPaths=[]),dict(IslandTitleRole='tab-caption-triple'),
                         dict(CloakFlags=1),dict(Visible=False),dict(**sample(unmarked=1)),
                         dict(TitleStates=[dict(State='bound',Count=1)])]:
            self.assertEqual(report['coverage']([dict(row, **rejected),sample(bound=1)])['structureOnly'],0)

    def test_registered_minimized_island(self):
        row = dict(sample(registered=2), ClassName='Frame', Profiles=[dict(Id=296,Count=2)],
                   ChildPaths=['Windows.UI.Composition.DesktopWindowContentBridge'],
                   IslandTitleRole='active-island-group')
        for n in (1, 2):
            t = dict(row, MinimizedObservations=n)
            self.assertEqual(report['desktop'](t,{},True)[:2], ('待还原核验','15'))
            self.assertIsNone(report['placement'](t))
        for change in (dict(Profiles=[]), dict(Profiles=[dict(Id=301,Count=2)]),
                       dict(MinimizedObservations=True), dict(ChildPaths=[]), dict(**sample(bound=2))):
            t = dict(row, MinimizedObservations=1)
            t.update(change)
            self.assertNotEqual(report['desktop'](t,{},True)[0], '待还原核验')

    def test_static_qt_dialog_shape(self):
        base = dict(sample(unmarked=1), ChildPaths=[], ClassName='Qt51514QWindowIcon',
                    FrameStyle='80CC0000:00000000')
        def group(**changes):
            return report['desktop'](dict(base, **changes),{},True)[1]
        self.assertEqual(group(), '09')
        self.assertEqual(group(ClassName='Qt693QWindowIcon',FrameStyle='80C80000:00000000'), '09')
        for change in (dict(ClassName='Qt51514QWindowToolSaveBits'),dict(ChildPaths=['Render']),
                       dict(FrameStyle='80CF0000:00000000'),dict(FrameStyle='80C40000:00000000'),
                       dict(FrameStyle='80CC0000:00000080'),dict(ClassName='Qt7QWindowIcon')):
            self.assertNotEqual(group(**change), '09')

    def test_qt_embedded_renderer(self):
        base = dict(sample(unmarked=1), ClassName='Qt51514QWindowIcon', FrameStyle='80C40000:00000000',
                    ChildPaths=['Qt51514QWindowIcon', 'MMUIRenderSubWindowHW'])
        def classify(visible=True, **changes):
            return report['desktop'](dict(base, **changes), {}, visible)[0]
        self.assertEqual(classify(), '需宿主')
        self.assertEqual(classify(ClassName='Qt6111QWindowIcon'), '需宿主')
        self.assertNotEqual(classify(False), '需宿主')
        self.assertNotEqual(classify(ChildPaths=['Panel/MMUIRenderSubWindowHW']), '需宿主')
        self.assertNotEqual(classify(FrameStyle='80CC0000:00000000'), '需宿主')

    def test_minimized_observations(self):
        count = report['minimized_count']
        row = dict(sample(bound=1, unmarked=2), MinimizedObservations=2)
        self.assertEqual(count([row, dict(row, MinimizedObservations=0)]), 2)
        self.assertEqual(report['binding_cell'](row), '1/3')
        self.assertIsNone(count([row, sample(bound=1)]))
        for n in (-1, True, 4, 0.5):
            with self.assertRaises(ValueError):
                count([dict(row, MinimizedObservations=n)])

    def test_binding_cell(self):
        cell = report['binding_cell']
        self.assertEqual(cell(dict(Observations=1)), '未采集')
        self.assertEqual(cell(dict(sample(unmarked=2), status='非标题候选')), '—')
        self.assertEqual(cell(dict(sample(bound=1, original=1, unmarked=2), status='非标题候选')), '1/2')
        self.assertEqual(cell(sample(denied=1, unconfirmed=2)), '0/3')

    def test_active_island(self):
        row = dict(sample(registered=2), ClassName='Frame', FrameStyle='008F0000:00000000',
                   ChildPaths=['Windows.UI.Composition.DesktopWindowContentBridge'],
                   Profiles=[dict(Id=296,Count=2)], IslandTitleRole='active-island-group',
                   MinimizedObservations=0)
        row['status'],row['groups'],_ = report['desktop'](row,{},True)
        self.assertEqual(row['status'],'待验证输入')
        self.assertEqual(report['coverage']([row]),dict(marked=0,structureOnly=0,total=2,percent=0))
        for change in (dict(Visible=False),dict(CloakFlags=2),dict(MinimizedObservations=1),
                       dict(ChildPaths=[]),dict(Profiles=[dict(Id=301,Count=2)]),
                       dict(IslandTitleRole=None), sample(registered=1,original=1)):
            self.assertIsNone(report['placement'](dict(row,**change)))

    def test_drag_island_requires_live_layout(self):
        row = dict(sample(registered=1), ClassName='Frame', Profiles=[dict(Id=296,Count=1)],
                   ChildPaths=['DRAG_BAR_WINDOW_CLASS','Windows.UI.Composition.DesktopWindowContentBridge'],
                   IslandTitleRole='active-island-group', MinimizedObservations=0)
        self.assertEqual(report['placement'](row)[:2], ('待验证输入','15'))
        for role in ('tab-caption-replacements','active-island-group'):
            for n in (None, False, 0.0, 1):
                self.assertIsNone(report['placement'](dict(row, IslandTitleRole=role, MinimizedObservations=n)))

    def test_invalid_counts(self):
        for row in [dict(sample(bound=2), Observations=1), sample(missing=1), sample(bound=-1),
                    sample(registered=0), sample(bound=0.5), sample(bound=True)]:
            with self.subTest(row=row), self.assertRaises(ValueError):
                title_states([row])


if __name__ == '__main__':
    unittest.main()
