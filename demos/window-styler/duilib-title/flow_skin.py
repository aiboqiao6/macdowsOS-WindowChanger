"""Prepare an external DuiLib XML title without rewriting the rest of the skin."""

import argparse
import json
import os
import re
from skin_lights import COLORS, DISABLED, png
from hashlib import sha256
from pathlib import Path
from tempfile import NamedTemporaryFile
from xml.etree import ElementTree as ET
from xml.parsers import expat

KEEP = {
    "name",
    "visible",
    "enabled",
    "tooltip",
    "tooltipid",
    "keyboard",
    "mouse",
    "focusenable",
    "foucsenable",
    "tabstop",
    "tag",
}


def _check(value, reason):
    if not value:
        raise ValueError(reason)


def _slot(item, name, *, floating=False):
    _check(
        item.tag == "Button"
        and not len(item)
        and item.get("float", "false") == ("true" if floating else "false"),
        "Expected a flow button",
    )
    keys = set(item.attrib) - KEEP
    _check(
        all(
            k in ("width", "height", "pos", "padding", "float") or k.endswith("image")
            for k in keys
        ),
        "Unknown button override or already prepared",
    )
    attrs = {k: v for k, v in item.attrib.items() if k in KEEP}
    attrs.update(
        width="20",
        wcLamp=COLORS[name],
        align="center",
        valign="vcenter",
        textcolor=COLORS[name],
        hottextcolor=COLORS[name],
        pushedtextcolor=COLORS[name],
        focusedtextcolor=COLORS[name],
        disabledtextcolor="#FF969696",
    )
    return ET.tostring(ET.Element("Button", attrs), encoding="utf-8")


def _layout_view(raw):
    """The native reader accepts two names on the outer vertical container.

    Expat does not. Mask just the second key for parsing. All output edits
    still use the original bytes, including both names in their original order.
    """
    try:
        return ET.fromstring(raw), raw
    except ET.ParseError as error:
        if error.code != expat.errors.codes[expat.errors.XML_ERROR_DUPLICATE_ATTRIBUTE]:
            raise
        parser = expat.ParserCreate()
        try:
            parser.Parse(raw, True)
        except expat.ExpatError:
            offset = parser.ErrorByteIndex
        else:
            raise
        if not re.match(rb"""name\s*=\s*["']""", raw[offset:]) or b"wcId" in raw:
            raise
        view = raw[:offset] + b"wcId" + raw[offset + 4:]
        root = ET.fromstring(view)
        shell = next((n for n in root.iter() if "wcId" in n.attrib), None)
        _check(
            root.tag == "Window" and "caption" in root.attrib
            and shell is not None and shell.tag == "VerticalLayout"
            and shell.get("name") and shell.get("wcId")
            and [n for n in root if n.tag not in ("Include", "Default")] == [shell],
            "Duplicate name outside the main container",
        )
        return root, view


def _spans(raw, root):
    # Splice only the relevant tags. Preserve entities, includes, comments
    # and business text byte for byte.
    parser = expat.ParserCreate()
    elements = iter(root.iter())
    spans = {}

    def start(tag, attrs):
        node = next(elements)
        _check(node.tag == tag and node.attrib == attrs, "Unexpected XML structure")
        i = parser.CurrentByteIndex
        end = re.compile(rb"""(?:[^>"']|"[^"]*"|'[^']*')*>""").match(raw, i)
        _check(end, "Bad XML attribute")
        spans[node] = (i, end.end())

    parser.StartElementHandler = start
    parser.Parse(_layout_view(raw)[1] if any("wcId" in n.attrib for n in root) else raw, True)
    return spans


def _edit(raw, changes):
    boundary = len(raw)
    for i, j, value in sorted(changes, reverse=True):
        _check(i <= j <= boundary, "Overlapping skin edits")
        raw = raw[:i] + value + raw[j:]
        boundary = i
    _layout_view(raw)
    return raw


