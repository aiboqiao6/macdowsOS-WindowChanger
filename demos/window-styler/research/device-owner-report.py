"""Reconcile the existing device snapshot, without launching any inventoried application."""
import argparse
import configparser
import hashlib
import json
import re
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

# Group IDs correspond to TODO.md. A route only applies if the runtime accepts
# the current title layout, command set, ABI and lifecycle.
ROUTES = [
    ('Tauri 整行', (), 'dom-title-layout.mjs', '页面宿主安装 Flex 标题'),
    ('Tauri 独立区', (), 'dom-title-layout.mjs', '页面宿主安装 Flex 或 Grid 标题，Material 三键横排也可由宿主主题载入 CSS'),
    ('Tauri 系统框', (301,), 'dom-title-layout.mjs', '原生 WRY，切入自绘需同步模块'),
    ('Chromium Views', (301,), 'chromium_views_prepare.py', '仅系统工具窗候选，主框与标签需源码构建'),
    ('Electron', (301,), 'electron-workbench.mjs electron-split.mjs dom-title-layout.mjs electron-local-overlay.mjs electron-local-preload.cjs vue-title.mjs', '系统标题由 301 处理。自绘需宿主交接，支持同步识别单行与多栏语义三键'),
    ('CEF Views', (301,), 'cef-views-title.h', '系统框候选，Views 横排需宿主'),
    ('WebView2', (301,), '', '系统框，核对控制器与子树'),
    ('Shell DirectUI', (301,), '', '系统标题，同线程 Ribbon 显示时交还，隐藏后核实导航页再接回'),
    ('Win32', (301,), '', '原生菜单、标准框、无子控件的标准重绘框、静态 Qt 5/6 单关闭系统弹窗和对话框'),
    ('Win32 MDI', (295,), 'win32-mdi-title.h', '核对文档和菜单所有权'),
    ('控制台', (301,), '', '经典原生宿主'),
    ('MFC', (295,298), 'mfc-ribbon-title.h mfc-pane-title.h mfc-ribbon-document.h mfc-ribbon-live.h', '295 配合文档库处理 MDI 子窗，298 处理 x64、x86 共享 MFC 功能区，停靠与浮动面板需宿主'),
    ('Windows Ribbon', (301,), 'native-ribbon-surface.h windows-ribbon-title.h windows-ribbon-session.h windows_ribbon_prepare.py windows-ribbon/lamps.xml windows-ribbon/maximized.cpp', '301 使用扩展 NetUI 标题的系统图标槽，合作宿主可在构建时生成快速访问栏命令'),
    ('Windows.UI.Xaml', (), 'island-title.h core-presenter-session.h', '宿主交入 XamlRoot，跨进程框架未自动接管'),
    ('XAML Islands', (296,301), 'island-desktop-caption.h island-drag-caption.h island-title.h', '296 支持拖动路由、搜索栏与独立返回键 Grid，301 支持系统框，跨进程外框需宿主'),
    ('WinUI 3', (266,), 'winui3-mixed-title.h winui3-presenter-drag.h', 'TitleBar 和支持的自绘 Grid'),
    ('WPF', (258,282), '', 'PlatformUI 仅 x64'),
    ('Windows Forms', (283,), 'FormsLight.cs NotificationTitle.cs', '标准表单、停靠、合并和工具条'),
    ('Avalonia', (280,), '', '匹配 FluentAvalonia AppWindow 版本'),
    ('Qt Widgets', (256,284), 'qt-title-light.h qt-stock-dock.h qt-live-dock.h qt-title-leases.h qt-composite-title.h qt-mdi-title.h', '检查 Qt 5/6 版本和编译器 ABI'),
    ('Qt Quick', (257,), 'InlineCaptionRow.qml', 'Qt 6，QML 标题优先，原生主窗、对话框、Sheet 和工具窗共用原生路径'),
    ('VCL', (301,), 'WindowChangerDragTitle.pas', '系统框，自绘标题需组件'),
    ('DuiLib', (299,), 'duilib-title/dui-title.h duilib-title/nim-title.h', '匹配共享库，其他皮肤需模板或源代码'),
    ('TXGui', (300,), 'txgui-title.h txgui-window.h', '仅匹配 x86 GF 分栏，其他需宿主'),
    ('NetUI', (297,), '', '匹配 Office 模块和文档或浮动面板'),
    ('JVM', (301,), 'SwingTitle.jar SwingWindowPress64.dll', '系统框，Swing 自绘需 Java agent'),
    ('Flutter', (301,), 'inline_window_caption.dart window-manager-0.3.9-owned.cmake', '系统框，自绘需 Dart 模块'),
    ('Tk', (301,), 'tk_title.py', '系统框，自绘需 Tkinter 模块'),
    ('Iced', (301,), 'iced_title.rs', 'winit 系统框，自绘需 Rust 模块'),
    ('MiaoUI Lite', (), 'miaoui-title.h', '宿主编入原生横排'),
    ('WMS', (), 'wms-subview-title.h wms-mapped-art.h wms-mapped-buttons.h wms_prepare.py', '宿主加载私有副本'),
]


RIBBON_SURFACE = 'UIRibbonCommandBarDock/UIRibbonCommandBar/UIRibbonWorkPane/NUIPane/NetUIHWND'

def read(path):
    return json.loads(path.read_bytes())


def host_files(bundle, manifest):
    # Include shared helpers not listed as primary integration points.
    listed = manifest['hostIntegrations']
    expected = {r['path'] for r in manifest['files'] if r['path'].startswith('host/')}
    if len(listed) != len(expected) or set(listed) != expected:
        raise ValueError('Host integration inventory mismatch')
    root = (bundle/'host').resolve()
    if not root.is_relative_to(bundle.resolve()):
        raise ValueError('Host directory outside bundle')
    for name in listed:
        if not (bundle/name).resolve().is_relative_to(root):
            raise ValueError('Invalid host integration path: ' + name)
    return expected


def deployment(bundle):
    raw = (bundle / 'runtime-manifest.json').read_bytes()
    manifest = json.loads(raw)
    files = {f['path']: f for f in manifest['files']}
    if len(files) != len(manifest['files']):
        raise ValueError('Duplicate package file')
    checked = set()

    def verify(name):
        if name not in checked:
            f = files[name]
            data = (bundle/name).read_bytes()
            if len(data) != f['bytes'] or hashlib.sha256(data).hexdigest() != f['sha256']:
                raise ValueError('Invalid package file: ' + name)
            checked.add(name)

    enabled = {}
    qt_groups = {}
    documents = set()
    for arch, prefix in [('x64', ''), ('x86', 'x86/')]:
        config = configparser.ConfigParser(interpolation=None)
        verify(prefix + 'adapters.ini')
        config.read(bundle / prefix / 'adapters.ini', encoding='utf-8-sig')
        header = config['Adapters']
        verify(prefix + header['StyleHook'])
        enabled[arch] = list(map(int,header['Ids'].split(',')))
        for number in enabled[arch]:
            section = config['Adapter' + str(number)]
            if section.get('ExistingTitle') != '1' or section.get('RetryBeforeShow') != '1':
                raise ValueError('Check activation settings for ' + str(number))
            verify(prefix + section['File'])
            if section.get('Framework') == 'qt' and number in (256, 257, 284):
                for key in ('QtVersion', 'QtMsvcVersions', 'QtCompatiblePatch'):
                    for version in section.get(key, '').split(','):
                        if version.strip():
                            if key == 'QtMsvcVersions':
                                base, sep, revision = section['File'].partition('-')
                                verify(prefix + base + sep + version.strip() + '-' + revision)
                            token = version.strip().replace('.', '')
                            qt_groups.setdefault(token, set()).add('21' if number == 257 else '20')
            if number == 295:
                adapter = section['File']
                companion = adapter.replace('MacdowsMdiInline-', 'MacdowsMfcMdi-')
                if companion != adapter and (companion + '\0').encode('utf-16le') in (bundle/prefix/adapter).read_bytes():
                    verify(prefix + companion)
                    documents.add(arch)
            if 'QtMinGWFile' in section:
                verify(prefix + section['QtMinGWFile'])
    sdk = host_files(bundle, manifest)
    for f in sdk:
        verify(f)
    for f in manifest['startupBridges']:
        verify(f)
    configured = set().union(*enabled.values())
    mapped = {id for _,ids,_,_ in ROUTES for id in ids}
    if mapped != configured:
        raise ValueError(f'Unmapped or missing routes {mapped ^ configured}')
    routes = []
    for n,(title,ids,paths,note) in enumerate(ROUTES,1):
        for name in paths.split():
            if 'host/'+name not in manifest['hostIntegrations']:
                raise ValueError(name)
            verify('host/'+name)
        if n == 5 and 'host/electron-flow-caption.ts' in sdk:
            verify('host/electron-flow-main.ts')
            verify('host/electron-flow-caption.ts')
            paths += ' electron-flow-main.ts electron-flow-caption.ts'
        if n == 20 and 'host/QtHost.exe' in sdk:
            for name in ('QtHost.exe', 'qt-host-start.cs', 'Build-QtHost.ps1'):
                verify('host/'+name)
                paths += ' '+name
            note += '，独立启动器支持原生主窗、所属工具窗、停靠面板及文档'
        if n == 5 and 'host/electron-icon-rows.mjs' in sdk:
            for name in ('electron-icon-rows.mjs', 'electron-icon-package.mjs'):
                verify('host/'+name)
                paths += ' '+name
        if n == 5 and 'host/electron-vue-captions.mjs' in sdk:
            for name in ('electron-vue-captions.mjs','electron-vue-package.mjs'):
                verify('host/'+name)
                paths += ' '+name
            note += '，Vue 字体图标与对话框标题槽支持离线样式构建'
        if n == 2 and 'host/tauri-material.css' in sdk:
            paths += ' tauri-material.css'
        active = {k: sorted(set(ids).intersection(v)) for k,v in enabled.items()}
        if n == 12:
            for arch, numbers in active.items():
                if 295 in numbers and arch not in documents:
                    numbers.remove(295)
        routes.append(dict(group=n, name=title, host=paths.split(), note=note, **active))
    return dict(enabled=enabled, verified=sorted(checked), routes=routes,
                hostFiles=len(sdk), manifestSha256=hashlib.sha256(raw).hexdigest(),
                qtGroups={v: '/'.join(sorted(g)) for v,g in qt_groups.items()})


