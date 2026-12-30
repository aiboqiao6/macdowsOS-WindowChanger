"""Group installation evidence without launching applications or claiming layout support."""
import argparse
import ctypes
import uuid
import hashlib
import json
import mmap
import os
import re
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from functools import lru_cache
from pathlib import Path


def read(file):
    return json.loads(file.read_text(encoding="utf-8-sig"))


@lru_cache(None)
def known_folder(guid):
    """Decode shell Start-menu folder aliases without invoking a shortcut."""
    if os.name != "nt":
        return None
    value = ctypes.c_wchar_p()
    key = ctypes.create_string_buffer(uuid.UUID(guid).bytes_le)
    # KF_FLAG_DONT_VERIFY avoids waking a mapped drive or creating a folder.
    try:
        if ctypes.windll.shell32.SHGetKnownFolderPath(key, 0x4000, None, ctypes.byref(value)) == 0:
            return value.value
    finally:
        if value:
            ctypes.windll.ole32.CoTaskMemFree(value)


def executable(raw):
    path = os.path.expandvars(re.sub(r",\s*-?\d+$", "", raw or "").strip('"'))
    if not path.lower().endswith(".exe"):
        return None
    parts = Path(path).parts
    if parts and re.fullmatch(r"\{[0-9a-fA-F-]{36}\}", parts[0]):
        base = known_folder(parts[0])
        if base:
            path = Path(base).joinpath(*parts[1:])
    return Path(path) if Path(path).is_absolute() else None


@lru_cache(None)
def hints(directory):
    # Shared Windows directories contain unrelated runtimes.
    if directory.is_relative_to(Path(os.environ["WINDIR"])) and "SystemApps" not in directory.parts:
        return []
    markers = {
        "Flutter": ["flutter_windows.dll", "data/flutter_assets/AssetManifest.bin"],
        "JVM": ["server/jvm.dll"],
        "Qt Widgets": ["Qt?Widgets.dll"],
        "Qt Quick": ["Qt?Quick.dll"],
        "WPF": ["PresentationFramework.dll"],
        "Avalonia": ["Avalonia.Controls.dll", "assemblies/Avalonia.Controls.dll", "modules/*/Avalonia.Controls.dll"],
        "Microsoft.UI.Xaml": ["Microsoft.UI.Xaml.dll"],
        "XAML Islands": ["Microsoft.Toolkit.Win32.UI.XamlHost.dll"],
        "WebView2": ["WebView2Loader.dll", "Microsoft.Web.WebView2.Core.dll"],
        "Chromium": ["chrome_100_percent.pak", "chrome.dll", "msedge.dll", "*/chrome.dll", "*/msedge.dll"],
        "Electron": ["resources/app.asar", "resources/app/package.json", "resources/electron.asar", "versions/*/resources/app.asar"],
        "PlatformUI Shell": ["Microsoft.VisualStudio.Shell.UI.Internal.dll", "PrivateAssemblies/Microsoft.VisualStudio.Shell.UI.Internal.dll"],
        "Compiled XAML": ["App.xbf", "Views/*.xbf", "Pages/*.xbf"],
        "CEF": ["libcef.dll"],
        "NetUI": ["netui*.dll"],
    }
    try:
        # A launcher may live one level above a versioned runtime. Only
        # inspect numeric version folders, never unrelated sibling applications.
        roots = [directory]
        for base in (directory, directory / "versions"):
            if base.is_dir():
                roots.extend(child for child in base.glob("[0-9]*")
                             if re.fullmatch(r"\d+(?:\.\d+){1,4}(?:[-_][\w.-]+)?", child.name)
                             and child.is_dir() and not child.is_symlink() and not child.is_junction())
        return [family for family, patterns in markers.items()
                if any(next(root.glob(glob), None) for root in roots for glob in patterns)]
    except OSError:
        return []


def embedded_ui_markers(path):
    """Static linkage and WinRT activation can leave no UI DLL import.
    Keep these string matches separate from recorded classes and PE imports.
    """
    if not path.is_file():
        return {}
    markers = {
        "Windows XAML": ("Windows.UI.Xaml.",),
        "Microsoft.UI.Xaml": ("Microsoft.UI.Xaml.",),
        "Windows Composition": ("Windows.UI.Core.CoreWindow", "Windows.UI.Composition."),
        "Tauri": ("__TAURI_INTERNALS__", "tauri://"),
        "WebView2": ("WebView2Loader.dll",),
        "DuiLib": ("DuiLib",),
        "VCL": ("TApplication", "TForm", "Vcl.Forms"),
        "Delphi forms": ("TApplication", "TForm", "TMainForm"),
    }
    try:
        with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            @lru_cache(None)
            def present(value):
                return any(data.find(value.encode(codec)) >= 0 for codec in ("ascii", "utf-16-le"))
            return {family: terms for family, terms in markers.items()
                    if all(present(value) for value in terms)}
    except (OSError, ValueError):
        return {}


