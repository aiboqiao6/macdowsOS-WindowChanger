"""Verify the first visible caption of a direct popup or an application root.

Use InstalledWindowProbe with --topology-events and MACDOWS_TRACE_STARTUP_RELEASE=1.
For an ownerless application root, capture --application-cloak-evidence and
verify with --application-root. Use --startup-owned-popup for a startup popup
with a hidden, unowned top-level owner in the same process. For a separately
triggered unowned dialog, use --ownerless-dialog. The raw full-desktop verdict
stays in the capture.
"""

import argparse
import json
import re
from pathlib import Path


# Frame values in startup-presentation-tests.h, serialized by the capture ledger.
BACKGROUND, STYLED, CHANGED, AUXILIARY = 1, 2, 3, 5


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))



def disjoint_rectangles(first, second):
    if not all(rect and len(rect) == 4 and rect[0] < rect[2] and rect[1] < rect[3]
               for rect in (first, second)):
        return False
    return (first[2] <= second[0] or second[2] <= first[0]
            or first[3] <= second[1] or second[3] <= first[1])


def verify(capture, allow_coalescing_outside_first=False, ownerless_dialog=False):
    log = capture.with_suffix(".log").read_text(encoding="utf-8-sig")
    route = read_json(capture / "startup-route.json")
    summary = read_json(capture / "caption-pixels.json")
    frames = [
        json.loads(line)
        for line in (capture / "caption-frames.jsonl").read_text(encoding="utf-8-sig").splitlines()
    ]
    owner = route["popupOwnerHwnd"]
    trigger = route.get("popupTriggerHwnd", owner)
    if ownerless_dialog:
        require(owner == 0 and trigger > 0 and route["captureTarget"] == "ownerless-dialog"
                and "requested-ownerless-dialog-observed=1" in log,
                "The capture lacks a requested ownerless dialog.")
    else:
        require(owner > 0 and route["captureTarget"] == "owned-popup"
                and "requested-owned-dialog-observed=1" in log,
                "The capture lacks a requested direct popup.")
    require(
        route["desktopStartupPolicy"] and not route["negativeControl"]
        and route["waitedForPopupOwnerUncloak"] and route["stablePopupOwnerReference"]
        and "topology-overflow=0" in log,
        "The capture needs a stable composed trigger window and complete topology.",
    )
    require(
        frames and len(frames) == summary["sampleCount"] == summary["presentedFrames"]
        and all(not summary[field] for field in (
            "unavailable", "overflow", "disappeared", "multipleRoots",
            "changedRootSets", "invalidGeometry",
        ))
        and (allow_coalescing_outside_first or not summary["coalesced"]),
        "One or more compositor updates are missing or ambiguous.",
    )

    candidate = next((frame for frame in frames if frame["hwnd"]), None)
    require(candidate is not None, "No update was attributed to the popup.")
    window, pid = candidate["hwnd"], candidate["pid"]
    popup = re.search(
        rf"^  window-type; class=.+? ownerClass=(.*?) childPaths=\d+ hwnd={window} ownerHwnd={owner}$",
        log, re.MULTILINE,
    )
    require(pid > 0 and window != owner and window != trigger and popup
            and bool(popup[1]) != ownerless_dialog,
            "The styled HWND lacks the requested window relationship.")
    if ownerless_dialog:
        clicks = re.findall(rf"^  ownerless-dialog-trigger; trigger=0*{trigger:X} pid={pid} qpc=(\d+)$",
                            log, re.MULTILINE)
        require(
            len(clicks) == 1 and not route.get("sameProcessPopupOwnerClassMatch")
            and re.search(rf"^  dialog-accessible-button-trigger; owner=0*{trigger:X} sent=1$", log, re.MULTILINE)
            and re.search(rf"^  topology; event=show tick=\d+ pid={pid} hwnd=0*{trigger:X} "
                          rf"root=0*{trigger:X} owner=0+ class=.+$", log, re.MULTILINE)
            and all(row.get("popupOwnerHwnd") == 0 for row in frames if row["hwnd"]),
            "The same-process trigger and unowned HWND were not verified throughout the capture.",
        )
    if route.get("sameProcessPopupOwnerClassMatch"):
        require(
            trigger > 0 and trigger != window
            and re.search(rf"^  dialog-ctrl-key-trigger; foreground={trigger:016X} sent=1$", log, re.MULTILINE)
            and re.search(
                rf"^  topology; event=show tick=\d+ pid={pid} hwnd={trigger:016X} "
                rf"root={trigger:016X} owner=\w+ class={re.escape(popup[1])}$", log, re.MULTILINE,
            )
            and all(row.get("popupOwnerHwnd") == owner for row in frames if row["hwnd"]),
            "The same-process shortcut recipient and actual direct owner must be independently verified.",
        )
    topology = re.findall(
        rf"^  topology; event=(\w+) tick=\d+ pid={pid} hwnd={window:016X} "
        rf"root={window:016X} owner={owner:016X} class=.+$", log, re.MULTILINE,
    )
    if topology and topology[-1] == "destroy":
        topology.pop()  # Teardown can be recorded after the presentation capture.
    require(
        sorted(topology) == ["cloak", "create", "show", "uncloak"]
        and topology.index("cloak") < topology.index("show") < topology.index("uncloak"),
        "The popup must have one creation and one SHOW while cloaked.",
    )
    inherited_owner = re.findall(
        rf"^  startup-inherited-cloak; pid={pid} hwnd={window:016X} owner=([0-9A-F]+)$",
        log, re.MULTILINE,
    )
    if inherited_owner:
        require(
            not ownerless_dialog and inherited_owner == [f"{owner:016X}"]
            and re.search(
                rf"^  topology; event=uncloak tick=\d+ pid={pid} hwnd={owner:016X} "
                rf"root={owner:016X} owner=\w+ class={re.escape(popup[1])}$", log, re.MULTILINE,
            ),
            "The measured inherited cloak must be released by the actual direct owner.",
        )
    clocks = re.findall(
        rf"^  startup-release-clock; pid={pid} hwnd={window:016X} acquiredQpc=(\d+) "
        r"beginQpc=(\d+) rootEndQpc=(\d+) surfaceEndQpc=(\d+) paintsBeforeRelease=(\d+)$",
        log, re.MULTILINE,
    )
    require(len(clocks) == 1, "No unique hidden cloak acquisition and release was measured.")
    acquired, release, root_ready, surface_ready, paints = map(int, clocks[0])
    require(
        0 < acquired < release <= root_ready and paints > 0,
        "The popup never published a complete protected title.",
    )
    if ownerless_dialog:
        require(0 < int(clicks[0]) < acquired, "The dialog was cloaked before its button request.")
    if surface_ready:
        require(root_ready <= surface_ready, "The caption surface was released before the root.")
    else:
        # Zero surface release can also mean that a separate title surface failed
        # to reveal. Accept root painting only when its native path is identified.
        require(
            not inherited_owner
            and re.search(
                rf"^  class=\S+ pid={pid} [^\n]*\boriginalTitlePlacement=0\b"
                rf"[^\n]*\bmetricsKnown=1\b[^\n]*\brendererReady=1\b[^\n]*\n{re.escape(popup[0])}$",
                log, re.MULTILINE,
            )
            and all(
                not row.get("captionSurface") and row.get("popupOwnerHwnd") == owner
                for row in frames if row["hwnd"]
            ),
            "A zero surface release requires verified native caption painting on the popup root.",
        )
    title_ready = surface_ready or root_ready

    timestamps = [frame["presentedQpc"] for frame in frames]
    require(
        all(frame["accumulated"] >= 1 for frame in frames)
        and sum(frame["accumulated"] - 1 for frame in frames) == summary["coalesced"]
        and all(earlier < later for earlier, later in zip(timestamps, timestamps[1:])),
        "The ledger must retain the ordered acquisition and accumulated frame counts.",
    )
    prefix = [frame for frame in frames if frame["presentedQpc"] < release]
    visible = frames[len(prefix):]
    require(
        visible and visible[0]["presentedQpc"] >= title_ready,
        "The first update after release predates the prepared popup title.",
    )
    first = visible[0]
    require(first["accumulated"] == 1, "The first update after release was coalesced.")
    unknown_prefix = []
    backdrop_prefix = []
    release_overlap_prefix = []
    precloak_prefix = []
    proven_desktop_prefix = []
    for frame in prefix:
        present = frame["presentedQpc"]
        kind = frame["frame"]
        if frame["accumulated"] > 1:
            require(
                allow_coalescing_outside_first and frame["hwnd"] == 0 and kind == CHANGED,
                f"Coalesced update {present} lacks a hidden-popup snapshot.",
            )
        if frame["hwnd"] == 0 and kind in (BACKGROUND, AUXILIARY):
            auxiliary = frame.get("verifiedAuxiliary")
            blocker = frame.get("overlappingWindow")
            require(
                (kind == BACKGROUND and not blocker)
                or (auxiliary and (not blocker or blocker == auxiliary) and len(frame.get("auxiliaryBounds", [])) == 4),
                f"Update {present} lacks the capture's background or auxiliary proof.",
            )
            proven_desktop_prefix.append({"presentedQpc": present, "frame": kind})
            continue

        if present < acquired:
            before = frame.get("visiblePopupsBeforeReadback", {})
            after = frame.get("visiblePopupsAfterReadback", {})
            # A single SHOW was observed under a cloak acquired while hidden.
            # An earlier update may precede that acquisition, even when its
            # readback ends after the hidden popup has been enumerated.
            require(
                frame["hwnd"] == 0 and kind == CHANGED
                and all(snapshot.get("enumerated") and not snapshot.get("overflow") for snapshot in (before, after))
                and present <= before["beganQpc"] <= before["endedQpc"] < acquired < release
                and before["endedQpc"] <= after["beganQpc"] <= after["endedQpc"] < release
                and not before["windows"]
                and (
                    not after["windows"]
                    or (after["beganQpc"] >= acquired and len(after["windows"]) == 1
                        and after["windows"][0]["hwnd"] == window and after["windows"][0].get("cloak") == 1)
                ),
                f"Update {present} lacks proof that the popup was absent before cloak acquisition.",
            )
            precloak_prefix.append({"presentedQpc": present, "readbackEndedQpc": after["endedQpc"]})
            continue
        if kind == BACKGROUND and frame["hwnd"] == window and frame["pid"] == pid:
            # DXGI can return the prior desktop while HWND enumeration already sees the popup.
            # With a root crop, Background requires an exact RGB match to the retained backdrop.
            require(
                not frame.get("overlappingWindow") and not frame.get("unsupportedGeometry")
                and frame["bounds"] == first["bounds"] and frame["captureOrigin"] == first["captureOrigin"],
                f"Update {present} has an unverified background crop.",
            )
            backdrop_prefix.append(present)
            continue

        before = frame.get("visiblePopupsBeforeReadback")
        after = frame.get("visiblePopupsAfterReadback")
        if allow_coalescing_outside_first and before and after and after["endedQpc"] >= release:
            # The retained DXGI frame can predate release even when the second
            # HWND readback sees the newly uncloaked popup. In that case both
            # independent pixel-difference and dirty/move bounds must exclude it.
            require(
                frame["hwnd"] == 0 and kind == CHANGED and frame["accumulated"] == 1
                and present <= before["beganQpc"] < release
                and before["beganQpc"] <= before["endedQpc"] <= after["beganQpc"] <= after["endedQpc"]
                and not frame.get("desktopUpdateRectsCoalesced", True)
                and all(snapshot["enumerated"] and not snapshot["overflow"]
                        and len(snapshot["windows"]) == 1
                        and snapshot["windows"][0]["hwnd"] == window
                        and snapshot["windows"][0]["bounds"] == first["bounds"]
                        for snapshot in (before, after))
                and before["windows"][0].get("cloak") == 1
                and after["windows"][0].get("cloak") in (0, 1)
                and all(disjoint_rectangles(frame.get(field), first["bounds"])
                        for field in ("ownerReferenceDifference", "desktopUpdateBounds")),
                f"Update {present} straddles release without pixel and update bounds excluding the popup.",
            )
            release_overlap_prefix.append({"presentedQpc": present, "readbackEndedQpc": after["endedQpc"]})
            continue

        require(
            frame["hwnd"] == 0 and kind == CHANGED and before and after
            and present <= before["beganQpc"] <= before["endedQpc"] <= after["beganQpc"] <= after["endedQpc"] < release
            and all(
                snapshot["enumerated"] and not snapshot["overflow"]
                and len(snapshot["windows"]) <= 1
                and all(item["hwnd"] == window and item.get("cloak") == 1 for item in snapshot["windows"])
                for snapshot in (before, after)
            ),
            f"Unattributed update {present} is outside the proven hidden interval.",
        )
        unknown_prefix.append({"presentedQpc": present, "readbackEndedQpc": after["endedQpc"]})
    unattributed_prefix = len(unknown_prefix) + len(precloak_prefix) + len(release_overlap_prefix)
    require(
        summary["unattributed"] == summary["unstyled"] == unattributed_prefix
        and summary["background"] == len(backdrop_prefix) + sum(
            frame["frame"] == BACKGROUND for frame in proven_desktop_prefix
        )
        and summary["auxiliaryFrames"] == sum(
            frame["frame"] == AUXILIARY for frame in proven_desktop_prefix
        )
        and summary["styled"] == len(visible)
        and summary["firstOwnedCaptionQpc"] == candidate["presentedQpc"],
        "The raw frame counts do not match the verified popup interval.",
    )
    require(
        all(
            frame["frame"] == STYLED and frame["hwnd"] == window and frame["pid"] == pid
            and not frame.get("unsupportedGeometry") and not frame.get("overlappingWindow")
            and frame["physicalButtonDiameter"] > 0
            for frame in visible
        ),
        "At least one update after release lacks verified popup geometry and replacement pixels.",
    )
    return {
        ("firstVisibleOwnerlessDialogCaptionVerified" if ownerless_dialog else
         "firstVisiblePopupCaptionVerified"): True,
        "fullDesktopFirstCaptionFrameVerified": summary["firstOwnedCaptionVerified"],
        "windowHwnd": window,
        "ownerHwnd": owner,
        "triggerHwnd": route.get("popupTriggerHwnd", owner),
        "inheritedCloak": bool(inherited_owner),
        "pid": pid,
        "cloakAcquiredQpc": acquired,
        "releaseStartedQpc": release,
        "rootReleaseEndQpc": root_ready,
        "surfaceReadyQpc": surface_ready,
        "titleReadyQpc": title_ready,
        "captionRenderer": "separate-surface" if surface_ready else "native-root",
        "paintsBeforeRelease": paints,
        "unattributedUpdatesBeforeCloak": precloak_prefix,
        "unattributedUpdatesWithinCloak": unknown_prefix,
        "backdropCropUpdatesWithinCloak": backdrop_prefix,
        "preReleaseUpdatesReadAcrossRelease": release_overlap_prefix,
        "provenDesktopPrefix": proven_desktop_prefix,
        "firstVisiblePopupCaptionQpc": first["presentedQpc"],
        "styledPopupFrames": len(visible),
        "coalescedUpdatesBeforeRelease": sum(frame["accumulated"] - 1 for frame in prefix),
        "coalescedUpdatesAfterFirstVisibleFrame": sum(frame["accumulated"] - 1 for frame in visible[1:]),
        "entireCaptureUncoalesced": not summary["coalesced"],
    }