def _paged(raw, root, parents, commands):
    # Repeated names are valid only in separate page headers. Preserve
    # the relative lookup order of each role and the host's page ownership.
    children = [c for c in root if c.tag != "Include"]
    _check(
        len(children) == 1 and re.fullmatch(r"0,0,0,[1-9]\d*", root.get("caption", "")),
        "Unknown paged frame",
    )
    shell = children[0]
    spans = _spans(raw, root)
    changes = []

    def remove(item):
        i, j = spans[item]
        _check(raw[i:j].endswith(b"/>"), "Expected a leaf")
        changes.append((i, j, b""))

    def prepend(row, lamps):
        _check(
            row.tag == "HorizontalLayout"
            and not set(row.attrib).difference(
                {"name", "height", "bkcolor", "bordercolor", "bordersize"}
            ),
            "Nonstandard page header",
        )
        end = spans[row][1]
        changes.append((end, end, lamps))

    def tail(row, items, *, banner=False):
        group = parents[items[0]]
        _check(
            row.tag == "HorizontalLayout"
            and len(row) == 2
            and row[0].tag == ("Control" if banner else "HorizontalLayout")
            and row[1] is group
            and group.tag == "HorizontalLayout"
            and list(group) == items
            and set(group.attrib) <= {"width", "inset"},
            "Expected a dedicated command group",
        )
        prepend(row, b"".join(_slot(c, role(c)) for c in reversed(items)))
        for c in items:
            remove(c)
        end = spans[group][1] - 1
        changes.append((end, end, b' visible="false"'))

    names = [n.get("name").lower() for n in commands]
    roles = [role(n) for n in commands]
    if shell.tag == "VerticalLayout" and roles == ["closebtn", "closebtn"]:
        # Each notification tab owns its own close callback and its own
        # icon/label. Do not flatten the tabs or change the shell visibility.
        _check(
            len(shell)
            and shell[0].tag == "TabLayout"
            and len(shell[0]) == 2
            and names[0] != names[1],
            "Expected two notification tabs",
        )
        for page, close in zip(shell[0], commands):
            row = parents[close]
            _check(
                page.tag == "VerticalLayout"
                and len(page)
                and page[0] is row
                and [c.tag for c in row]
                == [
                    "Control",
                    "VerticalLayout",
                    "Control",
                    "Label",
                    "Button",
                    "Control",
                ]
                and row[4] is close
                and row[3].get("float", "false") == "false"
                and all(
                    set(row[i].attrib) == {"width"} and not len(row[i])
                    for i in (0, 2, 5)
                ),
                "Unexpected notification title",
            )
            prepend(row, _slot(close, "closebtn"))
            remove(close)
    elif shell.tag == "VerticalLayout" and roles == ["minbtn", "closebtn"] * 2:
        # An alternate page may wrap the caption in a background image.
        # The duplicate minimize name must still resolve in page order.
        _check(
            len(shell) == 2
            and not shell.attrib
            and all(n.tag == "VerticalLayout" and len(n) for n in shell)
            and shell[0].get("visible", "true") == "true"
            and shell[1].get("visible") == "false"
            and names[0] == names[2]
            and names[1] != names[3],
            "Expected alternating banner pages",
        )
        banner = shell[1][0]
        _check(
            banner.tag == "HorizontalLayout"
            and len(banner) == 1
            and banner.get("bkimage")
            and banner[0].tag == "VerticalLayout"
            and len(banner[0])
            and all(
                not {"float", "pos", "padding", "inset"}.intersection(n.attrib)
                for n in (*shell, banner, banner[0])
            ),
            "Expected a full-width background",
        )
        tail(shell[0][0], commands[:2])
        tail(banner[0][0], commands[2:], banner=True)
    elif shell.tag == "HorizontalLayout":
        # The second page has its own return action. Its hidden minimize
        # command must not be moved onto the first page.
        _check(
            names == ["closebtn", "minbtn"]
            and len(shell) == 2
            and not shell.attrib
            and all(c.tag == "VerticalLayout" and len(c) for c in shell)
            and shell[0].get("visible", "true") == "true"
            and shell[1].get("visible") == "false"
            and shell[0][0].tag == "VerticalLayout"
            and len(shell[0][0]),
            "Expected two alternating pages",
        )
        close, mini = commands
        secondary = shell[1][0]
        _check(
            len(secondary) == 2
            and secondary[1].tag == "HorizontalLayout"
            and len(secondary[1]) == 2
            and secondary[1][0] is mini
            and mini.get("visible") == "false"
            and secondary[1][1].tag == "Button"
            and secondary[1][1].get("name")
            and set(secondary[1].attrib) <= {"width", "inset"},
            "Expected an independent page action",
        )
        tail(shell[0][0][0], [close])
        prepend(secondary, _slot(mini, "minbtn"))
        remove(mini)
    else:
        _check(
            names == ["minbtn", "closebtn"] * 3
            and shell.tag == "VerticalLayout"
            and len(shell) == 2
            and shell[1].tag == "TabLayout"
            and shell[0].get("height", "").isdecimal(),
            "Expected tab headers",
        )
        tail(shell[0], commands[:2])
        pages = set()
        for mini, close in (commands[2:4], commands[4:]):
            row = parents[mini]
            _check(
                row is parents[close]
                and list(row)[-3:-1] == [mini, close]
                and row[-1].tag == "HorizontalLayout",
                "Mixed header actions",
            )
            page = row
            while parents[page] is not shell[1]:
                container = parents[page]
                _check(
                    container.tag == "VerticalLayout"
                    and container[0] is page
                    and not {"float", "inset", "padding", "pos"}.intersection(
                        container.attrib
                    ),
                    "Expected first row on tab",
                )
                page = container
            _check(page not in pages, "Repeated tab")
            pages.add(page)
            lamps = _slot(close, "closebtn", floating=True) + _slot(
                mini, "minbtn", floating=True
            )
            remove(mini)
            remove(close)
            if len(row) == 7:
                # Reuse the leading spacer of the banner. Keep the artwork and
                # text in their original slots and the lights at caption height.
                spacer = row[0]
                _check(
                    [n.tag for n in row[:4]]
                    == ["Control", "VerticalLayout", "Control", "VerticalLayout"]
                    and set(spacer.attrib) == {"width"}
                    and spacer.get("width").isdecimal()
                    and int(spacer.get("width")) >= 44
                    and row.get("height"),
                    "No leading banner spacer",
                )
                remove(spacer)
                head = (
                    '<VerticalLayout width="'
                    + spacer.get("width")
                    + '"><HorizontalLayout height="'
                    + shell[0].get("height")
                    + '">'
                ).encode()
                prepend(
                    row,
                    head + lamps + b"</HorizontalLayout><Control/></VerticalLayout>",
                )
            else:
                _check(
                    len(row) == 4
                    and row[0].tag == "Label"
                    and row[0].get("float") == "true",
                    "Expected caption label",
                )
                # Preserve the label's local formatting within a new flow cell.
                i, j = spans[row[0]]
                _check(raw[i:j].endswith(b"/>"), "Unexpected label")
                changes.append(
                    (i, j, b"<HorizontalLayout>" + raw[i:j] + b"</HorizontalLayout>")
                )
                prepend(row, lamps)
    return _edit(raw, changes)


