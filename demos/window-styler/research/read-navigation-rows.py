"""Compare stand-alone XBF navigation titles without launching a packaged app."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import re
import runpy

sdk = runpy.run_path(str(Path(__file__).with_name("read-xaml-structure.py")))


def signature(data):
    # Exclude only the host peer name and compiler connection numbers.
    # All other header instructions (including bindings and animation) count.
    rows = []
    for line in data.decode("utf-16-le").splitlines():
        if not line.startswith("[Line="):
            if rows and line.startswith("[Stream:"):
                raise ValueError("navigation body is not in the root stream")
            continue
        text = line.partition("]")[2].strip()
        if text.startswith("PushScopeCreateTypeBeginInit (type=") and text.endswith(".Controls.NavigationView)"):
            break
        if text.startswith(("CheckPeerType (", "SetConnectionId (")):
            continue
        rows.append(text)
    else:
        raise ValueError("missing navigation body")
    return sha256("\n".join(rows).encode()).hexdigest()


def main(folder):
    def read(name):
        return json.loads((folder / name).read_text(encoding="utf-8-sig"))
    inventory = read("xaml-titles.json")
    tree = read("xaml-structure.json")
    if inventory["inventoryTime"] != tree["inventoryTime"]:
        raise ValueError("mixed inventories")
    groups = defaultdict(list)
    for item in tree["records"]:
        nodes = item["controls"]
        if not any(n["type"] == "NavigationView" and n.get("Row") == "1" for n in nodes):
            continue
        key = item["sha256"]
        for origin in inventory["templates"][key]["sources"]:
            path = Path(origin["file"])
            if path.suffix.lower() != ".xbf":
                continue
            payload = sdk["candidate"]({"sources": [origin]}, key)
            dump = sdk["dump"](payload)
            if sha256(payload).hexdigest() != key or sdk["layout"](dump) != nodes:
                raise ValueError("resource changed: " + str(path))
            settings = re.findall(r"\.Setter\.(Target|Value), [^\n]+?value=([^\r\n]+)\)", dump.decode("utf-16-le"))
            groups[signature(dump)].append(dict(path=str(path), sha256=key, entries=origin["entries"],
                setters=settings, runtimeVerified=False))
    data = dict(inventoryTime=tree["inventoryTime"], groups=groups,
                scope="Standalone XBF only. Same header instructions before NavigationView excluding peer and connection IDs. No code-behind, hit or actual window equivalence inferred.")
    (folder / "xaml-navigation-rows.json").write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    main(parser.parse_args().inventory)
