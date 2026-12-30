"""Read title-specific identifiers from local compiled XAML, with no app launch.

Inspect only bounded XBF 2.1 metadata string tables. Deduplicate identical
payloads shipped as files and inside one or more resource indexes. A control
template in a resource dictionary is not evidence of a loaded control.
"""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import mmap
import os
import re
import struct

MAX_FILE = 96 << 20
HEADER = struct.Struct("<IIII6Q")
WORD = struct.Struct("<I")
HINTS = {"Windows App SDK", "Compiled XAML", "Windows XAML", "XAML Islands",
         "Microsoft.UI.Xaml", "WinUI 3", "Windows Composition"}
PATTERNS = {
    "fullscreen-controls": {"PartFullscreenSystemButtonsStackPanel", "PartMinimizeWindowButton",
                            "PartExitFullScreenButton", "PartCloseWindowButton"},
    "window-caption-group": {"PART_CaptionDrag", "PART_WindowControls"},
    "extended-grid-candidate": {"AppTitleBar", "AppTitleBarText"},
    "title-control-default-style": {"PART_LayoutRoot", "PART_BackButton", "PART_LeftHeaderPresenter"},
    "title-template-selector": {"RootTitleBar", "TitleBarTemplateSelector"},
    "tab-strip-header": {"TabStripHeader"},
    "named-title": {"AppTitleBar"},
    "caption-glyphs": {"MinimizeGlyph", "MaximizeGlyph", "CloseGlyph"},
    "title-style": {"DefaultTitleBarStyle"},
    "caption-button-style": {"CaptionButtonStyle"},
    "title-and-back": {"TitleBar", "IsBackButtonVisible"},
    "drag-region": {"TitleBarDragRegion"},
    "title-grid": {"TitleBarGrid"},
    "custom-caption-group": {"MinimizeButton", "MaximizeButton", "CloseButton"},
}
IDENTIFIERS = set().union(*PATTERNS.values()) | {
    "TitleBar", "LeftHeader", "RightHeader", "PART_PaneToggleButton", "PART_RightHeaderPresenter",
    "PART_TitleBar", "CaptionButtons", "TitleBarControl", "TitlebarControl", "PaneToggleButton",
    "TitleBarContent", "TitleBarRoot", "CustomTitleBar", "AppTitle", "DragRegion", "TitleBarPanel",
    "TitleBar_SearchBox", "PartTitleBarPresenter", "TabStripFooter", "RestoreButton", "ExitFullScreenButton",
    "LeftHeaderPresenter", "RightHeaderPresenter", "IsTitleBarAutoPaddingEnabled",
}


