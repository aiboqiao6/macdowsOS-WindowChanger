"""Compare native MDI popups or document states in one new offline sample."""
import ctypes as ct
from ctypes import wintypes as wt
import json
import subprocess
import time


def sample_idle(api, record, metric, pid, controller, host):
    p, u, i = api.P, api.U, api.I
    lookup = api.bind("OpenProcess", p, u, i, u, dll=api.kernel)
    close = api.bind("CloseHandle", i, p, dll=api.kernel)
    clock = api.bind("GetProcessTimes", i, p, p, p, p, p, dll=api.kernel)
    def get_pid(window):
        number = u()
        api.check(api.owner(window, ct.byref(number)) and number.value, "process not running")
        return number.value
    def cpu(process):
        stamps = [ct.c_uint64() for _ in range(4)]
        api.check(clock(process, *(ct.byref(t) for t in stamps)), "missing CPU sample")
        return stamps[2].value + stamps[3].value
    ids = [pid, get_pid(controller), get_pid(host)] if controller else [pid]
    processes = [lookup(0x1000, 0, value) for value in ids]
    try:
        api.check(all(processes), "could not open scoped processes for timing")
        initial = [cpu(h) for h in processes]
        attempts = metric(11) if controller else None
        begin = time.monotonic()
        time.sleep(1.6)
        record(stage="idle", elapsedMs=round(1000 * (time.monotonic() - begin)),
               cpu100ns=dict(zip(("sample", "controller", "host"),
                                 [cpu(h) - start for h, start in zip(processes, initial)])),
               additionalAttempts=metric(11) - attempts if controller else None)
    finally:
        for h in processes:
            if h:
                close(h)


def menu_entries(api, handle):
    check = api.check
    n = api.count(handle)
    check(0 <= n <= 150, "invalid menu item count")
    values = []
    for pos in range(n):
        item = api.Item(ct.sizeof(api.Item), 0x1a7)
        check(api.read(handle, pos, True, ct.byref(item)), "menu item unavailable")
        values.append(item)
    return values


def choose_light(api, frame, thread, color, system, guard, record):
    """Drive an actual native menu, cancelling if its selection or owner changes."""
    bind, check = api.bind, api.check
    p, u, i = api.P, api.U, api.I
    bar = api.menu(frame)
    class GuiThread(ct.Structure):
        _fields_ = [("size", u), ("flags", u)] + [
            (key, p) for key in ("active", "focus", "capture", "menu_owner", "move_size", "caret")
        ] + [("caret_rect", wt.RECT)]
    state = bind("GetGUIThreadInfo", i, u, ct.POINTER(GuiThread))
    frame_command = system is None
    prefix = 4 if not frame_command and menu_entries(api, bar)[0].id == 0xefa0 else 0
    first = 0xefa0 if frame_command else 0xefe0
    check(api.post(frame, 0x112, 0xf100, None), "cannot enter the keyboard menu")
    sent = False
    try:
        # F10 enters the document icon when merged, or the frame red
        # with an ordinary document. Never invoke an unexpected selection.
        route = range(color + 1) if frame_command else range(3, color - 1, -1)
        for expected in route:
            time.sleep(0.09)
            guard()
            live = menu_entries(api, bar)
            selected = [pos for pos, item in enumerate(live) if item.state & 0x80]
            gui = GuiThread(ct.sizeof(GuiThread))
            check(state(thread, ct.byref(gui)), "cannot read menu owner")
            record(stage="keyboard", frameCommand=frame_command, color=color, step=expected, selection=selected,
                   flags=gui.flags, owned=gui.menu_owner == frame)
            check(selected == [prefix + expected] and gui.menu_owner == frame and gui.flags & 4,
                  "unexpected keyboard menu target")
            if expected == 3:
                check(live[prefix + 3].submenu == system, "F10 missed the document icon")
            else:
                check(live[prefix + expected].id == first + expected and not (live[prefix + expected].state & 3),
                      "not an enabled light")
            if expected != color:
                check(api.post(frame, 0x100, 0x27 if frame_command else 0x25, 1), "menu navigation failed")
        check(api.post(frame, 0x100, 0x0d, 1), "menu selection failed")  # VK_RETURN
        sent = True
        time.sleep(0.3)
    finally:
        if not sent:
            api.send(frame, 0x1f, None, None, 2, 800, ct.byref(p()))


