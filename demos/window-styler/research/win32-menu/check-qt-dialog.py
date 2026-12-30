"""Compare Qt wizard controls before, during and after the system caption handoff."""
import json
import sys
from pathlib import Path


def sample(directory):
    path, = directory.glob("*.json")
    tree = json.loads(path.read_bytes())
    assert not tree["navigationFailures"] and not tree["exhausted"]
    elements = tree["elements"]
    window = elements[0]["rect"]
    controls = [item for item in elements if item.get("class") == "QPushButton"]
    assert controls and all(not item["offscreen"] for item in controls)
    return {
        "window": window,
        "titleBars": sum(item["controlType"] == 50037 for item in elements),
        "buttons": [(item["enabled"], item["rect"]) for item in controls],
    }


def verify(original, attached, restored):
    assert original == restored, "window or buttons not restored"
    assert original["titleBars"] == 1 and not attached["titleBars"]
    left, top, right, bottom = attached["window"]
    x, y, r, b = original["window"]
    assert (left, right) == (x, r)
    for (enabled, old), (active, new) in zip(original["buttons"], attached["buttons"], strict=True):
        assert enabled == active and old[::2] == new[::2]
        assert top <= new[1] < new[3] <= bottom and new[3] - new[1] == old[3] - old[1]
        # Top and bottom groups are anchored to opposite client edges.
        assert new[1] - top == old[1] - y or bottom - new[3] == b - old[3], "page anchor changed"


if __name__ == "__main__":
    baseline, layout = map(Path, sys.argv[1:])
    original = sample(baseline)
    attached = sample(layout / "attached")
    restored = sample(layout / "restored")
    verify(original, attached, restored)
    print(json.dumps(dict(original=original, attached=attached, restored=restored), indent=2))
