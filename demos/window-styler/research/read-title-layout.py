"""One read-only desktop snapshot of existing title rows, without names, input or pixels.

Run from an elevated terminal to include other elevated windows. A denied query
is inconclusive. A geometry match alone does not establish pixel correctness.
"""
from contextlib import contextmanager
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import runpy

base = runpy.run_path(str(Path(__file__).with_name("read-caption-ownership.py")))
api, user = base["api"], base["user"]
get_prop = base["get_prop"]
classify = runpy.run_path(str(Path(__file__).with_name("device-owner-report.py")))["desktop"]
message = api(user, "RegisterWindowMessageW", w.UINT, w.LPCWSTR)("Macdows.WindowStyler.Diagnostics.v1")
physical = api(user, "LogicalToPhysicalPointForPerMonitorDPI", w.BOOL, w.HWND, c.POINTER(w.POINT))
monitor = api(user, "MonitorFromWindow", w.HANDLE, w.HWND, w.DWORD)
effective = api(c.WinDLL("shcore"), "GetDpiForMonitor", c.c_long, w.HANDLE, c.c_int,
                c.POINTER(w.UINT), c.POINTER(w.UINT))
menu_for = api(user, "GetMenu", w.HMENU, w.HWND)
menu_count = api(user, "GetMenuItemCount", c.c_int, w.HMENU)
menu_id = api(user, "GetMenuItemID", w.UINT, w.HMENU, c.c_int)
menu_state = api(user, "GetMenuState", w.UINT, w.HMENU, w.UINT, w.UINT)
visitor = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
enumerate_windows = api(user, "EnumWindows", w.BOOL, visitor, w.LPARAM)


def frame_state(h):
    cloak, rect = w.DWORD(), w.RECT()
    if not base["visible"](h) or base["get_attr"](h, 14, c.byref(cloak), 4) < 0 or cloak.value:
        return None
    if base["get_attr"](h, 9, c.byref(rect), c.sizeof(rect)) < 0:
        return None
    return (base["identity"](h), base["caption_state"](h),
            get_prop(h, "Macdows.WindowStyler.Adapter.v1") or 0,
            get_prop(h, "Macdows.WindowStyler.OriginalTitle.v1") == 2,
            (rect.left, rect.top, rect.right, rect.bottom))


def metric(h, key, index=0):
    out = c.c_size_t()
    c.set_last_error(0)
    if not base["send"](h, message, key, index, 0x22, 350, c.byref(out)):
        raise c.WinError(c.get_last_error() or 1460)
    return c.c_ssize_t(out.value).value


# Match InstalledWindowProof::OriginalLayoutReady. A zero result on its own
# can also mean an absent message handler. Require a live, matching layout.
LAYOUT_KINDS = {256: 1, 284: 1, 257: 2, 258: 3, 282: 3, 266: 4,
                280: 21, 283: 22, 295: 295, 296: 296, 299: 299}


def framework_controls(h, adapter, local=False):
    if local:
        if adapter not in (256, 301) or metric(h, 6) != adapter:
            raise RuntimeError("unconfirmed local adapter")
    elif adapter not in LAYOUT_KINDS:
        return None
    kind = metric(h, 13)
    delegated = kind == 23 and adapter in (256, 284, 257, 258, 266, 283)
    if kind != (23 if local else LAYOUT_KINDS[adapter]) and not delegated:
        raise RuntimeError("unconfirmed layout kind")
    width, height = metric(h, 9), metric(h, 10)
    if width <= 0 or height <= 0:
        raise RuntimeError("no active control area")
    visible, enabled = metric(h, 12), metric(h, 15)
    if min(visible, enabled) < 0:
        raise RuntimeError("invalid original button count")
    return dict(kind=kind, size=[width, height], visible=visible, enabled=enabled)


def point(h, index, keys=(16, 17)):
    xy = [metric(h, key, index) for key in keys]
    if xy == [0, 0]:
        return None
    p = w.POINT(*xy)
    # The diagnostic values are in the target UI thread's logical space.
    # USER32 also checks that the point falls inside the caller's view
    # of the window. Set the target context before that bounds check.
    with owner_dpi(h):
        if not physical(h, c.byref(p)):
            raise RuntimeError("coordinate conversion failed")
    return p.x, p.y


