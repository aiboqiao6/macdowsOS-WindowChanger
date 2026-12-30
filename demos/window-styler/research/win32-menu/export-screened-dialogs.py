"""Extract a previous probe's candidates without rerunning the probe or the source application."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import runpy

api = runpy.run_path(str(Path(__file__).resolve().parents[1] / "read-packaged-ui.py"))


def export(inventory, results, output):
    source = json.loads(inventory.read_bytes())["templates"]
    rows = source.values() if isinstance(source, dict) else source
    candidates = {key for key, state in json.loads(results.read_bytes())["templates"].items()
                  if state == "candidate"}
    files = defaultdict(set)
    records = {}
    for row in rows:
        key = row["sha256"]
        if key in candidates and not row["menu"]:
            files[Path(row["path"])].add(key)
            records[key] = row
    if not candidates or records.keys() != candidates:
        raise ValueError("Expected matching stock dialog inventory with no menu resources")
    output.mkdir(parents=True)
    groups = defaultdict(dict)

    def record(_, raw):
        key = sha256(raw).hexdigest()
        if key not in pending:
            return
        style = int(records[key]["style"], 16)
        group = ("both" if style & 0x30000 == 0x30000 else "maximize" if style & 0x10000
                 else "minimize" if style & 0x20000 else "close")
        name = key + ".dlg"
        (output / name).write_bytes(raw)
        groups[group][key] = name
        pending.remove(key)

    for path, pending in files.items():
        api["safe_size"](path)
        api["inspect_module"](path, api["dialogs"]["resources"]["reader"](on_dialog=record))
        if pending:
            raise ValueError(f"Dialog data changed in {path}")
    for name, manifest in groups.items():
        (output / (name + ".json")).write_text(json.dumps(manifest, indent=2), encoding="utf8")
        print(name, len(manifest))
    (output / "sources.json").write_text(json.dumps(records, ensure_ascii=False, indent=2), encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("inventory", "results", "output"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    export(args.inventory, args.results, args.output)
