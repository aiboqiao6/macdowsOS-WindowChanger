"""Observe a Qt 6 panel host on an inactive desktop and check controller release."""
import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
import subprocess


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("application", "build", "plugin-build", "reference", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--help-collection", action="store_true",
                        help="Use a disposable help collection and visit native tabbed panel groups")
    parser.add_argument("--live-tool", action="store_true",
                        help="Start the desktop controller after a stock floating panel has painted")
    parser.add_argument("--cap-tool", action="store_true",
                        help="Temporarily cap the existing content at its current width in the isolated live tool")
    parser.add_argument("--locked-tool", action="store_true",
                        help="Keep the original content at its current width through takeover and release")
    parser.add_argument("--relax-tool", action="store_true",
                        help="Start with a fixed body width and release only its minimum after controller discovery")
    parser.add_argument("--reveal-panel", action="store_true",
                        help="Open a single hidden stock panel with its view action and hide it again after release")
    parser.add_argument("--translation-preview", action="store_true",
                        help="Use the generated, previously observed local form and its translation")
    parser.add_argument("--maximize-preview", type=Path, metavar="BASELINE",
                        help="Exercise the document green button and detach while merged with the host menu")
    parser.add_argument("--float-preview", type=Path, metavar="BASELINE",
                        help="Float, maximize and restore a generated preview before docking again")
    args = parser.parse_args()
    if args.help_collection and (args.live_tool or args.translation_preview or args.reveal_panel):
        parser.error("The help collection owns a separate generated document and tab sequence")
    if args.locked_tool and (args.relax_tool or not args.cap_tool):
        parser.error("Use --locked-tool with --live-tool --cap-tool and without --relax-tool")
    if args.relax_tool and not args.cap_tool:
        parser.error("Use --relax-tool with --live-tool --cap-tool")
    if args.cap_tool and not args.live_tool:
        parser.error("Use --cap-tool with --live-tool")
    if args.live_tool and args.reveal_panel:
        parser.error("Use a separate sample for a pre-existing floating tool")
    if args.float_preview and not args.translation_preview:
        parser.error("Use --float-preview with --translation-preview")
    if args.maximize_preview and not args.translation_preview:
        parser.error("Use --maximize-preview with --translation-preview")
    if args.translation_preview and not args.reveal_panel:
        parser.error("Use the generated translation only in the late panel check")
    app = args.application.resolve(strict=True)
    base = args.build.resolve(strict=True) / "Release"
    plugin = args.plugin_build.resolve(strict=True) / "plugins"
    ref = args.reference.resolve(strict=True)
    previous = read(ref / "launch.json")
    stock = read(ref / "windows.json")
    if (previous["exit"] or previous["pid"] != stock["pid"] or not stock.get("ready")
            or previous["compiler"] != "msvc" or not app.samefile(previous["application"])
            or not stock.get("frameEvents") or stock.get("modal")):
        parser.error("Use a completed --frame-history startup of this application")
    if args.help_collection != ("Local.qhcp" in previous["sha256"]):
        parser.error("Use --help-collection exactly when the reference used an isolated help collection")
    frames = [w for w in stock["windows"] if w.get("main")]
    if (len(frames) != 1 or not frames[0]["unchanged"] or not frames[0]["nativeTitle"]
            or not frames[0]["docked"] or frames[0]["customDockTitles"]):
        parser.error("Expected a native main frame with standard panels")
    docs = frames[0]["mdiCaptions"]
    if args.translation_preview:
        if (len(docs) != 1 or docs[0]["visible"] or not docs[0]["body"] or docs[0]["menu"]
                or "QDockWidget" not in docs[0].get("ancestors", [])):
            parser.error("Use a --translation-preview reference with one hidden panel document")
    elif any(d["visible"] or d["body"] for d in docs):
        parser.error("Expected no open document")
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.read(base / "adapters.ini", encoding="utf-8-sig")
    module = cfg["Adapter256"]["File"]
    if cfg["Adapter256"]["QtVersion"] != stock["qt"] or stock["qt"] != "6.11.1":
        parser.error("Expected the registered Qt 6.11.1 MSVC kit")
    runner = base / "IsolatedDesktopRunner.exe"
    test = base / "ControllerQtTests.exe"
    controller = base / "ControllerQtTestHost.exe"
    matched = [app, base / module, *(app.parent / f"Qt6{x}.dll" for x in ("Core", "Gui", "Widgets"))]
    files = [*matched, plugin / "generic/TitleSurvey.dll", runner, test, controller, base / "WindowStyleHost.exe"]
    hashes = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
    # The passive form baseline never owns the document. Test a candidate
    # against it only if the application, Qt and the two inputs still match.
    if args.translation_preview:
        matched.remove(base / module)
    if any(previous["sha256"].get(f.name) != hashes[f.name] for f in matched):
        parser.error("Application, adapter or runtime changed since the reference")
    active = subprocess.check_output(["tasklist.exe", "/fi", "imagename eq " + app.name, "/fo", "csv", "/nh"])
    if b'"' + os.fsencode(app.name.lower()) + b'"' in active.lower():
        parser.error("Sample already running")
    out = args.out.resolve()
    out.mkdir()
    if args.translation_preview:
        from survey import write_preview
        write_preview(out, hashes)
        if any(previous["sha256"].get(k) != hashes[k] for k in ("Preview.ui", "Preview_de.ts")):
            parser.error("Generated inputs must match the passive reference")
    if args.help_collection:
        from survey import help_collection
        local = {k: v for k, v in os.environ.items() if not k.startswith(("WC_SURVEY_", "QT_"))}
        local.update({k: str(out) for k in ("USERPROFILE", "HOME", "APPDATA", "LOCALAPPDATA", "TEMP", "TMP")})
        help_collection(out, app.parent, hashes, local)
        if any(previous["sha256"].get(k) != hashes[k] for k in
               ("Local.qhp", "Local.qhcp", "index.html", "qhelpgenerator.exe", "Qt6Help.dll")):
            parser.error("The help generator, original library and generated inputs must match the reference")
    (out / "inputs.json").write_text(json.dumps(hashes, indent=2) + "\n", encoding="utf-8")
    env = {k: v for k, v in os.environ.items() if not k.startswith("WC_SURVEY_")}
    env.update(WC_TEST_WIDGET_MODULE=module)
    if args.help_collection:
        env["WC_SURVEY_PANEL_VISIT"] = "1"
    if args.cap_tool:
        env["WC_SURVEY_CAP_TOOL"] = "1"
    if args.locked_tool:
        env["WC_SURVEY_LOCK_TOOL"] = "1"
    if args.relax_tool:
        env["WC_SURVEY_RELAX_TOOL"] = "1"
    if args.float_preview:
        launch = read(args.float_preview / "launch.json")
        stock_float = read(args.float_preview / "windows.json")
        stages = stock_float.get("previewPanel", {})
        if (launch["exit"] or launch["pid"] != stock_float["pid"] or not stock_float["ready"]
                or not stages.get("attempted") or stages.get("normal") != stages.get("redocked")
                or stages.get("floating") != stages.get("floatingAgain")
                or any(launch["sha256"].get(f.name) != hashes[f.name] for f in matched)
                or any(launch["sha256"].get(k) != hashes[k] for k in ("Preview.ui", "Preview_de.ts"))):
            parser.error("Expected a stock floating preview with the same runtime and inputs")
        for key in ("floating", "floatingMax"):
            state = stages.get(key, {})
            if (not state.get("samePanel") or not state["mainMenu"] or not state["floating"]
                    or state["maximized"] != (key == "floatingMax") or state["ownRow"] or state["group"]
                    or state["topMargin"] <= 0 or not state["fills"] or not state["visible"]):
                parser.error("Expected a floating document with its own original title")
        env["WC_SURVEY_PREVIEW_FLOAT"] = "1"
    if args.maximize_preview:
        normal = read(args.maximize_preview / "launch.json")
        stock_preview = read(args.maximize_preview / "windows.json")
        comparison = stock_preview.get("previewPanel", {})
        original = comparison.get("maximized", {})
        if (normal["exit"] or normal["pid"] != stock_preview["pid"] or not stock_preview["ready"]
                or not comparison.get("attempted") or not original.get("maximized") or not original.get("embedded")
                or not original["outer"]["icon"] or not original["outer"]["buttons"]
                or not original["groupEnabled"] or not original["groupVisible"]
                or comparison["normal"] != comparison["restored"]
                or any(normal["sha256"].get(f.name) != hashes[f.name] for f in matched)
                or any(normal["sha256"].get(k) != hashes[k] for k in ("Preview.ui", "Preview_de.ts"))):
            parser.error("Expected a stock maximize and restore cycle of this generated preview")
        # With both stock references, keep the document maximized while
        # transferring between its own title and the outer menu.
        env["WC_SURVEY_PREVIEW_TRANSFER" if args.float_preview else "WC_SURVEY_PREVIEW_MAX"] = "1"
    env["WC_SURVEY_LATE_PANEL" if args.reveal_panel else "WC_SURVEY_IDLE"] = "1"
    cmd = [runner, "--inactive", "--timeout-ms", "35000", "--startup-desktop", test, controller,
           "--installed-help-collection" if args.help_collection else
           "--installed-live-tool" if args.live_tool else "--installed-preview" if args.translation_preview else "--installed-panels", app, plugin, out]
    with (out / "desktop.log").open("wb") as log:
        result = subprocess.run(cmd, cwd=out, env=env, stdout=log, stderr=subprocess.STDOUT, check=False)
    data = read(out / "windows.json")
    desktop = (out / "desktop.log").read_text(encoding="utf-8", errors="replace")
    cycle = data["cycle"]
    after = [w for w in data["windows"] if w.get("main")]
    keys = ("window", "central", "centralLayout", "topSlot", "docked", "customDockTitles", "mdiAreas",
            "mdiCaptions", "tabs", "toolbars", "nativeTitle", "nativeMinimize", "nativeMaximize", "nativeClose")
    if args.translation_preview:
        keys = tuple(k for k in keys if k != "mdiCaptions")
        if len(after) != 1 or len(after[0]["mdiCaptions"]) != 1 or not cycle.get("previewRestored"):
            raise SystemExit(f"Missing document handoff. Inspect {out}")
        doc = after[0]["mdiCaptions"][0]
        if any(doc.get(k) != v for k, v in docs[0].items() if k != "paints"):
            raise SystemExit(f"Document structure changed after release. Inspect {out}")
    if (result.returncode or "child-exit=0; timed-out=0; inactive=1" not in desktop
            or "restore request=1 managed=1" not in desktop or not data["ready"] or data["adapterProbe"]
            or not cycle.get("pass") or not cycle.get("managed") or cycle["module"] != module
            or len(after) != 1 or any(frames[0][key] != after[0][key] for key in keys)):
        raise SystemExit(f"Panel startup or release check failed. Inspect {out}")
    if args.help_collection:
        visit = cycle.get("visit", {})
        if (not visit.get("pass") or not visit.get("returned") or visit.get("badPaints") or
                visit.get("tabActivations", 0) < 2 or not visit.get("originalSelection") or
                visit.get("total") != frames[0]["docked"] or len(visit.get("checks", [])) != visit["total"]):
            raise SystemExit(f"Incomplete native panel group visit. Inspect {out}")
        print("Panel grouping and commands", visit)
    if args.float_preview:
        if not cycle.get("floatPass") or not cycle["floatPaints"] or cycle["badFloatPaints"]:
            raise SystemExit(f"Floating document did not keep its own title. Inspect {out}")
        local = ("floatingMax", "redocked") if args.maximize_preview else (
            "floating", "floatingMax", "floatingAgain", "redocked")
        for key in local:
            current = cycle[key]
            if (not current["pass"] or not current["ownRow"] or
                    any(current[k] != value for k, value in stages[key].items() if k != "ownRow")):
                raise SystemExit(f"Unexpected document or menu change in {key}. Inspect {out}")
        if args.maximize_preview:
            for key in ("dockedMax", "redockedMax"):
                state = cycle[key]
                if (not state["pass"] or not state["title"]["originalOff"] or state["ownRow"]
                        or state["outer"]["actions"] != original["outer"]["actions"]
                        or state["topMargin"] != original["topMargin"] or not state["fills"]
                        or not state["title"]["paint"] or not state["title"]["menu"]):
                    raise SystemExit(f"Lost merged controls during {key}. Inspect {out}")
            print("Maximized document followed both panel transfers and restored. Local paints", cycle["floatPaints"])
        else:
            print("Float, maximize, restore, redock and release matched stock. Document paints", cycle["floatPaints"])
    elif args.maximize_preview:
        if (not cycle.get("cornersRestored") or cycle.get("previewReleasedState") != original
                or cycle.get("previewFinalState") != comparison["restored"]):
            raise SystemExit(f"Document menu or normal state differs from the original. Inspect {out}")
        print("Maximize, restore and release while maximized all matched the original host")
    if args.live_tool:
        idle = data["idle"]
        if args.locked_tool and not (cycle.get("fixedMounted") and cycle.get("fixedReturned")):
            raise SystemExit(f"Fixed width was not preserved. Inspect {out}")
        if args.relax_tool and not all(cycle.get(key) for key in
                                       ("fixedBeforeChange", "relaxedInPlace", "minimumReturned")):
            raise SystemExit(f"Live constraint change was not preserved. Inspect {out}")
        if args.cap_tool and (not cycle.get("capKept") or not cycle.get("capReturned")
                              or cycle.get("nativeMaximum") != cycle.get("testBodyLimit")):
            raise SystemExit(f"Width constraint was not preserved. Inspect {out}")
        if ("native tool before controller, listening=1" not in desktop or not cycle.get("nativePaints")
                or not cycle.get("paints") or not cycle.get("restoredInPlace") or cycle["hides"]
                or idle["elapsedMs"] < 2950 or not idle["rows"] or idle["rows"] != idle["panels"]
                or any(idle[key] < 0 for key in ("processCpuMs", "guiCpuMs", "controllerCpuMs"))):
            raise SystemExit(f"Incomplete live tool observation. Inspect {out}")
        print("Native paints", cycle["nativePaints"], "adapted", cycle["paints"],
              "restored", cycle["returned"], "idle", idle)
    elif args.reveal_panel:
        if (not cycle.get("revealed") or not cycle.get("hiddenAgain") or cycle.get("badLatePaints") != 0
                or cycle.get("firstBeforeShow", -1) + 1 != cycle["visible"] or cycle["visible"] != cycle["returned"]):
            raise SystemExit(f"Late panel did not complete the show and hide cycle. Inspect {out}")
        print("Revealed one panel, paints", cycle["latePaints"], "restored", cycle["returned"])
    else:
        print("Observed panels", cycle["visible"], "restored", cycle["returned"], "idle", data["idle"])


if __name__ == "__main__":
    main()