def read_table(data, pos, extra_identifier=None):
    if pos + 12 + 120 > len(data):
        return "incomplete", None, None
    meta, nodes, major, minor, *offsets = HEADER.unpack_from(data, pos + 4)
    base = pos + 12
    end = base + meta + nodes
    if (major, minor) != (2, 1):
        return "other-version", None, None
    if not (120 <= offsets[0] < offsets[1] <= meta and end <= len(data) and
            offsets == sorted(offsets) and offsets[-1] <= meta):
        return "invalid-header", None, None
    cursor, limit = base + offsets[0], base + offsets[1]
    if cursor + 4 > limit:
        return "truncated-table", None, None
    count = WORD.unpack_from(data, cursor)[0]
    cursor += 4
    if count > min(150000, (limit - cursor) // 6):
        return "unreadable-table", None, None
    found = set()
    for _ in range(count):
        if cursor + 4 > limit:
            return "truncated-length", None, None
        size = WORD.unpack_from(data, cursor)[0] * 2
        cursor += 4
        after = cursor + size
        if after + 2 > limit or data[after:after + 2] != b"\0\0":
            return "invalid-string", None, None
        if 0 < size <= 110:
            name = data[cursor:after].decode("utf-16-le", errors="replace")
            if name in IDENTIFIERS or (extra_identifier and extra_identifier.fullmatch(name)):
                found.add(name)
        cursor = after + 2
    if cursor != limit:
        return "unknown-layout", None, None
    return "read", sha256(memoryview(data)[pos:end]).hexdigest(), found


def resources(directory):
    if not directory.is_dir() or directory.is_symlink() or directory.is_junction():
        return
    if directory in {Path(os.environ["WINDIR"]), Path(os.environ["WINDIR"]) / "System32",
                     Path(os.environ["WINDIR"]) / "SysWOW64"}:
        return
    roots = [directory]
    for child in directory.glob("[0-9]*"):
        if re.fullmatch(r"\d+(?:\.\d+){1,4}", child.name) and child.is_dir() and not (
                child.is_symlink() or child.is_junction()):
            roots.append(child)
    for root in roots:
        for ext in ("*.pri", "*.xbf", "Views/*.xbf", "Views/*/*.xbf", "Pages/*.xbf",
                    "Controls/*.xbf", "Controls/*/*.xbf", "Styles/*.xbf", "Themes/*.xbf"):
            for path in root.glob(ext):
                if path.is_file() and not path.is_symlink() and not any(
                        parent.is_symlink() or parent.is_junction()
                        for parent in path.parents if parent.is_relative_to(root)):
                    yield path


def candidate_dirs(records, *, previous=None):
    candidates = defaultdict(set)
    for entry in records:
        if previous is None:
            if entry['subsystem'] != 'WindowsGui' or not HINTS.intersection(entry['hints']):
                continue
        elif entry['kind'] != 'gui':
            continue
        path = Path(entry['path'])
        if not path.is_absolute() or path.drive.startswith('\\\\'):
            continue
        if previous is not None and path.parent in previous:
            continue
        candidates[path.parent].add(path.name)
    return candidates


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("inventory", type=Path)
    parser.add_argument("--device", type=Path, help="Device roles JSON for additional GUI directories")
    parser.add_argument("--prior", type=Path, help="Prior review-groups.json directory")
    args = parser.parse_args()
    if bool(args.device) != bool(args.prior):
        parser.error("--device and --prior are required together")
    folder = args.inventory
    first = args.prior or folder
    inv = json.loads((first / "review-groups.json").read_bytes())
    candidates = candidate_dirs(inv["records"])
    known = {}
    if args.device:
        if first.resolve() == folder.resolve():
            parser.error("Use a separate directory for the incremental results")
        prior = json.loads((first / "xaml-titles.json").read_bytes())
        if prior["inventoryTime"] != inv["capturedAt"] or prior["skipped"]:
            raise ValueError("Incomplete or stale baseline")
        known = prior["templates"]
        inv = json.loads(args.device.read_bytes())
        candidates = candidate_dirs(inv["records"], previous=candidates)
        folder.mkdir(parents=True, exist_ok=True)
    results = {}
    counts = Counter()
    errors = []
    files = set()
    for directory, executables in candidates.items():
        for path in resources(directory):
            if path in files:
                continue
            files.add(path)
            try:
                if not 0 < path.stat().st_size <= MAX_FILE:
                    errors.append([str(path), "size"])
                    continue
                with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
                    for match in re.finditer(b"XBF\x00", data):
                        status, digest, names = read_table(data, match.start())
                        counts[status] += 1
                        if digest is None:
                            errors.append([str(path), status])
                            continue
                        if digest not in results:
                            labels = [key for key, required in PATTERNS.items() if required <= names]
                            results[digest] = dict(hints=labels, identifiers=sorted(names), sources=[], verified=False)
                        if names:
                            results[digest]["sources"].append(dict(file=str(path), entries=sorted(executables)))
            except OSError as exc:
                errors.append([str(path), type(exc).__name__])
    kept = {key: rec for key, rec in results.items() if rec["identifiers"]}
    reused = {key:kept.pop(key) for key in list(kept) if key in known}
    by_hint = Counter(label for rec in kept.values() for label in rec["hints"])
    summary = dict(directories=len(candidates), resources=len(files), blocks=dict(counts),
                   unique=len(results), withIdentifiers=len(kept), withHints=sum(bool(r["hints"]) for r in kept.values()),
                   hints=dict(by_hint), skipped=len(errors))
    report = dict(inventoryTime=inv["capturedAt"], summary=summary,
                  note="Identifier co-occurrence only. Entries share a directory. No application or layout is verified.",
                  templates=kept, skipped=errors)
    if args.device:
        report.update(baselineTime=prior["inventoryTime"], reused=reused)
        summary.update(reused=len(reused), additional=len(kept), totalWithIdentifiers=len(reused) + len(kept))
    (folder / "xaml-titles.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
