"""Group unassigned GUI launchers by runtime contract. Never launch a candidate."""
import argparse
from collections import Counter
from datetime import datetime
from hashlib import file_digest, sha256
import json
import os
from pathlib import Path
import re
import ctypes
import runpy
import subprocess

# lstat on NTFS may include FILE_ATTRIBUTE_EA (0x40000). Check the
# actual path attributes separately before opening any file for content.
attributes = ctypes.WinDLL('kernel32', use_last_error=True).GetFileAttributesW
attributes.argtypes = [ctypes.c_wchar_p]
attributes.restype = ctypes.c_uint32


def image(path):
    if not path.is_absolute() or path.drive.startswith('\\\\'):
        raise ValueError('not a local path')
    for part in (*reversed(path.parents), path):
        flags = attributes(str(part))
        if flags == 0xffffffff:
            raise ctypes.WinError(ctypes.get_last_error())
        if flags & 0x441400:
            raise ValueError('link, recall or offline')
    if not path.is_file():
        raise ValueError('missing file')
    return path.stat().st_size


def wide(value):
    return (value + '\0').encode('utf-16le')


def browser_roles(data):
    """Match framework entry contracts, independently of the installation and file name."""
    # A runtime loader can enter several kinds of processes, including a
    # WebView child with a native owner. Do not assign its owner a title type.
    launch = ['CommandLineToArgvW', 'CreateProcessW']
    com = ['CommandLineToArgvW', 'CoRegisterClassObject']
    service = ['StartServiceCtrlDispatcherW', 'RegisterServiceCtrlHandlerW']
    loader = ['GetProcAddress', 'GetModuleFileNameW', 'CommandLineToArgvW']
    contracts = [
        ('Chromium main and renderer loader', loader,
         (rb'\chrome\app\chrome_exe_main_win.cc', rb'\chrome\app\main_dll_loader_win.cc',
          b'ChromeMain\0', b'ChromeRendererMain\0')),
        ('Chromium web app launcher', launch, (b'pwa-launcher-version\0', wide('Last Browser'))),
        ('Chromium web app identity host', loader, (rb'\edge_pwahelper\host\identity_helper_main.cc',
                                                     b'ChromeMain\0', b'launch-tile\0')),
        ('Chromium web app activation helper', ['CoCreateInstance', 'CommandLineToArgvW'],
         (rb'\edge_pwahelper\exe\pwahelper_exe.cc', b'PwaHelperProcessStarted', b'launch-edge-store-page\0')),
        ('Chromium app launch proxy', launch, (rb'\chrome\chrome_proxy\chrome_proxy_main_win.cc',
                                               b'source-app-id\0', b'source-shortcut-location\0')),
        ('Chromium notification activation server', com, (rb'\chrome\notification_helper\notification_helper.cc',
                                                          rb'\notification_helper\com_server_module.cc',
                                                          b'notification-launch-id\0')),
        ('Chromium platform activation server', com, (rb'\platform_experience\edge_peh\edge_peh_main.cc',
                                                      rb'\platform_experience\edge_peh\com_server.cc')),
        ('Chromium OS update handler', launch, (rb'\platform_experience\win\os_update_handler.cc',
                                                 rb'\platform_experience\win\win_util.cc', b'--user-data-dir=')),
        ('Chromium tracing service', service, (rb'\elevated_tracing_service\process_watcher.cc',
                                                rb'\elevated_tracing_service\system_tracing_session.cc')),
        ('Chromium elevation service', service, (rb'\chrome\elevation_service\elevator.cc',
                                                  rb'\chrome\elevation_service\elevated_recovery_impl.cc')),
    ]
    return [(role, None, symbols) for role, symbols, markers in contracts if all(m in data for m in markers)]


def runtime_roles(data):
    # Require matching runtime messages plus real import or forwarder
    # entries. A name, path, version string or adjacent DLL alone is weak.
    def all_of(*values):
        return all(v in data for v in values)

    checks = []
    if all_of(b'JLI_Launch\0', b'JLI_CmdToArgs\0'):
        role = 'Java GUI launcher'
        if b'jdk.jconsole/sun.tools.jconsole.JConsole\0' in data:
            role = 'JConsole module launcher'
        elif all_of(b'sun.tools.jconsole.JConsole\0', b'/lib/jconsole.jar\0'):
            role = 'JConsole classpath launcher'
        checks.append((role, 'jli.dll', ['JLI_Launch', 'JLI_CmdToArgs']))
    if all_of(b'Py_Main\0', wide('Python Application')):
        checks.append(('Python interpreter entry', r'python\d+\.dll', ['Py_Main']))
    if all_of(wide('pyvenv.cfg'), wide('__PYVENV_LAUNCHER__'), wide('pythonw.exe')):
        checks.append(('Python virtual environment launcher', None, ['CreateProcessW']))
    if all_of(wide('JavaHome'), wide('JavaEnvironment::detect'), wide('java.exe'), wide('JavaLauncher.log')):
        checks.append(('Java installation selector', None, ['CreateProcessW']))
    if all_of(b'Failed to find shebang', b'Expected to decode shebang line using UTF-8', wide('Simple Launcher')):
        checks.append(('Shebang script launcher', None, ['CreateProcessW', 'GetExitCodeProcess']))
    if all_of(wide('%ls%.*ls\\git.exe%ls'), wide('git.exe')):
        checks.append(('Git process launcher', None, ['CreateProcessW', 'GetExitCodeProcess']))
    if all_of(b'uwphost.DllGetActivationFactory\0', wide('\\entrypoint')):
        checks.append(('UWP activation shim', 'uwphost.dll', ['DllGetActivationFactory']))
    if all_of(wide('\\MicrosoftVisualStudioProcessLaunchNotify_'), wide('-tid '), wide('PauseOnStartup')):
        checks.append(('Debugger process launch notifier', None, ['OpenProcess', 'GetCurrentProcessId']))
    if all_of(b'AccessBridge-FromWindows-Hello', wide('JACCESSWALKERWINDOW')[:-2], wide('JACCESSWALKERMENU')[:-2]):
        checks.append(('Native accessibility viewer', 'user32.dll', ['CreateWindowExA', 'LoadMenuA', 'GetMessageA']))
    return checks