def original_hits(h, bounds):
    # Query only adapter-reported command centers. A hit in the client
    # area may belong to a moved tab, so leave it for framework review.
    left, top, right, bottom = bounds
    hits = {}
    for i, role in enumerate(("close", "minimize", "maximize")):
        pos = point(h, i, (23, 24))
        if pos is None:
            continue
        x, y = pos
        if not (left <= x < right and top <= y < bottom and
                -32768 <= x <= 32767 and -32768 <= y <= 32767):
            raise RuntimeError("original hit outside representable desktop bounds")
        result = c.c_size_t()
        packed = (x & 0xffff) | ((y & 0xffff) << 16)
        c.set_last_error(0)
        if not base["send"](h, 0x84, 0, packed, 0x22, 350, c.byref(result)):
            raise c.WinError(c.get_last_error() or 1460)
        hits[role] = c.c_int32(result.value).value
    return hits


def field_group(h, owner, style):
    # Match the live ScriptForm child roles. No message or text queries.
    menu = menu_for(h)
    if menu and menu_count(menu) != 0:
        return ""
    action = field = False
    children = []
    child = None
    for _ in range(129):
        child = base["child"](h, child, None, None)
        if not child:
            break
        info = base["identity"](child)
        if info["thread"] != owner["thread"]:
            return ""
        kind = info["kind"].lower()
        children.append(kind)
        if kind == "button":
            role = base["style"](child, -16) & 15
            if role in (0, 1):
                action = True
            elif role in (2, 3, 4, 5, 6, 9):
                field = True
            elif role != 7:
                return ""
        elif kind in ("edit", "combobox", "listbox"):
            field = True
    else:
        return ""  # Never classify a truncated tree.
    if not (action and field):
        return ""
    ex = base["style"](h, -20)
    record = dict(FrameStyle=f"{style:x}:{ex:x}", ClassName=owner["kind"], ChildPaths=children,
                  Visible=True, CloakFlags=0)
    status, group, _ = classify(record, {"fieldControls": True}, False)
    return group if status == "自动候选" else ""


def custom_group(h, owner, style):
    ex = base["style"](h, -20)
    if ex & 0x08000000:
        return ""
    children = []
    child = None
    for _ in range(32):
        child = base["child"](h, child, None, None)
        if not child:
            break
        kind = base["identity"](child)["kind"]
        children.append(kind)
        # Only the nested label distinguishes a framed page from a loose
        # picture box. Query by class, without reading any control text.
        if (owner["kind"] == "WTWindow" and kind in ("CPageControl", "_EL_ShapeBox")
                and base["child"](child, None, "_EL_Label", None)):
            children.append(kind + "/_EL_Label")
    record = dict(FrameStyle=f"{style:x}:{ex:x}", ClassName=owner["kind"], ChildPaths=children,
                  Visible=True, CloakFlags=0)
    return classify(record, {}, False)[1]


class MenuItem(c.Structure):
    _fields_ = [("size", w.UINT), ("mask", w.UINT), ("kind", w.UINT), ("state", w.UINT),
                ("id", w.UINT), ("submenu", w.HMENU), ("checked", w.HANDLE), ("unchecked", w.HANDLE),
                ("data", c.c_size_t), ("text", c.c_void_p), ("length", w.UINT), ("bitmap", w.HANDLE)]


menu_info = api(user, "GetMenuItemInfoW", w.BOOL, w.HMENU, w.UINT, w.BOOL, c.POINTER(MenuItem))
menu_box = api(user, "GetMenuItemRect", w.BOOL, w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT))
window_dpi = api(user, "GetWindowDpiAwarenessContext", w.HANDLE, w.HWND)
thread_dpi = api(user, "SetThreadDpiAwarenessContext", w.HANDLE, w.HANDLE)


@contextmanager
def owner_dpi(h):
    context = window_dpi(h)
    previous = thread_dpi(context) if context else None
    if not previous:
        raise RuntimeError("window DPI context unavailable")
    try:
        yield
    finally:
        if not thread_dpi(previous):
            raise RuntimeError("failed to restore DPI context")


