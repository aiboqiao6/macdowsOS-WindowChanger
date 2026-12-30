"""Show local dialog templates under the controller on a private desktop. No source EXE is started."""

import ctypes as ct
import importlib
import json
import os
import runpy
import struct
import sys
import time
from ctypes import wintypes as wt
from hashlib import sha256
from pathlib import Path

base = Path(__file__).resolve().parent
sys.path.insert(0, str(base))
sheet = importlib.import_module("check-certificate-pages")
a = importlib.import_module("installed-system-roles")
s = runpy.run_path(str(base / "screen-dialog-sets.py"))
api = sheet.api
name = ct.create_unicode_buffer(256)
desk = api.bind("GetThreadDesktop", api.P, api.U)(api.bind("GetCurrentThreadId", api.U, dll=api.kernel)())
api.check(
    api.bind("GetUserObjectInformationW", api.I, api.P, api.I, api.W, api.U, api.P)(
        desk, 2, name, ct.sizeof(name), None
    )
    and name.value.startswith("WindowChanger-StartupTest-Capture-"),
    "private desktop required",
)
if not __debug__:
    raise RuntimeError("Checks require Python assertions")
binary, manifest, output = map(Path, sys.argv[1:4])
output.mkdir()
session = sheet.Startup(api, output, binary)
u = s["user"]
u.ShowWindow.argtypes = [wt.HWND, ct.c_int]
u.UpdateWindow.argtypes = [wt.HWND]
u.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
u.GetWindowTextLengthW.argtypes = u.IsIconic.argtypes = u.IsWindowEnabled.argtypes = [wt.HWND]
u.SetWindowTextW.argtypes = [wt.HWND, wt.LPCWSTR]
u.SetProcessDpiAwarenessContext(ct.c_void_p(-4))
k = ct.WinDLL("kernel32")
k.GetModuleHandleW.restype = wt.HMODULE
assert ct.WinDLL("comctl32").InitCommonControlsEx(struct.pack("II", 8, 0xFFFF))
# Test-only window classes. The optional OLE site hosts the actual pinned control.
if "--private-leaves" in sys.argv or "--color-control" in sys.argv:

    class WindowClass(ct.Structure):
        _fields_ = [
            ("style", wt.UINT), ("proc", ct.c_void_p), ("clsExtra", ct.c_int),
            ("wndExtra", ct.c_int), ("instance", wt.HINSTANCE), ("icon", wt.HICON),
            ("cursor", wt.HANDLE), ("background", wt.HBRUSH), ("menu", wt.LPCWSTR),
            ("name", wt.LPCWSTR),
        ]

if "--private-leaves" in sys.argv:
    rich = ct.WinDLL("msftedit")
    # Local placeholders for private display classes. No account or
    # network handler, OLE server or device UI is activated by the test.
    legacy = ct.WinDLL("riched32")
    editor = ct.WinDLL("riched20")
    for cls in ("HEX", "ColumnListBox", "SimpleShape", "IConnMgr Bitmap Class", "FirstRun_WebOC", "SysCredential", "Ole2UIIconBox",
                "Ole2UIResImage", "WiaPreviewControlFrame", "msctls_trackbar", "Checklist_SCE",
                "WMPScrolledWindow", "{8856F961-340A-11D0-A96B-00C04FD705A2}",
                "PropertyMouseButtonControl", "Link Window", "ClockWndMain", "DigitalClock",
                "BitmapSwitchClass", "MonitorPaletteClass", "BitmapDisplayClass", "Progress",
                "LiteTreeView32", "VSTreeListView", "{C4D2D8E0-D1DD-11CE-940F-008029004347}",
                "Editor", "ColorBtn", "Icon", "Hyperlink", "ColorMenu_Control", "REListBox20W"):
        wc = WindowClass(0, ct.cast(u.DefWindowProcW, ct.c_void_p), 0, 0,
                         k.GetModuleHandleW(None), None, None, 16, None, cls)
        api.check(u.RegisterClassW(ct.byref(wc)), "register test leaf " + cls)
templates = json.loads(manifest.read_bytes())
raws = {}


def record(_, raw):
    digest = sha256(raw).hexdigest()
    if digest in templates:
        raws[digest] = raw


color = None
if "--color-control" in sys.argv:
    import color_control_fixture as fixture
    if templates != {fixture.DIGEST: "color.dlg"} or "--private-leaves" in sys.argv:
        raise ValueError("Expected only the pinned OLE control template")
    raw = (manifest.parent / "color.dlg").read_bytes()
    if sha256(raw).hexdigest() != fixture.DIGEST:
        raise ValueError("Unexpected OLE dialog data")
    color = fixture.Host(name.value, fixture.DIGEST)
    wc = WindowClass(0, ct.cast(u.DefWindowProcW, ct.c_void_p), 0, 0,
                     k.GetModuleHandleW(None), None, None, 16, None, fixture.CLASS)
    api.check(u.RegisterClassW(ct.byref(wc)), "register local OLE site")
    record(None, raw)