def facets(item):
    return [item.id, item.type, item.state & ~0x80, item.submenu or 0, item.bitmap or 0]


def popup_reader(api, pid, frame, popups, keys, guard, record):
    bind, check = api.bind, api.check
    p, u, i = api.P, api.U, api.I
    thread, bar = api.validate(frame, pid), api.menu(frame)
    def entries(handle):
        return menu_entries(api, handle)
    callback = ct.WINFUNCTYPE(None, p, u, p, i, i, u, u)
    register = bind("SetWinEventHook", p, u, u, p, callback, u, u, u)
    remove = bind("UnhookWinEvent", i, p)
    wait = bind("MsgWaitForMultipleObjectsEx", u, u, p, u, u, u)
    peek = bind("PeekMessageW", i, ct.POINTER(wt.MSG), p, u, u, u)
    dispatch = bind("DispatchMessageW", ct.c_ssize_t, ct.POINTER(wt.MSG))
    def inspect_popup(stage, logical, offset):
        guard()
        index = logical + offset
        popup = popups[logical - 1]
        key = keys[logical - 1]
        events, result, errors = [], [], []
        @callback
        def event(_hook, kind, hwnd, obj, child, tid, stamp):
            events.append(kind)
            if kind != 6:
                return
            try:
                guard()
                live = entries(bar)
                selected = [j for j, item in enumerate(live) if item.state & 0x80]
                check(len(live) > index and live[index].submenu == popup and selected == [index],
                      f"unexpected menu selection {selected}, expected {index}")
                result.extend(map(facets, entries(popup)))
            except Exception as exc:
                errors.append(str(exc))
            finally:
                api.post(frame, 0x1f, None, None)  # WM_CANCELMODE
        hook = register(4, 7, None, event, pid, thread, 0)
        check(hook, "menu events unavailable")
        try:
            check(api.post(frame, 0x112, 0xf100, ord(key)), "menu key not posted")
            deadline = time.monotonic() + 1.6
            msg = wt.MSG()
            while 5 not in events:
                ms = int(1000 * (deadline - time.monotonic()))
                if ms <= 0 or wait(0, None, ms, 0x4ff, 4) != 0:
                    break
                while peek(ct.byref(msg), None, 0, 0, 1):
                    dispatch(ct.byref(msg))
            record(stage=stage, key=key, logical=logical, physical=index, popup=popup,
                   events=events, errors=errors, entries=result)
            check(not errors and events.count(6) == 1 and 5 in events and result, "incomplete native popup cycle")
            return result
        finally:
            remove(hook)
            if 5 not in events:
                api.send(frame, 0x1f, None, None, 2, 800, ct.byref(p()))
    return inspect_popup


