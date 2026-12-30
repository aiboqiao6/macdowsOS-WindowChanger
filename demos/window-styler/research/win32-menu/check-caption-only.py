"""Check the menu dialog and its caption-only owned prompt from InstalledWindowProbe logs."""
import json
import re
import sys
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_tree(folder, stage, snapshot):
    path = folder / stage / f"{snapshot['pid']}-{snapshot['hwnd']}.json"
    tree = json.loads(path.read_text(encoding="utf-8-sig"))
    require(tree["hr"] == 0 and not tree["exhausted"] and not tree["navigationFailures"]
            and tree["pid"] == snapshot["pid"], str(path))
    nodes = tree["elements"]
    require(nodes[0]["class"] == "#32770", "standard dialog expected")
    return nodes


def children(nodes, parent, kind):
    return [n for n in nodes if n["parent"] == parent and n["controlType"] == kind]


def check(log):
    folder = log.with_name(log.stem + "-layout")
    text = log.read_text(encoding="utf-8-sig")
    snapshots = {}
    for line in text.splitlines():
        if line.startswith("restoration-snapshot "):
            row = json.loads(line.split(" ", 1)[1])
            require(row["valid"], "invalid frame snapshot")
            snapshots.setdefault(row["hwnd"], {})[row["phase"]] = row
    require(len(snapshots) == 2, "expected one owner and one prompt")
    main, prompt = sorted(snapshots.values(), key=lambda s: -s["before"]["owned"])
    owner, child = main["before"], prompt["before"]
    require(owner["pid"] == child["pid"] and
            f"hwnd={child['hwnd']} ownerHwnd={owner['hwnd']}" in text, "ownership")
    require(re.search(r'class=#32770 .*ownedAtShowNotification=1 .*synchronous=1 timing=1 .*adapter=301 alive=1', text)
            and "originalsVisible=0 originalsEnabled=0 count=9 " in text, "main title handoff")
    require("restored=1 aliveOwned=1" in text and "exitedAfterClose=1" in text, "restore and exit")
    require(child["style"] & 0x00CF0000 == 0x00C00000, "prompt has system commands or resizing")
    for phase in ("before", "before-repeat", "after", "after-repeat"):
        state = prompt[phase]
        require(not state["owned"] and not state["stylerProperties"] and
                all(child[k] == state[k] for k in ("style", "exStyle", "outer", "client", "pid", "tid")),
                "prompt frame changed")
        require(main[phase]["owned"] == int(phase.startswith("before")), "owner lifecycle")
    before, after = [read_tree(folder, stage, child) for stage in ("attached", "restored")]
    require(before == after and len(before) == 6 and len(children(before, 1, 50037)) == 1
            and len(children(before, 1, 50004)) == 1 and len(children(before, 1, 50020)) == 1
            and len([n for n in children(before, 1, 50000) if n["enabled"] and n["class"] == "Button"]) == 2,
            "prompt controls or caption changed")
    body = []
    for stage, count in (("attached", 9), ("restored", 5)):
        tree = read_tree(folder, stage, owner)
        bar, = children(tree, 1, 50010)
        require(len(children(tree, bar["id"], 50011)) == count, "business menu count")
        titles = children(tree, 1, 50037)
        require(len(titles) == int(stage == "restored"), "owner caption")
        if titles:
            require(len([n for n in children(tree, titles[0]["id"], 50000) if n["enabled"]]) == 3,
                    "restored system controls")
        body.append([(n["class"], n.get("enabled"), n["offscreen"]) for n in tree
                     if n["parent"] == 1 and n["class"] in ("Edit", "Button")])
    require(body[0] == body[1] and len(body[0]) == 6, "owner client changed")
    print("PASS owner title, menu 9 -> 5, six client controls, commandless prompt unchanged")
    print(next(line for line in text.splitlines() if line.startswith("failures=")))


if __name__ == "__main__":
    check(Path(sys.argv[1]))