def native_roles(data, path, tool):
    """Separate launch contracts from evidence about the window a process may create."""
    checks = []

    def add(role, symbols, markers=(), library=None):
        if (all(s.encode('ascii') + b'\0' in data for s in symbols) and
                all(m in data for m in markers)):
            checks.append((role, symbols, library))

    for api in ('W', 'A'):
        for suffix in ('Ex', ''):
            add('Windows service lifecycle', ['StartServiceCtrlDispatcher' + api,
                'RegisterServiceCtrlHandler' + suffix + api, 'SetServiceStatus'])
    add('COM class object server', ['CoRegisterClassObject', 'CoRevokeClassObject'])
    add('WinRT test application host', ['HostApplicationRunWithUWAInitialization2'],
        [b'TE.Common.dll\0'], 'TE.WinRT.dll')
    add('Direct3D desktop preview surface', ['CreateWindowExW', 'RegisterClassExW', 'GetMessageW',
        'DispatchMessageW', 'CreateDispatcherQueueController', 'D3D11CreateDevice'],
        [b'.?AVRenderWindow@LivePreview@', b'.?AVHwndCapture@LivePreview@'])
    add('VSTO runtime installer host', ['LoadLibraryW', 'GetProcAddress', 'CoInitializeEx'],
        [b'CLRCreateInstance\0', b'CorBindToRuntimeEx\0', wide('mscoree.dll'),
         wide('Microsoft.VisualStudio.Tools.Office.Runtime.Installer.InstallerEntryPoint')])
    launch = ['CommandLineToArgvW', 'CreateProcessW']
    add('Chromium shortcut proxy', launch, [b'source-app-id\0', b'source-shortcut\0', b'chrome_proxy',
                                            b'Chrome_MessageWindow' if b'Chrome_MessageWindow' in data
                                            else wide('Chrome_MessageWindow')])
    add('Chromium browser redirection stub', launch + ['UrlCacheCreateContainer'],
        [wide(r'\third_party\ie_to_edge_bho\ie_to_edge_stub.cc')[:-2], wide('Launching Edge: program=')[:-2]])
    add('Chromium setup entry', launch, [rb'\chrome\installer\setup\setup_main.cc',
                                        rb'\chrome\installer\setup\uninstall.cc', b'archive-resource-type\0'])
    if b'react-native-win32.dll\0' in data and b'ReactNativeHost' in data:
        # The complete decorated names vary across compiler targets.
        exports = [re.search(rb'\?' + prefix + rb'[\x21-\x7e]{1,900}\0', data) for prefix in (
            b'CreateReactInstance@react@facebook@@', b'loadScriptFromString@Instance@react@facebook@@')]
        if all(exports):
            add('React Native Win32 script host', [m[0][:-1].decode('ascii') for m in exports],
                library='react-native-win32.dll')
    return check_imports(checks, path, tool)


def check_imports(checks, path, tool, ordinals=None):
    if not checks:
        return None

    listing = subprocess.run([str(tool), '/nologo', '/imports', str(path)], check=True,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=10).stdout.decode('latin1')
    imports = {}
    library = None
    for line in listing.splitlines():
        header = re.fullmatch(r'    (\S+\.dll)\s*', line, re.I)
        if header:
            library = header[1]
            continue
        if library and ordinals:
            ordinal = re.fullmatch(r'\s+Ordinal\s+(\d+)\s*', line)
            if ordinal:
                symbol = ordinals.get((library.casefold(), int(ordinal[1])))
                if symbol:
                    imports[symbol] = (library, False)
                continue
        item = re.fullmatch(r'\s+(?:([0-9A-F]{8}|[0-9A-F]{16})\s+)?[0-9A-F]+\s+(\S+)\s*', line)
        if item and library:
            imports[item[2]] = (library, bool(item[1]))
    matches = {}
    for role, symbols, expected in checks:
        if not all(s in imports and (not expected or imports[s][0].casefold() == expected.casefold())
                   for s in symbols):
            continue
        if role == 'Windows service lifecycle' and not all(
                imports[s][0].lower() == 'advapi32.dll' or
                imports[s][0].lower().startswith('api-ms-win-service-') for s in symbols):
            continue
        if role == 'COM class object server' and not all(
                imports[s][0].lower() in ('ole32.dll', 'combase.dll') or
                imports[s][0].lower().startswith('api-ms-win-core-com-') for s in symbols):
            continue
        evidence = matches.setdefault(role, [])
        for symbol in symbols:
            item = dict(symbol=symbol, library=imports[symbol][0], delayed=imports[symbol][1])
            if item not in evidence:
                evidence.append(item)
    for role in ('MSI dialog bootstrapper', 'MSI payload launcher'):
        if role in matches and not re.search(r'(?im)^    msi\.dll\s*$', listing):
            del matches[role]
    if not matches:
        return None
    # A single image can be a COM server, a service and a GUI host. Keep all
    # roles. A missing static window import is not evidence of a headless host.
    hints = sorted(s for s in imports if re.fullmatch(
        r'(?:CreateWindowEx|RegisterClass(?:Ex)?|MessageBox|CreateDialog(?:Indirect)?Param|'
        r'DialogBox(?:Indirect)?Param|PropertySheet)[AW]|TaskDialog(?:Indirect)?', s))
    return dict(role=next(reversed(matches)), contracts=matches, windowImports=hints, layoutVerified=False)


