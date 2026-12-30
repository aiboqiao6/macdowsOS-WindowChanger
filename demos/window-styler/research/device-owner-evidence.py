"""Read only the unresolved images in a device snapshot. Never launch a target."""
import argparse
import hashlib
import json
import mmap
from pathlib import Path
import re
import runpy
import subprocess


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def image(path, tool):
    output = subprocess.run([tool, '/nologo', '/imports', path], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, check=True, timeout=20).stdout.decode('latin1')
    libraries = sorted(set(s.lower() for s in re.findall(r'(?im)^    (\S+\.dll)\s*$', output)
                           if not s.lower().startswith(('api-', 'ext-'))))
    calls = sorted(set(re.findall(
        r'(?im)^\s*(?:[\dA-F]{8,16}\s+)?[\dA-F]{1,8}\s+((?:CreateWindow|DialogBox|CreateDialog|RegisterClass|'
        r'TaskDialog|MessageBox|PropertySheet|GetOpenFileName|GetSaveFileName|ShellExecute|CreateProcess|'
        r'LoadLibrary|GetProcAddress|CoCreateInstance|RoActivateInstance|ExitWindowsEx|StartServiceCtrlDispatcher|'
        r'D2D1CreateFactory|DwmExtendFrameIntoClientArea|GetMessage|DispatchMessage|SetWindowLong|'
        r'WinExec|_CorExeMain|CreateCoreWebView|JNI_CreateJavaVM|Tk_Main|Py_Main)\w*)[ \t]*\r?$', output)))
    return dict(libraries=libraries, imports=calls)


def module_names(path):
    with path.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        # Match local DLL basenames only. Do not copy full string tables into the report.
        names = set()
        for enc in ('ascii', 'utf-16le'):
            suffix = '.dll'.encode(enc)
            for m in re.finditer(re.escape(suffix), data, re.I):
                start = max(0, m.start() - (160 if enc == 'utf-16le' else 80))
                s = data[start:m.end()].decode(enc, errors='ignore')
                name = re.search(r'(?i)[a-z0-9][a-z0-9._-]{1,70}\.dll$', s)
                if name:
                    names.add(name[0].lower())
        return names


def links(path, names):
    # A basename is only a lead. Do not treat a sibling's imports as live UI.
    dirs = [path.parent]
    dirs.extend(n for n in path.parent.iterdir() if re.fullmatch(r'\d+(?:\.\d+){1,4}', n.name)
                and not n.is_symlink() and not n.is_junction() and n.is_dir())
    names.add(path.with_suffix('.dll').name.lower())
    for folder in dirs:
        for name in sorted(names):
            if name.startswith(('api-ms-', 'ext-ms-')) or Path(name).name != name:
                continue
            f = folder / name
            if f.is_file() and not f.is_symlink():
                yield f


def main(folder, tool):
    read = lambda p: json.loads(p.read_bytes())
    data = read(folder / 'device-roles.json')
    cache = folder / 'owner-evidence.json'
    old = read(cache) if cache.exists() else {}
    images = old.get('images', {})
    companions = old.get('companions', {})
    header = runpy.run_path(str(Path(__file__).with_name('read-software-directories.py')))['image_header']
    records = []
    errors = []
    for item in data['records']:
        if not item.get('needsOwner') and item['kind'] not in ('other','console'):
            continue
        path = Path(item['path'])
        row = dict(path=str(path), sourceKind=item['kind'])
        records.append(row)
        try:
            key = digest(path)
            row['sha256'] = key
            if item.get('sha256', key) != key:
                raise ValueError('snapshot changed')
            if key not in images:
                with path.open('rb') as f:
                    metadata = header(f)
                info = dict(header=metadata)
                if item['kind'] != 'other':
                    info.update(image(path, tool))
                if item.get('needsOwner'):
                    info['moduleNames'] = sorted(module_names(path))
                images[key] = info
            info = images[key]
            if not item.get('needsOwner'):
                continue
            names = set(info['moduleNames'])
            row['links'] = {}
            for f in links(path, names):
                if f.parent == Path('C:/Windows/System32') or f.parent == Path('C:/Windows/SysWOW64'):
                    continue
                linked = digest(f)
                if linked not in companions:
                    companions[linked] = image(f, tool)
                row['links'][str(f)] = linked
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            errors.append([str(path), str(exc)])
    evidence = dict(capturedAt=data['capturedAt'], images=images, companions=companions,
                    records=records, errors=errors)
    cache.write_text(json.dumps(evidence, indent=2, ensure_ascii=False), encoding='utf8')
    print(len(records), len(images), len(companions), len(errors))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder', type=Path)
    cli.add_argument('dumpbin', type=Path)
    args = cli.parse_args()
    main(args.folder, args.dumpbin)
