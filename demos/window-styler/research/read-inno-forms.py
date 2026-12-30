"""Inspect 5.5.0, 5.5.7, 6.3.0, 6.4.0.1 and 6.7.0 Inno wizard resources without running setup."""
import argparse
from collections import Counter
from hashlib import sha256
import json
import lzma
import mmap
from pathlib import Path
import runpy
import struct
import tempfile
from zlib import crc32


HERE = Path(__file__).resolve().parent
FOLDER = HERE.parent / "out/framework-inventory-20261212/directory-supplement"
Form = runpy.run_path(str(HERE / "read-vcl-titles.py"))["Form"]
reader = runpy.run_path(str(HERE / "read-title-resources.py"))["reader"]
image = runpy.run_path(str(HERE / "read-runtime-roles.py"))["image"]


def require(success, what):
    if not success:
        raise ValueError(what)


ANSI_550 = b"Inno Setup Setup Data (5.5.0)\0"
UNICODE_557 = b"Inno Setup Setup Data (5.5.7) (u)\0"


def loader_offsets(source):
    # The offset table points separately to the wizard image and the application
    # payload. Do not decompress, list or write any of the payload.
    offset = source.find(b"rDlPtS\xcd\xe6\xd7{\x0b*")
    require(0 <= offset <= len(source) - 44, "missing loader table")
    if source[offset + 12] == 2:
        require(offset + 64 <= len(source), "short v2 offset table")
        version, end, wizard, size, expected, header, payload, _, check = struct.unpack_from(
            "<IQQIIQQII", source, offset + 12)
        require(version == 2 and crc32(source[offset:offset + 60]) == check and
                offset < payload < header < wizard < end <= len(source) and
                source[header:header + 64].startswith(b"Inno Setup Setup Data (6.7.0)\0"), "v2 offset table")
        return header, wizard, end, size, expected
    version, end, wizard, size, expected, header, payload, check = struct.unpack_from("<8I", source, offset + 12)
    require(version == 1 and crc32(source[offset:offset + 40]) == check, "offset table")
    require(offset < payload < header < wizard < end <= len(source) and
            source[header:header + 64].startswith((ANSI_550, UNICODE_557, b"Inno Setup Setup Data (6.3.0)\0",
                                                    b"Inno Setup Setup Data (6.4.0.1)\0")), "loader format")
    return header, wizard, end, size, expected


def read_block(source, start, limit, max_output, wide=False):
    layout = struct.Struct("<IQB" if wide else "<IIB")
    crc, stored, compressed = layout.unpack_from(source, start)
    end = start + layout.size + stored
    require(compressed in (0, 1) and end <= limit and stored <= 8 << 20 and
            crc32(source[start + 4:start + layout.size]) == crc, "block header")
    stream = bytearray()
    for pos in range(start + layout.size, end, 4100):
        chunk = source[pos + 4:min(pos + 4100, end)]
        require(chunk and crc32(chunk) == struct.unpack_from("<I", source, pos)[0], "chunk CRC")
        stream.extend(chunk)
    if not compressed:
        require(len(stream) <= max_output, "stored length")
        return stream, end
    props, dictionary = struct.unpack_from("<BI", stream)
    require(props == 0x5d and 4096 <= dictionary <= 64 << 20, "LZMA properties")
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[
        dict(id=lzma.FILTER_LZMA1, lc=3, lp=0, pb=2, dict_size=dictionary)])
    data = bytearray(decoder.decompress(stream[5:], max_length=max_output + 1))
    require(decoder.eof and not decoder.unused_data and len(data) <= max_output, "block length")
    return data, end


def matches_languages(raw, pos, count, unicode_557=False, modern=None, language_ids=None):
    # Unicode language records omit the ANSI code page. Confirm every
    # message signature and the final right-to-left Boolean.
    signature = b"Inno Setup Messages (5.5.3) (u)\0" if unicode_557 else b"Inno Setup Messages (5.5.0)\0"
    tail = 21 if unicode_557 else 25
    strings = 6
    if modern:
        messages = {"6.3.0": "6.0.0", "6.4.0.1": "6.4.0", "6.7.0": "6.5.0"}[modern]
        signature = f"Inno Setup Messages ({messages}) (u)\0".encode("ascii")
        if modern == "6.7.0":
            strings, tail = 4, 19
    for _ in range(count):
        for field in range(strings + 4):
            if pos + 4 > len(raw):
                return False
            size, = struct.unpack_from("<I", raw, pos)
            pos += 4
            if pos + size > len(raw) or (unicode_557 and field < strings and size % 2):
                return False
            if field == strings and not raw.startswith(signature, pos, pos + size):
                return False
            pos += size
        if pos + tail > len(raw) or raw[pos + tail - 1] > 1:
            return False
        if language_ids is not None:
            language_ids.append(struct.unpack_from("<H" if modern == "6.7.0" else "<I", raw, pos)[0])
        pos += tail
    return True


