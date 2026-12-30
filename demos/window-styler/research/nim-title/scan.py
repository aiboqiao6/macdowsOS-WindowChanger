"""Read embedded skin structure from matching local inventory groups. No extraction."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zipfile

CAPTION_NAMES = {"closebtn", "minbtn", "maxbtn", "restorebtn"}
TYPES = [b"WindowImplBase@ui@@", b"HBox@ui@@", b"VBox@ui@@", b"HLayout@ui@@"]


def classify(window):
    if window.get("caption") in ("", "0,0,0,0", None):
        # A missing drag inset does not exclude a custom title. Retain
        # potential command rows for review without claiming ownership.
        if any(node.get("name", "").strip().lower() in CAPTION_NAMES for node in window.iter()):
            return "commands-without-caption"
        return "no-caption"
    column = window.find("VBox")
    if column is None:
        column = window.find("Box/Box/VBox")
    if column is None or len(column) < 2 or column[0].tag != "HBox":
        return "other"
    row = column[0]
    if (row.get("width", "stretch") != "stretch" or not row.get("height", "").isdigit()
            or window.get("caption") != "0,0,0," + row.get("height")):
        return "other"
    shape = [e.tag for e in row]
    if shape == ["Control", "Button"] and row[1].get("name") == "closebtn":
        return "single-close"
    if (shape == ["Label", "Label", "Control", "HBox", "Button", "Box", "Button"]
            and row[3].find("ButtonEx") is not None
            and [e.get("name") for e in (row[4], row[6])] == ["minbtn", "closebtn"]
            and [(e.tag, e.get("name")) for e in row[5]] ==
            [("Button", "maxbtn"), ("Button", "restorebtn")]):
        return "shared-zoom-slot"
    return "other"


def shared_command_styles(windows):
    # Learn styles from known title rows within this archive only. A style
    # match on a panel or toast does not establish window command ownership.
    styles = {}
    for _, _, root, role in windows:
        if role not in ("single-close", "shared-zoom-slot"):
            continue
        row = root.find("VBox/HBox")
        if row is None:
            row = root.find("Box/Box/VBox/HBox")
        for button in row.iter("Button"):
            style = button.get("class", "").strip()
            name = button.get("name", "").strip().lower()
            if style and name in CAPTION_NAMES:
                styles.setdefault(style, set()).add(name)
    matches = []
    for resource, digest, root, role in windows:
        if role != "no-caption":
            continue
        for parent in root.iter():
            for index, node in enumerate(parent):
                style = node.get("class", "").strip()
                if node.tag != "Button" or style not in styles:
                    continue
                matches.append(dict(resource=resource, xmlSha256=digest, name=node.get("name"),
                                    style=style, relatedNames=sorted(styles[style]), parent=parent.tag,
                                    parentName=parent.get("name"), index=index,
                                    siblings=[item.tag for item in parent if item is not node]))
    return matches


def read_skin(raw):
    # Signed data may follow the ZIP directory.
    end = len(raw)
    for _ in range(32):
        end = raw.rfind(b"PK\x05\x06", 0, end)
        if end < 0:
            break
        if end + 22 > len(raw):
            continue
        limit = end + 22 + struct.unpack_from("<H", raw, end + 20)[0]
        if limit > len(raw):
            continue
        try:
            archive = zipfile.ZipFile(io.BytesIO(raw[:limit]))
        except (zipfile.BadZipFile, ValueError):
            continue
        with archive:
            xml = [f for f in archive.infolist() if f.filename.lower().endswith(".xml")]
            if not xml:
                continue
            report = dict(xml=len(xml), skipped=0, windows=0, noCaption=0, candidates=[])
            windows = []
            budget = 32 * 1024 * 1024
            for info in xml:
                if info.file_size > min(512 * 1024, budget) or info.flag_bits & 1:
                    report["skipped"] += 1
                    continue
                budget -= info.file_size
                try:
                    data = archive.read(info)
                    if b"<!DOCTYPE" in data.replace(b"\0", b"").upper():
                        raise ValueError("DTD")
                    root = ET.fromstring(data)
                except (ET.ParseError, UnicodeError, LookupError, ValueError,
                        zipfile.BadZipFile, RuntimeError, NotImplementedError):
                    report["skipped"] += 1
                    continue
                if root.tag != "Window":
                    continue
                report["windows"] += 1
                role = classify(root)
                digest = hashlib.sha256(data).hexdigest()
                windows.append((info.filename, digest, root, role))
                if role == "no-caption":
                    report["noCaption"] += 1
                else:
                    report["candidates"].append(dict(resource=info.filename, template=role,
                                                     xmlSha256=digest))
            report["sharedStylesWithoutCaption"] = shared_command_styles(windows)
            return report
    return dict(error="no readable skin")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("inventory", type=Path)
    parser.add_argument("report", type=Path)
    parser.add_argument("--previous", type=Path, help="Limit to the previous report's matched digests")
    args = parser.parse_args()
    groups = json.loads(args.inventory.read_text("utf-8-sig"))["unresolvedGroups"]
    if args.previous:
        previous = json.loads(args.previous.read_text("utf-8-sig"))
        wanted = {item["sha256"].lower() for item in previous["matched"]}
        groups = [group for group in groups if group["sha256"].lower() in wanted]
        if len(groups) != len(wanted):
            parser.error("Prior matches and inventory disagree")
    result = dict(scope="previousMatches" if args.previous else "unresolvedGroups",
                  groups=len(groups), checkedNames=sorted(CAPTION_NAMES),
                  unreadable=[], matched=[])
    for group in groups:
        digest = group["sha256"].lower()
        for name in group["paths"]:
            path = Path(name)
            try:
                if not path.is_file() or path.stat().st_size > 512 * 1024 * 1024:
                    continue
                raw = path.read_bytes()
            except OSError:
                continue
            if hashlib.sha256(raw).hexdigest() != digest:
                continue
            if all(marker in raw for marker in TYPES):
                result["matched"].append(dict(sha256=digest, machine=group["machine"], **read_skin(raw)))
            break
        else:
            result["unreadable"].append(digest)
    args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", "utf-8")


if __name__ == "__main__":
    main()
