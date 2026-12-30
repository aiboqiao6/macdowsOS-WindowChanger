"""Check the XUI frame in a new library, optionally with a powered-off, diskless sample."""
import ctypes as ct
from hashlib import sha256
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U = api.P, api.I, api.U
get_class = api.bind("GetClassNameW", I, P, api.W, I)


def capture_view(hwnd, path):
    # The client belongs to this test process on the isolated desktop.
    from PIL import Image
    gdi = ct.WinDLL("gdi32")
    bounds = (I*4)()
    check(api.bind("GetClientRect", I, P, P)(hwnd, bounds), "client")
    w,h = bounds[2:]
    check(0 < w <= 5000 and 0 < h <= 3200, "unexpected view dimensions")
    dc = api.bind("CreateCompatibleDC", P, P, dll=gdi)(None)
    info = (U*10)(40,w,-h,0x200001)
    pixels = P()
    bmp = api.bind("CreateDIBSection", P, P, P, U, P, P, U, dll=gdi)(dc,info,0,ct.byref(pixels),None,0)
    check(dc and bmp and pixels.value, "capture surface")
    select = api.bind("SelectObject", P, P, P, dll=gdi)
    previous = select(dc,bmp)
    try:
        check(api.bind("PrintWindow", I, P, P, U)(hwnd,dc,3), "print view")
        im = Image.frombytes("RGB",(w,h),ct.string_at(pixels,w*h*4),"raw","BGRX")
        im.save(path)
    finally:
        select(dc,previous)
        api.bind("DeleteObject", I, P, dll=gdi)(bmp)
        api.bind("DeleteDC", I, P, dll=gdi)(dc)


