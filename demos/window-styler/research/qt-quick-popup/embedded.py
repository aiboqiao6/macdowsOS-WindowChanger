"""Inventory Qt RCC v2/3 tables with contiguous data, names and tree. No code is loaded."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

NODE = struct.Struct(">IHIIQ")
ROOT = re.compile(rb"\0{5}\x02.{4}\0\0\0\x01\0{8}", re.S)
MARKERS = re.compile(r"\b(?:WindowChrome|captionButtonRect|captionRect|FramelessWindowHint|windowTitleBar|"
                     r"PART_TitleBar|windowControls|PART_CaptionButtons|titleBarItem|titleBarContent|"
                     r"closeIndicator|startSystemMove|minimizeButton|maximizeButton|closeButton|"
                     r"minButton|maxButton|titleBar|showMinimized|showMaximized|NonClientAreaItem)\b")
LIMIT = 8 * 1024 * 1024


def tables(data):
    for match in ROOT.finditer(data):
        root = match.start()
        nodes = []
        count = 1
        while len(nodes) < count <= min(65536, (len(data) - root) // NODE.size):
            node = NODE.unpack_from(data, root + len(nodes) * NODE.size)
            nodes.append(node)
            _, flags, size, offset, _ = node
            if flags == 2:
                if offset < len(nodes) or offset + size > 65536:
                    break
                count = max(count, offset + size)
            elif flags not in (0, 1, 4):
                break
        else:
            if len(nodes) == count and count > 2:
                yield root, nodes


def names_for(data, root, nodes):
    offsets = sorted(set(row[0] for row in nodes[1:]))
    if len(offsets) < 2 or offsets[0] or offsets[-1] >= root:
        return
    first = struct.pack(">H", (offsets[1] - 6) // 2) if 8 <= offsets[1] <= 518 else None
    if not first:
        return
    end = root - offsets[-1]
    start = max(0, end - 550)
    while (base := data.find(first, start, end)) >= 0:
        start = base + 1
        names = {}
        pos = base
        for off in offsets:
            if pos != base + off or pos + 6 > root:
                break
            length, expected = struct.unpack_from(">HI", data, pos)
            pos += 6
            if not 0 < length <= 255 or pos + 2 * length > root:
                break
            raw = data[pos:pos + 2 * length]
            pos += len(raw)
            h = 0
            for (ch,) in struct.iter_unpack(">H", raw):
                h = (h << 4) + ch
                h = (h ^ ((h & 0xf0000000) >> 23)) & 0x0fffffff
            if h != expected:
                break
            names[off] = raw.decode("utf-16-be", "replace")
        else:
            if 0 <= root - pos < 32:
                return base, names


def blocks(data, end, nodes):
    offsets = sorted({row[3] for row in nodes if row[1] != 2})
    if len(offsets) < 2 or offsets[0] or offsets[1] < 4 or offsets[-1] >= end:
        return
    start = max(0, end - offsets[-1] - LIMIT)
    first = struct.pack(">I", offsets[1] - 4)
    while (base := data.find(first, start, end - offsets[-1])) >= 0:
        start = base + 1
        pos = base
        for offset in offsets:
            if pos != base + offset or pos + 4 > end:
                break
            pos += 4 + struct.unpack_from(">I", data, pos)[0]
        else:
            if 0 <= end - pos < 32:
                return base


def scan(path, report, visit=None):
    data = path.read_bytes()
    info = dict(file=str(path), trees=0, qml=0, unreadable=0)
    report["images"].append(info)
    if b"\0.\0q\0m\0l" not in data:
        return
    for root, nodes in tables(data):
        result = names_for(data, root, nodes)
        if not result:
            continue
        start, names = result
        base = blocks(data, start, nodes)
        if base is None:
            continue
        info["trees"] += 1
        for name, flags, _, offset, _ in nodes:
            if flags == 2 or not names[name].endswith(".qml"):
                continue
            pos = base + offset
            size = struct.unpack_from(">I", data, pos)[0]
            raw = data[pos + 4:pos + 4 + size]
            try:
                if flags == 1:
                    decoder = zlib.decompressobj()
                    body = decoder.decompress(raw[4:], LIMIT + 1)
                    if not decoder.eof or len(body) != int.from_bytes(raw[:4], 'big'):
                        raise ValueError
                elif flags == 0 and size <= LIMIT:
                    body = raw
                else:
                    raise ValueError
                text = body.decode("utf-8-sig")
            except (ValueError, zlib.error):
                info["unreadable"] += 1
                continue
            info["qml"] += 1
            digest = hashlib.sha256(body).hexdigest()
            report["hashes"].add(digest)
            if visit:
                visit(digest, text)
            text = re.sub(r"/\*[\s\S]*?\*/|(?<!:)//[^\r\n]*", "", text)
            markers = sorted(set(MARKERS.findall(text)))
            if markers:
                group = report["candidates"].setdefault(digest, dict(markers=markers, sources=[]))
                group["sources"].append(dict(file=str(path), name=names[name]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("versions", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--libraries", action="store_true",
                        help="Only DLLs in the inventoried Qt runtime, library, plugin and QML trees")
    args = parser.parse_args()
    report = dict(images=[], hashes=set(), candidates={}, errors=[],
                  scope="Known Qt executable paths only. Contiguous RCC tables with validated name hashes and blob lengths. No DLLs, compiled-only QML or runtime behavior inferred.")
    targets = {Path(a["file"]).parent / a["executable"] for a in json.loads(args.versions.read_text(encoding="utf-8-sig"))}
    if args.libraries:
        roots = {target.parent for target in targets}
        for folder in list(roots):
            if folder.name.lower() == "bin":
                roots.update(folder.parent / item for item in ("lib", "plugins", "qml")
                             if (folder.parent / item).is_dir())
        targets = {dll for folder in roots for dll in folder.rglob("*.dll") if dll.is_file()}
        report.update(roots=sorted(map(str, roots)), scope="Adjacent DLLs only. Contiguous RCC tables. "
                      "Compiled-only QML, separated tables and runtime behavior are not inferred.")
    for target in sorted(targets):
        try:
            scan(target, report)
        except OSError as error:
            report["errors"].append(str(error))
    if args.libraries:
        report["inspected"] = len(report["images"])
        report["images"] = [entry for entry in report["images"] if entry["trees"]]
    report["unique"] = len(report.pop("hashes"))
    args.output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
