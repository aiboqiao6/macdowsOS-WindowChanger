"""Group standard system captions from companion GUI resources without loading executable code."""
from collections import Counter
from hashlib import sha256
from pathlib import Path
import argparse
import json
import os
import runpy
import struct

dialogs = runpy.run_path(str(Path(__file__).with_name("read-dialog-layouts.py")))
resources = dialogs["resources"]


def system_mui(records):
    """Resolve only the installed inventory's own split resources."""
    metadata = runpy.run_path(str(Path(__file__).with_name("read-mui-dialogs.py")))["metadata"]
    windows = Path(os.environ["WINDIR"])
    for source in map(Path, records):
        if not source.is_relative_to(windows) or not source.is_file() or source.is_symlink():
            continue
        for culture in ("zh-CN", "en-US"):
            path = source.parent / culture / (source.name + ".mui")
            if not path.is_file() or path.is_symlink() or path.parent.is_junction() or path.parent.is_symlink():
                continue
            kind, checksum, service, types = metadata(source)
            if kind == 2 and 5 in types and int(checksum, 16) and int(service, 16) and (
                    metadata(path) == (4, checksum, service, types)):
                yield path


def scan(records, previous=None, localized=False, system=False):
    roots = {Path(k).parent for k, r in records.items()
             if set(r.get("groups", "").split("/")) & {"09", "12"} and Path(k).is_file()}
    if localized:
        locations = {Path(k).parent for k in records if Path(k).is_file()}
        languages = {"zh-cn", "en-us", "zh-hans", "zh_cn", "1033", "2052", "zh", "en"}
        roots = {folder for root in locations if root.is_absolute() and
                 not root.is_relative_to(Path(os.environ["WINDIR"])) for folder in root.iterdir()
                 if folder.name.casefold() in languages and folder.is_dir() and not folder.is_symlink()
                 and not folder.is_junction() and folder not in locations}
    elif previous is not None and not system:
        roots = {Path(k).parent for k in records if Path(k).is_file()} - roots
    windows = Path(os.environ["WINDIR"])
    files = {p for root in roots if not root.is_relative_to(windows) and root.is_absolute()
             for p in root.iterdir() if (p.suffix.lower() == ".dll" or localized and p.suffix.lower() == ".mui")
             and p.is_file() and not p.is_symlink()}
    if system:
        files = set(system_mui(records))
    groups = {}
    errors = []
    seen = set()
    counts = Counter()

    # Rebuild the old layout signatures from just the recorded representatives.
    # Their digests must still match. No previous dialog is instantiated.
    baseline = set()
    pending = {r["sha256"] for r in previous["templates"]} if previous is not None else set()
    seeding = bool(pending)

    def visit(path, raw):
        header, style, ex, _, offset = resources["dialog_header"](raw, len(raw))
        # Embedded property pages and owner-drawn client-only titles belong to their host.
        if style & 0x40C80400 != 0x00C80000:
            return
        controls = []
        desc = dialogs["describe"](raw, controls=controls)
        if desc["host"] != "#32770":
            return
        digest = sha256(raw).hexdigest()
        if seeding and digest not in pending:
            return
        counts["captions"] += 1
        if digest in seen:
            return
        seen.add(digest)
        menu = bool(struct.unpack_from("<H", raw, offset)[0])
        # Ignore text, positions, and command IDs. Preserve both the title's
        # command set and the real styles of all direct client controls.
        signature = (style & ~0x10000000, ex, menu,
                     tuple(sorted((kind, flags) for _, kind, flags in controls)))
        if seeding:
            pending.remove(digest)
            baseline.add(signature)
            return
        if signature in baseline:
            counts["known"] += 1
            return
        if signature in groups:
            groups[signature]["total"] += 1
            return
        groups[signature] = dict(path=str(path), sha256=digest, style=f"{style:08X}",
                                 ex=f"{ex:08X}", menu=menu, children=desc["children"],
                                 customButtons=desc["ownerDrawButtons"], total=1)
    read = resources["reader"](on_dialog=visit)
    if seeding:
        for source in sorted({Path(r["path"]) for r in previous["templates"]}):
            read(source)
        if pending:
            raise ValueError("Baseline templates changed. Refresh the initial inventory.")
        seeding = False
        counts.clear()
        seen.clear()
    for p in sorted(files):
        try:
            result = read(p)
            if result.get("warnings") or result.get("error"):
                errors.append(str(p))
        except (OSError, ValueError, struct.error):
            errors.append(str(p))
    return dict(files=len(files), known=counts["known"], baseline=len(baseline),
                captions=counts["captions"], unique=len(seen), templates=list(groups.values()), warnings=errors)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roles", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--additional", type=Path, help="Check remaining GUI directories against a previous 09/12 inventory")
    parser.add_argument("--localized", type=Path, nargs="+", help="Scan language siblings, excluding layouts in these inventories")
    parser.add_argument("--system-mui", type=Path, nargs="+", help="Check matching split system dialogs against these inventories")
    args = parser.parse_args()
    if args.system_mui and (args.localized or args.additional):
        parser.error("Choose a single scan mode")
    if args.localized and args.additional:
        parser.error("Choose either --localized or --additional")
    previous = json.loads(args.additional.read_bytes()) if args.additional else None
    if args.localized or args.system_mui:
        previous = dict(templates=[r for inv in (args.localized or args.system_mui)
                                   for r in json.loads(inv.read_bytes())["templates"]])
    report = scan(json.loads(args.roles.read_bytes()), previous, bool(args.localized), bool(args.system_mui))
    with args.output.open("x", encoding="utf8") as f:
        json.dump(report, f, ensure_ascii=False, indent=1)
    print("GUI libraries", report["files"], "captions", report["captions"],
          "unique", report["unique"], "layouts", len(report["templates"]),
          "warnings", len(report["warnings"]))
    print(Counter(Path(x["path"]).name for x in report["templates"]).most_common(15))

