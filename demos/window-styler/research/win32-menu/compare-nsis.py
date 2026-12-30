"""Match NSIS outer dialogs in a portable inventory to verified wizard resources. No code execution."""
import hashlib
import json
from pathlib import Path
import runpy
import struct
import sys

layout = runpy.run_path(str(Path(__file__).resolve().parents[1] / "read-dialog-layouts.py"))


def signature(raw):
    controls = []
    info = layout["describe"](raw, controls=controls)
    if not info["frame"].startswith("system-caption"):
        return None
    extended = raw.startswith(b"\x01\x00\xff\xff")
    offset = 26 if extended else 18
    style, = struct.unpack_from("<I", raw, 12 if extended else 0)
    ex, = struct.unpack_from("<I", raw, 8 if extended else 4)
    return dict(frame=info["frame"], host=info["host"], style=hex(style), ex=hex(ex),
                defaultMenuAndClass=raw[offset:offset+4] == bytes(4),
                controls=sorted((cid, kind, flags & 31) for cid, kind, flags in controls))


def wizard_role(key):
    # Same direct controls as PageWizardBody. Decorative statics vary by release.
    controls = key["controls"]
    buttons = sorted((cid, kind) for cid, cls, kind in controls if cls == "button")
    labels = [(cid, kind) for cid, cls, kind in controls if cls == "static"]
    if (key["defaultMenuAndClass"] and key["style"] in ("0x80ca0840", "0x80ca0848")
            and key["ex"] in ("0x0", "0x7000") and buttons == [(1, 0), (2, 0), (3, 0)]
            and len(labels) + 3 == len(controls) and (1018, 4) in labels
            and sum(cid == 1018 for cid, _ in labels) == sum(cid == 1028 for cid, _ in labels) == 1):
        return {3: "classic", 11: "modern"}.get(len(labels))


def compare(folder, verified, roots, mfc):
    index = json.loads((folder / "groups.json").read_bytes())
    large = json.loads((folder / "large.json").read_bytes())
    inputs = [(digest, row["size"], row["files"], False) for digest, row in index["records"].items()
              if "NullsoftInst" in row["markers"]]
    inputs.extend((row["first2MiBSha256"].lower(), row["bytes"],
                   [(index["roots"].index(row["root"]), row["name"])], True)
                  for row in large if "NullsoftInst" in row["markers"])
    wanted = {(root, name.lower(), size) for _, size, files, _ in inputs for root, name in files}
    paths = {}
    for i, root in enumerate(roots):
        for path in root.rglob("*.exe"):
            key = (i, path.name.lower(), path.stat().st_size)
            if key in wanted:
                paths.setdefault(key, []).append(path)
    templates = {p.name: signature(p.read_bytes()) for p in sorted(verified.glob("dialog-*.bin"))}
    assert templates and all(templates.values())
    stock = json.loads(mfc.read_bytes())["roles"]
    report = []
    for digest, size, files, prefix in inputs:
        entry = dict(digest=digest, prefixOnly=prefix, bytes=size, dialogs=[])
        report.append(entry)
        for i, name in files:
            for path in paths.get((i, name.lower(), size), []):
                with path.open("rb") as stream:
                    header = stream.read(2 << 20)
                    h = hashlib.sha256(header)
                    if not prefix:
                        for block in iter(lambda: stream.read(1 << 20), b""):
                            h.update(block)
                if h.hexdigest() != digest:
                    continue
                entry["name"] = name
                entry["signature"] = b"\xef\xbe\xad\xdeNullsoftInst" in header

                def dialog(_, raw):
                    key = signature(raw)
                    if not key:
                        return
                    match = next((name for name, template in templates.items() if key == template), None)
                    if entry["signature"]:
                        role = wizard_role(key)
                        item = dict(wizard=role, exact=match)
                        if not match or not role:
                            item["template"] = key
                    else:
                        controls = []
                        layout["describe"](raw, controls=controls)
                        index_match = next((n for n, row in enumerate(stock, 1)
                                            if row["style"] == key["style"] and row["host"] == key["host"]
                                            and row["controls"] == sorted(map(list, controls))), None)
                        item = dict(previousDialog=index_match) if index_match else dict(template=key)
                    entry["dialogs"].append(item)

                result = layout["resources"]["reader"](on_dialog=dialog)(path)
                if result.get("error") or result["warnings"]:
                    entry["issues"] = result
                break
            if "name" in entry:
                break
    (folder / "nsis-roles.json").write_text(json.dumps(report, indent=2, ensure_ascii=False)+"\n", encoding="utf8")


if __name__ == "__main__":
    compare(Path(sys.argv[1]), Path(sys.argv[2]), list(map(Path, sys.argv[4:])), Path(sys.argv[3]))
