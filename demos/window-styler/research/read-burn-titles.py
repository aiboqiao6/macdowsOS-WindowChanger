"""Inventory local Burn UI themes. Read only, never start a bundle or load its code."""
import argparse
from collections import Counter
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
import runpy
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET

MAX = 16 << 20


def name(node):
    return node.tag.rsplit("}", 1)[-1]


def inspect(path, seven, layout_reader=None, *, on_theme=None):
    if not path.is_absolute() or path.drive.startswith("\\\\"):
        raise ValueError("Only local registered bundles are supported")
    with path.open("rb") as stream:
        prefix = stream.read(MAX)
    offset = prefix.find(b"MSCF\0\0\0\0")
    if offset < 0 or b".wixburn" not in prefix[:offset]:
        raise ValueError("No attached UX cabinet")
    size, = struct.unpack_from("<I", prefix, offset + 8)
    if not 36 <= size <= len(prefix) - offset:
        raise ValueError("UX cabinet too large or truncated")
    with tempfile.TemporaryDirectory() as work:
        cabinet = Path(work) / "ux.cab"
        cabinet.write_bytes(prefix[offset:offset + size])

        def member(key):
            if not re.fullmatch(r"0|u[0-9]{1,6}", key):
                raise ValueError("Unexpected UI member")
            # Use stdout only. No package-supplied path is used on disk.
            with subprocess.Popen([seven, "e", "-so", "-y", str(cabinet), key],
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL) as proc:
                blob = proc.stdout.read(MAX + 1)
                if len(blob) > MAX:
                    proc.kill()
                    raise ValueError("Oversized member")
                if proc.wait(timeout=15) or not blob:
                    raise ValueError("Unreadable member")
                return blob

        def read(entry):
            raw = member(entry.attrib["SourcePath"])
            digest = entry.attrib["Hash"].lower()
            algorithm = {40: "sha1", 64: "sha256", 128: "sha512"}[len(digest)]
            if len(raw) != int(entry.attrib["FileSize"]) or hashlib.new(algorithm, raw).hexdigest() != digest:
                raise ValueError("Member differs from bundle manifest")
            return raw

        manifest = ET.fromstring(member("0"))
        if name(manifest) != "BurnManifest":
            raise ValueError("Unknown bundle manifest")
        ux = next(c for c in manifest if name(c) == "UX")
        modules = [e for e in ux if e.get("FilePath", "").lower().endswith(".dll")]
        host = modules[0].get("FilePath")
        managed = host.lower() == "mbahost.dll"
        themes, framework = [], []
        for entry in ux:
            filename = entry.get("FilePath", "")
            if filename.lower().endswith((".thm", "thm.xml")):
                raw = read(entry)
                theme = ET.fromstring(raw)
                window = next(e for e in theme if name(e) == "Window")
                style = window.get("HexStyle")
                if on_theme:
                    on_theme(raw, theme, ux, read)
                controls = Counter(name(c) for c in theme if name(c) not in {"Font", "Window", "Page"})
                themes.append(dict(file=filename, sha256=hashlib.sha256(raw).hexdigest(),
                                   role="prerequisite" if managed and filename.lower() == "mbapreq.thm" else "theme",
                                   style=style, topLevelParts=dict(controls),
                                   pageCount=sum(name(c) == "Page" for c in theme)))
            elif managed and filename.lower().endswith(".dll"):
                raw = read(entry)
                markers = [mark for mark in ("PresentationFramework", "PresentationCore", "WindowStyle",
                    "ToolWindow", "SetupWindow", "WindowChrome", "PART_TitleBar", "PART_CloseButton")
                    if mark.encode() in raw or mark.encode("utf-16le") in raw]
                if "PresentationFramework" in markers:
                    item = dict(module=filename, markers=markers)
                    if layout_reader:
                        # Only the validated UX bytes are passed to the local metadata reader.
                        # Neither the file name nor an executable path comes from the bundle.
                        source = Path(work) / "presentation.dll"
                        source.write_bytes(raw)
                        data = subprocess.check_output(["dotnet", str(layout_reader), str(source), "--all-pages"],
                                                       timeout=30)
                        item.update(sha256=hashlib.sha256(raw).hexdigest(), compiled=json.loads(data))
                    framework.append(item)
        return dict(path=str(path), host=host, themes=themes, wpfHints=framework,
                    layoutVerified=False)