elif "--stock-templates" in sys.argv:
    # Replay extracted resource data, never load a third-party module.
    describe = s["api"]["dialogs"]["describe"]
    allowed = s["stock"]
    if "--private-leaves" in sys.argv:
        allowed |= {"clockwndmain", "digitalclock", "hyperlink", "colormenu_control", "relistbox20w", "litetreeview32", "vstreelistview"}
    rich20 = rich50 = network = None
    for digest, source in templates.items():
        path = (manifest.parent / source).resolve()
        if path.parent != manifest.parent.resolve() or path.suffix != ".dlg":
            raise ValueError("Expected adjacent dialog data")
        raw = path.read_bytes()
        meta = describe(raw)
        header = 26 if raw.startswith(b"\x01\x00\xff\xff") else 18
        if (sha256(raw).hexdigest() != digest or meta["host"] != "#32770" or
                not meta["frame"].startswith("system-caption") or
                struct.unpack_from("<H", raw, header)[0] or not set(meta["children"]) <= allowed):
            raise ValueError("Expected a verified stock dialog with no menu")
        if "msctls_netaddress" in meta["children"] and network is None:
            network = ct.WinDLL("shell32.dll", winmode=0x800)
            assert network.InitNetworkAddressControl()
        if {"richedit20w", "richedit20a"} & set(meta["children"]) and rich20 is None:
            rich20 = ct.WinDLL(str(Path(os.environ["WINDIR"]) / "System32" / "riched20.dll"))
        if "richedit50w" in meta["children"] and rich50 is None:
            rich50 = ct.WinDLL("msftedit.dll", winmode=0x800)
        record(None, raw)
else:
    for source in set(templates.values()):
        s["api"]["inspect_module"](
            Path(os.environ["WINDIR"]) / source, s["api"]["dialogs"]["resources"]["reader"](on_dialog=record)
        )
assert set(raws) == set(templates)
paint = {}
original_menus = {}
modules = {}
submenu = api.bind("GetSubMenu", api.P, api.P, api.I)
k.LoadLibraryExW.argtypes = [wt.LPCWSTR, wt.HANDLE, wt.DWORD]
k.LoadLibraryExW.restype = wt.HMODULE
k.FreeLibrary.argtypes = [wt.HMODULE]


def business(h):
    menu = a.u.GetMenu(h)
    return [submenu(menu, i) for i in range(api.count(menu)) if submenu(menu, i)] if menu else []

veto = []
received = []
help_windows, helped = set(), []


@s["dialog_proc"]
def callback(h, m, w, l):
    if m == 0x110:
        original_menus[h] = business(h)
    if m == 0x110 and not u.GetWindowTextLengthW(h):
        u.SetWindowTextW(h, "Dialog")
    if m == 15 and a.u.IsWindowVisible(h) and not u.IsIconic(h):
        paint.setdefault(h, session.prop(h, "Macdows.WindowStyler.Adapter.v1") or 0)
    if m == 0x112 and (w & 0xfff0) == 0xf180 and h in help_windows:
        helped.append(h)
        return 1
    if m == 0x111 and l and not (w >> 16) and "--exercise-rebuild" in sys.argv:
        received.append((h, w, l))
    if m == 16:
        veto.append(h)
        return 1
    return 0


class MenuBarInfo(ct.Structure):
    _fields_ = [("cbSize", wt.DWORD), ("rcBar", wt.RECT), ("hMenu", wt.HMENU),
                ("hwndMenu", wt.HWND), ("focus", wt.DWORD)]


u.GetMenuBarInfo.argtypes = [wt.HWND, wt.LONG, wt.LONG, ct.POINTER(MenuBarInfo)]


def snapshot(h):
    t = a.describe(h)
    bar = a.u.GetMenu(h)
    # WS_EX_CLIENTEDGE insets the client area independently of the menu.
    info, cell = MenuBarInfo(ct.sizeof(MenuBarInfo)), wt.RECT()
    ids = [sheet.menu_id(bar, i) for i in range(t["menu"])]
    left = None
    if bar and u.GetMenuBarInfo(h, -3, 0, ct.byref(info)) and info.hMenu == bar:
        if 0xEFA0 in ids and sheet.menu_rect(h, bar, ids.index(0xEFA0), ct.byref(cell)):
            left = cell.left - info.rcBar.left
    return [
        t["adapter"],
        t["timing"],
        int(t["style"], 16) & 0xC00000,
        ids,
        left,
    ]


def body(h):
    children = []
    c = a.u.GetWindow(h, 5)
    while c:
        children.append((c, a.describe(c, 1)["cls"], u.IsWindowEnabled(c)))
        c = a.u.GetWindow(c, 2)
    return children


def pump_messages():
    message = wt.MSG()
    while u.PeekMessageW(ct.byref(message), None, 0, 0, 1):
        u.TranslateMessage(ct.byref(message))
        u.DispatchMessageW(ct.byref(message))


def select_key(h, command, before_dispatch=None):
    bar = a.u.GetMenu(h)
    assert bar
    u.SendMessageW(h, 0x211, 0, 0)
    u.SendMessageW(h, 0x11F, 0x80000000 | command, bar)
    if before_dispatch:
        before_dispatch()
    u.SendMessageW(h, 0x11F, 0xFFFF0000, 0)
    u.SendMessageW(h, 0x212, 0, 0)
    u.SendMessageW(h, 0x111, command, 0)
    pump_messages()


