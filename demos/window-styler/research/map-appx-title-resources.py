"""Resolve embedded XBF digests to PRI resource URIs, without activating packages.

Use the installed Windows SDK to decode each distinct PRI once. Only retain
matching hash/URI pairs, manifest registrations and structural evidence.
A matching resource or registration alone does not identify a window command.
"""
import argparse
import base64
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def resources(tool, file, wanted):
    matches = defaultdict(list)
    with TemporaryDirectory(prefix="WindowChanger-pri-") as tmp:
        xml = Path(tmp) / "index.xml"
        result = subprocess.run([tool, "dump", "/if", file, "/of", xml, "/dt", "Detailed"],
                                capture_output=True, cwd=tmp, timeout=90)
        if result.returncode or not xml.is_file():
            raise RuntimeError(f"MakePRI failed on {file} ({result.returncode})")
        for _, node in ET.iterparse(xml):
            if node.tag != "NamedResource":
                continue
            uri = node.get("uri", "")
            if uri.lower().endswith(".xbf"):
                for candidate in node.findall("./Candidate[@type='EmbeddedData']"):
                    data = candidate.findtext("Base64Value")
                    if not data:
                        continue
                    raw = base64.b64decode("".join(data.split()), validate=True)
                    key = sha256(raw).hexdigest()
                    if key in wanted:
                        if not raw.startswith(b"XBF\0"):
                            raise ValueError("Invalid compiled XAML payload")
                        qualifier = candidate.find("QualifierSet")
                        matches[key].append(dict(uri=uri, index=node.get("index"),
                            qualifierSet=qualifier.get("index") if qualifier is not None else None))
            node.clear()
    return matches


def manifest_info(file, package):
    manifest = file.with_name("AppxManifest.xml")
    root = ET.parse(manifest)
    identity = root.find("./{*}Identity")
    if not (identity is not None and package.startswith(identity.get("Name") + "_") and
            identity.get("Version") == package.split("_")[1]):
        raise ValueError(f"Package changed since inventory: {file}")
    servers = defaultdict(set)
    for server in root.findall(".//{*}InProcessServer"):
        dll = server.findtext("{*}Path")
        if not dll:
            continue
        for entry in server.findall("{*}ActivatableClass"):
            name = entry.get("ActivatableClassId")
            if name:
                servers[name].add(dll)
    return digest(manifest), servers


def class_matches(matches, servers):
    # A URI such as Files/Namespace/Views/Panel.xbf sometimes corresponds
    # exactly to the manifest class Namespace.Views.Panel. Retain the raw
    # spelling and do not join by the basename or by neighboring files.
    names = set()
    for item in matches:
        tail = item["uri"].partition("/Files/")[2]
        if tail and tail.lower().endswith(".xbf"):
            names.add(tail[:-4].replace("/", "."))
    return [dict(name=name, modules=sorted(servers[name])) for name in sorted(names & servers.keys())]


def inspect(inventory, grouped, tool):
    titles = inventory / "xaml-titles.json"
    families = read(grouped)
    for name, expected in families["inputs"].items():
        if digest(inventory / name) != expected:
            raise ValueError(f"Stale layout input: {name}")
    source = read(titles)
    roles = defaultdict(set)
    for b in families["buttons"]:
        roles[b["sha256"]].add(b["family"])
    for t in families["pageTitles"]:
        roles[t["sha256"]].add("page-title")
    embedded = defaultdict(dict)
    loose = []
    for key, template in sorted(source["templates"].items()):
        for origin in template["sources"]:
            path = Path(origin["file"])
            if not path.is_absolute() or path.drive.startswith("\\") or not path.is_file():
                raise ValueError(f"Expected local resource: {path}")
            if path.suffix.lower() == ".pri":
                embedded[path][key] = origin["package"]
            elif path.suffix.lower() == ".xbf" and digest(path) == key:
                loose.append(dict(file=str(path), package=origin["package"], sha256=key,
                                  families=sorted(roles[key])))
            else:
                raise ValueError(f"Unmatched resource: {path}")
    indexes, resolved = [], []
    for file, keys in sorted(embedded.items()):
        package, = set(keys.values())
        manifest, servers = manifest_info(file, package)
        before = digest(file)
        matches = resources(tool, file, keys)
        if before != digest(file):
            raise ValueError(f"PRI changed while reading: {file}")
        indexes.append(dict(file=str(file), sha256=before, package=package, manifestHash=manifest,
                            requested=len(keys), matched=len(matches)))
        for key in sorted(keys):
            entries = sorted(matches.get(key, []), key=lambda r: r["uri"])
            resolved.append(dict(sha256=key, index=len(indexes)-1, families=sorted(roles[key]),
                                 resources=entries, classes=class_matches(entries, servers)))
    found = {d["sha256"] for d in loose} | {d["sha256"] for d in resolved if d["resources"]}
    by_source = Counter(d["sha256"] for d in resolved if d["resources"])
    summary = dict(templates=len(source["templates"]), matchedTemplates=len(found),
                   priFiles=len(indexes), embeddedOrigins=len(resolved),
                   mappedOrigins=sum(by_source.values()), distinctEmbedded=len(by_source),
                   looseOrigins=len(loose), exactClassOrigins=sum(bool(r["classes"]) for r in resolved),
                   multiplePriFiles=sum(n > 1 for n in by_source.values()),
                   unresolvedOrigins=sum(not r["resources"] for r in resolved))
    return dict(summary=summary, inventoryTime=source["inventoryTime"], inputs=families["inputs"],
                familyHash=digest(grouped), scriptHash=digest(Path(__file__)), sdk=str(tool),
                sdkHash=digest(tool), indexes=indexes, embedded=resolved, loose=loose,
                scope="Resource names and exact manifest registrations only. No runtime window, command, "
                      "drag route or active template inferred. No application was activated.")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("inventory", type=Path)
    cli.add_argument("families", type=Path)
    cli.add_argument("makepri", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    if args.output.exists():
        cli.error("Choose a new output file")
    report = inspect(args.inventory, args.families, args.makepri.resolve(strict=True))
    with args.output.open("x", encoding="utf-8") as out:
        json.dump(report, out, indent=2, ensure_ascii=False)
        out.write("\n")
    print(report["summary"])
