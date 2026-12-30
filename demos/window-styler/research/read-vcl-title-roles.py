"""Combine the VCL form inventories and locate any other potential title rows.

Reuse the cached borderless and tool forms. Only reconstruct component trees
for the remaining distinct resources. Do not launch a program, load a skin,
deserialize a Delphi object or infer window commands from captions.
"""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import runpy


def api(name):
    return runpy.run_path(str(Path(__file__).with_name(name + ".py")))


def main(folder):
    def read(path):
        return json.loads(path.read_text(encoding="utf-8-sig"))

    stamp = read(folder / "vcl-titles.json")["inventoryTime"]
    counts, sources, prior, cached = Counter(), defaultdict(set), {}, {}
    for batch in (folder, folder / "directory-supplement"):
        for name in ("vcl-titles", "vcl-panels"):
            report = read(batch / (name + ".json"))
            if report["inventoryTime"] != stamp or report["errors"] or report.get("missing"):
                raise ValueError("incomplete or mixed form inventories")
            for digest, form in report["templates"].items():
                if name == "vcl-panels":
                    if digest not in prior or form["kind"] != prior[digest]["kind"]:
                        raise ValueError("cached form mismatch")
                    cached[digest] = form["layout"]
                else:
                    if digest in prior and form["properties"] != prior[digest]["properties"]:
                        raise ValueError("inconsistent template")
                    prior[digest] = form
                    for source in form["sources"]:
                        sources[digest].add(Path(source))
                        counts[Path(source), digest] += 1

    # Read resources only from known installed paths, skipping duplicate
    # structures and preserving their source associations in the report.
    local = api("read-runtime-roles")["image"]
    form_type = api("read-vcl-titles")["Form"]
    layouts = dict(cached)
    observed = Counter()

    def consume(path, raw):
        key = sha256(raw).hexdigest()
        if not counts[path, key]:
            raise ValueError("unregistered form resource")
        observed[path, key] += 1
        if key not in layouts:
            parsed = form_type(raw)
            if parsed.describe()["properties"] != prior[key]["properties"]:
                raise ValueError("form metadata changed")
            layouts[key] = parsed.layout

    inspect = api("read-title-resources")["reader"](consume)
    for path in sorted({p for p, _ in counts}):
        local(path)
        status = inspect(path)
        if status.get("error") or status.get("warnings"):
            raise ValueError((path, status))
    if observed != counts or layouts.keys() != prior.keys():
        raise ValueError("form source mismatch")

    rows = []
    for digest, nodes in layouts.items():
        children = defaultdict(list)
        for node in nodes:
            children[node["parent"]].append(node)
        for index, item in enumerate(nodes):
            explicit = item["component"].casefold().endswith(("dragbar", "captionbar", "titlebar"))
            buttons = [child for child in children[index] if
                       child.get("Align") in ("alLeft", "alRight") and
                       child["component"].casefold().endswith(("button", "btn"))]
            if not explicit and not item.get("dragsOwner") and not (item.get("Align") == "alTop" and buttons):
                continue
            chain = []
            parent = item["parent"]
            while parent is not None:
                chain.append(nodes[parent]["component"])
                parent = nodes[parent]["parent"]
            rows.append(dict(sha256=digest, kind=prior[digest]["kind"], component=item["component"],
                             ancestors=chain, align=item.get("Align"), dragsOwner=item.get("dragsOwner", False),
                             alignedButtons=buttons, runtimeVerified=False))

    summary = dict(entries=len({p for p, _ in counts}), forms=sum(counts.values()), distinct=len(layouts),
                   reused=len(cached), newlyRead=len(layouts)-len(cached), nodes=sum(map(len, layouts.values())),
                   byKind=Counter(item["kind"] for item in prior.values()), candidateRows=len(rows),
                   ownerDragRows=sum(row["dragsOwner"] for row in rows))
    report = dict(inventoryTime=stamp, summary=summary, rows=rows,
                  sources={key: sorted(map(str, paths)) for key, paths in sources.items()},
                  scope="Static resources only. Unspecified alignment can be inherited. An aligned button or owner drag does not establish title width or command identity.")
    (folder / "vcl-title-roles.json").write_text(json.dumps(report, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    print(summary)
    for row in rows:
        print(row["kind"], row["component"], row["ancestors"], row["dragsOwner"], len(row["alignedButtons"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    main(parser.parse_args().folder)