def exercise_rebuild(h, state, children):
    """Rebuild child content while the original caption command is queued."""
    create = api.bind("CreateWindowExW", api.P, api.U, api.W, api.W, api.U,
                      api.I, api.I, api.I, api.I, api.P, api.P, api.P, api.P)
    control_id = api.bind("GetDlgCtrlID", api.I, api.P)
    button = next(c for c, cls, _ in children if cls.lower() == "button" and
                  (int(a.describe(c, 1)["style"], 16) & 0xF) in (0, 1))
    key = control_id(button) & 0xFFFF
    command = (h, key, button)
    count = received.count(command)
    select_key(h, 0xEFA0, lambda: u.SendMessageW(h, 0x111, key, button))
    assert received.count(command) == count + 1, "dialog command was lost or duplicated"
    assert h not in veto and snapshot(h) == state, "stale close delivered after body command"
    created = []

    def add_child():
        created.append(create(0, "Static", "", 0x40000000, 0, 0, 0, 0, h, None, k.GetModuleHandleW(None), None))

    select_key(h, 0xEFA0, add_child)
    assert created[0] and h not in veto and snapshot(h) == state, "stale close delivered on creation"
    # A title with an original minimize command also has to cancel that
    # command on replacement, without hiding the dialog.
    action = 0xEFA1 if 0xEFA1 in state[3] else 0xEFA0
    select_key(h, action, lambda: u.DestroyWindow(created[0]))
    assert h not in veto and not u.IsIconic(h) and snapshot(h) == state
    assert body(h) == children
    print("body command, child creation and destruction preserved", hex(action), flush=True)


def exercise_maximize(h, state):
    # Verify the same native command toggles on both sides of a host
    # refresh. A press on the previous caption must never reach the new one.
    zoomed = api.bind("IsZoomed", api.I, api.P)
    assert not zoomed(h)
    select_key(h, 0xEFA2, lambda: u.SendMessageW(h, 0x31A, 0, 0))
    assert not zoomed(h) and snapshot(h) == state
    select_key(h, 0xEFA2)
    assert zoomed(h) and snapshot(h) == state
    u.SendMessageW(h, 0x31A, 0, 0)
    u.UpdateWindow(h)
    assert zoomed(h) and snapshot(h) == state
    select_key(h, 0xEFA2)
    assert not zoomed(h) and snapshot(h) == state


def exercise_minimize(h, state):
    # An in-flight command cannot cross a host theme change. A fresh
    # command must minimize, then the same window must restore its row.
    select_key(h, 0xEFA1, lambda: u.SendMessageW(h, 0x31A, 0, 0))
    assert not u.IsIconic(h) and snapshot(h) == state
    select_key(h, 0xEFA1)
    assert u.IsIconic(h)
    u.ShowWindow(h, 9)
    pump_messages()
    assert not u.IsIconic(h) and snapshot(h) == state
    # Reapply the original logical caption via the host style API.
    get_style = api.bind("GetWindowLongW", api.U, api.P, api.I)
    set_style = api.bind("SetWindowLongW", api.U, api.P, api.I, api.U)
    requested = get_style(h, -16) | 0xC00000 | 0xA0000
    assert set_style(h, -16, requested)
    assert api.bind("SetWindowPos", api.I, api.P, api.P, api.I, api.I, api.I, api.I, api.U)(
        h, None, 0, 0, 0, 0, 0x37)
    u.UpdateWindow(h)
    print("host style refreshed", snapshot(h), flush=True)
    assert snapshot(h) == state


class ComboBoxExItem(ct.Structure):
    _fields_ = [("mask", wt.UINT), ("index", ct.c_ssize_t), ("text", wt.LPWSTR),
                ("length", ct.c_int), ("image", ct.c_int), ("selected", ct.c_int),
                ("overlay", ct.c_int), ("indent", ct.c_int), ("param", wt.LPARAM)]


class TreeInsert(ct.Structure):
    # TVINSERTSTRUCTW with its TVITEMW union member.
    _fields_ = [("parent", wt.HANDLE), ("after", wt.HANDLE), ("mask", wt.UINT),
                ("item", wt.HANDLE), ("state", wt.UINT), ("state_mask", wt.UINT),
                ("text", wt.LPWSTR), ("length", ct.c_int), ("image", ct.c_int),
                ("selected", ct.c_int), ("children", ct.c_int), ("param", wt.LPARAM)]


class TabItem(ct.Structure):
    _fields_ = [("mask", wt.UINT), ("state", wt.DWORD), ("state_mask", wt.DWORD),
                ("text", wt.LPWSTR), ("length", ct.c_int), ("image", ct.c_int), ("param", wt.LPARAM)]


class ToolbarButton(ct.Structure):
    _fields_ = [("image", ct.c_int), ("command", ct.c_int), ("state", ct.c_byte),
                ("style", ct.c_byte), ("data", ct.c_size_t), ("text", ct.c_ssize_t)]


