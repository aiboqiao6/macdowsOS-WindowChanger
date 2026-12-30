"""Private desktop fixture for minimized native windows with real application menus."""
import ctypes as ct
from ctypes import wintypes as wt
import importlib
from pathlib import Path
import struct
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api = sheet.api
P, I, U, W = api.P, api.I, api.U, api.W
bind = api.bind
name = ct.create_unicode_buffer(256)
desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
assert bind("GetUserObjectInformationW", I, P, I, P, U, P)(desk, 2, name, ct.sizeof(name), None)
assert name.value.startswith("WindowChanger-StartupTest-Capture-")
binary, folder = map(Path, sys.argv[1:3])
folder.mkdir()
session = sheet.Startup(api, folder, binary)
assert ct.WinDLL("comctl32").InitCommonControlsEx(struct.pack("II", 8, 0xffff))
u = ct.WinDLL("user32")
bind("SetProcessDpiAwarenessContext", I, P)(-4)
module = bind("GetModuleHandleW", P, W, dll=api.kernel)(None)
create = bind("CreateWindowExW", P, U, W, W, U, I, I, I, I, P, P, P, P)
show = bind("ShowWindow", I, P, I)
iconic = bind("IsIconic", I, P)
visible = bind("IsWindowVisible", I, P)
menu = bind("GetMenu", P, P)
submenu = bind("GetSubMenu", P, P, I)
append = bind("AppendMenuW", I, P, U, P, W)
send = bind("SendMessageW", ct.c_ssize_t, P, U, P, P)
default = bind("DefWindowProcW", ct.c_ssize_t, P, U, wt.WPARAM, wt.LPARAM)
destroy = bind("DestroyWindow", I, P)
active = {}
paint, veto, invoked = {}, [], []


@ct.WINFUNCTYPE(ct.c_ssize_t, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)
def procedure(h, msg, w, l):
    if msg == 15 and visible(h) and not iconic(h):
        paint.setdefault(h, session.prop(h, "Macdows.WindowStyler.Adapter.v1") or 0)
    if msg == 16:
        veto.append(h)
        return 0
    if msg == 0x111 and w == 42:
        invoked.append(h)
        return 0
    return default(h, msg, w, l)


class WindowClass(ct.Structure):
    _fields_ = [("style", U), ("proc", P), ("clsExtra", I), ("wndExtra", I),
                ("instance", P), ("icon", P), ("cursor", P), ("background", P),
                ("menu", W), ("name", W)]


wc = WindowClass(3, ct.cast(procedure, P), 0, 0, module, None,
                 bind("LoadCursorW", P, P, P)(None, 32512), 6, None, "MenuStartupSample")
assert u.RegisterClassW(ct.byref(wc))
status = ("msctls_statusbar32", 0)
edit = ("Edit", 0x3000c4)
tree = ("SysTreeView32", 0)
report = ("SysListView32", 1)
layouts = {
    "tree": [tree],
    "report": [tree, report, status],
    "editor": [edit, status],
    "log": [edit, status, ("ListBox", 0x3019c1)],
    "canvas": [],
}
issues = []


def pump():
    msg = wt.MSG()
    while u.PeekMessageW(ct.byref(msg), None, 0, 0, 1):
        u.TranslateMessage(ct.byref(msg))
        u.DispatchMessageW(ct.byref(msg))


try:
    session.start()
    for kind, children in layouts.items():
        original = bind("CreateMenu", P)()
        items = bind("CreatePopupMenu", P)()
        assert append(items, 0, 42, "Business action") and append(original, 16, items, "Original")
        style = 0x00cf0000 | (0x4000000 if kind == "log" else 0)
        minimized = "--normal" not in sys.argv
        rtl = "--mirror" in sys.argv
        h = create(0x400000 if rtl else 0, wc.name, kind, style | (0x20000000 if minimized else 0),
                   -2147483648, 0, 760, 520, None, original, module, None)
        assert h
        active[h] = original, items
        for i, (cls, flags) in enumerate(children):
            child = create(0, cls, "", 0x50000000 | flags, 0, 0, 250, 120, h, i + 1, module, None)
            assert child
            if kind == "log" and cls == "Edit":
                show(child, 0)
        if minimized:
            show(h, 7)
            assert iconic(h)
        show(h, 9 if minimized else 4)
        assert not iconic(h)
        bind("UpdateWindow", I, P)(h)
        send(h, 0x31a, 0, 0)
        pump()
        bar = menu(h)
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        physical = list(reversed(ids[:4])) if rtl else ids
        ok = (paint.get(h) == 301 and physical[:3] == [0xefa0, 0xefa1, 0xefa2] and
              submenu(bar, 4) == items and sheet.menu_id(items, 0) == 42)
        print(kind, "paint", paint.get(h), "ids", ids, "menu", ok, flush=True)
        if not ok:
            issues.append(kind)
            continue
        # Inspect only after layout. The adapter never supplies a lamp position.
        cell, bounds = wt.RECT(), wt.RECT()
        assert bind("GetClientRect", I, P, P)(h, ct.byref(bounds))
        edge = wt.POINT(bounds.right if rtl else 0, 0)
        assert sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, bar, ids.index(0xefa0), ct.byref(cell))
        # USER32 rounds the mirrored caption text to whole menu cells.
        # Apply the native MenuFrame.cpp allowance and verify all three slots.
        lamps = [cell]
        for command in (0xefa1, 0xefa2):
            lamps.append(wt.RECT())
            assert sheet.menu_rect(h, bar, ids.index(command), ct.byref(lamps[-1]))
        inset = cell.left - edge.x
        steps = [b.left - a.left for a, b in zip(lamps, lamps[1:])]
        print(kind, "inset", inset, "steps", steps, flush=True)
        assert 0 <= inset <= (u.GetSystemMetrics(54) if rtl else 0)
        assert steps[0] == steps[1] > 0 and len({r.top for r in lamps}) == 1
        send(h, 0x111, 42, 0)
        for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                          (0x212, 0, 0), (0x111, 0xefa0, 0)]:
            send(h, msg, w, l)
        pump()
        if invoked.count(h) != 1 or veto.count(h) != 1:
            issues.append(kind + "/command")
    api.post(session.controller, session.message, 9, None)
    deadline = time.monotonic() + 6
    while session.process.poll() is None and time.monotonic() < deadline:
        u.MsgWaitForMultipleObjects(0, None, False, 30, 0x4ff)
        pump()
    assert session.process.poll() == 0
    for h, (original, items) in active.items():
        assert menu(h) == original and api.count(original) == 1 and submenu(original, 0) == items
    print("restored", len(active), "veto", len(veto), "business", len(invoked), "issues", issues, flush=True)
    assert not issues
finally:
    for h in active:
        destroy(h)
    session.stop()
