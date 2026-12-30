"""Exercise a standalone Qt raster widget with a generated local preview."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
for name in ("release", "plugin-build", "application", "out"):
    parser.add_argument("--" + name, type=Path, required=True)
args = parser.parse_args()
app = args.application.resolve(strict=True)
base = args.release.resolve(strict=True)
plugins = args.plugin_build.resolve(strict=True) / "canvas"
out = args.out.resolve()
if app.name.lower() != "pixeltool.exe" or not (plugins / "generic/CanvasSurvey.dll").is_file():
    parser.error("Expected the installed Qt pixel viewer and the test-only CanvasSurvey plugin")
live = subprocess.check_output(["tasklist.exe", "/fi", "imagename eq " + app.name, "/fo", "csv", "/nh"])
if b'"pixeltool.exe"' in live.lower():
    parser.error("The viewer is already open")
out.mkdir(parents=True)
preview = out / "preview.ppm"
preview.write_bytes(b"P6\n64 64\n255\n" + bytes(k for y in range(64) for x in range(64) for k in (x*4, y*4, (x^y)*4)))
env = {k:v for k,v in os.environ.items() if not k.startswith(("WC_SURVEY_", "QT_"))}
env.update(QT_PLUGIN_PATH=str(plugins), WC_CANVAS_CHECK=str(out))
inputs = [app, preview, plugins / "generic/CanvasSurvey.dll", app.parent / "Qt6Widgets.dll"]
(out / "inputs.json").write_text(json.dumps({p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}, indent=2))
cmd = [base / "IsolatedDesktopRunner.exe", "--inactive", "--timeout-ms", "23000", "--startup-desktop",
       base / "InstalledWindowProbe.exe", base / "ControllerTestHost.exe", "--sample-profile", out / "profile",
       "--observe-ms", "2600", "--restoration-snapshots", "--layout-buttons", out / "layout",
       "--idle-sample-ms", "1100", "RasterCanvas", app,
       subprocess.list2cmdline(["-plugin", "WindowChangerTitleSurvey", preview.as_posix()])]
with (out / "desktop.log").open("xb") as log:
    run = subprocess.run(cmd, cwd=out, env=env, stdout=log, stderr=subprocess.STDOUT)
desktop = (out / "desktop.log").read_text(encoding="utf-8-sig", errors="replace")
data = (out / "canvas.log").read_text().splitlines() if (out / "canvas.log").is_file() else []
print(out, *data, sep="\n")
conditions = ("ownedAtShowNotification=1", "adapter=256", "originalLayoutReady=1",
              "originalsVisible=0 originalsEnabled=0 count=4", "restored=1 aliveOwned=1",
              "exitedAfterClose=1", "failures=0;", "child-exit=0; timed-out=0; inactive=1")
missing = [v for v in conditions if v not in desktop]
for name in ["firstPaint", "raster", "early", "initial", "canvasZoom", "theme", "maximized", "restored"]:
    if name+"=1" not in data:
        missing.append(name)
if run.returncode or missing:
    raise SystemExit(f"Missing checks {missing}. Inspect desktop.log")
