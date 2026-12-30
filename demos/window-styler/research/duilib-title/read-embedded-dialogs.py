"""Read packaged DuiLib XML as data. Keep original geometry, replace body content."""
import hashlib
import io
import json
from pathlib import Path
import runpy
import sys
import xml.etree.ElementTree as ET
import zipfile

dialog = runpy.run_path(str(Path(__file__).with_name("prepare-dialog.py")))


def reconcile(inventory, output, matches):
    """Join the older runtime-backed inventory by XML bytes, never by file name."""
    deep = json.loads((inventory.parent.parent / "full-depth-families.json").read_bytes())
    windows = deep["windows"]
    parse = runpy.run_path(str(Path(__file__).with_name("scan-archives.py")))["parse"]
    known = {m["sha256"]: m for m in matches}
    report = {}
    for app in deep["assigned"]:
        if app["kind"] != "DuiLib":
            continue
        image = Path(app["paths"][0]).read_bytes()
        if hashlib.sha256(image).hexdigest() != app["sha256"]:
            raise ValueError("runtime inventory changed")
        end = image.rfind(b"PK\x05\x06")
        if end < 0:
            raise ValueError("no embedded archive")
        seen = set()
        with zipfile.ZipFile(io.BytesIO(image[:end + 22])) as archive:
            for item in archive.infolist():
                if not item.filename.lower().endswith(".xml") or item.file_size > 1024**2:
                    continue
                raw = archive.read(item)
                key = hashlib.sha256(raw).hexdigest()
                if key not in app["evidence"]["windows"]:
                    continue
                seen.add(key)
                if key in report:
                    report[key]["sources"].append(app["sha256"])
                    continue
                row = report[key] = dict(sources=[app["sha256"]], member=item.filename,
                                         prior=windows[key]["kind"], role=windows[key]["kind"])
                if key in known:
                    row["sources"].append(known[key]["entry"])
                    if "fixture" in known[key]:
                        row.update(role="single-close-row", fixture=known[key]["fixture"])
                elif row["prior"] == "unmatched":
                    root = parse(raw)[0]
                    body = root.find("VerticalLayout")
                    if (body is not None and [c.tag for c in body] == ["Text", "HorizontalLayout"]
                            and all(c.tag in ("Control", "Button") for c in body[1])):
                        row.update(role="body-and-footer", buttons=[c.get("name") for c in body[1].iter("Button")])
        if seen != set(app["evidence"]["windows"]):
            raise ValueError("missing window template")
    if set(report) != set(windows):
        raise ValueError("incomplete XML inventory")
    (output / "shared-layouts.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")


def main(inventory, output):
    previous = json.loads(inventory.read_bytes())
    matches = []
    for digest, paths in previous["pending"].items():
        # Only inspect entries already identified with native dialog templates.
        if not previous["evidence"][digest]["templates"]:
            continue
        source = Path(paths[0])
        if hashlib.sha256(source.read_bytes()).hexdigest() != digest:
            raise ValueError("inventory changed")
        if not zipfile.is_zipfile(source):
            continue
        with zipfile.ZipFile(source) as archive:
            for member in archive.infolist():
                if not member.filename.lower().endswith(".xml") or member.file_size > 1024**2:
                    continue
                raw = archive.read(member)
                root = ET.fromstring(raw)
                body = root.find("VerticalLayout")
                if root.tag != "Window" or not root.get("caption") or body is None or not len(body):
                    continue
                row = body[0]
                if row.tag == "VerticalLayout":
                    row = row[0]
                record = dict(entry=digest, member=member.filename, sha256=hashlib.sha256(raw).hexdigest(),
                              window=root.attrib, row=row.tag, layout=row.attrib,
                              children=[node.tag for node in row],
                              commands=[btn.get("name") for btn in row.iter("Button")],
                              bodyButtons=[btn.get("name") for btn in body.iter("Button")
                                           if btn not in list(row.iter("Button"))])
                if row.tag == "HorizontalLayout":
                    fixture = dialog["extract"](io.BytesIO(raw))
                    footer = body[0][-1]
                    if footer.tag == "HorizontalLayout" and list(footer.iter("Button")):
                        dialog["add"](fixture[0][0], footer)
                    name = Path(member.filename).stem
                    if not name.isascii() or not name.isalnum():
                        raise ValueError("invalid fixture name")
                    fixture_path = output / (name + ".xml")
                    fixture_path.write_bytes(ET.tostring(fixture, encoding="utf-8"))
                    record["fixture"] = fixture_path.name
                matches.append(record)
    reconcile(inventory, output, matches)
    (output / "layouts.json").write_text(json.dumps(matches, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
