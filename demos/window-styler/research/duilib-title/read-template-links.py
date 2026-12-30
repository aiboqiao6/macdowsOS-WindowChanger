"""Match DuiLib window/template references from inventory. No binary is loaded."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy
import subprocess
import xml.etree.ElementTree as ET

here = Path(__file__).resolve().parent
image = runpy.run_path(str(here.parent / "read-runtime-roles.py"))["image"]
scan = runpy.run_path(str(here / "scan.py"))


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def local(path):
    if image(path) > 128 * 1024 * 1024:
        raise ValueError(f"oversize: {path}")
    return path.read_bytes()


def reference(data, token):
    return any((token + "\0").encode(codec) in data for codec in ("utf-16-le", "utf-8"))


def imports(tool, exe):
    # Keep contracts separate. A window factory in one runtime and a
    # control lookup in a different one do not identify a DuiLib host.
    table = subprocess.check_output([tool, "/nologo", "/imports", str(exe)])
    by_module = {}
    current = None
    for line in table.decode("ascii", errors="ignore").splitlines():
        label = line.strip()
        if label.lower().endswith(".dll"):
            current = label if re.fullmatch(r"DuiLib(?:_[\w-]+)?\.dll", label, re.I) else None
        elif current:
            match = re.search(r"\?(\w+@(?:WindowImplBase|CWindowWnd|CPaintManagerUI))@DuiLib@@", line)
            if match:
                by_module.setdefault(current, set()).add(match[1])
    return {module: sorted(names) for module, names in by_module.items()}


def file_reference(data, name):
    # Do not accept 'skin.xml' just because 'compact_skin.xml' is referenced.
    for codec in ("utf-16-le", "utf-8"):
        suffix = (name + "\0").encode(codec)
        if data.startswith(suffix) or any(c.encode(codec) + suffix in data for c in "\0/\\"):
            return True
    return False


def fragment(path, row):
    # A custom element can expand a dedicated top slot to a sibling XML
    # fragment. Do not treat navigation and menu buttons as window commands.
    if row is None or row.tag != "HorizontalLayout" or not row.get("height") or len(row) != 1:
        return None
    child = row[0]
    if child.attrib or len(child) or not child.tag.isidentifier():
        return None
    source = path.with_name(child.tag + ".xml")
    if not source.is_file() or source.resolve().parent != path.resolve().parent:
        return None
    raw = local(source)
    root = ET.fromstring(raw)
    if root.tag != "Window" or len(root) != 1 or root[0].tag != "HorizontalLayout":
        return None
    return dict(path=str(source), sha256=sha256(raw).hexdigest(), layout=scan["signature"](root[0]),
                controls=[dict(type=n.tag, name=n.get("name")) for n in root[0].iter()
                          if n.tag in ("Button", "CheckBox", "Option")])


def summarize(data, path, kind):
    raw = local(path)
    root = ET.fromstring(raw)
    actual, row = scan["classify"](root)
    if actual != kind or root.tag != "Window":
        raise ValueError(f"stale inventory: {path}")
    # classify also returns the whole split layout for structural grouping.
    # Its navigation pane is not a title row. Score included pages separately.
    split = row if kind == "horizontal-root" else None
    if split is not None:
        row = None
    actions = []

    def visit(node, branch="", in_row=False):
        in_row |= node is row
        if node.tag in ("Button", "CheckBox", "Option"):
            name = node.get("name")
            actions.append(dict(type=node.tag, name=name, parent=branch, inCandidate=in_row,
                                literal=bool(name and reference(data, name))))
        for i, child in enumerate(node):
            visit(child, f"{branch}/{node.tag}[{i}]", in_row)

    visit(root)
    external = fragment(path, row) if kind == "first-row" else None
    return dict(path=str(path), sha256=sha256(raw).hexdigest(), kind=kind,
                **({"fragment": external} if external else {}),
                candidate=scan["signature"](row) if row is not None else None,
                **({"splitLayout": scan["signature"](split)} if split is not None else {}),
                actions=actions, includes=[e.get("source") for e in root.iter("Include") if e.get("source")])


def collect(folder, tool):
    templates = read(folder / "duilib-titles.json")
    entries = read(folder / "title-evidence.json")
    pending = read(folder / "shared-hosts/entry-review-20261216-102956.json")
    if not entries["capturedAt"] == templates["inventoryTime"] == pending["capturedAt"]:
        raise ValueError("inventory timestamps differ")
    files = {Path(p): g["kind"] for g in templates["groups"] for p in g["files"]}
    records, hints, links = [], [], []
    for entry in entries["records"]:
        if "DuiLib" not in entry["hints"] or entry["subsystem"] != "WindowsGui":
            continue
        exe = Path(entry["path"])
        data = local(exe)
        contracts = imports(tool, exe)
        symbols = sorted({symbol for names in contracts.values() for symbol in names})
        hosts = [name for name, names in contracts.items()
                 if {"Create@CWindowWnd", "FindControl@CPaintManagerUI"}.issubset(names)]
        hints.append(dict(path=str(exe), sha256=sha256(data).hexdigest(), imports=symbols,
                          modules=contracts, hostModules=hosts))
        if not hosts:
            continue
        folded = data.lower()
        for path, kind in files.items():
            if not path.is_relative_to(exe.parent) or not file_reference(folded, path.name.lower()):
                continue
            template = summarize(data, path, kind)
            includes = []
            for source in template["includes"]:
                # Only resolve unambiguous entries in the original XML inventory.
                choices = [p for p in files if p.parent == path.parent and p.parent.name == Path(source).parent.name
                           and p.name.lower() == Path(source).name.lower()]
                if len(choices) == 1:
                    page = choices[0]
                    includes.append(summarize(data, page, files[page]))
            records.append(dict(executable=str(exe), template=template, includedCandidates=includes))
    for group in pending["pending"]:
        for p in group["paths"]:
            path = Path(p)
            neighbors = {Path(r["executable"]) for r in records if Path(r["executable"]).parent == path.parent}
            if not neighbors:
                continue
            data = local(path)
            if sha256(data).hexdigest() != group["sha256"]:
                raise ValueError(f"changed entry: {p}")
            for exe in sorted(neighbors):
                if exe != path and reference(data.lower(), exe.name.lower()):
                    links.append(dict(entry=p, sha256=group["sha256"], namedFile=str(exe)))
    layouts = {}
    for record in records:
        item = record["template"]
        if "fragment" in item:
            key = ("external-title-slot", "HorizontalLayout")
        elif item["candidate"]:
            key = (item["kind"], item["candidate"])
        else:
            continue
        layouts.setdefault(key, []).append(item["path"])
    groups = [dict(kind=kind, shape=shape, files=sorted(set(paths)))
              for (kind, shape), paths in sorted(layouts.items())]
    return dict(capturedAt=entries["capturedAt"], candidates=hints, matches=records, namedFiles=links,
                candidateGroups=groups,
                scope="Static references only. Names do not prove launch, active XML, title ownership or command semantics.",
                launched=False, layoutVerified=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("dumpbin", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = collect(args.inventory, args.dumpbin)
    with args.output.open("x", encoding="utf8") as out:
        json.dump(report, out, ensure_ascii=False, indent=2)
        out.write("\n")
    print(len(report["candidates"]), len(report["matches"]), len(report["namedFiles"]))
    for item in report["matches"]:
        print(Path(item["executable"]).name, Path(item["template"]["path"]).name, item["template"]["kind"],
              len(item["includedCandidates"]))
