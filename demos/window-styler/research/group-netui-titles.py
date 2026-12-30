"""Group NetUI title hints and existing read-only trees without looking at captions or coordinates."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path

FLAGS = {"IsMinimizeVisible", "IsMaximizeVisible", "IsRestoreVisible", "IsCloseVisible"}
FEATURES = {"CaptionSearchHelper", "CaptionIcon", "OnCaptionButtonsChanged",
            "InvokeOnCaptionButtonsChange", "IsInTitleBar", "CaptionTitle", "TitleBarHeight"}
SIGNATURES = {
    "document": {"CaptionControls", "InspaceCaptionHeight"},
    "backstage": {"BackStageCaption", "TitleBarAppFrameHelper"},
}


def resource_groups(inventory):
    groups = defaultdict(list)
    for item in inventory["groups"]:
        names = set(item.get("identifiers", []))
        if item["format"] != "NUB" or not FLAGS.issubset(names):
            continue
        roles = [role for role, required in SIGNATURES.items() if required.issubset(names)]
        role = roles[0] if len(roles) == 1 else "ambiguous"
        groups[role].append(dict(sha256=item["sha256"], features=sorted(names & FEATURES),
                                 resources=sorted({s["resource"] for s in item["sources"]}),
                                 copies=len(item["sources"])))
    return groups


def evidence(path, data, index, caption):
    # Tree RVAs have no module identity. Repetition can rule out selecting
    # by this value alone, never prove the class or function of an object.
    children = [index[key] for key in caption["children"]]
    values = {n["vtableRva"] for n in children if n["class"] is None}
    peers = [n for n in index.values() if n["vtableRva"] in values and n["class"] is None]
    parents = Counter(index.get(n["parent"], {}).get("class") or "(unknown)" for n in peers)
    result = dict(directChildren=len(children), childDescendants=[len(n["children"]) for n in children],
                  distinctOpaqueOffsets=len(values), opaqueNodesWithSameOffsets=len(peers),
                  matchingParentClasses=dict(sorted(parents.items())), roleVerified=False)
    source = path.with_name("office-metadata.json")
    if not source.is_file():
        return result
    metadata = json.loads(source.read_text(encoding="utf-8-sig"))
    if (metadata.get("targetCodeExecuted") is not False or metadata.get("layoutModified") is not False or
            metadata.get("injectionProfileEnabled") is not False or metadata.get("budgetReached") is not False or
            not data.get("pid") or metadata.get("pid") != data["pid"] or
            metadata.get("readOnlyProfile") != data["readOnlyProfile"]):
        raise ValueError(f"Unmatched historical metadata: {source}")
    schema = next((s for s in metadata["classSchemas"] if s["name"] == "AppFrameHelper"), None)
    if schema:
        result["frameProperties"] = sorted(p["name"] for p in schema["properties"])
    recorded = {o["address"] for o in metadata["objects"]}
    result["childrenInObjectMetadata"] = sum(n["address"] in recorded for n in children)
    result["frameHelpersInTree"] = sum(n["class"] == "AppFrameHelper" for n in index.values())
    return result


def read_caption(path):
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if (data.get("complete") is not True or data.get("errors") or
            data.get("targetCodeExecuted") is not False or data.get("layoutModified") is not False):
        raise ValueError(f"Not a complete read-only tree: {path}")
    index = {n["address"]: n for n in data["nodes"]}
    if len(index) != len(data["nodes"]):
        raise ValueError("Duplicate node")
    for caption in index.values():
        if caption["class"] != "OfficeCaption":
            continue
        steps = []
        current = caption
        while True:
            children = [index[key] for key in current["children"]]
            if any(child["parent"] != current["address"] for child in children):
                raise ValueError("Invalid child relation")
            steps.append((current["class"], tuple(child["class"] for child in children)))
            if current["depth"] == 0:
                break
            parent = index[current["parent"]]
            if current["address"] not in parent["children"] or parent["depth"] + 1 != current["depth"]:
                raise ValueError("Invalid parent relation")
            current = parent
        yield tuple(reversed(steps)), data["readOnlyProfile"], evidence(path, data, index, caption)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("trees", nargs="+", type=Path)
    args = parser.parse_args()
    inventory = json.loads(args.inventory.read_text(encoding="utf-8-sig"))
    candidates = resource_groups(inventory)
    paths = defaultdict(list)
    missing = []
    for path in sorted(set(args.trees)):
        matches = list(read_caption(path))
        if not matches:
            missing.append(str(path))
        for route, profile, details in matches:
            paths[route].append(dict(source=str(path), profile=profile, evidence=details))
    summary = dict(hints={k: len(v) for k, v in candidates.items()},
                   captionPaths=len(paths), captions=sum(map(len, paths.values())))
    result = dict(summary=summary, requiredFlags=sorted(FLAGS), layouts=candidates,
                  signatures={k: sorted(v) for k, v in SIGNATURES.items()},
                  captionTrees=[dict(path=[dict(type=name, children=children) for name, children in route],
                                     records=sources) for route, sources in paths.items()],
                  missing=missing, verified=False,
                  scope="Identifier groups and historical class ancestry are independent observations. "
                        "Unknown types stay null. No mapping to a writable slot or a hit target is inferred.")
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(summary)


if __name__ == "__main__":
    main()