def delegated_slots(h):
    # Verify the actual owner-drawn row. A duplicate command in an unrelated
    # application menu cannot stand in for a lamp. Never request item text.
    menu = menu_for(h)
    if not menu or (base["style"](h, -16) & 0xc00000) != 0x800000:
        return None
    rtl = base["style"](h, -20) & 0x400000
    count = menu_count(menu)
    if count < 2:
        return None
    with owner_dpi(h):
        # GetMenuItemRect virtualizes adjacent edges independently. Check
        # adjacency before restoring the caller's per-monitor context.
        cells = []
        for i in range(min(5, count)):
            item, box = MenuItem(), w.RECT()
            item.size = c.sizeof(item)
            item.mask = 0x100 | 0x80 | 0x04 | 0x02 | 0x01  # bitmap, type, submenu, ID, state
            if (not menu_info(menu, i, True, c.byref(item)) or not menu_box(h, menu, i, c.byref(box))
                    or box.left >= box.right or box.top >= box.bottom):
                return None
            if i >= 2 and item.kind & 0x40:  # MFT_MENUBREAK
                if box.top < cells[0][4][3]:
                    return None
                break
            if item.submenu or (i and item.kind & 0x60):
                return None
            cells.append((item.id, item.state & 3, item.kind, item.bitmap,
                          (box.left, box.top, box.right, box.bottom)))
    if rtl:
        cells.reverse()
    ids = [cell[0] for cell in cells]
    if (not 2 <= len(cells) <= 4 or ids[0] != 0xefa0 or ids[-1] > 0xefa4
            or 0xefa3 not in ids or ids != sorted(set(ids))):
        return None
    roles = []
    for i, (code, disabled, kind, bitmap, rect) in enumerate(cells):
        if i and (rect[0] < cells[i - 1][4][2] or rect[1] != cells[0][4][1]):
            return None
        if code < 0xefa3:
            if not bitmap or not kind & 0x100:
                return None
            roles.append((code - 0xefa0, not disabled))
    return menu, tuple(roles), tuple(cells)


def menu_line(h, slots, delegated):
    # Compare the reported dots with the actual menu cells. USER32 returns
    # virtualized edges, so take each midpoint before converting to pixels.
    menu, roles = slots[:2]
    if delegated:
        boxes = {code: rect for code, _, _, _, rect in slots[2]}
    else:
        boxes = {}
    with owner_dpi(h):
        if not delegated:
            count = menu_count(menu)
            if not 2 <= count <= 256:
                raise RuntimeError("menu changed")
            for i in range(count):
                code = menu_id(menu, i)
                if not 0xefa0 <= code <= 0xefa3:
                    continue
                box = w.RECT()
                if (code in boxes or not menu_box(h, menu, i, c.byref(box))
                        or box.left >= box.right or box.top >= box.bottom):
                    raise RuntimeError("invalid command cell")
                boxes[code] = box.left, box.top, box.right, box.bottom
        line = []
        for code in [0xefa0 + i for i, _ in roles] + [0xefa3]:
            if code not in boxes:
                raise RuntimeError("missing command cell")
            l, t, r, b = boxes[code]
            # Match signed C++ integer division on monitors above the primary.
            p = w.POINT(int((l + r) / 2), int((t + b) / 2))
            if not physical(h, c.byref(p)):
                raise RuntimeError("menu conversion failed")
            # The first cell can include extra leading space. Test containment,
            # not equal widths or the geometric midpoint of each lamp cell.
            if code == 0xefa3:
                line.append((p.y, None, None))
                continue
            start, end = w.POINT(l, t), w.POINT(r, t)
            if not physical(h, c.byref(start)) or not physical(h, c.byref(end)):
                raise RuntimeError("menu boundary conversion failed")
            line.append((p.y, start.x, end.x))
    return tuple(line)


def native_slots(h):
    # Adapter 301 uses NativeMenuRow command IDs. Never infer the number of
    # lamps from zero coordinates. A missing measurement is still a failure.
    menu = menu_for(h)
    if not menu:
        return None
    count = menu_count(menu)
    if not 2 <= count <= 256:
        return None
    ids = [menu_id(menu, i) for i in range(count)]
    if ids.count(0xefa0) != 1 or ids.count(0xefa3) != 1:
        return None
    commands = []
    for role in range(3):
        code = 0xefa0 + role
        if code not in ids:
            continue
        if ids.count(code) != 1:
            return None
        flags = menu_state(menu, ids.index(code), 0x400)  # MF_BYPOSITION
        if flags == 0xffffffff:
            raise RuntimeError("menu changed")
        commands.append((role, not bool(flags & 3)))
    return menu, tuple(commands)