def ui_roles(data, path, tool, nim):
    """Match UI libraries and container types independently of application identity."""
    checks, markers = [], {}
    window = ['CreateWindowExW', 'RegisterClassExW', 'DispatchMessageW']

    def add(role, symbols, ascii_markers=(), unicode_markers=()):
        if (all(sym.encode('ascii') + b'\0' in data for sym in symbols)
                and all(mark.encode('ascii') in data for mark in ascii_markers)
                and all(mark.encode('utf-16le') in data for mark in unicode_markers)):
            checks.append((role, symbols, None))
            markers[role] = list(ascii_markers) + list(unicode_markers)

    add('CEF browser host', ['cef_initialize', 'cef_execute_process', 'cef_browser_host_create_browser',
                             'cef_run_message_loop', 'cef_shutdown'], ['.?AVCefApp@@', '.?AVCefClient@@'])
    add('ATL ActiveX container', window + ['OleInitialize', 'CoCreateInstance'],
        ['.?AVCAxHostWindow@ATL@@', '.?AVCAxFrameWindow@ATL@@', 'IOleInPlaceSite'], ['AtlAxWin'])
    add('Setup Factory bootstrapper', ['DispatchMessageA', 'PeekMessageA', 'LoadLibraryA', 'GetProcAddress'],
        unicode_markers=['Setup Factory Runtime', 'Created with Setup Factory', 'Indigo Rose Corporation'])
    add('MSI dialog bootstrapper', window + ['CreateDialogParamW', 'DialogBoxParamW'],
        ['msi.dll', 'MsiInstallProductW', 'MsiSetInternalUI', 'MsiSetExternalUIW', 'MsiOpenPackageW'])
    add('WebView2 loader', window + ['CoCreateInstance', 'GetProcAddress', 'LoadLibraryW'],
        ['CreateCoreWebView2EnvironmentWithOptions'],
        ['WEBVIEW2_BROWSER_EXECUTABLE_FOLDER', 'WEBVIEW2_USER_DATA_FOLDER'])
    add('NIM Duilib', window, [m.decode('ascii') for m in nim['TYPES']])
    result = check_imports(checks, path, tool)
    if not result:
        return None
    contracts = result['contracts']
    if 'CEF browser host' in contracts:
        modules = {entry['library'].casefold() for entry in contracts['CEF browser host']}
        if len(modules) != 1:
            del contracts['CEF browser host']
    if 'NIM Duilib' in contracts:
        skin = nim['read_skin'](data)
        if skin.get('candidates'):
            result['skin'] = skin
        else:
            del contracts['NIM Duilib']
    if not contracts:
        return None
    result.update(role=next(reversed(contracts)), markers={k: markers[k] for k in contracts})
    return result


def desktop_roles(data, path, tool):
    """Confirm independent UI contracts in the remaining desktop entrypoints."""
    checks, evidence = [], {}
    window = ['CreateWindowExW', 'DefWindowProcW', 'DispatchMessageW']
    def add(role, symbols, ascii_markers=(), unicode_markers=()):
        if (all(sym.encode() + b'\0' in data for sym in symbols)
                and all(m.encode() in data for m in ascii_markers)
                and all(m.encode('utf-16le') in data for m in unicode_markers)):
            checks.append((role, symbols, None))
            evidence[role] = list(ascii_markers) + list(unicode_markers)

    # MSVC SFML 2 uses separate providers for the render surface and
    # native event loop. Keep decorated names so dumpbin must confirm both.
    sfml = 'SFML 2 RenderWindow'
    if b'RenderWindow@sf@@' in data and b'pollEvent@Window' in data:
        for abi, argument in ((b'QEAA', b'AEAV'), (b'QAE', b'AAV')):
            ctor = re.search(rb'\?\?0RenderWindow@sf@@' + abi + rb'@[!-~]{1,240}Z\x00', data)
            poll = re.search(rb'\?pollEvent@Window(?:Base)?@sf@@' + abi + b'_N' + argument
                             + rb'Event@2@@Z\x00', data)
            if ctor and poll:
                add(sfml, [ctor[0][:-1].decode(), poll[0][:-1].decode()])
                break

    # Use the widget/runtime/renderer source paths together. A stray crate
    # name or a payload containing a "winit" string is not enough.
    versions = {}
    if b'Winit Thread Event Target' in data:
        for crate, version in re.findall(
                rb'(?<![A-Za-z0-9_])(iced_(?:winit|widget|core|runtime|renderer|tiny_skia)|winit|softbuffer)'
                rb'-(\d+\.\d+\.\d+)[\\/]src[\\/]', data):
            versions.setdefault(crate.decode(), set()).add(version.decode())
        if len(versions) == 8 and all(len(v) == 1 for v in versions.values()):
            add('Iced with winit and Tiny Skia', window + ['RegisterClassExW', 'GetRawInputData',
                'RegisterTouchWindow', 'StretchDIBits'], ['Winit Thread Event Target', 'winit::'])
    add('AutoIt GUI and notification area', window + ['RegisterClassExW', 'Shell_NotifyIconW',
        'RegisterHotKey', 'TrackPopupMenuEx', 'DialogBoxParamW'],
        unicode_markers=['AutoIt3GUI', '/AutoIt3ExecuteScript', 'AutoIt v3', 'TaskbarCreated'])
    add('Win32 MDI frame and child', ['CreateWindowExA', 'DefFrameProcA', 'DefMDIChildProcA',
        'TranslateMDISysAccel', 'CreateMenu', 'DrawMenuBar'], ['MDICLIENT'])
    add('WIA common controls property sheet', ['PropertySheetW', 'StiCreateInstanceW', 'CoCreateInstance'],
        unicode_markers=['WiaPropertiesVersion1', 'WiaPropertiesVersion2'])
    add('ODBC data source administration host', ['LoadLibraryA', 'GetProcAddress', 'CreateWindowExW',
        'RegisterClassW', 'DefWindowProcW'], ['SQLManageDataSources', 'odbccp32.dll'], ['ODBCAdmClass32'])
    add('NetUI dialogs and layered Win32 windows', window + ['UpdateLayeredWindow', 'GetSystemMenu',
        'OpenThemeData', 'DwmGetWindowAttribute'], ['NetUI Spy Query Window', 'NetUIValue'], ['NUIDialog'])
    add('NetUI custom window host', window + ['EnableNonClientDpiScaling', 'CoCreateInstance'],
        ['UICustomWindowHost@NetUI@@', 'NetUIDialog'], ['InitializeNetUIDocument'])
    add('Win32 PTY terminal with system menu', ['cygwin_conv_path', 'cygwin_internal', 'forkpty',
        'GetSystemMenu', 'SetWindowSubclass', 'CreateWindowExW', 'DefWindowProcW', 'ImmSetCompositionWindow'])
    add('7-Zip SFX dialog', window + ['DialogBoxIndirectParamW', 'GetSystemMenu', 'CreateProcessW'],
        ['7-Zip SFX', '7-Zip.SfxMod', '.?AVCInArchiveException@N7z@NArchive@@'])
    add('Chromium setup entry', window + ['CreateProcessW', 'CommandLineToArgvW',
        'SHCreateAssociationRegistration'], [r'\chrome\installer\setup' + '\\' + name + '.cc'
        for name in ('setup_main', 'uninstall', 'install_worker', 'installer_state', 'setup_singleton')])
    for api in ('A', 'W'):
        add('Win32 notification icon and hotkey', ['RegisterHotKey'] + [s + api for s in (
            'CreateWindowEx', 'RegisterClassEx', 'DefWindowProc', 'DispatchMessage',
            'RegisterWindowMessage', 'Shell_NotifyIcon')])
    add('Win32 notification icon and popup menu', window + ['RegisterWindowMessageW', 'Shell_NotifyIconW',
        'TrackPopupMenu'], unicode_markers=['TaskbarCreated'])
    result = check_imports(checks, path, tool)
    if not result:
        return None
    contracts = result['contracts']
    if sfml in contracts:
        providers = tuple(item['library'].casefold() for item in contracts[sfml])
        if providers != ('sfml-graphics-2.dll', 'sfml-window-2.dll'):
            del contracts[sfml]
    if 'Iced with winit and Tiny Skia' in contracts:
        result['crateVersions'] = {k: next(iter(v)) for k, v in sorted(versions.items())}
    if 'Win32 PTY terminal with system menu' in contracts:
        providers = {item['library'].lower() for item in contracts['Win32 PTY terminal with system menu'][:3]}
        if providers not in ({'msys-2.0.dll'}, {'cygwin1.dll'}):
            del contracts['Win32 PTY terminal with system menu']
    if not contracts:
        return None
    result.update(role=next(iter(contracts)), markers={k: evidence[k] for k in contracts})
    return result


