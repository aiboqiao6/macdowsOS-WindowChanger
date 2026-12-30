"""Check the wizard and one surviving dialog, using saved layout traces only."""
import json
import re
import sys
from pathlib import Path


def check(folder, prompt):
    trace = (folder / "probe.log").read_text(encoding="utf-8-sig")
    driver = (folder / "driver.log").read_text(encoding="utf-8-sig")
    assert "PASS theme keeps both menus and wizard disabled" in driver
    assert "PASS red returns to same wizard" in driver and "PASS settings page 2" in driver
    if prompt:
        assert re.search(r"exit prompt \d+ QMessageBox native owner=[1-9]\d* adapter=301", driver)
        assert driver.count("exit action ") == 2
    else:
        assert "PASS settings page 3" in driver and "PASS settings reopened" in driver
        assert len(set(re.findall(r"SettingsDialog hwnd=(\d+)", driver))) == 2
    assert len(re.findall(r"dialog-show; .* visible=0 enabled=0 origin=1 ready=1", trace)) == 3
    assert "closedAfterLayout=1" in trace and "restored=2 aliveOwned=2" in trace
    assert "failures=0;" in trace and "child-exit=0; timed-out=0; inactive=1" in trace
    roles = {}
    for path in (folder / "layout" / "attached").glob("*.json"):
        trees = [json.loads(p.read_bytes()) for p in (path, folder / "layout" / "restored" / path.name)]
        assert all(not t["navigationFailures"] and not t["exhausted"] for t in trees)
        before, after = (t["elements"] for t in trees)
        def controls(items):
            return [(e["class"], e.get("enabled"), e["offscreen"]) for e in items if e.get("class")]
        assert controls(before) == controls(after)
        assert not any(e["controlType"] == 50037 for e in before)
        # A native owned message box is also a subtree of its wizard.
        assert sum(e["controlType"] == 50037 for e in after) == (2 if prompt and before[0]["class"] == "MaintenanceGui" else 1)
        roles[before[0]["class"]] = sum(e.get("class") == "QPushButton" for e in before)
    assert roles == ({"MaintenanceGui": 6, "QMessageBox": 2} if prompt else {"MaintenanceGui": 4, "SettingsDialog": 3})
    print("PASS", roles, "process exited after close:", "exitedAfterClose=1" in trace)


if __name__ == "__main__":
    check(Path(sys.argv[1]), sys.argv[2] == "prompt")