def remaining(folder, seven):
    """Merge by exact theme content and bootstrapper type, across installation sources."""
    shared = folder / "shared-hosts"
    source = json.loads((shared / "native-roles.json").read_text("utf-8-sig"))
    baseline = json.loads((folder / "burn-titles.json").read_text("utf-8-sig"))
    if baseline["inventoryTime"] != source["capturedAt"]:
        raise ValueError("Mixed inventories")
    here = Path(__file__).parent
    image = runpy.run_path(str(here / "read-runtime-roles.py"))["image"]
    bundle = runpy.run_path(str(here / "read-unclassified-titles.py"))["bundle"]
    groups = {}

    def add(row, paths):
        for theme in row["themes"]:
            key = (row["host"].lower(), theme["role"], theme["sha256"])
            record = groups.setdefault(key, dict(host=row["host"], **theme, paths=[], layoutVerified=False))
            if any(record[k] != theme[k] for k in ("style", "topLevelParts", "pageCount")):
                raise ValueError("Inconsistent theme evidence")
            record["paths"].extend(paths)

    for entry in baseline["records"]:
        add(entry, [entry["path"]])
    prior = set(groups)
    assigned, pending, errors = [], [], []
    rows = source["unresolvedGroups"]
    for row in rows:
        try:
            paths = [Path(p) for p in row["paths"]]
            size = image(paths[0])
            if bundle(paths[0]):
                for path in paths:
                    if image(path) != size:
                        raise ValueError("Changed copy")
                    with path.open("rb") as stream:
                        if hashlib.file_digest(stream, "sha256").hexdigest() != row["sha256"]:
                            raise ValueError("Changed image")
                info = inspect(paths[0], seven)
                if not info["themes"]:
                    raise ValueError("No verified theme")
                add(info, row["paths"])
                assigned.append(dict(**row, host=info["host"], wpfHints=info["wpfHints"],
                                     themes=[t["sha256"] for t in info["themes"]], layoutVerified=False))
                continue
        except (OSError, ValueError, KeyError, IndexError, StopIteration, subprocess.SubprocessError,
                ET.ParseError, struct.error) as exc:
            errors.append(dict(sha256=row["sha256"], error=str(exc) or type(exc).__name__))
        pending.append(row)

    def pairs(items):
        return Counter((r["sha256"], p) for r in items for p in r["paths"])

    if pairs(assigned) + pairs(pending) != pairs(rows) or pairs(assigned) & pairs(pending):
        raise ValueError("Incomplete or overlapping assignment")
    summary = dict(inputGroups=len(rows), inputPaths=pairs(rows).total(), assignedGroups=len(assigned),
                   assignedPaths=pairs(assigned).total(), pendingGroups=len(pending),
                   pendingPaths=pairs(pending).total(), priorTemplates=len(prior),
                   newTemplates=len(set(groups) - prior), templates=len(groups), errors=len(errors))
    report = dict(capturedAt=source["capturedAt"], observedAt=datetime.now().astimezone().isoformat(),
                  inputReport="native-roles.json", summary=summary, assigned=assigned, errors=errors,
                  templates=list(groups.values()), unresolvedGroups=pending,
                  note="Bundle UI declarations only. Compare the host, theme role and exact XML digest. "
                       "No process was started from the inventory. External captions remain unverified.")
    (shared / "burn-roles.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n",
                                             encoding="utf-8")
    print(summary, errors[:3])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--seven", type=Path, default=Path("C:/Program Files/7-Zip/7z.exe"))
    parser.add_argument("--remaining", action="store_true", help="Match unassigned GUI entries against existing themes")
    parser.add_argument("--managed-layout", type=Path, help="Read cached managed presentation resources using ReadLayout.dll")
    args = parser.parse_args()
    if args.managed_layout:
        inventory = json.loads((args.folder / "burn-titles.json").read_text(encoding="utf-8-sig"))
        rows = []
        for entry in inventory["records"]:
            if not entry["wpfHints"]:
                continue
            row = inspect(Path(entry["path"]), args.seven, args.managed_layout.resolve(strict=True))
            if row["host"] != entry["host"] or row["themes"] != entry["themes"] or not row["wpfHints"]:
                raise ValueError("Managed bootstrapper or prerequisite has changed")
            rows.append(row)
        report = dict(inventoryTime=inventory["inventoryTime"], observedAt=datetime.now().astimezone().isoformat(),
                      records=rows, note="Managed UI declarations and call sites. No installer or payload was run.")
        (args.folder / "burn-managed-layout.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n",
                                                             encoding="utf-8")
        print("Managed bundles", len(rows), "pages", sum(len(m["compiled"]["pages"])
                                                         for r in rows for m in r["wpfHints"]))
        raise SystemExit
    if args.remaining:
        remaining(args.folder, args.seven)
        raise SystemExit
    inventory = json.loads((args.folder / "title-evidence.json").read_text(encoding="utf-8-sig"))
    rows = [inspect(Path(r["path"]), args.seven) for r in inventory["records"]
            if "burn-bundle" in r.get("packageHints", [])]
    themes = [theme for row in rows for theme in row["themes"]]
    summary = dict(bundles=len(rows), hosts=dict(Counter(row["host"] for row in rows)),
                   themes=len(themes), unique=len(set(t["sha256"] for t in themes)),
                   managedWithWpfHints=sum(bool(row["wpfHints"]) for row in rows))
    result = dict(inventoryTime=inventory["capturedAt"], summary=summary, records=rows,
                  note="Theme declarations and WPF module markers only. No runtime layout or caption is inferred.")
    (args.folder / "burn-titles.json").write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n",
                                                  encoding="utf-8")
    print(summary)