def common_dialog_ordinal(data, tool, machine):
    # Resolve the import against the installed v6 assembly, never against
    # another architecture or a guessed ordinal for a different DLL.
    architectures = {'Amd64': 'amd64', 'I386': 'x86', 'Arm64': 'arm64'}
    arch = architectures.get(machine)
    if not arch or b'Microsoft.Windows.Common-Controls' not in data or b'COMCTL32.dll' not in data:
        return None
    token = '6595b64144ccf1df'
    attrs = (b'name="Microsoft.Windows.Common-Controls"', b'version="6.0.0.0"',
             ('processorArchitecture="' + arch + '"').encode(), ('publicKeyToken="' + token + '"').encode())
    if not any(all(a in el for a in attrs) for el in re.findall(rb'<assemblyIdentity\s+[^>]{1,1024}>', data)):
        return None
    folder = Path(os.environ['SystemRoot'])/'WinSxS'
    exports = {}
    for dll in sorted(folder.glob(arch + '_microsoft.windows.common-controls_' + token + '_6.0.*/comctl32.dll')):
        image(dll)
        text = subprocess.run([str(tool), '/nologo', '/exports', str(dll)], check=True,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=10).stdout.decode('latin1')
        hit = re.search(r'(?m)^\s*(\d+)\s+\w+\s+\w+\s+TaskDialogIndirect\s*$', text)
        if not hit:
            return None
        exports[dll.parent.name] = int(hit[1])
    if len(set(exports.values())) != 1:
        return None
    return dict(library='comctl32.dll', symbol='TaskDialogIndirect', ordinal=next(iter(exports.values())),
                installedAssemblies=list(exports))


def surface_roles(data, path, tool, machine):
    """Distinguish dialog, rendering and menu contracts, independent of product names."""
    checks = []
    def add(role, *symbols):
        if all(s.encode('ascii') + b'\0' in data for s in symbols):
            checks.append((role, symbols, None))

    window = ['CreateWindowExW', 'DefWindowProcW', 'DispatchMessageW']
    loop = window + ['RegisterClassExW', 'GetMessageW', 'ShowWindow']
    # These imports identify UI capabilities only. In particular an OpenGL
    # context can belong to a temporary, hidden window.
    add('Win32 GDI text and graphics', *window, 'RegisterClassW', 'GetMessageW', 'ShowWindow',
        'SetWorldTransform', 'SetGraphicsMode', 'ExtTextOutW', 'CreateFontW', 'Rectangle')
    add('Win32 GDI bitmap and pointer input', 'CreateWindowExW', 'RegisterClassA', 'GetMessageA',
        'DefWindowProcA', 'DispatchMessageA', 'TrackMouseEvent', 'BeginPaint', 'CreateDIBSection', 'BitBlt')
    add('Win32 GDI+ layered window', *window, 'RegisterClassExW', 'UpdateLayeredWindow', 'CreateDIBSection',
        'GdiplusStartup', 'GdipDrawImageRectI', 'GdipCreateBitmapFromStream', 'GdiplusShutdown')
    add('Win32 DirectWrite layered window', *window, 'DWriteCreateFactory', 'CreateDIBSection',
        'UpdateLayeredWindow', 'TrackMouseEvent', 'RegisterClassExW', 'GetMessageW')
    add('Win32 DirectWrite popup menu and UI Automation', *window, 'RegisterClassW', 'DWriteCreateFactory',
        'CreatePopupMenu', 'TrackPopupMenu', 'InsertMenuW', 'UiaHostProviderFromHwnd', 'UiaReturnRawElementProvider')
    add('Win32 OpenGL context', 'CreateWindowExW', 'DefWindowProcW', 'RegisterClassW', 'ChoosePixelFormat',
        'SetPixelFormat', 'wglCreateContext', 'wglMakeCurrent', 'wglDeleteContext', 'glGetString')
    add('Win32 session change notifications', *loop, 'WTSRegisterSessionNotification', 'SetTimer')
    add('Win32 power setting notifications', 'CreateWindowExA', 'DefWindowProcA', 'RegisterClassExA',
        'DispatchMessageA', 'GetMessageA', 'RegisterPowerSettingNotification', 'UnregisterPowerSettingNotification')
    add('Win32 foreground activation', 'CreateWindowExW', 'RegisterClassExW', 'DefWindowProcW',
        'UnregisterClassW', 'SetForegroundWindow', 'AllowSetForegroundWindow', 'UpdateWindow')
    add('Win32 foreground window with shutdown priority', *loop, 'SetForegroundWindow', 'UpdateWindow',
        'SetProcessShutdownParameters')
    add('Win32 message loop and icon', *loop, 'GetWindowRect', 'GetClientRect',
        'LoadIconW', 'SendMessageW', 'PostMessageW', 'ShellExecuteW')
    add('Win32 dialog with CLR version and URL cache interfaces', 'DialogBoxParamW', 'GetDlgItem',
        'SetDlgItemTextW', 'EndDialog', 'GetRequestedRuntimeInfo', 'FindFirstUrlCacheEntryW',
        'FindNextUrlCacheEntryW', 'FindCloseUrlCache')
    if b'WABOpen\0' in data:
        add('Address book interface and Win32 dialog', 'DialogBoxParamW', 'GetDlgItem', 'SetDlgItemTextW',
            'EndDialog', 'LoadLibraryA', 'GetProcAddress', 'CoCreateInstance')
        add('Address book interface and Win32 class', 'CreateWindowExW', 'RegisterClassW',
            'DefWindowProcW', 'LoadLibraryW', 'GetProcAddress', 'LoadIconW')
    resolved = common_dialog_ordinal(data, tool, machine)
    ordinals = {}
    if resolved:
        ordinals[(resolved['library'], resolved['ordinal'])] = resolved['symbol']
        checks.append(('Common Controls 6 task dialog', [resolved['symbol']], resolved['library']))
    result = check_imports(checks, path, tool, ordinals)
    if not result:
        return None
    if 'Common Controls 6 task dialog' in result['contracts']:
        result['exportResolution'] = resolved
    if any(key.startswith('Address book interface') for key in result['contracts']):
        result['interfaceMarker'] = 'WABOpen'
    return result


