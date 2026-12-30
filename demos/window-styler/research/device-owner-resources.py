"""Supplement a saved device scan with resource roles. Never launch an image."""
from collections import Counter
from pathlib import Path
import argparse
import hashlib
import json
import runpy


def main(folder):
    read = lambda name: json.loads((folder / name).read_bytes())
    roles, evidence = read("device-roles.json"), read("owner-evidence.json")
    if evidence["errors"] or roles["capturedAt"] != evidence["capturedAt"]:
        raise ValueError("Incomplete or stale snapshot")
    dialogs = runpy.run_path(str(Path(__file__).with_name("read-dialog-layouts.py")))
    resources = dialogs["resources"]

    def collect(_, raw):
        if not resources["dialog_kind"](raw).startswith("system-caption"):
            return
        layout = dialogs["describe"](raw)
        _, style, ex, _, _ = resources["dialog_header"](raw, len(raw))
        layouts.append(dict(layout, style=style, exStyle=ex))

    inspect = resources["reader"](on_dialog=collect)
    markup = runpy.run_path(str(Path(__file__).with_name("read-ui-resources.py")))["resource_reader"]()
    pending = {x["path"]: x for x in roles["records"] if x.get("needsOwner")}
    files = {}
    for item in evidence["records"]:
        if item["path"] not in pending:
            continue
        original = pending[item["path"]]
        if original["sha256"] != item["sha256"]:
            raise ValueError("Entry mismatch")
        # Only revisit executable resources that could contain empty templates.
        if "no-caption" in original["resources"].get("templates", {}):
            files.setdefault(item["sha256"], Path(item["path"]))
        for path, digest in item.get("links", {}).items():
            files.setdefault(digest, Path(path))
    target = folder / "owner-resources.json"
    previous = read(target.name)["images"] if target.exists() else {}
    images = {}
    for digest, path in files.items():
        cached = previous.get(digest, {})
        count = sum(n for k, n in cached.get("templates", {}).items() if k.startswith("system-caption"))
        if "formats" in cached and count == len(cached.get("captionLayouts", [])):
            images[digest] = cached
            continue
        with path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                raise ValueError("Snapshot changed: " + str(path))
        layouts = []
        item = inspect(path)
        if item.get("warnings") or item.get("error"):
            raise ValueError((path, item))
        if layouts:
            item["captionLayouts"] = layouts
        if "formats" in cached:
            if item["templates"] != cached["templates"] or len(layouts) != count:
                raise ValueError("Template inventory changed: " + str(path))
            images[digest] = dict(cached, captionLayouts=layouts)
            continue
        entries, errors = {}, []
        markup(path, entries, errors)
        if errors or "error" in item:
            raise ValueError((path, errors, item))
        item["markup"] = dict(Counter(e["kind"] for e in entries.values()))
        item["formats"] = dict(Counter(e["format"] for e in entries.values()))
        item["bcgStyleName"] = any(e["kind"] == "STYLE_XML" and
                                    any("_BCG_" in s["resource"].upper() for s in e["sources"])
                                    for e in entries.values())
        item["titleMarkers"] = sorted({m["marker"] for e in entries.values() for m in e.get("matches", [])})
        images[digest] = item
    result = dict(capturedAt=roles["capturedAt"], images=images)
    target.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf8")
    print("images",len(images),"zero-filled",sum(x.get("zeroFilledDialogs",0) for x in images.values()))
    for digest, item in images.items():
        if any((item["templates"],item["markup"],item.get("zeroFilledDialogs"),item["warnings"])):
            print(files[digest].name,digest[:8],item)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    main(cli.parse_args().folder)