def class_name(raw):
    raw = re.sub(r"^HwndWrapper\[.*\]$", "HwndWrapper", raw)
    if raw.startswith("WindowsForms10.Window."):
        return "WindowsForms10.Window"
    return re.sub(r"^Avalonia-[0-9a-fA-F-]{36}$", "Avalonia", raw)


def historical_classes(rows, evidence, register):
    """Only carry over observed class names from byte-identical executables."""
    matched, changed, missing = defaultdict(list), [], []
    for path in evidence:
        for app in read(path).get("applications", []):
            file = executable(app.get("executable"))
            log = path.parent / app["log"]
            if not file or not file.is_file() or not log.is_file():
                missing.append(app["name"])
                continue
            with file.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            if digest != app.get("executableSha256"):
                changed.append(app["name"])
                continue
            raw = log.read_bytes()
            text = raw.decode("utf-16" if raw.startswith(b"\xff\xfe") else "utf-8-sig", errors="replace")
            names = sorted({class_name(m) for m in re.findall(
                r"(?m)^ +class=(.+?) pid=\d+ elapsed=\d+ms eligible=1\b", text)})
            key = register(str(file), "matched-history", app["name"])
            if key:
                row = rows[key]
                row["historicalClasses"] = sorted(set(row.get("historicalClasses", [])) | set(names))
            for name in names or ["no-eligible-window"]:
                if str(file) not in matched[name]:
                    matched[name].append(str(file))
    return dict(classes=matched, changed=changed, unavailable=missing)


@lru_cache(None)
def document_handler(extension):
    # Ask the local shell which host opens this type, without opening the file.
    if os.name != "nt" or extension not in (".msc", ".chm", ".html", ".txt", ".ini"):
        return None
    size = ctypes.c_ulong(32768)
    buffer = ctypes.create_unicode_buffer(size.value)
    query = ctypes.windll.shlwapi.AssocQueryStringW
    if query(0, 2, extension, "open", buffer, ctypes.byref(size)) != 0:
        return None
    return executable(buffer.value)


