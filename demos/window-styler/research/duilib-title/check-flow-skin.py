"""Check external DuiLib flow skins and export isolated title rows for FlowSkin.exe."""

import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
from xml.etree import ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "duilib-title"))
import flow_skin as flow

source, output = map(Path, sys.argv[1:])
output.mkdir(exist_ok=True, parents=True)


def name(n):
    return flow.role(n) or n.get("name", "").lower()


def business(root):
    return [
        (
            n.tag,
            {
                k: v
                for k, v in n.attrib.items()
                if k != "width" or n.tag != "HorizontalLayout"
            },
        )
        for n in root.iter()
        if name(n) and name(n) not in flow.COLORS
    ]


assert list(flow.COLORS.values()) == ["#FFFF5F57", "#FFFFBD2E", "#FF28C840", "#FF28C840"]
flow._install_assets(flow._assets(output, "install"), [])
hits = 0
for path in sorted(source.glob("*.xml")):
    raw = path.read_bytes()
    try:
        data = flow.prepare(raw)
    except (ValueError, ET.ParseError):
        continue
    before, after = flow._layout_view(raw)[0], flow._layout_view(data)[0]
    assert business(before) == business(after)
    if any("wcId" in n.attrib for n in before):
        assert raw.partition(b"<HorizontalLayout")[0] == data.partition(b"<HorizontalLayout")[0]
    if any(n.get("name", "").lower() == "cancelbtn" and flow.role(n) for n in before):
        assert raw.count(b"IDS_COMMON_CANCEL") == data.count(b"IDS_COMMON_CANCEL") == 1
        assert raw.partition(b"IDS_COMMON_CANCEL")[2] == data.partition(b"IDS_COMMON_CANCEL")[2]
        try:
            flow.prepare(raw.replace(b"IDS_COMMON_CANCEL", b"IDS_COMMON_BACK"))
        except ValueError:
            pass
        else:
            raise AssertionError("accepted an unrelated footer command")
    parents = {c: n for n in after.iter() for c in n}
    rows = [
        n
        for n in after.iter("HorizontalLayout")
        if len(n) and name(n[0]) in flow.COLORS
    ]
    for role, color in flow.COLORS.items():
        old = [n for n in before.iter() if name(n) == role]
        new = [n for n in after.iter() if name(n) == role]
        assert len(old) == len(new)
        for a, b in zip(old, new):
            assert all(a.get(k) == b.get(k) for k in flow.KEEP)
            assert (
                b.get("textcolor") == color
                and b.get("width") == "20"
                and not b.get("text")
                and flow._asset(color) in b.get("normalimage", "")
                and flow._asset(color, "hot") in b.get("hotimage", "")
                and flow._asset(color, "pushed") in b.get("pushedimage", "")
                and flow._asset("#FF969696") in b.get("disabledimage", "")
                and "float" not in b.attrib
                and "pos" not in b.attrib
            )
            assert parents[b] in rows
    for i, row in enumerate(rows):
        roles = [name(n) for n in row if name(n) in flow.COLORS]
        assert [name(n) for n in row[: len(roles)]] == [
            k for k in flow.COLORS if k in roles
        ]
        if (
            parents[row].tag == "VerticalLayout"
            and parents[row].get("width")
            and parents[row] in parents
            and parents[parents[row]].tag == "HorizontalLayout"
            and parents[parents[row]][0] is parents[row]
        ):
            row = parents[parents[row]]
        window = ET.Element("Window")
        window.append(row)
        target = path.name if len(rows) == 1 else f"{path.stem}-{i}.xml"
        ids = {name(n): n.get("name") for n in row.iter() if name(n) in flow.COLORS}
        (output / (target + ".roles")).write_text(
            "".join(ids.get(k, "") + "\n" for k in flow.COLORS), encoding="utf-8"
        )
        (output / target).write_bytes(ET.tostring(window, encoding="utf-8"))
    assert rows
    try:
        flow.prepare(data)
    except ValueError:
        pass
    else:
        raise AssertionError("duplicate conversion")
    assert path.read_bytes() == raw
    hits += 1
print("converted", hits)
assert hits

# Only exercise the installer on a new test directory.
with TemporaryDirectory() as folder:
    work = Path(folder)

    def view():
        return {p.name: p.read_bytes() for p in work.glob("*.xml")}

    for path in source.glob("*.xml"):
        (work / path.name).write_bytes(path.read_bytes())
    original = view()
    assert flow.directory(work, "plan")["matched"] == hits
    write = flow._write

    def fail(path, value):
        if (
            path.parent == work
            and path.suffix == ".xml"
            and len([n for n, data in view().items() if original[n] != data]) == 1
            and value != original[path.name]
        ):
            raise OSError("simulated interrupted write")
        write(path, value)

    if hits > 1:
        with patch.object(flow, "_write", fail):
            try:
                flow.directory(work, "install")
            except OSError as exc:
                assert str(exc) == "simulated interrupted write"
            else:
                raise AssertionError("missing failure")
        assert view() == original
    result = flow.directory(work, "install")
    assert result["changes"] == hits
    assert flow.directory(work, "verify")["changes"] == 0
    assert flow.directory(work, "install")["changes"] == 0
    file = work / result["files"][-1]
    old = file.read_bytes()
    file.write_bytes(old + b" ")
    current = view()
    try:
        flow.directory(work, "restore")
    except ValueError:
        pass
    else:
        raise AssertionError("changed skin not detected")
    assert current == view()
    file.write_bytes(old)
    assert flow.directory(work, "restore")["changes"] == hits
    assert view() == original
    print("verified rollback, install, no-op, conflict and restore", len(original))
