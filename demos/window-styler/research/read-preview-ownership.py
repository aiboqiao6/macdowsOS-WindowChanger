"""Correlate the existing native host inventory with the local UI owners.

Only read static role evidence. Do not load the target binaries or launch any
preview, COM or test process. The output contains no disassembly.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def preview_metadata(assembly, ildasm):
    text = subprocess.check_output([ildasm, '/text', '/nobar', '/utf8', assembly]).decode('utf-8-sig')
    prefix = 'Microsoft.VisualStudio.DesignTools.Diagnostics.'
    pairs = dict(re.findall(r'^\.class [^\n]+ (\S+)\s+extends (\S+)', text, re.M))
    base = prefix + 'XamlDiagnosticsToolWindowBase'
    children = sorted(t[len(prefix):] for t, b in pairs.items() if b == base and t.startswith(prefix))
    methods = {}
    for block in re.split(r'(?m)^[ \t]+\.method ', text):
        end = re.search(r'// end of method ([\w.]+::[\w.]+)', block)
        if end:
            methods[end[1]] = block[:end.start()]

    def operations(key):
        return [m.strip() for m in re.findall(r'IL_[0-9a-fA-F]+:\s+([^\r\n]+)', methods[key])]

    build = operations('LivePreviewHostHwnd::BuildWindowCore')
    host = operations('LivePreviewHostHwnd::HostPreviewContent')
    checks = {
        'toolPane': pairs[base].endswith('Microsoft.VisualStudio.Shell.ToolWindowPane')
                    and 'LivePreviewToolWindow' in children,
        'viewIsContent': pairs[prefix+'LivePreview.LivePreviewView'].endswith('System.Windows.Controls.UserControl'),
        'nativeHost': pairs[prefix+'LivePreview.LivePreviewHostHwnd'].endswith('System.Windows.Interop.HwndHost'),
        'createsView': any(k.startswith('LivePreviewToolWindow::') and 'LivePreviewView::.ctor(' in v
                           for k, v in methods.items()),
        'embedsHost': any(k.startswith('LivePreviewView::') and 'LivePreviewHostHwnd::.ctor(' in v
                          for k, v in methods.items()),
        'sourceIsChild': any(i and '::set_WindowStyle(' in op and build[i-1].endswith('0x54000000')
                             for i, op in enumerate(build)) and any('::set_ParentWindow(' in op for op in build),
        'previewParentIsRenderHost': any(i >= 4 and 'PreviewModel::get_PreviewHandle()' in host[i-4]
                                         and '::renderHost' in host[i-2] and 'HwndSource::get_Handle()' in host[i-1]
                                         and 'NativeMethods::SetParent(' in op for i, op in enumerate(host)),
        'usesPreviewSurface': '"LivePreviewSurface.exe"' in text and '::StartLivePreviewSurface(' in text
    }
    if not all(checks.values()):
        raise ValueError(checks)
    return dict(assembly=str(assembly), sha256=digest(assembly), panes=children, checks=checks,
                role='Hosted preview content in a shell tool pane. Standalone startup unverified.')


def inspect(record, ildasm):
    data = json.loads(record.read_text(encoding='utf-8-sig'))
    owners, libraries, entries = {}, {}, []
    for group in data['assigned']:
        role = group['role']
        if role not in ('Direct3D desktop preview surface', 'React Native Win32 script host',
                        'WinRT test application host'):
            continue
        for name in group['paths']:
            path = Path(name)
            if digest(path) != group['sha256'].lower():
                raise ValueError('Changed inventory sample: ' + name)
            if role.startswith('Direct3D'):
                target = path.parent.parent / 'Microsoft.VisualStudio.DesignTools.Diagnostics.dll'
                if target not in owners:
                    owners[target] = preview_metadata(target, ildasm)
                identity = owners[target]['sha256']
            else:
                modules = {item['library'] for item in group['contracts'][role]}
                if len(modules) != 1:
                    raise ValueError(modules)
                module, = modules
                target = path.with_name(module)
                binary = target.read_bytes()
                identity = hashlib.sha256(binary).hexdigest()
                if identity not in libraries:
                    markers = ['Windows.ApplicationModel.Core.CoreApplication', 'Windows.UI.Xaml.Window',
                               'Windows.UI.Xaml.Application', 'WEX.TestExecution.TailoredApplicationView',
                               'Windows.UI.ViewManagement.ApplicationViewTitleBar',
                               'Windows.ApplicationModel.Core.CoreApplicationViewTitleBar',
                               'Windows.UI.Xaml.Hosting.DesktopWindowXamlSource', 'Microsoft.UI.Windowing.AppWindow']
                    libraries[identity] = dict(module=module, paths=[], literalTypes=[
                        s for s in markers if (s+'\0').encode('utf-16le') in binary])
                libraries[identity]['paths'].append(str(target))
            entries.append(dict(role=role, path=name, machine=group['machine'], sha256=group['sha256'],
                                companionSha256=identity))
    if not owners or not libraries:
        raise ValueError('Incomplete source inventory')
    return dict(inventory=data['capturedAt'], entries=entries, previewOwners=list(owners.values()),
                libraries=libraries, scope='Static only. Type names do not establish a title or exclude dynamic APIs.',
                layoutVerified=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('record', type=Path)
    parser.add_argument('ildasm', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    result = inspect(args.record, args.ildasm)
    with args.output.open('x', encoding='utf-8') as out:
        json.dump(result, out, ensure_ascii=False, indent=2)
        out.write('\n')