get_window = api(user, "GetWindow", w.HWND, w.HWND, w.UINT)
get_id = api(user, "GetDlgCtrlID", c.c_int, w.HWND)


def measured_slots(h, owner):
    # Only inspect the adapter's owned bar, never application button labels.
    bar = get_prop(h, "Macdows.WindowStyler.Inline.Control.v4")
    if not bar or get_window(bar, 4) != h or not base["visible"](bar):
        return None
    info = base["identity"](bar)
    def local(item):
        return item["pid"] == owner["pid"] and item["thread"] == owner["thread"]
    if not local(info) or info["kind"].lower() != "static":
        return None
    commands = {}
    child = None
    for _ in range(4):
        child = base["child"](bar, child, None, None)
        if not child:
            break
        item = base["identity"](child)
        i = get_id(child) - 1
        if (not local(item) or item["kind"].lower() != "button" or
                base["style"](child, -16) & 15 != 11 or not 0 <= i < 3 or i in commands):
            raise RuntimeError("unexpected lamp control")
        if not base["visible"](child):
            continue
        r = w.RECT()
        if not base["window_rect"](child, c.byref(r)) or r.left >= r.right or r.top >= r.bottom:
            raise RuntimeError("lamp bounds unavailable")
        commands[i] = (child, bool(base["enabled"](child)), (r.left, r.top, r.right, r.bottom))
    else:
        raise RuntimeError("extra controls on lamp bar")
    if not commands:  # A skin may draw its own dots without proxy buttons.
        return None
    if sorted(commands) != list(range(len(commands))):
        raise RuntimeError("non-contiguous lamp controls")
    peers = tuple(commands[i] for i in range(len(commands)))
    return bar, tuple((i, item[1]) for i, item in enumerate(peers)), peers


def local_caption(h, state, adapter, pending):
    # Tk and WinForms leave Adapter unset. Widgets keeps its framework
    # ID while the self-owned native frame supplies the 301 menu cells.
    # Neither route can claim an external controller lease.
    return (not state[0] and state[1] == 1 and state[3] == 301 and adapter in (0, 256) and not pending
            and get_prop(h, "Macdows.WindowStyler.Owner.v1") == h
            and not get_prop(h, "Macdows.WindowStyler.Request.v1"))


