"""Read installed Windows control-panel dialog resources as data, never launching the applets."""
import argparse
import hashlib
import json
import os
from collections import Counter
from pathlib import Path
import runpy

dialogs = runpy.run_path(str(Path(__file__).with_name("read-dialog-layouts.py")))
resources = dialogs["resources"]


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def layout(data):
    controls = []
    view = dialogs["describe"](data, controls=controls)
    # Only the caption-bearing option templates need sibling multiplicities
    # and button roles. Keep anonymous class/style pairs for offline replay.
    if view['frame'] == 'system-caption+min+max':
        view['panelControls'] = sorted((name, flags) for _, name, flags in controls)
    _, style, ex, _, menu = resources["dialog_header"](data, len(data))
    # Record presence only. Do not retain identifiers, captions or placement.
    return dict(view, style=style, exStyle=ex, menu=data[menu:menu+2] != bytes(2))


def key(view):
    style, ex = view["style"], view["exStyle"]
    return (view["frame"], view["host"], view["menu"], style & 0xc0cf0480,
            ex & 0x08480781, tuple(sorted(view["children"])), bool(view["ownerDrawButtons"]),
            tuple((name, flags & 15 if name == "button" else 0)
                  for name, flags in view.get('panelControls', ())))


def command_samples(source, output):
    # The manifest gives content digests and local PE paths, never runtime selectors.
    templates = json.loads(source.read_bytes())
    layouts = {}

    def visit(path, data):
        sha = hashlib.sha256(data).hexdigest()
        if sha not in templates:
            return
        controls = []
        dialogs["describe"](data, controls=controls)
        _, style, ex, _, _ = resources["dialog_header"](data, len(data))
        layouts[sha] = dict(style=style & ~0x3d000004, exStyle=ex,
                            panelControls=[(name, flags) for _, name, flags in controls])

    read = resources["reader"](on_dialog=visit)
    for file in sorted(set(templates.values())):
        read(Path(file))
    if layouts.keys() != templates.keys():
        raise ValueError("Installed template digests changed. Refresh the inventory first.")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(dict(layouts=layouts), indent=2), encoding="utf8")


def scan(source, output):
    known = {Path(p["path"]) for p in json.loads(source.read_bytes())["paths"]}
    windows = Path(os.environ["SystemRoot"])
    if not windows.is_absolute() or windows.drive.startswith("\\\\") or windows.is_symlink():
        raise ValueError("Expected local Windows directory")
    files, layouts, groups = [], {}, {}
    counts = Counter()

    def visit(path, data):
        sha = hashlib.sha256(data).hexdigest()
        if sha not in layouts:
            layouts[sha] = layout(data)
        item = layouts[sha]
        counts[item["frame"]] += 1
        sign = key(item)
        if sign not in groups:
            groups[sign] = dict(sample=sha, files=set(), instances=0)
        group = groups[sign]
        group["files"].add(str(path.relative_to(windows)))
        group["instances"] += 1

    read = resources["reader"](on_dialog=visit)
    for arch in ("System32", "SysWOW64"):
        for file in sorted((windows / arch).glob("*.cpl")):
            if file.is_symlink() or file in known or not file.is_file():
                continue
            info = read(file)
            files.append(dict(path=str(file.relative_to(windows)), sha256=digest(file), **info))
    for group in groups.values():
        group["files"] = sorted(group["files"])
    report = dict(snapshot=source.name, files=files, layouts=layouts, groups=list(groups.values()),
                  counts=dict(counts), warnings=sum(len(f.get("warnings", []))+int("error" in f) for f in files))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report,indent=2,ensure_ascii=False), encoding="utf8")
    print(len(files), "modules",len(layouts),"unique templates",len(groups),"groups",counts,"warnings",report["warnings"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--command-sheets", action="store_true",
                        help="Extract the anonymous samples from the command-list-frames manifest")
    args = parser.parse_args()
    (command_samples if args.command_sheets else scan)(args.source, args.output)
