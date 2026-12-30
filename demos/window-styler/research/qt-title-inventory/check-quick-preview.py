"""Check the mixed Qt Widgets / Quick preview from two existing isolated runs."""
import json
from pathlib import Path
import re
import sys


def body(folder):
    source, = folder.glob("*.json")
    data = json.loads(source.read_text(encoding="utf-8-sig"))
    assert data["hr"] == 0 and not data["navigationFailures"] and not data["exhausted"]
    root, *rows = data["elements"]
    central, = (r for r in rows if r["parent"] == root["id"] and r["class"] == "QWidget")
    ids = {root["id"]: 0}
    content, chrome = [], []
    for r in rows:
        if r == central or r["parent"] in ids and r["parent"] != root["id"]:
            ids[r["id"]] = len(ids)
            content.append((ids[r["parent"]], r["class"], r["controlType"], r["offscreen"], r.get("enabled")))
        else:
            chrome.append(r["controlType"])
    assert any(row[1] == "QPushButton" and row[-1] for row in content)
    assert any(row[1] == "QPlainTextEdit" for row in content)
    return data["pid"], content, chrome


def check(run):
    log = (run / "desktop.log").read_text(encoding="utf-8-sig")
    assert all(k in log for k in ("restored=1 aliveOwned=1", "exitedAfterClose=1", "failures=0;",
                                 "child-exit=0; timed-out=0; inactive=1"))
    return log


baseline, exercise = map(Path, sys.argv[1:])
first = check(baseline)
assert "captionRepaints=0" in first and "originalsVisible=0 originalsEnabled=0 count=4" in first
pid, before, lamps = body(baseline / "layout/attached")
after_pid, after, original = body(baseline / "layout/restored")
assert pid == after_pid and before == after
assert lamps == [50010] + 4 * [50011] and original.count(50000) == 3 and original.count(50037) == 1
log = check(exercise)
frames = [line for line in log.splitlines() if " eligible=1 " in line]
assert len(frames) == 3 and all(all(item in line for item in ("ownedAtShowNotification=1",
    "synchronous=1 timing=1", "adapter=256")) for line in frames)
assert sum("closedAfterLayout=1" in line for line in frames) == 2
handles = re.findall(r"dialog-show; hwnd=(\w+) layout=\d+x\d+ visible=0 enabled=0 origin=1 ready=1", log)
assert len(set(handles)) == 2
events = (exercise / "preview.log").read_text().splitlines()
assert events.count("shown=QDialog modal=0") == 2
for name in ("mainPaint", "editor", "viewPresent", "viewUnowned", "preview", "maximized", "restored",
             *(key + i for i in ("1", "2") for key in ("dialogPaint", "dialogTheme", "rejected", "returned"))):
    assert events.count(name + "=1") == 1 and name + "=0" not in events, name
print(json.dumps(dict(bodyNodes=len(before), originalButtons=original.count(50000), dialogs=handles)))
