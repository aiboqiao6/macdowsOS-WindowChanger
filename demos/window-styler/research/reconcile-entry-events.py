"""Reconcile isolated, no-argument entry observations with one GUI inventory.
This report never launches programs or drops candidates from the inventory.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path, PureWindowsPath


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def reconcile(base):
    inventory = base / "gui-image-headers.json"
    data = read(inventory)
    lookup = {PureWindowsPath(p): group["sha256"]
              for group in data["pending"] for p in group["paths"]}
    if len(lookup) != data["summary"]["pendingPaths"]:
        raise ValueError("Missing or duplicate path in GUI inventory")
    observed = {}
    for file in sorted(base.glob("entry-events-*/entry.json")):
        run = read(file)
        if run["input"] != inventory.name or run["capturedAt"] != data["capturedAt"]:
            continue
        if not re.fullmatch(r"entry-events calibration=1 exited=1 code=0 processes=1 active=0 "
                            r"creates=[1-9]\d* shows=[1-9]\d* destroys=[1-9]\d*", run["calibration"]):
            raise ValueError(f"Unverified calibration in {file}")
        for entry in run.get("entries", [run]):
            if not entry.get("tested", "result" in entry):
                continue
            path = PureWindowsPath(entry["path"])
            if lookup.get(path) != entry["sha256"]:
                raise ValueError(f"Path or digest mismatch in {file}")
            quiet = (entry["probeExit"] == 0 and entry.get("observed", entry.get("result")) ==
                     "entry-events calibration=0 exited=1 code=0 processes=1 active=0 creates=0 shows=0 destroys=0")
            # Retain conflicts for manual review, even after a quiet second run.
            record = observed.setdefault(path, dict(quiet=True, reports=[]))
            record["quiet"] &= quiet
            record["reports"].append(file.relative_to(base).as_posix())
    pending, quiet = [], []
    for group in data["pending"]:
        paths = []
        for name in group["paths"]:
            result = observed.get(PureWindowsPath(name))
            if result and result["quiet"]:
                quiet.append(dict(path=name, sha256=group["sha256"], reports=result["reports"]))
            else:
                paths.append(name)
        if paths:
            pending.append(dict(group, paths=paths))
    summary = dict(inputGroups=len(data["pending"]), inputPaths=len(lookup),
                   noWindowEvents=len(quiet), pendingGroups=len(pending),
                   pendingPaths=sum(len(g["paths"]) for g in pending),
                   withoutEntryEvidence=sum("role" not in g for g in pending),
                   pathsWithoutEntryEvidence=sum(len(g["paths"]) for g in pending if "role" not in g))
    return dict(summary=summary, capturedAt=data["capturedAt"],
                inventoryHash=hashlib.sha256(inventory.read_bytes()).hexdigest(),
                scope="Only the exact observed path with no arguments. No window layout accepted.",
                quiet=quiet, pending=pending)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = reconcile(args.folder)
    with args.output.open("x", encoding="utf-8") as target:
        json.dump(report, target, indent=2, ensure_ascii=False)
        target.write("\n")
    print(report["summary"])