def modern_options(source, offsets, version):
    header, wizard, *_ = offsets
    wide = version == "6.7.0"
    start = header + 64
    if wide:
        # Shared.Struct.pas: CRC followed by a packed TSetupEncryptionHeader.
        metadata = source[start + 4:start + 53]
        require(crc32(metadata) == struct.unpack_from("<I", source, start)[0] and
                metadata[0] == 0, "unsupported encryption header")
        start += 53
    raw, _ = read_block(source, start, wizard, 8 << 20, wide)
    pos = 0
    strings = 39 if wide else 32
    for field in range(strings + 4):
        size, = struct.unpack_from("<I", raw, pos)
        pos += 4 + size
        require(pos <= len(raw) and (field >= strings or size % 2 == 0), "header field")
    languages, = struct.unpack_from("<i", raw, pos)
    # Entry counts, version pair, wizard appearance and password metadata,
    # extra space and slice count. Check the boundary against all languages.
    # 6.4 removed the background colors and window flags, and replaced
    # the old password hash and salt with a test value, KDF data and nonce.
    fields, flag_bytes = {
        "6.3.0": (16 * 4 + 20 + 8 + 10 + 28, 7),
        "6.4.0.1": (16 * 4 + 20 + 10 + 4 + 16 + 4 + 24, 6),
        "6.7.0": (17 * 4 + 20 + 8 + 2 + 24 + 3, 8),
    }[version]
    pos += fields + 8
    ids = []
    slices, _, _, privilege, overrides, dialog, detection = struct.unpack_from("<i6B", raw, pos)
    require(0 < languages <= 1024 and slices > 0 and privilege <= 3 and overrides <= 3 and
            dialog <= 2 and detection <= 2 and
            matches_languages(raw, pos + 21 + flag_bytes, languages, True, version, ids),
            "modern language boundary")
    flags = int.from_bytes(raw[pos + 21:pos + 21 + flag_bytes], "little")
    if wide:
        style = dict(wizardBorderStyled=bool(flags & (1 << 38)))
    elif version == "6.4.0.1":
        style = dict(wizardResizable=bool(flags & (1 << 42)), languageIDs=ids,
                     languageDetection=("ui", "locale", "none")[detection])
    else:
        style = dict(wizardResizable=bool(flags & (1 << 47)), windowVisible=bool(flags & (1 << 5)))
    return dict(**style, languages=languages, privilegesRequired=("none", "power-user", "administrator", "lowest")[privilege],
                commandLineOverride=bool(overrides & 1), dialogOverride=bool(overrides & 2),
                showLanguageDialog=("yes", "no", "auto")[dialog])


def window_options(source, offsets, *, startup=False):
    header, wizard, *_ = offsets
    unicode_557 = source[header:header + 64].startswith(UNICODE_557)
    require(unicode_557 or source[header:header + 64].startswith(ANSI_550), "unsupported wizard format")
    raw, _ = read_block(source, header + 64, wizard, 8 << 20)
    pos = 0
    # Skip the length-prefixed fields, including script data, without
    # interpreting or emitting any of their contents.
    # 5.5.6 added SetupMutex before the four byte-string fields.
    strings = 28 if unicode_557 else 27
    for field in range(strings + 4):
        length, = struct.unpack_from("<I", raw, pos)
        pos += 4 + length
        require(pos <= len(raw) and (not unicode_557 or field >= strings or length % 2 == 0),
                "setup header string")
    # ANSI lead-byte set, entry counts, version pair, colors, password
    # metadata, disk space, slice count, ten one-byte fields, display size.
    if not unicode_557:
        pos += 32
    languages, = struct.unpack_from("<i", raw, pos)
    pos += 16 * 4 + 2 * 10 + 2 * 4
    if unicode_557:
        # ImageAlphaFormat replaces the older wizard background color.
        require(raw[pos] <= 2, "wizard alpha format")
        pos += 1
    else:
        pos += 4
    pos += 20 + 8 + 8
    slices, = struct.unpack_from("<i", raw, pos)
    pos += 4
    require(0 < languages <= 1024 and 0 < slices and pos + 10 + 8 + 6 <= len(raw), "header layout")
    fields = raw[pos:pos + 10]
    require(all(value <= bound for value, bound in zip(fields, (2, 2, 3, 2, 2, 4, 15, 15, 2, 2))),
            "option field out of range")
    pos += 10 + 8
    # The 5.5.0 identifier also occurs with one extra byte before the
    # flags (innoextract src/setup/header.cpp, 5.5.0.1). Only report the
    # fields preceding the first language when the boundary is unique.
    variants = (0,) if unicode_557 else (0, 1)
    matches = [extra for extra in variants if matches_languages(raw, pos + extra + 6, languages, unicode_557)]
    require(len(matches) == 1, "ambiguous setup language boundary")
    pos += matches[0]
    flags = int.from_bytes(raw[pos:pos + 6], "little")
    require(flags < 1 << 47, "unknown header flags")
    if startup:
        # Packed TSetupHeader (Struct.pas) after SlicesPerDisk. The loader
        # may be asInvoker even though the wizard requests elevation.
        privilege = ("none", "power-user", "administrator", "lowest")[fields[2]]
        language = ("yes", "no", "auto")[fields[3]]
        return dict(privilegesRequired=privilege, showLanguageDialog=language,
                    languageDetection=("ui", "locale", "none")[fields[4]],
                    languages=languages, languageChoicePossible=languages > 1 and language != "no",
                    startupPromptDisabled=bool(flags & 1), windowVisible=bool(flags & (1 << 5)))
    return dict(languagesChecked=languages, extraHeaderBytes=matches[0], flagsHex=raw[pos:pos + 6].hex(),
                startupPromptDisabled=bool(flags & 1), windowVisible=bool(flags & (1 << 5)),
                windowShowCaption=bool(flags & (1 << 6)), windowResizable=bool(flags & (1 << 7)),
                allowCancelDuringInstall=bool(flags & (1 << 33)))


