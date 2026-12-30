"""Exercise upgrades on an isolated copy of a previously managed skin."""
import json
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "duilib-title"))
import flow_skin as flow

source = Path(sys.argv[1])
sub = ".windowchanger-flow"
with TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / sub).mkdir()
    manifest = root / sub / "files.json"
    previous = (source / sub / manifest.name).read_bytes()
    manifest.write_bytes(previous)
    names = list(json.loads(previous))
    for name in names:
        for item in (Path(name), Path(sub, name + ".bak")):
            (root / item).write_bytes((source / item).read_bytes())

    def snapshot():
        return {n: (root / n).read_bytes() for n in names}

    old = snapshot()
    changes = flow.directory(root, "plan")["changes"]
    assert changes > 1 and manifest.read_bytes() == previous and snapshot() == old
    write = flow._write
    interrupted = {}

    def fail(path, data):
        if path.parent == root and not interrupted and snapshot() != old:
            interrupted.update(snapshot())
            interrupted["manifest"] = manifest.read_bytes()
            raise OSError("second XML")
        write(path, data)

    with patch.object(flow, "_write", fail):
        try:
            flow.directory(root, "install")
        except OSError as exc:
            assert str(exc) == "second XML"
        else:
            raise AssertionError("expected rollback")
    assert snapshot() == old and manifest.read_bytes() == previous
    manifest.write_bytes(interrupted.pop("manifest"))
    for name, data in interrupted.items():
        (root / name).write_bytes(data)
    assert flow.directory(root, "install")["changes"] == changes - 1
    assert flow.directory(root, "verify")["matched"] == len(names)
    assert flow.directory(root, "install")["changes"] == 0
    flow.directory(root, "restore")
    assert all(data == (source / sub / (n + ".bak")).read_bytes()
               for n, data in snapshot().items())
    manifest.write_bytes(previous)
    assert flow.directory(root, "install")["changes"] == len(names)
    print("upgrade, rollback, resume, restore and reinstall OK", changes, len(names))