def placement(t, *, include_pending=False):
    # A mixed signature does not imply that the unmarked instances share
    # another window's adapter. Only label unanimous observations here.
    profiles = t.get('Profiles', [])
    if not profiles or any(type(p['Id']) is not int or type(p['Count']) is not int or
                            p['Count'] <= 0 for p in profiles):
        return None
    n = t['Observations']
    if sum(p['Count'] for p in profiles) != n or n <= 0:
        return None
    ids = {p['Id'] for p in profiles}
    states = t.get('TitleStates', [])
    if len(states) != 1 or states[0]['Count'] != n:
        return None
    cls = t['ClassName']
    paths = t['ChildPaths']
    if (states[0]['State'] == 'registered' and ids == {296} and
            'Windows.UI.Composition.DesktopWindowContentBridge' in paths and
            type(t.get('MinimizedObservations')) is int and
            t.get('Visible') and t.get('CloakFlags') == 0):
        minimized = t['MinimizedObservations']
        if include_pending and 0 < minimized <= n:
            return '待还原核验', '15', '296 已登记，含最小化窗口，需逐窗还原后核实灯组、原键状态和输入'
        if minimized != 0:
            return None
        role = t.get('IslandTitleRole')
        if role == 'active-island-group':
            return '待验证输入', '15', '296 已布局替代灯组。尺寸查询不能证明相对图标的位置或实际鼠标派发，另行验证'
        if role == 'tab-caption-replacements' and 'DRAG_BAR_WINDOW_CLASS' in paths:
            return '已核对结构', '15', '296 同一租约内有单一标签和三个匿名键，未确认实际布局与输入'
    if states[0]['State'] != 'bound':
        return None
    group = ''
    if ids == {301}:
        if RIBBON_SURFACE in paths and 'ToolbarWindow32' in paths:
            group = '13'
        elif cls == 'ConsoleWindowClass':
            group = '11'
        elif cls == '#32770':
            if composite := COMPOSITE_BODIES.get(frozenset(paths)):
                return '已绑定', '09', '301，' + composite + '，保留原正文控件'
            if calendar_time_panel(set(paths)):
                return '已绑定', '09', '301，月历和复合时间编辑器，保留原时钟与微调控件'
            group = '09'
        elif cls == 'WTWindow':
            group = '09'
        elif cls == 'Tauri Window' and 'WRY_WEBVIEW' in paths:
            group = '03'
        elif ('ShellTabWindowClass' in paths and 'UIRibbonCommandBarDock' not in paths and
              'ShellTabWindowClass/DUIViewWndClassName/DirectUIHWND' in paths and
              any(view in paths for view in ('ShellTabWindowClass/SHELLDLL_DefView',
                  'ShellTabWindowClass/DUIViewWndClassName/DirectUIHWND/CtrlNotifySink/SHELLDLL_DefView'))):
            group = '08'
    else:
        groups = {str(i).zfill(2) for i, (_, adapters, _, _) in enumerate(ROUTES, 1)
                  if ids.intersection(adapters)}
        if len(groups) == 1 and all(any(i in entry[1] for entry in ROUTES) for i in ids):
            group = groups.pop()
    return '已绑定', group, '适配器 ' + '/'.join(map(str,sorted(ids))) + ' 已写入布局标记，接管后不按剩余系统标题位重新分类'


# Canonical direct child roles, independent of z-order and localized labels.
COMMAND_SHEETS = {
    '00CA0841 default push push push tabs': '四按钮分页',
    '00CA0841 default push push push push tabs': '五按钮分页',
    '80CA0A40 check default label label label label link push': '链接和复选',
    '00CD0A41 default editor push push': '多行编辑',
    '00CF0840 combo custom': '下拉和自绘按钮',
    '80CF0040 check check check default group label label label push slider': '滑块和分组复选',
    '80CF00C8 report': '单选报表',
}


OPTION_PANELS = {
    (0x00cf0000, 'icons label push push split'): '图标列表和拆分按钮',
    (0x00cb0000, 'check combo combo label label label label label push push push push tree'): '树形双下拉',
    (0x00cf0000, 'label label label label label list push push'): '单列表',
    (0x00cf0000, 'check check label label label label'): '两项复选',
    (0x00cf0000, 'check check check check label label label label'): '四项复选',
    (0x00cf0000, 'label'): '单标签',
    (0x00cf0000, 'label label'): '双标签',
}


# Fixed modal bodies verified by template replay. Only standard, framework-owned
# child paths may be removed when comparing the direct controls.
PANEL_BODIES = {
    frozenset(names.split()): label for names, label in (
        ('Static SysListView32', '提示列表'),
        ('Static SysAnimate32', '动画提示'),
        ('Static SysLink', '链接提示'),
        ('Button Static SysLink', '链接操作'),
        ('Button ComboBox Static SysTreeView32', '下拉树形选择'),
        ('Button Static msctls_trackbar32', '滑块选项'),
        ('Button ComboBox Edit Static SysLink SysListView32', '列表和编辑器'),
        ('Edit Static msctls_updown32', '数字微调'),
        ('Button ComboBox Static', '下拉操作'),
        ('Button Edit Static msctls_trackbar32', '滑块和编辑器'),
        ('Button ComboBox Static SysLink SysTreeView32', '链接和树形选择'),
        ('Button ComboBox Static SysLink SysListView32', '链接和列表选择'),
    )
}


# Report the structure seen in a one-shot dialog inventory. Routing and
# command cancellation are shared by native dialogs, regardless of layout.
COMPOSITE_BODIES = {
    frozenset(names.split()): label for names, label in (
        ('Button Static SysIPAddress32 SysIPAddress32/Edit', '分段 IP 地址'),
        ('Button Static Edit SysIPAddress32 SysIPAddress32/Edit', '地址和编辑器'),
        ('Button Static Edit SysIPAddress32 SysIPAddress32/Edit msctls_netaddress', '分段 IP 和网络地址'),
        ('Button Static Edit ComboBox msctls_hotkey32', '快捷键和下拉选项'),
        ('Button Static Edit NativeFontCtl msctls_hotkey32', '快捷键和原生字体控件'),
        ('Button Static SysDateTimePick32', '日期时间选择器'),
        ('Button Static SysDateTimePick32 SysDateTimePick32/msctls_updown32', '日期时间和微调输入'),
        ('Button Static NativeFontCtl SysAnimate32 msctls_progress32', '下载进度和状态提示'),
        ('Button SysAnimate32 msctls_progress32', '动画进度'),
        ('Button Static SysAnimate32 msctls_progress32', '动画进度和状态提示'),
    )
}


def fixed_panel_body(paths):
    direct = frozenset(p for p in paths if '/' not in p)
    for nested in paths - direct:
        if (nested not in ('ComboBox/Edit', 'SysListView32/SysHeader32') or
                nested.split('/')[0] not in direct):
            return None
    return PANEL_BODIES.get(direct)


def calendar_time_panel(paths):
    """A single calendar, companion display and composite time editor."""
    base = {'Button', 'Static', 'SysLink', 'SysMonthCal32'}
    direct = {p for p in paths if '/' not in p}
    if not base <= direct or len(direct - base) != 2:
        return False
    # The clock class names vary by host. Only the time editor has children.
    # The optional list may be hidden in a visible-only desktop snapshot.
    nested = paths - direct
    for editor in direct - base:
        required = {editor + '/' + k for k in ('Static', 'Edit', 'msctls_updown32')}
        if required <= nested <= required | {editor + '/ListBox'}:
            return True
    return False


