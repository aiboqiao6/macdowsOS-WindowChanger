"""Controller-first, isolated check for the native MDI document menu."""
import ctypes as ct
from ctypes import wintypes as wt
import json
import os
import subprocess


class Startup:
    def __init__(self, api, root, binary):
        self.api, self.root = api, root
        self.process = None
        self.controller = None
        self.message = api.bind("RegisterWindowMessageW", api.U, api.W)("Macdows.WindowChanger.Test.v3")
        self.prop = api.bind("GetPropW", api.P, api.P, api.W)
        self.binary = binary

    def record(self, stage, **details):
        with (self.root / "popups.jsonl").open("a", encoding="utf8") as f:
            print(json.dumps(dict(stage=stage, **details)), file=f)

    def metric(self, code, sequence=None):
        api = self.api
        api.validate(self.controller, self.process.pid)
        result = api.P()
        api.check(api.send(self.controller, self.message, code, sequence, 2, 4000, ct.byref(result)),
                  "controller response timeout")
        return result.value or 0

    def start(self):
        api = self.api
        wait = api.bind("WaitForInputIdle", api.U, api.P, api.U)
        with (self.root / "request.log").open("xb") as output:
            self.process = subprocess.Popen([self.binary / "ControllerTestHost.exe",
                    "--background", "--desktop-startup", "--test-mode", "mdi-start-" + str(os.getpid())],
                    cwd=self.binary, stdout=output, stderr=subprocess.STDOUT)
        api.check(wait(int(self.process._handle), 6000) == 0, "startup host unavailable")
        self.controller = api.find(None, None, "Macdows.WindowStyler.Controller.v1", None)
        ready, error = self.metric(22), self.metric(25)
        self.record("ready", ready=ready, error=error, controller=self.process.pid)
        api.check(ready == 1 and not error, "desktop startup unavailable")

    def stop(self):
        if self.process and self.process.poll() is None:
            if self.controller:
                self.api.validate(self.controller, self.process.pid)
                self.api.post(self.controller, self.message, 9, None)
            self.api.check(self.process.wait(timeout=8) == 0, "controller exit")

    def row(self, frame):
        api = self.api
        bar = api.menu(frame)
        count = api.count(bar)
        api.check(0 < count <= 64, "menu unavailable")
        row = []
        for index in range(count):
            item = api.Item(ct.sizeof(api.Item), 0x1a7)
            api.check(api.read(bar, index, True, ct.byref(item)), "menu read failed")
            row.append((item.submenu or 0, item.id, item.type, item.state & ~0x80, item.bitmap or 0))
        if self.prop(frame, "Macdows.WindowStyler.Owner.v1"):
            api.check(api.style(frame, -16) & 0xc00000 == 0x800000 and len(row) > 4 and
                      [x[1] for x in row[:4]] == [0xefa0, 0xefa1, 0xefa2, 0xefa3] and
                      all(x[4] and not x[0] for x in row[:3]) and row[4][2] & 0x40,
                      f"missing frame caption or menu break: {row[:5]}")
            self.record("frame-caption", cells=row[:4], leading=row[4], style=hex(api.style(frame, -16)))
            row = row[4:]
            sub, number, flags, state, image = row[0]
            row[0] = sub, number, flags & ~0x40, state, image
        return row

    def check_ordinals(self, frame, expected, stage):
        api = self.api
        lookup = api.bind("RegisterWindowMessageW", api.U, api.W)("Macdows.WindowChanger.Win32Mdi.NativePopup.v1")
        bar = api.menu(frame)
        handles = []
        for index in range(len(expected) + 1):
            result = api.P()
            api.check(lookup and api.send(frame, lookup, index, bar, 2, 2000, ct.byref(result)), "popup query")
            handles.append(result.value or 0)
        self.record(stage, popups=handles, bar=bar)
        api.check(handles == [item[0] for item in expected] + [0], "native popup ordinal changed")

    def inspect(self, pid, frame, client, doc):
        api = self.api
        get = lambda name: self.prop(frame, "Macdows.WindowStyler." + name + ".v1")
        owner, adapter = get("Owner"), get("Adapter")
        timing, sync = get("AttachTiming"), get("Startup.Synchronous")
        items = self.row(frame)
        self.record("ordinary", pid=pid, frame=frame, owner=owner, adapter=adapter, timing=timing, sync=sync,
                    active=self.metric(8), attempts=self.metric(11), hiddenAttempts=self.metric(23),
                    hiddenAccepted=self.metric(24), original=items)
        if not owner or adapter != 295:
            # Use the controller's existing trace only on failure. A single
            # snapshot distinguishes other windows and incomplete matches.
            total = self.metric(11)
            for number in range(max(1, total - 31), total + 1):
                self.record("attempt", sequence=number, window=self.metric(40, number),
                            pid=self.metric(41, number), source=self.metric(42, number),
                            ownedBefore=self.metric(45, number), knownBefore=self.metric(46, number),
                            accepted=self.metric(47, number), style=hex(self.metric(48, number)),
                            applied=self.metric(50, number), preflightUs=self.metric(53, number))
        api.check(owner and adapter == 295 and self.prop(owner, "Macdows.WindowStyler.Host.Parent.v2") ==
                  self.controller, "no production binding before document merge")
        api.check(len(items) == 9 and all(item[0] for item in items), "ordinary menu changed")
        self.check_ordinals(frame, items, "ordinary-ordinals")
        api.check(api.send(client, 0x225, doc, None, 2, 2000, ct.byref(api.P())) and api.zoomed(doc), "maximize")
        merged = self.row(frame)
        self.record("merge", merged=merged)
        api.check(merged[4:] == items and merged[3][0] and merged[3][4] == 1 and
                  [x[1] for x in merged[:3]] == [0xefe0, 0xefe1, 0xefe2], "native menu identity changed")

        self.check_ordinals(frame, merged[3:], "merged-ordinals")

        class Bar(ct.Structure):
            _fields_ = [("size", api.U), ("rect", wt.RECT), ("menu", api.P), ("sub", api.P), ("focus", api.U)]
        rect_at = api.bind("GetMenuItemRect", api.I, api.P, api.P, api.U, ct.POINTER(wt.RECT))
        rects = [wt.RECT() for _ in range(8)]
        api.check(all(rect_at(frame, api.menu(frame), i, ct.byref(r)) for i, r in enumerate(rects)),
                  "missing menu cells")
        info = Bar(ct.sizeof(Bar))
        api.check(api.bind("GetMenuBarInfo", api.I, api.P, api.I, api.I, ct.POINTER(Bar))(
                  frame, -3, 0, ct.byref(info)), "menu bounds")
        self.record("geometry", bar=[info.rect.left, info.rect.top, info.rect.right, info.rect.bottom],
                    rows=[[r.left, r.top, r.right, r.bottom] for r in rects])
        # GetMenuBarInfo can include the retired system caption in its
        # vertical origin. Check the assigned cells and actual hit targets.
        hits = []
        for r in rects[:7]:
            result = api.P()
            point = ((r.left + r.right) // 2 & 0xffff) | (((r.top + r.bottom) // 2 & 0xffff) << 16)
            api.check(api.send(frame, 0x84, None, point, 2, 1500, ct.byref(result)), "caption hit query")
            hits.append(result.value)
        self.record("hit-test", hits=hits)
        api.check(hits == [5, 5, 5, 2, 5, 5, 5], "title or lamp not hittable")
        top = rects[0].top
        for offset in (0, 4):
            edge = info.rect.left
            for index in range(offset, offset + 3):
                r = rects[index]
                api.check(r.left == edge and r.top == top and r.right > edge, "non-leading lamp")
                edge = r.right
            self.record("left", first=offset, left=info.rect.left, top=top, right=edge)
            top = r.bottom
        self.after_merge(pid, frame, client, doc, items, merged)

    def after_merge(self, pid, frame, client, doc, items, merged):
        api = self.api
        get = lambda name: self.prop(frame, "Macdows.WindowStyler." + name + ".v1")
        self.stop()
        api.validate(frame, pid)
        restored = self.row(frame)
        self.record("release", restored=restored, physicalLeft=True, owner=get("Owner"))
        api.check(api.style(frame, -16) & 0xc00000 == 0xc00000 and not get("Owner") and
                  not get("Adapter") and restored[:10] == merged[3:] and
                  [x[1] for x in restored[10:]] == [0xf020, 0xf120, 0xf060], "controller left altered menu")
        api.check(api.send(client, 0x223, doc, None, 2, 2000, ct.byref(api.P())) and not api.zoomed(doc) and
                  self.row(frame) == items, "ordinary menu changed after release")
        self.record("finish", documentMenuRestored=True, businessMenusPreserved=len(items))