class ListViewItem(ct.Structure):
    _fields_ = [("mask", wt.UINT), ("index", ct.c_int), ("sub", ct.c_int),
                ("state", wt.UINT), ("state_mask", wt.UINT), ("text", wt.LPWSTR),
                ("length", ct.c_int), ("image", ct.c_int), ("param", wt.LPARAM),
                ("indent", ct.c_int), ("group", ct.c_int), ("columns", wt.UINT),
                ("indices", ct.c_void_p), ("formats", ct.c_void_p), ("iGroup", ct.c_int)]


def prepare_controls(children):
    # Work only on stock controls created by this isolated fixture.
    send = api.bind("SendMessageW", ct.c_ssize_t, api.P, api.U, wt.WPARAM, wt.LPARAM)
    checks = []
    kinds = []
    calendars = []
    addresses = []
    dates = []
    network_fields = []
    for child, cls, _ in children:
        kind = cls.lower()
        if kind == "sysdatetimepick32":
            # A local SYSTEMTIME value only, independent of system clock and timezone.
            stamp = (wt.WORD * 8)(2028, 2, 0, 29, 11, 22, 33, 0)
            assert send(child, 0x1002, 0, ct.addressof(stamp))  # DTM_SETSYSTEMTIME
            dates.append(child)
        elif kind == "msctls_netaddress":
            assert u.SetWindowTextW(child, "2001:db8::5")
            network_fields.append(child)
        elif kind == "sysipaddress32":
            value = 0xC0000201 + len(addresses)  # TEST-NET-1, local control only
            send(child, 0x465, 0, value)  # IPM_SETADDRESS
            addresses.append((child, value))
        elif kind == "msctls_hotkey32":
            send(child, 0x401, 0x064B, 0)  # HKM_SETHOTKEY, Ctrl+Alt+K
            checks.append((child, 0x402, 0, 0x064B))
        elif kind == "msctls_progress32":
            send(child, 0x402, 37, 0)  # PBM_SETPOS
            checks.append((child, 0x408, 0, 37))  # PBM_GETPOS
        elif kind == "combobox" and "--exercise-mixed" in sys.argv:
            flags = int(a.describe(child, 1)["style"], 16)
            assert not flags & 0x30 or flags & 0x200  # CBS_HASSTRINGS
            assert send(child, 0x146, 0, 0) == 0
            for label in ("First", "Second"):
                buf = ct.create_unicode_buffer(label)
                assert send(child, 0x143, 0, ct.addressof(buf)) >= 0  # CB_ADDSTRING
            assert send(child, 0x14E, 1, 0) == 1
            assert send(child, 0x151, 1, 93) != -1  # CB_SETITEMDATA
            checks.extend([(child, 0x146, 0, 2), (child, 0x147, 0, 1), (child, 0x150, 1, 93)])
        elif kind == "msctls_trackbar32":
            # Give each slider a distinct range and thumb position.
            minimum = len(kinds) + 2
            maximum = minimum + 80
            pos = minimum + 29
            send(child, 0x406, 1, minimum | (maximum << 16))  # TBM_SETRANGE
            send(child, 0x405, 1, pos)                       # TBM_SETPOS
            checks.extend([(child, 0x401, 0, minimum), (child, 0x402, 0, maximum),
                           (child, 0x400, 0, pos)])
        elif kind == "syslistview32" and "--exercise-mixed" in sys.argv:
            assert not int(a.describe(child, 1)["style"], 16) & 0x1000  # LVS_OWNERDATA
            assert send(child, 0x1004, 0, 0) == 0
            for index, label in enumerate(("First", "Second")):
                item = ListViewItem(1, index, 0, 0, 0, label)
                assert send(child, 0x104D, 0, ct.addressof(item)) >= 0  # LVM_INSERTITEMW
            item = ListViewItem(state=2, state_mask=2)
            assert send(child, 0x102B, 1, ct.addressof(item))  # LVM_SETITEMSTATE
            checks.extend([(child, 0x1004, 0, 2), (child, 0x1032, 0, 1)])
        elif kind == "systreeview32":
            assert not send(child, 0x1105, 0, 0)  # TVM_GETCOUNT
            parent = None
            for label in ("Group", "Entry"):
                item = TreeInsert(parent, -65534, 1, text=label)  # TVI_LAST, TVIF_TEXT
                handle = send(child, 0x1132, 0, ct.addressof(item))  # TVM_INSERTITEMW
                assert handle
                if parent is None:
                    parent = handle
            assert send(child, 0x1102, 2, parent)  # TVM_EXPAND
            assert send(child, 0x110B, 9, handle)  # TVM_SELECTITEM, TVGN_CARET
            checks.extend([(child, 0x1105, 0, 2), (child, 0x110A, 9, handle),
                           (child, 0x110A, 0, parent)])
        elif kind == "comboboxex32":
            for index, text in enumerate(("first", "second")):
                item = ComboBoxExItem(1, index, text)
                assert send(child, 0x40B, 0, ct.addressof(item)) == index  # CBEM_INSERTITEMW
            assert send(child, 0x14E, 1, 0) == 1  # CB_SETCURSEL
            checks.append((child, 0x147, 0, 1))  # CB_GETCURSEL
            checks.append((child, 0x146, 0, 2))  # CB_GETCOUNT
        elif kind == "sysmonthcal32":
            # Local MonthCal control only. No system date/time APIs.
            day = (wt.WORD * 8)(2028, 2, 0, 29)
            assert send(child, 0x1002, 0, ct.addressof(day))  # MCM_SETCURSEL
            calendars.append(child)
            checks.append((child, 0x1016, 0, 0))  # MCM_GETCURRENTVIEW, month
        elif kind == "msctls_updown32":
            buddy = send(child, 0x46A, 0, 0)  # UDM_GETBUDDY
            assert any(c == buddy and name.lower() == "edit" for c, name, _ in children)
            send(child, 0x46F, 0, 100)  # UDM_SETRANGE32
            send(child, 0x471, 0, 37)   # UDM_SETPOS32
            checks.extend([(child, 0x46A, 0, buddy), (child, 0x472, 0, 37)])
        elif kind == "systabcontrol32":
            assert send(child, 0x1304, 0, 0) == 0  # TCM_GETITEMCOUNT
            for index, text in enumerate(("General", "Details")):
                item = TabItem(1, 0, 0, text)
                assert send(child, 0x133E, index, ct.addressof(item)) == index  # TCM_INSERTITEMW
            assert send(child, 0x130C, 1, 0) == 0  # TCM_SETCURSEL
            checks.extend([(child, 0x1304, 0, 2), (child, 0x130B, 0, 1)])
        elif kind == "toolbarwindow32":
            send(child, 0x41E, ct.sizeof(ToolbarButton), 0)  # TB_BUTTONSTRUCTSIZE
            button = ToolbarButton(-2, 130, 4, 2, 0, -1)
            assert send(child, 0x444, 1, ct.addressof(button))  # TB_ADDBUTTONSW
            assert send(child, 0x402, 130, 1)  # TB_CHECKBUTTON
            checks.append((child, 0x40A, 130, 1))  # TB_ISBUTTONCHECKED
        else:
            continue
        kinds.append(kind)
    assert checks or addresses or dates or network_fields, "expected a supported common control"
    fields = None
    if "--exercise-mixed" in sys.argv and any(c.lower() in ("edit", "listbox") for _, c, _ in children):
        fields = prepare_fields(children)

    def verify():
        if fields:
            fields()
        for child in dates:
            stamp = (wt.WORD * 8)()
            assert send(child, 0x1001, 0, ct.addressof(stamp)) == 0  # DTM_GETSYSTEMTIME
            assert (stamp[0], stamp[1], *stamp[3:7]) == (2028, 2, 29, 11, 22, 33)
        for child in network_fields:
            buf = ct.create_unicode_buffer(64)
            assert send(child, 0xD, len(buf), ct.addressof(buf)) and buf.value == "2001:db8::5"
        for child, expected in addresses:
            value = wt.DWORD()
            assert send(child, 0x466, 0, ct.addressof(value)) == 4  # IPM_GETADDRESS
            assert value.value == expected
        for child in calendars:
            value = (wt.WORD * 8)()
            assert send(child, 0x1001, 0, ct.addressof(value))  # MCM_GETCURSEL
            assert (value[0], value[1], value[3]) == (2028, 2, 29)
        for child, msg, param, expected in checks:
            if msg == 0x1032:  # LVM_GETSELECTEDCOUNT
                assert send(child, 0x102C, 1, 2) == 2
            if msg == 0x110A and param == 0:  # TVGN_ROOT
                assert send(child, 0x110A, 6, expected) == send(child, msg, 9, 0)  # TVGN_NEXTVISIBLE
            actual = send(child, msg, param, 0)
            assert actual == expected, (kinds, hex(msg), actual, expected)

    verify()
    print("control state", kinds, flush=True)
    return verify