def role(node):
    name = node.get("name", "").lower()
    if name in COLORS:
        return name
    # The tooltip alone is ambiguous: back, cancel and content-dismiss
    # actions can reuse the window-close string.
    if node.tag == "Button":
        suffix = name.rpartition("_")[-1]
        if node.get("tooltipid") == "IDS_COMMON_CLOSE" and (
            name == "cancelbtn"
            or suffix in ("closebtn", "btnclose")
            or name.endswith("_close_btn")
            or re.fullmatch(r"closebtnfor[a-z0-9]+|[a-z0-9]+_[a-z0-9]+closebtn", name)
        ):
            return "closebtn"
        if suffix == "minbtn" and node.get("tooltipid") == "IDS_COMMON_MINIMIZE":
            return "minbtn"
    return ""


def _direct(raw, root, parents, row, close):
    # A wizard has a title, flexible spacer, direct close and edge spacer.
    shell = parents.get(row)
    _check(
        re.fullmatch(r"0,0,0,[1-9]\d*", root.get("caption", ""))
        and shell is not None
        and shell.tag == "VerticalLayout"
        and shell[0] is row
        and [n for n in root if n.tag != "Include"] == [shell]
        and len(row) == 4
        and row[0].tag in ("Text", "Label")
        and row[0].get("float", "false") == "false"
        and row[1].tag == "HorizontalLayout"
        and not row[1].attrib
        and not len(row[1])
        and row[2] is close
        and row[3].tag == "HorizontalLayout"
        and set(row[3].attrib) == {"width"}
        and not len(row[3])
        and row.get("height", "").isdecimal()
        and set(row.attrib) <= {"height", "bkcolor"},
        "Expected a single directly hosted wizard command",
    )
    spans = _spans(raw, root)
    _, head = spans[row]
    i, j = spans[close]
    _check(raw[i:j].endswith(b"/>"), "Expected an empty close button")
    return _edit(raw, [(head, head, _slot(close, "closebtn")), (i, j, b"")])