def host_roles(data, path, tool):
    """Match host contracts independently of the software path and window text."""
    checks = []

    def add(role, library, *names):
        if all(symbol.encode('ascii') + b'\0' in data for symbol in names):
            checks.append((role, names, library))

    add('TXGui GF object factory and DPI', 'gf.dll',
        '?SetCustomObjectFactory@GF@Util@@YAXP6AHAEBU_GUID@@0PEAPEAX@Z@Z',
        '?SetDPIAdaptFlag@DPI@GF@Util@@YAXH@Z')
    add('XWeb browser entry', 'xweb_elf.dll', 'IsBrowserProcess', 'SignalXWebElf',
        'SignalInitializeCrashReporting')
    add('Text input caret tracking', 'tiptsf.dll', 'StartCaretTracking', 'EndCaretTracking',
        'AdviseHook', 'UnadviseHook')
    add('Win32 DDE client and window activation', 'user32.dll', 'DdeInitializeW', 'DdeConnectList',
        'DdeClientTransaction', 'DdeDisconnectList', 'DdeUninitialize', 'SetForegroundWindow', 'ShowWindow')
    add('Win32 child window and dialog item access', 'user32.dll', 'CreateWindowExW',
        'DestroyWindow', 'EnumChildWindows', 'GetWindowThreadProcessId', 'GetDlgItem')
    add('Win32 dialog templates and keyboard focus', 'user32.dll', 'DialogBoxParamW',
        'CreateDialogIndirectParamW', 'GetDlgItem', 'MapDialogRect', 'GetDlgCtrlID', 'SetFocus', 'EndDialog')
    add('Win32 ANSI common font dialog', 'comdlg32.dll', 'ChooseFontA')
    add('Win32 ANSI message loop and message box', 'user32.dll', 'GetMessageA',
        'DispatchMessageA', 'TranslateMessage', 'MessageBoxW')
    add('Shell item creation and change notification', 'shell32.dll',
        'SHCreateItemFromParsingName', 'SHChangeNotify')
    loop = ('CreateWindowExW', 'DefWindowProcW', 'DispatchMessageW', 'TranslateMessage')
    for register in ('RegisterClassW', 'RegisterClassExW'):
        add('Win32 registered class and message loop', 'user32.dll', *loop, register, 'GetMessageW')
    add('Win32 window with raw input and power notifications', 'user32.dll', *loop,
        'RegisterClassExW', 'PeekMessageW', 'RegisterRawInputDevices', 'RegisterPowerSettingNotification',
        'UnregisterPowerSettingNotification')
    add('Win32 window text and visibility', 'user32.dll', *loop, 'RegisterClassExW',
        'SetWindowTextW', 'ShowWindow', 'EnableWindow', 'SetWindowPos')
    return check_imports(checks, path, tool)


def launch_roles(data, path, tool):
    """Identify launch protocols, leaving the child process and its caption unclassified."""
    checks, markers = [], {}
    process = ['CreateProcessW', 'WaitForSingleObject', 'GetExitCodeProcess']
    payload = ['FindResourceW', 'SizeofResource', 'LoadResource', 'LockResource']

    def add(role, symbols, strings=(), ansi=(), library=None):
        if (all(s.encode('ascii') + b'\0' in data for s in symbols)
                and all(wide(s) in data for s in strings)
                and all(s.encode('ascii') + b'\0' in data for s in ansi)):
            checks.append((role, symbols, library))
            markers[role] = dict(utf16=list(strings), ascii=list(ansi))

    add('MSWAS runtime resource host', [
        'RdInitializeRuntimeEx', 'RdGetLocalResource', 'RdGetLocalResourceName', 'RdCloseLocalResource',
        'RdGetRuntimeExecutionEnvironment', 'RdUninitializeRuntime'], library='mswasri.dll')
    add('CoreCLR AppDomain host', process + ['LoadLibraryExW', 'GetProcAddress'],
        ['CoreCLR.dll', 'APP_PATHS', 'Creating an AppDomain', 'Unloading the AppDomain'])
    add('C++/CX CoreApplication entry', [
        '?InitializeData@Details@Platform@@YAJH@Z', '?UninitializeData@Details@Platform@@YAXH@Z'],
        ['Windows.ApplicationModel.Core.CoreApplication'], library='vccorlib140_app.dll')
    add('Chromium mini installer', process + payload + ['CommandLineToArgvW'],
        ['--system-level', '--chrome-frame', '--cleanup'], ['mini_installer.exe.pdb'])
    add('MSI payload launcher', payload + ['ShellExecuteExW', 'MessageBoxW', 'CommandLineToArgvW'],
        [r'%s\%s.msi', 'runonce.exe'])
    add('Setup child process launcher', process + ['GetTempPathW', 'GetCommandLineW'],
        ansi=['setup.exe completed.', 'setup.exe path is empty.', 'GetSetupPath: setup.exe not found'])
    add('Update and install handoff entry', payload + ['MessageBoxW', 'GetCommandLineW'],
        ['UpdaterRunning', 'regserver', 'unregserver', 'installerdata', 'installdataindex',
         'installelevated', 'handoff', 'installsource'])
    result = check_imports(checks, path, tool)
    if result:
        result['markers'] = {k: markers[k] for k in result['contracts'] if any(markers[k].values())}
    return result