def compare(api, root, binary, pid, frame, client, doc, actions=False):
    bind, check = api.bind, api.check
    p, u, i = api.P, api.U, api.I
    bar = api.menu(frame)
    thread = api.validate(frame, pid)
    check(api.zoomed(doc) and api.count(bar) == 13, "unexpected native merge")
    get_prop = bind("GetPropW", p, p, api.W)
    read_text = bind("GetMenuStringW", i, p, u, api.W, i, u)
    rect_at = bind("GetMenuItemRect", i, p, p, u, ct.POINTER(wt.RECT))
    class BarInfo(ct.Structure):
        _fields_ = [("size", u), ("bounds", wt.RECT), ("menu", p), ("popup", p), ("flags", u)]
    bounds = bind("GetMenuBarInfo", i, p, i, i, ct.POINTER(BarInfo))
    owner_key = "Macdows.WindowStyler.Owner.v1"
    adapter_key = "Macdows.WindowStyler.Adapter.v1"
    report = root / "popups.jsonl"
    def record(**values):
        with report.open("a", encoding="utf-8") as f:
            print(json.dumps(values, ensure_ascii=False), file=f)
    def guard():
        check(api.validate(frame, pid) == api.validate(doc, pid) == api.validate(client, pid) == thread
              and api.menu(frame) == bar and api.zoomed(doc), "changed frame, document or menu")
    def entries(handle):
        return menu_entries(api, handle)
    initial = list(map(facets, entries(bar)))
    popups = [item[3] for item in initial[1:10]]
    check(len(set(popups)) == 9 and all(popups) and [item[0] for item in initial[-3:]] ==
          [0xf020, 0xf120, 0xf060] and initial[0][4] == 1, "unrecognized native buttons")
    keys = []
    for index in range(1, 10):
        text = ct.create_unicode_buffer(80)
        check(read_text(bar, index, text, len(text), 0x400), "menu without a label")
        name = text.value.upper()
        check(name.count("&") == 1, "ambiguous keyboard accelerator")
        key = name.partition("&")[2][:1]
        check(key in "FEVTBCRWH" and key and key not in keys, "unexpected popup accelerator")
        keys.append(key)
    check(keys == list("FEVTBCRWH"), "native popup order changed")
    def without_frame(items):
        check([item[0] for item in items[:4]] == [0xefa0, 0xefa1, 0xefa2, 0xefa3] and
              items[4][1] & 0x40 and api.style(frame, -16) & 0xc00000 == 0x800000, "frame row missing")
        items[4][1] &= ~0x40
        return items[4:]
    def check_bar(stage, active):
        guard()
        live = entries(bar)
        items = list(map(facets, live))
        prefix = 4 if active and actions == "runtime" else 0
        if prefix:
            items = without_frame(items)
        check(len(items) == 13, "unexpected merged menu size")
        if active:
            check(items[3:] == initial[:10] and [v[0] for v in items[:3]] == [0xefe0, 0xefe1, 0xefe2]
                  and all(not v[1] and not v[2] and not v[3] and v[4] for v in items[:3]),
                  "incomplete light group or business menu changed")
            info = BarInfo(ct.sizeof(BarInfo))
            check(bounds(frame, -3, 0, ct.byref(info)) and info.menu == bar, "missing menu bounds")
            left = info.bounds.left
            top = info.bounds.top
            if prefix:
                label = wt.RECT()
                check(rect_at(frame, bar, prefix - 1, ct.byref(label)), "missing frame caption")
                top = label.bottom
            for pos in range(3):
                r = wt.RECT()
                check(rect_at(frame, bar, prefix + pos, ct.byref(r)) and r.left == left and r.right > left
                      and r.top == top, "lights are not first on the physical left")
                left = r.right
        else:
            check(items == initial, "native items not restored")
        record(stage=stage, items=items, active=active)
    inspect_popup = popup_reader(api, pid, frame, popups, keys, guard, record)
    def group(stage, offset):
        check_bar(stage, bool(offset))
        return [inspect_popup(stage, logical, offset) for logical in range(1, 10)]
    check(not get_prop(frame, owner_key) and not get_prop(frame, adapter_key), "already managed")
    def exercise(lease, metric):
        iconic = bind("IsIconic", i, p)
        exists = bind("IsWindow", i, p)
        frame_style = api.style(frame, -16), api.style(frame, -20)
        def frame_intact():
            check(api.validate(frame, pid) == api.validate(client, pid) == thread and
                  (api.style(frame, -16), api.style(frame, -20)) == frame_style and not iconic(frame)
                  and get_prop(frame, owner_key) == lease, "the command changed the frame")
        def choose(color):
            check_bar("choose-" + str(color), True)
            choose_light(api, frame, thread, color, initial[0][3], guard, record)
            frame_intact()

        def remaining():
            result = []
            child = None
            while len(result) < 50:
                child = api.find(client, child, None, None)
                if not child:
                    return result
                name = ct.create_unicode_buffer(128)
                api.check(bind("GetClassNameW", i, p, api.W, i)(child, name, 128), "child class")
                result.append(dict(handle=child, name=name.value, current=child == doc,
                                   exStyle=hex(api.style(child, -20)), zoom=bool(api.zoomed(child))))
            raise RuntimeError("unexpected MDI child count")

        check_bar("first-merge", bool(lease))
        record(stage="documents", doc=doc, children=remaining())
        if not lease:
            time.sleep(0.8)
        if actions != "trace":
            sample_idle(api, record, metric, pid, ctl if lease else None, lease)
        for color in ((0,) if actions == "trace" else (2, 1, 0)):
            if lease:
                choose(color)
            else:
                guard()
                command = (0xf060, 0xf020, 0xf120)[color]
                check(api.send(frame, 0x111, command, None, 2, 2000, ct.byref(p())), "native command timeout")
                time.sleep(0.3)
                frame_intact()
            alive = bool(exists(doc))
            maximized = alive and bool(api.zoomed(doc))
            minimized = alive and bool(iconic(doc))
            raw = entries(api.menu(frame))
            current = list(map(facets, raw))
            if actions == "runtime":
                current = without_frame(current)
            record(stage="executed", color=color, alive=alive, iconic=minimized, zoom=maximized,
                   frameUnchanged=True, menu=current, iconOwner=(raw[0].data if raw else None), children=remaining())
            check(not maximized and alive == (color != 0) and minimized == (color == 1),
                  "document action did not reach the intended state")
            if color:
                check(api.validate(doc, pid) == thread and current == initial[1:10],
                      "ordinary document did not return its original menu")
                check(api.send(client, 0x225, doc, None, 2, 1500, ct.byref(p())), "document remerge failed")
                check_bar("remerged-" + str(color), bool(lease))
            else:
                check(not api.find(client, None, "QQry", None) and len(current) == 2 and
                      all(item[3] and not item[4] for item in current), "unexpected empty frame")
        record(stage="actions", closedOnlySample=True, owned=metric(8) if lease else 0)

    if actions and binary is None:
        exercise(None, None)
        return
    if not actions:
        stock = group("stock", 0)
    exe = binary / "ControllerTestHost.exe"
    guard()
    runtime = actions == "runtime"
    if runtime:
        check(api.send(client, 0x223, doc, None, 2, 1500, ct.byref(p())) and not api.zoomed(doc),
              "cannot restore before registration")
        check(list(map(facets, entries(api.menu(frame)))) == initial[1:10], "unexpected ordinary menu")
    message = bind("RegisterWindowMessageW", u, api.W)("Macdows.WindowChanger.Test.v3")
    check(message, "test message unavailable")
    def metric(number):
        response = p()
        check(api.send(ctl, message, number, None, 2, 2200, ct.byref(response)), "controller query timed out")
        return response.value or 0
    wait_idle = bind("WaitForInputIdle", u, p, u)
    with (root / "request.log").open("xb") as output:
        controller = subprocess.Popen([exe, "--background", "--scope-pid", str(pid),
                                       "--test-mode", f"mdi-menu-{pid}"], cwd=binary,
                                      stdout=output, stderr=subprocess.STDOUT)
        ctl = None
        try:
            check(wait_idle(int(controller._handle), 5000) == 0, "controller startup failed")
            ctl = api.find(None, None, "Macdows.WindowStyler.Controller.v1", None)
            api.validate(ctl, controller.pid)
            check(metric(14) == pid, "controller did not limit discovery to the sample")
            time.sleep(0.8)  # bounded discovery interval, no status loop
            lease = get_prop(frame, owner_key)
            parent = get_prop(lease, "Macdows.WindowStyler.Host.Parent.v2") if lease else None
            record(stage="binding", pid=pid, controller=controller.pid, attempts=metric(11),
                   accepted=metric(13), owned=metric(8), adapter=get_prop(frame, adapter_key),
                   controllerWindow=ctl, owner=lease, ownerParent=parent)
            check(controller.poll() is None and lease and parent == ctl and metric(8) == 1
                  and get_prop(frame, adapter_key) == (295 if runtime else 385), "unexpected MDI binding")
            if runtime:
                ordinary = without_frame(list(map(facets, entries(api.menu(frame)))))
                check(not api.zoomed(doc) and ordinary == initial[1:10], "registration changed ordinary menu")
                record(stage="waiting", items=ordinary, unchanged=True)
                check(api.send(client, 0x225, doc, None, 2, 1500, ct.byref(p())), "initial merge failed")
                check_bar("runtime-merge", True)
                inspect_popup("runtime-popup", 1, 7)
            if actions:
                exercise(lease, metric)
            else:
                adapted = group("adapted", 3)
                check_bar("after menus", True)
        finally:
            if ctl and controller.poll() is None:
                api.validate(ctl, controller.pid)
                api.post(ctl, message, 9, None)
            check(controller.wait(timeout=8) == 0, "controller exit")
    check(not get_prop(frame, owner_key) and not get_prop(frame, adapter_key), "ownership not released")
    if actions:
        record(stage="released", frameAlive=api.validate(frame, pid) == thread)
        return
    restored = group("restored", 0)
    delta = [keys[j] for j in range(9) if stock[j] != adapted[j] or stock[j] != restored[j]]
    record(stage="comparison", differences=delta, counts=[len(g) for g in stock])
    check(not delta, "business menu command states differ")