def desktop(t, extra, visible_children):
    style,ex = [int(i,16) for i in t['FrameStyle'].split(':')]
    cls = t['ClassName']
    paths = set(t['ChildPaths'])
    if not t['Visible'] or t['CloakFlags'] or ex & 0x08000000:
        return '非标题候选', '', '不可见、被遮蔽或不可激活'
    if result := placement(t, include_pending=True):
        return result
    # A picture box can also be a toolbar action. The frame bits do not
    # establish its command or a layout slot for a replacement.
    if cls == 'WTWindow' and {'CPageControl', '_EL_PicBox', '_EL_ShapeBox'} <= paths and (
            '_EL_ShapeBox/_EL_Label' in paths or 'CPageControl/_EL_Label' in paths):
        return ('需宿主' if visible_children else '待判定'), '09', (
            '易语言 WTWindow 分页和图形控件，需确认自绘标题布局与原命令')
    if cls == 'WTWindow' and style & 0x40c80000 == 0xc80000 and not ex & 0x082804a0:
        direct = {p.lower() for p in paths if '/' not in p}
        inputs = {'edit', 'combobox', 'listbox'}
        allowed = inputs | {'button', 'static', '_el_label', 'msctls_statusbar32', 'msctls_progress32'}
        if 'button' in direct and direct <= allowed and (direct & inputs or extra.get('fieldControls')):
            if extra.get('fieldControls'):
                return '自动候选', '09', '301，普通表单控件和菜单符合，仍需核实原生标题及三键命中'
            return '待判定', '09', '普通表单线索，需核实线程、按钮类型、菜单和原生标题命中'
    # A BCG grid or status bar alone says nothing about caption ownership.
    # Only a direct ribbon on the frame is relevant. Never infer the ABI
    # of a shared MFC library from the Afx class or its instance suffix.
    if cls.startswith('Afx:') and any(re.fullmatch(r'BCGPRibbonBar(?::[0-9a-fA-F]+)*', p) for p in paths):
        if visible_children:
            return '需宿主', '12', 'Afx 主框的直属 BCG Ribbon，需核实标题所有者及布局接口，不能据此使用共享 MFC 298'
        return '待判定', '12', '存在 BCG Ribbon，需确认可见性和标题所有者'
    # A dedicated ChromeNode caption container is stronger evidence
    # than WS_CAPTION or a runtime path. It is outside the web document.
    count = t.get('NativeCaptionButtons')
    role = t.get('NativeCaptionRole')
    if cls == 'ApplicationFrameWindow' and role == 'application-frame-split' and count is None:
        return '需宿主', '14', '系统标题与 CoreWindow 正文跨进程，标题键可调用，缺少重排接口'
    if cls.startswith('Chrome_WidgetWin_') and role == 'browser-views' and count is None:
        return '需宿主', '04', '原生 Views 标题容器与 BrowserView 同级，需在框架布局中保留标签栏'
    if (cls.startswith('Chrome_WidgetWin_') and role in (None, 'chrome-overlay')
            and type(count) is int and 1 <= count <= 3):
        return '需宿主', '05', (f'文档外独立原生标题叠加容器含 {count} 键。'
                              '需在创建前关闭叠加，由页面提供标题行和原命令')
    # WS_CAPTION belongs to the system frame. Its absence says nothing
    # about a framework's own title row. Only tag positive structural hints,
    # never let these hints authorize the generic system menu adapter.
    if style & 0xc00000 != 0xc00000:
        if cls == 'Tauri Window' and 'WRY_WEBVIEW' in paths:
            return '需宿主', '01/02', '无系统框的 WRY，需确认拖动标题与原命令，排除 03'
        if cls.startswith('Chrome_WidgetWin_'):
            return '需宿主', '04/05/06', '无系统框的合成子树，需确认是否存在自绘行或原生叠加'
        if cls == 'ApplicationFrameWindow':
            return '需宿主', '14', '无系统框的跨进程框架，需应用端提供标题根'
        if 'Microsoft.UI.Content.DesktopChildSiteBridge' in paths:
            return '待判定', '16', '无系统框的桌面内容桥，需核实 WinUI 版本和自绘标题'
        if 'Windows.UI.Composition.DesktopWindowContentBridge' in paths:
            return '待判定', '15', '无系统框的合成桥，需核实独立标题及拖动路由'
        if 'NetUIHWND' in paths:
            return '待判定', '25', '需核实 NetUI 标题树和业务区归属'
        # QWindowsWindow uses PopupSaveBits for transient popups. A Tool
        # window can instead host a QML dialog, so keep those candidates.
        if (re.fullmatch(r'Qt[56][0-9]+QWindowPopupSaveBits(?:OwnDC)?', cls)
                and style & 0xc0cc0000 == 0x80000000 and ex & 0x40080 == 0x80
                and not paths and not t.get('Profiles') and not t.get('NativeCaptionButtons')):
            return '非标题候选', '', 'Qt 临时弹出层，无系统标题、独立窗口命令或嵌套窗口'
        if re.fullmatch(r'Qt[0-9]+QWindow\w*', cls):
            return '待判定', '20/21', '无系统框的 Qt，需核实 ABI 和当前窗口的自绘标题'
        for prefix,group in [('HwndWrapper[','17'), ('WindowsForms10.Window.','18'),
                             ('Avalonia-','19'), ('TXGuiFoundation','24'), ('SunAwtFrame','26'),
                             ('SunAwtDialog','26'), ('FLUTTER_RUNNER_WIN32_WINDOW','27'),
                             ('TkTopLevel','28')]:
            if cls.startswith(prefix):
                return '待判定', group, '框架窗口无系统标题位，需核实自绘标题或无标题工具窗'
        return '非标题候选', '', '无标准标题位，未识别到自绘标题结构'
    if 'MDIClient' in paths:
        if extra.get('rebar') and any(p.endswith('/ReBarWindow32/ToolbarWindow32') for p in paths):
            return '自动候选', '10', '295，同线程 MDIClient 与相邻双工具栏，文档合并状态由框架判断'
        return '待判定', '10/12', '需核实菜单归属或双工具栏结构'
    if cls == '#32770' and ex & 0x080900a0 == 0x10000:
        sheet = t.get('CommandSheet')
        if (sheet in COMMAND_SHEETS and style == int(sheet[:8], 16) & 0xc0cf0000 and
                (sheet != '80CF00C8 report' or ex & 1)):
            return '自动候选', '09', '301，命令对话框，' + COMMAND_SHEETS[sheet] + '，仍需窗口线程确认对话框过程'
    if cls == '#32770' and {'#32770', 'SysTabControl32', 'Button'} <= paths:
        if t.get('CommonTabSheet'):
            return '自动候选', '09', '301，标准 Common Controls 分页框，宿主确认对话框过程和子页'
        if t.get('FixedPopupDialog', extra.get('modal')):
            return '自动候选', '09', '301，固定属性页框架，保留子页和命令'
        return '待判定', '09', '分页与按钮，尚未确认固定模态或标准分页框的样式及控件 ID'
    if cls == '#32770' and t.get('OptionPanel') and ex & 0x080904a1 == 0x10000:
        panel = OPTION_PANELS.get((style, t['OptionPanel']))
        if panel:
            return '自动候选', '09', '301，重叠式选项面板，' + panel + '，仍需窗口线程确认对话框过程'
    if cls == '#32770' and t.get('FixedPopupDialog') is True:
        if (style == 0x80c80000 and ex & 0x080904a1 == 0x10001 and
                t.get('OwnerClass') and calendar_time_panel(paths)):
            return '自动候选', '09', '301，月历和复合时间编辑器，仍需窗口线程核对所有者和对话框过程'
        if (ex & 0x080904a1 == 0x10001 and
                (style == 0x80c80000 or style == 0x80ca0000 and 'SysAnimate32' in paths)):
            if composite := COMPOSITE_BODIES.get(frozenset(paths)):
                return '自动候选', '09', '301，' + composite + '，需窗口线程确认对话框和原生命令'
        if style == 0x80c80000 and ex & 0x080904a1 == 0x10001:
            if panel := fixed_panel_body(paths):
                return '自动候选', '09', '301，固定模态框，' + panel + '，需窗口线程核对正文及原命令'
        # Use the capture-time modal and HMENU result. A style alone cannot
        # distinguish an embedded page or a business menu. Never guess a
        # custom body, even when the parent has a recognizable caption.
        if (style & 0xc0cd0000 == 0x80c80000 and not ex & 0x080804a0 and
                paths and paths <= {'Button','Static','Edit','ListBox','msctls_progress32'}):
            edge = '，保留客户区内边框' if ex & 0x200 else ''
            return '自动候选', '09', '301，固定模态对话框' + edge + '，需由窗口线程确认对话框过程和正文'
        return '待判定', '09', '固定模态框尚需确认正文与扩展样式'
    qt = re.fullmatch(r'Qt([0-9]+)QWindow\w*', cls)
    if qt:
        if (re.fullmatch(r'Qt[56][0-9]{2,}QWindowIcon', cls) and not paths and
                style in (0x80c80000, 0x80cc0000) and not ex & ~0x10000):
            return '自动候选', '09', '301，原生单关闭 Qt 弹窗线索，需确认静态注册、无子窗、系统菜单与标准非客户区'
        # A direct MMUI renderer owns client content independently of Qt.
        # Its presence does not identify which actions are window commands.
        if (visible_children and 'MMUIRenderSubWindowHW' in paths and
                not style & 0x80000 and re.fullmatch(r'Qt[56][0-9]{2,}QWindowIcon', cls)):
            return '需宿主', '20/21', 'Qt 内嵌 MMUI 渲染子窗，无系统菜单，需由自绘标题提供命令及布局，保留业务按钮'
        groups = extra.get('qtGroups', {}).get(qt[1])
        if not groups and paths and not style & 0x80000:
            return '待判定', '20/21', 'Qt 含子窗且无系统菜单位，需确认自绘标题和业务按钮的归属'
        if groups:
            return '自动候选', groups, '核对 Qt ABI 与标题根，混合进程按单窗区分 Widgets 和 Quick'
        return '待判定', '20/21', '当前已核验配置未列出该 Qt 版本'
    if cls.startswith('Chrome_WidgetWin_'):
        return '需宿主', '04/05/06', '合成子树无法区分 Views、DOM 和 CEF'
    if cls == 'ApplicationFrameWindow':
        return '需宿主', '14', '跨进程框架'
    if cls.startswith('HwndWrapper['):
        if t.get('WpfOwnedTool') and ex & 0x80 and style & 0xc0cc0000 == 0xc40000:
            return '自动候选', '17', '258，同线程 WPF 所属工具窗无系统菜单，需由自绘标题模板和原命令确认'
        if not style & 0x80000 and t.get('WpfTitleRole') not in ('platformui-buttons','wpf-ui-buttons'):
            return '待判定', '17', '缺少 WS_SYSMENU，不能按 WPF 默认系统框处理，需确认自绘命令'
        return '自动候选', '17', '需核实模板与运行时'
    if cls == 'ConsoleWindowClass':
        if extra.get('consoleFrame'):
            return '自动候选', '11', '原生控制台框架吻合，无所属窗、子控件或业务菜单'
        return '自动候选', '11', '核实原生控制台菜单'
    if visible_children and RIBBON_SURFACE in paths:
        return '自动候选', '13', '301，需由窗口线程确认扩展 NetUI 标题、原图标槽和快捷命令间隙'
    if cls == 'CabinetWClass' and 'ShellTabWindowClass' in paths:
        if 'UIRibbonCommandBarDock' in paths:
            if visible_children:
                return '待判定', '13', '只有可见停靠区，尚未确认完整 NetUI 标题结构'
            return '待判定', '08/13', '包含隐藏子窗，需确认 Ribbon 的可见性'
        return '自动候选', '08', '系统标题与 DirectUI 标签'
    if cls == 'Tauri Window' and 'WRY_WEBVIEW' in paths:
        if extra.get('tao'):
            return '自动候选', '03', 'WRY 和同线程 Tao 事件窗吻合，切换页面自绘时需 01 或 02'
        return '待判定', '01/02/03', '装饰状态与当前页面标题需区分'
    if 'Windows.UI.Composition.DesktopWindowContentBridge' in paths:
        if 'DRAG_BAR_WINDOW_CLASS' in paths:
            role = t.get('IslandTitleRole')
            if role == 'tab-caption-triple':
                return '自动候选', '15', '同线程拖动区、单一输入站点、标签及三个原窗口按钮吻合，需进程内确认模板'
            if role == 'sibling-drag-only':
                return '自动候选', '15', '同线程独立拖动区已确认，未能核对三个窗口按钮'
            return '自动候选', '15', '需核实独立拖动区与 Presenter'
        if extra.get('search') and 'NativeHWNDHost/DirectUIHWND' in paths:
            return '自动候选', '15', '多岛与三个分层输入窗符合搜索栏分支，仍需核实 XAML 模板'
        return '待判定', '08/15', '混合 DirectUI 与 XAML，需确定标题所有者'
    if cls.startswith('T') and 'TPageControl' in paths:
        if extra.get('vclReady'):
            return '自动候选', '22', '原生分页框、系统菜单位及 Delphi 两类窗口属性吻合'
        return '自动候选', '22', '核实原生分页框与 Delphi 属性'
    return '待判定', '', '缺少标题结构证据'