def interaction_roles(data, path, tool):
    """Keep shell, common-dialog and existing-window evidence separate from frame ownership."""
    checks = []

    def add(role, library, *symbols):
        if all(s.encode('ascii') + b'\0' in data for s in symbols):
            checks.append((role, symbols, library))

    user = 'user32.dll'
    shell = 'shell32.dll'
    add('Windows event message loop and window text', user, 'SetWinEventHook', 'UnhookWinEvent',
        'TranslateMessage', 'GetMessageW', 'DispatchMessageW', 'GetWindowTextLengthW', 'GetWindowTextW')
    add('Existing window lookup and activation', user, 'FindWindowExW', 'SendMessageTimeoutW',
        'IsWindowVisible', 'IsWindowEnabled', 'AllowSetForegroundWindow', 'WaitForInputIdle')
    add('Desktop window enumeration and visibility', user, 'EnumDesktopsA', 'EnumDesktopWindows',
        'IsWindowVisible', 'GetParent', 'GetWindowRect', 'GetWindowThreadProcessId')
    add('Common Controls initialization and default window procedure', None,
        'InitCommonControlsEx', 'DefWindowProcW', 'GetSystemMetrics', 'DestroyWindow')
    add('Win32 existing window messages and message box', user, 'FindWindowW',
        'PostMessageW', 'SendMessageTimeoutW', 'MessageBoxW')
    add('Win32 desktop message notifications', user, 'MessageBoxW',
        'GetProcessWindowStation', 'GetUserObjectInformationW')
    add('Win32 multiple desktop message boxes', user, 'MessageBoxW', 'MessageBoxA',
        'OpenDesktopW', 'CloseDesktop', 'OpenWindowStationW', 'CloseWindowStation',
        'SetProcessWindowStation', 'PeekMessageA', 'PostQuitMessage')
    add('Common save dialog and image list', None, 'GetSaveFileNameW', 'ImageList_Remove',
        'IsThemeActive', 'DragFinish')
    add('Resource strings and localized shell folder', None, 'LoadStringW',
        'SHGetFolderPathAndSubDirW', 'SHSetLocalizedName')
    add('Shell execution and active window handoff', None, 'ShellExecuteW', 'ShellExecuteExW',
        'GetActiveWindow', 'AllowSetForegroundWindow')
    add('Shell launch and ANSI message box', None,
        'ShellExecuteW', 'CommandLineToArgvW', 'LoadStringA', 'MessageBoxA')
    add('Shell folders and Unicode message box', None,
        'SHGetKnownFolderPath', 'SHGetFolderPathW', 'CommandLineToArgvW', 'MessageBoxW')
    result = check_imports(checks, path, tool)
    if not result:
        return None
    # Validate providers even for contracts that straddle two or more libraries.
    providers = dict(GetSaveFileNameW='comdlg32.dll', IsThemeActive='uxtheme.dll',
                     InitCommonControlsEx='comctl32.dll', ImageList_Remove='comctl32.dll')
    def expected(symbol):
        if symbol.startswith(('SH', 'ShellExecute')) or symbol in ('DragFinish', 'CommandLineToArgvW'):
            return shell
        return providers.get(symbol, user)
    contracts = {k: items for k, items in result['contracts'].items()
                 if all(v['library'].casefold() == expected(v['symbol']) for v in items)}
    if not contracts:
        return None
    result.update(role=next(iter(contracts)), contracts=contracts, captionOwner='unverified')
    return result


def entry_interfaces(data, path, tool):
    """Separate process, messaging and rendering imports from actual GUI ownership."""
    # For these remaining images there is no verified title layout. In
    # particular, process creation and waiting need not refer to the same handle.
    checks = [
        ('Win32 window message registration', ['RegisterWindowMessageA', 'RegisterWindowMessageW'], 'user32.dll'),
        ('Win32 synchronous message', ['SendMessageW'], 'user32.dll'),
        ('Win32 bounded message', ['SendMessageTimeoutW'], 'user32.dll'),
        ('Win32 window class cleanup', ['UnregisterClassA'], 'user32.dll'),
        ('Win32 foreground permission and metrics', ['AllowSetForegroundWindow', 'GetSystemMetrics'], 'user32.dll'),
        ('Win32 device context', ['GetDC', 'DeleteDC'], None),
        ('Shell execution', ['ShellExecuteExW'], 'shell32.dll'),
        ('CLR executable entry', ['_CorExeMain'], 'mscoree.dll'),
        ('Process creation and exit code', ['CreateProcessW', 'GetExitCodeProcess'], None),
        ('Process creation and wait', ['CreateProcessW', 'WaitForSingleObject'], None),
        ('ANSI and Unicode process creation', ['CreateProcessA', 'CreateProcessW'], None),
        ('Process creation and command line', ['CreateProcessW', 'GetCommandLineW'], None),
    ]
    result = check_imports([c for c in checks if all(s.encode() + b'\0' in data for s in c[1])], path, tool)
    if not result:
        return None
    def provider(item):
        name = item['library'].casefold()
        symbol = item['symbol']
        if symbol in ('GetDC', 'DeleteDC'):
            return name == ('user32.dll' if symbol == 'GetDC' else 'gdi32.dll')
        prefix = {'CreateProcessA': 'processthreads', 'CreateProcessW': 'processthreads',
                  'GetExitCodeProcess': 'processthreads', 'WaitForSingleObject': 'synch',
                  'GetCommandLineW': 'processenvironment'}.get(symbol)
        return not prefix or name in ('kernel32.dll', 'kernelbase.dll') or name.startswith('api-ms-win-core-' + prefix + '-')
    contracts = {role: items for role, items in result['contracts'].items() if all(map(provider, items))}
    if not contracts:
        return None
    result.update(role=next(iter(contracts)), contracts=contracts, captionOwner='unverified',
                  mainWindowVerified=False, requiresWindowReview=True)
    return result


