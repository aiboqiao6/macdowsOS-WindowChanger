"""Group complete, text-free UI Automation snapshots by native caption structure."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path


RIBBON = ("UIRibbonCommandBarDock", "UIRibbonCommandBar", "UIRibbonWorkPane", "NUIPane", "NetUIHWND")
WINDOW, PANE, TITLE, MENU, ITEM, BUTTON, TOOLBAR = 50032, 50033, 50037, 50010, 50011, 50000, 50021


def inspect(path):
    raw = path.read_bytes()
    data = json.loads(raw.decode("utf-8-sig"))
    rows = data["elements"]
    if (not data.get("frameworkTree") or data["hr"] or data["navigationFailures"] or data["exhausted"]
            or len(rows) != data["visited"]):
        raise ValueError("Incomplete framework tree")
    index = {}
    children = defaultdict(list)
    for row in rows:
        key = row["id"]
        if not key or key in index or (row["parent"] and row["parent"] not in index):
            raise ValueError("Invalid parent or duplicate element")
        index[key] = row
        children[row["parent"]].append(key)
    root, = children[0]

    def subtree(node):
        yield node
        for child in children[node]:
            yield from subtree(child)

    def visible(node, kind):
        return index[node].get("offscreen") is False and index[node]["controlType"] == kind

    def shape(node):
        return (index[node]["controlType"], tuple(shape(child) for child in children[node]))

    if not visible(root, WINDOW) or index[root]["framework"] != "Win32":
        raise ValueError("Expected visible Win32 root")
    title, = [k for k in index if visible(k, TITLE)]
    actual = shape(title)
    leaf = (BUTTON, ())
    if title not in children[root] or actual != (TITLE, ((MENU, ((ITEM, ()),)), leaf, leaf, leaf)):
        raise ValueError("Different root caption")
    if any(not visible(k, BUTTON) for k in children[title][1:]):
        raise ValueError("Unavailable caption button")
    parent = root
    ribbon = []
    for name in RIBBON:
        node, = [k for k in children[parent] if visible(k, PANE) and index[k]["class"] == name]
        ribbon.append(node)
        parent = node
    tools = {k for k in index if visible(k, TOOLBAR)}
    native_tools = tools.intersection(subtree(parent))
    if not native_tools or not tools.isdisjoint(subtree(title)):
        raise ValueError("Missing or ambiguous toolbar ownership")
    return dict(source=path.as_posix(), sha256=hashlib.sha256(raw).hexdigest(), root=index[root]["class"],
                elements=len(rows), title=title, buttons=children[title][1:], ribbon=ribbon,
                directUI=sum(r["framework"] == "DirectUI" for r in rows),
                ribbonToolbars=len(native_tools), otherToolbars=len(tools - native_tools),
                layoutVerified=False), actual


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    cases = [inspect(f) for f in args.inputs]
    shapes = {shape for _, shape in cases}
    if len(shapes) != 1:
        parser.error("Mixed title shapes")
    summary = dict(scope="Read-only UIA. No writable layout or command binding inferred.",
                   titleShape=shapes.pop(), ribbonPath=RIBBON, samples=[r for r, _ in cases])
    with args.out.open("x", encoding="utf-8") as out:
        json.dump(summary, out, indent=2)
        out.write("\n")


if __name__ == "__main__":
    main()