CREATE = re.compile(r'(CreateWindowEx|RegisterClass(?:Ex)?|CreateDialog(?:Indirect)?Param|DialogBox(?:Indirect)?Param)[AW]$')
VERSION = re.compile(r'\d+(?:\.\d+){3}')
# Snapshot annotations only. They are never consulted by a title adapter.
NOTES = {
    '0a2f6250a3231882744a1f1587a1d800818c99df08bb559c2355c6aa1735f5d3':
        ('14', '直接导入的同名 DLL 有 WindowsRuntime.UI.Xaml、Xaml.Interactions 及 .xr.xml 线索'),
    '0b30a319deeb6d7b0563b9cc41b0a2cc39306eafad581c43ae38c59c5c163d03':
        ('', '同名 DLL 有 IPenInputPanel 类型库，无法据此确定主框'),
    '92f4bacca523bebfc79e187115f37bd0d2fa9847a792edf4d797f12bf899ce72':
        ('20?', '伴随模块有静态 Qt 和 mmui::TitleBar 线索，不能据此使用动态插件'),
}

def version_siblings(folder, relative):
    if folder.is_dir():
        for parent in sorted(folder.iterdir()):
            if VERSION.fullmatch(parent.name) and (parent/relative).is_file():
                yield parent/relative


def alternatives(path, packages, locations):
    if path.is_file():
        yield path
        return
    for parent in path.parents:
        if VERSION.fullmatch(parent.name):
            yield from version_siblings(parent.parent, path.relative_to(parent))
            return
        if parent.parent.name.lower() == 'windowsapps':
            name = parent.name.split('_')[0]
            relative = path.relative_to(parent)
            for folder in (packages.get(name), locations.get(name)):
                if not folder:
                    continue
                new = Path(folder)
                if (new/relative).is_file():
                    yield new/relative
                if VERSION.fullmatch(new.name):
                    yield from version_siblings(new.parent, relative)
            return


FAMILY = {
    'Tauri': '01/02/03', 'Chromium': '04', 'Electron': '05', 'CEF': '06',
    'WebView2': '07', 'DirectUI': '08', 'Win32 Frame': '09', 'Win32 Dialog': '09',
    'Win32 dialog with system caption': '09', 'Win32 property page': '09',
    '#32770': '09', 'wxWidgets': '09', 'MFC': '12', 'Windows XAML': '14/15',
    'ApplicationFrameWindow': '14', 'XAML Islands': '15', 'WinUI 3': '16',
    'Microsoft.UI.Xaml': '16', 'WPF': '17', 'PlatformUI Shell': '17', 'Wpf.Ui': '17',
    'Windows Forms': '18', 'WinForms': '18', 'Avalonia': '19', 'Qt Widgets': '20',
    'Qt Quick': '21', 'Delphi forms': '22', 'VCL': '22', 'DuiLib': '23',
    'TXGui GF object factory and DPI': '24', 'NetUI': '25', 'JVM': '26', 'Flutter': '27',
    'Tk': '28', 'TkTopLevel': '28', 'Iced': '29', 'MiaoUI Lite': '30', 'WMS': '31',
    'Iced with winit and Tiny Skia': '29', 'Win32 MDI frame and child': '10',
    'NetUI dialogs and layered Win32 windows': '25', 'Windows XAML application': '14',
    'Win32 message box': '09', 'Win32 ANSI message loop and message box': '09',
    '7-Zip SFX dialog': '09', 'Common Controls 6 task dialog': '09',
    'Common save dialog and image list': '09', 'Win32 ANSI common font dialog': '09',
    'Win32 dialog templates and keyboard focus': '09', 'Win32 PTY terminal with system menu': '09',
    'Java GUI launcher': '26', 'JConsole module launcher': '26', 'JConsole classpath launcher': '26',
    'Shell launch and ANSI message box': '09', 'Win32 multiple desktop message boxes': '09',
}


def compiled_xaml(item):
    # A shared package directory alone cannot identify the executable.
    path = Path(item['path'])
    try:
        manifest = (path.parent/'AppxManifest.xml').read_bytes()
        targets = [n.get('Executable', '').casefold() for n in ET.fromstring(manifest).findall('./{*}Applications/{*}Application')]
        if path.name.casefold() not in targets:
            return None
        xbf = (path.parent/'App.xbf').read_bytes()
        if not xbf.startswith(b'XBF\0'):
            return None
        image = path.read_bytes()
        if hashlib.sha256(image).hexdigest() != item.get('sha256'):
            return None
        def mentions(namespace):
            return any(namespace.encode(codec) in image for codec in ('ascii', 'utf-16le'))
        if not mentions('Windows.UI.Xaml') or mentions('Microsoft.UI.Xaml'):
            return None
        return dict(stage='框架或资源线索', groups='14',
                    layoutEvidence='清单入口、App.xbf 与 Windows.UI.Xaml 一致，标题布局未确认',
                    packageEvidence={k: hashlib.sha256(v).hexdigest() for k, v in
                                     [('App.xbf', xbf), ('AppxManifest.xml', manifest)]})
    except (OSError, ET.ParseError, ValueError):
        return None


def console_roles(info, templates=None):
    imports = info['imports']
    calls = [name for name in imports if CREATE.fullmatch(name)]
    row = dict(stage='控制台有建窗导入' if calls else '控制台无直接建窗导入', calls=calls)
    dialogs = [name for name in imports if re.fullmatch(r'MessageBox(?:Ex|Indirect)?[AW]|TaskDialog(?:Indirect)?', name)]
    if dialogs:
        row.update(dialogImports=dialogs, dialogGroups='09')
    if templates is not None:
        row['consoleTemplates'] = templates
        if any(standard_modal_template(t) for t in templates['layouts']):
            row['dialogGroups'] = '09'
        required = {'QWindowsIntegration','QWindowsContext','QWindowsWindow','QWidgetWindow',
                    'QWidgetPrivate','QApplicationPrivate','QDialogPrivate'}
        if ('CreateWindowExW' in calls and required <= set(templates['qtPlatform']) and
                not any(k.lower().startswith(('qt5core','qt6core','qt5gui','qt6gui')) for k in info['libraries'])):
            row.update(groups='20', layoutEvidence='静态 Qt Widgets 平台线索，仅系统单关闭弹窗可按 301 核实')
    return row