def _prepare_layout(raw):
    _check(
        len(raw) <= 4 * 1024 * 1024 and b"\0" not in raw and b"<!DOCTYPE" not in raw,
        "Expected standalone UTF-8 XML",
    )
    raw.decode("utf-8-sig")
    root, _ = _layout_view(raw)
    _check(
        root.tag == "Window" and root.get("name", "").lower() not in COLORS,
        "Expected a DuiLib window or title include",
    )
    parents = {c: p for p in root.iter() for c in p}
    commands = [n for n in root.iter() if role(n)]
    # Some dialog skins share a cancel handler with the footer. Require
    # both declarations, the distinct command hints and the caption slot.
    for cmd in commands:
        if cmd.get("name", "").lower() != "cancelbtn":
            continue
        group = parents.get(cmd)
        row = parents.get(group)
        shell = parents.get(row)
        peers = [n for n in root.iter() if n.get("name") == cmd.get("name")]
        _check(
            len(commands) == 1 and len(peers) == 2 and peers[0] is cmd
            and peers[1].tag == "Button" and peers[1].get("textid") == "IDS_COMMON_CANCEL"
            and shell is not None and parents.get(shell) is root
            and shell[0] is row and row[-1] is group and list(group) == [cmd]
            and peers[1] not in row.iter() and "caption" in root.attrib
            and "close" in cmd.get("foreimage", "").lower(),
            "Ambiguous dialog cancellation",
        )
    if len({parents[n] for n in commands if n in parents}) > 1:
        return _paged(raw, root, parents, commands)
    controls = {}
    for node in commands:
        name = role(node)
        if name in COLORS:
            _check(name not in controls, "Duplicate window role")
            controls[name] = node
    _check("closebtn" in controls, "No close command")
    group = parents[controls["closebtn"]]
    _check(
        group.tag in ("HorizontalLayout", "VerticalLayout")
        and all(parents[v] is group for v in controls.values()),
        "Commands must share a layout",
    )
    row = parents.get(group)
    if (
        group.tag == "HorizontalLayout"
        and row is not None
        and row.tag == "VerticalLayout"
        and set(controls) == {"closebtn"}
    ):
        return _direct(raw, root, parents, group, controls["closebtn"])
    _check(
        row is not None and row.tag == "HorizontalLayout", "Expected an operation row"
    )
    if "caption" in root.attrib:
        shell = parents.get(row)
        _check(
            re.fullmatch(r"0,0,0,[1-9]\d*", root.get("caption"))
            and shell is not None
            and shell.tag == "VerticalLayout"
            and shell[0] is row
            and parents.get(shell) is root
            and [n for n in root if n.tag not in ("Include", "Default")] == [shell]
            and row[-1] is group
            and len(row) > 1
            and row.get("height", "").isdecimal()
            and int(row.get("height")) <= int(root.get("caption").split(",")[-1]) + 2
            and set(controls) <= {"closebtn", "minbtn"},
            "Expected a first-row dialog caption",
        )
        _check(
            all(
                c in controls.values()
                or (c.tag == "Control" and set(c.attrib) == {"width"})
                for c in group
            ),
            "Unknown business item in command slot",
        )
        destination = row
    else:
        # A title include has a full-width row containing the navigation
        # and a separate right column for a menu plus window commands.
        column = parents.get(row)
        destination = parents.get(column)
        _check(
            column is not None
            and column.tag == "VerticalLayout"
            and column[0] is row
            and destination is not None
            and list(root) == [destination]
            and destination.tag == "HorizontalLayout"
            and len(destination) == 2
            and destination[0].tag == "HorizontalLayout"
            and destination[1] is column
            and len(row) == 3
            and row[1] is group
            and group.tag == "HorizontalLayout"
            and set(controls) == set(COLORS)
            and len(group) == 5
            and group[0].tag == "Button"
            and group[0] not in controls.values()
            and group[0].get("name")
            and (controls["maxbtn"].get("visible", "true") == "false")
            != (controls["restorebtn"].get("visible", "true") == "false"),
            "Expected a split title with mutually exclusive zoom commands",
        )
    for element in (destination, row, group):
        _check(
            element.get("float", "false") == "false"
            and element.get("visible", "true") == "true"
            and element.get("enabled", "true") == "true"
            and element.get("mousechild", "true") == "true",
            "Nonstandard command container",
        )
    _check(
        not {"width", "pos", "childalign", "childpadding", "padding"}.intersection(
            destination.attrib
        )
        and re.fullmatch(r"\d+,0,0,0", destination.get("inset", "0,0,0,0")),
        "Not a leading flow layout",
    )
    spans = _spans(raw, root)
    a, b = spans[destination]
    tag = re.sub(rb"""(\binset\s*=\s*["'])\d+,0,0,0""", rb"\g<1>0,0,0,0", raw[a:b])
    lamps = b"".join(_slot(controls[k], k) for k in COLORS if k in controls)
    edits = [(a, b, tag + lamps)]
    if destination is row:
        _check(
            "name" not in group.attrib and "visible" not in group.attrib,
            "Named or dynamic tail",
        )
        i, j = spans[group]
        edits.append((j - 1, j - 1, b' visible="false"'))
    else:
        # Let the menu consume its own flow slot and keep the original edge spacer.
        _check(
            len(column) == 1
            and not column.get("name")
            and row[2].tag == "Control"
            and row[2].get("width") == "10"
            and group[0].get("float", "false") == "false"
            and group.get("width") == "112"
            and column.get("width") == "127",
            "Unknown menu column",
        )
        for part, width in ((group, b"22"), (column, b"37")):
            i, j = spans[part]
            edits.append(
                (
                    i,
                    j,
                    re.sub(rb'(\swidth\s*=\s*["\x27])\d+', rb"\g<1>" + width, raw[i:j]),
                )
            )
    for item in controls.values():
        i, j = spans[item]
        _check(raw[i:j].endswith(b"/>"), "Only empty button tags can be moved")
        edits.append((i, j, b""))
    return _edit(raw, edits)