def verify_application(capture, startup_owned_popup=False):
    log = capture.with_suffix(".log").read_text(encoding="utf-8-sig")
    route = read_json(capture / "startup-route.json")
    summary = read_json(capture / "caption-pixels.json")
    frames = [json.loads(line) for line in
              (capture / "caption-frames.jsonl").read_text(encoding="utf-8-sig").splitlines()]
    require(
        route["desktopStartupPolicy"] and not route["negativeControl"]
        and route["captureTarget"] == "application-startup" and route["applicationCloakEvidence"]
        and not route["popupOwnerHwnd"] and "topology-overflow=0" in log,
        "The capture lacks an application-root cloak observation.",
    )
    require(
        frames and len(frames) == summary["sampleCount"] == summary["presentedFrames"]
        and all(row["accumulated"] >= 1 for row in frames)
        and all(left["presentedQpc"] < right["presentedQpc"] for left, right in zip(frames, frames[1:]))
        and sum(row["accumulated"] - 1 for row in frames) == summary["coalesced"]
        and not any(summary[field] for field in (
            "unavailable", "overflow", "multipleRoots", "changedRootSets", "invalidGeometry", "disappeared",
        )),
        "The application ledger has missing or ambiguous updates.",
    )
    first = next((row for row in frames if row["hwnd"]), None)
    require(first, "No compositor update was attributed to the application root.")
    hwnd, pid = first["hwnd"], first["pid"]
    window = re.search(
        rf"^  window-type; class=(.+?) ownerClass=(.*?) childPaths=\d+ hwnd={hwnd} ownerHwnd=(\d+)$",
        log, re.MULTILINE,
    )
    require(pid > 0 and window, "The compositor HWND lacks a recorded window relationship.")
    window_class, owner_class, owner_text = window.groups()
    owner = int(owner_text)
    require(bool(owner) == startup_owned_popup and bool(owner_class) == startup_owned_popup and owner != hwnd,
            "The compositor HWND does not match the requested startup window role.")
    if startup_owned_popup:
        owner_events = re.findall(
            rf"^  topology; event=(\w+) tick=\d+ pid={pid} hwnd=0*{owner:X} (.+)$", log, re.MULTILINE,
        )
        if owner_events and owner_events[-1][0] == "destroy":
            owner_events.pop()
        owner_identity = rf"root=0*{owner:X} owner=0+ class={re.escape(owner_class)}"
        require(len(owner_events) == 1 and owner_events[0][0] == "create"
                and re.fullmatch(owner_identity, owner_events[0][1]),
                "The direct owner was not uniquely created and kept hidden.")
    events = re.findall(
        rf"^  topology; event=(\w+) tick=\d+ pid={pid} hwnd=0*{hwnd:X} "
        rf"root=0*{hwnd:X} owner=0*{owner:X} class={re.escape(window_class)}$", log, re.MULTILINE,
    )
    if events and events[-1] == "destroy":
        events.pop()
    require(sorted(events) == ["cloak", "create", "show", "uncloak"]
            and events.index("cloak") < events.index("show") < events.index("uncloak"),
            "The application root was not uniquely shown under cloak.")
    clocks = re.findall(
        rf"^  startup-release-clock; pid={pid} hwnd=0*{hwnd:X} acquiredQpc=(\d+) beginQpc=(\d+) "
        r"rootEndQpc=(\d+) surfaceEndQpc=(\d+) paintsBeforeRelease=(\d+)$", log, re.MULTILINE,
    )
    require(len(clocks) == 1, "The application root lacks a unique release clock.")
    acquired, release, root_end, surface_end, paints = map(int, clocks[0])
    require(
        0 < acquired < release <= root_end and paints > 0
        and (surface_end >= root_end if surface_end else not first.get("captionSurface")),
        "The application did not complete a protected caption paint.",
    )
    require(first["presentedQpc"] >= (surface_end or root_end) and first["accumulated"] == 1,
            "The first application update predates release or was merged.")

    hidden, visible = [], []
    hidden_owner = {"hwnd": owner, "pid": pid, "visible": False, "unownedRoot": True}
    for row in frames:
        present = row["presentedQpc"]
        if present >= release:
            require(
                row["hwnd"] == hwnd and row["pid"] == pid and row["frame"] == STYLED
                and row["physicalButtonDiameter"] > 0 and not row.get("overlappingWindow")
                and not row.get("unsupportedGeometry") and not row.get("captionSurfaceGeometryChanged"),
                f"Update {present} after release is unstyled or unassignable.",
            )
            if startup_owned_popup:
                require(row.get("startupOwner") == hidden_owner,
                        f"Update {present} lacks a stable hidden direct owner in the popup process.")
            else:
                require(not row.get("startupOwner"), f"Update {present} records a direct owner for an application root.")
            visible.append(present)
            continue

        before = row.get("visibleRootsBeforeReadback")
        after = row.get("visibleRootsAfterReadback")
        require(
            row["hwnd"] == 0 and row["frame"] in (BACKGROUND, AUXILIARY, CHANGED)
            and before and after and present <= before["beganQpc"] <= before["endedQpc"]
            <= after["beganQpc"] <= after["endedQpc"] < release
            and all(snapshot["enumerated"] and not snapshot["overflow"] and len(snapshot["windows"]) <= 1
                    and all(item["hwnd"] == hwnd and item.get("cloak") == 1 for item in snapshot["windows"])
                    and (not snapshot["windows"] or snapshot["endedQpc"] >= acquired)
                    for snapshot in (before, after)),
            f"Update {present} has no proof that the application root was absent or cloaked.",
        )
        hidden.append({"presentedQpc": present, "accumulated": row["accumulated"], "frame": row["frame"],
                       "readbackEndedQpc": after["endedQpc"]})
    require(visible and summary["styled"] == len(visible) and summary["firstOwnedCaptionQpc"] == visible[0],
            "The application visible-frame ledger and summary disagree.")
    result = {
        "fullDesktopFirstCaptionFrameVerified": summary["firstOwnedCaptionVerified"],
        "windowHwnd": hwnd,
        "pid": pid,
        "windowClass": window_class,
        "cloakAcquiredQpc": acquired,
        "releaseStartedQpc": release,
        "titleReadyQpc": surface_end or root_end,
        "paintsBeforeRelease": paints,
        "preReleaseUpdates": hidden,
        "coalescedUpdatesBeforeRelease": sum(row["accumulated"] - 1 for row in hidden),
        "coalescedUpdatesAfterFirstVisibleFrame": sum(row["accumulated"] - 1
                                                     for row in frames if row["presentedQpc"] > visible[0]),
    }
    if startup_owned_popup:
        result.update(firstVisiblePopupCaptionVerified=True, ownerHwnd=owner, ownerClass=owner_class,
                      firstVisiblePopupCaptionQpc=visible[0], styledPopupFrames=len(visible))
    else:
        result.update(firstVisibleApplicationCaptionVerified=True, firstVisibleCaptionQpc=visible[0],
                      styledApplicationFrames=len(visible))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--allow-coalescing-outside-first", action="store_true",
                        help="Allow measured hidden updates and later gaps. Require a single verified first visible frame.")
    startup = parser.add_mutually_exclusive_group()
    startup.add_argument("--application-root", action="store_true",
                         help="Verify an ownerless root with application cloak snapshots.")
    startup.add_argument("--startup-owned-popup", action="store_true",
                         help="Verify a naturally launched popup directly owned by a hidden root.")
    startup.add_argument("--ownerless-dialog", action="store_true",
                         help="Verify a same-process unowned dialog opened by a captured button request.")
    args = parser.parse_args()
    try:
        if args.application_root or args.startup_owned_popup:
            verdict = verify_application(args.capture, args.startup_owned_popup)
        else:
            verdict = verify(args.capture, args.allow_coalescing_outside_first, args.ownerless_dialog)
        print(json.dumps(verdict, indent=2))
    except (OSError, ValueError, KeyError, TypeError) as error:
        if args.application_root:
            key = "firstVisibleApplicationCaptionVerified"
        elif args.ownerless_dialog:
            key = "firstVisibleOwnerlessDialogCaptionVerified"
        else:
            key = "firstVisiblePopupCaptionVerified"
        print(json.dumps({key: False, "reason": str(error)}, indent=2))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