def classify(item, evidence, records, console_templates=None):
    path = Path(item['path'])
    kind = item['kind']
    if kind == 'gui' and not item.get('needsOwner'):
        hints = re.split(r' [+/] ', item['group']) + item.get('roles', [])
        leads = sorted({k for x in hints if x in FAMILY for k in FAMILY[x].split('/')})
        if 'Compiled XAML' in hints and '14' not in leads:
            confirmed = compiled_xaml(item)
            if confirmed:
                confirmed['groups'] = '/'.join(sorted(set(leads + ['14'])))
                return confirmed
        return dict(stage='框架或资源线索' if leads else '保留历史角色或入口', groups='/'.join(leads))
    rec = records[item['path']]
    key = rec['sha256']
    if item.get('sha256',key) != key:
        raise ValueError('Snapshot mismatch: ' + str(path))
    if kind == 'other':
        with path.open('rb') as f:
            magic = f.read(4)
        return dict(stage='图标资源' if magic == bytes.fromhex('00000100') else '非标准文件', header=magic.hex())
    info = evidence['images'][key]
    if kind == 'console':
        return dict(sha256=key, **console_roles(info, (console_templates or {}).get(key)))
    imports = info['imports']
    calls = [name for name in imports if CREATE.fullmatch(name)]
    deps = []
    for filename,sha in rec.get('links',{}).items():
        dll = Path(filename).name.lower()
        lib = evidence['companions'][sha]
        apis = [api for api in lib['imports'] if CREATE.fullmatch(api)]
        if apis or dll in info['libraries'] or Path(dll).stem == path.stem.lower():
            deps.append(dict(name=dll, sha256=sha, direct=dll in info['libraries'], calls=apis,
                             gf='gf.dll' in lib['libraries']))
    result = dict(calls=calls, linked=deps, groups='')
    if key in NOTES:
        result['groups'],result['note'] = NOTES[key]
        result['stage'] = '伴随资源线索'
    elif calls or any(s.startswith('system-caption') for s in item.get('resources',{}).get('templates',{})):
        result.update(stage='原生创建或标题模板', groups='09')
    elif any(d['gf'] and Path(d['name']).stem == path.stem.lower() for d in deps):
        result.update(stage='伴随模块导入 GF', groups='24',note='仍需匹配版本、分栏与命令')
    elif any(d['calls'] for d in deps):
        result['stage'] = '关联库可建窗，未确认使用'
    elif any(s.startswith(('GetSaveFileName','GetOpenFileName','TaskDialog','MessageBox','PropertySheet')) for s in imports):
        result.update(stage='通用对话框线索', groups='09')
    elif imports == ['ExitWindowsEx']:
        result['stage'] = '关机接口，未见建窗证据'
    elif item['group']=='opaque entry':
        result['stage'] = '不透明，未确认布局'
    elif item['group']=='skin resources':
        result.update(stage='仅目录皮肤线索', note='邻近 DuiLib.dll 不证明已加载')
    else:
        result['stage'] = '转发、服务或动态加载，未确认标题'
    return result


def resource_notes(row, evidence, records, images):
    """Libraries can supply dialogs without owning the main window."""
    if not row.get('needsOwner'):
        return
    notes = []
    digest = row['sha256']
    if digest in images:
        item = row['resources'] = images[digest]
        if item.get('zeroFilledDialogs'):
            notes.append(f"排除 {item['zeroFilledDialogs']} 个全零对话框资源")
        if item.get('bcgStyleName'):
            notes.append('有 BCG 样式资源名，不能确认实际标题')
    direct = set(evidence['images'][digest]['libraries'])
    libraries = {}
    for path, key in records[row['path']].get('links', {}).items():
        if any(k.startswith('system-caption') for k in images.get(key, {}).get('templates', {})):
            libraries[key] = libraries.get(key, False) or Path(path).name.lower() in direct
    if libraries:
        row['captionLibraries'] = libraries
        notes.append(f"含系统标题模板的关联库 {len(libraries)} 份，其中直接导入 {sum(libraries.values())} 份，未确认使用")
    if notes:
        row['note'] = '。'.join([row.get('note', row['stage']), *notes])


def unresolved(software, entries, locations):
    icons = {x['DisplayName']: x['DisplayIcon'] for x in software['installed']}
    starts = {x['Name']: x['AppID'] for x in software['startEntries']}
    for kind,name in entries:
        if kind == 'registration-icon':
            value = icons[name] or '图标字段为空'
        elif kind == 'start':
            value = starts[name]
        elif kind == 'no-manifest-application':
            value = '清单未声明 Application'
        else:
            folder = locations.get(name)
            value = '有效目录不存在' if folder and not Path(folder).is_dir() else '未取得应用清单'
        yield dict(kind=kind, name=name, result=value)


def layout_key(view):
    # For planning only. Never feed a normalized signature to an adapter.
    group = view['groups']
    def family(name):
        if name.startswith('HwndWrapper['):
            return 'HwndWrapper'
        if name.startswith('WindowsForms10.Window.'):
            return 'WindowsForms10.Window'
        return name
    style, ex = [int(part, 16) for part in view['FrameStyle'].split(':')]
    children = {'/'.join(family(part) for part in path.split('/')) for path in view['ChildPaths']}
    if group == '09' and view['ClassName'] == '#32770' and calendar_time_panel(set(view['ChildPaths'])):
        children = {'SysMonthCal32', 'clock-display', 'time-editor', 'Button', 'Static', 'SysLink'}
    if group == '03':
        # Browser internals may be rebuilt when switching tabs.
        children = {path for path in children if not path.startswith('WRY_WEBVIEW/')}
    if group == '22':
        children = {path for path in children if not path.startswith('TPageControl/TTabSheet/')}
    return (group, family(view['ClassName']), family(view['OwnerClass']),
            style & ~0x30000, ex & ~0x40000, tuple(sorted(children)),
            view.get('FixedPopupDialog'), view.get('CommonTabSheet'), view.get('OptionPanel'), view.get('CommandSheet'),
            view.get('IslandTitleRole'), view.get('WpfTitleRole'), bool(view.get('WpfOwnedTool')),
            view.get('NativeCaptionRole') or ('chrome-overlay' if view.get('NativeCaptionButtons') else None))


def layout_delta(current, previous):
    # Presence is independent of observation count or controller registration.
    old = {layout_key(v) for v in previous if v['status'] != '非标题候选'}
    seen = set()
    delta = dict(new=[], reused=[], duplicate=[], managed=[])
    for index, v in enumerate(current, 1):
        if v['status'] == '非标题候选':
            continue
        if has_replacement_structure(v) or (v.get('TitleStates') and all(x['State'] == 'bound' for x in v['TitleStates'])):
            # An installed title can change both WS_CAPTION and child structure.
            delta['managed'].append(index)
            continue
        key = layout_key(v)
        # A minimized Chromium surface may drop its renderer HWND. Reuse only
        # a matching previous shell for planning, never inherit its binding.
        if (key not in old and v['groups'] == '04/05/06' and
                v['ClassName'] == 'Chrome_WidgetWin_1' and
                v.get('MinimizedObservations') == v['Observations'] > 0 and
                v['ChildPaths'] == ['Intermediate D3D Window'] and not v.get('NativeCaptionButtons')):
            expanded = layout_key(dict(v, ChildPaths=v['ChildPaths'] + ['Chrome_RenderWidgetHostHWND']))
            if expanded in old:
                key = expanded
                delta.setdefault('minimizedShell', []).append(index)
        category = 'duplicate' if key in seen else 'reused' if key in old else 'new'
        delta[category].append(index)
        seen.add(key)
    return delta


def title_states(views):
    # Do not split a structural signature when some instances are already
    # managed. A changed frame can lose its original caption flags on attach.
    if not views or any('TitleStates' not in v for v in views):
        return None
    counts = Counter()
    for v in views:
        if (type(v['Observations']) is not int or v['Observations'] <= 0
                or any(type(s['Count']) is not int for s in v['TitleStates'])
                or sum(s['Count'] for s in v['TitleStates']) != v['Observations']):
            raise ValueError('Title state counts do not match signature')
        for state in v['TitleStates']:
            key = state['State']
            if key not in ('bound','original','registered','unconfirmed','denied','unmarked') or state['Count'] <= 0:
                raise ValueError('Unknown title state')
            if not v['Visible'] or v['CloakFlags'] or int(v['FrameStyle'].split(':')[1],16) & 0x08000000:
                continue
            if v['status'] != '非标题候选' or key in ('bound','original','registered'):
                counts[key] += state['Count']
    total = sum(counts.values())
    return dict(total=total, counts=dict(counts), boundPercent=round(100*counts['bound']/total,2) if total else None)


def has_replacement_structure(view):
    if view.get('status') != '已核对结构':
        return False
    result = placement(view)
    return bool(result and result[0] == '已核对结构' and
                title_states([view])['total'] == view['Observations'])


def coverage(views):
    snapshot = title_states(views)
    if not snapshot or not snapshot['total']:
        return None
    marked = snapshot['counts'].get('bound', 0)
    structured = sum(v['Observations'] for v in views if has_replacement_structure(v))
    total = snapshot['total']
    return dict(marked=marked, structureOnly=structured, total=total,
                percent=round(100*(marked+structured)/total,2))


def minimized_count(views):
    if not views or any('MinimizedObservations' not in v for v in views):
        return None
    total = 0
    for v in views:
        n = v['MinimizedObservations']
        if type(n) is not int or not 0 <= n <= v['Observations']:
            raise ValueError('Invalid minimized count')
        total += n
    return total