def _asset(color, state=''):
    suffix = '-' + state if state else ''
    return 'WindowChanger-dot-v1-' + color[-6:] + suffix + '.png'


def prepare(raw):
    _check(b"wcLamp" not in raw, "Reserved attribute")
    data = _prepare_layout(raw)
    root, _ = _layout_view(data)
    spans = _spans(data, root)
    changes = []
    parents = {child: parent for parent in root.iter() for child in parent}
    for row in root.iter("HorizontalLayout"):
        lamps = [child for child in row if "wcLamp" in child.attrib]
        if not lamps:
            continue
        height = row.get("height")
        if height is None:
            # A shared header can inherit the logo row height. On a
            # banner with a floating caption use the declared drag height.
            height = next((c.get("height") for c in row if c.tag == "HorizontalLayout"
                           and c.get("height")), root.get("caption", "").split(",")[-1])
        _check(height and height.isdecimal() and 14 <= int(height) <= 128, "Unknown title height")
        top = (int(height) - 12) // 2
        margin = 8  # 18 DIP to the first center, matching the inline adapters
        parent = parents.get(row)
        if parent is not None and parent.tag == "VerticalLayout" and parent.get("width", "").isdecimal():
            margin = min(margin, int(parent.get("width")) - 20 * len(lamps))
            _check(margin >= 0, "Insufficient leading space")
        for index, lamp in enumerate(lamps):
            attrs = dict(lamp.attrib)
            color = attrs.pop("wcLamp")
            if index == 0 and margin:
                attrs["padding"] = f"{margin},0,0,0"
            for key in ("normalimage", "hotimage", "pushedimage", "focusedimage", "disabledimage"):
                state = key[:-5] if key in ('hotimage', 'pushedimage') else ''
                filename = _asset(DISABLED if key == "disabledimage" else color, state)
                attrs[key] = f"file='{filename}' dest='4,{top},16,{top + 12}'"
            changes.append((*spans[lamp], ET.tostring(ET.Element("Button", attrs), encoding="utf-8")))
    _check(changes, "No drawable caption")
    return _edit(data, changes)


def _assets(folder, mode):
    files = []
    variants = [(color, state) for color in sorted(set(COLORS.values())) for state in ('', 'hot', 'pushed')]
    for color, state in variants + [(DISABLED, '')]:
        path = folder / _asset(color, state)
        data = png(color, state)
        _check(not path.is_symlink(), "Unexpected asset link")
        if path.exists():
            _check(path.is_file() and path.read_bytes() == data, "Asset conflict: " + path.name)
        else:
            _check(mode != "verify", "Missing lamp: " + path.name)
            files.append((path, data))
    return files


def _install_assets(files, created):
    for path, data in files:
        with path.open("xb") as f:
            created.append(path)
            f.write(data)
        _check(path.read_bytes() == data, "Failed to write " + path.name)


def _write(path, value):
    with NamedTemporaryFile(dir=path.parent, delete=False) as handle:
        temp = Path(handle.name)
        try:
            handle.write(value)
            handle.flush()
            os.fsync(handle.fileno())
        except BaseException:
            handle.close()
            temp.unlink(missing_ok=True)
            raise
    try:
        os.replace(temp, path)
    finally:
        temp.unlink(missing_ok=True)


