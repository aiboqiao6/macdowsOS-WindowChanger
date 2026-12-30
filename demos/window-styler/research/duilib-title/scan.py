"""Group candidate DuiLib title layouts from local XML, without loading application code."""
import argparse
import json
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from pathlib import Path


def signature(node, depth=0):
    # Ignore localized text, names and dimensions. Retain how elements participate in layout.
    bits = [node.tag]
    if node.get("float") == "true":
        bits.append("float")
    if node.get("visible") == "false":
        bits.append("hidden")
    if node.get("width", "0") != "0":
        bits.append("fixed")
    if depth < 3 and len(node):
        bits.append("(" + ",".join(signature(child, depth+1) for child in node) + ")")
    return " ".join(bits)


def classify(window):
    root = next((n for n in window if n.tag.endswith("Layout")), None)
    if root is None or not len(root):
        return "no-layout", None
    if root.tag == "HorizontalLayout":
        return "horizontal-root", root
    if root.tag != "VerticalLayout":
        return "other-root", None
    row = root[0]
    if row.tag == "HorizontalLayout":
        return "first-row", row
    if row.tag == "VerticalLayout" and len(row) == 1 and row[0].tag == "Button" and len(root) > 1:
        return "page-slot", row
    if row.tag == "VerticalLayout" and len(row) and len(root) == 1:
        first = row[0]
        if first.tag == "VerticalLayout" and len(first) == 1 and first[0].tag == "Button":
            return "fixed-slot" if first.get("width") else "flexible-slot", first
        if first.tag == "HorizontalLayout":
            return "inner-first-row", first
    return "other-content", None


def alternate_headers(page, row):
    for state in page[1:]:
        if len(state) < 2 or state[0].tag != "HorizontalLayout":
            continue
        header = state[0]
        if (tuple(c.tag for c in header) in (("Text", "Button"), ("Label", "Button")) and
                header[-1].get("name") == row[-1].get("name") and header.get("height", "0") != "0"):
            yield state, header


def undeclared_title(window):
    # A structure-only hint for the explicitly confirmed, single-column host
    # path. Neither a button name nor a leading row proves window ownership.
    skins = [item for item in window if item.tag.endswith("Layout")]
    if len(skins) != 1 or skins[0].tag not in ("VerticalLayout", "HorizontalLayout"):
        return None
    skin = skins[0]
    if (skin.tag == "VerticalLayout" and skin.get("width", "0") != "0" and len(skin) and
            skin[0].tag == "VerticalLayout" and len(skin[0]) and
            skin[0][0].tag == "VerticalLayout" and len(skin[0][0]) >= 2):
        page, column = skin[0], skin[0][0]
        row = column[0]
        if (row.tag == "HorizontalLayout" and row.get("height", "0") != "0" and
                tuple(c.tag for c in row) == ("Control", "Control", "Button") and
                set(row[0].attrib) == {"width"} and row[0].get("width") != "0" and
                not row[1].attrib and row[2].get("name") and
                all(c.get("width", "0") == "0" for c in (page, column, row)) and
                all(c.get("float") != "true" and c.get("visible") != "false"
                    for c in (skin, page, column, row, *row)) and
                all(c.tag == "VerticalLayout" and c.get("visible") == "false"
                    for c in (*skin[1:], *page[1:]))):
            return skin, row
    if (skin.get("width", "0") == "0" or len(skin) != 1 or
            skin[0].tag != "VerticalLayout" or len(skin[0]) < 2 or skin[0].get("width", "0") != "0"):
        return None
    row = skin[0][0]
    if (row.tag != "HorizontalLayout" or row.get("height", "0") == "0" or row.get("width", "0") != "0" or
            tuple(item.tag for item in row) not in (("Button", "Control", "Button"), ("Control", "Button")) or
            not row[-1].get("name") or row[-2].get("width", "0") != "0" or
            any(item.get("float") == "true" for item in (skin, skin[0], row, *row))):
        return None
    return skin, row


def partial_shape(source):
    # A duplicate attribute in the body can follow a fully closed header.
    # Retain the parse error. Never repair an application file or infer the
    # remainder of the window from its prefix.
    pull = ET.XMLPullParser(events=("start", "end"))
    window = None
    ended = set()
    try:
        pull.feed(source)
        for event, node in pull.read_events():
            if window is None:
                window = node
            if event == "end":
                ended.add(node)
    except ET.ParseError:
        pass
    if window is not None and window.tag == "Window" and window.get("caption"):
        role, row = classify(window)
        if row in ended:
            return {"kind": role, "shape": signature(row)}
    return None


def scan(inventory):
    roots = {Path(r["path"]).parent for r in inventory["records"] if "DuiLib" in r.get("hints", [])}
    roots = sorted(p for p in roots if not any(q in roots for q in p.parents))
    records = defaultdict(list)
    undeclared = defaultdict(list)
    counts = Counter()
    errors = []
    for folder in roots:
        for file in sorted(folder.rglob("*.xml")):
            counts["xml"] += 1
            try:
                if file.stat().st_size > 8 * 1024 * 1024:
                    raise ValueError("oversized XML")
                source = file.read_bytes()
                if b"<!DOCTYPE" in source.replace(b"\0", b"").upper():
                    raise ValueError("DTD")
                window = ET.fromstring(source)
            except ET.ParseError as exc:
                entry = {"file": str(file), "error": str(exc)}
                if "duplicate attribute" in str(exc):
                    prefix = partial_shape(source)
                    if prefix:
                        entry["closedRowBeforeError"] = prefix
                        counts["closedRowsInInvalidFiles"] += 1
                errors.append(entry)
                continue
            except (LookupError, ValueError, OSError) as exc:
                errors.append({"file": str(file), "error": str(exc)})
                continue
            if window.tag != "Window":
                continue
            counts["window"] += 1
            caption = window.get("caption", "")
            if not caption.strip() or all(token.strip() == "0" for token in caption.split(",")):
                counts["noCaption"] += 1
                hint = undeclared_title(window)
                if hint:
                    skin, row = hint
                    shape = signature(row)
                    if skin[0][0] is not row:
                        shape = "state columns: " + " / ".join(
                            [shape] + [signature(h) for _, h in alternate_headers(skin[0], row)])
                    undeclared[(skin.tag, shape)].append(str(file))
                continue
            counts["declaredCaption"] += 1
            role, row = classify(window)
            key = (role, signature(row) if row is not None else "")
            records[key].append(str(file))
    return {"inventoryTime": inventory["capturedAt"], "roots": list(map(str, roots)),
            "scope": "Static first-row candidates only. A declared caption does not establish ownership, button roles or a successful runtime match.",
            "summary": dict(counts, groups=len(records), errors=len(errors)), "errors": errors,
            "hostConfirmationRequired": [
                {"skin": skin, "shape": shape, "files": files}
                for (skin, shape), files in sorted(undeclared.items())],
            "groups": [{"kind": kind, "shape": shape, "files": files}
                       for (kind, shape), files in sorted(records.items())]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = scan(json.loads(args.inventory.read_text(encoding="utf-8-sig")))
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(report["summary"])
