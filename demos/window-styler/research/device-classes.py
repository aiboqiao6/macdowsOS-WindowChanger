"""Merge local evidence by path and group UI leads without launching programs."""
from collections import Counter
from pathlib import Path
import argparse
import hashlib
import json
import mmap
import re
import runpy

pe = runpy.run_path(str(Path(__file__).with_name("read-software-directories.py")))
signals = {
    "WinForms": "System.Windows.Forms", "WPF": "PresentationFramework",
    "Tk": "TkTopLevel|Tk_Main", "JVM": "JNI_CreateJavaVM|SunAwtFrame",
    "WinUI 3": "Microsoft.UI.Xaml", "Windows XAML": "Windows.UI.Xaml",
    "Qt Widgets": "QMainWindow|QWidget", "MFC": "CFrameWnd|CWinApp",
    "WebView2": "CreateCoreWebView2EnvironmentWithOptions", "VCL": "TCustomForm",
    "DuiLib": "CPaintManagerUI", "Tauri": "__TAURI_INTERNALS__",
    "Chromium": "Chrome_WidgetWin_", "CEF": "cef_initialize", "Flutter": "FlutterDesktop",
    "DirectUI": "DirectUIHWND", "NetUI": "NetUIHWND", "wxWidgets": "wxWindowClass|wxFrame@@",
    "Iced": "iced_winit|iced_tiny_skia", "MiaoUI Lite": "MiaoUI|MiaoUILite",
    "Inno": "Inno Setup Setup Data", "NSIS": "NullsoftInst", "Burn": "WixBundle",
    "AutoIt": "AutoIt3GUI", "AutoHotkey": "AutoHotkeyGUI", "GLFW": "GLFW30",
    "Win32 Dialog": "DialogBoxParamW|CreateDialogParamW|TaskDialogIndirect|PropertySheetW",
    "Win32 Frame": "CreateWindowExW|CreateWindowExA|RegisterClassExW"
}
markers = {term.encode(codec): key for key, words in signals.items()
           for term in words.split("|") for codec in ("ascii", "utf-16le")}
token = re.compile(b"|".join(map(re.escape, markers)))


def read(path):
    return json.loads(path.read_bytes())


def scan(folder, archive, portable):
    sources = read(folder / "frameworks.json")
    rows = {}

    def add(record, batch):
        path = Path(record["path"])
        row = rows.setdefault(path, dict(path=str(path), sources=[], hints=set(), classes=set()))
        row["sources"].append(batch)
        row["hints"].update(record.get("hints", []))
        row["hints"].update(record.get("families", []))
        row["hints"].update(record.get("runtimeHints", []))
        row["hints"].update(record.get("embeddedMarkers", {}))
        row["classes"].update(record.get("classes", []))
        row["classes"].update(w[1] for w in record.get("windows", []))
        if record.get("resource") == "native-caption-template":
            row["hints"].add("Win32 Dialog")
        if record.get("resource") == "streamed-form":
            row["hints"].add("VCL")

    for entry in sources["executables"]:
        add(entry, "current")
    for name in ("directory-title-evidence", "deeper-imports", "remaining-imports"):
        for entry in read(archive / (name + ".json"))["records"]:
            add(entry, name)
    if portable:
        for entry in read(portable)["records"]:
            add(entry, "portable")

    for path, row in rows.items():
        row["classes"] = sorted(row["classes"])
        hints = row["hints"]
        try:
            if not path.is_absolute() or path.drive.startswith("\\\\") or pe["excluded"](path.lstat(), path):
                raise ValueError("non-local or offline")
            with path.open("rb") as stream:
                image = pe["image_header"](stream)
                if not image or image["dll"] or not image["executable"]:
                    kind = "other"
                elif image["subsystem"] == 2:
                    kind = "gui"
                    if not hints or hints <= {"Win32 Dialog", "Windows App SDK", "Windows Composition"}:
                        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                            hints.update(markers[m.group()] for m in token.finditer(data))
                else:
                    kind = "console" if image["subsystem"] == 3 else "other"
        except (OSError, ValueError) as error:
            kind = "unavailable"
            row["reason"] = type(error).__name__
        row["kind"] = kind
        row["hints"] = sorted(hints)
        row["group"] = kind if kind != "gui" else (
            " + ".join(row["hints"]) or " / ".join(row["classes"]) or "unknown GUI")
    report = dict(capturedAt=sources["capturedAt"], records=list(rows.values()),
                  groups=Counter(r["group"] for r in rows.values()),
                  unresolved=sources["unresolved"], indirect=sources["indirectSources"],
                  note="Path-based hints, including archived observations. Only active layouts qualify for acceptance.")
    (folder / "device-classes.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf8")
    print(len(rows), Counter(r["kind"] for r in rows.values()), report["groups"]["unknown GUI"])