def measure(h):
    start = frame_state(h)
    if not start:
        return None
    owner, state, adapter, pending, bounds = start
    local = local_caption(h, state, adapter, pending)
    if local and not adapter:
        adapter = 301
    row = dict(hwnd=h, pid=owner["pid"], adapter=adapter, lease=bool(state[0]))
    if local:
        row["local"] = True
    if not state[0] and not adapter and not pending:
        style = base["style"](h, -16)
        if style & 0xc00000 != 0xc00000:
            group = custom_group(h, owner, style)
            if not group:
                return None
            row["possibleFramework"] = group
        elif owner["kind"] == "WTWindow":
            if group := field_group(h, owner, style):
                row["possibleFramework"] = group
    if not (state[0] or local) or not adapter or state[2] or pending:
        row["status"] = "pending" if pending else "minimized" if state[2] else "unconfirmed"
        return row
    left, top, right, bottom = bounds
    dx, dy = w.UINT(), w.UINT()
    if effective(monitor(h, 2), 0, c.byref(dx), c.byref(dy)) < 0 or not dx.value:
        raise RuntimeError("no monitor DPI")
    base["read_roles"](h, row)
    if "titleQueryError" in row:
        row["status"] = "access-denied" if row["titleQueryError"] == 5 else "unavailable"
        return row

    controls = framework_controls(h, adapter, local)
    delegated = controls and controls["kind"] == 23

    def read_slots():
        if delegated:
            return delegated_slots(h)
        if adapter == 301:
            return native_slots(h)
        if adapter == 303:
            return measured_slots(h, owner)
        return None

    slots = read_slots()
    if delegated and not slots:
        raise RuntimeError("unverified delegated menu")
    def read_line(s):
        return menu_line(h, s, delegated) if s and (delegated or adapter == 301) else None

    line = read_line(slots)
    coordinates = [point(h, i) for i in range(3)]
    if adapter == 303 and slots:
        hits = original_hits(h, bounds)
        row["originalHits"] = hits
        # A close-only window can show two disabled placeholders. For each
        # active command require evidence at its own original position.
        required = {"close"}
        required.update(("close", "minimize", "maximize")[i] for i, enabled in slots[1] if enabled)
        missing = sorted(required.difference(hits))
        if missing:
            row["missingOriginalHits"] = missing
        if any(v in (8, 9, 20) for v in hits.values()):
            row["originalHitStatus"] = "button"
        elif not missing and all(v == 2 for v in hits.values()):
            row["originalHitStatus"] = "caption"
        else:
            row["originalHitStatus"] = "review"
    if (read_slots() != slots or read_line(slots) != line
            or framework_controls(h, adapter, local) != controls
            or frame_state(h) != start or (local and not local_caption(h, state, start[2], pending))):
        raise RuntimeError("window changed")
    if controls:
        row["frameworkControls"] = controls
    row["dpi"] = dx.value
    row["centers"] = []
    for p in coordinates:
        valid = p and left <= p[0] < right and top <= p[1] < bottom
        row["centers"].append([p[0] - left, p[1] - top] if valid else None)
    roles = row["nativeRoles"]
    row["nativeHidden"] = (len(roles) == 3 and {r["role"] for r in roles} == {"min", "max", "close"}
                           and all(r["size"] == [0, 0] and int(r["state"], 16) & 0x8001 == 0x8001
                                   for r in roles))
    expected = [(dip * dx.value + 48) // 96 for dip in (18, 38, 58)]
    measured = row["centers"]
    if slots:
        indices = [i for i, enabled in slots[1]]
        row["lampRoles"] = [("close", "minimize", "maximize")[i] for i in indices]
        row["lampEnabled"] = [enabled for i, enabled in slots[1]]
        if any(coordinates[i] is not None for i in range(3) if i not in indices):
            row["status"] = "review"
            return row
        measured = [row["centers"][i] for i in indices]
        if adapter == 303:
            for i, (_, _, (l, t, r, b)) in enumerate(slots[2]):
                p = coordinates[i]
                # Plausible coordinates can be covered by overlapping peers.
                if i and l < slots[2][i - 1][2][2]:
                    row["status"] = "review"
                    return row
                if p is not None and not (l <= p[0] < r and t <= p[1] < b):
                    row["status"] = "review"
                    return row
    # Three plausible coordinates alone cannot confirm that the menu or
    # proxy survived. Custom-painted bars need separate input evidence.
    if adapter in (301, 303) and not slots:
        row["status"] = "incomplete"
    elif None in measured:
        row["status"] = "incomplete"
    else:
        if line:
            ys = [cell[0] - top for cell in line]
            spans = [[l - left, r - left] for _, l, r in line[:-1]]
            row["menuCenterY"] = ys
            row["rowOffsets"] = [p[1] - y for p, y in zip(measured, ys)]
            row["menuCellX"] = spans
            row["menuCellsMatch"] = all(l <= measured[i][0] < r and (not i or l >= spans[i - 1][1])
                                        for i, (l, r) in enumerate(spans))
        row["offsets"] = [p[0] - x for p, x in zip(measured, expected)]
        row["status"] = ("aligned" if row["nativeHidden"] and max(map(abs, row["offsets"])) <= 1
                         and len({p[1] for p in measured}) == 1
                         and (not line or (row["menuCellsMatch"] and max(ys) - min(ys) <= 1
                                          and max(map(abs, row["rowOffsets"])) <= 1))
                         and not (controls and (controls["visible"] or controls["enabled"]))
                         and (adapter != 303 or row.get("originalHitStatus") == "caption") else "review")
    return row


def snapshot():
    if not message or not api(user, "SetProcessDpiAwarenessContext", w.BOOL, c.c_void_p)(-4):
        raise c.WinError()
    handles = []
    if not enumerate_windows(visitor(lambda h, _: handles.append(h) or True), 0):
        raise c.WinError()
    for h in handles:
        try:
            row = measure(h)
        except RuntimeError:
            row = dict(hwnd=h, status="unavailable")
        except OSError as error:
            row = dict(hwnd=h, status="access-denied" if error.winerror == 5 else "unavailable",
                       error=error.winerror)
        if row:
            yield row


if __name__ == "__main__":
    print(json.dumps(list(snapshot()), indent=2))
