"""Associate XBF creation scopes with declared entry points, without starting apps."""
import argparse
from collections import Counter
import json
from pathlib import Path, PureWindowsPath
import subprocess
import sys
import xml.etree.ElementTree as ET


def declarations(source):
    file = Path(source["file"])
    manifest = next((p / "AppxManifest.xml" for p in file.parents
                     if (p / "AppxManifest.xml").is_file()), None)
    if not manifest:
        return [{"contract": "unknown"}]
    root = ET.parse(manifest)
    dependencies = sorted(dep.get("Name") for dep in root.findall("./{*}Dependencies/{*}PackageDependency"))
    entries = {PureWindowsPath(entry) for entry in source["entries"]}
    matches = [app for app in root.findall("./{*}Applications/{*}Application")
               if app.get("Executable") and PureWindowsPath(app.get("Executable")) in entries]
    # A private PRI basename is a hint only. Keep ambiguous shared PRI candidates.
    private = [a for a in matches if PureWindowsPath(a.get("Executable")).stem.lower() == file.stem.lower()]
    result = []
    for app in private or matches:
        point = app.get("EntryPoint")
        contract = ("full-trust" if point == "Windows.FullTrustApplication"
                    else "named-entry" if point else "unknown")
        result.append(dict(contract=contract, executable=app.get("Executable"), entryPoint=point,
                           applicationId=app.get("Id"), dependencies=dependencies,
                           basis="matching-stem" if private else "directory-candidate"))
    return result or [{"contract": "unknown", "dependencies": dependencies}]


def ancestry(nodes, index):
    path = []
    while nodes[index]["parent"] is not None:
        index = nodes[index]["parent"]
        path.append(dict(index=index, **nodes[index]))
    return path[::-1]


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("inventory", type=Path)
    folder = cli.parse_args().inventory
    def report(name):
        return json.loads((folder / name).read_text(encoding="utf-8-sig"))
    source, tree = report("xaml-titles.json"), report("xaml-structure.json")
    if tree["inventoryTime"] != source["inventoryTime"]:
        raise ValueError("Mismatched inventory dates")
    groups = {}
    for record in tree["records"]:
        digest = record["sha256"]
        template = source["templates"][digest]
        # Keep the SDK in an isolated reader process. Confirm exactly the same tree.
        cmd = [sys.executable, str(Path(__file__).with_name("read-xaml-structure.py")),
               str(folder), "--read", digest, "--qualified"]
        nodes = json.loads(subprocess.check_output(cmd, timeout=15))
        if [dict(c, type=c["type"].split(".")[-1]) for c in nodes] != record["controls"]:
            raise ValueError(f"Changed creation scopes for {digest}")
        titles = [dict(index=i, **c) for i, c in enumerate(nodes)
                  if "titlebar" in (c["type"].split(".")[-1] + c.get("name", "")).lower()]
        buttons = [dict(index=i, ancestors=ancestry(nodes, i), **c) for i, c in enumerate(nodes)
                   if c.get("name") in ("CloseButton", "MinimizeButton", "MaximizeButton", "RestoreButton")]
        for origin in template["sources"]:
            for entry in declarations(origin):
                key = (digest, entry["contract"])
                row = groups.setdefault(key, dict(sha256=digest, contract=key[1], titles=titles,
                                                  buttonCandidates=buttons, identifiers=template["identifiers"],
                                                  runtimeVerified=False, sources=[]))
                row["sources"].append(dict(file=origin["file"], **entry))
    result = dict(inventoryTime=tree["inventoryTime"], sdk=tree["sdk"],
                  note="Declared entry points and creation scopes only. No runtime ownership or hit testing inferred.",
                  contracts=Counter(key[1] for key in groups), records=list(groups.values()))
    (folder / "xaml-hosts.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(result["contracts"])


if __name__ == "__main__":
    main()