def binding_cell(view):
    snapshot = title_states([view])
    if snapshot is None:
        return '未采集'
    if not snapshot['total']:
        return '—'
    return f"{snapshot['counts'].get('bound', 0)}/{snapshot['total']}"


def standard_modal_template(t):
    # Only the native close-only popup. Distinguish a body edit/button
    # from custom caption controls. These are template leads, never live claims.
    popup, caption, system_menu, modal_frame = 0x80000000, 0x00C00000, 0x00080000, 0x80
    child, thick_frame, optional_commands, control = 0x40000000, 0x40000, 0x30000, 0x400
    required = popup | caption | system_menu | modal_frame
    mask = required | child | thick_frame | optional_commands | control
    return (t['host'] == '#32770' and t['frame'] == 'system-caption' and
            t['style'] & mask == required and t['exStyle'] in (0, 0x200) and  # optional WS_EX_CLIENTEDGE
            bool(t['children']) and set(t['children']) <= {'static', 'button', 'edit'} and
            not t['ownerDrawButtons'])


def library_dialog_stats(resources, keys):
    # A companion may occur in several installations and be linked by more
    # than one launcher. Count each resource once per distinct image.
    layouts = []
    for key in sorted(set(keys)):
        image = resources[key]
        if 'captionLayouts' not in image:  # older scans only recorded frame counts
            return None
        expected = Counter({f:n for f,n in image['templates'].items() if f.startswith('system-caption')})
        if Counter(t['frame'] for t in image['captionLayouts']) != expected:
            raise ValueError('Inconsistent caption templates for ' + key)
        layouts.extend(image['captionLayouts'])
    if not layouts:
        return None
    signatures = {(t['host'], t['style'], t['exStyle'], tuple(sorted(t['children'].items())),
                   t['ownerDrawButtons']) for t in layouts}
    return dict(total=len(layouts), distinct=len(signatures),
                closeOnly=sum(t['frame']=='system-caption' for t in layouts),
                minimize=sum(t['frame']=='system-caption+min' for t in layouts),
                emptyBody=sum(not t['children'] for t in layouts),
                progress=sum('msctls_progress32' in t['children'] for t in layouts),
                listBox=sum('listbox' in t['children'] for t in layouts))


def markdown(data):
    out = ['# 本机窗口归属与部署核对', '', '软件快照 ' + data['capturedAt'] + '，窗口快照 ' + data['desktopAt'] + '。', '']
    rows = data['paths']
    desk = data['desktop']
    batch = [r for r in rows if r.get('needsOwner')]
    unavailable = [r for r in rows if r['kind']=='unavailable']
    deploy = data['deployment']
    routes = deploy['routes']
    host = [r for r in routes if not (r['x64'] or r['x86'])]
    out += [f"共 {len(rows)} 条路径。对 {len(batch)} 条低置信 GUI 路径按 {len(set(r['sha256'] for r in batch))} 份内容核对入口和关联库。"
            "入口角色及静态线索均不计为实际接管。安装向导、GLFW 和 ATL/WTL 依实际标题归类。", '',
            '## 桌面签名', '', '按可见性、遮蔽、激活能力及标准标题位初筛。没有系统标题位时单独检查框架与子树线索。仅有自绘线索不计入自动候选。', '']
    for label in dict.fromkeys(t['status'] for t in desk):
        subset = [t for t in desk if t['status'] == label]
        minimized = minimized_count(subset)
        detail = f"（其中 {minimized} 个最小化）" if minimized is not None else ""
        out.append(f"- {label}共 {len(subset)} 种签名、{sum(t['Observations'] for t in subset)} 个窗口{detail}")
    if (snapshot := data.get('titleStates')) and snapshot['total']:
        states = Counter(snapshot['counts'])
        out += ['', f"本次可见标题候选及已登记窗口共 {snapshot['total']} 个。"
                f"控制器标题绑定标记 {states['bound']} 个（{snapshot['boundPercent']:.2f}%），"
                f"保留原标题 {states['original']} 个，仅登记 {states['registered']} 个，"
                f"标记不完整 {states['unconfirmed']} 个，访问受限 {states['denied']} 个，未读到标记 {states['unmarked']} 个。",
                "同一结构下各窗口分别计数。标记不反映视觉验收结果，也不统计独立宿主集成。"]
    if 'dwmBorderObservations' in data:
        out += ['', f"已登记或已绑定窗口中，{data['dwmBorderObservations']} 个带有 DWM 边框接管标记。"
                "此标记仅代表边框属性由适配器管理，不证明宿主调用经过转发，也不证明按钮布局或绘制通过。"]
    if (result := data.get('coverage')) and result['structureOnly']:
        n = result['marked'] + result['structureOnly']
        out += ['', f"有绑定标记或独立结构证据的窗口 {n}/{result['total']}（{result['percent']:.2f}%）。"
                f"其中 {result['structureOnly']} 个仅按已登记适配器及替代键结构核对，未计入绑定标记。最小化窗口未做现场外观验收。"]
    if (delta := data.get('layoutDelta')):
        out += ['', f"与 {delta['previousAt']} 的标题候选比对。复用 {len(delta['reused'])} 种布局，"
                f"同批合并 {len(delta['duplicate'])} 条，已绑定或已核对结构跳过 {len(delta['managed'])} 条，"
                f"新增待核实 {len(delta['new'])} 种。只用于安排增量核对，历史出现过的布局仍保留原验收状态。"]
        if delta.get('minimizedShell'):
            out.append('序号 ' + '、'.join(map(str, delta['minimizedShell'])) +
                       ' 最小化时少了渲染子窗，仅复用历史外框分类。标题归属和按钮状态仍需确认。')
        if delta['new']:
            out.append('新增布局见表中序号 ' + '、'.join(map(str,delta['new'])) + '。')
    out += ['', '| 序号 | 窗口类 | 数量 | 最小化 | 通用标记/计入 | DWM 边框 | 组 | 判定 | 依据 |','|---:|---|---:|---:|---:|---:|---|---|---|']
    for n,t in enumerate(desk,1):
        out.append(f"| {n} | {t['ClassName']} | {t['Observations']} | {t.get('MinimizedObservations', '未采集')} | {binding_cell(t)} | {t.get('DwmBorderObservations', '未采集')} | {t['groups']} | {t['status']} | {t['note']} |")
    if data['supplemental']:
        out += ['', '补采仅核对同类结构数量，不记录窗口文本或句柄。导航标志记录的是补采时的规则，后续修改以隔离日志为准。']
    out += ['', '## 入口复核', '']
    supplemental_images = [r for r in rows if 'secondaryImports' in r]
    if supplemental_images:
        dialogs = [r for r in supplemental_images if r.get('dialogImports')]
        out.append(f"- 另查 {len(supplemental_images)} 条未归组入口，按摘要去重 {len({r['sha256'] for r in supplemental_images})} 份。"
                   f"其中 {len(dialogs)} 条路径、{len({r['sha256'] for r in dialogs})} 份内容有系统消息框导入，仅弹窗归 09，主标题归属未定。")
        templates = {r['sha256']: r['secondaryTemplates'] for r in supplemental_images if 'secondaryTemplates' in r}
        if templates:
            layouts = [t for v in templates.values() for t in v['layouts']]
            modal = [t for t in layouts if standard_modal_template(t)]
            bodies = {tuple(sorted(t['children'].items())) for t in modal}
            copies = sum(any(standard_modal_template(t) for t in v['layouts']) for v in templates.values())
            no_menu = sum(t['frame'] == 'caption-without-system-menu' for t in layouts)
            out.append(f"- 核对 {len(templates)} 份入口资源。{copies} 份含 09 类单关闭模态对话框，"
                       f"共 {len(modal)} 个模板、{len(bodies)} 种正文组合。另有 {no_menu} 个带标题但无系统菜单的模板。"
                       "仅记录资源结构，未推断主窗或运行状态。")
        clr = {r['sha256'] for r in supplemental_images if r.get('managedDialogHints') and not r.get('dialogImports')}
        if clr:
            out.append(f"- 另有 {len(clr)} 份托管入口声明了消息框本机调用，仅弹窗归 09，未证实调用或主窗布局。")
    stats = data.get('resourceStats')
    if stats:
        out.append(f"- 按内容补查 {stats['images']} 份映像，排除 {stats['empty']} 个全零对话框资源。"
                   f"{stats['libraries']} 份关联库含系统标题对话框，涉及 {stats['paths']} 条路径。未将关联库当作入口的标题。")
        if info := stats.get('dialogs'):
            out.append(f"- 关联库有 {info['total']} 个系统标题模板，按宿主、样式及正文组成去重为 {info['distinct']} 种。"
                       f"单关闭 {info['closeOnly']} 个，带最小化键且无最大化键 {info['minimize']} 个。"
                       f"进度条 {info['progress']} 个，列表框 {info['listBox']} 个，未声明子控件 {info['emptyBody']} 个。"
                       "模板未声明子控件时，运行期仍可动态添加正文。")
    for note,count in Counter(r['layoutEvidence'] for r in rows if r.get('layoutEvidence')).items():
        out.append(f'- {note}，共 {count} 条路径')
    for stage,count in Counter(r['stage'] for r in batch).most_common():
        out.append(f'- {stage} {count} 条')
    out += ['', '| 低置信内容 | 路径数 | 候选组 | 依据 |', '|---|---:|---|---|']
    for key in dict.fromkeys(r['sha256'] for r in batch):
        subset = [r for r in batch if r['sha256']==key]
        r = subset[0]
        notes = sorted(set(x.get('note',x['stage']) for x in subset))
        out.append(f"| {Path(r['path']).name} {key[:8]} | {len(subset)} | {'、'.join(sorted(set(x['groups'] for x in subset)))} | {'、'.join(notes)} |")
    out += ['', '## 其他入口', '']
    for kind in ['console','other']:
        for stage,count in Counter(r['stage'] for r in rows if r['kind']==kind).items():
            out.append(f'- {stage} {count} 条')
    console = [r for r in rows if r['kind']=='console']
    templates = {r['sha256']:r['consoleTemplates'] for r in console if 'consoleTemplates' in r}
    if templates:
        modal = [t for v in templates.values() for t in v['layouts'] if standard_modal_template(t)]
        edge = sum(t['exStyle']==0x200 for t in modal)
        out.append(f"- 控制台子系统去重 {len(templates)} 份。{sum(bool(r.get('dialogImports')) for r in console)} 条路径有系统消息框导入。"
                   f"单关闭模态模板 {len(modal)} 个，含客户区内边框 {edge} 个。弹窗归 09，未由此推断主标题。")
    for r in console:
        notes = []
        if r['calls']:
            notes.append(', '.join(r['calls']))
        if r.get('layoutEvidence'):
            notes.append(r['layoutEvidence'])
        if any(standard_modal_template(t) for t in r.get('consoleTemplates',{}).get('layouts',[])):
            notes.append('含系统单关闭模态模板')
        if notes:
            out.append(f"- {r['path']}　{'。'.join(notes)}")
    out += ['', f"{len(unavailable)} 条旧路径中 {sum(bool(r['alternatives']) for r in unavailable)} 条找到同族同相对路径的文件，仅作为替代线索。"]
    for r in unavailable:
        if not r['alternatives']:
            out.append('- 暂无替代文件 ' + r['path'])
    if audit := data.get('replacementReview'):
        out += ['', f"替代路径去重 {audit['distinct']} 条，{audit['existing']} 条已在原清单。另列补查快照，未启动程序。"]
        for row in audit['new']:
            if 'error' in row:
                out.append(f"- {Path(row['path']).name} 未读取，保留待查")
                continue
            calls = set(row['imports'])
            signals = []
            if row['header']['subsystem'] == 3:
                signals.append('控制台子系统')
            if any(c.startswith('StartServiceCtrlDispatcher') for c in calls):
                signals.append('服务入口')
            if any(c.startswith('CreateWindowEx') for c in calls):
                signals.append('原生建窗，未确认主标题')
            if any(c.startswith(('MessageBox','TaskDialog')) for c in calls):
                signals.append('仅消息框归 09')
            out.append(f"- {Path(row['path']).name} {row['sha256'][:8]}，{'、'.join(signals) or '标题未确认'}")
    out += ['', '### 未解析的注册或启动来源', '']
    for entry in data['unresolved']:
        out.append('- ' + entry['name'] + ' → ' + entry['result'])
    out += ['', '## 发布包接入范围', '',
            f"核对 {len(deploy['verified'])} 个配置、模块和宿主文件，含全部 {deploy['hostFiles']} 个宿主文件。{len(routes)-len(host)} 组至少有一类布局具备控制器路径，{len(host)} 组的目标标题只提供宿主接入。"
            "表中标号为已配置的控制器适配器。系统框分支不代表同框架自绘标题生效。快照仅观察，未测得整机接管率。", '',
            f"清单 SHA-256 为 `{deploy['manifestSha256']}`。表中列主要入口，共用依赖见清单。", '',
            '| 组 | 架构 | x64 | x86 | 适用条件 | 宿主入口 |', '|---:|---|---|---|---|---|']
    for r in routes:
        x64,x86 = [', '.join(map(str,r[k])) or '—' for k in ['x64','x86']]
        out.append(f"| {r['group']:02} | {r['name']} | {x64} | {x86} | {r['note']} | {'、'.join(r['host'])} |")
    out += ['', '## 验证边界', '',
            'VCL 自绘使用 LCL 兼容夹具，CoreWindow 仅在隔离桌面的自建视图验证，未自动接管跨进程 ApplicationFrameHost。跨屏 DPI 切换未实测。DuiLib 字体圆点随字体变化，NetUI 字体圆点约 13 单位。旧皮肤未原地升级。Tk 的 place 混排与固定布局需接入宿主模块，保留原生业务菜单。完整路径、关联库与配置文件校验清单见同目录 owner-report.json。']
    return '\n'.join(out) + '\n'