def exercise(session, child, mode, offline=False):
    token = P()
    security = ct.WinDLL("advapi32", use_last_error=True)
    check(api.bind("OpenProcessToken", I, P, U, P, dll=security)(int(child._handle), 8, ct.byref(token)), "query sample token")
    try:
        elevated, needed = U(), U()
        check(api.bind("GetTokenInformation", I, P, I, P, U, P, dll=security)(
            token, 20, ct.byref(elevated), ct.sizeof(elevated), ct.byref(needed)), "query sample elevation")
        session.record("sample", elevated=bool(elevated.value), pid=child.pid)
    finally:
        api.bind("CloseHandle", I, P, dll=api.kernel)(token)

    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, child.pid)
        result = P()
        check(api.send(hwnd, msg, w, l, 2, 2500, ct.byref(result)), "message timed out")
        return result.value or 0

    def windows(parent=None):
        h = None
        while h := api.find(parent, h, None, None):
            pid = U()
            if api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h):
                name = ct.create_unicode_buffer(128)
                get_class(h, name, len(name))
                yield h, name.value
                if parent:
                    yield from windows(h)

    def one(parent, cls):
        found = [h for h, name in windows(parent) if name == cls]
        check(len(found) == 1, "missing unique visible " + cls)
        return found[0]

    def title(stage, restored=False):
        api.validate(frame, child.pid)
        menu = api.menu(frame)
        adapter = session.prop(frame, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(frame, "Macdows.WindowStyler.AttachTiming.v1")
        ids = [sheet.menu_id(menu, i) for i in range(api.count(menu))] if menu else []
        style = api.style(frame, -16)
        session.record(stage, bar=menu, adapter=adapter, timing=timing, ids=ids, style=hex(style))
        if restored:
            check(not adapter and not menu and style & 0xc00000 == 0xc00000, "frame not restored")
        else:
            check(adapter == 301 and timing == 1 and ids == list(range(0xefa0, 0xefa4))
                  and style & 0xc00000 == 0x800000, "native frame not attached")
        return menu

    deadline = time.monotonic() + 12
    while not any(name == "VMUIFrame" for h, name in windows()):
        check(child.poll() is None and time.monotonic() < deadline, "isolated app startup")
        time.sleep(.2)
    time.sleep(1)
    frame = one(None, "VMUIFrame")
    bar = title("home")
    tree = one(frame, "ATL:SysTreeView32")
    count = send(tree, 0x1105)
    session.record("library", count=count)
    root = send(tree, 0x110a)
    check(root and count in (1, 2), "unexpected library")
    if not offline:
        check(send(tree, 0x110b, 9, root) and send(tree, 0x110a, 9) == root, "select root")
    if offline:
        time.sleep(1.7)
        tabs = [h for h, name in windows(frame) if name == "CNoFlickerButton"]
        check(send(tree, 0x1105) == 2 and len(tabs) == 1 and
              (session.root / "profile/WindowLayout.vmxf").is_file(), "offline configuration not loaded")
        toolbar = one(frame, "wui.unibar.Toolbar")
        # Only this test driver reads the original View item's MSAA bounds.
        csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        helper = session.root / "OriginalMenu.exe"
        subprocess.run([csc, "/nologo", "/reference:Accessibility.dll", "/out:" + str(helper),
                        Path(__file__).with_name("OriginalMenu.cs")], check=True)

        def toggle(tools, stage):
            api.validate(tools, child.pid)
            subprocess.run([helper, str(tools), str(child.pid)], timeout=4, check=True)
            time.sleep(.55)
            popup = one(None, "#32768")
            menu = send(popup, 0x1e1)
            choices = []
            for index in range(api.count(menu)):
                buf = ct.create_unicode_buffer(160)
                api.bind("GetMenuStringW", I, P, U, api.W, I, U)(menu, index, buf, len(buf), 0x400)
                if "(&F)" in buf.value:
                    state = api.bind("GetMenuState", U, P, U, U)(menu, index, 0x400)
                    choices.append((sheet.menu_id(menu, index), buf.value, state))
            session.record(stage, toolbar=tools, choices=choices)
            check(len(choices) == 1 and choices[0][1].startswith("全屏(&F)") and not choices[0][2] & 3
                  and bool(choices[0][2] & 8) == (stage == "leave"),
                  "original full-screen command unavailable")
            check(api.post(popup, 0x102, ord("f"), 1), "full screen")
            time.sleep(1.3)
            check(not visible(popup), "View menu still open")
            return choices[0][0]

        def geometry(stage):
            # Inspect the result only. USER32 owns placement and lamp layout.
            bounds = (I * 4)()
            info = (I * 10)()
            info[0] = ct.sizeof(info)
            monitor = api.bind("MonitorFromWindow", P, P, U)(frame, 2)
            check(api.bind("GetWindowRect", I, P, P)(frame, bounds) and monitor and
                  api.bind("GetMonitorInfoW", I, P, P)(monitor, info), "window or monitor missing")
            zoomed = bool(api.bind("IsZoomed", I, P)(frame))
            client, start = (I * 4)(), (I * 2)()
            check(api.bind("GetClientRect", I, P, P)(frame, client)
                  and api.bind("ClientToScreen", I, P, P)(frame, start), "client area unavailable")
            area = [start[0], start[1], start[0] + client[2], start[1] + client[3]]
            offset, originals = None, []
            if stage != "full-frame":
                red = sheet.wt.RECT()
                diag = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowStyler.Diagnostics.v1")
                originals = [send(frame, diag, i) for i in (12, 15)]
                check(sheet.menu_rect(frame, api.menu(frame), 0, ct.byref(red)) and red.right > red.left,
                      "red button unavailable")
                offset = red.left - start[0]
            session.record(stage, zoomed=zoomed, bounds=list(bounds), work=info[5:9], screen=info[1:5],
                           client=area, redOffset=offset, originals=originals)
            if offset is not None:
                check(abs(offset) <= 2 and originals == [0, 0], "title lost left edge or exposed original controls")
            return zoomed, (list(bounds), area)

        def green():
            menu = api.menu(frame)
            check(menu and sheet.menu_id(menu, 2) == 0xefa2, "missing green")
            send(frame, 0x211)
            send(frame, 0x11f, 0x80efa2, menu)
            send(frame, 0x11f, 0xffff)
            check(api.post(frame, 0x212, 0, 0) and api.post(frame, 0x111, 0xefa2, 0), "deliver green")
            time.sleep(.4)

        if mode == "--offline-maximized":
            initially_zoomed, original = geometry("before-zoom")
            check(not initially_zoomed, "unexpected initial zoom")
            green()
            title("zoomed-title")
            zoomed, maximized = geometry("before-full")
            check(zoomed and maximized != original, "maximize before full screen")
        command = toggle(toolbar, "enter")
        full = one(frame, "vmware.fullScreenToolbar")
        tools = one(full, "wui.unibar.Toolbar")
        forms = [h for h, n in windows(full) if n == "xui::TForm"]
        def fullscreen(stage):
            style = api.style(frame, -16)
            menu = api.menu(frame)
            session.record(stage, style=hex(style), menu=menu, forms=forms, originalToolbar=toolbar)
            check(visible(full) and visible(tools) and forms and not menu and not style & 0xcf0000,
                  "duplicate system frame in full screen")
        fullscreen("full")
        def lamps(stage):
            row = one(full, "wui.unibar.Bar")
            getrect = api.bind("GetWindowRect", I, P, P)
            def bounds(h):
                r = (I * 4)()
                check(getrect(h,r), "caption bounds")
                return list(r)
            nodes = [(n, bounds(h)) for h,n in windows(row)]
            session.record(stage, nodes=nodes)
            strip = one(row, "ToolbarWindow32")
            host = api.bind("GetParent",P,P)(strip)
            check(host in forms and send(strip,0x418)==3, "three controls in native form")
            capture_view(row,session.root/(stage+".png"))
            check(bounds(strip)[0] == min(r[0] for _,r in nodes if r[2]>r[0]),"leading caption")
            return host, strip
        host, strip = lamps("lights")
        if mode == "--offline-lights":
            send(frame,0x31a)
            check(lamps("refreshed") == (host, strip), "theme recreated controls")
            def click(i):
                # Deliver the same WM_COMMAND notification as the toolbar.
                check(api.post(host, 0x111, 0xefa0 + i, strip), "caption command")
                time.sleep(.6)
            click(1)
            check(api.bind("IsIconic",I,P)(frame),"minimize")
            api.bind("ShowWindowAsync",I,P,I)(frame,9)
            time.sleep(.8)
            fullscreen("resumed")
            host, strip = lamps("after-yellow")
            click(2)
            title("normal")
            check(not api.bind("IsWindow", I,P)(strip) and send(tree,0x1105)==2,"restore workspace")
            toggle(toolbar,"enter")
            host, strip = lamps("reenter")
            click(0)
            session.record("red",exit=child.wait(timeout=6))
            check(child.returncode==0,"exit")
            return

        if mode == "--offline-maximized":
            geometry("full-frame")
        if mode == "--offline-detach":
            session.stop()
            check(not session.prop(frame, "Macdows.WindowStyler.Owner.v1") and
                  not session.prop(frame, "Macdows.WindowStyler.Adapter.v1"), "owner retained in full screen")
            fullscreen("full-withdrawn")
            check(not api.bind("IsWindow", I, P)(strip), "toolbar retained after detach")
        else:
            send(frame, 0x31a)
            fullscreen("full-theme")
        check(toggle(tools, "leave") == command, "full-screen command changed")
        live = list(windows(frame))
        current = [h for h, name in live if name == "CNoFlickerButton"]
        session.record("workspace", style=hex(api.style(frame, -16)), menu=api.menu(frame),
                       toolbarInFullContainer=bool(api.bind("IsChild", I, P, P)(full, toolbar)),
                       fullVisible=bool(visible(full)), tabs=current, previousTabs=tabs,
                       nodes=[n for h,n in live], treeCount=send(tree, 0x1105))
        # The host retains its full-screen container. Verify the frame and
        # real workspace rather than inferring the mode from that HWND.
        check(one(frame, "wui.unibar.Toolbar") == toolbar and api.style(frame, -16) & 0xf0000 == 0xf0000 and
              send(tree, 0x1105) == 2 and current == tabs and any(n == "VMware.StatusBar" for _, n in live),
              "offline workspace not restored")
        if mode != "--offline-detach":
            title("returned")
            if mode == "--offline-maximized":
                check(geometry("after-full") == (True, maximized), "maximized placement lost")
                green()
                title("normal-title")
                check(geometry("after-restore") == (False, original), "normal placement lost")
                check(one(frame, "wui.unibar.Toolbar") == toolbar and send(tree, 0x1105) == 2, "workspace changed")
            session.stop()
        title("restored", True)
        check(api.post(frame, 0x10, 0, 0) and child.wait(timeout=6) == 0, "exit")
        session.record("exit", code=child.returncode)
        return
    check(count == 1, "new empty profile required")
    if mode == "--preferences":
        thread = api.validate(frame, child.pid)
        current = api.bind("GetCurrentThreadId", U, dll=api.kernel)()
        attach = api.bind("AttachThreadInput", I, U, U, I)
        enabled = api.bind("IsWindowEnabled", I, P)
        saved = (ct.c_ubyte * 256)()
        set_keys = api.bind("SetKeyboardState", I, P)
        check(attach(current, thread, True), "attach private input")
        try:
            check(api.bind("GetKeyboardState", I, P)(saved), "read keyboard")
            state = type(saved)(*saved)
            state[17] = state[162] = 128
            try:
                check(set_keys(state) and api.post(frame, 256, 80, 0x190001) and
                      api.post(frame, 257, 80, 0xc0190001), "Ctrl+P")
                time.sleep(.3)
            finally:
                set_keys(saved)
        finally:
            attach(current, thread, False)
        time.sleep(.7)
        dialog = one(None, "#32770")
        check(api.bind("GetWindow", P, P, U)(dialog, 4) == frame and not enabled(frame), "preferences owner")
        categories = one(dialog, "SysListView32")
        menu = api.menu(dialog)
        check(menu and [sheet.menu_id(menu, i) for i in range(api.count(menu))] == [0xefa0, 0xefa3],
              "preferences lamps")

        parent = api.bind("GetParent", P, P)

        def page(stage):
            active = one(dialog, "#32770")
            selected = send(categories, 0x100c, -1, 2)
            edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
            check(sheet.to_screen(dialog, ct.byref(edge)) and
                  sheet.menu_rect(dialog, menu, 0, ct.byref(cell)), "red position")
            delta = cell.left - edge.x
            timing = session.prop(dialog, "Macdows.WindowStyler.AttachTiming.v1")
            session.record(stage, page=active, index=selected, style=hex(api.style(active, -16)),
                           listStyle=hex(api.style(categories, -16)), leftOffset=delta, timing=timing,
                           body=[name for h, name in windows(dialog) if parent(h) == dialog])
            check(api.menu(dialog) == menu and delta == 0 and timing == 1 and
                  session.prop(dialog, "Macdows.WindowStyler.Adapter.v1") == 301 and
                  api.style(dialog, -16) & 0xc00000 == 0x800000, "dialog title")
            return active, selected

        def begin():
            send(dialog, 0x211)
            send(dialog, 0x11f, 0x8000efa0, menu)

        def release():
            send(dialog, 0x11f, 0x8000efa0, menu)
            send(dialog, 0x11f, 0xffff0000)
            check(api.post(dialog, 0x212, 0, 0) and api.post(dialog, 0x111, 0xefa0, 0), "release red")
            time.sleep(.45)

        # Keep the original menu selection outstanding across the real page
        # switch. Never confirm a setting or start a virtual machine.
        original = page("initial")
        check(send(categories, 0x1004) > 1 and original[1] == 0, "category list")
        send(dialog, 0x28, categories, 1)
        begin()
        check(api.post(categories, 256, 40, 0x1500001) and api.post(categories, 257, 40, 0xc1500001), "next category")
        time.sleep(.5)
        changed = page("changed")
        check(changed[0] != original[0] and changed[1] == 1, "page not replaced")
        release()
        session.record("stale", closed=not visible(dialog), parentEnabled=bool(enabled(frame)))
        check(visible(dialog) and not enabled(frame), "previous category closed the dialog")
        send(dialog, 0x31a)
        check(page("theme") == changed, "page changed with theme")
        begin()
        release()
        check(not visible(dialog) and enabled(frame) and title("returned") == bar, "fresh close")
        session.stop()
        title("restored", True)
        check(api.post(frame, 0x10, 0, 0) and child.wait(timeout=6) == 0, "exit")
        session.record("exit", code=child.returncode)
        return
    if mode == "--move":
        zoomed = api.bind("IsZoomed", I, P)
        bounds = api.bind("GetWindowRect", I, P, P)
        move = api.bind("SetWindowPos", I, P, P, I, I, I, I, U)
        check(not zoomed(frame), "expected normal startup")
        for phase, expected in (("move-return", False), ("maximize", True), ("restore", False)):
            check(title(phase) == bar, "workbench menu replaced")
            send(frame, 0x211)
            send(frame, 0x11f, 0x80efa2, bar)
            if phase == "move-return":
                r, actual = (I*4)(), (I*4)()
                check(bounds(frame, r), "read test frame")
                try:
                    check(move(frame, None, r[0]+32, r[1], 0, 0, 1|4|16) and
                          bounds(frame, actual) and actual[0] != r[0], "move test frame")
                finally:
                    check(move(frame, None, r[0], r[1], 0, 0, 1|4|16) and
                          bounds(frame, actual) and list(actual) == list(r), "return test frame")
                send(frame, 0x11f, 0x80efa2, bar)
            send(frame, 0x11f, 0xffff)
            check(api.post(frame, 0x212, 0, 0) and api.post(frame, 0x111, 0xefa2, 0), "deliver green")
            time.sleep(.35)
            session.record("zoom", action=phase, maximized=bool(zoomed(frame)))
            check(bool(zoomed(frame)) == expected and send(tree, 0x1105) == 1, "unexpected zoom or library")
        session.stop()
        title("restored", True)
        check(api.post(frame, 0x10, 0, 0) and child.wait(timeout=6) == 0, "close test frame")
        session.record("exit", code=child.returncode)
        return
    check(api.post(tree, 0x7b, tree, -1), "library context menu")
    time.sleep(.55)
    popups = [(h, n) for h,n in windows() if h != frame]
    session.record("popups", windows=popups)
    for hwnd, name in popups:
        if name != "#32768":
            continue
        menu = send(hwnd, 0x1e1)
        labels = []
        for i in range(api.count(menu)):
            text = ct.create_unicode_buffer(160)
            api.bind("GetMenuStringW", I, P, U, api.W, I, U)(menu, i, text, len(text), 0x400)
            labels.append((sheet.menu_id(menu, i), text.value))
        choices = [(i, label) for i, label in labels if label == "新建文件夹(&D)"]
        check(len(choices) == 1 and sum("&D" in v for _,v in labels) == 1, "unexpected library menu")
        session.record("new-folder", command=choices[0][0])
        check(api.post(hwnd, 0x102, ord("d"), 1), "folder mnemonic")
    time.sleep(.6)
    edit = send(tree, 0x110f)
    if edit:
        send(tree, 0x1116, 0)
    count = send(tree, 0x1105)
    session.record("after-new-folder", count=count, editor=bool(edit))
    check(count == 2, "new folder missing")
    if mode == "--page-close":
        def page(stage):
            parent = api.bind("GetParent", P, P)
            nodes = [(h, n, parent(h)) for h, n in windows(frame)]
            session.record(stage, nodes=nodes)
            return [h for h, n, _ in nodes if n == "CNoFlickerButton"]

        def red():
            send(frame, 0x11f, 0x8000efa0, bar)

        def release():
            send(frame, 0x11f, 0xffff0000)
            check(api.post(frame, 0x212, 0, 0) and api.post(frame, 0x111, 0xefa0, 0), "deliver red")

        previous = page("before-open")
        send(frame, 0x211)
        red()
    check(send(tree, 0x110b, 9, root) and send(tree, 0x110a, 9) == root, "return to root")
    check(api.post(tree, 0x100, 13, 0x1c0001) and api.post(tree, 0x101, 13, 0xc01c0001), "open root")
    time.sleep(1.6)
    check(title("folder") == bar, "changed bar")
    if mode == "--page-close":
        current = page("after-open")
        check(len(previous) == 2 and len(current) == 3 and set(previous) < set(current), "no new page")
        red()
        release()
        time.sleep(.7)
        session.record("old-red", frameVisible=bool(visible(frame)), exit=child.poll())
        check(visible(frame) and child.poll() is None and title("kept") == bar and
              send(tree, 0x1105) == 2 and all(visible(h) for h in current), "old red closed new page")
        send(frame, 0x211)
        red()
        release()
        check(child.wait(timeout=6) == 0, "new red did not close")
        session.record("exit", code=child.returncode)
        return
    view = one(frame, "VMUIView")
    capture_view(view, session.root / "view.png")
    nodes = [(h, n, hex(api.style(h,-16))) for h,n in windows(view)]
    session.record("folder-tree", nodes=nodes)
    check(sum(name == "CNoFlickerButton" for _,name,_ in nodes) == 3, "expected three tabs")
    # The view switch is a windowless XUI button. Move focus through the
    # page's own dialog manager, then use keyboard navigation inside it.
    body = one(view, "#32770")

    def key(hwnd, code, scan):
        api.validate(hwnd, child.pid)
        for msg, flags in [(0x100, 0), (0x101, 0xc0000000)]:
            check(api.post(hwnd, msg, code, flags | (scan << 16) | 1), "view key")
        time.sleep(.18)

    send(body, 0x28, body, 1)  # WM_NEXTDLGCTL
    key(body, 9, 15)  # Tab into the view switch
    key(body, 32, 57)
    picker = one(None, "xui::TForm")
    style = api.style(picker, -16)
    adapter = session.prop(picker, "Macdows.WindowStyler.Adapter.v1")
    controls = list(windows(picker))
    session.record("view-picker", style=hex(style), adapter=adapter, controls=controls)
    check(style & 0x80000000 and style & 0xc00000 != 0xc00000 and not style & 0x80000
          and not api.menu(picker) and not adapter, "unexpected title on a view selector")
    check(title("picker-open") == bar, "changed bar on popup")
    capture_view(picker, session.root / "picker.png")
    slider = one(picker, "msctls_trackbar32")
    low, high = send(slider, 0x401), send(slider, 0x402)
    check(low < high and low <= send(slider, 0x400) <= high, "invalid thumbnail slider")
    key(slider, 27, 1)
    if visible(picker):
        # Some XUI popups dismiss on focus loss instead of Escape.
        send(body, 0x28, tree, 1)
        time.sleep(.25)
    session.record("dismiss", pickerVisible=bool(visible(picker)), pageVisible=bool(visible(body)),
                   items=send(tree, 0x1105), sliderRange=[low, high])
    check(not visible(picker) and visible(body) and send(tree, 0x1105) == 2, "picker did not return")
    check(title("picker-return") == bar, "changed bar after popup")
    session.stop()
    title("restored", True)
    check(api.post(frame, 0x10, 0, 0), "close sample")
    code = child.wait(timeout=5)
    session.record("exit", code=code)
    check(code == 0, "unexpected exit")


def main(binary, dest, mode):
    offline = mode in ("--offline-lights", "--offline-view", "--offline-detach", "--offline-maximized")
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "isolated desktop required")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    app = Path(os.environ["ProgramFiles"]) / "VMware/VMware Workstation/vmware.exe"
    digest = sha256(app.read_bytes()).hexdigest()
    check(digest == "47ebf04b0d1cb8273794ec9e6d77a85e978d4c12f4f31024b4f41f3a842721ae", "unknown app")
    profile = dest / "profile"
    profile.mkdir()
    local, roaming = profile / "AppData/Local", profile / "AppData/Roaming"
    local.mkdir(parents=True)
    config = roaming / "VMware"
    config.mkdir(parents=True)
    env = dict(os.environ, USERPROFILE=str(profile), HOME=str(profile), TEMP=str(profile), TMP=str(profile),
               APPDATA=str(roaming), LOCALAPPDATA=str(local), __COMPAT_LAYER="RunAsInvoker")
    session = sheet.Startup(api, dest, binary)
    try:
        session.start()
        args = [app]
        if offline:
            sample = profile / "WindowLayout.vmx"
            sample.write_text(
                '.encoding = "UTF-8"\nconfig.version = "8"\nvirtualHW.version = "19"\n'
                'displayName = "WindowLayout"\nguestOS = "other-64"\nmemsize = "256"\n'
                'numvcpus = "1"\nusb.present = "FALSE"\nethernet0.present = "FALSE"\n'
                'ide0:0.present = "FALSE"\nscsi0.present = "FALSE"\nsata0.present = "FALSE"\n'
                'floppy0.present = "FALSE"\nsound.present = "FALSE"\n', encoding="ascii")
            args.append(sample)
        child = subprocess.Popen(args, cwd=profile, env=env)
        try:
            exercise(session, child, mode, offline)
        finally:
            if child.poll() is None:
                child.terminate()
                child.wait(timeout=5)
    finally:
        session.stop()


if __name__ == "__main__":
    check(sys.argv[3:] in ([], ["--preferences"], ["--move"], ["--page-close"], ["--offline-lights"], ["--offline-view"], ["--offline-detach"], ["--offline-maximized"]),
          "expected --preferences, --move, --page-close, --offline-view, --offline-maximized --offline-lights or --offline-detach")
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:3]), mode=sys.argv[3] if len(sys.argv) > 3 else None)
