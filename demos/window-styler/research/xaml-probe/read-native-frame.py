"""Record desktop XAML window ownership without activating a settings application."""
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import subprocess
import sys


def inspect(folder, tool, output):
    # This is the previously inventoried sample. The adapter never uses
    # its file names, .NET type names or page text for window recognition.
    assembly = folder / 'MicaForEveryone.dll'
    native = folder / 'MicaForEveryone.Win32.dll'
    template = folder / 'SettingsView.xbf'
    sdk = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-xaml-structure.py'))
    payload = template.read_bytes()
    controls = sdk['layout'](sdk['dump'](payload))
    identifiers = sdk['tables']['read_table'](payload, 0)[2]

    def metadata(library, name):
        return subprocess.run([str(tool), '/text', '/nobar', '/item=MicaForEveryone.' + name, str(library)],
                              check=True, stdout=subprocess.PIPE, timeout=15).stdout.decode('latin1')

    settings = metadata(assembly, 'Views.SettingsWindow')
    xaml = metadata(assembly, 'Xaml.XamlWindow')
    outer = metadata(native, 'Win32.Window')
    style = re.search(r'ldc\.i4\s+(0x[\da-fA-F]+)\s+IL_\w+:.*?Window::set_Style\(', settings)
    if not style or 'extends MicaForEveryone.Xaml.XamlWindow' not in settings or \
            'MicaForEveryone.Win32.Window' not in xaml or 'DesktopWindowXamlSource::.ctor' not in xaml:
        raise ValueError('unknown frame type')
    order = []
    for block, method, calls in [
        (outer, 'Window::Activate', ['Window::CreateWindow']),
        (xaml, 'XamlWindow::Activate', ['Window::Activate', '::AttachToWindow', '::UpdateXamlSourcePosition']),
        (settings, 'SettingsWindow::Activate', ['XamlWindow::Activate', '::EnableWindowThemeAttribute', '::ShowWindow'])
    ]:
        code = block.split('end of method ' + method, 1)[0].rsplit('.method ', 1)[-1]
        indices = [code.index(call) for call in calls]
        if indices != sorted(indices):
            raise ValueError('changed activation order')
        order.append(dict(method=method, calls=calls))
    report = dict(scope='Static SDK metadata and XBF. No application activation or runtime ownership inferred.',
                  files={f.name:sha256(f.read_bytes()).hexdigest() for f in (assembly,native,template)},
                  windowStyle=style[1], classHierarchy=['SettingsWindow','XamlWindow','Win32.Window'],
                  calls=order, defaultProc='::DefWindowProcW' in outer,
                  strings=sorted(identifiers), nodes=len(controls), header=controls[:11],
                  namedCloseNodes=[node for node in controls if node.get('name') == 'CloseButton'])
    with output.open('x',encoding='utf8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
        stream.write('\n')
    print(report['windowStyle'],report['strings'],report['nodes'],report['namedCloseNodes'])


if __name__ == '__main__':
    inspect(*map(Path,sys.argv[1:]))