def _digest(data):
    return sha256(data).hexdigest()


def directory(folder, mode):
    """Manage only loose skin XML. Each replaced file has an exact saved original."""
    _check(
        folder.is_dir() and mode in ("plan", "install", "restore", "verify"),
        "Expected a skin directory",
    )
    backup = folder / ".windowchanger-flow"
    manifest = backup / "files.json"
    _check(
        not backup.is_symlink() and not backup.is_junction(), "Unexpected backup link"
    )
    assets = _assets(folder, mode) if mode != "restore" else []
    jobs = []
    existing = manifest.exists()
    if existing:
        previous = manifest.read_bytes()
        records = json.loads(previous)
        _check(isinstance(records, dict) and records, "Bad skin manifest")
        for name, hashes in records.items():
            path = folder / name
            _check(
                path.name == name
                and path.suffix.lower() == ".xml"
                and not path.is_symlink(),
                "Bad skin path",
            )
            original = (backup / (name + ".bak")).read_bytes()
            _check(_digest(original) == hashes["original"], "Backup mismatch: " + name)
            current = path.read_bytes()
            _check(
                _digest(current) in (hashes["original"], hashes["installed"], hashes.get("pending")),
                "Skin changed: " + name,
            )
            if mode == "verify":
                _check(
                    "pending" not in hashes and _digest(current) == hashes["installed"],
                    "Not installed: " + name
                )
                continue
            target = original
            if mode != "restore":
                target = prepare(original)
                digest = _digest(target)
                if digest != hashes["installed"] or "pending" in hashes:
                    # Rebase even after an interrupted upgrade to a different version.
                    hashes["installed"] = _digest(current)
                    hashes["pending"] = digest
            if target != current:
                jobs.append((path, current, target))
    else:
        _check(mode in ("install", "plan"), "No skin backup")
        records = {}
    if mode in ("install", "plan"):
        added = []
        for path in sorted(folder.glob("*.xml")):
            if (
                path.name in records
                or path.is_symlink()
                or path.stat().st_size > 4 * 1024 * 1024
            ):
                continue
            data = path.read_bytes()
            try:
                converted = prepare(data)
            except (ValueError, ET.ParseError):
                continue
            records[path.name] = {
                "original": _digest(data),
                "installed": _digest(converted),
            }
            jobs.append((path, data, converted))
            added.append((path, data))
        _check(records, "No matching title rows")
        upgrading = any("pending" in h for h in records.values())
        if mode == "install" and (added or upgrading):
            if not existing:
                backup.mkdir(exist_ok=True)
            for path, original in added:
                saved = backup / (path.name + ".bak")
                if saved.exists():
                    _check(
                        saved.read_bytes() == original,
                        "Unexpected backup: " + path.name,
                    )
                else:
                    _write(saved, original)
            _write(manifest, json.dumps(records, indent=2).encode())
    if mode != "plan":
        done = []
        created = []
        try:
            if mode == "install":
                _install_assets(assets, created)
            for path, current, target in jobs:
                _check(
                    path.read_bytes() == current, "Changed during update: " + path.name
                )
                _write(path, target)
                done.append((path, current, target))
                _check(path.read_bytes() == target, "Write mismatch: " + path.name)
            if mode == "install" and upgrading:
                for h in records.values():
                    if "pending" in h:
                        h["installed"] = h.pop("pending")
                _write(manifest, json.dumps(records, indent=2).encode())
        except BaseException:
            for path, old, target in reversed(done):
                if path.read_bytes() == target:
                    _write(path, old)
            for path in created:
                path.unlink(missing_ok=True)
            if mode == "install" and existing and all(
                path.read_bytes() == old for path, old, _ in done
            ):
                _write(manifest, previous)
            raise
    return {
        "mode": mode,
        "matched": len(records),
        "changes": len(jobs),
        "files": list(records),
    }


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path, nargs="?")
    cli.add_argument("--directory", choices=("install", "restore", "verify", "plan"))
    args = cli.parse_args()
    if args.directory and args.output is None:
        print(json.dumps(directory(args.source, args.directory)))
    elif not args.directory and args.output is not None:
        data = prepare(args.source.read_bytes())
        created = []
        try:
            _install_assets(_assets(args.output.parent, "install"), created)
            with args.output.open("xb") as f:
                f.write(data)
        except BaseException:
            for path in created:
                path.unlink(missing_ok=True)
            raise
    else:
        cli.error(
            "specify input and output files, or a skin directory and --directory action"
        )
