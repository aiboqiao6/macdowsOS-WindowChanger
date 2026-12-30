"""Stage one original theme per XML digest, with only its referenced local images."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import runpy

research = Path(__file__).resolve().parents[1]
reader = runpy.run_path(str(research / "read-burn-titles.py"))
inventory = research.parent / "out/framework-inventory-20261212/shared-hosts/burn-roles.json"


def stage(row, seven, destination):
    source = next(Path(p) for p in row["paths"] if Path(p).is_file())
    files = {}

    def collect(raw, theme, ux, read):
        if hashlib.sha256(raw).hexdigest() != row["sha256"]:
            return
        if b"<!DOCTYPE" in raw.upper() or b"<!ENTITY" in raw.upper():
            raise ValueError("Theme contains external declarations")
        files["theme.xml"] = raw
        images = {node.get("ImageFile") for node in theme.iter() if node.get("ImageFile")}
        for name in sorted(images):
            if not re.fullmatch(r"[a-zA-Z0-9_-]+\.png", name):
                raise ValueError("Expected a local PNG name")
            member, = (item for item in ux if item.get("FilePath") == name)
            image = read(member)
            if not image.startswith(b"\x89PNG\r\n\x1a\n"):
                raise ValueError("Bad image type")
            files[name] = image

    result = reader["inspect"](source, seven, on_theme=collect)
    if not files or result["host"] != row["host"]:
        raise ValueError("Theme no longer matches the selected host")
    sub = destination / row["sha256"][:12]
    sub.mkdir()
    for name, data in files.items():
        (sub / name).write_bytes(data)
    return dict(sha256=row["sha256"], source=str(source), pathCount=len(row["paths"]),
                host=row["host"], role=row["role"], style=row["style"], pages=row["pageCount"],
                images=[n for n in files if n!="theme.xml"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--seven", type=Path, default=Path("C:/Program Files/7-Zip/7z.exe"))
    args = parser.parse_args()
    rows = json.loads(inventory.read_text(encoding="utf-8-sig"))["templates"]
    args.destination.mkdir(parents=True)
    data = [stage(row, args.seven, args.destination) for row in rows]
    (args.destination / "index.json").write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf8")
    print("themes",len(data),"paths",sum(r["pathCount"] for r in data))