def collect(folder, history):
    software = read(folder / "software.json")
    windows = read(folder / "windows.json")["windows"]
    rows = {}
    unresolved = []
    app_ids = {}
    target_file = folder / "start-targets.json"
    targets = read(target_file) if target_file.is_file() else {}
    shell_targets = {entry["appId"].casefold(): entry["target"] for entry in targets.get("targets", [])}
    link_metadata = defaultdict(list)
    for item in targets.get("shortcuts", []):
        link_metadata[item["name"]].append(item)
    indirect = defaultdict(list)
    names = defaultdict(set)

    def register(raw, source, name):
        path = executable(raw)
        if not path and source in ("start", "shortcut") and raw:
            if raw.lower().startswith(("https://", "http://")):
                indirect["web-link"].append([source, name])
                return None
            suffix = Path(raw).suffix.casefold()
            path = document_handler(suffix)
            if path:
                indirect["associated-document"].append([source, name, suffix, str(path)])
            elif suffix == ".url" or raw.startswith("::"):
                indirect["web-link" if suffix == ".url" else "shell-namespace"].append([source, name])
                return None
        if not path:
            unresolved.append([source, name])
            return None
        key = str(path).casefold()
        if key not in rows:
            rows[key] = dict(path=str(path), sources=[], windows=[], runtimeHints=hints(path.parent),
                             exists=path.is_file(), layoutVerified=False)
        rows[key]["sources"].append([source, name])
        return key

    for pkg in software["packages"]:
        location = Path(pkg["InstallLocation"] or "")
        try:
            if not location.is_absolute():
                raise ValueError()
            manifest = ET.parse(location / "AppxManifest.xml")
            apps = manifest.findall("./{*}Applications/{*}Application")
        except (OSError, ET.ParseError, ValueError):
            unresolved.append(["manifest-unavailable", pkg["Name"]])
            continue
        if not apps:
            unresolved.append(["no-manifest-application", pkg["Name"]])
        dependencies = [dep.get("Name", "") for dep in
                        manifest.findall("./{*}Dependencies/{*}PackageDependency")]
        for app in apps:
            name = pkg["Name"] + "!" + app.get("Id", "")
            if not app.get("Executable"):
                visual = app.find("./{*}VisualElements")
                if visual is not None and visual.get("AppListEntry") == "none":
                    indirect["hidden-package-without-executable"].append(["package", name])
                    continue
            key = register(str(location / app.get("Executable", "")), "package", name)
            if key:
                row = rows[key]
                runtime = next((v for k, v in app.attrib.items() if k.split("}")[-1] == "RuntimeBehavior"), "")
                metadata = dict(entryPoint=app.get("EntryPoint", ""), runtimeBehavior=runtime)
                if metadata not in row.setdefault("packageEntries", []):
                    row["packageEntries"].append(metadata)
                row["frameworkDependencies"] = sorted(set(row.get("frameworkDependencies", [])) |
                    {dep for dep in dependencies if dep.startswith(("Microsoft.WindowsAppRuntime.", "Microsoft.UI.Xaml."))})
                family = pkg["Name"] + "_" + pkg["PackageFullName"].split("_")[-1]
                app_ids[family + "!" + app.get("Id", "")] = key
    for entry in software["shortcuts"]:
        raw = entry["target"]
        # Desktop package links can carry a shell AppsFolder ID with no file target.
        if not raw and entry.get("shellTarget"):
            app_id = entry["shellTarget"].replace("/", "\\").rsplit("\\", 1)[-1]
            key = app_ids.get(app_id)
            if key:
                rows[key]["sources"].append(["shortcut", entry["name"]])
                names[entry["name"]].add(key)
                continue
        links = link_metadata.get(entry["name"], [])
        if (not raw or raw.lower().endswith(".ico")) and len(links) == 1:
            link = links[0]
            if executable(link["componentPath"]):
                raw = link["componentPath"]
            elif link["appId"] in ("Microsoft.Windows.Explorer", "Microsoft.Windows.ControlPanel",
                                   "Microsoft.Windows.Shell.RunDialog"):
                indirect["shell-command"].append(["shortcut", entry["name"], link["appId"]])
                continue
        key = register(raw, "shortcut", entry["name"])
        if key:
            names[entry["name"]].add(key)
    for entry in software["startEntries"]:
        name, app_id = entry["Name"], entry["AppID"]
        # Prefer a concrete known-folder path over a potentially ambiguous display name.
        explicit = executable(app_id)
        if explicit:
            register(str(explicit), "start", name)
            continue
        key = app_ids.get(app_id)
        target = shell_targets.get(app_id.casefold())
        if not key and target:
            register(target, "start", name)
            continue
        if not key and len(names[name]) == 1:
            key = next(iter(names[name]))
        if key:
            rows[key]["sources"].append(["start", name])
        else:
            register(app_id, "start", name)
    for entry in software["installed"]:
        name = entry["DisplayName"]
        location = Path(entry.get("InstallLocation") or "")
        if not executable(entry["DisplayIcon"]) and location.is_absolute() and location.is_dir() and location.parent != location:
            # Include SDK GUI tools (such as JConsole) without starting them.
            # Directory members are candidates, not confirmed application entry points.
            candidates = [file for base in (location, location / "bin")
                          for file in base.glob("*.exe") if file.is_file()]
            if candidates:
                for file in candidates:
                    register(str(file), "registration-directory", name)
                continue
        register(entry["DisplayIcon"], "registration-icon", name)
    for window in windows:
        key = register(window["process"], "live", window["frameworkId"])
        if key:
            cls = class_name(window["class"])
            role = "owned" if int(window["owner"] or "0", 0) else "root"
            signature = [window["frameworkId"], cls, role, window["architecture"]]
            if signature not in rows[key]["windows"]:
                rows[key]["windows"].append(signature)
    previous = historical_classes(rows, history, register)
    families = defaultdict(list)
    observed = defaultdict(list)
    for row in rows.values():
        if not row["runtimeHints"]:
            row["embeddedMarkers"] = embedded_ui_markers(Path(row["path"]))
        for framework in row["runtimeHints"] or ["unknown"]:
            families[framework].append(row["path"])
        for signature in row["windows"]:
            observed[" / ".join(signature)].append(row["path"])
    result = dict(capturedAt=software["capturedAt"], observed=observed, historical=previous, runtimeCandidates=families,
                  executables=list(rows.values()), unresolved=unresolved, indirectSources=indirect,
                  notes="Runtime files and classes are hints only. Unknown targets and unobserved roles remain open.")
    (folder / "frameworks.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    print(len(rows), "unique executable paths,", len(windows), "windows,", len(observed), "class/role groups")
    print({key: len(values) for key, values in families.items()})
    print("Indirect sources:", {key: len(value) for key, value in indirect.items()})
    print("Unresolved sources:", dict(Counter(r[0] for r in unresolved)))


def registration_delta(folder):
    """Only inspect additional paths. Keep the original window snapshot intact."""
    baseline = read(folder / "frameworks.json")
    registered = read(folder / "registered-targets.json")
    if registered["capturedAt"] != baseline["capturedAt"]:
        raise ValueError("Mismatched inventory timestamps")
    existing = {row["path"].casefold() for row in baseline["executables"]}
    extra = {}
    overlaps = defaultdict(list)
    errors = []
    for product in registered["records"]:
        for raw in product["files"]:
            file = executable(raw)
            if not file or file.drive.startswith("\\\\") or not file.is_file() or any(
                    part.is_symlink() or part.is_junction() for part in (file, *file.parents)):
                errors.append(raw)
                continue
            key = str(file).casefold()
            link = [product["source"], product["name"]]
            if key in existing:
                overlaps[str(file)].append(link)
                continue
            if key not in extra:
                ui = hints(file.parent)
                extra[key] = dict(path=str(file), sources=[], windows=[], runtimeHints=ui, exists=True,
                                  embeddedMarkers={} if ui else embedded_ui_markers(file), layoutVerified=False)
            extra[key]["sources"].append(link)
    output = folder / "registration-supplement"
    output.mkdir(exist_ok=True)
    report = dict(capturedAt=baseline["capturedAt"], checkedAt=registered["checkedAt"],
                  originalPaths=len(existing), combinedPaths=len(existing) + len(extra),
                  executables=list(extra.values()), alreadyInventoried=overlaps, missing=errors,
                  notes="Path-level supplement. Additional files may be tools, services, or aliases.")
    (output/"frameworks.json").write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    print(len(extra), "additional paths,", len(overlaps), "overlaps,", len(errors), "unavailable")


def extension_delta(folder):
    """Collect explicit packaged activation targets without resolving or invoking aliases."""
    import datetime
    import runpy
    local = runpy.run_path(str(Path(__file__).with_name("read-unclassified-titles.py")))["local"]
    software = read(folder / "software.json")
    base = read(folder / "expanded-title-evidence.json")
    stamp = base["capturedAt"]
    if stamp != software["capturedAt"]:
        raise ValueError("Mismatched inventory timestamps")
    existing = {Path(r["path"]) for r in base["records"]}
    if len(existing) != base["summary"]["paths"]:
        raise ValueError("Duplicate paths in base inventory")
    found, declarations, skipped = {}, [], []
    manifests = 0
    for pkg in software["packages"]:
        home = Path(pkg["InstallLocation"] or "")
        manifest = home / "AppxManifest.xml"
        if not local(manifest):
            skipped.append([pkg["Name"], "missing-or-nonlocal-location"])
            continue
        try:
            root = ET.parse(manifest).getroot()
            identity = root.find("./{*}Identity")
            if identity is None or identity.get("Name") != pkg["Name"]:
                raise ValueError("Mismatched package identity")
        except (OSError, ValueError, ET.ParseError) as error:
            skipped.append([pkg["Name"], type(error).__name__])
            continue
        manifests += 1
        # ExecutionAlias.Alias is the command, not its executable. Ignore
        # build metadata, icon sources, firewall permissions and arguments.
        for extension in root.iterfind(".//{*}Extensions/{*}Extension"):
            category = extension.get("Category", "")
            for node in extension.iter():
                kind = node.tag.split("}")[-1]
                raw = node.get("Executable", "")
                if kind not in ("Extension", "ExeServer", "ApplicationProperties") or not raw:
                    continue
                origin = dict(package=pkg["Name"], category=category, element=kind, executable=raw)
                declarations.append(origin)
                rel = Path(raw)
                if (rel.anchor or ".." in rel.parts or ":" in raw or "%" in raw or
                        rel.suffix.casefold() != ".exe" or not local(home / rel)):
                    origin["status"] = "unresolved"
                    continue
                path = home / rel
                origin["path"] = str(path)
                if path in existing:
                    origin["status"] = "already-in-inventory"
                    continue
                if not path.is_file():
                    origin["status"] = "no-local-file"
                    continue
                origin["status"] = "additional"
                if path not in found:
                    found[path] = dict(path=str(path), sources=[], windows=[], exists=True,
                                       runtimeHints=hints(path.parent), embeddedMarkers=embedded_ui_markers(path),
                                       packageEntries=[], layoutVerified=False)
                entry = found[path]
                source = ["package-extension", pkg["Name"], category, kind]
                if source not in entry["sources"]:
                    entry["sources"].append(source)
                properties = {k.split("}")[-1]: v for k, v in node.attrib.items()}
                metadata = dict(entryPoint=properties.get("EntryPoint", ""),
                                runtimeBehavior=properties.get("RuntimeBehavior", ""), category=category)
                if metadata not in entry["packageEntries"]:
                    entry["packageEntries"].append(metadata)
    output = folder / "extension-supplement"
    output.mkdir(exist_ok=True)
    data = dict(capturedAt=stamp, checkedAt=datetime.datetime.now().astimezone().isoformat(),
                originalPaths=len(existing), combinedPaths=len(existing)+len(found),
                packages=len(software["packages"]), manifests=manifests, skipped=skipped,
                declarationCounts=Counter(r["status"] for r in declarations), declarations=declarations,
                executables=list(found.values()),
                notes="Only existing additional files are merged. Activation roles are not window or layout evidence.")
    (output / "frameworks.json").write_text(json.dumps(data, ensure_ascii=False, indent=2)+"\n", encoding="utf8")
    print(manifests, "manifests,", len(found), "additional paths,", data["declarationCounts"])


def shortcut_delta(folder):
    """Resolve single executable arguments without running a shortcut or a shell."""
    import datetime
    software = read(folder / "software.json")
    base = read(folder / "frameworks.json")
    registered = read(folder / "registration-supplement" / "frameworks.json")
    stamp = base["capturedAt"]
    if stamp != registered["capturedAt"] or stamp != software["capturedAt"]:
        raise ValueError("Mismatched inventory timestamps")
    existing = {Path(r["path"]) for batch in [base, registered] for r in batch["executables"]}
    found = {}
    sources = []
    for shortcut in software["shortcuts"]:
        raw = (shortcut.get("arguments") or "").strip()
        match = re.fullmatch(r'"([^"]+\.exe)"|([^"\s]+\.exe)', raw, re.I)
        if not match:
            continue
        arg = executable(match[1] or match[2])
        launcher = executable(shortcut.get("target"))
        if not arg or not launcher or arg.drive.startswith("\\\\") or launcher not in existing or ".." in arg.parts:
            continue
        target = arg
        if not arg.is_file() and launcher.name.casefold() == "appvlp.exe":
            for key, sub in (("ProgramFiles(x86)", "ProgramFilesX86"), ("ProgramW6432", "ProgramFilesX64")):
                base_dir = Path(os.environ[key]) if key in os.environ else None
                if base_dir and arg.is_relative_to(base_dir):
                    target = launcher.parent.parent / "vfs" / sub / arg.relative_to(base_dir)
                    break
        if not target.is_file() or any(p.is_symlink() or p.is_junction() for p in (target, *target.parents)):
            continue
        sources.append(dict(launcher=str(launcher), argument=str(arg), file=str(target)))
        for file in sorted(target.parent.glob("*.exe")):
            if file in existing or file.is_symlink() or not file.is_file():
                continue
            if file not in found:
                ui = hints(file.parent)
                found[file] = dict(path=str(file), sources=[], windows=[], runtimeHints=ui, exists=True,
                                   embeddedMarkers={} if ui else embedded_ui_markers(file), layoutVerified=False)
            role = "shortcut-argument" if file == target else "companion-in-argument-directory"
            found[file]["sources"].append([role, shortcut["name"]])
    output = folder / "shortcut-supplement"
    output.mkdir(exist_ok=True)
    data = dict(capturedAt=stamp, checkedAt=datetime.datetime.now().astimezone().isoformat(),
                originalPaths=len(existing), combinedPaths=len(existing)+len(found),
                executables=list(found.values()), links=sources,
                notes="Mapped file candidates, not proof of window ownership. No commands executed.")
    (output / "frameworks.json").write_text(json.dumps(data, ensure_ascii=False, indent=2)+"\n", encoding="utf8")
    print(len(sources), "shortcut argument targets,", len(found), "additional paths")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--history", type=Path, nargs="*", default=[])
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--registration-supplement", action="store_true")
    group.add_argument("--shortcut-supplement", action="store_true")
    group.add_argument("--extension-supplement", action="store_true")
    args = parser.parse_args()
    if args.extension_supplement:
        extension_delta(args.folder)
    elif args.shortcut_supplement:
        shortcut_delta(args.folder)
    elif args.registration_supplement:
        registration_delta(args.folder)
    else:
        collect(args.folder, args.history)