def setup_data(source, offsets):
    _, wizard, end, size, expected = offsets
    wide = source[offsets[0]:offsets[0] + 64].startswith(b"Inno Setup Setup Data (6.7.0)")
    require(0 < size <= 8 << 20 and source[wizard + (12 if wide else 8)] == 1, "wizard block")
    data, block_end = read_block(source, wizard, end, size, wide)
    require(block_end == end and len(data) == size, "wizard length")
    # Undo the stream's 24-bit relative-address filter for the image CRC.
    pos = 0
    while pos + 4 < size:
        if data[pos] not in (0xe8, 0xe9):
            pos += 1
            continue
        pos += 5
        if data[pos - 1] in (0, 255):
            value = (int.from_bytes(data[pos - 4:pos - 1], "little") - pos) & 0xffffff
            data[pos - 4:pos - 1] = value.to_bytes(3, "little")
            if value & 0x800000:
                data[pos - 1] ^= 255
    require(crc32(data) == expected, "wizard CRC")
    return data


def describe_header(source, offsets, *, startup=False):
    header = offsets[0]
    version = source[header:header + 64].split(b"(", 1)[1].split(b")", 1)[0].decode("ascii")
    if version in ("6.3.0", "6.4.0.1", "6.7.0"):
        return version, modern_options(source, offsets, version)
    if source[header:header + 64].startswith(UNICODE_557):
        version = "5.5.7 (u)"
    return version, window_options(source, offsets, startup=startup)


def read_forms(path, digest):
    require(0 < image(path) <= 2 << 30, "input size")
    with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as source:
        require(sha256(source).hexdigest() == digest, "inventory mismatch")
        return mapped_forms(source)


def mapped_forms(source):
    offsets = loader_offsets(source)
    version, options = describe_header(source, offsets)
    forms = {}

    def consume(_, raw):
        form = Form(raw)
        item = form.describe()
        item["components"] = dict(Counter(x["component"] for x in form.layout))
        item["ownerDrag"] = any(x.get("dragsOwner") for x in form.layout)
        hierarchy = [(node["component"], node["parent"]) for node in form.layout]
        key = item["properties"]["rootClass"]
        require(key not in forms, "duplicate wizard form")
        forms[key] = (sha256(raw).hexdigest(), item, hierarchy)

    with tempfile.TemporaryDirectory() as temp:
        resource = Path(temp) / "forms.data"
        resource.write_bytes(setup_data(source, offsets))
        result = reader(consume)(resource)
    require(not result.get("error") and not result["warnings"] and forms and
            len(forms) == result["templates"]["streamed-form"], result)
    return version, options, forms, result["templates"]


def compare(inventory, batch, output):
    original = json.loads((FOLDER / "inno-forms.json").read_bytes())["records"][0]
    digest = original["sha256"]
    ref = next(r for r in inventory["records"] if r["sha256"] == digest)
    version, options, base, _ = read_forms(Path(ref["paths"][0]), digest)
    require(version == "5.5.0" and options == original["windowOptions"] and
            sorted(item[0] for item in base.values()) == original["forms"], "reference changed")
    records = []
    for row in json.loads(batch.read_bytes())["records"]:
        if "Inno Setup Setup Data" not in row.get("markers", []):
            continue
        version, options, forms, _ = read_forms(Path(row["path"]), row["sha256"])
        summary = []
        for key, (resource, title, nodes) in forms.items():
            old = base.get(key)
            summary.append(dict(root=key, digest=resource, reference=old[0] if old else None,
                                sameResource=bool(old and resource == old[0]),
                                sameHierarchy=bool(old and nodes == old[2]),
                                sameTitleProperties=bool(old and title == old[1]), components=len(nodes),
                                directChildren=[name for name, parent in nodes if parent == 0]))
        records.append(dict(sha256=row["sha256"], version=version, imageCRC=True,
                            options=options, forms=summary, missing=sorted(base.keys() - forms.keys())))
    require(records, "no wizard images")
    report = dict(scope="Static wizard header, VCL title properties and component hierarchy only.",
                  reference=digest, records=records)
    with output.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    print("Compared wizard images:", len(records))


