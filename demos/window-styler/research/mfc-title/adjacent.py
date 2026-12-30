"""Find MFC pane and Ribbon consumers beside the inventoried MFC hosts and runtimes."""
from pathlib import Path
import json
import mmap
import re
import runpy
import sys

here = Path(__file__).resolve().parent
api = runpy.run_path(str(here / "direct-imports.py"))
kit, inventory = api["kit"], api["inventory"]
image = runpy.run_path(str(here.parent / "read-runtime-roles.py"))["image"]


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def folders():
    paths = {Path(r["path"]).parent for rows in read(kit / "direct-imports.json").values() for r in rows}
    for name in ("review-groups", "directory-supplement/review-groups"):
        for row in read(inventory / (name + ".json"))["records"]:
            if any(i["library"].lower() == "mfc140u.dll" for i in row.get("imports", [])):
                paths.add(Path(row["path"]).parent)
    for name in ("deeper-frameworks", "remaining-frameworks"):
        for row in read(inventory / (name + ".json"))["records"]:
            if any(Path(p).name.lower() == "mfc140u.dll" for p in row["runtimes"].get("MFC", [])):
                paths.add(Path(row["directory"]))
    return sorted(paths)


def inspect(path, libraries):
    if not image(path):
        return
    with path.open("rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        if data[:2] != b"MZ":
            return
        raw = data[:].lower()
        if not any(token in raw for token in (b"mfc140u.dll", b".?avcbcgp", b".?avcdockablepane@",
                                              b".?avcmfc", b".?avcpaneframewnd@")):
            return
        machine = int.from_bytes(data[60:64], "little") + 4
        arch = {b"\x64\x86": "x64", b"\x4c\x01": "x86"}[data[machine:machine + 2]]
        classes = sorted(set(s.decode() for s in re.findall(rb"\.\?AV(\w+)@@", data)
                             if re.search(rb"DockablePane|PaneFrameWnd|RibbonBar|CaptionButton|^CBCGP", s)))
    record = api["imports"](path, libraries[arch])
    record.update(arch=arch, typeHints=classes)
    return record


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Pass the path to the MSVC dumpbin executable")
    libs = {a: dict(re.findall(r"^\s+(\d+)\s+(\?\S+)", api["dump"]("/all", kit / "sdk/lib" / a / "mfc140u.lib"),
                               re.MULTILINE)) for a in ("x64", "x86")}
    results = []
    skipped = {}
    scanned = {}
    for folder in folders():
        files = sorted(p for p in folder.iterdir() if p.suffix.lower() in (".dll", ".ocx", ".cpl")
                       and not p.name.lower().startswith("mfc140"))
        scanned[str(folder)] = len(files)
        for path in files:
            try:
                item = inspect(path, libs)
            except (OSError, ValueError) as error:
                skipped[str(path)] = str(error)
                continue
            if item:
                results.append(item)
    report = dict(directories=scanned, files=sum(scanned.values()) - len(skipped), skipped=skipped, records=results,
                  scope="Adjacent modules only. Imports and type names do not establish live window roles.")
    (kit / "adjacent.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(report["files"], [(Path(r["path"]).name, r["classes"]) for r in results])
