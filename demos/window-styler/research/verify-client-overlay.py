"""Verify a client-rendered panel with an edit and list opens and closes on the same HWND."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re


OPEN, CLOSED = "client-overlay-open", "client-overlay-closed"
WIDTH, HEIGHT = 200, 160
CROP_SIZE = WIDTH * HEIGHT * 3
CAPTION_SURFACE_CLASS = "Macdows.WindowStyler.CaptionSurface.v1"


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def require(condition, description):
    if not condition:
        raise ValueError(description)


def overlaps(first, second):
    return (max(first[0], second[0]) < min(first[2], second[2])
            and max(first[1], second[1]) < min(first[3], second[3]))


def ancestry(tree, node):
    path, visited = [node], {node["id"]}
    while (parent := path[-1]["parent"]):
        require(parent not in visited, "The client tree contains a cycle.")
        path.append(tree[parent])
        visited.add(parent)
    return path[::-1]


def verify(capture):
    log = capture.with_suffix(".log").read_text(encoding="utf-8-sig")
    frequency = re.search(r"topology-clock; stage=before-launch [^\n]* frequency=(\d+)", log)
    commands = re.findall(
        r"client-overlay-shortcut; phase=(\S+) hwnd=([0-9A-F]+) pid=(\d+) qpc=(\d+) sent=1", log,
    )
    require(
        frequency and int(frequency[1]) > 0 and [row[0] for row in commands] == [OPEN, CLOSED]
        and commands[0][1:3] == commands[1][1:3] and int(commands[0][3]) < int(commands[1][3])
        and "topology-overflow=0" in log and "exitedAfterClose=1" in log and "original-restored=1" in log
        and log.count("PASS retain the same native root after the client shortcut") == 2,
        "The shortcuts, single native root, or test cleanup were not verified.",
    )
    hwnd, pid = int(commands[0][1], 16), int(commands[0][2])
    require(
        re.search(rf"topology; event=show tick=\d+ pid={pid} hwnd={hwnd:016X} root={hwnd:016X} owner=0+ class=\S+", log),
        "The client panel root was not verified.",
    )
    owned_shows = re.findall(
        rf"^  topology; event=show tick=\d+ pid=(\d+) hwnd=([0-9A-F]+) root=([0-9A-F]+) owner={hwnd:016X} class=(.+)$",
        log, re.MULTILINE,
    )
    require(
        len(owned_shows) <= 1
        and all(int(process) == pid and window == root and int(window, 16) != hwnd and kind == CAPTION_SURFACE_CLASS
                for process, window, root, kind in owned_shows),
        "An application-owned native window appeared during the client panel capture.",
    )
    caption = int(owned_shows[0][1], 16) if owned_shows else 0

    trees, patch, outer, samples = [], None, None, []
    for phase in ("", OPEN, CLOSED):
        directory = capture / phase
        report = read_json(directory / f"{pid}-{hwnd}.json")
        tree = {node["id"]: node for node in report["elements"]}
        require(
            report["pid"] == pid and not report["hr"] and not report["navigationFailures"] and not report["exhausted"]
            and sum(node["nativeHwnd"] == hwnd and not node["parent"] and not node["win32Owner"]
                    for node in tree.values()) == 1 and (outer is None or report["outer"] == outer),
            f"{directory.name} does not describe the same complete client tree.",
        )
        require(
            {node["nativeHwnd"] for node in tree.values() if node.get("win32Owner") == hwnd}
            == ({caption} if caption else set()),
            f"{directory.name} does not confirm the owned caption surface.",
        )
        trees.append(tree)
        outer = report["outer"]
        rgb = (directory / "client-patches.bgr").read_bytes()
        ledger = [json.loads(line) for line in (directory / "caption-frames.jsonl").read_text().splitlines()]
        summary = read_json(directory / "caption-pixels.json")
        require(
            len(ledger) == summary["sampleCount"] == summary["presentedFrames"]
            and all(a["presentedQpc"] < b["presentedQpc"] for a, b in zip(ledger, ledger[1:]))
            and sum(row["accumulated"] - 1 for row in ledger) == summary["coalesced"]
            and not any(summary[k] for k in ("unavailable", "overflow", "disappeared", "changedRootSets", "multipleRoots")),
            f"{directory.name} lost compositor updates or native-root identity.",
        )
        rows = [row for row in ledger if "clientPixelOffset" in row]
        require(rows and len(rgb) == CROP_SIZE * len(rows), f"{directory.name} has missing client crops.")
        patch = rows[0]["clientPatch"] if patch is None else patch
        require(
            patch[2] - patch[0] == WIDTH and patch[3] - patch[1] == HEIGHT
            and all(
                row["hwnd"] == hwnd and row["pid"] == pid and row["bounds"] == outer and row["clientPatch"] == patch
                and row["clientPixelOffset"] == index * CROP_SIZE
                and row.get("captionSurface", 0) == caption
                and not row.get("overlappingWindow") and not row.get("captionSurfaceGeometryChanged")
                for index, row in enumerate(rows)
            ),
            f"{directory.name} contains mismatched geometry, HWNDs, or pixel offsets.",
        )
        samples.append((ledger, {row["presentedQpc"]: rgb[index * CROP_SIZE:(index + 1) * CROP_SIZE]
                                 for index, row in enumerate(rows)}))

    reference = list(samples[0][1].values())[-3:]
    require(len(reference) == 3 and len(set(reference)) == 1, "The baseline client crop was not stable.")
    phase_proofs, phase_pixels = [], []
    prior = reference[0]
    for (phase, _, _, sent), (ledger, frames) in zip(commands, samples[1:]):
        submitted = int(sent)
        updates = [row for row in ledger if row["presentedQpc"] >= submitted]
        require(
            updates and all(row["accumulated"] == 1 and row["presentedQpc"] in frames for row in updates),
            f"{phase} has a merged or unattributed update after the key.",
        )
        visible = [frames[row["presentedQpc"]] for row in updates]
        changed = next((i for i, crop in enumerate(visible) if crop != prior), None)
        require(changed is not None, f"{phase} did not change the crop after the key.")
        transition = visible[changed:]
        require(len(set(transition)) == 1, f"{phase} does not match its first changed crop.")
        first = updates[changed]["presentedQpc"]
        phase_proofs.append({
            "phase": phase,
            "commandQpc": submitted,
            "firstPresentedQpc": first,
            "firstPresentedMsAfterCommand": (first - submitted) * 1000 / int(frequency[1]),
            "unchangedUpdatesAfterCommand": changed,
            "framesMatchingFirstCrop": len(transition),
            "firstCropSha256": sha256(transition[0]).hexdigest(),
            "coalescedUpdatesBeforeCommand": sum(row["accumulated"] - 1 for row in ledger if row["presentedQpc"] < submitted),
        })
        prior = transition[0]
        phase_pixels.append(prior)
    require(phase_pixels[0] != reference[0] and phase_pixels[1] == reference[0],
            "The panel did not change the client crop and then return to its exact prior pixels.")

    before, opened, closed = trees
    native = [{node["nativeHwnd"] for node in tree.values() if node["nativeHwnd"]} for tree in trees]
    require(native[0] == native[1] == native[2], "The accessible native window set changed.")
    screen_patch = [patch[0] + outer[0], patch[1] + outer[1], patch[2] + outer[0], patch[3] + outer[1]]
    original_controls = {(node["controlType"], tuple(node["rect"])) for tree in (before, closed)
                         for node in tree.values() if not node["offscreen"]}
    edit_and_list = []
    for kind in (50004, 50008):
        nodes = [
            node for node in opened.values()
            if node["controlType"] == kind and not node["nativeHwnd"] and not node["offscreen"]
            and overlaps(node["rect"], screen_patch) and (kind, tuple(node["rect"])) not in original_controls
        ]
        paths = [ancestry(opened, node) for node in nodes]
        canonical = min(paths, key=len) if paths else []
        require(
            canonical and all(path[:len(canonical)] == canonical and path[-1]["rect"] == canonical[-1]["rect"]
                              for path in paths),
            "The newly visible edit or list could not be identified uniquely.",
        )
        edit_and_list.append(canonical)

    common = next((a for a, b in zip(edit_and_list[0], edit_and_list[1]) if a["id"] != b["id"]), None)
    require(common, "The edit and list must share a panel but occupy separate branches.")
    panel = opened[common["parent"]]
    panel_path = ancestry(opened, panel)
    require(not panel["nativeHwnd"] and panel_path[0]["nativeHwnd"] == hwnd, "The panel is not hosted under the root.")
    renderer, renderer_class = 0, ""
    left, top, right, bottom = panel["rect"]
    for node in reversed(panel_path[1:-1]):
        native_child = node["nativeHwnd"]
        if not native_child:
            continue
        x1, y1, x2, y2 = node["rect"]
        if not (x1 <= left < right <= x2 and y1 <= top < bottom <= y2):
            continue
        event = re.search(
            rf"topology; event=show tick=\d+ pid={pid} hwnd={native_child:016X} "
            rf"root={hwnd:016X} owner=0+ class=(.+)$", log, re.MULTILINE,
        )
        if event:
            renderer, renderer_class = native_child, event[1]
            break
    require(renderer, "The panel's native rendering child was not identified.")
    child_paths = {
        tuple(parent["controlType"] for parent in path[len(panel_path) - 1:])
        for node in opened.values() if not node["offscreen"] and not node["nativeHwnd"]
        and len(path := ancestry(opened, node)) >= len(panel_path)
        and path[len(panel_path) - 1]["id"] == panel["id"]
    }
    return {
        "verified": True,
        "rootHwnd": hwnd,
        "rootPid": pid,
        "captionSurfaceHwnd": caption,
        "rendererHwnd": renderer,
        "rendererClass": renderer_class,
        "panelNativeHwnd": panel["nativeHwnd"],
        "panelRect": panel["rect"],
        "clientCrop": patch,
        "phases": phase_proofs,
        "uiaNodeCounts": [len(tree) for tree in trees],
        "controlTypePaths": ["/".join(map(str, path)) for path in sorted(child_paths)],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    try:
        print(json.dumps(verify(parser.parse_args().capture), indent=2))
    except (OSError, KeyError, TypeError, ValueError) as error:
        print(json.dumps({"verified": False, "reason": str(error)}, indent=2))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