def startup_flow(inventory, batch, output):
    """Compare startup settings without launching installers or unpacking application payloads."""
    known = json.loads((FOLDER / "inno-forms.json").read_bytes())["records"]
    wanted = {r["sha256"] for r in known}
    groups = {r["sha256"]: r["paths"][:] for r in inventory["records"] if r["sha256"] in wanted}
    require(groups.keys() == wanted, "missing reference entries")
    for row in json.loads(batch.read_bytes())["records"]:
        if "Inno Setup Setup Data" in row.get("markers", []):
            paths = groups.setdefault(row["sha256"], [])
            if row["path"] not in paths:
                paths.append(row["path"])
    records = []
    for digest, paths in groups.items():
        data = Path(paths[0]).read_bytes()
        require(sha256(data).hexdigest() == digest, "changed input")
        offsets = loader_offsets(data)
        version, options = describe_header(data, offsets, startup=True)
        records.append(dict(sha256=digest, version=version, pathCount=len(paths),
                            **options))
    with output.open("x", encoding="utf-8") as stream:
        json.dump(dict(scope="Static startup header per distinct installer. No code executed, no window inferred.",
                       records=records), stream, indent=2)
        stream.write("\n")
    print("Startup groups:", len(records))


def inspect_paths(paths, output):
    groups = {}
    for path in dict.fromkeys(path.resolve(strict=True) for path in paths):
        require(0 < image(path) <= 2 << 30, "input size")
        with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as source:
            digest = sha256(source).hexdigest()
            if digest not in groups:
                version, options, forms, _ = mapped_forms(source)
                groups[digest] = dict(sha256=digest, paths=[], version=version, options=options,
                                      forms=[dict(sha256=key, properties=item["properties"], hierarchy=nodes)
                                             for key, item, nodes in forms.values()])
        groups[digest]["paths"].append(str(path))
    with output.open("x", encoding="utf-8") as stream:
        json.dump(dict(scope="Static wizard resources only. No installers launched.",
                       records=list(groups.values())), stream, ensure_ascii=False, indent=2)
        stream.write("\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compare", nargs=2, type=Path, metavar=("INVENTORY", "REPORT"))
    mode.add_argument("--startup", nargs=2, type=Path, metavar=("INVENTORY", "REPORT"))
    mode.add_argument("--inspect", type=Path, nargs="+", metavar="INSTALLER")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.inspect:
        if not args.output:
            parser.error("--inspect requires --output")
        return inspect_paths(args.inspect, args.output)
    if args.output:
        parser.error("--output requires --inspect")
    inventory = json.loads((FOLDER / "ui-entrypoints.json").read_bytes())
    if args.startup:
        return startup_flow(inventory, *args.startup)
    if args.compare:
        return compare(inventory, *args.compare)
    proof = json.loads((FOLDER / "title-family-proof.json").read_text(encoding="utf-8-sig"))
    wanted = {r["sha256"] for r in proof["groups"] if r["kind"] == "Inno Setup loader"
              and r["evidence"]["dataAndMessages"] == "5.5.0"}
    forms, records = {}, []
    for row in inventory["records"]:
        digest = row["sha256"]
        if digest not in wanted:
            continue
        version, options, entries, resources = read_forms(Path(row["paths"][0]), digest)
        require(version == "5.5.0", "expected ANSI reference inventory")
        keys = []
        for key, item, _ in entries.values():
            forms[key] = item
            keys.append(key)
        records.append(dict(sha256=digest, pathCount=len(row["paths"]), imageCRC=True,
                            resources=resources, forms=sorted(keys), windowOptions=options))
    require(wanted and wanted == {r["sha256"] for r in records}, "missing groups")
    summary = dict(groups=len(records), paths=sum(r["pathCount"] for r in records),
                   resources=sum(len(r["forms"]) for r in records), unique=len(forms),
                   kinds=dict(Counter(r["kind"] for r in forms.values())))
    report = dict(inventoryTime=inventory["inventoryTime"], summary=summary, records=records,
                  templates=forms, scope="ANSI 5.5.0 header flags and static VCL resources only. Runtime windows unverified.")
    (FOLDER / "inno-forms.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(summary)


if __name__ == "__main__":
    main()
