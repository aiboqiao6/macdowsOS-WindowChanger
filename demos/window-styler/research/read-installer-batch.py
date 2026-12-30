"""Read a flat directory of installer entry points and compare native wizard layouts."""
from hashlib import file_digest
from pathlib import Path
import json
import runpy
import struct
import sys

here = Path(__file__).resolve().parent
out = here.parent / "out"
image = runpy.run_path(str(here / "read-runtime-roles.py"))["image"]
layouts = runpy.run_path(str(here / "read-dialog-layouts.py"))


def canonical(controls):
    # Noninteractive separators use IDC_STATIC (-1). Standard templates
    # store it as WORD, extended templates as DWORD. Keep real IDs intact.
    return sorted([0xffffffff if cid == 0xffff and kind == "static" and flags == 16 else cid, kind, flags]
                  for cid, kind, flags in controls)


def inspect(path, references):
    matches = []
    def dialog(_, raw):
        controls = []
        info = layouts["describe"](raw, controls=controls)
        if info["frame"] != "system-caption+min":
            return
        extended = raw.startswith(b"\x01\x00\xff\xff")
        style, = struct.unpack_from("<I", raw, 12 if extended else 0)
        pos = 26 if extended else 18
        signature = sorted([cid, kind, flags & 31] for cid, kind, flags in controls)
        safe = (info["host"] == "#32770" and raw[pos:pos+4] == bytes(4) and not info["ownerDrawButtons"])
        # DS_FIXEDSYS changes font selection only. Compare title roles
        # separately from the strict dialog signature.
        known = [r["resource"] for r in references if safe and int(r["style"], 16) == style and
                 r["controls"] == signature]
        same = [r["resource"] for r in references if safe and
                (int(r["style"], 16) ^ style) in (0, 8) and
                canonical(r["controls"]) == canonical(signature)]
        matches.append(dict(style=hex(style), controls=signature, known=known, sameTitleRole=same))
    resources = layouts["resources"]["reader"](on_dialog=dialog)(path)
    return dict(resources=resources, comparisons=matches)


def scan(folder):
    references = json.loads((out / "nsis-frame1/templates/resources.json").read_bytes())["groups"]
    inno = {r["sha256"]: r["version"] for r in json.loads((out / "inno-refresh1/headers.json").read_bytes())["records"]}
    groups = {}
    for path in sorted(folder.glob("*.exe")):
        size = image(path)
        with path.open("rb") as stream:
            data = stream.read(2 << 20)
            stream.seek(0)
            digest = file_digest(stream, "sha256").hexdigest()
        if digest in groups:
            groups[digest]["paths"].append(str(path))
            continue
        pe, = struct.unpack_from("<I", data, 60)
        if not data.startswith(b"MZ") or not data.startswith(b"PE\0\0", pe):
            raise ValueError(path)
        subsystem, = struct.unpack_from("<H", data, pe + 24 + 68)
        row = groups[digest] = dict(paths=[str(path)], sha256=digest, size=size, subsystem=subsystem)
        if digest in inno:
            row["inno"] = inno[digest]
        elif b"\xef\xbe\xad\xdeNullsoftInst" in data:
            row["nsis"] = inspect(path, references)
        else:
            row["resources"] = layouts["resources"]["reader"]()(path)
    return dict(scope="Flat EXE batch only, grouped by digest. Resource hints only, no programs executed.",
                paths=sum(len(r["paths"]) for r in groups.values()), distinct=len(groups), records=list(groups.values()))


if __name__ == "__main__":
    result = scan(Path(sys.argv[1]).absolute())
    with Path(sys.argv[2]).open("x", encoding="utf8") as output:
        json.dump(result, output, ensure_ascii=False, indent=2)
        output.write("\n")
    for r in result["records"]:
        print(Path(r["paths"][0]).name, r["subsystem"], r.get("inno", ""),
              [d["known"] for d in r.get("nsis", {}).get("comparisons", [])],
              r.get("resources", {}).get("templates", {}))
