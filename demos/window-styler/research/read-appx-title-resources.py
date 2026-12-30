"""Find installed XAML title candidates missed by the executable-directory scan.

Read local main-package manifests and embedded XBF metadata. The manifest gives
candidate entry points only. Do not activate an application or load its modules.
"""
import argparse
from collections import Counter
from datetime import datetime
import json
import mmap
import os
from pathlib import Path
import re
import runpy
import subprocess
import xml.etree.ElementTree as ET

reader = runpy.run_path(str(Path(__file__).with_name("read-xaml-titles.py")))
EXTRA = re.compile(r"[\w.]*?(?:TitleBar|CaptionButtons?|CaptionControls?|CaptionDrag|WindowControls?|WindowButtons?|DragRegion|DragRectangle|DragArea)[\w.]*", re.I)


def registrations():
    command = r"""
    $ErrorActionPreference = 'Stop'
    [Console]::OutputEncoding = [Text.Encoding]::UTF8
    Get-AppxPackage -PackageTypeFilter Main |
        Where-Object { !$_.IsFramework -and !$_.IsResourcePackage } |
        Sort-Object PackageFullName |
        Select-Object Name,PackageFullName,InstallLocation |
        ConvertTo-Json -AsArray -Compress
    """
    return json.loads(subprocess.check_output(["pwsh", "-NoProfile", "-NonInteractive", "-Command", command],
                                               timeout=90, encoding="utf8"))


def resources(root, errors):
    def failed(exc):
        errors.append([exc.filename, type(exc).__name__])

    for parent, dirs, names in os.walk(root, onerror=failed, followlinks=False):
        directory = Path(parent)
        dirs[:] = sorted(n for n in dirs if not (directory/n).is_symlink() and not (directory/n).is_junction())
        for name in sorted(names):
            file = directory / name
            if file.suffix.lower() in {".pri", ".xbf"} and not file.is_symlink() and file.is_file():
                yield file


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("inventory", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    previous = json.loads((args.inventory / "xaml-titles.json").read_text(encoding="utf-8-sig"))
    known = previous["templates"]
    packs = registrations()
    captured = datetime.now().astimezone().isoformat()
    shared = {Path(os.environ["WINDIR"]), Path(os.environ["ProgramFiles"]), Path(os.environ["ProgramFiles(x86)"])}
    shared.update(Path(os.environ["WINDIR"]) / d for d in ("System32", "SysWOW64", "SystemApps"))
    groups, errors, counts = {}, [], Counter()
    files, all_hashes = set(), set()
    for pkg in packs:
        location = pkg["InstallLocation"]
        if not location:
            errors.append([pkg["PackageFullName"], "no-location"])
            continue
        folder = Path(location)
        if (not folder.is_absolute() or folder.drive.startswith("\\\\") or folder == folder.parent or
                folder in shared or folder.is_symlink() or folder.is_junction()):
            errors.append([location, "shared-or-redirected-root"])
            continue
        try:
            manifest = ET.parse(folder / "AppxManifest.xml")
            if manifest.find("./{*}Identity").get("Name", "").casefold() != pkg["Name"].casefold():
                errors.append([location, "manifest-identity-mismatch"])
                continue
            pkg["entries"] = [dict(id=a.get("Id"), executable=a.get("Executable"), entryPoint=a.get("EntryPoint"))
                              for a in manifest.findall("./{*}Applications/{*}Application")]
            pkg["dependencies"] = sorted(d.get("Name", "") for d in
                                         manifest.findall("./{*}Dependencies/{*}PackageDependency"))
        except (OSError, ET.ParseError, AttributeError) as exc:
            errors.append([location, type(exc).__name__])
            continue
        for file in resources(folder, errors):
            if file in files:
                continue
            files.add(file)
            try:
                if not 0 < file.stat().st_size <= reader["MAX_FILE"]:
                    errors.append([str(file), "size"])
                    continue
                with file.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                    for marker in re.finditer(b"XBF\0", data):
                        status, digest, names = reader["read_table"](data, marker.start(), EXTRA)
                        counts[status] += 1
                        if digest is None:
                            errors.append([str(file), status, marker.start()])
                            continue
                        all_hashes.add(digest)
                        if not names:
                            continue
                        if digest not in groups:
                            groups[digest] = dict(identifiers=sorted(names), sources=[], verified=False,
                                hints=[name for name, pattern in reader["PATTERNS"].items() if pattern <= names])
                        origin = dict(file=str(file), package=pkg["PackageFullName"],
                                      entries=sorted({a["executable"] for a in pkg["entries"] if a["executable"]}))
                        if origin not in groups[digest]["sources"]:
                            groups[digest]["sources"].append(origin)
            except OSError as exc:
                errors.append([str(file), type(exc).__name__])
    pending = {k:v for k,v in groups.items() if k not in known}
    summary = dict(packages=len(packs), manifests=sum("entries" in p for p in packs), resources=len(files),
                   blocks=dict(counts), unique=len(all_hashes), candidates=len(groups), previouslyReviewed=len(groups)-len(pending),
                   newCandidates=len(pending), skipped=len(errors))
    args.output.mkdir(parents=True, exist_ok=False)
    for name, obj in [("packages", dict(inventoryTime=captured, packages=packs)),
                      ("xaml-titles", dict(inventoryTime=captured, previous=previous["inventoryTime"], summary=summary,
                                           templates=pending, reused={k:v for k,v in groups.items() if k in known},
                                           skipped=errors, note="Only title identifiers. No runtime ownership established."))]:
        (args.output / (name + ".json")).write_text(json.dumps(obj, indent=2, ensure_ascii=False)+"\n", encoding="utf8")
    print(summary)


if __name__ == "__main__":
    main()