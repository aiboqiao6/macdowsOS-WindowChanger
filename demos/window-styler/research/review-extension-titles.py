"""Compare only the added AppX activation targets to the existing Qt and dialog samples."""
import argparse
import json
from pathlib import Path
import runpy


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def review(root):
    folder = root / "extension-supplement"
    meta = read(folder / "review-groups.json")
    titles = read(folder / "title-resources.json")
    previous = read(root / "dialog-layouts.json")
    if meta["capturedAt"] != titles["inventoryTime"] or meta["capturedAt"] != previous["inventoryTime"]:
        raise ValueError("Mismatched inventory timestamps")
    prior = read(root / "qt-embedded.json")["candidates"]
    dialogs = runpy.run_path(str(Path(__file__).with_name("read-dialog-layouts.py")))
    scan = runpy.run_path(str(Path(__file__).with_name("qt-quick-popup") / "embedded.py"))["scan"]
    local = runpy.run_path(str(Path(__file__).with_name("read-unclassified-titles.py")))["local"]
    qml = dict(images=[], hashes=set(), candidates={}, errors=[])
    layouts = []

    def compare(path, data):
        if not any(data):
            return
        structure = dialogs["describe"](data)
        matches = [i for i, old in enumerate(previous["groups"])
                   if all(old.get(k) == value for k, value in structure.items())]
        layouts.append(dict(path=str(path), priorDialogGroups=matches, **structure))

    resources = dialogs["resources"]["reader"](on_dialog=compare)
    candidates = {Path(row["path"]) for row in titles["records"]
                  if row["status"] in ("native-caption-template", "page-or-other-dialog")}
    for row in meta["records"]:
        path = Path(row["path"])
        if not local(path):
            raise ValueError("Extension target moved off local storage")
        if "Qt Quick" in row["hints"]:
            scan(path, qml)
        if path in candidates:
            result = resources(path)
            if result.get("error") or result.get("warnings"):
                raise ValueError(f"Cannot read dialog resources from {path}")
    qml["unique"] = len(qml.pop("hashes"))
    qml["priorMatches"] = sorted(set(prior).intersection(qml["candidates"]))
    report = dict(inventoryTime=meta["capturedAt"], qml=qml, dialogs=layouts, layoutVerified=False,
                  scope="Extension targets only. Prior matches compare exact candidate QML digests "
                        "and dialog structure. No application executed.")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    root = parser.parse_args().folder
    output = root / "extension-supplement" / "title-structures.json"
    output.write_text(json.dumps(review(root), ensure_ascii=False, indent=2) + "\n", encoding="utf8")
