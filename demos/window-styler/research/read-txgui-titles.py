"""Read only layout metadata from local TXGui RDB resources. Never loads an application."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import struct


BUTTON = "70551436-19c4-4f25-bfc8-322d86ae1a9c"
STACK = "fcaa4ce1-0cce-4d72-bc81-e95f3ccb86d9"
FRAME = "a5dff81a-b003-4967-a286-87eb38041c7c"
TEXT = "cee5aded-cde8-4977-ab89-f83dd988f4b2"
IMAGE = "a280366e-b916-4930-9027-24d7f60134f3"
SWITCH = "a51e769a-a00a-4164-93c4-e4042a97b3ed"
SYSTEM = "eb0c3b5c-0e7c-44a7-8037-0f7122632782"
ROLES = {stem + "button": stem for stem in ("close", "minimize", "maximize", "restore")}
ROLES.update({"button" + role: role for role in tuple(ROLES.values())})
ROLES.update({"closebtn": "close", "btnclose": "close"})
MAX_SIZE = 128 * 1024 * 1024
TD = b"TD\x01\x01"


def require(value):
    if not value:
        raise ValueError("unsupported or truncated layout")


def resources(data):
    require(36 <= len(data) <= MAX_SIZE and data[:16] == b"531E98204F8542F0")
    count, pos, length = struct.unpack_from("<IQQ", data, 16)
    base = pos + length
    require(36 <= pos <= base <= len(data) and count <= length // 18)
    for _ in range(count):
        start = pos
        while pos + 18 <= base and data[pos:pos + 2] != b"\0\0":
            pos += 2
        require(pos + 18 <= base and pos - start <= 4096)
        name = data[start:pos].decode("utf-16-le")
        offset, size = struct.unpack_from("<QQ", data, pos + 2)
        pos += 18
        require(base + offset + size <= len(data))
        yield name, memoryview(data)[base + offset:base + offset + size]
    require(pos == base)


def layouts(data):
    for name, body in resources(data):
        if name.lower().endswith(".xml.gmd") and "xtml" in name.lower().split("\\"):
            yield name, bytes(body)


def identifier(raw, encoding):
    mask = 255 - len(raw) % 256
    return bytes(octet ^ mask for octet in raw).decode(encoding)


def entries(data):
    require(len(data) >= 6 and data[:4] == TD)
    count, = struct.unpack_from("<H", data, 4)
    pos = 6
    for _ in range(count):
        require(pos + 7 <= len(data))
        kind, size = struct.unpack_from("<BH", data, pos)
        pos += 3
        require(size <= 4096 and pos + size + 4 <= len(data))
        key = identifier(data[pos:pos + size], "utf-8")
        pos += size
        length, = struct.unpack_from("<I", data, pos)
        pos += 4
        require(pos + length <= len(data))
        yield key, kind, data[pos:pos + length]
        pos += length
    require(pos == len(data))


def control(name, data, depth=0):
    require(depth < 32)
    node = {"id": name, "children": []}
    for key, kind, raw in entries(data):
        if key == "iid" and kind == 8:
            require(len(raw) <= 128)
            node["class"] = identifier(raw, "utf-16-le").lower()
        elif key == "children" and kind == 11:
            for child, tag, body in entries(raw):
                require(tag == 11)
                node["children"].append(control(child, body, depth + 1))
        elif key == "properties" and kind == 11:
            for prop, tag, value in entries(raw):
                if prop == "anchor" and tag == 8 and len(value) < 128:
                    node[prop] = identifier(value, "utf-16-le")
                elif prop == "orientation" and tag == 7 and len(value) == 4:
                    node[prop] = int.from_bytes(value, "little")
                elif prop == "margin" and tag == 9 and len(value) == 16:
                    left, top, right, bottom = struct.unpack("<4i", bytes(x ^ (255 - len(value)) for x in value))
                    node["_margin"] = (left, top, right, bottom)
                    node[prop] = ("leading-top" if left > 0 and top > 0 and not right and not bottom else
                                  "mixed" if top or right or bottom or left < 0 else "leading" if left else "empty")
                elif prop in ("size", "location") and tag == 9 and len(value) == 8:
                    # Static declarations only. Never used to position a light.
                    node[prop] = "declared"
                    node["_" + prop] = struct.unpack("<2i", bytes(x ^ (255 - len(value)) for x in value))
                elif prop in ("margin", "padding", "location", "size", "sizeAsParent", "autoWidth"):
                    node[prop] = "declared"
    return node


def visit(item, path=()):
    path += (item,)
    yield path
    for child in item["children"]:
        yield from visit(child, path)


def role(item):
    if item.get("class") != BUTTON:
        return None
    return ROLES.get(item["id"].lower().replace("_", ""))


def summary(item):
    out = {key: value for key, value in item.items() if key != "children" and not key.startswith("_")}
    out["members"] = [x["id"] for x in item["children"]]
    return out


def anchored_pair(path):
    # Two independent left-anchored text lines, plus four right-hand
    # operations. The preceding resize image is outside the title.
    if len(path) != 3:
        return False
    _, parent, row = path
    if (parent.get("class") != FRAME or parent.get("sizeAsParent") != "declared" or
            parent.get("margin") not in (None, "empty") or len(parent["children"]) != 4 or
            parent["children"][1] is not row or parent["children"][0].get("class") != IMAGE or
            parent["children"][0].get("anchor") != "BOTTOMRIGHT" or
            row.get("class") != FRAME or row.get("anchor") != "TOPLEFT,RIGHT" or
            row.get("margin") not in (None, "empty") or len(row["children"]) != 9 or
            any(x["children"] for j, x in enumerate(row["children"]) if j not in (6, 7))):
        return False
    strip, label, detail, first, second, close, a, b, line = row["children"]
    for action in (a, b):
        if len(action["children"]) != 1:
            return False
        inner = action["children"][0]
        if inner.get("class") != FRAME or len(inner["children"]) != 1:
            return False
        icon = inner["children"][0]
        if icon.get("class") != BUTTON or role(icon) or icon["children"]:
            return False
    return (strip.get("class") == line.get("class") == FRAME and
            strip.get("anchor") == "TOPLEFT,RIGHT" and line.get("anchor") == "BOTTOMLEFT,RIGHT" and
            all(x.get("class") == TEXT and x.get("anchor") == "LEFTCENTER" and
                x.get("autoWidth") == "declared" for x in (label, detail)) and
            label.get("margin") == "leading" and detail.get("margin") == "leading-top" and
            all(x.get("class") == SWITCH and x.get("anchor") == "RIGHTCENTER" for x in (first, second)) and
            role(close) == "close" and close.get("anchor") == "TOPRIGHT" and
            all(x.get("class") == BUTTON and x.get("anchor") == "RIGHTCENTER" and
                not role(x) for x in (a, b)))


def navigation_editor(path):
    # An independently anchored resize image may precede the first title
    # row. A tool strip alone does not establish the command's ownership.
    if len(path) != 3:
        return False
    _, parent, row = path
    if (parent.get("class") != FRAME or parent.get("sizeAsParent") != "declared" or
            len(parent["children"]) != 3 or parent["children"][1] is not row or
            parent["children"][0].get("class") != IMAGE or
            parent["children"][0].get("anchor") != "BOTTOMRIGHT" or
            row.get("class") != FRAME or row.get("anchor") != "TOPLEFT,RIGHT" or
            row.get("margin") not in (None, "empty") or len(row["children"]) != 5):
        return False
    stack, editor, indicator, close, line = row["children"]
    return (stack.get("class") == STACK and stack.get("anchor") == "LEFTCENTER" and
            stack.get("orientation") == 1 and stack.get("autoWidth") == "declared" and
            stack.get("margin") == "leading-top" and len(stack["children"]) == 4 and
            all(x.get("class") == BUTTON and x.get("anchor") == "RIGHTCENTER" and
                not x["children"] and not role(x) for x in stack["children"]) and
            editor.get("class") == "8c396638-81af-42cf-ac98-93e00457d256" and
            indicator.get("class") == "bae8c6b2-d2ac-474d-81ee-328fc99760c8" and
            editor.get("anchor") == indicator.get("anchor") == "TOPLEFT" and
            role(close) == "close" and close.get("anchor") == "TOPRIGHT" and
            line.get("class") == FRAME and line.get("anchor") == "BOTTOMLEFT,RIGHT" and
            not any(x["children"] for x in (editor, indicator, close, line)))


def sibling_caption(path):
    # A top-level close followed by an empty, full-width header. Other
    # surfaces may cover it. The owner must confirm input and visibility.
    if len(path) != 1:
        return False
    owner = path[0]
    children = owner["children"]
    if len(children) < 3 or owner.get("class") != "5ef9d731-6286-480c-9084-7eed19371a70":
        return False
    close, title, *body = children
    return (role(close) == "close" and close.get("anchor") == "TOPRIGHT" and not close["children"] and
            title.get("class") == FRAME and title.get("anchor") == "TOPLEFT,RIGHT" and
            title.get("margin") in (None, "empty") and not title["children"] and
            title.get("_size", (0, 0))[1] > 0 and
            all(c.get("class") == FRAME and c.get("sizeAsParent") == "declared" for c in body))


def separate_icon_caption(path):
    # A left-anchored stack inside a fixed-size frame does not establish
    # that its centered parent actually owns a full-width window title.
    if len(path) < 2:
        return False
    parent, item = path[-2:]
    if (parent.get("class") != FRAME or parent.get("anchor") != "CENTER" or
            parent["children"][0] is not item or item.get("class") != FRAME or
            item.get("anchor") or item.get("size") != "declared" or len(item["children"]) != 2):
        return False
    stack, close = item["children"]
    if (stack.get("class") != STACK or stack.get("orientation") != 1 or
            stack.get("anchor") != "LEFTCENTER" or stack.get("autoWidth") != "declared" or
            len(stack["children"]) != 2 or role(close) != "close" or close["children"] or
            close.get("anchor") != "TOPRIGHT" or close.get("margin") != "empty"):
        return False
    icon, caption = stack["children"]
    return (icon.get("class") == IMAGE and caption.get("class") == TEXT and
            all(c.get("anchor") == "LEFTCENTER" and c.get("margin") == "leading" and
                c.get("autoWidth") == "declared" and not c["children"] for c in (icon, caption)))


def centered_caption_span(path):
    # The fixed inner row can share the size of the centered ancestor
    # without sharing the window edge. Do not promote it on that basis.
    parent, row = path[-2:]
    width, height = parent.get("_size", (0, 0))
    w, h = row.get("_size", (0, 0))
    if (parent.get("anchor") == "CENTER" and width == w > 0 and 0 < h < height and
            row.get("_location") == (0, 0) and row.get("margin") in (None, "empty")):
        return "matches-centered-parent-only"
    return "no-declared-width-match"


def centered_ancestors(path):
    # Report layout ownership separately from the position of the first
    # child. A centered subframe and the outer title need not share an edge.
    # A zero size or sizeAsParent declaration is not a measured width.
    def width(node):
        value = node.get("_size", (0, 0))[0]
        return value if value > 0 else None

    def relation(frame):
        outer = width(path[0])
        inner = width(frame)
        if not (inner and outer):
            return "unknown"
        if inner < outer:
            return "narrower"
        return "equal" if inner == outer else "wider"

    result = []
    for index, frame in enumerate(path[1:-1], 1):
        if frame.get("anchor") not in ("CENTER", "TOPCENTER", "BOTTOMCENTER"):
            continue
        others = [summary(c) for c in frame["children"] if c is not path[index + 1]]
        siblings = [summary(c) for c in path[index - 1]["children"] if c is not frame]
        result.append(dict(frame=frame["id"], anchor=frame["anchor"],
                           rootWidth=width(path[0]), frameWidth=width(frame), rowWidth=width(path[-1]),
                           relativeToRoot=relation(frame), otherChildren=others,
                           siblings=siblings, windowEdgeConfirmed=False))
    return result


def opposite_actions(path):
    # A structural hint only. Neither the mode nor the maximize role is
    # inferred from a name. Require the original full-width parent and order.
    if len(path) < 3 or path[-3].get("sizeAsParent") != "declared":
        return False
    title, commands = path[-2:]
    if (title.get("class") != FRAME or title.get("anchor") != "TOPLEFT,RIGHT" or
            title.get("margin") != "empty" or len(title["children"]) != 3 or
            title["children"][2] is not commands):
        return False
    left, direct, right = title["children"]
    return (all(s.get("class") == STACK and s.get("orientation") == 1 and
                s.get("autoWidth") == "declared" for s in (left, right)) and
            left.get("anchor") == direct.get("anchor") == "TOPLEFT" and right.get("anchor") == "TOPRIGHT" and
            left.get("margin") == direct.get("margin") == "leading-top" and
            direct.get("class") == BUTTON and not direct["children"] and
            len(left["children"]) == 2 and len(right["children"]) == 4 and
            all(c.get("class") == BUTTON and c.get("anchor") == "TOPRIGHT"
                for c in left["children"] + right["children"]) and
            all(not c["children"] for c in right["children"]) and role(right["children"][-1]) == "close")


def review_structure(path):
    # Evidence for the follow-up queue only. None of these observations
    # qualifies a control as a title or licenses a window command.
    row = path[-1]
    parent = path[-2] if len(path) > 1 else None
    children = row["children"]
    kinds = [x.get("class") for x in children]
    if row.get("class") == STACK:
        if (parent and parent.get("class") == FRAME and parent.get("anchor") == "TOPLEFT,RIGHT" and
                row.get("anchor") == "TOPRIGHT" and row.get("orientation") == 1 and
                kinds == [BUTTON] * 4 and all(x.get("anchor") == "TOPRIGHT" for x in children) and
                any(x.get("class") == STACK and x.get("anchor") == "TOPLEFT" for x in parent["children"])):
            return "opposite-stacks-command-ownership"
        if kinds == [BUTTON, BUTTON, FRAME, BUTTON, IMAGE] + [BUTTON] * 13:
            return "mixed-toolbar"
        if len(kinds) >= 5 and kinds[::2] == [BUTTON] * len(kinds[::2]) and set(kinds[1::2]) == {FRAME}:
            return "stack-with-separators"
    if (parent and row.get("class") and row.get("class") not in (STACK, FRAME) and
            parent.get("class") == row["class"] and parent["children"][0] is row and
            row.get("anchor") == "TOPLEFT,RIGHT" and kinds == [TEXT, BUTTON, FRAME] and
            [x.get("anchor") for x in children] == ["LEFTCENTER", "RIGHTCENTER", "BOTTOMLEFT,RIGHT"]):
        return "nonstandard-container-interface"
    if not parent:
        return "root-without-separate-caption"
    if row.get("class") == FRAME:
        if (kinds == [IMAGE, TEXT, BUTTON] and row.get("anchor") == "TOPLEFT" and
                parent.get("anchor") == "CENTER" and parent["children"][0] is row):
            return "independent-icon-caption-unverified-width"
        if (parent.get("anchor") == "TOPCENTER" and kinds == [FRAME, STACK, BUTTON] and
                row.get("sizeAsParent") and children[0].get("anchor") == "CENTER"):
            return "centered-control-panel"
        if parent.get("anchor") == "BOTTOMRIGHT":
            return "bottom-anchored-owner"
        if (not row.get("anchor") and parent["children"][0] is row and
                kinds in ([IMAGE, BUTTON], [BUTTON]) and children[-1].get("anchor") == "TOPRIGHT" and
                len(parent["children"]) > 1 and parent.get("sizeAsParent")):
            return "unanchored-header-with-siblings"
        if row.get("sizeAsParent"):
            return "full-content-with-actions"
        if not row.get("anchor"):
            return "unanchored-content"
    return "unresolved"


def header_sibling_flow(path):
    # Review only. A leading panel can cover a large part of the body.
    # Never use resource positions to place controls or infer hit targets.
    owner, header = path[-2:]
    body = owner["children"][1]
    if (header.get("_location") != (0, 0) or body.get("class") != FRAME or
            body.get("anchor") or body.get("sizeAsParent") or "_location" not in body):
        return "unresolved"
    width, height = header.get("_size", (0, 0))
    other_width, other_height = body.get("_size", (0, 0))
    left, top = body["_location"]
    if width <= 0 or width != other_width or min(height, other_height) <= 0 or left or top < 0:
        return "unresolved"
    if top == 0:
        return "shared-origin"
    return "body-starts-in-header" if top < height else "separate-bands"


def same_width_caption(path):
    # Only a direct first row at the origin, with an explicit width shared
    # by its owner. A centered or floating ancestor cannot qualify.
    if len(path) != 2:
        return False
    owner, row = path
    if (owner["children"][0] is not row or row.get("class") != FRAME or
            row.get("anchor") not in (None, "TOPLEFT") or row.get("margin") not in (None, "empty") or
            (not row.get("anchor") and "_location" not in row) or
            row.get("_location", (0, 0)) != (0, 0) or len(row["children"]) != 2):
        return False
    width, height = owner.get("_size", (0, 0))
    w, h = row.get("_size", (0, 0))
    label, close = row["children"]
    return (width == w > 0 and 0 < h < height and label.get("class") == TEXT and
            label.get("anchor") == "LEFTCENTER" and label.get("margin") == "leading" and
            role(close) == "close" and close.get("anchor") == "TOPRIGHT" and
            not label["children"] and not close["children"])


def leading_image_switch(path):
    if len(path) < 2 or path[-2]["children"][0] is not path[-1]:
        return False
    row = path[-1]
    if (row.get("class") != FRAME or row.get("anchor") != "TOPLEFT,RIGHT" or
            row.get("margin") not in (None, "empty") or len(row["children"]) != 5):
        return False
    frame, status, extra, close, divider = row["children"]
    if (frame.get("class") != FRAME or frame.get("anchor") != "LEFTCENTER" or
            frame.get("margin") not in (None, "empty") or len(frame["children"]) != 2):
        return False
    icon, toggle = frame["children"]
    return (icon.get("class") == IMAGE and toggle.get("class") == SWITCH and
            status.get("class") == TEXT and extra.get("class") == BUTTON and not role(extra) and
            role(close) == "close" and divider.get("class") == IMAGE and
            divider.get("anchor") == "BOTTOMLEFT,RIGHT" and
            all(x.get("anchor") == "LEFTCENTER" for x in (icon, toggle, status)) and
            all(x.get("anchor") == "RIGHTCENTER" for x in (extra, close)) and
            not any(x["children"] for x in (icon, toggle, status, close, divider)))


def alert_header(path):
    if len(path) != 3:
        return False
    panel, row = path[-2:]
    items = row["children"]
    return (panel.get("class") == FRAME and panel.get("sizeAsParent") and
            len(panel["children"]) > 1 and panel["children"][0] is row and
            panel["children"][1].get("class") == FRAME and row.get("class") == FRAME and
            not row.get("anchor") and len(items) in (1, 2) and
            (len(items) == 1 or (items[0].get("class") == IMAGE and items[0].get("anchor") == "TOPCENTER")) and
            items[-1].get("class") == BUTTON and items[-1].get("anchor") == "TOPRIGHT" and
            role(items[-1]) == "close" and not any(c["children"] for c in items))


def notice_stack(path):
    if len(path) != 1 or path[0].get("class") != "5ef9d731-6286-480c-9084-7eed19371a70":
        return False
    members = path[0]["children"]
    if len(members) != 2:
        return False
    stack, close = members
    if (stack.get("class") != STACK or stack.get("orientation") != 1 or
            not stack.get("sizeAsParent") or len(stack["children"]) != 2 or
            close.get("class") != BUTTON or close.get("anchor") != "TOPRIGHT" or
            role(close) != "close" or close["children"]):
        return False
    icon, frame = stack["children"]
    if (icon.get("class") != IMAGE or icon.get("anchor") != "TOPLEFT" or icon["children"] or
            frame.get("class") != FRAME or frame.get("anchor") != "CENTER" or len(frame["children"]) != 1):
        return False
    text = frame["children"][0]
    return text.get("class") == TEXT and text.get("anchor") == "CENTER" and not text["children"]


def illustrated_notice(path):
    if len(path) != 1 or path[0].get("class") != "5ef9d731-6286-480c-9084-7eed19371a70":
        return False
    items = path[0]["children"]
    return ([x.get("class") for x in items] == [BUTTON, BUTTON, IMAGE, IMAGE, IMAGE, TEXT, TEXT, SWITCH]
            and not any(x["children"] for x in items)
            and not role(items[0]) and role(items[1]) == "close" and items[1].get("anchor") == "TOPRIGHT")


def notice_clients(path):
    # The owner must still identify an exclusive title band and the window
    # command. A full-size client frame alone cannot establish either.
    if len(path) != 2 or len(path[0]["children"]) != 1:
        return False
    root, frame = path
    items = frame["children"]
    if (frame.get("class") != FRAME or not frame.get("sizeAsParent") or len(items) != 5 or
            any(x["children"] for x in items)):
        return False
    kinds = [x.get("class") for x in items]
    rich = "84c8769a-eebb-4304-bc37-1420e5766ae9"
    return ((root.get("class") == "ac027d52-3c6b-4f51-8beb-771b6a1c8166" and
             kinds == [BUTTON, IMAGE, TEXT, TEXT, BUTTON] and role(items[0]) == "close" and not role(items[-1])) or
            (root.get("class") == "5ef9d731-6286-480c-9084-7eed19371a70" and
             kinds == [TEXT, TEXT, TEXT, rich, BUTTON] and role(items[-1]) == "close"))


def content_actions(path):
    item = path[-1]
    if len(item["children"]) != 4:
        return False
    first, second, left, right = item["children"]
    close_first = role(first) == "close"
    close, body = (first, second) if close_first else (second, first)
    if (role(close) != "close" or close.get("class") != BUTTON or close["children"] or
            close.get("anchor") != "TOPRIGHT" or body.get("sizeAsParent") or
            any(c.get("class") != BUTTON or c["children"] or role(c) for c in (left, right))):
        return False
    if len(path) == 1:
        return (not close_first and item.get("class") == "ac027d52-3c6b-4f51-8beb-771b6a1c8166" and
                body.get("class") == TEXT and not body["children"] and
                all(c.get("anchor") == "TOPLEFT" for c in (body, left, right)))
    return (item.get("class") == FRAME and item.get("sizeAsParent") and
            body.get("class") == FRAME and
            (not body["children"] if close_first else
             all(c.get("anchor") == "BOTTOMCENTER" for c in (left, right))))


def dialog_shape(item):
    # Compiled titles often use numeric IDs. Match the complete anchored
    # sibling sequence, independent of localized or absent text identifiers.
    if (item.get("class") == STACK and item.get("orientation") == 1 and
            item.get("sizeAsParent") == "declared" and not item.get("anchor") and
            len(item["children"]) == 3 and all(not c["children"] for c in item["children"])):
        icon, caption, close = item["children"]
        if (icon.get("class") == IMAGE and caption.get("class") == TEXT and
                icon.get("anchor") == caption.get("anchor") == "LEFTCENTER" and
                role(close) == "close" and close.get("anchor") == "TOPRIGHT"):
            return "inline-icon-caption"
    if item.get("class") != FRAME or item.get("anchor") != "TOPLEFT,RIGHT":
        return None
    children = item["children"]
    if len(children) == 4:
        rule, label, close, divider = children
        if (rule.get("class") == FRAME and rule.get("anchor") == "TOPLEFT,RIGHT" and not rule["children"] and
                label.get("class") == TEXT and label.get("anchor") == "LEFTCENTER" and not label["children"] and
                role(close) == "close" and close.get("anchor") == "TOPRIGHT" and
                divider.get("class") == FRAME and divider.get("anchor") == "BOTTOMLEFT,RIGHT" and
                not divider["children"]):
            return "ruled-text-close"
    if len(children) in (4, 5):
        back, label, *extra, close, line = children
        if (back.get("class") == BUTTON and not role(back) and back.get("anchor") == "LEFTCENTER" and
                back.get("margin") == "leading" and label.get("class") == TEXT and
                label.get("anchor") in ("CENTER", "TOPCENTER") and
                all(x.get("class") == BUTTON and x.get("anchor") == "RIGHTCENTER" and not role(x)
                    for x in extra) and role(close) == "close" and close.get("anchor") == "RIGHTCENTER" and
                line.get("class") == IMAGE and line.get("anchor") == "BOTTOMLEFT,RIGHT"):
            return "navigation-extra-close" if extra else "navigation-close"
        return None
    if not 1 <= len(children) <= 3:
        return None
    if len(children) == 3:
        line, stack, button = children
        if (line.get("class") == IMAGE and line.get("anchor") == "BOTTOMLEFT,RIGHT" and
                stack.get("class") == STACK and stack.get("orientation") == 1 and
                stack.get("anchor") == "TOPLEFT,RIGHT" and stack.get("margin") == "leading" and
                len(stack["children"]) == 1 and stack["children"][0].get("class") == BUTTON and
                not role(stack["children"][0]) and stack["children"][0].get("margin") == "empty" and
                role(button) == "close" and button.get("anchor") in ("RIGHTCENTER", "TOPRIGHT")):
            return "stack-action-close"
        first, close, divider = children
        if (first.get("class") == FRAME and first.get("anchor") == "TOPLEFT,RIGHT" and
                first.get("margin") == "leading-top" and len(first["children"]) == 1 and
                role(close) == "close" and close.get("anchor") == "RIGHTCENTER" and
                divider.get("class") == FRAME and divider.get("anchor") == "BOTTOMLEFT,RIGHT" and
                not divider["children"]):
            inner = first["children"][0]
            actions = inner["children"]
            if (inner.get("class") == STACK and inner.get("orientation") == 1 and
                    inner.get("anchor") == "TOPLEFT,RIGHT" and inner.get("margin") == "leading" and
                    len(actions) == 2 and actions[0].get("margin") == "empty" and
                    actions[1].get("margin") == "leading" and
                    all(a.get("class") == BUTTON and a.get("anchor") == "RIGHTCENTER" and
                        not a["children"] and not role(a) for a in actions)):
                return "framed-action-pair"
        if (divider.get("class") == IMAGE and divider.get("anchor") == "BOTTOMLEFT,RIGHT" and
                not divider["children"] and role(close) == "close" and close.get("anchor") == "RIGHTCENTER" and
                first.get("anchor") == "LEFTCENTER"):
            if first.get("class") == TEXT and not first["children"]:
                return "text-close-image"
            if first.get("class") == FRAME and len(first["children"]) == 1:
                label = first["children"][0]
                if label.get("class") == TEXT and label.get("anchor") == "LEFTCENTER" and not label["children"]:
                    return "nested-text-close"
        if divider.get("class") != FRAME or divider.get("anchor") != "BOTTOMLEFT,RIGHT":
            return None
    if len(children) >= 2:
        text = children[0]
        if text.get("class") != TEXT or text.get("anchor") != "LEFTCENTER":
            return None
    close = children[0] if len(children) == 1 else children[1]
    if role(close) != "close" or close.get("anchor") not in ("RIGHTCENTER", "TOPRIGHT"):
        return None
    return ("close-only", "text-close", "text-close-divider")[len(children) - 1]


def inspect(files):
    counts = Counter()
    groups, unresolved, sources, errors = [], [], {}, []
    for file in sorted(files):
        try:
            require(file.stat().st_size <= MAX_SIZE)
            data = file.read_bytes()
            for name, body in layouts(data):
                digest = sha256(body).hexdigest()
                counts["layoutResources"] += 1
                source = {"file": str(file), "resource": name}
                if digest in sources:
                    sources[digest].append(source)
                    continue
                sources[digest] = [source]
                try:
                    roots = []
                    for root, kind, raw in entries(body):
                        require(kind == 11)
                        roots.append(control(root, raw))
                except (UnicodeError, ValueError, struct.error) as error:
                    errors.append([name, str(error)])
                    continue
                counts["decoded"] += 1
                counts["definitions"] += len(roots)
                for root in roots:
                    for path in visit(root):
                        item = path[-1]
                        counts["nodes"] += 1
                        if item.get("class") == SYSTEM:
                            counts["systemButtonClass"] += 1
                        commands = [role(x) for x in item["children"] if role(x)]
                        if "close" not in commands:
                            continue
                        key = "/".join(x["id"] for x in path)
                        candidates = [x for x in item["children"] if role(x)]
                        names = [x["id"] for x in candidates]
                        if len(commands) == 1:
                            counts["closeOnlyParents"] += 1
                            caption = any(x["id"].lower() in ("caption", "titletext", "caption_text")
                                          for x in item["children"])
                            if caption:
                                counts["closeWithCaption"] += 1
                            record = dict(layout=digest, path=key, buttons=names,
                                          captionSibling=caption, parentClass=item.get("class"))
                            shape = dialog_shape(item)
                            if (not shape and len(path) == 1 and
                                    item.get("class") == "5ef9d731-6286-480c-9084-7eed19371a70" and
                                    [c.get("class") for c in item["children"]] == [TEXT, BUTTON, SWITCH, FRAME] and
                                    role(item["children"][1]) == "close" and
                                    item["children"][3].get("anchor") == "CENTER" and
                                    not any(c["children"] for c in item["children"])):
                                shape = "root-option-dialog"
                                record["requiresWindowCommands"] = True
                                record["requiresReservedHeader"] = True
                            if not shape and len(path) == 1 and len(item["children"]) == 2:
                                body, close = item["children"]
                                pair = item.get("class"), body.get("class")
                                if (pair in {("5ef9d731-6286-480c-9084-7eed19371a70", FRAME),
                                             ("4ff1a1c0-c91e-4322-a068-77da38b1c3d4",
                                              "e24f8cbd-adfb-468b-bb54-f4301e5c6531")} and
                                        not body.get("sizeAsParent") and not body["children"] and
                                        close.get("class") == BUTTON and close.get("anchor") == "TOPRIGHT" and
                                        role(close) == "close" and not close["children"]):
                                    shape = "content-root-close"
                                    record.update(requiresWindowCommands=True, requiresReservedHeader=True)
                            if not shape and alert_header(path):
                                shape = "alert-header"
                                record.update(requiresWindowCommands=True, requiresPhysicalEdge=True,
                                              requiresFreeSpace=True, requiresInputClearance=True,
                                              parent=summary(path[-2]), declaredBodyRelation=header_sibling_flow(path))
                            if not shape and notice_stack(path):
                                shape = "notice-stack"
                                icon, frame = item["children"][0]["children"]
                                record.update(requiresWindowCommands=True, requiresPhysicalEdge=True,
                                              requiresFreeSpace=True, stackChildren=[summary(icon), summary(frame)],
                                              nestedText=summary(frame["children"][0]))
                            if not shape and illustrated_notice(path):
                                shape = "illustrated-notice"
                                record.update(requiresWindowCommands=True, requiresReservedHeader=True,
                                              requiresPhysicalEdge=True, requiresInputClearance=True,
                                              preserve=[c["id"] for c in item["children"] if not role(c)])
                            if not shape and (notice_clients(path) or content_actions(path)):
                                shape = "notice-clients" if len(item["children"]) == 5 else "content-actions"
                                record.update(requiresWindowCommands=True, requiresReservedHeader=True,
                                              requiresPhysicalEdge=True, closeFirst=role(item["children"][0]) == "close",
                                              preserve=[c["id"] for c in item["children"] if not role(c)])
                            if not shape and anchored_pair(path):
                                shape = "anchored-pair"
                                record["actionContents"] = [[summary(a["children"][0]),
                                                             summary(a["children"][0]["children"][0])]
                                                            for a in item["children"][6:8]]
                                record["preceding"] = summary(path[-2]["children"][0])
                            if not shape and opposite_actions(path):
                                shape = "opposite-actions"
                                record["parent"] = summary(path[-2])
                                record["siblings"] = [summary(x) for x in path[-2]["children"][:2]]
                                record["actions"] = [summary(x) for x in path[-2]["children"][0]["children"]]
                                record["requiresWindowCommands"] = True
                            if not shape and navigation_editor(path):
                                shape = "navigation-editor"
                                record["actions"] = [summary(x) for x in item["children"][0]["children"]]
                                record["preceding"] = summary(path[-2]["children"][0])
                            if not shape and sibling_caption(path):
                                shape = "sibling-close"
                                record["titleFrame"] = summary(item["children"][1])
                            if not shape and same_width_caption(path):
                                shape = "fixed-text-close"
                                record["sharesDeclaredWidth"] = True
                            if not shape and leading_image_switch(path):
                                shape = "leading-image-switch"
                                record["frameChildren"] = [summary(x) for x in item["children"][0]["children"]]
                            if caption or shape or item.get("class") == STACK:
                                record.update(container=summary(item), children=[summary(x) for x in item["children"]])
                            if shape:
                                counts[{"illustrated-notice": "illustratedNotice", "alert-header": "alertHeader", "notice-stack": "noticeStack", "notice-clients": "noticeClients", "content-actions": "contentActions", "content-root-close": "contentRootClose", "root-option-dialog": "rootOptionDialog", "text-close-divider": "textCloseDivider", "text-close": "textClose",
                                        "close-only": "soloClose", "stack-action-close": "stackActionClose",
                                        "framed-action-pair": "framedActionPair",
                                        "fixed-text-close": "fixedTextClose", "sibling-close": "siblingClose",
                                        "navigation-editor": "navigationEditor",
                                        "anchored-pair": "anchoredPair", "opposite-actions": "oppositeActions",
                                        "leading-image-switch": "leadingImageSwitch",
                                        "inline-icon-caption": "inlineIconCaption",
                                        "nested-text-close": "nestedTextClose", "text-close-image": "textCloseImage",
                                        "ruled-text-close": "ruledTextClose", "navigation-close": "navigationClose",
                                        "navigation-extra-close": "navigationExtraClose"}[shape]] += 1
                                if shape == "stack-action-close":
                                    record["action"] = summary(item["children"][1]["children"][0])
                                if shape == "framed-action-pair":
                                    inner = item["children"][0]["children"][0]
                                    record["innerStack"] = summary(inner)
                                    record["actions"] = [summary(a) for a in inner["children"]]
                                if shape == "nested-text-close":
                                    record["nestedText"] = summary(item["children"][0]["children"][0])
                                record["shape"] = shape
                                record["firstInParent"] = len(path) > 1 and path[-2]["children"][0] is item
                            elif separate_icon_caption(path):
                                counts["reviewSeparateIconCaption"] += 1
                                record.update(review="separate-icon-caption-unverified-width",
                                              declaredSpan=centered_caption_span(path),
                                              firstInParent=True, parent=summary(path[-2]), container=summary(item),
                                              children=[summary(x) for x in item["children"]],
                                              stackChildren=[summary(x) for x in item["children"][0]["children"]])
                            else:
                                # Keep non-title controls visible to subsequent review without
                                # promoting a close-like ID to a window command.
                                reason = ("different-parent" if item.get("class") != FRAME else
                                          "no-full-title-anchor" if item.get("anchor") != "TOPLEFT,RIGHT" else
                                          "unverified-first-item" if len(path) < 2 or path[-2]["children"][0] is not item
                                          else "other-content")
                                record.update(review=reason, structure=review_structure(path),
                                              container=summary(item), children=[summary(x) for x in item["children"]],
                                              parent=summary(path[-2]) if len(path) > 1 else None)
                                if record["structure"] == "unanchored-header-with-siblings":
                                    record["declaredBodyRelation"] = header_sibling_flow(path)
                                if record["structure"] == "independent-icon-caption-unverified-width":
                                    record["declaredSpan"] = centered_caption_span(path)
                                if record["structure"] == "opposite-stacks-command-ownership":
                                    record["siblings"] = [summary(x) for x in path[-2]["children"] if x is not item]
                            if "review" in record:
                                centers = centered_ancestors(path)
                                if centers:
                                    record["centeredAncestors"] = centers
                            unresolved.append(record)
                            continue
                        counts["multipleCommandParents"] += 1
                        parent = path[-2] if len(path) > 1 else None
                        adjacent = [summary(x) for x in parent["children"]
                                    if x is not item and x.get("class") == STACK] if parent else []
                        groups.append(dict(layout=digest, path=key, roles=commands, buttons=names,
                                           commandParent=summary(item), row=summary(parent) if parent else None,
                                           otherStacks=adjacent,
                                           preserve=[x["id"] for x in item["children"] if not role(x)]))
        except (OSError, ValueError, struct.error) as error:
            errors.append([str(file), str(error)])
    return dict(summary=dict(files=len(files), uniqueLayouts=len(sources),
                             systemButtonClass=counts.pop("systemButtonClass", 0), **counts),
                scope="Static controls only. Names do not establish the window owner, command routing, "
                      "actual left edge, input regions or runtime layout. No installed resource changed.",
                reviewGroups=dict(sorted(Counter(x.get("structure", x["review"]) for x in unresolved
                                                 if "review" in x).items())),
                groups=groups, singleCloseCandidates=unresolved, sources=sources, errors=errors)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    items = json.loads(args.inventory.read_text(encoding="utf-8-sig"))
    dirs = {Path(r["path"]).parent for r in items["records"] if r["subsystem"] == "WindowsGui"}
    files = {p for d in dirs if d.is_absolute() and not d.drive.startswith("\\\\")
             for p in d.glob("*.rdb") if p.is_file() and not p.is_symlink()}
    result = inspect(files)
    result["inventoryTime"] = items["capturedAt"]
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(result["summary"], "errors", len(result["errors"]))


if __name__ == "__main__":
    main()
