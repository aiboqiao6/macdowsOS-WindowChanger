"""Read-only page changes in the system certificate or color management sheet."""
import ctypes as ct
from ctypes import wintypes as wt
import importlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup

P, I, U, W = api.P, api.I, api.U, api.W
bind, check = api.bind, api.check
visible = bind("IsWindowVisible", I, P)
menu_id = bind("GetMenuItemID", U, P, I)
menu_rect = bind("GetMenuItemRect", I, P, P, U, ct.POINTER(wt.RECT))
to_screen = bind("ClientToScreen", I, P, ct.POINTER(wt.POINT))


def wizard(session, child, root, tabs, send, find_visible, inspect, press):
    """Use only a public .cer. Never enter a filename, save or finish."""
    enabled = bind("IsWindowEnabled", I, P)
    owner = bind("GetWindow", P, P, U)

    def click(button):
        api.validate(button, child.pid)
        check(enabled(button) and visible(button) and api.post(button, 0xf5, 0, 0), "button unavailable")
        time.sleep(.43)

    def action(page, labels):
        h = None
        while h := api.find(page, h, "Button", None):
            if not visible(h) or not enabled(h) or api.style(h,-16) & 15 not in (0, 1):
                continue
            label = ct.create_unicode_buffer(128)
            api.validate(h, child.pid)
            check(api.send(h, 0xd, len(label), ct.addressof(label), 2, 2000, ct.byref(P())), "button label")
            name = label.value.replace("&", "").replace("…", "").strip(". ").split("(")[0].strip()
            if name in labels:
                return h
        raise RuntimeError("missing button " + labels[0])

    def dialog(parent, role):
        h = None
        while h := api.find(None, h, role, None):
            pid = U()
            if api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h) and owner(h, 4) == parent:
                check(not enabled(parent) and enabled(h), "modal owner not suspended")
                return h
        raise RuntimeError("missing owned " + role)

    def content(guide, name):
        body = find_visible(guide, "DirectUIHWND")
        page, sink = None, None
        buttons = []
        while sink := api.find(body, sink, "CtrlNotifySink", None):
            h = api.find(sink, None, "#32770", None)
            if h and visible(h):
                check(not page, "two active pages")
                page = h
            button = api.find(sink, None, "Button", None)
            if button and visible(button) and enabled(button):
                buttons.append(sink)
        session.record("content", name=name, page=page, actions=len(buttons))
        check(page, "no active wizard page")
        return page, buttons

    def next_page(guide, sinks):
        for sink in sinks:
            button = api.find(sink, None, "Button", None)
            label = ct.create_unicode_buffer(96)
            api.validate(button, child.pid)
            check(api.send(button,0xd,len(label),ct.addressof(label),2,2000,ct.byref(P())), "wizard label")
            if label.value.replace("&","").strip(" >").split("(")[0].strip() in ("下一步", "Next"):
                click(button)
                return
        raise RuntimeError("no Next action")

    def title(stage, h, active=True):
        api.validate(h, child.pid)
        bar = api.menu(h)
        ids = [menu_id(bar, i) for i in range(api.count(bar))]
        adapter = session.prop(h, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(h, "Macdows.WindowStyler.AttachTiming.v1")
        delta = None
        if bar:
            edge, cell = wt.POINT(), wt.RECT()
            check(to_screen(h, ct.byref(edge)) and menu_rect(h, bar, 0, ct.byref(cell)), "menu edge")
            delta = cell.left - edge.x
        style = api.style(h, -16)
        session.record(stage, hwnd=h, owner=owner(h, 4), menu=bar, ids=ids, enabled=bool(enabled(h)),
                       adapter=adapter, timing=timing, style=hex(style), leftOffset=delta)
        if active:
            check(adapter == 301 and timing == 1 and ids == [0xefa0, 0xefa3] and delta == 0 and
                  style & 0xc00000 == 0x800000, "bad system caption")
        else:
            check(not adapter and not bar and style & 0xc00000 == 0xc00000, "missing original caption")
        return bar

    def red(h):
        bar = api.menu(h)
        for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                          (0x212, 0, 0), (0x111, 0xefa0, 0)]:
            check(api.post(h, msg, w, l), "queue close")
        time.sleep(.4)

    send(tabs, 0x1330, 1)
    details = inspect(1, "details")
    launch = action(details, ("复制到文件", "Copy to File"))
    click(launch)
    guide = dialog(root, "NativeHWNDHost")
    bar = title("welcome", guide)
    first, buttons = content(guide, "welcome")
    if press:
        for name in ("advance", "back"):
            for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar)]:
                check(api.post(guide, msg, w, l), "start close selection")
            if name == "advance":
                next_page(guide, buttons)
            else:
                check(api.post(guide, 0x471, 0, 0), "wizard back")
                time.sleep(.32)
            page, buttons = content(guide, name)
            check((page == first) == (name == "back"), "page unchanged")
            for msg, w, l in [(0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                              (0x212, 0, 0), (0x111, 0xefa0, 0)]:
                check(api.post(guide, msg, w, l), "release stale selection")
            time.sleep(.35)
            session.record("after-release", direction=name, wizard=bool(visible(guide)),
                           samePage=bool(visible(page)), ownerEnabled=bool(enabled(root)))
            check(visible(guide) and visible(page) and not enabled(root) and title(name, guide) == bar,
                  "stale close crossed page navigation")
    else:
        pages = [first]
        for name in ("format", "filename"):
            next_page(guide, buttons)
            page, buttons = content(guide, name)
            check(page not in pages and title(name, guide) == bar, "wizard did not advance")
            pages.append(page)
        browse = action(page, ("浏览", "Browse"))
        click(browse)
        picker = dialog(guide, "#32770")
        saved = title("save-dialog", picker)
        send(picker, 0x31a)
        check(not enabled(root) and title("save-theme", picker) == saved, "nested theme")
        red(picker)
        check(not visible(picker) and enabled(guide) and not enabled(root) and visible(page) and
              title("return-to-file", guide) == bar, "lost file page")
        check(api.post(guide, 0x471, 0, 0), "PSM_PRESSBUTTON back")
        time.sleep(.32)
        check(visible(pages[1]) and title("back-to-format", guide) == bar, "back navigation")
    send(guide, 0x31a)
    red(guide)
    check(enabled(root) and not visible(guide) and inspect(1, "return-to-details") == details,
          "lost certificate details")
    session.stop()
    title("restored", root, False)
    check(api.post(root, 0x10, None, None) and child.wait(timeout=6) == 0, "viewer exit")
    session.record("cancelled", completed=False, viewerExited=True)


def exercise(session, child, *, system_close=False, mode=None):
    def send(window, message, index=0, data=0):
        api.validate(window, child.pid)
        value = P()
        check(api.send(window, message, index, data, 2, 2500, ct.byref(value)), "message timeout")
        return value.value or 0

    def find_visible(parent, name):
        hwnd = None
        while True:
            hwnd = api.find(parent, hwnd, name, None)
            check(hwnd, "missing " + name)
            pid = U()
            if api.owner(hwnd, ct.byref(pid)) and pid.value == child.pid and visible(hwnd):
                return hwnd

    check(bind("WaitForInputIdle", U, P, U)(int(child._handle), 6000) == 0, "startup")
    time.sleep(.65)
    root = find_visible(None, "#32770")
    tabs = find_visible(root, "SysTabControl32")
    count = send(tabs, 0x1304)
    first = send(tabs, 0x130b)
    check(2 <= count <= 8 and first < count, "unexpected property sheet")
    bar = api.menu(root)
    check(session.prop(root, "Macdows.WindowStyler.Adapter.v1") == 301 and
          session.prop(root, "Macdows.WindowStyler.AttachTiming.v1") == 1, "title unavailable")

    def inspect(index, stage):
        page = find_visible(root, "#32770")
        check(send(tabs, 0x130b) == index and api.menu(root) == bar and
              api.style(root, -16) & 0xc00000 == 0x800000 and api.count(bar) == 2 and
              [menu_id(bar, i) for i in range(2)] == [0xefa0, 0xefa3], "command or page changed")
        edge, cell = wt.POINT(), wt.RECT()
        check(to_screen(root, ct.byref(edge)) and menu_rect(root, bar, 0, ct.byref(cell))
              and cell.left == edge.x and cell.right > cell.left, "close is not leftmost")
        session.record(stage, index=index, page=page, style=hex(api.style(page, -16) & 0xffffffff),
                       menu=bar, leftOffset=cell.left-edge.x)
        return page

    if mode in ("--wizard", "--wizard-press"):
        return wizard(session, child, root, tabs, send, find_visible, inspect, mode == "--wizard-press")
    initial = inspect(first, "initial")
    if mode == "--sheet-press":
        def begin():
            send(root, 0x211)
            send(root, 0x11f, 0x8000efa0, bar)

        def release():
            # Queue exit and command together as USER32 does. A synchronous
            # cross-process exit can expire the selection before we post.
            for msg, w, data in [(0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                                 (0x212, 0, 0), (0x111, 0xefa0, 0)]:
                check(api.post(root, msg, w, data), "release close")

        target = (first + 1) % count
        for index in (target, first):
            begin()
            if index == first:
                check(send(root, 0x465, index), "PSM_SETCURSEL failed")
            else:
                send(tabs, 0x1330, index)  # TCM_SETCURFOCUS
            page = inspect(index, "switched")
            check((initial == page) == (index == first), "unexpected page")
            release()
            time.sleep(.25)
            session.record("stale-close", index=index, visible=bool(visible(root)), pageVisible=bool(visible(page)))
            check(visible(root) and visible(page) and inspect(index, "retained") == page,
                  "stale close crossed property pages")
        begin()
        release()
        result = child.wait(timeout=7)
        session.record("fresh-close", result=result)
        check(result == 0, "fresh close failed")
        return
    for offset in range(1, count + 1):
        index = (first + offset) % count
        send(tabs, 0x1330, index)  # TCM_SETCURFOCUS with normal sheet notifications
        page = inspect(index, "selected")
        check((page == initial) == (index == first), "page did not switch")
        send(root, 0x31a)  # WM_THEMECHANGED
        check(inspect(index, "theme") == page, "theme changed the active page")
    session.stop()
    check(not api.menu(root) and api.style(root, -16) & 0xc00000 == 0xc00000 and
          not session.prop(root, "Macdows.WindowStyler.Owner.v1") and
          send(tabs, 0x130b) == first and visible(initial), "sheet not restored")
    session.record("restored", tabs=count, selected=first)
    if system_close:
        check(api.post(root, 0x112, 0xf060, None), "system close")  # WM_SYSCOMMAND, SC_CLOSE
    else:
        check(api.post(root, 0x10, None, None), "viewer close")
    try:
        result = child.wait(timeout=7)
    except subprocess.TimeoutExpired:
        session.record("exit-timeout", visible=visible(root), alive=bool(api.owner(root, None)))
        raise
    session.record("exit", result=result)
    check(result == 0, "viewer exit")


def main(binary, dest, sample=None, *, mode=None):
    if mode and (sample is not None or mode != "--sheet-press"):
        from hashlib import sha256
        check(sample is not None and sha256(sample.read_bytes()).hexdigest() ==
              "ce08760345bd5a18aa9091e6f083522ad593bd42f587699e025afd55be589334", "public fixture required")
    buf = ct.create_unicode_buffer(160)
    desktop = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
          and buf.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    bind("SetProcessDpiAwarenessContext", I, P)(-4)
    session = Startup(api, dest, binary)
    use_wow64 = ct.sizeof(P) == 8 and "StyleHook=MacdowsStyleHook32-" in (
        binary / "adapters.ini").read_text(encoding="utf-8-sig")
    system = Path(os.environ["WINDIR"]) / ("SysWOW64" if use_wow64 else "System32")
    with tempfile.TemporaryDirectory() as tmp:
        if sample is None:
            command = [system / "colorcpl.exe"]
        else:
            path = Path(tmp) / "public.cer"
            check(" " not in str(path), "viewer requires an unquoted path")
            path.write_bytes(sample.read_bytes())
            command = [system / "rundll32.exe", "cryptext.dll,CryptExtOpenCER", path]
        try:
            session.start()
            child = subprocess.Popen(command, cwd=system)
            try:
                if use_wow64:
                    wow = wt.BOOL()
                    check(bind("IsWow64Process", I, P, ct.POINTER(wt.BOOL), dll=api.kernel)(
                        int(child._handle), ct.byref(wow)) and wow.value, "expected 32-bit viewer")
                    session.record("wow64", image=command[0].name)
                exercise(session, child, system_close=sample is None, mode=mode)
            finally:
                if child.poll() is None:
                    child.terminate()
                    child.wait(timeout=4)
        finally:
            session.stop()


if __name__ == "__main__":
    mode = sys.argv[-1] if sys.argv[-1] in ("--wizard", "--wizard-press", "--sheet-press") else None
    paths = sys.argv[1:-1] if mode else sys.argv[1:]
    main(*(Path(arg).resolve(strict=True) for arg in paths), mode=mode)