def prepare_fields(children):
    """Populate only locally replayed edit fields and single-selection lists."""
    send = api.bind("SendMessageW", ct.c_ssize_t, api.P, api.U, wt.WPARAM, wt.LPARAM)
    edits, lists = {}, {}
    for child, cls, _ in children:
        flags = int(a.describe(child, 1)["style"], 16)
        if cls.lower() == "edit":
            text = f"test {len(edits) + 1}"
            assert u.SetWindowTextW(child, text)
            send(child, 0xB1, 1, 3)  # EM_SETSEL
            edits[child] = (text, flags & 0x800, send(child, 0xB8, 0, 0))
        elif cls.lower() == "listbox":
            assert not flags & (0x8 | 0x800 | 0x2000 | 0x4000)
            assert not flags & 0x30 or flags & 0x40  # Owner-drawn lists must store strings.
            for label in ("First", "Second"):
                buf = ct.create_unicode_buffer(label)
                assert send(child, 0x180, 0, ct.addressof(buf)) >= 0  # LB_ADDSTRING
            assert send(child, 0x186, 1, 0) == 1  # LB_SETCURSEL
            result = send(child, 0x19A, 1, 72)  # LB_SETITEMDATA only documents LB_ERR on failure.
            assert result != -1 and send(child, 0x199, 1, 0) == 72, result
            lists[child] = flags & 0x70
    assert edits or lists

    def verify():
        for child, (text, readonly, modified) in edits.items():
            buf = ct.create_unicode_buffer(len(text) + 2)
            send(child, 0xD, len(buf), ct.addressof(buf))
            assert buf.value == text and send(child, 0xB0, 0, 0) == 0x30001
            assert send(child, 0xB8, 0, 0) == modified
            assert int(a.describe(child, 1)["style"], 16) & 0x800 == readonly
        for child, mask in lists.items():
            assert send(child, 0x18B, 0, 0) == 2 and send(child, 0x188, 0, 0) == 1
            assert send(child, 0x199, 1, 0) == 72
            assert int(a.describe(child, 1)["style"], 16) & 0x70 == mask

    verify()
    print("edit fields", len(edits), "list styles", list(lists.values()), flush=True)
    return verify