def dialog_entries(data, path, tool):
    """Find actual dialog providers even if the executable has no other UI imports."""
    checks = []
    for api in ('W', 'A'):
        for stem in ('MessageBox', 'MessageBoxEx', 'MessageBoxIndirect',
                     'DialogBoxParam', 'DialogBoxIndirectParam', 'CreateDialogParam', 'CreateDialogIndirectParam'):
            symbol = stem + api
            if symbol.encode() + b'\0' in data:
                checks.append(('Win32 message box' if stem.startswith('MessageBox') else 'Win32 dialog',
                               [symbol], 'user32.dll'))
        for stem in ('GetOpenFileName', 'GetSaveFileName', 'ChooseColor', 'ChooseFont',
                     'FindText', 'ReplaceText', 'PrintDlg', 'PrintDlgEx', 'PageSetupDlg'):
            symbol = stem + api
            if symbol.encode() + b'\0' in data:
                checks.append(('Common dialog', [symbol], 'comdlg32.dll'))
    for symbol in ('TaskDialog', 'TaskDialogIndirect', 'PropertySheetA', 'PropertySheetW'):
        if symbol.encode() + b'\0' in data:
            checks.append(('Common Controls dialog', [symbol], 'comctl32.dll'))
    result = check_imports(checks, path, tool)
    if result:
        result.update(captionOwner='unverified', mainWindowVerified=False)
        result['windowImports'] = sorted(set(result['windowImports']).union(
            entry['symbol'] for rows in result['contracts'].values() for entry in rows))
    return result


def compare_skins(folder, assigned, nim, stamp):
    """Reopen only previously confirmed peers to compare actual XML content."""
    earlier = json.loads((folder.parent/'nim-ui-kit/structure.json').read_text('utf-8-sig'))
    inventory = json.loads((folder/'directory-title-evidence.json').read_text('utf-8-sig'))
    if inventory['capturedAt'] != stamp:
        raise ValueError('Mixed inventories')
    original = {r['sha256']: r for r in inventory['unresolvedGroups']}
    prior = {}
    for item in earlier['matched']:
        row = original[item['sha256']]
        path = Path(row['paths'][0])
        if image(path) > 512 << 20:
            raise ValueError('Large prior skin host')
        data = path.read_bytes()
        if sha256(data).hexdigest() != item['sha256']:
            raise ValueError('Changed prior skin host')
        for entry in nim['read_skin'](data)['candidates']:
            prior[(entry['template'], entry['xmlSha256'])] = item['sha256']
    for row in assigned:
        for entry in row.get('skin', {}).get('candidates', []):
            entry['priorHostSha256'] = prior.get((entry['template'], entry['xmlSha256']))


