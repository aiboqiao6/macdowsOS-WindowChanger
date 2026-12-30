"""Match completed isolated replays to distinct inventoried layouts, without launching software."""
from collections import Counter
from pathlib import Path
import argparse
import json
import re


def audit(inventory, logs):
    data = json.loads(inventory.read_bytes())
    rows = data["templates"]
    entries = {row["sha256"][:7]: row.copy() for row in rows}
    if len(entries) != len(rows):
        raise ValueError("Ambiguous digest prefix, record longer template identifiers")
    for log in logs:
        text = log.read_text(encoding="utf-8-sig")
        passed = re.findall(r"^([0-9a-f]{7}) \[301, 1, 8388608, .*?\] paint 301 children (\d+) ok True$", text, re.M)
        count = len(passed)
        if not count or f"veto {count}\nrestored {count} issues []" not in text or not text.rstrip().endswith(
                "child-exit=0; timed-out=0; inactive=1"):
            raise ValueError(f"Incomplete isolated run in {log}")
        for key, children in passed:
            row = entries[key]
            if "log" in row:
                raise ValueError(f"Duplicate coverage for {key}")
            if not re.search(rf"^{key} hit 5$", text, re.M):
                raise ValueError(f"No close hit in {log} for {key}")
            if int(children) != sum(row["children"].values()):
                raise ValueError(f"Unexpected child count in {log} for {key}")
            row["log"] = log.name
    warnings = []
    for name in data["warnings"]:
        with Path(name).open("rb") as stream:
            warnings.append(dict(path=name, mz=stream.read(2) == b"MZ"))
    passed = sum("log" in row for row in entries.values())
    return dict(files=data["files"], warnings=warnings, captions=data["captions"], unique=data["unique"],
                layouts=len(rows), passed=passed, percent=round(100 * passed / len(rows), 2),
                byLog=Counter(row.get("log", "pending") for row in entries.values()),
                templates=list(entries.values()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("logs", type=Path, nargs="+")
    args = parser.parse_args()
    report = audit(args.inventory, args.logs)
    with args.output.open("x", encoding="utf8") as dest:
        json.dump(report, dest, indent=2, ensure_ascii=False)
    print(report["passed"], "/", report["layouts"], report["byLog"])
    if report["passed"] != report["layouts"]:
        raise SystemExit(1)