def prepare_rich_edit(children):
    """Exercise independent text and selections in stock Rich Edit 4.1 controls."""
    send = api.bind("SendMessageW", ct.c_ssize_t, api.P, api.U, wt.WPARAM, wt.LPARAM)
    edits = [h for h, cls, _ in children if cls.lower() == "richedit50w"]
    assert edits, "expected Rich Edit controls"
    records = []
    for index, edit in enumerate(edits, 1):
        text = f"编辑区 {index} — original selection"
        assert u.SetWindowTextW(edit, text)
        selection = (wt.LONG * 2)(index, index + 3)
        send(edit, 0x437, 0, ct.addressof(selection))  # EM_EXSETSEL
        records.append((edit, text, tuple(selection), send(edit, 0xB8, 0, 0),
                        int(a.describe(edit, 1)["style"], 16) & 0x800))  # ES_READONLY

    def verify(reference=None, capture=False):
        selections = []
        for edit, text, expected, modified, readonly in records:
            selected = (wt.LONG * 2)()
            send(edit, 0x434, 0, ct.addressof(selected))  # EM_EXGETSEL
            selections.append(tuple(selected))
            value = ct.create_unicode_buffer(len(text) + 2)
            send(edit, 0xD, len(value), ct.addressof(value))
            assert value.value == text and send(edit, 0xB8, 0, 0) == modified
            assert int(a.describe(edit, 1)["style"], 16) & 0x800 == readonly

        if not capture:
            expected = reference if reference is not None else [record[2] for record in records]
            assert selections == expected, (selections, expected)
        return selections

    verify()
    print("Rich Edit text, selection, modify and read-only flags", len(edits), flush=True)
    return verify


def native_rich_reference(raw):
    # Compare against the dialog manager's own selection on activation.
    buf = ct.create_string_buffer(raw)
    h = u.CreateDialogIndirectParamW(k.GetModuleHandleW(None), buf, None, callback, 0)
    assert h and not snapshot(h)[0]
    try:
        verify = prepare_rich_edit(body(h))
        if "--initially-iconic" in sys.argv:
            u.ShowWindow(h, 7)
            assert u.IsIconic(h)
            u.ShowWindow(h, 9)
        else:
            u.ShowWindow(h, 4)
        u.UpdateWindow(h)
        first = verify(capture=True)
        verify = prepare_rich_edit(body(h))
        if "--exercise-maximize" in sys.argv:
            u.SendMessageW(h, 0x112, 0xF030, 0)  # SC_MAXIMIZE
            pump_messages()
            assert api.bind("IsZoomed", api.I, api.P)(h)
            u.SendMessageW(h, 0x112, 0xF120, 0)  # SC_RESTORE
            pump_messages()
        if "--exercise-minimize" in sys.argv:
            u.SendMessageW(h, 0x112, 0xF020, 0)  # SC_MINIMIZE
            pump_messages()
            assert u.IsIconic(h)
            u.ShowWindow(h, 9)
        pump_messages()
        final = verify(capture=True)
        print("Native selections after show and after state changes", first, final, flush=True)
        return first, final
    finally:
        u.DestroyWindow(h)
        paint.pop(h, None)
        original_menus.pop(h, None)