def identify(data, path, tool, browser=False):
    checks = browser_roles(data) if browser else runtime_roles(data)
    if len(checks) != 1:
        return None
    role, library, symbols = checks[0]
    option = '/exports' if role == 'UWP activation shim' else '/imports'
    delayed = []
    lines = subprocess.run([str(tool), '/nologo', option, str(path)], check=True,
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=10).stdout.decode('latin1')
    if role == 'UWP activation shim':
        if not re.search(r'(?im)^\s*\d+\s+[0-9a-f]+\s+DllGetActivationFactory\s+'
                         r'\(forwarded to uwphost\.DllGetActivationFactory\)\s*$', lines):
            return None
    else:
        if library:
            pattern = library if library.startswith('python') else re.escape(library)
            part = re.search(r'(?ims)^    (' + pattern + r')\s*$\n(.*?)(?=^    \S+\.dll\s*$|\Z)', lines)
            if not part:
                return None
            library, lines = part.groups()
        # Delay imports also carry an address column in MSVC dumpbin.
        for symbol in symbols:
            match = re.search(r'(?m)^[ \t]+(?:([0-9A-F]{8}|[0-9A-F]{16})[ \t]+)?[0-9A-F]+[ \t]+' +
                              re.escape(symbol) + r'[ \t]*\r?$', lines)
            if not match:
                return None
            if match[1]:
                delayed.append(symbol)
    return dict(role=role, library=library, symbols=symbols, delaySymbols=delayed, layoutVerified=False)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    parser.add_argument('dumpbin', type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--browser', action='store_true', help='Check the remaining launcher groups for Chromium entry contracts')
    mode.add_argument('--native', action='store_true', help='Check native host interfaces, preserving concurrent roles')
    mode.add_argument('--ui', action='store_true', help='Check container, UI library and embedded skin evidence')
    mode.add_argument('--desktop', action='store_true', help='Check remaining desktop toolkit and dialog hosts')
    mode.add_argument('--surfaces', action='store_true', help='Check GUI and rendering contracts in the remaining groups')
    mode.add_argument('--hosts', action='store_true', help='Check browser, object factory, message and dialog contracts')
    mode.add_argument('--launchers', action='store_true', help='Check remaining runtime and setup launch protocols')
    mode.add_argument('--interactions', action='store_true', help='Check shell, dialog and existing-window contracts')
    mode.add_argument('--dialog-entries', action='store_true', help='Check remaining direct Windows dialog interfaces')
    mode.add_argument('--entry-interfaces', action='store_true', help='Check indirect UI and process interfaces without inferring a frame')
    args = parser.parse_args()
    prefix_mode = args.ui or args.desktop or args.surfaces or args.hosts or args.launchers or args.interactions or args.dialog_entries or args.entry_interfaces
    prior, output, limit = ('runtime-roles', 'browser-roles', 8 << 20) if args.browser else (
        'class-roles', 'runtime-roles', 2 << 20)
    if args.native:
        prior, output, limit = 'browser-roles', 'native-roles', 8 << 20
    if args.ui:
        prior, output, limit = 'burn-roles', 'ui-host-roles', 128 << 20
        nim = runpy.run_path(str(Path(__file__).parent/'nim-title/scan.py'))
    if args.desktop:
        prior, output, limit = 'ui-host-roles', 'desktop-roles', 128 << 20
    if args.surfaces:
        prior, output, limit = 'managed-entry-delta', 'window-interfaces', 128 << 20
    if args.hosts:
        prior, output, limit = 'window-interfaces', 'host-interfaces', 128 << 20
    if args.launchers:
        prior, output, limit = 'host-interfaces', 'launch-interfaces', 128 << 20
    if args.interactions:
        prior, output, limit = 'launch-interfaces', 'interaction-interfaces', 128 << 20
    if args.dialog_entries:
        prior, output, limit = 'background-roles', 'dialog-interfaces', 128 << 20
    if args.entry_interfaces:
        prior, output, limit = 'dialog-interfaces', 'entry-interfaces', 128 << 20
    folder = args.folder/'shared-hosts'
    source = json.loads((folder/(prior + '.json')).read_text(encoding='utf-8-sig'))
    rows = source['unresolvedGroups']
    pending, assigned, errors = [], [], []
    large = 0
    for row in rows:
        paths = [Path(p) for p in row['paths']]
        try:
            if image(paths[0]) > limit:
                large += 1
                pending.append(row)
                continue
            if prefix_mode:
                # The launcher can be followed by a large installer payload.
                # Inspect at most its prefix and stream the digest of a match.
                with paths[0].open('rb') as stream:
                    data = stream.read(16 << 20)
                match = (entry_interfaces(data, paths[0], args.dumpbin) if args.entry_interfaces else
                         dialog_entries(data, paths[0], args.dumpbin) if args.dialog_entries else
                         interaction_roles(data, paths[0], args.dumpbin) if args.interactions else
                         launch_roles(data, paths[0], args.dumpbin) if args.launchers else
                         host_roles(data, paths[0], args.dumpbin) if args.hosts else
                         surface_roles(data, paths[0], args.dumpbin, row['machine']) if args.surfaces else
                         desktop_roles(data, paths[0], args.dumpbin) if args.desktop else
                         ui_roles(data, paths[0], args.dumpbin, nim))
                if match:
                    with paths[0].open('rb') as stream:
                        if file_digest(stream, 'sha256').hexdigest() != row['sha256']:
                            raise ValueError('changed image')
            else:
                data = paths[0].read_bytes()
                if sha256(data).hexdigest() != row['sha256']:
                    raise ValueError('changed image')
                match = (native_roles(data, paths[0], args.dumpbin) if args.native else
                         identify(data, paths[0], args.dumpbin, args.browser))
            if match:
                for other in paths[1:]:
                    if image(other) != paths[0].stat().st_size:
                        raise ValueError('changed size')
                    with other.open('rb') as stream:
                        if file_digest(stream, 'sha256').hexdigest() != row['sha256']:
                            raise ValueError('changed copy')
                assigned.append(dict(**row, **match))
                continue
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            errors.append(dict(sha256=row['sha256'], reason=type(exc).__name__))
        pending.append(row)

    def keys(groups):
        return [(row['sha256'], p) for row in groups for p in row['paths']]
    before, after = keys(rows), keys(assigned+pending)
    if (len(rows) != source['summary']['pendingGroups'] or len(before) != source['summary']['pendingPaths']
            or len(set(after)) != len(before) or sorted(before) != sorted(after)):
        raise ValueError('inventory mismatch')
    summary = dict(inputGroups=len(rows), inputPaths=len(before), overSizeLimit=large,
                   assignedGroups=len(assigned), assignedPaths=len(keys(assigned)),
                   roles=Counter(r['role'] for r in assigned), pendingGroups=len(pending),
                   pendingPaths=len(keys(pending)), errors=len(errors))
    if args.ui:
        compare_skins(args.folder, assigned, nim, source['capturedAt'])
        summary['identicalSkinXml'] = sum(bool(t['priorHostSha256']) for r in assigned
                                          for t in r.get('skin', {}).get('candidates', []))
    if args.native or prefix_mode:
        summary.update(contracts=Counter(k for row in assigned for k in row['contracts']),
                       multipleRoles=sum(len(r['contracts']) > 1 for r in assigned),
                       windowImports=sum(bool(r['windowImports']) for r in assigned))
    result = dict(capturedAt=source['capturedAt'], observedAt=datetime.now().astimezone().isoformat(),
                  inputReport=prior + '.json', maxImageBytes=limit,
                  summary=summary, assigned=assigned, unresolvedGroups=pending, errors=errors,
                  note='Static launcher roles only. The launched UI and its title still require verification.')
    if args.native:
        result['note'] = ('Static interface contracts only. Service and COM registrations and runtime behavior '
                          'are not inferred. Window imports do not establish a title template. '
                          'Check all GUI roles independently, including hosts without direct window imports.')
    if args.ui:
        result['prefixBytes'] = 16 << 20
        result['note'] = ('Static UI and loader contracts only. A hosted browser or ActiveX component does not '
                          'identify the outer caption. Matching XML does not guarantee identical runtime behavior.')
    if prefix_mode and not args.ui:
        result['prefixBytes'] = 16 << 20
        result['note'] = ('Static toolkit and interface evidence only. Window decorations, commands, '
                          'child windows and title layout are unverified. No entry was launched.')
    if args.dialog_entries:
        result['note'] = ('An imported system dialog does not identify the main window, establish that the '
                          'dialog appears, or establish that any other entry is headless. No target was started.')
    if args.entry_interfaces:
        summary.update(windowReviewGroups=len(rows), windowReviewPaths=len(before))
        result['note'] = ('Grouping by verified imports only. Every input still requires window review. '
                          'No target started. No window, framework, linked process or headless role inferred.')
    (folder/(output + '.json')).write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding='utf-8')
    print(summary)


if __name__ == '__main__':
    main()