def packaged_title_hints(archive, entries):
    """Retain both web and native title candidates when their contracts match."""
    scoped = archive/'xaml-hosts.json'
    metadata = archive/'xaml-presenter-contracts.json'
    if not (scoped.is_file() and metadata.is_file()):
        return {}
    hosts, controls = read(scoped), read(metadata)
    if hosts['inventoryTime'] != controls['inventoryTime']:
        return {}
    def matches(path, digest):
        try:
            return hashlib.sha256(path.read_bytes()).hexdigest() == digest.lower()
        except OSError:
            return False

    declared = {}
    for row in controls['metadata']:
        path = Path(row['path'])
        if not matches(path, row['sha256']):
            continue
        for control in row['types']:
            if control['base'] in ('Microsoft.UI.Xaml.Controls.UserControl', 'Microsoft.UI.Xaml.Controls.Control'):
                declared.setdefault(path.parent, set()).add(control['type'])
    images = {Path(r['path']):r for r in entries if r['kind']=='gui' and r.get('sha256')
              and 'Windows App SDK' in r.get('hints', [])}
    found = {}
    for row in hosts['records']:
        if row['contract'] != 'full-trust' or 'TitleBarTemplateSelector' not in row['identifiers']:
            continue
        types = {node['type'].split('.')[-1] for node in row['titles']}
        for src in row['sources']:
            folder = Path(src['file']).parent
            if not src.get('executable') or not types.intersection(declared.get(folder, set())):
                continue
            path = folder/src['executable']
            if path not in images or not path.is_file() or not (folder/'AppxManifest.xml').is_file():
                continue
            try:
                manifest = ET.parse(folder/'AppxManifest.xml')
            except (OSError, ET.ParseError):
                continue
            if not any(a.get('EntryPoint')=='Windows.FullTrustApplication' and
                       a.get('Executable', '').casefold()==path.name.casefold()
                       for a in manifest.findall('./{*}Applications/{*}Application')):
                continue
            if not any(d.get('Name','').startswith('Microsoft.WindowsAppRuntime.')
                       for d in manifest.findall('./{*}Dependencies/{*}PackageDependency')):
                continue
            sha = images[path]['sha256']
            key = (path, sha)
            if key not in found and matches(path, sha):
                found[key] = ('16', '清单入口、Windows App Runtime 和已核对的 WinUI 标题控件类型一致，实际标题所有者待确认')
    return found


def layout_hints(archive):
    # Match by content only. A handler registration does not establish which
    # skin is currently loaded or whether it is hosted by a cooperating window.
    hints = {}
    if archive:
        portable = read(archive/'portable-templates-glfw.json')
        for key, group in portable['groups'].items():
            if group.get('miaoRows'):
                hints[key] = ('30', '已提取 MiaoUI 线性标题模板')
            elif group.get('wxNotebookHints'):
                hints[key] = ('09', 'wxMSW 分页框线索')
        skins = read(archive/'shared-hosts'/'skin-controls.json')
        for handlers in skins['classesRoot'].values():
            for handler in handlers.values():
                if handler.get('layoutHandler') and handler.get('sha256'):
                    hints[handler['sha256'].lower()] = ('31', '注册的 WMS 布局处理器，当前皮肤未知')
    return hints


