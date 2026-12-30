"""Verify both command-bounded resize intervals and the same popup's native child geometry."""

import argparse
import json
import re
from pathlib import Path


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(capture):
    log = capture.with_suffix(".log").read_text(encoding="utf-8-sig")
    route = read_json(capture / "startup-route.json")
    owner = route["popupOwnerHwnd"]
    require(
        owner > 0 and route["captureTarget"] == "owned-popup"
        and route["popupTriggerHwnd"] == owner and route["stablePopupOwnerReference"]
        and "requested-owned-dialog-observed=1" in log and "topology-overflow=0" in log
        and "original-restored=1" in log and "exitedAfterClose=1" in log
        and log.count("PASS keep the same popup, direct owner, and caption lease at the requested bounds") == 2,
        "The capture lacks scoped popup ownership or cleanup evidence.",
    )
    frequency = re.search(r"topology-clock; stage=before-launch [^\n]* frequency=(\d+)", log)
    require(frequency and int(frequency[1]) > 0, "The capture lacks a valid QPC frequency.")

    def read_tree(directory, window, pid):
        tree = read_json(directory / f"{pid}-{window}.json")
        roots = [item for item in tree["elements"] if item["nativeHwnd"] == window]
        require(
            not tree["hr"] and not tree["exhausted"] and not tree["navigationFailures"]
            and tree["pid"] == pid and tree["buttonCentersStable"]
            and len(roots) == 1 and roots[0]["win32Owner"] == owner,
            f"{directory.name} lacks a complete geometry report for the same direct popup.",
        )
        return tree

    parts = []
    phase_trees = []
    for phase in ("popup-smaller", "popup-original-size"):
        starts = re.findall(
            rf"dialog-resize-start; phase={phase} hwnd=([0-9A-F]+) pid=(\d+) "
            r"owner=([0-9A-F]+) target=(\[[0-9, -]+\])", log,
        )
        commands = re.findall(
            rf"dialog-resize-command; phase={phase} qpc=(\d+) returnedQpc=(\d+) submitted=1", log,
        )
        require(len(starts) == len(commands) == 1, f"{phase} has no unique submitted size change.")
        root, process, direct_owner, rect = starts[0]
        window, pid, bounds = int(root, 16), int(process), json.loads(rect)
        sent, returned = map(int, commands[0])
        require(int(direct_owner, 16) == owner and 0 < sent <= returned, f"{phase} command identity is invalid.")
        directory = capture / phase
        rows = [json.loads(line) for line in (directory / "caption-frames.jsonl").read_text().splitlines()]
        summary = read_json(directory / "caption-pixels.json")
        require(
            len(rows) == summary["sampleCount"] == summary["presentedFrames"]
            and sum(row["accumulated"] - 1 for row in rows) == summary["coalesced"]
            and sum(row["frame"] == 2 for row in rows) == summary["styled"]
            and all(left["presentedQpc"] < right["presentedQpc"] for left, right in zip(rows, rows[1:]))
            and not any(summary[key] for key in ("unavailable", "overflow", "disappeared", "changedRootSets")),
            f"{phase} has missing captures or changing root identities.",
        )
        updates = [row for row in rows if row["presentedQpc"] >= sent]
        require(
            updates and all(
                row["frame"] == 2 and row["accumulated"] == 1 and row["hwnd"] == window
                and row["pid"] == pid and row["popupOwnerHwnd"] == owner and row["bounds"] == bounds
                and row["physicalButtonDiameter"] > 0 and not row.get("overlappingWindow")
                and not row.get("unsupportedGeometry") and not row.get("captionSurfaceGeometryChanged")
                for row in updates
            ),
            f"{phase} has an ambiguous, merged, or unstyled update after the size command.",
        )
        tree = read_tree(directory, window, pid)
        require(tree["outer"] == bounds, f"{phase} did not commit the requested bounds.")
        phase_trees.append(tree)
        parts.append({
            "phase": phase,
            "windowHwnd": window,
            "pid": pid,
            "bounds": bounds,
            "commandQpc": sent,
            "returnedQpc": returned,
            "firstPresentedQpc": updates[0]["presentedQpc"],
            "firstPresentedMsAfterCommand": (updates[0]["presentedQpc"] - sent) * 1000 / int(frequency[1]),
            "styledFrames": len(updates),
            "preCommandFrames": len(rows) - len(updates),
            "preCommandRejectedFrames": sum(row["frame"] == 0 for row in rows if row["presentedQpc"] < sent),
        })

    smaller, restored = parts
    window, pid = smaller["windowHwnd"], smaller["pid"]
    require(
        (restored["windowHwnd"], restored["pid"]) == (window, pid)
        and smaller["firstPresentedQpc"] < restored["commandQpc"], "The popup changed between the resize phases."
    )
    trees = [read_tree(capture, window, pid), *phase_trees]
    original_bounds = trees[0]["outer"]
    smaller_bounds = trees[1]["outer"]
    require(
        original_bounds == trees[2]["outer"] and original_bounds[:2] == smaller_bounds[:2]
        and smaller_bounds[2] < original_bounds[2] and smaller_bounds[3] < original_bounds[3],
        "The popup did not shrink and return to its original bounds.",
    )
    native_children = [{
        node["nativeHwnd"]: node for node in tree["elements"]
        if node["nativeHwnd"] and node.get("win32Visible") and node.get("win32Style", 0) & 0x40000000
    } for tree in trees]
    before, during, after = native_children
    require(before.keys() == during.keys() == after.keys(), "The native child set changed during the test.")
    require(all(before[hwnd]["rect"] == after[hwnd]["rect"] for hwnd in before), "A native child did not return to its original bounds.")
    reflowed = [
        {"hwnd": hwnd, "controlType": node["controlType"], "originalBounds": node["rect"],
         "smallerBounds": during[hwnd]["rect"], "restoredBounds": after[hwnd]["rect"]}
        for hwnd, node in before.items() if node["rect"] != during[hwnd]["rect"]
    ]
    require(reflowed, "No native child layout change was observed.")
    return {
        "verified": True,
        "ownerHwnd": owner,
        "phases": parts,
        "nativeChildren": len(before),
        "reflowedChildren": reflowed,
        "uiaNodeCounts": [len(tree["elements"]) for tree in trees],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(verify(args.capture), indent=2))
    except (OSError, KeyError, TypeError, ValueError) as error:
        print(json.dumps({"verified": False, "reason": str(error)}, indent=2))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

