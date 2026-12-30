"""Check installation and test-host associations without activating any server."""
import hashlib
import json
from pathlib import Path
import subprocess
import winreg
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
hosts = json.loads((root / 'out/forms-lists3/host-roles.json').read_text('utf-8-sig'))['hosts']


def inspect(path, markers, expected=None):
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest().upper()
    if expected and digest != expected:
        raise ValueError(f'host changed: {path}')
    return dict(path=str(path), sha256=digest, markers=[
        s for s in markers if s.encode() in data or s.encode('utf-16le') in data])


def host(index, markers):
    entry = hosts[index]
    return inspect(Path(entry['path']), markers, entry['sha256'])


office = host(0, ['CSandboxPHostModule', 'CSandboxProcessModule', 'Office Process Sandboxing',
                  'CreateReactInstance', 'loadScriptFromString', 'CoRegisterClassObject'])
manifest = (Path(office['path']).parents[1] / 'Integration' /
            'C2RManifest.shared.Office.x-none.msi.16.x-none.xml')
ext = ET.parse(manifest).find(".//CustomExtension[@Name='MSOADFSB']")
cls = ext.find("Registry[@Name='AppID']").get('Key')
try:
    with winreg.OpenKey(winreg.HKEY_CLASSES_ROOT, cls + r'\LocalServer32') as key:
        registered = Path(office['path']).name.lower() in winreg.QueryValueEx(key, '')[0].lower()
except FileNotFoundError:
    registered = None
office.update(manifest=str(manifest), keyFile=ext.get('KeyFile'), appIdKey=cls,
              hkcrLocalServerMentionsHost=registered)

pairs = []
for i in range(1, len(hosts), 2):
    exe = host(i, ['TE.WinRT.dll'])
    runtime = host(i + 1, ['TailoredApplicationViewSource_CreateView',
        'TailoredApplicationView_SetWindow', 'TailoredApplicationView_Run',
        'ICoreWindow::get_Dispatcher failed.', 'Failed to activate the CoreWindow.',
        'TAEF RunAs:UAP RPC endpoint'])
    folder = Path(exe['path']).parent
    if folder != Path(runtime['path']).parent:
        raise ValueError('mismatched runtime')
    mode = inspect(folder / 'TE.TestMode.UAP.dll', ['TE.ProcessHost.UAP.exe',
        "whichever is specified for the 'Executable' attribute of the 'Application' tag",
        'AppXManifest.xml'])
    pairs.append(dict(exe=exe, runtime=runtime, mode=mode))

testing = Path(hosts[1]['path']).parents[2]
suffixes = {'.xml', '.appxmanifest', '.appx', '.msix', '.appxbundle', '.msixbundle'}
files = [str(p.relative_to(testing)) for p in testing.rglob('*') if p.suffix.lower() in suffixes]
scan = r"""
$ErrorActionPreference='Stop'
$read=0
$failed=0
$matched=0
foreach ($p in Get-AppxPackage) {
    try {
        $doc=Get-AppxPackageManifest -Package $p.PackageFullName
        $apps=$doc.SelectNodes("/*[local-name()='Package']/*[local-name()='Applications']/*[local-name()='Application']")
        if ($apps | Where-Object { [IO.Path]::GetFileName($_.GetAttribute('Executable')) -eq 'TE.ProcessHost.UAP.exe' }) {
            $matched++
        }
        $read++
    } catch { $failed++ }
}
@{read=$read;failed=$failed;matched=$matched} | ConvertTo-Json -Compress
"""
packages = json.loads(subprocess.check_output(['powershell.exe', '-NoProfile', '-NonInteractive',
                                               '-Command', scan]))
print(json.dumps(dict(runtimeVerified=False, office=office, pairs=pairs, testingRoot=str(testing),
                      manifestAndPackageFiles=files, currentUserPackages=packages), indent=2))