def main(folder, desktop_file, bundle, supplement, archive, output=None, previous=None):
    roles = read(folder/'device-roles.json')
    evidence = read(folder/'owner-evidence.json')
    if evidence['errors'] or roles['capturedAt'] != evidence['capturedAt']:
        raise ValueError('Incomplete or stale owner evidence')
    software = read(folder/'software.json')
    locations = {x['Name']:x['Effective'] for x in read(folder/'package-location.json')}
    packages = {x['Name']:x['InstallLocation'] for x in software['packages']}
    records = {r['path']:r for r in evidence['records']}
    resources = {}
    if (folder/'owner-resources.json').is_file():
        supplement_data = read(folder/'owner-resources.json')
        if supplement_data['capturedAt'] != roles['capturedAt']:
            raise ValueError('Stale resource snapshot')
        resources = supplement_data['images']
        expected = {k for r in records.values() for k in r.get('links', {}).values()}
        expected.update(r['sha256'] for r in roles['records'] if r.get('needsOwner') and
                        'no-caption' in r.get('resources',{}).get('templates',{}))
        if set(resources) != expected:
            raise ValueError('Resource inventory mismatch')
    console_templates = {}
    if (folder/'console-templates.json').is_file():
        info = read(folder/'console-templates.json')
        expected = {r['sha256'] for r in records.values() if r['sourceKind'] == 'console'}
        if info['capturedAt'] != roles['capturedAt'] or set(info['images']) != expected:
            raise ValueError('Console template inventory mismatch')
        console_templates = info['images']
    secondary = {}
    if (folder/'secondary-imports.json').is_file():
        extra_imports = read(folder/'secondary-imports.json')
        if extra_imports['capturedAt'] != roles['capturedAt']:
            raise ValueError('Stale secondary import snapshot')
        secondary = extra_imports['images']
    templates = {}
    template_file = folder/'secondary-templates.json'
    if template_file.is_file():
        info = read(template_file)
        if info['capturedAt'] != roles['capturedAt'] or set(info['images']) != set(secondary):
            raise ValueError('Secondary template inventory mismatch')
        templates = info['images']
    managed = {}
    clr_file = folder/'extra-managed-roles.json'
    if clr_file.is_file():
        info = read(clr_file)
        manifest = folder/'extra-managed.json'
        if (info['source'] != manifest.name or
                hashlib.sha256(manifest.read_bytes()).hexdigest() != info['sourceHash'].lower()):
            raise ValueError('CLR manifest mismatch')
        managed = {r['sha256'].lower():r for r in info['records']}
    layouts = layout_hints(archive)
    packaged = packaged_title_hints(archive, roles['records']) if archive else {}
    paths = []
    for item in roles['records']:
        row = dict(item)
        if item['kind']=='unavailable':
            row.update(stage='原路径不可用', alternatives=sorted(set(map(str,alternatives(Path(item['path']),packages,locations)))))
        else:
            row.update(classify(item,evidence,records,console_templates))
            resource_notes(row,evidence,records,resources)
        digest = row.get('sha256')
        hint = packaged.get((Path(row['path']), digest)) or layouts.get(digest)
        if hint:
            group, row['layoutEvidence'] = hint
            row['groups'] = '/'.join(sorted(set(filter(None, row.get('groups','').split('/')+[group]))))
        if row['kind'] == 'gui' and not row.get('groups') and row.get('sha256') in secondary:
            calls = secondary[row['sha256']]['imports']
            row['secondaryImports'] = calls
            if templates:
                tpl = row['secondaryTemplates'] = templates[row['sha256']]
                if any(standard_modal_template(t) for t in tpl['layouts']):
                    row['dialogGroups'] = '09'
            dialogs = [c for c in calls if re.fullmatch('MessageBox(?:Ex|Indirect)?[AW]|TaskDialog(?:Indirect)?', c)]
            if dialogs:
                row['dialogGroups'] = '09'
                row['dialogImports'] = dialogs
            clr = managed.get(row['sha256'])
            if clr and '_CorExeMain' in calls and row['path'] in clr['paths']:
                methods = [m for m in clr['methods'] if re.fullmatch(
                    r'native [^:]+::(?:MessageBox(?:Ex|Indirect)?[AW]?|TaskDialog(?:Indirect)?)', m)]
                if methods:
                    row['managedDialogHints'] = methods
                    row['dialogGroups'] = '09'
        paths.append(row)
    desk = read(desktop_file)
    # A supplementary snapshot cannot identify an instance. Accept only
    # unanimous findings for a family with matching observation counts.
    package = deployment(bundle)
    extra = {'qtGroups': package['qtGroups']}
    supplemental = []
    visible_children = 'descendants with visible style' in desk['Scope']
    if supplement:
        supplemental = [json.loads(line) for line in supplement.read_text(encoding='utf-8-sig').splitlines() if line]
        if not visible_children:
            raise ValueError('Expected a visible-only source snapshot')
        for label, predicate in (
            ('consoleFrame', lambda t: t['ClassName']=='ConsoleWindowClass'),
            ('vclReady', lambda t: t['ClassName'].startswith('T') and 'TPageControl' in t['ChildPaths']),
            ('rebar', lambda t: 'MDIClient' in t['ChildPaths']),
            ('modal', lambda t: t['ClassName']=='#32770' and {'#32770','SysTabControl32','Button'} <= set(t['ChildPaths'])),
            ('tao', lambda t: 'WRY_WEBVIEW' in t['ChildPaths']),
            ('search', lambda t: 'Windows.UI.Composition.DesktopWindowContentBridge' in t['ChildPaths']
                                 and 'NativeHWNDHost/DirectUIHWND' in t['ChildPaths'])):
            count = sum(t['Observations'] for t in desk['Types'] if predicate(t))
            key = {'consoleFrame':'console', 'vclReady':'pages', 'rebar':'mdi', 'modal':'sheet', 'tao':'views', 'search':'bridges'}[label]
            selected = [r for r in supplemental if r.get(key,0) > (1 if label=='search' else 0)]
            extra[label] = count > 0 and len(selected)==count and all(r[label] for r in selected)
    # Runtime evidence is only a hint. Neither image names nor package
    # paths can select a title adapter or imply ownership of a DOM row.
    evidence_by_path = {r['path'].casefold():set(r.get('hints', ())) for r in paths if r['kind']=='gui'}
    views = []
    for t in desk['Types']:
        status,groups,note = desktop(t, extra, visible_children)
        if groups == '04/05/06':
            hints = [evidence_by_path.get((app.get('ImagePath') or '').casefold(), set())
                     for app in t.get('Applications', ())]
            if hints and all('Electron' in h for h in hints):
                style, ex = (int(v, 16) for v in t['FrameStyle'].split(':'))
                framed = (t['ClassName'] == 'Chrome_WidgetWin_1' and style & 0xC0C80000 == 0x00C80000
                          and not ex & 0x08080000 and
                          set(t['ChildPaths']) <= {'Chrome_RenderWidgetHostHWND', 'Intermediate D3D Window'})
                if framed:
                    status, groups = '自动候选', '05'
                    note = 'Electron 系统框线索，301 需在窗口线程确认运行时、非客户区和菜单归属'
                else:
                    note += '。清单均有 Electron 线索，优先确认 05 的主进程与页面接入点'
        role = t.get('WpfTitleRole')
        if role:
            detail = {'no-wpf-provider':'未取得 WPF 自动化提供程序，现场模板未确认',
                      'unconfirmed':'无法核对标题角色，现场模板未确认'}.get(role, f'标题角色采样 {role}')
            note += '。' + detail
        # Preserve the original observation separately. PowerShell and other
        # case-insensitive readers cannot deserialize Status alongside status.
        observation = dict(t)
        if 'Status' in observation:
            observation['scanStatus'] = observation.pop('Status')
        views.append(dict(observation, status=status, groups=groups, note=note))
    data = dict(capturedAt=roles['capturedAt'], desktopAt=desk['CapturedAt'], paths=paths, supplemental=supplemental,
                unresolved=list(unresolved(software,roles['unresolved'],locations)), desktop=views,
                deployment=package)
    if (snapshot := title_states(views)) is not None:
        data['titleStates'] = snapshot
        data['coverage'] = coverage(views)
        if views and all('DwmBorderObservations' in v for v in views):
            for v in views:
                held = v['DwmBorderObservations']
                eligible = sum(item['Count'] for item in v['TitleStates'] if item['State'] in ('registered','bound'))
                if type(held) is not int or not 0 <= held <= eligible:
                    raise ValueError('Invalid DWM border count')
            data['dwmBorderObservations'] = sum(v['DwmBorderObservations'] for v in views)
    if resources:
        linked = [r['captionLibraries'] for r in paths if r.get('captionLibraries')]
        keys = {key for group in linked for key in group}
        data['resourceStats'] = dict(images=len(resources), paths=len(linked), libraries=len(keys),
                                     empty=sum(i.get('zeroFilledDialogs',0) for i in resources.values()))
        if stats := library_dialog_stats(resources, keys):
            data['resourceStats']['dialogs'] = stats
    replacement_file = folder / 'replacement-roles.json'
    if replacement_file.is_file():
        audit = read(replacement_file)
        known = {Path(r['path']) for r in paths if r['kind']!='unavailable'}
        candidates = {Path(x) for r in paths for x in r.get('alternatives', [])}
        additions = {Path(r['path']) for r in audit['new']}
        if (audit['capturedAt'] == roles['capturedAt'] and audit['distinct'] == len(candidates)
                and candidates-known == additions and len(additions)==len(audit['new'])
                and audit['existing'] == len(candidates & known)):
            data['replacementReview'] = audit
    if previous:
        sources = previous if isinstance(previous, list) else [previous]
        if ((output or folder)/'owner-report.json').resolve() in {p.resolve() for p in sources}:
            raise ValueError('Keep the baseline report separate from the output')
        reports = [read(p) for p in sources]
        times = sorted({r['desktopAt'] for r in reports})
        data['layoutDelta'] = dict(previousAt='、'.join(times),
                                   **layout_delta(views, [v for r in reports for v in r['desktop']]))
    md = markdown(data)
    output = output or folder
    output.mkdir(parents=True, exist_ok=True)
    (output/'owner-report.json').write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf8')
    (output/'owner-report.md').write_text(md,encoding='utf8')
    print('\n'.join(md.splitlines()[:15]))
    print(next(s for s in md.splitlines() if s.startswith('核对 ')))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('desktop',type=Path)
    parser.add_argument('--bundle',type=Path,default=Path(__file__).resolve().parents[3]/'out'/'WindowChanger')
    parser.add_argument('--supplement', type=Path, help='One-shot role counts for this same desktop')
    parser.add_argument('--archive', type=Path, help='Folder containing portable templates and shared-hosts')
    parser.add_argument('--output', type=Path, help='Keep additional snapshots separate from the inventory')
    parser.add_argument('--previous', type=Path, action='append', help='Earlier owner-report.json for offline layout deduplication')
    options = parser.parse_args()
    main(options.folder,options.desktop,options.bundle,options.supplement,options.archive,options.output,options.previous)

