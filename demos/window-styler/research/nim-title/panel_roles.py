"""Associate shared skin styles with the x64 MSVC control or window that looks up the ID."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from pe_inspect import PE


def reviewed_callbacks(pe, digest, references):
    # These function references are evidence for one reviewed build, not
    # matching rules for an adapter. The page-file form caches its button
    # before registering the handler later in the same method.
    if digest != "6fcac6d385d747efb54c7cb6dc4cb45eaae3cc030fe89e0ba7cac48fa2f2a42f":
        return
    paths = {
        0xc2764: (0xc395c, 0xc3c25),
        0x14e948: (0x14ff04, 0x15027a),
        0x1c60d4: (0x1c6d4c, 0x1c6911),
        0x1c80bc: (0x1c8ccc, 0x1c6911),
        0x1cad0c: (0x1cba8c, 0x1cb91d),
        0x1cdc78: (0x1cf7f0, 0x1cf809),
        0x1d43c0: (0x1d51c8, 0x1d5136),
        0x1d6ef4: (0x1d7b14, 0x1d7b06),
        0x1daa6c: (0x1dc468, 0x1dc0e1),
        0x1dfa64: (0x1e05d8, 0x1c6911),
        0x1e2660: (0x1e3684, 0x1e3713),
        0x1f2824: (0x1f2fe4, 0x1f2fef),
    }
    image = pe.image
    start, size = pe.directories[3]
    ends = {a: z for a, z, _ in struct.iter_unpack("<III", image[start:start + size])}
    for item in references:
        entry = int(item["function"], 16)
        if entry not in paths:
            continue
        handler, call = paths.pop(entry)
        if not any(i + 7 + struct.unpack_from("<i", image, i + 3)[0] == handler
                   for i in range(entry, ends[entry]) if image[i:i+3] == bytes.fromhex("48 8d 05")):
            raise ValueError("Reviewed callback is no longer in the initialization method")
        if item["names"] == ["msg_cls_btn"]:
            if image[call:call+6] != bytes.fromhex("ff 90 70 02 00 00"):
                raise ValueError("Unexpected Box removal slot")
            action = "pass panel to container slot 78 (Box::Remove at 0x2019a4)"
        else:
            if image[call] != 0xe8 or call + 5 + struct.unpack_from("<i", image, call+1)[0] != 0x2072fc:
                raise ValueError("Unexpected toast visibility call")
            action = "set item visibility false (0x2072fc)"
        item["reviewed"] = dict(handler=hex(handler), call=hex(call), action=action)
    if paths:
        raise ValueError("Missing reviewed control types")


def inspect(pe, matches):
    if not pe.is64:
        raise ValueError("Expected the x64 MSVC skin host")
    image = pe.image

    def word(pos):
        return struct.unpack_from("<I", image, pos)[0]

    def address(pos):
        return struct.unpack_from("<Q", image, pos)[0]

    base = address(word(0x3c) + 48)
    start, size = pe.directories[3]
    functions = {word(i): word(i + 4) for i in range(start, start + size, 12)}
    names = {item["name"] for item in matches} | {"notify_layer", "window_layer"}
    targets = {image.index(name.encode("utf-16-le") + b"\0\0"): name for name in names}
    _, begin, length, *_ = next(s for s in pe.sections if s[0] == ".rdata")
    end = begin + length
    result = []
    for match in re.compile(rb"\x01\0\0\0").finditer(image, begin, end):
        loc = match.start()
        # Primary CompleteObjectLocator with a self-relative reference.
        if word(loc + 20) != loc or word(loc + 4) != 0:
            continue
        hierarchy = word(loc + 16)
        bases = []
        for i in range(word(hierarchy + 8)):
            descriptor = word(word(hierarchy + 12) + 4 * i)
            name = word(descriptor) + 16
            bases.append(image[name:image.index(0, name)].decode("ascii"))
        box = ".?AVBox@ui@@" in bases
        frame = ".?AVWindowImplBase@ui@@" in bases
        if not (box or frame):
            continue
        ref = image.find(struct.pack("<Q", base + loc), begin, end)
        if ref < 0:
            continue
        # Only consider the two reviewed primary initialization slots.
        slot = 4 if box else 9
        entry = address(ref + 8 * (slot + 1)) - base
        if entry not in functions:
            continue
        found = set()
        for ins in re.compile(rb"[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]").finditer(
                image, entry, functions[entry]):
            target = (ins.end() + 4 + word(ins.end())) & 0xffffffff
            if target in targets:
                found.add(targets[target])
        if found:
            result.append(dict(owner=bases[0], role="Box" if box else "WindowImplBase",
                               slot=slot, function=hex(entry), names=sorted(found)))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("contracts", type=Path)
    parser.add_argument("styles", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    contracts = json.loads(args.contracts.read_text("utf-8-sig"))
    skins = json.loads(args.styles.read_text("utf-8-sig"))["matched"]
    reports = []
    for skin in skins:
        items = skin["sharedStylesWithoutCaption"]
        if not items or skin["machine"] != "Amd64":
            continue
        file = next(item for item in contracts if item["sha256"].lower() == skin["sha256"])
        pe = PE(file["path"])
        if hashlib.sha256(pe.raw).hexdigest() != skin["sha256"]:
            raise ValueError("Image differs from the reviewed skin report")
        references = inspect(pe, items)
        reviewed_callbacks(pe, skin["sha256"], references)
        reports.append(dict(sha256=skin["sha256"], references=references))
    args.output.write_text(json.dumps(reports, indent=2) + "\n", "utf-8")