control_checks = {}
windows = {}
issues = []
owner_shell = None
try:
    if "--owner-shell" in sys.argv:
        assert "--owned" not in sys.argv
        create = api.bind("CreateWindowExW", api.P, api.U, api.W, api.W, api.U,
                          api.I, api.I, api.I, api.I, api.P, api.P, api.P, api.P)
        owner_shell = create(0, "Static", "", 0x80000000, 0, 0, 0, 0, None, None, k.GetModuleHandleW(None), None)
        assert owner_shell
    references = {}
    if "--exercise-rich" in sys.argv:
        assert "--stock-templates" in sys.argv and "--exercise-controls" not in sys.argv
        references = {digest: native_rich_reference(raw) for digest, raw in raws.items()}
    session.start()
    for digest, raw in raws.items():
        initially_iconic = "--initially-iconic" in sys.argv
        if initially_iconic:
            data = bytearray(raw)
            offset = 15 if raw.startswith(b"\x01\x00\xff\xff") else 3
            data[offset] = (data[offset] & ~0x10) | 0x20  # WS_MINIMIZE, hidden until ShowWindow
            raw = bytes(data)
        buf = ct.create_string_buffer(raw)
        module = k.GetModuleHandleW(None)
        extended = raw[:4] == b"\x01\x00\xff\xff"
        if struct.unpack_from("<H", raw, 26 if extended else 18)[0]:
            source = templates[digest]
            if source not in modules:
                modules[source] = k.LoadLibraryExW(str(Path(os.environ["WINDIR"]) / source), None, 0x22)
            module = modules[source]
            assert module
        owner = next(iter(windows), None) if "--owned" in sys.argv else owner_shell
        h = u.CreateDialogIndirectParamW(module, buf, owner, callback, 0)
        if h and owner:
            assert a.u.GetWindow(h, 4) == owner
            print(digest[:7], "owned by", "shell" if owner_shell else windows[owner][:7], flush=True)
        if not h:
            print("create failed", digest[:7], k.GetLastError(), flush=True)
            issues.append(digest[:7])
            continue
        windows[h] = digest
        before = body(h)
        if color:
            color.attach(before)
            control_checks[h] = color.verify
        if "--exercise-rich" in sys.argv:
            initial_rich = prepare_rich_edit(before)
        if initially_iconic:
            u.ShowWindow(h, 7)
            assert u.IsIconic(h)
            print(digest[:7], "minimized", snapshot(h)[:2], flush=True)
            u.ShowWindow(h, 9)
            assert not u.IsIconic(h)
        else:
            u.ShowWindow(h, 4)
        u.UpdateWindow(h)
        state = snapshot(h)
        if digest in references:
            first, final = references[digest]
            initial_rich(first)
            rich_verify = prepare_rich_edit(before)
            control_checks[h] = lambda check=rich_verify, expected=final: check(expected)
        if any(flag in sys.argv for flag in ("--exercise-controls", "--exercise-fields", "--exercise-mixed")):
            check_fields = "--exercise-fields" in sys.argv
            if check_fields or "--exercise-mixed" in sys.argv:
                assert "--stock-templates" in sys.argv
            verify = control_checks[h] = prepare_fields(before) if check_fields else prepare_controls(before)
            select_key(h, 0xEFA0, lambda: u.SendMessageW(h, 0x31A, 0, 0))
            assert h not in veto and snapshot(h) == state
            verify()
        if "--exercise-rebuild" in sys.argv:
            assert "--stock-templates" in sys.argv and "--exercise-controls" in sys.argv
            exercise_rebuild(h, state, before)
            control_checks[h]()
        if "--switch-filters" in sys.argv and any(cls.lower() == "systabcontrol32" for _, cls, _ in before):
            controls = [(c, a.u.IsWindowVisible(c)) for c, cls, _ in before
                        if cls.lower() in ("edit", "combobox", "listbox")]
            assert controls and any(visible for _, visible in controls) and any(not shown for _, shown in controls)
            menu = a.u.GetMenu(h)
            for inverse in (True, False):
                for c, shown in controls:
                    u.ShowWindow(c, 8 if bool(shown) != inverse else 0)
                u.SendMessageW(h, 0x31A, 0, 0)
                u.UpdateWindow(h)
                assert menu and a.u.GetMenu(h) == menu and snapshot(h) == state
                assert all(bool(a.u.IsWindowVisible(c)) == (bool(shown) != inverse) for c, shown in controls)
            print("filter switch and return", len(controls), flush=True)
        u.SendMessageW(h, 0x31A, 0, 0)
        u.SetWindowTextW(h, "Changed")
        u.UpdateWindow(h)
        style = struct.unpack_from("<I", raw, 12 if extended else 0)[0]
        ids = [0xEFA0]
        if style & 0x20000:
            ids.append(0xEFA1)
        if style & 0x10000:
            ids.append(0xEFA2)
        if "--three-slots" in sys.argv:
            assert "--stock-templates" in sys.argv
            ids = [0xEFA0, 0xEFA1, 0xEFA2]
            menu_state = api.bind("GetMenuState", api.U, api.P, api.U, api.U)
            disabled = []
            for command, permission in [(0xEFA1, 0x20000), (0xEFA2, 0x10000)]:
                flags = menu_state(a.u.GetMenu(h), command, 0)
                assert flags != 0xFFFFFFFF and bool(flags & 3) == (not bool(style & permission)), (digest, command, flags)
                disabled.append(bool(flags & 3))
            print(digest[:7], "disabled", disabled, flush=True)
        ids.append(0xEFA3)
        ex = struct.unpack_from("<I", raw, 8 if extended else 4)[0]
        if style & 0x2000 or ex & 0x400:  # DS_CONTEXTHELP or WS_EX_CONTEXTHELP
            ids.append(0xEFA4)
            if "--check-help" in sys.argv:
                help_windows.add(h)
                if "--exercise-fields" in sys.argv or "--exercise-mixed" in sys.argv:
                    select_key(h, 0xEFA4, lambda: u.SendMessageW(h, 0x31A, 0, 0))
                    assert not helped and not veto and snapshot(h) == state
                    control_checks[h]()
        if digest in references:
            rich_verify()  # Refresh alone must preserve the user's selection.
        if "--check-hit" in sys.argv and state[0] == 301:
            # Verification only. Placement is entirely owned by USER32.
            cell = wt.RECT()
            assert sheet.menu_rect(h, a.u.GetMenu(h), state[3].index(0xEFA0), ct.byref(cell))
            point = ((cell.left + cell.right) // 2 & 65535) | (((cell.top + cell.bottom) // 2 & 65535) << 16)
            hit = u.SendMessageW(h, 0x84, 0, point)
            print(digest[:7], "hit", hit, flush=True)
            assert hit == 5  # HTMENU
        if "--exercise-maximize" in sys.argv and style & 0x10000 and state[0] == 301:
            exercise_maximize(h, state)
            print(digest[:7], "stale action cancelled, maximize/refresh/restore passed", flush=True)
        if "--exercise-minimize" in sys.argv and style & 0x20000 and state[0] == 301:
            exercise_minimize(h, state)
            print(digest[:7], "stale action cancelled, minimize/restore and caption refresh passed", flush=True)
        if ex & 0x00400000:  # WS_EX_LAYOUTRTL reverses the caption strip
            ids.reverse()
        ids.extend([0xFFFFFFFF] * len(original_menus[h]))
        ok = (
            business(h) == original_menus[h] and
            state == [301, 1, 0x800000, ids, 0]
            and paint.get(h) == 301
            and snapshot(h) == state
            and before == body(h)
        )
        if h in control_checks:
            control_checks[h]()
        if not ok:
            issues.append(digest[:7])
            print("miss", a.describe(h)["style"], a.describe(h)["ex"], flush=True)
        print(digest[:7], state, "paint", paint.get(h), "children", len(before), "ok", ok, flush=True)
    if help_windows:
        for h in help_windows:
            if not a.u.GetMenu(h):
                continue
            for m, w, l in [(0x211, 0, 0), (0x11F, 0x8000EFA4, a.u.GetMenu(h)),
                            (0x11F, 0xFFFF0000, 0), (0x212, 0, 0), (0x111, 0xEFA4, 0)]:
                u.SendMessageW(h, m, w, l)
        msg = wt.MSG()
        while u.PeekMessageW(ct.byref(msg), None, 0, 0, 1):
            u.TranslateMessage(ct.byref(msg))
            u.DispatchMessageW(ct.byref(msg))
        for h in help_windows & control_checks.keys():
            control_checks[h]()
        print("help", len(helped), "expected", len(help_windows), flush=True)
        if len(helped) != len(help_windows) or set(helped) != help_windows or veto:
            issues.append("context help")
    for h in windows:
        if a.u.GetMenu(h):
            if "--exercise-rebuild" in sys.argv:
                meter = next((c for c, cls, _ in body(h) if cls.lower() == "msctls_progress32"), None)
                if meter:
                    def update_meter():
                        assert u.SendMessageW(meter, 0x402, 38, 0) == 37
                        assert u.SendMessageW(meter, 0x402, 37, 0) == 38
                    select_key(h, 0xEFA0, update_meter)
                    assert veto.count(h) == 1, "a progress update swallowed a valid close"
                    print("progress updated, fresh close delivered once", flush=True)
                    continue
            for m, w, l in [
                (0x211, 0, 0),
                (0x11F, 0x8000EFA0, a.u.GetMenu(h)),
                (0x11F, 0xFFFF0000, 0),
                (0x212, 0, 0),
                (0x111, 0xEFA0, 0),
            ]:
                u.SendMessageW(h, m, w, l)
    msg = wt.MSG()
    while u.PeekMessageW(ct.byref(msg), None, 0, 0, 1):
        u.TranslateMessage(ct.byref(msg))
        u.DispatchMessageW(ct.byref(msg))
    print("veto", len(veto), flush=True)
    # Service synchronous teardown messages on the owning thread.
    api.post(session.controller, session.message, 9, None)
    deadline = time.monotonic() + 6
    while session.process.poll() is None and time.monotonic() < deadline:
        u.MsgWaitForMultipleObjects(0, None, False, 30, 0x4FF)
        while u.PeekMessageW(ct.byref(msg), None, 0, 0, 1):
            u.TranslateMessage(ct.byref(msg))
            u.DispatchMessageW(ct.byref(msg))
    assert session.process.poll() == 0
    restored = sum(snapshot(h)[0] == 0 and snapshot(h)[2:4] == [0xC00000, [0xFFFFFFFF] * len(original_menus[h])] and business(h) == original_menus[h] for h in windows)
    if owner_shell:
        assert all(a.u.GetWindow(h, 4) == owner_shell for h in windows)
    for verify in control_checks.values():
        verify()
    print("restored", restored, "issues", issues, flush=True)
    assert not issues and len(veto) == len(windows) == len(set(veto)) == restored
finally:
    for h in windows:
        u.DestroyWindow(h)
    if owner_shell:
        u.DestroyWindow(owner_shell)
    for module in modules.values():
        k.FreeLibrary(module)
    session.stop()
    if color is not None:
        color.close()
