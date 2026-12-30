"""Join already reviewed directory snapshots. A host role does not establish title ownership."""
import argparse
import json
from collections import Counter
from pathlib import Path


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def reconcile(root):
    groups = {}
    for item in read(root / "directory-title-evidence.json")["unresolvedGroups"]:
        key = item["sha256"].lower()
        if key in groups:
            raise ValueError("duplicate directory group")
        groups[key] = dict(sha256=key, machine=item["machine"], paths=item["paths"], evidence=[])

    def record(item, source, roles, family=False):
        group = groups.get(item["sha256"].lower())
        if group is None:
            if family:
                raise ValueError("family record missing from directory inventory")
            return
        if item.get("machine", group["machine"]) != group["machine"]:
            raise ValueError("machine mismatch")
        if not roles or not all(isinstance(role, str) and role for role in roles):
            raise ValueError("missing role in " + source)
        group["evidence"].append(dict(source=source, roles=roles, family=family))

    for source, role in (("../nim-ui-kit/structure.json", "NIM Duilib"),
                         ("directory-supplement/wpf-bundles.json", "WPF bundle"),
                         ("directory-supplement/title-family-proof.json", None)):
        data = read(root / source)
        for item in data["matched" if role else "groups"]:
            record(item, source, [role or item["kind"]], True)

    # Only use final assignments. Partial matches, simple imports and
    # unresolved lists in intermediate reports can repeat earlier inputs.
    for name in ("activation-roles", "background-roles", "class-roles", "desktop-roles",
                 "dialog-interfaces", "entry-interfaces", "entry-roles", "host-interfaces",
                 "interaction-interfaces", "launch-interfaces", "managed-entry-delta",
                 "native-roles", "ui-host-roles", "window-interfaces"):
        source = "shared-hosts/" + name + ".json"
        data = read(root / source)
        for item in data["assigned"]:
            if item["sha256"].lower() not in groups:
                continue
            role = item.get("role") or item.get("kind")
            roles = [role] if role else sorted({r for entry in data["evidence"]
                                              if entry["sha256"].lower() == item["sha256"].lower()
                                              for r in entry["roles"]})
            record(item, source, roles)

    # Later reviews key their rows by digest. A deferred background task
    # stays distinct from a resolved launcher, even if it has no UI hints.
    for report, section in (("entry-tasks-20261221", "excluded"),
                            ("entry-media-tasks-20261221", "resolved"),
                            ("entry-dui-dispatch-20261221", "resolved"),
                            ("entry-wrapper-roles-20261221", "resolved"),
                            ("entry-runtime-review-1.3.331.7", "deferred")):
        source = "shared-hosts/" + report + ".json"
        for key, row in read(root / source)[section].items():
            if key.lower() not in groups:
                continue
            if row.get("sha256", key).lower() != key.lower():
                raise ValueError("inconsistent review digest")
            record({"sha256": key}, source, [row["role"]])
            groups[key.lower()]["evidence"][-1]["section"] = section

    counts = Counter()
    for entry in groups.values():
        evidence = entry["evidence"]
        status = ("family" if any(x["family"] for x in evidence)
                  else "deferred" if any(x.get("section") == "deferred" for x in evidence)
                  else "entryRole" if evidence else "unassigned")
        entry["status"] = status
        counts[status] += 1
    return dict(summary=dict(groups=len(groups), paths=sum(len(x["paths"]) for x in groups.values()),
                             **counts), scope="Inventory lookup only. No new layout or acceptance result.",
                records=list(groups.values()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = reconcile(args.inventory)
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2, ensure_ascii=False)
        stream.write("\n")
    print(report["summary"])