def merge_roles(folder, roles):
    """Import previous role assignments only for byte-identical local binaries."""
    report = read(folder / "device-classes.json")
    assignments = {}
    for file in sorted(roles.glob("*.json")):
        data = read(file)
        if not isinstance(data, dict):
            continue
        deferred = data.get("deferred", {})
        if isinstance(deferred, dict):
            for digest, item in deferred.items():
                if isinstance(item, dict) and item.get("role"):
                    assignments.setdefault(digest.lower(), set()).add(item["role"])
        for key in ("assigned", "evidence"):
            for item in data.get(key, []) or []:
                if not isinstance(item, dict) or not item.get("sha256"):
                    continue
                labels = item.get("roles") or [item.get("kind") or item.get("role") or file.stem]
                assignments.setdefault(item["sha256"].lower(), set()).update(
                    v for v in labels if isinstance(v, str))
    resources = runpy.run_path(str(Path(__file__).with_name("read-title-resources.py")))["reader"]()
    fallback = {
        "packaged XAML": ("*.xbf", "*/App.xbf", "Microsoft.UI.Xaml.dll"),
        "managed host": ("*.runtimeconfig.json", "hostfxr.dll"),
        "web renderer": ("libcef.dll", "chrome_100_percent.pak", "resources/app.asar"),
        "skin resources": ("*.skin", "skin.zip", "duilib.dll"),
    }
    signatures = {
        "managed entry": b"_CorExeMain", "Shell dispatch": b"ShellExecute",
        "process launcher": b"CreateProcess", "COM activation": b"CoCreateInstance",
        "service entry": b"StartServiceCtrlDispatcher", "message box": b"MessageBox",
        "module host": b"LoadLibrary", "Java VM": b"jvm.dll", "Tk script": b"wish.exe",
        "XAML resources": b".xbf", "Windows Installer": b"MsiInstallProduct",
        "dynamic symbols": b"GetProcAddress",
    }
    for row in report["records"]:
        if row["kind"] != "gui":
            continue
        try:
            with Path(row["path"]).open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
        except OSError:
            continue
        row["sha256"] = digest
        row["roles"] = sorted(assignments.get(digest, []))
        if row["group"] == "unknown GUI" and row["roles"]:
            row["group"] = " / ".join(row["roles"])
        if row["group"] == "unknown GUI":
            path = Path(row["path"])
            row["resources"] = resources(path)
            templates = row["resources"].get("templates", {})
            leads = []
            if any(k.startswith("system-caption") for k in templates):
                leads.append("Win32 Dialog")
            if "streamed-form" in templates:
                leads.append("VCL")
            if not path.is_relative_to(Path("C:/Windows")):
                leads.extend(k for k, patterns in fallback.items()
                             if any(next(path.parent.glob(pattern), None) for pattern in patterns))
            with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                row["entrySignals"] = [k for k, v in signatures.items() if data.find(v) >= 0]
            row["group"] = " / ".join(leads or row["entrySignals"][:1]) or "opaque entry"
            row["needsOwner"] = True
    report["groups"] = Counter(r["group"] for r in report["records"])
    (folder / "device-roles.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf8")
    print("Secondary leads:", Counter(r["group"] for r in report["records"] if r.get("needsOwner")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--portable", type=Path)
    parser.add_argument("--roles", type=Path)
    parser.add_argument("--reuse-scan", action="store_true")
    args = parser.parse_args()
    if not args.reuse_scan:
        scan(args.folder, args.archive, args.portable)
    if args.roles:
        merge_roles(args.folder, args.roles)
